/*
 * 文件职责：
 *   - 主站初始化、主循环、设备表与事件分发；
 *   - 编排 DCP 扫描与后续 AR 流程。
 *
 * 主要数据结构：
 *   - pn_master_t（静态池）
 *   - pn_device_rt_t / pn_ar_t
 *
 * 修改入口：
 *   - 新增协议模块时在 pn_master_poll 中挂接；
 *   - 状态推进集中在 drive_devices。
 *
 * 排查清单：
 *   - 端口 UDP 打开是否成功；
 *   - 设备数量是否超过编译期容量；
 *   - 接收队列是否被及时清空；
 *   - 状态机是否卡在 DCP/Connect 重试。
 */

#include "epnl/pn_master.h"
#include "epnl/pn_dcp.h"
#include "epnl/pn_cm.h"
#include "epnl/pn_rt.h"
#include "epnl/pn_alarm.h"
#include "epnl/pn_lldp.h"
#include "epnl/pn_snmp.h"
#include <string.h>

static void copy_mac(pn_mac_t *d, const pn_mac_t *s)
{
    uint8_t i;
    for (i = 0; i < 6; i++) {
        d->b[i] = s->b[i];
    }
}

static void copy_ip(pn_ipv4_t *d, const pn_ipv4_t *s)
{
    uint8_t i;
    for (i = 0; i < 4; i++) {
        d->b[i] = s->b[i];
    }
}

static void copy_name(char *d, uint16_t cap, const char *s)
{
    uint16_t i = 0;
    if (d == 0 || cap == 0) {
        return;
    }
    if (s != 0) {
        while (s[i] != '\0' && (uint16_t)(i + 1) < cap) {
            d[i] = s[i];
            i++;
        }
    }
    d[i] = '\0';
}

static int cr_fits(const pn_cfg_cr_t *cr)
{
    uint16_t i;
    uint32_t data = 0;
    uint16_t n0 = 0;
    uint16_t n1 = 0;

    if (cr == 0) {
        return 0;
    }
    if (cr->entry_count != 0 && cr->entries == 0) {
        return 0;
    }
    for (i = 0; i < cr->entry_count; i++) {
        const pn_cfg_cr_entry_t *e = &cr->entries[i];
        if (e->offset >= cr->len) {
            return 0;
        }
        if (e->kind == 0) {
            data += e->data_len;
            n0++;
        } else {
            n1++;
        }
    }
    if (data > PN_MAX_IO_BYTES || n0 > PN_MAX_SUBMODULES ||
        n1 > PN_MAX_SUBMODULES) {
        return 0;
    }
    return 1;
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

pn_status_t pn_master_init(pn_master_t *m, const pn_master_config_t *cfg,
                           const pn_port_t *port)
{
    uint16_t i;
    pn_status_t st;

    if (m == 0 || cfg == 0 || port == 0 || cfg->controller == 0) {
        return PN_ERR_PARAM;
    }
    if (cfg->device_count != 0 && cfg->devices == 0) {
        return PN_ERR_PARAM;
    }
    if (cfg->device_count > PN_MAX_DEVICES) {
        return PN_ERR_NO_RESOURCE;
    }
    for (i = 0; i < cfg->device_count; i++) {
        if (!cr_fits(&cfg->devices[i].input_cr) ||
            !cr_fits(&cfg->devices[i].output_cr)) {
            return PN_ERR_NO_RESOURCE;
        }
    }
    memset(m, 0, sizeof(*m));
    m->cfg = cfg;
    m->port = port;
    m->device_count = cfg->device_count;

    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        m->ars[i].used = 0;
        m->ars[i].device_index = 0xFF;
    }
    for (i = 0; i < m->device_count; i++) {
        pn_device_rt_t *d = &m->devices[i];
        d->cfg = &cfg->devices[i];
        d->state = PN_DEV_UNKNOWN;
        d->last_error = PN_OK;
        d->ar_index = 0xFF;
        d->connect_retry_ms = cfg->devices[i].connect_retry_ms;
        copy_mac(&d->mac, &cfg->devices[i].mac);
        copy_ip(&d->ip, &cfg->devices[i].ip);
        copy_ip(&d->mask, &cfg->devices[i].mask);
        copy_ip(&d->gateway, &cfg->devices[i].gateway);
        copy_name(d->station_name, sizeof(d->station_name),
                  cfg->devices[i].station_name);
    }

    st = port->udp_open(port->ctx, PN_RPC_SERVER_PORT, &m->udp_server);
    if (st != PN_OK) {
        return st;
    }
    st = port->udp_open(port->ctx, PN_RPC_CLIENT_PORT, &m->udp_client);
    if (st != PN_OK) {
        port->udp_close(port->ctx, &m->udp_server);
        return st;
    }
    st = port->udp_open(port->ctx, PN_SNMP_CLIENT_PORT, &m->udp_snmp);
    if (st != PN_OK) {
        port->udp_close(port->ctx, &m->udp_client);
        port->udp_close(port->ctx, &m->udp_server);
        return st;
    }

    m->now_ms = port->now_ms(port->ctx);
    m->scan_index = 0;
    m->scan_done = 0;
    m->started = 0;
    m->provider_run = 0;
    return PN_OK;
}

