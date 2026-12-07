/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "mli_internal.h"
#include "dsi_afp.h"
#include <stdlib.h>
#include <string.h>

static bool mli_is_hidden_entry(const afp_file_entry_t *e) {
    if (e->name[0] == '\0' || e->name[0] == '.') {
        return true; /* Skip dot-prefixed hidden entries (.AppleDouble, .DS_Store, etc.) */
    }
    if (e->is_invisible || (e->attributes & AFP_ATTR_INVISIBLE) != 0) {
        return true; /* Skip AFP Invisible attribute (0x0001) or FinderInfo kIsInvisible (0x4000) */
    }
    return false;
}

static void mli_write_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void mli_write_le24(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
}

/*
 * Builds the 39-byte ($27) ProDOS Directory Header (Block 0 Entry 0 at +$04..+$2A)
 * uniformly for both volume root ($F0 | len) and subdirectory ($E0 | len).
 */
static void mli_build_dir_header(uint8_t *hdr, const char *dir_name,
                                 bool is_vol_root, uint16_t file_count,
                                 uint16_t total_blocks) {
    memset(hdr, 0x00, 39u);

    char san_dir[16];
    mli_prodos_sanitize_name(dir_name, san_dir, sizeof(san_dir));
    uint8_t dir_nlen = (uint8_t)strlen(san_dir);

    hdr[0x00] = (uint8_t)((is_vol_root ? 0xF0u : 0xE0u) | (dir_nlen & 0x0Fu));
    memcpy(&hdr[0x01], san_dir, dir_nlen);
    hdr[0x1E] = 0xC3u; /* access */
    hdr[0x1F] = 0x27u; /* entry_length = 39 */
    hdr[0x20] = 0x0Du; /* entries_per_block = 13 */
    mli_write_le16(&hdr[0x21], file_count);
    if (is_vol_root) {
        mli_write_le16(&hdr[0x23], 0x0006u);      /* bit_map_pointer */
        mli_write_le16(&hdr[0x25], total_blocks); /* total_blocks */
    } else {
        mli_write_le16(&hdr[0x23], 0x0002u); /* parent_pointer */
        hdr[0x25] = 0x01u;                   /* parent_entry_number */
        hdr[0x26] = 0x27u;                   /* parent_entry_length */
    }
}

