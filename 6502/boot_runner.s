;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

        .setcpu "65C02"

        .include "apple2_hw.inc"
        .include "prodos8.inc"

REG_DATA_PORT       := $D0
REG_BOARD_STATUS    := $89
REG_HANDSHAKE_ACK   := $A9
REG_CMD_STATUS      := $EE

CMD_REGISTER_UNIT   := $01
CMD_BOOT_PRODOS     := $02
CMD_BOOT_MOUNT      := $04
CMD_BOOT_UI         := $05

; Scratch buffers inside $9800-$9DFF (outside $9000-$97FF binary image)
LOCAL_ONLINE_BUF    := $9800        ; 256 bytes ($9800..$98FF)
BOOT_PFX_BUF        := $9900        ; Prefix buffer ($9900..$997F)
BOOT_SYS_BUF        := $9980        ; Startup path buffer ($9980..$99FF)
PRODOS_IO_BUF       := $9A00        ; 256-byte aligned, 1024 bytes ($9A00..$9DFF)

        .ORG    $9000

Start:
        cld
        bit     EXPANSION_ROM_OFF   ; Safely release $C800-$CFFF from Main RAM

        ; Save slot high byte ($Cs) in $9000-local variable (survives JSR $2003)
        lda     $FC
        sta     var_slot_hi

        ; (0) Initialize 40-col text screen and run CMD_BOOT_UI ($05) wizard
        ;     (switches dynamically to 80-col MouseText when ret bit 6 == 0)
RetryWizard:
        sta     $C002               ; RDMAINRAM
        sta     $C004               ; WRMAINRAM
        sta     $C006               ; CLRINTCXROM
        sta     $C008               ; SETSTDZP
        sta     $C00A               ; CLRSLOTC3ROM
        bit     $C082               ; Enable Motherboard ROM read
        sta     $C054               ; PAGE2OFF (Main)
        sta     $C00C               ; CLR80COL
        sta     $C000               ; CLR80STORE
        sta     $C00F               ; SETALTCHAR (lowercase / MouseText safe)
        sta     $C051               ; TXTSET
        jsr     $FB2F               ; INIT
        jsr     $FE89               ; SETKBD
        jsr     $FE93               ; SETVID
        jsr     $FC58               ; HOME
        stz     var_ui_80col        ; Start in 40-col mode

        lda     #$F1                ; Initial signature ($F1)
@UiSendKey:
        pha
        jsr     SetupSlotPtr
        jsr     AckReset
        ldy     #REG_DATA_PORT
        pla
        sta     ($00),y             ; Send key ($F1 init, $00 none, $80+ASCII)
        lda     #CMD_BOOT_UI
        jsr     ExecCmdWait
        ldy     #REG_DATA_PORT
        lda     ($00),y             ; Return code: bit7=BEEP, bit6=40COL, bits0..5=mode
        sta     var_ui_ret
        bpl     @NoBeep
        jsr     PlayErrorBeep
@NoBeep:
        lda     var_ui_ret
        and     #$3F
        bne     :+
        jmp     @UiDone
:       cmp     #$02
        bne     :+
        jmp     @UiAckPoll
:

        ; Apply 40-col / 80-col hardware mode switch before drawing
        lda     var_ui_ret
        and     #$40
        bne     @Want40Col
        lda     var_ui_80col
        bne     @ModeReady
        sta     $C00D               ; SET80COL
        sta     $C00F               ; SETALTCHAR
        sta     $C001               ; SET80STORE
        sta     $C054               ; PAGE2OFF
        lda     #$01
        sta     var_ui_80col
        bra     @ModeReady
@Want40Col:
        lda     var_ui_80col
        beq     @ModeReady
        sta     $C054               ; PAGE2OFF (Main)
        sta     $C00C               ; CLR80COL
        sta     $C000               ; CLR80STORE
        sta     $C00F               ; SETALTCHAR
        stz     var_ui_80col
@ModeReady:
        lda     var_ui_ret
        and     #$3F
        cmp     #$03
        beq     @UiRowUpdate

        ; CONFIG_RET_FULL_UPDATE (1): redraw all 24 rows (40 or 80 cols)
        ldx     #$00
@UiFullRowLoop:
        lda     RowAddrLo,x
        sta     $02
        lda     RowAddrHi,x
        sta     $03
        jsr     DrawUiRow
        inx
        cpx     #24
        bne     @UiFullRowLoop
        jmp     @UiAckPoll

@UiRowUpdate:
        ; CONFIG_RET_ROW_UPDATE (3): [num_dirty] + ([row_idx][40B or 80B])*
        ldy     #REG_DATA_PORT
        lda     ($00),y
        sta     var_row_cnt
        beq     @UiAckPoll
@UiRowLoop:
        ldy     #REG_DATA_PORT
        lda     ($00),y
        tax
        lda     RowAddrLo,x
        sta     $02
        lda     RowAddrHi,x
        sta     $03
        jsr     DrawUiRow
        dec     var_row_cnt
        bne     @UiRowLoop

@UiAckPoll:
        jsr     AckDone
        lda     $C000               ; KBD
        bpl     @UiNoKey
        sta     $C010               ; KBDSTRB
        jmp     @UiSendKey
@UiNoKey:
        lda     #$00
        jmp     @UiSendKey

@UiDone:
        jsr     AckDone

        ; (a) Issue CMD_BOOT_MOUNT ($04) to connect AFP and mount boot volume
        jsr     SetupSlotPtr
        jsr     AckReset
        lda     #CMD_BOOT_MOUNT
        jsr     ExecCmdWait
        ldy     #REG_DATA_PORT
        lda     ($00),y             ; status
        beq     :+
        cmp     #$FE
        bne     @NotAtinitErr
        jmp     @AtinitErr
