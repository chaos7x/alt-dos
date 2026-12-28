/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - Ed25519-Signaturen pruefen (RFC 8032, eigene Umsetzung nach
 * der Norm, nur gelesen) fuer SSH-Hostschluessel (apps/ssh.c).
 * Punkte in erweiterten Koordinaten (X:Y:Z:T), Addition nach
 * "add-2008-hwcd-3" (a = -1, auch zum Verdoppeln), Feldrechnung aus
 * crypto.c (16 Worte zu 16 Bit), Reduktion mod L bitweise. Pruefen kennt
 * keine Geheimnisse, braucht also keine konstante Laufzeit.
 * Mit ED_SIGN (SSH, SSHKEY, SSH-Server; build.sh ed25519s.o) dazu Unterschreiben und
 * X25519 mit dem Basispunkt: Kamm mit 4 Zaehnen (apps/edcomb.h), je Schritt
 * eine Verdopplung und immer eine Addition; die Tabelle wird ganz gelesen,
 * damit weder Laufzeit noch Cache etwas ueber den Schluessel verraten.
 */
#include "crypto.h"
#include "pki.h"

typedef u16 fe[16];
struct ep { fe x, y, z, t; };

static const fe D2 = { 0xF159, 0x26B2, 0x9B94, 0xEBD6, 0xB156, 0x8283, 0x149A, 0x00E0,
    0xD130, 0xEEF3, 0x80F2, 0x198E, 0xFCE7, 0x56DF, 0xD9DC, 0x2406 };
static const fe DD = { 0x78A3, 0x1359, 0x4DCA, 0x75EB, 0xD8AB, 0x4141, 0x0A4D, 0x0070,
    0xE898, 0x7779, 0x4079, 0x8CC7, 0xFE73, 0x2B6F, 0x6CEE, 0x5203 };
static const fe SQM1 = { 0xA0B0, 0x4A0E, 0x1B27, 0xC4EE, 0xE478, 0xAD2F, 0x1806, 0x2F43,
    0xD7A7, 0x3DFB, 0x0099, 0x2B4D, 0xDF0B, 0x4FC1, 0x2480, 0x2B83 };   /* sqrt(-1) */
static const struct ep BP = {
    { 0xD51A, 0x8F25, 0x2D60, 0xC956, 0xA7B2, 0x9525, 0xC760, 0x692C,
      0xDC5C, 0xFDD6, 0xE231, 0xC0A4, 0x53FE, 0xCD6E, 0x36D3, 0x2169 },
    { 0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
      0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666 },
    { 1 },
    { 0xDDA3, 0xA5B7, 0x8AB3, 0x6DDE, 0x52F5, 0x7751, 0x9F80, 0x20F0,
      0xE37D, 0x64AB, 0x4E8E, 0x66EA, 0x7665, 0xD78B, 0x5F0F, 0x6787 } };
static const u16 LL[16] = { 0xD3ED, 0x5CF5, 0x631A, 0x5812, 0x9CD6, 0xA2F7, 0xF9DE, 0x14DE,
    0, 0, 0, 0, 0, 0, 0, 0x1000 };

static void fcpy(u16 *d, const u16 *s)
{
    unsigned i;
    for (i = 0; i < 16; i++)
        d[i] = s[i];
}

static int fe_same(const u16 *a, const u16 *b)  /* nach freeze vergleichen */
{
    static fe x, y;
    fcpy(x, a);
    fcpy(y, b);
    fe_freeze(x);
    fe_freeze(y);
    return cr_eq(x, y, sizeof(fe));
}

/* r = a + b (auch r == a oder r == b) */
static void padd(struct ep *r, const struct ep *a, const struct ep *b)
{
    static fe A, B, C, D, E, F, G, H, t;
    fe_sub(A, a->y, a->x);
    fe_sub(t, b->y, b->x);
    fe_mul(A, A, t);
    fe_add(B, a->y, a->x);
    fe_add(t, b->y, b->x);
    fe_mul(B, B, t);
    fe_mul(C, a->t, D2);
    fe_mul(C, C, b->t);
    fe_add(D, a->z, a->z);
    fe_mul(D, D, b->z);
    fe_sub(E, B, A);
    fe_sub(F, D, C);
    fe_add(G, D, C);
    fe_add(H, B, A);
    fe_mul(r->x, E, F);
    fe_mul(r->y, G, H);
    fe_mul(r->t, E, H);
    fe_mul(r->z, F, G);
}