bool mli_build_prodos_dir_blocks(void *client_ptr, uint16_t vol_id, uint32_t dir_id,
                                 const char *dir_name, bool is_vol_root,
                                 uint8_t **out_buf, uint32_t *out_size) {
    afp_client_t *client = (afp_client_t *)client_ptr;
    uint32_t num_blocks = 1u;
    uint8_t *buf = (uint8_t *)calloc(1u, 512u);
    if (buf == NULL) {
        return false;
    }

    uint16_t total_blocks = 0xFFFFu;
    if (is_vol_root && client != NULL && vol_id != 0u) {
        uint32_t bytes_total = 0u;
        if (afp_get_vol_parms(client, vol_id, AFP_VOLBIT_BTOTAL,
                              NULL, &bytes_total, AFP_TCP_TIMEOUT_MS)) {
            total_blocks = mli_bytes_to_prodos_blocks(bytes_total);
        }
    }

    /* Block 0 Entry 0: Unified 39-byte Directory Header (+$04..+$2A) */
    mli_build_dir_header(&buf[4], dir_name, is_vol_root, 0u, total_blocks);

    uint16_t slot_idx = 1u; /* Entry 0 on block 0 is header */
    uint16_t active_count = 0u;
    afp_dir_listing_t *listing = (afp_dir_listing_t *)malloc(sizeof(afp_dir_listing_t));
    if (listing == NULL) {
        free(buf);
        return false;
    }
    uint16_t start_idx = 1u;
    const uint16_t page_size = AFP_MAX_DIR_ENTRIES;

    while (true) {
        if (!afp_enumerate(client, vol_id, dir_id, start_idx, page_size, listing, AFP_TCP_TIMEOUT_MS)) {
            free(listing);
            free(buf);
            return false;
        }
        if (listing->count == 0u) {
            break;
        }

        for (uint16_t i = 0u; i < listing->count; i++) {
            const afp_file_entry_t *e = &listing->entries[i];
            if (mli_is_hidden_entry(e)) {
                continue;
            }

            if (slot_idx >= 13u) {
                if (num_blocks >= 65533u) {
                    break; /* ProDOS 16-bit block chain safety limit */
                }
                uint8_t *new_buf = (uint8_t *)realloc(buf, (size_t)(num_blocks + 1u) * 512u);
                if (new_buf == NULL) {
                    free(listing);
                    free(buf);
                    return false;
                }
                buf = new_buf;
                memset(&buf[num_blocks * 512u], 0, 512u);

                /* Link previous block -> new block (2-based ProDOS block numbering) */
                uint16_t prev_blk_no = (uint16_t)(num_blocks + 1u);
                uint16_t new_blk_no = (uint16_t)(num_blocks + 2u);
                mli_write_le16(&buf[(num_blocks - 1u) * 512u + 2u], new_blk_no);
                mli_write_le16(&buf[num_blocks * 512u + 0u], prev_blk_no);
                mli_write_le16(&buf[num_blocks * 512u + 2u], 0u);

                num_blocks++;
                slot_idx = 0u;
            }

            uint8_t *blk = &buf[(num_blocks - 1u) * 512u];
            uint8_t *ent = &blk[4u + (size_t)slot_idx * 39u];

            char san_name[16];
            mli_prodos_sanitize_name(e->name, san_name, sizeof(san_name));
            uint8_t nlen = (uint8_t)strlen(san_name);

            uint8_t st;
            uint16_t blks_used;
            uint32_t eof_val;
            uint8_t ftype;
            uint16_t aux_val;

            if (e->is_directory) {
                st = 0x0Du;
                blks_used = 1u;
                eof_val = 512u;
                ftype = 0x0Fu;
                aux_val = 0x0000u;
            } else {
                if (e->file_size <= 512u) {
                    st = 0x01u;
                } else if (e->file_size <= 131072u) {
                    st = 0x02u;
                } else {
                    st = 0x03u;
                }
                blks_used = mli_bytes_to_prodos_blocks(e->file_size);
                eof_val = e->file_size & 0xFFFFFFu;
                ftype = e->file_type;
                aux_val = e->aux_type;
            }

            uint16_t cdate = 0, ctime = 0, mdate = 0, mtime = 0;
            mli_afp_time_to_prodos(e->create_date, &cdate, &ctime);
            mli_afp_time_to_prodos(e->mod_date, &mdate, &mtime);

            ent[0x00] = (uint8_t)((st << 4) | (nlen & 0x0Fu));
            memcpy(&ent[0x01], san_name, nlen);
            ent[0x10] = ftype;
            mli_write_le16(&ent[0x11], (uint16_t)(active_count + 10u)); /* key_pointer */
            mli_write_le16(&ent[0x13], blks_used);
            mli_write_le24(&ent[0x15], eof_val);
            mli_write_le16(&ent[0x18], cdate);
            mli_write_le16(&ent[0x1A], ctime);
            ent[0x1C] = 0x00u;
            ent[0x1D] = 0x00u;
            ent[0x1E] = 0xC3u;
            mli_write_le16(&ent[0x1F], aux_val);
            mli_write_le16(&ent[0x21], mdate);
            mli_write_le16(&ent[0x23], mtime);
            mli_write_le16(&ent[0x25], 0x0002u); /* header_pointer */

            slot_idx++;
            active_count++;
        }

        if (listing->count < page_size) {
            break;
        }
        start_idx = (uint16_t)(start_idx + listing->count);
    }

    free(listing);
    mli_write_le16(&buf[4u + 0x21u], active_count); /* file_count */
    *out_buf = buf;
    *out_size = num_blocks * 512u;
    return true;
}
