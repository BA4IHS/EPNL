/*
 * 文件职责：
 *   - DCP Identify / Set 请求构建与响应解析；
 *   - 2.6 s 重试、按站名/全部发现、临时/永久 IP 与站名设置。
 *
 * 主要数据结构：
 *   - pn_master_t.dcp（单事务）
 *   - pn_device_rt_t（运行期身份）
 *
 * 修改入口：
 *   - DCP 块字段布局集中在 build_*_block 与 parse_blocks；
 *   - 新增 Set 子功能时在此扩展。
 *
 * 排查清单：
 *   - XID 是否与响应一致；
 *   - DCPDataLength 是否包含块填充；
 *   - 响应块是否按 4 字节对齐跳过填充；
 *   - 站名长度是否超限。
 */

#include "epnl/pn_dcp.h"
#include <string.h>

#define DCP_SERVICE_IDENTIFY 5
#define DCP_SERVICE_SET      4
#define DCP_TYPE_REQUEST     0
#define DCP_TYPE_RESPONSE    0x01U
#define DCP_TYPE_RESPONSE_ERROR 0x04U

#define DCP_OPT_CONTROL       0x05U
#define DCP_SUB_CONTROL_SIGNAL 0x03U
#define DCP_SUB_CONTROL_RESPONSE 0x04U
#define DCP_BLOCK_ERROR_OK    0x00U
#define DCP_SIGNAL_FLASH_ONCE 0x0100U

#define DCP_FRAME_IDENTIFY_REQ  0xFEFE
#define DCP_FRAME_IDENTIFY_RSP  0xFEFF
#define DCP_FRAME_SET_REQ       0xFEFD
#define DCP_FRAME_SET_RSP       0xFEFD

#define DCP_MAX_RETRIES 10
#define DCP_IDENTIFY_ALL_WINDOW_MS 2600U
#define DCP_SET_RETRY_MS 1000U

static const pn_mac_t g_dcp_multicast = { { 0x01, 0x0e, 0xcf, 0x00, 0x00, 0x00 } };

static uint16_t str_len(const char *s)
{
    uint16_t n = 0;
    if (s == 0) {
        return 0;
    }
    while (s[n] != '\0' && n < 0xFFFFU) {
        n++;
    }
    return n;
}

static int str_eq(const char *a, const char *b)
{
    uint16_t i = 0;
    if (a == 0 || b == 0) {
        return 0;
    }
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return 0;
        }
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0') ? 1 : 0;
}

