/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include "board.h"
#include "dsi_afp.h"
#include "mli_dispatch.h"
#include "mli_internal.h"

/* Active AFP Session binding */
static afp_client_t      *s_afp_client = NULL;
static uint16_t           s_afp_vol_id = 0;
static mli_reconnect_cb_t s_reconnect_cb = NULL;

void mli_set_afp_client(void *client, uint16_t vol_id) {
    s_afp_client = (afp_client_t *)client;
    s_afp_vol_id = vol_id;
}

void *mli_get_afp_client(void) {
    return s_afp_client;
}

uint16_t mli_get_afp_vol_id(void) {
    return s_afp_vol_id;
}

void mli_set_reconnect_callback(mli_reconnect_cb_t cb) {
    s_reconnect_cb = cb;
}

bool mli_ensure_afp_connected(void) {
    if (s_afp_client == NULL) {
        return false;
    }
    if (s_afp_client->connected) {
        return true;
    }
    if (s_reconnect_cb != NULL) {
        return s_reconnect_cb();
    }
    return false;
}

/* Weak fallback stub for standalone unit tests compiled without dsi_afp.c */
__attribute__((weak)) bool afp_create_file(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                           const char *path, uint8_t file_type, uint16_t aux_type,
                                           uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)path; (void)file_type; (void)aux_type; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_get_file_dir_parms(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                                  const char *name, afp_file_entry_t *out_entry,
                                                  uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)name; (void)out_entry; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_resolve_path(afp_client_t *client, uint16_t vol_id, const char *vol_name,
                                            const char *prodos_path, uint32_t *out_parent_dir_id,
                                            char *out_leaf_name, size_t leaf_max,
                                            bool *out_is_vol_root, bool *out_parent_missing,
                                            uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)vol_name; (void)prodos_path; (void)out_parent_dir_id;
    (void)out_leaf_name; (void)leaf_max; (void)out_is_vol_root; (void)out_parent_missing; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_get_dir_id(afp_client_t *client, uint16_t vol_id, uint32_t parent_dir_id,
                                          const char *dir_name, uint32_t *out_dir_id, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)parent_dir_id; (void)dir_name; (void)out_dir_id; (void)timeout_ms;
    return false;
}

__attribute__((weak)) bool afp_enumerate(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                                         uint16_t start_index, uint16_t max_entries,
                                         afp_dir_listing_t *listing, uint32_t timeout_ms) {
    (void)client; (void)vol_id; (void)dir_id; (void)start_index; (void)max_entries; (void)listing; (void)timeout_ms;
    return false;
}

/* Weak fallback stub for standalone unit tests compiled without board.c */
__attribute__((weak)) uint8_t board_slot(void) {
    return 4; /* Default to Slot 4 in standalone unit tests */
}

/* Optional weak bindings to volume_match.c for multi-volume ON_LINE and prefix state */
__attribute__((weak)) size_t volume_match_get_count(void);
__attribute__((weak)) int volume_match_get_entry(
    size_t index,
    uint8_t *out_unit_num,
    uint16_t *out_afp_vol_id,
    char *out_vol_name,
    size_t max_name
);
__attribute__((weak)) void volume_match_set_prefix_active(bool active);
__attribute__((weak)) bool volume_match_is_prefix_active(void);


bool mli_resolve_volume_for_path(const char *eff_path, uint16_t *out_vol_id,
                                 uint8_t *out_unit_num, char *out_vol_name,
                                 size_t max_name) {
    if (eff_path == NULL || eff_path[0] != '/') {
        return false;
    }
    const char *p = &eff_path[1];
    size_t vlen = 0;
    while (p[vlen] != '\0' && p[vlen] != '/') {
        vlen++;
    }
    if (vlen == 0 || vlen > 15) {
        return false;
    }

    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0) {
        size_t cnt = volume_match_get_count();
        for (size_t i = 0; i < cnt; i++) {
            uint8_t u = 0;
            uint16_t vid = 0;
            char vname[16];
            if (volume_match_get_entry(i, &u, &vid, vname, sizeof(vname)) == 0) {
                if (strlen(vname) == vlen && strncasecmp(p, vname, vlen) == 0) {
                    if (out_vol_id != NULL) *out_vol_id = vid;
                    if (out_unit_num != NULL) *out_unit_num = u;
                    if (out_vol_name != NULL && max_name > 0) {
                        strncpy(out_vol_name, vname, max_name - 1);
                        out_vol_name[max_name - 1] = '\0';
                    }
                    mli_set_resolved_devnum(u);
                    return true;
                }
            }
        }
        return false;
    }

    const char *def_vol = mli_get_volume_name();
    if (def_vol != NULL && def_vol[0] != '\0' &&
        strlen(def_vol) == vlen && strncasecmp(p, def_vol, vlen) == 0) {
        if (out_vol_id != NULL) *out_vol_id = mli_get_afp_vol_id();
        if (out_unit_num != NULL) *out_unit_num = mli_get_unit_num();
        if (out_vol_name != NULL && max_name > 0) {
            strncpy(out_vol_name, def_vol, max_name - 1);
            out_vol_name[max_name - 1] = '\0';
        }
        mli_set_resolved_devnum(mli_get_unit_num());
        return true;
    }
    return false;
}


