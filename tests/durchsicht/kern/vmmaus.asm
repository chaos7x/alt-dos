; SPDX-License-Identifier: GPL-2.0-or-later
; VMMAUS.COM - zeigt in der DOS-Box, was INT 33h meldet: Stelle, Tasten und
; Schritte (0Bh, aufsummiert). "G" dahinter: im Modus 13h. Ende mit Taste.
        cpu     286
        org     100h
        mov     al, 3
        test    byte [82h], 40h         ; Buchstabe hinter dem Leerzeichen
        jz      .m
        mov     al, 13h
.m:     xor     ah, ah
        int     10h
        xor     ax, ax
        int     33h
        mov     ax, 1
        int     33h
.l:     mov     ax, 3
        int     33h
        mov     [v], cx
        mov     [v+2], dx
        mov     [v+4], bx
        mov     ax, 0Bh
        int     33h
        add     [v+6], cx
        add     [v+8], dx
        mov     ah, 2
        xor     bh, bh
        xor     dx, dx
        int     10h
        mov     si, v
        mov     cx, 5
.z:     lodsw
        push    cx
        mov     cx, 4
.h:     rol     ax, 4
        push    ax
        and     al, 0Fh
        add     al, '0'
        cmp     al, '9'
        jbe     .o
        add     al, 7
.o:     mov     dl, al
        mov     ah, 2
        int     21h
        pop     ax
        loop    .h
        mov     dl, ' '
        mov     ah, 2
        int     21h
        pop     cx
        loop    .z
        mov     ah, 0Bh
        int     21h
        or      al, al
        jz      .l
        mov     ah, 8
        int     21h
        mov     ax, 3
        int     10h
        mov     ax, 4C00h
        int     21h
v:      times 5 dw 0
