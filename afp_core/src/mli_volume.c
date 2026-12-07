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
#include <strings.h>
#include "mli_rpc_defs.h"
#include "mli_dispatch.h"
#include "mli_internal.h"

__attribute__((weak)) size_t volume_match_get_count(void);
__attribute__((weak)) int volume_match_get_entry(
    size_t index, uint8_t *out_unit_num, uint16_t *out_afp_vol_id,
    char *out_vol_name, size_t max_name);

static uint8_t s_pfi_33_state = 0x00;
static mli_devlst_sync_op_t s_pfi_devlst_sync_op = MLI_DEVLST_SYNC_NONE;
static uint8_t s_pfi_devlst_sync_units[14];
static uint8_t s_pfi_devlst_sync_count = 0;
static char s_pfi_src_path[129] = "";

void mli_pfi_set_devlst_sync(mli_devlst_sync_op_t op, const uint8_t *units, uint8_t count) {
    s_pfi_devlst_sync_op = op;
    if (units != NULL && count > 0u) {
        uint8_t n = (count <= 14u) ? count : 14u;
        memcpy(s_pfi_devlst_sync_units, units, n);
        s_pfi_devlst_sync_count = n;
    } else {
        s_pfi_devlst_sync_count = 0u;
    }
}

void mli_set_src_path(const char *path) {
    if (path != NULL) {
        strncpy(s_pfi_src_path, path, sizeof(s_pfi_src_path) - 1u);
        s_pfi_src_path[sizeof(s_pfi_src_path) - 1u] = '\0';
    } else {
        s_pfi_src_path[0] = '\0';
    }
}

const char *mli_get_src_path(void) {
    return s_pfi_src_path;
}

static void write_pfi_pstring(uint8_t *dst, size_t field_bytes, const char *src) {
    memset(dst, 0x00, field_bytes);
    if (src == NULL || field_bytes < 2u) {
        return;
    }
    size_t len = strlen(src);
    if (len > field_bytes - 1u) {
        len = field_bytes - 1u;
    }
    dst[0] = (uint8_t)len;
    if (len > 0u) {
        memcpy(&dst[1], src, len);
    }
}

uint8_t mli_pfi_set_result(uint8_t *resp_param, uint16_t pfi_err, uint8_t mli_err) {
    resp_param[2] = (uint8_t)(pfi_err & 0xFFu);
    resp_param[3] = (uint8_t)((pfi_err >> 8) & 0xFFu);
    return mli_err;
}

static void build_online_record(uint8_t *dst16, uint8_t unit_num, const char *vol_name) {
    memset(dst16, 0x00, 16);
    if (vol_name == NULL) {
        dst16[0] = (uint8_t)(unit_num & 0xF0);
        return;
    }
    const char *p = vol_name;
    if (*p == '/') {
        p++;
    }
    size_t name_len = 0;
    while (p[name_len] != '\0' && name_len < 15) {
        char c = p[name_len];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - ('a' - 'A'));
        }
        dst16[1 + name_len] = (uint8_t)c;
        name_len++;
    }
    dst16[0] = (uint8_t)((unit_num & 0xF0) | (name_len & 0x0F));
}

static bool find_mounted_volume_by_unit(uint8_t req_unit, uint8_t *out_unit,
                                        char *out_name, size_t max_name) {
    uint8_t target_nibble = (uint8_t)(req_unit & 0xF0);
    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0) {
        size_t cnt = volume_match_get_count();
        for (size_t i = 0; i < cnt; i++) {
            uint8_t u = 0;
            char vname[16];
            if (volume_match_get_entry(i, &u, NULL, vname, sizeof(vname)) == 0) {
                if ((u & 0xF0) == target_nibble) {
                    if (out_unit != NULL) {
                        *out_unit = u;
                    }
                    if (out_name != NULL && max_name > 0) {
                        strncpy(out_name, vname, max_name - 1);
                        out_name[max_name - 1] = '\0';
                    }
                    return true;
                }
            }
        }
    } else {
        uint8_t fallback_unit = mli_get_unit_num();
        if ((fallback_unit & 0xF0) == target_nibble && mli_get_volume_name()[0] != '\0') {
            if (out_unit != NULL) {
                *out_unit = fallback_unit;
            }
            if (out_name != NULL && max_name > 0) {
                strncpy(out_name, mli_get_volume_name(), max_name - 1);
                out_name[max_name - 1] = '\0';
            }
            return true;
        }
    }
    return false;
}

