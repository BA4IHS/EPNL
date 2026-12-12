# 公共 API

汇总头：`include/epnl/epnl.h`。各模块头文件均可单独包含。

## 1. 模型

- 调用方静态分配 `pn_master_t`；库不在运行期分配内存。
- 单线程轮询：`pn_master_poll()` 推进状态机，并从 `pn_port_t` 的接收队列取帧。
- 示例配置为编译期常量：`src/config/generated/pn_cfg_generated.h` 中的
  `g_pn_cfg_controller`、`g_pn_cfg_devices`、`PN_CFG_DEVICE_COUNT`；
  `pn_master_config_t` 接受指向此类静态表的指针。
- 需要报告结果的函数返回 `pn_status_t`（`include/epnl/pn_error.h`）；
  查询函数可能返回计数、指针或直接填充调用方结构。

## 2. 初始化与主循环

```c
pn_status_t pn_master_init(pn_master_t *m,
                           const pn_master_config_t *cfg,
                           const pn_port_t *port);
void        pn_master_poll(pn_master_t *m);
pn_status_t pn_master_start(pn_master_t *m);
pn_status_t pn_master_stop(pn_master_t *m);
```

- `pn_master_init`：校验配置、初始化静态池，并打开 UDP 端口 34964、49152、
  49153；端口打开失败时返回错误。
- `pn_master_start`：启动自动流程（DCP 发现 → AR 建立 → 参数化 → 运行）。
- `pn_master_stop`：发起停止与 AR Release；仍需继续调用 `pn_master_poll`
  推进释放流程。
- `pn_master_poll`：不阻塞、不睡眠；建议调用间隔不大于 1 ms。

`pn_master_config_t`（`include/epnl/pn_master.h`）：

```c
typedef struct {
    const pn_cfg_controller_t *controller;
    const pn_cfg_device_t *devices;
    uint16_t device_count;
    pn_event_cb_t event_cb;
    void *user;
} pn_master_config_t;
```

初始化示例：

```c
static pn_master_t g_master;

static const pn_master_config_t g_config = {
    &g_pn_cfg_controller,
    g_pn_cfg_devices,
    PN_CFG_DEVICE_COUNT,
    on_event,
    0
};

pn_master_init(&g_master, &g_config, &g_port);
```

## 3. 设备状态查询

```c
uint16_t pn_master_device_count(const pn_master_t *m);
const pn_device_rt_t *pn_master_device(const pn_master_t *m, uint16_t idx);
```

`pn_device_rt_t` 在 `include/epnl/pn_master.h` 中定义，常用字段包括
`state`、`last_error`、`mac`、`ip`、`station_name`、`stats_in`、`stats_out`。

`pn_device_state_t` 取值：`PN_DEV_UNKNOWN`、`PN_DEV_DCP_IDENTIFY`、
`PN_DEV_IDENTIFIED`、`PN_DEV_CONNECTING`、`PN_DEV_CONNECTED`、
`PN_DEV_PARAMETERIZING`、`PN_DEV_PRM_END`、`PN_DEV_WAIT_APP_READY`、
`PN_DEV_RUN`、`PN_DEV_STOPPING`、`PN_DEV_RELEASED`、`PN_DEV_ERROR`。

## 4. IO 数据

整设备缓冲区：

```c
pn_status_t pn_master_io_buffers(pn_master_t *m, uint16_t dev_idx,
                                 uint8_t **inputs, uint16_t *input_len,
                                 uint8_t **outputs, uint16_t *output_len);
void        pn_master_set_provider_run(pn_master_t *m, bool run);
```

- 输入缓冲由核心在收到周期帧时更新，调用方只读。
- 输出缓冲由调用方写，核心在下一个周期发送。
- 长度来自生成的 CR 表；不得越界写。

子模块级访问（`include/epnl/pn_io.h`）：

```c
pn_status_t pn_master_io_submodule(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot,
                                   pn_io_submodule_t *view);
pn_status_t pn_master_read_input(pn_master_t *m, uint16_t dev_idx,
                                 uint16_t api, uint16_t slot,
                                 uint16_t subslot, uint8_t *buf,
                                 uint16_t cap, uint16_t *out_len,
                                 uint8_t *iops, uint8_t *iocs);
pn_status_t pn_master_write_output(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot, const uint8_t *buf,
                                   uint16_t len, uint8_t iops,
                                   uint8_t *iocs);
pn_status_t pn_master_set_input_iocs(pn_master_t *m, uint16_t dev_idx,
                                     uint16_t api, uint16_t slot,
                                     uint16_t subslot, uint8_t iocs);
pn_status_t pn_master_io_state(pn_master_t *m, uint16_t dev_idx,
                               pn_io_state_t *state);
```

- 地址映射来自生成的 CR 表，不在代码中硬编码设备地址。
- `pn_master_io_submodule` 返回指向 AR 缓冲区的零拷贝视图。
- 输入 I：设备提供 IOPS，控制器可设置消费状态 IOCS。
- 输出 Q：控制器提供 IOPS，设备消费状态 IOCS 可读。
- 设备未进入 RUN、无 AR 或尚未收到输入帧时返回 `PN_ERR_NOT_READY`；
  长度不符返回 `PN_ERR_BOUNDS`。

## 5. DCP

