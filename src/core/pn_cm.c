/*
 * 文件职责：
 *   - Connect/Write/Read/Control 请求构建与响应处理；
 *   - AR 状态机：扫描后建链、参数化、PrmEnd、AppReady、运行；
 *   - DCE/RPC Ping/Working 保活响应。
 *
 * 主要数据结构：
 *   - pn_device_rt_t.txn（每设备事务）
 *   - pn_ar_t（运行期 AR）
 *   - 生成的 Write 块模板（pn_cm_templates.c）
 *
 * 修改入口：
 *   - 块布局集中在 build_connect_iocr / build_expected / build_control；
 *   - 状态推进集中在 handle_response 与 cm_poll。
 *
 * 排查清单：
 *   - Connect 的 ARUUID/FrameID/Phase 是否与配置一致；
 *   - 响应块扫描是否找到 0x8101；
 *   - Write 模板 ARUUID 是否全部替换；
 *   - SessionKey 是否每次尝试递增；
 *   - AppReady 是否被正确识别并回应 Done。
 */

#include "epnl/pn_cm.h"
#include "epnl/pn_rpc.h"
#include "epnl/pn_rt.h"
#include "epnl/pn_dcp.h"
#include "pn_cm_templates.h"
#include <string.h>

#define CM_OP_CONNECT   0
#define CM_OP_RELEASE   1
#define CM_OP_READ      2
#define CM_OP_WRITE     3
#define CM_OP_CONTROL   4

#define CM_STEP_CONNECT   0
#define CM_STEP_WRITE     1
#define CM_STEP_PRMEND    2
#define CM_STEP_IM        3
#define CM_STEP_RELEASE   4

#define CM_CONNECT_TIMEOUT_MS 1500U
#define CM_IO_TIMEOUT_MS      1000U
#define CM_RELEASE_TIMEOUT_MS 1000U
#define CM_MAX_CONNECT_RETRY  10U
#define CM_MAX_IO_RETRY       3U
#define CM_MAX_APP_READY_RETRY 3U
#define CM_APP_READY_BLOCK_LEN 28U

static const pn_uuid_t g_iface_device = { {
    0xde, 0xa0, 0x00, 0x01, 0x6c, 0x97, 0x11, 0xd1,
    0x82, 0x71, 0x00, 0xa0, 0x24, 0x42, 0xdf, 0x7d
} };

/* CMInitiatorObjectUUID（控制器对象 UUID，抓包中固定为 0064-010e-002a） */
static const pn_uuid_t g_ctrl_object = { {
    0xde, 0xa0, 0x00, 0x00, 0x6c, 0x97, 0x11, 0xd1,
    0x82, 0x71, 0x00, 0x64, 0x01, 0x0e, 0x00, 0x2a
} };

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

static void emit(pn_master_t *m, pn_event_type_t type, uint16_t dev,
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

static int32_t time_diff(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline);
}

/* 读取响应 NDR 头的前 4 字节：pnio_status。 */
static uint32_t pnio_status(const pn_rpc_view_t *v)
{
    if (v->stub_len < 4U) {
        return 0xFFFFFFFFU;
    }
    return v->big_endian ? pn_get_be32(v->stub) : pn_get_le32(v->stub);
}

static void fail_device(pn_master_t *m, pn_device_rt_t *d, pn_status_t st,
                        uint32_t detail)
{
    if (d->ar_index < PN_MAX_AR) {
        pn_ar_t *ar = &m->ars[d->ar_index];
        if (ar->used) {
            ar->used = 0;
            ar->device_index = 0xFF;
        }
    }
    d->ar_index = 0xFF;
    d->connected = 0;
    d->app_ready = 0;
    d->app_ready_retries = 0;
    d->txn.active = 0;
    d->last_error = st;
    d->state = PN_DEV_ERROR;
    emit(m, PN_EV_ERROR, (uint16_t)(d - m->devices), st, detail);
}

static uint16_t put_block_header(uint8_t *buf, uint16_t off, uint16_t type)
{
    pn_put_be16(&buf[off], type);
    pn_put_be16(&buf[off + 2], 0);
    buf[off + 4] = 1;
    buf[off + 5] = 0;
    return (uint16_t)(off + 6);
}

static void close_block(uint8_t *buf, uint16_t start, uint16_t end)
{
    pn_put_be16(&buf[start + 2], (uint16_t)(end - start - 4));
}

static uint8_t submodule_props(const pn_cfg_submodule_t *s)
{
    uint8_t p = 0;
    if (s->input_len > 0) {
        p = (uint8_t)(p | 0x01U);
    }
    if (s->output_len > 0) {
        p = (uint8_t)(p | 0x02U);
    }
    return p;
}

