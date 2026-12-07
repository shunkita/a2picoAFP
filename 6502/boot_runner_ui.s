;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Boot Runner - Screen UI, Audio & Data (6502/boot_runner_ui.s)
; Included by 6502/boot_runner.s
; ==============================================================================

; ------------------------------------------------------------------------------
; Subroutines ($9000-resident)
; ------------------------------------------------------------------------------
Init40ColScreen:
        lda     $C082
        sta     $C00C               ; CLR80COL
        sta     $C00E               ; CLRALTCHAR
        sta     $C000               ; CLR80STORE
        sta     $C054               ; PAGE2OFF
        sta     $C051               ; TXTSET
        jsr     $FB2F               ; INIT
        jsr     $FE89               ; SETKBD
        jsr     $FE93               ; SETVID
        jmp     $FC58               ; HOME

; Clear both Main and Aux 80-col text banks (24x80 -> $A0, safe from screen holes)
Clear80ColScreen:
        sta     $C00D               ; SET80COL
        sta     $C00F               ; SETALTCHAR
        sta     $C001               ; SET80STORE
        sta     $C054               ; PAGE2OFF
        ldy     #0
@ClrRow:
        phy
        jsr     SetRowPtr80
        ldx     #0
@ClrCol:
        lda     #$A0
        jsr     Put80Char
        inx
        cpx     #80
        bne     @ClrCol
        ply
        iny
        cpy     #24
        bne     @ClrRow
        rts

; Set 80-col MouseText mode, clear outer window interior (rows 4..20, cols 13..66),
; and draw dialog box (rows 8..13, cols 12..67)
DrawAtinitBox:
        sta     $C00D               ; SET80COL
        sta     $C00F               ; SETALTCHAR
        sta     $C001               ; SET80STORE
        sta     $C054               ; PAGE2OFF
        ldy     #4
@ClrWinRow:
        phy
        jsr     SetRowPtr80
        lda     #$A0
        ldx     #13
        jsr     @FillInner
        ply
        iny
        cpy     #21
        bne     @ClrWinRow
        ldy     #8
@BoxRowLoop:
        phy
        jsr     SetRowPtr80
        ply
        phy
        lda     #$A0                ; Corner / interior space
        cpy     #8
        beq     @BoxBorderRow
        cpy     #13
        beq     @BoxBorderRow
        lda     #$5A                ; Left vertical border
        ldx     #12
        jsr     Put80Char
        lda     #$A0                ; Interior space
        ldx     #13
        jsr     @FillInner
        lda     #$5F                ; Right vertical border
        jsr     Put80Char
        bra     @NextBoxRow
@BoxBorderRow:
        lda     #$DF                ; Top border (Normal ASCII '_', bottom scanline)
        cpy     #8
        beq     :+
        lda     #$4C                ; Bottom border (MouseText top scanline)
:       pha                         ; Preserve border char before Put80Char clobbers Y
        lda     #$A0                ; Top/bottom corner space ($A0)
        ldx     #12
        jsr     Put80Char
        pla
        ldx     #13
        jsr     @FillInner
        lda     #$A0                ; Top/bottom corner space ($A0)
        jsr     Put80Char
@NextBoxRow:
        ply
        iny
        cpy     #14
        bne     @BoxRowLoop
        rts
@FillInner:
        pha
        jsr     Put80Char
        pla
        inx
        cpx     #67
        bne     @FillInner
        rts

; Y = row (0..23) -> $02/$03 = row base address
SetRowPtr80:
        lda     RowAddrLo,y
        sta     $02
        lda     RowAddrHi,y
        sta     $03
        rts

; Y = row, X = start col (0..79), $04/A = NUL-terminated ASCII string
Draw80Str:
        sta     $05
        jsr     SetRowPtr80
        ldy     #$00
@StrLoop:
        lda     ($04),y
        beq     @StrDone
        ora     #$80
        phy
        jsr     Put80Char
        ply
        inx
        iny
        bra     @StrLoop
@StrDone:
        rts

; X = col (0..79), A = screen byte, $02/$03 = row base (preserves X)
Put80Char:
        pha
        txa
        lsr
        tay
        pla
        bcc     @EvenAux
        sta     $C054               ; PAGE2OFF -> Main Memory
        sta     ($02),y
        rts
@EvenAux:
        sta     $C055               ; PAGE2ON -> Aux Memory
        sta     ($02),y
        sta     $C054               ; Restore PAGE2OFF
        rts

SetupSlotPtr:
        lda     #$00
        sta     $00
        lda     var_slot_hi
        sta     $01
        rts

AckReset:
        lda     #$00
        ldy     #REG_HANDSHAKE_ACK
        sta     ($00),y
        rts

AckDone:
        lda     #$18
        ldy     #REG_HANDSHAKE_ACK
        sta     ($00),y
        rts

; Play Workstation Card Boot Blocks error tone ($C030 speaker toggle, 64 cycles)
PlayErrorBeep:
        lda     #$40
        sta     var_tmp
