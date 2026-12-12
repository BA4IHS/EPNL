#ifndef PN_CM_H
#define PN_CM_H

/*
 * CM（Connect/Release/Read/Write/Control/I&M）与 AR 编排（纯 C99）
 */

#include "pn_master.h"

pn_status_t pn_cm_poll(pn_master_t *m);
pn_status_t pn_cm_rx(pn_master_t *m, const pn_ipv4_t *src, uint16_t src_port,
                     const uint8_t *buf, uint16_t len);
pn_status_t pn_cm_read_im(pn_master_t *m, uint16_t dev_idx,
                          uint16_t record_index);

/* 主动发送 AR Release；没有 AR 时直接标记为 RELEASED。 */
pn_status_t pn_cm_release(pn_master_t *m, uint16_t dev_idx);

/* 设备主动 abort 时的本地清理；不发送 Release。 */
void pn_cm_abort_ar(pn_master_t *m, uint16_t dev_idx);

#endif /* PN_CM_H */
