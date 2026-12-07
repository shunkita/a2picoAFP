/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include "boot_atinit.h"
#include "dsi_afp.h"
#include "mli_internal.h"

#ifdef A2PICO_HOST_TEST
#define BOOT_MOCK_MAX_FILES 8
typedef struct {
    bool used;
    char path[128];
    uint8_t file_type;
    bool is_dir;
    uint8_t data[BOOT_ATINIT_MAX_READ_SIZE];
    size_t len;
} boot_mock_file_t;

static afp_dir_listing_t s_mock_root_listing;
static boot_mock_file_t s_mock_files[BOOT_MOCK_MAX_FILES];

static bool ci_str_eq(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
        if (ca != cb) return false;
    }
    return (*a == '\0' && *b == '\0');
}

void boot_atinit_test_reset(void) {
    memset(&s_mock_root_listing, 0, sizeof(s_mock_root_listing));
    memset(s_mock_files, 0, sizeof(s_mock_files));
}

void boot_atinit_test_set_root_files(const afp_file_entry_t *entries, uint16_t count) {
    memset(&s_mock_root_listing, 0, sizeof(s_mock_root_listing));
    if (!entries) return;
    uint16_t n = (count > AFP_MAX_DIR_ENTRIES) ? AFP_MAX_DIR_ENTRIES : count;
    s_mock_root_listing.count = n;
    for (uint16_t i = 0; i < n; i++) {
        s_mock_root_listing.entries[i] = entries[i];
    }
}

void boot_atinit_test_add_file(const char *abs_path, uint8_t file_type,
                               bool is_dir, const uint8_t *data, size_t len) {
    if (!abs_path) return;
    for (int i = 0; i < BOOT_MOCK_MAX_FILES; i++) {
        if (!s_mock_files[i].used) {
            s_mock_files[i].used = true;
            snprintf(s_mock_files[i].path, sizeof(s_mock_files[i].path), "%s", abs_path);
            s_mock_files[i].file_type = file_type;
            s_mock_files[i].is_dir = is_dir;
            size_t clen = (len > BOOT_ATINIT_MAX_READ_SIZE) ? BOOT_ATINIT_MAX_READ_SIZE : len;
            if (data && clen > 0) {
                memcpy(s_mock_files[i].data, data, clen);
            }
            s_mock_files[i].len = clen;
            return;
        }
    }
}

static const boot_mock_file_t* find_mock_file(const char *path) {
    if (!path) return NULL;
    for (int i = 0; i < BOOT_MOCK_MAX_FILES; i++) {
        if (s_mock_files[i].used && ci_str_eq(s_mock_files[i].path, path)) {
            return &s_mock_files[i];
        }
    }
    return NULL;
}
#endif

static bool ends_with_ci(const char *str, const char *suffix) {
    size_t slen = strlen(str);
    size_t xlen = strlen(suffix);
    if (slen < xlen) return false;
    const char *p = str + (slen - xlen);
    for (size_t i = 0; i < xlen; i++) {
        char ca = p[i];
        char cb = suffix[i];
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
        if (ca != cb) return false;
    }
    return true;
}

static bool copy_pstr(const uint8_t *p, size_t avail, char *out, size_t out_max) {
    if (!p || avail == 0 || !out || out_max == 0) return false;
    uint8_t plen = p[0];
    if ((size_t)plen + 1U > avail || (size_t)plen >= out_max) {
        return false;
    }
    for (uint8_t i = 0; i < plen; i++) {
        out[i] = (char)(p[1 + i] & 0x7FU);
    }
    out[plen] = '\0';
    return true;
}

