;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Host Expansion ROM Firmware (6502/rom.s)
; Canonical Apple II Host-Side Firmware for a2picoAFP
; Based on Apple II Workstation Card (670-0020 / ROM 341-0358-A) Architecture
;
; Memory Mapping:       $Cs00 - $CsFF (Slot ROM Space, 256 bytes per slot)
;                       $C800 - $CFFF (Host Expansion ROM Space, 2048 bytes)
; Target CPU:           65C02 (Apple II Host CPU)
; Encoding:             100% Pure 7-bit ASCII (Strictly NO non-ASCII characters)
; Assembler:            ca65 (cc65 toolchain)
;
; Architecture:
;   1. $BF00 Hook -> $Cs14 Reroute:
;      - Intercepts all MLI calls via $BF00 hook directly to slot entry $Cs14.
;      - Original ProDOS kernel dispatcher is patched into RP2350 rom_ram at
;        SlotExitBypass (JMP orig_mli).
;   2. Slot ROM ($Cs00 - $CsFF):
;      - $Cs00-$Cs07: Pascal 1.1 / ProDOS signatures ($20, $00, $03, $3C).
;      - $Cs08: PR#n entry (Cold boot / Transient loader trigger).
;      - $Cs14: MLI relay entry (TYA; LDY #$09; BNE $Cs36).
;      - $Cs36: Self-address dynamic slot resolution via zero-page $00FB RTS call.
;               Establishes ($FB/$FC) = $Cs00, X = $s0, issues $C080,X strobe to
;               activate expansion ROM, then jumps to $CC00.
;      - $CsFE/$CsFF: Signatures ($CA, $10) preventing auto block-device boot misdetection.
;   3. Expansion ROM ($C800 - $CFFF):
;      - $CC00: Dispatch router according to entry function ID in Y.
;      - $C8D0 (LC8D0): MLI parameter relay core.
;               Stack offset +8 frame retrieval (zero-page $FD/$FE).
;               Inline argument extraction to dataport registers:
;                 $CsDB: REG_CALL_ID
;                 $CsDC: REG_PARAM_PTR_L
;                 $CsDD: REG_PARAM_PTR_H
;               Stack return address advanced by +3.
;               Command execution trigger: $CsEE = $41.
;               Completion polling:
;                 Bit 7 BUSY wait.
;                 Bit 6 BYPASS: deactivates ROM ($CFFF) and jumps to patched original MLI.
;                 Bit 5-0 MLI Error Code: returns via RTS with Carry flag.
;   4. Minimal Hardware Boundary Adaptation:
;      - Uses bulk data port $CsD0 (REG_DATA_PORT) for bulk transfers (transient program,
;        READ/WRITE 512B blocks) instead of real card DMA channel ($8076).
; ==============================================================================

        .setcpu "65C02"


        .include "rom_defs.inc"
        .include "rom_slot.s"
        .include "rom_mli_core.s"
        .include "rom_io.s"
        .include "rom_exp_pfi.s"
