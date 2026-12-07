/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file mli_internal.h
 * @brief Internal declarations shared between MLI dispatch modules
 */

#ifndef MLI_INTERNAL_H
#define MLI_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "mli_dispatch.h"

/* Common Pascal string pathname validator from raw byte stream */
uint8_t mli_parse_pascal_pathname(const uint8_t *src, size_t src_len, char *out_buf, uint8_t *out_len);

/* Resolves relative ProDOS pathname against current active AFP prefix */
uint8_t mli_resolve_effective_path(const char *raw_path, char *out_path, size_t out_max);

/* Unified AFP path resolution and directory/entry verification result */
typedef struct {
    bool is_vol_root;
    uint16_t vol_id;
    uint8_t unit_num;
    char vol_name[16];
    uint32_t parent_dir_id;
    char leaf_name[PRODOS_MAX_PATH_LEN + 1];
    char real_name[64];
    bool has_entry;
    bool is_directory;
    uint32_t node_id;
    uint32_t file_size;
    uint8_t file_type;
    uint16_t aux_type;
    uint32_t create_date;
    uint32_t mod_date;
} mli_afp_resolved_t;

/* Resolves AFP volume (vol_id, unit_num, canonical vol_name) from effective "/VOL/..." path */
bool mli_resolve_volume_for_path(const char *eff_path, uint16_t *out_vol_id,
                                 uint8_t *out_unit_num, char *out_vol_name,
                                 size_t max_name);

/* Unified AFP target resolver for SET_PREFIX ($C6), GET_FILE_INFO ($C4), and OPEN ($C8) */
uint8_t mli_resolve_afp_target(const char *raw_path, bool require_dir,
                               char *out_effective_path, size_t effective_max,
                               mli_afp_resolved_t *out_resolved);

/* Parent directory + leaf name resolver for CREATE ($C0) and RENAME ($C2) destination */
uint8_t mli_resolve_parent_and_leaf(const char *raw_path,
                                    char *out_effective_path, size_t effective_max,
                                    uint32_t *out_parent_dir_id,
                                    char *out_leaf_name, size_t leaf_max);

/* Per-dispatch resolved DEVNUM ($BF30) tracking (unit_num & 0xF0) */
void mli_clear_resolved_devnum(void);
void mli_set_resolved_devnum(uint8_t unit_num);
uint8_t mli_get_resolved_devnum(void);

/* Prefix RPC handlers with explicit bypass output flag */
uint8_t mli_prefix_rpc_set(const uint8_t *payload, uint16_t payload_len, bool *out_bypass);
uint8_t mli_prefix_rpc_get(uint8_t *out_buf, uint16_t max_out, uint16_t *out_len, bool *out_bypass);
void mli_set_prefix_sync_state(bool pfixptr_valid, uint8_t pfixptr_val,
                               bool devnum_valid, uint8_t devnum_val);

/* Volume & PFI RPC handlers ($42 PFI, $C5 ON_LINE) */
typedef enum {
    MLI_DEVLST_SYNC_NONE = 0,
    MLI_DEVLST_SYNC_HIDE = 1,
    MLI_DEVLST_SYNC_SHOW = 2
} mli_devlst_sync_op_t;

uint8_t mli_volume_rpc_pfi(const uint8_t *req_param, uint8_t *resp_param,
                           const uint8_t *in_data, uint16_t in_len,
                           uint8_t *out_buf, uint16_t max_out, uint16_t *out_len);
uint8_t mli_pfi_set_result(uint8_t *resp_param, uint16_t pfi_err, uint8_t mli_err);
void mli_pfi_set_devlst_sync(mli_devlst_sync_op_t op, const uint8_t *units, uint8_t count);
void mli_pfi_get_session_info(const char **out_server, const char **out_zone,
                              const char **out_user_prefix, uint16_t *out_afp_version);

