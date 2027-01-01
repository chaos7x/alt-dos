; SPDX-License-Identifier: GPL-2.0-or-later
; EMSTEST.COM - EMS der DOS-Box: Lage des Rahmens, acht logische Seiten ueber
; alle vier Plaetze beschreiben und pruefen, auch nach einem Ausflug in die
; Grafik (Modus 13h, Video-BIOS, Kopien der ROM-Seiten werden verworfen)
cpu 286
org 100h
        push    es
        mov     ax, 3567h
        int     21h
        cmp     word [es:10], 'EM'
        pop     es
        mov     dx, t_no
        jne     aus
        mov     ah, 41h
        int     67h
        or      ah, ah
        mov     dx, t_no
        jnz     aus
        mov     [fr], bx
        mov     dx, t_fr
        call    text
        mov     ax, [fr]
        call    hex
        mov     ah, 43h
        mov     bx, 8
        int     67h
        mov     [h], dx
        or      ah, ah
        mov     dx, t_al
        jnz     aus
        mov     byte [st], 1            ; schreiben
        call    lauf
        mov     byte [st], 0
        mov     dx, t_1
        call    lauf2
        mov     ax, 0C000h              ; das Video-BIOS ist noch da
        mov     es, ax
        cmp     word [es:0], 0AA55h
        mov     dx, t_v
        jne     aus
        mov     ax, 13h
        int     10h
        mov     ax, 0A000h
        mov     es, ax
        xor     di, di
        mov     cx, 32000
        mov     ax, 0505h
        rep     stosw
        call    lauf
        push    word [bad]
        mov     ax, 3
        int     10h
        pop     word [bad]
        mov     dx, t_2
        call    urteil
        mov     dx, t_3
        call    lauf2
        mov     ah, 45h
        mov     dx, [h]
        int     67h
        or      ah, ah
        mov     dx, t_al
        jnz     aus
        mov     dx, t_end
aus:    call    text
        mov     ax, 4C00h
        int     21h
text:   mov     ah, 9
        int     21h
        ret
lauf2:  push    dx
        call    lauf
        pop     dx
urteil: call    text
        mov     dx, t_ok
        cmp     word [bad], 0
        je      text
        mov     dx, t_bad
        jmp     text
; Seite p in Platz (p + st) & 3, Muster p * 257 + Versatz
lauf:   mov     word [bad], 0
        xor     si, si
.p:     mov     ax, si
        add     al, [st]
        and     al, 3
        mov     bp, ax
        mov     ah, 44h
        mov     bx, si
        mov     dx, [h]
        int     67h
        or      ah, ah
        jz      .ok
        inc     word [bad]
.ok:    mov     ax, bp
        and     ax, 3
        shl     ax, 10
        add     ax, [fr]
        mov     es, ax
        mov     ax, si
        mov     ah, al
        xor     di, di
        mov     cx, 2000h
.w:     cmp     byte [st], 0
        je      .r
        mov     [es:di], ax
.r:     cmp     [es:di], ax
        je      .n
        inc     word [bad]
.n:     add     ax, 7
        add     di, 2
        loop    .w
        inc     si
        cmp     si, 8
        jb      .p
        ret
hex:    mov     cx, 4
.h:     rol     ax, 4
        push    ax
        and     al, 15
        add     al, '0'
        cmp     al, '9'
        jbe     .z
        add     al, 7
.z:     mov     dl, al
        mov     ah, 2
        int     21h
        pop     ax
        loop    .h
        ret
t_no    db 'kein EMS', 13, 10, '$'
t_fr    db 'Rahmen $'
t_al    db ' Anlegen/Freigeben FEHLER', 13, 10, '$'
t_v     db ' Video-BIOS weg', 13, 10, '$'
t_1     db ', Seiten $'
t_2     db ', in Grafik $'
t_3     db ', danach $'
t_ok    db 'ok$'
t_bad   db 'FEHLER$'
t_end   db 13, 10, '$'
fr      dw 0
h       dw 0
bad     dw 0
st      db 0
