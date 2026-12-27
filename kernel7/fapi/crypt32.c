/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 7.0 - Rechenkerne fuer apps/crypto.c und apps/pki.c in 32 Bit:
 * dieselben Schnittstellen wie apps/crypt386.asm der 6.x, aber in C.
 * Eingeschaltet mit CRYPT_C32. Geprueft mit tools/cryptotest.c, pkitest.c.
 */
#pragma GCC optimize ("O2")               /* der Rest ist auf Platz gebaut */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32 __attribute__((may_alias, aligned(1)));
typedef unsigned long long u64;

/* --- AES ----------------------------------------------------------------- */

/* eine Tabelle zu 1 KB statt vier: der 486 hat nur 8 KB Cache */
static unsigned te[256];

static inline unsigned rol(unsigned x, unsigned n)
{
    return x << n | x >> (32 - n);
}

/* a: Rundenschluessel (240 Byte), dahinter die Zahl der Runden */
void aes_enc32(const u8 *a, const u8 *in, u8 *out, const u8 *sb)
{
    const u32 *k = (const u32 *)a, *p = (const u32 *)in;
    u32 *o = (u32 *)out;
    unsigned s0, s1, s2, s3, t0, t1, t2, r = a[240], i;

    if (!te[0])
        for (i = 0; i < 256; i++) {
            unsigned s = sb[i], d = s << 1 ^ (s >> 7) * 0x11B;
            te[i] = d | s << 8 | s << 16 | (d ^ s) << 24;
        }
    s0 = p[0] ^ k[0];
    s1 = p[1] ^ k[1];
    s2 = p[2] ^ k[2];
    s3 = p[3] ^ k[3];
#define T(a, b, c, d) (te[(u8)(a)] ^ rol(te[(u8)((b) >> 8)], 8) ^ \
                       rol(te[(u8)((c) >> 16)], 16) ^ rol(te[(d) >> 24], 24))
    while (--r) {
        k += 4;
        t0 = T(s0, s1, s2, s3) ^ k[0];
        t1 = T(s1, s2, s3, s0) ^ k[1];
        t2 = T(s2, s3, s0, s1) ^ k[2];
        s3 = T(s3, s0, s1, s2) ^ k[3];
        s0 = t0;
        s1 = t1;
        s2 = t2;
    }
#undef T
#define T(a, b, c, d) (sb[(u8)(a)] | (unsigned)sb[(u8)((b) >> 8)] << 8 | \
                       (unsigned)sb[(u8)((c) >> 16)] << 16 | (unsigned)sb[(d) >> 24] << 24)
    o[0] = T(s0, s1, s2, s3) ^ k[4];
    o[1] = T(s1, s2, s3, s0) ^ k[5];
    o[2] = T(s2, s3, s0, s1) ^ k[6];
    o[3] = T(s3, s0, s1, s2) ^ k[7];
}

/* --- GHASH --------------------------------------------------------------- */

/* x = x * h in GF(2^128), vier Bit auf einmal. Die Tabelle (Vielfache von h)
   gilt, bis ein anderes h kommt - bei TLS wechselt es mit der Richtung. */
void gmul32(u8 *x, const u8 *h)
{
    static const u16 red[16] = {        /* was unten herausfaellt */
        0x0000, 0x1C20, 0x3840, 0x2460, 0x7080, 0x6CA0, 0x48C0, 0x54E0,
        0xE100, 0xFD20, 0xD940, 0xC560, 0x9180, 0x8DA0, 0xA9C0, 0xB5E0
    };
    static struct { unsigned h[4], m[16][4]; } tab[2];
    static unsigned last;
    const u32 *hw = (const u32 *)h;
    u32 *xw = (u32 *)x;
    unsigned z0, z1, z2, z3, i, j, q;
    const unsigned *m;

#define SAME(t) ((t)->h[0] == hw[0] && (t)->h[1] == hw[1] && \
                 (t)->h[2] == hw[2] && (t)->h[3] == hw[3])
    if (!SAME(&tab[last])) {
        last ^= 1;
        if (!SAME(&tab[last])) {
            unsigned (*t)[4] = tab[last].m;
            for (i = 0; i < 4; i++) {
                tab[last].h[i] = hw[i];
                t[8][i] = __builtin_bswap32(hw[i]);
            }
            for (i = 4; i; i >>= 1) {   /* mal x: ein Bit nach rechts */
                const unsigned *v = t[i * 2];
                t[i][0] = v[0] >> 1 ^ (v[3] & 1 ? 0xE1000000 : 0);
                for (j = 1; j < 4; j++)
                    t[i][j] = v[j] >> 1 | v[j - 1] << 31;
            }
            for (i = 2; i < 16; i <<= 1)
                for (j = 1; j < i; j++)
                    for (q = 0; q < 4; q++)
                        t[i + j][q] = t[i][q] ^ t[j][q];
        }
    }
    z0 = z1 = z2 = z3 = 0;
    for (i = 16; i--;)
        for (j = 0; j < 8; j += 4) {
            q = z3 & 15;
            m = tab[last].m[x[i] >> j & 15];
            z3 = (z3 >> 4 | z2 << 28) ^ m[3];
            z2 = (z2 >> 4 | z1 << 28) ^ m[2];
            z1 = (z1 >> 4 | z0 << 28) ^ m[1];
            z0 = z0 >> 4 ^ (unsigned)red[q] << 16 ^ m[0];
        }
    xw[0] = __builtin_bswap32(z0);
    xw[1] = __builtin_bswap32(z1);
    xw[2] = __builtin_bswap32(z2);
    xw[3] = __builtin_bswap32(z3);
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