bool mli_resolve_afp_entry_with_fallback(void *client_ptr, uint16_t vol_id,
                                         uint32_t parent_dir_id, const char *leaf_name,
                                         void *out_entry_ptr, char *out_real_name,
                                         size_t real_name_max) {
    afp_client_t *client = (afp_client_t *)client_ptr;
    afp_file_entry_t *out_entry = (afp_file_entry_t *)out_entry_ptr;
    if (client == NULL || vol_id == 0 || leaf_name == NULL || leaf_name[0] == '\0' || out_entry == NULL) {
        return false;
    }

    if (afp_get_file_dir_parms(client, vol_id, parent_dir_id, leaf_name, out_entry, AFP_TCP_TIMEOUT_MS)) {
        if (out_real_name != NULL && real_name_max > 0) {
            const char *src_name = (out_entry->name[0] != '\0') ? out_entry->name : leaf_name;
            strncpy(out_real_name, src_name, real_name_max - 1);
            out_real_name[real_name_max - 1] = '\0';
        }
        return true;
    }

    /* Fallback: enumerate parent directory and compare sanitized ProDOS names */
    char target_san[16];
    mli_prodos_sanitize_name(leaf_name, target_san, sizeof(target_san));

    afp_dir_listing_t listing;
    uint16_t start_idx = 1;
    const uint16_t page_size = AFP_MAX_DIR_ENTRIES;

    while (true) {
        if (!afp_enumerate(client, vol_id, parent_dir_id, start_idx, page_size, &listing, AFP_TCP_TIMEOUT_MS)) {
            break;
        }
        if (listing.count == 0) {
            break;
        }
        for (uint16_t i = 0; i < listing.count; i++) {
            const afp_file_entry_t *e = &listing.entries[i];
            if (e->name[0] == '\0' || e->name[0] == '.') {
                continue;
            }
            char entry_san[16];
            mli_prodos_sanitize_name(e->name, entry_san, sizeof(entry_san));
            if (strcasecmp(e->name, leaf_name) == 0 || strcasecmp(entry_san, target_san) == 0 ||
                strcasecmp(entry_san, leaf_name) == 0) {
                *out_entry = *e;
                if (out_real_name != NULL && real_name_max > 0) {
                    strncpy(out_real_name, e->name, real_name_max - 1);
                    out_real_name[real_name_max - 1] = '\0';
                }
                return true;
            }
        }
        if (listing.count < page_size) {
            break;
        }
        start_idx = (uint16_t)(start_idx + listing.count);
    }

    return false;
}

/* Common Pascal string pathname validator from byte stream */
uint8_t mli_parse_pascal_pathname(const uint8_t *src, size_t src_len, char *out_buf, uint8_t *out_len) {
    if (src == NULL || out_buf == NULL || out_len == NULL || src_len == 0) {
        return MLI_ERR_BAD_PATH;
    }

    uint8_t len = src[0];
    if (len > PRODOS_MAX_PATH_LEN) {
        return MLI_ERR_BAD_PATH_LEN; /* 0x4D */
    }

    if (src_len < (size_t)(len + 1)) {
        return MLI_ERR_BAD_PATH;
    }

    if (len == 0) {
        out_buf[0] = '\0';
        *out_len = 0;
        return MLI_ERR_OK;
    }

    for (uint8_t i = 0; i < len; i++) {
        out_buf[i] = (char)(src[1u + i] & 0x7Fu);
    }
    out_buf[len] = '\0';
    *out_len = len;

    /* Basic ProDOS syntax check: must start with slash or letter */
    char first = out_buf[0];
    bool valid_first = (first == '/') ||
                       (first >= 'A' && first <= 'Z') ||
                       (first >= 'a' && first <= 'z');
    if (!valid_first) {
        return MLI_ERR_BAD_PATH;
    }

    return MLI_ERR_OK;
}

