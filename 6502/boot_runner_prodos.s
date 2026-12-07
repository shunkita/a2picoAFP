;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Boot Runner - ProDOS Init, Hook & Launch (6502/boot_runner_prodos.s)
; Included by 6502/boot_runner.s
; ==============================================================================

ProdosEof:
        jsr     AckDone

        ; (c) Execute ProDOS kernel initialization ($2003 -> RTS return mode)
        jsr     PRODOS_INIT

        ; (d.1) Fetch local ON_LINE(0) records via original ProDOS $BF00
        lda     #$00
        sta     var_online_len
        lda     PRODOS_MLI_ENTRY
        cmp     #$4C                ; Verify $BF00 holds JMP
        bne     @SkipOnline
        lda     PRODOS_DEVCNT
        cmp     #$FF
        beq     @SkipOnline
        jsr     PRODOS_MLI_ENTRY
        .byte   $C5                 ; ON_LINE
        .word   p_online
        bcs     @SkipOnline
        ldx     #$00
@CountOnline:
        lda     LOCAL_ONLINE_BUF,x
        beq     @OnlineDone
        txa
        clc
        adc     #$10
        tax
        cpx     #$E0
        bcc     @CountOnline
@OnlineDone:
        stx     var_online_len

@SkipOnline:
        ; (d.2) Read original $BF01..$BF02 vector before installing hook
        lda     PRODOS_MLI_ENTRY+1
        sta     var_orig_mli_lo
        lda     PRODOS_MLI_ENTRY+2
        sta     var_orig_mli_hi

        ; (d.3) Register AFP virtual unit & patch rom_ram bypass via CMD_REGISTER_UNIT ($01)
        jsr     SetupSlotPtr
        jsr     AckReset
        ldy     #REG_DATA_PORT
        lda     PRODOS_DEVCNT
        sta     ($00),y
        cmp     #$FF
        beq     @SendOnline
        cmp     #$0E
        bcs     @SendOnline
        clc
        adc     #$01
        sta     var_tmp
        ldx     #$00
@SendDevLst:
        lda     PRODOS_DEVLST,x
        sta     ($00),y
        inx
        cpx     var_tmp
        bcc     @SendDevLst

@SendOnline:
        lda     var_online_len
        sta     ($00),y
        beq     @IssueRegUnit
        ldx     #$00
@SendOnlineLoop:
        lda     LOCAL_ONLINE_BUF,x
        sta     ($00),y
        inx
        cpx     var_online_len
        bcc     @SendOnlineLoop

@IssueRegUnit:
        ; Append original $BF01..$BF02 vector (LO, HI) for RP2350 rom_ram patch
        lda     var_orig_mli_lo
        sta     ($00),y
        lda     var_orig_mli_hi
        sta     ($00),y

        lda     #CMD_REGISTER_UNIT
        jsr     ExecCmdWait
        ldy     #REG_DATA_PORT
        lda     ($00),y             ; count (0..14)
        beq     @RegUnitDoneRead
        cmp     #$0F
        bcc     :+
        lda     #$0E                ; Clamp to 14 max
:       sta     var_tmp
        ldx     #$00
@ReadUnitLoop:
        lda     ($00),y
        sta     LOCAL_ONLINE_BUF,x
        inx
        cpx     var_tmp
        bcc     @ReadUnitLoop
        bra     @AckAndInstall
@RegUnitDoneRead:
        stz     var_tmp
@AckAndInstall:
        jsr     AckDone

        ; (d.4) Install $BF00 -> JMP $Cs14 hook ONLY after rom_ram bypass vector is patched
        php
        sei
        lda     #$4C                ; JMP opcode
        sta     PRODOS_MLI_ENTRY+0
        lda     #$14                ; SlotMliEntry low ($Cs14)
        sta     PRODOS_MLI_ENTRY+1
        lda     var_slot_hi         ; $Cs
        sta     PRODOS_MLI_ENTRY+2

        ; Update $BF30 (DEVNUM = unit_0), $BF31 (DEVCNT), $BF32+ (DEVLST)
        lda     var_tmp
        beq     @RestoreIrq
        lda     LOCAL_ONLINE_BUF
        beq     @RestoreIrq
        sta     PRODOS_DEVNUM
        ldx     #$00
