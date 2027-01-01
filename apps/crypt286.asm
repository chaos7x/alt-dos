; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 5.8 - Rechenkerne fuer SSH auf dem 286: Feldrechnung mod 2^255-19
; (X25519, Ed25519), AES, GHASH und lange Zahlen (RSA, ECDSA). Gegenstueck
; zu crypt386.asm: crypto.c und pki.c benutzen diese Datei nur mit
; -DCR_ASM286 (5.x), sonst rechnet dort C. Nur 286-Befehle.
; Feldrechnung: Produkt spaltenweise und ausgerollt, je Teilprodukt ein MUL
; und drei Additionen, keine Schleifen- und keine Ladebefehle fuer die
; Uebertraege; beim Quadrat zaehlen die gemischten Teilprodukte doppelt
; (136 statt 256 MUL). Kein Sprung haengt von den Zahlen ab.
; Die festen Tabellen von AES und GHASH liegen im Codesegment (lesbar) und
; werden ueber CS gelesen: DGROUP von SFTP ist voll, und den Code teilen
; sich alle Instanzen.
; Watcom-Registerkonvention: Argumente in AX, DX, BX; alle Register ausser
; AX bleiben erhalten. DS = SS (Modell small).

cpu 286
bits 16

segment _TEXT public class=CODE align=1 use16
segment _BSS public class=BSS align=2 use16
group CGROUP _TEXT
group DGROUP _BSS

global aes_enc286_, gmul286_
%ifndef NO_PK
global fe_mul286_, fe_sqr286_, fe_add286_, fe_sub286_
global bn_row286_, bn_add286_, bn_sub286_
%endif

segment _BSS
; Arbeitsplatz, 64 Byte: die Kerne laufen nie gleichzeitig
pr:                                     ; Produkt vor der Reduktion
zb:                                     ; GHASH: Fenster, laeuft abwaerts
zust:   resb    16                      ; AES: Zustand vor und nach der Runde
zneu:    resb    16
xb:     resb    32                      ; GHASH: Faktor

segment _TEXT

%macro COL 4                    ; Spalte %1, Summe in %2 (tief) %3 %4
%assign i 0
%rep 16
  %assign j %1 - i
  %if j >= 0 && j < 16
        mov     ax, [si + 2*i]
        mul     word [di + 2*j]
        add     %2, ax
        adc     %3, dx
        adc     %4, 0
  %endif
  %assign i i+1
%endrep
        mov     [pr + 2*(%1) wrt DGROUP], %2
        xor     %2, %2
%endmacro

%ifndef NO_PK                           ; SMBCLI: keine Kurven, kein RSA
; unsigned fe_mul286(u16 *o, const u16 *a, const u16 *b)
;   o = a * b mod 2^256-38, noch ohne den Uebertrag (Ergebnis AX, mal 38)
fe_mul286_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ax                      ; o
        mov     si, dx
        mov     di, bx
        xor     bx, bx
        xor     cx, cx
        xor     bp, bp
%assign k 0
%rep 10
        COL     k, bx, cx, bp
        COL     k+1, cx, bp, bx
        COL     k+2, bp, bx, cx
  %assign k k+3
%endrep
        COL     30, bx, cx, bp
        mov     [pr + 62 wrt DGROUP], cx
reduce:                                 ; pr -> o, hohe Haelfte mal 38
        pop     di
        mov     si, 38
        xor     cx, cx
%assign i 0
%rep 16
        mov     ax, si
        mul     word [pr + 32 + 2*i wrt DGROUP]
        add     ax, cx
        adc     dx, 0
        add     ax, [pr + 2*i wrt DGROUP]
        adc     dx, 0
        mov     [di + 2*i], ax
        mov     cx, dx
  %assign i i+1
%endrep
        mov     ax, cx
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        ret

; unsigned fe_sqr286(u16 *o, const u16 *a): dasselbe fuer a * a.
; Spalte: gemischte Teilprodukte nach BP:CX:BX summieren, verdoppeln,
; Quadrat der Mitte und Uebertrag (DI = tief, oben auf dem Stapel hoch) dazu
fe_sqr286_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ax
        mov     si, dx
        xor     di, di                  ; Uebertrag tief
        push    di                      ; Uebertrag hoch
