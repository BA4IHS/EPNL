#ifndef PN_LLDP_H
#define PN_LLDP_H

/*
 * LLDP 与拓扑（纯 C99）
 */

#include "pn_master.h"

pn_status_t pn_lldp_poll(pn_master_t *m);
pn_status_t pn_lldp_rx(pn_master_t *m, const uint8_t *frame, uint16_t len);

#endif /* PN_LLDP_H */
