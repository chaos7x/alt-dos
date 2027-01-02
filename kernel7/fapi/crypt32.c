/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 7.0 - Rechenkerne fuer apps/crypto.c und apps/pki.c in 32 Bit:
 * dieselben Schnittstellen wie apps/crypt386.asm der 6.x, fast ganz in C.
 * Eingeschaltet mit CRYPT_C32. Geprueft mit tools/cryptotest.c, pkitest.c.
 */
#pragma GCC optimize ("O2")               /* der Rest ist auf Platz gebaut */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32 __attribute__((may_alias, aligned(1)));
typedef unsigned long long u64;

/* --- AES ----------------------------------------------------------------- */

/* vier Tabellen zu 1 KB: eine mit Drehen brauchte auf dem 486 doppelt so lang */
__attribute__((used)) static unsigned te[4][256] __asm__("te");

/* n Runden ausser der letzten auf s; k: Rundenschluessel ab Runde 1. Der
   Uebersetzer kaeme mit den Registern nicht aus: s0-s2 in EAX, EBX, ECX, s3 auf
   dem Stapel, EDX zeigt in die Tabellen, das Ergebnis sammeln ESI (t0), EAX (t1),
   EBP (t2) und EDI (t3). */
void aes_rounds(unsigned *s, const u32 *k, unsigned n);
__asm__(".pushsection .text.aes_rounds,\"ax\"\n"
    ".intel_syntax noprefix\n"
    ".p2align 4\n"
    "aes_rounds:\n"
    "    push ebp\n"
    "    push ebx\n"
    "    push esi\n"
    "    push edi\n"
    "    mov esi, [esp + 20]\n"
    "    mov eax, [esi]\n"
    "    mov ebx, [esi + 4]\n"
    "    mov ecx, [esi + 8]\n"
    "    push dword ptr [esi + 12]\n"
    "    xor edx, edx\n"
    ".p2align 4\n"
    "1:\n"
    "    mov dl, al\n"
    "    mov esi, [te + edx*4]\n"
    "    mov dl, ah\n"
    "    mov edi, [te + 1024 + edx*4]\n"
    "    shr eax, 16\n"
    "    mov dl, al\n"
    "    mov ebp, [te + 2048 + edx*4]\n"
    "    mov dl, ah\n"
    "    mov eax, [te + 3072 + edx*4]\n"
    "    mov dl, bl\n"
    "    xor eax, [te + 0 + edx*4]\n"
    "    mov dl, bh\n"
    "    xor esi, [te + 1024 + edx*4]\n"
    "    shr ebx, 16\n"
    "    mov dl, bl\n"
    "    xor edi, [te + 2048 + edx*4]\n"
    "    mov dl, bh\n"
    "    xor ebp, [te + 3072 + edx*4]\n"
    "    mov dl, cl\n"
    "    xor ebp, [te + 0 + edx*4]\n"
    "    mov dl, ch\n"
    "    xor eax, [te + 1024 + edx*4]\n"
    "    shr ecx, 16\n"
    "    mov dl, cl\n"
    "    xor esi, [te + 2048 + edx*4]\n"
    "    mov dl, ch\n"
    "    xor edi, [te + 3072 + edx*4]\n"
    "    mov ecx, [esp]\n"
    "    mov dl, cl\n"
    "    xor edi, [te + 0 + edx*4]\n"
    "    mov dl, ch\n"
    "    xor ebp, [te + 1024 + edx*4]\n"
    "    shr ecx, 16\n"
    "    mov dl, cl\n"
    "    xor eax, [te + 2048 + edx*4]\n"
    "    mov dl, ch\n"
    "    xor esi, [te + 3072 + edx*4]\n"
    "    mov ebx, [esp + 28]\n"            /* Rundenschluessel */
    "    xor esi, [ebx]\n"
    "    xor eax, [ebx + 4]\n"
    "    xor ebp, [ebx + 8]\n"
    "    xor edi, [ebx + 12]\n"
    "    add ebx, 16\n"
    "    mov [esp + 28], ebx\n"
    "    mov ebx, eax\n"
    "    mov eax, esi\n"
    "    mov ecx, ebp\n"
    "    mov [esp], edi\n"
    "    dec dword ptr [esp + 32]\n"
    "    jnz 1b\n"
    "    pop edx\n"
    "    mov esi, [esp + 20]\n"
    "    mov [esi], eax\n"
    "    mov [esi + 4], ebx\n"
    "    mov [esi + 8], ecx\n"
    "    mov [esi + 12], edx\n"
    "    pop edi\n"
    "    pop esi\n"
    "    pop ebx\n"
    "    pop ebp\n"
    "    ret\n"
    ".att_syntax\n"
    ".popsection\n");

