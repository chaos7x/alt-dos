; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; codthk.asm - Uebergang aus dem 16-Bit-Programm in einen Dekoderblock
; (codblk.c, Vorbild rmagic/rmthunk.asm). Alles steht auf den Stapeln: mehrere
; Threads duerfen ihn mit verschiedenen Bloecken zugleich rufen. FAPI-Aufrufe
; gibt es im Block nicht (16-Bit-Gate).
cpu 386
segment _TEXT public class=CODE use16 align=1

; int cb_far(struct cb_ctx *c); Anfang der Struktur: codblk.h
C_CSEL  equ     0
C_DSEL  equ     2
C_ENTRY equ     4
C_ESP   equ     8
C_ARG   equ     12
global cb_far_
cb_far_:
        pushad
        push    es
        mov     bx, ax
        mov     cx, ds
        mov     dx, ss
        movzx   eax, sp
        mov     si, [bx + C_DSEL]
        mov     edi, [bx + C_ESP]
        mov     ss, si
        mov     esp, edi
        push    ecx
        push    edx
        push    eax
        movzx   edx, word [bx + C_CSEL]
        push    edx                     ; Ziel des Fernaufrufs: CS, EIP
        push    dword [bx + C_ENTRY]
        mov     eax, [bx + C_ARG]
        mov     ds, si
        mov     es, si
        o32 call far [ss:esp]
        add     esp, 8
        pop     ecx
        pop     edx
        pop     ebx
        mov     ds, bx
        movzx   ecx, cx
        mov     ss, dx
        mov     esp, ecx
        cld
        mov     bp, sp
        mov     [bp + 30], ax           ; AX in PUSHAD, dahinter ES
        pop     es
        popad
        ret
