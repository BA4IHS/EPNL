/*
 * 文件职责：
 *   - 子模块级 I/Q 访问：按 API/slot/subslot 映射到 AR 输入/输出缓冲区；
 *   - 输入/输出 IOPS/IOCS 的读写；
 *   - AR 周期状态查询。
 *
 * 主要数据结构：
 *   - pn_io_map_t：CR 条目到数据偏移/状态下标的映射
 *   - pn_io_submodule_t / pn_io_state_t
 *
 * 修改入口：
 *   - CR 条目语义变化时同步修改 map_submodule；
 *   - 新增方向或状态时扩展 pn_io.h。
 *
 * 排查清单：
 *   - 数据偏移是否与 pn_frame_rt_build/parse 的顺序一致；
 *   - IOPS/IOCS 是否使用输入/输出方向的独立数组；
 *   - 子模块不存在时是否返回明确错误。
 */

#include "epnl/pn_io.h"
#include <string.h>

typedef struct {
    uint8_t found;
    uint8_t kind;        /* 0=data, 1=iocs */
    uint16_t data_offset;
    uint16_t data_len;
    uint16_t status_index;
} pn_io_map_t;

static pn_status_t get_ar(pn_master_t *m, uint16_t dev_idx,
                          pn_device_rt_t **out_d, pn_ar_t **out_ar)
{
    pn_device_rt_t *d;

    if (m == 0 || out_d == 0 || out_ar == 0 || dev_idx >= m->device_count) {
        return PN_ERR_PARAM;
    }
    d = &m->devices[dev_idx];
    if (d->state != PN_DEV_RUN) {
        return PN_ERR_NOT_READY;
    }
    if (d->ar_index >= PN_MAX_AR || !m->ars[d->ar_index].used) {
        return PN_ERR_NOT_READY;
    }
    *out_d = d;
    *out_ar = &m->ars[d->ar_index];
    return PN_OK;
}

static pn_status_t map_submodule(const pn_cfg_cr_t *cr, uint16_t api,
                                 uint16_t slot, uint16_t subslot,
                                 uint8_t want_kind, pn_io_map_t *out)
{
    uint16_t i;
    uint16_t data_off = 0;
    uint16_t iops_i = 0;
    uint16_t iocs_i = 0;

    if (out == 0) {
        return PN_ERR_PARAM;
    }
    memset(out, 0, sizeof(*out));
    if (cr == 0) {
        return PN_OK;
    }
    for (i = 0; i < cr->entry_count; i++) {
        const pn_cfg_cr_entry_t *e = &cr->entries[i];
        if (iops_i >= PN_MAX_SUBMODULES || iocs_i >= PN_MAX_SUBMODULES) {
            return PN_ERR_NO_RESOURCE;
        }
        if (e->kind == 0) {
            if ((uint32_t)data_off + e->data_len > PN_MAX_IO_BYTES) {
                return PN_ERR_NO_RESOURCE;
            }
            if (want_kind == 0 && e->api == api && e->slot == slot &&
                e->subslot == subslot) {
                out->found = 1;
                out->kind = 0;
                out->data_offset = data_off;
                out->data_len = e->data_len;
                out->status_index = iops_i;
                return PN_OK;
            }
            data_off = (uint16_t)(data_off + e->data_len);
            iops_i++;
        } else {
            if (want_kind == 1 && e->api == api && e->slot == slot &&
                e->subslot == subslot) {
                out->found = 1;
                out->kind = 1;
                out->data_offset = 0;
                out->data_len = 0;
                out->status_index = iocs_i;
                return PN_OK;
            }
            iocs_i++;
        }
    }
    return PN_OK;
}

pn_status_t pn_master_io_submodule(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot,
                                   pn_io_submodule_t *view)
{
    pn_device_rt_t *d;
    pn_ar_t *ar;
    pn_io_map_t in_map;
    pn_io_map_t out_map;
    pn_io_map_t in_iocs_map;
    pn_io_map_t out_iocs_map;
    pn_status_t st;

    if (view == 0) {
        return PN_ERR_PARAM;
    }
    st = get_ar(m, dev_idx, &d, &ar);
    if (st != PN_OK) {
        return st;
    }
    memset(view, 0, sizeof(*view));

    st = map_submodule(&d->cfg->input_cr, api, slot, subslot, 0, &in_map);
    if (st != PN_OK) {
        return st;
    }
    st = map_submodule(&d->cfg->output_cr, api, slot, subslot, 0, &out_map);
    if (st != PN_OK) {
        return st;
    }
    /* 控制器对输入数据的 IOCS 位于输出 CR 的 kind=1 条目。 */
    st = map_submodule(&d->cfg->output_cr, api, slot, subslot, 1,
                       &out_iocs_map);
    if (st != PN_OK) {
        return st;
    }
    /* 设备对输出数据的 IOCS 位于输入 CR 的 kind=1 条目。 */
    st = map_submodule(&d->cfg->input_cr, api, slot, subslot, 1,
                       &in_iocs_map);
    if (st != PN_OK) {
        return st;
    }
    if (!in_map.found && !out_map.found &&
        !out_iocs_map.found && !in_iocs_map.found) {
        return PN_ERR_UNSUPPORTED;
    }

    if (in_map.found) {
        view->input = (in_map.data_len > 0)
                      ? &ar->in_data[in_map.data_offset] : 0;
        view->input_len = in_map.data_len;
        view->input_iops = &ar->in_iops[in_map.status_index];
        view->has_input = 1;
    }
    if (out_map.found) {
        view->output = (out_map.data_len > 0)
                       ? &ar->out_data[out_map.data_offset] : 0;
        view->output_len = out_map.data_len;
        view->output_iops = &ar->out_iops[out_map.status_index];
        view->has_output = 1;
    }
    if (out_iocs_map.found) {
        view->input_iocs = &ar->out_iocs[out_iocs_map.status_index];
    }
    if (in_iocs_map.found) {
        view->output_iocs = &ar->in_iocs[in_iocs_map.status_index];
    }
    return PN_OK;
}