/* o = z^(2^252 - 3) = z^((p-5)/8) */
static void fe_p58(u16 *o, const u16 *z)
{
    static fe c;
    int a;
    fcpy(c, z);                         /* Bit 251                        */
    for (a = 250; a >= 0; a--) {
        fe_mul(c, c, c);
        if (a != 1)
            fe_mul(c, c, z);
    }
    fcpy(o, c);
}

/* 32 Byte -> Punkt (RFC 8032 5.1.3) -> 0 ok */
static int decode(struct ep *P, const u8 *s)
{
    static fe u, v, v3, x2, t;
    static const fe one = { 1 };
    unsigned i, sign = s[31] >> 7;
    for (i = 0; i < 16; i++)
        P->y[i] = (u16)(s[2 * i] | (u16)s[2 * i + 1] << 8);
    P->y[15] &= 0x7FFF;
    fcpy(t, P->y);
    fe_freeze(t);
    if (!cr_eq(t, P->y, sizeof(fe)))    /* y >= p                         */
        return 1;
    fe_mul(u, P->y, P->y);
    fe_mul(v, u, DD);
    fe_sub(u, u, one);                  /* u = y^2 - 1                    */
    fe_add(v, v, one);                  /* v = d y^2 + 1                  */
    fe_mul(v3, v, v);
    fe_mul(v3, v3, v);                  /* v^3                            */
    fe_mul(t, v3, v3);
    fe_mul(t, t, v);                    /* v^7                            */
    fe_mul(t, t, u);
    fe_p58(t, t);
    fe_mul(t, t, v3);
    fe_mul(P->x, t, u);                 /* x = u v^3 (u v^7)^((p-5)/8)    */
    fe_mul(x2, P->x, P->x);
    fe_mul(x2, x2, v);                  /* v x^2                          */
    if (!fe_same(x2, u)) {
        fe_sub(t, u, u);
        fe_sub(t, t, u);                /* -u                             */
        if (!fe_same(x2, t))
            return 1;
        fe_mul(P->x, P->x, SQM1);
    }
    fe_freeze(P->x);
    if ((P->x[0] & 1) != sign) {
        fe_sub(t, t, t);
        fe_sub(P->x, t, P->x);
        fe_freeze(P->x);
    }
    for (i = 0; i < 16; i++)
        P->z[i] = 0;
    P->z[0] = 1;
    fe_mul(P->t, P->x, P->y);
    return 0;
}

static void encode(u8 *s, const struct ep *P)
{
    static fe zi, x, y;
    unsigned i;
    fe_inv(zi, P->z);
    fe_mul(x, P->x, zi);
    fe_mul(y, P->y, zi);
    fe_freeze(x);
    fe_freeze(y);
    for (i = 0; i < 16; i++) {
        s[2 * i] = (u8)y[i];
        s[2 * i + 1] = (u8)(y[i] >> 8);
    }
    s[31] |= (u8)((x[0] & 1) << 7);
}

/* r = h (64 Byte, Little Endian) mod L, bitweise */
static void modl(u16 *r, const u8 *h)
{
    static u16 t[16];
    int b;
    unsigned i, c, br;
    u32 v;
    for (i = 0; i < 16; i++)
        r[i] = 0;
    for (b = 511; b >= 0; b--) {
        c = (h[b >> 3] >> (b & 7)) & 1;
        for (i = 0; i < 16; i++) {      /* r = 2 r + Bit                  */
            v = (u32)r[i] << 1 | c;
            r[i] = (u16)v;
            c = (unsigned)(v >> 16);
        }
        br = 0;
        for (i = 0; i < 16; i++) {      /* r >= L -> r -= L               */
            v = (u32)r[i] - LL[i] - br;
            t[i] = (u16)v;
            br = (unsigned)(v >> 16) & 1;
        }
        c = br - 1;                     /* FFFFh = uebernehmen; ohne     */
        for (i = 0; i < 16; i++)        /* Verzweigung (Signieren)       */
            r[i] ^= (u16)c & (r[i] ^ t[i]);
    }
}

