;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; Apple II Hardware, Softswitches & Monitor ROM Equates (6502/apple2_hw.inc)
; ==============================================================================

.IFNDEF APPLE2_HW_INC
APPLE2_HW_INC = 1

; ------------------------------------------------------------------------------
; Apple II Display / Memory Softswitches & Expansion ROM Control
; ------------------------------------------------------------------------------
STORE80OFF          := $C000        ; Disable 80STORE
STORE80ON           := $C001        ; Enable 80STORE
COL80OFF            := $C00C        ; Disable 80COL (40 columns standard)
COL80ON             := $C00D        ; Enable 80COL (80 columns)
ALTCHAROFF          := $C00E        ; Disable alternate character set
ALTCHARON           := $C00F        ; Enable alternate character set / MouseText
TXTCLR              := $C050        ; Select graphics mode
TXTSET              := $C051        ; Select text mode
MIXCLR              := $C052        ; Select full text / graphics mode
LOWSCR              := $C054        ; Select Page 1 (Main)
HISCR               := $C055        ; Select Page 2 (Aux when 80STORE=1)
EXPANSION_ROM_OFF   := $CFFF        ; Accessing $CFFF disables expansion ROM

; ------------------------------------------------------------------------------
; Apple II Monitor ROM Routines
; ------------------------------------------------------------------------------
HOME                := $FC58        ; Clear text screen and home cursor
RDKEY               := $FD0C        ; Read 1 key from keyboard (blocking)
CROUT               := $FD8E        ; Output carriage return
PRBYTE              := $FDDA        ; Output byte in A as 2 hex digits
COUT                := $FDED        ; Output ASCII char in A (high bit set)
RTS_VEC             := $FF58        ; Monitor ROM empty RTS (known-RTS address)

.ENDIF