uint8_t mli_resolve_effective_path(const char *raw_path, char *out_path, size_t out_max) {
    if (raw_path == NULL || out_path == NULL || out_max == 0) {
        return MLI_ERR_BAD_PATH;
    }

    size_t raw_len = strlen(raw_path);
    if (raw_path[0] == '/') {
        if (raw_len > PRODOS_MAX_PATH_LEN || raw_len >= out_max) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        memcpy(out_path, raw_path, raw_len + 1);
        return MLI_ERR_OK;
    }

    bool prefix_active = mli_is_prefix_active();
    const char *prefix = mli_get_prefix_str();
    if (prefix_active && prefix != NULL && prefix[0] != '\0') {
        size_t plen = strlen(prefix);
        bool need_slash = (prefix[plen - 1] != '/');
        size_t total_len = plen + (need_slash ? 1u : 0u) + raw_len;
        if (total_len > PRODOS_MAX_PATH_LEN || total_len >= out_max) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        memcpy(out_path, prefix, plen);
        size_t pos = plen;
        if (need_slash) {
            out_path[pos++] = '/';
        }
        memcpy(&out_path[pos], raw_path, raw_len + 1);
        return MLI_ERR_OK;
    }

    if (raw_len > PRODOS_MAX_PATH_LEN || raw_len >= out_max) {
        return MLI_ERR_BAD_PATH_LEN;
    }
    memcpy(out_path, raw_path, raw_len + 1);
    return MLI_ERR_OK;
}

static bool mli_fallback_walk_path(afp_client_t *client, uint16_t vol_id, const char *vol_name,
                                   const char *eff_path, uint32_t *out_parent_did,
                                   char *out_leaf, size_t leaf_max, bool *out_is_vol_root) {
    if (client == NULL || vol_id == 0 || eff_path == NULL || eff_path[0] == '\0') {
        return false;
    }
    const char *p = eff_path;
    if (*p == '/') {
        p++;
    }
    if (vol_name != NULL && vol_name[0] != '\0') {
        size_t vlen = strlen(vol_name);
        if (strlen(p) >= vlen && strncasecmp(p, vol_name, vlen) == 0 &&
            (p[vlen] == '\0' || p[vlen] == '/')) {
            p += vlen;
            if (*p == '/') {
                p++;
            }
        }
    }
    size_t rem_len = strlen(p);
    while (rem_len > 0 && p[rem_len - 1] == '/') {
        rem_len--;
    }
    if (rem_len == 0) {
        *out_parent_did = AFP_DIRDID_ROOT;
        *out_is_vol_root = true;
        return true;
    }

    uint32_t cur_did = AFP_DIRDID_ROOT;
    size_t seg_start = 0;
    for (size_t i = 0; i <= rem_len; i++) {
        bool at_end = (i == rem_len);
        if (at_end || p[i] == '/') {
            size_t seg_len = i - seg_start;
            if (seg_len == 0 || seg_len >= 64u) {
                return false;
            }
            if (at_end) {
                size_t copy_len = (seg_len < leaf_max - 1u) ? seg_len : (leaf_max - 1u);
                memcpy(out_leaf, &p[seg_start], copy_len);
                out_leaf[copy_len] = '\0';
                *out_parent_did = cur_did;
                *out_is_vol_root = false;
                return true;
            }
            char seg_name[64];
            memcpy(seg_name, &p[seg_start], seg_len);
            seg_name[seg_len] = '\0';
            afp_file_entry_t seg_entry;
            char seg_real[64];
            if (!mli_resolve_afp_entry_with_fallback(client, vol_id, cur_did, seg_name,
                                                     &seg_entry, seg_real, sizeof(seg_real)) ||
                !seg_entry.is_directory) {
                return false;
            }
            uint32_t next_did = seg_entry.node_id;
            if (next_did == 0u) {
                if (!afp_get_dir_id(client, vol_id, cur_did, seg_real, &next_did, AFP_TCP_TIMEOUT_MS) ||
                    next_did == 0u) {
                    return false;
                }
            }
            cur_did = next_did;
            seg_start = i + 1u;
        }
    }
    return false;
}