int ed25519_verify(const u8 pk[32], const u8 *m, unsigned n, const u8 sig[64])
{
    static struct sha512 c;
    static struct ep A, Q;
    static u16 k[16];
    static u8 h[64], rr[32];
    unsigned i, sb, kb;
    int b;
    /* S < L */
    for (b = 15; b >= 0; b--) {
        i = sig[32 + 2 * b] | (unsigned)sig[33 + 2 * b] << 8;
        if (i != LL[b])
            break;
    }
    if (b < 0 || i > LL[b])
        return 1;
    if (decode(&A, pk))
        return 1;
    fe_sub(Q.x, Q.x, Q.x);              /* -A                             */
    fe_sub(A.x, Q.x, A.x);
    fe_sub(A.t, Q.x, A.t);
    sha512_init(&c, 0);
    sha512_add(&c, sig, 32);
    sha512_add(&c, pk, 32);
    sha512_add(&c, m, n);
    sha512_end(&c, h);
    modl(k, h);
    for (i = 0; i < 16; i++)            /* Q = neutral (0, 1, 1, 0)       */
        Q.x[i] = Q.y[i] = Q.z[i] = Q.t[i] = 0;
    Q.y[0] = Q.z[0] = 1;
    for (b = 255; b >= 0; b--) {        /* Q = [S] B + [k] (-A)           */
        padd(&Q, &Q, &Q);
        sb = (sig[32 + (b >> 3)] >> (b & 7)) & 1;
        kb = (k[b >> 4] >> (b & 15)) & 1;
        if (sb)
            padd(&Q, &Q, &BP);
        if (kb)
            padd(&Q, &Q, &A);
    }
    encode(rr, &Q);
    return !cr_eq(rr, sig, 32);
}

#ifdef ED_SIGN
/* Tabelle im Codesegment: DGROUP von SFTP und SCP ist fast voll */
#ifdef CRYPTO_HOST
#define ED_CS
#define ED_FAR
#define COMB    (ed_comb[0][0])
#else
#define ED_CS __based(__segname("_CODE"))
#define ED_FAR __far
unsigned ed_cs(void);
#pragma aux ed_cs = "mov ax,cs" __value [__ax];
/* nur die Stelle nehmen: ein Zeiger auf ed_comb zoege eine Segment-Relokation */
#define COMB    ((const u16 __far *)((unsigned long)ed_cs() << 16 | (unsigned)ed_comb))
#endif
#include "edcomb.h"

#ifdef CRYPTO_HOST
static u32 mul16(u16 a, u16 b) { return (u32)a * b; }
#else
u32 mul16(u16 a, u16 b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] __modify [__ax __dx];
#endif

/* Q = n * B (n: 32 Byte, Little Endian, < 2^256) */
static void ed_base(struct ep *Q, const u8 *n)
{
    static fe a, b, c, d, e;
    static u16 t[48];
    int j;
    unsigned i, k, m, ix;
    const u16 ED_FAR *w;
    for (i = 0; i < 16; i++)
        Q->x[i] = Q->y[i] = Q->z[i] = Q->t[i] = 0;
    Q->y[0] = Q->z[0] = 1;
    for (j = 63; j >= 0; j--) {
        fe_mul(a, Q->x, Q->x);          /* Q = 2 Q                        */
        fe_mul(b, Q->y, Q->y);
        fe_mul(c, Q->z, Q->z);
        fe_add(c, c, c);
        fe_add(d, Q->x, Q->y);
        fe_mul(d, d, d);
        fe_add(e, b, a);
        fe_sub(b, b, a);
        fe_sub(d, d, e);
        fe_sub(c, c, b);
        fe_mul(Q->x, d, c);
        fe_mul(Q->y, e, b);
        fe_mul(Q->z, b, c);
        fe_mul(Q->t, d, e);
        k = j >> 3;
        m = j & 7;
        ix = ((n[k] >> m) & 1) | ((n[k + 8] >> m) & 1) << 1 |
             ((n[k + 16] >> m) & 1) << 2 | ((n[k + 24] >> m) & 1) << 3;
        for (i = 0; i < 48; i++)
            t[i] = 0;
        w = COMB;
        for (k = 0; k < 16; k++) {
            m = (u16)(((k ^ ix) - 1) >> 8) & 0xFF;      /* FFh nur bei k == ix */
            m |= m << 8;
            for (i = 0; i < 48; i++)
                t[i] |= *w++ & (u16)m;
        }
        fe_add(a, Q->y, Q->x);          /* Q = Q + Tabelle[ix]            */
        fe_mul(a, a, t);
        fe_sub(b, Q->y, Q->x);
        fe_mul(b, b, t + 16);
        fe_mul(c, Q->t, t + 32);
        fe_add(d, Q->z, Q->z);
        fe_sub(e, a, b);
        fe_add(a, a, b);
        fe_add(b, d, c);
        fe_sub(d, d, c);
        fe_mul(Q->x, e, d);
        fe_mul(Q->y, a, b);
        fe_mul(Q->z, b, d);
        fe_mul(Q->t, e, a);
    }
    cr_zero(t, sizeof(t));
}

