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