uint8_t mli_resolve_afp_target(const char *raw_path, bool require_dir,
                               char *out_effective_path, size_t effective_max,
                               mli_afp_resolved_t *out_resolved) {
    char eff[PRODOS_MAX_PATH_LEN + 1];
    uint8_t err = mli_resolve_effective_path(raw_path, eff, sizeof(eff));
    if (err != MLI_ERR_OK) {
        return err;
    }

    if (out_effective_path != NULL && effective_max > 0) {
        size_t elen = strlen(eff);
        if (elen >= effective_max) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        memcpy(out_effective_path, eff, elen + 1);
    }

    mli_afp_resolved_t res;
    memset(&res, 0, sizeof(res));
    res.parent_dir_id = AFP_DIRDID_ROOT;

    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = 0;
    uint8_t unit_num = 0;
    char vol_name[16];
    memset(vol_name, 0, sizeof(vol_name));

    bool vol_found = mli_resolve_volume_for_path(eff, &vol_id, &unit_num, vol_name, sizeof(vol_name));
    if (vol_found) {
        res.vol_id = vol_id;
        res.unit_num = unit_num;
        memcpy(res.vol_name, vol_name, sizeof(res.vol_name));
    }

    if (client == NULL) {
        if (out_resolved != NULL) {
            *out_resolved = res;
        }
        return MLI_ERR_OK;
    }

    if (!vol_found) {
        return MLI_ERR_VOL_NOT_FOUND;
    }
    if (vol_id == 0) {
        if (out_resolved != NULL) {
            *out_resolved = res;
        }
        return MLI_ERR_OK;
    }

    bool parent_missing = false;
    bool resolved_ok = afp_resolve_path(client, vol_id, vol_name, eff,
                                        &res.parent_dir_id, res.leaf_name, sizeof(res.leaf_name),
                                        &res.is_vol_root, &parent_missing, AFP_TCP_TIMEOUT_MS);
    if (!resolved_ok && parent_missing) {
        resolved_ok = mli_fallback_walk_path(client, vol_id, vol_name, eff,
                                             &res.parent_dir_id, res.leaf_name, sizeof(res.leaf_name),
                                             &res.is_vol_root);
    }
    if (!resolved_ok) {
        return (require_dir || parent_missing) ? MLI_ERR_PATH_NOT_FOUND : MLI_ERR_FILE_NOT_FOUND;
    }

    if (res.is_vol_root) {
        res.is_directory = true;
        if (out_resolved != NULL) {
            *out_resolved = res;
        }
        return MLI_ERR_OK;
    }

    afp_file_entry_t entry;
    if (!mli_resolve_afp_entry_with_fallback(client, vol_id, res.parent_dir_id,
                                             res.leaf_name, &entry, res.real_name, sizeof(res.real_name))) {
        return require_dir ? MLI_ERR_PATH_NOT_FOUND : MLI_ERR_FILE_NOT_FOUND;
    }

    if (require_dir && !entry.is_directory) {
        return MLI_ERR_PATH_NOT_FOUND;
    }

    res.has_entry = true;
    res.is_directory = entry.is_directory;
    res.node_id = entry.node_id;
    res.file_size = entry.file_size;
    res.file_type = entry.file_type;
    res.aux_type = entry.aux_type;
    res.create_date = entry.create_date;
    res.mod_date = entry.mod_date;

    if (out_resolved != NULL) {
        *out_resolved = res;
    }
    return MLI_ERR_OK;
}

uint8_t mli_resolve_parent_and_leaf(const char *raw_path,
                                    char *out_effective_path, size_t effective_max,
                                    uint32_t *out_parent_dir_id,
                                    char *out_leaf_name, size_t leaf_max) {
    char eff[PRODOS_MAX_PATH_LEN + 1];
    uint8_t err = mli_resolve_effective_path(raw_path, eff, sizeof(eff));
    if (err != MLI_ERR_OK) {
        return err;
    }

    if (out_effective_path != NULL && effective_max > 0) {
        size_t elen = strlen(eff);
        if (elen >= effective_max) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        memcpy(out_effective_path, eff, elen + 1);
    }

    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    if (client == NULL) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }

    uint16_t vol_id = 0;
    char vol_name[16];
    memset(vol_name, 0, sizeof(vol_name));
    if (!mli_resolve_volume_for_path(eff, &vol_id, NULL, vol_name, sizeof(vol_name))) {
        return MLI_ERR_VOL_NOT_FOUND;
    }
    if (vol_id == 0) {
        return MLI_ERR_DEV_NOT_CONNECTED;
    }

    uint32_t parent_dir_id = AFP_DIRDID_ROOT;
    char leaf_buf[64];
    memset(leaf_buf, 0, sizeof(leaf_buf));
    bool is_vol_root = false;
    bool parent_missing = false;

    bool resolved_ok = afp_resolve_path(client, vol_id, vol_name, eff,
                                        &parent_dir_id, leaf_buf, sizeof(leaf_buf),
                                        &is_vol_root, &parent_missing, AFP_TCP_TIMEOUT_MS);
    if (!resolved_ok && parent_missing) {
        resolved_ok = mli_fallback_walk_path(client, vol_id, vol_name, eff,
                                             &parent_dir_id, leaf_buf, sizeof(leaf_buf),
                                             &is_vol_root);
    }
    if (!resolved_ok) {
        return MLI_ERR_PATH_NOT_FOUND;
    }
    if (is_vol_root || leaf_buf[0] == '\0') {
        return MLI_ERR_BAD_PATH;
    }

    if (out_parent_dir_id != NULL) {
        *out_parent_dir_id = parent_dir_id;
    }
    if (out_leaf_name != NULL && leaf_max > 0) {
        size_t llen = strlen(leaf_buf);
        if (llen >= leaf_max) {
            return MLI_ERR_BAD_PATH_LEN;
        }
        memcpy(out_leaf_name, leaf_buf, llen + 1);
    }
    return MLI_ERR_OK;
}
