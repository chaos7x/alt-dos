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

global sha256_blk32_
%ifndef NO_PK
global fe_mul32_, mont32_
%endif
global aes_enc32_, gmul32_, aes_cpu_, aesni_cbc_
%ifdef GCM_BULK
global ghashni_, aesni_ctr_
%else
global gmulni_
%endif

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
%ifndef NO_PK                           ; SMBCLI: keine Kurven, kein RSA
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

%endif
; ---------------------------------------------------------------------------
; void aes_enc32(const struct aes *a, const u8 in[16], u8 out[16],
;                const u8 sb[256])
;   AX = a (rk[240], nr), DX = in, BX = out, CX = S-Box
; Ohne T-Tabelle (1 KB mehr DGROUP waere fuer SFTP zu viel): SubBytes per
; XLAT, MixColumns je Spalte als Doppelwort (Byte 0 = Zeile 0):
; out = xt(a ^ ror8 a) ^ ror8 a ^ ror16 a ^ ror24 a, xt bytweise.
%define AS -32                          ; Zustand s
%define AT -16                          ; nach SubBytes/ShiftRows

%macro ASUB 2                           ; Spalte %1, Zeile %2: t = SB[s]
        mov     al, [bp+AS+4*((%1+%2)&3)+%2]
        xlatb
        mov     [bp+AT+4*%1+%2], al
%endmacro

%macro AMIX 1                           ; Spalte %1: s = mix(t) ^ rk
        mov     eax, [bp+AT+4*%1]
        mov     edx, eax
        ror     edx, 8                  ; r1
        mov     ecx, eax
        xor     ecx, edx                ; a ^ r1
        mov     esi, eax
        ror     esi, 16
        xor     edx, esi
        ror     esi, 8
        xor     edx, esi                ; r1 ^ r2 ^ r3
        mov     esi, ecx                ; xt(a ^ r1)
        and     esi, 80808080h
        and     ecx, 7F7F7F7Fh
        add     ecx, ecx
        shr     esi, 7
        mov     eax, esi                ; * 1Bh
        add     eax, eax
        xor     esi, eax
        shl     eax, 2
        xor     esi, eax
        add     eax, eax
        xor     esi, eax
        xor     ecx, esi
        xor     ecx, edx
        xor     ecx, [di+4*%1]
        mov     [bp+AS+4*%1], ecx
%endmacro

aes_enc32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 32
        push    bx                      ; out
        mov     di, ax                  ; rk
        mov     si, dx                  ; in
        mov     bx, cx                  ; S-Box (XLAT)
        mov     eax, [si]
        xor     eax, [di]
        mov     [bp+AS], eax
        mov     eax, [si+4]
        xor     eax, [di+4]
        mov     [bp+AS+4], eax
        mov     eax, [si+8]
        xor     eax, [di+8]
        mov     [bp+AS+8], eax
        mov     eax, [si+12]
        xor     eax, [di+12]
        mov     [bp+AS+12], eax
        movzx   cx, byte [di+240]       ; nr
        dec     cx
        push    cx
.rd:    add     di, 16
%assign c 0
%rep 4
        ASUB    c, 0
        ASUB    c, 1
        ASUB    c, 2
        ASUB    c, 3
%assign c c+1
%endrep
        AMIX    0
        AMIX    1
        AMIX    2
        AMIX    3
        dec     word [bp-36]            ; Rundenzaehler (push cx)
        jz      .last
        jmp     .rd
.last:  add     di, 16
%assign c 0
%rep 4
        ASUB    c, 0
        ASUB    c, 1
        ASUB    c, 2
        ASUB    c, 3
%assign c c+1
%endrep
        pop     cx
        pop     si                      ; out
        mov     eax, [bp+AT]
        xor     eax, [di]
        mov     [si], eax
        mov     eax, [bp+AT+4]
        xor     eax, [di+4]
        mov     [si+4], eax
        mov     eax, [bp+AT+8]
        xor     eax, [di+8]
        mov     [si+8], eax
        mov     eax, [bp+AT+12]
        xor     eax, [di+12]
        mov     [si+12], eax
        mov     sp, bp
        pop     bp
        popad
        ret

