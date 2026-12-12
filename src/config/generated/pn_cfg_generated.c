/*
 * EPNL 示例设备配置（静态表）。
 *
 * 站名、MAC、IP、ARUUID 均为示例值，不对应任何真实设备。
 * 设备类型与 I/O 布局用于演示库的配置方式；请按现场设备修改后重新编译。
 * 协议核心运行时不解析 XML，也不在运行期分配内存。
 */

#include "pn_cfg_generated.h"

/* ---- profile v90 ---- */
static const pn_cfg_submodule_t g_pf_v90_mod0_subs[] = {
    { 1, 0x00000002UL, 0x0000, 0, 0, 0, "IDS_DAP_V90PN-V4.7" },
    { 32768, 0x00000003UL, 0x0000, 0, 0, 2, "IDS_IF_V90PN-V4.7" },
    { 32769, 0x00000004UL, 0x0000, 0, 0, 3, "IDS_P1_V90PN-V4.7" },
    { 32770, 0x00000005UL, 0x0000, 0, 0, 3, "IDS_P2_V90PN-V4.7" },
};
static const pn_cfg_submodule_t g_pf_v90_mod1_subs[] = {
    { 1, 0x0000FFFFUL, 0x3A00, 0, 0, 1, "IDS_MAP" },
    { 2, 0x00001389UL, 0x3A00, 0, 0, 1, "IDS_NOSAFE" },
    { 3, 0x00000003UL, 0x3A00, 18, 10, 1, "IDS_TEL3" },
};
static const pn_cfg_module_t g_pf_v90_modules[] = {
    { 0, 0x00020209UL, 0x0000, "IDD_V90PN-V4.7", 4, g_pf_v90_mod0_subs },
    { 1, 0x000100B0UL, 0x3A00, "IDM_DRIVE", 3, g_pf_v90_mod1_subs },
};
static const pn_cfg_cr_entry_t g_pf_v90_in_entries[] = {
    { 0, 0, 0x0000, 0, 1, 0 },
    { 1, 0, 0x0000, 0, 32768, 0 },
    { 2, 0, 0x0000, 0, 32769, 0 },
    { 3, 0, 0x0000, 0, 32770, 0 },
    { 4, 0, 0x3A00, 1, 1, 0 },
    { 5, 0, 0x3A00, 1, 2, 0 },
    { 6, 0, 0x3A00, 1, 3, 18 },
    { 25, 1, 0x3A00, 1, 3, 0 },
};
static const pn_cfg_cr_t g_pf_v90_in_cr = { 40, 0, 8, g_pf_v90_in_entries };
static const pn_cfg_cr_entry_t g_pf_v90_out_entries[] = {
    { 0, 1, 0x0000, 0, 1, 0 },
    { 1, 1, 0x0000, 0, 32768, 0 },
    { 2, 1, 0x0000, 0, 32769, 0 },
    { 3, 1, 0x0000, 0, 32770, 0 },
    { 4, 1, 0x3A00, 1, 1, 0 },
    { 5, 1, 0x3A00, 1, 2, 0 },
    { 6, 1, 0x3A00, 1, 3, 0 },
    { 7, 0, 0x3A00, 1, 3, 10 },
};
static const pn_cfg_cr_t g_pf_v90_out_cr = { 40, 0, 8, g_pf_v90_out_entries };

/* ---- profile sick ---- */
static const pn_cfg_submodule_t g_pf_sick_mod0_subs[] = {
    { 1, 0x00000000UL, 0x0000, 0, 0, 0, "DAP 1" },
    { 32768, 0x00000001UL, 0x0000, 0, 0, 2, "IDS_1I" },
    { 32769, 0x00000002UL, 0x0000, 0, 0, 3, "IDS_1P1" },
    { 32770, 0x00000003UL, 0x0000, 0, 0, 3, "IDS_1P2" },
};
static const pn_cfg_submodule_t g_pf_sick_mod1_subs[] = {
    { 1, 0x0000FFFFUL, 0x3D00, 0, 0, 0, "P5" },
    { 2, 0x00000051UL, 0x3D00, 12, 4, 1, "ID_Mod_81" },
};
static const pn_cfg_module_t g_pf_sick_modules[] = {
    { 0, 0x00000301UL, 0x0000, "DAP 1", 4, g_pf_sick_mod0_subs },
    { 1, 0x0001F040UL, 0x3D00, "EO_Multiturn", 2, g_pf_sick_mod1_subs },
};
static const pn_cfg_cr_entry_t g_pf_sick_in_entries[] = {
    { 0, 0, 0x0000, 0, 1, 0 },
    { 1, 0, 0x0000, 0, 32768, 0 },
    { 2, 0, 0x0000, 0, 32769, 0 },
    { 3, 0, 0x0000, 0, 32770, 0 },
    { 4, 0, 0x3D00, 1, 1, 0 },
    { 5, 0, 0x3D00, 1, 2, 12 },
    { 18, 1, 0x3D00, 1, 2, 0 },
};
static const pn_cfg_cr_t g_pf_sick_in_cr = { 40, 0, 7, g_pf_sick_in_entries };
static const pn_cfg_cr_entry_t g_pf_sick_out_entries[] = {
    { 0, 1, 0x0000, 0, 1, 0 },
    { 1, 1, 0x0000, 0, 32768, 0 },
    { 2, 1, 0x0000, 0, 32769, 0 },
    { 3, 1, 0x0000, 0, 32770, 0 },
    { 4, 1, 0x3D00, 1, 1, 0 },
    { 5, 1, 0x3D00, 1, 2, 0 },
    { 6, 0, 0x3D00, 1, 2, 4 },
};
static const pn_cfg_cr_t g_pf_sick_out_cr = { 40, 0, 7, g_pf_sick_out_entries };

