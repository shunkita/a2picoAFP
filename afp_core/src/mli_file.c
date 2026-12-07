/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "mli_internal.h"
#include "board.h"
#include "dsi_afp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

__attribute__((weak)) bool afp_set_fork_len(afp_client_t *client, uint16_t ofork_ref,
                                            uint32_t new_len, uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)new_len; (void)timeout_ms;
    return true;
}

static mli_file_entry_t s_open_files[PRODOS_MAX_OPEN_FILES];

void mli_file_table_reset(void) {
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        if (s_open_files[i].dir_buf != NULL) {
            free(s_open_files[i].dir_buf);
            s_open_files[i].dir_buf = NULL;
        }
    }
    memset(s_open_files, 0, sizeof(s_open_files));
}

void mli_file_reset_local_state(void) {
    mli_file_table_reset();
}

uint8_t mli_file_get_open_count(void) {
    uint8_t count = 0;
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        if (s_open_files[i].in_use) {
            count++;
        }
    }
    return count;
}

const mli_file_entry_t *mli_file_get_entry(uint8_t ref_num) {
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        return NULL;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return NULL;
    }
    return &s_open_files[idx];
}

/* Weak fallback stubs for standalone unit tests compiled without dsi_afp/afp_fork */
__attribute__((weak)) bool afp_write_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t offset,
                                          const uint8_t *data, size_t len, size_t *actual_written,
                                          uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)offset; (void)data; (void)len; (void)actual_written; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_get_dir_id(afp_client_t *client, uint16_t vol_id, uint32_t parent_dir_id,
                                          const char *dir_name, uint32_t *out_dir_id, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)parent_dir_id; (void)dir_name; (void)out_dir_id; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_open_fork_did(afp_client_t *client, uint16_t vol_id, uint32_t base_dir_id,
                                             const char *path, uint16_t *out_ofork_ref, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)base_dir_id; (void)path; (void)out_ofork_ref; (void)timeout_ms;
    return false;
}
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
__attribute__((weak)) bool afp_close_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)timeout_ms; return false;
}
__attribute__((weak)) bool afp_flush_fork(afp_client_t *client, uint16_t ofork_ref, uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)timeout_ms;
    return true;
}
__attribute__((weak)) bool afp_get_fork_len(afp_client_t *client, uint16_t ofork_ref,
                                            uint32_t *out_len, uint32_t timeout_ms) {
    (void)client; (void)ofork_ref; (void)out_len; (void)timeout_ms; return false;
}
__attribute__((weak)) bool afp_read(afp_client_t *client, uint16_t ofrefnum, uint32_t offset,
                                   uint32_t req_count, uint8_t *out_buf, size_t *actual_len,
                                   uint32_t timeout_ms) {
    (void)client; (void)ofrefnum; (void)offset; (void)req_count; (void)out_buf; (void)actual_len; (void)timeout_ms;
    return false;
}

/* =========================================================================
 * Group 4A: File lifecycle management (OPEN, CLOSE, FLUSH)
 * ========================================================================= */

