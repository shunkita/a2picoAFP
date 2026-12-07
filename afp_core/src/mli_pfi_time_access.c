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
#include "mli_dispatch.h"
#include "mli_internal.h"
#include "dsi_afp.h"
#include "dsi_protocol.h"

__attribute__((weak)) bool afp_map_id(afp_client_t *client, uint8_t subfunc, uint32_t id,
                                      char *out_name, size_t max_len, uint32_t timeout_ms) {
    (void)client; (void)subfunc; (void)id; (void)out_name; (void)max_len; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_map_name(afp_client_t *client, uint8_t subfunc, const char *name,
                                        uint32_t *out_id, uint32_t timeout_ms) {
    (void)client; (void)subfunc; (void)name; (void)out_id; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_get_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                              const char *path, uint32_t *out_owner_id,
                                              uint32_t *out_group_id, uint32_t *out_access_rights,
                                              uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path;
    (void)out_owner_id; (void)out_group_id; (void)out_access_rights; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_set_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                              const char *path, uint16_t dir_bitmap,
                                              uint32_t owner_id, uint32_t group_id,
                                              uint32_t access_rights, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path; (void)dir_bitmap;
    (void)owner_id; (void)group_id; (void)access_rights; (void)timeout_ms;
    return false;
}

static void pfi_write_pascal32(uint8_t *dst32, const char *str) {
    memset(dst32, 0x00, 32u);
    if (str == NULL || str[0] == '\0') {
        return;
    }
    size_t len = strlen(str);
    if (len > 31u) {
        len = 31u;
    }
    dst32[0] = (uint8_t)len;
    memcpy(&dst32[1], str, len);
}

static uint16_t pfi_map_afp_access_err(int32_t dsi_err) {
    switch (dsi_err) {
    case AFPERR_ACCESS:
        return 0x0A0Fu; /* Access denied */
    case AFPERR_NOOBJ:
    case AFPERR_BADTYPE:
        return 0x0A0Eu; /* Directory not found */
    case AFPERR_PARAM:
        return 0x0A05u; /* Invalid name */
    default:
        return 0x0A10u; /* Miscellaneous error */
    }
}


uint8_t mli_pfi_rpc_time_zone(const uint8_t *req_param, uint8_t *resp_param) {
        uint8_t tz_flag = req_param[4];
        if ((tz_flag & 0x7Fu) > 23u) {
            return mli_pfi_set_result(resp_param, 0x0A0Cu, 0x88u); /* Time flag error */
        }
        mli_set_timezone_flag(tz_flag);
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
}

uint8_t mli_pfi_rpc_access(const uint8_t *req_param, uint8_t *resp_param,
                           const uint8_t *in_data, uint16_t in_len,
                           uint8_t *out_buf, uint16_t max_out, uint16_t *out_len) {
        uint8_t dir_flag = req_param[4];
        if (in_data == NULL || in_len < 1u) {
            return mli_pfi_set_result(resp_param, 0x0A05u, 0x88u);
        }
        uint8_t path_len = in_data[0];
        if ((uint16_t)(1u + path_len) > in_len || path_len == 0u || path_len > PRODOS_MAX_PATH_LEN) {
            return mli_pfi_set_result(resp_param, 0x0A05u, 0x88u); /* Invalid name */
        }
        char raw_path[PRODOS_MAX_PATH_LEN + 1];
        memcpy(raw_path, &in_data[1], path_len);
        raw_path[path_len] = '\0';

        char creator_in[32];
        char group_in[32];
        creator_in[0] = '\0';
        group_in[0] = '\0';
        uint16_t in_off = (uint16_t)(1u + path_len);
        if ((dir_flag & 0x80u) != 0u) {
            if ((dir_flag & 0x40u) != 0u) {
                if ((uint16_t)(in_off + 32u) > in_len) {
                    return mli_pfi_set_result(resp_param, 0x0A0Au, 0x88u);
                }
                uint8_t clen = in_data[in_off];
                if (clen > 31u) clen = 31u;
                memcpy(creator_in, &in_data[in_off + 1u], clen);
                creator_in[clen] = '\0';
                in_off += 32u;
            }
            if ((dir_flag & 0x20u) != 0u) {
                if ((uint16_t)(in_off + 32u) > in_len) {
                    return mli_pfi_set_result(resp_param, 0x0A0Du, 0x88u);
                }
                uint8_t glen = in_data[in_off];
                if (glen > 31u) glen = 31u;
                memcpy(group_in, &in_data[in_off + 1u], glen);
                group_in[glen] = '\0';
            }
        }

        (void)mli_ensure_afp_connected();
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (client == NULL) {
            return mli_pfi_set_result(resp_param, 0x0A09u, 0x88u); /* Volume not mounted */
        }

        char resolved_path[PRODOS_MAX_PATH_LEN + 1];
        mli_afp_resolved_t resolved;
        uint8_t rerr = mli_resolve_afp_target(raw_path, true, resolved_path, sizeof(resolved_path), &resolved);
        if (rerr != MLI_ERR_OK) {
            uint16_t pfi_e = 0x0A10u;
            if (rerr == MLI_ERR_VOL_NOT_FOUND || rerr == MLI_ERR_DEV_NOT_CONNECTED) {
                pfi_e = 0x0A09u; /* Volume not mounted */
            } else if (rerr == MLI_ERR_PATH_NOT_FOUND || rerr == MLI_ERR_FILE_NOT_FOUND) {
                pfi_e = 0x0A0Eu; /* Directory not found */
            } else if (rerr == MLI_ERR_BAD_PATH) {
                pfi_e = 0x0A05u; /* Invalid name */
            }
            return mli_pfi_set_result(resp_param, pfi_e, 0x88u);
        }

        uint32_t target_did = resolved.is_vol_root ? AFP_DIRDID_ROOT : resolved.parent_dir_id;
        const char *target_name = resolved.is_vol_root
                                      ? ""
                                      : ((resolved.real_name[0] != '\0') ? resolved.real_name : resolved.leaf_name);

        if ((dir_flag & 0x80u) == 0u) {
            /* Get access */
            uint32_t owner_id = 0, group_id = 0, access_rights = 0;
            if (!afp_get_dir_access(client, resolved.vol_id, target_did, target_name,
                                    &owner_id, &group_id, &access_rights, AFP_TCP_TIMEOUT_MS)) {
                return mli_pfi_set_result(resp_param, pfi_map_afp_access_err(client->rx_dsi_error), 0x88u);
            }
            resp_param[5] = (uint8_t)((access_rights >> 24) & 0xFFu);
            resp_param[6] = (uint8_t)((access_rights >> 16) & 0xFFu);
            resp_param[7] = (uint8_t)((access_rights >> 8) & 0xFFu);
            resp_param[8] = (uint8_t)(access_rights & 0xFFu);

            char owner_name[32] = "";
            char group_name[32] = "";
            if (owner_id != 0u) {
                if (!afp_map_id(client, AFP_MAP_ID_USER_TO_NAME, owner_id,
                                owner_name, sizeof(owner_name), AFP_TCP_TIMEOUT_MS)) {
                    owner_name[0] = '\0';
                }
            }
            if (group_id != 0u) {
                if (!afp_map_id(client, AFP_MAP_ID_GROUP_TO_NAME, group_id,
                                group_name, sizeof(group_name), AFP_TCP_TIMEOUT_MS)) {
                    group_name[0] = '\0';
                }
            }
            if (out_buf == NULL || max_out < 64u) {
                return mli_pfi_set_result(resp_param, 0x0A0Bu, 0x88u);
            }
            pfi_write_pascal32(&out_buf[0], owner_name);
            pfi_write_pascal32(&out_buf[32], group_name);
            *out_len = 64u;
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        } else {
            /* Set access */
            uint32_t access_rights = ((uint32_t)req_param[5] << 24) |
                                     ((uint32_t)req_param[6] << 16) |
                                     ((uint32_t)req_param[7] << 8) |
                                     (uint32_t)req_param[8];
            uint16_t dir_bitmap = AFP_DBIT_ACCESS_RIGHTS;
            uint32_t owner_id = 0, group_id = 0;

            if ((dir_flag & 0x40u) != 0u) {
                if (creator_in[0] == '\0' ||
                    !afp_map_name(client, AFP_MAP_NAME_USER_TO_ID, creator_in,
                                  &owner_id, AFP_TCP_TIMEOUT_MS)) {
                    return mli_pfi_set_result(resp_param, 0x0A0Au, 0x88u); /* Unable to set creator */
                }
                dir_bitmap |= AFP_DBIT_OWNER_ID;
            }
            if ((dir_flag & 0x20u) != 0u) {
                if (group_in[0] == '\0' ||
                    !afp_map_name(client, AFP_MAP_NAME_GROUP_TO_ID, group_in,
                                  &group_id, AFP_TCP_TIMEOUT_MS)) {
                    return mli_pfi_set_result(resp_param, 0x0A0Du, 0x88u); /* Unable to set group */
                }
                dir_bitmap |= AFP_DBIT_GROUP_ID;
            }
            if (!afp_set_dir_access(client, resolved.vol_id, target_did, target_name,
                                    dir_bitmap, owner_id, group_id, access_rights,
                                    AFP_TCP_TIMEOUT_MS)) {
                return mli_pfi_set_result(resp_param, pfi_map_afp_access_err(client->rx_dsi_error), 0x88u);
            }
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        }
}

uint8_t mli_pfi_rpc_convert_time(const uint8_t *req_param, uint8_t *resp_param) {
        uint8_t fmt = req_param[4];
        if (fmt == 0u) {
            int32_t afp_sec = (int32_t)(((uint32_t)req_param[5] << 24) |
                                        ((uint32_t)req_param[6] << 16) |
                                        ((uint32_t)req_param[7] << 8) |
                                        (uint32_t)req_param[8]);
            uint16_t pdate = 0, ptime = 0;
            if (!mli_afp_to_prodos_tz(afp_sec, &pdate, &ptime)) {
                return mli_pfi_set_result(resp_param, 0x0A14u, 0x88u); /* Time error */
            }
            resp_param[9]  = (uint8_t)(pdate & 0xFFu);
            resp_param[10] = (uint8_t)((pdate >> 8) & 0xFFu);
            resp_param[11] = (uint8_t)(ptime & 0xFFu);
            resp_param[12] = (uint8_t)((ptime >> 8) & 0xFFu);
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        } else if (fmt == 1u) {
            uint16_t pdate = (uint16_t)(req_param[5] | ((uint16_t)req_param[6] << 8));
            uint16_t ptime = (uint16_t)(req_param[7] | ((uint16_t)req_param[8] << 8));
            int32_t afp_sec = 0;
            if (!mli_prodos_to_afp_tz(pdate, ptime, &afp_sec)) {
                return mli_pfi_set_result(resp_param, 0x0A14u, 0x88u); /* Time error */
            }
            uint32_t u = (uint32_t)afp_sec;
            resp_param[9]  = (uint8_t)((u >> 24) & 0xFFu);
            resp_param[10] = (uint8_t)((u >> 16) & 0xFFu);
            resp_param[11] = (uint8_t)((u >> 8) & 0xFFu);
            resp_param[12] = (uint8_t)(u & 0xFFu);
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        } else {
            return mli_pfi_set_result(resp_param, 0x0A14u, 0x88u); /* Time error */
        }
}
