; ---------------------------------------------------------------------------
; Briel card disk manager
;
; Choose which SD card image is in each of the card's 8 SmartPort drives
; (ProDOS drives 1 and 2 of the slot are drives 1 and 2 here). Served by the card itself: CALL $Cn09 (e.g. CALL 50953 for
; slot 7) arms the card, and the slot ROM then boots this program instead of
; drive 1. It is loaded like a ProDOS boot block: block 0 at $0800, entered
; at $0801 with X = slot * 16, and block 0 loads the remaining blocks.
;
; Uses only monitor ROM routines and NMOS 6502 opcodes.
; ---------------------------------------------------------------------------

        .setcpu "6502"

; Zero page (we own the machine until we reboot)
SLOT16  = $06           ; slot * 16
PTR     = $08           ; load pointer (2 bytes)
SPTR    = $EB           ; inline string pointer (2 bytes)
NUMLO   = $ED
NUMHI   = $EE
TMP     = $EF
FLAGS   = $FA
PAGE    = $FB           ; index of the first entry on screen
COUNT   = $FC           ; entries on screen
SEL     = $FD           ; selected index (lo)
SELHI   = $FE
LEAD    = $FF           ; decimal printer: leading digit printed
P0      = $19           ; card command parameters
P1      = $1A
P2      = $1B
BLK     = $1C
XSAVE   = $1D
DRV     = $1E           ; drive being shown
INDRV   = $1F           ; info record: drive the image is in (0 = none)

CH      = $24
CV      = $25

; Monitor ROM
INIT    = $FB2F
VTAB    = $FC22
HOME    = $FC58
RDKEY   = $FD0C
CROUT   = $FD8E
PRBYTE  = $FDDA
COUT    = $FDED
SETKBD  = $FE89
SETVID  = $FE93

; //e soft switches (writes are harmless on a II/II+)
CLR80VID = $C00C
CLRALTCH = $C00E
ROMIN    = $C082

; Card registers (indexed by X = slot * 16)
REG_CMD  = $C08C
REG_PARM = $C08D
REG_DATA = $C08E
REG_RST  = $C08F

CMD_READ    = $01
CMD_DISARM  = $41
CMD_LIST    = $42
CMD_INFO    = $43
CMD_MOUNT   = $44
CMD_RESCAN  = $45

ERR_NODEV    = $28
ERR_NOTFOUND = $46

DRIVES  = 8
ROWS    = 10            ; entries per page
LIST    = DRIVES + 2    ; screen row of the first entry
NAMELEN = 28            ; characters of file name shown

        .segment "UTIL"

; ===== Block 0: loader =====================================================
        .byte   $01             ; ProDOS-style boot block marker

start:  stx     SLOT16
        lda     ROMIN           ; make sure the monitor ROM is visible
        lda     #$00
        sta     PTR
        lda     #$0A
        sta     PTR+1
        lda     #$01
        sta     BLK

@next:  lda     BLK
        cmp     #<NBLOCKS
        bcs     main
        sta     P1
        lda     #$00
        sta     P0
        sta     P2
        lda     #CMD_READ
        jsr     card
        bne     @fail
        ldy     #$00
@r1:    lda     REG_DATA,x
        sta     (PTR),y
        iny
        bne     @r1
        inc     PTR+1
@r2:    lda     REG_DATA,x
        sta     (PTR),y
        iny
        bne     @r2
        inc     PTR+1
        inc     BLK
        bne     @next
@fail:  jmp     $E000           ; give up: Applesoft

; Send a command to the card.
; In: A = command, P0..P2 = parameters. Out: A = status (Z set if OK),
; X = slot * 16. Data from the command is then read from REG_DATA,x.
card:   pha
        ldx     SLOT16
        sta     REG_RST,x
        lda     P0
        sta     REG_PARM,x
        lda     P1
        sta     REG_PARM,x
        lda     P2
        sta     REG_PARM,x
        pla
        sta     REG_CMD,x
@wait:  lda     REG_CMD,x
        bmi     @wait
        rts

        .assert * - $0800 <= 512, error, "loader must fit in block 0"

; ===== Main program ========================================================
main:   jsr     SETVID
        jsr     SETKBD
        jsr     INIT
        sta     CLR80VID
        sta     CLRALTCH
        lda     #$00
        sta     PAGE

redraw: jsr     HOME
        jsr     print
        .byte   "BRIEL CARD DISK MANAGER         SLOT ", 0
        lda     SLOT16
        lsr     a
        lsr     a
        lsr     a
        lsr     a
        ora     #$B0
        jsr     COUT

        lda     #$00            ; drives 1-8 on rows 1-8
        sta     DRV