static void str_copy(char *dst, uint16_t cap, const char *src)
{
    uint16_t i = 0;
    if (dst == 0 || cap == 0) {
        return;
    }
    if (src != 0) {
        while (src[i] != '\0' && (uint16_t)(i + 1) < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void log_msg(pn_master_t *m, int level, const char *msg)
{
    if (m->port != 0 && m->port->log != 0) {
        m->port->log(m->port->ctx, level, msg);
    }
}

static void emit_event(pn_master_t *m, pn_event_type_t type, uint16_t dev,
                       pn_status_t st, uint32_t detail)
{
    if (m->cfg != 0 && m->cfg->event_cb != 0) {
        pn_event_t ev;
        ev.type = type;
        ev.device_index = dev;
        ev.status = st;
        ev.detail = detail;
        m->cfg->event_cb(m->cfg->user, &ev);
    }
}

static int find_device_by_name(pn_master_t *m, const char *name)
{
    uint16_t i;
    for (i = 0; i < m->device_count; i++) {
        if (str_eq(m->devices[i].station_name, name)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_device_by_mac(pn_master_t *m, const pn_mac_t *mac)
{
    uint16_t i;
    for (i = 0; i < m->device_count; i++) {
        if (pn_mac_equal(&m->devices[i].mac, mac)) {
            return (int)i;
        }
    }
    return -1;
}

static pn_status_t finish_dcp_frame(uint8_t *buf, uint16_t cap,
                                    const pn_mac_t *dst, const pn_mac_t *src,
                                    uint16_t frame_id, const uint8_t *payload,
                                    uint16_t plen, uint16_t *out_len)
{
    uint16_t need = (uint16_t)(14 + 2 + plen);
    uint16_t i;
    if (buf == 0 || dst == 0 || src == 0 || out_len == 0) {
        return PN_ERR_PARAM;
    }
    if (cap < need) {
        return PN_ERR_NO_RESOURCE;
    }
    for (i = 0; i < 6; i++) {
        buf[i] = dst->b[i];
        buf[6 + i] = src->b[i];
    }
    pn_put_be16(&buf[12], 0x8892);
    pn_put_be16(&buf[14], frame_id);
    for (i = 0; i < plen; i++) {
        buf[16 + i] = payload[i];
    }
    *out_len = need;
    return PN_OK;
}

/* 构建 Identify 请求（name==NULL 表示 Identify All） */
static pn_status_t build_identify(pn_master_t *m, const char *name,
                                  uint32_t xid, uint8_t *buf, uint16_t cap,
                                  uint16_t *out_len)
{
    uint8_t payload[128];
    uint16_t off = 0;
    uint16_t name_len = 0;
    uint16_t data_len_off;
    uint16_t data_len;

    if (name != 0) {
        name_len = str_len(name);
        if (name_len == 0 || name_len >= PN_MAX_STATION_NAME) {
            return PN_ERR_PARAM;
        }
    }

    payload[off++] = DCP_SERVICE_IDENTIFY;
    payload[off++] = DCP_TYPE_REQUEST;
    pn_put_be32(&payload[off], xid);
    off = (uint16_t)(off + 4);
    /* Identify All 的 ResponseDelay 为 0x00C0；按站名请求为 1（抓包一致） */
    pn_put_be16(&payload[off], (name_len != 0) ? 1U : 0x00C0U);
    off = (uint16_t)(off + 2);
    data_len_off = off;
    off = (uint16_t)(off + 2);

    if (name_len != 0) {
        uint16_t i;
        uint16_t block_start = off;
        payload[off++] = 0x02; /* Option: Device properties */
        payload[off++] = 0x02; /* Suboption: NameOfStation */
        pn_put_be16(&payload[off], name_len);
        off = (uint16_t)(off + 2);
        for (i = 0; i < name_len; i++) {
            payload[off++] = (uint8_t)name[i];
        }
        /* DCP 块按 2 字节对齐 */
        while ((off & 1U) != 0U) {
            payload[off++] = 0x00;
        }
        data_len = (uint16_t)(off - block_start);
    } else {
        /* Identify All：All Selector 块 Option=0xFF, Suboption=0xFF, Length=0
         * （与 PRONETA 抓包帧 236263 一致） */
        payload[off++] = 0xFF;
        payload[off++] = 0xFF;
        pn_put_be16(&payload[off], 0);
        off = (uint16_t)(off + 2);
        data_len = 4;
    }
    pn_put_be16(&payload[data_len_off], data_len);

    return finish_dcp_frame(buf, cap, &g_dcp_multicast,
                            &m->cfg->controller->mac, DCP_FRAME_IDENTIFY_REQ,
                            payload, off, out_len);
}

static pn_status_t send_dcp(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    if (len > PN_MAX_FRAME) {
        return PN_ERR_NO_RESOURCE;
    }
    return m->port->eth_send(m->port->ctx, frame, len);
}

static pn_status_t start_identify(pn_master_t *m, const char *name,
                                  uint8_t mode, int target)
{
    uint16_t len = 0;
    pn_status_t st;

    if (m->dcp.active) {
        return PN_ERR_STATE;
    }
    if (m->scan_active) {
        return PN_ERR_STATE;
    }
    m->dcp.xid++;
    m->dcp.mode = mode;
    m->dcp.active = 1;
    m->dcp.retries = 0;
    m->dcp.resp_count = 0;
    m->dcp.has_block_error = 0;
    m->dcp.block_error = 0;
    m->dcp.target_device = (uint8_t)(target < 0 ? 0xFF : target);
    m->dcp.retry_ms = 2600U;
    m->dcp.done_ms = m->now_ms +
        ((mode == PN_DCP_IDENTIFY_ALL) ? DCP_IDENTIFY_ALL_WINDOW_MS : 2600U);
    st = build_identify(m, name, m->dcp.xid, m->dcp.tx, sizeof(m->dcp.tx),
                        &len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return st;
    }
    m->dcp.tx_len = len;
    m->dcp.next_ms = m->now_ms + 2600U;
    st = send_dcp(m, m->dcp.tx, m->dcp.tx_len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return st;
    }
    return PN_OK;
}

pn_status_t pn_dcp_identify_all(pn_master_t *m)
{
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    return start_identify(m, 0, PN_DCP_IDENTIFY_ALL, -1);
}

pn_status_t pn_dcp_identify_name(pn_master_t *m, const char *station_name)
{
    int idx;
    if (m == 0 || station_name == 0) {
        return PN_ERR_PARAM;
    }
    idx = find_device_by_name(m, station_name);
    if (idx < 0) {
        return PN_ERR_PARAM;
    }
    return start_identify(m, station_name, PN_DCP_IDENTIFY_NAME, idx);
}

static pn_status_t build_set_ip(pn_master_t *m, const pn_mac_t *mac,
                                const pn_ipv4_t *ip, const pn_ipv4_t *mask,
                                const pn_ipv4_t *gw, uint8_t permanent,
                                uint8_t *buf, uint16_t cap, uint16_t *out_len)
{
    uint8_t payload[64];
    uint16_t off = 0;
    uint16_t plen;
    uint16_t i;

    payload[off++] = DCP_SERVICE_SET;
    payload[off++] = DCP_TYPE_REQUEST;
    pn_put_be32(&payload[off], m->dcp.xid);
    off = (uint16_t)(off + 4);
    pn_put_be16(&payload[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], 18);
    off = (uint16_t)(off + 2);
    payload[off++] = 0x01; /* Option: IP */
    payload[off++] = 0x02; /* Suboption: IP parameter */
    pn_put_be16(&payload[off], 14);
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], permanent ? 1U : 0U);
    off = (uint16_t)(off + 2);
    for (i = 0; i < 4; i++) {
        payload[off++] = ip->b[i];
    }
    for (i = 0; i < 4; i++) {
        payload[off++] = mask->b[i];
    }
    for (i = 0; i < 4; i++) {
        payload[off++] = gw->b[i];
    }
    plen = off;
    return finish_dcp_frame(buf, cap, mac, &m->cfg->controller->mac,
                            DCP_FRAME_SET_REQ, payload, plen, out_len);
}

pn_status_t pn_dcp_set_ip(pn_master_t *m, const pn_mac_t *mac,
                          const pn_ipv4_t *ip, const pn_ipv4_t *mask,
                          const pn_ipv4_t *gateway, bool permanent)
{
    uint16_t len = 0;
    pn_status_t st;
    int idx;

    if (m == 0 || mac == 0 || ip == 0 || mask == 0 || gateway == 0) {
        return PN_ERR_PARAM;
    }
    if (m->dcp.active) {
        return PN_ERR_STATE;
    }
    idx = find_device_by_mac(m, mac);
    m->dcp.xid++;
    m->dcp.mode = PN_DCP_SET_IP;
    m->dcp.active = 1;
    m->dcp.retries = 0;
    m->dcp.has_block_error = 0;
    m->dcp.block_error = 0;
    m->dcp.target_device = (idx >= 0) ? (uint8_t)idx : 0xFFU;
    m->dcp.retry_ms = DCP_SET_RETRY_MS;
    m->dcp.permanent = permanent ? 1U : 0U;
    m->dcp.ip = *ip;
    m->dcp.mask = *mask;
    m->dcp.gateway = *gateway;
    m->dcp.target_mac = *mac;
    st = build_set_ip(m, mac, ip, mask, gateway, m->dcp.permanent,
                      m->dcp.tx, sizeof(m->dcp.tx), &len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return st;
    }
    m->dcp.tx_len = len;
    m->dcp.next_ms = m->now_ms + DCP_SET_RETRY_MS;
    st = send_dcp(m, m->dcp.tx, m->dcp.tx_len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
    }
    return st;
}

static pn_status_t build_set_name(pn_master_t *m, const pn_mac_t *mac,
                                  const char *name, uint8_t permanent,
                                  uint8_t *buf, uint16_t cap, uint16_t *out_len)
{
    uint8_t payload[128];
    uint16_t off = 0;
    uint16_t name_len = str_len(name);
    uint16_t data_len_off;
    uint16_t block_start;
    uint16_t data_len;
    uint16_t i;

    if (name_len == 0 || name_len >= PN_MAX_STATION_NAME) {
        return PN_ERR_PARAM;
    }

    payload[off++] = DCP_SERVICE_SET;
    payload[off++] = DCP_TYPE_REQUEST;
    pn_put_be32(&payload[off], m->dcp.xid);
    off = (uint16_t)(off + 4);
    pn_put_be16(&payload[off], 0);
    off = (uint16_t)(off + 2);
    data_len_off = off;
    off = (uint16_t)(off + 2);

    block_start = off;
    payload[off++] = 0x02;
    payload[off++] = 0x02;
    pn_put_be16(&payload[off], (uint16_t)(2 + name_len));
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], permanent ? 1U : 0U);
    off = (uint16_t)(off + 2);
    for (i = 0; i < name_len; i++) {
        payload[off++] = (uint8_t)name[i];
    }
    while ((off & 1U) != 0U) {
        payload[off++] = 0;
    }
    data_len = (uint16_t)(off - block_start);
    pn_put_be16(&payload[data_len_off], data_len);

    return finish_dcp_frame(buf, cap, mac, &m->cfg->controller->mac,
                            DCP_FRAME_SET_REQ, payload, off, out_len);
}

static pn_status_t build_set_signal(pn_master_t *m, const pn_mac_t *mac,
                                    uint8_t *buf, uint16_t cap,
                                    uint16_t *out_len)
{
    uint8_t payload[32];
    uint16_t off = 0;

    payload[off++] = DCP_SERVICE_SET;
    payload[off++] = DCP_TYPE_REQUEST;
    pn_put_be32(&payload[off], m->dcp.xid);
    off = (uint16_t)(off + 4);
    pn_put_be16(&payload[off], 0); /* ResponseDelay */
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], 8); /* DCPDataLength */
    off = (uint16_t)(off + 2);
    payload[off++] = DCP_OPT_CONTROL;
    payload[off++] = DCP_SUB_CONTROL_SIGNAL;
    pn_put_be16(&payload[off], 4); /* BlockLength */
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], 0); /* BlockQualifier */
    off = (uint16_t)(off + 2);
    pn_put_be16(&payload[off], DCP_SIGNAL_FLASH_ONCE);
    off = (uint16_t)(off + 2);

    return finish_dcp_frame(buf, cap, mac, &m->cfg->controller->mac,
                            DCP_FRAME_SET_REQ, payload, off, out_len);
}

