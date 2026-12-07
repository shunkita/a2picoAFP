;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP MLI Relay Core (6502/rom_mli_core.s)
; Included by 6502/rom.s ($C8D0..$CBFF)
; ==============================================================================

; ==============================================================================
; $C8D0: LC8D0 ProDOS MLI Relay ($CsA9 / $CsD0 / $CsEE=$41 / $Cs89 Protocol)
; ==============================================================================
LC8D0:
        ; Preserve working zero-page registers ($FE, $FD, $02..$0A) (11 bytes)
        lda     CALLER_RET_HI   ; $FE
        pha
        lda     CALLER_RET_LO   ; $FD
        pha
        lda     PARAM_PTR_LO    ; $02
        pha
        lda     PARAM_PTR_HI    ; $03
        pha
        lda     BUF_PTR_LO      ; $04
        pha
        lda     BUF_PTR_HI      ; $05
        pha
        lda     PROXY_CALL_ID   ; $06
        pha
        lda     PROXY_PARAM_CNT ; $07
        pha
        lda     PROXY_LEN_LO    ; $08
        pha
        lda     PROXY_LEN_HI    ; $09
        pha
        lda     PROXY_ERR_CODE  ; $0A
        pha
        sei

        ; --- Step 1: Capture Caller Stack Frame ---
        ; Stack: $0A($0101)..$FE($010B), $FB($010C), $FC($010D),
        ;        X($010E), Y($010F), A($0110), P($0111), Ret_LO($0112), Ret_HI($0113)
        tsx
        lda     $0112,x
        sta     CALLER_RET_LO
        lda     $0113,x
        sta     CALLER_RET_HI

        ; Extract inline Call ID (+1) and Parameter Block Pointer (+2/+3)
        ldy     #$01
        lda     (CALLER_RET_LO),y
        sta     PROXY_CALL_ID
        iny
        lda     (CALLER_RET_LO),y
        sta     PARAM_PTR_LO
        iny
        lda     (CALLER_RET_LO),y
        sta     PARAM_PTR_HI

        ; --- Step 2: Reset Dataport Buffer Indices ($CsA9 = $00) ---
        ldy     #REG_HANDSHAKE_ACK
        lda     #$00
        sta     (SLOT_PTR_LO),y

        ; --- Step 3: Stream Request Packet to $CsD0 ---
        ; 3a. Write Call ID (1 byte)
        ldy     #REG_DATA_PORT
        lda     PROXY_CALL_ID
        sta     (SLOT_PTR_LO),y

        ; Check if Call ID is PFI ($42), Extended MLI ($43/$44), or MLI ($C0..$D1)
        cmp     #$42
        beq     @GoPreparePfi
        cmp     #$43
        beq     @Prepare43
        cmp     #$44
        beq     @Prepare44
        cmp     #$82
        beq     @Prepare82
        cmp     #$C0
        bcc     @UnsupportedCall
        cmp     #$D2
        bcs     @UnsupportedCall

        ; 3b. Stream raw parameter block (psize bytes)
        sec
        sbc     #$C0
        tax
        lda     PARAM_SIZE_TABLE,x
        sta     PROXY_PARAM_CNT

        jsr     SendParamBlock

        ; 3c. Stream variable input payload (IN_DESCR_TABLE)
        lda     PROXY_CALL_ID
        sec
        sbc     #$C0
        tax
        lda     IN_DESCR_TABLE,x
        beq     @TriggerExec

        cmp     #$01            ; IN_PASCAL_1
        bne     @CheckPascal2
        ldy     #$01
        jsr     SendPascalFromOffset
        bra     @TriggerExec

@GoPreparePfi:
        jmp     PfiPrepareAndSend

@Prepare43:
        jmp     SendSpecialOpen43
@Prepare44:
        lda     #$0C            ; $44 Byte Range Lock (12 bytes)
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        bra     @TriggerExec
@Prepare82:
        jmp     SendGetTimeIn

