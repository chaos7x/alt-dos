; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; FAPI.LIB: Rechnen mit long im Small-Modell. Watcom ruft fuer Produkte
; und Quotienten von 32 Bit diese Routinen (nah): DX:AX * CX:BX -> DX:AX;
; DX:AX / CX:BX -> DX:AX Quotient, CX:BX Rest. Eigene Fassung (wie in
; gui/gcrt.asm, dort fern), damit Programme ohne die Watcom-Bibliothek
; auskommen. Teiler 0 ergibt FFFFFFFFh und den Dividenden als Rest.
; Nur 286-Befehle: dieselbe Bibliothek gilt fuer 5.x und 6.x.
cpu 286
segment _TEXT  public class=CODE align=1 use16
global __U4M, __I4M, __U4D, __I4D

__U4M:
__I4M:
        push    si
        push    di
        mov     si, ax                  ; a_lo
        mov     di, dx                  ; a_hi
        mul     cx                      ; a_lo * b_hi
        xchg    ax, di                  ; di = Teil, ax = a_hi
        mul     bx                      ; a_hi * b_lo
        add     di, ax
        mov     ax, si
        mul     bx                      ; a_lo * b_lo
        add     dx, di
        pop     di
        pop     si
        ret

; vorzeichenlos. Bis 22.12.2026 Schieben und Abziehen in 32 Runden; der
; 286 hat aber DIV 32/16: Teiler bis FFFFh in ein bzw. zwei Schritten,
; groessere (Quotient passt dann in 16 Bit) mit beidseits gekuerztem
; Naeherungswert, der hoechstens um 1 zu gross ist
udiv32:                                 ; DX:AX / CX:BX (nah)
        or      cx, cx
        jnz     .gr
        cmp     dx, bx
        jae     .zwei
        div     bx                      ; Quotient passt in 16 Bit
        mov     bx, dx
        xor     dx, dx
        ret
.zwei:  or      bx, bx
        jz      .null
        push    ax
        mov     ax, dx
        xor     dx, dx
        div     bx
        mov     cx, ax                  ; Quotient oben
        pop     ax
        div     bx
        mov     bx, dx
        mov     dx, cx
        xor     cx, cx
        ret
.null:  mov     bx, ax                  ; Teiler 0 wie bisher: FFFFFFFFh,
        mov     cx, dx                  ; Rest = Dividend
        mov     ax, 0FFFFh
        mov     dx, ax
        ret
.gr:    push    si
        push    di
        push    bp
        push    dx
        push    ax
        mov     si, bx                  ; Teiler DI:SI
        mov     di, cx
.k:     shr     dx, 1                   ; kuerzen, bis er in BX passt
        rcr     ax, 1
        shr     cx, 1
        rcr     bx, 1
        or      cx, cx
        jnz     .k
        div     bx
        mov     bp, ax                  ; Naeherung q oder q + 1
        mul     di
        mov     cx, ax
        mov     bx, dx                  ; ungleich 0: Produkt zu gross
        mov     ax, bp
        mul     si
        add     dx, cx
        adc     bx, 0
        mov     cx, ax                  ; Produkt DX:CX
        or      bx, bx                  ; POP laesst die Flags stehen
        pop     ax
        pop     bx                      ; BX:AX = Dividend
        jnz     .zu
        cmp     dx, bx
        jb      .ok
        ja      .zu
        cmp     cx, ax
        jbe     .ok
.zu:    dec     bp
        sub     cx, si
        sbb     dx, di
.ok:    sub     ax, cx                  ; Rest
        sbb     bx, dx
        mov     cx, bx
        mov     bx, ax
        mov     ax, bp
        xor     dx, dx
        pop     bp
        pop     di
        pop     si
        ret

__U4D:
        call    udiv32
        ret

__I4D:
        push    si
        xor     si, si                  ; Bit 0: Quotient negativ,
        or      dx, dx                  ; Bit 1: Rest negativ
        jns     .a
        neg     dx
        neg     ax
        sbb     dx, 0
        xor     si, 3
.a:     or      cx, cx
        jns     .b
        neg     cx
        neg     bx
        sbb     cx, 0
        xor     si, 1
.b:     call    udiv32
        test    si, 1
        jz      .c
        neg     dx
        neg     ax
        sbb     dx, 0
.c:     test    si, 2
        jz      .d
        neg     cx
        neg     bx
        sbb     cx, 0
.d:     pop     si
        ret
