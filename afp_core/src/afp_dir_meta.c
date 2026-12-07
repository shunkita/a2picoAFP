/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_dir_meta.c
 * @brief AFP directory enumeration, metadata parsing, and path resolution
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool afp_ci_ends_with(const char *s, const char *suffix) {
    if (!s || !suffix) return false;
    size_t slen = strlen(s);
    size_t xlen = strlen(suffix);
    if (slen < xlen) return false;
    const char *p = s + (slen - xlen);
    for (size_t i = 0; i < xlen; i++) {
        char a = p[i];
        char b = suffix[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - ('a' - 'A'));
        if (b >= 'a' && b <= 'z') b = (char)(b - ('a' - 'A'));
        if (a != b) return false;
    }
    return true;
}

static bool afp_ci_prefix_match(const char *s, const char *prefix, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char a = s[i];
        char b = prefix[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - ('a' - 'A'));
        if (b >= 'a' && b <= 'z') b = (char)(b - ('a' - 'A'));
        if (a != b) return false;
    }
    return true;
}

static void afp_parse_finder_info_prodos(const uint8_t *finfo, const char *name_opt,
                                         uint8_t *out_ftype, uint16_t *out_aux) {
    if (finfo[0] == 'p' && memcmp(&finfo[4], "pdos", 4) == 0) {
        *out_ftype = finfo[1];
        *out_aux = (uint16_t)(((uint16_t)finfo[2] << 8) | finfo[3]);
        return;
    }
    if (memcmp(finfo, "PSYS", 4) == 0) {
        *out_ftype = 0xFF;
        *out_aux = 0x2000;
        return;
    }
    if (memcmp(finfo, "TEXT", 4) == 0) {
        *out_ftype = 0x04;
        *out_aux = 0x0000;
        return;
    }
    if (memcmp(finfo, "BINA", 4) == 0) {
        *out_ftype = 0x06;
        *out_aux = 0x0000;
        return;
    }
    if (name_opt) {
        if (afp_ci_ends_with(name_opt, ".SYSTEM") || afp_ci_ends_with(name_opt, ".SYS")) {
            *out_ftype = 0xFF;
            *out_aux = 0x2000;
            return;
        }
        if (afp_ci_ends_with(name_opt, ".TXT") || afp_ci_ends_with(name_opt, ".TEXT")) {
            *out_ftype = 0x04;
            *out_aux = 0x0000;
            return;
        }
        if (afp_ci_ends_with(name_opt, ".BAS")) {
            *out_ftype = 0xFC;
            *out_aux = 0x0801;
            return;
        }
        if (afp_ci_ends_with(name_opt, ".BIN")) {
            *out_ftype = 0x06;
            *out_aux = 0x2000;
            return;
        }
    }
    *out_ftype = 0x06;
    *out_aux = 0x0000;
}

