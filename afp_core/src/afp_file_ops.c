/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_file_ops.c
 * @brief AFP file and directory manipulation
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

// =============================================================================
// AFP File Creation and Modification Operations
// =============================================================================

bool afp_create_file(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                     const char *path, uint8_t file_type, uint16_t aux_type,
                     uint32_t timeout_ms) {
    if (!client || !path || path[0] == '\0') {
        return false;
    }

    printf("\n--- [Step AFP] FPCreateFile (Vol: 0x%04X, Dir: %lu, Path: \"%s\") ---\n",
           vol_id, (unsigned long)dir_id, path);

    // 1. FPCreateFile (Opcode 0x07 per AFP specification)
    uint8_t payload[160];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_CREATE_FILE;          // 0x07
    payload[idx++] = 0x00;                         // Flag: Create soft file
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    payload[idx++] = AFP_PATHTYPE_LONG;            // 0x02

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPCreateFile: path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }
    uint8_t path_len = (uint8_t)path_len_raw;
    payload[idx++] = path_len;
    memcpy(&payload[idx], path, path_len);
    idx += path_len;

    printf("[AFP] Sending FPCreateFile request (opcode=0x%02X, path=\"%s\") ...\n",
           AFP_CMD_CREATE_FILE, path);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPCreateFile send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPCreateFile FAILED with error: %ld", (long)client->rx_dsi_error);
        if (client->rx_dsi_error == AFPERR_EXIST || client->rx_dsi_error == AFPERR_FILEEXIST) {
            printf(" (AFPERR_EXIST: File already exists)");
        } else if (client->rx_dsi_error == AFPERR_ACCESS) {
            printf(" (AFPERR_ACCESS: Permission denied)");
        } else if (client->rx_dsi_error == AFPERR_VOLFULL || client->rx_dsi_error == AFPERR_DFULL) {
            printf(" (AFPERR_VOLFULL: Volume full)");
        }
        printf("\n");
        return false;
    }

    printf("[AFP] FPCreateFile SUCCESS for \"%s\".\n", path);

    // 2. FPSetFileParms (Opcode 0x1E per AFP specification) to persist ProDOS attributes
    idx = 0;
    payload[idx++] = AFP_CMD_SET_FIL_PARAMS;       // 0x1E
    payload[idx++] = 0x00;                         // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    write_be16(&payload[idx], 0x0020);       // Bitmap: FinderInfo (32 bytes)
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;      // 0x02
    payload[idx++] = path_len;
    memcpy(&payload[idx], path, path_len);
    idx += path_len;

    // FinderInfo 32-byte payload:
    // Byte 0: 'p' (0x70) ProDOS embedded identifier
    // Byte 1: ProDOS file_type
    // Byte 2..3: ProDOS aux_type (Big-Endian)
    // Byte 4..7: 'pdos' (0x70, 0x64, 0x6F, 0x73)
    // Byte 8..31: 0x00
    uint8_t finfo[32];
    memset(finfo, 0, sizeof(finfo));
    finfo[0] = 'p';
    finfo[1] = file_type;
    write_be16(&finfo[2], aux_type);
    finfo[4] = 'p';
    finfo[5] = 'd';
    finfo[6] = 'o';
    finfo[7] = 's';
    memcpy(&payload[idx], finfo, sizeof(finfo));
    idx += sizeof(finfo);

    printf("[AFP] Sending FPSetFileParms (opcode=0x%02X, type=$%02X, aux=$%04X) ...\n",
           AFP_CMD_SET_FIL_PARAMS, file_type, aux_type);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPSetFileParms send/wait failed (file created without attributes)\n");
        return true;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPSetFileParms returned error: %ld (file created)\n",
               (long)client->rx_dsi_error);
    } else {
        printf("[AFP] FPSetFileParms SUCCESS: ProDOS attributes set.\n");
    }

    return true;
}

bool afp_delete(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                const char *path, uint32_t timeout_ms) {
    if (!client || !path || path[0] == '\0') {
        return false;
    }
    if (afp_check_file_has_rsrc_fork(client, vol_id, dir_id, path, timeout_ms)) {
        printf("[AFP] Delete blocked for Mac resource-fork file \"%s\"\n", path);
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    printf("\n--- [Step AFP] FPDelete (Vol: 0x%04X, Dir: %lu, Path: \"%s\") ---\n",
           vol_id, (unsigned long)dir_id, path);

    uint8_t payload[160];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_DELETE; // 0x08
    payload[idx++] = 0x00;           // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    payload[idx++] = AFP_PATHTYPE_LONG; // 0x02

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPDelete: path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }
    uint8_t path_len = (uint8_t)path_len_raw;
    payload[idx++] = path_len;
    memcpy(&payload[idx], path, path_len);
    idx += path_len;

    printf("[AFP] Sending FPDelete request (opcode=0x%02X, path=\"%s\") ...\n",
           AFP_CMD_DELETE, path);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPDelete send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPDelete FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPDelete SUCCESS: \"%s\" deleted.\n", path);
    return true;
}