%assign k 0
%rep 31
        xor     bx, bx
        xor     cx, cx
        xor     bp, bp
  %assign i 0
  %rep 8
    %assign j k - i
    %if j > i && j < 16
        mov     ax, [si + 2*i]
        mul     word [si + 2*j]
        add     bx, ax
        adc     cx, dx
        adc     bp, 0
    %endif
    %assign i i+1
  %endrep
  %assign i 8
  %rep 7
    %assign j k - i
    %if j > i && j < 16
        mov     ax, [si + 2*i]
        mul     word [si + 2*j]
        add     bx, ax
        adc     cx, dx
        adc     bp, 0
    %endif
    %assign i i+1
  %endrep
        add     bx, bx
        adc     cx, cx
        adc     bp, bp
  %if (k & 1) == 0
        mov     ax, [si + k]            ; a[k/2]
        mul     ax
        add     bx, ax
        adc     cx, dx
        adc     bp, 0
  %endif
        pop     ax
        add     bx, di
        adc     cx, ax
        adc     bp, 0
        mov     [pr + 2*k wrt DGROUP], bx
        mov     di, cx
        push    bp
  %assign k k+1
%endrep
        pop     ax
        mov     [pr + 62 wrt DGROUP], di
        jmp     reduce

; unsigned fe_add286(u16 *o, const u16 *a, const u16 *b) -> Uebertrag
; unsigned fe_sub286(...) -> geborgt
%macro ADDSUB 3
%1:
        push    si
        push    di
        mov     di, ax
        mov     si, dx
        mov     ax, [si]
        %2      ax, [bx]
        mov     [di], ax
%assign i 1
%rep 15
        mov     ax, [si + 2*i]
        %3      ax, [bx + 2*i]
        mov     [di + 2*i], ax
  %assign i i+1
%endrep
        sbb     ax, ax
        neg     ax
        pop     di
        pop     si
        ret
%endmacro

        ADDSUB  fe_add286_, add, adc
        ADDSUB  fe_sub286_, sub, sbb

%endif

; ---------------------------------------------------------------------------
; void aes_enc286(const struct aes *a, const u8 *in, u8 *out)
;   AX = a (rk[240], nr), DX = in, BX = out
; Je Eintrag von Te 2S S S 3S 2S S S 3S: ab Byte 0, 3, 2, 1 gelesen ist das
; der Beitrag von Zeile 0, 1, 2, 3 zu einer Spalte nach MixColumns.
%macro TE 1-*
%rep %0
  %assign x2 ((%1 << 1) ^ ((%1 >> 7) * 11Bh)) & 0FFh
  %assign x3 x2 ^ %1
        db      x2, %1, %1, x3, x2, %1, %1, x3
  %rotate 1
%endrep
%endmacro
        align   2