static uint16_t build_ar_block(pn_master_t *m, pn_device_rt_t *d, uint8_t *buf,
                               uint16_t off)
{
    const pn_cfg_device_t *c = d->cfg;
    uint16_t start = off;
    uint16_t name_len = str_len(m->cfg->controller->station_name);
    uint16_t i;
    uint16_t timeout_factor = (c->profile_id == PN_CFG_PROFILE_V90) ? 200U : 600U;

    off = put_block_header(buf, off, 0x0101);
    pn_put_be16(&buf[off], 0x0001); /* ARType */
    off = (uint16_t)(off + 2);
    for (i = 0; i < 16; i++) {
        buf[off + i] = c->ar_uuid.b[i];
    }
    off = (uint16_t)(off + 16);
    pn_put_be16(&buf[off], d->session_key);
    off = (uint16_t)(off + 2);
    for (i = 0; i < 6; i++) {
        buf[off + i] = m->cfg->controller->mac.b[i];
    }
    off = (uint16_t)(off + 6);
    for (i = 0; i < 16; i++) {
        buf[off + i] = g_ctrl_object.b[i];
    }
    off = (uint16_t)(off + 16);
    pn_put_be32(&buf[off], c->ar_properties);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], timeout_factor);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0x8892);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], name_len);
    off = (uint16_t)(off + 2);
    for (i = 0; i < name_len; i++) {
        buf[off + i] = (uint8_t)m->cfg->controller->station_name[i];
    }
    off = (uint16_t)(off + name_len);
    close_block(buf, start, off);
    return off;
}

static uint16_t api_count(const pn_cfg_cr_t *cr)
{
    uint16_t i;
    uint16_t j;
    uint16_t n = 0;
    for (i = 0; i < cr->entry_count; i++) {
        uint8_t seen = 0;
        for (j = 0; j < i; j++) {
            if (cr->entries[j].api == cr->entries[i].api) {
                seen = 1;
                break;
            }
        }
        if (!seen) {
            n++;
        }
    }
    return n;
}

static uint16_t count_api(const pn_cfg_cr_t *cr, uint16_t api, uint8_t kind)
{
    uint16_t i;
    uint16_t n = 0;
    for (i = 0; i < cr->entry_count; i++) {
        if (cr->entries[i].api == api && cr->entries[i].kind == kind) {
            n++;
        }
    }
    return n;
}

static uint16_t build_iocr_block(pn_master_t *m, pn_device_rt_t *d,
                                 uint8_t input, uint8_t *buf, uint16_t off)
{
    const pn_cfg_device_t *c = d->cfg;
    const pn_cfg_cr_t *cr = input ? &c->input_cr : &c->output_cr;
    uint16_t start = off;
    uint16_t i;
    uint16_t j;
    (void)m;

    off = put_block_header(buf, off, 0x0102);
    pn_put_be16(&buf[off], input ? 0x0001 : 0x0002);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], input ? 0x0001 : 0x0002);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0x8892);
    off = (uint16_t)(off + 2);
    pn_put_be32(&buf[off], 0x00000002UL);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], cr->len);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], input ? c->input_frame_id : 0xFFFF);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], c->send_clock);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], c->reduction_ratio);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], c->phase);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be32(&buf[off], 0xFFFFFFFFUL);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], c->watchdog_factor);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], c->data_hold_factor);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0xC000);
    off = (uint16_t)(off + 2);
    for (i = 0; i < 6; i++) {
        buf[off + i] = 0;
    }
    off = (uint16_t)(off + 6);
    pn_put_be16(&buf[off], api_count(cr));
    off = (uint16_t)(off + 2);

    for (i = 0; i < cr->entry_count; i++) {
        uint16_t api = cr->entries[i].api;
        uint8_t seen = 0;
        for (j = 0; j < i; j++) {
            if (cr->entries[j].api == api) {
                seen = 1;
                break;
            }
        }
        if (seen) {
            continue;
        }
        pn_put_be32(&buf[off], api);
        off = (uint16_t)(off + 4);
        pn_put_be16(&buf[off], count_api(cr, api, 0));
        off = (uint16_t)(off + 2);
        {
            uint16_t k;
            for (k = 0; k < cr->entry_count; k++) {
                if (cr->entries[k].api != api || cr->entries[k].kind != 0) {
                    continue;
                }
                pn_put_be16(&buf[off], cr->entries[k].slot);
                pn_put_be16(&buf[off + 2], cr->entries[k].subslot);
                pn_put_be16(&buf[off + 4], cr->entries[k].offset);
                off = (uint16_t)(off + 6);
            }
        }
        pn_put_be16(&buf[off], count_api(cr, api, 1));
        off = (uint16_t)(off + 2);
        {
            uint16_t k;
            for (k = 0; k < cr->entry_count; k++) {
                if (cr->entries[k].api != api || cr->entries[k].kind != 1) {
                    continue;
                }
                pn_put_be16(&buf[off], cr->entries[k].slot);
                pn_put_be16(&buf[off + 2], cr->entries[k].subslot);
                pn_put_be16(&buf[off + 4], cr->entries[k].offset);
                off = (uint16_t)(off + 6);
            }
        }
    }
    close_block(buf, start, off);
    return off;
}