bool afp_rename(afp_client_t *client, uint16_t vol_id,
                uint32_t src_dir_id, const char *src_path,
                uint32_t dst_dir_id, const char *dst_path,
                uint32_t timeout_ms) {
    if (!client || !src_path || !dst_path || src_path[0] == '\0' || dst_path[0] == '\0') {
        return false;
    }
    if (afp_check_file_has_rsrc_fork(client, vol_id, src_dir_id, src_path, timeout_ms)) {
        printf("[AFP] Rename blocked for Mac resource-fork file \"%s\"\n", src_path);
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    (void)dst_dir_id;

    printf("\n--- [Step AFP] FPRename (Vol: 0x%04X, Src: \"%s\", Dst: \"%s\") ---\n",
           vol_id, src_path, dst_path);

    uint8_t payload[256];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_RENAME; // 0x1C
    payload[idx++] = 0x00;           // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], src_dir_id);
    idx += 4;

    payload[idx++] = AFP_PATHTYPE_LONG; // 0x02
    size_t src_len_raw = strlen(src_path);
    if (src_len_raw > 63) {
        printf("[AFP] FPRename: src_path length %zu exceeds maximum 63\n", src_len_raw);
        return false;
    }
    uint8_t src_len = (uint8_t)src_len_raw;
    payload[idx++] = src_len;
    memcpy(&payload[idx], src_path, src_len);
    idx += src_len;

    payload[idx++] = AFP_PATHTYPE_LONG; // 0x02
    size_t dst_len_raw = strlen(dst_path);
    if (dst_len_raw > 63) {
        printf("[AFP] FPRename: dst_path length %zu exceeds maximum 63\n", dst_len_raw);
        return false;
    }
    uint8_t dst_len = (uint8_t)dst_len_raw;
    payload[idx++] = dst_len;
    memcpy(&payload[idx], dst_path, dst_len);
    idx += dst_len;

    printf("[AFP] Sending FPRename request (opcode=0x%02X, src=\"%s\", dst=\"%s\") ...\n",
           AFP_CMD_RENAME, src_path, dst_path);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPRename send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPRename FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPRename SUCCESS: \"%s\" -> \"%s\"\n", src_path, dst_path);
    return true;
}

bool afp_create_dir(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                    const char *path, uint32_t *new_dir_id, uint32_t timeout_ms) {
    if (!client || !path || path[0] == '\0') {
        return false;
    }

    printf("\n--- [Step AFP] FPCreateDir (Vol: 0x%04X, Dir: %lu, Path: \"%s\") ---\n",
           vol_id, (unsigned long)dir_id, path);

    uint8_t payload[160];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_CREATE_DIR;          // 0x06
    payload[idx++] = 0x00;                         // Pad byte
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    payload[idx++] = AFP_PATHTYPE_LONG;            // 0x02

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPCreateDir: path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }
    uint8_t path_len = (uint8_t)path_len_raw;
    payload[idx++] = path_len;
    memcpy(&payload[idx], path, path_len);
    idx += path_len;

    printf("[AFP] Sending FPCreateDir request (opcode=0x%02X, path=\"%s\") ...\n",
           AFP_CMD_CREATE_DIR, path);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPCreateDir send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPCreateDir FAILED with error: %ld", (long)client->rx_dsi_error);
        if (client->rx_dsi_error == AFPERR_EXIST || client->rx_dsi_error == AFPERR_FILEEXIST) {
            printf(" (AFPERR_EXIST: Directory/File already exists)");
        } else if (client->rx_dsi_error == AFPERR_ACCESS) {
            printf(" (AFPERR_ACCESS: Permission denied)");
        } else if (client->rx_dsi_error == AFPERR_VOLFULL || client->rx_dsi_error == AFPERR_DFULL) {
            printf(" (AFPERR_VOLFULL: Volume full)");
        }
        printf("\n");
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t data_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    uint32_t created_did = 0;
    if (data_len >= 4) {
        created_did = read_be32(resp);
    }
    if (new_dir_id) {
        *new_dir_id = created_did;
    }

    printf("[AFP] FPCreateDir SUCCESS: \"%s\" created (DirID: %lu)\n",
           path, (unsigned long)created_did);
    return true;
}

bool afp_move_and_rename(afp_client_t *client, uint16_t vol_id,
                         uint32_t src_dir_id, const char *src_path,
                         uint32_t dst_dir_id, const char *new_name,
                         uint32_t timeout_ms) {
    if (!client || !src_path || src_path[0] == '\0' || !new_name || new_name[0] == '\0') {
        return false;
    }
    if (afp_check_file_has_rsrc_fork(client, vol_id, src_dir_id, src_path, timeout_ms)) {
        printf("[AFP] MoveAndRename blocked for Mac resource-fork file \"%s\"\n", src_path);
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    size_t src_len_raw = strlen(src_path);
    size_t new_len_raw = strlen(new_name);
    if (src_len_raw > 63 || new_len_raw > 63) {
        printf("[AFP] FPMoveAndRename: path length exceeds 63\n");
        return false;
    }

    printf("\n--- [Step AFP] FPMoveAndRename (Vol: 0x%04X, SrcDir: %lu, Src: \"%s\", DstDir: %lu, New: \"%s\") ---\n",
           vol_id, (unsigned long)src_dir_id, src_path, (unsigned long)dst_dir_id, new_name);

    uint8_t payload[200];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_MOVE_RENAME;    // 0x17
    payload[idx++] = 0x00;                   // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], src_dir_id);
    idx += 4;
    write_be32(&payload[idx], dst_dir_id);
    idx += 4;

    // SourcePathname
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)src_len_raw;
    memcpy(&payload[idx], src_path, src_len_raw);
    idx += src_len_raw;

    // DestPathname (empty -> move directly into dst_dir_id)
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = 0x00;

    // NewName
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)new_len_raw;
    memcpy(&payload[idx], new_name, new_len_raw);
    idx += new_len_raw;

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPMoveAndRename failed (error: %ld)\n", (long)client->rx_dsi_error);
        return false;
    }
    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPMoveAndRename FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPMoveAndRename SUCCESS: \"%s\" -> \"%s\"\n", src_path, new_name);
    return true;
}

