/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "volume_match.h"
#include <string.h>

static char ascii_toupper(char c)
{
    char masked = (char)((uint8_t)c & 0x7Fu);
    if (masked >= 'a' && masked <= 'z') {
        return (char)(masked - ('a' - 'A'));
    }
    return masked;
}

bool volume_name_equals(const char *name1, const char *name2)
{
    if (name1 == NULL || name2 == NULL) {
        return false;
    }

    while (*name1 != '\0' && *name2 != '\0') {
        if (ascii_toupper(*name1) != ascii_toupper(*name2)) {
            return false;
        }
        name1++;
        name2++;
    }

    return (*name1 == '\0' && *name2 == '\0');
}

size_t volume_extract_name(const char *path, uint8_t path_len, char *out_vol, size_t out_max)
{
    if (path == NULL || out_vol == NULL || out_max == 0 || path_len == 0) {
        if (out_vol != NULL && out_max > 0) {
            out_vol[0] = '\0';
        }
        return 0;
    }

    size_t in_idx = 0;

    /* Skip leading slash if present (e.g. "/A2FILES" -> "A2FILES") */
    if (((uint8_t)path[in_idx] & 0x7Fu) == '/') {
        in_idx++;
    }

    size_t out_idx = 0;
    while (in_idx < (size_t)path_len && path[in_idx] != '\0') {
        char ch = (char)((uint8_t)path[in_idx] & 0x7Fu);
        if (ch == '/') {
            break;
        }
        if (out_idx + 1 < out_max) {
            out_vol[out_idx++] = ch;
        }
        in_idx++;
    }

    out_vol[out_idx] = '\0';
    return out_idx;
}

static bool s_afp_prefix_active = false;

void volume_match_set_prefix_active(bool active)
{
    s_afp_prefix_active = active;
}

bool volume_match_is_prefix_active(void)
{
    return s_afp_prefix_active;
}

static bool is_path_based_call(uint8_t call_id)
{
    switch (call_id) {
    case MLI_CMD_CREATE:
    case MLI_CMD_DESTROY:
    case MLI_CMD_RENAME:
    case MLI_CMD_SET_FILE_INFO:
    case MLI_CMD_GET_FILE_INFO:
    case MLI_CMD_OPEN:
    case MLI_CMD_SET_PREFIX:
    case 0x43:
        return true;
    default:
        return false;
    }
}

static bool is_refnum_based_call(uint8_t call_id)
{
    switch (call_id) {
    case MLI_CMD_READ:
    case MLI_CMD_WRITE:
    case MLI_CMD_CLOSE:
    case MLI_CMD_FLUSH:
    case MLI_CMD_SET_MARK:
    case MLI_CMD_GET_MARK:
    case MLI_CMD_SET_EOF:
    case MLI_CMD_GET_EOF:
    case MLI_CMD_NEWLINE:
    case 0x44:
        return true;
    default:
        return false;
    }
}