static struct sha512 sc;
static u8 sh[64];                       /* SHA-512 des Startwerts         */
static struct ep SQ;

static void expand(const u8 *seed)
{
    sha512_init(&sc, 0);
    sha512_add(&sc, seed, 32);
    sha512_end(&sc, sh);
    sh[0] &= 248;
    sh[31] = (u8)((sh[31] & 63) | 64);
}

void ed25519_pub(u8 pk[32], const u8 seed[32])
{
    expand(seed);
    ed_base(&SQ, sh);
    encode(pk, &SQ);
    cr_zero(sh, sizeof(sh));
}

void ed25519_sign(u8 sig[64], const u8 *m, unsigned n, const u8 seed[32], const u8 pk[32])
{
    static u8 h[64], x[64];
    static u16 r[16], k[16], a[16], s[16];
    static u16 pr[33];
    unsigned i, j;
    u32 v;
    u16 c;
    expand(seed);
    sha512_init(&sc, 0);
    sha512_add(&sc, sh + 32, 32);
    sha512_add(&sc, m, n);
    sha512_end(&sc, h);
    modl(r, h);
    for (i = 0; i < 16; i++) {
        x[2 * i] = (u8)r[i];
        x[2 * i + 1] = (u8)(r[i] >> 8);
        a[i] = (u16)(sh[2 * i] | (u16)sh[2 * i + 1] << 8);
    }
    ed_base(&SQ, x);
    encode(sig, &SQ);
    sha512_init(&sc, 0);
    sha512_add(&sc, sig, 32);
    sha512_add(&sc, pk, 32);
    sha512_add(&sc, m, n);
    sha512_end(&sc, h);
    modl(k, h);
    for (i = 0; i < 33; i++)            /* S = (r + k a) mod L            */
        pr[i] = i < 16 ? r[i] : 0;
    for (i = 0; i < 16; i++) {
        c = 0;
        for (j = 0; j < 16; j++) {
            v = mul16(k[i], a[j]);
            v += pr[i + j];
            v += c;
            pr[i + j] = (u16)v;
            c = (u16)(v >> 16);
        }
        pr[i + 16] = c;
    }
    for (i = 0; i < 32; i++) {
        h[2 * i] = (u8)pr[i];
        h[2 * i + 1] = (u8)(pr[i] >> 8);
    }
    modl(s, h);
    for (i = 0; i < 16; i++) {
        sig[32 + 2 * i] = (u8)s[i];
        sig[33 + 2 * i] = (u8)(s[i] >> 8);
    }
    cr_zero(sh, sizeof(sh));
    cr_zero(h, sizeof(h));
    cr_zero(x, sizeof(x));
    cr_zero(r, sizeof(r));
    cr_zero(a, sizeof(a));
    cr_zero(pr, sizeof(pr));
    cr_zero(&sc, sizeof(sc));
}

/* wie x25519_base, ueber den Kamm (halb so viele Multiplikationen):
   u = (Z + Y) / (Z - Y) */
void x25519_pub(u8 out[32], const u8 k[32])
{
    static u8 e[32];
    static fe a, b;
    unsigned i;
    cr_cpy(e, k, 32);
    e[0] &= 248;
    e[31] = (u8)((e[31] & 127) | 64);
    ed_base(&SQ, e);
    fe_add(a, SQ.z, SQ.y);
    fe_sub(b, SQ.z, SQ.y);
    fe_inv(b, b);
    fe_mul(a, a, b);
    fe_freeze(a);
    for (i = 0; i < 16; i++) {
        out[2 * i] = (u8)a[i];
        out[2 * i + 1] = (u8)(a[i] >> 8);
    }
    cr_zero(e, sizeof(e));
}
#endif