static uint16_t build_expected_block(const pn_cfg_module_t *mod, uint8_t *buf,
                                     uint16_t off)
{
    uint16_t start = off;
    uint16_t i;
    off = put_block_header(buf, off, 0x0104);
    pn_put_be16(&buf[off], 1);
    off = (uint16_t)(off + 2);
    pn_put_be32(&buf[off], mod->api);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], mod->slot);
    off = (uint16_t)(off + 2);
    pn_put_be32(&buf[off], mod->module_ident);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], mod->submodule_count);
    off = (uint16_t)(off + 2);
    for (i = 0; i < mod->submodule_count; i++) {
        const pn_cfg_submodule_t *s = &mod->submodules[i];
        pn_put_be16(&buf[off], s->subslot);
        off = (uint16_t)(off + 2);
        pn_put_be32(&buf[off], s->submodule_ident);
        off = (uint16_t)(off + 4);
        pn_put_be16(&buf[off], submodule_props(s));
        off = (uint16_t)(off + 2);
        if (!(s->output_len > 0 && s->input_len == 0)) {
            pn_put_be16(&buf[off], 0x0001); /* Input */
            pn_put_be16(&buf[off + 2], s->input_len);
            buf[off + 4] = 1;
            buf[off + 5] = 1;
            off = (uint16_t)(off + 6);
        }
        if (s->output_len > 0) {
            pn_put_be16(&buf[off], 0x0002); /* Output */
            pn_put_be16(&buf[off + 2], s->output_len);
            buf[off + 4] = 1;
            buf[off + 5] = 1;
            off = (uint16_t)(off + 6);
        }
    }
    close_block(buf, start, off);
    return off;
}

static uint16_t build_alarm_block(pn_device_rt_t *d, uint8_t *buf, uint16_t off)
{
    uint16_t start = off;
    off = put_block_header(buf, off, 0x0103);
    pn_put_be16(&buf[off], 0x0001);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0x8892);
    off = (uint16_t)(off + 2);
    pn_put_be32(&buf[off], 0);
    off = (uint16_t)(off + 4);
    pn_put_be16(&buf[off], 1);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 3);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], d->cfg->alarm_local_ref);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], d->cfg->alarm_max_len);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0xC000);
    off = (uint16_t)(off + 2);
    pn_put_be16(&buf[off], 0xA000);
    off = (uint16_t)(off + 2);
    close_block(buf, start, off);
    return off;
}

static pn_status_t send_rpc(pn_master_t *m, pn_device_rt_t *d, uint8_t opnum,
                            const uint8_t *blocks, uint16_t block_len,
                            uint32_t timeout_ms)
{
    pn_uuid_t obj;
    pn_uuid_t act;
    uint16_t len = 0;
    pn_status_t st;
    const pn_cfg_device_t *c = d->cfg;

    d->txn.seq++;
    pn_rpc_make_object_uuid(&obj, c->vendor_id, c->device_id,
                            (uint8_t)(c->profile_id == PN_CFG_PROFILE_V90 ? 0 : 1));
    pn_rpc_make_activity_uuid(&act, &c->ar_uuid, &m->cfg->controller->mac,
                              d->txn.seq);
    st = pn_rpc_build_request(d->txn.tx, sizeof(d->txn.tx), opnum,
                              d->txn.seq, &obj, &g_iface_device, &act,
                              blocks, block_len, &len);
    if (st != PN_OK) {
        return st;
    }
    d->txn.tx_len = len;
    d->txn.opnum = opnum;
    d->txn.active = 1;
    d->txn.deadline_ms = m->now_ms + timeout_ms;
    st = m->port->udp_send(m->port->ctx, &m->udp_client, &d->ip,
                           PN_RPC_SERVER_PORT, d->txn.tx, d->txn.tx_len);
    if (st != PN_OK) {
        d->txn.active = 0;
    }
    return st;
}

static pn_status_t send_connect(pn_master_t *m, uint16_t dev_idx)
{
    pn_device_rt_t *d = &m->devices[dev_idx];
    uint8_t blocks[1200];
    uint16_t off = 0;
    uint8_t i;

    d->session_key++;
    off = build_ar_block(m, d, blocks, off);
    off = build_iocr_block(m, d, 1, blocks, off);
    off = build_iocr_block(m, d, 0, blocks, off);
    for (i = 0; i < d->cfg->module_count; i++) {
        off = build_expected_block(&d->cfg->modules[i], blocks, off);
    }
    off = build_alarm_block(d, blocks, off);
    d->state = PN_DEV_CONNECTING;
    d->txn.step = CM_STEP_CONNECT;
    {
        pn_status_t st = send_rpc(m, d, CM_OP_CONNECT, blocks, off,
                                  CM_CONNECT_TIMEOUT_MS);
        if (st != PN_OK) {
            d->state = PN_DEV_ERROR;
            d->last_error = st;
        }
        return st;
    }
}

static void close_block_pad(uint8_t *buf, uint16_t start, uint16_t end)
{
    close_block(buf, start, end);
}

