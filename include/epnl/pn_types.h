#ifndef PN_TYPES_H
#define PN_TYPES_H

/*
 * 基础类型与字节序工具（纯 C99）
 *
 * 职责：
 *   - MAC / IPv4 / UUID 的固定宽度表示；
 *   - 大端（网络序）与 little-endian 的显式读写；
 *   - 不包含任何 OS 头。
 *
 * 注意：
 *   - 不要将帧缓冲区强转为结构体指针；
 *   - 所有读取均逐字节进行。
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct {
    uint8_t b[6];
} pn_mac_t;

typedef struct {
    uint8_t b[4];
} pn_ipv4_t;

typedef struct {
    uint8_t b[16];
} pn_uuid_t;

static inline uint16_t pn_get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static inline uint32_t pn_get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static inline uint16_t pn_get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t pn_get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void pn_put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void pn_put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static inline void pn_put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static inline void pn_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline bool pn_mac_equal(const pn_mac_t *a, const pn_mac_t *b)
{
    uint8_t i;
    for (i = 0; i < 6; i++) {
        if (a->b[i] != b->b[i]) {
            return false;
        }
    }
    return true;
}

static inline bool pn_ip_equal(const pn_ipv4_t *a, const pn_ipv4_t *b)
{
    uint8_t i;
    for (i = 0; i < 4; i++) {
        if (a->b[i] != b->b[i]) {
            return false;
        }
    }
    return true;
}

#endif /* PN_TYPES_H */
