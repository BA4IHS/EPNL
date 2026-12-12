#ifndef PN_PORT_H
#define PN_PORT_H

/*
 * 端口抽象层（纯 C99）
 *
 * 协议核心不访问 socket/OS；所有 I/O 通过本接口。
 * 移植说明见 docs/porting.md。
 */

#include "pn_types.h"
#include "pn_error.h"

typedef struct pn_udp_handle {
    uint16_t local_port;
    uint8_t in_use;
} pn_udp_handle_t;

typedef struct pn_port {
    void *ctx;

    uint32_t (*now_ms)(void *ctx);

    pn_status_t (*eth_send)(void *ctx, const uint8_t *frame, uint16_t len);

    pn_status_t (*udp_open)(void *ctx, uint16_t local_port, pn_udp_handle_t *h);
    void (*udp_close)(void *ctx, pn_udp_handle_t *h);
    pn_status_t (*udp_send)(void *ctx, const pn_udp_handle_t *h,
                            const pn_ipv4_t *dst_ip, uint16_t dst_port,
                            const uint8_t *data, uint16_t len);

    uint16_t (*eth_rx_pop)(void *ctx, uint8_t *buf, uint16_t cap);
    uint16_t (*udp_rx_pop)(void *ctx, const pn_udp_handle_t *h,
                           pn_ipv4_t *src_ip, uint16_t *src_port,
                           uint8_t *buf, uint16_t cap);

    void (*log)(void *ctx, int level, const char *msg);

    void (*enter_critical)(void *ctx);
    void (*exit_critical)(void *ctx);
} pn_port_t;

#endif /* PN_PORT_H */
