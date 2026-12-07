/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include "mli_rpc_defs.h"
#include "mli_internal.h"
#include "aarp.h"
#include "nbp.h"
#include "net_mgr.h"

#ifndef A2PICO_HOST_TEST
#include "pico/stdlib.h"
#endif

__attribute__((weak)) bool aarp_is_ready(void) { return false; }
__attribute__((weak)) void aarp_get_local_addr(uint16_t *out_net, uint8_t *out_node) {
    if (out_net) *out_net = 0;
    if (out_node) *out_node = 0;
}
__attribute__((weak)) bool nbp_start_lookup(const char *object, const char *type, const char *zone) {
    (void)object; (void)type; (void)zone;
    return false;
}
__attribute__((weak)) void nbp_cancel_lookup(void) {}
__attribute__((weak)) bool nbp_has_matching_reg_zone(const char *zone) {
    (void)zone;
    return false;
}
__attribute__((weak)) void nbp_poll(uint32_t now_ms) { (void)now_ms; }
__attribute__((weak)) bool nbp_is_busy(void) { return false; }
__attribute__((weak)) int  nbp_get_result_count(void) { return 0; }
__attribute__((weak)) const nbp_server_entry_t *nbp_get_result(int index) {
    (void)index;
    return NULL;
}
__attribute__((weak)) void net_mgr_poll(void) {}

static uint8_t pfi_set_atalk_result(uint8_t *resp_param, uint16_t res_code,
                                    uint8_t mli_err) {
    resp_param[2] = (uint8_t)(res_code & 0xFFu);
    resp_param[3] = (uint8_t)((res_code >> 8) & 0xFFu);
    return mli_err;
}

static bool parse_nbp_entity_in(const uint8_t *in_data, uint16_t in_len,
                                char *obj, char *typ, char *zn) {
    if (!in_data || in_len < 3u) {
        return false;
    }
    uint16_t off = 0;
    char *dsts[3] = {obj, typ, zn};
    for (int f = 0; f < 3; f++) {
        if (off >= in_len) {
            return false;
        }
        uint8_t flen = in_data[off++];
        if (flen > NBP_NAME_MAX || (uint16_t)(off + flen) > in_len) {
            return false;
        }
        if (flen > 0) {
            memcpy(dsts[f], &in_data[off], flen);
        }
        dsts[f][flen] = '\0';
        off = (uint16_t)(off + flen);
    }
    return true;
}

static uint8_t handle_get_info(const uint8_t *req_param, uint8_t *resp_param) {
    if ((req_param[0] & 0x80u) != 0u) {
        return pfi_set_atalk_result(resp_param, 0x0104u, 0x88u);
    }

    uint16_t net = 0;
    uint8_t node = 0;
    bool ready = aarp_is_ready();
    if (ready) {
        aarp_get_local_addr(&net, &node);
    }

    /* +$04..+$07: Completion Rtn Return (0) */
    memset(&resp_param[4], 0, 4);
    /* +$08..+$09: This-Net (LE) */
    resp_param[8]  = (uint8_t)(net & 0xFFu);
    resp_param[9]  = (uint8_t)((net >> 8) & 0xFFu);
    /* +$0A: A-Bridge (0), +$0B: Hardware ID (0) */
    resp_param[10] = 0x00u;
    resp_param[11] = 0x00u;
    /* +$0C..+$0D: ROM Version ($0100 LE) */
    resp_param[12] = 0x00u;
    resp_param[13] = 0x01u;
    /* +$0E: Node Number */
    resp_param[14] = ready ? node : 0x00u;

    return pfi_set_atalk_result(resp_param, 0x0000u, MLI_ERR_OK);
}

static uint8_t handle_get_my_zone(uint8_t *resp_param, uint8_t *out_buf,
                                  uint16_t max_out, uint16_t *out_len) {
    if (!out_buf || max_out < 2u) {
        return pfi_set_atalk_result(resp_param, 0x0102u, 0x88u);
    }
    out_buf[0] = 1u;
    out_buf[1] = (uint8_t)'*';
    *out_len = 2u;
    return pfi_set_atalk_result(resp_param, 0x0000u, MLI_ERR_OK);
}