static pn_status_t send_prmend(pn_master_t *m, pn_device_rt_t *d)
{
    uint8_t block[32];
    uint16_t off = 0;
    pn_ar_t *ar = (d->ar_index < PN_MAX_AR) ? &m->ars[d->ar_index] : 0;

    off = put_block_header(block, off, 0x0110);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    memcpy(&block[off], ar != 0 ? ar->uuid.b : d->cfg->ar_uuid.b, 16);
    off = (uint16_t)(off + 16);
    pn_put_be16(&block[off], d->session_key);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0x0001);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    close_block_pad(block, 0, off);
    d->state = PN_DEV_PRM_END;
    d->txn.step = CM_STEP_PRMEND;
    {
        pn_status_t st = send_rpc(m, d, CM_OP_CONTROL, block, off,
                                  CM_IO_TIMEOUT_MS);
        if (st != PN_OK) {
            d->state = PN_DEV_ERROR;
            d->last_error = st;
        }
        return st;
    }
}

static void finish_release(pn_master_t *m, pn_device_rt_t *d, pn_status_t st)
{
    if (d->ar_index < PN_MAX_AR) {
        pn_ar_t *ar = &m->ars[d->ar_index];
        if (ar->used) {
            ar->used = 0;
            ar->device_index = 0xFF;
        }
    }
    d->ar_index = 0xFF;
    d->connected = 0;
    d->app_ready = 0;
    d->app_ready_retries = 0;
    d->release_sent = 0;
    d->txn.active = 0;
    d->txn.retries = 0;
    d->state = (st == PN_OK) ? PN_DEV_RELEASED : PN_DEV_ERROR;
    if (st != PN_OK) {
        d->last_error = st;
    }
    emit(m, PN_EV_DEVICE_STATE, (uint16_t)(d - m->devices),
         (st == PN_OK) ? PN_OK : st, (uint32_t)d->state);
}

static pn_status_t send_release(pn_master_t *m, pn_device_rt_t *d)
{
    uint8_t block[32];
    uint16_t off = 0;
    pn_ar_t *ar = (d->ar_index < PN_MAX_AR) ? &m->ars[d->ar_index] : 0;

    if (ar == 0 || !ar->used) {
        return PN_ERR_STATE;
    }
    off = put_block_header(block, off, 0x0114U);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    memcpy(&block[off], ar->uuid.b, 16);
    off = (uint16_t)(off + 16);
    pn_put_be16(&block[off], ar->session_key);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0); /* AlarmSequenceNumber */
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0x0004U); /* ControlCommand: Release */
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0); /* ControlBlockProperties */
    off = (uint16_t)(off + 2);
    close_block_pad(block, 0, off);
    d->state = PN_DEV_STOPPING;
    d->txn.step = CM_STEP_RELEASE;
    d->txn.retries = 0;
    d->release_sent = 1;
    d->release_deadline_ms = m->now_ms + CM_RELEASE_TIMEOUT_MS;
    return send_rpc(m, d, CM_OP_RELEASE, block, off, CM_RELEASE_TIMEOUT_MS);
}

pn_status_t pn_cm_release(pn_master_t *m, uint16_t dev_idx)
{
    pn_device_rt_t *d;
    pn_status_t st;

    if (m == 0 || dev_idx >= m->device_count) {
        return PN_ERR_PARAM;
    }
    d = &m->devices[dev_idx];
    if (d->txn.active) {
        return PN_ERR_STATE;
    }
    if (d->ar_index >= PN_MAX_AR || !m->ars[d->ar_index].used) {
        finish_release(m, d, PN_OK);
        return PN_OK;
    }
    st = send_release(m, d);
    if (st != PN_OK) {
        finish_release(m, d, st);
    }
    return st;
}

void pn_cm_abort_ar(pn_master_t *m, uint16_t dev_idx)
{
    pn_device_rt_t *d;

    if (m == 0 || dev_idx >= m->device_count) {
        return;
    }
    d = &m->devices[dev_idx];
    if (d->ar_index >= PN_MAX_AR || !m->ars[d->ar_index].used) {
        return;
    }
    finish_release(m, d, PN_ERR_PROTOCOL);
}

static const pn_cm_template_t *write_template(uint8_t profile, uint8_t idx,
                                              uint8_t *count)
{
    switch (profile) {
    case PN_CFG_PROFILE_V90:
        *count = 1;
        return (idx == 0) ? &g_pn_cm_write_v90 : 0;
    case PN_CFG_PROFILE_SICK:
        *count = 2;
        if (idx == 0) {
            return &g_pn_cm_write_sick1;
        }
        return (idx == 1) ? &g_pn_cm_write_sick2 : 0;
    case PN_CFG_PROFILE_ET200_CC:
        *count = 1;
        return (idx == 0) ? &g_pn_cm_write_et200_cc : 0;
    case PN_CFG_PROFILE_ET200_TB:
        *count = 1;
        return (idx == 0) ? &g_pn_cm_write_et200_tb : 0;
    default:
        *count = 0;
        return 0;
    }
}

static void patch_uuid(uint8_t *buf, uint16_t len, const pn_uuid_t *orig,
                       const pn_uuid_t *repl)
{
    uint16_t i;
    if (len < 16) {
        return;
    }
    for (i = 0; (uint16_t)(i + 16) <= len; i++) {
        if (memcmp(&buf[i], orig->b, 16) == 0) {
            memcpy(&buf[i], repl->b, 16);
            i = (uint16_t)(i + 15);
        }
    }
}

