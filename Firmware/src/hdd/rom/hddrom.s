; ---------------------------------------------------------------------------
; Briel Apple II VGA card - SmartPort / ProDOS block device slot ROM
;
; Assembled once per slot (ca65 -D SLOT=n, linked at $Cn00) so the code can
; use absolute addresses; the firmware puts the matching copy in each $Cn00
; page. Talks to the Pico firmware (hdd/hdd.c) through four I/O registers:
;
;   REG_CMD   $C08C+n0  W: command   R: status (bit 7 busy, else 0 or error)
;   REG_PARM  $C08D+n0  W: parameter bytes      R: pages of data to fetch
;   REG_DATA  $C08E+n0  R/W: data port, auto-incrementing
;   REG_RST   $C08F+n0  W: begin a transaction  R: extra bytes to fetch
;
; Commands: $00-$03 ProDOS STATUS/READ/WRITE/FORMAT (parameters: unit byte,
; block lo, block hi). $80+c: SmartPort command c (parameters: the first 8
; bytes of the caller's parameter list). The ROM sends 512 bytes before
; any WRITE ($02/$82); after a successful command it copies REG_PARM pages
; plus REG_RST bytes from REG_DATA into the caller's buffer.
;
; Only NMOS 6502 opcodes, so it runs on an unenhanced //e or a II+.
; ---------------------------------------------------------------------------

        .setcpu "6502"

        .ifndef SLOT
SLOT    = 7
        .endif

CMD     = $42           ; ProDOS block driver parameters
UNIT    = $43
BUFL    = $44
BUFH    = $45
BLKL    = $46
BLKH    = $47

LOC1    = $01           ; autostart slot scan pointer (high byte)

REG_CMD  = $C08C + SLOT * 16
REG_PARM = $C08D + SLOT * 16
REG_DATA = $C08E + SLOT * 16
REG_RST  = $C08F + SLOT * 16

SLOOP   = $FABA         ; autostart ROM: continue scanning lower slots
BASIC   = $E000         ; Applesoft cold start

        .segment "ROM"

; SmartPort signature: $Cn01=$20 $Cn03=$00 $Cn05=$03 $Cn07=$00
entry:  ldx     #$20
        ldy     #$00            ; Y = 0: normal boot
        ldx     #$03
        ldx     #$00

; $Cn08: "BIT abs" opcode. Falling through from the boot entry it swallows
; the LDY below (harmlessly reading $40A0). Jumping to $Cn09 executes the
; LDY instead: that's the disk manager entry point (CALL from BASIC).
        .byte   $2C
utility:
        ldy     #$01            ; Y = 1: disk manager
        .assert utility - entry = 9, error, "utility entry must stay at $Cn09"

; ---- Boot: read block 0 of drive 1 into $0800 and jump to $0801 --------
; The low bits of the unit byte are unused by ProDOS, so they flag this
; read to the card: bit 1 = boot read (fails unless block 0 is a boot
; block), bit 0 = serve the disk manager as drive 1 from now on.
        tya
        ora     #SLOT * 16 + 2
        sta     UNIT            ; drive 1
        ldx     #$01
        stx     CMD             ; READ
        dex
        stx     BUFL
        stx     BLKL
        stx     BLKH
        ldx     #$08
        stx     BUFH
        jsr     prodos
        bcs     bootfail
        ldx     #SLOT * 16      ; X = slot * 16 for the boot block
        jmp     $0801

bootfail:
        lda     LOC1            ; called from the autostart slot scan?
        cmp     #$C0 + SLOT
        bne     :+
        jmp     SLOOP           ; yes: try the next slot down
:       jmp     BASIC           ; no (PR#n): drop into BASIC

; ---- ProDOS block driver ($CnFF points here) ---------------------------
prodos: clc
        bcc     pdrv

; ---- SmartPort entry (ProDOS entry + 3) --------------------------------
;   JSR $Cnxx / .byte command / .word parameter list
smartport:
        lda     BUFL            ; borrow BUFL/BUFH as a pointer
        pha
        lda     BUFH
        pha
        tsx
        lda     $0103,x         ; return address -> pointer, then skip
        sta     BUFL            ; the 3 inline bytes on return
        clc
        adc     #3
        sta     $0103,x
        lda     $0104,x
        sta     BUFH
        adc     #0
        sta     $0104,x
        sta     REG_RST
        ldy     #1
        lda     (BUFL),y        ; command
        pha
        iny
        lda     (BUFL),y        ; parameter list
        tax
        iny
        lda     (BUFL),y
        sta     BUFH
        stx     BUFL
        ldy     #0
@parm:  lda     (BUFL),y        ; pass its first 8 bytes to the card
        sta     REG_PARM
        iny
        cpy     #8
        bne     @parm
        lda     REG_PARM        ; the card echoes the buffer pointer
        sta     BUFL            ; (parameter list +2/+3)
        lda     REG_RST
        sta     BUFH
        pla
        ora     #$80
        jsr     engine
        tay                     ; Y = result
        pla
        sta     BUFH
        pla
        sta     BUFL
        tya                     ; A = result, C = error
        rts

pdrv:   sta     REG_RST         ; begin transaction
        lda     UNIT
        sta     REG_PARM
        lda     BLKL
        sta     REG_PARM
        lda     BLKH
        sta     REG_PARM
        lda     BUFH            ; preserve the caller's BUFH
        pha
        lda     CMD
        jsr     engine
        tax
        pla
        sta     BUFH
        txa                     ; A = result, C = error
        ldx     REG_DATA        ; STATUS: X/Y = block count (ProDOS
        ldy     REG_DATA        ; ignores X/Y after other commands)
        rts

; ---- Shared command engine ---------------------------------------------
; In: A = command, buffer at (BUFL), parameters already sent.
; Out: A = 0 or error code, C set on error. Advances BUFH past the data.
engine: pha
        and     #$7F
        cmp     #$02            ; WRITE: send 512 bytes first
        bne     @go
        ldy     #$00
        ldx     #$02
@wr:    lda     (BUFL),y
        sta     REG_DATA
        iny
        bne     @wr
        inc     BUFH
        dex
        bne     @wr
@go:    pla
        sta     REG_CMD
@wait:  lda     REG_CMD
        bmi     @wait
        bne     @done           ; error

        ldy     #$00            ; fetch REG_PARM pages + REG_RST bytes
        ldx     REG_PARM
        beq     @tail
@rd:    lda     REG_DATA
        sta     (BUFL),y
        iny
        bne     @rd
        inc     BUFH
        dex
        bne     @rd
@tail:  cpy     REG_RST
        beq     @ok
        lda     REG_DATA
        sta     (BUFL),y
        iny
        bne     @tail
@ok:    lda     #$00
@done:  cmp     #1
        rts

code_end:
        .assert code_end - entry <= $FB, error, "ROM code overlaps the ID bytes at $CnFB"

        .if code_end - entry < $FB
        .res    $FB - (code_end - entry), $FF
        .endif

; ---- Identification bytes $CnFB-$CnFF ----------------------------------
        .byte   $00             ; $CnFB: SmartPort ID: plain block devices
        .word   $0000           ; $CnFC: block count (0 = ask via STATUS)
        .byte   $1F             ; $CnFE: 2 volumes, format/write/read/status
        .byte   <prodos         ; $CnFF: ProDOS driver; SmartPort = +3