pn_status_t pn_dcp_set_name(pn_master_t *m, const pn_mac_t *mac,
                            const char *station_name, bool permanent)
{
    uint16_t len = 0;
    pn_status_t st;
    int idx;

    if (m == 0 || mac == 0 || station_name == 0) {
        return PN_ERR_PARAM;
    }
    if (m->dcp.active) {
        return PN_ERR_STATE;
    }
    idx = find_device_by_mac(m, mac);
    m->dcp.xid++;
    m->dcp.mode = PN_DCP_SET_NAME;
    m->dcp.active = 1;
    m->dcp.retries = 0;
    m->dcp.has_block_error = 0;
    m->dcp.block_error = 0;
    m->dcp.target_device = (idx >= 0) ? (uint8_t)idx : 0xFFU;
    m->dcp.retry_ms = DCP_SET_RETRY_MS;
    m->dcp.permanent = permanent ? 1U : 0U;
    m->dcp.target_mac = *mac;
    str_copy(m->dcp.station, sizeof(m->dcp.station), station_name);
    st = build_set_name(m, mac, station_name, m->dcp.permanent,
                        m->dcp.tx, sizeof(m->dcp.tx), &len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return st;
    }
    m->dcp.tx_len = len;
    m->dcp.next_ms = m->now_ms + DCP_SET_RETRY_MS;
    st = send_dcp(m, m->dcp.tx, m->dcp.tx_len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
    }
    return st;
}

