/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hevcsse.c - Bewegungsausgleich, IDCT und Kantenfilter von HEVC mit SSE4.1
 * (docs/CODEC-AVV.md "Tempo"). FFmpeg hat diese Kerne nur fuer 64 Bit; auf 32 Bit
 * rechnete der C-Code jeden Punkt einzeln. Ergebnis Bit fuer Bit wie dort.
 * build-avv.sh bindet die Datei vor ff_hevc_dsp_init ein (ld --wrap).
 *
 * Jede Zeile entsteht in zwei Schritten: erst die Vorhersage mit 14 Bit (row),
 * dann die Ausgabe (fin_*) - so genuegt je Filter eine Fassung.
 */
#include <stdint.h>
#include <stddef.h>
#include <smmintrin.h>
#include "libavutil/cpu.h"
#include "libavcodec/hevc/dsp.h"
#include "libavcodec/hevc/pred.h"

#define ALW static inline __attribute__((always_inline))
#define LU(p)    _mm_loadu_si128((const __m128i *)(p))
#define SU(p, v) _mm_storeu_si128((__m128i *)(p), v)
#define MPB 64
#define ALIGN __attribute__((force_align_arg_pointer))

extern const int8_t ff_hevc_epel_filters[8][4];
extern const int8_t ff_hevc_qpel_filters[4][16];

struct flt { __m128i b[4], w[4]; };      /* Paare als Byte bzw. Worte         */

ALW void setflt(struct flt *f, const int8_t *c, int taps)
{
    int i;
    for (i = 0; i < taps / 2; i++) {
        f->b[i] = _mm_set1_epi16((int16_t)((uint8_t)c[2 * i] | (uint8_t)c[2 * i + 1] << 8));
        f->w[i] = _mm_set1_epi32((int)((uint16_t)c[2 * i] | (unsigned)(uint16_t)c[2 * i + 1] << 16));
    }
}
/* 8 Werte: Summe ueber taps Zeilen bzw. Spalten im Abstand st (in Werten) */
ALW __m128i sum8b(const uint8_t *s, ptrdiff_t st, const struct flt *f, int taps)
{
    __m128i r = _mm_setzero_si128();
    int i;
    for (i = 0; i < taps / 2; i++, s += 2 * st)
        r = _mm_add_epi16(r, _mm_maddubs_epi16(_mm_unpacklo_epi8(
                _mm_loadl_epi64((const __m128i *)s), _mm_loadl_epi64((const __m128i *)(s + st))), f->b[i]));
    return r;
}
ALW __m128i sum16(const int16_t *s, ptrdiff_t st, const struct flt *f, int taps, int shift)
{
    __m128i a = _mm_setzero_si128(), b = a, x, y;
    int i;
    for (i = 0; i < taps / 2; i++, s += 2 * st) {
        x = LU(s);
        y = LU(s + st);
        a = _mm_add_epi32(a, _mm_madd_epi16(_mm_unpacklo_epi16(x, y), f->w[i]));
        b = _mm_add_epi32(b, _mm_madd_epi16(_mm_unpackhi_epi16(x, y), f->w[i]));
    }
    return _mm_packs_epi32(_mm_srai_epi32(a, shift), _mm_srai_epi32(b, shift));
}
ALW __m128i hor8(const uint8_t *s, const struct flt *f, int taps)
{
    static const uint8_t sh[4][16] __attribute__((aligned(16))) = {
        { 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8 },
        { 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10 },
        { 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12 },
        { 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14 } };
    __m128i v = LU(s), r;
    int i;
    r = _mm_maddubs_epi16(_mm_shuffle_epi8(v, *(const __m128i *)sh[0]), f->b[0]);
    for (i = 1; i < taps / 2; i++)
        r = _mm_add_epi16(r, _mm_maddubs_epi16(_mm_shuffle_epi8(v, *(const __m128i *)sh[i]), f->b[i]));
    return r;
}