```c
pn_status_t pn_dcp_identify_all(pn_master_t *m);
pn_status_t pn_dcp_identify_name(pn_master_t *m, const char *station_name);
pn_status_t pn_dcp_set_ip(pn_master_t *m, const pn_mac_t *mac,
                          const pn_ipv4_t *ip, const pn_ipv4_t *mask,
                          const pn_ipv4_t *gateway, bool permanent);
pn_status_t pn_dcp_set_name(pn_master_t *m, const pn_mac_t *mac,
                            const char *station_name, bool permanent);
pn_status_t pn_dcp_flash_led(pn_master_t *m, const pn_mac_t *mac);
pn_status_t pn_dcp_factory_reset(pn_master_t *m, const pn_mac_t *mac);
```

- 异步：结果通过 `PN_EV_DCP_RESULT` 事件返回。
- Set 可作用于未预配置、扫描发现的 MAC；此时事件 `device_index = 0xFFFF`。
- `PN_EV_DCP_RESULT.detail`：低 8 位为 BlockError；bit8 为 ServiceType
  错误位；bit9 表示响应缺少 Control/Response 块。
- `pn_dcp_factory_reset` 当前返回 `PN_ERR_UNSUPPORTED`。

独立扫描（`include/epnl/pn_dcp.h`，不依赖预配置设备表）：

```c
pn_status_t pn_dcp_scan_start(pn_master_t *m, pn_dcp_identity_cb cb,
                              void *user, uint32_t window_ms);
pn_status_t pn_dcp_scan_start_named(pn_master_t *m, const char *name,
                                    pn_dcp_identity_cb cb, void *user,
                                    uint32_t window_ms);
pn_status_t pn_dcp_scan_start_to(pn_master_t *m, const pn_mac_t *dst,
                                 const char *name, pn_dcp_identity_cb cb,
                                 void *user, uint32_t window_ms);
```

每个响应调用一次 `pn_dcp_identity_cb`；结果结构 `pn_dcp_identity_t` 含 MAC、
IP、掩码、网关、站名、VendorID、DeviceID 与角色。

## 6. I&M

```c
pn_status_t pn_master_read_im(pn_master_t *m, uint16_t dev_idx,
                              uint16_t record_index);
const pn_im_info_t *pn_master_im(const pn_master_t *m, uint16_t dev_idx,
                                 uint16_t record_index);
```

使用 Indexed Record Read 逐条读取；结果缓存于设备上下文。厂商私有块保留原始
数据；IM0 常用字段在可解析时填充。

## 7. 告警

```c
uint16_t pn_master_alarm_count(const pn_master_t *m);
const pn_alarm_t *pn_master_alarm_get(const pn_master_t *m, uint16_t i);
pn_status_t pn_master_alarm_ack(pn_master_t *m, uint16_t sequence);
```

- 告警进入固定队列；队列满返回 `PN_ERR_NO_RESOURCE` 并计数。
- `pn_master_alarm_ack` 目前只做本地标记，不发送网络 ACK。
- AR abort 告警会驱动本地 AR 清理。

## 8. LLDP 拓扑

```c
uint16_t pn_master_lldp_neighbor_count(const pn_master_t *m);
const pn_lldp_neighbor_t *pn_master_lldp_neighbor(const pn_master_t *m,
                                                  uint16_t i);
```

`pn_lldp_neighbor_t` 含本地端口 MAC/编号、远端 Chassis MAC、远端站名/端口、
TTL 与方向。只提供邻居表查询，不做工程组态拓扑校验。

## 9. SNMP

```c
pn_status_t pn_snmp_request(pn_master_t *m, const pn_snmp_req_t *req,
                            pn_snmp_cb_t cb, void *user);
```

- 支持 v1/v2c GET 与 GetNext；不做 SET/v3。
- `community` 由调用方提供，不硬编码。
- 结果通过 `pn_snmp_cb_t` 回调返回。

请求与结果结构定义在 `include/epnl/pn_master.h`：

```c
typedef struct {
    pn_ipv4_t dst_ip;
    uint16_t dst_port;
    pn_snmp_version_t version;
    pn_snmp_op_t op;
    const char *community;
    uint32_t oid[PN_MAX_OID_LEN];
    uint8_t oid_len;
} pn_snmp_req_t;
```

## 10. 事件

```c
typedef enum {
    PN_EV_DEVICE_STATE = 0,
    PN_EV_DCP_RESULT,
    PN_EV_IM_RESULT,
    PN_EV_ALARM,
    PN_EV_SNMP_RESULT,
    PN_EV_TOPOLOGY_CHANGED,
    PN_EV_ERROR,
    PN_EV_DCP_DONE
} pn_event_type_t;

typedef struct {
    pn_event_type_t type;
    uint16_t device_index;   /* 0xFFFF 表示非预配置设备 */
    pn_status_t status;
    uint32_t detail;
} pn_event_t;

typedef void (*pn_event_cb_t)(void *user, const pn_event_t *ev);
```

`PN_EV_DCP_DONE` 在 Identify All 收集窗口结束时产生，`detail` 为收到的响应数。
回调在 `pn_master_poll` 内执行；回调中不得递归调用 `pn_master_poll`。

## 11. 错误码

```c
typedef enum {
    PN_OK = 0,
    PN_ERR_PARAM = 1,
    PN_ERR_STATE = 2,
    PN_ERR_NO_RESOURCE = 3,
    PN_ERR_TIMEOUT = 4,
    PN_ERR_PROTOCOL = 5,
    PN_ERR_CHECKSUM = 6,
    PN_ERR_IO = 7,
    PN_ERR_NOT_READY = 8,
    PN_ERR_UNSUPPORTED = 9,
    PN_ERR_BOUNDS = 10
} pn_status_t;
```

## 12. 线程与重入

- 所有 API 必须在同一线程调用，或由调用方保证串行化。
- 回调在 `pn_master_poll` 内同步执行。
- 回调中可调用只读查询；写操作建议置标志后在主循环处理。
