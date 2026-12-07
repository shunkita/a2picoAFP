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

static bool extract_leading_volume(const char *full_path, const char **out_name, size_t *out_len) {
    if (full_path == NULL || full_path[0] != '/') {
        return false;
    }
    const char *p = &full_path[1];
    size_t vlen = 0;
    while (p[vlen] != '\0' && p[vlen] != '/') {
        vlen++;
    }
    if (vlen == 0 || vlen > 15) {
        return false;
    }
    *out_name = p;
    *out_len = vlen;
    return true;
}

static bool is_afp_volume_path(const char *full_path, uint8_t *out_unit_num) {
    const char *p = NULL;
    size_t vlen = 0;
    if (!extract_leading_volume(full_path, &p, &vlen)) {
        return false;
    }

    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0) {
        size_t cnt = volume_match_get_count();
        for (size_t i = 0; i < cnt; i++) {
            uint8_t u = 0;
            char vname[16];
            if (volume_match_get_entry(i, &u, NULL, vname, sizeof(vname)) == 0) {
                if (strlen(vname) == vlen && strncasecmp(p, vname, vlen) == 0) {
                    if (out_unit_num != NULL) {
                        *out_unit_num = u;
                    }
                    return true;
                }
            }
        }
        return false;
    }

    const char *def_vol = mli_get_volume_name();
    if (def_vol != NULL && def_vol[0] != '\0' &&
        strlen(def_vol) == vlen && strncasecmp(p, def_vol, vlen) == 0) {
        if (out_unit_num != NULL) {
            *out_unit_num = mli_get_unit_num();
        }
        return true;
    }
    return false;
}

static bool is_cached_local_volume_path(const char *full_path) {
    const char *p = NULL;
    size_t vlen = 0;
    if (!extract_leading_volume(full_path, &p, &vlen)) {
        return false;
    }

    const uint8_t *cache_data = NULL;
    uint16_t cache_len = mli_get_local_online_cache(&cache_data);
    if (cache_data == NULL || cache_len < 16) {
        return false;
    }

    for (uint16_t off = 0; (uint16_t)(off + 16u) <= cache_len; off += 16u) {
        const uint8_t *rec = &cache_data[off];
        uint8_t name_len = rec[0] & 0x0Fu;
        if (name_len == 0) {
            continue; /* Skip error records (empty/unmounted drive) */
        }
        if (name_len == vlen && strncasecmp(p, (const char *)&rec[1], vlen) == 0) {
            return true;
        }
    }
    return false;
}

static uint8_t mli_prefix_clear_bypass(bool *out_bypass, bool sync_pfixptr) {
    mli_set_prefix_str("");
    mli_set_prefix_sync_state(sync_pfixptr, 0x00, false, 0x00);
    if (out_bypass != NULL) {
        *out_bypass = true;
    }
    return STATUS_BYPASS;
}

uint8_t mli_prefix_rpc_set(const uint8_t *payload, uint16_t payload_len, bool *out_bypass) {
    if (out_bypass != NULL) {
        *out_bypass = false;
    }

    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, path_buf, &path_len);
    if (err != MLI_ERR_OK) {
        return err;
    }

    /* (a) Empty "" or "/": clear AFP state, instruct $BF9A=$00 ($BF30 unchanged), bypass */
    if (path_len == 0 || (path_len == 1 && path_buf[0] == '/')) {
        return mli_prefix_clear_bypass(out_bypass, true);
    }

    uint8_t target_unit = mli_get_unit_num();
    if (path_buf[0] == '/') {
        if (!is_afp_volume_path(path_buf, &target_unit)) {
            if (is_cached_local_volume_path(path_buf)) {
                /* Sync $BF9A=$00 only when transitioning out of an active AFP prefix */
                bool was_active = mli_is_prefix_active();
                return mli_prefix_clear_bypass(out_bypass, was_active);
            }
            return MLI_ERR_VOL_NOT_FOUND;
        }
    } else {
        if (!mli_is_prefix_active()) {
            /* Already on local volume: pure bypass without clobbering host $BF9A */
            return mli_prefix_clear_bypass(out_bypass, false);
        }
        is_afp_volume_path(mli_get_prefix_str(), &target_unit);
    }

    /* (b) AFP volume target: verify directory existence via unified resolver */
    (void)mli_ensure_afp_connected();
    char resolved_path[PRODOS_MAX_PATH_LEN + 1];
    mli_afp_resolved_t resolved;
    err = mli_resolve_afp_target(path_buf, true, resolved_path, sizeof(resolved_path), &resolved);
    if (err != MLI_ERR_OK) {
        printf("[MLI] mli_prefix_rpc_set resolve err=$%02X path=\"%s\"\n", err, path_buf);
        return err;
    }
    if (resolved.unit_num != 0) {
        target_unit = resolved.unit_num;
    }

    size_t rlen = strlen(resolved_path);
    char norm_prefix[PRODOS_MAX_PATH_LEN + 2];
    if (rlen > PRODOS_MAX_PATH_LEN) {
        return MLI_ERR_BAD_PATH_LEN;
    }
    memcpy(norm_prefix, resolved_path, rlen + 1);
    if (rlen > 0 && norm_prefix[rlen - 1] != '/') {
        if (rlen + 1 > PRODOS_MAX_PATH_LEN) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        norm_prefix[rlen++] = '/';
        norm_prefix[rlen] = '\0';
    }

    mli_set_prefix_str(norm_prefix);
    if (resolved.vol_id != 0) {
        mli_set_prefix_vol_id(resolved.vol_id);
    }
    mli_set_prefix_sync_state(true, 0x80, true, target_unit);
    return MLI_ERR_OK;
}

uint8_t mli_prefix_rpc_get(uint8_t *out_buf, uint16_t max_out, uint16_t *out_len, bool *out_bypass) {
    if (out_len != NULL) {
        *out_len = 0;
    }
    if (out_bypass != NULL) {
        *out_bypass = false;
    }

    if (!mli_is_prefix_active()) {
        if (out_bypass != NULL) {
            *out_bypass = true;
        }
        return STATUS_BYPASS;
    }

    const char *cur_prefix = mli_get_prefix_str();
    uint8_t plen = (cur_prefix != NULL) ? (uint8_t)strlen(cur_prefix) : 0;
    uint16_t need_len = (uint16_t)(plen + 1);
    if (out_buf == NULL || max_out < need_len) {
        return MLI_ERR_DEVICE_ERR;
    }

    memset(out_buf, 0x00, need_len);
    out_buf[0] = plen;
    if (plen > 0) {
        memcpy(&out_buf[1], cur_prefix, plen);
    }
    if (out_len != NULL) {
        *out_len = need_len;
    }
    return MLI_ERR_OK;
}