static void afp_parse_file_dir_body(const uint8_t *body, size_t body_len,
                                    uint16_t bitmap, bool is_dir,
                                    afp_file_entry_t *entry) {
    memset(entry, 0, sizeof(afp_file_entry_t));
    entry->is_directory = is_dir;
    if (is_dir) {
        entry->file_type = 0x0F;
        entry->aux_type = 0x0000;
        entry->file_size = 0;
    }

    size_t p = 0;
    const uint8_t *finfo = NULL;
    uint16_t name_offset = 0;

    if ((bitmap & AFP_FBIT_ATTR) && p + 2 <= body_len) {
        entry->attributes = read_be16(&body[p]);
        p += 2;
    }
    if ((bitmap & AFP_FBIT_PARENT_DID) && p + 4 <= body_len) {
        p += 4;
    }
    if ((bitmap & AFP_FBIT_CREATE_DATE) && p + 4 <= body_len) {
        entry->create_date = read_be32(&body[p]);
        p += 4;
    }
    if ((bitmap & AFP_FBIT_MOD_DATE) && p + 4 <= body_len) {
        entry->mod_date = read_be32(&body[p]);
        p += 4;
    }
    if ((bitmap & 0x0010u) && p + 4 <= body_len) {
        p += 4; /* BackupDate */
    }
    if ((bitmap & AFP_FBIT_FINDER_INFO) && p + 32 <= body_len) {
        finfo = &body[p];
        p += 32;
    }
    if ((bitmap & AFP_FBIT_LONG_NAME) && p + 2 <= body_len) {
        name_offset = read_be16(&body[p]);
        p += 2;
    }
    if ((bitmap & 0x0080u) && p + 2 <= body_len) {
        p += 2; /* ShortNameOffset */
    }
    if ((bitmap & AFP_FBIT_NODE_ID) && p + 4 <= body_len) {
        entry->node_id = read_be32(&body[p]);
        p += 4;
    }
    if (bitmap & AFP_FBIT_DATA_FORK_LEN) {
        if (is_dir) {
            if (p + 2 <= body_len) {
                p += 2; /* OffspringCount */
            }
        } else {
            if (p + 4 <= body_len) {
                entry->file_size = read_be32(&body[p]);
                p += 4;
            }
        }
    }
    if (bitmap & AFP_FBIT_RSRC_FORK_LEN) {
        if (is_dir) {
            if (p + 4 <= body_len) {
                p += 4; /* GroupID in dir bitmap */
            }
        } else {
            if (p + 4 <= body_len) {
                entry->rsrc_fork_len = read_be32(&body[p]);
                p += 4;
            }
        }
    }

    if (name_offset > 0 && name_offset < body_len) {
        uint8_t nlen = body[name_offset];
        size_t name_start = (size_t)name_offset + 1;
        if (nlen > 0 && name_start + nlen <= body_len) {
            size_t copy_len = (nlen < sizeof(entry->name) - 1) ? nlen : (sizeof(entry->name) - 1);
            memcpy(entry->name, &body[name_start], copy_len);
            entry->name[copy_len] = '\0';
        }
    } else if (is_dir && p < body_len) {
        uint8_t nlen = body[p++];
        if (nlen > 0 && p + nlen <= body_len) {
            size_t copy_len = (nlen < sizeof(entry->name) - 1) ? nlen : (sizeof(entry->name) - 1);
            memcpy(entry->name, &body[p], copy_len);
            entry->name[copy_len] = '\0';
        }
    }

    bool attr_invis = (entry->attributes & AFP_ATTR_INVISIBLE) != 0;
    bool finder_invis = (finfo != NULL) && ((read_be16(&finfo[8]) & AFP_FINDER_FLAG_INVIS) != 0);
    entry->is_invisible = attr_invis || finder_invis;

    if (!is_dir && finfo != NULL) {
        afp_parse_finder_info_prodos(finfo, entry->name, &entry->file_type, &entry->aux_type);
    }
}

