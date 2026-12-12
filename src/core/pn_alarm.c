/*
 * 文件职责：
 *   - 解析 FrameID 0xFE01/0xFC01 的告警帧；
 *   - 入队并按设备/端点关联。
 *
 * 主要数据结构：
 *   - pn_alarm_t 队列
 *
 * 修改入口：
 *   - 诊断告警的变长部分在 parse_alarm 中扩展。
 *
 * 排查清单：
 *   - VLAN/PRI 是否正确（告警帧 PRI 5）；
 *   - AlarmDstEndpoint 是否对应控制器报警引用；
 *   - 队列容量与溢出计数。
 */

#include "epnl/pn_alarm.h"
#include "epnl/pn_cm.h"
#include <string.h>

static int find_device_by_endpoint(pn_master_t *m, uint16_t endpoint)
{
    uint16_t i;
    for (i = 0; i < m->device_count; i++) {
        if (m->devices[i].cfg->alarm_local_ref == endpoint) {
            return (int)i;
        }
    }
    return -1;
}

pn_status_t pn_alarm_rx(pn_master_t *m, const uint8_t *frame, uint16_t len)
{
    uint16_t frame_id;
    uint16_t dst_ep;
    uint16_t src_ep;
    uint16_t send_seq;
    uint16_t ack_seq;
    uint16_t var_len;
    uint8_t pdu_type;
    int idx;
    pn_alarm_t *a;

    if (m == 0 || frame == 0 || len < 36) {
        return PN_ERR_PARAM;
    }
    if (pn_get_be16(&frame[12]) != 0x8100 ||
        pn_get_be16(&frame[16]) != 0x8892) {
        return PN_ERR_UNSUPPORTED;
    }
    frame_id = pn_get_be16(&frame[18]);
    if (frame_id != 0xFE01 && frame_id != 0xFC01) {
        return PN_ERR_UNSUPPORTED;
    }
    dst_ep = pn_get_be16(&frame[20]);
    src_ep = pn_get_be16(&frame[22]);
    pdu_type = frame[24];
    send_seq = pn_get_be16(&frame[26]);
    ack_seq = pn_get_be16(&frame[28]);
    var_len = pn_get_be16(&frame[30]);

    (void)pdu_type;
    (void)ack_seq;
    (void)var_len;

    idx = find_device_by_endpoint(m, dst_ep);
    if (idx < 0) {
        /* 端点不匹配时按源 MAC 找设备 */
        uint16_t i;
        for (i = 0; i < m->device_count; i++) {
            uint8_t k;
            uint8_t ok = 1;
            for (k = 0; k < 6; k++) {
                if (m->devices[i].mac.b[k] != frame[6 + k]) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                idx = (int)i;
                break;
            }
        }
    }

    if (m->alarm_count >= PN_MAX_ALARMS) {
        return PN_ERR_NO_RESOURCE;
    }
    a = &m->alarms[m->alarm_count++];
    memset(a, 0, sizeof(*a));
    a->device_index = (uint16_t)(idx < 0 ? 0 : idx);
    a->dst_endpoint = dst_ep;
    a->src_endpoint = src_ep;
    a->sequence = send_seq;
    a->error_code = frame[32];
    a->error_decode = frame[33];
    if (len >= 36) {
        a->error_code1 = frame[34];
        a->error_code2 = frame[35];
    }
    if (a->error_code == 0x00CFU && a->error_code2 == 13U) {
        a->kind = PN_ALARM_AR_ABORT;
    } else {
        a->kind = PN_ALARM_DIAGNOSIS;
    }
    if (var_len > 0) {
        uint32_t avail = (len > 36) ? (uint32_t)(len - 36) : 0U;
        uint16_t n = var_len;
        if ((uint32_t)n > avail) {
            n = (uint16_t)avail;
        }
        if (n > sizeof(a->data)) {
            n = sizeof(a->data);
        }
        if (n > 0) {
            memcpy(a->data, &frame[36], n);
        }
        a->data_len = n;
    }
    /* 设备主动 abort：清理本地 AR；没有 AR 时 pn_cm_abort_ar 不做动作。 */
    if (a->kind == PN_ALARM_AR_ABORT && idx >= 0) {
        pn_cm_abort_ar(m, (uint16_t)idx);
    }

    if (m->cfg != 0 && m->cfg->event_cb != 0) {
        pn_event_t ev;
        ev.type = PN_EV_ALARM;
        ev.device_index = a->device_index;
        ev.status = PN_OK;
        ev.detail = a->sequence;
        m->cfg->event_cb(m->cfg->user, &ev);
    }
    return PN_OK;
}