@CheckPascal2:
        cmp     #$02            ; IN_PASCAL_2
        bne     @CheckWriteBuf
        ldy     #$01
        jsr     SendPascalFromOffset
        ldy     #$03
        jsr     SendPascalFromOffset
        bra     @TriggerExec

@CheckWriteBuf:
        ; IN_WRITE_BUF: buffer at +2/+3, request_count at +4/+5
        ldy     #$02
        jsr     LoadBufPtrFromParam
        ldy     #$04
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_LO
        iny
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_HI
        jsr     StreamBufferToPort
        bra     @TriggerExec

@UnsupportedCall:
        lda     #$00
        sta     PROXY_PARAM_CNT

        ; --- Step 4: Trigger Execution ($CsEE = $41) and Poll $Cs89 Bit 7 ---
@TriggerExec:
LC8D0_TriggerExec:
        ldy     #REG_CMD_STATUS
        lda     #CMD_TRIGGER_EXEC
        sta     (SLOT_PTR_LO),y

        ldy     #REG_BOARD_STATUS
@WaitBusy:
        lda     (SLOT_PTR_LO),y
        bmi     @WaitBusy

        ; --- Step 5: Read First Response Byte ($CsD0), Sync Global Page if Bit 7=1, Check BYPASS ---
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        bpl     @NoGlobalSync
        ldx     PROXY_CALL_ID
        cpx     #$42
        bne     @DoGlobalSync
        cmp     #$80                    ; PFI uses sync header only for $80 (DEVLST sync)
        bne     @NoGlobalSync           ; Keep PFI error codes (e.g. $88) intact
@DoGlobalSync:
        and     #$7F
        pha                             ; Save masked Status Byte
        lda     (SLOT_PTR_LO),y         ; Read Sync Flags (Bit 0: $BF9A, Bit 1: $BF30)
        tax
        lda     (SLOT_PTR_LO),y         ; Read PFIXPTR Value
        pha
        txa
        and     #SYNC_FLAG_PFIXPTR
        beq     @SkipSyncPfix
        pla
        sta     PRODOS_PFIXPTR
        bra     @CheckSyncDev
@SkipSyncPfix:
        pla
@CheckSyncDev:
        lda     (SLOT_PTR_LO),y         ; Read DEVNUM Value
        pha
        txa
        and     #SYNC_FLAG_DEVNUM
        beq     @SkipSyncDev
        pla
        sta     PRODOS_DEVNUM
        bra     @CheckSyncDevlst
@SkipSyncDev:
        pla
@CheckSyncDevlst:
        txa
        and     #(SYNC_FLAG_DEVLST_HIDE | SYNC_FLAG_DEVLST_SHOW)
        beq     @FinishGlobalSync
        jsr     ApplyDevlstSync
@FinishGlobalSync:
        pla                             ; Restore masked Status Byte
@NoGlobalSync:
        cmp     #CMD_STATUS_BYPASS
        bne     @NotBypass
        jmp     LC8D0_DoBypass
@NotBypass:

        ; ======================================================================
        ; Case A: Request Processed by a2picoAFP (HIT)
        ; ======================================================================
        sta     PROXY_ERR_CODE

        lda     PROXY_CALL_ID
        cmp     #$42
        beq     @SupportedResp
        cmp     #$43
        beq     @SupportedResp
        cmp     #$44
        beq     @SupportedResp
        cmp     #$82
        beq     @SupportedResp
        cmp     #$C0
        bcc     LC8D0_AckHit
        cmp     #$D2
        bcs     LC8D0_AckHit
@SupportedResp:
        lda     PROXY_PARAM_CNT
        beq     @CheckGetTimeResp

        ; Read updated parameter block back to caller RAM
        ldy     #$00
