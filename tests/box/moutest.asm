; SPDX-License-Identifier: GPL-2.0-or-later
; MOUTEST.COM - Maus in der DOS-Box: zeigt Lage und Tasten aus INT 33h 03h und
; was der Rueckruf (0Ch) meldet, bis eine Taste kommt. Rechts oben steht je
; Zeile: Spalte Zeile Tasten; Zahl der Rueckrufe, Ereignis, SI, DI.
;   nasm -f bin -o moutest.com moutest.asm
        cpu     386
        org     100h
        mov     ax, 0B800h
        mov     gs, ax
        xor     ax, ax
        int     33h
        or      ax, ax
        jz      .nix
        mov     ax, 1
        int     33h
        mov     ax, 0Ch
        mov     cx, 7Fh
        mov     dx, ruf
        int     33h
.l:     mov     ax, 3
        int     33h
        mov     di, 100
        mov     ax, cx
        call    hex
        mov     ax, dx
        call    hex
        mov     ax, bx
        call    hex
        mov     di, 260
        mov     ax, [z]
        call    hex
        mov     ax, [ev]
        call    hex
        mov     ax, [msi]
        call    hex
        mov     ax, [mdi]
        call    hex
        mov     ah, 1
        int     16h
        jz      .l
        mov     ah, 0
        int     16h
        xor     ax, ax
        int     33h
.nix:   mov     ax, 4C00h
        int     21h
ruf:    inc     word [cs:z]
        or      [cs:ev], ax
        mov     [cs:msi], si
        mov     [cs:mdi], di
        retf
hex:    push    cx
        mov     cx, 4
.h:     rol     ax, 4
        push    ax
        and     al, 15
        cmp     al, 10
        sbb     al, 69h
        das
        mov     ah, 1Fh
        mov     [gs:di], ax
        add     di, 2
        pop     ax
        loop    .h
        add     di, 2
        pop     cx
        ret
z       dw      0
ev      dw      0
msi     dw      0
mdi     dw      0
