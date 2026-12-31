; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; bldmmx.asm - Bausteine der Bilddekoder mit MMX: fertigen 8x8-Block ins Bild
; setzen und Bewegungsausgleich. Ergebnis Bit fuer Bit wie der C-Weg daneben.
; Aufruf wie C, alles auf dem Stapel; danach vo_emms() (vidmmx.asm).
;   void mm_put(int *s, unsigned char *p, int dw, int set)
;       64 Werte zu 32 Bit nach p, auf 0..255 begrenzt; set = 0: zum Bild
;       darunter addieren. s ist danach leer
;   void mm_mc(const unsigned char *s, unsigned char *d, int dw, int bs, int how)
;       bs mal bs Punkte (8 oder 16); how: 1 halber Punkt senkrecht, 2 waagerecht,
;       4 mit dem Ziel mitteln, 8 (allein mit 1 und 2) abrunden
;   void mm_col(const short *b, int *t, int all)
;       Spalten der IDCT (simple_idct, sidct.h): 64 Werte zu 32 Bit, fertig
;       geschoben, nach t (weiter mit mm_put). all = 0: Zeilen 4 bis 7 sind leer
cpu 586
%ifidn __OUTPUT_FORMAT__, obj
segment _TEXT public class=CODE use32 align=16
%else
section .note.GNU-stack noalloc noexec nowrite progbits
section .text align=16
%endif
global mm_put, mm_mc, mm_col

align 16
m7f:    times 8 db 7Fh
m3f:    times 8 db 3Fh
m03:    times 8 db 03h
m02:    times 8 db 02h
m01:    times 8 db 01h

align 16
mm_put: push    esi
        mov     esi, [esp + 8]
        mov     edx, [esp + 12]
        mov     eax, [esp + 16]
        mov     ecx, 8
        pxor    mm7, mm7
        cmp     dword [esp + 20], 0
        je      .add
align 16
.set:   movq    mm0, [esi]
        movq    mm1, [esi + 16]
        packssdw mm0, [esi + 8]
        packssdw mm1, [esi + 24]
        movq    [esi], mm7
        packuswb mm0, mm1
        movq    [esi + 8], mm7
        movq    [edx], mm0
        movq    [esi + 16], mm7
        movq    [esi + 24], mm7
        add     edx, eax
        add     esi, 32
        dec     ecx
        jnz     .set
        pop     esi
        ret
align 16
.add:   movq    mm0, [esi]
        movq    mm2, [edx]
        movq    mm1, [esi + 16]
        movq    mm3, mm2
        packssdw mm0, [esi + 8]
        punpcklbw mm2, mm7
        packssdw mm1, [esi + 24]
        punpckhbw mm3, mm7
        paddsw  mm0, mm2
        paddsw  mm1, mm3
        movq    [esi], mm7
        packuswb mm0, mm1
        movq    [esi + 8], mm7
        movq    [edx], mm0
        movq    [esi + 16], mm7
        movq    [esi + 24], mm7
        add     edx, eax
        add     esi, 32
        dec     ecx
        jnz     .add
        pop     esi
        ret

%define W1 22725
%define W2 21407
%define W3 19266
%define W4 16383
%define W5 12873
%define W6 8867
%define W7 4520
%macro PAIR 2
        dw      %1, %2, %1, %2
%endmacro
align 16
ka:     PAIR    W4, W2                  ; Zeilen 0 und 2
        PAIR    W4, W6
        PAIR    W4, -W6
        PAIR    W4, -W2
kb:     PAIR    W1, W3                  ; Zeilen 1 und 3
        PAIR    W3, -W7
        PAIR    W5, -W1
        PAIR    W7, -W5
kc:     PAIR    W4, W6                  ; Zeilen 4 und 6
        PAIR    -W4, -W2
        PAIR    -W4, W2
        PAIR    W4, -W6
kd:     PAIR    W5, W7                  ; Zeilen 5 und 7
        PAIR    -W1, -W5
        PAIR    W7, W3
        PAIR    W3, -W1
rnd:    dd      W4 * 32, W4 * 32

; zwei Spalten: mm0 = 0/2, mm2 = 1/3, mm1 = 4/6, mm3 = 5/7 verschraenkt;
; Ergebnis Zeile k und 7 - k nach [edx + ...]
%macro OUT2 2                           ; k, 1 = Zeilen 4 bis 7 rechnen mit
        movq    mm4, mm0
        movq    mm5, mm2
        pmaddwd mm4, [ka + %1 * 8]
        pmaddwd mm5, [kb + %1 * 8]
%if %2
        movq    mm6, mm1
        movq    mm7, mm3
        pmaddwd mm6, [kc + %1 * 8]
        pmaddwd mm7, [kd + %1 * 8]
        paddd   mm4, mm6
        paddd   mm5, mm7
%endif
        paddd   mm4, [rnd]
        movq    mm6, mm4
        paddd   mm4, mm5
        psubd   mm6, mm5
        psrad   mm4, 20
        psrad   mm6, 20
        movq    [edx + %1 * 32], mm4
        movq    [edx + (7 - %1) * 32], mm6
%endmacro
%macro COLS 1
align 16
%%l:    movq    mm0, [eax]              ; vier Spalten, erst die beiden linken
        movq    mm2, [eax + 16]
        punpcklwd mm0, [eax + 32]
        punpcklwd mm2, [eax + 48]
