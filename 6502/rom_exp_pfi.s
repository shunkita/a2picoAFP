;
; Copyright (c) 2026 a2picoAFP / a2picoFN
;
; SPDX-License-Identifier: MIT
;

; ==============================================================================
; a2picoAFP Expansion Router, Bootstrap & PFI/Ext MLI (6502/rom_exp_pfi.s)
; Included by 6502/rom.s ($CC00-$CFFF)
; ==============================================================================

; ==============================================================================
; $CC00: Expansion ROM Dispatch Router (Jumped to from Slot ROM $Cs36)
; ==============================================================================
        .res    $CC00 - *, $00

ExpDispatchEntry:
        cpy     #$09            ; Function #$09: MLI Relay Call
        beq     @GoMli
        cpy     #$08            ; Function #$08: Boot / Transient Loader Call
        beq     @GoBoot
        ; Other calls (e.g. $Cs00 char output hook): exit safely via Slot ROM
        lda     #EXIT_BOOT_OFF
        sta     SLOT_PTR_LO
        jmp     (SLOT_PTR_LO)
@GoMli:
        jmp     LC8D0
@GoBoot:
        jmp     BootstrapDownload

; ==============================================================================
; BootstrapDownload: Minimal 6502 Bulk Transfer from $CsD0 to Main RAM ($4176)
; Hardware Boundary: Replaces real card DMA channel ($8076) with $CsD0 loop
; ==============================================================================
BootstrapDownload:
        ; Initialize Apple IIe memory & display softswitches on cold boot / reset
        sta     $C000               ; CLR80STORE
        sta     $C002               ; RDMAINRAM
        sta     $C004               ; WRMAINRAM
        sta     $C006               ; CLRINTCXROM
        sta     $C008               ; SETSTDZP
        sta     $C00A               ; CLRSLOTC3ROM
        sta     $C00C               ; CLR80COL
        sta     $C00E               ; CLRALTCHAR
        bit     $C082               ; Enable Motherboard ROM read

        ; Invalidate any stale ProDOS MLI hook in Main RAM before downloading
        stz     PRODOS_MLI_ENTRY

        ; Preserve zero-page scratch locations $00..$03
        lda     $00
        pha
        lda     $01
        pha
        lda     $02
        pha
        lda     $03
        pha

        ; Wait until RP2350 Wi-Fi / Core 0 command loop is ready ($Cs89 Bit 7 == 0)
        ldy     #REG_BOARD_STATUS
@WaitCore0Ready:
        lda     (SLOT_PTR_LO),y
        bmi     @WaitCore0Ready
        and     #$40            ; Bit 6 = 1: Wi-Fi / init error -> exit safely
        bne     @Core0ErrorExit

        ; Reset dataport FIFO indices ($CsA9 = $00) before issuing trigger
        ldy     #REG_HANDSHAKE_ACK
        lda     #$00
        sta     (SLOT_PTR_LO),y

        ; Issue bootstrap download trigger ($CsEE = $80)
        lda     #CMD_BOOTSTRAP
        ldy     #REG_CMD_STATUS
        sta     (SLOT_PTR_LO),y

        ; Wait until RP2350 completes bootstrap payload preparation ($Cs89 Bit 7 == 0)
        ldy     #REG_BOARD_STATUS
@WaitReady:
        lda     (SLOT_PTR_LO),y
        bmi     @WaitReady

        ; Read length (2 bytes LE) from REG_DATA_PORT ($CsD0)
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        sta     $00             ; Scratch length low
        lda     (SLOT_PTR_LO),y
        sta     $01             ; Scratch length high

        ; Guard against zero length (prevent 64KB wrap-around overwrite) or oversized (> $07FF)
        lda     $01
        cmp     #$08
        bcs     @BootstrapAbort
        lda     $00
        ora     $01
        beq     @BootstrapAbort

        ; Destination pointer: $9000
        lda     #$00
        sta     $02
        lda     #$90
        sta     $03

@LoadLoop:
        lda     (SLOT_PTR_LO),y ; Read byte from FIFO ($CsD0)
        ldx     #$00
        sta     ($02,x)         ; Store into Main RAM ($9000+)

        inc     $02
        bne     :+
        inc     $03
:
        lda     $00
        bne     :+
        dec     $01
:       dec     $00

        lda     $00
        ora     $01
        bne     @LoadLoop

        ; Acknowledge bootstrap transfer completion ($CsA9 = $18)
        ldy     #REG_HANDSHAKE_ACK
        lda     #$18
        sta     (SLOT_PTR_LO),y