@RecvParamLoop:
        phy
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        ply
        sta     (PARAM_PTR_LO),y
        iny
        cpy     PROXY_PARAM_CNT
        bne     @RecvParamLoop

        ; Read Output Data Len (2B LE)
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        sta     PROXY_LEN_LO
        lda     (SLOT_PTR_LO),y
        sta     PROXY_LEN_HI

        ora     PROXY_LEN_LO
        beq     LC8D0_AckHit

        lda     PROXY_CALL_ID
        cmp     #$42
        bne     @Check43Out
        jsr     PfiHandleOut
        bra     LC8D0_AckHit
@Check43Out:
        cmp     #$43
        bne     @CheckMliOut
        ldy     #$03            ; OUT_BUF_OFF_3 (I/O Buffer at +$03)
        bra     @CopyOutBuf
@CheckGetTimeResp:
        lda     PROXY_CALL_ID
        cmp     #$82
        bne     LC8D0_AckHit
        jsr     RecvGetTimeResp
        bra     LC8D0_AckHit
@CheckMliOut:
        cmp     #$C0
        bcc     LC8D0_AckHit
        sec
        sbc     #$C0
        tax
        lda     OUT_DESCR_TABLE,x
        beq     LC8D0_AckHit

        tay                     ; Y = 1 (OUT_BUF_OFF_1), 2 (OUT_BUF_OFF_2), or 3 (OUT_BUF_OFF_3)
@CopyOutBuf:
        jsr     LoadBufPtrFromParam
        jsr     StreamPortToBuffer

LC8D0_AckHit:
        ; Acknowledge completion ($CsA9 = $18)
        ldy     #REG_HANDSHAKE_ACK
        lda     #$18
        sta     (SLOT_PTR_LO),y

        ; Patch caller A ($0110,x) with error code and advance return address +3
        tsx
        lda     PROXY_ERR_CODE
        sta     $0110,x
        lda     $0112,x
        clc
        adc     #$03
        sta     $0112,x
        lda     $0113,x
        adc     #$00
        sta     $0113,x

        ; Restore working zero-page ($0A..$02, $FD, $FE); P is restored in SlotExitHit
        pla
        sta     PROXY_ERR_CODE
        pla
        sta     PROXY_LEN_HI
        pla
        sta     PROXY_LEN_LO
        pla
        sta     PROXY_PARAM_CNT
        pla
        sta     PROXY_CALL_ID
        pla
        sta     BUF_PTR_HI
        pla
        sta     BUF_PTR_LO
        pla
        sta     PARAM_PTR_HI
        pla
        sta     PARAM_PTR_LO
        pla
        sta     CALLER_RET_LO
        pla
        sta     CALLER_RET_HI

        ; Indirect jump to Slot ROM SlotExitHit (deactivates $CFFF safely)
        lda     #EXIT_HIT_OFF
        sta     SLOT_PTR_LO
        jmp     (SLOT_PTR_LO)

        ; ======================================================================
        ; Case B: Bypass to Original ProDOS Kernel (patched SlotExitBypass)
        ; ======================================================================
LC8D0_DoBypass:
        ; Restore working zero-page ($0A..$02, $FD, $FE); P and stack return untouched until SlotExitBypass
        pla
        sta     PROXY_ERR_CODE
        pla
        sta     PROXY_LEN_HI
        pla
        sta     PROXY_LEN_LO
        pla
        sta     PROXY_PARAM_CNT
        pla
        sta     PROXY_CALL_ID
        pla
        sta     BUF_PTR_HI
        pla
        sta     BUF_PTR_LO
        pla
        sta     PARAM_PTR_HI
        pla
        sta     PARAM_PTR_LO
        pla
        sta     CALLER_RET_LO
        pla
        sta     CALLER_RET_HI

        ; Indirect jump to Slot ROM SlotExitBypass (deactivates $CFFF safely)
        lda     #EXIT_BYPASS_OFF
        sta     SLOT_PTR_LO
        jmp     (SLOT_PTR_LO)