pn_status_t pn_dcp_flash_led(pn_master_t *m, const pn_mac_t *mac)
{
    uint16_t len = 0;
    pn_status_t st;
    int idx;

    if (m == 0 || mac == 0) {
        return PN_ERR_PARAM;
    }
    if (m->dcp.active) {
        return PN_ERR_STATE;
    }
    idx = find_device_by_mac(m, mac);
    m->dcp.xid++;
    m->dcp.mode = PN_DCP_FLASH_LED;
    m->dcp.active = 1;
    m->dcp.retries = 0;
    m->dcp.has_block_error = 0;
    m->dcp.block_error = 0;
    m->dcp.target_device = (idx >= 0) ? (uint8_t)idx : 0xFFU;
    m->dcp.retry_ms = DCP_SET_RETRY_MS;
    m->dcp.target_mac = *mac;
    st = build_set_signal(m, mac, m->dcp.tx, sizeof(m->dcp.tx), &len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return st;
    }
    m->dcp.tx_len = len;
    m->dcp.next_ms = m->now_ms + DCP_SET_RETRY_MS;
    st = send_dcp(m, m->dcp.tx, m->dcp.tx_len);
    if (st != PN_OK) {
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
    }
    return st;
}

pn_status_t pn_dcp_factory_reset(pn_master_t *m, const pn_mac_t *mac)
{
    (void)m;
    (void)mac;
    return PN_ERR_UNSUPPORTED; /* 无抓包与规范条款依据，见 limitations */
}

