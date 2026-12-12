#ifndef PN_MASTER_H
#define PN_MASTER_H

/*
 * 主站公共 API（纯 C99）
 *
 * 设计要点：
 *   - 调用方静态分配 pn_master_t；
 *   - 单线程 poll；不使用线程/锁/sleep；
 *   - 所有收发经 pn_port；
 *   - 设备/AR 容量由 pn_config.h 限定。
 */

#include <stdint.h>
#include <stdbool.h>

#include "pn_types.h"
#include "pn_error.h"
#include "pn_config.h"
#include "pn_port.h"
#include "pn_cfg_generated.h"

typedef enum {
    PN_DEV_UNKNOWN = 0,
    PN_DEV_DCP_IDENTIFY,
    PN_DEV_IDENTIFIED,
    PN_DEV_CONNECTING,
    PN_DEV_CONNECTED,
    PN_DEV_PARAMETERIZING,
    PN_DEV_PRM_END,
    PN_DEV_WAIT_APP_READY,
    PN_DEV_RUN,
    PN_DEV_STOPPING,
    PN_DEV_RELEASED,
    PN_DEV_ERROR
} pn_device_state_t;

typedef enum {
    PN_EV_DEVICE_STATE = 0,
    PN_EV_DCP_RESULT,
    PN_EV_IM_RESULT,
    PN_EV_ALARM,
    PN_EV_SNMP_RESULT,
    PN_EV_TOPOLOGY_CHANGED,
    PN_EV_ERROR,
    /* Identify All 收集窗口结束。detail=收到的响应数。 */
    PN_EV_DCP_DONE
} pn_event_type_t;

typedef struct {
    pn_event_type_t type;
    /* 0xFFFF 表示不是预配置设备（例如扫描发现的目标）。 */
    uint16_t device_index;
    pn_status_t status;
    /* PN_EV_DCP_RESULT：低 8 位为 BlockError；bit8=ServiceType 错误位；
     * bit9=响应缺少 Control/Response 块。 */
    uint32_t detail;
} pn_event_t;

typedef void (*pn_event_cb_t)(void *user, const pn_event_t *ev);

typedef struct {
    const pn_cfg_controller_t *controller;
    const pn_cfg_device_t *devices;
    uint16_t device_count;
    pn_event_cb_t event_cb;
    void *user;
} pn_master_config_t;

/* I&M 解析结果（原始记录保存在 data 中） */
typedef struct {
    uint8_t valid;
    uint16_t index;
    uint16_t len;
    uint8_t data[PN_MAX_ALARM_DATA];
    /* IM0 常用字段（存在时填充） */
    uint16_t vendor_id;
    uint16_t device_id;
    char order_id[32];
    char serial_number[32];
    uint16_t hw_revision;
    uint8_t sw_revision[4];
} pn_im_info_t;

/* DCP 事务 */
typedef enum {
    PN_DCP_IDLE = 0,
    PN_DCP_IDENTIFY_ALL,
    PN_DCP_IDENTIFY_NAME,
    PN_DCP_SET_IP,
    PN_DCP_SET_NAME,
    PN_DCP_FLASH_LED,
    PN_DCP_FACTORY_RESET
} pn_dcp_mode_t;

typedef struct {
    pn_dcp_mode_t mode;
    uint8_t active;
    uint8_t target_device;
    uint32_t xid;
    uint8_t retries;
    uint32_t next_ms;
    uint32_t done_ms;       /* Identify All 收集窗口结束时刻 */
    uint16_t retry_ms;      /* 当前事务的重发间隔 */
    uint16_t resp_count;    /* Identify All 收到的响应数 */
    uint8_t has_block_error;
    uint8_t block_error;
    uint16_t tx_len;
    uint8_t tx[PN_MAX_FRAME];
    uint8_t permanent;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gateway;
    char station[PN_MAX_STATION_NAME];
    pn_mac_t target_mac;
} pn_dcp_state_t;

/* 每设备 RPC 事务 */
typedef struct {
    uint8_t active;
    uint8_t opnum;
    uint8_t step;
    uint8_t retries;
    uint8_t expect_response;
    uint16_t seq;
    uint16_t tx_len;
    uint16_t rx_len;
    uint32_t deadline_ms;
    uint8_t tx[PN_MAX_TXN_BYTES];
    uint8_t rx[PN_MAX_TXN_BYTES];
} pn_txn_t;