@BootstrapDone:
        ; Restore zero-page scratch locations $03..$00
        pla
        sta     $03
        pla
        sta     $02
        pla
        sta     $01
        pla
        sta     $00

        ; One-way transfer to downloaded boot runner ($FC holds $Cs)
        jmp     $9000

@BootstrapAbort:
        ; Acknowledge to reset dataport cleanly even on empty/invalid payload
        ldy     #REG_HANDSHAKE_ACK
        lda     #$18
        sta     (SLOT_PTR_LO),y

@Core0ErrorExit:
        ; Restore zero-page scratch locations $03..$00
        pla
        sta     $03
        pla
        sta     $02
        pla
        sta     $01
        pla
        sta     $00

@BootstrapExitSlot:
        ; Indirect jump to Slot ROM SlotExitBoot (deactivates $CFFF safely)
        lda     #EXIT_BOOT_OFF
        sta     SLOT_PTR_LO
        jmp     (SLOT_PTR_LO)

; ==============================================================================
; PFI ($42) Table-Driven Dispatch Helpers & Tables ($CC00..$D000 Space)
; Subcommands $2A..$3A (17 entries, index = subcmd - $2A)
; ==============================================================================
PFI_IN_NONE         = $00
PFI_IN_CMD_BUF_0A   = $01       ; $2B: ptr at +$0A, len at +$08
PFI_IN_CMD_BUF_07   = $02       ; $2C: ptr at +$07, len at +$05
PFI_IN_MOUNT_VOL    = $03       ; $2E: +$06 Pascal (+$0D Pascal if Flag bit 6=1)
PFI_IN_ACCESS       = $04       ; $32: +$09 Pascal (+$0D/$11 32B if Set)
PFI_IN_LOGIN2       = $05       ; $38: +$0A/+$08 buf + $19 Pascal + $1D Pascal

PfiPrepareAndSend:
        ldy     #$01
        lda     (PARAM_PTR_LO),y
        cmp     #$02            ; $02 GetInfo (15B, no IN buffer)
        beq     @PfiAtalk02
        cmp     #$10            ; $10 LookupName (24B, EntityName IN at +$08)
        beq     @PfiAtalk10
        cmp     #$1A            ; $1A GetMyZone (16B, no IN buffer)
        beq     @PfiAtalk1A
        cmp     #$2A
        bcc     @PfiFallback
        cmp     #$3B
        bcs     @PfiFallback
        sec
        sbc     #$2A
        tax
        lda     PFI_PARAM_LEN_TABLE,x
        bne     @PfiValidLen
@PfiFallback:
        lda     #$02            ; Send minimal 2B (Async + SubCmd) for Core 0 error
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        jmp     LC8D0_TriggerExec

@PfiAtalk02:
        lda     #$0F
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        jmp     LC8D0_TriggerExec

@PfiAtalk1A:
        lda     #$10
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        jmp     LC8D0_TriggerExec

@PfiAtalk10:
        lda     #$18
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        ldy     #$08            ; Entity Name Pointer (+$08)
        jsr     PfiSendNbpEntity
        jmp     LC8D0_TriggerExec

@PfiValidLen:
        sta     PROXY_PARAM_CNT
        phx
        jsr     SendParamBlock
        plx
        lda     PFI_IN_MODE_TABLE,x
        beq     @PfiDone
        cmp     #PFI_IN_CMD_BUF_0A
        bne     @CheckIn07
        ldy     #$0A
        jsr     LoadBufPtrFromParam
        ldy     #$08
        jsr     PfiSendLenBuf
        bra     @PfiDone
@CheckIn07:
        cmp     #PFI_IN_CMD_BUF_07
        bne     @CheckInMount
        ldy     #$07
        jsr     LoadBufPtrFromParam
        ldy     #$05
        jsr     PfiSendLenBuf
        bra     @PfiDone
@CheckInMount:
        cmp     #PFI_IN_MOUNT_VOL
        bne     @CheckInAccess
        ldy     #$06
        jsr     SendPascalFromOffset
        ldy     #$05
        lda     (PARAM_PTR_LO),y
        and     #$40            ; MountFlag bit 6: password present
        beq     @PfiDone
        ldy     #$0D
        jsr     SendPascalFromOffset
        bra     @PfiDone
@CheckInAccess:
        cmp     #PFI_IN_ACCESS
        bne     @CheckInLogin2
        ldy     #$09
        jsr     SendPascalFromOffset
        ldy     #$04
        lda     (PARAM_PTR_LO),y
        bpl     @PfiDone        ; Bit 7 == 0: Get access (no Creator/Group IN)
        pha
        and     #$40            ; Bit 6: Creator Name (32B)
        beq     @SkipCreatorIn
        ldy     #$0D
        jsr     PfiSendFixed32
