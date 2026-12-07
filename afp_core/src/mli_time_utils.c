/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include "board.h"
#include "mli_dispatch.h"
#include "mli_internal.h"

__attribute__((weak)) uint8_t board_slot(void) {
    return 4;
}
__attribute__((weak)) void volume_match_set_prefix_active(bool active);
__attribute__((weak)) bool volume_match_is_prefix_active(void);

/* Default volume parameters */
static char s_volume_name[16] = "A2FILES";
static uint8_t s_card_unit_num = 0x00;

/* Local ON_LINE(0) cache populated during CMD_REGISTER_UNIT */
static uint8_t s_local_online_cache[MLI_LOCAL_ONLINE_MAX_BYTES];
static uint16_t s_local_online_cache_len = 0;

void mli_set_local_online_cache(const uint8_t *data, uint16_t len) {
    if (data == NULL || len < 16) {
        s_local_online_cache_len = 0;
        return;
    }
    if (len > MLI_LOCAL_ONLINE_MAX_BYTES) {
        len = MLI_LOCAL_ONLINE_MAX_BYTES;
    }
    len = (uint16_t)(len & ~0x0Fu);
    memcpy(s_local_online_cache, data, len);
    s_local_online_cache_len = len;
}

uint16_t mli_get_local_online_cache(const uint8_t **out_data) {
    if (out_data != NULL) {
        *out_data = s_local_online_cache;
    }
    return s_local_online_cache_len;
}

static uint8_t mli_get_card_unit_num(void) {
    if (s_card_unit_num != 0) {
        return s_card_unit_num;
    }
    return (uint8_t)((board_slot() & 0x07) << 4);
}

void mli_set_volume_name(const char *name) {
    if (name != NULL) {
        strncpy(s_volume_name, name, sizeof(s_volume_name) - 1);
        s_volume_name[sizeof(s_volume_name) - 1] = '\0';
    }
}

const char *mli_get_volume_name(void) {
    return s_volume_name;
}

void mli_set_unit_num(uint8_t unit) {
    s_card_unit_num = unit;
}

uint8_t mli_get_unit_num(void) {
    return mli_get_card_unit_num();
}

/* ProDOS Current AFP Prefix State (Unified Single-Source Model) */
static char s_afp_prefix[PRODOS_MAX_PATH_LEN + 1] = "";
static bool s_afp_prefix_active = false;
static uint16_t s_afp_prefix_vol_id = 0;
static mli_prefix_sync_t s_prefix_sync = {false, 0x00, false, 0x00};

static uint8_t s_resolved_devnum = 0;

void mli_clear_resolved_devnum(void) {
    s_resolved_devnum = 0;
}

void mli_set_resolved_devnum(uint8_t unit_num) {
    s_resolved_devnum = (uint8_t)(unit_num & 0xF0u);
}

uint8_t mli_get_resolved_devnum(void) {
    return s_resolved_devnum;
}


void mli_set_prefix_vol_id(uint16_t vol_id) {
    s_afp_prefix_vol_id = vol_id;
}

uint16_t mli_get_prefix_vol_id(void) {
    return s_afp_prefix_vol_id;
}

void mli_set_prefix_str(const char *prefix) {
    if (prefix != NULL && prefix[0] != '\0') {
        strncpy(s_afp_prefix, prefix, PRODOS_MAX_PATH_LEN);
        s_afp_prefix[PRODOS_MAX_PATH_LEN] = '\0';
        s_afp_prefix_active = true;
        uint16_t resolved_vid = 0;
        if (mli_resolve_volume_for_path(s_afp_prefix, &resolved_vid, NULL, NULL, 0)) {
            s_afp_prefix_vol_id = resolved_vid;
        }
        if (volume_match_set_prefix_active != NULL) {
            volume_match_set_prefix_active(true);
        }
    } else {
        s_afp_prefix[0] = '\0';
        s_afp_prefix_active = false;
        s_afp_prefix_vol_id = 0;
        if (volume_match_set_prefix_active != NULL) {
            volume_match_set_prefix_active(false);
        }
    }
}

const char *mli_get_prefix_str(void) {
    return s_afp_prefix;
}

bool mli_is_prefix_active(void) {
    return s_afp_prefix_active;
}

void mli_set_prefix_sync_state(bool pfixptr_valid, uint8_t pfixptr_val,
                               bool devnum_valid, uint8_t devnum_val) {
    s_prefix_sync.pfixptr_valid = pfixptr_valid;
    s_prefix_sync.pfixptr_val = pfixptr_val;
    s_prefix_sync.devnum_valid = devnum_valid;
    s_prefix_sync.devnum_val = devnum_val;
}

void mli_get_prefix_sync(mli_prefix_sync_t *out_sync) {
    if (out_sync != NULL) {
        *out_sync = s_prefix_sync;
    }
}

