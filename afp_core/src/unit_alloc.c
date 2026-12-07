/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "unit_alloc.h"
#include <stddef.h>

/*
 * Unit Candidate Pool (exact match to real Workstation Card ROM 0x479D table LC79D):
 * 14 entries, all in DSSS0000 format (lower nibble = 0).
 */
static const uint8_t UNIT_CANDIDATE_POOL[MAX_PRODOS_DEVICES] = {
    0x70, 0xF0, 0x60, 0xE0, 0x50, 0xD0, 0x40,
    0xC0, 0x30, 0xB0, 0x20, 0xA0, 0x10, 0x90
};

/* Internal allocation bitmask: bit i corresponds to UNIT_CANDIDATE_POOL[i] */
static uint16_t s_allocated_mask = 0;

void a2pico_init_unit_pool(void)
{
    s_allocated_mask = 0;
}

static uint8_t prodos_devcnt_to_count(uint8_t devcnt)
{
    if (devcnt == PRODOS_DEVCNT_EMPTY) {
        return 0;
    }
    if (devcnt > PRODOS_DEVCNT_MAX) {
        return MAX_PRODOS_DEVICES;
    }
    return (uint8_t)(devcnt + 1);
}

unit_alloc_result_t a2pico_allocate_unit_num(const prodos_dev_info_t *host_devs)
{
    unit_alloc_result_t result;
    result.allocated_unit_num = 0;
    result.success = false;

    if (host_devs == NULL) {
        return result;
    }

    /*
     * ProDOS DEVCNT ($BF31) uses n - 1 encoding:
     * 0xFF = empty (0 devices), 0x00..0x0C = 1..13 devices, 0x0D = 14 devices (full).
     */
    if (host_devs->devcnt != PRODOS_DEVCNT_EMPTY && host_devs->devcnt >= PRODOS_DEVCNT_MAX) {
        return result;
    }

    uint8_t existing_count = prodos_devcnt_to_count(host_devs->devcnt);

    for (size_t i = 0; i < MAX_PRODOS_DEVICES; i++) {
        uint8_t candidate = UNIT_CANDIDATE_POOL[i];

        /* Check if already allocated locally by this card */
        if ((s_allocated_mask & (1U << i)) != 0) {
            continue;
        }

        /*
         * Check if candidate conflicts with any existing host device in DEVLST.
         * Real ROM L0E70 masks DEVLST entries with AND #$F0 (upper nibble DSSS only).
         */
        bool conflict = false;
        for (uint8_t j = 0; j < existing_count; j++) {
            if ((host_devs->devlst[j] & 0xF0) == candidate) {
                conflict = true;
                break;
            }
        }

        if (conflict) {
            continue;
        }

        /* Found free candidate: mark allocated and return */
        s_allocated_mask |= (1U << i);
        result.allocated_unit_num = candidate;
        result.success = true;
        return result;
    }

    /* Pool exhausted or all candidates conflict */
    return result;
}

void a2pico_release_unit_num(uint8_t unit_num)
{
    uint8_t masked = (uint8_t)(unit_num & 0xF0);
    for (size_t i = 0; i < MAX_PRODOS_DEVICES; i++) {
        if (UNIT_CANDIDATE_POOL[i] == masked) {
            s_allocated_mask &= ~(1U << i);
            break;
        }
    }
}

uint8_t a2pico_format_devlst_entry(uint8_t unit_num)
{
    /* Real ROM L3653: (unit_num & $F0) | $04 */
    return (uint8_t)((unit_num & 0xF0) | PRODOS_DEVLST_AFP_TYPE);
}

bool a2pico_devlst_add(prodos_dev_info_t *host_devs, uint8_t unit_num)
{
    if (host_devs == NULL) {
        return false;
    }

    uint8_t new_devcnt;
    if (host_devs->devcnt == PRODOS_DEVCNT_EMPTY) {
        new_devcnt = 0;
    } else if (host_devs->devcnt < PRODOS_DEVCNT_MAX) {
        new_devcnt = (uint8_t)(host_devs->devcnt + 1);
    } else {
        return false;
    }

    host_devs->devcnt = new_devcnt;
    host_devs->devlst[new_devcnt] = a2pico_format_devlst_entry(unit_num);
    return true;
}

bool a2pico_devlst_remove(prodos_dev_info_t *host_devs, uint8_t unit_num)
{
    if (host_devs == NULL || host_devs->devcnt == PRODOS_DEVCNT_EMPTY ||
        host_devs->devcnt > PRODOS_DEVCNT_MAX) {
        return false;
    }

    uint8_t target = a2pico_format_devlst_entry(unit_num);
    uint8_t count = (uint8_t)(host_devs->devcnt + 1);

    for (uint8_t i = 0; i < count; i++) {
        if (host_devs->devlst[i] == target) {
            for (uint8_t j = i; (uint8_t)(j + 1) < count; j++) {
                host_devs->devlst[j] = host_devs->devlst[j + 1];
            }
            host_devs->devlst[count - 1] = 0;
            if (host_devs->devcnt == 0) {
                host_devs->devcnt = PRODOS_DEVCNT_EMPTY;
            } else {
                host_devs->devcnt--;
            }
            return true;
        }
    }

    return false;
}