@SkipCreatorIn:
        pla
        and     #$20            ; Bit 5: Group Name (32B)
        beq     @PfiDone
        ldy     #$11
        jsr     PfiSendFixed32
        bra     @PfiDone
@CheckInLogin2:
        ; PFI_IN_LOGIN2 ($38)
        ldy     #$0A
        jsr     LoadBufPtrFromParam
        ldy     #$08
        jsr     PfiSendLenBuf
        ldy     #$19
        jsr     SendPascalFromOffset
        ldy     #$1D
        jsr     SendPascalFromOffset
@PfiDone:
        jmp     LC8D0_TriggerExec

PfiSendLenBuf:
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_LO
        iny
        lda     (PARAM_PTR_LO),y
        sta     PROXY_LEN_HI
        jmp     StreamBufferToPort

PfiSendFixed32:
        jsr     LoadBufPtrFromParam
        lda     #$20
        sta     PROXY_LEN_LO
        stz     PROXY_LEN_HI
        jmp     StreamBufferToPort

; Sends 3 concatenated Pascal strings (Object, Type, Zone) pointed to by Y
PfiSendNbpEntity:
        jsr     LoadBufPtrFromParam
        lda     BUF_PTR_LO
        ora     BUF_PTR_HI
        bne     @EntityNonNull
        ldy     #REG_DATA_PORT
        lda     #$00
        sta     (SLOT_PTR_LO),y
        sta     (SLOT_PTR_LO),y
        sta     (SLOT_PTR_LO),y
        rts
@EntityNonNull:
        ldx     #$03            ; 3 Pascal strings: Object, Type, Zone
@NextField:
        ldy     #$00
        lda     (BUF_PTR_LO),y
        sta     PROXY_LEN_LO
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        lda     PROXY_LEN_LO
        beq     @FieldAdvance
        ldy     #$01
@FieldByteLoop:
        lda     (BUF_PTR_LO),y
        phy
        ldy     #REG_DATA_PORT
        sta     (SLOT_PTR_LO),y
        ply
        iny
        dec     PROXY_LEN_LO
        bne     @FieldByteLoop
@FieldAdvance:
        tya
        clc
        adc     BUF_PTR_LO
        sta     BUF_PTR_LO
        bcc     :+
        inc     BUF_PTR_HI
:       dex
        bne     @NextField
        rts

; Handles PFI ($42) output buffers, including dual 32B buffers for $32 FIAccess.
PfiHandleOut:
        ldy     #$01
        lda     (PARAM_PTR_LO),y
        cmp     #$32
        beq     @OutAccess
        jsr     PfiGetOutOffset
        beq     @OutDone
        tay
        jsr     LoadBufPtrFromParam
        jmp     StreamPortToBuffer
@OutAccess:
        ldy     #$0D
        jsr     PfiRecvFixed32
        ldy     #$11
        jsr     PfiRecvFixed32
@OutDone:
        rts

PfiRecvFixed32:
        jsr     LoadBufPtrFromParam
        lda     BUF_PTR_LO
        ora     BUF_PTR_HI
        beq     @Drain32
        lda     #$20
        sta     PROXY_LEN_LO
        stz     PROXY_LEN_HI
        jmp     StreamPortToBuffer
@Drain32:
        ldx     #$20
        ldy     #REG_DATA_PORT
@Drain32Loop:
        lda     (SLOT_PTR_LO),y
        dex
        bne     @Drain32Loop
        rts

; $43 Special Open Fork preparation (placed in $CC00..$D000 to preserve $CC00 boundary)
SendSpecialOpen43:
        lda     #$07
        sta     PROXY_PARAM_CNT
        jsr     SendParamBlock
        ldy     #$01
        jsr     SendPascalFromOffset
        jmp     LC8D0_TriggerExec

; $82 GET_TIME IN helper: send MACHID ($BF98) and PRODOS_DATE ($BF90..$BF91)
SendGetTimeIn:
        stz     PROXY_PARAM_CNT
        ldy     #REG_DATA_PORT
        lda     PRODOS_MACHID
        sta     (SLOT_PTR_LO),y
        lda     PRODOS_DATE_LO
        sta     (SLOT_PTR_LO),y
        lda     PRODOS_DATE_HI
        sta     (SLOT_PTR_LO),y
        jmp     LC8D0_TriggerExec

