/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * msmpeg4.c - Bilddekoder MSMPEG4.COD: Microsofts MPEG-4 Version 3 (DivX 3,
 * DIV3, MP43) und Version 2 (MP42), docs/MEDIEN.md.
 *
 * Der Ablauf (Koepfe, Vorhersage, Fluchtfolgen, Bewegung) und die Rechenwege
 * der IDCT folgen libavcodec aus FFmpeg 8.0 (msmpeg4dec.c, msmpeg4.c, h263.c,
 * mpeg4videodec.c, simple_idct_template.c, hpel_template), neu geschrieben fuer
 * einen kleinen Block ohne Laufzeitsystem und ohne beschreibbare Variablen:
 * Copyright (c) 2000, 2001 Fabrice Bellard
 * Copyright (c) 2001 Juan J. Sierralta P
 * Copyright (c) 2001-2013 Michael Niedermayer <michaelni@gmx.at>
 * Umbau fuer AT-DOS 2026.
 *
 * Zwei Betriebsarten: Der Behaelter liefert einzelne Bilder (CP_START, CP_END;
 * AVI), oder einen Strom ohne Bildgrenzen (DivX 3 in einer MPEG-1-Huelle).
 * Im Strom zeigt nur der Bitstand, wo das naechste Bild beginnt; Anfang und
 * Bildgroesse findet sync() durch Probieren.
 */
#include "../codec.h"
#include "../codlib.h"
#include "../vidout.h"
#include "tables.h"

#define MAXMB   1620                    /* 720 x 576                         */
#define MAXW    64                      /* Makrobloecke je Zeile             */
#define MAXH    64
#define ESLEN   0x80000UL
#define ESMORE  4096                    /* ein kaputter Block liest hoechstens so
                                           weit hinter das Bild              */
#define NUNIT   320
#define NVLC    22000
#define LOOK    0x14000                 /* Strom: so viel voraus             */
#define FAR     0x68000                 /* ... beim Springen                 */

#ifdef __WATCOMC__
unsigned swap32(unsigned v);
#pragma aux swap32 = ".486" "bswap eax" __parm [__eax] __value [__eax] __modify __exact [__eax];
#define INLINE static
#else
#define swap32 __builtin_bswap32
#define INLINE static inline
#endif

struct unit {
    unsigned end, flags, n;
};
struct st {
    unsigned      ver;                  /* 2, 3                              */
    unsigned      w, h, mbw, mbh;       /* 0 = noch unbekannt                */
    unsigned      pkt;                  /* einzelne Bilder                   */
    unsigned      len, pos, last;
    unsigned      mark, mlen;           /* Zusatzkopf der I-Bilder, Laenge   */
    unsigned      nunit, dry, seen, over, iend;    /* Strom: bis hier nach I-Bildern
                                           gesucht; Ende des gefundenen      */
    struct unit   u[NUNIT];
    unsigned      synced, ref;          /* ref = es gibt ein Bezugsbild      */
    unsigned      next, serial, errors;
    unsigned      have, outn, outt;
    unsigned      shown;                /* Nummer des gueltigen Bildes 0/1   */
    /* Bild */
    const unsigned char *bs;
    unsigned      bp, bend;             /* in Bit                            */
    unsigned      key, q, slice, skipmb, rl, rlc, dct, mvt, flip, nornd;
    unsigned      ys, cs;               /* Schritt der Gleichanteile         */
    unsigned      ldirty;
    unsigned char *cur[3], *old[3];
    /* Huffman: Tabellen in vt, Einstiege darin */
    unsigned      nv;
    unsigned      trl[6], tmv[2], tdc[2][2], tmbp, tmbi, tmb2, tic2, tcbpy, tmvd;
    unsigned char maxl[6][2][64], maxr[6][2][128];
    unsigned      code[1100], val[1100];
    unsigned char clen[1100];
    unsigned      vt[NVLC];
    /* Vorhersage */
    short         dcy[(MAXH * 2 + 1) * (MAXW * 2 + 2)];
    short         dcc[2][(MAXH + 1) * (MAXW + 2)];
    unsigned char cby[(MAXH * 2 + 1) * (MAXW * 2 + 2)];
    short         mv[(MAXH + 1) * (MAXW + 2)][2];
    short         aty[MAXW * 2][8], atc[2][MAXW][8];    /* von oben          */
    short         aly[2][8], alc[2][8];                 /* von links         */
    unsigned char adirty[MAXW];
    unsigned      align;
    short         b[64];
    unsigned char edge[24 * 24];
    struct vidout vo;
    unsigned char es[ESLEN + ESMORE + CODEC_PAD];
    unsigned      align2[4];
    unsigned char frames[MAXMB * 384 * 2];
};

static const unsigned char zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15,
    23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
}, scanh[64] = {
    0, 1, 2, 3, 8, 9, 16, 17, 10, 11, 4, 5, 6, 7, 15, 14, 13, 12, 19, 18, 24, 25, 32,
    33, 26, 27, 20, 21, 22, 23, 28, 29, 30, 31, 34, 35, 40, 41, 48, 49, 42, 43, 36, 37,
    38, 39, 44, 45, 46, 47, 50, 51, 56, 57, 58, 59, 52, 53, 54, 55, 60, 61, 62, 63
}, scanv[64] = {
    0, 8, 16, 24, 1, 9, 2, 10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3, 11,
    4, 12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5, 13, 6, 14, 21, 29, 36,
    44, 52, 60, 37, 45, 53, 61, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63
};

/* ---- Huffman ----------------------------------------------------------------
   Eintrag: Bit 0..4 Laenge (0 = ungueltig), Bit 7 = weiter in der Tabelle ab
   Bit 8.. mit 2^Laenge Eintraegen, sonst ab Bit 8 der Wert                   */
