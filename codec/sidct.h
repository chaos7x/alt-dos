/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * sidct.h - Zeilen der IDCT "simple_idct" (Rechenweg aus FFmpeg 8.0,
 * simple_idct_template.c, Copyright (c) 2001 Michael Niedermayer
 * <michaelni@gmx.at>), dazu die Bausteine aus bldmmx.asm. Die Spalten rechnet
 * msmpeg4.c in C oder mm_col mit MMX, beide gleich.
 */
#ifndef INLINE
#ifdef __WATCOMC__
#define INLINE static
#else
#define INLINE static inline
#endif
#endif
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
#ifdef VO_MMX
void mm_put(int *s, unsigned char *p, int dw, int set);
void mm_mc(const unsigned char *s, unsigned char *d, int dw, int bs, int how);
void mm_col(const short *b, int *t, int all);
#ifdef __WATCOMC__
#pragma aux mm_put "*" __parm __caller [] __modify [__eax __ecx __edx __8087];
#pragma aux mm_mc "*" __parm __caller [] __modify [__eax __ecx __edx __8087];
#pragma aux mm_col "*" __parm __caller [] __modify [__eax __ecx __edx __8087];
#endif
/* b leeren, Ergebnis ins Bild */
static void mm_idct(short *b, int *t, unsigned char *dst, unsigned p, unsigned mask, int set)
{
    rows(b, mask);
    mm_col(b, t, mask & 0xF0);
    memset(b, 0, 128);
    mm_put(t, dst, p, set);
}
#endif