// 8. FPEnumerate (Enumerate Directory Contents)
bool afp_enumerate(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                   uint16_t start_index, uint16_t max_count,
                   afp_dir_listing_t *out_listing, uint32_t timeout_ms) {
    if (!client || !out_listing) return false;
    memset(out_listing, 0, sizeof(afp_dir_listing_t));
    uint8_t payload[32];
    size_t plen = 0;
    // AFP Command: 0x09 (afp_enumerate)
    payload[plen++] = AFP_CMD_ENUMERATE; // 0x09
    payload[plen++] = 0x00;              // Pad byte
    // Volume ID (uint16_t)
    write_be16(&payload[plen], vol_id);
    plen += 2;
    // Directory ID (uint32_t)
    write_be32(&payload[plen], dir_id);
    plen += 4;
    // FileBitmap (0x026D: Attributes, CreateDate, ModDate, FinderInfo, LongName, DataForkLen)
    write_be16(&payload[plen],
               AFP_FBIT_ATTR | AFP_FBIT_CREATE_DATE | AFP_FBIT_MOD_DATE |
               AFP_FBIT_FINDER_INFO | AFP_FBIT_LONG_NAME | AFP_FBIT_DATA_FORK_LEN);
    plen += 2;
    // DirectoryBitmap (0x016D: Attributes, CreateDate, ModDate, FinderInfo, LongName, NodeID)
    write_be16(&payload[plen],
               AFP_FBIT_ATTR | AFP_FBIT_CREATE_DATE | AFP_FBIT_MOD_DATE |
               AFP_FBIT_FINDER_INFO | AFP_FBIT_LONG_NAME | AFP_FBIT_NODE_ID);
    plen += 2;
    // ReqCount (uint16_t)
    write_be16(&payload[plen], max_count);
    plen += 2;
    // StartIndex (uint16_t)
    write_be16(&payload[plen], start_index);
    plen += 2;
    // MaxReplySize (uint16_t): reserve headroom for DSI header inside AFP_RX_BUF_SIZE
    uint16_t max_reply = (AFP_RX_BUF_SIZE > sizeof(dsi_header_t) + 64u)
                             ? (uint16_t)(AFP_RX_BUF_SIZE - sizeof(dsi_header_t) - 64u)
                             : 0x0F80u;
    write_be16(&payload[plen], max_reply);
    plen += 2;
    // PathType: 0x02 (Long Name)
    payload[plen++] = AFP_PATHTYPE_LONG;
    // Pathname: length 0 (Root of DirID)
    payload[plen++] = 0x00;
    printf("[AFP] Sending FPEnumerate request (vol=%u, dir=%lu, max=%u) ...\n",
           vol_id, (unsigned long)dir_id, max_count);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, plen, timeout_ms)) {
        printf("[AFP] FPEnumerate send/wait failed\n");
        return false;
    }
    if (client->rx_dsi_error == AFPERR_NOITEM ||
        client->rx_dsi_error == AFPERR_NOOBJ ||
        client->rx_dsi_error == AFPERR_PARAM) {
        printf("[AFP] FPEnumerate: End of directory reached (err=%ld)\n", (long)client->rx_dsi_error);
        out_listing->count = 0;
        return true;
    }
    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPEnumerate failed: err=%ld\n", (long)client->rx_dsi_error);
        return false;
    }
    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t resp_len = ntohl(hdr->total_data_len);
    const uint8_t *rx_buf = client->rx_buf + sizeof(dsi_header_t);
    if (resp_len < 6) {
        printf("[AFP] FPEnumerate response too short (%lu bytes)\n", (unsigned long)resp_len);
        return false;
    }
    uint16_t ret_file_bitmap = read_be16(&rx_buf[0]);
    uint16_t ret_dir_bitmap = read_be16(&rx_buf[2]);
    uint16_t act_count = read_be16(&rx_buf[4]);
    printf("[AFP] FPEnumerate SUCCESS! %u entries returned (resp_len=%lu)\n",
           act_count, (unsigned long)resp_len);
    size_t offset = 6;
    uint16_t parsed_count = 0;
    while (offset < (size_t)resp_len && parsed_count < act_count && parsed_count < AFP_MAX_DIR_ENTRIES) {
        // struct_len is 1 byte (uint8_t) in AFP 2.1 Enumerate
        uint8_t struct_len = rx_buf[offset];
        if (struct_len < 2 || offset + struct_len > (size_t)resp_len) {
            break;
        }
        uint8_t flags = rx_buf[offset + 1];
        bool is_dir = (flags & 0x80) != 0;
        afp_file_entry_t *entry = &out_listing->entries[parsed_count];
        afp_parse_file_dir_body(&rx_buf[offset + 2], (size_t)(struct_len - 2),
                                is_dir ? ret_dir_bitmap : ret_file_bitmap, is_dir, entry);
        parsed_count++;
        offset += struct_len; // Advance to next entry
    }
    out_listing->count = parsed_count;
    // Output formatted file listing
    printf("\n====================================================================\n");
    printf("        Volume File Listing: %u items found\n", parsed_count);
    printf("====================================================================\n");
    for (uint16_t i = 0; i < parsed_count; i++) {
        afp_file_entry_t *e = &out_listing->entries[i];
        if (e->is_directory) {
            printf(" #%2u: [DIR ] %-16s\n", i + 1, e->name);
        } else {
            printf(" #%2u: [FILE] %-16s | Size: %7lu | Type: $%02X | Aux: $%04X\n",
                   i + 1, e->name, (unsigned long)e->file_size, e->file_type, e->aux_type);
        }
    }
    printf("--------------------------------------------------------------------\n\n");
    return true;
}

