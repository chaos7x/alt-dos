; SPDX-License-Identifier: GPL-2.0-or-later
; DEMTEST.COM - prueft kernel/dem.c aus der DOS-Box (29.12.2026):
;  1. zwei Dateien, deren Namen frueher denselben Hash hatten (DATA000 und
;     DATA03S), gleichzeitig offen: jede liest und schreibt ihren Inhalt
;  2. Suchen und Loeschen mit Platzhaltern in einem Verzeichnis ueber 78
;     Zeichen: darf nicht im Verzeichnis darueber landen
; Vorbereitung und Aufruf: tests/box/demtest.cmd. Ergebnis C:\DEMTEST.LOG
cpu 8086
org 100h
        mov     ah, 3Ch
        xor     cx, cx
        mov     dx, f_log
        int     21h
        mov     [log], ax
        mov     dx, f_a
        mov     si, t_a
        call    mach
        mov     dx, f_b
        mov     si, t_b
        call    mach
        mov     ax, 3D02h
        mov     dx, f_a
        int     21h
        mov     [ha], ax
        mov     ax, 3D02h
        mov     dx, f_b
        int     21h
        mov     [hb], ax
        mov     bx, ax
        mov     ah, 3Fh
        mov     cx, 4
        mov     dx, buf
        int     21h
        mov     al, [buf]
        cmp     al, 'B'
        mov     si, m_h1
        call    erg
        mov     bx, [hb]                ; in B schreiben, A muss bleiben
        mov     ax, 4200h
        xor     cx, cx
        xor     dx, dx
        int     21h
        mov     ah, 40h
        mov     cx, 4
        mov     dx, t_c
        int     21h
        mov     bx, [ha]
        mov     ah, 3Eh
        int     21h
        mov     bx, [hb]
        mov     ah, 3Eh
        int     21h
        mov     ax, 3D00h
        mov     dx, f_a
        int     21h
        mov     bx, ax
        mov     ah, 3Fh
        mov     cx, 4
        mov     dx, buf
        int     21h
        mov     ah, 3Eh
        int     21h
        cmp     byte [buf], 'A'
        mov     si, m_h2
        call    erg
        ; langes Verzeichnis
        mov     ah, 1Ah
        mov     dx, dta
        int     21h
        mov     ah, 4Eh
        mov     cx, 0
        mov     dx, f_tief
        int     21h
        jc      .s1                     ; nicht gefunden: in Ordnung
        cmp     byte [dta+1Eh], 'T'     ; TIEF.TMP
        jmp     .s2
.s1:    cmp     al, al
.s2:    mov     si, m_s
        call    erg
        mov     ah, 41h
        mov     dx, f_tief
        int     21h
        mov     word [dpl], 4100h       ; 5D00h: Platzhalter erlaubt
        mov     word [dpl+6], f_tief
        mov     [dpl+12], ds
        mov     dx, dpl
        mov     ax, 5D00h
        int     21h
        mov     ax, 4300h
        mov     dx, f_oben
        int     21h
        mov     al, 0
        adc     al, 0
        cmp     al, 0
        mov     si, m_d
        call    erg
        mov     ax, 4C00h
        int     21h

mach:   push    si
        mov     ah, 3Ch
        xor     cx, cx
        int     21h
        mov     bx, ax
        pop     dx
        mov     ah, 40h
        mov     cx, 4
        int     21h
        mov     ah, 3Eh
        int     21h
        ret

erg:    mov     di, m_ok                ; ZF = in Ordnung, SI = Text
        jz      .o
        mov     di, m_bad
.o:     mov     dx, di
        mov     cx, 8
        call    aus
        mov     dx, si
        mov     cx, 40
aus:    mov     bx, [log]
        mov     ah, 40h
        int     21h
        ret

f_log   db 'C:\DEMTEST.LOG',0
f_a     db 'C:\DATA000.TMP',0
f_b     db 'C:\DATA03S.TMP',0
%define TIEF 'C:\VERZEI01\VERZEI02\VERZEI03\VERZEI04\VERZEI05\VERZEI06\VERZEI07\VERZEI08\ABC\'
f_tief  db TIEF,'XY\*.TMP',0
f_oben  db TIEF,'OBEN.TMP',0
t_a     db 'AAAA'
t_b     db 'BBBB'
t_c     db 'CCCC'
m_ok    db 'ok      '
m_bad   db 'FEHLER  '
;           1234567890123456789012345678901234567890
m_h1    db 'zweite Datei liest ihren Inhalt       ',13,10
m_h2    db 'Schreiben laesst die erste stehen     ',13,10
m_s     db 'Suche im langen Verzeichnis           ',13,10
m_d     db 'DEL *.TMP nicht im Verzeichnis darueber',10
log     dw 0
ha      dw 0
hb      dw 0
buf     times 8 db 0
dpl     times 11 dw 0
dta     times 64 db 0
