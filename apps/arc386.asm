; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.6 - Rechenkerne der Packprogramme mit 32-Bit-Registern (386),
; wie crypt386.asm fuer die Kryptographie. Nur unter CPU386 benutzt; 5.x
; uebersetzt die C-Quellen ohne diese Datei. Keine 486-Befehle.
; Watcom-Registerkonvention: Argumente in AX, DX, BX, CX; alle Register
; ausser AX bleiben erhalten (auch die oberen Haelften). DS = SS.

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global crc32_32_, rc_bit32_, re_bit32_

; ---------------------------------------------------------------------------
; void crc32_32(const u8 *p, unsigned n, const u32 tab[256], u32 *crc)
;   AX = p, DX = n, BX = Tabelle (0EDB88320h, wie in C gebaut), CX = &crc
; Nur die innere Schleife: *crc ist schon invertiert und bleibt es.
crc32_32_:
        pushad
        movzx   edi, bx
        mov     si, ax
        mov     bp, cx
        mov     cx, dx
        mov     eax, [bp+0]
        jcxz    .e
.l:     movzx   ebx, al
        xor     bl, [si]
        inc     si
        shr     eax, 8
        xor     eax, [ebx*4+edi]
        dec     cx
        jnz     .l
.e:     mov     [bp+0], eax
        popad
        ret

; ---------------------------------------------------------------------------
; unsigned rc_bit32(u16 *prob, u32 rc[2])     LZMA-Bereichsdecoder, ein Bit
;   AX = Wahrscheinlichkeit, DX = {range, code}; Rueckgabe 0/1.
; Ohne Nachladen: range < 2^24 prueft der Aufrufer (selten, C).
rc_bit32_:
        push    ebx
        push    eax                     ; obere Haelfte erhalten
        push    ecx
        push    edx
        push    esi
        push    edi
        mov     si, ax
        mov     di, dx
        mov     eax, [di]               ; bound = (range >> 11) * p
        shr     eax, 11
        movzx   ecx, word [si]
        mul     ecx
        cmp     [di+4], eax
        jae     .one
        mov     [di], eax               ; range = bound
        mov     ax, 2048
        sub     ax, cx
        shr     ax, 5
        add     [si], ax                ; p += (2048 - p) >> 5
        xor     ax, ax
        jmp     .x
.one:   sub     [di], eax               ; range -= bound, code -= bound
        sub     [di+4], eax
        shr     cx, 5
        sub     [si], cx                ; p -= p >> 5
        mov     ax, 1
.x:     mov     bx, ax
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     eax
        mov     ax, bx
        pop     ebx
        ret

; ---------------------------------------------------------------------------
; unsigned re_bit32(u16 *prob, unsigned b, u32 rc[2])  LZMA-Codierer, ein Bit
;   AX = Wahrscheinlichkeit, DX = Bit, BX = {low, range}
; Rueckgabe: Uebertrag aus low (0/1); Normieren und shift_low in C.
re_bit32_:
        push    ebx
        push    eax
        push    ecx
        push    edx
        push    esi
        push    edi
        mov     si, ax
        mov     di, dx
        mov     eax, [bx+4]             ; bound = (range >> 11) * p
        shr     eax, 11
        movzx   ecx, word [si]
        mul     ecx
        test    di, di
        jnz     .one
        mov     [bx+4], eax             ; range = bound
        mov     ax, 2048
        sub     ax, cx
        shr     ax, 5
        add     [si], ax
        xor     di, di
        jmp     .x
.one:   add     [bx], eax               ; low += bound (Uebertrag merken)
        setc    dl
        sub     [bx+4], eax             ; range -= bound
        shr     cx, 5
        sub     [si], cx
        movzx   di, dl
.x:     mov     bx, di
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     eax
        mov     ax, bx
        pop     ebx
        ret