bool afp_get_dir_id(afp_client_t *client, uint16_t vol_id, uint32_t parent_dir_id,
                    const char *dir_name, uint32_t *out_dir_id, uint32_t timeout_ms) {
    if (!client || !dir_name || dir_name[0] == '\0') {
        return false;
    }
    uint8_t payload[160];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_GET_FIL_DIR_PARAMS; // 0x22
    payload[idx++] = 0x00;                        // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], parent_dir_id);
    idx += 4;
    write_be16(&payload[idx], 0x0000);            // FileBitmap: 0
    idx += 2;
    write_be16(&payload[idx], 0x0100);            // DirectoryBitmap: 0x0100 (NodeID / DirID)
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;           // 0x02
    size_t name_len_raw = strlen(dir_name);
    if (name_len_raw > 63) {
        printf("[AFP] FPGetFileDirParms: name length %zu exceeds maximum 63\n", name_len_raw);
        return false;
    }
    uint8_t name_len = (uint8_t)name_len_raw;
    payload[idx++] = name_len;
    memcpy(&payload[idx], dir_name, name_len);
    idx += name_len;
    printf("[AFP] FPGetFileDirParms (Vol: 0x%04X, ParentDir: %lu, Name: \"%s\") ...\n",
           vol_id, (unsigned long)parent_dir_id, dir_name);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        printf("[AFP] FPGetFileDirParms send/wait failed\n");
        return false;
    }
    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPGetFileDirParms FAILED with error: %ld\n", (long)client->rx_dsi_error);
        return false;
    }
    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (total_len < 10) {
        printf("[AFP] FPGetFileDirParms response too short (%lu bytes)\n", (unsigned long)total_len);
        return false;
    }
    uint16_t ret_dir_bitmap = read_be16(&resp[2]);
    if ((ret_dir_bitmap & 0x0100) == 0) {
        printf("[AFP] FPGetFileDirParms: DirID not in returned bitmap (0x%04X)\n", ret_dir_bitmap);
        return false;
    }
    uint32_t resolved_did = read_be32(&resp[6]);
    if (out_dir_id) {
        *out_dir_id = resolved_did;
    }
    printf("[AFP] FPGetFileDirParms SUCCESS: \"%s\" resolved to DirID %lu\n",
           dir_name, (unsigned long)resolved_did);
    return true;
}

bool afp_get_file_dir_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                            const char *name, afp_file_entry_t *out_entry, uint32_t timeout_ms) {
    if (!client || !out_entry) {
        return false;
    }
    uint8_t payload[160];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_GET_FIL_DIR_PARAMS; // 0x22
    payload[idx++] = 0x00;                        // Pad
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    write_be16(&payload[idx],
               AFP_FBIT_ATTR | AFP_FBIT_CREATE_DATE | AFP_FBIT_MOD_DATE |
               AFP_FBIT_FINDER_INFO | AFP_FBIT_LONG_NAME | AFP_FBIT_DATA_FORK_LEN);
    idx += 2;
    write_be16(&payload[idx],
               AFP_FBIT_ATTR | AFP_FBIT_CREATE_DATE | AFP_FBIT_MOD_DATE |
               AFP_FBIT_FINDER_INFO | AFP_FBIT_LONG_NAME | AFP_FBIT_NODE_ID);
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;
    uint8_t name_len = 0;
    if (name != NULL && name[0] != '\0') {
        size_t raw_len = strlen(name);
        if (raw_len > 63) {
            return false;
        }
        name_len = (uint8_t)raw_len;
    }
    payload[idx++] = name_len;
    if (name_len > 0) {
        memcpy(&payload[idx], name, name_len);
        idx += name_len;
    }
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }
    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (total_len < 6) {
        return false;
    }
    uint16_t ret_file_bitmap = read_be16(&resp[0]);
    uint16_t ret_dir_bitmap = read_be16(&resp[2]);
    bool is_dir = (resp[4] & 0x80) != 0;
    afp_parse_file_dir_body(&resp[6], (size_t)(total_len - 6),
                            is_dir ? ret_dir_bitmap : ret_file_bitmap, is_dir, out_entry);
    if (out_entry->name[0] == '\0' && name_len > 0) {
        size_t copy_len = (name_len < sizeof(out_entry->name) - 1) ? name_len : (sizeof(out_entry->name) - 1);
        memcpy(out_entry->name, name, copy_len);
        out_entry->name[copy_len] = '\0';
    }
    return true;
}

