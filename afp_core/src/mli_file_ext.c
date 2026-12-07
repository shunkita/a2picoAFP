/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "mli_internal.h"
#include "dsi_afp.h"
#include <stddef.h>

__attribute__((weak)) bool afp_open_fork_ex(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                            const char *path, uint8_t fork_type, uint16_t access_mode,
                                            uint16_t *ofrefnum, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path;
    (void)fork_type; (void)access_mode; (void)ofrefnum; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_byte_range_lock(afp_client_t *client, uint16_t ofork_ref,
                                               uint8_t flags, uint32_t offset, uint32_t length,
                                               uint32_t *out_range_start, uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)flags; (void)offset;
    (void)length; (void)out_range_start; (void)timeout_ms;
    return false;
}

uint8_t mli_file_rpc_special_open(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                                  uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len) {
    uint8_t pcount = req_param[0];
    if ((pcount & 0x5Fu) != 0x04u) {
        return MLI_ERR_BAD_PARAM_CNT;
    }
    uint8_t acc = req_param[6];
    if ((acc & 0xCCu) != 0u) {
        return 0x53u; /* Invalid parameter */
    }
    uint8_t fork_type = ((pcount & 0x80u) != 0u) ? AFP_FORK_RESOURCE : AFP_FORK_DATA;
    uint16_t afp_acc = 0u;
    if ((acc & 0x01u) != 0u) afp_acc |= AFP_ACCESS_READ;
    if ((acc & 0x02u) != 0u) afp_acc |= AFP_ACCESS_WRITE;
    if ((acc & 0x10u) != 0u) afp_acc |= AFP_ACCESS_DENY_READ;
    if ((acc & 0x20u) != 0u) afp_acc |= AFP_ACCESS_DENY_WRITE;
    if (afp_acc == 0u) {
        afp_acc = AFP_ACCESS_READ | AFP_ACCESS_WRITE;
    }
    return mli_file_open_common(req_param, payload, payload_len, resp_param,
                                out_buf, max_out_len, out_len,
                                true, fork_type, afp_acc);
}

uint8_t mli_file_rpc_byte_range_lock(const uint8_t *req_param, uint8_t *resp_param) {
    if (req_param[0] != 0x05u) {
        return MLI_ERR_BAD_PARAM_CNT; /* 0x04 */
    }
    uint8_t ref_num = req_param[1];
    const mli_file_entry_t *f = mli_file_get_entry(ref_num);
    if (f == NULL) {
        return MLI_ERR_BAD_REFNUM; /* 0x43 */
    }
    if (f->is_dir) {
        return MLI_ERR_ACCESS; /* 0x4E */
    }

    uint8_t lock_flag = req_param[2];
    if ((lock_flag & 0x3Eu) != 0u) {
        return 0x53u; /* Invalid parameter */
    }
    uint32_t off24 = (uint32_t)req_param[3] |
                     ((uint32_t)req_param[4] << 8) |
                     ((uint32_t)req_param[5] << 16);
    uint32_t len24 = (uint32_t)req_param[6] |
                     ((uint32_t)req_param[7] << 8) |
                     ((uint32_t)req_param[8] << 16);

    if (len24 == 0u) {
        return 0x53u; /* Length of Lock cannot be 0 */
    }
    if ((lock_flag & 0x81u) == 0x81u) {
        return 0x53u; /* Unlock from EOF is prohibited */
    }
    if ((lock_flag & 0xC0u) == 0x40u && off24 > 0u) {
        return 0x53u; /* Negative offset from BOF */
    }

    int64_t base = ((lock_flag & 0x80u) != 0u) ? (int64_t)f->eof : 0LL;
    int64_t signed_off = ((lock_flag & 0x40u) != 0u) ? -(int64_t)off24 : (int64_t)off24;
    int64_t start_pos = base + signed_off;
    if (start_pos < 0LL || start_pos > 0xFFFFFFLL) {
        return 0x53u;
    }

    uint32_t out_start = (uint32_t)start_pos;
    if (f->afp_fork_id != 0u) {
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (client != NULL) {
            uint8_t afp_flags = (uint8_t)((lock_flag & 0x01u) | (lock_flag & 0x80u));
            uint32_t afp_range_start = out_start;
            if (!afp_byte_range_lock(client, f->afp_fork_id, afp_flags,
                                     (uint32_t)(int32_t)signed_off, len24,
                                     &afp_range_start, AFP_TCP_TIMEOUT_MS)) {
                if (client->rx_dsi_error == AFPERR_RANGEOVR) {
                    return MLI_ERR_OUT_OF_RANGE; /* 0x4D: Same-session overlap */
                }
                if (client->rx_dsi_error == AFPERR_LOCKERR ||
                    client->rx_dsi_error == AFPERR_ACCESS) {
                    return MLI_ERR_ACCESS; /* 0x4E: Other-user conflict */
                }
                if (client->rx_dsi_error == AFPERR_NLOCK ||
                    client->rx_dsi_error == AFPERR_PARAM) {
                    return 0x53u; /* Invalid parameter */
                }
                return MLI_ERR_IO; /* 0x27 */
            }
            if (afp_range_start <= 0xFFFFFFu) {
                out_start = afp_range_start;
            }
        }
    }

    resp_param[9]  = (uint8_t)(out_start & 0xFFu);
    resp_param[10] = (uint8_t)((out_start >> 8) & 0xFFu);
    resp_param[11] = (uint8_t)((out_start >> 16) & 0xFFu);
    return MLI_ERR_OK;
}
