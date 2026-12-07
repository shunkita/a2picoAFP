;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Dataport I/O Helpers, DEVLST Sync & MLI Tables (6502/rom_io.s)
; Included by 6502/rom.s ($C8D0..$CBFF)
; ==============================================================================

; ------------------------------------------------------------------------------
; Helpers & Tables for LC8D0
; ------------------------------------------------------------------------------
; ApplyDevlstSync: Updates ProDOS DEVCNT ($BF31) & DEVLST ($BF32..$BF3F)
; Input:  A = masked sync flags (SYNC_FLAG_DEVLST_HIDE or SYNC_FLAG_DEVLST_SHOW)
;         Y = REG_DATA_PORT ($D0), SLOT_PTR_LO/HI = $Cs00
; Uses:   PROXY_ERR_CODE ($0A) = flags, PROXY_LEN_LO ($08) = remaining count,
;         PROXY_LEN_HI ($09) = current DEVLST entry byte ((unit & $F0) | $04)
ApplyDevlstSync:
        sta     PROXY_ERR_CODE
        lda     (SLOT_PTR_LO),y         ; Read unit_count
        beq     @DevlstDone
        sta     PROXY_LEN_LO
@DevlstLoop:
        lda     (SLOT_PTR_LO),y         ; Read target DEVLST entry
        sta     PROXY_LEN_HI
        lda     PROXY_ERR_CODE
        and     #SYNC_FLAG_DEVLST_HIDE
        beq     @DoShow

        ; --- HIDE: remove matching entry, shift left, clear tail, dec DEVCNT ---
        ldx     PRODOS_DEVCNT
        bmi     @NextUnit               ; $FF = empty (0 devices)
@HideScan:
        lda     PRODOS_DEVLST,x
        cmp     PROXY_LEN_HI
        beq     @HideFound
        dex
        bpl     @HideScan
        bra     @NextUnit
@HideFound:
@ShiftLoop:
        cpx     PRODOS_DEVCNT
        bcs     @ShiftDone
        lda     PRODOS_DEVLST+1,x
        sta     PRODOS_DEVLST,x
        inx
        bra     @ShiftLoop
@ShiftDone:
        stz     PRODOS_DEVLST,x         ; Clear vacated tail slot to $00
        dec     PRODOS_DEVCNT           ; Decrement count ($00 -> $FF if empty)
        bra     @NextUnit

        ; --- SHOW: skip if duplicate or full ($0D), else append & inc DEVCNT ---
@DoShow:
        ldx     PRODOS_DEVCNT
        bmi     @ShowEmpty              ; $FF = empty -> insert at index 0
@ShowDupScan:
        lda     PRODOS_DEVLST,x
        cmp     PROXY_LEN_HI
        beq     @NextUnit               ; Already present -> skip
        dex
        bpl     @ShowDupScan
        lda     PRODOS_DEVCNT
        cmp     #$0D                    ; Max 14 entries (DEVCNT = 0..13)
        bcs     @NextUnit
        inc     PRODOS_DEVCNT
        ldx     PRODOS_DEVCNT
        lda     PROXY_LEN_HI
        sta     PRODOS_DEVLST,x
        bra     @NextUnit
@ShowEmpty:
        stz     PRODOS_DEVCNT           ; 0 -> 1 device (DEVCNT = $00)
        lda     PROXY_LEN_HI
        sta     PRODOS_DEVLST
@NextUnit:
        dec     PROXY_LEN_LO
        bne     @DevlstLoop
@DevlstDone:
        rts

SendParamBlock:
        ldy     #$00
@Loop:
        lda     (PARAM_PTR_LO),y
        phy
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        ply
        iny
        cpy     PROXY_PARAM_CNT
        bne     @Loop
        rts

LoadBufPtrFromParam:
        lda     (PARAM_PTR_LO),y
        sta     BUF_PTR_LO
        iny
        lda     (PARAM_PTR_LO),y
        sta     BUF_PTR_HI
        rts

SendPascalFromOffset:
        jsr     LoadBufPtrFromParam
        lda     BUF_PTR_LO
        ora     BUF_PTR_HI
        bne     @NonNullPath
        ldy     #REG_DATA_PORT
        lda     #$00
        sta     (SLOT_PTR_LO),y
        rts
@NonNullPath:
        ldy     #$00
        lda     (BUF_PTR_LO),y
        sta     PROXY_LEN_LO
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        lda     PROXY_LEN_LO
        beq     @PascalDone
        ldy     #$01
@PascalLoop:
        lda     (BUF_PTR_LO),y
        phy
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        ply
        iny
        dec     PROXY_LEN_LO
        bne     @PascalLoop
@PascalDone:
        rts

StreamBufferToPort:
@WrLoop:
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        beq     @WrDone
        ldy     #$00
        lda     (BUF_PTR_LO),y
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        inc     BUF_PTR_LO
        bne     :+
        inc     BUF_PTR_HI
:       lda     PROXY_LEN_LO
        bne     :+
        dec     PROXY_LEN_HI
:       dec     PROXY_LEN_LO
        bra     @WrLoop
@WrDone:
        rts

StreamPortToBuffer:
@RdLoop:
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        beq     @RdDone
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        ldy     #$00
        sta     (BUF_PTR_LO),y
        inc     BUF_PTR_LO
        bne     :+
        inc     BUF_PTR_HI
:       lda     PROXY_LEN_LO
        bne     :+
        dec     PROXY_LEN_HI
:       dec     PROXY_LEN_LO
        bra     @RdLoop
@RdDone:
        rts

PARAM_SIZE_TABLE:
        .byte   12, 3, 5, 12, 18, 4, 3, 3, 6
        .byte   4, 8, 8, 2, 2, 5, 5, 5, 5

IN_DESCR_TABLE:
        .byte   1, 1, 2, 1, 1, 0, 1, 0, 1
        .byte   0, 0, 3, 0, 0, 0, 0, 0, 0

OUT_DESCR_TABLE:
        .byte   0, 0, 0, 0, 0, 2, 0, 1, 3
        .byte   0, 2, 0, 0, 0, 0, 0, 0, 0