/* a: Rundenschluessel (240 Byte), dahinter die Zahl der Runden */
void aes_enc32(const u8 *a, const u8 *in, u8 *out, const u8 *sb)
{
    const u32 *k = (const u32 *)a, *p = (const u32 *)in;
    u32 *o = (u32 *)out;
    unsigned s[4], r = a[240], i;

    if (!te[0][0])
        for (i = 0; i < 256; i++) {
            unsigned b = sb[i], d = b << 1 ^ (b >> 7) * 0x11B;
            te[0][i] = d = d | b << 8 | b << 16 | (d ^ b) << 24;
            te[1][i] = d << 8 | d >> 24;
            te[2][i] = d << 16 | d >> 16;
            te[3][i] = d << 24 | d >> 8;
        }
    for (i = 0; i < 4; i++)
        s[i] = p[i] ^ k[i];
    aes_rounds(s, k + 4, r - 1);
    k += r * 4;
#define T(a, b, c, d) (sb[(u8)(a)] | (unsigned)sb[(u8)((b) >> 8)] << 8 | \
                       (unsigned)sb[(u8)((c) >> 16)] << 16 | (unsigned)sb[(d) >> 24] << 24)
    o[0] = T(s[0], s[1], s[2], s[3]) ^ k[0];
    o[1] = T(s[1], s[2], s[3], s[0]) ^ k[1];
    o[2] = T(s[2], s[3], s[0], s[1]) ^ k[2];
    o[3] = T(s[3], s[0], s[1], s[2]) ^ k[3];
#undef T
}

/* x = AES(x ^ Block) fuer jeden Block von d (CMAC, CBC-MAC) */
void aes_mac32(const u8 *a, u8 *x, const u8 *d, unsigned n, const u8 *sb)
{
    const u32 *p = (const u32 *)d;
    u32 *w = (u32 *)x;
    for (; n; n -= 16, p += 4) {
        w[0] ^= p[0];
        w[1] ^= p[1];
        w[2] ^= p[2];
        w[3] ^= p[3];
        aes_enc32(a, x, x, sb);
    }
}

/* --- AES-NI und PCLMULQDQ --------------------------------------------------- */

/* wie aes_cpu in apps/crypt386.asm; der Kernel muss die XMM-Register je Thread
   sichern (lib_sse), auf 486 und Pentium gibt es CPUID nicht sicher.
   AES_SOFT: fuer die Pruefung ohne */
unsigned aes_cpu(void)
{
#ifdef AES_SOFT
    return 0;
#else
    unsigned a = 1, c, d;
#ifdef FAPI_SYSINFO                     /* nicht in der Pruefung unter Linux */
    unsigned lib_sse(void);
    if (!lib_sse())
        return 0;
#endif
    __asm__ volatile("push %%ebx; cpuid; pop %%ebx" : "+a"(a), "=c"(c), "=d"(d));
    return (c & 0x02000202) == 0x02000202;      /* AES, SSSE3, PCLMULQDQ */
#endif
}

/* n-mal x = E(x ^ d), d += 16 */
void aesni_cbc(const u8 *a, u8 *x, const u8 *d, unsigned n)
{
    const u8 *k;
    unsigned r;
    __asm__ volatile(
    "    movups (%[x]), %%xmm0\n"
    "1:  movups (%[d]), %%xmm1\n"
    "    movups (%[a]), %%xmm2\n"
    "    pxor %%xmm1, %%xmm0\n"
    "    pxor %%xmm2, %%xmm0\n"
    "    lea 16(%[a]), %[k]\n"
    "    movzbl 240(%[a]), %[r]\n"
    "    dec %[r]\n"
    "2:  movups (%[k]), %%xmm1\n"
    "    aesenc %%xmm1, %%xmm0\n"
    "    add $16, %[k]\n"
    "    dec %[r]\n"
    "    jnz 2b\n"
    "    movups (%[k]), %%xmm1\n"
    "    aesenclast %%xmm1, %%xmm0\n"
    "    add $16, %[d]\n"
    "    decl %[n]\n"
    "    jnz 1b\n"
    "    movups %%xmm0, (%[x])\n"
    : [d] "+r"(d), [n] "+m"(n), [k] "=&r"(k), [r] "=&r"(r)
    : [a] "r"(a), [x] "r"(x) : "memory", "cc");
}