@drive: ldx     DRV
        inx
        txa
        jsr     gotorow
        lda     DRV
        clc
        adc     #'1'|$80
        jsr     COUT
        jsr     print
        .byte   ": ", 0
        lda     DRV
        jsr     showdrive
        inc     DRV
        lda     DRV
        cmp     #DRIVES
        bne     @drive

        lda     #LIST - 1
        jsr     dashes

; ---- entry list ----
        lda     #$00
        sta     COUNT
@entry: lda     COUNT
        cmp     #ROWS
        bcc     :+
        jmp     @listed
:
        clc
        adc     PAGE
        sta     P1
        lda     #$00
        sta     P0
        adc     #$00
        sta     P2
        lda     #CMD_LIST
        jsr     card
        beq     @show
        cmp     #ERR_NOTFOUND
        beq     @listed
        pha                     ; NODEV or other error
        lda     #LIST + 1
        jsr     gotorow
        pla
        cmp     #ERR_NODEV
        bne     @err
        jsr     print
        .byte   "  NO SD CARD (OR NOT FAT32/EXFAT)", 0
        jmp     @footer
@err:   jsr     showerr
        jmp     @footer

@show:  lda     COUNT
        clc
        adc     #LIST
        jsr     gotorow
        jsr     readinfo
        lda     #' '|$80
        jsr     COUT
        lda     COUNT
        clc
        adc     #'A'|$80
        jsr     COUT
        lda     #' '|$80
        jsr     COUT
        lda     INDRV           ; which drive is it in?
        beq     @nomark
        clc
        adc     #'0'|$80
        bne     @mark
@nomark:
        lda     #' '|$80
@mark:  jsr     COUT
        lda     #' '|$80
        jsr     COUT
        jsr     prname
        lda     #33
        sta     CH
        jsr     prsize
        inc     COUNT
        jmp     @entry

@listed:
        lda     COUNT
        ora     PAGE
        bne     @footer
        lda     #LIST + 1
        jsr     gotorow
        jsr     print
        .byte   "  NO .PO/.HDV/.2MG IMAGES IN /A2", 0

@footer:
        lda     #20
        jsr     dashes
        lda     #21
        jsr     gotorow
        jsr     print
        .byte   "A-J:CHOOSE  X:EJECT  R:RESCAN CARD", 0
        lda     #22
        jsr     gotorow
        jsr     print
        .byte   "SPACE:MORE  RETURN/ESC:BOOT DRIVE 1", 0

; ---- keyboard ----
getkey: lda     #23
        jsr     gotorow
        jsr     RDKEY
        cmp     #$E1            ; lower case -> upper case
        bcc     :+
        cmp     #$FB
        bcs     :+
        and     #$DF
:       cmp     #$9B            ; ESC
        beq     jboot
        cmp     #$8D            ; RETURN
        beq     jboot
        cmp     #$A0            ; SPACE
        beq     more
        cmp     #'R'|$80
        beq     rescan
        cmp     #'X'|$80
        beq     eject
        sec
        sbc     #'A'|$80
        bcc     getkey
        cmp     COUNT
        bcs     getkey
        clc
        adc     PAGE
        sta     SEL
        lda     #$00
        adc     #$00
        sta     SELHI
        jsr     askdrive
        bcs     jredraw
        sta     P0
        lda     SEL
        sta     P1
        lda     SELHI
        sta     P2
domount:
        lda     #CMD_MOUNT
        jsr     card
        beq     jredraw
        pha
        lda     #23
        jsr     gotorow
        pla
        jsr     showerr
        jsr     print
        .byte   " - PRESS A KEY", 0
        jsr     RDKEY
jredraw:
        jmp     redraw
jboot:  jmp     boot

eject:  jsr     askdrive
        bcs     jredraw
        sta     P0
        lda     #$FF            ; index $FFFF = eject
        sta     P1
        sta     P2
        bne     domount

more:   lda     COUNT
        cmp     #ROWS
        bne     @wrap
        lda     PAGE
        clc
        adc     #ROWS
        .byte   $2C             ; skip the next instruction
@wrap:  lda     #$00
        sta     PAGE
        jmp     redraw

rescan: lda     #23
        jsr     gotorow
        jsr     print
        .byte   "READING SD CARD...", 0
        lda     #CMD_RESCAN
        jsr     card
        lda     #$00
        sta     PAGE
        jmp     redraw

