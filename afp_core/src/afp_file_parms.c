/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_file_parms.c
 * @brief AFP file and directory parameter/attribute setting operations
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

static void afp_calc_inhibit_masks(uint8_t access_byte,
                                   uint16_t *out_set_bits,
                                   uint16_t *out_clear_bits) {
    uint16_t set_bits = 0;
    uint16_t clear_bits = 0;
    if (access_byte & 0x80) clear_bits |= 0x0100; else set_bits |= 0x0100;
    if (access_byte & 0x40) clear_bits |= 0x0080; else set_bits |= 0x0080;
    if (access_byte & 0x02) clear_bits |= 0x0020; else set_bits |= 0x0020;
    *out_set_bits = set_bits;
    *out_clear_bits = clear_bits;
}

bool afp_set_file_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint8_t access_byte,
                        uint32_t create_time_afp, uint32_t mod_time_afp,
                        uint32_t timeout_ms) {
    if (!client || !path || path[0] == '\0') {
        return false;
    }
    if (afp_check_file_has_rsrc_fork(client, vol_id, dir_id, path, timeout_ms)) {
        printf("[AFP] SetFileParms blocked for Mac resource-fork file \"%s\"\n", path);
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    printf("\n--- [Step AFP] FPSetFileParms (Vol: 0x%04X, Dir: %lu, Path: \"%s\", Access: 0x%02X) ---\n",
           vol_id, (unsigned long)dir_id, path, access_byte);

    uint8_t payload[160];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_SET_FIL_PARAMS; // 0x1E
    payload[idx++] = 0x00;                   // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;

    uint16_t bitmap = 0x0001; // Attributes
    if (create_time_afp != 0) bitmap |= 0x0004;
    if (mod_time_afp != 0)    bitmap |= 0x0008;

    write_be16(&payload[idx], bitmap);
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;      // 0x02

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPSetFileParms: path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }
    uint8_t path_len = (uint8_t)path_len_raw;
    payload[idx++] = path_len;
    memcpy(&payload[idx], path, path_len);
    idx += path_len;

    // Word align before parameter data
    if (idx % 2 != 0) {
        payload[idx++] = 0x00;
    }

    // File Attributes (16-bit):
    // Bit 5 (0x0020): WriteInhibit
    // Bit 7 (0x0080): RenameInhibit
    // Bit 8 (0x0100): DeleteInhibit
    uint16_t set_inhibit_bits = 0;
    uint16_t clear_inhibit_bits = 0;
    afp_calc_inhibit_masks(access_byte, &set_inhibit_bits, &clear_inhibit_bits);

    uint16_t attr_word = (set_inhibit_bits != 0) ? (0x8000 | set_inhibit_bits) : clear_inhibit_bits;
    write_be16(&payload[idx], attr_word);
    idx += 2;

    if (bitmap & 0x0004) {
        write_be32(&payload[idx], create_time_afp);
        idx += 4;
    }

    if (bitmap & 0x0008) {
        write_be32(&payload[idx], mod_time_afp);
        idx += 4;
    }

    printf("[AFP] Sending FPSetFileParms (opcode=0x%02X, bitmap=0x%04X, attr=0x%04X) ...\n",
           AFP_CMD_SET_FIL_PARAMS, bitmap, attr_word);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPSetFileParms send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPSetFileParms FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPSetFileParms SUCCESS for \"%s\".\n", path);
    return true;
}

bool afp_set_file_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                         const char *path, uint8_t access_byte, uint32_t timeout_ms) {
    return afp_set_file_parms(client, vol_id, dir_id, path, access_byte, 0, 0, timeout_ms);
}