/* Eine Zeile Vorhersage nach o; s zeigt auf den ersten Punkt, st in Byte */
enum { PEL, HOR, VER };
ALW void row(int16_t *o, const uint8_t *s, ptrdiff_t st, int w, int kind, const struct flt *f,
             int taps, int bd)
{
    int x, pre = taps / 2 - 1;
    for (x = 0; x < w; x += 8) {
        __m128i v;
        if (bd == 8) {
            if (kind == PEL)
                v = _mm_slli_epi16(_mm_cvtepu8_epi16(_mm_loadl_epi64((const __m128i *)(s + x))), 6);
            else if (kind == HOR)
                v = hor8(s + x - pre, f, taps);
            else
                v = sum8b(s + x - pre * st, st, f, taps);
        } else {
            const int16_t *p = (const int16_t *)s + x;
            if (kind == PEL)
                v = _mm_slli_epi16(LU(p), 14 - bd);
            else if (kind == HOR)
                v = sum16(p - pre, 1, f, taps, bd - 8);
            else
                v = sum16(p - pre * (st >> 1), st >> 1, f, taps, bd - 8);
        }
        SU(o + x, v);
    }
}

/* Ausgabe */
enum { PUT, UNI, UNIW, BI, BIW };
struct fin { __m128i off, sh, c0, c1, max; };
ALW void store(uint8_t *d, __m128i v, int n, int bd)
{
    if (bd == 8) {
        v = _mm_packus_epi16(v, v);
        if (n >= 8) {
            _mm_storel_epi64((__m128i *)d, v);
            return;
        }
        if (n & 4) {
            *(int *)d = _mm_cvtsi128_si32(v);
            v = _mm_srli_si128(v, 4);
            d += 4;
        }
        if (n & 2)
            *(short *)d = (short)_mm_cvtsi128_si32(v);
        return;
    }
    if (n >= 8) {
        SU(d, v);
        return;
    }
    if (n & 4) {
        _mm_storel_epi64((__m128i *)d, v);
        v = _mm_srli_si128(v, 8);
        d += 8;
    }
    if (n & 2)
        *(int *)d = _mm_cvtsi128_si32(v);
}
ALW void out(uint8_t *d, const int16_t *t, const int16_t *s2, int w, int how, const struct fin *f, int bd)
{
    int x;
    for (x = 0; x < w; x += 8) {
        __m128i v = LU(t + x), a, b;
        switch (how) {
        case UNI:
            v = _mm_sra_epi16(_mm_adds_epi16(v, f->off), f->sh);
            break;
        case BI:
            v = _mm_sra_epi16(_mm_adds_epi16(_mm_adds_epi16(v, LU(s2 + x)), f->off), f->sh);
            break;
        case UNIW:
            a = _mm_mullo_epi16(v, f->c0);
            b = _mm_mulhi_epi16(v, f->c0);
            v = _mm_packs_epi32(_mm_sra_epi32(_mm_add_epi32(_mm_unpacklo_epi16(a, b), f->off), f->sh),
                                _mm_sra_epi32(_mm_add_epi32(_mm_unpackhi_epi16(a, b), f->off), f->sh));
            v = _mm_adds_epi16(v, f->c1);
            break;
        default:
            a = LU(s2 + x);
            b = _mm_madd_epi16(_mm_unpackhi_epi16(v, a), f->c0);
            a = _mm_madd_epi16(_mm_unpacklo_epi16(v, a), f->c0);
            v = _mm_packs_epi32(_mm_sra_epi32(_mm_add_epi32(a, f->off), f->sh),
                                _mm_sra_epi32(_mm_add_epi32(b, f->off), f->sh));
        }
        if (bd > 8)
            v = _mm_min_epi16(_mm_max_epi16(v, _mm_setzero_si128()), f->max);
        store(d + (bd > 8 ? 2 * x : x), v, w - x, bd);
    }
}