/* n-mal d ^= E(c), d += 16; die letzten vier Byte von c zaehlen (Big Endian).
   Vier Bloecke zugleich: AESENC braucht mehrere Takte, nimmt aber jeden Takt
   einen neuen Block an. PINSRD (SSE4.1) hat jede CPU mit AES-NI */
void aesni_ctr(const u8 *a, u8 *c, u8 *d, unsigned n)
{
    const u8 *k;
    unsigned z = __builtin_bswap32(*(u32 *)(c + 12)), r;
#define NEXT(x) "    mov %[z], %[r]\n    bswap %[r]\n    inc %[z]\n" \
                "    movaps %%xmm7, %%" x "\n    pinsrd $3, %[r], %%" x "\n"
#define ALL4(op, x) "    " op " %%" x ", %%xmm0\n    " op " %%" x ", %%xmm1\n" \
                    "    " op " %%" x ", %%xmm2\n    " op " %%" x ", %%xmm3\n"
    __asm__ volatile(
    "    movups %[c], %%xmm7\n"
    "    subl $4, %[n]\n"
    "    jb 3f\n"
    "1:\n" NEXT("xmm0") NEXT("xmm1") NEXT("xmm2") NEXT("xmm3")
    "    movups (%[a]), %%xmm4\n" ALL4("pxor", "xmm4")
    "    lea 16(%[a]), %[k]\n"
    "    movzbl 240(%[a]), %[r]\n"
    "    dec %[r]\n"
    "2:  movups (%[k]), %%xmm4\n" ALL4("aesenc", "xmm4")
    "    add $16, %[k]\n"
    "    dec %[r]\n"
    "    jnz 2b\n"
    "    movups (%[k]), %%xmm4\n" ALL4("aesenclast", "xmm4")
    "    movups (%[d]), %%xmm4\n"
    "    movups 16(%[d]), %%xmm5\n"
    "    movups 32(%[d]), %%xmm6\n"
    "    pxor %%xmm4, %%xmm0\n"
    "    movups 48(%[d]), %%xmm4\n"
    "    pxor %%xmm5, %%xmm1\n"
    "    pxor %%xmm6, %%xmm2\n"
    "    pxor %%xmm4, %%xmm3\n"
    "    movups %%xmm0, (%[d])\n"
    "    movups %%xmm1, 16(%[d])\n"
    "    movups %%xmm2, 32(%[d])\n"
    "    movups %%xmm3, 48(%[d])\n"
    "    add $64, %[d]\n"
    "    subl $4, %[n]\n"
    "    jae 1b\n"
    "3:  addl $4, %[n]\n"
    "    jz 6f\n"
    "4:\n" NEXT("xmm0")
    "    movups (%[a]), %%xmm4\n"
    "    pxor %%xmm4, %%xmm0\n"
    "    lea 16(%[a]), %[k]\n"
    "    movzbl 240(%[a]), %[r]\n"
    "    dec %[r]\n"
    "5:  movups (%[k]), %%xmm4\n"
    "    aesenc %%xmm4, %%xmm0\n"
    "    add $16, %[k]\n"
    "    dec %[r]\n"
    "    jnz 5b\n"
    "    movups (%[k]), %%xmm4\n"
    "    aesenclast %%xmm4, %%xmm0\n"
    "    movups (%[d]), %%xmm4\n"
    "    pxor %%xmm4, %%xmm0\n"
    "    movups %%xmm0, (%[d])\n"
    "    add $16, %[d]\n"
    "    decl %[n]\n"
    "    jnz 4b\n"
    "6:\n"
    : [d] "+r"(d), [n] "+m"(n), [k] "=&r"(k), [r] "=&r"(r), [z] "+r"(z)
    : [a] "r"(a), [c] "m"(*(const u8 (*)[16])c) : "memory", "cc");
#undef NEXT
#undef ALL4
    *(u32 *)(c + 12) = __builtin_bswap32(z);
}

/* n-mal y = (y ^ d) * h, d += 16. Verfahren: Intel, "Carry-Less Multiplication
   Instruction and its Usage for Computing the GCM Mode" */