uint8_t mli_file_open_common(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                                    uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len,
                                    bool is_special, uint8_t fork_type, uint16_t access_mode) {
    if (out_len != NULL) {
        *out_len = 0;
    }
    char raw_path[PRODOS_MAX_PATH_LEN + 1];
    char path_buf[PRODOS_MAX_PATH_LEN + 1];
    uint8_t path_len = 0;
    uint8_t err = mli_parse_pascal_pathname(payload, payload_len, raw_path, &path_len);
    if (err != MLI_ERR_OK) {
        printf("[MLI_FILE] mli_file_rpc_open parse err=$%02X\n", err);
        return err;
    }
    err = mli_resolve_effective_path(raw_path, path_buf, sizeof(path_buf));
    if (err != MLI_ERR_OK) {
        printf("[MLI_FILE] mli_file_rpc_open eff_path err=$%02X raw=\"%s\"\n", err, raw_path);
        return err;
    }

    /* Check if file is already open (standard OPEN $C8 disallows duplicate path;
     * $43 SPECIAL_OPEN_FORK allows opening the same file multiple times) */
    if (!is_special) {
        for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
            if (s_open_files[i].in_use &&
                strncasecmp(s_open_files[i].pathname, path_buf, PRODOS_MAX_PATH_LEN) == 0) {
                printf("[MLI_FILE] mli_file_rpc_open busy err=$%02X path=\"%s\"\n",
                       MLI_ERR_FILE_BUSY, path_buf);
                return MLI_ERR_FILE_BUSY; /* 0x42 */
            }
        }
    }

    /* Find lowest available reference number (1..8) */
    int free_idx = -1;
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        if (!s_open_files[i].in_use) {
            free_idx = i;
            break;
        }
    }

    if (free_idx < 0) {
        return MLI_ERR_FILE_BUSY; /* 0x42: Out of file references */
    }

    uint16_t afp_fork_ref = 0;
    uint16_t open_vol_id = 0;
    uint8_t open_unit_num = 0;
    uint32_t fork_len = 0;
    bool is_dir = false;
    uint8_t *dir_buf = NULL;
    uint32_t dir_buf_size = 0;

    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    if (client != NULL) {
        mli_afp_resolved_t resolved;
        uint8_t res_err = mli_resolve_afp_target(raw_path, false, path_buf, sizeof(path_buf), &resolved);
        if (res_err != MLI_ERR_OK) {
            printf("[MLI_FILE] mli_file_rpc_open resolve err=$%02X raw=\"%s\"\n", res_err, raw_path);
            return res_err;
        }
        open_vol_id = resolved.vol_id;
        open_unit_num = resolved.unit_num;
        if (open_vol_id != 0) {
            const char *vname = resolved.vol_name[0] ? resolved.vol_name : mli_get_volume_name();
            if (resolved.is_vol_root) {
                is_dir = true;
                if (!mli_build_prodos_dir_blocks(client, open_vol_id, AFP_DIRDID_ROOT,
                                                 vname, true,
                                                 &dir_buf, &dir_buf_size)) {
                    return MLI_ERR_IO;
                }
                fork_len = dir_buf_size;
            } else if (resolved.is_directory) {
                is_dir = true;
                uint32_t target_did = resolved.node_id;
                if (target_did == 0u) {
                    if (!afp_get_dir_id(client, open_vol_id, resolved.parent_dir_id, resolved.real_name,
                                        &target_did, AFP_TCP_TIMEOUT_MS)) {
                        return MLI_ERR_FILE_NOT_FOUND;
                    }
                }
                if (!mli_build_prodos_dir_blocks(client, open_vol_id, target_did,
                                                 resolved.real_name, false,
                                                 &dir_buf, &dir_buf_size)) {
                    return MLI_ERR_IO;
                }
                fork_len = dir_buf_size;
            } else {
                bool open_ok = is_special
                    ? afp_open_fork_ex(client, open_vol_id, resolved.parent_dir_id, resolved.real_name,
                                       fork_type, access_mode, &afp_fork_ref, AFP_TCP_TIMEOUT_MS)
                    : afp_open_fork_did(client, open_vol_id, resolved.parent_dir_id, resolved.real_name,
                                        &afp_fork_ref, AFP_TCP_TIMEOUT_MS);
                if (!open_ok) {
                    printf("[MLI_FILE] mli_file_rpc_open afp_open_fork failed vol=0x%04X dir=%lu name=\"%s\" dsi=%ld\n",
                           open_vol_id, (unsigned long)resolved.parent_dir_id, resolved.real_name,
                           (long)client->rx_dsi_error);
                    if (is_special && (client->rx_dsi_error == AFPERR_DENYCONF ||
                                       client->rx_dsi_error == AFPERR_ACCESS)) {
                        return MLI_ERR_ACCESS; /* 0x4E */
                    }
                    return MLI_ERR_FILE_NOT_FOUND; /* 0x46 */
                }
                if (!afp_get_fork_len(client, afp_fork_ref, &fork_len, AFP_TCP_TIMEOUT_MS)) {
                    fork_len = resolved.file_size;
                }
            }
        }
    } else {
        open_vol_id = mli_get_afp_vol_id();
        open_unit_num = mli_get_unit_num();
    }

    uint8_t assigned_ref = (uint8_t)(free_idx + 1);
    uint16_t io_buf_ptr = (uint16_t)req_param[3] | ((uint16_t)req_param[4] << 8);

    memset(&s_open_files[free_idx], 0, sizeof(mli_file_entry_t));
    s_open_files[free_idx].in_use = true;
    s_open_files[free_idx].ref_num = assigned_ref;
    s_open_files[free_idx].io_buf_ptr = io_buf_ptr;
    strncpy(s_open_files[free_idx].pathname, path_buf, PRODOS_MAX_PATH_LEN);
    s_open_files[free_idx].pathname[PRODOS_MAX_PATH_LEN] = '\0';
    s_open_files[free_idx].vol_id = open_vol_id;
    s_open_files[free_idx].unit_num = open_unit_num;
    s_open_files[free_idx].afp_fork_id = afp_fork_ref;
    s_open_files[free_idx].mark = 0;
    s_open_files[free_idx].eof = fork_len;
    s_open_files[free_idx].newline_mask = 0;
    s_open_files[free_idx].newline_char = 0;
    s_open_files[free_idx].is_dir = is_dir;
    s_open_files[free_idx].dir_buf = dir_buf;
    s_open_files[free_idx].dir_buf_size = dir_buf_size;

    mli_set_src_path(path_buf);

    /* Populate ref_num in updated parameter block at offset +5 */
    resp_param[5] = assigned_ref;

    /* Populate host 1024-byte io_buffer matching Workstation Card ROM (341-0358-A):
     *   +$0000..+$01FF: prefetch up to first 512 bytes (remainder zero-padded), mark stays 0
     *   +$0200..+$03FF: filled with $FF (512 bytes) */
    if (io_buf_ptr != 0u && out_buf != NULL && max_out_len >= 1024u) {
        memset(out_buf, 0x00, 512u);
        if (is_dir) {
            if (dir_buf != NULL && dir_buf_size > 0u) {
                size_t copy_len = (dir_buf_size < 512u) ? (size_t)dir_buf_size : 512u;
                memcpy(out_buf, dir_buf, copy_len);
            }
        } else if (afp_fork_ref != 0u && client != NULL && fork_len > 0u) {
            uint32_t to_prefetch = (fork_len < 512u) ? fork_len : 512u;
            size_t actual_read = 0u;
            if (!afp_read(client, afp_fork_ref, 0u, to_prefetch, out_buf, &actual_read,
                          AFP_TCP_TIMEOUT_MS)) {
                memset(out_buf, 0x00, 512u);
            } else if (actual_read < 512u) {
                memset(out_buf + actual_read, 0x00, 512u - actual_read);
            }
        }
        memset(out_buf + 512u, 0xFF, 512u);
        if (out_len != NULL) {
            *out_len = 1024u;
        }
    }

    return MLI_ERR_OK;
}