boot:   lda     #CMD_DISARM
        jsr     card
        jsr     HOME
        lda     SLOT16          ; boot through the slot ROM, as if from
        lsr     a               ; the autostart scan: a failed boot then
        lsr     a               ; carries on with the next slot down
        lsr     a
        lsr     a
        ora     #$C0
        sta     $01
        lda     #$00
        sta     $00
        jmp     ($0000)

; ===== Subroutines =========================================================

; Ask "DRIVE 1-8?". Out: C clear and A = 0-7, or C set if cancelled.
askdrive:
        lda     #23
        jsr     gotorow
        jsr     print
        .byte   "DRIVE 1-8 (ESC=CANCEL)? ", 0
        jsr     RDKEY
        sec
        sbc     #'1'|$80
        cmp     #DRIVES         ; C set if not 0-7
        rts

; Show the image mounted in drive A on the current line
showdrive:
        sta     P0
        lda     #$00
        sta     P1
        sta     P2
        lda     #CMD_INFO
        jsr     card
        beq     @have
        jsr     print
        .byte   "-", 0
        rts
@have:  jsr     readinfo
        jsr     prname
        lda     FLAGS
        bpl     @rw
        jsr     print
        .byte   " (R/O)", 0
@rw:    lda     #33
        sta     CH
        jmp     prsize

; Read the drive, flags and block count of an info record
readinfo:
        ldx     SLOT16
        lda     REG_DATA,x
        sta     INDRV
        lda     REG_DATA,x
        sta     FLAGS
        lda     REG_DATA,x
        sta     NUMLO
        lda     REG_DATA,x
        sta     NUMHI
        rts

; Print the file name from an info record (up to NAMELEN characters)
prname: ldy     #NAMELEN
@loop:  ldx     SLOT16
        lda     REG_DATA,x
        beq     @done
        cmp     #$80            ; non-ASCII -> '?'
        bcs     @odd
        cmp     #$61            ; lower case -> upper case
        bcc     @out
        cmp     #$7B
        bcs     @out
        and     #$DF
        bne     @out
@odd:   lda     #'?'
@out:   ora     #$80
        sty     TMP
        jsr     COUT
        ldy     TMP
        dey
        bne     @loop
@done:  rts

; Print NUMHI:NUMLO blocks as kilobytes, e.g. "32767K"
prsize: lsr     NUMHI
        ror     NUMLO
        jsr     prdec
        lda     #'K'|$80
        jmp     COUT

; Print NUMHI:NUMLO in decimal without leading zeros
prdec:  lda     #$00
        sta     LEAD
        ldx     #$00
@digit: ldy     #$00
@sub:   lda     NUMLO
        sec
        sbc     tens_lo,x
        sta     TMP
        lda     NUMHI
        sbc     tens_hi,x
        bcc     @show
        sta     NUMHI
        lda     TMP
        sta     NUMLO
        iny
        bne     @sub
@show:  tya
        bne     @out
        cpx     #4              ; always print the units digit
        beq     @out
        lda     LEAD
        beq     @skip
        tya
@out:   ora     #$B0
        stx     XSAVE
        jsr     COUT
        ldx     XSAVE
        sta     LEAD
@skip:  inx
        cpx     #5
        bne     @digit
        rts

tens_lo: .byte  <10000, <1000, <100, <10, <1
tens_hi: .byte  >10000, >1000, >100, >10, >1

; Print "ERROR $xx" for the status in A
showerr:
        pha
        jsr     print
        .byte   "ERROR $", 0
        pla
        jmp     PRBYTE

; Move the cursor to column 0 of row A and clear that line
gotorow:
        sta     CV
        jsr     VTAB
        lda     #$00
        sta     CH
        jmp     $FC9C           ; CLREOL

; A line of dashes on row A
dashes: jsr     gotorow
        ldy     #39
        lda     #'-'|$80
@loop:  sty     TMP
        jsr     COUT
        ldy     TMP
        dey
        bne     @loop
        rts

; Print the zero-terminated string that follows the JSR
print:  pla
        sta     SPTR
        pla
        sta     SPTR+1
@loop:  inc     SPTR
        bne     :+
        inc     SPTR+1
:       ldy     #$00
        lda     (SPTR),y
        beq     @end
        ora     #$80
        jsr     COUT
        jmp     @loop
@end:   lda     SPTR+1
        pha
        lda     SPTR
        pha
        rts

util_end:
NBLOCKS = (util_end - $0800 + 511) / 512
