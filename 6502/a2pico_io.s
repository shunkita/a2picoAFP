;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2pico Low-Level Hardware Port I/O Primitives (6502/a2pico_io.s)
; Target Architecture: Apple II Host / RP2350 Slot Interface
; Encoding:            100% Pure 7-bit ASCII
; Assembler:           ca65 (cc65 toolchain)
; CPU Target:          65C02
; ==============================================================================

.IFNDEF A2PICO_IO_S
A2PICO_IO_S = 1

.setcpu "65C02"

.include "apple2_hw.inc"

; ------------------------------------------------------------------------------
; Hardware Register Offsets and Vector Constants
; ------------------------------------------------------------------------------
; ==============================================================================
; A2PICO_GET_SLOT
; Determines Slot context ($Cs) from caller stack frame.
;
; CRITICAL ARCHITECTURAL CONSTRAINT:
; Valid ONLY when called from Slot ROM space ($Cs00-$CsFF, PCH = $C1..$C7).
; Expansion ROM space ($C800-$CFFE) CANNOT self-identify slot via PCH because
; the expansion ROM window ($C8xx) is identical across all slots.
; Therefore, A2PICO_GET_SLOT must be executed in Slot ROM space ($Cs08 / $Cs0E)
; before transferring control to Expansion ROM ($C800 / $C8D8).
;
; Input:  None (inspects caller return address PCH on stack)
; Output: Carry Clear on success:
;           A = Slot High Byte ($Cs, $C1..$C7)
;           X = Slot Index Table Offset: (Slot - 1) * 2 (0, 2, 4, 6, 8, 10, 12)
;         Carry Set on error:
;           Called from outside Slot ROM space (PCH < $C1 or PCH >= $C8)
; ==============================================================================
A2PICO_GET_SLOT:
        jsr     RTS_VEC         ; Push PC+2 onto stack (PCH then PCL)
        tsx                     ; X = current stack pointer (points below PCL)
        lda     $0101,x         ; PCH is at $0101,X (return address High Byte = $Cs)
        ; Check if called from Slot ROM space ($C1..$C7)
        cmp     #$C1
        bcc     @ERROR
        cmp     #$C8
        bcs     @ERROR

        pha                     ; Preserve $Cs
        and     #$07            ; Extract Slot (1..7)
        sec
        sbc     #$01            ; 0..6
        asl     a               ; Table index: 0, 2, 4, 6, 8, 10, 12
        tax                     ; X = Index
        pla                     ; Restore A = $Cs
        clc                     ; Carry Clear = Success
        rts

@ERROR:
        sec                     ; Carry Set = Error (Called from outside Slot ROM)
        rts

; ------------------------------------------------------------------------------
; Absolute Modifiers for Slot Registers (Slots 1..7)
; Executed via 65C02 JMP (Table,X) with zero memory variable allocation.
; X register contains Slot Table Index: (Slot - 1) * 2
; ------------------------------------------------------------------------------

; --- Write Data Port ($CsD0 = A) ---
.PROC A2PICO_WRITE_DATA
        jmp     (TBL_WRITE_DATA,x)
.ENDPROC

_wd_s1: sta     $C1D0
        rts
_wd_s2: sta     $C2D0
        rts
_wd_s3: sta     $C3D0
        rts
_wd_s4: sta     $C4D0
        rts
_wd_s5: sta     $C5D0
        rts
_wd_s6: sta     $C6D0
        rts
_wd_s7: sta     $C7D0
        rts

TBL_WRITE_DATA:
        .addr   _wd_s1, _wd_s2, _wd_s3, _wd_s4, _wd_s5, _wd_s6, _wd_s7

; --- Read Data Port (A = $CsD0) ---
.PROC A2PICO_READ_DATA
        jmp     (TBL_READ_DATA,x)
.ENDPROC

_rd_s1: lda     $C1D0
        rts
_rd_s2: lda     $C2D0
        rts
_rd_s3: lda     $C3D0
        rts
_rd_s4: lda     $C4D0
        rts
_rd_s5: lda     $C5D0
        rts
_rd_s6: lda     $C6D0
        rts
_rd_s7: lda     $C7D0
        rts

TBL_READ_DATA:
        .addr   _rd_s1, _rd_s2, _rd_s3, _rd_s4, _rd_s5, _rd_s6, _rd_s7