#define VB 9
static void vbuild(struct st *s, unsigned at, unsigned bits, unsigned n,
                   unsigned pre, unsigned plen)
{
    unsigned char need[1 << VB];
    unsigned i, k, c, rem, e;
    memset(need, 0, 1 << bits);
    for (i = 0; i < n; i++) {
        if (s->clen[i] <= plen || s->code[i] >> (s->clen[i] - plen) != pre)
            continue;
        rem = s->clen[i] - plen;
        c = s->code[i] & ((1u << rem) - 1);
        if (rem <= bits) {
            e = s->val[i] << 8 | rem;
            k = 1u << (bits - rem);
            for (c <<= bits - rem; k; k--)
                s->vt[at + c++] = e;
        } else if (need[c >> (rem - bits)] < rem - bits)
            need[c >> (rem - bits)] = (unsigned char)(rem - bits);
    }
    for (i = 0; i < 1u << bits; i++)
        if (need[i]) {
            k = need[i] > VB ? VB : need[i];
            e = s->nv;
            if (e + (1u << k) > NVLC)
                return;
            s->nv += 1u << k;
            s->vt[at + i] = e << 8 | 0x80 | k;
            vbuild(s, e, k, n, pre << bits | i, plen + bits);
        }
}
static unsigned vlc(struct st *s, unsigned n)
{
    unsigned at = s->nv;
    if (at + (1 << VB) > NVLC)
        return 0;
    s->nv += 1 << VB;
    vbuild(s, at, VB, n, 0, 0);
    return at;
}
#define SET(i, c, l, v) (s->code[i] = (c), s->clen[i] = (unsigned char)(l), s->val[i] = (v))

/* H.263-Gleichanteile, umgedreht (Version 2) */
static unsigned dc2(struct st *s, const unsigned char t[13][2])
{
    unsigned i, size, v, c, n;
    int l;
    for (i = 0; i < 512; i++) {
        l = (int)i - 256;
        size = 0;
        for (v = l < 0 ? -l : l; v; v >>= 1)
            size++;
        v = l < 0 ? (unsigned)-l ^ ((1u << size) - 1) : (unsigned)l;
        n = t[size][1];
        c = t[size][0] ^ ((1u << n) - 1);
        if (size) {
            c = c << size | v;
            n += size;
            if (size > 8) {
                c = c << 1 | 1;
                n++;
            }
        }
        SET(i, c, n, i);
    }
    return vlc(s, 512);
}
static void tables(struct st *s)
{
    static const unsigned (*const dt[2][2])[2] = { { dc00, dc01 }, { dc10, dc11 } };
    unsigned i, k, l, c, n;
    s->nv = 0;
    for (k = 0; k < 6; k++) {
        const struct rl *r = rls[k].t;
        n = rls[k].n;
        for (i = 0; i <= n; i++) {      /* Wert | (Lauf + 1) << 8 | letzter << 15 */
            SET(i, r[i].code, r[i].len, i == n ? 0 :
                r[i].level | (r[i].run + 1u) << 8 | (i >= rls[k].last ? 0x8000u : 0));
            if (i == n)
                break;
            l = i >= rls[k].last;
            if (s->maxl[k][l][r[i].run] < r[i].level)
                s->maxl[k][l][r[i].run] = r[i].level;
            if (s->maxr[k][l][r[i].level] < r[i].run)
                s->maxr[k][l][r[i].level] = r[i].run;
        }
        s->trl[k] = vlc(s, n + 1);
    }
    if (s->ver == 3) {
        for (k = 0; k < 2; k++) {
            for (c = i = 0; i < 1100; i++) {
                l = (k ? mvl1 : mvl0)[i];
                SET(i, c >> (32 - l), l, (k ? mvs1 : mvs0)[i]);
                c += 1u << (32 - l);
            }
            s->tmv[k] = vlc(s, 1100);
        }
        for (k = 0; k < 4; k++) {
            for (i = 0; i < 120; i++)
                SET(i, dt[k >> 1][k & 1][i][0], dt[k >> 1][k & 1][i][1], i);
            s->tdc[k >> 1][k & 1] = vlc(s, 120);
        }
        for (i = 0; i < 128; i++)
            SET(i, mbp[i][0], mbp[i][1], i);
        s->tmbp = vlc(s, 128);
        for (i = 0; i < 64; i++)
            SET(i, mbi[i][0], mbi[i][1], i);
        s->tmbi = vlc(s, 64);
        return;
    }
    s->tdc[0][0] = dc2(s, dcl);
    s->tdc[0][1] = dc2(s, dcc);
#define SMALL(t, a, n) for (i = 0; i < n; i++) SET(i, a[i][0], a[i][1], i); s->t = vlc(s, n)
    SMALL(tmb2, v2mb, 8);
    SMALL(tic2, v2ic, 4);
    SMALL(tcbpy, cbpy, 16);
    SMALL(tmvd, mvt, 33);
}

#define PEEK(bp)  (swap32(*(const unsigned *)(bs + ((bp) >> 3))) << ((bp) & 7))
static unsigned bits(struct st *s, unsigned n)          /* 1..24 */
{
    const unsigned char *bs = s->bs;
    unsigned v = PEEK(s->bp) >> (32 - n);
    s->bp += n;
    return v;
}
static unsigned bit012(struct st *s)
{
    return bits(s, 1) ? 1 + bits(s, 1) : 0;
}
/* e = Eintrag, dessen Laenge schon verbraucht ist */
#define VLC(e, tab)                                                         \
    e = s->vt[(tab) + (PEEK(bp) >> (32 - VB))];                             \
    while (e & 0x80) {                                                      \
        bp += VB;                                                           \
        e = s->vt[(e >> 8) + (PEEK(bp) >> (32 - (e & 31)))];                \
    }                                                                       \
    bp += e & 31;
/* Untertabellen haengen immer hinter VB Bit; nur die letzte ist kuerzer */
static int sym(struct st *s, unsigned tab)              /* -1 = ungueltig */
{
    const unsigned char *bs = s->bs;
    unsigned bp = s->bp, e;
    VLC(e, tab)
    s->bp = bp;
    return e & 31 ? (int)(e >> 8) : -1;
}

