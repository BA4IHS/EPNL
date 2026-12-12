#ifndef PN_RPC_H
#define PN_RPC_H

/*
 * DCE/RPC connectionless 编解码（PROFINET CM 用）
 */

#include <stdint.h>
#include "pn_types.h"
#include "pn_error.h"

#define PN_RPC_HDR_LEN      80
#define PN_RPC_ARGS_LEN     20
#define PN_RPC_PTYPE_REQUEST 0
#define PN_RPC_PTYPE_PING    1
#define PN_RPC_PTYPE_RESPONSE 2
#define PN_RPC_PTYPE_WORKING 4
#define PN_RPC_PTYPE_FACK    9

typedef struct {
    uint8_t ptype;
    uint8_t flags1;
    /* 1=PNIO 大端（DREP=0x00），0=小端（DREP=0x10）。 */
    uint8_t big_endian;
    uint8_t opnum;
    uint32_t seq;
    pn_uuid_t object_uuid;
    pn_uuid_t iface_uuid;
    pn_uuid_t activity_uuid;
    const uint8_t *stub;
    uint16_t stub_len;
} pn_rpc_view_t;

/* 构建请求；blocks 为 PNIO 块序列（不含 20 字节参数头） */
pn_status_t pn_rpc_build_request(uint8_t *buf, uint16_t cap, uint8_t opnum,
                                 uint32_t seq, const pn_uuid_t *object_uuid,
                                 const pn_uuid_t *iface_uuid,
                                 const pn_uuid_t *activity_uuid,
                                 const uint8_t *blocks, uint16_t block_len,
                                 uint16_t *out_len);

/* 构建 Working/Ping/Response 头（无 PNIO 参数） */
pn_status_t pn_rpc_build_simple(uint8_t *buf, uint16_t cap, uint8_t ptype,
                                uint8_t opnum, uint32_t seq,
                                const pn_uuid_t *object_uuid,
                                const pn_uuid_t *iface_uuid,
                                const pn_uuid_t *activity_uuid,
                                uint16_t *out_len);

/* 解析请求/响应/保活 PDU */
pn_status_t pn_rpc_parse(const uint8_t *buf, uint16_t len, pn_rpc_view_t *v);

/* 构造 PROFINET 设备接口/控制器接口对象 UUID */
void pn_rpc_make_object_uuid(pn_uuid_t *out, uint16_t vendor_id,
                             uint16_t device_id, uint8_t prefix_0001);
void pn_rpc_make_activity_uuid(pn_uuid_t *out, const pn_uuid_t *ar_uuid,
                               const pn_mac_t *controller_mac, uint16_t counter);

#endif /* PN_RPC_H */