static uint8_t pfi_list_sessions_common(const uint8_t *req_param, uint8_t *resp_param,
                                      uint8_t *out_buf, uint16_t max_out, uint16_t *out_len,
                                      bool extended_97b) {
    const char *srv_name = "";
    const char *zn_name = "*";
    mli_pfi_get_session_info(&srv_name, &zn_name, NULL, NULL);

    uint16_t rec_size = extended_97b ? 97u : 32u;
    size_t total_vols = 0u;
    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0u) {
        total_vols = volume_match_get_count();
    } else if (mli_get_volume_name()[0] != '\0') {
        total_vols = 1u;
    }
    if (total_vols > 14u) {
        total_vols = 14u;
    }

    size_t max_entries = extended_97b
        ? (size_t)(((uint16_t)req_param[4] | ((uint16_t)req_param[5] << 8)) / 97u)
        : (size_t)((req_param[5] > 14u) ? 14u : req_param[5]);
    size_t max_by_rpc = (size_t)(max_out / rec_size);
    size_t fit_cnt = total_vols;
    if (fit_cnt > max_entries) fit_cnt = max_entries;
    if (fit_cnt > max_by_rpc) fit_cnt = max_by_rpc;

    uint8_t out_count = 0u;
    bool use_vm = (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
                   volume_match_get_count() > 0u);
    for (size_t i = 0u; i < fit_cnt; i++) {
        uint8_t u = 0u;
        uint16_t vid = 0u;
        char vname[16];
        vname[0] = '\0';
        if (use_vm) {
            if (volume_match_get_entry(i, &u, &vid, vname, sizeof(vname)) != 0 || vname[0] == '\0') {
                continue;
            }
        } else {
            u = mli_get_unit_num();
            vid = mli_get_afp_vol_id();
            strncpy(vname, mli_get_volume_name(), sizeof(vname) - 1u);
            vname[sizeof(vname) - 1u] = '\0';
        }
        const char *p = (vname[0] == '/') ? &vname[1] : vname;
        uint8_t *dst = &out_buf[(uint16_t)out_count * rec_size];
        memset(dst, 0x00, rec_size);
        if (extended_97b) {
            dst[0] = 0x01u;
            dst[1] = (uint8_t)(u & 0xF0u);
            write_pfi_pstring(&dst[2], 28u, p);
            dst[30] = (uint8_t)(vid & 0xFFu);
            dst[31] = (uint8_t)((vid >> 8) & 0xFFu);
            write_pfi_pstring(&dst[32], 32u, srv_name);
            write_pfi_pstring(&dst[64], 33u, zn_name);
        } else {
            size_t vlen = strlen(p);
            if (vlen > 15u) vlen = 15u;
            dst[2] = (uint8_t)vlen;
            memcpy(&dst[3], p, vlen);
        }
        out_count++;
    }
    resp_param[10] = out_count;
    *out_len = (uint16_t)((uint16_t)out_count * rec_size);
    if (extended_97b && out_count < total_vols) {
        return mli_pfi_set_result(resp_param, 0x0A0Bu, 0x88u);
    }
    if (!extended_97b && max_by_rpc < total_vols && max_by_rpc < max_entries) {
        return mli_pfi_set_result(resp_param, 0x0A0Bu, MLI_ERR_DEVICE_ERR);
    }
    return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
}

