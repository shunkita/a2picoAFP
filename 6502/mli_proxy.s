;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2pico MLI Through Proxy Dispatch Engine (6502/mli_proxy.s)
; Target Architecture: Apple II Host / RP2350 RPC Protocol
; Encoding:            100% Pure 7-bit ASCII
; Assembler:           ca65 (cc65 toolchain)
; CPU Target:          65C02
;
; Implements the minimal Through Proxy protocol (Through Proxy Specification):
;   Request:  [Call ID (1B)][Param Block Raw (N bytes)][Variable Payload...]
;   Response: [ProDOS Err (1B)][Updated Param Block Raw (N bytes)][Output Data Len (2B LE)][Payload...]
;
; Slot addressing uses absolute-modifier jump tables with ZERO memory variables.
; ==============================================================================

.IFNDEF MLI_PROXY_S
MLI_PROXY_S = 1

.include "a2pico_io.s"

; ------------------------------------------------------------------------------
; Zero Page Working Registers
; ------------------------------------------------------------------------------
.IFNDEF PARAM_PTR_LO
PARAM_PTR_LO    := $02          ; Parameter block pointer low byte
.ENDIF
.IFNDEF PARAM_PTR_HI
PARAM_PTR_HI    := $03          ; Parameter block pointer high byte
.ENDIF
.IFNDEF BUF_PTR_LO
BUF_PTR_LO      := $04          ; Data / pathname buffer pointer low byte
.ENDIF
.IFNDEF BUF_PTR_HI
BUF_PTR_HI      := $05          ; Data / pathname buffer pointer high byte
.ENDIF
.IFNDEF PROXY_CALL_ID
PROXY_CALL_ID   := $06          ; Preserved Call ID
.ENDIF
.IFNDEF PROXY_PARAM_CNT
PROXY_PARAM_CNT := $07          ; Total parameter bytes (param_count + 1)
.ENDIF
.IFNDEF PROXY_LEN_LO
PROXY_LEN_LO    := $08          ; Stream length counter low byte
.ENDIF
.IFNDEF PROXY_LEN_HI
PROXY_LEN_HI    := $09          ; Stream length counter high byte
.ENDIF
.IFNDEF PROXY_ERR_CODE
PROXY_ERR_CODE  := $0A          ; Preserved ProDOS error code
.ENDIF

; ------------------------------------------------------------------------------
; Pipeline Action Descriptors
; ------------------------------------------------------------------------------
IN_NONE         = $00
IN_PASCAL_1     = $01           ; Pascal string at offset +1
IN_PASCAL_2     = $02           ; Two Pascal strings: offset +1 then offset +3
IN_WRITE_BUF    = $03           ; Buffer at offset +2, count at offset +4..+5

OUT_NONE        = $00
OUT_BUF_OFF_1   = $01           ; Target buffer at offset +1
OUT_BUF_OFF_2   = $02           ; Target buffer at offset +2

; ------------------------------------------------------------------------------
; Symmetric IN / OUT Descriptor Tables (18 entries each, for Call ID $C0..$D1)
; ------------------------------------------------------------------------------
IN_DESCR_TABLE:
        .byte   IN_PASCAL_1     ; $C0 CREATE
        .byte   IN_PASCAL_1     ; $C1 DESTROY
        .byte   IN_PASCAL_2     ; $C2 RENAME
        .byte   IN_PASCAL_1     ; $C3 SET_FILE_INFO
        .byte   IN_PASCAL_1     ; $C4 GET_FILE_INFO
        .byte   IN_NONE         ; $C5 ON_LINE
        .byte   IN_PASCAL_1     ; $C6 SET_PREFIX
        .byte   IN_NONE         ; $C7 GET_PREFIX
        .byte   IN_PASCAL_1     ; $C8 OPEN
        .byte   IN_NONE         ; $C9 NEWLINE
        .byte   IN_NONE         ; $CA READ
        .byte   IN_WRITE_BUF    ; $CB WRITE
        .byte   IN_NONE         ; $CC CLOSE
        .byte   IN_NONE         ; $CD FLUSH
        .byte   IN_NONE         ; $CE SET_MARK
        .byte   IN_NONE         ; $CF GET_MARK
        .byte   IN_NONE         ; $D0 SET_EOF
        .byte   IN_NONE         ; $D1 GET_EOF