/* ein ganzer Block: kind PEL/HOR/VER oder 3 = beide */
ALW void block(uint8_t *d, ptrdiff_t ds, int16_t *pd, const uint8_t *s, ptrdiff_t st, const int16_t *s2,
               int h, int w, const int8_t *hf, const int8_t *vf, int taps, int kind, int how,
               const struct fin *fi, int bd)
{
    int16_t t[(MPB + 8) * MPB] __attribute__((aligned(16)));
    struct flt f, g;
    int y, x, pre = taps / 2 - 1;
    if (kind & 1)
        setflt(&f, hf, taps);
    if (kind & 2)
        setflt(&g, vf, taps);
    if (kind == 3) {
        s -= pre * st;
        for (y = 0; y < h + taps - 1; y++, s += st)
            row(t + y * MPB, s, st, w, HOR, &f, taps, bd);
    }
    for (y = 0; y < h; y++, s += st, d += ds) {
        int16_t *o = how == PUT ? pd + y * MPB : t + (kind == 3 ? y * MPB : 0);
        if (kind == 3)
            /* Zeile y wird danach nicht mehr gebraucht */
            for (x = 0; x < w; x += 8)
                SU(o + x, sum16(t + y * MPB + x, MPB, &g, taps, 6));
        else
            row(o, s, st, w, kind, kind == HOR ? &f : &g, taps, bd);
        if (how != PUT)
            out(d, o, s2 + y * MPB, w, how, fi, bd);
    }
}
ALW void fin_init(struct fin *f, int how, int bd, int denom, int w0, int w1, int o0, int o1)
{
    int sh = 14 - bd;
    f->max = _mm_set1_epi16((short)((1 << bd) - 1));
    if (how == UNI || how == BI) {
        sh += how == BI;
        f->off = _mm_set1_epi16((short)(1 << (sh - 1)));
    } else if (how == UNIW) {
        sh += denom;
        f->off = _mm_set1_epi32(1 << (sh - 1));
        f->c0 = _mm_set1_epi16((short)w0);
        f->c1 = _mm_set1_epi16((short)(o0 * (1 << (bd - 8))));
    } else {
        sh += denom + 1;                /* log2Wd + 1                        */
        f->off = _mm_set1_epi32((o0 * (1 << (bd - 8)) + o1 * (1 << (bd - 8)) + 1) * (1 << (sh - 1)));
        f->c0 = _mm_set1_epi32((int)((uint16_t)w1 | (unsigned)(uint16_t)w0 << 16));
    }
    f->sh = _mm_cvtsi32_si128(sh);
}

#define FH(p, mx) ff_hevc_##p##_filters[mx]
#define MC(p, taps, n, kind, bd)                                                                    \
static ALIGN void n##_##bd(int16_t *d, const uint8_t *s, ptrdiff_t st, int h, intptr_t mx, intptr_t my, int w) \
{ block(0, 0, d, s, st, 0, h, w, FH(p, mx), FH(p, my), taps, kind, PUT, 0, bd); }                   \
static ALIGN void n##_uni_##bd(uint8_t *d, ptrdiff_t ds, const uint8_t *s, ptrdiff_t st, int h,     \
                               intptr_t mx, intptr_t my, int w)                                     \
{ struct fin f; fin_init(&f, UNI, bd, 0, 0, 0, 0, 0);                                               \
  block(d, ds, 0, s, st, 0, h, w, FH(p, mx), FH(p, my), taps, kind, UNI, &f, bd); }                 \
static ALIGN void n##_uniw_##bd(uint8_t *d, ptrdiff_t ds, const uint8_t *s, ptrdiff_t st, int h,    \
                                int denom, int wx, int ox, intptr_t mx, intptr_t my, int w)         \
{ struct fin f; fin_init(&f, UNIW, bd, denom, wx, 0, ox, 0);                                        \
  block(d, ds, 0, s, st, 0, h, w, FH(p, mx), FH(p, my), taps, kind, UNIW, &f, bd); }                \
static ALIGN void n##_bi_##bd(uint8_t *d, ptrdiff_t ds, const uint8_t *s, ptrdiff_t st,             \
                              const int16_t *s2, int h, intptr_t mx, intptr_t my, int w)            \
{ struct fin f; fin_init(&f, BI, bd, 0, 0, 0, 0, 0);                                                \
  block(d, ds, 0, s, st, s2, h, w, FH(p, mx), FH(p, my), taps, kind, BI, &f, bd); }                 \
