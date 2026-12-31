/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * vidout.h - ein dekodiertes Bild fuer CX_VDRAW umrechnen: Y, Cb, Cr mit
 * 8 Bit nach Farbwuerfel, 15, 16, 24 oder 32 Bit, auf jede Groesse (naechster
 * Punkt). Gemeinsam fuer alle Bilddekoder; Tabellen liegen im Arbeitsspeicher
 * des Rufers.
 */
#ifndef VIDOUT_H
#define VIDOUT_H
#include "muldiv.h"

#define VO_MAXW 2048
struct vidout {
    unsigned fmt, matrix, range;        /* dafuer gelten die Tabellen        */
    unsigned mw, sw;                    /* und dafuer map                    */
    short ry[256], rv[256], gu[256], gv[256], bu[256];
    unsigned r[1024], g[1024], b[1024]; /* Wert + 384 -> Farbe               */
    unsigned short map[VO_MAXW];
};

static void vo_tables(struct vidout *o, const struct codec_vreq *q)
{
    /* Festkomma 16 Bit: Y, V->R, U->G, V->G, U->B; BT.601/709, 16..235/0..255 */
    static const int co[5][5] = {
        { 76309, 104597, 25675, 53279, 132201 }, { 65536, 91881, 22554, 46802, 116130 },
        { 76309, 117489, 13975, 34925, 138438 }, { 65536, 103206, 12276, 30679, 121609 },
        { 65536, 131072, 32768, 65536, 131072 }         /* Cinepak           */
    };
    const int *c = co[q->matrix == 3 ? 4 : (q->matrix == 2) * 2 + (q->range == 1)];
    int i, v, f = (int)q->dfmt, y0 = q->range == 1 ? 0 : 16;
    o->fmt = q->dfmt;
    o->matrix = q->matrix;
    o->range = q->range;
    for (i = 0; i < 256; i++) {
        o->ry[i] = (short)(((i - y0) * c[0] + 32768) >> 16);
        o->rv[i] = (short)(((i - 128) * c[1] + 32768) >> 16);
        o->gu[i] = (short)(q->matrix == 3 ? (i - 128) / 2 : ((i - 128) * c[2] + 32768) >> 16);
        o->gv[i] = (short)(((i - 128) * c[3] + 32768) >> 16);
        o->bu[i] = (short)(((i - 128) * c[4] + 32768) >> 16);
    }
    for (i = 0; i < 1024; i++) {
        v = i < 384 ? 0 : i > 639 ? 255 : i - 384;
        if (f == CVF_PAL) {             /* Rasterwert 0..50 kommt dazu       */
            v = i < 384 ? 0 : i > 384 + 255 ? 5 : (i - 384) / 51;
            o->r[i] = v * 36;
            o->g[i] = v * 6;
            o->b[i] = v;
        } else if (f == CVF_555 || f == CVF_565) {
            o->r[i] = (v >> 3) << (f == CVF_555 ? 10 : 11);
            o->g[i] = f == CVF_555 ? (v >> 3) << 5 : (v >> 2) << 5;
            o->b[i] = v >> 3;
        } else {
            o->r[i] = v << 16;
            o->g[i] = v << 8;
            o->b[i] = v;
        }
    }
}

#define VO_LOOP(PUT)                                                        \
    for (x = 0; x < w; x++) {                                               \
        k = m[x];                                                           \
        if ((k >> cs) != last) {                                            \
            last = k >> cs;                                                 \
            r = o->r + 384 + o->rv[cr[last]];                               \
            g = o->g + 384 - o->gu[cb[last]] - o->gv[cr[last]];             \
            b = o->b + 384 + o->bu[cb[last]];                               \
        }                                                                   \
        l = o->ry[y[k]];                                                    \
        PUT                                                                 \
    }

/* Raster 4x4, 0..50 */
static const unsigned char vo_dit[4][4] = {
    { 1, 26, 7, 32 }, { 39, 13, 45, 20 }, { 10, 35, 4, 29 }, { 48, 23, 42, 16 }
};
static void vo_line(struct vidout *o, unsigned char *d, const unsigned char *y,
                    const unsigned char *cb, const unsigned char *cr,
                    unsigned w, unsigned cs, unsigned row)
{
    const unsigned *r = o->r, *g = o->g, *b = o->b;
    const unsigned short *m = o->map;
    const unsigned char *t = vo_dit[row & 3];
    unsigned x, k, last = ~0u;
    int l;
    switch (o->fmt) {
    case CVF_PAL:
        VO_LOOP(l += t[x & 3]; d[x] = (unsigned char)(r[l] + g[l] + b[l]);)
        break;
    case CVF_555:
    case CVF_565:
        VO_LOOP(((unsigned short *)d)[x] = (unsigned short)(r[l] | g[l] | b[l]);)
        break;
    case CVF_24:
        VO_LOOP(k = r[l] | g[l] | b[l]; d[0] = (unsigned char)k;
                d[1] = (unsigned char)(k >> 8); d[2] = (unsigned char)(k >> 16); d += 3;)
        break;
    default:
        VO_LOOP(((unsigned *)d)[x] = r[l] | g[l] | b[l];)
    }
}

