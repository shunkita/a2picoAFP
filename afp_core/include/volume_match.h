/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_VOLUME_MATCH_H
#define A2PICO_VOLUME_MATCH_H

#include "mli_rpc_defs.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define MAX_VOLUME_NAME_LEN    15
#define MAX_VOLUMES            14

/* Volume Match Decision Result */
typedef enum {
    VOL_MATCH_HIT = 0,     /* Matched active AFP volume -> Process call */
    VOL_MATCH_BYPASS = 1   /* Foreign volume / drive -> Bypass to original ProDOS MLI */
} volume_match_result_t;

/* ProDOS MLI Call ID Definitions */
#define MLI_CMD_STATUS          0x42
#define MLI_CMD_CREATE          0xC0
#define MLI_CMD_DESTROY         0xC1
#define MLI_CMD_RENAME          0xC2
#define MLI_CMD_SET_FILE_INFO   0xC3
#define MLI_CMD_GET_FILE_INFO   0xC4
#define MLI_CMD_ON_LINE         0xC5
#define MLI_CMD_SET_PREFIX      0xC6
#define MLI_CMD_GET_PREFIX      0xC7
#define MLI_CMD_OPEN            0xC8
#define MLI_CMD_NEWLINE         0xC9
#define MLI_CMD_READ            0xCA
#define MLI_CMD_WRITE           0xCB
#define MLI_CMD_CLOSE           0xCC
#define MLI_CMD_FLUSH           0xCD
#define MLI_CMD_SET_MARK        0xCE
#define MLI_CMD_GET_MARK        0xCF
#define MLI_CMD_SET_EOF         0xD0
#define MLI_CMD_GET_EOF         0xD1

/* Function Prototypes */

/*
 * Case-insensitive ProDOS volume/filename comparison (ASCII 7-bit).
 * Returns true if both names are equivalent, false otherwise.
 */
bool volume_name_equals(const char *name1, const char *name2);

/*
 * Extracts the volume name prefix from a raw pathname string.
 * Strips leading slash if present, and extracts up to the next slash or end of string.
 * Result is stored null-terminated in out_vol (up to out_max bytes).
 * Returns the length of the extracted volume name.
 */
size_t volume_extract_name(const char *path, uint8_t path_len, char *out_vol, size_t out_max);

/*
 * Evaluates whether an MLI RPC request is targeted to the active AFP volume.
 * ctx: The RPC context received from 6502/Core 1 via dataport.
 * active_vol_name: Null-terminated active AFP volume name (e.g. "A2FILES").
 * active_unit_num: The UnitNum assigned to this AFP volume (e.g. 0xB0, 0x50).
 * param_unit_num: For unit-based calls (ON_LINE), the unit_num from caller parameter block.
 * is_active_refnum: For refnum-based calls (READ/WRITE/CLOSE), indicates whether ref_num is ours.
 */
volume_match_result_t volume_match_request(
    const mli_rpc_context_t *ctx,
    const char *active_vol_name,
    uint8_t active_unit_num,
    uint8_t param_unit_num,
    bool is_active_refnum
);

/*
 * Clears all registered volume entries and resets active AFP prefix state.
 */
void volume_match_clear_all(void);

/*
 * Sets or queries whether the active ProDOS prefix points to an AFP volume.
 */
void volume_match_set_prefix_active(bool active);
bool volume_match_is_prefix_active(void);

/*
 * Registers a volume entry in the internal active volumes table.
 * Supports up to MAX_VOLUMES (14) entries.
 * Returns 0 on success, or -1 on error (e.g. invalid arguments or table full).
 */
int volume_match_register_volume(uint8_t unit_num, uint16_t afp_vol_id, const char *vol_name);

/*
 * Returns the number of currently registered active volumes.
 */
size_t volume_match_get_count(void);

/*
 * Retrieves an active volume entry by logical index (0 .. volume_match_get_count()-1).
 * Returns 0 on success, or -1 if out of range or invalid arguments.
 */
int volume_match_get_entry(
    size_t index,
    uint8_t *out_unit_num,
    uint16_t *out_afp_vol_id,
    char *out_vol_name,
    size_t max_name
);

/*
 * Evaluates whether an MLI RPC request matches ANY registered active volume.
 * Iterates through all registered volumes in the table.
 * Returns VOL_MATCH_HIT if matched, or VOL_MATCH_BYPASS if foreign.
 */
volume_match_result_t volume_match_evaluate(
    const mli_rpc_context_t *ctx,
    uint8_t param_unit_num,
    bool is_active_refnum
);

/*
 * Evaluates ProDOS 8 MLI Call ID for HIT requests.
 * Explicit switch-case covering all ProDOS 8 MLI calls.
 * Returns STATUS_OK (0x00) for implemented calls, or ProDOS error code (e.g. MLI_ERR_BAD_CALL 0x01)
 * for unimplemented calls or invalid/unknown Call IDs.
 */
uint8_t mli_dispatch_eval_call(uint8_t call_id);

#endif /* A2PICO_VOLUME_MATCH_H */