typedef struct {
    char name[PN_MAX_STATION_NAME];
    uint8_t has_name;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t has_id;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gw;
    uint8_t has_ip;
    uint8_t role;
    /* Set 响应 Control/Response(0x05/0x04) 块 */
    uint8_t has_block_error;
    uint8_t block_error;
    uint8_t ctrl_option;
    uint8_t ctrl_sub;
} dcp_info_t;

static pn_status_t parse_blocks(const uint8_t *p, uint16_t len, dcp_info_t *info)
{
    uint16_t off = 0;
    while (off + 4 <= len) {
        uint8_t option = p[off];
        uint8_t sub = p[off + 1];
        uint16_t blen = pn_get_be16(&p[off + 2]);
        uint16_t body = (uint16_t)(off + 4);
        if ((uint32_t)body + blen > len) {
            return PN_ERR_BOUNDS;
        }
        if (option == 0x02 && sub == 0x02 && blen >= 2) {
            uint16_t n = (uint16_t)(blen - 2);
            uint16_t i;
            if (n >= sizeof(info->name)) {
                n = (uint16_t)(sizeof(info->name) - 1);
            }
            for (i = 0; i < n; i++) {
                info->name[i] = (char)p[body + 2 + i];
            }
            info->name[n] = '\0';
            info->has_name = 1;
        } else if (option == 0x02 && sub == 0x03 && blen >= 6) {
            info->vendor_id = pn_get_be16(&p[body + 2]);
            info->device_id = pn_get_be16(&p[body + 4]);
            info->has_id = 1;
        } else if (option == 0x02 && sub == 0x04 && blen >= 3) {
            info->role = p[body + 2];
        } else if (option == 0x01 && sub == 0x02 && blen >= 14) {
            uint16_t i;
            for (i = 0; i < 4; i++) {
                info->ip.b[i] = p[body + 2 + i];
                info->mask.b[i] = p[body + 6 + i];
                info->gw.b[i] = p[body + 10 + i];
            }
            info->has_ip = 1;
        } else if (option == DCP_OPT_CONTROL &&
                   sub == DCP_SUB_CONTROL_RESPONSE && blen >= 3) {
            /* SET 响应：块值 = 引用 Option + 引用 SubOption + BlockError。
             * 注意该块没有 BlockInfo，不能沿用 Identify 块的 body+2。 */
            info->has_block_error = 1;
            info->ctrl_option = p[body];
            info->ctrl_sub = p[body + 1];
            info->block_error = p[body + 2];
        }
        off = (uint16_t)(body + blen);
        while ((off & 1U) != 0U && off < len) {
            off++;
        }
    }
    return PN_OK;
}

