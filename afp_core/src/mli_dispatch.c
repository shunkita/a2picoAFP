/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "mli_rpc_defs.h"
#include "dsi_afp.h"
#include "mli_dispatch.h"
#include "mli_internal.h"
#ifndef A2PICO_HOST_TEST
#include "pico/time.h"
#endif

__attribute__((weak)) bool afp_get_cached_server_time(uint32_t *out_afp_sec, uint32_t *out_captured_ms) {
    (void)out_afp_sec; (void)out_captured_ms;
    return false;
}
__attribute__((weak)) bool afp_get_srvr_parms(afp_client_t *client, afp_srvr_parms_t *parms,
                                                uint32_t timeout_ms) {
    (void)client; (void)parms; (void)timeout_ms;
    return false;
}

static uint32_t s_server_time_afp = 0u;
static uint32_t s_server_time_captured_ms = 0u;
static bool s_server_time_valid = false;
static uint32_t s_test_now_ms = 0u;
static bool s_test_now_ms_enabled = false;

void mli_set_server_time(uint32_t afp_sec, uint32_t captured_ms) {
    s_server_time_afp = afp_sec;
    s_server_time_captured_ms = captured_ms;
    s_server_time_valid = (afp_sec != 0u);
}

void mli_set_test_now_ms(uint32_t now_ms, bool enabled) {
    s_test_now_ms = now_ms;
    s_test_now_ms_enabled = enabled;
}

static uint32_t mli_current_boot_ms(void) {
    if (s_test_now_ms_enabled) {
        return s_test_now_ms;
    }
#ifndef A2PICO_HOST_TEST
    return to_ms_since_boot(get_absolute_time());
#else
    return 0u;
#endif
}

/* Raw parameter block byte sizes for Call IDs $C0..$D1 */
static const uint8_t s_param_block_sizes[18] = {
    12, /* $C0 CREATE */
    3,  /* $C1 DESTROY */
    5,  /* $C2 RENAME */
    12, /* $C3 SET_FILE_INFO */
    18, /* $C4 GET_FILE_INFO */
    4,  /* $C5 ON_LINE */
    3,  /* $C6 SET_PREFIX */
    3,  /* $C7 GET_PREFIX */
    6,  /* $C8 OPEN */
    4,  /* $C9 NEWLINE */
    8,  /* $CA READ */
    8,  /* $CB WRITE */
    2,  /* $CC CLOSE */
    2,  /* $CD FLUSH */
    5,  /* $CE SET_MARK */
    5,  /* $CF GET_MARK */
    5,  /* $D0 SET_EOF */
    5   /* $D1 GET_EOF */
};

/* Raw parameter block byte sizes for PFI subcommands $2A..$3A */
static const uint8_t s_pfi_param_sizes[17] = {
    9,  /* $2A FIUserPrefix */
    25, /* $2B FILogin */
    17, /* $2C FILoginCont */
    5,  /* $2D FILogOut */
    17, /* $2E FIMountVol */
    11, /* $2F FIListSessions */
    5,  /* $30 FITimeZone */
    8,  /* $31 FIGetSrcPath */
    21, /* $32 FIAccess */
    7,  /* $33 FINaming (legacy 7B compat) */
    13, /* $34 ConvertTime */
    0,  /* $35 Reserved */
    0,  /* $36 FISetBuffer */
    0,  /* $37 FIHooks */
    35, /* $38 FILogin2 */
    11, /* $39 FIListSessions2 */
    7   /* $3A FIGetSVersion */
};