pn_status_t pn_master_start(pn_master_t *m)
{
    uint16_t i;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        if (m->ars[i].used) {
            return PN_ERR_STATE; /* 先 stop 并完成 Release */
        }
    }
    for (i = 0; i < m->device_count; i++) {
        if (m->devices[i].state == PN_DEV_STOPPING) {
            return PN_ERR_STATE;
        }
    }
    m->started = 1;
    m->provider_run = 0;
    m->scan_index = 0;
    m->scan_done = 0;
    m->scan_active = 0;
    m->dcp.active = 0;
    m->dcp.mode = PN_DCP_IDLE;
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        m->ars[i].used = 0;
        m->ars[i].device_index = 0xFF;
    }
    for (i = 0; i < m->device_count; i++) {
        pn_device_rt_t *d = &m->devices[i];
        d->state = PN_DEV_DCP_IDENTIFY;
        d->dcp_identified = 0;
        d->connected = 0;
        d->app_ready = 0;
        d->app_ready_retries = 0;
        d->module_diff = 0;
        d->im_mask = 0;
        d->ar_index = 0xFF;
        d->release_sent = 0;
        d->release_deadline_ms = 0;
        d->txn.active = 0;
        d->txn.retries = 0;
        d->retry_at = 0;
        d->app_ready_deadline = 0;
    }
    return PN_OK;
}

pn_status_t pn_master_stop(pn_master_t *m)
{
    uint16_t i;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    m->started = 0;
    m->provider_run = 0;
    m->dcp.active = 0;
    m->dcp.mode = PN_DCP_IDLE;
    m->scan_active = 0;
    for (i = 0; i < m->device_count; i++) {
        pn_device_rt_t *d = &m->devices[i];
        d->state = PN_DEV_STOPPING;
        d->release_sent = 0;
        d->release_deadline_ms = 0;
        d->txn.active = 0;
        d->txn.retries = 0;
        d->app_ready_retries = 0;
        if (d->ar_index < PN_MAX_AR) {
            pn_ar_t *ar = &m->ars[d->ar_index];
            if (ar->used) {
                ar->provider_run = 0;
                ar->stop_sent = 0;
                ar->next_tx_ms = m->now_ms;
            }
        }
    }
    return PN_OK;
}