static pn_status_t send_next_write(pn_master_t *m, pn_device_rt_t *d)
{
    uint8_t count = 0;
    const pn_cm_template_t *t = write_template(d->cfg->profile_id,
                                               d->write_index, &count);
    uint8_t blocks[PN_MAX_TXN_BYTES];
    pn_ar_t *ar = (d->ar_index < PN_MAX_AR) ? &m->ars[d->ar_index] : 0;

    if (t == 0) {
        d->txn.retries = 0;
        d->app_ready_retries = 0;
        return send_prmend(m, d);
    }
    if (t->len > sizeof(blocks)) {
        return PN_ERR_NO_RESOURCE;
    }
    memcpy(blocks, t->blocks, t->len);
    patch_uuid(blocks, t->len, &t->orig_uuid,
               ar != 0 ? &ar->uuid : &d->cfg->ar_uuid);
    d->state = PN_DEV_PARAMETERIZING;
    d->txn.step = CM_STEP_WRITE;
    d->txn.retries = 0;
    {
        pn_status_t st = send_rpc(m, d, CM_OP_WRITE, blocks, t->len,
                                  CM_IO_TIMEOUT_MS);
        if (st != PN_OK) {
            d->state = PN_DEV_ERROR;
            d->last_error = st;
        }
        return st;
    }
}

static pn_status_t send_im_read(pn_master_t *m, pn_device_rt_t *d,
                                uint16_t record_index)
{
    uint8_t block[64];
    uint16_t off = 0;
    pn_ar_t *ar = (d->ar_index < PN_MAX_AR) ? &m->ars[d->ar_index] : 0;

    off = put_block_header(block, off, 0x0009);
    pn_put_be16(&block[off], (uint16_t)(d->im_index + 1));
    off = (uint16_t)(off + 2);
    memcpy(&block[off], ar != 0 ? ar->uuid.b : d->cfg->ar_uuid.b, 16);
    off = (uint16_t)(off + 16);
    pn_put_be32(&block[off], 0);
    off = (uint16_t)(off + 4);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 1);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&block[off], record_index);
    off = (uint16_t)(off + 2);
    pn_put_be32(&block[off], PN_MAX_ALARM_DATA);
    off = (uint16_t)(off + 4);
    {
        uint16_t i;
        for (i = 0; i < 24; i++) {
            block[off + i] = 0;
        }
        off = (uint16_t)(off + 24);
    }
    close_block_pad(block, 0, off);
    d->txn.step = CM_STEP_IM;
    d->txn.retries = 0;
    {
        pn_status_t st = send_rpc(m, d, CM_OP_READ, block, off,
                                  CM_IO_TIMEOUT_MS);
        if (st != PN_OK) {
            d->txn.active = 0;
        }
        return st;
    }
}

static uint16_t find_block(const uint8_t *p, uint16_t len, uint16_t type,
                           uint16_t *out_len)
{
    uint16_t off;
    for (off = 0; (uint16_t)(off + 4) <= len; off++) {
        uint16_t t = pn_get_be16(&p[off]);
        uint16_t l = pn_get_be16(&p[off + 2]);
        if (t == type && l >= 4 && (uint32_t)off + 4 + l <= len) {
            *out_len = l;
            return off;
        }
    }
    return 0xFFFFU;
}

static void start_ar(pn_master_t *m, pn_device_rt_t *d, uint16_t session)
{
    uint16_t i;
    pn_ar_t *ar = 0;
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        if (!m->ars[i].used) {
            ar = &m->ars[i];
            break;
        }
    }
    if (ar == 0) {
        d->last_error = PN_ERR_NO_RESOURCE;
        d->state = PN_DEV_ERROR;
        return;
    }
    memset(ar, 0, sizeof(*ar));
    ar->used = 1;
    ar->device_index = (uint8_t)(d - m->devices);
    ar->phase = 4;
    ar->uuid = d->cfg->ar_uuid;
    ar->session_key = session;
    ar->provider_run = m->provider_run;
    d->ar_index = (uint8_t)(ar - m->ars);
    d->connected = 1;
    d->state = PN_DEV_CONNECTED;
    pn_rt_init_ar(m, ar);
}

static void handle_connect_reject(pn_master_t *m, pn_device_rt_t *d)
{
    if (d->txn.retries < CM_MAX_CONNECT_RETRY) {
        d->txn.retries++;
        d->last_error = PN_ERR_PROTOCOL;
        d->state = PN_DEV_IDENTIFIED;
        d->retry_at = m->now_ms + CM_CONNECT_TIMEOUT_MS;
        emit(m, PN_EV_ERROR, (uint16_t)(d - m->devices), PN_ERR_PROTOCOL, 1);
    } else {
        fail_device(m, d, PN_ERR_PROTOCOL, 2);
    }
}