/* ProDOS Mock/Current File Info State */
static mli_file_info_t s_current_file_info = {
    .access = 0xC3,           /* Read, Write, Rename, Destroy enabled */
    .file_type = 0x04,        /* TXT */
    .aux_type = 0x0000,
    .storage_type = 0x01,     /* Seedling */
    .blocks_used = 1,
    .mod_date = 0x5C26,       /* 2026-01-06 */
    .mod_time = 0x1400,       /* 20:00 */
    .create_date = 0x5C26,
    .create_time = 0x1400
};

void mli_set_file_info_data(const mli_file_info_t *info) {
    if (info != NULL) {
        s_current_file_info = *info;
    }
}

void mli_get_file_info_data(mli_file_info_t *info) {
    if (info != NULL) {
        *info = s_current_file_info;
    }
}

/*
 * Converts 32-bit unsigned byte count into 16-bit ProDOS 512-byte block count
 * matching Apple II Workstation Card ROM LAFC6 ($2FC6, bank1 L1734-L1775):
 *   - bytes > $01FFFE00 (65535 * 512) -> clamp to $FFFF (65535 blocks)
 *   - bytes == 0                      -> minimum 1 block ($0001)
 *   - otherwise                       -> ceil(bytes / 512)
 */
uint16_t mli_bytes_to_prodos_blocks(uint32_t bytes) {
    if (bytes > 0x01FFFE00u) {
        return 0xFFFFu;
    }
    if (bytes == 0u) {
        return 1u;
    }
    return (uint16_t)((bytes + 511u) / 512u);
}