/* ---- IDCT (simple_idct, bitgenau) ------------------------------------------ */
#define W1 22725
#define W2 21407
#define W3 19266
#define W4 16383
#define W5 12873
#define W6 8867
#define W7 4520
INLINE unsigned char clip(int v)
{
    return (unsigned char)(v & ~255 ? ~v >> 31 : v);
}
static void rows(short *b, unsigned mask)
{
    int a0, a1, a2, a3, b0, b1, b2, b3, x;
    for (; mask; mask >>= 1, b += 8) {
        if (!(mask & 1))
            continue;
        if (!(b[1] | *(int *)(b + 2) | *(int *)(b + 4) | *(int *)(b + 6))) {
            x = (b[0] << 3) & 0xFFFF;
            x |= x << 16;
            ((int *)b)[0] = ((int *)b)[1] = ((int *)b)[2] = ((int *)b)[3] = x;
            continue;
        }
        a0 = a1 = a2 = a3 = W4 * b[0] + (1 << 10);
        if (x = b[2], x) {
            a0 += W2 * x; a1 += W6 * x; a2 -= W6 * x; a3 -= W2 * x;
        }
        x = b[1];
        b0 = W1 * x; b1 = W3 * x; b2 = W5 * x; b3 = W7 * x;
        if (x = b[3], x) {
            b0 += W3 * x; b1 -= W7 * x; b2 -= W1 * x; b3 -= W5 * x;
        }
        if (*(int *)(b + 4) | *(int *)(b + 6)) {
            x = W4 * b[4];
            a0 += x; a1 -= x; a2 -= x; a3 += x;
            x = b[6];
            a0 += W6 * x; a1 -= W2 * x; a2 += W2 * x; a3 -= W6 * x;
            x = b[5];
            b0 += W5 * x; b1 -= W1 * x; b2 += W7 * x; b3 += W3 * x;
            x = b[7];
            b0 += W7 * x; b1 -= W5 * x; b2 += W3 * x; b3 -= W1 * x;
        }
        b[0] = (short)((a0 + b0) >> 11);
        b[7] = (short)((a0 - b0) >> 11);
        b[1] = (short)((a1 + b1) >> 11);
        b[6] = (short)((a1 - b1) >> 11);
        b[2] = (short)((a2 + b2) >> 11);
        b[5] = (short)((a2 - b2) >> 11);
        b[3] = (short)((a3 + b3) >> 11);
        b[4] = (short)((a3 - b3) >> 11);
    }
}
#define OUTS(PIX)                                                           \
    PIX(0, a0 + b0) PIX(1, a1 + b1) PIX(2, a2 + b2) PIX(3, a3 + b3)         \
    PIX(4, a3 - b3) PIX(5, a2 - b2) PIX(6, a1 - b1) PIX(7, a0 - b0)
#define PUT(i, v) *d = clip((v) >> 20); d += p;
#define ADD(i, v) *d = clip(*d + ((v) >> 20)); d += p;
static void idct(short *b, unsigned char *dst, unsigned p, unsigned mask, int add)
{
    int a0, a1, a2, a3, b0, b1, b2, b3, x;
    unsigned i;
    unsigned char *d;
    if (mask == 1 && !(b[1] | *(int *)(b + 2) | *(int *)(b + 4) | *(int *)(b + 6))) {
        x = (W4 * ((short)(b[0] << 3) + 32)) >> 20;     /* nur Gleichanteil  */
        b[0] = 0;
        if (!add) {
            x = clip(x) * 0x01010101;
            for (i = 0; i < 8; i++, dst += p)
                ((int *)dst)[0] = ((int *)dst)[1] = x;
        } else if (x)
            for (i = 0; i < 8; i++, dst += p) {
                dst[0] = clip(dst[0] + x); dst[1] = clip(dst[1] + x);
                dst[2] = clip(dst[2] + x); dst[3] = clip(dst[3] + x);
                dst[4] = clip(dst[4] + x); dst[5] = clip(dst[5] + x);
                dst[6] = clip(dst[6] + x); dst[7] = clip(dst[7] + x);
            }
        return;
    }
    rows(b, mask);
    for (i = 0; i < 8; i++, b++) {
        a0 = a1 = a2 = a3 = W4 * (b[0] + 32);
        b0 = b1 = b2 = b3 = 0;
        if (mask & 0x0E) {
            x = b[16];
            a0 += W2 * x; a1 += W6 * x; a2 -= W6 * x; a3 -= W2 * x;
            x = b[8];
            b0 = W1 * x; b1 = W3 * x; b2 = W5 * x; b3 = W7 * x;
            x = b[24];
            b0 += W3 * x; b1 -= W7 * x; b2 -= W1 * x; b3 -= W5 * x;
        }
        if (mask & 0xF0) {
            if (x = b[32], x) {
                x *= W4;
                a0 += x; a1 -= x; a2 -= x; a3 += x;
            }
            if (x = b[40], x) {
                b0 += W5 * x; b1 -= W1 * x; b2 += W7 * x; b3 += W3 * x;
            }
            if (x = b[48], x) {
                a0 += W6 * x; a1 -= W2 * x; a2 += W2 * x; a3 -= W6 * x;
            }
            if (x = b[56], x) {
                b0 += W7 * x; b1 -= W5 * x; b2 += W3 * x; b3 -= W1 * x;
            }
        }
        d = dst + i;
        if (add) {
            OUTS(ADD)
        } else {
            OUTS(PUT)
        }
    }
    memset(b - 8, 0, 128);
}

/* ---- Koeffizienten --------------------------------------------------------
   n = Tabelle, mul/add = Entquantisierung, diff = Zusatz der zweiten
   Fluchtfolge. Ergebnis: belegte Zeilen, 0x100 = kaputt                      */
static unsigned coefs(struct st *s, unsigned n, const unsigned char *scan, int i,
                      int mul, int add, unsigned diff)
{
    const unsigned char *bs = s->bs;
    unsigned bp = s->bp, tab = s->trl[n], e, v, last, mask = 0, run;
    int lev;
    for (;;) {
        VLC(e, tab)
        lev = e >> 8 & 127;
        run = e >> 16 & 127;
        last = e >> 23;
        if (!lev) {
            if (!(e & 31))
                return 0x100;
            v = PEEK(bp);
            if (!(v & 0xC0000000)) {    /* alles ausgeschrieben              */
                last = v >> 29 & 1;
                run = (v >> 23 & 63) + 1;
                lev = (int)(v << 9) >> 24;
                bp += 17;
                lev = lev > 0 ? lev * mul + add : lev * mul - add;
                goto put;
            }
            bp += v & 0x80000000 ? 1 : 2;
            VLC(e, tab)
            lev = e >> 8 & 127;
            run = e >> 16 & 127;
            last = e >> 23;
            if (!lev)
                return 0x100;
            if (v & 0x80000000)
                lev += s->maxl[n][last][run - 1];
            else
                run += s->maxr[n][last][lev] + diff;
        }
        lev = lev * mul + add;
        if (PEEK(bp) & 0x80000000)
            lev = -lev;
        bp++;
put:
        i += run;
        if (i > (last ? 63 : 62))
            break;
        v = scan[i];
        s->b[v] = (short)lev;
        mask |= 1u << (v >> 3);
        if (last)
            break;
    }
    s->bp = bp;
    return mask;
}

/* Gleichanteil und Rand vorhersagen; dc = Feld bei diesem Block, w Breite;
   at/al Koeffizienten von oben und links. 0 = kaputt */