%if %1
        movq    mm1, [eax + 64]
        movq    mm3, [eax + 80]
        punpcklwd mm1, [eax + 96]
        punpcklwd mm3, [eax + 112]
%endif
        OUT2    0, %1
        OUT2    1, %1
        OUT2    2, %1
        OUT2    3, %1
        movq    mm0, [eax]
        movq    mm2, [eax + 16]
        punpckhwd mm0, [eax + 32]
        punpckhwd mm2, [eax + 48]
%if %1
        movq    mm1, [eax + 64]
        movq    mm3, [eax + 80]
        punpckhwd mm1, [eax + 96]
        punpckhwd mm3, [eax + 112]
%endif
        add     edx, 8
        OUT2    0, %1
        OUT2    1, %1
        OUT2    2, %1
        OUT2    3, %1
        add     eax, 8
        add     edx, 8
        dec     ecx
        jnz     near %%l
        ret
%endmacro
align 16
mm_col: mov     eax, [esp + 4]
        mov     edx, [esp + 8]
        mov     ecx, 2
        cmp     dword [esp + 12], 0
        je      near .half
        COLS    1
.half:  COLS    0

; mm0 = (mm0 + %1 + 1) / 2 je Byte; braucht mm6 = m7f, benutzt mm5
%macro AVG 1
        movq    mm5, mm0
        por     mm0, %1
        pxor    mm5, %1
        psrlq   mm5, 1
        pand    mm5, mm6
        psubb   mm0, mm5
%endmacro
%macro AVGN 1                           ; ebenso ohne + 1
        movq    mm5, mm0
        pand    mm0, %1
        pxor    mm5, %1
        psrlq   mm5, 1
        pand    mm5, mm6
        paddb   mm0, mm5
%endmacro
; ein Streifen von 8 Punkten Breite: %1 = halber Schritt, %2 = 1 mitteln,
; %3 = 1 abrunden
%macro STRIP 3
align 16
%%l:    movq    mm0, [esi]
%if %1 = 1
        movq    mm1, [esi + eax]
%if %3
        AVGN    mm1
%else
        AVG     mm1
%endif
%elif %1 = 2
        movq    mm1, [esi + 1]
%if %3
        AVGN    mm1
%else
        AVG     mm1
%endif
%elif %1 = 3
        movq    mm1, [esi + 1]
        movq    mm2, [esi + eax]
        movq    mm3, [esi + eax + 1]
        movq    mm4, mm0
        movq    mm5, mm1
        pand    mm4, [m03]
        pand    mm5, [m03]
        paddb   mm4, mm5
        movq    mm5, mm2
        psrlq   mm0, 2
        pand    mm5, [m03]
        psrlq   mm1, 2
        paddb   mm4, mm5
        movq    mm5, mm3
        pand    mm0, [m3f]
        pand    mm5, [m03]
        pand    mm1, [m3f]
        paddb   mm4, mm5
        psrlq   mm2, 2
%if %3
        paddb   mm4, [m01]
%else
        paddb   mm4, [m02]
%endif
        psrlq   mm3, 2
        pand    mm2, [m3f]
        psrlq   mm4, 2
        pand    mm3, [m3f]
        paddb   mm0, mm1
        pand    mm4, [m03]
        paddb   mm2, mm3
        paddb   mm0, mm4
        paddb   mm0, mm2
%endif
%if %2
        movq    mm2, [edi]
        AVG     mm2
%endif
        movq    [edi], mm0
        add     esi, eax
        add     edi, eax
        dec     ecx
        jnz     %%l
        ret
%endmacro

align 16
mm_mc:  push    ebx
        push    esi
        push    edi
        mov     esi, [esp + 16]
        mov     edi, [esp + 20]
        mov     eax, [esp + 24]
        mov     ecx, [esp + 28]
        mov     ebx, [esp + 32]
        movq    mm6, [m7f]
        and     ebx, 15
        call    .at
.at:    pop     edx                     ; der Block liegt irgendwo
        add     edx, [edx + ebx * 4 + tab - .at]
        cmp     ecx, 16
        jne     .one
        push    esi
        push    edi
        call    edx
        pop     edi
        pop     esi
        add     esi, 8
        add     edi, 8
        mov     ecx, 16
.one:   call    edx
        pop     edi
        pop     esi
        pop     ebx
        ret
align 4
tab:    dd      p0 - mm_mc.at, p1 - mm_mc.at, p2 - mm_mc.at, p3 - mm_mc.at
        dd      p4 - mm_mc.at, p5 - mm_mc.at, p6 - mm_mc.at, p7 - mm_mc.at
        dd      p0 - mm_mc.at, p9 - mm_mc.at, p10 - mm_mc.at, p11 - mm_mc.at
        times 4 dd p0 - mm_mc.at
p0:     STRIP   0, 0, 0
p1:     STRIP   1, 0, 0
p2:     STRIP   2, 0, 0
p3:     STRIP   3, 0, 0
p4:     STRIP   0, 1, 0
p5:     STRIP   1, 1, 0
p6:     STRIP   2, 1, 0
p7:     STRIP   3, 1, 0
p9:     STRIP   1, 0, 1
p10:    STRIP   2, 0, 1
p11:    STRIP   3, 0, 1
