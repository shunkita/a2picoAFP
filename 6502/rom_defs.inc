;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Host Expansion ROM Definitions (6502/rom_defs.inc)
; Included by 6502/rom.s
; ==============================================================================

        .include "apple2_hw.inc"
        .include "prodos8.inc"

; ------------------------------------------------------------------------------
; Equates: Zero Page & Stack Frame (Matches Real Workstation Card LC8D0)
; ------------------------------------------------------------------------------
SLOT_PTR_LO         := $FB          ; Slot base pointer low byte ($00)
SLOT_PTR_HI         := $FC          ; Slot base pointer high byte ($Cs)
CALLER_RET_LO       := $FD          ; Caller return address low byte
CALLER_RET_HI       := $FE          ; Caller return address high byte

; Working zero-page registers for LC8D0 (preserved & restored on stack)
PARAM_PTR_LO        := $02          ; Parameter block pointer low byte
PARAM_PTR_HI        := $03          ; Parameter block pointer high byte
BUF_PTR_LO          := $04          ; Data / pathname buffer pointer low byte
BUF_PTR_HI          := $05          ; Data / pathname buffer pointer high byte
PROXY_CALL_ID       := $06          ; Preserved MLI Call ID
PROXY_PARAM_CNT     := $07          ; Parameter block byte size
PROXY_LEN_LO        := $08          ; Stream length counter low byte
PROXY_LEN_HI        := $09          ; Stream length counter high byte
PROXY_ERR_CODE      := $0A          ; Preserved MLI error code

; ------------------------------------------------------------------------------
; Equates: Dataport Register Offsets (relative to slot base $Cs00, indexed by Y)
; ------------------------------------------------------------------------------
REG_DATA_PORT       := $D0          ; [R/W] Bulk Data FIFO Port
REG_CALL_ID         := $DB          ; [R/W] MLI Call ID ($42, $C0..$D1)
REG_PARAM_PTR_L     := $DC          ; [R/W] Parameter Block Pointer Low
REG_PARAM_PTR_H     := $DD          ; [R/W] Parameter Block Pointer High
REG_PATH_LEN        := $DE          ; [R/W] Pathname Length
REG_PATH_BUF        := $DF          ; [R/W] Path Prefix Buffer (15 bytes: $DF..$ED)
REG_BOARD_STATUS    := $89          ; [R]   Board Status (Bit 7: BUSY)
REG_HANDSHAKE_ACK   := $A9          ; [W]   Handshake Reset / ACK
REG_CMD_STATUS      := $EE          ; [R/W] Command Trigger ($41) / Status

; Dataport Status Bitmask and Command Codes
CMD_TRIGGER_EXEC    := $41          ; Command Trigger Code
CMD_BOOTSTRAP       := $80          ; Bootstrap Transient Download Trigger
CMD_STATUS_BUSY     := $80          ; Bit 7: 1 = Busy, 0 = Done
CMD_STATUS_BYPASS   := $40          ; Bit 6: 1 = Bypass to original ProDOS MLI
CMD_STATUS_ERR_MASK := $3F          ; Bit 5-0: MLI Error Code ($00 = OK)
SYNC_FLAG_PFIXPTR   := $01          ; Sync Flags Bit 0: write PFIXPTR ($BF9A)
SYNC_FLAG_DEVNUM    := $02          ; Sync Flags Bit 1: write DEVNUM ($BF30)
SYNC_FLAG_DEVLST_HIDE := $04        ; Sync Flags Bit 2: remove listed units from DEVLST
SYNC_FLAG_DEVLST_SHOW := $08        ; Sync Flags Bit 3: append listed units to DEVLST

; Indirect exit routine fixed offsets in Slot ROM ($Cs1B..$Cs28, $Cs63..$Cs86 <= $Cs88)
EXIT_BOOT_OFF       := $1B
EXIT_HIT_OFF        := $63
EXIT_BYPASS_OFF     := $77
SLOT_BYPASS_VEC_OFF := $85          ; Offset in $Cs00..$CsFF of SlotExitBypass JMP operand (LO, HI)