static int intra(struct st *s, unsigned n, unsigned coded, unsigned acp, short *dc, unsigned w,
                 int top, short *at, short *al, unsigned char *dst, unsigned pitch)
{
    unsigned scale = n < 4 ? s->ys : s->cs, half = scale >> 1, mask = 1, i, m;
    const unsigned char *scan = zigzag;
    short *b = s->b;
    int l = sym(s, s->tdc[s->dct][n >= 4]), a, bb, c, dir, q, x;
    if (l < 0)
        return 0;
    if (s->ver == 2)
        l -= 256;
    else if (l) {
        if (l == 119)
            l = (int)bits(s, 8);
        if (bits(s, 1))
            l = -l;
    }
    a = dc[-1];
    bb = dc[-1 - (int)w];
    c = dc[-(int)w];
    if (top)
        bb = c = 1024;
    a = (a + (int)half) / (int)scale;
    bb = (bb + (int)half) / (int)scale;
    c = (c + (int)half) / (int)scale;
    x = a - bb;
    q = bb - c;
    dir = (x < 0 ? -x : x) <= (q < 0 ? -q : q);         /* 1 = von oben      */
    l += dir ? c : a;
    if (l > (int)(256 * scale))
        return 0;
    dc[0] = (short)(l * (int)scale);
    if (coded) {
        if (acp)
            scan = dir ? scanh : scanv;
        m = coefs(s, n < 4 ? s->rl : 3 + s->rlc, scan, 0, 1, 0, 0);
        if (m & 0x100)
            return 0;
        mask |= m;
    }
    if (acp) {
        if (dir)
            for (i = 1; i < 8; i++)
                b[i] += at[i];
        else
            for (i = 1; i < 8; i++)
                if (al[i]) {
                    b[i * 8] += al[i];
                    mask |= 1u << i;
                }
    }
    for (i = 1; i < 8; i++) {
        at[i] = b[i];
        al[i] = b[i * 8];
    }
    if (s->dry) {                       /* nur die Laenge zaehlt             */
        memset(b, 0, 128);
        return 1;
    }
    b[0] = (short)(l * (int)scale);
    q = (int)(s->q * 2);
    a = (int)((s->q - 1) | 1);
    for (m = mask, i = 0; m; m >>= 1, i += 8)
        if (m & 1) {
            short *p = b + i, *e = p + 8;
            if (!i)
                p++;
            for (; p < e; p++)
                if (x = *p, x)
                    *p = (short)(x < 0 ? x * q - a : x * q + a);
        }
    idct(b, dst, pitch, mask, 0);
    return 1;
}

/* ---- Bewegung --------------------------------------------------------------- */
#define L(p) (*(const unsigned *)(p))
#define AVGR(a, b) (((a) | (b)) - ((((a) ^ (b)) & 0xFEFEFEFE) >> 1))
#define AVGN(a, b) (((a) & (b)) + ((((a) ^ (b)) & 0xFEFEFEFE) >> 1))
static void mc(unsigned char *d, const unsigned char *p, unsigned pitch, unsigned w,
               unsigned h, unsigned half, unsigned nornd)
{
    unsigned x, y, a, b, l, k, rnd;
    if (half < 3) {
        k = half == 0 ? 0 : half == 1 ? 1 : pitch;
        for (; h; h--, d += pitch, p += pitch) {
            if (!k)
                for (x = 0; x < w; x += 4)
                    *(unsigned *)(d + x) = L(p + x);
            else if (nornd)
                for (x = 0; x < w; x += 4) {
                    a = L(p + x);
                    b = L(p + x + k);
                    *(unsigned *)(d + x) = AVGN(a, b);
                }
            else
                for (x = 0; x < w; x += 4) {
                    a = L(p + x);
                    b = L(p + x + k);
                    *(unsigned *)(d + x) = AVGR(a, b);
                }
        }
        return;
    }
    rnd = nornd ? 0x01010101 : 0x02020202;
    for (x = 0; x < w; x += 4) {
        const unsigned char *q = p + x;
        unsigned char *o = d + x;
        a = L(q);
        b = L(q + 1);
        l = (a & 0x03030303) + (b & 0x03030303);
        k = ((a & 0xFCFCFCFC) >> 2) + ((b & 0xFCFCFCFC) >> 2);
        for (y = 0; y < h; y++, o += pitch) {
            unsigned l1, k1;
            q += pitch;
            a = L(q);
            b = L(q + 1);
            l1 = (a & 0x03030303) + (b & 0x03030303);
            k1 = ((a & 0xFCFCFCFC) >> 2) + ((b & 0xFCFCFCFC) >> 2);
            *(unsigned *)o = k + k1 + (((l + l1 + rnd) >> 2) & 0x0F0F0F0F);
            l = l1;
            k = k1;
        }
    }
}
/* Ebene i ab x, y (darf ausserhalb liegen: der Rand setzt sich fort) */
static void block(struct st *s, unsigned i, unsigned char *d, int x, int y, unsigned n, unsigned half)
{
    unsigned pitch = i ? s->mbw * 8 : s->mbw * 16;
    int w = (int)pitch, h = (int)(i ? s->mbh * 8 : s->mbh * 16), k, j, xx, yy, m = (int)n + 1;
    const unsigned char *p = s->old[i];
    if (x >= 0 && y >= 0 && x + (int)n + (int)(half & 1) <= w && y + (int)n + (int)(half >> 1) <= h) {
        mc(d, p + y * w + x, pitch, n, n, half, s->nornd);
        return;
    }
    for (k = 0; k < m; k++) {           /* mc braucht den Zeilenabstand des
                                           Ziels, daher ueber edge und zurueck */
        yy = y + k < 0 ? 0 : y + k >= h ? h - 1 : y + k;
        for (j = 0; j < m; j++) {
            xx = x + j < 0 ? 0 : x + j >= w ? w - 1 : x + j;
            s->edge[k * 24 + j] = p[yy * w + xx];
        }
    }
    mc(s->edge, s->edge, 24, n, n, half, s->nornd);     /* in Leserichtung   */
    for (k = 0; k < (int)n; k++, d += pitch)
        for (j = 0; j < (int)n; j += 4)
            *(unsigned *)(d + j) = L(s->edge + k * 24 + j);
}
static void motion(struct st *s, unsigned mx, unsigned my, int vx, int vy)
{
    unsigned p = s->mbw * 16, i, half = (vy & 1) << 1 | (vx & 1);
    block(s, 0, s->cur[0] + my * 16 * p + mx * 16, (int)mx * 16 + (vx >> 1), (int)my * 16 + (vy >> 1), 16, half);
    half = (vy & 3 ? 2 : 0) | (vx & 3 ? 1 : 0);
    for (i = 1; i < 3; i++)
        block(s, i, s->cur[i] + my * 4 * p + mx * 8, (int)mx * 8 + (vx >> 2), (int)my * 8 + (vy >> 2), 8, half);
}
INLINE int mid(int a, int b, int c)
{
    if (a > b) { int t = a; a = b; b = t; }
    return c < a ? a : c > b ? b : c;
}
INLINE int wrap(int v)
{
    return v <= -64 ? v + 64 : v >= 64 ? v - 64 : v;
}
static int mvd2(struct st *s, int pred)
{
    int v = sym(s, s->tmvd);
    if (v <= 0)
        return v < 0 ? 0x7FFF : pred;
    return wrap(pred + (bits(s, 1) ? -v : v));
}

