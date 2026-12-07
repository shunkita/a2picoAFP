/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef BOOT_ATINIT_H
#define BOOT_ATINIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config_ui.h"

#define BOOT_ATINIT_MIN_EOF         0x10EU
#define BOOT_ATINIT_OFF_PATH        0x10DU
#define BOOT_ATINIT_OFF_PREFIX      0xC6U
#define BOOT_ATINIT_MAX_READ_SIZE   2048U

#define BOOT_MOUNT_STATUS_OK        0x00U
#define BOOT_MOUNT_STATUS_ATINIT_ERR 0xFEU

#define BOOT_ATINIT_ERR_MSG \
    "Your startup configuration has not been set up properly. Contact the network administrator."

typedef struct {
    char prefix_path[128];
    char startup_path[128];
    bool is_atinit;
} boot_startup_target_t;

/*
 * Parse ATINIT binary buffer using EOF-relative offsets:
 *   EOF - $10D (269): startup program path (Pascal string, non-empty)
 *   EOF - $C6  (198): initial prefix path (Pascal string, optional)
 */
bool boot_atinit_parse(const uint8_t *buf, size_t len,
                       char *out_startup_path, size_t startup_max,
                       char *out_prefix_path, size_t prefix_max);

/*
 * Extract parent directory (including trailing '/') from a ProDOS path.
 * Example: "/VOL/DIR/APP.SYSTEM" -> "/VOL/DIR/".
 */
bool boot_atinit_parent_dir(const char *startup_path, char *out_dir, size_t dir_max);

/*
 * Resolve startup target (Prefix + SYS program path) for AUTO or ATINIT mode.
 * Returns BOOT_MOUNT_STATUS_OK on success or BOOT_MOUNT_STATUS_ATINIT_ERR on error.
 */
uint8_t boot_resolve_startup_target(const char *vol_name,
                                    const config_ui_session_params_t *session,
                                    boot_startup_target_t *out_target);

#ifdef A2PICO_HOST_TEST
void boot_atinit_test_reset(void);
void boot_atinit_test_set_root_files(const afp_file_entry_t *entries, uint16_t count);
void boot_atinit_test_add_file(const char *abs_path, uint8_t file_type,
                               bool is_dir, const uint8_t *data, size_t len);
#endif

#endif /* BOOT_ATINIT_H */
