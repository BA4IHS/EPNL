#ifndef PN_BER_H
#define PN_BER_H

/*
 * BER 基础编解码（轻量，仅用于 SNMP）
 */

#include <stdint.h>
#include "pn_error.h"

/* 写入 BER 长度；返回写入字节数（0 表示失败） */
uint8_t pn_ber_put_len(uint8_t *buf, uint16_t cap, uint16_t len);

/* 写入 TLV；返回总字节数（0 表示失败） */
uint16_t pn_ber_put_tlv(uint8_t *buf, uint16_t cap, uint8_t tag,
                        const uint8_t *val, uint16_t vlen);

/* 写入 INTEGER（最小长度、二进制补码）；返回总字节数 */
uint16_t pn_ber_put_int(uint8_t *buf, uint16_t cap, int32_t v);

/* 写入 OID；返回总字节数 */
uint16_t pn_ber_put_oid(uint8_t *buf, uint16_t cap, const uint32_t *oid,
                        uint8_t oid_len);

/* 解析一个 TLV；成功返回消耗字节数，填充 tag/val/vlen */
uint16_t pn_ber_get_tlv(const uint8_t *buf, uint16_t len, uint8_t *tag,
                        const uint8_t **val, uint16_t *vlen);

/* 解析 INTEGER（最多 4 字节） */
pn_status_t pn_ber_get_int(const uint8_t *val, uint16_t vlen, int32_t *out);

/* 解析 OID */
pn_status_t pn_ber_get_oid(const uint8_t *val, uint16_t vlen, uint32_t *oid,
                           uint8_t *oid_len, uint8_t oid_cap);

#endif /* PN_BER_H */