/* ---- ein Bild ----------------------------------------------------------------- */
#define DW (MAXW * 2 + 2)
#define CW (MAXW + 2)
static void fill16(short *p, int v, unsigned n)
{
    while (n--)
        *p++ = (short)v;
}
static void newslice(struct st *s, unsigned my)
{
    fill16(s->dcy + my * 2 * DW, 1024, DW);
    fill16(s->dcc[0] + my * CW, 1024, CW);
    fill16(s->dcc[1] + my * CW, 1024, CW);
    memset(s->aty, 0, sizeof(s->aty));
    memset(s->atc, 0, sizeof(s->atc));
    memset(s->adirty, 0, sizeof(s->adirty));
}
/* Kopf lesen: 0 = unbrauchbar */
static int header(struct st *s)
{
    unsigned c;
    c = bits(s, 2);
    s->q = bits(s, 5);
    if (c > 1 || !s->q)
        return 0;
    s->key = !c;
    s->rl = s->rlc = 2;
    s->dct = s->mvt = 0;
    if (s->key) {
        c = bits(s, 5);
        if (c < 0x17)
            return 0;
        s->slice = s->mbh / (c - 0x16);
        if (!s->slice)
            return 0;
        if (s->ver == 3) {
            s->rlc = bit012(s);
            s->rl = bit012(s);
            s->dct = bits(s, 1);
        }
        s->nornd = 1;
    } else {
        s->skipmb = bits(s, 1);
        if (s->ver == 3) {
            s->rl = s->rlc = bit012(s);
            s->dct = bits(s, 1);
            s->mvt = bits(s, 1);
        }
        s->nornd = s->flip ? s->nornd ^ 1 : 0;
    }
    if (s->ver == 3) {
        s->ys = yscale[s->q];
        s->cs = cscale[s->q];
    } else
        s->ys = s->cs = 8;
    return 1;
}
/* Makroblock: 0 = kaputt */
static int mblock(struct st *s, unsigned mx, unsigned my, int top)
{
    unsigned p = s->mbw * 16, cbp, isin = 1, i, acp, m, add;
    unsigned char *yd = s->cur[0] + my * 16 * p + mx * 16, *d;
    short *dy = s->dcy + (my * 2 + 1) * DW + mx * 2 + 1, *mv = s->mv[(my + 1) * CW + mx + 1];
    short *dc;
    int c, vx = 0, vy = 0;
    if (!s->key) {
        if (s->skipmb && bits(s, 1)) {
            isin = cbp = 0;
            goto inter;
        }
        if (s->ver == 3) {
            if (c = sym(s, s->tmbp), c < 0)
                return 0;
            isin = !(c & 0x40);
            cbp = c & 0x3F;
        } else {
            if (c = sym(s, s->tmb2), c < 0)
                return 0;
            isin = c >> 2;
            cbp = c & 3;
        }
        if (!isin) {
            if (s->ver == 2) {
                if (c = sym(s, s->tcbpy), c < 0)
                    return 0;
                cbp |= c << 2;
                if ((cbp & 3) != 3)
                    cbp ^= 0x3C;
            }
            if (top) {
                if (mx) {
                    vx = mv[-2];
                    vy = mv[-1];
                }
            } else {
                vx = mid(mv[-2], mv[-2 * CW], mv[-2 * CW + 2]);
                vy = mid(mv[-1], mv[-2 * CW + 1], mv[-2 * CW + 3]);
            }
            if (s->ver == 3) {
                if (c = sym(s, s->tmv[s->mvt]), c < 0)
                    return 0;
                if (!c) {
                    c = (int)bits(s, 6) << 8;
                    c |= (int)bits(s, 6);
                }
                vx = wrap(vx + (c >> 8) - 32);
                vy = wrap(vy + (c & 255) - 32);
            } else {
                vx = mvd2(s, vx);
                vy = mvd2(s, vy);
                if (vx == 0x7FFF || vy == 0x7FFF)
                    return 0;
            }
            goto inter;
        }
    } else if (s->ver == 3) {
        unsigned char *cb = s->cby + (my * 2 + 1) * DW + mx * 2 + 1, *q;
        if (c = sym(s, s->tmbi), c < 0)
            return 0;
        cbp = c & 3;
        for (i = 0; i < 4; i++) {
            q = cb + (i & 1) + (i >> 1) * DW;
            q[0] = (unsigned char)((c >> (5 - i) & 1) ^ (q[-1 - DW] == q[-DW] ? q[-1] : q[-DW]));
            cbp |= (unsigned)q[0] << (5 - i);
        }
    } else {
        if (c = sym(s, s->tic2), c < 0)
            return 0;
        cbp = c;
    }
    acp = bits(s, 1);
    if (s->ver == 2) {
        if (c = sym(s, s->tcbpy), c < 0)
            return 0;
        cbp |= c << 2;
    }
    mv[0] = mv[1] = 0;
    s->adirty[mx] = 1;
    s->ldirty = 1;
    for (i = 0; i < 4; i++)
        if (!intra(s, i, cbp >> (5 - i) & 1, acp, dy + (i & 1) + (i >> 1) * DW, DW, top && i < 2,
                   s->aty[mx * 2 + (i & 1)], s->aly[i >> 1], yd + (i & 1) * 8 + (i >> 1) * 8 * p, p))
            return 0;
    for (i = 0; i < 2; i++) {
        dc = s->dcc[i] + (my + 1) * CW + mx + 1;
        if (!intra(s, 4 + i, cbp >> (1 - i) & 1, acp, dc, CW, top, s->atc[i][mx], s->alc[i],
                   s->cur[1 + i] + my * 4 * p + mx * 8, p >> 1))
            return 0;
    }
    return 1;
inter:
    mv[0] = (short)vx;
    mv[1] = (short)vy;
    *(int *)dy = *(int *)(dy + DW) = 1024 << 16 | 1024;
    s->dcc[0][(my + 1) * CW + mx + 1] = s->dcc[1][(my + 1) * CW + mx + 1] = 1024;
    if (s->ldirty) {
        memset(s->aly, 0, sizeof(s->aly));
        memset(s->alc, 0, sizeof(s->alc));
        s->ldirty = 0;
    }
    if (s->adirty[mx]) {
        memset(s->aty[mx * 2], 0, 32);
        memset(s->atc[0][mx], 0, 16);
        memset(s->atc[1][mx], 0, 16);
        s->adirty[mx] = 0;
    }
    if (!s->dry)
        motion(s, mx, my, vx, vy);
    if (!cbp)
        return 1;
    add = (s->q - 1) | 1;
    for (i = 0; i < 6; i++) {
        if (!(cbp >> (5 - i) & 1))
            continue;
        m = coefs(s, 3 + s->rl, zigzag, -1, (int)(s->q * 2), (int)add, s->ver == 3);
        if (m & 0x100)
            return 0;
        d = i < 4 ? yd + (i & 1) * 8 + (i >> 1) * 8 * p : s->cur[i - 3] + my * 4 * p + mx * 8;
        if (s->dry)
            memset(s->b, 0, sizeof(s->b));
        else if (m)
            idct(s->b, d, i < 4 ? p : p >> 1, m, 1);
    }
    return 1;
}
/* Bild ab bp lesen, bis bend. Ergebnis: 0 gut, sonst kaputt ab diesem
   Makroblock + 1. probe: beim ersten Fehler aufhoeren */