static uint8_t handle_lookup_name(const uint8_t *req_param, uint8_t *resp_param,
                                  const uint8_t *in_data, uint16_t in_len,
                                  uint8_t *out_buf, uint16_t max_out,
                                  uint16_t *out_len) {
    char obj[NBP_NAME_MAX + 1];
    char typ[NBP_NAME_MAX + 1];
    char zn[NBP_NAME_MAX + 1];

    resp_param[23] = 0x00u; /* Actual # of Matches */
    *out_len = 0u;

    if (!parse_nbp_entity_in(in_data, in_len, obj, typ, zn)) {
        return pfi_set_atalk_result(resp_param, 0x0403u, 0x88u);
    }

    if (!aarp_is_ready()) {
        return pfi_set_atalk_result(resp_param, 0x0000u, MLI_ERR_OK);
    }

    /* Without an A-Bridge router, non-wildcard zones not matching local
     * registered zones fail with NBP error $06 (ResultCode $0406). */
    bool is_wildcard_zone = ((zn[0] == '*' && zn[1] == '\0') ||
                             (zn[0] == '=' && zn[1] == '\0') ||
                             ((uint8_t)zn[0] == 0xC5u && zn[1] == '\0'));
    if (!is_wildcard_zone && !nbp_has_matching_reg_zone(zn)) {
        return pfi_set_atalk_result(resp_param, 0x0406u, 0x88u);
    }

    uint16_t buf_len = (uint16_t)(req_param[16] | ((uint16_t)req_param[17] << 8));
    uint8_t max_matches = req_param[22];
    uint16_t cap = (buf_len < max_out) ? buf_len : max_out;

    if (max_matches == 0u) {
        return pfi_set_atalk_result(resp_param, 0x0000u, MLI_ERR_OK);
    }

    if (nbp_start_lookup(obj, typ, zn)) {
        if (nbp_get_result_count() >= (int)max_matches) {
            nbp_cancel_lookup();
        } else {
#ifndef A2PICO_HOST_TEST
            uint8_t interval_q = req_param[12];
            uint8_t retry_cnt = req_param[13];
            uint32_t wait_ms = (uint32_t)(interval_q ? interval_q : 2u) * 250u *
                               (uint32_t)(retry_cnt ? retry_cnt : 3u);
            if (wait_ms > 4000u) {
                wait_ms = 4000u;
            }
            uint32_t start = to_ms_since_boot(get_absolute_time());
            while (nbp_is_busy()) {
                net_mgr_poll();
                if (nbp_get_result_count() >= (int)max_matches) {
                    nbp_cancel_lookup();
                    break;
                }
                if ((uint32_t)(to_ms_since_boot(get_absolute_time()) - start) >= wait_ms) {
                    break;
                }
                sleep_ms(5);
            }
#else
            nbp_poll(0);
#endif
        }
    }

    int total = nbp_get_result_count();
    uint8_t actual = 0;
    uint16_t off = 0;

    for (int i = 0; i < total; i++) {
        if (max_matches > 0 && actual >= max_matches) {
            break;
        }
        const nbp_server_entry_t *e = nbp_get_result(i);
        if (!e) {
            continue;
        }
        uint8_t ol = (uint8_t)strlen(e->object);
        uint8_t tl = (uint8_t)strlen(e->type);
        uint8_t zl = (uint8_t)strlen(e->zone);
        uint16_t rec_len = (uint16_t)(5u + 3u + ol + tl + zl);

        if (!out_buf || (uint32_t)(off + rec_len) > cap) {
            break;
        }

        /* Network # (BE), Node #, Socket #, Enumerator */
        out_buf[off++] = (uint8_t)((e->net >> 8) & 0xFFu);
        out_buf[off++] = (uint8_t)(e->net & 0xFFu);
        out_buf[off++] = e->node;
        out_buf[off++] = e->sock;
        out_buf[off++] = e->enumerator;

        out_buf[off++] = ol;
        if (ol > 0) {
            memcpy(&out_buf[off], e->object, ol);
            off = (uint16_t)(off + ol);
        }
        out_buf[off++] = tl;
        if (tl > 0) {
            memcpy(&out_buf[off], e->type, tl);
            off = (uint16_t)(off + tl);
        }
        out_buf[off++] = zl;
        if (zl > 0) {
            memcpy(&out_buf[off], e->zone, zl);
            off = (uint16_t)(off + zl);
        }
        actual++;
    }

    resp_param[23] = actual;
    *out_len = off;
    return pfi_set_atalk_result(resp_param, 0x0000u, MLI_ERR_OK);
}

uint8_t mli_atalk_pfi_rpc(uint8_t subcmd, const uint8_t *req_param,
                          uint8_t *resp_param, const uint8_t *in_data,
                          uint16_t in_len, uint8_t *out_buf,
                          uint16_t max_out, uint16_t *out_len) {
    switch (subcmd) {
    case 0x02:
        return handle_get_info(req_param, resp_param);
    case 0x10:
        return handle_lookup_name(req_param, resp_param, in_data, in_len,
                                  out_buf, max_out, out_len);
    case 0x1A:
        return handle_get_my_zone(resp_param, out_buf, max_out, out_len);
    default:
        return MLI_ERR_BAD_CALL;
    }
}
