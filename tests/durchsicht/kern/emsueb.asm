; SPDX-License-Identifier: GPL-2.0-or-later
; EMSUEB.COM - INT 67h AH=57h mit ueberlappenden Bereichen (EMS 4.0): das
; Ziel muss danach stimmen, Kopieren gibt 92h, Tauschen 97h
cpu 8086
org 100h
        mov     ah, 41h
        int     67h
        mov     [rahmen], bx
        mov     ah, 43h
        mov     bx, 4
        int     67h
        or      ah, ah
        jnz     ende
        mov     [h], dx
        mov     [r1+5], dx
        mov     [r1+12], dx
        mov     si, m1                  ; Ziel 100 Byte hinter der Quelle
        mov     di, 100
        xor     bx, bx
        mov     al, 0
        call    fall
        mov     si, m2                  ; Ziel 100 Byte davor
        xor     di, di
        mov     bx, 100
        mov     al, 0
        call    fall
        mov     si, m3                  ; Ziel 20000 dahinter
        mov     di, 20000
        xor     bx, bx
        mov     al, 0
        call    fall
        mov     si, m4                  ; Tauschen: abgelehnt, unveraendert
        mov     di, 100
        xor     bx, bx
        mov     al, 1
        call    fall
        mov     dx, [h]
        mov     ah, 45h
        int     67h
ende:   int     20h

; al = Unterfunktion, bx = Quelle, di = Ziel (Versatz ab Seite 0), si = Name
fall:   mov     [uf], al
        mov     [q], bx
        mov     [z], di
        mov     [r1+7], bx
        mov     [r1+14], di
        mov     dx, si
        mov     ah, 9
        int     21h
        call    karte
        mov     es, [rahmen]
        xor     di, di                  ; Muster f(i) = 7i + 13(i/256)
.m:     call    f
        mov     [es:di], al
        inc     di
        jnz     .m
        mov     ah, 57h
        mov     al, [uf]
        mov     si, r1
        int     67h
        mov     al, ah
        call    hex
        call    karte
        mov     es, [rahmen]
        mov     cx, [r1]
        mov     bx, [z]
        mov     di, [q]
        cmp     byte [uf], 1
        jne     .v
        mov     di, bx                  ; Tauschen: alles wie vorher
.v:     call    f
        cmp     al, [es:bx]
        jne     .f
        inc     di
        inc     bx
        loop    .v
        mov     dx, ok
        jmp     .a
.f:     mov     dx, nok
.a:     mov     ah, 9
        int     21h
        ret

f:      mov     ax, di                  ; Muster fuer di -> al
        mov     ah, 0
        push    cx
        mov     cx, ax
        shl     al, 1
        shl     al, 1
        shl     al, 1
        sub     al, cl
        mov     cx, di
        mov     cl, ch
        add     al, cl
        shl     cl, 1
        shl     cl, 1
        add     al, cl
        shl     cl, 1
        add     al, cl
        pop     cx
        ret

karte:  mov     cx, 4                   ; Seiten 0-3 in den Rahmen
        mov     dx, [h]
.k:     mov     bx, cx
        dec     bx
        mov     al, bl
        mov     ah, 44h
        push    cx
        int     67h
        pop     cx
        loop    .k
        ret

hex:    push    ax
        mov     cl, 4
        shr     al, cl
        call    .n
        pop     ax
        and     al, 15
.n:     add     al, 90h
        daa
        adc     al, 40h
        daa
        mov     dl, al
        mov     ah, 2
        int     21h
        ret

m1      db 'Kopieren, Ziel 100 dahinter:   $'
m2      db 'Kopieren, Ziel 100 davor:      $'
m3      db 'Kopieren, Ziel 20000 dahinter: $'
m4      db 'Tauschen, ueberlappt:          $'
ok      db ' Inhalt stimmt', 13, 10, '$'
nok     db ' INHALT FALSCH', 13, 10, '$'
r1      dd 40000                        ; Laenge
        db 1                            ; Quelle: EMS, Handle, Versatz, Seite
        dw 0, 0, 0
        db 1
        dw 0, 0, 0
rahmen  dw 0
h       dw 0
q       dw 0
z       dw 0
uf      db 0