void mli_file_close_all(void) {
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        if (s_open_files[i].in_use) {
            if (s_open_files[i].is_dir) {
                if (s_open_files[i].dir_buf != NULL) {
                    free(s_open_files[i].dir_buf);
                    s_open_files[i].dir_buf = NULL;
                }
            } else if (s_open_files[i].afp_fork_id != 0 && client != NULL) {
                afp_close_fork(client, s_open_files[i].afp_fork_id, AFP_TCP_TIMEOUT_MS);
            }
        }
    }
    memset(s_open_files, 0, sizeof(s_open_files));
}

uint8_t mli_file_rpc_close(const uint8_t *req_param, uint8_t *resp_param) {
    (void)resp_param;
    uint8_t ref_num = req_param[1]; /* Parameter block offset +1 */

    /* Case: Close all open files */
    if (ref_num == 0) {
        mli_file_close_all();
        return MLI_ERR_OK;
    }

    afp_client_t *client = (afp_client_t *)mli_get_afp_client();

    /* Case: Invalid ref_num range */
    if (ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM; /* 0x43 */
    }

    /* Case: Specific ref_num */
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM; /* 0x43: File not open */
    }

    if (s_open_files[idx].is_dir) {
        if (s_open_files[idx].dir_buf != NULL) {
            free(s_open_files[idx].dir_buf);
            s_open_files[idx].dir_buf = NULL;
        }
    } else if (s_open_files[idx].afp_fork_id != 0 && client != NULL) {
        afp_close_fork(client, s_open_files[idx].afp_fork_id, AFP_TCP_TIMEOUT_MS);
    }

    memset(&s_open_files[idx], 0, sizeof(mli_file_entry_t));
    return MLI_ERR_OK;
}

