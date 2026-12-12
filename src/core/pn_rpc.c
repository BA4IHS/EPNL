/*
 * 文件职责：
 *   - DCE/RPC connectionless 头（80 字节）与 PNIO 参数头（20 字节）编解码；
 *   - GUID 的 DCE 字节序与规范字节序转换；
 *   - Activity UUID 生成。
 *
 * 主要数据结构：
 *   - pn_rpc_view_t
 *
 * 修改入口：
 *   - 头部字段布局集中在 rpc_write_header / pn_rpc_parse。
 *
 * 排查清单：
 *   - object/interface/activity 是否按 DCE 混合字节序写入；
 *   - opnum/seq/frag len 偏移是否正确；
 *   - PNIO 参数是否为 little-endian。
 */

#include "epnl/pn_rpc.h"

static void put_dce_guid(uint8_t *p, const pn_uuid_t *u)
{
    p[0] = u->b[3]; p[1] = u->b[2]; p[2] = u->b[1]; p[3] = u->b[0];
    p[4] = u->b[5]; p[5] = u->b[4];
    p[6] = u->b[7]; p[7] = u->b[6];
    {
        uint8_t i;
        for (i = 8; i < 16; i++) {
            p[i] = u->b[i];
        }
    }
}

static void get_dce_guid(const uint8_t *p, pn_uuid_t *u)
{
    u->b[0] = p[3]; u->b[1] = p[2]; u->b[2] = p[1]; u->b[3] = p[0];
    u->b[4] = p[5]; u->b[5] = p[4];
    u->b[6] = p[7]; u->b[7] = p[6];
    {
        uint8_t i;
        for (i = 8; i < 16; i++) {
            u->b[i] = p[i];
        }
    }
}

void pn_rpc_make_object_uuid(pn_uuid_t *out, uint16_t vendor_id,
                             uint16_t device_id, uint8_t prefix_0001)
{
    static const uint8_t base[10] = {
        0xde, 0xa0, 0x00, 0x00, 0x6c, 0x97, 0x11, 0xd1, 0x82, 0x71
    };
    uint8_t i;
    for (i = 0; i < 10; i++) {
        out->b[i] = base[i];
    }
    out->b[10] = 0x00;
    out->b[11] = prefix_0001 ? 0x01 : 0x00;
    out->b[12] = (uint8_t)(device_id >> 8);
    out->b[13] = (uint8_t)device_id;
    out->b[14] = (uint8_t)(vendor_id >> 8);
    out->b[15] = (uint8_t)vendor_id;
}

void pn_rpc_make_activity_uuid(pn_uuid_t *out, const pn_uuid_t *ar_uuid,
                               const pn_mac_t *controller_mac, uint16_t counter)
{
    uint8_t i;
    uint32_t h = 0x811c9dc5UL;
    for (i = 0; i < 16; i++) {
        h = (h ^ ar_uuid->b[i]) * 16777619UL;
    }
    h = (h ^ counter) * 16777619UL;
    out->b[0] = (uint8_t)(h >> 24);
    out->b[1] = (uint8_t)(h >> 16);
    out->b[2] = (uint8_t)(h >> 8);
    out->b[3] = (uint8_t)h;
    out->b[4] = 0x00;
    out->b[5] = 0x01;
    out->b[6] = 0x10;
    out->b[7] = 0x10;
    out->b[8] = 0xa3;
    out->b[9] = 0xf0;
    for (i = 0; i < 6; i++) {
        out->b[10 + i] = controller_mac->b[i];
    }
}

static void put_args(uint8_t *p, uint16_t len)
{
    pn_put_le32(&p[0], len);
    pn_put_le32(&p[4], len);
    pn_put_le32(&p[8], len);
    pn_put_le32(&p[12], 0);
    pn_put_le32(&p[16], len);
}