/* Through RPC Dispatch Engine */
uint16_t mli_rpc_dispatch(const uint8_t *req, uint16_t req_len, uint8_t *resp, uint16_t max_resp_len) {
    if (req == NULL || resp == NULL || req_len < 2 || max_resp_len < 4) {
        return 0;
    }
    uint8_t call_id = req[0];
    printf("[MLI] call=$%02X len=%u\n", call_id, (unsigned)req_len);
    mli_clear_resolved_devnum();
    uint8_t psize = 0;
    if (call_id == 0x42) {
        uint8_t subcmd = (req_len >= 3) ? req[2] : 0x00;
        if (subcmd == 0x02) {
            psize = 15; /* $02 GetInfo (0x0F) */
        } else if (subcmd == 0x10) {
            psize = 24; /* $10 LookupName (0x18) */
        } else if (subcmd == 0x1A) {
            psize = 16; /* $1A GetMyZone (0x10) */
        } else if (subcmd >= 0x2A && subcmd <= 0x3A) {
            psize = s_pfi_param_sizes[subcmd - 0x2A];
        }
        if (psize == 0) {
            psize = (req_len >= 3) ? 2 : 0;
            if (psize == 0) {
                resp[0] = MLI_ERR_BAD_CALL;
                return 1;
            }
            uint16_t min_err_resp = (uint16_t)(1 + psize + 2);
            if (max_resp_len < min_err_resp) {
                return 0;
            }
            resp[0] = MLI_ERR_BAD_CALL;
            memcpy(&resp[1], &req[1], psize);
            resp[1 + psize] = 0x00;
            resp[2 + psize] = 0x00;
            return min_err_resp;
        }
    } else if (call_id == 0x82) {
        uint8_t machid = req[1];
        if ((machid & 0x01u) != 0u) {
            resp[0] = STATUS_BYPASS;
            return 1;
        }
        if (!s_server_time_valid) {
            uint32_t cached_sec = 0u, cached_ms = 0u;
            if (afp_get_cached_server_time(&cached_sec, &cached_ms) && cached_sec != 0u) {
                s_server_time_afp = cached_sec;
                s_server_time_captured_ms = cached_ms;
                s_server_time_valid = true;
            }
        }
        if (!s_server_time_valid) {
            afp_client_t *c = (afp_client_t *)mli_get_afp_client();
            if (c != NULL && c->connected) {
                afp_srvr_parms_t parms;
                if (afp_get_srvr_parms(c, &parms, AFP_TCP_TIMEOUT_MS) && parms.server_time != 0u) {
                    mli_set_server_time(parms.server_time, mli_current_boot_ms());
                }
            }
        }
        if (!s_server_time_valid) {
            resp[0] = STATUS_BYPASS;
            return 1;
        }
        if (max_resp_len < 7u) {
            return 0;
        }
        uint32_t now_ms = mli_current_boot_ms();
        uint32_t elapsed_sec = (now_ms >= s_server_time_captured_ms)
                                   ? ((now_ms - s_server_time_captured_ms) / 1000u)
                                   : 0u;
        uint32_t cur_afp = s_server_time_afp + elapsed_sec;
        uint16_t pdate = 0u, ptime = 0u;
        mli_afp_time_to_prodos(cur_afp, &pdate, &ptime);
        resp[0] = MLI_ERR_OK;
        resp[1] = 0x04u;
        resp[2] = 0x00u;
        resp[3] = (uint8_t)(pdate & 0xFFu);
        resp[4] = (uint8_t)((pdate >> 8) & 0xFFu);
        resp[5] = (uint8_t)(ptime & 0xFFu);
        resp[6] = (uint8_t)((ptime >> 8) & 0xFFu);
        return 7u;
    } else if (call_id == 0xD2 || call_id == 0xD3) {
        resp[0] = STATUS_BYPASS;
        return 1;
    } else if (call_id == 0x43) {
        psize = 7;
    } else if (call_id == 0x44) {
        psize = 12;
    } else if (call_id >= 0xC0 && call_id <= 0xD1) {
        psize = s_param_block_sizes[call_id - 0xC0];
    } else {
        printf("[MLI] ERR call=$%02X err=$%02X (BAD_CALL)\n", call_id, MLI_ERR_BAD_CALL);
        resp[0] = MLI_ERR_BAD_CALL;
        return 1;
    }
    if (req_len < (uint16_t)(1 + psize)) {
        resp[0] = MLI_ERR_BAD_PARAM_CNT;
        return 1;
    }
    uint16_t min_resp_len = 1 + psize + 2;
    if (max_resp_len < min_resp_len) {
        return 0;
    }

    /* Initialize response packet */
    resp[0] = MLI_ERR_OK;
    memcpy(&resp[1], &req[1], psize);
    resp[1 + psize] = 0x00; /* Output Data Len low */
    resp[2 + psize] = 0x00; /* Output Data Len high */
    const uint8_t *payload = &req[1 + psize];
    uint16_t payload_len = req_len - (1 + psize);
    uint16_t out_data_len = 0;
    uint8_t err = MLI_ERR_OK;

    /* For ref_num-based calls ($C9..$D1, excluding CLOSE/FLUSH ref_num == 0),
     * capture the file entry's owning unit_num before handlers (e.g. CLOSE)
     * clear the table slot. Matches WS Card ROM bank0 L3526-L3535. */
    if (call_id >= 0xC9u && call_id <= 0xD1u && req_len >= 3u) {
        uint8_t req_ref = req[2];
        if (req_ref != 0u) {
            const mli_file_entry_t *fe = mli_file_get_entry(req_ref);
            if (fe != NULL) {
                mli_set_resolved_devnum(fe->unit_num);
            }
        }
    }

    switch (call_id) {
    case 0x42: /* AppleShare PFI */
        err = mli_volume_rpc_pfi(&req[1], &resp[1], payload, payload_len,
                                 &resp[min_resp_len],
                                 (uint16_t)(max_resp_len - min_resp_len), &out_data_len);
        break;
    case 0x43: /* SPECIAL_OPEN_FORK */
        err = mli_file_rpc_special_open(&req[1], payload, payload_len, &resp[1],
                                        &resp[min_resp_len],
                                        (uint16_t)(max_resp_len - min_resp_len),
                                        &out_data_len);
        break;
    case 0x44: /* BYTE_RANGE_LOCK */
        err = mli_file_rpc_byte_range_lock(&req[1], &resp[1]);
        break;
    case 0xC0: /* CREATE */
        err = mli_file_mgmt_rpc_create(&req[1], payload, payload_len);
        break;
    case 0xC1: /* DESTROY */
        err = mli_file_mgmt_rpc_destroy(payload, payload_len);
        break;
    case 0xC2: /* RENAME */
        err = mli_file_mgmt_rpc_rename(payload, payload_len);
        break;
    case 0xC3: /* SET_FILE_INFO */
        err = mli_file_mgmt_rpc_set_info(&req[1], psize, payload, payload_len);
        break;
    case 0xC4: /* GET_FILE_INFO */
        err = mli_file_mgmt_rpc_get_info(payload, payload_len, &resp[1]);
        break;
    case 0xC5: { /* ON_LINE */
        uint8_t req_unit = (req_len >= 3) ? req[2] : 0x00;
        err = mli_volume_rpc_online(req_unit, &resp[min_resp_len],
                                    (uint16_t)(max_resp_len - min_resp_len), &out_data_len);
        break;
    }
    case 0xC6: { /* SET_PREFIX */
        bool bypass = false;
        err = mli_prefix_rpc_set(payload, payload_len, &bypass);
        break;
    }
    case 0xC7: { /* GET_PREFIX */
        bool bypass = false;
        err = mli_prefix_rpc_get(&resp[min_resp_len],
                                 (uint16_t)(max_resp_len - min_resp_len),
                                 &out_data_len, &bypass);
        if (err == MLI_ERR_DEVICE_ERR) {
            resp[0] = MLI_ERR_DEVICE_ERR;
            return min_resp_len;
        }
        break;
    }
    case 0xC8: /* OPEN */
        err = mli_file_rpc_open(&req[1], payload, payload_len, &resp[1],
                                &resp[min_resp_len],
                                (uint16_t)(max_resp_len - min_resp_len),
                                &out_data_len);
        break;
    case 0xC9: /* NEWLINE */
        err = mli_file_rpc_newline(&req[1], &resp[1]);
        break;
    case 0xCA: /* READ */
        err = mli_file_rpc_read(&req[1], &resp[1], &resp[min_resp_len], &out_data_len);
        break;
    case 0xCB: /* WRITE */
        err = mli_file_rpc_write(&req[1], payload, payload_len, &resp[1]);
        break;
    case 0xCC: /* CLOSE */
        err = mli_file_rpc_close(&req[1], &resp[1]);
        break;
    case 0xCD: /* FLUSH */
        err = mli_file_rpc_flush(&req[1], &resp[1]);
        break;
    case 0xCE: /* SET_MARK */
        err = mli_file_rpc_set_mark(&req[1], &resp[1]);
        break;
    case 0xCF: /* GET_MARK */
        err = mli_file_rpc_get_mark(&req[1], &resp[1]);
        break;
    case 0xD0: /* SET_EOF */
        err = mli_file_rpc_set_eof(&req[1], &resp[1]);
        break;
    case 0xD1: /* GET_EOF */
        err = mli_file_rpc_get_eof(&req[1], &resp[1]);
        break;
    default:
        err = MLI_ERR_BAD_CALL;
        break;
    }

    if (err != MLI_ERR_OK && err != MLI_ERR_EOF) {
        afp_client_t *c = (afp_client_t *)mli_get_afp_client();
        printf("[MLI] ERR call=$%02X err=$%02X dsi_err=%ld\n",
               call_id, err, c ? (long)c->rx_dsi_error : 0L);
    }
    resp[0] = err;
    if (err != MLI_ERR_OK && call_id != 0xCA && call_id != 0x42) {
        out_data_len = 0;
    }
    if (call_id == 0x42 && err == MLI_ERR_OK) {
        uint8_t devlst_entries[14];
        uint8_t devlst_cnt = 0;
        mli_devlst_sync_op_t sync_op =
            mli_volume_take_devlst_sync(devlst_entries, 14u, &devlst_cnt);
        if (sync_op != MLI_DEVLST_SYNC_NONE && devlst_cnt > 0u) {
            uint16_t sync_hdr_len = (uint16_t)(4u + devlst_cnt);
            if (max_resp_len >= (uint16_t)(min_resp_len + sync_hdr_len + out_data_len)) {
                memmove(&resp[1u + sync_hdr_len], &resp[1u], psize);
                resp[0] = (uint8_t)(STATUS_GLOBAL_SYNC | (err & 0x7Fu));
                resp[1] = (sync_op == MLI_DEVLST_SYNC_HIDE)
                              ? SYNC_FLAG_DEVLST_HIDE
                              : SYNC_FLAG_DEVLST_SHOW;
                resp[2] = 0x00; /* PFIXPTR unused (Bit 0 = 0) */
                resp[3] = 0x00; /* DEVNUM unused (Bit 1 = 0) */
                resp[4] = devlst_cnt;
                memcpy(&resp[5], devlst_entries, devlst_cnt);
                resp[1u + sync_hdr_len + psize] = (uint8_t)(out_data_len & 0xFFu);
                resp[2u + sync_hdr_len + psize] = (uint8_t)((out_data_len >> 8) & 0xFFu);
                return (uint16_t)(min_resp_len + sync_hdr_len + out_data_len);
            }
        }
    }
    resp[1 + psize] = (uint8_t)(out_data_len & 0xFF);
    resp[2 + psize] = (uint8_t)((out_data_len >> 8) & 0xFF);
    uint16_t total_len = (uint16_t)(min_resp_len + out_data_len);

    /* Attach STATUS_GLOBAL_SYNC ($80) + SYNC_FLAG_DEVNUM ($02) for path-based
     * ($C0..$C4, $C8) and ref_num-based ($C9..$D1, ref_num != 0) calls when a
     * mounted AFP volume was resolved. Excludes $42 PFI, $C5 ON_LINE,
     * $C6 SET_PREFIX (handled in mli_core.c), and $C7 GET_PREFIX. */
    bool devnum_call =
        ((call_id >= 0xC0u && call_id <= 0xC4u) ||
         (call_id >= 0xC8u && call_id <= 0xD1u)) &&
        !((call_id == 0xCCu || call_id == 0xCDu) && req[2] == 0u);
    if (devnum_call) {
        uint8_t devnum = mli_get_resolved_devnum();
        if (devnum != 0u && max_resp_len >= (uint16_t)(total_len + 3u)) {
            memmove(&resp[4u], &resp[1u], (size_t)(total_len - 1u));
            resp[0] = (uint8_t)(STATUS_GLOBAL_SYNC | (err & 0x7Fu));
            resp[1] = SYNC_FLAG_DEVNUM;
            resp[2] = 0x00u; /* PFIXPTR unused (Bit 0 = 0) */
            resp[3] = devnum; /* unit_num & 0xF0 */
            return (uint16_t)(total_len + 3u);
        }
    }
    return total_len;
}