pn_status_t pn_dcp_rx(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    uint16_t frame_id;
    uint8_t service;
    uint8_t type;
    uint8_t resp_error;
    uint32_t xid;
    uint16_t data_len;
    dcp_info_t info;
    pn_mac_t src;
    uint8_t k;
    int idx;
    pn_status_t st;

    if (m == 0 || frame == 0) {
        return PN_ERR_PARAM;
    }
    if (len < 26) {
        return PN_ERR_BOUNDS;
    }
    if (pn_get_be16(&frame[12]) != 0x8892) {
        return PN_ERR_UNSUPPORTED;
    }
    frame_id = pn_get_be16(&frame[14]);
    if (frame_id != DCP_FRAME_IDENTIFY_RSP && frame_id != DCP_FRAME_SET_RSP) {
        return PN_ERR_UNSUPPORTED;
    }
    service = frame[16];
    type = frame[17];
    xid = pn_get_be32(&frame[18]);
    data_len = pn_get_be16(&frame[24]);

    if ((type & DCP_TYPE_RESPONSE) == 0U) {
        return PN_ERR_UNSUPPORTED;
    }
    resp_error = (uint8_t)(((type & DCP_TYPE_RESPONSE_ERROR) != 0U) ? 1U : 0U);
    if (!m->dcp.active || xid != m->dcp.xid) {
        return PN_ERR_STATE;
    }
    /* Set 响应必须来自目标设备；避免同 XID 的串扰响应。 */
    if (m->dcp.mode == PN_DCP_SET_IP || m->dcp.mode == PN_DCP_SET_NAME ||
        m->dcp.mode == PN_DCP_FLASH_LED) {
        uint8_t k;
        for (k = 0; k < 6; k++) {
            if (frame[6 + k] != m->dcp.target_mac.b[k]) {
                return PN_OK;
            }
        }
    }
    if ((uint32_t)26 + data_len > len) {
        return PN_ERR_BOUNDS;
    }

    memset(&info, 0, sizeof(info));
    st = parse_blocks(&frame[26], data_len, &info);
    if (st != PN_OK) {
        return st;
    }

    if (service == DCP_SERVICE_IDENTIFY) {
        for (k = 0; k < 6; k++) {
            src.b[k] = frame[6 + k];
        }
        if (info.has_name) {
            idx = find_device_by_name(m, info.name);
        } else {
            idx = find_device_by_mac(m, &src);
        }
        if (idx < 0) {
            idx = find_device_by_mac(m, &src);
        }
        if (resp_error != 0U) {
            if (idx >= 0) {
                m->devices[idx].last_error = PN_ERR_PROTOCOL;
            }
            emit_event(m, PN_EV_DCP_RESULT,
                       (idx >= 0) ? (uint16_t)idx : 0xFFFFU,
                       PN_ERR_PROTOCOL, 0x100U);
            if (m->dcp.mode == PN_DCP_IDENTIFY_NAME) {
                m->dcp.active = 0;
                if (idx >= 0) {
                    m->devices[idx].state = PN_DEV_ERROR;
                }
            }
            return PN_OK;
        }
        if (idx >= 0) {
            pn_device_rt_t *d = &m->devices[idx];
            d->dcp_identified = 1;
            d->last_error = PN_OK;
            if (info.has_name) {
                str_copy(d->station_name, sizeof(d->station_name), info.name);
            }
            if (info.has_ip) {
                d->ip = info.ip;
                d->mask = info.mask;
                d->gateway = info.gw;
            }
            if (d->state == PN_DEV_UNKNOWN || d->state == PN_DEV_DCP_IDENTIFY ||
                d->state == PN_DEV_ERROR) {
                d->state = PN_DEV_IDENTIFIED;
                d->txn.active = 0;
                d->txn.retries = 0;
                d->app_ready_retries = 0;
                d->connected = 0;
                d->app_ready = 0;
                d->release_sent = 0;
                d->retry_at = 0;
            }
            emit_event(m, PN_EV_DCP_RESULT, (uint16_t)idx, PN_OK, 0);
        }
        if (m->dcp.mode == PN_DCP_IDENTIFY_ALL) {
            m->dcp.resp_count++;
        }
        if (m->dcp.mode == PN_DCP_IDENTIFY_NAME) {
            m->dcp.active = 0;
        }
        /* Identify All：继续收集，直到 done_ms 到期。 */
        return PN_OK;
    }

    if (service == DCP_SERVICE_SET) {
        uint8_t exp_opt = 0;
        uint8_t exp_sub = 0;
        uint8_t ok;
        uint32_t detail = 0;

        idx = find_device_by_mac(m, &m->dcp.target_mac);
        if (m->dcp.mode == PN_DCP_SET_IP) {
            exp_opt = 0x01U;
            exp_sub = 0x02U;
        } else if (m->dcp.mode == PN_DCP_SET_NAME) {
            exp_opt = 0x02U;
            exp_sub = 0x02U;
        } else if (m->dcp.mode == PN_DCP_FLASH_LED) {
            exp_opt = DCP_OPT_CONTROL;
            exp_sub = DCP_SUB_CONTROL_SIGNAL;
        }
        if (resp_error != 0U) {
            detail |= 0x100U;
        }
        if (info.has_block_error == 0U) {
            detail |= 0x200U;
        } else {
            detail |= (uint32_t)info.block_error;
        }
        ok = (uint8_t)((resp_error == 0U) && (info.has_block_error != 0U) &&
                       (info.block_error == DCP_BLOCK_ERROR_OK) &&
                       (info.ctrl_option == exp_opt) &&
                       (info.ctrl_sub == exp_sub));
        m->dcp.has_block_error = info.has_block_error;
        m->dcp.block_error = info.block_error;
        if (ok != 0U) {
            if (idx >= 0) {
                pn_device_rt_t *d = &m->devices[idx];
                if (m->dcp.mode == PN_DCP_SET_IP) {
                    d->ip = m->dcp.ip;
                    d->mask = m->dcp.mask;
                    d->gateway = m->dcp.gateway;
                } else if (m->dcp.mode == PN_DCP_SET_NAME) {
                    str_copy(d->station_name, sizeof(d->station_name),
                             m->dcp.station);
                }
            }
            emit_event(m, PN_EV_DCP_RESULT,
                       (idx >= 0) ? (uint16_t)idx : 0xFFFFU, PN_OK, 0);
        } else {
            if (idx >= 0) {
                m->devices[idx].last_error = PN_ERR_PROTOCOL;
            }
            emit_event(m, PN_EV_DCP_RESULT,
                       (idx >= 0) ? (uint16_t)idx : 0xFFFFU,
                       PN_ERR_PROTOCOL, detail);
        }
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        return PN_OK;
    }

    return PN_ERR_PROTOCOL;
}