te:
        TE      63h,7Ch,77h,7Bh,0F2h,6Bh,6Fh,0C5h
        TE      30h,01h,67h,2Bh,0FEh,0D7h,0ABh,76h
        TE      0CAh,82h,0C9h,7Dh,0FAh,59h,47h,0F0h
        TE      0ADh,0D4h,0A2h,0AFh,9Ch,0A4h,72h,0C0h
        TE      0B7h,0FDh,93h,26h,36h,3Fh,0F7h,0CCh
        TE      34h,0A5h,0E5h,0F1h,71h,0D8h,31h,15h
        TE      04h,0C7h,23h,0C3h,18h,96h,05h,9Ah
        TE      07h,12h,80h,0E2h,0EBh,27h,0B2h,75h
        TE      09h,83h,2Ch,1Ah,1Bh,6Eh,5Ah,0A0h
        TE      52h,3Bh,0D6h,0B3h,29h,0E3h,2Fh,84h
        TE      53h,0D1h,00h,0EDh,20h,0FCh,0B1h,5Bh
        TE      6Ah,0CBh,0BEh,39h,4Ah,4Ch,58h,0CFh
        TE      0D0h,0EFh,0AAh,0FBh,43h,4Dh,33h,85h
        TE      45h,0F9h,02h,7Fh,50h,3Ch,9Fh,0A8h
        TE      51h,0A3h,40h,8Fh,92h,9Dh,38h,0F5h
        TE      0BCh,0B6h,0DAh,21h,10h,0FFh,0F3h,0D2h
        TE      0CDh,0Ch,13h,0ECh,5Fh,97h,44h,17h
        TE      0C4h,0A7h,7Eh,3Dh,64h,5Dh,19h,73h
        TE      60h,81h,4Fh,0DCh,22h,2Ah,90h,88h
        TE      46h,0EEh,0B8h,14h,0DEh,5Eh,0Bh,0DBh
        TE      0E0h,32h,3Ah,0Ah,49h,06h,24h,5Ch
        TE      0C2h,0D3h,0ACh,62h,91h,95h,0E4h,79h
        TE      0E7h,0C8h,37h,6Dh,8Dh,0D5h,4Eh,0A9h
        TE      6Ch,56h,0F4h,0EAh,65h,7Ah,0AEh,08h
        TE      0BAh,78h,25h,2Eh,1Ch,0A6h,0B4h,0C6h
        TE      0E8h,0DDh,74h,1Fh,4Bh,0BDh,8Bh,8Ah
        TE      70h,3Eh,0B5h,66h,48h,03h,0F6h,0Eh
        TE      61h,35h,57h,0B9h,86h,0C1h,1Dh,9Eh
        TE      0E1h,0F8h,98h,11h,69h,0D9h,8Eh,94h
        TE      9Bh,1Eh,87h,0E9h,0CEh,55h,28h,0DFh
        TE      8Ch,0A1h,89h,0Dh,0BFh,0E6h,42h,68h
        TE      41h,99h,2Dh,0Fh,0B0h,54h,0BBh,16h

%macro BIDX 1                   ; BX = 8 * Byte
        mov     bl, [%1 wrt DGROUP]
        xor     bh, bh
        shl     bx, 3
%endmacro

%macro ROUND 2                  ; %1 -> %2, Rundenschluessel ab BP
%assign c 0
%rep 4
        BIDX    %1 + 4*c
        mov     ax, [cs:bx + te]
        mov     dx, [cs:bx + te + 2]
        BIDX    %1 + ((4*c + 5) & 15)
        xor     ax, [cs:bx + te + 3]
        xor     dx, [cs:bx + te + 5]
        BIDX    %1 + ((4*c + 10) & 15)
        xor     ax, [cs:bx + te + 2]
        xor     dx, [cs:bx + te + 4]
        BIDX    %1 + ((4*c + 15) & 15)
        xor     ax, [cs:bx + te + 1]
        xor     dx, [cs:bx + te + 3]
        xor     ax, [bp + 4*c]
        xor     dx, [bp + 4*c + 2]
        mov     [%2 + 4*c wrt DGROUP], ax
        mov     [%2 + 4*c + 2 wrt DGROUP], dx
  %assign c c+1
%endrep
        add     bp, 16
%endmacro

aes_enc286_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        mov     di, bx
        mov     si, dx
        mov     bp, ax
%assign i 0
%rep 8
        mov     ax, [si + 2*i]
        xor     ax, [bp + 2*i]
        mov     [zust + 2*i wrt DGROUP], ax
  %assign i i+1
%endrep
        mov     cl, [bp + 240]          ; 10 oder 14 Runden
        xor     ch, ch
        shr     cx, 1
        dec     cx                      ; 4 bzw. 6 Doppelrunden
        add     bp, 16
        ROUND   zust, zneu
.r:     ROUND   zneu, zust
        ROUND   zust, zneu
        dec     cx
        jz      .l
        jmp     .r
.l:                                     ; letzte Runde ohne MixColumns
%assign c 0
%rep 8
        BIDX    zneu + ((2*c + 4 * ((2*c) & 3)) & 15)
        mov     al, [cs:bx + te + 1]
        BIDX    zneu + ((2*c + 1 + 4 * ((2*c + 1) & 3)) & 15)
        mov     ah, [cs:bx + te + 1]
        xor     ax, [bp + 2*c]
        mov     [di + 2*c], ax
  %assign c c+1
