| PGCIMG's program for the 68000 on a Verticom M-series board.
| Copyright (c) 2026 trguhq.  MIT License: see LICENSE.
|
| The boards' ROMs can load a program from the PC and run it, but draw
| nothing themselves.  PGCIMG loads this one, then sends it the picture.
| Built twice (see build.sh), and the result is in pgcimg.c as bytes:
|
|   M-16E and M-256E (M16=0): loaded at 200600h with the ROM's opcode 01,
|     started with 31.  The first long is the start address.
|   M-16, ROM 2.1 (M16=1): loaded at 11000h with the ROM's BC packets,
|     with its start address at 1064Ah, and started with request B7.
|
| Commands, in the mailbox (byte k at 60001h + 2k on the M-16E, 68001h +
| 2k on the M-16).  On the M-16 byte 0 is a packet header (80h) that this
| program ignores, so a command starts at byte 1 there; on the M-16E at
| byte 0.  The reply always starts at byte 0: A5h for done, then any data.
|
|   C0 n d1..dn   echo: replies with the sum of d1..dn and the sum of the
|                 running sums (each mod 256), the display shown (3 the
|                 graphics, 4 the text emulation) and the bits a pel
|   C1 i n rgb..  colour table entries i to i+n-1, 8 bits a primary
|   C2 c          clear the 640 x 480 screen to colour c
|   C3 n x y p..  n pels from (x, y) rightwards (x, y: 2 bytes, low first)
|   C4 n p..      n more pels, after the last ones
|   C5            show the graphics (on the M-16, always shown: nothing)
|   C6            back to the ROM
|
| Any other opcode goes to the ROM as it stands, which also ends this
| program, so a board left running it still answers other software.

        .ifne   M16
        .equ    BOX, 0x68001            | mailbox byte 0
        .equ    CMD, 1                  | the command's first byte
        .else
        .equ    BOX, 0x60001
        .equ    CMD, 0
        .endif
        .equ    ARG, BOX + 2 * CMD + 2  | the command's parameters

        .equ    CTRL, 0xA0001           | M-16E: control (written)
        .equ    STAT, 0xA0005           | M-16E: bit 5 = the PC's request
        .equ    SHADOW, 0x200050        | M-16E: the ROM's copy of CTRL
        .equ    SHOWN, 0x2005B6         | M-16E: 3 graphics, 4 text shown
        .equ    PELMASK, 0x200042       | M-16E: 0Fh or FFh
        .equ    BITS, 0x20000B          | M-16E: 4 or 8
        .equ    TABLE, 0x200052         | M-16E: the ROM's graphics colours
        .equ    RAMTOP, 0x200004        | M-16E: the ROM's stack
        .equ    FLAGS, 0x10200          | M-16: bit 1 = a packet arrived

        .equ    COLOUR, 0x100003        | drawing colour
        .equ    FUNC, 0x100005
        .equ    WMASK, 0x10000D         | plane write mask
        .equ    LOGIC, 0x100013
        .equ    POS, 0x301000           | y written to POS + 2x
        .equ    PEL, 0x30201F           | a pel, then x + 1
        .equ    YMAX, 0x303002
        .equ    YMIN, 0x303004
        .equ    XMIN, 0x303008
        .equ    XMAX, 0x30300A
        .equ    MODE, 0x303014
        .equ    READY, 0x303015         | bit 0: the engine is idle
        .equ    GO, 0x303028
        .equ    WIDTH, 0x303050

        .text
        .long   entry                   | (M-16E: the start address)
entry:
        move.b  #0xFF, WMASK
        bsr     idle
        clr.w   YMIN                    | the whole screen
        clr.w   XMIN
        move.w  #0x1FF, YMAX
        move.w  #0x3FC, XMAX

| Wait for a command.
main:
        .ifne   M16
1:      btst    #1, FLAGS               | (set by the ROM's interrupt 254)
        beq     1b
        .else
1:      btst    #5, STAT
        beq     1b
        .endif
        move.b  BOX + 2 * CMD, %d0
        sub.b   #0xC0, %d0
        cmp.b   #6, %d0
        bhi     rom                     | not ours
        .ifne   M16
        bclr    #1, FLAGS
        .else
        bset    #4, SHADOW              | busy
        move.b  SHADOW, CTRL
        .endif
        lea     ARG, %a0
        ext.w   %d0
        add.w   %d0, %d0
        move.w  jump(%pc, %d0.w), %d0
        jsr     jump(%pc, %d0.w)
        move.b  #0xA5, BOX
        bsr     done
        bra     main

jump:   .word   echo - jump, colours - jump, clear - jump, pels - jump
        .word   more - jump, show - jump, leave - jump

| The reply is in the mailbox: hand it over.
done:
        .ifne   M16
        clr.b   0x40000
        .else
1:      btst    #5, STAT                | the PC takes its request back
        bne     1b
        bclr    #4, SHADOW
        move.b  SHADOW, CTRL
        .endif
        rts

| Back to the ROM, which carries out the command in the mailbox if one
| is waiting (rom), or waits for the next (leave).
leave:
        move.b  #0xA5, BOX
        bsr     done
        .ifne   M16
        lea     0x10200, %sp
        jmp     0x428
