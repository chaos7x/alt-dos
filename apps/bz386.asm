; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.8 - Rechenkerne fuer BUNZIP2 (bz2.c) mit 32-Bit-
; Registern (386), wie arc386.asm. Nur unter CPU386 benutzt; ohne diese
; Datei gelten die C-Fassungen. Keine 486-Befehle.
; Watcom-Registerkonvention: Argumente in AX, DX, BX, CX; alle Register
; ausser AX bleiben erhalten (auch die oberen Haelften, ES/FS/GS). DS = SS.

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global bz_link32_, bz_walk32_

; ---------------------------------------------------------------------------
; void bz_link32(const unsigned *tt, u32 *cf, u32 *pn)
;   AX = Selektoren zu tt[], DX = cftab, BX = &nblock
; for (i = 0; i < n; i++) tt[cf[tt[i] & 255]++] |= i << 8;
bz_link32_:
        pushad
        push    es
        push    fs
        mov     si, ax
        mov     bp, dx
        mov     edx, [bx]               ; Rest
        xor     ecx, ecx                ; i << 8
        mov     di, si                  ; Selektor des laufenden Segments
        xor     bx, bx
        test    edx, edx
        jz      .e
.seg:   mov     fs, [di]
        add     di, 2
.l:     movzx   eax, byte [fs:bx]
        push    bx
        mov     bx, ax
        shl     bx, 2
        add     bx, bp
        mov     eax, [ds:bx]
        inc     dword [ds:bx]
        mov     ebx, eax
        shr     ebx, 14
        add     bx, bx
        mov     es, [bx+si]
        mov     bx, ax
        shl     bx, 2
        or      [es:bx], ecx
        pop     bx
        add     ecx, 256
        dec     edx
        jz      .e
        add     bx, 4
        jnz     .l
        jmp     .seg
.e:     pop     fs
        pop     es
        popad
        ret

; ---------------------------------------------------------------------------
; void bz_walk32(const unsigned *tt, u8 *b, unsigned n, u32 *pos)
;   AX = Selektoren, DX = Ziel, BX = Anzahl (> 0), CX = &pos
bz_walk32_:
        pushad
        push    es
        mov     si, ax
        mov     di, dx
        mov     bp, cx
        mov     cx, bx
        mov     eax, [ds:bp]
.l:     mov     ebx, eax
        shr     ebx, 14
        add     bx, bx
        mov     es, [bx+si]
        mov     bx, ax
        shl     bx, 2
        mov     eax, [es:bx]
        mov     [di], al
        inc     di
        shr     eax, 8
        dec     cx
        jnz     .l
        mov     [ds:bp], eax
        pop     es
        popad
        ret