bool afp_resolve_path(afp_client_t *client, uint16_t vol_id, const char *vol_name,
                      const char *prodos_path, uint32_t *out_parent_dir_id,
                      char *out_leaf_name, size_t leaf_max,
                      bool *out_is_vol_root, bool *out_parent_missing,
                      uint32_t timeout_ms) {
    if (out_parent_dir_id) *out_parent_dir_id = AFP_DIRDID_ROOT;
    if (out_leaf_name && leaf_max > 0) out_leaf_name[0] = '\0';
    if (out_is_vol_root) *out_is_vol_root = false;
    if (out_parent_missing) *out_parent_missing = false;
    if (!prodos_path || prodos_path[0] == '\0') {
        return false;
    }
    const char *p = prodos_path;
    if (*p == '/') {
        p++;
    }
    if (vol_name && vol_name[0] != '\0') {
        size_t vlen = strlen(vol_name);
        if (strlen(p) >= vlen && afp_ci_prefix_match(p, vol_name, vlen) &&
            (p[vlen] == '\0' || p[vlen] == '/')) {
            p += vlen;
            if (*p == '/') {
                p++;
            }
        }
    }
    /* Strip trailing slashes */
    size_t rem_len = strlen(p);
    while (rem_len > 0 && p[rem_len - 1] == '/') {
        rem_len--;
    }
    if (rem_len == 0) {
        if (out_is_vol_root) *out_is_vol_root = true;
        return true;
    }
    uint32_t cur_did = AFP_DIRDID_ROOT;
    size_t seg_start = 0;
    for (size_t i = 0; i <= rem_len; i++) {
        bool at_end = (i == rem_len);
        if (at_end || p[i] == '/') {
            size_t seg_len = i - seg_start;
            if (seg_len == 0) {
                return false;
            }
            if (at_end) {
                if (out_leaf_name && leaf_max > 0) {
                    size_t copy_len = (seg_len < leaf_max - 1) ? seg_len : (leaf_max - 1);
                    memcpy(out_leaf_name, &p[seg_start], copy_len);
                    out_leaf_name[copy_len] = '\0';
                }
                if (out_parent_dir_id) *out_parent_dir_id = cur_did;
                return true;
            } else {
                char seg_name[64];
                if (seg_len >= sizeof(seg_name)) {
                    return false;
                }
                memcpy(seg_name, &p[seg_start], seg_len);
                seg_name[seg_len] = '\0';
                uint32_t next_did = 0;
                if (!client || !afp_get_dir_id(client, vol_id, cur_did, seg_name, &next_did, timeout_ms)) {
                    if (out_parent_missing) *out_parent_missing = true;
                    return false;
                }
                cur_did = next_did;
                seg_start = i + 1;
            }
        }
    }
    return false;
}

bool afp_check_file_has_rsrc_fork(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                  const char *path, uint32_t timeout_ms) {
    if (!client || vol_id == 0 || !path || path[0] == '\0') {
        return false;
    }

    size_t nlen = strlen(path);
    if (nlen > 63u) {
        return false;
    }

    uint8_t payload[128];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_GET_FIL_DIR_PARAMS;
    payload[idx++] = 0x00;
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    write_be16(&payload[idx], AFP_FBIT_RSRC_FORK_LEN);
    idx += 2;
    write_be16(&payload[idx], 0x0000);
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)nlen;
    memcpy(&payload[idx], path, nlen);
    idx += nlen;

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t resp_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (resp_len < 6u) {
        return false;
    }

    uint16_t ret_fbit = read_be16(&resp[0]);
    bool is_dir = (resp[4] & 0x80u) != 0u;
    if (is_dir) {
        return false;
    }

    afp_file_entry_t entry;
    afp_parse_file_dir_body(&resp[6], resp_len - 6u, ret_fbit, false, &entry);
    return entry.rsrc_fork_len > 0u;
}

