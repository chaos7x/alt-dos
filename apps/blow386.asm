; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.9 - Blowfish fuer die Passphrase von Schluesseldateien (bcrypt,
; apps/keyfile.c), 32-Bit-Register, eigene Umsetzung nach der Beschreibung
; von B. Schneier (nur gelesen). Zustand: 18 + 4 * 256 Doppelworte (4168
; Byte) in DGROUP. Watcom-Registerkonvention, alle Register bleiben erhalten.

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global bf_init_, bf_expand_, bf_enc_

NBF     equ     18 + 4 * 256
S0      equ     72
S1      equ     S0 + 1024
S2      equ     S1 + 1024
S3      equ     S2 + 1024

; void bf_init(u32 *st)                 AX = st
bf_init_:
        pushad
        push    es
        push    ds
        pop     es
        mov     di, ax
        mov     si, pi_tab
        mov     cx, NBF
        cld
.l:     mov     eax, [cs:si]            ; Tabelle liegt im Codesegment
        add     si, 4
        stosd
        loop    .l
        pop     es
        popad
        ret

; Runde: %1 ^= P[%3], %2 ^= F(%1); esi = Zustand, ebx/ecx frei
%macro RND 3
        xor     %1, [esi + 4 * (%3)]
        mov     ecx, %1
        shr     ecx, 24
        mov     ebx, [esi + ecx * 4 + S0]
        mov     ecx, %1
        shr     ecx, 16
        and     ecx, 0FFh
        add     ebx, [esi + ecx * 4 + S1]
        mov     ecx, %1
        shr     ecx, 8
        and     ecx, 0FFh
        xor     ebx, [esi + ecx * 4 + S2]
        mov     ecx, %1
        and     ecx, 0FFh
        add     ebx, [esi + ecx * 4 + S3]
        xor     %2, ebx
%endmacro

; ein Block eax:edx -> eax:edx (vertauscht wie im Original)
enc:
%assign i 0
%rep 8
        RND     eax, edx, i
        RND     edx, eax, i + 1
%assign i i + 2
%endrep
        xor     eax, [esi + 4 * 16]
        xor     edx, [esi + 4 * 17]
        xchg    eax, edx
        ret

; void bf_enc(u32 *st, u32 *b)          AX = st, DX = Block (2 Doppelworte)
bf_enc_:
        pushad
        movzx   esi, ax
        mov     di, dx
        mov     eax, [di]
        mov     edx, [di + 4]
        call    enc
        mov     [di], eax
        mov     [di + 4], edx
        popad
        ret

; void bf_expand(u32 *st, const u32 *key, const u32 *dat)
;   AX = st, DX = Schluessel, BX = Daten (je 16 Doppelworte, laufen um)
bf_expand_:
        pushad
        push    bp
        movzx   esi, ax
        mov     di, dx
        mov     bp, bx                  ; Daten; SS = DS
        xor     bx, bx
.k:     push    bx
        and     bx, 15                  ; P ^= Schluessel
        shl     bx, 2
        mov     eax, [bx + di]
        pop     bx
        push    bx
        shl     bx, 2
        xor     [bx + si], eax
        pop     bx
        inc     bx
        cmp     bx, 18
        jb      .k
        xor     eax, eax
        xor     edx, edx
        xor     cx, cx                  ; Stelle in den Daten (Byte)
        mov     di, si
.e:     push    cx
        push    di
        mov     di, cx
        xor     eax, [bp + di]
        xor     edx, [bp + di + 4]
        call    enc
        pop     di
        pop     cx
        mov     [di], eax
        mov     [di + 4], edx
        add     di, 8
        add     cx, 8
        and     cx, 63
        mov     bx, di
        sub     bx, si
        cmp     bx, 4 * NBF
        jb      .e
        pop     bp
        popad
        ret

align 4, db 0
pi_tab:
%include "blowpi.inc"