/* Zielformat pruefen, Tabellen nachfuehren: 0 = geht nicht */
static int vo_prep(struct vidout *o, const struct codec_vreq *q)
{
    unsigned bpp, i;
    switch (q->dfmt) {
    case CVF_PAL: bpp = 1; break;
    case CVF_555:
    case CVF_565: bpp = 2; break;
    case CVF_24:  bpp = 3; break;
    case CVF_32:  bpp = 4; break;
    default:      return 0;
    }
    if (!q->plane[0] || !q->dw || q->dw > VO_MAXW || !q->dh || q->dh > 0x8000 ||
        q->dpitch < q->dw * bpp || q->dpitch > 0x10000 || q->y0 > q->dh ||
        q->rows > q->dh - q->y0 || q->rows > q->outlen / q->dpitch)
        return 0;
    if (o->fmt != q->dfmt || o->matrix != q->matrix || o->range != q->range)
        vo_tables(o, q);
    if (o->mw != q->dw || o->sw != q->width) {
        o->mw = q->dw;
        o->sw = q->width;
        for (i = 0; i < q->dw; i++)
            o->map[i] = (unsigned short)(i * q->width / q->dw);
    }
    return 1;
}

/* Auftrag CX_VDRAW ausfuehren; plane, pitch, width, height, layout, matrix und
   range setzt der Dekoder vorher ein. CR_BAD = geht nicht */
static unsigned vo_draw(struct vidout *o, struct codec_vreq *q)
{
    unsigned i, y, cy, cs = q->layout != CVL_444, cv = q->layout == CVL_420;
    unsigned char *d = q->out;
    if (q->depth != 8 || q->layout < CVL_420 || q->layout > CVL_444 || !vo_prep(o, q))
        return CR_BAD;
    for (i = q->y0; i < q->y0 + q->rows; i++, d += q->dpitch) {
        y = q->dh == q->height ? i : i * q->height / q->dh;
        cy = cv ? y >> 1 : y;
        vo_line(o, d, q->plane[0] + y * q->pitch[0], q->plane[1] + cy * q->pitch[1],
                q->plane[2] + cy * q->pitch[2], q->dw, cs, i);
    }
    return CR_OK;
}

#ifdef VO_RGB
/* dasselbe fuer CVL_RGB: depth 8 (Farbtabelle pal, 0rgb), 16 (555), 24, 32. Der
   Zeilenabstand darf negativ sein (Bild beginnt unten) */
#define VO_GET(GET)                                                         \
    for (x = 0; x < q->dw; x++) {                                           \
        k = m[x];                                                           \
        c = GET;                                                            \
        switch (q->dfmt) {                                                  \
        case CVF_PAL:                                                       \
            k = 384 + t[x & 3];                                             \
            d[x] = (unsigned char)(o->r[k + (c >> 16)] + o->g[k + (c >> 8 & 255)] + \
                                   o->b[k + (c & 255)]);                    \
            break;                                                          \
        case CVF_555:                                                       \
            ((unsigned short *)d)[x] = (unsigned short)(c >> 9 & 0x7C00 | c >> 6 & 0x3E0 | \
                                                        c >> 3 & 31);       \
            break;                                                          \
        case CVF_565:                                                       \
            ((unsigned short *)d)[x] = (unsigned short)(c >> 8 & 0xF800 | c >> 5 & 0x7E0 | \
                                                        c >> 3 & 31);       \
            break;                                                          \
        case CVF_24:                                                        \
            d[x * 3] = (unsigned char)c;                                    \
            d[x * 3 + 1] = (unsigned char)(c >> 8);                         \
            d[x * 3 + 2] = (unsigned char)(c >> 16);                        \
            break;                                                          \
        default:                                                            \
            ((unsigned *)d)[x] = c;                                         \
        }                                                                   \
    }
static unsigned vo_rgb(struct vidout *o, struct codec_vreq *q, const unsigned *pal)
{
    unsigned i, x, k, c;
    unsigned char *d = q->out;
    const unsigned char *s, *t;
    const unsigned short *m = o->map;
    if (q->layout != CVL_RGB || !vo_prep(o, q))
        return CR_BAD;
    for (i = q->y0; i < q->y0 + q->rows; i++, d += q->dpitch) {
        t = vo_dit[i & 3];
        s = q->plane[0] + (int)(q->dh == q->height ? i : i * q->height / q->dh) * (int)q->pitch[0];
        switch (q->depth) {
        case 8:
            VO_GET(pal[s[k]])
            break;
        case 16:
            VO_GET((k = ((const unsigned short *)s)[k],
                    (k & 0x7C00) << 9 | (k & 0x7000) << 4 | (k & 0x3E0) << 6 | (k & 0x380) << 1 |
                    (k & 31) << 3 | (k & 31) >> 2))
            break;
        case 24:
            VO_GET((k *= 3, s[k] | (unsigned)s[k + 1] << 8 | (unsigned)s[k + 2] << 16))
            break;
        case 32:
            VO_GET(((const unsigned *)s)[k] & 0xFFFFFF)
            break;
        default:
            return CR_BAD;
        }
    }
    return CR_OK;
}
#endif
#endif
