# 端口层与移植说明

## 1. 目标

协议核心不直接访问网络或操作系统。所有 I/O、时间、日志通过 `pn_port_t`
提供。移植工作只需实现该接口并提供一个轮询主循环；库不附带任何端口实现。

## 2. 接口定义

```c
/* include/epnl/pn_port.h */
typedef struct pn_udp_handle {
    uint16_t local_port;
    uint8_t in_use;
} pn_udp_handle_t;

typedef struct pn_port {
    void *ctx;

    /* 单调递增毫秒时间；允许 32 位回绕，核心用差值比较 */
    uint32_t (*now_ms)(void *ctx);

    /* 发送二层以太帧；frame 含完整以太头与载荷，不含 FCS */
    pn_status_t (*eth_send)(void *ctx, const uint8_t *frame, uint16_t len);

    /* 打开/关闭本地 UDP 端口；IP/ARP 由外部协议栈处理 */
    pn_status_t (*udp_open)(void *ctx, uint16_t local_port, pn_udp_handle_t *h);
    void       (*udp_close)(void *ctx, pn_udp_handle_t *h);
    pn_status_t (*udp_send)(void *ctx, const pn_udp_handle_t *h,
                            const pn_ipv4_t *dst_ip, uint16_t dst_port,
                            const uint8_t *data, uint16_t len);

    /* 取出已接收的二层帧；无帧返回 0；len 为完整帧长 */
    uint16_t (*eth_rx_pop)(void *ctx, uint8_t *buf, uint16_t cap);

    /* 取出已接收的 UDP 数据报；无数据返回 0；回填源 IP/端口 */
    uint16_t (*udp_rx_pop)(void *ctx, const pn_udp_handle_t *h,
                           pn_ipv4_t *src_ip, uint16_t *src_port,
                           uint8_t *buf, uint16_t cap);

    /* ASCII 日志；level: 0=error, 1=warn, 2=info, 3=debug */
    void (*log)(void *ctx, int level, const char *msg);

    /* 可选临界区钩子；单线程环境可为 NULL */
    void (*enter_critical)(void *ctx);
    void (*exit_critical)(void *ctx);
} pn_port_t;
```

### 2.1 时间

- `now_ms` 必须单调递增（允许回绕），单位毫秒。
- 核心只使用差值：`(uint32_t)(now - deadline) < 0x80000000` 判断未到期。
- 不得使用真实时间/日历时间。

### 2.2 二层帧

- `eth_send` 的缓冲区在调用返回后即可复用；端口层若异步发送必须自行复制。
- 帧内容包含 VLAN 标签（如协议需要），不含 FCS。
- 接收路径只入队，不在中断中解析协议。
- 队列满时丢弃新帧并计数；可通过日志报告。

### 2.3 UDP

- 核心不实现 IP/ARP/ICMP/TCP。
- `pn_master_init` 会调用 `udp_open` 打开 34964（服务端）、49152（客户端）和
  49153（SNMP 客户端）三个端口。
- `udp_send` 的目的地址为 IPv4；端口层负责 ARP 与分片（如需要）。
- 接收时保留数据报边界，并提供源 IP/端口。
- 打开端口失败返回错误，核心不得继续使用该端口。

### 2.4 日志

- 只输出 ASCII 字符；不要输出中文等多字节字符串。
- 单条日志建议不超过 200 字节；核心不打印完整大帧。
- 日志不得阻塞主循环；端口层可丢弃。

### 2.5 临界区

- 单线程轮询模型下可为空实现。
- 若在中断中入队，使用临界区保护队列指针。

## 3. 主循环

```c
#include "epnl/epnl.h"

static pn_master_t g_master;
static pn_port_t g_port;

int main(void)
{
    static const pn_master_config_t cfg = {
        &g_pn_cfg_controller,
        g_pn_cfg_devices,
        PN_CFG_DEVICE_COUNT,
        0, 0
    };

    port_init(&g_port); /* 由移植方实现 */
    if (pn_master_init(&g_master, &cfg, &g_port) != PN_OK) {
        return 1;
    }
    pn_master_start(&g_master);

    for (;;) {
        pn_master_poll(&g_master);
    }
}
```

要求：

- `pn_master_poll` 不阻塞、不睡眠。
- 调用频率应高于最短周期（示例配置为 2 ms）；建议不大于 1 ms。
- 所有协议响应由状态机推进，不等待。

`pn_master_poll` 会调用 `eth_rx_pop` 与 `udp_rx_pop` 取出待处理数据，所以端口层
只需把接收到的帧/数据报放入队列，不需要回调核心。

## 4. 集成检查清单

1. 实现 `now_ms`，确认 32 位回绕处理。
2. 实现二层发送与接收队列。
3. 实现 UDP 打开、发送与接收。
4. 实现 ASCII 日志。
5. 确认核心未引入 `<stdio.h>`、`<stdlib.h>`、`<time.h>` 或 OS 头。
6. 用 `-std=c99 -Wall -Wextra -Werror -pedantic` 编译通过。
7. 根据 `include/epnl/pn_config.h` 核对目标硬件的静态内存占用。
8. 在目标硬件上验证队列容量与主循环频率。
9. 在真实设备上验证前，确认处于隔离实验网或已获授权。
