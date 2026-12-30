; SPDX-License-Identifier: GPL-2.0-or-later
; Startdiskette: laesst INT 13h/08h fuer Platten ES:DI veraendern, wie es
; manche BIOS tun, und startet dann die erste Platte. Bootsektoren duerfen
; danach nicht in das fremde Segment lesen.
;   nasm -o es08.img es08.asm; truncate -s 1474560 es08.img
bits 16
org 0x7C00
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 0x7C00
        sti
        cld
        mov     si, hook
        mov     di, 0x500               ; bleibt liegen, bis der Kernel startet
        mov     cx, hend - hook
        rep     movsb
        cli
        mov     ax, [0x4C]
        mov     [0x500 + old - hook], ax
        mov     ax, [0x4E]
        mov     [0x500 + old - hook + 2], ax
        mov     word [0x4C], 0x500
        mov     word [0x4E], 0
        sti
        mov     si, lader               ; Lader nach 0700h, MBR nach 7C00h
        mov     di, 0x700
        mov     cx, lend - lader
        rep     movsb
        jmp     0:0x700
lader:  mov     ax, 0x0201
        mov     bx, 0x7C00
        mov     cx, 1
        mov     dx, 0x0080
        int     0x13
        jmp     0:0x7C00
lend:
hook:   cmp     ah, 8
        jne     .o
        test    dl, 0x80
        jz      .o
        pushf
        call    far [cs:0x500 + old - hook]
        push    word 0xF000             ; ROM: dorthin gelesen geht verloren
        pop     es
        xor     di, di
        retf    2
.o:     jmp     far [cs:0x500 + old - hook]
old:    dd      0
hend:
        times 510-($-$$) db 0
        dw      0xAA55