volume_match_result_t volume_match_request(
    const mli_rpc_context_t *ctx,
    const char *active_vol_name,
    uint8_t active_unit_num,
    uint8_t param_unit_num,
    bool is_active_refnum)
{
    if (ctx == NULL || active_vol_name == NULL) {
        return VOL_MATCH_BYPASS;
    }

    /* 1. Path-based MLI calls (or calls with an explicit pathname prefix) */
    if (is_path_based_call(ctx->call_id) || ctx->path_len > 0) {
        if (ctx->path_len == 0) {
            return VOL_MATCH_BYPASS;
        }

        /* Relative path: route according to active AFP prefix state */
        if (((uint8_t)ctx->path_buf[0] & 0x7Fu) != '/') {
            return s_afp_prefix_active ? VOL_MATCH_HIT : VOL_MATCH_BYPASS;
        }

        char extracted_vol[MAX_VOLUME_NAME_LEN + 1];
        size_t len = volume_extract_name(ctx->path_buf, ctx->path_len, extracted_vol, sizeof(extracted_vol));
        if (len == 0) {
            return VOL_MATCH_BYPASS;
        }

        if (volume_name_equals(extracted_vol, active_vol_name)) {
            return VOL_MATCH_HIT;
        }
        return VOL_MATCH_BYPASS;
    }

    /* 2. Unit-based MLI calls (ON_LINE) */
    if (ctx->call_id == MLI_CMD_ON_LINE) {
        /* UnitNum == 0 indicates query all on-line devices */
        if (param_unit_num == 0) {
            if (active_vol_name != NULL && active_vol_name[0] != '\0') {
                return VOL_MATCH_HIT;
            }
            return VOL_MATCH_BYPASS;
        }
        /* Explicit unit number specified: match upper nibble (DSSS) against assigned UnitNum */
        if (active_unit_num != 0 && (param_unit_num & 0xF0) == (active_unit_num & 0xF0)) {
            return VOL_MATCH_HIT;
        }
        return VOL_MATCH_BYPASS;
    }

    /* 3. RefNum-based MLI calls (READ, WRITE, CLOSE, etc.) */
    if (is_refnum_based_call(ctx->call_id)) {
        if (is_active_refnum) {
            return VOL_MATCH_HIT;
        }
        return VOL_MATCH_BYPASS;
    }

    /* 4. Special AppleShare / PFI Calls (STATUS $42) */
    if (ctx->call_id == MLI_CMD_STATUS) {
        return VOL_MATCH_HIT;
    }

    /* 5. Buffer-based calls (GET_PREFIX) or unknown */
    if (ctx->call_id == MLI_CMD_GET_PREFIX) {
        return s_afp_prefix_active ? VOL_MATCH_HIT : VOL_MATCH_BYPASS;
    }

    return VOL_MATCH_BYPASS;
}

/* Internal Active Volumes Table */
typedef struct {
    uint8_t  unit_num;
    uint16_t afp_vol_id;
    char     vol_name[MAX_VOLUME_NAME_LEN + 1];
    bool     active;
} volume_entry_t;

static volume_entry_t s_volumes[MAX_VOLUMES];
static size_t s_volume_count = 0;

void volume_match_clear_all(void)
{
    memset(s_volumes, 0, sizeof(s_volumes));
    s_volume_count = 0;
    s_afp_prefix_active = false;
}

int volume_match_register_volume(uint8_t unit_num, uint16_t afp_vol_id, const char *vol_name)
{
    if (vol_name == NULL || vol_name[0] == '\0' || unit_num == 0) {
        return -1;
    }

    /* Skip leading slash if present */
    const char *p = vol_name;
    if (((uint8_t)*p & 0x7Fu) == '/') {
        p++;
    }
    if (*p == '\0') {
        return -1;
    }

    /* Check if already registered: update existing entry */
    for (size_t i = 0; i < MAX_VOLUMES; i++) {
        if (s_volumes[i].active) {
            if (s_volumes[i].unit_num == unit_num || volume_name_equals(s_volumes[i].vol_name, p)) {
                s_volumes[i].unit_num = unit_num;
                s_volumes[i].afp_vol_id = afp_vol_id;
                strncpy(s_volumes[i].vol_name, p, MAX_VOLUME_NAME_LEN);
                s_volumes[i].vol_name[MAX_VOLUME_NAME_LEN] = '\0';
                return 0;
            }
        }
    }

    /* Allocate next free slot */
    for (size_t i = 0; i < MAX_VOLUMES; i++) {
        if (!s_volumes[i].active) {
            s_volumes[i].unit_num = unit_num;
            s_volumes[i].afp_vol_id = afp_vol_id;
            strncpy(s_volumes[i].vol_name, p, MAX_VOLUME_NAME_LEN);
            s_volumes[i].vol_name[MAX_VOLUME_NAME_LEN] = '\0';
            s_volumes[i].active = true;
            s_volume_count++;
            return 0;
        }
    }

    /* Table full (exceeded MAX_VOLUMES) */
    return -1;
}

size_t volume_match_get_count(void)
{
    return s_volume_count;
}