uint8_t mli_volume_rpc_pfi(const uint8_t *req_param, uint8_t *resp_param,
                           const uint8_t *in_data, uint16_t in_len,
                           uint8_t *out_buf, uint16_t max_out, uint16_t *out_len) {
    *out_len = 0;
    s_pfi_devlst_sync_op = MLI_DEVLST_SYNC_NONE;
    s_pfi_devlst_sync_count = 0u;
    uint8_t subcall = req_param[1];

    switch (subcall) {
    case 0x02:
    case 0x10:
    case 0x1A:
        return mli_atalk_pfi_rpc(subcall, req_param, resp_param, in_data, in_len,
                                 out_buf, max_out, out_len);
    case 0x33: { /* FINaming: Real WS Card ROM bank0 L2976-L3030 */
        uint8_t flags = (uint8_t)(req_param[4] & 0xC0u);
        uint8_t state = (uint8_t)(req_param[5] & 0xC0u);
        resp_param[4] = flags;
        if (flags == 0x00u) {
            resp_param[5] = s_pfi_33_state;
        } else {
            resp_param[5] = state;
            if ((flags & 0x80u) != 0u) {
                s_pfi_33_state = (uint8_t)((s_pfi_33_state & 0x7Fu) | (state & 0x80u));
            }
            if ((flags & 0x40u) != 0u) {
                s_pfi_33_state = (uint8_t)((s_pfi_33_state & 0xBFu) | (state & 0x40u));
                s_pfi_devlst_sync_op = ((state & 0x40u) != 0u)
                                           ? MLI_DEVLST_SYNC_HIDE
                                           : MLI_DEVLST_SYNC_SHOW;
            }
        }
        return MLI_ERR_OK;
    }
    case 0x2F: /* FIListSessions (32B/entry) */
        return pfi_list_sessions_common(req_param, resp_param, out_buf, max_out, out_len, false);
    case 0x39: /* FIListSessions2 (97B/entry) */
        return pfi_list_sessions_common(req_param, resp_param, out_buf, max_out, out_len, true);
    case 0x2A: { /* FIUserPrefix: Returns 64-byte Pascal user directory prefix */
        if (req_param[4] != 0x00u) {
            return mli_pfi_set_result(resp_param, 0x0A16u, 0x88u); /* Parameter error */
        }
        if (out_buf == NULL || max_out < 64u) {
            return mli_pfi_set_result(resp_param, 0x0A0Bu, MLI_ERR_DEVICE_ERR);
        }
        const char *upfx = "";
        mli_pfi_get_session_info(NULL, NULL, &upfx, NULL);
        write_pfi_pstring(out_buf, 64u, upfx);
        *out_len = 64u;
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
    }
    case 0x31: { /* FIGetSrcPath: Returns last opened/launched pathname (<=129B) */
        size_t slen = strlen(s_pfi_src_path);
        if (slen > 128u) slen = 128u;
        uint16_t need = (uint16_t)(slen + 1u);
        if (out_buf == NULL || max_out < need) {
            return mli_pfi_set_result(resp_param, 0x0A0Bu, MLI_ERR_DEVICE_ERR);
        }
        out_buf[0] = (uint8_t)slen;
        if (slen > 0u) memcpy(&out_buf[1], s_pfi_src_path, slen);
        *out_len = need;
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
    }
    case 0x3A: { /* FIGetSVersion: Returns 2-byte AFP version for session */
        uint8_t sess_num = req_param[4];
        uint16_t ver = 0u;
        mli_pfi_get_session_info(NULL, NULL, NULL, &ver);
        bool has_session = (mli_get_afp_client() != NULL) ||
                           (volume_match_get_count != NULL && volume_match_get_count() > 0u) ||
                           (mli_get_volume_name()[0] != '\0');
        if (!has_session || ver == 0x0000u || sess_num != 0x01u) {
            resp_param[5] = 0x00u;
            resp_param[6] = 0x00u;
            return mli_pfi_set_result(resp_param, 0x0A06u, 0x88u);
        }
        resp_param[5] = (uint8_t)(ver & 0xFFu);
        resp_param[6] = (uint8_t)((ver >> 8) & 0xFFu);
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
    }
    case 0x30:
        return mli_pfi_rpc_time_zone(req_param, resp_param);
    case 0x32:
        return mli_pfi_rpc_access(req_param, resp_param, in_data, in_len, out_buf, max_out, out_len);
    case 0x34:
        return mli_pfi_rpc_convert_time(req_param, resp_param);
    case 0x2B:
        return mli_pfi_rpc_login(req_param, resp_param, in_data, in_len, out_buf, max_out, out_len, false);
    case 0x38:
        return mli_pfi_rpc_login(req_param, resp_param, in_data, in_len, out_buf, max_out, out_len, true);
    case 0x2C:
        return mli_pfi_rpc_login_cont(req_param, resp_param, in_data, in_len, out_buf, max_out, out_len);
    case 0x2E:
        return mli_pfi_rpc_mount_vol(req_param, resp_param, in_data, in_len);
    case 0x2D:
        return mli_pfi_rpc_logout(req_param, resp_param);
    case 0x35:
    case 0x36:
    case 0x37:
    default:
        return MLI_ERR_BAD_CALL;
    }
}

