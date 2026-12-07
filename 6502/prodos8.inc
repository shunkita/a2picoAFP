;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; ProDOS 8 System Global Page & MLI Equates (6502/prodos8.inc)
; ==============================================================================

.IFNDEF PRODOS8_INC
PRODOS8_INC = 1

; ------------------------------------------------------------------------------
; ProDOS 8 System Boot & Global Page ($BF00-$BFFF)
; ------------------------------------------------------------------------------
PRODOS_START        := $2000        ; ProDOS system load / entry address
PRODOS_INIT         := $2003        ; ProDOS cold-start init routine
PRODOS_MLI_ENTRY    := $BF00        ; ProDOS MLI call entry point (Hook target)
PRODOS_MLI          := $BF00        ; Alias for PRODOS_MLI_ENTRY
PRODOS_DEVNUM       := $BF30        ; Most recently accessed device number
PRODOS_DEVCNT       := $BF31        ; Number of active devices minus 1
PRODOS_DEVLST       := $BF32        ; Active device list ($BF32..$BF3F)
PRODOS_DATE_LO      := $BF90        ; ProDOS global date low byte
PRODOS_DATE_HI      := $BF91        ; ProDOS global date high byte
PRODOS_TIME_LO      := $BF92        ; ProDOS global time low byte
PRODOS_TIME_HI      := $BF93        ; ProDOS global time high byte
PRODOS_MACHID       := $BF98        ; ProDOS machine ID (Bit 0 = clock card)
PRODOS_PFIXPTR      := $BF9A        ; Prefix active flag ($00=none, $80=active)

; ------------------------------------------------------------------------------
; ProDOS 8 MLI Command Numbers & Status Codes
; ------------------------------------------------------------------------------
MLI_CMD_QUIT        := $65
MLI_CMD_GET_TIME    := $82
MLI_CMD_CREATE      := $C0
MLI_CMD_DESTROY     := $C1
MLI_CMD_RENAME      := $C2
MLI_CMD_SET_FILE_INFO := $C3
MLI_CMD_GET_FILE_INFO := $C4
MLI_CMD_ON_LINE     := $C5
MLI_CMD_SET_PREFIX  := $C6
MLI_CMD_GET_PREFIX  := $C7
MLI_CMD_OPEN        := $C8
MLI_CMD_NEWLINE     := $C9
MLI_CMD_READ        := $CA
MLI_CMD_WRITE       := $CB
MLI_CMD_CLOSE       := $CC
MLI_CMD_FLUSH       := $CD
MLI_CMD_SET_MARK    := $CE
MLI_CMD_GET_MARK    := $CF
MLI_CMD_SET_EOF     := $D0
MLI_CMD_GET_EOF     := $D1
MLI_CMD_SET_BUF     := $D2
MLI_CMD_GET_BUF     := $D3

MLI_ERR_OK          := $00

.ENDIF
