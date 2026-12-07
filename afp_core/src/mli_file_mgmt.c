/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include "dsi_afp.h"
#include "mli_dispatch.h"
#include "mli_internal.h"

__attribute__((weak)) bool afp_create_dir(afp_client_t *client, uint16_t vol_id,
                                            uint32_t parent_dir_id, const char *path,
                                            uint32_t *new_dir_id, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)parent_dir_id; (void)path;
    (void)new_dir_id; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_delete(afp_client_t *client, uint16_t vol_id,
                                        uint32_t dir_id, const char *path,
                                        uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_rename(afp_client_t *client, uint16_t vol_id,
                                        uint32_t src_dir_id, const char *src_path,
                                        uint32_t dst_dir_id, const char *dst_path,
                                        uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)src_dir_id; (void)src_path;
    (void)dst_dir_id; (void)dst_path; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_move_and_rename(afp_client_t *client, uint16_t vol_id,
                                                 uint32_t src_dir_id, const char *src_path,
                                                 uint32_t dst_dir_id, const char *new_name,
                                                 uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)src_dir_id; (void)src_path;
    (void)dst_dir_id; (void)new_name; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_set_file_info_full(afp_client_t *client, uint16_t vol_id,
                                                    uint32_t dir_id, const char *path,
                                                    uint8_t access_byte, uint8_t file_type,
                                                    uint16_t aux_type, int32_t mod_time_afp,
                                                    bool has_mod_time, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path;
    (void)access_byte; (void)file_type; (void)aux_type;
    (void)mod_time_afp; (void)has_mod_time; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_set_dir_parms(afp_client_t *client, uint16_t vol_id,
                                               uint32_t dir_id, const char *path,
                                               uint8_t access_byte, int32_t mod_time_afp,
                                               bool has_mod_time, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path;
    (void)access_byte; (void)mod_time_afp; (void)has_mod_time; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_get_vol_parms(afp_client_t *client, uint16_t vol_id,
                                               uint16_t bitmap, uint32_t *out_bytes_free,
                                               uint32_t *out_bytes_total,
                                               uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)bitmap;
    (void)out_bytes_free; (void)out_bytes_total; (void)timeout_ms;
    return false;
}

static uint8_t map_afp_err_to_mli(int32_t afp_err, uint8_t default_err) {
    switch (afp_err) {
    case AFPERR_EXIST:
    case AFPERR_FILEEXIST:
        return MLI_ERR_DUP_PNAME;
    case AFPERR_NOOBJ:
    case AFPERR_NOITEM:
        return MLI_ERR_FILE_NOT_FOUND;
    case AFPERR_ACCESS:
    case AFPERR_LOCKERR:
    case AFPERR_DIRNEMPT:
    case AFPERR_CANTMOVE:
    case AFPERR_BADTYPE:
        return MLI_ERR_ACCESS;
    case AFPERR_VLOCK:
        return MLI_ERR_WRITE_PROT;
    case AFPERR_VOLFULL:
    case AFPERR_DFULL:
        return MLI_ERR_VOL_FULL;
    case AFPERR_BUSY:
        return MLI_ERR_FILE_BUSY;
    case AFPERR_PARAM:
        return MLI_ERR_BAD_PATH;
    default:
        return default_err;
    }
}

uint8_t mli_file_mgmt_rpc_create(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len) {
    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, path_buf, &path_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    (void)mli_ensure_afp_connected();
    char eff_path[PRODOS_MAX_PATH_LEN + 1];
    uint32_t parent_dir_id = AFP_DIRDID_ROOT;
    char leaf_name[64];
    err = mli_resolve_parent_and_leaf(path_buf, eff_path, sizeof(eff_path),
                                      &parent_dir_id, leaf_name, sizeof(leaf_name));
    if (err != MLI_ERR_OK) {
        return err;
    }
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = 0;
    (void)mli_resolve_volume_for_path(eff_path, &vol_id, NULL, NULL, 0);
    if (client == NULL || vol_id == 0) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }

    uint8_t access_byte = req_param[3];
    uint8_t file_type = req_param[4];
    uint16_t aux_type = (uint16_t)(req_param[5] | ((uint16_t)req_param[6] << 8));
    uint8_t storage_type = req_param[7];
    uint16_t create_date = (uint16_t)(req_param[8] | ((uint16_t)req_param[9] << 8));
    uint16_t create_time = (uint16_t)(req_param[10] | ((uint16_t)req_param[11] << 8));
    bool has_date = (create_date != 0);
    int32_t afp_time = has_date ? mli_prodos_time_to_afp(create_date, create_time) : 0;

    if (storage_type == 0x0D) {
        uint32_t new_dir_id = 0;
        if (!afp_create_dir(client, vol_id, parent_dir_id, leaf_name, &new_dir_id, AFP_TCP_TIMEOUT_MS)) {
            return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
        }
        if (has_date || (access_byte & 0xC2) != 0xC2) {
            (void)afp_set_dir_parms(client, vol_id, parent_dir_id, leaf_name,
                                    access_byte, afp_time, has_date, AFP_TCP_TIMEOUT_MS);
        }
    } else {
        if (!afp_create_file(client, vol_id, parent_dir_id, leaf_name,
                             file_type, aux_type, AFP_TCP_TIMEOUT_MS)) {
            return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
        }
        (void)afp_set_file_info_full(client, vol_id, parent_dir_id, leaf_name,
                                      access_byte, file_type, aux_type,
                                      afp_time, has_date, AFP_TCP_TIMEOUT_MS);
    }
    return MLI_ERR_OK;
}

uint8_t mli_file_mgmt_rpc_destroy(const uint8_t *payload, uint16_t payload_len) {
    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, path_buf, &path_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    (void)mli_ensure_afp_connected();
    char resolved_path[PRODOS_MAX_PATH_LEN + 1];
    mli_afp_resolved_t resolved;
    err = mli_resolve_afp_target(path_buf, false, resolved_path, sizeof(resolved_path), &resolved);
    if (err != MLI_ERR_OK) {
        return err;
    }
    if (resolved.is_vol_root) {
        return MLI_ERR_BAD_PATH;
    }
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = resolved.vol_id;
    if (client == NULL || vol_id == 0) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }
    const char *target_name = resolved.real_name[0] ? resolved.real_name : resolved.leaf_name;
    if (!afp_delete(client, vol_id, resolved.parent_dir_id, target_name, AFP_TCP_TIMEOUT_MS)) {
        return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
    }
    return MLI_ERR_OK;
}