@BeepLoop:
        lda     #$02
        jsr     BeepDelay
        sta     $C030
        lda     #$24
        jsr     BeepDelay
        sta     $C030
        dec     var_tmp
        bne     @BeepLoop
        rts

BeepDelay:
        sec
@DelayOuter:
        pha
@DelayInner:
        sbc     #$01
        bne     @DelayInner
        pla
        sbc     #$01
        bne     @DelayOuter
        rts

ExecCmdWait:
        ldy     #REG_CMD_STATUS
        sta     ($00),y
        ldy     #REG_BOARD_STATUS
@WaitLoop:
        lda     ($00),y
        bmi     @WaitLoop
        rts

DrawUiRow:
        lda     var_ui_80col
        bne     Draw80ColRow
Draw40ColRow:
        lda     #$00
        sta     var_col
@Draw40Loop:
        ldy     #REG_DATA_PORT
        lda     ($00),y
        ldy     var_col
        sta     ($02),y             ; Main Memory 40-col text
        inc     var_col
        lda     var_col
        cmp     #40
        bne     @Draw40Loop
        rts

Draw80ColRow:
        lda     #$00
        sta     var_col
@Draw80Loop:
        ldy     #REG_DATA_PORT
        lda     ($00),y             ; Even col -> Aux Memory
        sta     $C055
        ldy     var_col
        sta     ($02),y
        ldy     #REG_DATA_PORT
        lda     ($00),y             ; Odd col -> Main Memory
        sta     $C054
        ldy     var_col
        sta     ($02),y
        inc     var_col
        lda     var_col
        cmp     #40
        bne     @Draw80Loop
        rts

PrintHexByte:
        pha
        lsr
        lsr
        lsr
        lsr
        jsr     PrintHexNib
        pla
        and     #$0F
PrintHexNib:
        ora     #$B0                ; '0' with high bit set
        cmp     #$BA                ; > '9'?
        bcc     @HexOut
        adc     #$06                ; 'A'..'F' (carry is set)
@HexOut:
        jmp     $FDED               ; COUT

; ------------------------------------------------------------------------------
; $9000-local variables, MLI parameter blocks, and BASIC.SYSTEM path
; ------------------------------------------------------------------------------
var_slot_hi:    .byte   $00
var_chunk_lo:   .byte   $00
var_chunk_hi:   .byte   $00
var_dst_lo:     .byte   $00
var_dst_hi:     .byte   $00
var_len_lo:     .byte   $00
var_len_hi:     .byte   $00
var_online_len: .byte   $00
var_tmp:        .byte   $00
var_col:        .byte   $00
var_row_cnt:    .byte   $00
var_ui_ret:     .byte   $00
var_ui_80col:   .byte   $00
var_err_hi:     .byte   $00
var_err_lo:     .byte   $00
var_orig_mli_lo: .byte  $00
var_orig_mli_hi: .byte  $00
var_launch_mode: .byte  $00

RowAddrLo:
        .byte   $00, $80, $00, $80, $00, $80, $00, $80
        .byte   $28, $A8, $28, $A8, $28, $A8, $28, $A8
        .byte   $50, $D0, $50, $D0, $50, $D0, $50, $D0
RowAddrHi:
        .byte   $04, $04, $05, $05, $06, $06, $07, $07
        .byte   $04, $04, $05, $05, $06, $06, $07, $07
        .byte   $04, $04, $05, $05, $06, $06, $07, $07

LaunchMsg:
        .byte   "Now launching the startup path:", $00
AtinitErr1:
        .byte   "Your startup configuration has not been set up", $00
AtinitErr2:
        .byte   "properly. Contact the network administrator.", $00
AtinitOkMsg:
        .byte   "OK: ", $00

p_online:
        .byte   $02
        .byte   $00
        .word   LOCAL_ONLINE_BUF

p_set_prefix:
        .byte   $01
        .word   BOOT_PFX_BUF

p_open:
        .byte   $03
        .word   BOOT_SYS_BUF
        .word   PRODOS_IO_BUF
p_open_ref:
        .byte   $00

p_read:
        .byte   $04
p_read_ref:
        .byte   $00
        .word   PRODOS_START
        .word   $7000               ; Max bytes ($2000..$8FFF, clear of $9000-$9BFF)
        .word   $0000               ; trans_count

p_close:
        .byte   $01
p_close_ref:
        .byte   $00

ErrMsgOff:
        .byte   ErrMsg0 - ErrMsgs
        .byte   ErrMsg1 - ErrMsgs
        .byte   ErrMsg2 - ErrMsgs
        .byte   ErrMsg3 - ErrMsgs

ErrMsgs:
ErrMsg0: .byte  "MOUNT ERROR", $00
ErrMsg1: .byte  "PRODOS ERROR", $00
ErrMsg2: .byte  "BOOT FILE ERROR", $00
ErrMsg3: .byte  "BOOT READ ERROR", $00
ErrPromptMsg:
        .byte   "PRESS ANY KEY...", $00