pn_status_t pn_master_read_input(pn_master_t *m, uint16_t dev_idx,
                                 uint16_t api, uint16_t slot,
                                 uint16_t subslot, uint8_t *buf,
                                 uint16_t cap, uint16_t *out_len,
                                 uint8_t *iops, uint8_t *iocs)
{
    pn_io_submodule_t v;
    pn_device_rt_t *d;
    pn_ar_t *ar;
    pn_status_t st;

    if (out_len == 0) {
        return PN_ERR_PARAM;
    }
    st = get_ar(m, dev_idx, &d, &ar);
    if (st != PN_OK) {
        return st;
    }
    (void)d;
    if (ar->in_cycles == 0 || ar->wd_lost != 0) {
        return PN_ERR_NOT_READY;
    }
    st = pn_master_io_submodule(m, dev_idx, api, slot, subslot, &v);
    if (st != PN_OK) {
        return st;
    }
    if (v.has_input == 0) {
        return PN_ERR_UNSUPPORTED;
    }
    if (v.input_len > 0 && buf == 0) {
        return PN_ERR_PARAM;
    }
    if (cap < v.input_len) {
        return PN_ERR_BOUNDS;
    }
    if (v.input_len > 0) {
        memcpy(buf, v.input, v.input_len);
    }
    *out_len = v.input_len;
    if (iops != 0) {
        *iops = (v.input_iops != 0) ? *v.input_iops : 0;
    }
    if (iocs != 0) {
        *iocs = (v.input_iocs != 0) ? *v.input_iocs : 0;
    }
    return PN_OK;
}

pn_status_t pn_master_write_output(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot, const uint8_t *buf,
                                   uint16_t len, uint8_t iops,
                                   uint8_t *iocs)
{
    pn_io_submodule_t v;
    pn_status_t st;

    if (buf == 0 && len != 0) {
        return PN_ERR_PARAM;
    }
    st = pn_master_io_submodule(m, dev_idx, api, slot, subslot, &v);
    if (st != PN_OK) {
        return st;
    }
    if (v.has_output == 0) {
        return PN_ERR_UNSUPPORTED;
    }
    if (len != v.output_len) {
        return PN_ERR_BOUNDS;
    }
    if (len > 0) {
        memcpy(v.output, buf, len);
    }
    if (v.output_iops != 0) {
        *v.output_iops = iops;
    }
    if (iocs != 0) {
        *iocs = (v.output_iocs != 0) ? *v.output_iocs : 0;
    }
    return PN_OK;
}

pn_status_t pn_master_set_input_iocs(pn_master_t *m, uint16_t dev_idx,
                                     uint16_t api, uint16_t slot,
                                     uint16_t subslot, uint8_t iocs)
{
    pn_io_submodule_t v;
    pn_status_t st;

    st = pn_master_io_submodule(m, dev_idx, api, slot, subslot, &v);
    if (st != PN_OK) {
        return st;
    }
    if (v.input_iocs == 0) {
        return PN_ERR_UNSUPPORTED;
    }
    *v.input_iocs = iocs;
    return PN_OK;
}

pn_status_t pn_master_io_state(pn_master_t *m, uint16_t dev_idx,
                               pn_io_state_t *state)
{
    pn_device_rt_t *d;
    pn_ar_t *ar;
    pn_status_t st;

    if (state == 0) {
        return PN_ERR_PARAM;
    }
    st = get_ar(m, dev_idx, &d, &ar);
    if (st != PN_OK) {
        return st;
    }
    (void)d;
    state->provider_run = ar->provider_run;
    state->wd_lost = ar->wd_lost;
    state->tx_cycle_counter = ar->cycle_counter;
    state->rx_cycle_counter = ar->rx_cycle_counter;
    state->last_data_status = ar->last_data_status;
    state->last_transfer_status = ar->last_transfer_status;
    state->wd_errors = ar->wd_errors;
    state->in_cycles = ar->in_cycles;
    state->out_cycles = ar->out_cycles;
    return PN_OK;
}
