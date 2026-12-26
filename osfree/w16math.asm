; SPDX-License-Identifier: GPL-2.0-or-later
; 32-Bit-Multiplikation und -Division fuer die osFree-Zubehoerprogramme (osfree/README.md),
; wie die Watcom-Hilfsroutinen __I4M/__U4M: DX:AX * CX:BX -> DX:AX
; (untere 32 Bit, fuer mit und ohne Vorzeichen gleich). BX, CX, SI, DI
; bleiben erhalten.
cpu 286
segment _TEXT  public class=CODE align=1 use16
global __I4M, __U4M, __I4D, __U4D

__I4M:
__U4M:
        push    si
        push    di
        mov     si, ax                  ; a unten
        mov     ax, dx
        mul     bx                      ; a oben * b unten
        mov     di, ax
        mov     ax, si
        mul     cx                      ; a unten * b oben
        add     di, ax
        mov     ax, si
        mul     bx                      ; a unten * b unten
        add     dx, di
        pop     di
        pop     si
        ret

; DX:AX / CX:BX -> DX:AX, Rest CX:BX; Bit fuer Bit (nur 286-Befehle)
__I4D:
        push    si
        mov     si, dx
        xor     si, cx                  ; Vorzeichen des Quotienten
        push    dx                      ; Vorzeichen des Rests
        or      dx, dx
        jns     .a
        neg     dx
        neg     ax
        sbb     dx, 0
.a:     or      cx, cx
        jns     .b
        neg     cx
        neg     bx
        sbb     cx, 0
.b:     call    __U4D
        or      si, si
        jns     .c
        neg     dx
        neg     ax
        sbb     dx, 0
.c:     pop     si
        or      si, si
        jns     .d
        neg     cx
        neg     bx
        sbb     cx, 0
.d:     pop     si
        ret

__U4D:  or      cx, cx
        jnz     .lang
        push    si                      ; Teiler 16 Bit: zwei Divisionen
        mov     si, ax
        mov     ax, dx
        xor     dx, dx
        div     bx
        xchg    ax, si                  ; SI = Quotient oben
        div     bx
        mov     bx, dx
        mov     dx, si
        pop     si
        ret
.lang:  push    si
        push    di
        push    bp
        xor     si, si                  ; DI:SI = Rest
        xor     di, di
        mov     bp, 32
.l:     shl     ax, 1
        rcl     dx, 1
        rcl     si, 1
        rcl     di, 1
        cmp     di, cx
        jb      .n
        ja      .s
        cmp     si, bx
        jb      .n
.s:     sub     si, bx
        sbb     di, cx
        inc     ax
.n:     dec     bp
        jnz     .l
        mov     bx, si
        mov     cx, di
        pop     bp
        pop     di
        pop     si
        ret
