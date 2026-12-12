/*
 * 文件职责：
 *   - SNMP v1/v2c GET / GetNext 请求构建与响应解析；
 *   - 超时与重试。
 *
 * 主要数据结构：
 *   - pn_snmp_state_t（单事务）
 *
 * 修改入口：
 *   - 新增值类型时扩展 parse_value。
 *
 * 排查清单：
 *   - 版本号 0=v1、1=v2c；
 *   - PDU tag：GET=0xA0、GetNext=0xA1、Response=0xA2；
 *   - OID 首字节与 base128 编码；
 *   - 请求 ID 是否与响应一致（仿真器可回显）。
 */

#include "epnl/pn_snmp.h"
#include "epnl/pn_ber.h"
#include <string.h>

#define SNMP_PDU_GET       0xA0
#define SNMP_PDU_GETNEXT   0xA1
#define SNMP_PDU_RESPONSE  0xA2

#define SNMP_TIMEOUT_MS    1000U
#define SNMP_MAX_RETRIES   2

static uint16_t str_len(const char *s)
{
    uint16_t n = 0;
    if (s == 0) {
        return 0;
    }
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static pn_status_t build_request(pn_master_t *m, uint8_t *out, uint16_t cap,
                                 uint16_t *out_len)
{
    uint8_t varbind[128];
    uint8_t vbl[160];
    uint8_t pdu_body[192];
    uint8_t msg[260];
    uint16_t varbind_len;
    uint16_t vbl_len;
    uint16_t pdu_len;
    uint16_t msg_len;
    uint16_t n;
    const pn_snmp_state_t *s = &m->snmp;
    uint8_t version;

    version = (s->req.version == PN_SNMP_V1) ? 0U : 1U;

    n = pn_ber_put_oid(varbind, sizeof(varbind), s->req.oid, s->req.oid_len);
    if (n == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    varbind_len = n;
    n = pn_ber_put_tlv(&varbind[varbind_len],
                       (uint16_t)(sizeof(varbind) - varbind_len), 0x05, 0, 0);
    if (n == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    varbind_len = (uint16_t)(varbind_len + n);
    {
        uint8_t seq[160];
        uint16_t sl = pn_ber_put_tlv(seq, sizeof(seq), 0x30, varbind, varbind_len);
        if (sl == 0) {
            return PN_ERR_NO_RESOURCE;
        }
        vbl_len = pn_ber_put_tlv(vbl, sizeof(vbl), 0x30, seq, sl);
        if (vbl_len == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }

    n = pn_ber_put_int(pdu_body, sizeof(pdu_body), (int32_t)s->request_id);
    if (n == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    pdu_len = n;
    n = pn_ber_put_int(&pdu_body[pdu_len],
                       (uint16_t)(sizeof(pdu_body) - pdu_len), 0);
    if (n == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    pdu_len = (uint16_t)(pdu_len + n);
    n = pn_ber_put_int(&pdu_body[pdu_len],
                       (uint16_t)(sizeof(pdu_body) - pdu_len), 0);
    if (n == 0) {
        return PN_ERR_NO_RESOURCE;
    }
    pdu_len = (uint16_t)(pdu_len + n);
    for (n = 0; n < vbl_len; n++) {
        pdu_body[pdu_len + n] = vbl[n];
    }
    pdu_len = (uint16_t)(pdu_len + vbl_len);

    {
        uint8_t tag = (s->req.op == PN_SNMP_GET) ? SNMP_PDU_GET : SNMP_PDU_GETNEXT;
        n = pn_ber_put_tlv(msg, sizeof(msg), tag, pdu_body, pdu_len);
        if (n == 0) {
            return PN_ERR_NO_RESOURCE;
        }
        pdu_len = n;
    }

    {
        uint8_t body[260];
        uint16_t bl = 0;
        uint16_t i;
        n = pn_ber_put_int(&body[bl], (uint16_t)(sizeof(body) - bl), (int32_t)version);
        if (n == 0) {
            return PN_ERR_NO_RESOURCE;
        }
        bl = (uint16_t)(bl + n);
        n = pn_ber_put_tlv(&body[bl], (uint16_t)(sizeof(body) - bl), 0x04,
                           (const uint8_t *)s->req.community,
                           str_len(s->req.community));
        if (n == 0) {
            return PN_ERR_NO_RESOURCE;
        }
        bl = (uint16_t)(bl + n);
        for (i = 0; i < pdu_len; i++) {
            body[bl + i] = msg[i];
        }
        bl = (uint16_t)(bl + pdu_len);
        msg_len = pn_ber_put_tlv(out, cap, 0x30, body, bl);
        if (msg_len == 0) {
            return PN_ERR_NO_RESOURCE;
        }
    }
    *out_len = msg_len;
    return PN_OK;
}

pn_status_t pn_snmp_request(pn_master_t *m, const pn_snmp_req_t *req,
                            pn_snmp_cb_t cb, void *user)
{
    uint16_t len = 0;
    pn_status_t st;
    uint16_t i;

    if (m == 0 || req == 0 || req->community == 0 || req->oid_len < 2 ||
        req->oid_len > PN_MAX_OID_LEN) {
        return PN_ERR_PARAM;
    }
    if (m->snmp.active) {
        return PN_ERR_STATE;
    }
    memset(&m->snmp, 0, sizeof(m->snmp));
    m->snmp.req = *req;
    {
        uint16_t n = str_len(req->community);
        if (n >= sizeof(m->snmp.community)) {
            return PN_ERR_PARAM;
        }
        for (i = 0; i < n; i++) {
            m->snmp.community[i] = req->community[i];
        }
        m->snmp.community[n] = '\0';
        m->snmp.req.community = m->snmp.community;
    }
    for (i = 0; i < req->oid_len; i++) {
        m->snmp.req.oid[i] = req->oid[i];
    }
    m->snmp.request_id = 1;
    m->snmp.cb = cb;
    m->snmp.user = user;
    m->snmp.active = 1;
    m->snmp.retries = 0;
    st = build_request(m, m->snmp.tx, sizeof(m->snmp.tx), &len);
    if (st != PN_OK) {
        m->snmp.active = 0;
        return st;
    }
    m->snmp.tx_len = len;
    m->snmp.deadline_ms = m->now_ms + SNMP_TIMEOUT_MS;
    return m->port->udp_send(m->port->ctx, &m->udp_snmp, &req->dst_ip,
                             req->dst_port ? req->dst_port : 161,
                             m->snmp.tx, m->snmp.tx_len);
}

static pn_status_t parse_value(uint8_t tag, const uint8_t *val, uint16_t vlen,
                               pn_snmp_result_t *res)
{
    switch (tag) {
    case 0x02: {
        int32_t v;
        if (pn_ber_get_int(val, vlen, &v) != PN_OK) {
            return PN_ERR_PROTOCOL;
        }
        res->value_type = tag;
        res->value[0] = (uint8_t)((uint32_t)v >> 24);
        res->value[1] = (uint8_t)((uint32_t)v >> 16);
        res->value[2] = (uint8_t)((uint32_t)v >> 8);
        res->value[3] = (uint8_t)v;
        res->value_len = 4;
        return PN_OK;
    }
    case 0x04:
    case 0x06:
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
        if (vlen > sizeof(res->value)) {
            return PN_ERR_NO_RESOURCE;
        }
        memcpy(res->value, val, vlen);
        res->value_len = vlen;
        res->value_type = tag;
        return PN_OK;
    case 0x05:
        res->value_type = tag;
        res->value_len = 0;
        return PN_OK;
    default:
        return PN_ERR_UNSUPPORTED;
    }
}

pn_status_t pn_snmp_rx(pn_master_t *m, const pn_ipv4_t *src,
                       uint16_t src_port, const uint8_t *buf, uint16_t len)
{
    uint8_t tag;
    const uint8_t *val;
    uint16_t vlen;
    uint16_t used;
    uint16_t off = 0;
    int32_t version;
    int32_t reqid;
    int32_t err_status;
    int32_t err_index;
    pn_snmp_result_t res;
    pn_status_t st;

    (void)src_port;
    if (m == 0 || buf == 0) {
        return PN_ERR_PARAM;
    }
    if (!m->snmp.active) {
        return PN_ERR_STATE;
    }
    if (!pn_ip_equal(src, &m->snmp.req.dst_ip)) {
        return PN_ERR_PROTOCOL;
    }
    memset(&res, 0, sizeof(res));
    res.version = m->snmp.req.version;
    res.op = m->snmp.req.op;

    used = pn_ber_get_tlv(buf, len, &tag, &val, &vlen);
    if (used == 0 || tag != 0x30) {
        return PN_ERR_PROTOCOL;
    }
    {
        const uint8_t *p = val;
        uint16_t remain = vlen;
        used = pn_ber_get_tlv(p, remain, &tag, &val, &vlen);
        if (used == 0 || tag != 0x02 ||
            pn_ber_get_int(val, vlen, &version) != PN_OK) {
            return PN_ERR_PROTOCOL;
        }
        p += used;
        remain = (uint16_t)(remain - used);
        used = pn_ber_get_tlv(p, remain, &tag, &val, &vlen);
        if (used == 0 || tag != 0x04) {
            return PN_ERR_PROTOCOL;
        }
        p += used;
        remain = (uint16_t)(remain - used);
        used = pn_ber_get_tlv(p, remain, &tag, &val, &vlen);
        if (used == 0 || tag != SNMP_PDU_RESPONSE) {
            return PN_ERR_PROTOCOL;
        }
        {
            const uint8_t *q = val;
            uint16_t qrem = vlen;
            used = pn_ber_get_tlv(q, qrem, &tag, &val, &vlen);
            if (used == 0 || tag != 0x02 ||
                pn_ber_get_int(val, vlen, &reqid) != PN_OK) {
                return PN_ERR_PROTOCOL;
            }
            q += used;
            qrem = (uint16_t)(qrem - used);
            used = pn_ber_get_tlv(q, qrem, &tag, &val, &vlen);
            if (used == 0 || tag != 0x02 ||
                pn_ber_get_int(val, vlen, &err_status) != PN_OK) {
                return PN_ERR_PROTOCOL;
            }
            q += used;
            qrem = (uint16_t)(qrem - used);
            used = pn_ber_get_tlv(q, qrem, &tag, &val, &vlen);
            if (used == 0 || tag != 0x02 ||
                pn_ber_get_int(val, vlen, &err_index) != PN_OK) {
                return PN_ERR_PROTOCOL;
            }
            q += used;
            qrem = (uint16_t)(qrem - used);
            used = pn_ber_get_tlv(q, qrem, &tag, &val, &vlen);
            if (used == 0 || tag != 0x30) {
                return PN_ERR_PROTOCOL;
            }
            {
                const uint8_t *r = val;
                uint16_t rrem = vlen;
                used = pn_ber_get_tlv(r, rrem, &tag, &val, &vlen);
                if (used == 0 || tag != 0x30) {
                    return PN_ERR_PROTOCOL;
                }
                {
                    const uint8_t *s = val;
                    uint16_t srem = vlen;
                    used = pn_ber_get_tlv(s, srem, &tag, &val, &vlen);
                    if (used == 0 || tag != 0x06 ||
                        pn_ber_get_oid(val, vlen, res.oid, &res.oid_len,
                                       PN_MAX_OID_LEN) != PN_OK) {
                        return PN_ERR_PROTOCOL;
                    }
                    s += used;
                    srem = (uint16_t)(srem - used);
                    used = pn_ber_get_tlv(s, srem, &tag, &val, &vlen);
                    if (used == 0) {
                        return PN_ERR_PROTOCOL;
                    }
                    st = parse_value(tag, val, vlen, &res);
                    if (st != PN_OK) {
                        return st;
                    }
                }
            }
        }
    }

    if (reqid != (int32_t)m->snmp.request_id) {
        return PN_ERR_PROTOCOL;
    }
    res.error_status = (uint8_t)err_status;
    res.error_index = (uint8_t)err_index;
    res.status = PN_OK;
    m->snmp.rx_len = len;
    m->snmp.active = 0;
    if (m->snmp.cb != 0) {
        m->snmp.cb(m->snmp.user, &res);
    }
    if (m->cfg != 0 && m->cfg->event_cb != 0) {
        pn_event_t ev;
        ev.type = PN_EV_SNMP_RESULT;
        ev.device_index = 0;
        ev.status = PN_OK;
        ev.detail = 0;
        m->cfg->event_cb(m->cfg->user, &ev);
    }
    (void)off;
    return PN_OK;
}

pn_status_t pn_snmp_poll(pn_master_t *m)
{
    if (m == 0) {
        return PN_ERR_PARAM;
    }
    if (!m->snmp.active) {
        return PN_OK;
    }
    if ((int32_t)(m->now_ms - m->snmp.deadline_ms) < 0) {
        return PN_OK;
    }
    if (m->snmp.retries < SNMP_MAX_RETRIES) {
        m->snmp.retries++;
        m->snmp.deadline_ms = m->now_ms + SNMP_TIMEOUT_MS;
        return m->port->udp_send(m->port->ctx, &m->udp_snmp,
                                 &m->snmp.req.dst_ip,
                                 m->snmp.req.dst_port ? m->snmp.req.dst_port : 161,
                                 m->snmp.tx, m->snmp.tx_len);
    }
    m->snmp.active = 0;
    if (m->snmp.cb != 0) {
        pn_snmp_result_t res;
        memset(&res, 0, sizeof(res));
        res.status = PN_ERR_TIMEOUT;
        res.version = m->snmp.req.version;
        res.op = m->snmp.req.op;
        m->snmp.cb(m->snmp.user, &res);
    }
    return PN_ERR_TIMEOUT;
}