/* ---- profile et200_cc ---- */
static const pn_cfg_submodule_t g_pf_et200_cc_mod0_subs[] = {
    { 1, 0x00000002UL, 0x0000, 0, 0, 0, "IM 155-6 PN ST V6.1" },
    { 32768, 0x00008005UL, 0x0000, 0, 0, 2, "IDS_1I ST V6.1" },
    { 32769, 0x0000C000UL, 0x0000, 0, 0, 3, "IDS_1P1 ST RJ45 V6.1" },
    { 32770, 0x0000C000UL, 0x0000, 0, 0, 3, "IDS_1P2 ST RJ45 V6.1" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod1_subs[] = {
    { 1, 0x00000010UL, 0x0000, 2, 0, 0, "DI 16x24VDC ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod2_subs[] = {
    { 1, 0x00000010UL, 0x0000, 2, 0, 0, "DI 16x24VDC ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod3_subs[] = {
    { 1, 0x00000010UL, 0x0000, 2, 0, 0, "DI 16x24VDC ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod4_subs[] = {
    { 1, 0x00000010UL, 0x0000, 0, 2, 0, "DQ 16x24VDC/0,5A ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod5_subs[] = {
    { 1, 0x00000010UL, 0x0000, 0, 2, 0, "DQ 16x24VDC/0,5A ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod6_subs[] = {
    { 1, 0x00000010UL, 0x0000, 0, 2, 0, "DQ 16x24VDC/0,5A ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_cc_mod7_subs[] = {
    { 1, 0x00000040UL, 0x0000, 0, 0, 0, "Servermodule_without_io_01" },
};
static const pn_cfg_module_t g_pf_et200_cc_modules[] = {
    { 0, 0x00114700UL, 0x0000, "IM 155-6 PN ST V6.1", 4, g_pf_et200_cc_mod0_subs },
    { 1, 0x00004D4FUL, 0x0000, "DI 16x24VDC ST V0.0", 1, g_pf_et200_cc_mod1_subs },
    { 2, 0x00004D4FUL, 0x0000, "DI 16x24VDC ST V0.0", 1, g_pf_et200_cc_mod2_subs },
    { 3, 0x00004D4FUL, 0x0000, "DI 16x24VDC ST V0.0", 1, g_pf_et200_cc_mod3_subs },
    { 4, 0x00004D95UL, 0x0000, "DQ 16x24VDC/0,5A ST V0.0", 1, g_pf_et200_cc_mod4_subs },
    { 5, 0x00004D95UL, 0x0000, "DQ 16x24VDC/0,5A ST V0.0", 1, g_pf_et200_cc_mod5_subs },
    { 6, 0x00004D95UL, 0x0000, "DQ 16x24VDC/0,5A ST V0.0", 1, g_pf_et200_cc_mod6_subs },
    { 7, 0x00004710UL, 0x0000, "Servermodule_without_io", 1, g_pf_et200_cc_mod7_subs },
};
static const pn_cfg_cr_entry_t g_pf_et200_cc_in_entries[] = {
    { 0, 0, 0x0000, 0, 1, 0 },
    { 1, 0, 0x0000, 0, 32768, 0 },
    { 2, 0, 0x0000, 0, 32769, 0 },
    { 3, 0, 0x0000, 0, 32770, 0 },
    { 4, 0, 0x0000, 1, 1, 2 },
    { 7, 0, 0x0000, 2, 1, 2 },
    { 10, 0, 0x0000, 3, 1, 2 },
    { 13, 1, 0x0000, 4, 1, 0 },
    { 14, 1, 0x0000, 5, 1, 0 },
    { 15, 1, 0x0000, 6, 1, 0 },
    { 16, 0, 0x0000, 7, 1, 0 },
};
static const pn_cfg_cr_t g_pf_et200_cc_in_cr = { 40, 0, 11, g_pf_et200_cc_in_entries };
static const pn_cfg_cr_entry_t g_pf_et200_cc_out_entries[] = {
    { 0, 1, 0x0000, 0, 1, 0 },
    { 1, 1, 0x0000, 0, 32768, 0 },
    { 2, 1, 0x0000, 0, 32769, 0 },
    { 3, 1, 0x0000, 0, 32770, 0 },
    { 4, 1, 0x0000, 1, 1, 0 },
    { 5, 1, 0x0000, 2, 1, 0 },
    { 6, 1, 0x0000, 3, 1, 0 },
    { 7, 0, 0x0000, 4, 1, 2 },
    { 10, 0, 0x0000, 5, 1, 2 },
    { 13, 0, 0x0000, 6, 1, 2 },
    { 16, 1, 0x0000, 7, 1, 0 },
};
static const pn_cfg_cr_t g_pf_et200_cc_out_cr = { 40, 0, 11, g_pf_et200_cc_out_entries };

/* ---- profile et200_tb ---- */
static const pn_cfg_submodule_t g_pf_et200_tb_mod0_subs[] = {
    { 1, 0x00000002UL, 0x0000, 0, 0, 0, "IM 155-6 PN ST V6.1" },
    { 32768, 0x00008005UL, 0x0000, 0, 0, 2, "IDS_1I ST V6.1" },
    { 32769, 0x0000C000UL, 0x0000, 0, 0, 3, "IDS_1P1 ST RJ45 V6.1" },
    { 32770, 0x0000C000UL, 0x0000, 0, 0, 3, "IDS_1P2 ST RJ45 V6.1" },
};
static const pn_cfg_submodule_t g_pf_et200_tb_mod1_subs[] = {
    { 1, 0x00000010UL, 0x0000, 2, 0, 0, "DI 16x24VDC ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_tb_mod2_subs[] = {
    { 1, 0x00000010UL, 0x0000, 2, 0, 0, "DI 16x24VDC ST V0.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_tb_mod3_subs[] = {
    { 1, 0x00000004UL, 0x0000, 8, 0, 0, "AI 4xU/I 2-wire ST V2.0_01" },
};
static const pn_cfg_submodule_t g_pf_et200_tb_mod4_subs[] = {
    { 1, 0x00000040UL, 0x0000, 0, 0, 0, "Servermodule_without_io_01" },
};
static const pn_cfg_module_t g_pf_et200_tb_modules[] = {
    { 0, 0x00114700UL, 0x0000, "IM 155-6 PN ST V6.1", 4, g_pf_et200_tb_mod0_subs },
    { 1, 0x00004D4FUL, 0x0000, "DI 16x24VDC ST V0.0", 1, g_pf_et200_tb_mod1_subs },
    { 2, 0x00004D4FUL, 0x0000, "DI 16x24VDC ST V0.0", 1, g_pf_et200_tb_mod2_subs },
    { 3, 0x00004A70UL, 0x0000, "AI 4xU/I 2-wire ST V2.0", 1, g_pf_et200_tb_mod3_subs },
    { 4, 0x00004710UL, 0x0000, "Servermodule_without_io", 1, g_pf_et200_tb_mod4_subs },
};
static const pn_cfg_cr_entry_t g_pf_et200_tb_in_entries[] = {
    { 0, 0, 0x0000, 0, 1, 0 },
    { 1, 0, 0x0000, 0, 32768, 0 },
    { 2, 0, 0x0000, 0, 32769, 0 },
    { 3, 0, 0x0000, 0, 32770, 0 },
    { 4, 0, 0x0000, 1, 1, 2 },
    { 7, 0, 0x0000, 2, 1, 2 },
    { 10, 0, 0x0000, 3, 1, 8 },
    { 19, 0, 0x0000, 4, 1, 0 },
};
static const pn_cfg_cr_t g_pf_et200_tb_in_cr = { 40, 0, 8, g_pf_et200_tb_in_entries };
static const pn_cfg_cr_entry_t g_pf_et200_tb_out_entries[] = {
    { 0, 1, 0x0000, 0, 1, 0 },
    { 1, 1, 0x0000, 0, 32768, 0 },
    { 2, 1, 0x0000, 0, 32769, 0 },
    { 3, 1, 0x0000, 0, 32770, 0 },
    { 4, 1, 0x0000, 1, 1, 0 },
    { 5, 1, 0x0000, 2, 1, 0 },
    { 6, 1, 0x0000, 3, 1, 0 },
    { 7, 1, 0x0000, 4, 1, 0 },
};
static const pn_cfg_cr_t g_pf_et200_tb_out_cr = { 40, 0, 8, g_pf_et200_tb_out_entries };

const pn_cfg_device_t g_pn_cfg_devices[PN_CFG_DEVICE_COUNT] = {
    {
        "et200-01",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 } },
        { { 0xc0, 0x00, 0x02, 0x02 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x0313, 0x00114700UL,
        2, g_pf_et200_cc_modules, 8,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 } },
        32768, 32768,
        32, 3, 3, 0, 256,
        2, 1, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_et200_cc_in_cr, g_pf_et200_cc_out_cr,
    },
    {
        "et200-02",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x03 } },
        { { 0xc0, 0x00, 0x02, 0x03 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x0313, 0x00114700UL,
        3, g_pf_et200_tb_modules, 5,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02 } },
        32769, 32768,
        32, 3, 3, 1, 256,
        2, 2, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_et200_tb_in_cr, g_pf_et200_tb_out_cr,
    },
    {
        "servo-01",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x04 } },
        { { 0xc0, 0x00, 0x02, 0x04 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03 } },
        32770, 32768,
        32, 3, 3, 2, 256,
        2, 1, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-02",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x05 } },
        { { 0xc0, 0x00, 0x02, 0x05 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04 } },
        32771, 32768,
        32, 3, 3, 3, 256,
        2, 2, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-03",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x06 } },
        { { 0xc0, 0x00, 0x02, 0x06 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05 } },
        32772, 32768,
        32, 3, 3, 4, 256,
        2, 1, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-04",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x07 } },
        { { 0xc0, 0x00, 0x02, 0x07 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06 } },
        32773, 32768,
        32, 3, 3, 5, 256,
        2, 2, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-05",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x08 } },
        { { 0xc0, 0x00, 0x02, 0x08 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07 } },
        32774, 32768,
        32, 3, 3, 6, 256,
        2, 1, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-06",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x09 } },
        { { 0xc0, 0x00, 0x02, 0x09 } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08 } },
        32775, 32768,
        32, 3, 3, 7, 256,
        2, 2, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-07",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0a } },
        { { 0xc0, 0x00, 0x02, 0x0a } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09 } },
        32776, 32768,
        32, 3, 3, 8, 256,
        2, 1, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "servo-08",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0b } },
        { { 0xc0, 0x00, 0x02, 0x0b } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x002A, 0x051A, 0x00020209UL,
        0, g_pf_v90_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0a } },
        32777, 32768,
        32, 3, 3, 9, 256,
        2, 2, 0x40000011,
        1500, 2600, 20000UL,
        g_pf_v90_in_cr, g_pf_v90_out_cr,
    },
    {
        "encoder-01",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0c } },
        { { 0xc0, 0x00, 0x02, 0x0c } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x0101, 0x7701, 0x00000301UL,
        1, g_pf_sick_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0b } },
        32778, 32784,
        32, 3, 3, 10, 256,
        2, 1, 0x00000011,
        1500, 2600, 20000UL,
        g_pf_sick_in_cr, g_pf_sick_out_cr,
    },
    {
        "encoder-02",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0d } },
        { { 0xc0, 0x00, 0x02, 0x0d } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x0101, 0x7701, 0x00000301UL,
        1, g_pf_sick_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c } },
        32779, 32784,
        32, 3, 3, 11, 256,
        2, 2, 0x00000011,
        1500, 2600, 20000UL,
        g_pf_sick_in_cr, g_pf_sick_out_cr,
    },
    {
        "encoder-03",
        { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0e } },
        { { 0xc0, 0x00, 0x02, 0x0e } },
        { { 0xff, 0xff, 0xff, 0x00 } },
        { { 0x00, 0x00, 0x00, 0x00 } },
        0x0101, 0x7701, 0x00000301UL,
        1, g_pf_sick_modules, 2,
        { { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d } },
        32780, 32784,
        32, 3, 3, 12, 256,
        2, 1, 0x00000011,
        1500, 2600, 20000UL,
        g_pf_sick_in_cr, g_pf_sick_out_cr,
    },
};

const uint16_t g_pn_cfg_device_count = PN_CFG_DEVICE_COUNT;

const pn_cfg_controller_t g_pn_cfg_controller = {
    "pn-controller.example",
    { { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 } },
    { { 0xc0, 0x00, 0x02, 0x01 } },
    { { 0xff, 0xff, 0xff, 0x00 } },
    { { 0xc0, 0x00, 0x02, 0x01 } },
    0x002A, 0x010E
};
