#ifndef PN_DCP_H
#define PN_DCP_H

/*
 * DCP 协议（纯 C99）
 */

#include "pn_master.h"

/* 由主循环调用：推进 DCP 状态机 */
pn_status_t pn_dcp_poll(pn_master_t *m);

/* 处理收到的二层帧；非 DCP 返回 PN_ERR_UNSUPPORTED */
pn_status_t pn_dcp_rx(pn_master_t *m, const uint8_t *frame, uint16_t len);

/* 独立 DCP 扫描（不依赖预配置设备表）：发送 Identify All，
 * 在 window_ms 内收集响应，每个响应调用一次 cb。 */
pn_status_t pn_dcp_scan_start(pn_master_t *m, pn_dcp_identity_cb cb,
                              void *user, uint32_t window_ms);
/* 按站名发送 Identify（name 非空），窗口内收集响应 */
pn_status_t pn_dcp_scan_start_named(pn_master_t *m, const char *name,
                                    pn_dcp_identity_cb cb, void *user,
                                    uint32_t window_ms);
/* 向指定设备 MAC 单播发送 Identify（dst==NULL 时用标准组播） */
pn_status_t pn_dcp_scan_start_to(pn_master_t *m, const pn_mac_t *dst,
                                 const char *name, pn_dcp_identity_cb cb,
                                 void *user, uint32_t window_ms);
pn_status_t pn_dcp_scan_poll(pn_master_t *m);
pn_status_t pn_dcp_scan_rx(pn_master_t *m, const uint8_t *frame, uint16_t len);

#endif /* PN_DCP_H */