uint8_t mli_pfi_rpc_time_zone(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_pfi_rpc_access(const uint8_t *req_param, uint8_t *resp_param,
                           const uint8_t *in_data, uint16_t in_len,
                           uint8_t *out_buf, uint16_t max_out, uint16_t *out_len);
uint8_t mli_pfi_rpc_convert_time(const uint8_t *req_param, uint8_t *resp_param);

uint8_t mli_pfi_rpc_login(const uint8_t *req_param, uint8_t *resp_param,
                          const uint8_t *in_data, uint16_t in_len,
                          uint8_t *out_buf, uint16_t max_out, uint16_t *out_len,
                          bool is_login2);
uint8_t mli_pfi_rpc_login_cont(const uint8_t *req_param, uint8_t *resp_param,
                               const uint8_t *in_data, uint16_t in_len,
                               uint8_t *out_buf, uint16_t max_out, uint16_t *out_len);
uint8_t mli_pfi_rpc_mount_vol(const uint8_t *req_param, uint8_t *resp_param,
                              const uint8_t *in_data, uint16_t in_len);
uint8_t mli_pfi_rpc_logout(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_atalk_pfi_rpc(uint8_t subcmd, const uint8_t *req_param,
                          uint8_t *resp_param, const uint8_t *in_data,
                          uint16_t in_len, uint8_t *out_buf,
                          uint16_t max_out, uint16_t *out_len);
mli_devlst_sync_op_t mli_volume_take_devlst_sync(uint8_t *out_entries,
                                                 uint8_t max_entries,
                                                 uint8_t *out_count);
uint8_t mli_volume_rpc_online(uint8_t req_unit, uint8_t *out_buf,
                              uint16_t max_out, uint16_t *out_len);

/* Group 1-3 File & Directory Management RPC handlers ($C0..$C4) */
uint8_t mli_file_mgmt_rpc_create(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len);
uint8_t mli_file_mgmt_rpc_destroy(const uint8_t *payload, uint16_t payload_len);
uint8_t mli_file_mgmt_rpc_rename(const uint8_t *payload, uint16_t payload_len);
uint8_t mli_file_mgmt_rpc_set_info(const uint8_t *req_param, uint8_t psize,
                                   const uint8_t *payload, uint16_t payload_len);
uint8_t mli_file_mgmt_rpc_get_info(const uint8_t *payload, uint16_t payload_len,
                                   uint8_t *resp_param);

/* Builds ProDOS 512-byte directory blocks from AFP enumeration */
bool mli_build_prodos_dir_blocks(void *client_ptr, uint16_t vol_id, uint32_t dir_id,
                                 const char *dir_name, bool is_vol_root,
                                 uint8_t **out_buf, uint32_t *out_size);

/* ProDOS name sanitization, block count conversion, timestamp conversion, and AFP entry lookup helpers */
void mli_prodos_sanitize_name(const char *src, char *dst, size_t dst_max);
uint16_t mli_bytes_to_prodos_blocks(uint32_t bytes);
void mli_afp_time_to_prodos(uint32_t afp_sec, uint16_t *out_date, uint16_t *out_time);
int32_t mli_prodos_time_to_afp(uint16_t pdate, uint16_t ptime);
void mli_set_timezone_flag(uint8_t tz_flag);
uint8_t mli_get_timezone_flag(void);
bool mli_afp_to_prodos_tz(int32_t afp_sec, uint16_t *out_date, uint16_t *out_time);
bool mli_prodos_to_afp_tz(uint16_t pdate, uint16_t ptime, int32_t *out_afp_sec);
bool mli_resolve_afp_entry_with_fallback(void *client_ptr, uint16_t vol_id,
                                         uint32_t parent_dir_id, const char *leaf_name,
                                         void *out_entry_ptr, char *out_real_name,
                                         size_t real_name_max);

/* Group 4 File Handlers (RPC packet interface) */
uint8_t mli_file_rpc_open(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                          uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len);
uint8_t mli_file_rpc_special_open(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                                  uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len);
uint8_t mli_file_rpc_byte_range_lock(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_open_common(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                             uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len,
                             bool is_special, uint8_t fork_type, uint16_t access_mode);

void mli_core_perform_hw_reset(void);
uint16_t mli_core_boot_prodos_chunk(const uint8_t *req_buf, uint16_t req_len);
uint16_t mli_core_boot_handle_mount(void);
uint8_t mli_file_rpc_close(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_flush_all(void);
uint8_t mli_file_rpc_flush(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_rpc_newline(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_rpc_read(const uint8_t *req_param, uint8_t *resp_param, uint8_t *out_buf, uint16_t *out_len);
uint8_t mli_file_rpc_write(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len, uint8_t *resp_param);
uint8_t mli_file_rpc_set_mark(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_rpc_get_mark(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_rpc_set_eof(const uint8_t *req_param, uint8_t *resp_param);
uint8_t mli_file_rpc_get_eof(const uint8_t *req_param, uint8_t *resp_param);

/* Host DEVCNT/DEVLST snapshot shared between mli_core.c and mli_volume.c */
const void *mli_get_host_devs(void);

#endif /* MLI_INTERNAL_H */
