#ifndef PN_RT_H
#define PN_RT_H

/*
 * 周期 RT IO（纯 C99）
 */

#include "pn_master.h"

void pn_rt_init_ar(pn_master_t *m, pn_ar_t *ar);
void pn_rt_poll(pn_master_t *m);
pn_status_t pn_rt_rx(pn_master_t *m, const uint8_t *frame, uint16_t len);

#endif /* PN_RT_H */