static unsigned picture(struct st *s, int probe)
{
    unsigned mx, my, first = 0, y, i, n, p = s->mbw * 16;
    s->dry = probe;
    newslice(s, 0);
    for (my = 0; my < s->mbh; my++) {
        if (my && my % s->slice == 0) {
            first = my;
            newslice(s, my);
        }
        memset(s->aly, 0, sizeof(s->aly));
        memset(s->alc, 0, sizeof(s->alc));
        s->ldirty = 0;
        for (mx = 0; mx < s->mbw; mx++) {
            if (s->bp < s->bend && mblock(s, mx, my, my == first) && s->bp <= s->bend)
                continue;
            memset(s->b, 0, sizeof(s->b));
            n = my * s->mbw + mx + 1;
            if (probe)
                return n;
            /* Rest aus dem Bild davor */
            for (y = my * 16; y < s->mbh * 16; y++) {
                i = y < my * 16 + 16 ? mx * 16 : 0;
                memcpy(s->cur[0] + y * p + i, s->old[0] + y * p + i, p - i);
            }
            for (y = my * 8; y < s->mbh * 8; y++) {
                i = y < my * 8 + 8 ? mx * 8 : 0;
                memcpy(s->cur[1] + y * p / 2 + i, s->old[1] + y * p / 2 + i, p / 2 - i);
                memcpy(s->cur[2] + y * p / 2 + i, s->old[2] + y * p / 2 + i, p / 2 - i);
            }
            return n;
        }
    }
    if (s->key) {                       /* Zusatzkopf: Rate, Rundung         */
        n = s->bend - s->bp;
        i = s->ver == 3 ? 17 : 16;
        if (!probe && !s->pkt && !s->mlen && n >= i) {
            y = s->bp;
            s->mark = bits(s, 16) << (i - 16);
            if (i == 17)
                s->mark |= bits(s, 1);
            s->mlen = i;
            s->bp = y;
        }
        if (n >= i && (!s->pkt || n < i + 8)) {
            s->bp += 16;
            s->flip = i == 17 ? bits(s, 1) : 0;
        } else if (n < i)
            s->flip = 0;
    }
    return 0;
}
static void planes(struct st *s)
{
    unsigned i, n = s->mbw * s->mbh;
    for (i = 0; i < 2; i++) {
        unsigned char *f = s->frames + (i ? n * 384 : 0), **p = i == s->shown ? s->old : s->cur;
        p[0] = f;
        p[1] = f + n * 256;
        p[2] = f + n * 320;
    }
}
static int size(struct st *s, unsigned w, unsigned h)
{
    unsigned i, mw = (w + 15) >> 4, mh = (h + 15) >> 4;
    s->mbw = 0;
    if (!mw || !mh || mw > MAXW - 1 || mh > MAXH - 1 || mw * mh > MAXMB)
        return 0;
    s->w = w;
    s->h = h;
    s->mbw = mw;
    s->mbh = mh;
    s->slice = mh;
    s->ref = s->have = s->shown = 0;
    planes(s);
    /* Raender der Vorhersage: links und oben fest */
    fill16(s->dcy, 1024, sizeof(s->dcy) / 2);
    fill16(s->dcc[0], 1024, sizeof(s->dcc) / 2);
    memset(s->cby, 0, sizeof(s->cby));
    memset(s->mv, 0, sizeof(s->mv));
    for (i = 0; i < 2; i++) {
        memset(s->frames + i * mw * mh * 384, 0, mw * mh * 256);
        memset(s->frames + i * mw * mh * 384 + mw * mh * 256, 128, mw * mh * 128);
    }
    return 1;
}

/* ---- Eingabe -------------------------------------------------------------------- */
static void flush(struct st *s)
{
    s->len = s->pos = s->last = s->nunit = s->synced = s->ref = s->seen = s->over = 0;
    s->flip = s->nornd = 0;
}
static void feed(struct st *s, struct codec_vreq *q)
{
    unsigned n = q->inlen, i, k = s->pos;
    if (q->opt & (CP_START | CP_END))
        s->pkt = 1;
    if (k && n > ESLEN - s->len) {
        memmove(s->es, s->es + k, s->len - k);
        s->len -= k;
        s->pos = 0;
        s->seen -= s->seen > k ? k : s->seen;
        for (i = 0; i < s->nunit; i++)
            s->u[i].end -= s->u[i].end > k ? k : s->u[i].end;
    }
    if (n > ESLEN - s->len || s->nunit == NUNIT) {
        if (s->nunit || !s->pkt)
            return;                     /* erst dekodieren                   */
        s->len = s->pos;                /* ein Bild laenger als alles        */
        s->errors++;
    }
    q->used = n;
    if (!s->pkt && n && q->opt & CP_PTS) {      /* Strom: hier koennte es anfangen */
        s->u[s->nunit].end = s->len;
        s->u[s->nunit].flags = CP_PTS;
        s->u[s->nunit++].n = q->pts.lo;
        if (s->nunit == NUNIT) {
            memmove(s->u, s->u + 1, (NUNIT - 1) * sizeof(s->u[0]));
            s->nunit--;
        }
    }
    memcpy(s->es + s->len, q->in, n);
    s->len += n;
    memset(s->es + s->len, 0, CODEC_PAD);
    if (s->pkt && q->opt & CP_PTS)
        s->u[s->nunit].n = q->pts.lo;
    if (q->opt & CP_END) {
        s->u[s->nunit].end = s->len;
        s->u[s->nunit].flags = q->opt;
        n = s->u[s->nunit++].n;
        if (s->nunit < NUNIT)
            s->u[s->nunit].n = n + 1;
    }
    if (q->opt & CP_LAST)
        s->last = 1;
}