; ---------------------------------------------------------------------------
; void gmul32(u8 x[16], const u8 h[16])   x = x * h in GF(2^128) (GCM)
;   AX = x, DX = h. V in EAX:EBX:ECX:EDX (Big Endian gelesen), Z im Rahmen.
gmul32_:
        pushad
        push    bp
        mov     bp, sp
        sub     sp, 20
        mov     [bp-20], ax             ; x
        xor     esi, esi
        mov     [bp-16], esi
        mov     [bp-12], esi
        mov     [bp-8], esi
        mov     [bp-4], esi
        mov     si, dx
        mov     eax, [si]
        xchg    al, ah
        rol     eax, 16
        xchg    al, ah
        mov     ebx, [si+4]
        xchg    bl, bh
        rol     ebx, 16
        xchg    bl, bh
        mov     ecx, [si+8]
        xchg    cl, ch
        rol     ecx, 16
        xchg    cl, ch
        mov     edx, [si+12]
        xchg    dl, dh
        rol     edx, 16
        xchg    dl, dh
        mov     di, [bp-20]
        mov     word [bp-18], 4
.wd:    mov     esi, [di]               ; naechstes Wort von x (Big Endian)
        push    eax
        mov     eax, esi
        xchg    al, ah
        rol     eax, 16
        xchg    al, ah
        mov     esi, eax
        pop     eax
        add     di, 4
        push    di
        mov     di, 32
.bt:    shl     esi, 1
        jnc     .nz
        xor     [bp-16], eax
        xor     [bp-12], ebx
        xor     [bp-8], ecx
        xor     [bp-4], edx
.nz:    shr     eax, 1
        rcr     ebx, 1
        rcr     ecx, 1
        rcr     edx, 1
        jnc     .nc
        xor     eax, 0E1000000h
.nc:    dec     di
        jnz     .bt
        pop     di
        dec     word [bp-18]
        jnz     .wd
        mov     di, [bp-20]             ; x = Z (Big Endian)
        xor     si, si
.st:    mov     eax, [bp+si-16]
        xchg    al, ah
        rol     eax, 16
        xchg    al, ah
        mov     [di], eax
        add     di, 4
        add     si, 4
        cmp     si, 16
        jb      .st
        mov     sp, bp
        pop     bp
        popad
        ret

; ---------------------------------------------------------------------------
; AES-NI und PCLMULQDQ (6.10, 01.01.2027): nur, wenn aes_cpu() es erlaubt und
; der Kernel die XMM-Register sichert (fapi_sysinfo.fpu > 2). Die Software
; oben kostete in einer VM rund 100 Takte je Byte, das hier zwei bis drei.
cpu any                         ; "westmere" kennt bei NASM 3 kein PSHUFB

; unsigned aes_cpu(void)  -> AX <> 0: SSSE3, PCLMULQDQ und AES-NI. Nur rufen,
; wenn es CPUID gibt (wer SSE hat, hat es).
aes_cpu_:
        pushad
        mov     eax, 1
        cpuid
        and     ecx, 02000202h
        cmp     ecx, 02000202h
        popad
        mov     ax, 1
        je      .ja
        dec     ax
.ja:    ret

; void aesni_cbc(const struct aes *a, u8 x[16], const u8 *d, unsigned n)
;   AX = a, DX = x, BX = d, CX = n: n-mal x = E(x ^ d), d += 16
aesni_cbc_:
        pusha
        mov     bp, ax
        mov     si, dx
        movups  xmm0, [si]
.blk:   movups  xmm1, [bx]
        add     bx, 16
        pxor    xmm0, xmm1
        mov     di, bp
        mov     al, [di+240]            ; nr
        movups  xmm1, [di]
        pxor    xmm0, xmm1
.rd:    add     di, 16
        movups  xmm1, [di]
        dec     al
        jz      .last
        aesenc  xmm0, xmm1
        jmp     .rd
.last:  aesenclast xmm0, xmm1
        loop    .blk
        movups  [si], xmm0
        popa
        ret

; void gmulni(u8 x[16], const u8 h[16])   wie gmul32. Verfahren: Intel,
; "Carry-Less Multiplication Instruction and its Usage for Computing the GCM
; Mode" (spiegelverkehrt rechnen, um ein Bit schieben, reduzieren)
;
; Mit GCM_BULK (nur SMBCLI) statt dessen ganze Puffer:
; void ghashni(u8 y[16], const u8 h[16], const u8 *d, unsigned n)
;   AX = y, DX = h, BX = d, CX = n: n-mal y = (y ^ d) * h, d += 16
%ifdef GCM_BULK
ghashni_:
        pusha
        mov     di, bx
