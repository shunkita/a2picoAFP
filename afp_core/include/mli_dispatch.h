/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef MLI_DISPATCH_H
#define MLI_DISPATCH_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define PRODOS_MAX_PATH_LEN   64
#define PRODOS_MAX_OPEN_FILES 8

/* ProDOS Standard Error Codes */
#define MLI_ERR_OK            0x00
#define MLI_ERR_BAD_CALL      0x01
#define MLI_ERR_BAD_PARAM_CNT 0x04
#define MLI_ERR_IO            0x27
#define MLI_ERR_DEVICE_ERR    0x28
#define MLI_ERR_DEV_NOT_CONNECTED 0x28
#define MLI_ERR_WRITE_PROT    0x2B
#define MLI_ERR_BAD_PATH      0x40
#define MLI_ERR_FILE_BUSY     0x42
#define MLI_ERR_BAD_REFNUM    0x43
#define MLI_ERR_PATH_NOT_FOUND 0x44
#define MLI_ERR_VOL_NOT_FOUND  0x45
#define MLI_ERR_FILE_NOT_FOUND 0x46
#define MLI_ERR_DUP_PNAME     0x47
#define MLI_ERR_VOL_FULL      0x48
#define MLI_ERR_EOF           0x4C
#define MLI_ERR_BAD_PATH_LEN  0x4D
#define MLI_ERR_OUT_OF_RANGE  0x4D
#define MLI_ERR_ACCESS        0x4E

/* AFP Client binding */
typedef bool (*mli_reconnect_cb_t)(void);
void mli_set_afp_client(void *client, uint16_t vol_id);
void *mli_get_afp_client(void);
uint16_t mli_get_afp_vol_id(void);
void mli_set_reconnect_callback(mli_reconnect_cb_t cb);
bool mli_ensure_afp_connected(void);

/* Through RPC Dispatch Entry Point */
uint16_t mli_rpc_dispatch(const uint8_t *req, uint16_t req_len, uint8_t *resp, uint16_t max_resp_len);

/* Volume & Unit Management */
void mli_set_volume_name(const char *name);
const char *mli_get_volume_name(void);
void mli_set_unit_num(uint8_t unit);
uint8_t mli_get_unit_num(void);

/* PFI Session Metadata & Source Path Accessors (Phase 3A) */
void mli_set_pfi_session_info(const char *server_name, const char *zone_name,
                              const char *user_prefix, uint16_t afp_version);
void mli_set_src_path(const char *path);
void mli_set_server_time(uint32_t afp_sec, uint32_t captured_ms);
void mli_set_test_now_ms(uint32_t now_ms, bool enabled);
const char *mli_get_src_path(void);

/* Local ON_LINE(0) Cache Management (max 14 records * 16B = 224B) */
#define MLI_LOCAL_ONLINE_MAX_BYTES 224
void mli_set_local_online_cache(const uint8_t *data, uint16_t len);
uint16_t mli_get_local_online_cache(const uint8_t **out_data);

/* Prefix Management */
typedef struct {
    bool    pfixptr_valid; /* true when $BF9A (PFIXPTR) sync is instructed */
    uint8_t pfixptr_val;   /* $00 (clear) or $80 (AFP active) */
    bool    devnum_valid;  /* true when $BF30 (DEVNUM) sync is instructed */
    uint8_t devnum_val;    /* Active AFP unit number */
} mli_prefix_sync_t;

void mli_set_prefix_str(const char *prefix);
const char *mli_get_prefix_str(void);
bool mli_is_prefix_active(void);
void mli_set_prefix_vol_id(uint16_t vol_id);
uint16_t mli_get_prefix_vol_id(void);
void mli_get_prefix_sync(mli_prefix_sync_t *out_sync);

/* File Information Data Structure & Accessors */
typedef struct {
    uint8_t access;
    uint8_t file_type;
    uint16_t aux_type;
    uint8_t storage_type;
    uint16_t blocks_used;
    uint16_t mod_date;
    uint16_t mod_time;
    uint16_t create_date;
    uint16_t create_time;
} mli_file_info_t;

void mli_set_file_info_data(const mli_file_info_t *info);
void mli_get_file_info_data(mli_file_info_t *info);

/* Open File Entry & Table Accessors */
typedef struct {
    bool in_use;
    uint8_t ref_num;                 /* 1 .. 8 */
    uint16_t io_buf_ptr;             /* 1024-byte host buffer address */
    char pathname[PRODOS_MAX_PATH_LEN + 1];
    uint16_t vol_id;                 /* AFP Volume ID owning this open file */
    uint8_t unit_num;                /* ProDOS unit number owning this open file */
    uint16_t afp_fork_id;            /* AFP fork reference ID */
    uint32_t mark;                   /* Current file position (0-based) */
    uint32_t eof;                    /* Logical end-of-file (file size) */
    uint8_t newline_mask;            /* NEWLINE mode enable mask (0=disabled) */
    uint8_t newline_char;            /* NEWLINE character */
    bool is_dir;                     /* true if opened entry is a ProDOS directory */
    uint8_t *dir_buf;                /* Synthesized 512-byte ProDOS directory blocks */
    uint32_t dir_buf_size;           /* Allocated size of dir_buf in bytes */
} mli_file_entry_t;

void mli_file_table_reset(void);
void mli_file_reset_local_state(void);
uint8_t mli_file_get_open_count(void);
const mli_file_entry_t *mli_file_get_entry(uint8_t ref_num);

#endif /* MLI_DISPATCH_H */