bool afp_set_file_info_full(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *path, uint8_t access_byte,
                            uint8_t file_type, uint16_t aux_type,
                            int32_t mod_time_afp, bool has_mod_time,
                            uint32_t timeout_ms) {
    if (!client || !path || path[0] == '\0') {
        return false;
    }
    if (afp_check_file_has_rsrc_fork(client, vol_id, dir_id, path, timeout_ms)) {
        printf("[AFP] SetFileParms(full) blocked for Mac resource-fork file \"%s\"\n", path);
        client->rx_dsi_error = AFPERR_VLOCK;
        return false;
    }

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPSetFileParms(full): path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }

    printf("\n--- [Step AFP] FPSetFileParms(full) (Vol: 0x%04X, Dir: %lu, Path: \"%s\", Access: 0x%02X, Type: $%02X, Aux: $%04X) ---\n",
           vol_id, (unsigned long)dir_id, path, access_byte, file_type, aux_type);

    uint16_t set_bits = 0;
    uint16_t clear_bits = 0;
    afp_calc_inhibit_masks(access_byte, &set_bits, &clear_bits);

    // If both set and clear inhibit bits are needed, clear first so mixed access updates are exact.
    if (set_bits != 0 && clear_bits != 0) {
        uint8_t clr_payload[120];
        size_t cidx = 0;
        clr_payload[cidx++] = AFP_CMD_SET_FIL_PARAMS;
        clr_payload[cidx++] = 0x00;
        write_be16(&clr_payload[cidx], vol_id);
        cidx += 2;
        write_be32(&clr_payload[cidx], dir_id);
        cidx += 4;
        write_be16(&clr_payload[cidx], 0x0001); // Attributes only
        cidx += 2;
        clr_payload[cidx++] = AFP_PATHTYPE_LONG;
        clr_payload[cidx++] = (uint8_t)path_len_raw;
        memcpy(&clr_payload[cidx], path, path_len_raw);
        cidx += path_len_raw;
        if (cidx % 2 != 0) {
            clr_payload[cidx++] = 0x00;
        }
        write_be16(&clr_payload[cidx], clear_bits);
        cidx += 2;
        if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, clr_payload, cidx, timeout_ms)) {
            printf("[AFP] FPSetFileParms(clear attr) failed (error: %ld)\n", (long)client->rx_dsi_error);
            return false;
        }
        if (client->rx_dsi_error != 0) {
            printf("[AFP] FPSetFileParms(clear attr) FAILED with error: %ld\n", (long)client->rx_dsi_error);
            return false;
        }
    }

    uint8_t payload[200];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_SET_FIL_PARAMS; // 0x1E
    payload[idx++] = 0x00;
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;

    uint16_t bitmap = 0x0001 | 0x0020; // Attributes (0x0001) + FinderInfo (0x0020)
    if (has_mod_time) {
        bitmap |= 0x0008; // ModDate
    }
    write_be16(&payload[idx], bitmap);
    idx += 2;

    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)path_len_raw;
    memcpy(&payload[idx], path, path_len_raw);
    idx += path_len_raw;

    if (idx % 2 != 0) {
        payload[idx++] = 0x00;
    }

    // 1. Attributes (bit 0)
    uint16_t attr_word = (set_bits != 0) ? (uint16_t)(0x8000u | set_bits) : clear_bits;
    write_be16(&payload[idx], attr_word);
    idx += 2;

    // 2. ModDate (bit 3)
    if (has_mod_time) {
        write_be32(&payload[idx], (uint32_t)mod_time_afp);
        idx += 4;
    }

    // 3. FinderInfo (bit 5, 32 bytes, ProDOS embedding: 'p', file_type, BE16(aux_type), "pdos")
    uint8_t finfo[32];
    memset(finfo, 0, sizeof(finfo));
    finfo[0] = 'p';
    finfo[1] = file_type;
    write_be16(&finfo[2], aux_type);
    memcpy(&finfo[4], "pdos", 4);
    memcpy(&payload[idx], finfo, 32);
    idx += 32;

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPSetFileParms(full) failed (error: %ld)\n", (long)client->rx_dsi_error);
        return false;
    }
    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPSetFileParms(full) FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPSetFileParms(full) SUCCESS for \"%s\"\n", path);
    return true;
}

bool afp_set_dir_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                       const char *path, uint8_t access_byte,
                       int32_t mod_time_afp, bool has_mod_time,
                       uint32_t timeout_ms) {
    if (!client || !path) {
        return false;
    }

    size_t path_len_raw = strlen(path);
    if (path_len_raw > 63) {
        printf("[AFP] FPSetDirParms: path length %zu exceeds maximum 63\n", path_len_raw);
        return false;
    }

    printf("\n--- [Step AFP] FPSetDirParms (Vol: 0x%04X, Dir: %lu, Path: \"%s\", Access: 0x%02X) ---\n",
           vol_id, (unsigned long)dir_id, path, access_byte);

    uint16_t set_bits = 0;
    uint16_t clear_bits = 0;
    afp_calc_inhibit_masks(access_byte, &set_bits, &clear_bits);

    if (set_bits != 0 && clear_bits != 0) {
        uint8_t clr_payload[120];
        size_t cidx = 0;
        clr_payload[cidx++] = AFP_CMD_SET_DIR_PARAMS;
        clr_payload[cidx++] = 0x00;
        write_be16(&clr_payload[cidx], vol_id);
        cidx += 2;
        write_be32(&clr_payload[cidx], dir_id);
        cidx += 4;
        write_be16(&clr_payload[cidx], 0x0001);
        cidx += 2;
        clr_payload[cidx++] = AFP_PATHTYPE_LONG;
        clr_payload[cidx++] = (uint8_t)path_len_raw;
        if (path_len_raw > 0) {
            memcpy(&clr_payload[cidx], path, path_len_raw);
            cidx += path_len_raw;
        }
        if (cidx % 2 != 0) {
            clr_payload[cidx++] = 0x00;
        }
        write_be16(&clr_payload[cidx], clear_bits);
        cidx += 2;
        if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, clr_payload, cidx, timeout_ms)) {
            printf("[AFP] FPSetDirParms(clear attr) failed (error: %ld)\n", (long)client->rx_dsi_error);
            return false;
        }
        if (client->rx_dsi_error != 0) {
            printf("[AFP] FPSetDirParms(clear attr) FAILED with error: %ld\n", (long)client->rx_dsi_error);
            return false;
        }
    }

    uint8_t payload[160];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_SET_DIR_PARAMS; // 0x1D
    payload[idx++] = 0x00;
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;

    uint16_t bitmap = 0x0001; // Attributes
    if (has_mod_time) {
        bitmap |= 0x0008; // ModDate
    }
    write_be16(&payload[idx], bitmap);
    idx += 2;

    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)path_len_raw;
    if (path_len_raw > 0) {
        memcpy(&payload[idx], path, path_len_raw);
        idx += path_len_raw;
    }

    if (idx % 2 != 0) {
        payload[idx++] = 0x00;
    }

    uint16_t attr_word = (set_bits != 0) ? (uint16_t)(0x8000u | set_bits) : clear_bits;
    write_be16(&payload[idx], attr_word);
    idx += 2;

    if (has_mod_time) {
        write_be32(&payload[idx], (uint32_t)mod_time_afp);
        idx += 4;
    }

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPSetDirParms failed (error: %ld)\n", (long)client->rx_dsi_error);
        return false;
    }
    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPSetDirParms FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPSetDirParms SUCCESS for \"%s\"\n", path);
    return true;
}
