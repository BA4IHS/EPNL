/*
 * 文件职责：
 *   - 以太网 II / 802.1Q / PN-RT 帧的构建与解析；
 *   - 严格边界检查与逐字节读写。
 *
 * 主要数据结构：
 *   - pn_cfg_cr_t / pn_cfg_cr_entry_t（生成的 CR 布局）
 *
 * 修改入口：
 *   - 若 CR 表条目的含义改变，需同步修改本文件的布局遍历。
 *
 * 排查清单：
 *   - 帧长度是否为 24 + CR.len；
 *   - IOPS/IOCS 与数据偏移是否与生成的 CR 条目一致；
 *   - VLAN TCI 是否为 0xC000（PRI 6、VID 0）。
 */

#include "epnl/pn_frame.h"
#include "epnl/pn_config.h"

static void put_mac(uint8_t *p, const pn_mac_t *mac)
{
    uint8_t i;
    for (i = 0; i < 6; i++) {
        p[i] = mac->b[i];
    }
}

static pn_status_t eth_common(uint8_t *buf, uint16_t cap,
                              const pn_mac_t *dst, const pn_mac_t *src,
                              uint16_t ethertype, const uint8_t *payload,
                              uint16_t payload_len, uint16_t *out_len,
                              uint16_t tci, int with_vlan)
{
    uint16_t need = (uint16_t)(PN_ETH_HDR_LEN + (with_vlan ? PN_VLAN_HDR_LEN : 0) + payload_len);
    uint16_t off;

    if (buf == 0 || dst == 0 || src == 0 || out_len == 0) {
        return PN_ERR_PARAM;
    }
    if (payload == 0 && payload_len != 0) {
        return PN_ERR_PARAM;
    }
    if (cap < need) {
        return PN_ERR_NO_RESOURCE;
    }
    put_mac(&buf[0], dst);
    put_mac(&buf[6], src);
    off = PN_ETH_HDR_LEN;
    if (with_vlan) {
        pn_put_be16(&buf[off], 0x8100);
        pn_put_be16(&buf[off + 2], tci);
        off = (uint16_t)(off + PN_VLAN_HDR_LEN);
    }
    pn_put_be16(&buf[off], ethertype);
    off = (uint16_t)(off + 2);
    if (payload_len != 0) {
        uint16_t i;
        for (i = 0; i < payload_len; i++) {
            buf[off + i] = payload[i];
        }
    }
    *out_len = need;
    return PN_OK;
}

pn_status_t pn_eth_build(uint8_t *buf, uint16_t cap,
                         const pn_mac_t *dst, const pn_mac_t *src,
                         uint16_t ethertype, const uint8_t *payload,
                         uint16_t payload_len, uint16_t *out_len)
{
    return eth_common(buf, cap, dst, src, ethertype, payload, payload_len,
                      out_len, 0, 0);
}

pn_status_t pn_eth_vlan_build(uint8_t *buf, uint16_t cap,
                              const pn_mac_t *dst, const pn_mac_t *src,
                              uint16_t tci, uint16_t ethertype,
                              const uint8_t *payload, uint16_t payload_len,
                              uint16_t *out_len)
{
    return eth_common(buf, cap, dst, src, ethertype, payload, payload_len,
                      out_len, tci, 1);
}

static uint16_t cr_data_total(const pn_cfg_cr_t *cr)
{
    uint16_t i;
    uint16_t total = 0;
    for (i = 0; i < cr->entry_count; i++) {
        total = (uint16_t)(total + cr->entries[i].data_len);
    }
    return total;
}