static void handle_connect_response(pn_master_t *m, pn_device_rt_t *d,
                                    const uint8_t *stub, uint16_t stub_len)
{
    uint16_t blen = 0;
    uint16_t b = find_block(stub, stub_len, 0x8101, &blen);
    uint16_t session;
    if (b == 0xFFFFU) {
        /* 无 ARBlockRes：视为设备拒绝。 */
        handle_connect_reject(m, d);
        return;
    }
    session = pn_get_be16(&stub[b + 24]);
    d->session_key = session;
    d->txn.retries = 0;
    start_ar(m, d, session);
    if (d->ar_index >= PN_MAX_AR) {
        return;
    }
    {
        pn_ar_t *ar = &m->ars[d->ar_index];
        uint16_t off = b;
        uint16_t total = stub_len;
        while ((uint16_t)(off + 4) <= total) {
            uint16_t type = pn_get_be16(&stub[off]);
            uint16_t len = pn_get_be16(&stub[off + 2]);
            if (len < 4 || (uint32_t)off + 4 + len > total) {
                break;
            }
            if (type == 0x8102 && len >= 8) {
                uint16_t crt = pn_get_be16(&stub[off + 6]);
                uint16_t fid = pn_get_be16(&stub[off + 10]);
                if (crt == 1) {
                    ar->input_frame_id = fid;
                } else if (crt == 2) {
                    ar->output_frame_id = fid;
                }
            } else if (type == 0x8104) {
                ar->module_diff = 1;
                d->module_diff = 1;
            }
            off = (uint16_t)(off + 4 + len);
        }
    }
    d->write_index = 0;
    (void)send_next_write(m, d);
}

static pn_status_t handle_app_ready(pn_master_t *m, pn_device_rt_t *d,
                                    const uint8_t *stub, uint16_t stub_len,
                                    const pn_ipv4_t *src, uint16_t src_port,
                                    const pn_rpc_view_t *view)
{
    uint8_t blocks[32];
    uint16_t off = 0;
    uint16_t rlen = 0;
    uint8_t out[256];
    uint16_t blen = 0;
    uint16_t b = find_block(stub, stub_len, 0x0112, &blen);

    if (b == 0xFFFFU || blen < CM_APP_READY_BLOCK_LEN) {
        return PN_ERR_BOUNDS;
    }
    if (pn_get_be16(&stub[b + 24]) != d->session_key) {
        return PN_ERR_PROTOCOL;
    }
    off = put_block_header(blocks, off, 0x8112);
    pn_put_be16(&blocks[off], 0);
    off = (uint16_t)(off + 2);
    memcpy(&blocks[off], &stub[b + 8], 16);
    off = (uint16_t)(off + 16);
    pn_put_be16(&blocks[off], pn_get_be16(&stub[b + 24]));
    off = (uint16_t)(off + 2);
    pn_put_be16(&blocks[off], 0);
    off = (uint16_t)(off + 2);
    pn_put_be16(&blocks[off], 0x0008);
    off = (uint16_t)(off + 2);
    pn_put_be16(&blocks[off], 0);
    off = (uint16_t)(off + 2);
    close_block_pad(blocks, 0, off);

    if (pn_rpc_build_request(out, sizeof(out), CM_OP_CONTROL, view->seq,
                             &view->object_uuid, &view->iface_uuid,
                             &view->activity_uuid, blocks, off, &rlen) != PN_OK) {
        return PN_ERR_NO_RESOURCE;
    }
    out[1] = PN_RPC_PTYPE_RESPONSE;
    out[2] = 0x0A;
    /* 响应 NDR 首字段为 pnio_status，成功时必须为 0。 */
    out[PN_RPC_HDR_LEN + 0] = 0;
    out[PN_RPC_HDR_LEN + 1] = 0;
    out[PN_RPC_HDR_LEN + 2] = 0;
    out[PN_RPC_HDR_LEN + 3] = 0;
    (void)d;
    return m->port->udp_send(m->port->ctx, &m->udp_client, src, src_port,
                             out, rlen);
}

static void handle_ping(pn_master_t *m, const pn_rpc_view_t *v,
                        const pn_ipv4_t *src, uint16_t src_port)
{
    uint8_t out[PN_RPC_HDR_LEN];
    uint16_t len = 0;
    if (pn_rpc_build_simple(out, sizeof(out), PN_RPC_PTYPE_WORKING, 0,
                            v->seq, &v->object_uuid, &v->iface_uuid,
                            &v->activity_uuid, &len) == PN_OK) {
        (void)m->port->udp_send(m->port->ctx, &m->udp_client, src, src_port,
                                out, len);
    }
}

