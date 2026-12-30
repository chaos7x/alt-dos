; SPDX-License-Identifier: GPL-2.0-or-later
; MEMTEST.COM - Speicher ueber 640 KB in der DOS-Box: XMS, HMA, A20, UMBs, EMS
; und die Abfragen dazu. Laeuft in der Box der 6.x und der 7.x.
;   nasm -f bin -o memtest.com memtest.asm
        cpu     386
        org     100h

%macro PRUEF 2                  ; Bedingung fuer "gut", Text
        j%1     %%g
        mov     dx, %%t
        call    fehler
        jmp     %%w
%%t:    db      %2, 13, 10, "$"
%%g:
%%w:
%endmacro

        mov     ah, 4Ah         ; Speicher hinter uns frei
        mov     bx, 400h
        int     21h
        mov     ax, 4300h
        int     2Fh
        cmp     al, 80h
        PRUEF   e, "4300h"
        mov     ax, 4310h
        int     2Fh
        mov     [xe], bx
        mov     [xe+2], es
        push    ds
        pop     es

; --- Bloecke
        mov     ah, 8
        call    far [xe]
        mov     [frei], ax
        cmp     ax, 1024
        PRUEF   ae, "XMS frei unter 1 MB"
        mov     ah, 9
        mov     dx, 512
        call    far [xe]
        mov     [h1], dx
        cmp     ax, 1
        PRUEF   e, "XMS anlegen"
        mov     di, buf         ; Muster hin und zurueck, ungerade Stelle
        mov     cx, 1000
        xor     ax, ax
.m:     stosw
        add     ax, 7
        loop    .m
        mov     word [mv], 2000
        mov     word [mv+2], 0
        mov     word [mv+4], 0
        mov     word [mv+6], buf
        mov     [mv+8], ds
        mov     ax, [h1]
        mov     [mv+10], ax
        mov     dword [mv+12], 300001
        mov     si, mv
        mov     ah, 0Bh
        call    far [xe]
        cmp     ax, 1
        PRUEF   e, "XMS hin"
        mov     ax, [h1]
        mov     [mv+4], ax
        mov     dword [mv+6], 300001
        mov     word [mv+10], 0
        mov     word [mv+12], buf2
        mov     [mv+14], ds
        mov     si, mv
        mov     ah, 0Bh
        call    far [xe]
        mov     si, buf
        mov     di, buf2
        mov     cx, 1000
        repe    cmpsw
        PRUEF   e, "XMS Inhalt"
        mov     dword [mv+6], 523000    ; ueber das Ende hinaus
        mov     si, mv
        mov     ah, 0Bh
        call    far [xe]
        cmp     ax, 0
        PRUEF   e, "XMS Grenze"
        mov     ah, 0Fh         ; vergroessern, Inhalt bleibt
        mov     dx, [h1]
        mov     bx, 700
        call    far [xe]
        cmp     ax, 1
        PRUEF   e, "XMS vergroessern"
        mov     ah, 0Eh
        mov     dx, [h1]
        call    far [xe]
        cmp     dx, 700
        PRUEF   e, "XMS Groesse"
        mov     dword [mv+6], 300001
        mov     word [buf2], 0FFFFh
        mov     si, mv
        mov     ah, 0Bh
        call    far [xe]
        mov     si, buf
        mov     di, buf2
        mov     cx, 1000
        repe    cmpsw
        PRUEF   e, "XMS Inhalt nach Vergroessern"
        mov     ah, 0Ch
        mov     dx, [h1]
        call    far [xe]
        mov     ah, 0Ah         ; gesperrt: geht nicht
        mov     dx, [h1]
        call    far [xe]
        cmp     bl, 0ABh
        PRUEF   e, "XMS Sperre"
        mov     ah, 0Dh
        mov     dx, [h1]
        call    far [xe]
        mov     ah, 0Ah
        mov     dx, [h1]
        call    far [xe]
        cmp     ax, 1
        PRUEF   e, "XMS freigeben"
        mov     ah, 8
        call    far [xe]
        cmp     ax, [frei]
        PRUEF   e, "XMS nachher weniger frei"

; --- HMA: das DOS sitzt darin; A20 aus spiegelt den Anfang
        mov     ah, 1
        mov     dx, 0FFFFh
        call    far [xe]
        cmp     bl, 91h
        PRUEF   e, "HMA war frei"
        mov     ax, 3306h
        int     21h
        test    dh, 10h
        PRUEF   nz, "DOS nicht in der HMA"
        mov     ah, 4
        call    far [xe]
        mov     ah, 6
        call    far [xe]
        mov     ah, 7
        call    far [xe]
        cmp     ax, 0
        PRUEF   e, "A20 bleibt an"
        mov     ax, 0FFFFh
        mov     fs, ax
        xor     ax, ax
        mov     gs, ax
        mov     eax, [gs:4F0h]
        mov     dword [gs:4F0h], 12345678h
        cmp     dword [fs:500h], 12345678h
        PRUEF   e, "A20 aus: kein Umlauf"
        mov     dword [fs:500h], 9ABCDEF0h
        cmp     dword [gs:4F0h], 9ABCDEF0h
        PRUEF   e, "A20 aus: Schreiben"
        mov     ah, 30h         ; DOS muss sie selbst wieder anschalten
        int     21h
        cmp     al, 5
        PRUEF   ae, "DOS nach A20 aus"
        mov     ah, 3
        call    far [xe]
        mov     dword [gs:4F0h], 11111111h
        cmp     dword [fs:500h], 11111111h
        PRUEF   ne, "A20 an: Umlauf"