uint8_t mli_file_flush_all(void) {
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint8_t err = MLI_ERR_OK;
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        if (s_open_files[i].in_use && !s_open_files[i].is_dir &&
            s_open_files[i].afp_fork_id != 0 && client != NULL) {
            if (!afp_flush_fork(client, s_open_files[i].afp_fork_id, AFP_TCP_TIMEOUT_MS)) {
                err = MLI_ERR_DEVICE_ERR;
            }
        }
    }
    return err;
}

uint8_t mli_file_rpc_flush(const uint8_t *req_param, uint8_t *resp_param) {
    (void)resp_param;
    uint8_t ref_num = req_param[1];
    if (ref_num == 0) {
        return mli_file_flush_all(); /* Flush all */
    }
    if (ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM;
    }
    if (s_open_files[idx].is_dir) {
        return MLI_ERR_OK;
    }
    if (s_open_files[idx].afp_fork_id != 0) {
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (client != NULL &&
            !afp_flush_fork(client, s_open_files[idx].afp_fork_id, AFP_TCP_TIMEOUT_MS)) {
            return MLI_ERR_DEVICE_ERR;
        }
    }
    return MLI_ERR_OK;
}

/* =========================================================================
 * Group 4B: File Data Transfer (NEWLINE, READ, WRITE)
 * ========================================================================= */

uint8_t mli_file_rpc_newline(const uint8_t *req_param, uint8_t *resp_param) {
    (void)resp_param;
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM;
    }

    s_open_files[idx].newline_mask = req_param[2];
    s_open_files[idx].newline_char = req_param[3];
    return MLI_ERR_OK;
}

uint8_t mli_file_rpc_read(const uint8_t *req_param, uint8_t *resp_param, uint8_t *out_buf, uint16_t *out_len) {
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        *out_len = 0;
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        *out_len = 0;
        return MLI_ERR_BAD_REFNUM;
    }

    uint16_t req_cnt = (uint16_t)req_param[4] | ((uint16_t)req_param[5] << 8);
    if (req_cnt == 0) {
        resp_param[6] = 0;
        resp_param[7] = 0;
        *out_len = 0;
        return MLI_ERR_OK;
    }

    const uint16_t max_payload = (uint16_t)(RPC_BUFFER_SIZE - 11u);
    uint16_t eff_req_cnt = (req_cnt > max_payload) ? max_payload : req_cnt;

    /* Zero-initialize output buffer before reading to prevent uninitialized memory leaks */
    memset(out_buf, 0x00, eff_req_cnt);

    mli_file_entry_t *f = &s_open_files[idx];
    if (f->mark >= f->eof) {
        resp_param[6] = 0;
        resp_param[7] = 0;
        *out_len = 0;
        return MLI_ERR_EOF; /* 0x4C */
    }

    uint32_t avail = f->eof - f->mark;
    uint16_t to_read = (eff_req_cnt <= avail) ? eff_req_cnt : (uint16_t)avail;
    uint16_t trans = 0;
    bool newline_hit = false;

    if (f->is_dir) {
        if (f->dir_buf == NULL || f->mark >= f->dir_buf_size) {
            resp_param[6] = 0;
            resp_param[7] = 0;
            *out_len = 0;
            return MLI_ERR_EOF;
        }
        uint32_t dir_avail = f->dir_buf_size - f->mark;
        if (to_read > dir_avail) {
            to_read = (uint16_t)dir_avail;
        }
        memcpy(out_buf, f->dir_buf + f->mark, to_read);
        trans = to_read;
    } else {
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        uint16_t done = 0;
        while (done < to_read) {
            uint16_t chunk = to_read - done;
            if (chunk > 4096u) chunk = 4096u;
            size_t actual_read = 0;
            if (!afp_read(client, f->afp_fork_id, f->mark + done, (uint32_t)chunk,
                          out_buf + done, &actual_read, AFP_TCP_TIMEOUT_MS)) {
                printf("[MLI_FILE] mli_file_rpc_read afp_read failed fork=0x%04X off=%lu dsi=%ld\n",
                       f->afp_fork_id, (unsigned long)(f->mark + done), (long)client->rx_dsi_error);
                resp_param[6] = 0;
                resp_param[7] = 0;
                *out_len = 0;
                return MLI_ERR_DEVICE_ERR; /* 0x28 */
            }
            if (actual_read > chunk) actual_read = chunk;
            done += (uint16_t)actual_read;
            if (actual_read == 0 || actual_read < chunk) break;
        }
        trans = done;
    }
    if (f->newline_mask != 0) {
        for (uint16_t i = 0; i < trans; i++) {
            if ((out_buf[i] & f->newline_mask) == (f->newline_char & f->newline_mask)) {
                trans = i + 1;
                newline_hit = true;
                break;
            }
        }
    }

    f->mark += trans;
    resp_param[6] = (uint8_t)(trans & 0xFF);
    resp_param[7] = (uint8_t)((trans >> 8) & 0xFF);
    *out_len = trans;

    if (f->newline_mask != 0 && newline_hit) {
        return MLI_ERR_OK;
    }
    if (trans == 0) {
        return MLI_ERR_EOF; /* 0x4C */
    }
    return MLI_ERR_OK;
}