/* AR 运行期 */
typedef struct {
    uint8_t used;
    uint8_t device_index;
    uint8_t phase; /* 0=connect,1=param,2=prmend,3=wait_app,4=run,5=error */
    uint16_t session_key;
    pn_uuid_t uuid;
    uint16_t input_frame_id;
    uint16_t output_frame_id;
    uint16_t input_len;
    uint16_t output_len;
    uint8_t in_data[PN_MAX_IO_BYTES];
    uint8_t out_data[PN_MAX_IO_BYTES];
    /* 输入帧：设备提供的输入 IOPS，以及设备对输出数据的 IOCS */
    uint8_t in_iops[PN_MAX_SUBMODULES];
    uint8_t in_iocs[PN_MAX_SUBMODULES];
    /* 输出帧：控制器提供的输出 IOPS，以及控制器对输入数据的 IOCS */
    uint8_t out_iops[PN_MAX_SUBMODULES];
    uint8_t out_iocs[PN_MAX_SUBMODULES];
    uint16_t cycle_counter;
    uint16_t rx_cycle_counter;
    uint8_t last_data_status;
    uint8_t last_transfer_status;
    uint8_t provider_run;
    uint8_t app_ready;
    uint8_t module_diff;
    uint8_t wd_lost;
    uint8_t stop_sent;      /* stop 后已发送一帧 ProviderRun=0 */
    uint32_t last_tx_ms;
    uint32_t next_tx_ms;
    uint32_t last_rx_ms;
    uint32_t wd_errors;
    uint32_t in_cycles;
    uint32_t out_cycles;
} pn_ar_t;

/* 设备运行期 */
typedef struct {
    const pn_cfg_device_t *cfg;
    pn_device_state_t state;
    pn_status_t last_error;
    uint8_t ar_index;
    uint16_t session_key;
    uint8_t connect_attempts;
    uint8_t dcp_identified;
    uint8_t connected;
    uint8_t app_ready;
    uint8_t app_ready_retries;
    uint8_t module_diff;
    uint8_t im_mask;
    uint8_t write_index;
    uint8_t im_index;
    uint8_t release_sent;
    uint32_t release_deadline_ms;
    /* 运行期身份（DCP Set 后可更新） */
    pn_mac_t mac;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gateway;
    char station_name[PN_MAX_STATION_NAME];
    uint16_t dcp_xid;
    uint32_t dcp_next_ms;
    uint32_t state_since_ms;
    uint32_t connect_retry_ms;
    uint32_t retry_at;
    uint32_t app_ready_deadline;
    pn_txn_t txn;
    pn_im_info_t im[4];
    uint32_t stats_in;
    uint32_t stats_out;
} pn_device_rt_t;

/* 告警 */
typedef enum {
    PN_ALARM_AR_ABORT = 0,
    PN_ALARM_DIAGNOSIS,
    PN_ALARM_PULL,
    PN_ALARM_PLUG,
    PN_ALARM_UNKNOWN
} pn_alarm_kind_t;

typedef struct {
    pn_alarm_kind_t kind;
    uint16_t device_index;
    uint16_t alarm_type;
    uint16_t dst_endpoint;
    uint16_t src_endpoint;
    uint16_t sequence;
    uint32_t api;
    uint16_t slot;
    uint16_t subslot;
    uint32_t module_ident;
    uint32_t submodule_ident;
    uint8_t data[PN_MAX_ALARM_DATA];
    uint16_t data_len;
    uint16_t error_code;
    uint16_t error_decode;
    uint16_t error_code1;
    uint16_t error_code2;
} pn_alarm_t;

/* LLDP 邻居 */
typedef struct {
    pn_mac_t local_port_mac;
    uint16_t local_port;
    pn_mac_t remote_chassis_mac;
    char remote_station[PN_MAX_STATION_NAME];
    char remote_port[PN_MAX_PORT_NAME];
    uint16_t ttl_s;
    uint8_t direction;
} pn_lldp_neighbor_t;

/* SNMP */
typedef enum { PN_SNMP_V1 = 0, PN_SNMP_V2C = 1 } pn_snmp_version_t;
typedef enum { PN_SNMP_GET = 0, PN_SNMP_GETNEXT = 1 } pn_snmp_op_t;

typedef struct {
    pn_ipv4_t dst_ip;
    uint16_t dst_port;
    pn_snmp_version_t version;
    pn_snmp_op_t op;
    const char *community;
    uint32_t oid[PN_MAX_OID_LEN];
    uint8_t oid_len;
} pn_snmp_req_t;

typedef struct {
    pn_status_t status;
    pn_snmp_version_t version;
    pn_snmp_op_t op;
    uint8_t error_status;
    uint8_t error_index;
    uint8_t value_type;
    uint32_t oid[PN_MAX_OID_LEN];
    uint8_t oid_len;
    uint8_t value[PN_MAX_SNMP_VALUE];
    uint16_t value_len;
} pn_snmp_result_t;

typedef void (*pn_snmp_cb_t)(void *user, const pn_snmp_result_t *res);

/* DCP 扫描结果（不依赖预配置设备表） */
typedef struct {
    pn_mac_t mac;
    pn_ipv4_t ip;
    pn_ipv4_t mask;
    pn_ipv4_t gateway;
    char station[PN_MAX_STATION_NAME];
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t role;
    uint8_t has_ip;
    uint8_t has_name;
} pn_dcp_identity_t;

