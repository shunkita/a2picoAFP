/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "tz_nv.h"

#include <stddef.h>
#include <string.h>

#define TZ_NV_MAGIC     0x545A3031u /* "TZ01" */
#define TZ_NV_MIN_HOURS (-12)
#define TZ_NV_MAX_HOURS (12)

typedef struct {
    uint32_t magic;
    int8_t tz_hours;
    uint8_t reserved[3];
    uint32_t checksum;
} tz_nv_record_t;

static uint32_t tz_nv_calc_checksum(uint32_t magic, int8_t hours) {
    return magic ^ (uint32_t)(uint8_t)hours;
}

static bool tz_nv_is_valid_hours(int8_t hours) {
    return (hours >= TZ_NV_MIN_HOURS && hours <= TZ_NV_MAX_HOURS);
}

#ifdef A2PICO_HOST_TEST

static bool s_host_has_record = false;
static int8_t s_host_tz_hours = 0;

bool tz_nv_load(int8_t *out_hours) {
    if (out_hours == NULL) {
        return false;
    }
    if (!s_host_has_record || !tz_nv_is_valid_hours(s_host_tz_hours)) {
        *out_hours = 0;
        return false;
    }
    *out_hours = s_host_tz_hours;
    return true;
}

bool tz_nv_save(int8_t hours) {
    if (!tz_nv_is_valid_hours(hours)) {
        return false;
    }
    s_host_tz_hours = hours;
    s_host_has_record = true;
    return true;
}

#else /* Pico firmware */

#include <a2pico.h>
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

_Static_assert(sizeof(tz_nv_record_t) <= FLASH_PAGE_SIZE, "tz_nv_record_t exceeds FLASH_PAGE_SIZE");

static uint32_t tz_nv_flash_offset(void) {
    /*
     * a2pico_flashsize() returns FLASH_OFFSET where Oliver Schmidt's Wi-Fi
     * credentials sector begins (already accounting for RP2350-A2 reserved
     * sector when applicable). Place our 4KB sector immediately before it.
     */
    uint32_t wifi_offset = a2pico_flashsize();
    if (wifi_offset < FLASH_SECTOR_SIZE) {
        return 0;
    }
    return wifi_offset - FLASH_SECTOR_SIZE;
}

static void __no_inline_not_in_flash_func(tz_nv_flash_write_page)(uint32_t offset, const uint8_t *page_buf) {
    uint32_t irq_state = save_and_disable_interrupts();
    flash_range_erase(offset, FLASH_SECTOR_SIZE);
    flash_range_program(offset, page_buf, FLASH_PAGE_SIZE);
    restore_interrupts(irq_state);
}

bool tz_nv_load(int8_t *out_hours) {
    if (out_hours == NULL) {
        return false;
    }
    uint32_t offset = tz_nv_flash_offset();
    if (offset == 0) {
        *out_hours = 0;
        return false;
    }

    const tz_nv_record_t *rec = (const tz_nv_record_t *)(XIP_BASE + offset);
    if (rec->magic != TZ_NV_MAGIC ||
        !tz_nv_is_valid_hours(rec->tz_hours) ||
        rec->checksum != tz_nv_calc_checksum(rec->magic, rec->tz_hours)) {
        *out_hours = 0;
        return false;
    }

    *out_hours = rec->tz_hours;
    return true;
}

bool tz_nv_save(int8_t hours) {
    if (!tz_nv_is_valid_hours(hours)) {
        return false;
    }

    int8_t current = 0;
    if (tz_nv_load(&current) && current == hours) {
        return true;
    }

    uint32_t offset = tz_nv_flash_offset();
    if (offset == 0) {
        return false;
    }

    uint8_t page_buf[FLASH_PAGE_SIZE];
    memset(page_buf, 0xFF, sizeof(page_buf));

    tz_nv_record_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.magic = TZ_NV_MAGIC;
    rec.tz_hours = hours;
    rec.checksum = tz_nv_calc_checksum(rec.magic, rec.tz_hours);
    memcpy(page_buf, &rec, sizeof(rec));

    tz_nv_flash_write_page(offset, page_buf);
    return true;
}

#endif /* A2PICO_HOST_TEST */
