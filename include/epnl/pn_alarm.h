#ifndef PN_ALARM_H
#define PN_ALARM_H

/*
 * 告警接收（纯 C99）
 */

#include "pn_master.h"

pn_status_t pn_alarm_rx(pn_master_t *m, const uint8_t *frame, uint16_t len);

#endif /* PN_ALARM_H */
