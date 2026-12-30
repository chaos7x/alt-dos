; SPDX-License-Identifier: GPL-2.0-or-later
; VGA-Register einer DOS-Box ueber einen Sitzungswechsel: Indexregister
; einmal gesetzt, danach nur gelesen. Bild 13h; Enter beendet.
; VGAIDX [Y] (Y: Mode X, sonst 13h). Ergebnis auf der Standardausgabe.
        cpu 8086
        org 100h
start:  mov ax, 13h
        int 10h
        cmp byte [82h], 'y'
        jne .s
        mov dx, 3C4h
        mov ax, 0604h
        out dx, ax
        mov dx, 3D4h
        mov ax, 0014h
        out dx, ax
        mov ax, 0E317h
        out dx, ax
.s:     mov dx, 3C4h
        mov al, 2
        out dx, al
        mov dx, 3CEh
        mov al, 8
        out dx, al
        mov dx, 3D4h
        mov al, 13h
        out dx, al
        mov ax, 0A000h
        mov es, ax
.l:     mov dx, 3C5h                    ; nur Daten: Map Mask
        mov al, 0Fh
        out dx, al
        inc byte [es:0]
        call chk
        jnc .g
        mov byte [bad], 1
.g:     mov ah, 1
        int 16h
        jz .l
        mov ah, 0
        int 16h
        mov dx, 3C4h                    ; Synchron-Reset noch aus?
        mov al, 0
        out dx, al
        inc dx
        in al, dx
        mov [sq0], al
        mov ax, 3
        int 10h
        mov dx, ok
        cmp byte [bad], 0
        je .o
        mov dx, fe
.o:     mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h
chk:    mov dx, 3C4h
        in al, dx
        and al, 7
        cmp al, 2
        jne .b
        mov dx, 3CEh
        in al, dx
        and al, 0Fh
        cmp al, 8
        jne .b
        mov dx, 3D4h
        in al, dx
        and al, 3Fh
        cmp al, 13h
        jne .b
        clc
        ret
.b:     mov byte [es:320], 0Ch
        stc
        ret
bad     db 0
sq0     db 0
ok:     db 'VGA-Index: ok', 13, 10, '$'
fe:     db 'VGA-Index: FEHLER', 13, 10, '$'