/* Strom: ist bei p ein I-Bild und dahinter eine Kette weiterer Bilder? Eins allein genuegt
   nicht, fast jeder Zufall laesst sich als ganzes Bild lesen. Hat der Strom
   Zeitstempel, muessen auch die Nummern passen. Teuer, nur bis das erste I-Bild
   gefunden ist */
#define CHAIN   10
static int probe(struct st *s, unsigned p)
{
    unsigned r = 1, i, j, c, base = 0, has = 0, at[CHAIN + 1], k = s->key, sl = s->slice, fl = s->flip, no = s->nornd;
    at[0] = p;
    for (i = 0; r && i < CHAIN && (!i || at[i] + 16 < s->len); i++) {
        s->bs = s->es + at[i];
        s->bp = 0;
        s->bend = (s->len - at[i]) * 8;
        r = header(s) && (i || s->key) && !picture(s, 1);
        at[i + 1] = at[i] + ((s->bp + 7) >> 3);
    }
    s->iend = at[1];
    for (j = 0; r && j + 1 < s->nunit; j++) {
        if (s->u[j].end <= p || s->u[j + 1].end > at[i])
            continue;
        for (c = 0; c <= i && (at[c] < s->u[j].end || at[c] >= s->u[j + 1].end); c++)
            ;
        r = c <= i && (!has || s->u[j].n - c == base);
        base = s->u[j].n - c;
        has = 1;
    }
    s->key = k;
    s->slice = sl;
    s->flip = fl;
    s->nornd = no;
    return r != 0;
}
static int maybe(const unsigned char *e)    /* 00 qqqqq 10111: q > 0, eine Scheibe */
{
    return !(e[0] & 0xC0) && e[0] >> 1 && ((e[0] & 1) << 4 | e[1] >> 4) == 0x17;
}
/* Nummer des I-Bilds bei p. Der Zeitstempel eines Stuecks gilt dem ersten Bild,
   das darin beginnt: beim naechsten Stueck mit Stempel also dem Bild danach */
static unsigned number(struct st *s, unsigned p, unsigned n)
{
    unsigned i;
    for (i = 0; i < s->nunit; i++) {
        if (s->u[i].end > p)
            return s->u[i].end <= s->iend && s->u[i].n ? s->u[i].n - 1 : n;
        n = s->u[i].n;
    }
    return n;
}
/* Naechstes I-Bild ab from, ~0 = keins (s->seen: bis dahin gesucht). Hinter jedem
   I-Bild steht der Zusatzkopf mit Bildrate und Bitrate, in einem Film immer
   derselbe: den suchen, dann davor den Anfang, von dem aus das Lesen genau dort
   endet */
static unsigned next_i(struct st *s, unsigned from)
{
    const unsigned char *e = s->es;
    unsigned i, o, x, p, v, a, m = s->mark, ln = s->mlen, mask = (1U << ln) - 1;
    unsigned k, sl, fl, no;
    for (i = from + 16; i + 4 < s->len; i++) {
        v = (unsigned)e[i] << 16 | (unsigned)e[i + 1] << 8 | e[i + 2];
        for (o = 0; o < 8; o++) {
            if ((v >> (24 - ln - o) & mask) != m)
                continue;
            x = i + (o + ln + 7) / 8;
            if (e[x] >> 6 > 1 || !(e[x] >> 1 & 31))
                continue;
            for (a = s->nunit; a && s->u[a - 1].end + 2 > i; a--)
                ;
            /* Ende im Stueck des Anfangs oder in einem spaeteren */
            if (a > 1 && s->u[a - 1].end + 0x1000 > i)
                a--;
            p = a ? s->u[a - 1].end : i > 0xC000 ? i - 0xC000 : 0;
            if (p < from)
                p = from;
            for (; p + 16 < i; p++) {
                if (!maybe(e + p))
                    continue;
                k = s->key, sl = s->slice, fl = s->flip, no = s->nornd;
                s->bs = e + p;
                s->bp = 0;
                s->bend = (x - p) * 8;
                v = header(s) && !picture(s, 1) && s->bp == (i - p) * 8 + o + ln;
                s->key = k, s->slice = sl, s->flip = fl, s->nornd = no;
                if (v) {
                    s->iend = s->seen = x;
                    return p;
                }
            }
            v = (unsigned)e[i] << 16 | (unsigned)e[i + 1] << 8 | e[i + 2];
        }
    }
    s->seen = i;
    return ~0U;
}
static int sync(struct st *s)
{
    static const unsigned short sz[][2] = {
        { 352, 288 }, { 320, 240 }, { 352, 240 }, { 640, 480 }, { 512, 384 }, { 480, 360 },
        { 400, 300 }, { 384, 288 }, { 640, 352 }, { 640, 272 }, { 576, 432 }, { 720, 576 },
        { 720, 480 }, { 480, 480 }, { 480, 576 }, { 352, 576 }, { 640, 360 }, { 576, 320 },
        { 512, 288 }, { 512, 272 }, { 320, 176 }, { 240, 180 }, { 192, 144 }, { 176, 144 },
        { 160, 120 }
    };
    unsigned p, i;
    const unsigned char *e = s->es;
    if (s->mlen) {
        p = next_i(s, s->pos);
        if (p == ~0U) {                 /* der Anfang kann schon da sein     */
            s->pos = s->len > s->pos + 0x10000 ? s->len - 0x10000 : s->pos;
            return 0;
        }
        s->pos = p;
        return 1;
    }
    for (p = s->pos; p + 16 < s->len; p++) {
        if (!maybe(e + p))
            continue;
        if (s->mbw) {
            if (!probe(s, p))
                continue;
        } else {
            for (i = 0; i < sizeof(sz) / sizeof(sz[0]); i++)
                if (size(s, sz[i][0], sz[i][1]) && probe(s, p))
                    break;
            if (i == sizeof(sz) / sizeof(sz[0])) {
                s->mbw = s->w = 0;
                if (p - s->pos > 4096)  /* hier ist nichts zu finden         */
                    break;
                continue;
            }
        }
        s->pos = p;
        return 1;
    }
    s->pos = p;
    return 0;
}
/* Bild want gesucht, bei n sind wir: liegt im Puffer noch ein I-Bild davor? */
static unsigned skip(struct st *s, unsigned n, unsigned want)
{
    unsigned p, k, i, from;
    if (!s->mlen || s->over || (s->seen + 0x8000 > s->len && !s->last) || s->seen + 16 > s->len)
        return n;
    /* was am Ende des Puffers noch fehlte, kann jetzt da sein */
    from = s->seen > s->pos + 0x10000 ? s->seen - 0x10000 : s->pos + 1;
    for (;; from = s->iend) {
        p = next_i(s, from);
        if (p == ~0U)
            break;
        k = number(s, p, ~0U);
        if (k > want) {
            s->over = 1;                /* dahinter sucht niemand mehr       */
            break;
        }
        if (k <= n)
            continue;
        n = k;
        s->pos = p;
        for (i = 0; i < s->nunit && s->u[i].end <= p; i++)
            s->u[i].flags = 0;
    }
    return n;
}