@AddDevLstLoop:
        lda     LOCAL_ONLINE_BUF,x
        beq     @NextUnit
        and     #$F0
        ora     #$04
        pha
        lda     PRODOS_DEVCNT
        cmp     #$FF
        bne     @NotEmpty
        lda     #$00
        beq     @SetCnt
@NotEmpty:
        cmp     #$0D
        bcs     @FullDevLst
        clc
        adc     #$01
@SetCnt:
        sta     PRODOS_DEVCNT
        tay
        pla
        sta     PRODOS_DEVLST,y
@NextUnit:
        inx
        cpx     var_tmp
        bcc     @AddDevLstLoop
        bra     @RestoreIrq
@FullDevLst:
        pla
@RestoreIrq:
        plp

        ; (d.5) Sync ProDOS date/time ($BF90..$BF93) via MLI GET_TIME ($82)
        ;       Bypasses automatically to host if MACHID ($BF98) bit 0 == 1.
        jsr     PRODOS_MLI_ENTRY
        .byte   MLI_CMD_GET_TIME
        .word   $0000

@AfterUnitReg:
        ; (e) If ATINIT mode, clear 80-col screen (Main + Aux) and show MouseText box
        lda     var_launch_mode
        and     #$01
        beq     @DoSetPrefix
        jsr     Clear80ColScreen
        jsr     DrawAtinitBox
        ldy     #9
        ldx     #15
        lda     #<LaunchMsg
        sta     $04
        lda     #>LaunchMsg
        jsr     Draw80Str
        ldy     #11
        jsr     SetRowPtr80
        ldx     #15
        lda     #$01
        sta     var_col
@LaunchPathLoop:
        lda     var_col
        cmp     BOOT_SYS_BUF
        beq     :+
        bcs     @DoSetPrefix
:       phx
        tax
        lda     BOOT_SYS_BUF,x
        ora     #$80
        plx
        jsr     Put80Char
        inx
        inc     var_col
        bra     @LaunchPathLoop

@DoSetPrefix:
        ; (f) Execute SET_PREFIX ($C6); on failure fallback to parent dir of BOOT_SYS_BUF
        jsr     PRODOS_MLI_ENTRY
        .byte   $C6                 ; SET_PREFIX
        .word   p_set_prefix
        bcc     @DoOpenStartup
        ldx     BOOT_SYS_BUF
        beq     @BootErrJmp
@FindSlashLoop:
        lda     BOOT_SYS_BUF,x
        cmp     #$2F                ; '/'
        beq     @CopyParentPfx
        dex
        bne     @FindSlashLoop
        bra     @BootErrJmp
@CopyParentPfx:
        stx     BOOT_PFX_BUF
@CopyParentLoop:
        lda     BOOT_SYS_BUF,x
        sta     BOOT_PFX_BUF,x
        dex
        bne     @CopyParentLoop
        jsr     PRODOS_MLI_ENTRY
        .byte   $C6                 ; SET_PREFIX (fallback parent dir)
        .word   p_set_prefix
        bcs     @BootErrJmp

@DoOpenStartup:
        ; (g) Execute OPEN ($C8) -> READ ($CA -> $2000) -> CLOSE ($CC) on BOOT_SYS_BUF
        jsr     PRODOS_MLI_ENTRY
        .byte   $C8                 ; OPEN
        .word   p_open
        bcs     @BootErrJmp

        lda     p_open_ref
        sta     p_read_ref
        sta     p_close_ref

        jsr     PRODOS_MLI_ENTRY
        .byte   $CA                 ; READ
        .word   p_read
        bcc     @DoClose
        cmp     #$4C                ; EOF is normal completion
        bne     @CloseAndErr

@DoClose:
        jsr     PRODOS_MLI_ENTRY
        .byte   $CC                 ; CLOSE
        .word   p_close

        ; (g) Switch LC to Motherboard ROM, init 40-col text, reset stack, JMP $2000
        jsr     Init40ColScreen
        ldx     #$FF
        txs
        cli
        jmp     PRODOS_START

@BootErrJmp:
        stz     var_err_hi
        sta     var_err_lo
        lda     #$02
        jmp     BootError

@CloseAndErr:
        stz     var_err_hi
        sta     var_err_lo
        jsr     PRODOS_MLI_ENTRY
        .byte   $CC
        .word   p_close
        lda     #$03
        jmp     BootError

