#ifndef PN_CFG_GENERATED_H
#define PN_CFG_GENERATED_H

#include <stdint.h>
#include "epnl/pn_types.h"

#define PN_CFG_DEVICE_COUNT 13
#define PN_CFG_PROFILE_COUNT 4

enum {
    PN_CFG_PROFILE_V90 = 0,
    PN_CFG_PROFILE_SICK = 1,
    PN_CFG_PROFILE_ET200_CC = 2,
    PN_CFG_PROFILE_ET200_TB = 3,
};

typedef struct {
    uint16_t offset;
    uint8_t  kind;      /* 0=iodata, 1=iocs */
    uint16_t api;
    uint16_t slot;
    uint16_t subslot;
    uint16_t data_len;  /* input/output bytes; 0 for iocs */
} pn_cfg_cr_entry_t;

typedef struct {
    uint16_t len;
    uint16_t frame_id;
    uint16_t entry_count;
    const pn_cfg_cr_entry_t *entries;
} pn_cfg_cr_t;

typedef struct {
    uint16_t subslot;
    uint32_t submodule_ident;
    uint16_t api;
    uint16_t input_len;
    uint16_t output_len;
    uint8_t  kind;      /* 0=virtual,1=submodule,2=interface,3=port */
    const char *name;
} pn_cfg_submodule_t;

typedef struct {
    uint16_t slot;
    uint32_t module_ident;
    uint16_t api;
    const char *name;
    uint16_t submodule_count;
    const pn_cfg_submodule_t *submodules;
} pn_cfg_module_t;

typedef struct {
    const char *station_name;
    pn_mac_t mac;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gateway;
    uint16_t vendor_id;
    uint16_t device_id;
    uint32_t dap_ident;
    uint8_t  profile_id;
    const pn_cfg_module_t *modules;
    uint16_t module_count;
    pn_uuid_t ar_uuid;
    uint16_t input_frame_id;
    uint16_t output_frame_id;
    uint16_t send_clock;
    uint16_t watchdog_factor;
    uint16_t data_hold_factor;
    uint16_t alarm_local_ref;
    uint16_t alarm_max_len;
    uint8_t  reduction_ratio;
    uint8_t  phase;
    uint32_t ar_properties;
    uint16_t connect_retry_ms;
    uint16_t dcp_retry_ms;
    uint32_t app_ready_timeout_ms;
    pn_cfg_cr_t input_cr;
    pn_cfg_cr_t output_cr;
} pn_cfg_device_t;

typedef struct {
    const char *station_name;
    pn_mac_t mac;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gateway;
    uint16_t vendor_id;
    uint16_t device_id;
} pn_cfg_controller_t;

extern const pn_cfg_device_t g_pn_cfg_devices[PN_CFG_DEVICE_COUNT];
extern const uint16_t g_pn_cfg_device_count;
extern const pn_cfg_controller_t g_pn_cfg_controller;

#endif /* PN_CFG_GENERATED_H */