bool boot_atinit_parse(const uint8_t *buf, size_t len,
                       char *out_startup_path, size_t startup_max,
                       char *out_prefix_path, size_t prefix_max) {
    if (!buf || len < BOOT_ATINIT_MIN_EOF || !out_startup_path || startup_max == 0 ||
        !out_prefix_path || prefix_max == 0) {
        return false;
    }

    size_t path_off = len - BOOT_ATINIT_OFF_PATH;
    size_t pfx_off  = len - BOOT_ATINIT_OFF_PREFIX;
    size_t tail_off = len - 0x64U;

    uint8_t path_len = buf[path_off];
    if (path_len == 0 || path_off + 1U + (size_t)path_len > pfx_off) {
        return false;
    }
    if (!copy_pstr(&buf[path_off], pfx_off - path_off, out_startup_path, startup_max)) {
        return false;
    }

    out_prefix_path[0] = '\0';
    size_t pfx_avail = (tail_off > pfx_off) ? (tail_off - pfx_off) : 0U;
    if (pfx_avail > 1U) {
        if (buf[pfx_off] != 0) {
            if (!copy_pstr(&buf[pfx_off], pfx_avail, out_prefix_path, prefix_max)) {
                out_prefix_path[0] = '\0';
            }
        } else if (pfx_avail > 2U && buf[pfx_off + 1] > 0 && buf[pfx_off + 2] == '/') {
            /* Handle 1-byte leading 0 padding before prefix length byte */
            if (!copy_pstr(&buf[pfx_off + 1], pfx_avail - 1U, out_prefix_path, prefix_max)) {
                out_prefix_path[0] = '\0';
            }
        }
    }

    return true;
}

bool boot_atinit_parent_dir(const char *startup_path, char *out_dir, size_t dir_max) {
    if (!startup_path || !out_dir || dir_max == 0) return false;
    const char *last_slash = strrchr(startup_path, '/');
    if (!last_slash || last_slash == startup_path) {
        return false;
    }
    size_t dlen = (size_t)(last_slash - startup_path) + 1U;
    if (dlen >= dir_max) return false;
    memcpy(out_dir, startup_path, dlen);
    out_dir[dlen] = '\0';
    return true;
}

static uint8_t resolve_auto_mode(const char *vol_name, boot_startup_target_t *out_target) {
    snprintf(out_target->prefix_path, sizeof(out_target->prefix_path), "/%s/", vol_name);
    out_target->is_atinit = false;

    afp_dir_listing_t listing;
    memset(&listing, 0, sizeof(listing));

#ifdef A2PICO_HOST_TEST
    listing = s_mock_root_listing;
#else
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = mli_get_afp_vol_id();
    if (client && vol_id != 0) {
        (void)afp_enumerate(client, vol_id, AFP_DIRDID_ROOT, 1, AFP_MAX_DIR_ENTRIES,
                            &listing, AFP_TCP_TIMEOUT_MS);
    }
#endif

    for (uint16_t i = 0; i < listing.count && i < AFP_MAX_DIR_ENTRIES; i++) {
        const afp_file_entry_t *e = &listing.entries[i];
        if (!e->is_directory && e->file_type == 0xFFU && ends_with_ci(e->name, ".SYSTEM")) {
            snprintf(out_target->startup_path, sizeof(out_target->startup_path),
                     "/%s/%s", vol_name, e->name);
            return BOOT_MOUNT_STATUS_OK;
        }
    }

    /* Fallback to BASIC.SYSTEM if enumeration yielded no explicit entry */
    snprintf(out_target->startup_path, sizeof(out_target->startup_path),
             "/%s/BASIC.SYSTEM", vol_name);
    return BOOT_MOUNT_STATUS_OK;
}

static uint8_t resolve_atinit_mode(const char *vol_name,
                                   const config_ui_session_params_t *session,
                                   boot_startup_target_t *out_target) {
    const char *user_dir = session->use_guest ? "<Any User>" : session->username;
    if (!user_dir || user_dir[0] == '\0') {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }

    char atinit_path[128];
    int n = snprintf(atinit_path, sizeof(atinit_path), "/%s/USERS/%s/SETUP/ATINIT",
                     vol_name, user_dir);
    if (n <= 0 || (size_t)n >= sizeof(atinit_path)) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }

    uint8_t atinit_buf[BOOT_ATINIT_MAX_READ_SIZE];
    size_t atinit_len = 0;

#ifdef A2PICO_HOST_TEST
    const boot_mock_file_t *mf = find_mock_file(atinit_path);
    if (!mf || mf->is_dir || mf->len < BOOT_ATINIT_MIN_EOF) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
    memcpy(atinit_buf, mf->data, mf->len);
    atinit_len = mf->len;
