#ifndef PN_CM_TEMPLATES_H
#define PN_CM_TEMPLATES_H

#include "epnl/pn_types.h"

typedef struct {
    const uint8_t *blocks;
    uint16_t len;
    pn_uuid_t orig_uuid;
} pn_cm_template_t;

extern const pn_cm_template_t g_pn_cm_write_v90;
extern const pn_cm_template_t g_pn_cm_write_sick1;
extern const pn_cm_template_t g_pn_cm_write_sick2;
extern const pn_cm_template_t g_pn_cm_write_et200_cc;
extern const pn_cm_template_t g_pn_cm_write_et200_tb;

#endif /* PN_CM_TEMPLATES_H */