static ALIGN void n##_biw_##bd(uint8_t *d, ptrdiff_t ds, const uint8_t *s, ptrdiff_t st,            \
                               const int16_t *s2, int h, int denom, int w0, int w1, int o0, int o1, \
                               intptr_t mx, intptr_t my, int w)                                     \
{ struct fin f; fin_init(&f, BIW, bd, denom, w0, w1, o0, o1);                                       \
  block(d, ds, 0, s, st, s2, h, w, FH(p, mx), FH(p, my), taps, kind, BIW, &f, bd); }

#define DEPTH(bd)                                                                                   \
MC(qpel, 8, pel, PEL, bd)                                                                           \
MC(qpel, 8, qh, 1, bd) MC(qpel, 8, qv, 2, bd) MC(qpel, 8, qhv, 3, bd)                               \
MC(epel, 4, eh, 1, bd) MC(epel, 4, ev, 2, bd) MC(epel, 4, ehv, 3, bd)                               \
static void mc_init_##bd(HEVCDSPContext *c)                                                         \
{                                                                                                   \
    int i;                                                                                          \
    for (i = 0; i < 10; i++) {                                                                      \
        SET(qpel, 0, 0, pel, bd) SET(qpel, 0, 1, qh, bd) SET(qpel, 1, 0, qv, bd) SET(qpel, 1, 1, qhv, bd) \
        SET(epel, 0, 0, pel, bd) SET(epel, 0, 1, eh, bd) SET(epel, 1, 0, ev, bd) SET(epel, 1, 1, ehv, bd) \
    }                                                                                               \
}
/* ganze Punkte ohne Gewicht sind nur eine Kopie: bleibt beim Vorbild (memcpy) */
#define SET(t, v, h, n, bd)                                                                         \
    c->put_hevc_##t[i][v][h] = n##_##bd;                                                            \
    if (v || h)                                                                                     \
        c->put_hevc_##t##_uni[i][v][h] = n##_uni_##bd;                                              \
    c->put_hevc_##t##_uni_w[i][v][h] = n##_uniw_##bd;                                               \
    c->put_hevc_##t##_bi[i][v][h] = n##_bi_##bd;                                                    \
    c->put_hevc_##t##_bi_w[i][v][h] = n##_biw_##bd;
DEPTH(8)
DEPTH(10)

/* ---- IDCT 16 und 32: je acht Spalten zugleich, Schmetterling mit PMADDWD ueber
   Paare von Zeilen. Der erste Durchgang legt gespiegelt ab, der zweite spiegelt
   zurueck. Nur die ersten lim Zeilen und cols Spalten sind besetzt */
