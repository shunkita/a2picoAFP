/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <ctype.h>
#include <string.h>

#include "mdns_afp.h"

static bool compat_ascii_iequals(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

bool mdns_afp_is_server_compatible_ex(const afp_server_info_t *info,
                                      bool allow_v20) {
    if (!info) {
        return false;
    }

    bool has_afp2x = false;
    for (uint8_t i = 0; i < info->num_versions && i < 8; i++) {
        if (strcmp(info->versions[i], "AFP2.2") == 0 ||
            strcmp(info->versions[i], "AFPVersion 2.1") == 0 ||
            (allow_v20 && strcmp(info->versions[i], "AFPVersion 2.0") == 0)) {
            has_afp2x = true;
            break;
        }
    }

    if (!has_afp2x) {
        return false;
    }

    return mdns_afp_supports_guest(info) || mdns_afp_supports_cleartxt(info);
}

bool mdns_afp_is_server_compatible(const afp_server_info_t *info) {
    return mdns_afp_is_server_compatible_ex(info, false);
}

bool mdns_afp_supports_guest(const afp_server_info_t *info) {
    if (!info) {
        return false;
    }
    for (uint8_t i = 0; i < info->num_uams && i < 8; i++) {
        if (compat_ascii_iequals(info->uams[i], AFP_UAM_NO_USER_AUTHENT)) {
            return true;
        }
    }
    return false;
}

bool mdns_afp_supports_cleartxt(const afp_server_info_t *info) {
    if (!info) {
        return false;
    }
    for (uint8_t i = 0; i < info->num_uams && i < 8; i++) {
        if (compat_ascii_iequals(info->uams[i], AFP_UAM_CLEARTEXT)) {
            return true;
        }
    }
    return false;
}