void ghashni(u8 *y, const u8 *h, const u8 *d, unsigned n)
{
    static const u8 dreh[16] = { 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0 };
    __asm__ volatile(
    "    movups (%[t]), %%xmm7\n"
    "    movups (%[h]), %%xmm1\n"
    "    movups (%[y]), %%xmm0\n"
    "    pshufb %%xmm7, %%xmm0\n"
    "    pshufb %%xmm7, %%xmm1\n"
    "1:  movups (%[d]), %%xmm2\n"
    "    add $16, %[d]\n"
    "    pshufb %%xmm7, %%xmm2\n"
    "    pxor %%xmm2, %%xmm0\n"
    "    movaps %%xmm0, %%xmm3\n"
    "    pclmulqdq $0x00, %%xmm1, %%xmm3\n"    /* unten */
    "    movaps %%xmm0, %%xmm4\n"
    "    pclmulqdq $0x10, %%xmm1, %%xmm4\n"
    "    movaps %%xmm0, %%xmm5\n"
    "    pclmulqdq $0x01, %%xmm1, %%xmm5\n"
    "    pclmulqdq $0x11, %%xmm1, %%xmm0\n"    /* oben */
    "    pxor %%xmm5, %%xmm4\n"
    "    movaps %%xmm4, %%xmm5\n"
    "    pslldq $8, %%xmm5\n"
    "    psrldq $8, %%xmm4\n"
    "    pxor %%xmm5, %%xmm3\n"
    "    pxor %%xmm4, %%xmm0\n"                /* 256 Bit in xmm0:xmm3 */
    "    movaps %%xmm3, %%xmm4\n"              /* um ein Bit nach links */
    "    movaps %%xmm0, %%xmm5\n"
    "    psrld $31, %%xmm4\n"
    "    psrld $31, %%xmm5\n"
    "    pslld $1, %%xmm3\n"
    "    pslld $1, %%xmm0\n"
    "    movaps %%xmm4, %%xmm6\n"
    "    psrldq $12, %%xmm6\n"
    "    pslldq $4, %%xmm5\n"
    "    pslldq $4, %%xmm4\n"
    "    por %%xmm4, %%xmm3\n"
    "    por %%xmm5, %%xmm0\n"
    "    por %%xmm6, %%xmm0\n"
    "    movaps %%xmm3, %%xmm4\n"              /* reduzieren */
    "    movaps %%xmm3, %%xmm5\n"
    "    movaps %%xmm3, %%xmm6\n"
    "    pslld $31, %%xmm4\n"
    "    pslld $30, %%xmm5\n"
    "    pslld $25, %%xmm6\n"
    "    pxor %%xmm5, %%xmm4\n"
    "    pxor %%xmm6, %%xmm4\n"
    "    movaps %%xmm4, %%xmm5\n"
    "    psrldq $4, %%xmm5\n"
    "    pslldq $12, %%xmm4\n"
    "    pxor %%xmm4, %%xmm3\n"
    "    movaps %%xmm3, %%xmm2\n"
    "    movaps %%xmm3, %%xmm4\n"
    "    movaps %%xmm3, %%xmm6\n"
    "    psrld $1, %%xmm2\n"
    "    psrld $2, %%xmm4\n"
    "    psrld $7, %%xmm6\n"
    "    pxor %%xmm4, %%xmm2\n"
    "    pxor %%xmm6, %%xmm2\n"
    "    pxor %%xmm5, %%xmm2\n"
    "    pxor %%xmm2, %%xmm3\n"
    "    pxor %%xmm3, %%xmm0\n"
    "    dec %[n]\n"
    "    jnz 1b\n"
    "    pshufb %%xmm7, %%xmm0\n"
    "    movups %%xmm0, (%[y])\n"
    : [d] "+r"(d), [n] "+r"(n) : [y] "r"(y), [h] "r"(h), [t] "r"(dreh) : "memory", "cc");
}

/* --- GHASH --------------------------------------------------------------- */

/* y = (y ^ Block) * h in GF(2^128) fuer jeden Block von d, acht Bit auf einmal.
   Die Tabelle (Vielfache von h,
   4 KB) gilt, bis ein anderes h kommt - bei TLS wechselt es mit der Richtung,
   SMB signiert mit einem Schluessel. */