pn_status_t pn_dcp_scan_start_to(pn_master_t *m, const pn_mac_t *dst,
                                 const char *name, pn_dcp_identity_cb cb,
                                 void *user, uint32_t window_ms)
{
    uint16_t len = 0;
    pn_status_t st;
    uint16_t i;
    if (m == 0 || cb == 0) {
        return PN_ERR_PARAM;
    }
    if (m->scan_active) {
        return PN_ERR_STATE;
    }
    if (m->dcp.active) {
        return PN_ERR_STATE;
    }
    m->scan_has_name = 0;
    m->scan_name[0] = '\0';
    if (name != 0 && name[0] != '\0') {
        i = 0;
        while (name[i] != '\0' &&
               (uint32_t)(i + 1U) < sizeof(m->scan_name)) {
            m->scan_name[i] = name[i];
            i++;
        }
        if (name[i] != '\0') {
            return PN_ERR_PARAM;
        }
        m->scan_name[i] = '\0';
        m->scan_has_name = 1;
    }
    m->scan_has_dst = (dst != 0) ? 1U : 0U;
    if (dst != 0) {
        m->scan_dst_mac = *dst;
    }
    m->scan_active = 1;
    m->scan_prev_xid = m->scan_xid;
    m->scan_xid++;
    m->scan_cb = cb;
    m->scan_user = user;
    m->scan_until_ms = m->now_ms + window_ms;
    m->scan_next_ms = m->now_ms + 2600U;
    st = build_identify(m, m->scan_has_name ? m->scan_name : 0,
                        m->scan_xid, m->tx_frame, sizeof(m->tx_frame), &len);
    if (st != PN_OK) {
        m->scan_active = 0;
        return st;
    }
    if (m->scan_has_dst) {
        for (i = 0; i < 6; i++) {
            m->tx_frame[i] = m->scan_dst_mac.b[i];
        }
    }
    st = m->port->eth_send(m->port->ctx, m->tx_frame, len);
    if (st != PN_OK) {
        m->scan_active = 0;
    }
    return st;
}

pn_status_t pn_dcp_scan_start_named(pn_master_t *m, const char *name,
                                    pn_dcp_identity_cb cb, void *user,
                                    uint32_t window_ms)
{
    if (name == 0 || name[0] == '\0') {
        return PN_ERR_PARAM;
    }
    return pn_dcp_scan_start_to(m, 0, name, cb, user, window_ms);
}

pn_status_t pn_dcp_scan_start(pn_master_t *m, pn_dcp_identity_cb cb,
                              void *user, uint32_t window_ms)
{
    return pn_dcp_scan_start_to(m, 0, 0, cb, user, window_ms);
}

pn_status_t pn_dcp_scan_poll(pn_master_t *m)
{
    uint16_t len = 0;
    pn_status_t st;
    if (m == 0 || !m->scan_active) {
        return PN_OK;
    }
    if ((int32_t)(m->now_ms - m->scan_until_ms) >= 0) {
        m->scan_active = 0;
        return PN_OK;
    }
    if ((int32_t)(m->now_ms - m->scan_next_ms) < 0) {
        return PN_OK;
    }
    m->scan_next_ms = m->now_ms + 2600U;
    m->scan_prev_xid = m->scan_xid;
    m->scan_xid++;
    st = build_identify(m, m->scan_has_name ? m->scan_name : 0,
                        m->scan_xid, m->tx_frame, sizeof(m->tx_frame), &len);
    if (st != PN_OK) {
        return st;
    }
    if (m->scan_has_dst) {
        uint16_t i;
        for (i = 0; i < 6; i++) {
            m->tx_frame[i] = m->scan_dst_mac.b[i];
        }
    }
    return m->port->eth_send(m->port->ctx, m->tx_frame, len);
}

