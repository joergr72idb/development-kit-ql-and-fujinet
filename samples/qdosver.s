; long qdos_version(void) - MT.INF (TRAP #1, D0 = 0): D2 = QDOS version as 4 ASCII bytes
; C68 calling convention: result in D0, D2-D7/A2-A5 must be preserved
        .text
        .globl  _qdos_version
_qdos_version:
        movem.l d2-d3/a0,-(a7)
        moveq   #0,d0
        trap    #1
        move.l  d2,d0
        movem.l (a7)+,d2-d3/a0
        rts