void mli_prodos_sanitize_name(const char *src, char *dst, size_t dst_max) {
    if (dst == NULL || dst_max == 0) {
        return;
    }
    if (src == NULL || src[0] == '\0') {
        strncpy(dst, "UNTITLED", dst_max - 1);
        dst[dst_max - 1] = '\0';
        return;
    }

    size_t max_chars = (dst_max - 1 < 15) ? (dst_max - 1) : 15;
    size_t out_idx = 0;
    bool prev_dot = false;

    for (size_t i = 0; src[i] != '\0' && out_idx < max_chars; i++) {
        unsigned char c = (unsigned char)src[i];
        char up = (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : (char)c;

        if (out_idx == 0) {
            /* First character in ProDOS filename must be A-Z */
            if (up >= 'A' && up <= 'Z') {
                dst[out_idx++] = up;
                prev_dot = false;
            }
            continue;
        }

        if ((up >= 'A' && up <= 'Z') || (up >= '0' && up <= '9')) {
            dst[out_idx++] = up;
            prev_dot = false;
        } else if (!prev_dot) {
            dst[out_idx++] = '.';
            prev_dot = true;
        }
    }

    while (out_idx > 0 && dst[out_idx - 1] == '.') {
        out_idx--;
    }

    if (out_idx == 0) {
        strncpy(dst, "UNTITLED", max_chars);
        dst[max_chars] = '\0';
    } else {
        dst[out_idx] = '\0';
    }
}

static bool mli_is_leap_year(int year) {
    return (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
}

static int mli_days_in_month(int year, int month) {
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    int d = mdays[month - 1];
    if (month == 2 && mli_is_leap_year(year)) {
        d += 1;
    }
    return d;
}

static uint8_t s_tz_flag = 0x00;

void mli_set_timezone_flag(uint8_t tz_flag) {
    if ((tz_flag & 0x7Fu) <= 23u) {
        s_tz_flag = tz_flag;
    }
}

uint8_t mli_get_timezone_flag(void) {
    return s_tz_flag;
}

void mli_set_timezone_hours(int8_t hours) {
    if (hours < -12) {
        hours = -12;
    } else if (hours > 12) {
        hours = 12;
    }
    if (hours < 0) {
        s_tz_flag = (uint8_t)(0x80u | (uint8_t)(-hours));
    } else {
        s_tz_flag = (uint8_t)hours;
    }
}

int8_t mli_get_timezone_hours(void) {
    int8_t h = (int8_t)(s_tz_flag & 0x7Fu);
    return ((s_tz_flag & 0x80u) != 0u) ? (int8_t)(-h) : h;
}

static int64_t mli_tz_offset_seconds(void) {
    return (int64_t)mli_get_timezone_hours() * 3600LL;
}

bool mli_afp_to_prodos_tz(int32_t afp_sec, uint16_t *out_date, uint16_t *out_time) {
    if (out_date == NULL || out_time == NULL) {
        return false;
    }
    /* ProDOS 8 valid year range: 1940..2039 relative to 2000-01-01 00:00:00 */
    const int64_t min_sec = -21915LL * 86400LL; /* 1940-01-01 00:00:00 */
    const int64_t max_sec = (14610LL * 86400LL) - 1LL; /* 2039-12-31 23:59:59 */
    int64_t local_sec = (int64_t)afp_sec + mli_tz_offset_seconds();
    if (local_sec < min_sec || local_sec > max_sec) {
        return false;
    }

    int64_t days = local_sec / 86400LL;
    int64_t rem = local_sec % 86400LL;
    if (rem < 0) {
        rem += 86400LL;
        days -= 1;
    }

    int year = 2000;
    if (days >= 0) {
        while (true) {
            int ydays = mli_is_leap_year(year) ? 366 : 365;
            if (days < ydays) {
                break;
            }
            days -= ydays;
            year++;
        }
    } else {
        while (days < 0) {
            year--;
            int ydays = mli_is_leap_year(year) ? 366 : 365;
            days += ydays;
        }
    }

    int month = 1;
    for (int m = 1; m <= 12; m++) {
        int d_in_m = mli_days_in_month(year, m);
        if (days < d_in_m) {
            month = m;
            break;
        }
        days -= d_in_m;
    }
    int day = (int)days + 1;
    int hour = (int)(rem / 3600LL);
    int minute = (int)((rem % 3600LL) / 60LL);

    int year_part = (year >= 2000) ? (year - 2000) : (year - 1900);
    *out_date = (uint16_t)(((year_part & 0x7F) << 9) | ((month & 0x0F) << 5) | (day & 0x1F));
    *out_time = (uint16_t)(((hour & 0x1F) << 8) | (minute & 0x3F));
    return true;
}

bool mli_prodos_to_afp_tz(uint16_t pdate, uint16_t ptime, int32_t *out_afp_sec) {
    if (out_afp_sec == NULL) {
        return false;
    }
    int year_part = (int)((pdate >> 9) & 0x7Fu);
    int month = (int)((pdate >> 5) & 0x0Fu);
    int day = (int)(pdate & 0x1Fu);
    int hour = (int)((ptime >> 8) & 0x1Fu);
    int minute = (int)(ptime & 0x3Fu);

    if (year_part > 99 || month < 1 || month > 12 || hour > 23 || minute > 59) {
        return false;
    }
    int full_year = (year_part < 40) ? (2000 + year_part) : (1900 + year_part);
    int max_day = mli_days_in_month(full_year, month);
    if (day < 1 || day > max_day) {
        return false;
    }

    int64_t days = 0;
    if (full_year >= 2000) {
        for (int y = 2000; y < full_year; y++) {
            days += mli_is_leap_year(y) ? 366 : 365;
        }
    } else {
        for (int y = full_year; y < 2000; y++) {
            days -= mli_is_leap_year(y) ? 366 : 365;
        }
    }
    for (int m = 1; m < month; m++) {
        days += mli_days_in_month(full_year, m);
    }
    days += (day - 1);

    int64_t local_sec = (days * 86400LL) + ((int64_t)hour * 3600LL) + ((int64_t)minute * 60LL);
    int64_t afp_sec64 = local_sec - mli_tz_offset_seconds();
    if (afp_sec64 < (int64_t)INT32_MIN || afp_sec64 > (int64_t)INT32_MAX) {
        return false;
    }
    *out_afp_sec = (int32_t)afp_sec64;
    return true;
}

void mli_afp_time_to_prodos(uint32_t afp_sec, uint16_t *out_date, uint16_t *out_time) {
    if (out_date == NULL || out_time == NULL) {
        return;
    }
    if (afp_sec == 0) {
        *out_date = 0;
        *out_time = 0;
        return;
    }

    /* AFP 2.2 timestamp is signed 32-bit seconds since 2000-01-01 00:00:00 GMT */
    int32_t sec_signed = (int32_t)afp_sec;
    if (sec_signed < 0) {
        /* Clamp pre-2000 timestamps to 2000-01-01 00:00 */
        *out_date = (uint16_t)((0u << 9) | (1u << 5) | 1u);
        *out_time = 0;
        return;
    }

    if (!mli_afp_to_prodos_tz(sec_signed, out_date, out_time)) {
        *out_date = 0;
        *out_time = 0;
    }
}

int32_t mli_prodos_time_to_afp(uint16_t pdate, uint16_t ptime) {
    if (pdate == 0 && ptime == 0) {
        return 0;
    }

    int year_part = (int)((pdate >> 9) & 0x7Fu);
    int month = (int)((pdate >> 5) & 0x0Fu);
    int day = (int)(pdate & 0x1Fu);
    int hour = (int)((ptime >> 8) & 0x1Fu);
    int minute = (int)(ptime & 0x3Fu);

    if (month < 1 || month > 12 || day < 1 || day > 31) {
        return 0;
    }
    if (hour > 23) {
        hour = 23;
    }
    if (minute > 59) {
        minute = 59;
    }

    int full_year = (year_part < 40) ? (2000 + year_part) : (1900 + year_part);

    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int32_t days = 0;

    if (full_year >= 2000) {
        for (int y = 2000; y < full_year; y++) {
            days += mli_is_leap_year(y) ? 366 : 365;
        }
    } else {
        for (int y = full_year; y < 2000; y++) {
            days -= mli_is_leap_year(y) ? 366 : 365;
        }
    }

    for (int m = 1; m < month; m++) {
        days += mdays[m - 1];
        if (m == 2 && mli_is_leap_year(full_year)) {
            days += 1;
        }
    }
    days += (day - 1);

    int64_t total_sec = ((int64_t)days * 86400LL) + ((int64_t)hour * 3600LL) + ((int64_t)minute * 60LL) - mli_tz_offset_seconds();
    return (int32_t)total_sec;
}

