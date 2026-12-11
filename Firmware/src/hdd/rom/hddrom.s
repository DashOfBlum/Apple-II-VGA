; ---------------------------------------------------------------------------
; Briel Apple II VGA card - ProDOS block device slot ROM ($Cn00-$CnFF)
;
; Talks to the Pico firmware (hdd/hdd.c) through four slot I/O registers:
;   $C08C,X  R: status  (bit 7 = busy, otherwise 0 or a ProDOS error code)
;            W: command (0=STATUS 1=READ 2=WRITE 3=FORMAT, same as ProDOS)
;   $C08D,X  W: parameter bytes, in order: drive (0/1), block lo, block hi
;   $C08E,X  R/W: 512-byte data port, auto-incrementing
;   $C08F,X  W: start a new transaction (resets parameter/data pointers)
; where X = slot * 16.
;
; The code is position independent (no absolute references into its own
; page), so the identical image is placed in every $Cn00 page.
;
; Bytes $CnEC-$CnFB belong to the V2 Analog configuration window and are
; not taken from this image.  The firmware copies $Cn00-$CnEB and
; $CnFC-$CnFF from here.
;
; Only uses NMOS 6502 opcodes, so it runs on an unenhanced //e or II+.
; ---------------------------------------------------------------------------

        .setcpu "6502"

CMD     = $42           ; ProDOS block driver parameters
UNIT    = $43
BUFL    = $44
BUFH    = $45
BLKL    = $46
BLKH    = $47

LOC1    = $01           ; autostart slot scan pointer (high byte)
MSLOT   = $07F8         ; $Cn of the active peripheral ROM

REG_CMD  = $C08C
REG_PARM = $C08D
REG_DATA = $C08E
REG_RST  = $C08F

SLOOP   = $FABA         ; autostart ROM: continue scanning lower slots
BASIC   = $E000         ; Applesoft cold start
IORTS   = $FF58         ; known RTS in the monitor ROM

CMD_ARM = $40           ; card command: serve the disk manager as drive 1

        .segment "ROM"

; ProDOS / autostart signature: $Cn01=$20 $Cn03=$00 $Cn05=$03 $Cn07=$3C
entry:  ldx     #$20
        ldy     #$00            ; Y = 0: normal boot
        ldx     #$03
        cmp     #$3C

; $Cn08: "BIT abs" opcode. Falling through from the boot entry it swallows
; the LDY below (harmlessly reading $40A0). Jumping to $Cn09 executes the
; LDY instead: that's the disk manager entry point (CALL from BASIC).
        .byte   $2C
utility:
        ldy     #CMD_ARM        ; Y = command to send before booting
        .assert utility - entry = 9, error, "utility entry must stay at $Cn09"

; ---- Boot: read block 0 of drive 1 into $0800 and jump to $0801 --------
        jsr     IORTS           ; find out which page we are running in
        tsx
        lda     $0100,x         ; A = $Cn
        sta     MSLOT
        asl     a
        asl     a
        asl     a
        asl     a               ; A = n0 (slot * 16), drive 1
        sta     UNIT
        tax

        tya                     ; disk manager requested?
        beq     :+
        sta     REG_RST,x
        sta     REG_CMD,x       ; ARM: drive 1 now serves the disk manager
@arm:   lda     REG_CMD,x
        bmi     @arm
:
        lda     #$01
        sta     CMD             ; READ
        lda     #$00
        sta     BUFL
        sta     BLKL
        sta     BLKH
        lda     #$08
        sta     BUFH

        lda     MSLOT           ; "JSR driver" without an absolute address:
        pha                     ; push the return address (bootret - 1)
        lda     #<(bootret - 1)
        pha
        clv
        bvc     driver

bootret:
        bcs     bootfail
        lda     $0800           ; ProDOS boot blocks start with $01
        beq     bootfail
        ldx     UNIT            ; X = slot * 16 for the boot block
        jmp     $0801

bootfail:
        lda     LOC1            ; called from the autostart slot scan?
        cmp     MSLOT
        bne     :+
        jmp     SLOOP           ; yes: try the next slot down
:       jmp     BASIC           ; no (PR#n): drop into BASIC

; ---- ProDOS block driver ----------------------------------------------
driver: lda     UNIT
        and     #$70
        tax                     ; X = slot * 16
        sta     REG_RST,x       ; begin transaction
        lda     UNIT
        asl     a               ; C = drive bit
        lda     #$00
        rol     a               ; A = 0 (drive 1) or 1 (drive 2)
        sta     REG_PARM,x
        lda     BLKL
        sta     REG_PARM,x
        lda     BLKH
        sta     REG_PARM,x

        lda     CMD
        cmp     #$02
        bne     docmd

        ldy     #$00            ; WRITE: send 512 bytes first
wloop1: lda     (BUFL),y
        sta     REG_DATA,x
        iny
        bne     wloop1
        inc     BUFH
wloop2: lda     (BUFL),y
        sta     REG_DATA,x
        iny
        bne     wloop2
        dec     BUFH
        lda     CMD

docmd:  sta     REG_CMD,x
wait:   lda     REG_CMD,x
        bmi     wait
        bne     error           ; A = ProDOS error code

        lda     CMD
        beq     status
        cmp     #$01
        bne     ok

        ldy     #$00            ; READ: fetch 512 bytes
rloop1: lda     REG_DATA,x
        sta     (BUFL),y
        iny
        bne     rloop1
        inc     BUFH
rloop2: lda     REG_DATA,x
        sta     (BUFL),y
        iny
        bne     rloop2
        dec     BUFH

ok:     lda     #$00
        clc
        rts

status: lda     REG_DATA,x      ; block count lo
        pha
        lda     REG_DATA,x      ; block count hi
        tay
        pla
        tax
        lda     #$00
        clc
        rts

error:  sec
        rts

code_end:
        .assert code_end - entry <= $EC, error, "ROM code overlaps the config window at $CnEC"

        .res    $FC - (code_end - entry), $FF

; ---- ProDOS identification bytes $CnFC-$CnFF ---------------------------
        .word   $0000           ; $CnFC: block count (0 = ask via STATUS)
        .byte   $1F             ; $CnFE: 2 volumes, format/write/read/status
        .byte   <driver         ; $CnFF: driver entry point
