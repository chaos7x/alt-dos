; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.6 - Rechenkerne der Programme mit 32-Bit-Registern (386).
; Programme sind seit 6.6 386-Code, Watcom erzeugt in 16-Bit-Code aber auch
; mit -3 keine 32-Bit-Rechnung (unsigned long laeuft ueber Registerpaare).
; Hier die inneren Schleifen von crypto.c und pki.c von Hand, nur unter
; CPU386 benutzt - 5.x uebersetzt dieselben C-Quellen ohne diese Datei.
; Keine 486-Befehle (kein BSWAP). Watcom-Registerkonvention: Argumente in
; AX, DX, BX, CX; alle Register ausser AX bleiben erhalten (auch die
; oberen Haelften: PUSHAD/POPAD). DS = SS (Modell small).

cpu 386
bits 16

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global sha256_blk32_, fe_mul32_, mont32_

; ---------------------------------------------------------------------------
; void sha256_blk32(u32 h[8], const u8 blk[64], const u32 K[64])
;   AX = h, DX = blk, BX = K
; Rahmen: A..H bei bp-32..bp-4, W[64] bei bp-288, h bei bp-290, K bp-292
%define VA -32
%define VB -28
%define VC -24
%define VD -20
%define VE -16
%define VF -12
%define VG -8
%define VH -4
%define WO -288

%macro RND 8                    ; a b c d e f g h (Rahmenoffsets)
        mov     eax, [bp+%5]            ; e
        mov     esi, eax
        ror     esi, 6
        mov     ecx, eax
        ror     ecx, 11
        xor     esi, ecx
        ror     ecx, 14
        xor     esi, ecx                ; S1(e)
        mov     ecx, [bp+%6]
        xor     ecx, [bp+%7]
        and     ecx, eax
        xor     ecx, [bp+%7]            ; Ch(e,f,g)
        add     esi, ecx
        add     esi, [bp+%8]
        add     esi, [bx+di]            ; K[i]
        add     esi, [bp+di+WO]         ; W[i]  -> t1
        add     [bp+%4], esi            ; d += t1
        mov     eax, [bp+%1]            ; a
        mov     ecx, eax
        ror     ecx, 2
        mov     edx, eax
        ror     edx, 13
        xor     ecx, edx
        ror     edx, 9
        xor     ecx, edx                ; S0(a)
        add     esi, ecx
        mov     edx, eax
        or      edx, [bp+%2]
        and     edx, [bp+%3]
        and     eax, [bp+%2]
        or      eax, edx                ; Maj(a,b,c)
        add     esi, eax
        mov     [bp+%8], esi            ; h = t1 + t2 (wird das neue a)
        add     di, 4
%endmacro

sha256_blk32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 292
        mov     [bp-290], ax
        mov     [bp-292], bx            ; K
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
.sch:   mov     eax, [bp+di+WO-60]      ; W[i-15]
        mov     ecx, eax
        ror     ecx, 7
        mov     edx, eax
        ror     edx, 18
        xor     ecx, edx
        shr     eax, 3
        xor     ecx, eax                ; s0
        mov     eax, [bp+di+WO-8]       ; W[i-2]
        mov     edx, eax
        ror     edx, 17
        mov     esi, eax
        ror     esi, 19
        xor     edx, esi
        shr     eax, 10
        xor     edx, eax                ; s1
        add     ecx, edx
        add     ecx, [bp+di+WO-64]      ; W[i-16]
        add     ecx, [bp+di+WO-28]      ; W[i-7]
        mov     [bp+di+WO], ecx
        add     di, 4
        cmp     di, 256
        jb      .sch
        mov     bx, [bp-290]            ; A..H = h[0..7]
        xor     di, di
.cp:    mov     eax, [bx+di]
        mov     [bp+di+VA], eax
        add     di, 4
        cmp     di, 32
        jb      .cp
        mov     bx, [bp-292]            ; K
        xor     di, di
.rnd:   RND     VA, VB, VC, VD, VE, VF, VG, VH
        RND     VH, VA, VB, VC, VD, VE, VF, VG
        RND     VG, VH, VA, VB, VC, VD, VE, VF
        RND     VF, VG, VH, VA, VB, VC, VD, VE
        RND     VE, VF, VG, VH, VA, VB, VC, VD
        RND     VD, VE, VF, VG, VH, VA, VB, VC
        RND     VC, VD, VE, VF, VG, VH, VA, VB
        RND     VB, VC, VD, VE, VF, VG, VH, VA
        cmp     di, 256
        jb      .rnd
        mov     bx, [bp-290]            ; h += A..H
        xor     di, di
.ad:    mov     eax, [bp+di+VA]
        add     [bx+di], eax
        add     di, 4
        cmp     di, 32
        jb      .ad
        mov     sp, bp
        pop     bp
        popad
        ret

; ---------------------------------------------------------------------------
; unsigned fe_mul32(u16 o[16], const u16 a[16], const u16 b[16])
;   AX = o, DX = a, BX = b. o = a * b mod 2^256 gefaltet (o = lo + 38 hi),
;   Rueckgabe der Uebertrag (< 40) - der Aufrufer faltet ihn mit fe_fold
;   (wie fe_mul in crypto.c, dort mit 16-Bit-Teilen).
;   Rahmen: r[16] bei bp-64, o bp-66, b bp-68, a bp-70, a[i] bp-74,
;   Ende von b bp-76. Uebertrag in ESI.
fe_mul32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 76
        mov     [bp-66], ax
        mov     [bp-68], bx
        mov     [bp-70], dx
        add     bx, 32
        mov     [bp-76], bx
        xor     eax, eax
        xor     di, di
