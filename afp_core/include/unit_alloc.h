/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_UNIT_ALLOC_H
#define A2PICO_UNIT_ALLOC_H

#include <stdint.h>
#include <stdbool.h>

#define MAX_PRODOS_DEVICES      14
#define PRODOS_DEVCNT_EMPTY     0xFF
#define PRODOS_DEVCNT_MAX       (MAX_PRODOS_DEVICES - 1) /* 0x0D = 13 (14 devices) */
#define PRODOS_DEVLST_AFP_TYPE  0x04
#define CMD_REGISTER_UNIT       0x01

/* ProDOS Host Device Info received from 6502 via REG_DATA_PORT */
typedef struct {
    uint8_t devcnt;                     /* $BF31: DEVCNT (n - 1; 0..13, 0xFF if empty) */
    uint8_t devlst[MAX_PRODOS_DEVICES]; /* $BF32-$BF3F: Existing DEVLST (compare & 0xF0) */
} __attribute__((packed)) prodos_dev_info_t;

/* Dynamic Unit Allocation Result */
typedef struct {
    uint8_t allocated_unit_num;         /* Assigned UnitNum (DSSS0000, e.g. 0x70, 0xF0) */
    bool    success;                    /* true if allocated, false if pool exhausted */
} unit_alloc_result_t;

/* Function Prototypes */
void a2pico_init_unit_pool(void);
unit_alloc_result_t a2pico_allocate_unit_num(const prodos_dev_info_t *host_devs);
void a2pico_release_unit_num(uint8_t unit_num);

/* ProDOS DEVLST helpers (Workstation Card ROM L3653 compatible) */
uint8_t a2pico_format_devlst_entry(uint8_t unit_num);
bool a2pico_devlst_add(prodos_dev_info_t *host_devs, uint8_t unit_num);
bool a2pico_devlst_remove(prodos_dev_info_t *host_devs, uint8_t unit_num);

#endif /* A2PICO_UNIT_ALLOC_H */