static void sync_sibling_eof(const mli_file_entry_t *src) {
    if (src == NULL || src->is_dir) {
        return;
    }
    for (int i = 0; i < PRODOS_MAX_OPEN_FILES; i++) {
        mli_file_entry_t *other = &s_open_files[i];
        if (other == src || !other->in_use || other->is_dir) {
            continue;
        }
        if (other->vol_id == src->vol_id &&
            strncasecmp(other->pathname, src->pathname, PRODOS_MAX_PATH_LEN) == 0) {
            other->eof = src->eof;
            if (other->mark > src->eof) {
                other->mark = src->eof;
            }
        }
    }
}

uint8_t mli_file_rpc_write(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len, uint8_t *resp_param) {
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM;
    }

    uint16_t req_cnt = (uint16_t)req_param[4] | ((uint16_t)req_param[5] << 8);
    if (req_cnt == 0) {
        resp_param[6] = 0;
        resp_param[7] = 0;
        return MLI_ERR_OK;
    }

    mli_file_entry_t *f = &s_open_files[idx];
    if (f->is_dir) {
        return MLI_ERR_ACCESS; /* 0x4E: Cannot write to directory */
    }
    if (payload == NULL || payload_len == 0) {
        resp_param[6] = 0;
        resp_param[7] = 0;
        return MLI_ERR_DEVICE_ERR;
    }

    uint16_t eff_req_cnt = (req_cnt > payload_len) ? payload_len : req_cnt;
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t done = 0;
    bool eof_extended = false;

    while (done < eff_req_cnt) {
        uint16_t chunk = (uint16_t)(eff_req_cnt - done);
        if (chunk > 512u) {
            chunk = 512u;
        }
        size_t actual_written = 0;
        bool ok = afp_write_fork(client, f->afp_fork_id, f->mark,
                                 payload + done, (size_t)chunk,
                                 &actual_written, AFP_TCP_TIMEOUT_MS);
        if (!ok) {
            printf("[MLI_FILE] mli_file_rpc_write afp_write_fork failed fork=0x%04X off=%lu dsi=%ld\n",
                   f->afp_fork_id, (unsigned long)f->mark, (long)client->rx_dsi_error);
            if (eof_extended) {
                sync_sibling_eof(f);
            }
            resp_param[6] = (uint8_t)(done & 0xFF);
            resp_param[7] = (uint8_t)((done >> 8) & 0xFF);
            return MLI_ERR_DEVICE_ERR; /* 0x28 */
        }
        if (actual_written > chunk) {
            actual_written = chunk;
        }
        f->mark += (uint32_t)actual_written;
        if (f->mark > f->eof) {
            f->eof = f->mark;
            eof_extended = true;
        }
        done += (uint16_t)actual_written;
        if (actual_written == 0 || actual_written < chunk) {
            break;
        }
    }

    if (eof_extended) {
        sync_sibling_eof(f);
    }

    resp_param[6] = (uint8_t)(done & 0xFF);
    resp_param[7] = (uint8_t)((done >> 8) & 0xFF);
    return MLI_ERR_OK;
}