pn_status_t pn_cm_rx(pn_master_t *m, const pn_ipv4_t *src, uint16_t src_port,
                     const uint8_t *buf, uint16_t len)
{
    pn_rpc_view_t v;
    pn_device_rt_t *d = 0;
    uint16_t i;
    pn_status_t st;

    if (m == 0 || src == 0 || buf == 0) {
        return PN_ERR_PARAM;
    }
    st = pn_rpc_parse(buf, len, &v);
    if (st != PN_OK) {
        return st;
    }
    for (i = 0; i < m->device_count; i++) {
        if (pn_ip_equal(&m->devices[i].ip, src)) {
            d = &m->devices[i];
            break;
        }
    }
    if (d == 0) {
        return PN_ERR_PROTOCOL;
    }

    if (v.ptype == PN_RPC_PTYPE_PING) {
        handle_ping(m, &v, src, src_port);
        return PN_OK;
    }
    if (v.ptype == PN_RPC_PTYPE_WORKING || v.ptype == PN_RPC_PTYPE_FACK) {
        return PN_OK;
    }
    if (v.ptype == PN_RPC_PTYPE_REQUEST) {
        uint16_t ablen = 0;
        if (!m->started || d->state == PN_DEV_STOPPING) {
            return PN_OK; /* stop 之后不再接受 ApplicationReady */
        }
        if (v.opnum == CM_OP_CONTROL &&
            find_block(v.stub, v.stub_len, 0x0112, &ablen) != 0xFFFFU) {
            pn_status_t ast = PN_ERR_STATE;
            uint8_t was_run = (uint8_t)(d->state == PN_DEV_RUN ? 1U : 0U);
            if (d->state == PN_DEV_WAIT_APP_READY ||
                d->state == PN_DEV_PRM_END ||
                d->state == PN_DEV_RUN) {
                ast = handle_app_ready(m, d, v.stub, v.stub_len, src,
                                       src_port, &v);
            }
            if (ast == PN_OK) {
                if (was_run == 0U) {
                    pn_ar_t *ar = (d->ar_index < PN_MAX_AR)
                                  ? &m->ars[d->ar_index] : 0;
                    if (ar != 0) {
                        ar->app_ready = 1;
                    }
                    d->app_ready = 1;
                    d->state = PN_DEV_RUN;
                    emit(m, PN_EV_DEVICE_STATE, (uint16_t)(d - m->devices),
                         PN_OK, (uint32_t)PN_DEV_RUN);
                }
            } else {
                d->app_ready_deadline =
                    m->now_ms + d->cfg->app_ready_timeout_ms;
                emit(m, PN_EV_ERROR, (uint16_t)(d - m->devices), ast, 5);
            }
            (void)ablen;
        }
        return PN_OK;
    }
    if (v.ptype != PN_RPC_PTYPE_RESPONSE) {
        return PN_ERR_UNSUPPORTED;
    }
    if (!d->txn.active) {
        return PN_ERR_STATE;
    }
    if (v.opnum != d->txn.opnum) {
        return PN_ERR_PROTOCOL;
    }
    /* 丢弃迟到/重复的响应。 */
    if ((uint32_t)v.seq != (uint32_t)d->txn.seq) {
        return PN_OK;
    }
    /* stop 之后，在途的 Connect/Write/Control 响应不得继续推进 AR 建立。 */
    if (d->state == PN_DEV_STOPPING && d->txn.opnum != CM_OP_RELEASE) {
        d->txn.active = 0;
        return PN_OK;
    }
    d->txn.rx_len = v.stub_len;
    if (v.stub_len <= sizeof(d->txn.rx)) {
        memcpy(d->txn.rx, v.stub, v.stub_len);
    }
    d->txn.active = 0;

    {
        uint32_t pst = pnio_status(&v);

        if (d->txn.opnum == CM_OP_RELEASE) {
            uint16_t rbl = 0;
            uint16_t rb = 0xFFFFU;
            if (v.stub_len >= 20) {
                rb = find_block(&v.stub[20], (uint16_t)(v.stub_len - 20),
                                0x8114U, &rbl);
            }
            if (pst == 0 && rb != 0xFFFFU && rbl >= 28U) {
                finish_release(m, d, PN_OK);
            } else {
                emit(m, PN_EV_ERROR, (uint16_t)(d - m->devices),
                     PN_ERR_PROTOCOL, 6);
                finish_release(m, d, PN_ERR_PROTOCOL);
            }
            return PN_OK;
        }

        if (d->txn.opnum == CM_OP_CONNECT) {
            if (pst != 0) {
                handle_connect_reject(m, d);
            } else {
                handle_connect_response(m, d, v.stub, v.stub_len);
            }
            return PN_OK;
        }
        if (d->txn.opnum == CM_OP_WRITE) {
            uint16_t wbl = 0;
            if (pst != 0 ||
                find_block(v.stub, v.stub_len, 0x8008, &wbl) == 0xFFFFU) {
                fail_device(m, d, PN_ERR_PROTOCOL, 7);
                return PN_OK;
            }
            d->write_index++;
            {
                uint8_t count = 0;
                (void)write_template(d->cfg->profile_id, d->write_index,
                                     &count);
                if (d->write_index >= count) {
                    d->txn.retries = 0;
                    d->app_ready_retries = 0;
                    (void)send_prmend(m, d);
                } else {
                    (void)send_next_write(m, d);
                }
            }
            return PN_OK;
        }
        if (d->txn.opnum == CM_OP_CONTROL) {
            uint16_t cblen = 0;
            if (pst != 0 ||
                find_block(v.stub, v.stub_len, 0x8110, &cblen) == 0xFFFFU) {
                fail_device(m, d, PN_ERR_PROTOCOL, 8);
                return PN_OK;
            }
            if (!d->app_ready) {
                d->state = PN_DEV_WAIT_APP_READY;
                d->app_ready_deadline =
                    m->now_ms + d->cfg->app_ready_timeout_ms;
            }
            return PN_OK;
        }
        if (d->txn.opnum == CM_OP_READ) {
            /* 简化解析：在响应块中寻找 0x8009，并从块尾读取记录数据 */
            uint16_t bl = 0;
            uint16_t b = find_block(v.stub, v.stub_len, 0x8009, &bl);
            if (pst != 0 || b == 0xFFFFU) {
                /* I&M 读取失败不应终止已经运行的 AR。 */
                emit(m, PN_EV_ERROR, (uint16_t)(d - m->devices),
                     PN_ERR_PROTOCOL, 9);
                return PN_OK;
            }
            {
                uint16_t hdr = (uint16_t)(b + 64);
                if (hdr < v.stub_len) {
                    uint16_t n = (uint16_t)(v.stub_len - hdr);
                    uint16_t slot = (uint16_t)(d->im_index & 3U);
                    if (n > PN_MAX_ALARM_DATA) {
                        n = PN_MAX_ALARM_DATA;
                    }
                    memcpy(d->im[slot].data, &v.stub[hdr], n);
                    d->im[slot].len = n;
                    d->im[slot].valid = 1;
                    d->im[slot].index = d->txn.seq;
                    d->im_mask = (uint8_t)(d->im_mask | (1U << slot));
                }
            }
            d->im_index++;
            if (d->im_index >= 4) {
                d->state = PN_DEV_RUN;
            }
            return PN_OK;
        }
    }
    return PN_OK;
}