uint8_t mli_file_mgmt_rpc_rename(const uint8_t *payload, uint16_t payload_len) {
    char old_path[PRODOS_MAX_PATH_LEN + 1];
    char new_path[PRODOS_MAX_PATH_LEN + 1];
    uint8_t old_len = 0;
    uint8_t new_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, old_path, &old_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    uint16_t consumed = (uint16_t)(1u + old_len);
    if (consumed >= payload_len) {
        return MLI_ERR_BAD_PATH;
    }
    err = mli_parse_pascal_pathname(payload + consumed, (uint16_t)(payload_len - consumed),
                                    new_path, &new_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    (void)mli_ensure_afp_connected();
    char old_eff[PRODOS_MAX_PATH_LEN + 1];
    mli_afp_resolved_t old_res;
    err = mli_resolve_afp_target(old_path, false, old_eff, sizeof(old_eff), &old_res);
    if (err != MLI_ERR_OK) {
        return err;
    }
    if (old_res.is_vol_root) {
        return MLI_ERR_BAD_PATH;
    }
    char new_eff[PRODOS_MAX_PATH_LEN + 1];
    uint32_t dst_parent_dir_id = AFP_DIRDID_ROOT;
    char dst_leaf[64];
    err = mli_resolve_parent_and_leaf(new_path, new_eff, sizeof(new_eff),
                                      &dst_parent_dir_id, dst_leaf, sizeof(dst_leaf));
    if (err != MLI_ERR_OK) {
        return err;
    }
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = old_res.vol_id;
    if (client == NULL || vol_id == 0) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }
    uint16_t dst_vol_id = 0;
    (void)mli_resolve_volume_for_path(new_eff, &dst_vol_id, NULL, NULL, 0);
    if (dst_vol_id != vol_id) {
        return MLI_ERR_BAD_PATH;
    }
    const char *src_name = old_res.real_name[0] ? old_res.real_name : old_res.leaf_name;
    bool ok = false;
    if (old_res.parent_dir_id == dst_parent_dir_id) {
        ok = afp_rename(client, vol_id, old_res.parent_dir_id, src_name,
                        dst_parent_dir_id, dst_leaf, AFP_TCP_TIMEOUT_MS);
    } else {
        ok = afp_move_and_rename(client, vol_id, old_res.parent_dir_id, src_name,
                                 dst_parent_dir_id, dst_leaf, AFP_TCP_TIMEOUT_MS);
    }
    if (!ok) {
        return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
    }
    return MLI_ERR_OK;
}

