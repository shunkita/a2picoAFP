/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_MLI_RPC_DEFS_H
#define A2PICO_MLI_RPC_DEFS_H

#include <stdint.h>
#include "dataport.h"

/* Response Byte 0 Global Page Sync Extension (Core 0 -> 6502 ProDOS 8 MLI) */
#define STATUS_GLOBAL_SYNC        0x80 /* Bit 7: sync header follows Byte 0 */
#define SYNC_FLAG_PFIXPTR         0x01 /* Sync Flags Bit 0: write PFIXPTR to $BF9A */
#define SYNC_FLAG_DEVNUM          0x02 /* Sync Flags Bit 1: write DEVNUM to $BF30 */
#define SYNC_FLAG_DEVLST_HIDE     0x04 /* Sync Flags Bit 2: remove listed units from $BF31..$BF3F */
#define SYNC_FLAG_DEVLST_SHOW     0x08 /* Sync Flags Bit 3: append listed units to $BF31..$BF3F */

#ifndef MLI_ERR_BAD_CALL
#define MLI_ERR_BAD_CALL          0x01 /* 0x01: ProDOS Bad System Call Number */
#endif

/* Shared ProDOS MLI RPC Context Structure (Core 1 <-> Core 0 IPC Context) */
typedef struct {
    uint8_t  call_id;                  /* $CsDB: MLI Command Call ID */
    uint16_t param_ptr;                /* $CsDC/$CsDD: Parameter Block Address */
    uint8_t  path_len;                 /* $CsDE: Pathname Length */
    char     path_buf[16];             /* $CsDF-$CsED: Volume Prefix (Null-terminated) */
    volatile uint8_t status;           /* $CsEE: Command / Error Status */
} mli_rpc_context_t;

#endif /* A2PICO_MLI_RPC_DEFS_H */