typedef void (*pn_dcp_identity_cb)(void *user, const pn_dcp_identity_t *id);

typedef struct {
    uint8_t active;
    uint8_t retries;
    uint16_t tx_len;
    uint16_t rx_len;
    uint16_t request_id;
    uint32_t deadline_ms;
    char community[32];
    pn_snmp_req_t req;
    pn_snmp_cb_t cb;
    void *user;
    uint8_t tx[PN_MAX_TXN_BYTES];
    uint8_t rx[PN_MAX_TXN_BYTES];
} pn_snmp_state_t;

typedef struct pn_master {
    const pn_master_config_t *cfg;
    const pn_port_t *port;
    pn_udp_handle_t udp_server;
    pn_udp_handle_t udp_client;
    pn_udp_handle_t udp_snmp;
    uint8_t started;
    uint8_t provider_run;
    uint8_t scan_index;
    uint8_t scan_done;
    uint8_t scan_active;
    uint8_t scan_has_name;
    uint8_t scan_has_dst;
    uint32_t scan_xid;
    uint32_t scan_prev_xid;
    pn_mac_t scan_dst_mac;
    uint32_t scan_next_ms;
    uint32_t scan_until_ms;
    char scan_name[PN_MAX_STATION_NAME];
    pn_dcp_identity_cb scan_cb;
    void *scan_user;
    uint32_t now_ms;
    uint16_t device_count;
    /* 诊断计数（扫描/被动模式用） */
    uint32_t stat_pn_frames;
    uint32_t stat_dcp_frames;
    uint32_t stat_rt_frames;
    uint32_t stat_lldp_frames;

    pn_device_rt_t devices[PN_MAX_DEVICES];
    pn_ar_t ars[PN_MAX_AR];

    pn_dcp_state_t dcp;

    pn_alarm_t alarms[PN_MAX_ALARMS];
    uint16_t alarm_count;

    pn_lldp_neighbor_t lldp[PN_MAX_LLDP_NEIGHBORS];
    uint16_t lldp_count;
    uint32_t lldp_next_ms;

    pn_snmp_state_t snmp;

    uint8_t rx_frame[PN_MAX_FRAME];
    uint8_t tx_frame[PN_MAX_FRAME];
} pn_master_t;

/* 初始化与主循环 */
pn_status_t pn_master_init(pn_master_t *m, const pn_master_config_t *cfg,
                           const pn_port_t *port);
void pn_master_poll(pn_master_t *m);
pn_status_t pn_master_start(pn_master_t *m);
pn_status_t pn_master_stop(pn_master_t *m);

/* 设备查询 */
uint16_t pn_master_device_count(const pn_master_t *m);
const pn_device_rt_t *pn_master_device(const pn_master_t *m, uint16_t idx);

/* IO */
pn_status_t pn_master_io_buffers(pn_master_t *m, uint16_t dev_idx,
                                 uint8_t **inputs, uint16_t *input_len,
                                 uint8_t **outputs, uint16_t *output_len);
void pn_master_set_provider_run(pn_master_t *m, bool run);

/* DCP */
pn_status_t pn_dcp_identify_all(pn_master_t *m);
pn_status_t pn_dcp_identify_name(pn_master_t *m, const char *station_name);
pn_status_t pn_dcp_set_ip(pn_master_t *m, const pn_mac_t *mac,
                          const pn_ipv4_t *ip, const pn_ipv4_t *mask,
                          const pn_ipv4_t *gateway, bool permanent);
pn_status_t pn_dcp_set_name(pn_master_t *m, const pn_mac_t *mac,
                            const char *station_name, bool permanent);
pn_status_t pn_dcp_flash_led(pn_master_t *m, const pn_mac_t *mac);
pn_status_t pn_dcp_factory_reset(pn_master_t *m, const pn_mac_t *mac);

/* I&M */
pn_status_t pn_master_read_im(pn_master_t *m, uint16_t dev_idx,
                              uint16_t record_index);
const pn_im_info_t *pn_master_im(const pn_master_t *m, uint16_t dev_idx,
                                 uint16_t record_index);

/* 告警 */
uint16_t pn_master_alarm_count(const pn_master_t *m);
const pn_alarm_t *pn_master_alarm_get(const pn_master_t *m, uint16_t i);
pn_status_t pn_master_alarm_ack(pn_master_t *m, uint16_t sequence);

/* LLDP 拓扑 */
uint16_t pn_master_lldp_neighbor_count(const pn_master_t *m);
const pn_lldp_neighbor_t *pn_master_lldp_neighbor(const pn_master_t *m,
                                                  uint16_t i);

/* SNMP */
pn_status_t pn_snmp_request(pn_master_t *m, const pn_snmp_req_t *req,
                            pn_snmp_cb_t cb, void *user);

#endif /* PN_MASTER_H */
