; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.9 - SHA-1 mit 32-Bit-Registern (386) fuer krbcrypt.c, wie
; crypt386.asm: nur unter CPU386 benutzt, 5.x rechnet mit der C-Fassung.
; Anlass: 4096 Runden PBKDF2 je Kerberos-Anmeldung, 25 s auf einem 386DX/40.
; Keine 486-Befehle. Alle Register bleiben erhalten. DS = SS.

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global sha1_blk32_

; void sha1_blk32(u32 h[5], const u8 blk[64])   AX = h, DX = blk
; A..E in eax, ebx, ecx, edx, esi; W[80] bei bp-320, h bei bp-322
%define WO -320

; Runde: e += ROL(a,5) + f(b,c,d) + k + W[i]; b = ROL(b,30)
; %1..%5 = a b c d e, %6 = Art, %7 = k, ebp-Rahmen + di, edi nur unten 16
%macro RND 7
%if %6 = 1                              ; (b & c) | (~b & d)
        mov     [bp-326], %3
        xor     %3, %4
        and     %3, %2
        xor     %3, %4
        add     %5, %3
        mov     %3, [bp-326]
%elif %6 = 2                            ; b ^ c ^ d
        mov     [bp-326], %3
        xor     %3, %2
        xor     %3, %4
        add     %5, %3
        mov     %3, [bp-326]
%else                                   ; Mehrheit: (b & c) + ((b ^ c) & d)
        mov     [bp-326], %3
        and     %3, %2
        add     %5, %3
        mov     %3, [bp-326]
        xor     %3, %2
        and     %3, %4
        add     %5, %3
        mov     %3, [bp-326]
%endif
        rol     %1, 5
        add     %5, %1
        ror     %1, 5
        add     %5, [bp+di+WO]
        add     %5, %7
        ror     %2, 2
        add     di, 4
%endmacro

%macro VIERTEL 3                        ; Art, k, Ende von di
%%r:    RND     eax, ebx, ecx, edx, esi, %1, %2
        RND     esi, eax, ebx, ecx, edx, %1, %2
        RND     edx, esi, eax, ebx, ecx, %1, %2
        RND     ecx, edx, esi, eax, ebx, %1, %2
        RND     ebx, ecx, edx, esi, eax, %1, %2
        cmp     di, %3
        jb      %%r
%endmacro

sha1_blk32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 326
        mov     [bp-322], ax
        mov     si, dx                  ; W[0..15] Big Endian
        xor     di, di
.ld:    mov     eax, [si]
        xchg    al, ah
        rol     eax, 16
        xchg    al, ah
        mov     [bp+di+WO], eax
        add     si, 4
        add     di, 4
        cmp     di, 64
        jb      .ld
.sch:   mov     eax, [bp+di+WO-12]
        xor     eax, [bp+di+WO-32]
        xor     eax, [bp+di+WO-56]
        xor     eax, [bp+di+WO-64]
        rol     eax, 1
        mov     [bp+di+WO], eax
        add     di, 4
        cmp     di, 320
        jb      .sch
        mov     di, [bp-322]
        mov     eax, [di]
        mov     ebx, [di+4]
        mov     ecx, [di+8]
        mov     edx, [di+12]
        mov     esi, [di+16]
        xor     di, di
        VIERTEL 1, 5A827999h, 80
        VIERTEL 2, 6ED9EBA1h, 160
        VIERTEL 3, 8F1BBCDCh, 240
        VIERTEL 2, 0CA62C1D6h, 320
        mov     di, [bp-322]
        add     [di], eax
        add     [di+4], ebx
        add     [di+8], ecx
        add     [di+12], edx
        add     [di+16], esi
        mov     sp, bp
        pop     bp
        popad
        ret
