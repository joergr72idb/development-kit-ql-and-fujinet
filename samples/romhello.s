| romhello.s - a ROM for the QL ROM port ($C000-$FFFF), GNU as syntax (m68k-linux-gnu-as, apt package
| binutils-m68k-linux-gnu): registers with %, comments with |, hex as 0x. Not as68 syntax (qdosver.s).
| At boot QDOS finds the ROM header, prints the name line and links the SuperBASIC procedures.
| HELLO prints a line in #1 - the frame a FujiNet driver ROM would start from.
| The code is position independent: assembled at 0, objcopy -O binary gives the 16K image.

        .equ UT_MTEXT, 0xd0     | vector: send the text (A1, word length + bytes) to channel A0
        .equ BV_CHBAS, 0x30     | SuperBASIC: offset of the channel table (from A6)
        .equ CH_LENCH, 0x28     | length of one channel table entry

        .text
base:
        .long 0x4afb0001        | ROM port header
        .word procs-base        | SuperBASIC procedures and functions
        .word 0                 | no init routine
        .word name_end-name_txt
name_txt:
        .ascii "QL devkit ROM sample\n"
name_end:
        .even

procs:  .word 1                 | procedures
        .word hello-.
        .byte 5
        .ascii "HELLO"
        .even
        .word 0
        .word 0                 | functions
        .word 0

hello:  move.l BV_CHBAS(%a6),%a0
        move.l CH_LENCH(%a6,%a0.l),%a0  | channel ID of #1 (entry 1)
        lea msg(%pc),%a1
        move.w UT_MTEXT:w,%a2
        jsr (%a2)
        moveq #0,%d0
        rts

msg:    .word msg_end-msg-2
        .ascii "Hello from the ROM port\n"
msg_end:
        .even

        .fill 0x4000-(.-base), 1, 0xff  | fill to 16K (EPROM size)
