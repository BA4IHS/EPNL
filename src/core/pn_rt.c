/*
 * 文件职责：
 *   - 周期 RT 输入/输出帧处理；
 *   - 周期定时、CycleCounter、DataStatus、看门狗。
 *
 * 主要数据结构：
 *   - pn_ar_t（每 AR 的缓冲与定时器）
 *
 * 修改入口：
 *   - 周期计算与状态位集中在 pn_rt_poll；
 *   - 数据布局由生成的 CR 表决定，不在此硬编码。
 *
 * 排查清单：
 *   - 周期是否按 send_clock*ratio（2 ms）；
 *   - CycleCounter 步长是否 64；
 *   - DataStatus 是否由 provider_run 决定 0x25/0x35；
 *   - 输入帧帧 ID 与 AR 是否匹配。
 */

#include "epnl/pn_rt.h"
#include "epnl/pn_frame.h"
#include <string.h>

static uint16_t cr_total(const pn_cfg_cr_t *cr)
{
    uint16_t i;
    uint16_t n = 0;
    for (i = 0; i < cr->entry_count; i++) {
        n = (uint16_t)(n + cr->entries[i].data_len);
    }
    return n;
}

void pn_rt_init_ar(pn_master_t *m, pn_ar_t *ar)
{
    uint16_t i;
    const pn_cfg_device_t *c;
    if (m == 0 || ar == 0 || ar->device_index >= m->device_count) {
        return;
    }
    c = m->devices[ar->device_index].cfg;
    ar->input_len = cr_total(&c->input_cr);
    ar->output_len = cr_total(&c->output_cr);
    ar->input_frame_id = c->input_frame_id;
    ar->output_frame_id = c->output_frame_id;
    ar->cycle_counter = 0;
    ar->rx_cycle_counter = 0;
    ar->last_data_status = 0;
    ar->last_transfer_status = 0;
    ar->provider_run = m->provider_run;
    ar->app_ready = 0;
    ar->module_diff = 0;
    ar->wd_lost = 0;
    ar->stop_sent = 0;
    ar->last_tx_ms = m->now_ms;
    ar->next_tx_ms = m->now_ms;
    ar->last_rx_ms = m->now_ms;
    ar->wd_errors = 0;
    ar->in_cycles = 0;
    ar->out_cycles = 0;
    memset(ar->in_data, 0, sizeof(ar->in_data));
    memset(ar->out_data, 0, sizeof(ar->out_data));
    for (i = 0; i < PN_MAX_SUBMODULES; i++) {
        /* 尚未收到输入帧：设备状态未知，按 Bad 处理。 */
        ar->in_iops[i] = 0x00;
        ar->in_iocs[i] = 0x00;
        /* 控制器输出 IOPS 与对输入的 IOCS 按参考帧初始化为 Good。 */
        ar->out_iops[i] = 0x80;
        ar->out_iocs[i] = 0x80;
    }
}

static uint32_t ar_cycle_ms(const pn_cfg_device_t *c)
{
    uint32_t ns = (uint32_t)c->send_clock * (uint32_t)c->reduction_ratio * 31250UL;
    uint32_t ms = ns / 1000000UL;
    return (ms == 0) ? 1UL : ms;
}

void pn_rt_poll(pn_master_t *m)
{
    uint16_t i;
    if (m == 0) {
        return;
    }
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        pn_ar_t *ar = &m->ars[i];
        pn_device_rt_t *d;
        const pn_cfg_device_t *c;
        uint32_t cycle;
        uint32_t wd;

        if (!ar->used || ar->device_index >= m->device_count) {
            continue;
        }
        d = &m->devices[ar->device_index];
        c = d->cfg;
        cycle = ar_cycle_ms(c);

        if (d->state == PN_DEV_ERROR || d->state == PN_DEV_RELEASED) {
            continue;
        }
        if (!m->started && ar->stop_sent) {
            continue;
        }

        if ((int32_t)(m->now_ms - ar->next_tx_ms) >= 0) {
            uint16_t len = 0;
            uint8_t ds = (!m->started || !ar->provider_run) ? 0x25 : 0x35;
            pn_status_t st = pn_frame_rt_build(m->tx_frame, sizeof(m->tx_frame),
                                               &d->mac,
                                               &m->cfg->controller->mac,
                                               ar->output_frame_id,
                                               &c->output_cr, ar->out_data,
                                               ar->out_iops, ar->out_iocs,
                                               ar->cycle_counter, ds, 0, &len);
            if (st == PN_OK) {
                (void)m->port->eth_send(m->port->ctx, m->tx_frame, len);
                ar->out_cycles++;
                d->stats_out++;
            }
            ar->cycle_counter = (uint16_t)(ar->cycle_counter +
                (uint16_t)(c->send_clock * c->reduction_ratio));
            ar->last_tx_ms = m->now_ms;
            ar->next_tx_ms = m->now_ms + cycle;
        }
        if (!m->started) {
            ar->stop_sent = 1;
            continue;
        }

        wd = (uint32_t)(c->data_hold_factor + 1U) * cycle;
        if ((uint32_t)(m->now_ms - ar->last_rx_ms) > wd) {
            if (!ar->wd_lost) {
                ar->wd_lost = 1;
                ar->wd_errors++;
                d->last_error = PN_ERR_TIMEOUT;
                if (m->cfg->event_cb != 0) {
                    pn_event_t ev;
                    ev.type = PN_EV_ERROR;
                    ev.device_index = ar->device_index;
                    ev.status = PN_ERR_TIMEOUT;
                    ev.detail = 1;
                    m->cfg->event_cb(m->cfg->user, &ev);
                }
            }
        } else {
            ar->wd_lost = 0;
        }
    }
}

pn_status_t pn_rt_rx(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    uint16_t frame_id;
    uint16_t i;
    if (m == 0 || frame == 0 || len < 24) {
        return PN_ERR_PARAM;
    }
    if (pn_get_be16(&frame[12]) != 0x8100 ||
        pn_get_be16(&frame[16]) != 0x8892) {
        return PN_ERR_UNSUPPORTED;
    }
    frame_id = pn_get_be16(&frame[18]);
    for (i = 0; i < (uint16_t)PN_MAX_AR; i++) {
        pn_ar_t *ar = &m->ars[i];
        pn_device_rt_t *d;
        const pn_cfg_device_t *c;
        uint16_t cc = 0;
        uint8_t ds = 0;
        uint8_t ts = 0;
        pn_status_t st;
        if (!ar->used || ar->device_index >= m->device_count) {
            continue;
        }
        d = &m->devices[ar->device_index];
        c = d->cfg;
        if (frame_id != ar->input_frame_id) {
            continue;
        }
        {
            uint16_t k;
            uint8_t mac_ok = 1;
            for (k = 0; k < 6; k++) {
                if (frame[6 + k] != d->mac.b[k]) {
                    mac_ok = 0;
                    break;
                }
            }
            if (!mac_ok) {
                continue;
            }
        }
        st = pn_frame_rt_parse(frame, len, ar->input_frame_id, &c->input_cr,
                               ar->in_data, ar->in_iops, ar->in_iocs,
                               &cc, &ds, &ts);
        if (st != PN_OK) {
            return st;
        }
        ar->last_data_status = ds;
        ar->last_transfer_status = ts;
        ar->rx_cycle_counter = cc;
        ar->last_rx_ms = m->now_ms;
        ar->in_cycles++;
        d->stats_in++;
        return PN_OK;
    }
    return PN_ERR_PROTOCOL;
}