pn_status_t pn_cm_read_im(pn_master_t *m, uint16_t dev_idx,
                          uint16_t record_index)
{
    pn_device_rt_t *d;
    if (m == 0 || dev_idx >= m->device_count) {
        return PN_ERR_PARAM;
    }
    if (record_index < 0xAFF0U || record_index > 0xAFF3U) {
        return PN_ERR_PARAM;
    }
    d = &m->devices[dev_idx];
    if (d->state != PN_DEV_RUN || d->txn.active) {
        return PN_ERR_STATE;
    }
    d->im_index = (uint8_t)(record_index - 0xAFF0U);
    return send_im_read(m, d, record_index);
}

pn_status_t pn_cm_poll(pn_master_t *m)
{
    uint16_t i;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    for (i = 0; i < m->device_count; i++) {
        pn_device_rt_t *d = &m->devices[i];

        /* stop 流程：发送一次 Release；没有 AR 时直接结束。 */
        if (d->state == PN_DEV_STOPPING && !d->release_sent &&
            !d->txn.active) {
            if (d->ar_index < PN_MAX_AR && m->ars[d->ar_index].used &&
                m->ars[d->ar_index].device_index < m->device_count) {
                /* 先让 pn_rt_poll 发一帧 ProviderRun=0，再发 Release。 */
                if (m->ars[d->ar_index].stop_sent) {
                    (void)send_release(m, d);
                }
            } else {
                finish_release(m, d, PN_OK);
            }
        }
        if (d->state == PN_DEV_STOPPING && d->release_sent &&
            !d->txn.active &&
            time_diff(m->now_ms, d->release_deadline_ms) >= 0) {
            finish_release(m, d, PN_ERR_TIMEOUT);
        }

        if (d->state == PN_DEV_IDENTIFIED && !d->connected &&
            !d->txn.active && time_diff(m->now_ms, d->retry_at) >= 0) {
            (void)send_connect(m, i);
        }
        if (d->txn.active && time_diff(m->now_ms, d->txn.deadline_ms) >= 0) {
            if (d->txn.opnum == CM_OP_CONNECT) {
                if (d->txn.retries < CM_MAX_CONNECT_RETRY) {
                    d->txn.retries++;
                    (void)send_connect(m, i);
                } else {
                    fail_device(m, d, PN_ERR_TIMEOUT, 2);
                }
            } else if (d->txn.opnum == CM_OP_RELEASE) {
                d->txn.active = 0;
                finish_release(m, d, PN_ERR_TIMEOUT);
            } else if (d->txn.retries < CM_MAX_IO_RETRY) {
                d->txn.retries++;
                d->txn.deadline_ms = m->now_ms + CM_IO_TIMEOUT_MS;
                (void)m->port->udp_send(m->port->ctx, &m->udp_client, &d->ip,
                                        PN_RPC_SERVER_PORT, d->txn.tx,
                                        d->txn.tx_len);
            } else {
                d->txn.active = 0;
                if (d->txn.opnum == CM_OP_READ) {
                    /* I&M 读取超时不影响已建立的 AR。 */
                    emit(m, PN_EV_ERROR, i, PN_ERR_TIMEOUT, 3);
                } else {
                    fail_device(m, d, PN_ERR_TIMEOUT, 3);
                }
            }
        }
        if (d->state == PN_DEV_WAIT_APP_READY &&
            time_diff(m->now_ms, d->app_ready_deadline) >= 0) {
            if (d->app_ready_retries < CM_MAX_APP_READY_RETRY) {
                d->app_ready_retries++;
                d->app_ready_deadline =
                    m->now_ms + d->cfg->app_ready_timeout_ms;
                (void)send_prmend(m, d);
            } else {
                fail_device(m, d, PN_ERR_TIMEOUT, 4);
            }
        }
    }
    return PN_OK;
}
