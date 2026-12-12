#ifndef PN_ERROR_H
#define PN_ERROR_H

/*
 * 统一错误码（纯 C99）
 *
 * 所有公共函数返回 pn_status_t；调用方必须检查。
 */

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

#endif /* PN_ERROR_H */