@NotAtinitErr:
        jmp     @MountErr
:
        ; Read initial prefix ("/<VOL>/...") into BOOT_PFX_BUF
        lda     ($00),y             ; pfx_len
        sta     BOOT_PFX_BUF
        bne     :+
        jmp     @MountPfxErr
:
        sta     var_tmp
        ldx     #$01
@ReadPfxLoop:
        lda     ($00),y
        sta     BOOT_PFX_BUF,x
        inx
        dec     var_tmp
        bne     @ReadPfxLoop

        ; Read startup program path into BOOT_SYS_BUF
        lda     ($00),y             ; sys_len
        sta     BOOT_SYS_BUF
        bne     :+
        jmp     @MountPfxErr
:
        sta     var_tmp
        ldx     #$01
@ReadSysLoop:
        lda     ($00),y
        sta     BOOT_SYS_BUF,x
        inx
        dec     var_tmp
        bne     @ReadSysLoop

        ; Read launch mode flag (bit0: 1=ATINIT mode)
        lda     ($00),y
        sta     var_launch_mode
        jsr     AckDone

        ; (b) Load unpatched PRODOS binary to $2000 via CMD_BOOT_PRODOS ($02)
        lda     #$00
        sta     var_dst_lo
        sta     var_chunk_lo
        sta     var_chunk_hi
        lda     #>$2000
        sta     var_dst_hi

@ChunkLoop:
        jsr     SetupSlotPtr
        jsr     AckReset
        ldy     #REG_DATA_PORT
        lda     var_chunk_lo
        sta     ($00),y
        lda     var_chunk_hi
        sta     ($00),y
        lda     #CMD_BOOT_PRODOS
        jsr     ExecCmdWait

        ldy     #REG_DATA_PORT
        lda     ($00),y             ; status
        beq     :+
        jmp     @ChunkErr
:
        lda     ($00),y             ; len_lo
        sta     var_len_lo
        lda     ($00),y             ; len_hi
        sta     var_len_hi
        ora     var_len_lo
        bne     :+
        jmp     ProdosEof
:

        ; Copy var_len bytes from $CsD0 to (var_dst)
        lda     var_dst_lo
        sta     $02
        lda     var_dst_hi
        sta     $03
        ldx     #$00                ; Use ($02,x) for destination
@CopyByte:
        ldy     #REG_DATA_PORT
        lda     ($00),y
        sta     ($02,x)
        inc     $02
        bne     :+
        inc     $03
:       lda     var_len_lo
        bne     :+
        dec     var_len_hi
:       dec     var_len_lo
        lda     var_len_lo
        ora     var_len_hi
        bne     @CopyByte

        lda     $02
        sta     var_dst_lo
        lda     $03
        sta     var_dst_hi

        inc     var_chunk_lo
        bne     :+
        inc     var_chunk_hi
:       jsr     AckDone
        bra     @ChunkLoop

@AtinitErr:
        jsr     AckDone
        jsr     DrawAtinitBox
        ldy     #9
        ldx     #15
        lda     #<AtinitErr1
        sta     $04
        lda     #>AtinitErr1
        jsr     Draw80Str
        ldy     #10
        ldx     #15
        lda     #<AtinitErr2
        sta     $04
        lda     #>AtinitErr2
        jsr     Draw80Str
        ldy     #12
        ldx     #60
        lda     #<AtinitOkMsg
        sta     $04
        lda     #>AtinitOkMsg
        jsr     Draw80Str
        lda     #$4D                ; MouseText Return glyph
        jsr     Put80Char
        jsr     PlayErrorBeep
        jmp     WaitAnyKey

@MountErr:
        lda     ($00),y             ; stage_id
        sta     var_err_hi
        lda     ($00),y             ; detail_code
        sta     var_err_lo
        jsr     AckDone
        lda     #$00
        bra     BootError

@MountPfxErr:
        lda     #$03
        sta     var_err_hi
        stz     var_err_lo
        jsr     AckDone
        lda     #$00
        bra     BootError

@ChunkErr:
        lda     ($00),y             ; stage_id
        sta     var_err_hi
        lda     ($00),y             ; detail_code
        sta     var_err_lo
        jsr     AckDone
        lda     #$01

BootError:
        pha
        jsr     Init40ColScreen
        pla
        tax
        lda     ErrMsgOff,x
        tax
@ErrPrintLoop:
        lda     ErrMsgs,x
        beq     @ErrCode
        ora     #$80
        jsr     $FDED               ; COUT
        inx
        bra     @ErrPrintLoop
@ErrCode:
        lda     #$BA                ; ':'
        jsr     $FDED
        lda     var_err_hi
        jsr     PrintHexByte
        lda     var_err_lo
        jsr     PrintHexByte
@ErrPrompt:
        lda     #$8D                ; CR
        jsr     $FDED
        jsr     $FDED
        ldx     #$00
@PromptLoop:
        lda     ErrPromptMsg,x
        beq     WaitAnyKey
        ora     #$80
        jsr     $FDED               ; COUT
        inx
        bra     @PromptLoop
WaitAnyKey:
        lda     $C000               ; KBD
        bpl     WaitAnyKey
        sta     $C010               ; KBDSTRB
        ldx     #$FF
        txs
        cli
        jmp     RetryWizard


        .include "boot_runner_prodos.s"
        .include "boot_runner_ui.s"