%endrep
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        ret

; ---------------------------------------------------------------------------
; void gmul286(u8 *x, const u8 *t): x = x * H in GF(2^128) (GCM)
;   AX = x, DX = t: 16 Vielfache fuers obere, 16 fuers untere Halbbyte
;   (crypto.c gtab). Horner von Byte 15 an; "mal x^8" ist ein Schieben um ein
;   Byte: das Fenster in zb rueckt um eins, das hinausfallende Byte kommt
;   ueber rtab vorn wieder herein.
        align   2
rtab:
%assign b 0
%rep 256
  %assign v 0
  %assign j 0
  %rep 8
    %if b & (1 << j)
      %assign v v ^ (0E100h >> (7 - j))
    %endif
    %assign j j+1
  %endrep
        dw      ((v >> 8) | (v << 8)) & 0FFFFh
  %assign b b+1
%endrep

gmul286_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ax
        mov     di, ax
        xor     cx, cx
%assign i 0
%rep 8
        mov     ax, [di + 2*i]
        mov     [xb + 2*i wrt DGROUP], ax
        mov     [zb + 16 + 2*i wrt DGROUP], cx
  %assign i i+1
%endrep
        mov     bp, zb + 16 wrt DGROUP
        mov     cx, 16
.b:     mov     bl, [bp + 15]           ; faellt hinaus
        xor     bh, bh
        add     bx, bx
        mov     ax, [cs:bx + rtab]
        dec     bp
        mov     byte [bp], 0
        xor     [bp], ax
        mov     al, [bp + xb - zb]
        xor     ah, ah
        mov     bx, ax
        and     bx, 0F0h
        and     al, 0Fh
        shl     ax, 4
        mov     si, ax
        add     bx, dx
        add     si, dx
%assign i 0
%rep 8
        mov     ax, [bx + 2*i]
        xor     ax, [si + 256 + 2*i]
        xor     [bp + 2*i], ax
  %assign i i+1
%endrep
        dec     cx
        jz      .e
        jmp     .b
.e:     pop     di
%assign i 0
%rep 8
        mov     ax, [zb + 2*i wrt DGROUP]
        mov     [di + 2*i], ax
  %assign i i+1
%endrep
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        ret

%ifndef NO_PK
; ---------------------------------------------------------------------------
; Lange Zahlen fuer pki.c, n Worte
; unsigned bn_row286(u16 *t, const u16 *b, u16 a, unsigned n)
;   t += a * b, n durch 4 teilbar -> Uebertrag
bn_row286_:
        push    dx
        push    si
        push    di
        push    bp
        push    cx
        mov     di, ax
        mov     si, dx
        mov     bp, bx                  ; a
        mov     bx, cx
        shr     bx, 2
        xor     cx, cx                  ; Uebertrag
.n:
%assign i 0
%rep 4
        mov     ax, [si + 2*i]
        mul     bp
        add     ax, cx
        adc     dx, 0
        add     [di + 2*i], ax
        adc     dx, 0
        mov     cx, dx
  %assign i i+1
%endrep
        add     si, 8
        add     di, 8
        dec     bx
        jnz     .n
        mov     ax, cx
        pop     cx
        mov     bx, bp
        pop     bp
        pop     di
        pop     si
        pop     dx
        ret

; unsigned bn_add286(u16 *r, const u16 *a, const u16 *b, unsigned n)
%macro BNAS 2
%1:
        push    bx
        push    cx
        push    si
        push    di
        mov     di, ax
        mov     si, dx
        clc
.n:     mov     ax, [si]
        %2      ax, [bx]
        mov     [di], ax
        inc     si
        inc     si
        inc     bx
        inc     bx
        inc     di
        inc     di
        dec     cx
        jnz     .n
        sbb     ax, ax
        neg     ax
        pop     di
        pop     si
        pop     cx
        pop     bx
        ret
%endmacro
        BNAS    bn_add286_, adc
        BNAS    bn_sub286_, sbb
%endif
