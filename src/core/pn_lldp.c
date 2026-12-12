/*
 * 文件职责：
 *   - LLDP 帧发送（Chassis/Port/TTL/描述/PROFINET TLV）；
 *   - 邻居 TLVs 解析与邻居表维护。
 *
 * 主要数据结构：
 *   - pn_lldp_neighbor_t 数组
 *
 * 修改入口：
 *   - 新增 TLV 时在 build_frame / parse_tlvs 中扩展。
 *
 * 排查清单：
 *   - TLV 长度是否按 2 字节头正确编码；
 *   - Chassis/Port 子类型是否为 7（Locally assigned）；
 *   - 邻居表容量是否足够。
 */

#include "epnl/pn_lldp.h"
#include <string.h>

#define LLDP_TLV_END          0
#define LLDP_TLV_CHASSIS      1
#define LLDP_TLV_PORT         2
#define LLDP_TLV_TTL          3
#define LLDP_TLV_PORT_DESC    4
#define LLDP_TLV_SYS_NAME     5
#define LLDP_TLV_SYS_DESC     6
#define LLDP_TLV_SYS_CAP      7
#define LLDP_TLV_ORG          127

#define LLDP_SUBTYPE_LOCAL    7

static const uint8_t g_lldp_dst[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x0e };

static uint16_t str_len(const char *s)
{
    uint16_t n = 0;
    if (s == 0) {
        return 0;
    }
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static uint16_t put_tlv(uint8_t *buf, uint16_t cap, uint16_t off,
                        uint8_t type, const uint8_t *body, uint16_t body_len)
{
    if ((uint32_t)off + 2 + body_len > cap) {
        return 0;
    }
    pn_put_be16(&buf[off], (uint16_t)(((uint16_t)type << 9) | (body_len & 0x1FFU)));
    if (body_len != 0) {
        uint16_t i;
        for (i = 0; i < body_len; i++) {
            buf[off + 2 + i] = body[i];
        }
    }
    return (uint16_t)(off + 2 + body_len);
}

static pn_status_t build_lldp(pn_master_t *m, uint8_t *frame, uint16_t cap,
                              uint16_t *out_len)
{
    uint8_t body[256];
    uint16_t off = 14;
    uint16_t n;
    uint16_t i;
    const pn_cfg_controller_t *c = m->cfg->controller;

    if (cap < 64) {
        return PN_ERR_NO_RESOURCE;
    }
    for (i = 0; i < 6; i++) {
        frame[i] = g_lldp_dst[i];
    }
    /* 控制器 port-002 的源 MAC 在抓包中为 MAC+2 */
    for (i = 0; i < 6; i++) {
        frame[6 + i] = c->mac.b[i];
    }
    frame[11] = (uint8_t)(frame[11] + 2U);
    pn_put_be16(&frame[12], 0x88CC);

    /* Chassis ID */
    n = str_len(c->station_name);
    if (n > sizeof(body) - 1) {
        return PN_ERR_NO_RESOURCE;
    }
    body[0] = LLDP_SUBTYPE_LOCAL;
    for (i = 0; i < n; i++) {
        body[1 + i] = (uint8_t)c->station_name[i];
    }
    off = put_tlv(frame, cap, off, LLDP_TLV_CHASSIS, body, (uint16_t)(n + 1));
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }

    /* Port ID */
    body[0] = LLDP_SUBTYPE_LOCAL;
    body[1] = 'p'; body[2] = 'o'; body[3] = 'r'; body[4] = 't';
    body[5] = '-'; body[6] = '0'; body[7] = '0'; body[8] = '2';
    off = put_tlv(frame, cap, off, LLDP_TLV_PORT, body, 9);
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }

    /* TTL */
    pn_put_be16(body, 20);
    off = put_tlv(frame, cap, off, LLDP_TLV_TTL, body, 2);
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }

    /* Port Description */
    {
        const char *pd = "EPNL, PROFINET IO Controller, Port 2";
        n = str_len(pd);
        for (i = 0; i < n; i++) {
            body[i] = (uint8_t)pd[i];
        }
        off = put_tlv(frame, cap, off, LLDP_TLV_PORT_DESC, body, n);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* System Description */
    {
        const char *sd = "EPNL, Embedded PROFINET IO Controller, C99 library";
        n = str_len(sd);
        for (i = 0; i < n; i++) {
            body[i] = (uint8_t)sd[i];
        }
        off = put_tlv(frame, cap, off, LLDP_TLV_SYS_DESC, body, n);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* System Capabilities */
    body[0] = 0x00; body[1] = 0x84; body[2] = 0x00; body[3] = 0x84;
    off = put_tlv(frame, cap, off, LLDP_TLV_SYS_CAP, body, 4);
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }

    /* Management Address（IPv4 取自控制器配置，ifIndex 1，OID） */
    {
        uint8_t mgmt[20] = {
            0x05, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
            0x01, 0x08, 0x2b, 0x06, 0x01, 0x04, 0x01, 0x81, 0xc0, 0x6e
        };
        for (i = 0; i < 4; i++) {
            mgmt[2 + i] = c->ip.b[i];
        }
        off = put_tlv(frame, cap, off, 8, mgmt, 20);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* PROFINET measured delay (OUI 00:0e:cf, subtype 1) */
    {
        static const uint8_t delay[24] = {
            0x00, 0x0e, 0xcf, 0x01, 0x00, 0x00, 0x00, 0xd5,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x25,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
        };
        off = put_tlv(frame, cap, off, LLDP_TLV_ORG, delay, 24);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* PROFINET port status (OUI 00:0e:cf, subtype 2) */
    {
        static const uint8_t pstat[8] = {
            0x00, 0x0e, 0xcf, 0x02, 0x00, 0x00, 0x00, 0x00
        };
        off = put_tlv(frame, cap, off, LLDP_TLV_ORG, pstat, 8);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* PROFINET Chassis MAC TLV (OUI 00:0e:cf, subtype 5) */
    body[0] = 0x00; body[1] = 0x0e; body[2] = 0xcf; body[3] = 0x05;
    for (i = 0; i < 6; i++) {
        body[4 + i] = c->mac.b[i];
    }
    off = put_tlv(frame, cap, off, LLDP_TLV_ORG, body, 10);
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }

    /* IEEE 802.3 MAC/PHY and max frame size */
    {
        static const uint8_t phy[9] = {
            0x00, 0x12, 0x0f, 0x01, 0x03, 0x0c, 0x00, 0x00, 0x10
        };
        static const uint8_t mfs[6] = {
            0x00, 0x12, 0x0f, 0x04, 0x05, 0xf2
        };
        off = put_tlv(frame, cap, off, LLDP_TLV_ORG, phy, 9);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
        off = put_tlv(frame, cap, off, LLDP_TLV_ORG, mfs, 6);
        if (off == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    /* End */
    off = put_tlv(frame, cap, off, LLDP_TLV_END, body, 0);
    if (off == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    *out_len = off;
    return PN_OK;
}

static void add_neighbor(pn_master_t *m, const uint8_t *src,
                         const char *station, const char *port,
                         const pn_mac_t *chassis_mac, uint16_t ttl)
{
    uint16_t i;
    pn_lldp_neighbor_t *nb;
    for (i = 0; i < m->lldp_count; i++) {
        nb = &m->lldp[i];
        if (pn_mac_equal(&nb->remote_chassis_mac, chassis_mac) &&
            strcmp(nb->remote_port, port) == 0) {
            break;
        }
    }
    if (i == m->lldp_count) {
        if (m->lldp_count >= PN_MAX_LLDP_NEIGHBORS) {
            return;
        }
        nb = &m->lldp[m->lldp_count++];
        memset(nb, 0, sizeof(*nb));
    }
    for (i = 0; i < 6; i++) {
        nb->local_port_mac.b[i] = src[i];
    }
    nb->local_port = 0;
    nb->remote_chassis_mac = *chassis_mac;
    {
        uint16_t k = 0;
        while (station[k] != '\0' && (uint32_t)(k + 1U) < sizeof(nb->remote_station)) {
            nb->remote_station[k] = station[k];
            k++;
        }
        nb->remote_station[k] = '\0';
    }
    {
        uint16_t k = 0;
        while (port[k] != '\0' && (uint32_t)(k + 1U) < sizeof(nb->remote_port)) {
            nb->remote_port[k] = port[k];
            k++;
        }
        nb->remote_port[k] = '\0';
    }
    nb->ttl_s = ttl;
}

pn_status_t pn_lldp_rx(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    uint16_t off = 14;
    char station[PN_MAX_STATION_NAME];
    char port[PN_MAX_PORT_NAME];
    pn_mac_t chassis_mac;
    uint16_t ttl = 0;
    uint8_t has_station = 0;
    uint8_t has_port = 0;
    uint8_t has_mac = 0;
    uint8_t i;

    if (m == 0 || frame == 0 || len < 16) {
        return PN_ERR_PARAM;
    }
    if (pn_get_be16(&frame[12]) != 0x88CC) {
        return PN_ERR_UNSUPPORTED;
    }
    station[0] = '\0';
    port[0] = '\0';
    memset(&chassis_mac, 0, sizeof(chassis_mac));

    while (off + 2 <= len) {
        uint16_t hdr = pn_get_be16(&frame[off]);
        uint8_t type = (uint8_t)(hdr >> 9);
        uint16_t tl = (uint16_t)(hdr & 0x1FFU);
        uint16_t body = (uint16_t)(off + 2);
        if (type == LLDP_TLV_END) {
            break;
        }
        if ((uint32_t)body + tl > len) {
            return PN_ERR_BOUNDS;
        }
        if (type == LLDP_TLV_CHASSIS && tl >= 2) {
            uint16_t n = (uint16_t)(tl - 1);
            if (n >= sizeof(station)) {
                n = (uint16_t)(sizeof(station) - 1);
            }
            for (i = 0; i < n; i++) {
                station[i] = (char)frame[body + 1 + i];
            }
            station[n] = '\0';
            has_station = 1;
        } else if (type == LLDP_TLV_PORT && tl >= 2) {
            uint16_t n = (uint16_t)(tl - 1);
            if (n >= sizeof(port)) {
                n = (uint16_t)(sizeof(port) - 1);
            }
            for (i = 0; i < n; i++) {
                port[i] = (char)frame[body + 1 + i];
            }
            port[n] = '\0';
            has_port = 1;
        } else if (type == LLDP_TLV_TTL && tl == 2) {
            ttl = pn_get_be16(&frame[body]);
        } else if (type == LLDP_TLV_ORG && tl >= 4 &&
                   frame[body] == 0x00 && frame[body + 1] == 0x0e &&
                   frame[body + 2] == 0xcf && frame[body + 3] == 0x05 &&
                   tl >= 10) {
            for (i = 0; i < 6; i++) {
                chassis_mac.b[i] = frame[body + 4 + i];
            }
            has_mac = 1;
        }
        off = (uint16_t)(body + tl);
    }

    if (!has_station) {
        return PN_ERR_PROTOCOL;
    }
    if (!has_mac) {
        for (i = 0; i < 6; i++) {
            chassis_mac.b[i] = frame[6 + i];
        }
    }
    add_neighbor(m, &frame[6], station, has_port ? port : "", &chassis_mac, ttl);
    return PN_OK;
}

pn_status_t pn_lldp_poll(pn_master_t *m)
{
    uint16_t len = 0;
    pn_status_t st;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    if (m->lldp_next_ms == 0) {
        m->lldp_next_ms = m->now_ms + 5000U;
        return PN_OK;
    }
    if ((int32_t)(m->now_ms - m->lldp_next_ms) < 0) {
        return PN_OK;
    }
    m->lldp_next_ms = m->now_ms + 5000U;
    st = build_lldp(m, m->tx_frame, sizeof(m->tx_frame), &len);
    if (st != PN_OK) {
        return st;
    }
    return m->port->eth_send(m->port->ctx, m->tx_frame, len);
}