.z:     mov     [bp+di-64], eax
        add     di, 4
        cmp     di, 64
        jb      .z
        xor     cx, cx                  ; 4 i
.oi:    mov     si, [bp-70]
        add     si, cx
        mov     eax, [si]
        mov     [bp-74], eax            ; a[i]
        mov     bx, [bp-68]             ; b[j]
        mov     di, cx                  ; 4 (i + j)
        xor     esi, esi
.ij:    mov     eax, [bx]
        mul     dword [bp-74]
        add     eax, esi
        adc     edx, 0
        add     eax, [bp+di-64]
        adc     edx, 0
        mov     [bp+di-64], eax
        mov     esi, edx
        add     bx, 4
        add     di, 4
        cmp     bx, [bp-76]
        jb      .ij
        mov     [bp+di-64], esi         ; r[i + 8]
        add     cx, 4
        cmp     cx, 32
        jb      .oi
        mov     bx, [bp-66]             ; o[i] = r[i] + 38 r[i + 8] + c
        xor     esi, esi
        xor     di, di
.rd:    mov     eax, [bp+di-32]
        mov     edx, 38
        mul     edx
        add     eax, esi
        adc     edx, 0
        add     eax, [bp+di-64]
        adc     edx, 0
        mov     [bx+di], eax
        mov     esi, edx
        add     di, 4
        cmp     di, 32
        jb      .rd
        mov     [bp+30], esi            ; EAX im PUSHAD-Block: Rueckgabe
        mov     sp, bp
        pop     bp
        popad
        ret

; ---------------------------------------------------------------------------
; void mont32(struct m32 *p)       AX = p
;   struct m32 { u16 *t; const u16 *a, *b, *m; u16 n; u16 mi; }
;   t (n + 2 Doppelworte) = a * b * R^-1 ohne die letzte Subtraktion
;   (CIOS, 32-Bit-Teile; R = 2^(32 n) = 2^(16 nl) wie in pki.c mont).
;   mi = -m^-1 mod 2^16 (pki.c) -> mi32 mit einem Newton-Schritt.
;   Rahmen: mi32 bp-4, a[i]/u bp-8, t bp-10, a bp-12, b bp-14, m bp-16,
;   4 n bp-18, 4 i bp-20.
mont32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 20
        mov     si, ax
        mov     ax, [si]
        mov     [bp-10], ax
        mov     ax, [si+2]
        mov     [bp-12], ax
        mov     ax, [si+4]
        mov     [bp-14], ax
        mov     ax, [si+6]
        mov     [bp-16], ax
        mov     ax, [si+8]
        shl     ax, 2
        mov     [bp-18], ax
        movzx   ebx, word [si+10]
        neg     bx                      ; x = m^-1 mod 2^16
        mov     di, [bp-16]
        mov     eax, [di]
        imul    eax, ebx
        neg     eax
        add     eax, 2
        imul    eax, ebx                ; x = x (2 - m x) mod 2^32
        neg     eax
        mov     [bp-4], eax             ; mi32
        mov     di, [bp-10]             ; t = 0
        mov     cx, [bp-18]
        add     cx, 8
        xor     eax, eax
.z:     mov     [di], eax
        add     di, 4
        sub     cx, 4
        jnz     .z
        mov     word [bp-20], 0
.oi:    mov     si, [bp-12]
        add     si, [bp-20]
        mov     eax, [si]
        mov     [bp-8], eax             ; a[i]
        mov     si, [bp-14]
        mov     di, [bp-10]
        mov     cx, [bp-18]
        shr     cx, 2
        xor     ebx, ebx
.ij:    mov     eax, [si]               ; t[j] += a[i] b[j] + c
        mul     dword [bp-8]
        add     eax, ebx
        adc     edx, 0
        add     eax, [di]
        adc     edx, 0
        mov     [di], eax
        mov     ebx, edx
        add     si, 4
        add     di, 4
        dec     cx
        jnz     .ij
        xor     eax, eax                ; t[n] += c, t[n + 1] = Uebertrag
        add     [di], ebx
        adc     eax, 0
        mov     [di+4], eax
        mov     di, [bp-10]
        mov     eax, [di]
        imul    eax, [bp-4]
        mov     [bp-8], eax             ; u = t[0] mi32
        mov     si, [bp-16]
        mov     eax, [si]
        mul     dword [bp-8]
        add     eax, [di]
        adc     edx, 0
        mov     ebx, edx
        add     si, 4
        add     di, 4
        mov     cx, [bp-18]
        shr     cx, 2
        dec     cx
        jz      .rl
.rj:    mov     eax, [si]               ; t[j - 1] = t[j] + u m[j] + c
        mul     dword [bp-8]
        add     eax, ebx
        adc     edx, 0
        add     eax, [di]
        adc     edx, 0
        mov     [di-4], eax
        mov     ebx, edx
        add     si, 4
        add     di, 4
        dec     cx
        jnz     .rj
.rl:    mov     eax, [di]               ; di = &t[n]
        add     eax, ebx
        mov     [di-4], eax
        mov     eax, [di+4]
        adc     eax, 0
        mov     [di], eax
        mov     dword [di+4], 0
        mov     ax, [bp-20]
        add     ax, 4
        mov     [bp-20], ax
        cmp     ax, [bp-18]
        jb      .oi
        mov     sp, bp
        pop     bp
        popad
        ret
