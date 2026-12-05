; romhello.asm - a ROM for the QL ROM port ($C000-$FFFF), vasm (Motorola syntax), -Fbin
; At boot QDOS finds the ROM header, prints the name line and links the SuperBASIC procedures.
; HELLO prints a line in #1 - the frame a FujiNet driver ROM would start from.

UT_MTEXT    equ $d0             ; vector: send the text (A1, word length + bytes) to channel A0
BV_CHBAS    equ $30             ; SuperBASIC: offset of the channel table (from A6)
CH_LENCH    equ $28             ; length of one channel table entry

            org $c000
base:
            dc.l $4afb0001      ; ROM port header
            dc.w procs-base     ; SuperBASIC procedures and functions
            dc.w 0              ; no init routine
            dc.w name_end-name_txt
name_txt:   dc.b "QL devkit ROM sample",10
name_end:
            even

procs:      dc.w 1              ; procedures
            dc.w hello-*
            dc.b 5,"HELLO"
            even
            dc.w 0
            dc.w 0              ; functions
            dc.w 0

hello:      move.l BV_CHBAS(a6),a0
            move.l CH_LENCH(a6,a0.l),a0     ; channel ID of #1 (entry 1)
            lea msg(pc),a1
            move.w UT_MTEXT,a2
            jsr (a2)
            moveq #0,d0
            rts

msg:        dc.w msg_end-msg-2
            dc.b "Hello from the ROM port",10
msg_end:
            even

            dcb.b $10000-*,$ff  ; fill to 16K (EPROM size)