OUT_DESCR_TABLE:
        .byte   OUT_NONE        ; $C0 CREATE
        .byte   OUT_NONE        ; $C1 DESTROY
        .byte   OUT_NONE        ; $C2 RENAME
        .byte   OUT_NONE        ; $C3 SET_FILE_INFO
        .byte   OUT_NONE        ; $C4 GET_FILE_INFO
        .byte   OUT_BUF_OFF_2   ; $C5 ON_LINE
        .byte   OUT_NONE        ; $C6 SET_PREFIX
        .byte   OUT_BUF_OFF_1   ; $C7 GET_PREFIX
        .byte   OUT_NONE        ; $C8 OPEN
        .byte   OUT_NONE        ; $C9 NEWLINE
        .byte   OUT_BUF_OFF_2   ; $CA READ
        .byte   OUT_NONE        ; $CB WRITE
        .byte   OUT_NONE        ; $CC CLOSE
        .byte   OUT_NONE        ; $CD FLUSH
        .byte   OUT_NONE        ; $CE SET_MARK
        .byte   OUT_NONE        ; $CF GET_MARK
        .byte   OUT_NONE        ; $D0 SET_EOF
        .byte   OUT_NONE        ; $D1 GET_EOF

PARAM_SIZE_TABLE:
        .byte   12              ; $C0 CREATE
        .byte   3               ; $C1 DESTROY
        .byte   5               ; $C2 RENAME
        .byte   12              ; $C3 SET_FILE_INFO
        .byte   18              ; $C4 GET_FILE_INFO
        .byte   4               ; $C5 ON_LINE
        .byte   3               ; $C6 SET_PREFIX
        .byte   3               ; $C7 GET_PREFIX
        .byte   6               ; $C8 OPEN
        .byte   4               ; $C9 NEWLINE
        .byte   8               ; $CA READ
        .byte   8               ; $CB WRITE
        .byte   2               ; $CC CLOSE
        .byte   2               ; $CD FLUSH
        .byte   5               ; $CE SET_MARK
        .byte   5               ; $CF GET_MARK
        .byte   5               ; $D0 SET_EOF
        .byte   5               ; $D1 GET_EOF

; ------------------------------------------------------------------------------
; Subroutine: MLI_PROXY_DISPATCH
; Input:  A = Call ID ($C0..$D1)
;         X = Slot Table Index ((Slot - 1) * 2 = 0, 2, 4, 6, 8, 10, 12)
;         PARAM_PTR_LO/HI = Caller parameter block
; Output: A = ProDOS error code ($00 on success)
;         Carry: Clear on success, Set on error
; Note:   ZERO memory variables used for slot addressing.
; ------------------------------------------------------------------------------
.PROC MLI_PROXY_DISPATCH
        sta     PROXY_CALL_ID

        ; 1. Write Call ID to $CsD0
        jsr     A2PICO_WRITE_DATA

        ; 2. Resolve parameter block total byte length from PARAM_SIZE_TABLE
        sec
        sbc     #$C0
        tay
        lda     PARAM_SIZE_TABLE,y
        sta     PROXY_PARAM_CNT

        ; 3. Stream verbatim parameter block (N bytes) to $CsD0
        ldy     #$00
@SendParamLoop:
        lda     (PARAM_PTR_LO),y
        phy
        jsr     A2PICO_WRITE_DATA
        ply
        iny
        cpy     PROXY_PARAM_CNT
        bne     @SendParamLoop

        ; 4. Table-driven IN variable payload streaming
        lda     PROXY_CALL_ID
        sec
        sbc     #$C0
        tay
        lda     IN_DESCR_TABLE,y
        beq     @TriggerExec

        cmp     #IN_PASCAL_1
        bne     @CheckPascal2
        ldy     #$01
        jsr     SendPascalStringFromOffset
        bra     @TriggerExec

@CheckPascal2:
        cmp     #IN_PASCAL_2
        bne     @CheckWriteBuf
        ldy     #$01
        jsr     SendPascalStringFromOffset
        ldy     #$03
        jsr     SendPascalStringFromOffset
        bra     @TriggerExec

@CheckWriteBuf:
        ; IN_WRITE_BUF: Buffer at offset +2, count at offset +4..+5
        ldy     #$02
        jsr     LoadBufPtrFromParam
        ldy     #$04
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_LO
        iny
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_HI
        jsr     StreamBufferToPort

@TriggerExec:
        ; 5. Trigger execution: $CsEE = $41
        lda     #$41
        jsr     A2PICO_WRITE_CMD

        ; 6. Poll for completion ($Cs89 == $18)
        jsr     A2PICO_WAIT_DONE
        bcc     @ExecOk

        ; Bus timeout occurred: ACK and return error $28
        lda     #$18
        jsr     A2PICO_WRITE_ACK
        lda     #$28            ; ProDOS Device I/O Error
        sec
        rts

