/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_DATAPORT_H
#define A2PICO_DATAPORT_H

#include <stdint.h>
#include <stdbool.h>

/* Dataport Register Offsets (relative to $Cs00 slot base) */
#define REG_BOARD_STATUS_OFFSET   0x89 /* [R]   Board Status (BOARD_STATUS_*) */
#define REG_HANDSHAKE_ACK_OFFSET  0xA9 /* [W]   Handshake Reset / ACK */
#define DATAPORT_BASE_OFFSET      0xD0
#define REG_DATA_PORT_OFFSET      0xD0
#define REG_CALL_ID_OFFSET        0xDB
#define REG_PARAM_PTR_L_OFFSET    0xDC
#define REG_PARAM_PTR_H_OFFSET    0xDD
#define REG_PATH_LEN_OFFSET       0xDE
#define REG_PATH_BUF_OFFSET       0xDF
#define REG_RESP_STATUS_OFFSET    0xED /* [R]   First Response Status Byte */
#define REG_CMD_STATUS_OFFSET     0xEE

#define PATH_BUF_SIZE             15
#define PATH_BUF_SIZE_MAX         16 /* Includes null terminator */

/* Status Bitmask and Command Definitions for REG_CMD_STATUS ($CsEE) */
#define STATUS_BUSY               0x80 /* Bit 7: 1 = Busy / Processing */
#define STATUS_BYPASS             0x40 /* Bit 6: 1 = Bypass to original ProDOS MLI */
#define STATUS_OK                 0x00 /* 0x00: MLI No Error / Success */

#define SLOT_BYPASS_VEC_OFFSET    0x85 /* Offset in $Cn00..$CnFF of SlotExitBypass JMP operand (LO, HI) */
#define STATUS_ERR_MASK           0x3F /* Bit 5-0: Error Code Mask */

#define CMD_STATUS_BUSY           0x80
#define CMD_STATUS_BYPASS         0x40
#define CMD_STATUS_BUSY_MASK      0x80
#define CMD_STATUS_BYPASS_MASK    0x40
#define CMD_STATUS_ERR_MASK       0x3F

#define CMD_TRIGGER_EXEC          0x41 /* $41: Execute command */
#define CMD_BOOTSTRAP             0x80 /* $80: Bootstrap transient download */
#define CMD_REGISTER_UNIT         0x01 /* $01: Register unit command */
#define CMD_BOOT_PRODOS_CHUNK     0x02 /* $02: Read PRODOS kernel chunk */
#define CMD_BOOT_MOUNT            0x04 /* $04: Connect & mount boot AFP volume */
#define CMD_BOOT_UI               0x05 /* $05: 40x24 boot wizard UI step */

/* SIO IPC Event Definitions for Core 1 <-> Core 0 Communication */
#define SIO_EVT_RPC_TRIGGER       0xA201
#define SIO_EVT_RPC_RESP_BASE     0xA200
#define SIO_EVT_RPC_RESP_MASK     0xFF00

/* Dataport Hardware Register Map Structure ($CsD0 - $CsEE, 31 bytes) */
typedef struct {
    volatile uint8_t data_port;               /* $CsD0: Bulk Data FIFO Port (R/W) */
    volatile uint8_t reserved[10];            /* $CsD1-$CsDA: Reserved */
    volatile uint8_t call_id;                 /* $CsDB: MLI Call ID (R/W) */
    volatile uint8_t param_ptr_l;             /* $CsDC: Param Block Ptr Low (R/W) */
    volatile uint8_t param_ptr_h;             /* $CsDD: Param Block Ptr High (R/W) */
    volatile uint8_t path_len;                /* $CsDE: Pathname Length (R/W) */
    volatile uint8_t path_buf[PATH_BUF_SIZE]; /* $CsDF-$CsED: Path Prefix Buffer (R/W) */
    volatile uint8_t cmd_status;              /* $CsEE: Command Trigger / Status (R/W) */
} __attribute__((packed)) a2pico_dataport_t;

#endif /* A2PICO_DATAPORT_H */

