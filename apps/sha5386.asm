; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.6 - SHA-384/512-Block mit 32-Bit-Registern (386), eigene Datei
; neben crypt386.asm, damit nur Programme mit sha512.o die 706 Byte BSS
; bekommen. Nur unter CPU386 benutzt; 5.x uebersetzt sha512.c ohne sie.
; Watcom-Registerkonvention, alle Register ausser AX bleiben erhalten.

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global sha512_blk32_

; ---------------------------------------------------------------------------
; void sha512_blk32(u32 h[16], const u8 blk[128], const u32 K[160])
;   AX = h, DX = blk, BX = K; h und K als Paare (hoch, tief) wie sha512.c.
; 64-Bit-Worte hier als (tief, hoch) im Speicher, Rotation per SHRD. W[80]
; und A..H liegen im BSS (wie die static-Felder der C-Fassung) - der
; Stapel der Programme hat nur 2 KB.
segment _BSS public class=BSS align=2 use16
group DGROUP _BSS
s5w:    resb    640                     ; W[0..79] (+ K schon addiert)
s5v:    resb    64                      ; A..H
s5h:    resw    1
segment _TEXT

; Rotationen/Schieben von EDX:EAX (hoch:tief) nach ECX:EBX (hoch:tief),
; %2 = mov (erstes Glied) oder xor; ESI wird benutzt.
%macro R64 2
%if %1 < 32
        mov     esi, eax
        shrd    esi, edx, %1
        %2      ebx, esi
        mov     esi, edx
        shrd    esi, eax, %1
        %2      ecx, esi
%else
        mov     esi, edx
        shrd    esi, eax, %1-32
        %2      ebx, esi
        mov     esi, eax
        shrd    esi, edx, %1-32
        %2      ecx, esi
%endif
%endmacro
%macro S64 1                            ; xor mit EDX:EAX >> %1 (%1 < 32)
        mov     esi, eax
        shrd    esi, edx, %1
        xor     ebx, esi
        mov     esi, edx
        shr     esi, %1
        xor     ecx, esi
%endmacro

; Runde: a..h als Nummern 0..7 (s5v + 8*n)
%macro RND5 8
        mov     eax, [s5v+8*%5]         ; e
        mov     edx, [s5v+8*%5+4]
        R64     14, mov
        R64     18, xor
        R64     41, xor                 ; S1(e)
        mov     esi, eax                ; Ch(e,f,g) = e&f | ~e&g
        and     esi, [s5v+8*%6]
        not     eax
        and     eax, [s5v+8*%7]
        or      eax, esi
        mov     esi, edx
        and     esi, [s5v+8*%6+4]
        not     edx
        and     edx, [s5v+8*%7+4]
        or      edx, esi
        add     ebx, eax
        adc     ecx, edx
        add     ebx, [s5w+di]           ; W[i] + K[i]
        adc     ecx, [s5w+di+4]
        add     ebx, [s5v+8*%8]         ; + h  -> t1
        adc     ecx, [s5v+8*%8+4]
        add     [s5v+8*%4], ebx         ; d += t1
        adc     [s5v+8*%4+4], ecx
        mov     [s5v+8*%8], ebx         ; h = t1 ...
        mov     [s5v+8*%8+4], ecx
        mov     eax, [s5v+8*%1]         ; a
        mov     edx, [s5v+8*%1+4]
        R64     28, mov
        R64     34, xor
        R64     39, xor                 ; S0(a)
        add     [s5v+8*%8], ebx
        adc     [s5v+8*%8+4], ecx
        mov     esi, eax                ; Maj = a&b | (a|b)&c
        or      esi, [s5v+8*%2]
        and     esi, [s5v+8*%3]
        and     eax, [s5v+8*%2]
        or      eax, esi
        mov     esi, edx
        or      esi, [s5v+8*%2+4]
        and     esi, [s5v+8*%3+4]
        and     edx, [s5v+8*%2+4]
        or      edx, esi
        add     [s5v+8*%8], eax         ; ... + t2 (das neue a)
        adc     [s5v+8*%8+4], edx
        add     di, 8
%endmacro

sha512_blk32_:
        pushad
        mov     [s5h], ax
        mov     si, dx                  ; W[0..15] aus dem Block (Big Endian)
        xor     di, di
.ld:    mov     eax, [si]               ; hohes Wort
        xchg    al, ah
        rol     eax, 16
        xchg    al, ah
        mov     edx, [si+4]             ; tiefes Wort
        xchg    dl, dh
        rol     edx, 16
        xchg    dl, dh
        mov     [s5w+di], edx
        mov     [s5w+di+4], eax
        add     si, 8
        add     di, 8
        cmp     di, 128
        jb      .ld
        push    bx                      ; K
.sch:   mov     eax, [s5w+di-120]       ; W[i-15]
        mov     edx, [s5w+di-116]
        R64     1, mov
        R64     8, xor
        S64     7                       ; s0
        add     ebx, [s5w+di-128]       ; + W[i-16]
        adc     ecx, [s5w+di-124]
        add     ebx, [s5w+di-56]        ; + W[i-7]
        adc     ecx, [s5w+di-52]
        mov     [s5w+di], ebx
        mov     [s5w+di+4], ecx
        mov     eax, [s5w+di-16]        ; W[i-2]
        mov     edx, [s5w+di-12]
        R64     19, mov
        R64     61, xor
        S64     6                       ; s1
        add     [s5w+di], ebx
        adc     [s5w+di+4], ecx
        add     di, 8
        cmp     di, 640
        jb      .sch
        pop     bx                      ; W[i] += K[i]
        xor     di, di
.k:     mov     eax, [bx+di+4]
        mov     edx, [bx+di]
        add     [s5w+di], eax
        adc     [s5w+di+4], edx
        add     di, 8
        cmp     di, 640
        jb      .k
        mov     bx, [s5h]               ; A..H = h
        xor     di, di
.cp:    mov     eax, [bx+di+4]
        mov     edx, [bx+di]
        mov     [s5v+di], eax
        mov     [s5v+di+4], edx
        add     di, 8
        cmp     di, 64
        jb      .cp
        xor     di, di
.rnd:   RND5    0, 1, 2, 3, 4, 5, 6, 7  ; neues a steht in h
        mov     eax, [s5v+56]           ; a..h eins weiter: h->a, a->b ...
        mov     edx, [s5v+60]
        mov     bx, 48
.sh:    mov     ecx, [s5v+bx]
        mov     [s5v+bx+8], ecx
        mov     ecx, [s5v+bx+4]
        mov     [s5v+bx+12], ecx
        sub     bx, 8
        jnc     .sh
        mov     [s5v], eax
        mov     [s5v+4], edx
        cmp     di, 640
        jae     .fin
        jmp     .rnd
.fin:   mov     bx, [s5h]               ; h += A..H
        xor     di, di
.ad:    mov     eax, [s5v+di]
        mov     edx, [s5v+di+4]
        add     [bx+di+4], eax
        adc     [bx+di], edx
        add     di, 8
        cmp     di, 64
        jb      .ad
        popad
        ret