pn_status_t pn_dcp_scan_rx(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    uint16_t data_len;
    uint16_t frame_id;
    uint32_t xid;
    dcp_info_t info;
    pn_dcp_identity_t id;
    pn_status_t st;
    uint16_t i;

    if (m == 0 || frame == 0 || len < 26) {
        return PN_ERR_PARAM;
    }
    if (!m->scan_active) {
        return PN_OK;
    }
    if (pn_get_be16(&frame[12]) != 0x8892) {
        return PN_ERR_UNSUPPORTED;
    }
    frame_id = pn_get_be16(&frame[14]);
    if (frame_id != DCP_FRAME_IDENTIFY_RSP) {
        return PN_ERR_UNSUPPORTED;
    }
    if (frame[16] != DCP_SERVICE_IDENTIFY ||
        (frame[17] & DCP_TYPE_RESPONSE) == 0U ||
        (frame[17] & DCP_TYPE_RESPONSE_ERROR) != 0U) {
        return PN_ERR_PROTOCOL;
    }
    xid = pn_get_be32(&frame[18]);
    if (xid != m->scan_xid && xid != m->scan_prev_xid) {
        return PN_OK; /* 其他扫描器的响应，忽略 */
    }
    data_len = pn_get_be16(&frame[24]);
    if ((uint32_t)26 + data_len > len) {
        return PN_ERR_BOUNDS;
    }
    memset(&info, 0, sizeof(info));
    st = parse_blocks(&frame[26], data_len, &info);
    if (st != PN_OK) {
        return st;
    }
    memset(&id, 0, sizeof(id));
    for (i = 0; i < 6; i++) {
        id.mac.b[i] = frame[6 + i];
    }
    if (info.has_name) {
        str_copy(id.station, sizeof(id.station), info.name);
        id.has_name = 1;
    }
    if (info.has_ip) {
        id.ip = info.ip;
        id.mask = info.mask;
        id.gateway = info.gw;
        id.has_ip = 1;
    }
    if (info.has_id) {
        id.vendor_id = info.vendor_id;
        id.device_id = info.device_id;
    }
    id.role = info.role;
    if (m->scan_cb != 0) {
        m->scan_cb(m->scan_user, &id);
    }
    return PN_OK;
}

pn_status_t pn_dcp_poll(pn_master_t *m)
{
    pn_dcp_mode_t mode;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    if (!m->dcp.active) {
        return PN_OK;
    }
    mode = m->dcp.mode;
    if (mode == PN_DCP_IDENTIFY_ALL) {
        if ((int32_t)(m->now_ms - m->dcp.done_ms) >= 0) {
            m->dcp.active = 0;
            m->dcp.mode = PN_DCP_IDLE;
            emit_event(m, PN_EV_DCP_DONE, 0xFFFFU, PN_OK,
                       m->dcp.resp_count);
        }
        return PN_OK;
    }
    if ((int32_t)(m->now_ms - m->dcp.next_ms) < 0) {
        return PN_OK;
    }
    if (m->dcp.retries >= DCP_MAX_RETRIES) {
        uint16_t dev = (m->dcp.target_device < m->device_count)
                       ? m->dcp.target_device : 0xFFFFU;
        uint8_t is_set = (uint8_t)((mode == PN_DCP_SET_IP ||
                                    mode == PN_DCP_SET_NAME ||
                                    mode == PN_DCP_FLASH_LED) ? 1U : 0U);
        m->dcp.active = 0;
        m->dcp.mode = PN_DCP_IDLE;
        if (dev != 0xFFFFU) {
            m->devices[dev].last_error = PN_ERR_TIMEOUT;
            if (is_set == 0U) {
                m->devices[dev].state = PN_DEV_ERROR;
            }
        }
        if (is_set != 0U) {
            /* Set/Flash 超时不应把正在运行的设备置为 ERROR。 */
            emit_event(m, PN_EV_DCP_RESULT, dev, PN_ERR_TIMEOUT, 0);
        } else {
            emit_event(m, PN_EV_ERROR, dev, PN_ERR_TIMEOUT, 0);
        }
        log_msg(m, 1, "DCP timeout");
        return PN_ERR_TIMEOUT;
    }
    m->dcp.retries++;
    m->dcp.next_ms = m->now_ms +
        ((m->dcp.retry_ms != 0U) ? m->dcp.retry_ms : 2600U);
    return send_dcp(m, m->dcp.tx, m->dcp.tx_len);
}