mli_devlst_sync_op_t mli_volume_take_devlst_sync(uint8_t *out_entries,
                                                 uint8_t max_entries,
                                                 uint8_t *out_count) {
    mli_devlst_sync_op_t op = s_pfi_devlst_sync_op;
    s_pfi_devlst_sync_op = MLI_DEVLST_SYNC_NONE;
    if (out_count != NULL) {
        *out_count = 0;
    }
    if (op == MLI_DEVLST_SYNC_NONE || out_entries == NULL || out_count == NULL || max_entries == 0) {
        return MLI_DEVLST_SYNC_NONE;
    }

    uint8_t cnt = 0;
    if (s_pfi_devlst_sync_count > 0u) {
        cnt = (s_pfi_devlst_sync_count <= max_entries) ? s_pfi_devlst_sync_count : max_entries;
        memcpy(out_entries, s_pfi_devlst_sync_units, cnt);
        s_pfi_devlst_sync_count = 0u;
    } else if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
               volume_match_get_count() > 0) {
        size_t total = volume_match_get_count();
        for (size_t i = 0; i < total && cnt < max_entries; i++) {
            uint8_t unit = 0;
            if (volume_match_get_entry(i, &unit, NULL, NULL, 0) == 0 && (unit & 0xF0u) != 0u) {
                out_entries[cnt++] = (uint8_t)((unit & 0xF0u) | 0x04u);
            }
        }
    } else if (mli_get_volume_name()[0] != '\0' && (mli_get_unit_num() & 0xF0u) != 0u) {
        out_entries[cnt++] = (uint8_t)((mli_get_unit_num() & 0xF0u) | 0x04u);
    }
    *out_count = cnt;
    return (cnt > 0u) ? op : MLI_DEVLST_SYNC_NONE;
}

uint8_t mli_volume_rpc_online(uint8_t req_unit, uint8_t *out_buf,
                              uint16_t max_out, uint16_t *out_len) {
    *out_len = 0;
    if (req_unit != 0x00) {
        /* Single unit query: 16-byte ($10) record */
        uint8_t found_unit = 0;
        char found_name[16];
        if (!find_mounted_volume_by_unit(req_unit, &found_unit, found_name, sizeof(found_name))) {
            return MLI_ERR_DEV_NOT_CONNECTED;
        }
        if (max_out < 16u) {
            return MLI_ERR_DEVICE_ERR;
        }
        *out_len = 16u;
        build_online_record(out_buf, found_unit, found_name);
        return MLI_ERR_OK;
    }

    /* All units query (unit_num == 0): 16*(N+K) bytes + $00 terminator (max 15 records = 241B) */
    const size_t max_records = 15;
    size_t n = 0;
    size_t k = 0;
    uint8_t temp_recs[15 * 16];
    if (volume_match_get_count != NULL && volume_match_get_entry != NULL) {
        size_t cnt = volume_match_get_count();
        if (cnt > max_records) {
            cnt = max_records;
        }
        for (size_t i = 0; i < cnt; i++) {
            uint8_t u = 0;
            char vname[16];
            if (volume_match_get_entry(i, &u, NULL, vname, sizeof(vname)) == 0) {
                build_online_record(&temp_recs[n * 16], u, vname);
                n++;
            }
        }
    } else if (mli_get_volume_name()[0] != '\0') {
        build_online_record(&temp_recs[0], mli_get_unit_num(), mli_get_volume_name());
        n = 1;
    }
    const uint8_t *local_cache = NULL;
    uint16_t local_cache_len = mli_get_local_online_cache(&local_cache);
    if (n < max_records && local_cache_len >= 16 && local_cache != NULL) {
        size_t cache_recs = local_cache_len / 16;
        size_t rem = max_records - n;
        if (cache_recs > rem) {
            cache_recs = rem;
        }
        memcpy(&temp_recs[n * 16], local_cache, cache_recs * 16);
        k = cache_recs;
    }
    uint16_t rec_bytes = (uint16_t)((n + k) * 16);
    uint16_t need = (uint16_t)(rec_bytes + 1); /* +1 for $00 terminator */
    if (max_out < need) {
        return MLI_ERR_DEVICE_ERR;
    }
    if (rec_bytes > 0) {
        memcpy(out_buf, temp_recs, rec_bytes);
    }
    out_buf[rec_bytes] = 0x00;
    *out_len = need;
    return MLI_ERR_OK;
}