static unsigned decode(struct st *s, struct codec_vreq *q)
{
    unsigned end, n, i, bad, used;
    if (s->pkt) {
        if (!s->nunit)
            return s->last ? CR_END : CR_MORE;
        end = s->u[0].end;
        n = s->u[0].n;
        s->nunit--;
        memmove(s->u, s->u + 1, (s->nunit + (s->nunit < NUNIT - 1)) * sizeof(s->u[0]));
    } else {
        if (!s->last && s->len - s->pos < (q->opt & CV_CATCH ? FAR : LOOK))
            return CR_MORE;
        if (!s->synced) {
            if (!sync(s))
                return s->last ? CR_END : CR_MORE;
            s->synced = 1;
            s->next = number(s, s->pos, s->next);
            for (i = 0; i < s->nunit && s->u[i].end <= s->pos; i++)
                s->u[i].flags = 0;
        }
        if (s->pos + 2 >= s->len)
            return CR_END;
        end = s->len;
        n = s->next;
        for (i = 0; i < s->nunit && s->u[i].end <= s->pos; i++)
            ;
        if (i) {                        /* Zeit gilt nur fuer das erste Bild,
                                           das in dem Stueck beginnt         */
            if (s->u[i - 1].flags)
                n = s->u[i - 1].n;
            s->u[i - 1].flags = 0;
            if (--i) {
                s->nunit -= i;
                memmove(s->u, s->u + i, s->nunit * sizeof(s->u[0]));
            }
        }
        if (q->opt & CV_CATCH && n < q->pts.lo && s->pos + 2 < s->len)
            n = skip(s, n, q->pts.lo);
    }
    s->next = n + 1;
    if (!s->mbw) {
        s->pos = end;
        return CR_BAD;
    }
    s->bs = s->es + s->pos;
    s->bp = 0;
    s->bend = (end - s->pos) * 8;
    if (s->bend < 16 || !header(s)) {
        if (s->bend >= 16)
            s->errors++;
        s->pos = s->pkt ? end : s->pos + 1;
        s->synced = 0;
        return CR_OK;
    }
    if (!s->key && s->pkt && (!s->ref || q->opt & CV_SKIPREF)) {
        s->ref = 0;                     /* erst wieder ab einem I-Bild       */
        s->pos = end;
        return CR_OK;
    }
    bad = picture(s, 0);
    used = (s->bp + 7) >> 3;
    if (bad)
        s->errors++;
    if (s->pkt)
        s->pos = end;
    else if (bad) {
        s->pos++;
        s->synced = 0;
        s->ref = 0;
        return CR_OK;
    } else
        s->pos += used;
    s->shown ^= 1;
    planes(s);
    s->ref = 1;
    if (q->opt & CV_CATCH && (int)(n - q->pts.lo) < 0)
        return CR_OK;
    s->outn = n;
    s->outt = s->key ? CVT_I : CVT_P;
    s->have = 1;
    s->serial++;
    q->made = 1;
    return CR_OK;
}

static void result(struct st *s, struct codec_vreq *q)
{
    q->errors = s->errors;
    q->width = s->w;
    q->height = s->h;
    q->anum = q->aden = 1;
    q->serial = s->serial;
    q->tcode = q->tcflags = 0;
    q->plane[0] = 0;
    if (!s->have)
        return;
    q->type = s->outt;
    q->pts.lo = s->outn;
    q->pts.hi = 0;
    q->plane[0] = s->old[0];
    q->plane[1] = s->old[1];
    q->plane[2] = s->old[2];
    q->plane[3] = 0;
    q->pitch[0] = s->mbw * 16;
    q->pitch[1] = q->pitch[2] = s->mbw * 8;
    q->pitch[3] = 0;
    q->layout = CVL_420;
    q->depth = 8;
    q->matrix = 1;
    q->range = 0;
}

unsigned codec_main(struct codec_vreq *q)
{
    struct st *s = (struct st *)q->work;
    struct cod_t64 want = q->pts;
    unsigned rc = CR_OK;
    if (q->size < sizeof(struct codec_vreq))
        return CR_BAD;
    q->made = q->used = 0;
    switch (q->fn) {
    case CX_VOPEN:
        memset(s, 0, sizeof(*s) - sizeof(s->frames) - sizeof(s->es) - sizeof(s->align2));
        s->ver = q->format == CODEC_ID('m','p','4','2') ? 2 : 3;
        tables(s);
        if (q->width && !size(s, q->width, q->height))
            return CR_BAD;
        flush(s);
        break;
    case CX_VFEED:
        feed(s, q);
        return CR_OK;
    case CX_VDECODE:
        if (q->opt & CV_CATCH && q->pts.hi & 0x80000000UL)
            q->pts.lo = 0;
        rc = decode(s, q);
        break;
    case CX_VFLUSH:
        flush(s);
        break;
    case CX_VDRAW:
        result(s, q);
        return s->have ? vo_draw(&s->vo, q) : CR_BAD;
    default:
        return CR_BAD;
    }
    result(s, q);
    if (!q->made)
        q->pts = want;
    return rc;
}
