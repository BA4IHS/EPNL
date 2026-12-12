#ifndef PN_SNMP_H
#define PN_SNMP_H

/*
 * SNMP v1/v2c GET 与 GetNext（纯 C99）
 */

#include "pn_master.h"

pn_status_t pn_snmp_poll(pn_master_t *m);
pn_status_t pn_snmp_rx(pn_master_t *m, const pn_ipv4_t *src,
                       uint16_t src_port, const uint8_t *buf, uint16_t len);

#endif /* PN_SNMP_H */
