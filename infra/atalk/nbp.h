/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_NBP_H
#define A2PICO_NBP_H

#include <stdbool.h>
#include <stdint.h>

#define NBP_FUNC_BRRQ       1U
#define NBP_FUNC_LKUP       2U
#define NBP_FUNC_LKUP_REPLY 3U
#define NBP_FUNC_FWDREQ     4U

#define NBP_MAX_RESULTS     16
#define NBP_NAME_MAX        32

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t net;
    uint8_t  node;
    uint8_t  sock;
    uint8_t  enumerator;
    char     object[NBP_NAME_MAX + 1];
    char     type[NBP_NAME_MAX + 1];
    char     zone[NBP_NAME_MAX + 1];
} nbp_server_entry_t;

void nbp_init(void);
bool nbp_register_name(const char *object, const char *type, const char *zone,
                       uint8_t sock);
bool nbp_start_lookup(const char *object, const char *type, const char *zone);
void nbp_cancel_lookup(void);
bool nbp_has_matching_reg_zone(const char *zone);
void nbp_poll(uint32_t now_ms);

bool nbp_is_busy(void);
int  nbp_get_result_count(void);
const nbp_server_entry_t *nbp_get_result(int index);
int  nbp_get_results(nbp_server_entry_t *out_entries, int max_entries);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_NBP_H */