static void rx_eth(pn_master_t *m)
{
    uint16_t guard;
    for (guard = 0; guard < 64; guard++) {
        uint16_t len = m->port->eth_rx_pop(m->port->ctx, m->rx_frame,
                                           sizeof(m->rx_frame));
        uint16_t type;
        if (len == 0) {
            break;
        }
        if (len < 14) {
            continue;
        }
        type = pn_get_be16(&m->rx_frame[12]);
        if (type == 0x8100) {
            uint16_t fid;
            if (len < 20 || pn_get_be16(&m->rx_frame[16]) != 0x8892) {
                continue;
            }
            fid = pn_get_be16(&m->rx_frame[18]);
            m->stat_pn_frames++;
            if (fid >= 0x8000 && fid <= 0xBFFF) {
                m->stat_rt_frames++;
            }
            if (fid == 0xFE01 || fid == 0xFC01) {
                (void)pn_alarm_rx(m, m->rx_frame, len);
            } else {
                (void)pn_rt_rx(m, m->rx_frame, len);
            }
            continue;
        }
        if (type == 0x8892) {
            uint16_t fid;
            if (len < 16) {
                continue;
            }
            fid = pn_get_be16(&m->rx_frame[14]);
            m->stat_pn_frames++;
            if (fid == 0xFEFE || fid == 0xFEFF || fid == 0xFEFD) {
                m->stat_dcp_frames++;
            }
            if (fid == 0xFEFF && m->scan_active) {
                (void)pn_dcp_scan_rx(m, m->rx_frame, len);
            } else if (fid == 0xFEFF || fid == 0xFEFD) {
                (void)pn_dcp_rx(m, m->rx_frame, len);
            }
            continue;
        }
        if (type == 0x88CC) {
            m->stat_lldp_frames++;
            (void)pn_lldp_rx(m, m->rx_frame, len);
            continue;
        }
    }
}

static void rx_udp(pn_master_t *m)
{
    uint16_t guard;
    pn_ipv4_t src;
    uint16_t sport;
    uint16_t len;

    for (guard = 0; guard < 32; guard++) {
        len = m->port->udp_rx_pop(m->port->ctx, &m->udp_client, &src, &sport,
                                  m->rx_frame, sizeof(m->rx_frame));
        if (len == 0) {
            break;
        }
        (void)pn_cm_rx(m, &src, sport, m->rx_frame, len);
    }
    for (guard = 0; guard < 32; guard++) {
        len = m->port->udp_rx_pop(m->port->ctx, &m->udp_server, &src, &sport,
                                  m->rx_frame, sizeof(m->rx_frame));
        if (len == 0) {
            break;
        }
        (void)pn_cm_rx(m, &src, sport, m->rx_frame, len);
    }
    for (guard = 0; guard < 16; guard++) {
        len = m->port->udp_rx_pop(m->port->ctx, &m->udp_snmp, &src, &sport,
                                  m->rx_frame, sizeof(m->rx_frame));
        if (len == 0) {
            break;
        }
        (void)pn_snmp_rx(m, &src, sport, m->rx_frame, len);
    }
}

void pn_master_poll(pn_master_t *m)
{
    uint16_t i;
    if (m == 0 || m->port == 0) {
        return;
    }
    m->now_ms = m->port->now_ms(m->port->ctx);
    rx_eth(m);
    rx_udp(m);
    (void)pn_dcp_scan_poll(m);
    (void)pn_dcp_poll(m);
    (void)pn_cm_poll(m);
    pn_rt_poll(m);
    if (m->started) {
        (void)pn_lldp_poll(m);
    }
    (void)pn_snmp_poll(m);

    if (!m->started) {
        return;
    }

    if (m->scan_active) {
        return; /* 扫描使用独立事务，避免饿死 DCP 识别 */
    }
    if (!m->scan_done) {
        if (!m->dcp.active) {
            int next = -1;
            for (i = 0; i < m->device_count; i++) {
                if (!m->devices[i].dcp_identified &&
                    m->devices[i].state != PN_DEV_ERROR) {
                    next = (int)i;
                    break;
                }
            }
            if (next < 0) {
                m->scan_done = 1;
            } else {
                pn_status_t st = pn_dcp_identify_name(m,
                    m->devices[next].station_name);
                if (st == PN_ERR_STATE) {
                    return; /* DCP 忙，下一轮再试 */
                }
                if (st != PN_OK) {
                    m->devices[next].last_error = st;
                    emit(m, PN_EV_ERROR, (uint16_t)next, st, 0);
                    m->devices[next].state = PN_DEV_ERROR;
                    m->scan_done = 1; /* 避免卡死；后续可重试 */
                }
            }
        }
    }
}