rom:    lea     0x10200, %sp
        jmp     0x432
        .else
        move.l  RAMTOP, %sp
        jmp     0x4BA
rom:    move.l  RAMTOP, %sp
        jmp     0x4C4
        .endif

| C0 n d1..dn
echo:
        moveq   #0, %d1
        move.b  (%a0), %d1
        addq.l  #2, %a0
        moveq   #0, %d2                 | sum
        moveq   #0, %d3                 | sum of sums
        bra     2f
1:      add.b   (%a0), %d2
        addq.l  #2, %a0
        add.b   %d2, %d3
2:      dbra    %d1, 1b
        lea     BOX + 2, %a0
        move.b  %d2, (%a0)
        move.b  %d3, 2(%a0)
        .ifne   M16
        move.b  #3, 4(%a0)
        move.b  #4, 6(%a0)
        .else
        move.b  SHOWN, 4(%a0)
        move.b  BITS, 6(%a0)
        .endif
        rts

| C1 i n r g b ...
colours:
        moveq   #0, %d1
        move.b  (%a0), %d1              | i
        moveq   #0, %d2
        move.b  2(%a0), %d2             | n
        addq.l  #4, %a0
        bra     3f
        .ifne   M16
1:      moveq   #0, %d3                 | 0RGB, 4 bits each
        move.b  (%a0), %d3
        lsl.w   #4, %d3
        move.b  2(%a0), %d3
        lsl.w   #4, %d3
        move.b  4(%a0), %d3
        lsr.w   #4, %d3
        addq.l  #6, %a0
2:      btst    #0, 0x100011            | the last entry is loaded
        bne     2b
        move.w  %d3, 0x20000
        move.b  %d1, 0x10000B
        addq.w  #1, %d1
3:      dbra    %d2, 1b
        .else
1:      lea     TABLE, %a1              | the ROM's copy, 6 bits a primary,
        add.w   %d1, %a1                | for its opcode 41
        add.w   %d1, %a1
        add.w   %d1, %a1
        moveq   #2, %d3
2:      move.b  (%a0), %d4
        addq.l  #2, %a0
        lsr.b   #2, %d4
        move.b  %d4, (%a1)+
        dbra    %d3, 2b
        cmp.b   #3, SHOWN               | the graphics are shown: now
        bne     4f
        move.b  %d1, 0x40001
        move.b  -3(%a1), 0x40005
        move.b  -2(%a1), 0x40005
        move.b  -1(%a1), 0x40005
4:      addq.w  #1, %d1
3:      dbra    %d2, 1b
        .endif
        rts

| C2 c
clear:
        bsr     idle
        clr.w   WIDTH
        move.w  #0x1038, MODE           | fill, widths in groups of 5 pels
        move.b  #0x88, FUNC
        clr.b   LOGIC
        move.b  (%a0), COLOUR
        clr.w   POS                     | from (0, 0)
        move.w  #0x480, WIDTH           | 128 groups: 640 pels
        move.w  #480 * 8 + 6, GO        | 480 lines down
        bra     idle

| C3 n x y p1..pn
pels:
        bsr     idle
        clr.w   WIDTH
        move.w  #0x1020, MODE           | pels written as they are
        clr.b   FUNC
        move.b  #0x88, LOGIC
        moveq   #0, %d1
        move.b  (%a0), %d1              | n
        move.b  4(%a0), %d2             | x
        lsl.w   #8, %d2
        move.b  2(%a0), %d2
        move.b  8(%a0), %d3             | y
        lsl.w   #8, %d3
        move.b  6(%a0), %d3
        add.w   %d2, %d2
        lea     POS, %a1
        move.w  %d3, (%a1, %d2.w)
        lea     10(%a0), %a0
        bra     1f
| C4 n p1..pn
more:
        moveq   #0, %d1
        move.b  (%a0), %d1
        addq.l  #2, %a0
1:      lea     PEL, %a1
        bra     3f
2:      move.b  (%a0), (%a1)
        addq.l  #2, %a0
3:      dbra    %d1, 2b
        rts

| C5
show:
        .ifeq   M16
        cmp.b   #3, SHOWN
        beq     2f
        move.b  #3, SHOWN
        clr.b   0x40009                 | (dark while it loads)
        lea     TABLE, %a1
        moveq   #0, %d1
        moveq   #15, %d2
        cmp.b   #8, BITS
        bne     1f
        move.w  #255, %d2
1:      move.b  %d1, 0x40001
        move.b  (%a1)+, 0x40005
        move.b  (%a1)+, 0x40005
        move.b  (%a1)+, 0x40005
        addq.w  #1, %d1
        dbra    %d2, 1b
        move.b  PELMASK, 0x40009
        bclr    #0, SHADOW              | the graphics, not the text
        move.b  SHADOW, CTRL
        move.w  #0x2000, %sr            | as the ROM's 41
        .endif
2:      rts

idle:   btst    #0, READY
        beq     idle
        clr.w   GO
        rts