pn_status_t pn_frame_rt_build(uint8_t *buf, uint16_t cap,
                              const pn_mac_t *dst, const pn_mac_t *src,
                              uint16_t frame_id, const pn_cfg_cr_t *cr,
                              const uint8_t *data, const uint8_t *iops,
                              const uint8_t *iocs, uint16_t cycle_counter,
                              uint8_t data_status, uint8_t transfer_status,
                              uint16_t *out_len)
{
    uint16_t need;
    uint16_t off;
    uint16_t i;
    uint16_t data_off = 0;
    uint16_t iops_i = 0;
    uint16_t iocs_i = 0;
    uint16_t total_len;

    if (buf == 0 || dst == 0 || src == 0 || cr == 0 || out_len == 0) {
        return PN_ERR_PARAM;
    }
    total_len = cr_data_total(cr);
    if (total_len > PN_MAX_IO_BYTES) {
        return PN_ERR_NO_RESOURCE;
    }
    if (data == 0 && total_len != 0) {
        return PN_ERR_PARAM;
    }
    need = (uint16_t)(PN_ETH_HDR_LEN + PN_VLAN_HDR_LEN + PN_RT_FRAMEID_LEN +
                      cr->len + PN_RT_TRAILER_LEN);
    if (cap < need) {
        return PN_ERR_NO_RESOURCE;
    }

    put_mac(&buf[0], dst);
    put_mac(&buf[6], src);
    pn_put_be16(&buf[12], 0x8100);
    pn_put_be16(&buf[14], 0xC000); /* PRI 6, VID 0 */
    pn_put_be16(&buf[16], 0x8892);
    pn_put_be16(&buf[18], frame_id);
    off = 20;

    for (i = 0; i < cr->len; i++) {
        buf[off + i] = 0;
    }

    for (i = 0; i < cr->entry_count; i++) {
        const pn_cfg_cr_entry_t *e = &cr->entries[i];
        if (iops_i >= PN_MAX_SUBMODULES || iocs_i >= PN_MAX_SUBMODULES) {
            return PN_ERR_NO_RESOURCE;
        }
        if (e->offset >= cr->len) {
            return PN_ERR_PROTOCOL;
        }
        if (e->kind == 0) {
            uint8_t v = 0x80;
            if (iops != 0) {
                v = iops[iops_i];
            }
            if ((uint32_t)e->offset + e->data_len + 1U > cr->len) {
                return PN_ERR_PROTOCOL;
            }
            if (e->data_len != 0) {
                uint16_t k;
                if ((uint32_t)data_off + e->data_len > total_len) {
                    return PN_ERR_PROTOCOL;
                }
                for (k = 0; k < e->data_len; k++) {
                    buf[off + e->offset + k] = data[data_off + k];
                }
                data_off = (uint16_t)(data_off + e->data_len);
            }
            /* IOPS 紧跟在数据之后（零数据对象即在该偏移处） */
            buf[off + e->offset + e->data_len] = v;
            iops_i++;
        } else {
            uint8_t v = 0x80;
            if (iocs != 0) {
                v = iocs[iocs_i];
            }
            buf[off + e->offset] = v;
            iocs_i++;
        }
    }

    pn_put_be16(&buf[off + cr->len], cycle_counter);
    buf[off + cr->len + 2] = data_status;
    buf[off + cr->len + 3] = transfer_status;
    *out_len = need;
    return PN_OK;
}

pn_status_t pn_frame_rt_parse(const uint8_t *frame, uint16_t len,
                              uint16_t expect_frame_id, const pn_cfg_cr_t *cr,
                              uint8_t *data, uint8_t *iops, uint8_t *iocs,
                              uint16_t *cycle_counter, uint8_t *data_status,
                              uint8_t *transfer_status)
{
    uint16_t need;
    uint16_t off;
    uint16_t i;
    uint16_t data_off = 0;
    uint16_t iops_i = 0;
    uint16_t iocs_i = 0;
    uint16_t total_len;

    if (frame == 0 || cr == 0 || cycle_counter == 0 || data_status == 0 ||
        transfer_status == 0) {
        return PN_ERR_PARAM;
    }
    need = (uint16_t)(PN_ETH_HDR_LEN + PN_VLAN_HDR_LEN + PN_RT_FRAMEID_LEN +
                      cr->len + PN_RT_TRAILER_LEN);
    if (len < need) {
        return PN_ERR_BOUNDS;
    }
    if (pn_get_be16(&frame[12]) != 0x8100) {
        return PN_ERR_PROTOCOL;
    }
    if (pn_get_be16(&frame[16]) != 0x8892) {
        return PN_ERR_PROTOCOL;
    }
    if (pn_get_be16(&frame[18]) != expect_frame_id) {
        return PN_ERR_PROTOCOL;
    }
    total_len = cr_data_total(cr);
    if (total_len > PN_MAX_IO_BYTES) {
        return PN_ERR_NO_RESOURCE;
    }
    if (data == 0 && total_len != 0) {
        return PN_ERR_PARAM;
    }
    off = 20;
    for (i = 0; i < cr->entry_count; i++) {
        const pn_cfg_cr_entry_t *e = &cr->entries[i];
        if (iops_i >= PN_MAX_SUBMODULES || iocs_i >= PN_MAX_SUBMODULES) {
            return PN_ERR_NO_RESOURCE;
        }
        if (e->offset >= cr->len) {
            return PN_ERR_PROTOCOL;
        }
        if (e->kind == 0) {
            if ((uint32_t)e->offset + e->data_len + 1U > cr->len) {
                return PN_ERR_PROTOCOL;
            }
            if (e->data_len != 0) {
                uint16_t k;
                if ((uint32_t)data_off + e->data_len > total_len) {
                    return PN_ERR_PROTOCOL;
                }
                for (k = 0; k < e->data_len; k++) {
                    data[data_off + k] = frame[off + e->offset + k];
                }
                data_off = (uint16_t)(data_off + e->data_len);
            }
            if (iops != 0) {
                iops[iops_i] = frame[off + e->offset + e->data_len];
            }
            iops_i++;
        } else {
            if (iocs != 0) {
                iocs[iocs_i] = frame[off + e->offset];
            }
            iocs_i++;
        }
    }
    *cycle_counter = pn_get_be16(&frame[off + cr->len]);
    *data_status = frame[off + cr->len + 2];
    *transfer_status = frame[off + cr->len + 3];
    return PN_OK;
}

uint16_t pn_frame_vlan_type(const uint8_t *frame, uint16_t len)
{
    if (frame == 0 || len < 14) {
        return 0;
    }
    if (pn_get_be16(&frame[12]) == 0x8100) {
        if (len < 18) {
            return 0;
        }
        return pn_get_be16(&frame[16]);
    }
    return 0;
}