int volume_match_get_entry(
    size_t index,
    uint8_t *out_unit_num,
    uint16_t *out_afp_vol_id,
    char *out_vol_name,
    size_t max_name)
{
    size_t found = 0;
    for (size_t i = 0; i < MAX_VOLUMES; i++) {
        if (s_volumes[i].active) {
            if (found == index) {
                if (out_unit_num != NULL) {
                    *out_unit_num = s_volumes[i].unit_num;
                }
                if (out_afp_vol_id != NULL) {
                    *out_afp_vol_id = s_volumes[i].afp_vol_id;
                }
                if (out_vol_name != NULL && max_name > 0) {
                    strncpy(out_vol_name, s_volumes[i].vol_name, max_name - 1);
                    out_vol_name[max_name - 1] = '\0';
                }
                return 0;
            }
            found++;
        }
    }
    return -1;
}

volume_match_result_t volume_match_evaluate(
    const mli_rpc_context_t *ctx,
    uint8_t param_unit_num,
    bool is_active_refnum)
{
    if (ctx == NULL) {
        return VOL_MATCH_BYPASS;
    }

    /* Special calls: STATUS ($42) is universally handled */
    if (ctx->call_id == MLI_CMD_STATUS) {
        return VOL_MATCH_HIT;
    }

    if (ctx->call_id == MLI_CMD_GET_PREFIX) {
        return s_afp_prefix_active ? VOL_MATCH_HIT : VOL_MATCH_BYPASS;
    }

    /* ON_LINE ($C5) with unit_num == 0: HIT when >= 1 AFP volume is mounted, BYPASS when 0 */
    if (ctx->call_id == MLI_CMD_ON_LINE && param_unit_num == 0) {
        return (s_volume_count > 0) ? VOL_MATCH_HIT : VOL_MATCH_BYPASS;
    }

    /* Iterate through all registered active volumes */
    for (size_t i = 0; i < MAX_VOLUMES; i++) {
        if (s_volumes[i].active) {
            volume_match_result_t res = volume_match_request(
                ctx,
                s_volumes[i].vol_name,
                s_volumes[i].unit_num,
                param_unit_num,
                is_active_refnum
            );
            if (res == VOL_MATCH_HIT) {
                return VOL_MATCH_HIT;
            }
        }
    }

    return VOL_MATCH_BYPASS;
}

uint8_t mli_dispatch_eval_call(uint8_t call_id)
{
    switch (call_id) {
    /* System & Prefix Calls */
    case MLI_CMD_STATUS:        /* $42 */
    case MLI_CMD_ON_LINE:       /* $C5 */
    case MLI_CMD_SET_PREFIX:    /* $C6 */
    case MLI_CMD_GET_PREFIX:    /* $C7 */
        /* Currently unimplemented in direct dataport phase: return MLI_ERR_BAD_CALL ($01) */
        return MLI_ERR_BAD_CALL;

    /* File & Catalog Calls */
    case MLI_CMD_CREATE:        /* $C0 */
    case MLI_CMD_DESTROY:       /* $C1 */
    case MLI_CMD_RENAME:        /* $C2 */
    case MLI_CMD_SET_FILE_INFO: /* $C3 */
    case MLI_CMD_GET_FILE_INFO: /* $C4 */
        /* Currently unimplemented in direct dataport phase: return MLI_ERR_BAD_CALL ($01) */
        return MLI_ERR_BAD_CALL;

    /* File I/O Calls */
    case MLI_CMD_OPEN:          /* $C8 */
    case MLI_CMD_NEWLINE:       /* $C9 */
    case MLI_CMD_READ:          /* $CA */
    case MLI_CMD_WRITE:         /* $CB */
    case MLI_CMD_CLOSE:         /* $CC */
    case MLI_CMD_FLUSH:         /* $CD */
    case MLI_CMD_SET_MARK:      /* $CE */
    case MLI_CMD_GET_MARK:      /* $CF */
    case MLI_CMD_SET_EOF:       /* $D0 */
    case MLI_CMD_GET_EOF:       /* $D1 */
        /* Currently unimplemented in direct dataport phase: return MLI_ERR_BAD_CALL ($01) */
        return MLI_ERR_BAD_CALL;

    default:
        /* Unknown or invalid Call ID: return MLI_ERR_BAD_CALL ($01) */
        return MLI_ERR_BAD_CALL;
    }
}