static const int8_t tr[32][16] = {
    { 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64 },
    { 90, 90, 88, 85, 82, 78, 73, 67, 61, 54, 46, 38, 31, 22, 13, 4 },
    { 90, 87, 80, 70, 57, 43, 25, 9, -9, -25, -43, -57, -70, -80, -87, -90 },
    { 90, 82, 67, 46, 22, -4, -31, -54, -73, -85, -90, -88, -78, -61, -38, -13 },
    { 89, 75, 50, 18, -18, -50, -75, -89, -89, -75, -50, -18, 18, 50, 75, 89 },
    { 88, 67, 31, -13, -54, -82, -90, -78, -46, -4, 38, 73, 90, 85, 61, 22 },
    { 87, 57, 9, -43, -80, -90, -70, -25, 25, 70, 90, 80, 43, -9, -57, -87 },
    { 85, 46, -13, -67, -90, -73, -22, 38, 82, 88, 54, -4, -61, -90, -78, -31 },
    { 83, 36, -36, -83, -83, -36, 36, 83, 83, 36, -36, -83, -83, -36, 36, 83 },
    { 82, 22, -54, -90, -61, 13, 78, 85, 31, -46, -90, -67, 4, 73, 88, 38 },
    { 80, 9, -70, -87, -25, 57, 90, 43, -43, -90, -57, 25, 87, 70, -9, -80 },
    { 78, -4, -82, -73, 13, 85, 67, -22, -88, -61, 31, 90, 54, -38, -90, -46 },
    { 75, -18, -89, -50, 50, 89, 18, -75, -75, 18, 89, 50, -50, -89, -18, 75 },
    { 73, -31, -90, -22, 78, 67, -38, -90, -13, 82, 61, -46, -88, -4, 85, 54 },
    { 70, -43, -87, 9, 90, 25, -80, -57, 57, 80, -25, -90, -9, 87, 43, -70 },
    { 67, -54, -78, 38, 85, -22, -90, 4, 90, 13, -88, -31, 82, 46, -73, -61 },
    { 64, -64, -64, 64, 64, -64, -64, 64, 64, -64, -64, 64, 64, -64, -64, 64 },
    { 61, -73, -46, 82, 31, -88, -13, 90, -4, -90, 22, 85, -38, -78, 54, 67 },
    { 57, -80, -25, 90, -9, -87, 43, 70, -70, -43, 87, 9, -90, 25, 80, -57 },
    { 54, -85, -4, 88, -46, -61, 82, 13, -90, 38, 67, -78, -22, 90, -31, -73 },
    { 50, -89, 18, 75, -75, -18, 89, -50, -50, 89, -18, -75, 75, 18, -89, 50 },
    { 46, -90, 38, 54, -90, 31, 61, -88, 22, 67, -85, 13, 73, -82, 4, 78 },
    { 43, -90, 57, 25, -87, 70, 9, -80, 80, -9, -70, 87, -25, -57, 90, -43 },
    { 38, -88, 73, -4, -67, 90, -46, -31, 85, -78, 13, 61, -90, 54, 22, -82 },
    { 36, -83, 83, -36, -36, 83, -83, 36, 36, -83, 83, -36, -36, 83, -83, 36 },
    { 31, -78, 90, -61, 4, 54, -88, 82, -38, -22, 73, -90, 67, -13, -46, 85 },
    { 25, -70, 90, -80, 43, 9, -57, 87, -87, 57, -9, -43, 80, -90, 70, -25 },
    { 22, -61, 85, -90, 73, -38, -4, 46, -78, 90, -82, 54, -13, -31, 67, -88 },
    { 18, -50, 75, -89, 89, -75, 50, -18, -18, 50, -75, 89, -89, 75, -50, 18 },
    { 13, -38, 61, -78, 88, -90, 85, -73, 54, -31, 4, 22, -46, 67, -82, 90 },
    { 9, -25, 43, -57, 70, -80, 87, -90, 90, -87, 80, -70, 57, -43, 25, -9 },
    { 4, -13, 22, -31, 38, -46, 54, -61, 67, -73, 78, -82, 85, -88, 90, -90 } };
