#ifndef PN_FRAME_H
#define PN_FRAME_H

/*
 * 以太网 / VLAN / PN-RT 帧编解码（纯 C99）
 */

#include <stdint.h>
#include "pn_types.h"
#include "pn_error.h"
#include "pn_cfg_generated.h"

#define PN_ETH_HDR_LEN      14
#define PN_VLAN_HDR_LEN     4
#define PN_RT_FRAMEID_LEN   2
#define PN_RT_TRAILER_LEN   4

/* 构建以太网 II 帧（无 VLAN） */
pn_status_t pn_eth_build(uint8_t *buf, uint16_t cap,
                         const pn_mac_t *dst, const pn_mac_t *src,
                         uint16_t ethertype, const uint8_t *payload,
                         uint16_t payload_len, uint16_t *out_len);

/* 构建 802.1Q 以太网帧 */
pn_status_t pn_eth_vlan_build(uint8_t *buf, uint16_t cap,
                              const pn_mac_t *dst, const pn_mac_t *src,
                              uint16_t tci, uint16_t ethertype,
                              const uint8_t *payload, uint16_t payload_len,
                              uint16_t *out_len);

/* 构建周期 RT 帧 */
pn_status_t pn_frame_rt_build(uint8_t *buf, uint16_t cap,
                              const pn_mac_t *dst, const pn_mac_t *src,
                              uint16_t frame_id, const pn_cfg_cr_t *cr,
                              const uint8_t *data, const uint8_t *iops,
                              const uint8_t *iocs, uint16_t cycle_counter,
                              uint8_t data_status, uint8_t transfer_status,
                              uint16_t *out_len);

/* 解析周期 RT 帧；成功时填充数据/状态/计数器 */
pn_status_t pn_frame_rt_parse(const uint8_t *frame, uint16_t len,
                              uint16_t expect_frame_id, const pn_cfg_cr_t *cr,
                              uint8_t *data, uint8_t *iops, uint8_t *iocs,
                              uint16_t *cycle_counter, uint8_t *data_status,
                              uint8_t *transfer_status);

/* 读取 VLAN 帧的以太类型（无 VLAN 时返回 0） */
uint16_t pn_frame_vlan_type(const uint8_t *frame, uint16_t len);

#endif /* PN_FRAME_H */