; --- UMBs
        mov     ax, 5803h
        mov     bx, 1
        int     21h
        PRUEF   nc, "UMBs verbinden"
        mov     ax, 5801h
        mov     bx, 41h
        int     21h
        mov     ah, 48h
        mov     bx, 100h
        int     21h
        PRUEF   nc, "UMB anfordern"
        cmp     ax, 0C800h
        PRUEF   ae, "UMB liegt unten"
        mov     es, ax
        mov     word [es:10], 0A55Ah
        cmp     word [es:10], 0A55Ah
        PRUEF   e, "UMB haelt nichts"
        mov     ah, 49h
        int     21h
        mov     ax, 5801h
        xor     bx, bx
        int     21h
        mov     ax, 5803h
        xor     bx, bx
        int     21h

; --- EMS
        mov     dx, emm
        mov     ax, 3D00h
        int     21h
        PRUEF   nc, "EMMXXXX0"
        mov     bx, ax
        mov     ah, 3Eh
        int     21h
        mov     ah, 41h
        int     67h
        mov     [fr], bx
        cmp     ah, 0
        PRUEF   e, "EMS Rahmen"
        mov     ah, 42h
        int     67h
        mov     [frei], bx
        cmp     bx, 32
        PRUEF   ae, "EMS frei unter 512 KB"
        mov     ah, 43h
        mov     bx, 20
        int     67h
        mov     [h1], dx
        cmp     ah, 0
        PRUEF   e, "EMS anlegen"
        mov     es, [fr]
        xor     bx, bx          ; jede Seite kennzeichnen
.e:     mov     ax, 4401h
        mov     dx, [h1]
        int     67h
        or      ah, ah
        jnz     .ef
        mov     [es:4000h], bx
        mov     [es:7FFEh], bx
        inc     bx
        cmp     bx, 20
        jb      .e
        xor     bx, bx
.e2:    mov     ax, 4403h
        mov     dx, [h1]
        int     67h
        cmp     [es:0C000h], bx
        jne     .ef
        cmp     [es:0FFFEh], bx
        jne     .ef
        inc     bx
        cmp     bx, 20
        jb      .e2
.ef:    cmp     bx, 20
        PRUEF   e, "EMS Seiten"
        mov     bx, 5           ; dieselbe Seite zweimal
        mov     ax, 4400h
        mov     dx, [h1]
        int     67h
        mov     ax, 4402h
        int     67h
        mov     word [es:100h], 4711
        cmp     word [es:8100h], 4711
        PRUEF   e, "EMS Seite doppelt"
        mov     word [mv], 100h         ; 57h: aus Seite 5 hierher
        mov     word [mv+2], 0
        mov     byte [mv+4], 1
        mov     ax, [h1]
        mov     [mv+5], ax
        mov     word [mv+7], 100h
        mov     word [mv+9], 5
        mov     byte [mv+11], 0
        mov     word [mv+12], 0
        mov     word [mv+14], buf2
        mov     [mv+16], ds
        mov     ax, 5700h
        mov     si, mv
        int     67h
        cmp     word [buf2], 4711
        PRUEF   e, "EMS 57h"
        mov     word [mv], ziel         ; 56h: einblenden und rufen
        mov     [mv+2], cs
        mov     byte [mv+4], 1
        mov     word [mv+5], l1
        mov     [mv+7], ds
        mov     byte [mv+9], 1
        mov     word [mv+10], l2
        mov     [mv+12], ds
        mov     ax, 5600h
        mov     dx, [h1]
        mov     si, mv
        int     67h
        cmp     word [sah], 7
        PRUEF   e, "EMS 56h im Ziel"
        cmp     word [es:0], 9
        PRUEF   e, "EMS 56h danach"
        mov     ah, 45h
        mov     dx, [h1]
        int     67h
        mov     ah, 42h
        int     67h
        cmp     bx, [frei]
        PRUEF   e, "EMS nachher weniger frei"

; --- Maus: es gibt den Treiber, Grenzen und Lage stimmen
        xor     ax, ax
        int     33h
        cmp     ax, 0FFFFh
        PRUEF   e, "keine Maus"
        mov     ax, 4
        mov     cx, 700
        mov     dx, 80
        int     33h
        mov     ax, 3
        int     33h
        cmp     cx, 632
        PRUEF   e, "Maus Spalte"
        cmp     dx, 80
        PRUEF   e, "Maus Zeile"

        cmp     byte [n], 0
        mov     dx, gut
        je      .z
        mov     dx, schl
.z:     mov     ah, 9
        int     21h
        mov     al, [n]
        mov     ah, 4Ch
        int     21h

ziel:   mov     ax, [es:0]
        mov     [sah], ax
        retf

fehler: inc     byte [n]
        push    dx
        mov     dx, ft
        mov     ah, 9
        int     21h
        pop     dx
        mov     ah, 9
        int     21h
        ret

ft      db      "MEMTEST: Fehler: $"
gut     db      "MEMTEST: alles gut", 13, 10, "$"
schl    db      "MEMTEST: gescheitert", 13, 10, "$"
emm     db      "EMMXXXX0", 0
n       db      0
l1      dw      7, 0
l2      dw      9, 0
        section .bss
xe      resd    1
h1      resw    1
frei    resw    1
fr      resw    1
sah     resw    1
mv      resb    20
buf     resw    1001
buf2    resw    1001
