#ifndef PN_CONFIG_H
#define PN_CONFIG_H

/*
 * 编译期容量与常量（纯 C99）
 *
 * 所有容量均为静态分配；运行期不得动态申请。
 * 修改容量后需重新编译并验证目标硬件的内存占用。
 */

#define PN_MAX_DEVICES              16
#define PN_MAX_AR                   16
#define PN_MAX_ALARMS               32
#define PN_MAX_LLDP_NEIGHBORS       32
#define PN_MAX_SUBMODULES           16

#define PN_MAX_FRAME                1600
#define PN_MAX_UDP_PAYLOAD          1500
#define PN_MAX_RPC_PDU              1200
#define PN_MAX_IO_BYTES             128
#define PN_MAX_TXN_BYTES            1600

#define PN_MAX_STATION_NAME         64
#define PN_MAX_PORT_NAME            16
#define PN_MAX_ALARM_DATA           256
#define PN_MAX_OID_LEN              32
#define PN_MAX_SNMP_VALUE           256

#define PN_RPC_SERVER_PORT          34964
#define PN_RPC_CLIENT_PORT          49152
#define PN_SNMP_CLIENT_PORT         49153
#define PN_RT_ETHERTYPE             0x8892
#define PN_DCP_IDENTIFY_MULTICAST   0x01, 0x0e, 0xcf, 0x00, 0x00, 0x00
#define PN_LLDP_MULTICAST           0x01, 0x80, 0xc2, 0x00, 0x00, 0x0e

#define PN_SEND_CLOCK_UNIT_NS       31250UL
#define PN_RT_MIN_FRAME             64

#endif /* PN_CONFIG_H */
