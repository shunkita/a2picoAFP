/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef TZ_NV_H
#define TZ_NV_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Load saved timezone offset (hours from UTC, -12..+12) from Flash.
 *
 * Reads the dedicated 4KB Flash sector immediately preceding Oliver Schmidt's
 * Wi-Fi credentials sector (`a2pico_flashsize() - FLASH_SECTOR_SIZE`), so
 * Wi-Fi credentials are never touched.
 *
 * @param out_hours Output timezone offset in hours (-12..+12). Set to 0 if
 *                  no valid record exists.
 * @return true if a valid saved record was found, false otherwise.
 */
bool tz_nv_load(int8_t *out_hours);

/**
 * @brief Save timezone offset (hours from UTC, -12..+12) to Flash.
 *
 * Skips Flash erase/program if the same value is already stored.
 * Never modifies Oliver Schmidt's Wi-Fi credentials sector.
 *
 * @param hours Timezone offset in hours (-12..+12).
 * @return true on success, false if out of range or Flash write failed.
 */
bool tz_nv_save(int8_t hours);

#endif /* TZ_NV_H */
