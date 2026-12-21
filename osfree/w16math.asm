; SPDX-License-Identifier: GPL-2.0-or-later
; 32-Bit-Multiplikation fuer die osFree-Zubehoerprogramme (osfree/README.md),
; wie die Watcom-Hilfsroutinen __I4M/__U4M: DX:AX * CX:BX -> DX:AX
; (untere 32 Bit, fuer mit und ohne Vorzeichen gleich). BX, CX, SI, DI
; bleiben erhalten.
cpu 286
segment _TEXT  public class=CODE align=1 use16
global __I4M, __U4M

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