/* Koeffizienten der Paare (Zeile a, Zeile a + d), je Ausgang: [Stufe][Paar][Ausgang] */
static int16_t c32[8][16][2], c16[4][8][2], c8[2][4][2];
static void tr_init(void)
{
    int p, j;
    for (p = 0; p < 8; p++)
        for (j = 0; j < 16; j++)
            c32[p][j][0] = tr[4 * p + 1][j], c32[p][j][1] = tr[4 * p + 3][j];
    for (p = 0; p < 4; p++)
        for (j = 0; j < 8; j++)
            c16[p][j][0] = tr[8 * p + 2][j], c16[p][j][1] = tr[8 * p + 6][j];
    for (p = 0; p < 2; p++)
        for (j = 0; j < 4; j++)
            c8[p][j][0] = tr[16 * p + 4][j], c8[p][j][1] = tr[16 * p + 12][j];
}
#define C2(c) _mm_set1_epi32(*(const int *)(c))
/* np Paare von Zeilen: s0 + k * step und s0 + k * step + step / 2 */
ALW void odd(__m128i *ol, __m128i *oh, int nout, const int16_t *s, int st, int first, int step, int lim,
             const int16_t *c, int cw)
{
    __m128i l[8], h[8];
    int np = 0, k, j;
    for (k = first; k < lim; k += step, np++) {
        __m128i a = LU(s + k * st), b = LU(s + (k + step / 2) * st);
        l[np] = _mm_unpacklo_epi16(a, b);
        h[np] = _mm_unpackhi_epi16(a, b);
    }
    for (j = 0; j < nout; j++) {
        __m128i x = _mm_setzero_si128(), y = x, m;
        for (k = 0; k < np; k++) {
            m = C2(c + (k * cw + j) * 2);
            x = _mm_add_epi32(x, _mm_madd_epi16(l[k], m));
            y = _mm_add_epi32(y, _mm_madd_epi16(h[k], m));
        }
        ol[j] = x;
        oh[j] = y;
    }
}
ALW void t8x8(int16_t *d, int st, const __m128i *v)
{
    __m128i a[8], b[8];
    int i;
    for (i = 0; i < 4; i++) {
        a[2 * i] = _mm_unpacklo_epi16(v[2 * i], v[2 * i + 1]);
        a[2 * i + 1] = _mm_unpackhi_epi16(v[2 * i], v[2 * i + 1]);
    }
    for (i = 0; i < 2; i++) {
        b[4 * i] = _mm_unpacklo_epi32(a[4 * i], a[4 * i + 2]);
        b[4 * i + 1] = _mm_unpackhi_epi32(a[4 * i], a[4 * i + 2]);
        b[4 * i + 2] = _mm_unpacklo_epi32(a[4 * i + 1], a[4 * i + 3]);
        b[4 * i + 3] = _mm_unpackhi_epi32(a[4 * i + 1], a[4 * i + 3]);
    }
    for (i = 0; i < 4; i++) {
        SU(d + 2 * i * st, _mm_unpacklo_epi64(b[i], b[i + 4]));
        SU(d + (2 * i + 1) * st, _mm_unpackhi_epi64(b[i], b[i + 4]));
    }
}
ALW void pass(int16_t *d, const int16_t *s, int n, int lim, int cols, int shift)
{
    int g, i, j, f = n / 16;            /* Abstand der Zeilen im 32er-Plan: 32 / n */
    __m128i add = _mm_set1_epi32(1 << (shift - 1));
    for (g = 0; g < cols; g += 8, s += 8, d += 8 * n) {
        __m128i el[16], eh[16], ol[16], oh[16], v[32], a, b;
        /* gerade Zeilen 0, n/2 */
        {
            __m128i x = LU(s), y = LU(s + n / 2 * n), l = _mm_unpacklo_epi16(x, y), h = _mm_unpackhi_epi16(x, y),
                    p = _mm_set1_epi32(64 | 64 << 16), m = _mm_set1_epi32((int)(64u | (unsigned)(uint16_t)-64 << 16));
            el[0] = el[3] = _mm_madd_epi16(l, p);
            eh[0] = eh[3] = _mm_madd_epi16(h, p);
            el[1] = el[2] = _mm_madd_epi16(l, m);
            eh[1] = eh[2] = _mm_madd_epi16(h, m);
            x = LU(s + n / 4 * n);
            y = LU(s + 3 * n / 4 * n);
            l = _mm_unpacklo_epi16(x, y);
            h = _mm_unpackhi_epi16(x, y);
            p = _mm_set1_epi32(83 | 36 << 16);
            m = _mm_set1_epi32((int)(36u | (unsigned)(uint16_t)-83 << 16));
            ol[0] = _mm_madd_epi16(l, p);
            oh[0] = _mm_madd_epi16(h, p);
            ol[1] = _mm_madd_epi16(l, m);
            oh[1] = _mm_madd_epi16(h, m);
            el[3] = _mm_sub_epi32(el[3], ol[0]), eh[3] = _mm_sub_epi32(eh[3], oh[0]);
            el[2] = _mm_sub_epi32(el[2], ol[1]), eh[2] = _mm_sub_epi32(eh[2], oh[1]);
            el[0] = _mm_add_epi32(el[0], ol[0]), eh[0] = _mm_add_epi32(eh[0], oh[0]);
            el[1] = _mm_add_epi32(el[1], ol[1]), eh[1] = _mm_add_epi32(eh[1], oh[1]);
        }
#define MIX(k) for (i = 0; i < k; i++) {                                                            \
            el[2 * k - 1 - i] = _mm_sub_epi32(el[i], ol[i]), eh[2 * k - 1 - i] = _mm_sub_epi32(eh[i], oh[i]); \
            el[i] = _mm_add_epi32(el[i], ol[i]), eh[i] = _mm_add_epi32(eh[i], oh[i]); }
        odd(ol, oh, 4, s, n, 2 * f, 8 * f, lim, c8[0][0], 4);
        MIX(4)
        if (n == 32) {
            odd(ol, oh, 8, s, n, 2, 8, lim, c16[0][0], 8);
            MIX(8)
            odd(ol, oh, 16, s, n, 1, 4, lim, c32[0][0], 16);
        } else
            odd(ol, oh, 8, s, n, 1, 4, lim, c16[0][0], 8);
        for (i = 0; i < n / 2; i++) {
            a = _mm_add_epi32(el[i], add);
            b = _mm_add_epi32(eh[i], add);
            v[i] = _mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(a, ol[i]), shift),
                                   _mm_srai_epi32(_mm_add_epi32(b, oh[i]), shift));
            v[n - 1 - i] = _mm_packs_epi32(_mm_srai_epi32(_mm_sub_epi32(a, ol[i]), shift),
                                           _mm_srai_epi32(_mm_sub_epi32(b, oh[i]), shift));
        }
        for (j = 0; j < n; j += 8)      /* Zeile j, Spalte g -> Zeile g, Spalte j */
            t8x8(d + j, n, v + j);
    }
}
#define IDCT(n, bd)                                                                                 \
static ALIGN void idct##n##_##bd(int16_t *c, int col_limit)                                         \
{                                                                                                   \
    int16_t t[n * n] __attribute__((aligned(16)));                                                  \
    int cols = col_limit < n ? col_limit : n, rows = col_limit + 4 < n ? col_limit + 4 : n;         \
    pass(t, c, n, rows, cols, 7);                                                                   \
    for (rows = (cols + 7) & ~7; rows < n; rows++)                                                  \
        __builtin_memset(t + rows * n, 0, 2 * n);                                                   \
    pass(c, t, n, cols, n, 20 - bd);                                                                \
}
IDCT(16, 8) IDCT(32, 8) IDCT(16, 10) IDCT(32, 10)

