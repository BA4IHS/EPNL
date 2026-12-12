#ifndef PN_IO_H
#define PN_IO_H

/*
 * 子模块级 I/Q 访问（纯 C99）
 *
 * 地址映射来自编译期生成的 CR 表；不硬编码设备地址。
 * 调用方静态分配 pn_io_submodule_t / pn_io_state_t。
 *
 * 方向约定（PROFINET 主站视角）：
 *   - 输入 I：设备 -> 控制器。设备提供 IOPS；控制器可设置消费状态 IOCS。
 *   - 输出 Q：控制器 -> 设备。控制器提供 IOPS；设备消费状态 IOCS 可读。
 */

#include <stdint.h>
#include "pn_master.h"

typedef struct {
    uint8_t *input;        /* I 区数据，指向 AR 输入缓冲区；NULL 表示无输入 */
    uint16_t input_len;
    uint8_t *input_iops;   /* 设备提供的输入 IOPS；NULL 表示无 */
    uint8_t *input_iocs;   /* 控制器对输入数据的 IOCS；NULL 表示无 */
    uint8_t *output;       /* Q 区数据，指向 AR 输出缓冲区；NULL 表示无输出 */
    uint16_t output_len;
    uint8_t *output_iops;  /* 控制器提供的输出 IOPS；NULL 表示无 */
    uint8_t *output_iocs;  /* 设备对输出数据的 IOCS；NULL 表示无 */
    uint8_t has_input;
    uint8_t has_output;
} pn_io_submodule_t;

typedef struct {
    uint8_t provider_run;
    uint8_t wd_lost;
    uint16_t tx_cycle_counter;
    uint16_t rx_cycle_counter;
    uint8_t last_data_status;
    uint8_t last_transfer_status;
    uint32_t wd_errors;
    uint32_t in_cycles;
    uint32_t out_cycles;
} pn_io_state_t;

/* 按 API/slot/subslot 查找子模块，返回零拷贝视图。 */
pn_status_t pn_master_io_submodule(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot,
                                   pn_io_submodule_t *view);

/* 读取输入 I 区；cap 不足返回 PN_ERR_BOUNDS。
 * iops 返回设备提供的输入 IOPS；
 * iocs 返回控制器对输入数据的消费状态 IOCS。 */
pn_status_t pn_master_read_input(pn_master_t *m, uint16_t dev_idx,
                                 uint16_t api, uint16_t slot,
                                 uint16_t subslot, uint8_t *buf,
                                 uint16_t cap, uint16_t *out_len,
                                 uint8_t *iops, uint8_t *iocs);

/* 写入输出 Q 区；len 必须等于子模块输出长度；设置控制器输出 IOPS。
 * iocs 返回设备对该输出的消费状态（若存在）。
 * 设备未进入 RUN 或尚未收到输入帧时返回 PN_ERR_NOT_READY。 */
pn_status_t pn_master_write_output(pn_master_t *m, uint16_t dev_idx,
                                   uint16_t api, uint16_t slot,
                                   uint16_t subslot, const uint8_t *buf,
                                   uint16_t len, uint8_t iops,
                                   uint8_t *iocs);

/* 设置控制器对输入数据的消费状态 IOCS。 */
pn_status_t pn_master_set_input_iocs(pn_master_t *m, uint16_t dev_idx,
                                     uint16_t api, uint16_t slot,
                                     uint16_t subslot, uint8_t iocs);

/* 查询 AR 的周期状态与计数器。 */
pn_status_t pn_master_io_state(pn_master_t *m, uint16_t dev_idx,
                               pn_io_state_t *state);

#endif /* PN_IO_H */