@ExecOk:
        ; 7. Read ProDOS Err (1B) from $CsD0
        jsr     A2PICO_READ_DATA
        sta     PROXY_ERR_CODE

        ; 8. Read Updated Param Block Raw from $CsD0 and write back to caller RAM
        ldy     #$00
@RecvParamLoop:
        phy
        jsr     A2PICO_READ_DATA
        ply
        sta     (PARAM_PTR_LO),y
        iny
        cpy     PROXY_PARAM_CNT
        bne     @RecvParamLoop

        ; 9. Read Output Data Len (2B LE) from $CsD0
        jsr     A2PICO_READ_DATA
        sta     PROXY_LEN_LO
        jsr     A2PICO_READ_DATA
        sta     PROXY_LEN_HI

        ; If Output Data Len == 0, skip payload reception
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        beq     @FinishAck

        ; Resolve target buffer from OUT_DESCR_TABLE
        lda     PROXY_CALL_ID
        sec
        sbc     #$C0
        tay
        lda     OUT_DESCR_TABLE,y
        beq     @FinishAck

        tay
        jsr     LoadBufPtrFromParam
        jsr     StreamPortToBuffer

@FinishAck:
        ; 10. Send Handshake Acknowledge ($CsA9 = $18)
        lda     #$18
        jsr     A2PICO_WRITE_ACK

        lda     PROXY_ERR_CODE
        beq     @Success
        sec
        rts

@Success:
        lda     #$00
        clc
        rts
.ENDPROC

; ------------------------------------------------------------------------------
; Helper: LoadBufPtrFromParam
; Loads 16-bit address from (PARAM_PTR + Y) into BUF_PTR_LO/HI.
; ------------------------------------------------------------------------------
.PROC LoadBufPtrFromParam
        lda     (PARAM_PTR_LO),y
        sta     BUF_PTR_LO
        iny
        lda     (PARAM_PTR_LO),y
        sta     BUF_PTR_HI
        rts
.ENDPROC

; ------------------------------------------------------------------------------
; Helper: SendPascalStringFromOffset
; Dereferences Pascal string at (PARAM_PTR + Y), sends length L, then streams L bytes.
; ------------------------------------------------------------------------------
.PROC SendPascalStringFromOffset
        jsr     LoadBufPtrFromParam
        ldy     #$00
        lda     (BUF_PTR_LO),y  ; Length byte L
        jsr     A2PICO_WRITE_DATA ; Send length byte
        ldy     #$00
        lda     (BUF_PTR_LO),y  ; Length byte L
        beq     @Done
        sta     PROXY_LEN_LO
        stz     PROXY_LEN_HI
        inc     BUF_PTR_LO
        bne     StreamBufferToPort
        inc     BUF_PTR_HI
        bra     StreamBufferToPort
@Done:
        rts
.ENDPROC

; ------------------------------------------------------------------------------
; Helper: StreamBufferToPort
; Streams PROXY_LEN bytes from (BUF_PTR) to $CsD0.
; ------------------------------------------------------------------------------
.PROC StreamBufferToPort
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        beq     @Done
        ldy     #$00
@Loop:
        lda     (BUF_PTR_LO),y
        phy
        jsr     A2PICO_WRITE_DATA
        ply
        iny
        bne     :+
        inc     BUF_PTR_HI
:
        lda     PROXY_LEN_LO
        bne     :+
        dec     PROXY_LEN_HI
:       dec     PROXY_LEN_LO
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        bne     @Loop
@Done:
        rts
.ENDPROC

; ------------------------------------------------------------------------------
; Helper: StreamPortToBuffer
; Reads PROXY_LEN bytes from $CsD0 into (BUF_PTR).
; ------------------------------------------------------------------------------
.PROC StreamPortToBuffer
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        beq     @Done
        ldy     #$00
@Loop:
        phy
        jsr     A2PICO_READ_DATA
        ply
        sta     (BUF_PTR_LO),y
        iny
        bne     :+
        inc     BUF_PTR_HI
:
        lda     PROXY_LEN_LO
        bne     :+
        dec     PROXY_LEN_HI
:       dec     PROXY_LEN_LO
        lda     PROXY_LEN_LO
        ora     PROXY_LEN_HI
        bne     @Loop
@Done:
        rts
.ENDPROC

.ENDIF ; MLI_PROXY_S