/* =========================================================================
 * Group 4C: Position & Dimension Management (MARK, EOF)
 * ========================================================================= */

uint8_t mli_file_rpc_get_mark(const uint8_t *req_param, uint8_t *resp_param) {
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) return MLI_ERR_BAD_REFNUM;
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) return MLI_ERR_BAD_REFNUM;

    uint32_t mark = s_open_files[idx].mark;
    resp_param[2] = (uint8_t)(mark & 0xFF);
    resp_param[3] = (uint8_t)((mark >> 8) & 0xFF);
    resp_param[4] = (uint8_t)((mark >> 16) & 0xFF);
    return MLI_ERR_OK;
}

uint8_t mli_file_rpc_set_mark(const uint8_t *req_param, uint8_t *resp_param) {
    (void)resp_param;
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) return MLI_ERR_BAD_REFNUM;
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) return MLI_ERR_BAD_REFNUM;

    uint32_t new_mark = (uint32_t)req_param[2] |
                        ((uint32_t)req_param[3] << 8) |
                        ((uint32_t)req_param[4] << 16);
    if (new_mark > s_open_files[idx].eof) return MLI_ERR_OUT_OF_RANGE; /* 0x4D */

    s_open_files[idx].mark = new_mark;
    return MLI_ERR_OK;
}

uint8_t mli_file_rpc_get_eof(const uint8_t *req_param, uint8_t *resp_param) {
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM;
    }

    uint32_t eof = s_open_files[idx].eof;
    resp_param[2] = (uint8_t)(eof & 0xFF);
    resp_param[3] = (uint8_t)((eof >> 8) & 0xFF);
    resp_param[4] = (uint8_t)((eof >> 16) & 0xFF);
    return MLI_ERR_OK;
}

uint8_t mli_file_rpc_set_eof(const uint8_t *req_param, uint8_t *resp_param) {
    (void)resp_param;
    uint8_t ref_num = req_param[1];
    if (ref_num < 1 || ref_num > PRODOS_MAX_OPEN_FILES) {
        return MLI_ERR_BAD_REFNUM;
    }
    int idx = ref_num - 1;
    if (!s_open_files[idx].in_use) {
        return MLI_ERR_BAD_REFNUM;
    }

    uint32_t new_eof = (uint32_t)req_param[2] |
                       ((uint32_t)req_param[3] << 8) |
                       ((uint32_t)req_param[4] << 16);
    mli_file_entry_t *f = &s_open_files[idx];
    if (!f->is_dir && f->afp_fork_id != 0) {
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (client != NULL &&
            !afp_set_fork_len(client, f->afp_fork_id, new_eof, AFP_TCP_TIMEOUT_MS)) {
            return MLI_ERR_DEVICE_ERR;
        }
    }
    f->eof = new_eof;
    if (f->mark > new_eof) {
        f->mark = new_eof;
    }
    sync_sibling_eof(f);
    return MLI_ERR_OK;
}

uint8_t mli_file_rpc_open(const uint8_t *req_param, const uint8_t *payload, uint16_t payload_len,
                          uint8_t *resp_param, uint8_t *out_buf, uint16_t max_out_len, uint16_t *out_len) {
    return mli_file_open_common(req_param, payload, payload_len, resp_param,
                                out_buf, max_out_len, out_len,
                                false, AFP_FORK_DATA, AFP_ACCESS_READ | AFP_ACCESS_WRITE);
}

