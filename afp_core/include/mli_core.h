/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef MLI_CORE_H
#define MLI_CORE_H

#include <stdint.h>
#include <stdbool.h>

void mli_core_init(void);
void mli_core_process_fifo(void);
void mli_set_timezone_hours(int8_t hours);
int8_t mli_get_timezone_hours(void);
void mli_core_set_mounted_volumes(const uint16_t *vol_ids, const char *const *vol_names, uint8_t count);
uint8_t mli_core_handle_register_unit(const uint8_t *req_buf, uint16_t req_len);
uint8_t mli_core_handle_register_unit_multi(const uint8_t *req_buf, uint16_t req_len,
                                            uint8_t *out_units, uint8_t max_units);
uint16_t mli_core_boot_prodos_chunk(const uint8_t *req_buf, uint16_t req_len);
bool afp_boot_connect_and_mount(void);

#endif /* MLI_CORE_H */