uint8_t mli_file_mgmt_rpc_set_info(const uint8_t *req_param, uint8_t psize,
                                   const uint8_t *payload, uint16_t payload_len) {
    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, path_buf, &path_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    (void)mli_ensure_afp_connected();
    char resolved_path[PRODOS_MAX_PATH_LEN + 1];
    mli_afp_resolved_t resolved;
    err = mli_resolve_afp_target(path_buf, false, resolved_path, sizeof(resolved_path), &resolved);
    if (err != MLI_ERR_OK) {
        return err;
    }
    if (resolved.is_vol_root) {
        return MLI_ERR_BAD_PATH;
    }
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = resolved.vol_id;
    if (client == NULL || vol_id == 0) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }
    uint8_t access_byte = req_param[3];
    uint8_t file_type = req_param[4];
    uint16_t aux_type = (uint16_t)(req_param[5] | ((uint16_t)req_param[6] << 8));
    uint16_t mod_date = (psize >= 12) ? (uint16_t)(req_param[10] | ((uint16_t)req_param[11] << 8)) : 0;
    uint16_t mod_time = (psize >= 14) ? (uint16_t)(req_param[12] | ((uint16_t)req_param[13] << 8)) : 0;
    bool has_mod_time = (mod_date != 0);
    int32_t afp_mod = has_mod_time ? mli_prodos_time_to_afp(mod_date, mod_time) : 0;
    const char *target_name = resolved.real_name[0] ? resolved.real_name : resolved.leaf_name;
    bool ok = false;
    if (resolved.is_directory) {
        ok = afp_set_dir_parms(client, vol_id, resolved.parent_dir_id, target_name,
                               access_byte, afp_mod, has_mod_time, AFP_TCP_TIMEOUT_MS);
    } else {
        ok = afp_set_file_info_full(client, vol_id, resolved.parent_dir_id, target_name,
                                    access_byte, file_type, aux_type,
                                    afp_mod, has_mod_time, AFP_TCP_TIMEOUT_MS);
    }
    if (!ok) {
        return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
    }
    return MLI_ERR_OK;
}

uint8_t mli_file_mgmt_rpc_get_info(const uint8_t *payload, uint16_t payload_len,
                                   uint8_t *resp_param) {
    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, path_buf, &path_len);
    if (err != MLI_ERR_OK) {
        return err;
    }
    char resolved_path[PRODOS_MAX_PATH_LEN + 1];
    mli_afp_resolved_t resolved;
    err = mli_resolve_afp_target(path_buf, false, resolved_path, sizeof(resolved_path), &resolved);
    if (err != MLI_ERR_OK) {
        return err;
    }

    mli_file_info_t info;
    memset(&info, 0, sizeof(info));
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    if (client != NULL && resolved.vol_id != 0) {
        if (resolved.is_vol_root) {
            uint32_t bytes_free = 0u;
            uint32_t bytes_total = 0u;
            if (!afp_get_vol_parms(client, resolved.vol_id,
                                   (uint16_t)(AFP_VOLBIT_BFREE | AFP_VOLBIT_BTOTAL),
                                   &bytes_free, &bytes_total, AFP_TCP_TIMEOUT_MS)) {
                return map_afp_err_to_mli(client->rx_dsi_error, MLI_ERR_IO);
            }
            uint32_t bytes_used = (bytes_total >= bytes_free) ? (bytes_total - bytes_free) : 0u;
            info.access = 0xC3;
            info.file_type = 0x0F;
            info.aux_type = mli_bytes_to_prodos_blocks(bytes_total);
            info.storage_type = 0x0F;
            info.blocks_used = mli_bytes_to_prodos_blocks(bytes_used);
        } else {
            info.access = 0xC3;
            if (resolved.is_directory) {
                info.file_type = 0x0F;
                info.aux_type = 0x0000;
                info.storage_type = 0x0D;
                info.blocks_used = 1;
            } else {
                info.file_type = resolved.file_type;
                info.aux_type = resolved.aux_type;
                if (resolved.file_size <= 512u) {
                    info.storage_type = 0x01;
                } else if (resolved.file_size <= 131072u) {
                    info.storage_type = 0x02;
                } else {
                    info.storage_type = 0x03;
                }
                info.blocks_used = mli_bytes_to_prodos_blocks(resolved.file_size);
            }
            mli_afp_time_to_prodos(resolved.mod_date, &info.mod_date, &info.mod_time);
            mli_afp_time_to_prodos(resolved.create_date, &info.create_date, &info.create_time);
        }
    } else {
        mli_get_file_info_data(&info);
    }

    /* Update return parameter block at offsets +3..+17 */
    resp_param[3]  = info.access;
    resp_param[4]  = info.file_type;
    resp_param[5]  = (uint8_t)(info.aux_type & 0xFF);
    resp_param[6]  = (uint8_t)((info.aux_type >> 8) & 0xFF);
    resp_param[7]  = info.storage_type;
    resp_param[8]  = (uint8_t)(info.blocks_used & 0xFF);
    resp_param[9]  = (uint8_t)((info.blocks_used >> 8) & 0xFF);
    resp_param[10] = (uint8_t)(info.mod_date & 0xFF);
    resp_param[11] = (uint8_t)((info.mod_date >> 8) & 0xFF);
    resp_param[12] = (uint8_t)(info.mod_time & 0xFF);
    resp_param[13] = (uint8_t)((info.mod_time >> 8) & 0xFF);
    resp_param[14] = (uint8_t)(info.create_date & 0xFF);
    resp_param[15] = (uint8_t)((info.create_date >> 8) & 0xFF);
    resp_param[16] = (uint8_t)(info.create_time & 0xFF);
    resp_param[17] = (uint8_t)((info.create_time >> 8) & 0xFF);
    return MLI_ERR_OK;
}