static pn_status_t build_common(uint8_t *buf, uint16_t cap, uint8_t ptype,
                                uint8_t opnum, uint32_t seq,
                                const pn_uuid_t *object_uuid,
                                const pn_uuid_t *iface_uuid,
                                const pn_uuid_t *activity_uuid,
                                const uint8_t *stub, uint16_t stub_len,
                                uint16_t *out_len)
{
    uint16_t total;
    if (buf == 0 || object_uuid == 0 || iface_uuid == 0 ||
        activity_uuid == 0 || out_len == 0) {
        return PN_ERR_PARAM;
    }
    if (stub == 0 && stub_len != 0) {
        return PN_ERR_PARAM;
    }
    total = (uint16_t)(PN_RPC_HDR_LEN + stub_len);
    if (cap < total) {
        return PN_ERR_NO_RESOURCE;
    }
    buf[0] = 4;
    buf[1] = ptype;
    buf[2] = (ptype == PN_RPC_PTYPE_REQUEST) ? 0x20 : 0x00;
    buf[3] = 0;
    buf[4] = 0x10; buf[5] = 0x00; buf[6] = 0x00; buf[7] = 0x00;
    put_dce_guid(&buf[8], object_uuid);
    put_dce_guid(&buf[24], iface_uuid);
    put_dce_guid(&buf[40], activity_uuid);
    pn_put_le32(&buf[56], 0);
    pn_put_le32(&buf[60], 1);
    pn_put_le32(&buf[64], seq);
    pn_put_le16(&buf[68], opnum);
    pn_put_le16(&buf[70], 0xFFFF);
    pn_put_le16(&buf[72], 0xFFFF);
    pn_put_le16(&buf[74], stub_len);
    pn_put_le16(&buf[76], 0);
    buf[78] = 0;
    buf[79] = 0;
    if (stub_len != 0) {
        uint16_t i;
        for (i = 0; i < stub_len; i++) {
            buf[PN_RPC_HDR_LEN + i] = stub[i];
        }
    }
    *out_len = total;
    return PN_OK;
}

pn_status_t pn_rpc_build_request(uint8_t *buf, uint16_t cap, uint8_t opnum,
                                 uint32_t seq, const pn_uuid_t *object_uuid,
                                 const pn_uuid_t *iface_uuid,
                                 const pn_uuid_t *activity_uuid,
                                 const uint8_t *blocks, uint16_t block_len,
                                 uint16_t *out_len)
{
    uint8_t tmp[PN_RPC_ARGS_LEN + 1400];
    uint16_t total;
    if (block_len > sizeof(tmp) - PN_RPC_ARGS_LEN) {
        return PN_ERR_NO_RESOURCE;
    }
    if (block_len != 0 && blocks == 0) {
        return PN_ERR_PARAM;
    }
    put_args(tmp, block_len);
    if (block_len != 0) {
        uint16_t i;
        for (i = 0; i < block_len; i++) {
            tmp[PN_RPC_ARGS_LEN + i] = blocks[i];
        }
    }
    total = (uint16_t)(PN_RPC_ARGS_LEN + block_len);
    return build_common(buf, cap, PN_RPC_PTYPE_REQUEST, opnum, seq,
                        object_uuid, iface_uuid, activity_uuid,
                        tmp, total, out_len);
}

pn_status_t pn_rpc_build_simple(uint8_t *buf, uint16_t cap, uint8_t ptype,
                                uint8_t opnum, uint32_t seq,
                                const pn_uuid_t *object_uuid,
                                const pn_uuid_t *iface_uuid,
                                const pn_uuid_t *activity_uuid,
                                uint16_t *out_len)
{
    return build_common(buf, cap, ptype, opnum, seq, object_uuid, iface_uuid,
                        activity_uuid, 0, 0, out_len);
}

pn_status_t pn_rpc_parse(const uint8_t *buf, uint16_t len, pn_rpc_view_t *v)
{
    if (buf == 0 || v == 0) {
        return PN_ERR_PARAM;
    }
    if (len < PN_RPC_HDR_LEN) {
        return PN_ERR_BOUNDS;
    }
    if (buf[0] != 4) {
        return PN_ERR_PROTOCOL;
    }
    v->ptype = buf[1];
    v->flags1 = buf[2];
    /* DCE/RPC DREP：0x10=小端，0x00=大端。p-net 的 PNIO 响应使用大端。 */
    v->big_endian = (uint8_t)(((buf[4] & 0x10U) == 0U) ? 1U : 0U);
    if (v->big_endian != 0U) {
        v->seq = pn_get_be32(&buf[64]);
        v->opnum = (uint8_t)pn_get_be16(&buf[68]);
    } else {
        v->seq = pn_get_le32(&buf[64]);
        v->opnum = (uint8_t)pn_get_le16(&buf[68]);
    }
    get_dce_guid(&buf[8], &v->object_uuid);
    get_dce_guid(&buf[24], &v->iface_uuid);
    get_dce_guid(&buf[40], &v->activity_uuid);
    v->stub = &buf[PN_RPC_HDR_LEN];
    v->stub_len = (uint16_t)(len - PN_RPC_HDR_LEN);
    return PN_OK;
}