/* derselbe C-Code von FFmpeg, vom Uebersetzer fuer SSE4.1 gebaut (build-avv.sh) */
void hevc_dsp_auto(HEVCDSPContext *c, int bd);
void hevc_pred_auto(HEVCPredContext *c, int bd);
void __real_ff_hevc_dsp_init(HEVCDSPContext *c, int bd);
void __real_ff_hevc_pred_init(HEVCPredContext *c, int bd);

void __wrap_ff_hevc_dsp_init(HEVCDSPContext *c, int bd)
{
    HEVCDSPContext a;
    __real_ff_hevc_dsp_init(c, bd);
    if (!(av_get_cpu_flags() & AV_CPU_FLAG_SSE4))
        return;
    hevc_dsp_auto(&a, bd);
    c->transform_4x4_luma = a.transform_4x4_luma;
    c->dequant = a.dequant;
    c->transform_rdpcm = a.transform_rdpcm;
    c->hevc_h_loop_filter_luma = a.hevc_h_loop_filter_luma;
    c->hevc_v_loop_filter_luma = a.hevc_v_loop_filter_luma;
    tr_init();
    if (bd == 8) {
        mc_init_8(c);
        c->idct[2] = idct16_8;
        c->idct[3] = idct32_8;
    } else if (bd == 10) {
        mc_init_10(c);
        c->idct[2] = idct16_10;
        c->idct[3] = idct32_10;
    }
}
void __wrap_ff_hevc_pred_init(HEVCPredContext *c, int bd)
{
    if (av_get_cpu_flags() & AV_CPU_FLAG_SSE4)
        hevc_pred_auto(c, bd);
    else
        __real_ff_hevc_pred_init(c, bd);
}