; --- Write Command Exec ($CsEE = A) ---
.PROC A2PICO_WRITE_CMD
        jmp     (TBL_WRITE_CMD,x)
.ENDPROC

_wc_s1: sta     $C1EE
        rts
_wc_s2: sta     $C2EE
        rts
_wc_s3: sta     $C3EE
        rts
_wc_s4: sta     $C4EE
        rts
_wc_s5: sta     $C5EE
        rts
_wc_s6: sta     $C6EE
        rts
_wc_s7: sta     $C7EE
        rts

TBL_WRITE_CMD:
        .addr   _wc_s1, _wc_s2, _wc_s3, _wc_s4, _wc_s5, _wc_s6, _wc_s7

; --- Read Status ($Cs89) ---
.PROC A2PICO_READ_STATUS
        jmp     (TBL_READ_STATUS,x)
.ENDPROC

_rs_s1: lda     $C189
        rts
_rs_s2: lda     $C289
        rts
_rs_s3: lda     $C389
        rts
_rs_s4: lda     $C489
        rts
_rs_s5: lda     $C589
        rts
_rs_s6: lda     $C689
        rts
_rs_s7: lda     $C789
        rts

TBL_READ_STATUS:
        .addr   _rs_s1, _rs_s2, _rs_s3, _rs_s4, _rs_s5, _rs_s6, _rs_s7

; --- Write Acknowledge ($CsA9 = A) ---
.PROC A2PICO_WRITE_ACK
        jmp     (TBL_WRITE_ACK,x)
.ENDPROC

_wa_s1: sta     $C1A9
        rts
_wa_s2: sta     $C2A9
        rts
_wa_s3: sta     $C3A9
        rts
_wa_s4: sta     $C4A9
        rts
_wa_s5: sta     $C5A9
        rts
_wa_s6: sta     $C6A9
        rts
_wa_s7: sta     $C7A9
        rts

TBL_WRITE_ACK:
        .addr   _wa_s1, _wa_s2, _wa_s3, _wa_s4, _wa_s5, _wa_s6, _wa_s7

; --- Read Error Code (A = $CsED) ---
.PROC A2PICO_READ_ERR
        jmp     (TBL_READ_ERR,x)
.ENDPROC

_re_s1: lda     $C1ED
        rts
_re_s2: lda     $C2ED
        rts
_re_s3: lda     $C3ED
        rts
_re_s4: lda     $C4ED
        rts
_re_s5: lda     $C5ED
        rts
_re_s6: lda     $C6ED
        rts
_re_s7: lda     $C7ED
        rts

TBL_READ_ERR:
        .addr   _re_s1, _re_s2, _re_s3, _re_s4, _re_s5, _re_s6, _re_s7

; ------------------------------------------------------------------------------
; A2PICO_WAIT_DONE: Polls $Cs89 until $18 (Done) with multi-level timeout (~1.4s)
; Input:  X = Slot table index ((Slot - 1) * 2)
; Output: Carry Clear on success ($Cs89 == $18), Carry Set on timeout
; Preserves: X, Y (Zero page variables NOT touched, stack balanced)
; ------------------------------------------------------------------------------
.PROC A2PICO_WAIT_DONE
        phy                             ; Preserve Y
        phx                             ; Preserve X (slot table index)
        lda     #180                    ; Outer timeout count: 180 * 256 * ~31 cycles ~ 1.4s
        pha                             ; Stack top: outer countdown (180..1)
@OuterLoop:
        ldy     #$00                    ; Inner countdown (256..1)
@InnerLoop:
        jsr     A2PICO_READ_STATUS      ; A = status ($Cs89)
        cmp     #$18                    ; Done ($18)?
        beq     @Success
        dey
        bne     @InnerLoop

        pla                             ; Pop outer countdown
        dec     a
        beq     @Timeout
        pha                             ; Push decremented outer count
        bra     @OuterLoop

@Success:
        pla                             ; Discard outer countdown
        plx                             ; Restore X (slot table index)
        ply                             ; Restore Y
        clc                             ; Carry Clear = Success
        rts

@Timeout:
        plx                             ; Restore X (slot table index)
        ply                             ; Restore Y
        sec                             ; Carry Set = Timeout
        rts
.ENDPROC

.ENDIF ; A2PICO_IO_S