#else
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    uint16_t vol_id = mli_get_afp_vol_id();
    if (!client || vol_id == 0) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
    mli_afp_resolved_t res;
    char eff[PRODOS_MAX_PATH_LEN + 1];
    uint8_t rerr = mli_resolve_afp_target(atinit_path, false, eff, sizeof(eff), &res);
    if (rerr != 0x00 || !res.has_entry || res.is_directory ||
        res.file_size < BOOT_ATINIT_MIN_EOF || res.file_size > BOOT_ATINIT_MAX_READ_SIZE) {
        printf("[ATINIT] resolve failed path=\"%s\" err=0x%02X has=%d dir=%d size=%lu\n",
               atinit_path, (unsigned)rerr, (int)res.has_entry, (int)res.is_directory,
               (unsigned long)res.file_size);
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
    uint16_t ref = 0;
    if (!afp_open_fork_did_mode(client, vol_id, res.parent_dir_id, res.real_name,
                                AFP_ACCESS_READ, &ref, AFP_TCP_TIMEOUT_MS)) {
        printf("[ATINIT] open fork failed dir=%lu name=\"%s\" dsi=%ld\n",
               (unsigned long)res.parent_dir_id, res.real_name, (long)client->rx_dsi_error);
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
    uint32_t total = 0;
    while (total < res.file_size) {
        size_t got = 0;
        if (!afp_read(client, ref, total, res.file_size - total,
                      &atinit_buf[total], &got, AFP_TCP_TIMEOUT_MS) || got == 0) {
            printf("[ATINIT] read failed off=%lu rem=%lu dsi=%ld\n",
                   (unsigned long)total, (unsigned long)(res.file_size - total),
                   (long)client->rx_dsi_error);
            afp_close_fork(client, ref, AFP_TCP_TIMEOUT_MS);
            return BOOT_MOUNT_STATUS_ATINIT_ERR;
        }
        total += (uint32_t)got;
    }
    afp_close_fork(client, ref, AFP_TCP_TIMEOUT_MS);
    atinit_len = total;
#endif

    char startup_path[128];
    char prefix_path[128];
    if (!boot_atinit_parse(atinit_buf, atinit_len,
                           startup_path, sizeof(startup_path),
                           prefix_path, sizeof(prefix_path))) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }

    /* Verify startup path exists and has ProDOS file_type == $FF (SYS) */
#ifdef A2PICO_HOST_TEST
    const boot_mock_file_t *sf = find_mock_file(startup_path);
    if (!sf || sf->is_dir || sf->file_type != 0xFFU) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
#else
    mli_afp_resolved_t sres;
    char seff[PRODOS_MAX_PATH_LEN + 1];
    if (mli_resolve_afp_target(startup_path, false, seff, sizeof(seff), &sres) != 0x00 ||
        !sres.has_entry || sres.is_directory || sres.file_type != 0xFFU) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
#endif

    snprintf(out_target->startup_path, sizeof(out_target->startup_path), "%s", startup_path);
    if (prefix_path[0] != '\0') {
        snprintf(out_target->prefix_path, sizeof(out_target->prefix_path), "%s", prefix_path);
    } else if (!boot_atinit_parent_dir(startup_path, out_target->prefix_path,
                                       sizeof(out_target->prefix_path))) {
        snprintf(out_target->prefix_path, sizeof(out_target->prefix_path), "/%s/", vol_name);
    }
    out_target->is_atinit = true;
    return BOOT_MOUNT_STATUS_OK;
}

uint8_t boot_resolve_startup_target(const char *vol_name,
                                    const config_ui_session_params_t *session,
                                    boot_startup_target_t *out_target) {
    if (!vol_name || vol_name[0] == '\0' || !session || !out_target) {
        return BOOT_MOUNT_STATUS_ATINIT_ERR;
    }
    memset(out_target, 0, sizeof(*out_target));

    if (!session->use_atinit) {
        return resolve_auto_mode(vol_name, out_target);
    }
    return resolve_atinit_mode(vol_name, session, out_target);
}
