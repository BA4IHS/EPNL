/*
 * 文件职责：
 *   - SNMP 所需的 BER 长度、TLV、INTEGER、OID 编码与解析。
 *
 * 主要数据结构：
 *   - 无全局状态；输入输出均为字节缓冲。
 *
 * 修改入口：
 *   - 新增 SNMP 值类型时扩展解析函数。
 *
 * 排查清单：
 *   - 长度字段是否使用短/长形式；
 *   - OID 首字节是否为 40*x+y；
 *   - 解析是否严格检查剩余长度。
 */

#include "epnl/pn_ber.h"

uint8_t pn_ber_put_len(uint8_t *buf, uint16_t cap, uint16_t len)
{
    if (buf == 0) {
        return 0;
    }
    if (len < 0x80U) {
        if (cap < 1) {
            return 0;
        }
        buf[0] = (uint8_t)len;
        return 1;
    }
    if (len <= 0xFFU) {
        if (cap < 2) {
            return 0;
        }
        buf[0] = 0x81;
        buf[1] = (uint8_t)len;
        return 2;
    }
    if (cap < 3) {
        return 0;
    }
    buf[0] = 0x82;
    buf[1] = (uint8_t)(len >> 8);
    buf[2] = (uint8_t)len;
    return 3;
}

uint16_t pn_ber_put_tlv(uint8_t *buf, uint16_t cap, uint8_t tag,
                        const uint8_t *val, uint16_t vlen)
{
    uint8_t lbuf[3];
    uint8_t llen;
    uint16_t total;
    uint16_t i;

    if (buf == 0) {
        return 0;
    }
    llen = pn_ber_put_len(lbuf, sizeof(lbuf), vlen);
    if (llen == 0) {
        return 0;
    }
    total = (uint16_t)(1 + llen + vlen);
    if (cap < total) {
        return 0;
    }
    buf[0] = tag;
    for (i = 0; i < llen; i++) {
        buf[1 + i] = lbuf[i];
    }
    if (vlen != 0) {
        if (val == 0) {
            return 0;
        }
        for (i = 0; i < vlen; i++) {
            buf[1 + llen + i] = val[i];
        }
    }
    return total;
}

uint16_t pn_ber_put_int(uint8_t *buf, uint16_t cap, int32_t v)
{
    uint8_t tmp[4];
    uint8_t n = 0;
    uint32_t u;

    if (buf == 0) {
        return 0;
    }
    if (v >= -128 && v <= 127) {
        tmp[0] = (uint8_t)(v & 0xFF);
        n = 1;
    } else {
        u = (uint32_t)v;
        tmp[0] = (uint8_t)(u >> 24);
        tmp[1] = (uint8_t)(u >> 16);
        tmp[2] = (uint8_t)(u >> 8);
        tmp[3] = (uint8_t)u;
        n = 4;
    }
    return pn_ber_put_tlv(buf, cap, 0x02, tmp, n);
}

uint16_t pn_ber_put_oid(uint8_t *buf, uint16_t cap, const uint32_t *oid,
                        uint8_t oid_len)
{
    uint8_t tmp[64];
    uint16_t n = 0;
    uint8_t i;

    if (buf == 0 || oid == 0 || oid_len < 2) {
        return 0;
    }
    tmp[n++] = (uint8_t)(oid[0] * 40U + oid[1]);
    for (i = 2; i < oid_len; i++) {
        uint32_t v = oid[i];
        uint8_t tmp2[5];
        uint8_t k = 0;
        do {
            tmp2[k++] = (uint8_t)(v & 0x7FU);
            v >>= 7;
        } while (v != 0 && k < sizeof(tmp2));
        while (k > 0) {
            k--;
            if (n >= sizeof(tmp)) {
                return 0;
            }
            tmp[n++] = (uint8_t)(tmp2[k] | (k != 0 ? 0x80U : 0x00U));
        }
    }
    return pn_ber_put_tlv(buf, cap, 0x06, tmp, n);
}

uint16_t pn_ber_get_tlv(const uint8_t *buf, uint16_t len, uint8_t *tag,
                        const uint8_t **val, uint16_t *vlen)
{
    uint8_t l;
    uint16_t v;
    uint16_t idx = 1;

    if (buf == 0 || len < 2 || tag == 0 || val == 0 || vlen == 0) {
        return 0;
    }
    *tag = buf[0];
    l = buf[1];
    if ((l & 0x80U) == 0) {
        v = l;
        idx = 2;
    } else {
        uint8_t n = (uint8_t)(l & 0x7FU);
        if (n == 0 || n > 2 || (uint32_t)2 + n > len) {
            return 0;
        }
        v = 0;
        while (n > 0) {
            v = (uint16_t)((v << 8) | buf[idx]);
            idx++;
            n--;
        }
    }
    if ((uint32_t)idx + v > len) {
        return 0;
    }
    *val = &buf[idx];
    *vlen = v;
    return (uint16_t)(idx + v);
}

pn_status_t pn_ber_get_int(const uint8_t *val, uint16_t vlen, int32_t *out)
{
    uint16_t i;
    int32_t v = 0;
    if (val == 0 || out == 0 || vlen == 0 || vlen > 4) {
        return PN_ERR_PARAM;
    }
    if ((val[0] & 0x80U) != 0) {
        v = -1;
    }
    for (i = 0; i < vlen; i++) {
        v = (int32_t)((v << 8) | val[i]);
    }
    *out = v;
    return PN_OK;
}

pn_status_t pn_ber_get_oid(const uint8_t *val, uint16_t vlen, uint32_t *oid,
                           uint8_t *oid_len, uint8_t oid_cap)
{
    uint16_t i = 0;
    uint8_t n = 0;
    uint32_t acc = 0;
    uint8_t started = 0;

    if (val == 0 || vlen == 0 || oid == 0 || oid_len == 0 || oid_cap < 2) {
        return PN_ERR_PARAM;
    }
    oid[n++] = val[0] / 40U;
    oid[n++] = val[0] % 40U;
    i = 1;
    while (i < vlen) {
        uint8_t b = val[i++];
        if (!started) {
            acc = 0;
            started = 1;
        }
        acc = (acc << 7) | (b & 0x7FU);
        if ((b & 0x80U) == 0) {
            if (n >= oid_cap) {
                return PN_ERR_NO_RESOURCE;
            }
            oid[n++] = acc;
            started = 0;
        }
    }
    if (started) {
        return PN_ERR_PROTOCOL;
    }
    *oid_len = n;
    return PN_OK;
}