void ghash32(u8 *x, const u8 *h, const u8 *d, unsigned n)
{
    static unsigned short red[256];     /* was unten herausfaellt */
    static struct { unsigned h[4], m[256][4]; } tab[2];
    static unsigned last;
    const u32 *hw = (const u32 *)h;
    const u32 *dw = (const u32 *)d;
    unsigned w[4], z0, z1, z2, z3, i, j, q;
    const unsigned *m;

#define SAME(t) ((t)->h[0] == hw[0] && (t)->h[1] == hw[1] && \
                 (t)->h[2] == hw[2] && (t)->h[3] == hw[3])
    if (!SAME(&tab[last])) {
        last ^= 1;
        if (!SAME(&tab[last])) {
            unsigned (*t)[4] = tab[last].m;
            for (i = 0; i < 4; i++) {
                tab[last].h[i] = hw[i];
                t[128][i] = __builtin_bswap32(hw[i]);
            }
            for (i = 64; i; i >>= 1) {  /* mal x: ein Bit nach rechts */
                const unsigned *v = t[i * 2];
                t[i][0] = v[0] >> 1 ^ (v[3] & 1 ? 0xE1000000 : 0);
                for (j = 1; j < 4; j++)
                    t[i][j] = v[j] >> 1 | v[j - 1] << 31;
            }
            for (i = 2; i < 256; i <<= 1)
                for (j = 1; j < i; j++)
                    for (q = 0; q < 4; q++)
                        t[i + j][q] = t[i][q] ^ t[j][q];
            for (i = 0; i < 256; i++) {
                q = 0;
                for (j = 0; j < 8; j++)
                    q = q >> 1 ^ (i >> j & 1 ? 0xE100 : 0);
                red[i] = (unsigned short)q;
            }
        }
    }
    for (i = 0; i < 4; i++)
        w[i] = ((u32 *)x)[i];
    for (; n; n -= 16, dw += 4) {
        const u8 *b = (const u8 *)w;
        for (i = 0; i < 4; i++)
            w[i] ^= dw[i];
        m = tab[last].m[b[15]];
        z0 = m[0];
        z1 = m[1];
        z2 = m[2];
        z3 = m[3];
        for (i = 15; i--;) {
            q = z3 & 255;
            m = tab[last].m[b[i]];
            z3 = (z3 >> 8 | z2 << 24) ^ m[3];
            z2 = (z2 >> 8 | z1 << 24) ^ m[2];
            z1 = (z1 >> 8 | z0 << 24) ^ m[1];
            z0 = z0 >> 8 ^ m[0] ^ (unsigned)red[q] << 16;
        }
        w[0] = __builtin_bswap32(z0);
        w[1] = __builtin_bswap32(z1);
        w[2] = __builtin_bswap32(z2);
        w[3] = __builtin_bswap32(z3);
    }
    for (i = 0; i < 4; i++)
        ((u32 *)x)[i] = w[i];
}

void gmul32(u8 *x, const u8 *h)         /* x = x * h */
{
    static const u8 null[16];
    ghash32(x, h, null, 16);
}

/* --- grosse Zahlen ------------------------------------------------------- */

/* r += a * b[0..n-1], gibt den Uebertrag */
static unsigned muladd(unsigned *r, const u32 *b, unsigned a, unsigned n)
{
    unsigned c = 0, i;
    for (i = 0; i < n; i++) {
        u64 t = (u64)a * b[i] + r[i] + c;
        r[i] = (unsigned)t;
        c = (unsigned)(t >> 32);
    }
    return c;
}

/* o = a * b mod 2^256 - 38, der Rueckgabewert ist noch mal 38 zu addieren */
unsigned fe_mul32(u16 *o, const u16 *a, const u16 *b)
{
    unsigned r[16], i;
    u64 t = 0;
    for (i = 0; i < 8; i++)
        r[i] = 0;
    for (i = 0; i < 8; i++)
        r[i + 8] = muladd(r + i, (const u32 *)b, ((const u32 *)a)[i], 8);
    for (i = 0; i < 8; i++) {
        t += (u64)r[i + 8] * 38 + r[i];
        ((u32 *)o)[i] = (unsigned)t;
        t >>= 32;
    }
    return (unsigned)t;
}

/* Montgomery: t = a * b / 2^(32 n) mod m, das Wort dahinter ist Ueberlauf */
struct m32 { u16 *t; const u16 *a, *b, *m; u16 n, mi; };

void mont32(struct m32 *p)
{
    static unsigned t[260];             /* n <= 128 (4096 Bit) */
    const u32 *a = (const u32 *)p->a, *b = (const u32 *)p->b, *m = (const u32 *)p->m;
    unsigned i, n = p->n, mi = p->mi, top = 0;

    mi *= 2 + m[0] * mi;                /* -1/m mod 2^16 -> mod 2^32 */
    for (i = 0; i < 2 * n; i++)
        t[i] = 0;
    for (i = 0; i < n; i++) {
        u64 s;
        unsigned c = muladd(t + i, b, a[i], n);
        s = (u64)top + c + muladd(t + i, m, t[i] * mi, n);
        s += t[i + n];
        t[i + n] = (unsigned)s;
        top = (unsigned)(s >> 32);
    }
    for (i = 0; i < n; i++)
        ((u32 *)p->t)[i] = t[n + i];
    ((u32 *)p->t)[n] = top;
}
