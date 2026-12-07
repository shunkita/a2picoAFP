;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Slot ROM & Expansion Init (6502/rom_slot.s)
; Included by 6502/rom.s ($C000-$C7FF, $C800-$C8CF)
; ==============================================================================

; ==============================================================================
; SECTION 1: Slot ROM Space ($C000 - $C7FF, 2048 bytes: 8 slots x 256 bytes)
; ==============================================================================
        .segment "SLOTROM"

        .repeat 8, _SLOT
        .scope
SlotRomStart:
        ; $Cs00 - $Cs07: Pascal 1.1 / ProDOS Slot ROM ID Signatures
        ldy     #$20            ; $Cs00: Pascal 1.1 ID byte 1
        ldy     #$00            ; $Cs02: Pascal 1.1 ID byte 2
        ldy     #$03            ; $Cs04: Pascal 1.1 ID byte 3
        ldy     #$3C            ; $Cs06: ProDOS Identification Signature byte

SlotInitEntry:
        ; $Cs08: PR#n entry point (preserve caller A and Y)
        pha
        phy
        ldy     #$08            ; Function ID #$08: Boot / Init entry
        bne     Common_Cs36

        .res    $0014 - (* - SlotRomStart), $EA ; NOP padding up to $Cs14

SlotMliEntry:
        ; $Cs14: ProDOS MLI Reroute Hook Entry Point (preserve caller P, A and Y)
        php
        pha
        phy
        ldy     #$09            ; Function ID #$09: MLI Relay entry
        bne     Common_Cs36

SlotExitBoot:
        ; $Cs1B - $Cs28: Boot / Init Exit Routine (returns Carry = 0)
        bit     EXPANSION_ROM_OFF ; Deactivate $C800-$CFFF safely from Slot ROM
        pla
        sta     SLOT_PTR_LO     ; Restore original $FB
        pla
        sta     SLOT_PTR_HI     ; Restore original $FC
        plx                     ; Restore original X
        ply                     ; Restore original Y
        pla                     ; Restore original caller A
        clc                     ; Return Carry = 0
        rts

        .res    $0036 - (* - SlotRomStart), $EA ; NOP padding up to $Cs36

Common_Cs36:
        ; $Cs36: Common Handler - Self-Slot Dynamic Resolution
        ; Stack on entry: [Caller A, Caller Y]
        phx                     ; Save caller X
        lda     SLOT_PTR_HI     ; Preserve original $FC
        pha
        lda     SLOT_PTR_LO     ; Preserve original $FB
        pha                     ; Stack: [Caller A, Caller Y, Caller X, $FC, $FB]

        ; Dynamic slot resolution via zero-page $00FB RTS self-call
        lda     #$60            ; RTS opcode ($60)
        sta     SLOT_PTR_LO     ; Write RTS to $00FB
        jsr     $00FB           ; Call $00FB -> stack receives return address high byte ($Cs)
        tsx
        lda     $0100,x         ; Read return address high byte from stack ($Cs)
        ldx     EXPANSION_ROM_OFF ; Ensure clean expansion ROM bus state
        sta     SLOT_PTR_HI     ; $FC = $Cs
        ldx     #$00
        stx     SLOT_PTR_LO     ; $FB = $00 -> ($FB/$FC) = $Cs00

        ; Calculate slot I/O offset X = $s0 (e.g. Slot 5 -> X = $50)
        asl     a
        asl     a
        asl     a
        asl     a
        tax                     ; X = $s0

        ; Activate Expansion ROM ($C800-$CFFF) via slot I/O strobe ($C080 + $s0)
        lda     #$71
        sta     $C080,x         ; Strobe expansion ROM flip-flop
        sta     $C081,x

        cpy     #$09            ; Check if entry function is MLI (#$09)
        jmp     $CC00           ; Jump to Expansion ROM dispatch entry $CC00

; Indirect Exit Routines in Slot ROM Space ($Cs63..$Cs86 <= $Cs88)
SlotExitHit:
        bit     EXPANSION_ROM_OFF ; Deactivate $C800-$CFFF safely from Slot ROM
        pla
        sta     SLOT_PTR_LO     ; Restore original $FB
        pla
        sta     SLOT_PTR_HI     ; Restore original $FC
        plx                     ; Restore original X
        ply                     ; Restore original Y
        pla                     ; A = MLI error code
        plp                     ; Restore caller P (re-enables IRQ only after $CFFF)
        clc                     ; Carry = 0 if A == 0, else Carry = 1
        ora     #$00            ; Set Z=1 if A == 0 without altering Carry
        beq     :+
        sec
:       rts

SlotExitBypass:
        bit     EXPANSION_ROM_OFF ; Deactivate $C800-$CFFF safely from Slot ROM
        pla
        sta     SLOT_PTR_LO     ; Restore original $FB
        pla
        sta     SLOT_PTR_HI     ; Restore original $FC
        plx                     ; Restore original X
        ply                     ; Restore original Y
        pla                     ; Restore original caller A
        plp                     ; Restore caller P (re-enables IRQ only after $CFFF)
SlotBypassJmp:
        jmp     $0000           ; Patched in RP2350 rom_ram with original $BF01..$BF02

SlotExitEnd:
        .assert (SlotExitBoot - SlotRomStart) = EXIT_BOOT_OFF, error, "EXIT_BOOT_OFF mismatch"
        .assert (SlotExitHit - SlotRomStart) = EXIT_HIT_OFF, error, "EXIT_HIT_OFF mismatch"
        .assert (SlotExitBypass - SlotRomStart) = EXIT_BYPASS_OFF, error, "EXIT_BYPASS_OFF mismatch"
        .assert ((SlotBypassJmp + 1) - SlotRomStart) = SLOT_BYPASS_VEC_OFF, error, "SLOT_BYPASS_VEC_OFF mismatch"
        .assert (SlotExitEnd - SlotRomStart) <= $0088, error, "Slot ROM exit routines exceed $Cs88"

SlotRomEnd:
        ; Padding up to $CsFD
        .res    $00FE - (SlotRomEnd - SlotRomStart), $60

        ; ProDOS 8 Startup Scan Protection ($CsFE, $CsFF)
        .byte   $CA             ; $CsFE: STATUS (bit 0=0 inhibits block device auto-mount)
        .byte   $10             ; $CsFF: Non-$00/non-$FF prevents Disk II misidentification
        .endscope
        .endrep

; ==============================================================================
; SECTION 2: Expansion ROM Space ($C800 - $CFFF, 2048 bytes)
; ==============================================================================
        .segment "ROMS"
        .org    $C800

ExpRomStart:

; ==============================================================================
; $C800: Expansion ROM Slot Hardware Setup
; ==============================================================================
LC800:
        cld
        php
        sei
        lda     #$50
        sta     $C080,x         ; Strobe slot banking
        plp
        rts

        ; Padding up to $C8D0
        .res    $C8D0 - *, $00