%else
gmulni_:
        pusha
%endif
        mov     si, ax
        mov     bx, dx
        push    dword 00010203h
        push    dword 04050607h
        push    dword 08090A0Bh
        push    dword 0C0D0E0Fh
        mov     bp, sp
        movups  xmm7, [bp]              ; Bytefolge umdrehen
        add     sp, 16
        movups  xmm1, [bx]
        movups  xmm0, [si]
        pshufb  xmm0, xmm7
        pshufb  xmm1, xmm7
%ifdef GCM_BULK
.blk:   movups  xmm2, [di]
        add     di, 16
        pshufb  xmm2, xmm7
        pxor    xmm0, xmm2
%endif
        movaps  xmm3, xmm0
        pclmulqdq xmm3, xmm1, 00h       ; unten
        movaps  xmm4, xmm0
        pclmulqdq xmm4, xmm1, 10h
        movaps  xmm5, xmm0
        pclmulqdq xmm5, xmm1, 01h
        pclmulqdq xmm0, xmm1, 11h       ; oben
        pxor    xmm4, xmm5
        movaps  xmm5, xmm4
        pslldq  xmm5, 8
        psrldq  xmm4, 8
        pxor    xmm3, xmm5
        pxor    xmm0, xmm4              ; 256 Bit in xmm0:xmm3
        movaps  xmm4, xmm3              ; um ein Bit nach links
        movaps  xmm5, xmm0
        psrld   xmm4, 31
        psrld   xmm5, 31
        pslld   xmm3, 1
        pslld   xmm0, 1
        movaps  xmm6, xmm4
        psrldq  xmm6, 12
        pslldq  xmm5, 4
        pslldq  xmm4, 4
        por     xmm3, xmm4
        por     xmm0, xmm5
        por     xmm0, xmm6
        movaps  xmm4, xmm3              ; reduzieren
        movaps  xmm5, xmm3
        movaps  xmm6, xmm3
        pslld   xmm4, 31
        pslld   xmm5, 30
        pslld   xmm6, 25
        pxor    xmm4, xmm5
        pxor    xmm4, xmm6
        movaps  xmm5, xmm4
        psrldq  xmm5, 4
        pslldq  xmm4, 12
        pxor    xmm3, xmm4
        movaps  xmm2, xmm3
        movaps  xmm4, xmm3
        movaps  xmm6, xmm3
        psrld   xmm2, 1
        psrld   xmm4, 2
        psrld   xmm6, 7
        pxor    xmm2, xmm4
        pxor    xmm2, xmm6
        pxor    xmm2, xmm5
        pxor    xmm3, xmm2
        pxor    xmm0, xmm3
%ifdef GCM_BULK
        dec     cx
        jnz     .blk
%endif
        pshufb  xmm0, xmm7
        movups  [si], xmm0
        popa
        ret

%ifdef GCM_BULK
; void aesni_ctr(const struct aes *a, u8 c[16], u8 *d, unsigned n)
;   AX = a, DX = c, BX = d, CX = n: n-mal d ^= E(c), d += 16; die letzten vier
;   Byte von c zaehlen (Big Endian). PINSRD (SSE4.1) hat jede CPU mit AES-NI
aesni_ctr_:
        pushad
        mov     di, ax
        mov     si, dx
        movups  xmm2, [si]
        mov     eax, [si+12]
        bswap   eax
.blk:   mov     edx, eax
        inc     eax
        bswap   edx
        pinsrd  xmm2, edx, 3
        movaps  xmm0, xmm2
        movups  xmm1, [di]
        pxor    xmm0, xmm1
        mov     bp, di
        mov     dl, [di+240]            ; nr
.rd:    add     bp, 16
        movups  xmm1, [bp]
        dec     dl
        jz      .last
        aesenc  xmm0, xmm1
        jmp     .rd
.last:  aesenclast xmm0, xmm1
        movups  xmm1, [bx]
        pxor    xmm0, xmm1
        movups  [bx], xmm0
        add     bx, 16
        loop    .blk
        bswap   eax
        mov     [si+12], eax
        popad
        ret
%endif