uint16_t pn_master_device_count(const pn_master_t *m)
{
    return (m != 0) ? m->device_count : 0;
}

const pn_device_rt_t *pn_master_device(const pn_master_t *m, uint16_t idx)
{
    if (m == 0 || idx >= m->device_count) {
        return 0;
    }
    return &m->devices[idx];
}

pn_status_t pn_master_io_buffers(pn_master_t *m, uint16_t dev_idx,
                                 uint8_t **inputs, uint16_t *input_len,
                                 uint8_t **outputs, uint16_t *output_len)
{
    pn_device_rt_t *d;
    pn_ar_t *ar;
    if (m == 0 || inputs == 0 || input_len == 0 || outputs == 0 ||
        output_len == 0 || dev_idx >= m->device_count) {
        return PN_ERR_PARAM;
    }
    d = &m->devices[dev_idx];
    if (d->ar_index >= PN_MAX_AR || !m->ars[d->ar_index].used) {
        return PN_ERR_NOT_READY;
    }
    ar = &m->ars[d->ar_index];
    *inputs = ar->in_data;
    *input_len = ar->input_len;
    *outputs = ar->out_data;
    *output_len = ar->output_len;
    return PN_OK;
}

void pn_master_set_provider_run(pn_master_t *m, bool run)
{
    uint16_t i;
    if (m == 0) {
        return;
    }
    m->provider_run = run ? 1U : 0U;
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        if (m->ars[i].used) {
            m->ars[i].provider_run = m->provider_run;
        }
    }
}

uint16_t pn_master_alarm_count(const pn_master_t *m)
{
    return (m != 0) ? m->alarm_count : 0;
}

const pn_alarm_t *pn_master_alarm_get(const pn_master_t *m, uint16_t i)
{
    if (m == 0 || i >= m->alarm_count) {
        return 0;
    }
    return &m->alarms[i];
}

pn_status_t pn_master_alarm_ack(pn_master_t *m, uint16_t sequence)
{
    uint16_t i;
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    for (i = 0; i < m->alarm_count; i++) {
        if (m->alarms[i].sequence == sequence) {
            /* 按规范发送 Alarm Ack（后续 RPC 模块实现）；此处先标记 */
            m->alarms[i].sequence = 0xFFFFU;
            return PN_OK;
        }
    }
    return PN_ERR_PARAM;
}

uint16_t pn_master_lldp_neighbor_count(const pn_master_t *m)
{
    return (m != 0) ? m->lldp_count : 0;
}

const pn_lldp_neighbor_t *pn_master_lldp_neighbor(const pn_master_t *m,
                                                  uint16_t i)
{
    if (m == 0 || i >= m->lldp_count) {
        return 0;
    }
    return &m->lldp[i];
}

const pn_im_info_t *pn_master_im(const pn_master_t *m, uint16_t dev_idx,
                                 uint16_t record_index)
{
    uint16_t slot;
    if (m == 0 || dev_idx >= m->device_count) {
        return 0;
    }
    if (record_index < 0xAFF0U || record_index > 0xAFF3U) {
        return 0;
    }
    slot = (uint16_t)(record_index - 0xAFF0U);
    if ((m->devices[dev_idx].im_mask & (uint8_t)(1U << slot)) == 0) {
        return 0;
    }
    return &m->devices[dev_idx].im[slot];
}

pn_status_t pn_master_read_im(pn_master_t *m, uint16_t dev_idx,
                              uint16_t record_index)
{
    if (m == 0 || dev_idx >= m->device_count) {
        return PN_ERR_PARAM;
    }
    return pn_cm_read_im(m, dev_idx, record_index); /* 声明见 pn_cm.h */
}