; $82 GET_TIME OUT helper: receive 4 bytes into $BF90..$BF93 if len == 4
RecvGetTimeResp:
        ldy     #REG_DATA_PORT
        lda     (SLOT_PTR_LO),y
        tax
        lda     (SLOT_PTR_LO),y
        bne     @Done
        cpx     #$04
        bne     @Done
        ldx     #$00
@RxLoop:
        lda     (SLOT_PTR_LO),y
        sta     PRODOS_DATE_LO,x
        inx
        cpx     #$04
        bne     @RxLoop
@Done:
        rts

; Returns parameter block pointer offset in Y (0 if none) and A = offset
PfiGetOutOffset:
        ldy     #$01
        lda     (PARAM_PTR_LO),y
        cmp     #$10            ; $10 LookupName -> Buffer Pointer at +$12
        beq     @OutLookup
        cmp     #$1A            ; $1A GetMyZone -> Buffer Pointer at +$08
        beq     @OutGetMyZone
        cmp     #$2A
        bcc     @None
        cmp     #$3B
        bcs     @None
        sec
        sbc     #$2A
        tax
        lda     PFI_OUT_OFF_TABLE,x
        tay
        rts
@OutLookup:
        lda     #$12
        tay
        rts
@OutGetMyZone:
        lda     #$08
        tay
        rts
@None:
        lda     #$00
        tay
        rts

PFI_PARAM_LEN_TABLE:
        .byte   9               ; $2A FIUserPrefix
        .byte   25              ; $2B FILogin
        .byte   17              ; $2C FILoginCont
        .byte   5               ; $2D FILogOut
        .byte   17              ; $2E FIMountVol
        .byte   11              ; $2F FIListSessions
        .byte   5               ; $30 FITimeZone
        .byte   8               ; $31 FIGetSrcPath
        .byte   21              ; $32 FIAccess
        .byte   7               ; $33 FINaming (legacy 7B compat)
        .byte   13              ; $34 ConvertTime
        .byte   0               ; $35 (Reserved/Unassigned)
        .byte   0               ; $36 FISetBuffer (App call prohibited)
        .byte   0               ; $37 FIHooks (GS/OS only, invalid on IIe)
        .byte   35              ; $38 FILogin2
        .byte   11              ; $39 FIListSessions2
        .byte   7               ; $3A FIGetSVersion

PFI_IN_MODE_TABLE:
        .byte   PFI_IN_NONE         ; $2A FIUserPrefix
        .byte   PFI_IN_CMD_BUF_0A   ; $2B FILogin
        .byte   PFI_IN_CMD_BUF_07   ; $2C FILoginCont
        .byte   PFI_IN_NONE         ; $2D FILogOut
        .byte   PFI_IN_MOUNT_VOL    ; $2E FIMountVol
        .byte   PFI_IN_NONE         ; $2F FIListSessions
        .byte   PFI_IN_NONE         ; $30 FITimeZone
        .byte   PFI_IN_NONE         ; $31 FIGetSrcPath
        .byte   PFI_IN_ACCESS       ; $32 FIAccess
        .byte   PFI_IN_NONE         ; $33 FINaming
        .byte   PFI_IN_NONE         ; $34 ConvertTime
        .byte   PFI_IN_NONE         ; $35 (Reserved)
        .byte   PFI_IN_NONE         ; $36 FISetBuffer
        .byte   PFI_IN_NONE         ; $37 FIHooks
        .byte   PFI_IN_LOGIN2       ; $38 FILogin2
        .byte   PFI_IN_NONE         ; $39 FIListSessions2
        .byte   PFI_IN_NONE         ; $3A FIGetSVersion

PFI_OUT_OFF_TABLE:
        .byte   $05             ; $2A FIUserPrefix
        .byte   $10             ; $2B FILogin
        .byte   $0D             ; $2C FILoginCont
        .byte   $00             ; $2D FILogOut
        .byte   $00             ; $2E FIMountVol
        .byte   $06             ; $2F FIListSessions
        .byte   $00             ; $30 FITimeZone
        .byte   $04             ; $31 FIGetSrcPath
        .byte   $00             ; $32 FIAccess (multi-pointer in Phase 3B)
        .byte   $00             ; $33 FINaming
        .byte   $00             ; $34 ConvertTime
        .byte   $00             ; $35 (Reserved)
        .byte   $00             ; $36 FISetBuffer
        .byte   $00             ; $37 FIHooks
        .byte   $10             ; $38 FILogin2
        .byte   $06             ; $39 FIListSessions2
        .byte   $00             ; $3A FIGetSVersion

        ; Pad remainder of expansion ROM space up to $CFFF
        .res    $D000 - *, $00
