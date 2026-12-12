# EPNL — 嵌入式 PROFINET 库

[English](README.md)

面向嵌入式系统的可移植 **C99 PROFINET IO Controller** 库。

本发行版仅包含 PROFINET IO Controller 协议核心实现（报文编解码、连接/AR 状态机、
周期 IO 机制）与示例静态配置；不含测试代码、主机工具、图形界面、抓包、厂商
GSDML 文件或真实硬件驱动。

**状态：** 开发阶段包含离线仿真验证；未在真实设备或隔离实验网上执行验证，
不构成 PROFINET 认证实现。

**许可证：** CC0 1.0 Universal（SPDX：`CC0-1.0`，见 `LICENSE`）。作品已投入
公有领域，不要求署名，也不要求接受协议。CC0 不是 OSI 认可的许可证，不授予
专利权或商标权。

## 作者的话

这不是法律要求，而是工程伦理。我不希望任何人在没有看到这段话的情况下，把这个
项目接入产线。

本项目面向开发、测试、调试、诊断和教学，仅供学习与实验目的，不建议直接用于
实际工程或生产环境。未经充分验证的使用可能导致无法预料的后果。是否采用、
如何验证、后果由谁承担，应由使用者自行判断并负责。

这段话不是许可证条款，也不构成对 CC0 的附加条件；它只是作者的个人请求与工程
建议。

## 功能

- DCP：Identify All、按站名/按 MAC 识别、设置站名、设置 IP、Flash LED。
- DCE/RPC 连接管理：Connect、Write、Read、Control、Release、Ping/Working 保活。
- AR 生命周期：参数化、ParameterEnd、ApplicationReady、ModuleDiff 记录、
  异常终止与有上限的重试。
- RT_CLASS_1 周期 IO：2 ms 配置、CycleCounter、DataStatus、IOPS/IOCS、看门狗。
- 子模块级 I/Q 访问，输入/输出 IOPS/IOCS 分离。
- 告警、LLDP 邻居表、SNMP v1/v2c GET/GetNext、I&M 原始记录。
- 无动态分配：协议核心不使用 `malloc`，不调用操作系统接口。

## 设计约束

- ISO C99，`-Wall -Wextra -Werror -pedantic` 无警告。
- 协议核心不包含 `<stdio.h>`、`<stdlib.h>`、`<time.h>` 或操作系统头文件。
- 所有持久缓冲区为固定大小；容量常量在 `include/epnl/pn_config.h` 中设置，
  不使用动态分配。
- 单线程轮询模型。网络、时间和日志由集成方通过 `pn_port_t` 提供
  （见 `docs/porting.md`）。
- 运行期不解析 XML；设备配置以静态表编译进库。

## 目录结构

| 路径 | 内容 |
|---|---|
| `include/epnl/` | 公共头文件；汇总头 `epnl/epnl.h` |
| `src/core/` | 协议核心（C99，无 OS，无动态分配） |
| `src/config/generated/` | 示例静态设备配置 |
| `docs/api.md` | 公共 API |
| `docs/porting.md` | `pn_port` 接口与集成检查清单 |
| `Makefile` | 构建 `build/libepnl.a` |
| `LICENSE` | CC0 1.0 Universal |

## 构建

```sh
make
```

Windows + MinGW-w64：

```powershell
mingw32-make
```

输出为 `build/libepnl.a`。使用方编译时需加入：

```text
-Iinclude -Isrc/config/generated
```

第二个包含路径是必需的：公共主站头文件会引用生成的配置头。

## 集成示例

```c
#include "epnl/epnl.h"

static pn_master_t g_master;
static const pn_master_config_t g_config = {
    &g_pn_cfg_controller,
    g_pn_cfg_devices,
    PN_CFG_DEVICE_COUNT,
    0,  /* 事件回调 */
    0   /* 用户指针 */
};

void app_init(const pn_port_t *port)
{
    if (pn_master_init(&g_master, &g_config, port) == PN_OK) {
        (void)pn_master_start(&g_master);
    }
}

void app_poll(void)
{
    pn_master_poll(&g_master);
}
```

`pn_master_poll` 推进全部状态机，并从端口层取出已接收的帧。2 ms 周期时建议
调用间隔不大于 1 ms。

## 示例配置

`src/config/generated/` 中的设备表为示例：站名、MAC、IP、ARUUID 均为示例值，
不对应任何真实设备。I/O 布局用于演示配置格式；连接真实设备前请替换为现场数据。
厂商/设备 ID 与模块标识只描述示例设备类型，不构成兼容性承诺。
`pn_cm_templates.c` 中的参数化模板为示例记录；连接真实设备前请核对或替换。

## 范围与限制

已实现：DCP、RPC/CM、AR、RT_CLASS_1、子模块 I/Q、告警、LLDP、
SNMP v1/v2c GET/GetNext、I&M 原始记录。

未实现：IRT/PTCP、MRP、Shared Device、多主站、DHCP、TCP、SNMP v3/SET、
运行期 XML 解析、机器控制逻辑、真实硬件驱动、PROFINET 认证。

已知缺口：告警确认的网络帧、I&M IM0 字段的完整解析、真实设备验证。建议仅在
你有权控制的设备上使用。

## 预期用途与免责声明

- 本项目面向开发、测试、调试、诊断和教学，仅供学习与实验目的，不建议直接用于
  实际工程或生产环境。EPNL 实现通用 PROFINET 流程，但不承诺与任何特定厂商
  设备的兼容性或互操作性。
- 示例配置中的厂商与设备名称仅用于说明配置格式；本项目与 Siemens AG 及其他
  厂商无隶属、授权、认证或背书关系，相关名称与商标归其所有者。
- 建议仅在隔离实验网，或你拥有、已获明确授权的设备上使用；强烈不建议用于
  未经授权的生产网络、安全相关系统或关键基础设施。
- 本库不保证与任何设备兼容，不保证 DCP 写入、参数化、周期 IO、告警处理或
  其他操作的正确性。使用者应自行确认设备授权、网络隔离及法规与标准符合性，
  并自行承担使用风险。
- 本库按“现状”提供，不提供任何明示或暗示担保；无担保声明见 `LICENSE`
  （CC0 1.0 第 4 节）。在适用法律允许的范围内，作者不对因使用本库产生的
  任何损失承担责任。
- CC0 不包含任何专利许可。PROFINET 实现的商业部署可能需要第三方（包括
  Siemens AG）的专利许可。使用者负责自行获取任何此类许可。

以上为使用建议与风险提示，不构成 CC0 之外的附加许可条件；CC0 本身包含无担保
声明，但没有明示的责任限制条款。

## 许可证

EPNL 以 **CC0 1.0 Universal**（SPDX：`CC0-1.0`，见 `LICENSE`）投入公有领域。
可以出于任何目的复制、修改、分发和使用本库，包括商业用途，无需署名，也不需要
接受任何协议。

CC0 在法律允许范围内放弃版权及相关权利；不授予专利权或商标权，不提供担保。
在作者精神权利不能放弃的辖区，CC0 的兜底公有许可可能适用。CC0 不是 OSI 认可的
许可证。第三方商标与规范仍归各自所有者。许可证以 `LICENSE` 英文文本为准。

## 文档

- `docs/api.md` — 公共 API
- `docs/porting.md` — 端口接口与集成检查清单

## 来源与商标

协议行为从真实 PROFINET 流量重建，实现依据标准和观察到的设备行为编写；本发行版
不包含第三方参考实现的源代码。
示例配置中的厂商与设备名称属于各自所有者，仅用于描述示例布局。
