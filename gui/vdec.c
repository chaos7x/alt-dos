/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Bilddekoder fuer Video: RLE8, MS Video 1 (8/16 Bit),
 * Cinepak (docs/MULTIMEDIA.md Stufe 4 und 7). Eigener Code, bis 6.7 in
 * avi.c. Benutzer: MCI avivideo (avi.c) und die Dekompressoren IC* samt
 * DrawDib von MSVIDEO (msvideo.c). Jeder hat seine eigene struct vdec, es
 * gibt keinen gemeinsamen Zustand.
 */
#ifdef FAPI32
#include "vdec32.h"                     /* 7.x: kernel7/gui/ (avi.c)    */
#else
#include "gui.h"
#endif
#include "vdec.h"

#define CCN       1024                  /* Farbspeicher c555               */
#define CV_ENT    (4 * V->px)           /* Eintrag: 4 Punkte             */
#define CV_BOOK   (256u * CV_ENT)       /* ein Codebuch                  */
#define RBMAX     0xFF00u               /* ein Band hoechstens           */

static DWORD rd32(const BYTE FAR *p) { return *(const DWORD FAR *)p; }
static int lc4(BYTE c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int fcc_is(DWORD f, const char __far *s)    /* ohne Gross/klein */
{
    WORD i;
    for (i = 0; i < 4; i++, f >>= 8)
        if (lc4((BYTE)f) != lc4((BYTE)s[i]))
            return 0;
    return 1;
}

static const char __far k_cram[] = "cram";
static const char __far k_msvc[] = "msvc";
static const char __far k_wham[] = "wham";
static const char __far k_mrle[] = "mrle";
static const char __far k_cvid[] = "cvid";
WORD vd_codec(const BYTE FAR *b)
{
    DWORD comp = rd32(b + 16);
    WORD bpp = *(const WORD FAR *)(b + 14);
    if (comp == 0 && bpp == 8) return CO_RAW8;
    if (comp == 0 && bpp == 24) return CO_RAW24;
    if ((comp == 1 || fcc_is(comp, k_mrle)) && bpp == 8) return CO_RLE8;
    if (fcc_is(comp, k_cram) || fcc_is(comp, k_msvc) || fcc_is(comp, k_wham))
        return bpp == 8 ? CO_CRAM8 : bpp == 16 ? CO_CRAM16 : 0;
    if (fcc_is(comp, k_cvid))
        return bpp == 8 ? CO_CVID8 : bpp == 24 || bpp == 32 || bpp == 16 ? CO_CVID : 0;
    return 0;
}


/* ---- Punktwerte -------------------------------------------------------- */
/* 8 Bit fuer IC*: naechste Farbe der Tabelle V->pal (B-G-R), gemerkt je
   Farbe mit 4 Bit je Anteil (ntab: Wert + 1) */
#define NTN 4096
static BYTE near8(struct vdec FAR *V, const BYTE FAR *c)
{
    WORD k = ((WORD)(c[2] >> 4) << 8) | (c[1] & 0xF0) | (c[0] >> 4);
    WORD FAR *t = (WORD FAR *)MKFP(V->ntab, 0) + k;
    if (!*t) {
        const BYTE FAR *p = V->pal;
        WORD i, best = 0;
        DWORD bd = 0xFFFFFFFFUL;
        short r = (c[2] & 0xF0) | 8, g = (c[1] & 0xF0) | 8, b = (c[0] & 0xF0) | 8;
        for (i = 0; i < 256; i++, p += 3) {
            short dr = (short)p[2] - r, dg = (short)p[1] - g, db = (short)p[0] - b;
            DWORD d = (DWORD)(WORD)(dr * dr) + (WORD)(dg * dg) + (WORD)(db * db);
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
        *t = best + 1;
    }
    return (BYTE)(*t - 1);
}
static void vpx(struct vdec FAR *V, const BYTE FAR *bgr, BYTE FAR *o, WORD n)
{
    switch (V->out) {
    case VO_DEV:
        gdi_vpx(bgr, o, n);
        break;
    case VO_PAL8:
        for (; n; n--, bgr += 3)
            *o++ = near8(V, bgr);
        break;
    case VO_555:
        for (; n; n--, bgr += 3, o += 2)
            *(WORD FAR *)o = ((WORD)(bgr[2] >> 3) << 10) | ((WORD)(bgr[1] >> 3) << 5) | (bgr[0] >> 3);
        break;
    default:                            /* VO_32: B-G-R-0                 */
        for (; n; n--, bgr += 3, o += 4) {
            *(WORD FAR *)o = *(const WORD FAR *)bgr;
            ((WORD FAR *)o)[1] = bgr[2];
        }
    }
}
/* Punktwerte fuer IC* waehlen; pal (B-G-R-0, 256 Eintraege) nur bei VO_PAL8 */
int vd_icfmt(struct vdec FAR *V, BYTE out, const BYTE FAR *pal)
{
    WORD i;
    V->out = out;
    V->px = out == VO_PAL8 ? 1 : out == VO_555 ? 2 : 4;
    if (out != VO_PAL8)
        return 1;
    if (!V->ntab && (V->ntab = seg_new(NTN * 2)) == 0)
        return 0;
    fmemset(MKFP(V->ntab, 0), 0, NTN * 2);
    for (i = 0; i < 256; i++)
        fmemcpy(V->pal + i * 3, pal + i * 4, 3);
    return 1;
}

/* ---- Bildpuffer -------------------------------------------------------- */
#define ROW(y) VROW(V, y)
int vd_alloc(struct vdec FAR *V)
{
    WORD k, y, n;
    if (!V->w || (DWORD)V->w * V->px > 0x7FFFUL || !V->h || V->h > 4096)
        return 0;
    V->stride = (V->w * V->px + 3) & ~3;
    V->rpb = RBMAX / V->stride;
    V->nband = (V->h + V->rpb - 1) / V->rpb;
    if (V->nband > NBAND || (V->rowsel = seg_new(V->h * 4)) == 0)
        return 0;
    for (k = 0; k < V->nband; k++) {
        n = k + 1 < V->nband ? V->rpb : V->h - k * V->rpb;
        if ((V->band[k] = seg_new(n * V->stride)) == 0)
            return 0;
        fmemset(MKFP(V->band[k], 0), 0, n * V->stride);
    }
    for (y = 0; y < V->h; y++)
        ROW(y) = (BYTE FAR *)MKFP(V->band[y / V->rpb], (y % V->rpb) * V->stride);
    if (V->codec == CO_CRAM16 && !V->ccs) {
        if ((V->ccs = seg_new(CCN * 6)) == 0)
            return 0;
        fmemset(MKFP(V->ccs, 0), 0, CCN * 2);
    }
    return 1;
}

void vd_free(struct vdec FAR *V)
{
    WORD k;
    for (k = 0; k < NBAND; k++)
        if (V->band[k]) {
            seg_del(V->band[k]);
            V->band[k] = 0;
        }
    if (V->rowsel)
        seg_del(V->rowsel);
    V->rowsel = 0;
    if (V->ccs)
        seg_del(V->ccs);
    V->ccs = 0;
    if (V->ntab)
        seg_del(V->ntab);
    V->ntab = 0;
    for (k = 0; k < CV_NS; k++)
        if (V->cvsel[k]) {
            seg_del(V->cvsel[k]);
            V->cvsel[k] = 0;
        }
}
/* Punktwerte gelten nur fuer das Format, mit dem sie gerechnet wurden */
void vd_devfmt(struct vdec FAR *V)
{
    BYTE id[4];
    WORD i;
    V->vf = gdi_vfmt();
    if (V->ccs)
        fmemset(MKFP(V->ccs, 0), 0, CCN * 2);
    V->px = V->vf & 7;
    if (V->px == 1)
        for (i = 0; i < 256; i++) {
            id[0] = (BYTE)i;
            gdi_vrgb(id, V->pal + i * 3, 1);
        }
}
static void remap(WORD sel, WORD n, const BYTE FAR *m)
{
    BYTE FAR *p = MKFP(sel, 0);
    while (n--) {
        *p = m[*p];
        p++;
    }
}
/* RLE8 (BI_RLE8): Laeufe, Zeilenende, Ende, Sprung, unverdichtete Folgen */
static void d_rle8(struct vdec FAR *V, const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    WORD x = 0, y = 0, w = V->w, k;
    BYTE FAR *r = ROW(0);
    while (s + 2 <= e) {
        BYTE c = *s++, v = *s++;
        if (c) {
            for (k = 0; k < c && x < w; k++)
                r[x++] = v;
            if (k < c)                  /* ueber den Rand: bleibt dort    */
                x = w;
        } else if (v == 0) {
            x = 0;
            if (++y >= V->h)
                return;
            r = ROW(y);
        } else if (v == 1)
            return;
        else if (v == 2) {
            if (s + 2 > e)
                return;
            x += *s++;
            y += *s++;
            if (y >= V->h)
                return;
            r = ROW(y);
        } else {
            if (s + v > e)
                return;
            for (k = 0; k < v; k++, x++)
                if (x < w)
                    r[x] = s[k];
            s += v + (v & 1);
        }
    }
}

/* MS Video 1: Bloecke 4x4 von unten links, Zeile fuer Zeile nach oben;
   Bits der Maske ab Bit 0, Punkte links nach rechts, Blockzeilen von
   unten; gesetztes Bit = erste Farbe. 84h..87h im zweiten Byte:
   Bloecke uebernehmen (Rest aus dem letzten Bild). */
static void d_cram8(struct vdec FAR *V, const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    WORD bw = V->w >> 2, bh = V->h >> 2, bx, by, skip = 0, px, py, fl;
    BYTE c[8];
    for (by = 0; by < bh; by++) {
        BYTE FAR *r[4];
        for (py = 0; py < 4; py++)
            r[py] = ROW(by * 4 + py);
        for (bx = 0; bx < bw; bx++) {
            BYTE a, b;
            WORD x = bx * 4;
            if (skip) {
                skip--;
                continue;
            }
            if (s + 2 > e)
                return;
            a = s[0];
            b = s[1];
            s += 2;
            if ((b & 0xFC) == 0x84) {
                skip = ((WORD)(b - 0x84) << 8) + a;
                skip -= skip != 0;
                continue;
            }
            if (b < 0x80) {             /* zwei Farben                    */
                if (s + 2 > e)
                    return;
                c[0] = s[0];
                c[1] = s[1];
                s += 2;
                fl = ((WORD)b << 8) | a;
                for (py = 0; py < 4; py++)
                    for (px = 0; px < 4; px++, fl >>= 1)
                        r[py][x + px] = (fl & 1) ? c[0] : c[1];
            } else if (b >= 0x90) {     /* acht Farben, je Viertel zwei   */
                if (s + 8 > e)
                    return;
                fmemcpy(c, s, 8);
                s += 8;
                fl = ((WORD)b << 8) | a;
                for (py = 0; py < 4; py++)
                    for (px = 0; px < 4; px++, fl >>= 1) {
                        WORD q = ((py & 2) << 1) + (px & 2);
                        r[py][x + px] = (fl & 1) ? c[q] : c[q + 1];
                    }
            } else                      /* eine Farbe                     */
                for (py = 0; py < 4; py++)
                    fmemset(r[py] + x, a, 4);
        }
    }
}
/* 16 Bit: Farben RGB 555; erste Farbe mit Bit 15 = acht Farben */
static void rgb555(BYTE FAR *d, WORD c)
{
    BYTE r = (BYTE)((c >> 10) & 31), g = (BYTE)((c >> 5) & 31), b = (BYTE)(c & 31);
    d[0] = (BYTE)((b << 3) | (b >> 2));
    d[1] = (BYTE)((g << 3) | (g >> 2));
    d[2] = (BYTE)((r << 3) | (r >> 2));
}
/* Farbe c (RGB 555) als Punktwert nach o (schreibt 4 Byte): die zuletzt
   gebrauchten Farben liegen in V->ccs (1024 Kennungen c + 1, dann die
   Werte) - ein Block hat bis acht, und die Suche in der Palette kostet
   auf dem 386 mehr als das Schreiben des Blocks */
static void c555(struct vdec FAR *V, BYTE FAR *o, WORD c)
{
    WORD FAR *t = MKFP(V->ccs, 0);
    WORD h = (c ^ (c >> 8)) & (CCN - 1);
    DWORD FAR *v = (DWORD FAR *)(t + CCN) + h;
    if (t[h] != c + 1) {
        BYTE b[3];
        rgb555(b, c);
        vpx(V, b, (BYTE FAR *)v, 1);
        t[h] = c + 1;
    }
    *(DWORD FAR *)o = *v;
}
static void d_cram16(struct vdec FAR *V, const BYTE FAR *s, WORD n)
{
    static const WORD __far m2[4] = { 0, 0x00FF, 0xFF00, 0xFFFF };
    const BYTE FAR *e = s + n;
    WORD bw = V->w >> 2, bh = V->h >> 2, bx, by, skip = 0, i, py, fl, k, px = V->px;
    WORD b0 = 0, b1 = 0, x0 = 0, x1 = 0;
    BYTE v[8 * 4 + 4];                  /* Farben des Blocks              */
    for (by = 0; by < bh; by++) {
        BYTE FAR *r[4];
        for (py = 0; py < 4; py++)
            r[py] = ROW(by * 4 + py);
        for (bx = 0; bx < bw; bx++) {
            BYTE a, b;
            WORD x = bx * 4 * px;
            if (skip) {
                skip--;
                continue;
            }
            if (s + 2 > e)
                return;
            a = s[0];
            b = s[1];
            s += 2;
            if ((b & 0xFC) == 0x84) {
                skip = ((WORD)(b - 0x84) << 8) + a;
                skip -= skip != 0;
                continue;
            }
            k = 1;
            if (b < 0x80) {
                if (s + 4 > e)
                    return;
                k = (s[1] & 0x80) ? 8 : 2;
                if (k == 8 && s + 16 > e)
                    return;
                for (i = 0; i < k; i++, s += 2)
                    c555(V, v + i * px, *(const WORD FAR *)s & 0x7FFF);
                fl = ((WORD)b << 8) | a;
            } else {
                c555(V, v, (((WORD)b << 8) | a) & 0x7FFF);
                fl = 0xFFFF;
            }
            /* Farbe je Punkt: Paar des Viertels (acht Farben), Bit = erste */
            for (py = 0; py < 4; py++) {
                BYTE FAR *d = r[py] + x;
                WORD q0 = k == 8 ? (py & 2) << 1 : 0, q1 = k == 8 ? q0 + 2 : q0;
                if (px == 1) {          /* je zwei Punkte ueber eine Maske */
                    if (!py || (py == 2 && k == 8)) {
                        b1 = b0 = v[q0 + 1] | ((WORD)v[q0 + 1] << 8);
                        x1 = x0 = (v[q0] | ((WORD)v[q0] << 8)) ^ b0;
                        if (k == 8) {
                            b1 = v[q1 + 1] | ((WORD)v[q1 + 1] << 8);
                            x1 = (v[q1] | ((WORD)v[q1] << 8)) ^ b1;
                        }
                    }
                    ((WORD FAR *)d)[0] = b0 ^ (x0 & m2[(WORD)fl & 3]);
                    ((WORD FAR *)d)[1] = b1 ^ (x1 & m2[((WORD)fl >> 2) & 3]);
                } else if (px == 2) {
                    WORD FAR *o = (WORD FAR *)d;
                    const WORD FAR *f = (const WORD FAR *)v;
                    o[0] = f[(fl & 1) ? q0 : q0 + 1];
                    o[1] = f[(fl & 2) ? q0 : q0 + 1];
                    o[2] = f[(fl & 4) ? q1 : q1 + 1];
                    o[3] = f[(fl & 8) ? q1 : q1 + 1];
                } else {
                    DWORD FAR *o = (DWORD FAR *)d;
                    const DWORD FAR *f = (const DWORD FAR *)v;
                    o[0] = f[(fl & 1) ? q0 : q0 + 1];
                    o[1] = f[(fl & 2) ? q0 : q0 + 1];
                    o[2] = f[(fl & 4) ? q1 : q1 + 1];
                    o[3] = f[(fl & 8) ? q1 : q1 + 1];
                }
                fl >>= 4;
            }
        }
    }
}

/* Cinepak (cvid). Bild: Kopf 10 Byte (Flags, Laenge 24 Bit, Breite,
   Hoehe, Streifen; alles big-endian), dann Streifen mit 12 Byte Kopf
   (Art, Laenge 24 Bit, y1, x1, y2, x2; y1 = 0: y2 ist die Hoehe ab dem
   vorigen Streifen). Im Streifen Stuecke (Art, Laenge 24 Bit): 20h-27h
   Codebuecher (v4 bzw. v1; Bit 2: nur 4 Y, Bit 0: nur Eintraege mit
   gesetztem Bit in 32-Bit-Masken), 30h-32h Bloecke 4x4 von oben links
   (30h: Maske v1/v4, 31h: erst Maske ueberspringen/neu, 32h: nur v1).
   v1 = ein Eintrag, jeder Punkt 2x2 vergroessert; v4 = vier Eintraege
   je 2x2. Farbe: r = y + 2v, g = y - u/2 - v, b = y + 2u. Codebuecher
   bleiben je Streifen ueber die Bilder erhalten; Flags Bit 0 = 0:
   Streifen i beginnt mit den Buechern von Streifen i-1. */
static WORD rb16(const BYTE FAR *p) { return ((WORD)p[0] << 8) | p[1]; }
static DWORD rb24(const BYTE FAR *p) { return ((DWORD)p[0] << 16) | ((WORD)p[1] << 8) | p[2]; }
static BYTE clip8(int v) { return (BYTE)(v < 0 ? 0 : v > 255 ? 255 : v); }
static BYTE FAR *cv_book(struct vdec FAR *V, WORD st, int v1)       /* 0 = kein Speicher       */
{
    if (st >= CV_NS)
        st = CV_NS - 1;
    if (!V->cvsel[st]) {
        if ((V->cvsel[st] = seg_new(2 * CV_BOOK)) == 0)
            return 0;
        fmemset(MKFP(V->cvsel[st], 0), 0, 2 * CV_BOOK);
    }
    return (BYTE FAR *)MKFP(V->cvsel[st], v1 * CV_BOOK);
}
static void cv_books(struct vdec FAR *V, BYTE FAR *cb, BYTE id, const BYTE FAR *s, const BYTE FAR *e)
{
    WORD i, k, n = (id & 4) ? 4 : 6, ent = CV_ENT;
    DWORD fl = 0, m = 0;
    BYTE c[12];
    int u, v;
    for (i = 0; i < 256; i++, cb += ent) {
        if ((id & 1) && !(m >>= 1)) {
            if (s + 4 > e)
                return;
            fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
            s += 4;
            m = 0x80000000UL;
        }
        if ((id & 1) && !(fl & m))
            continue;
        if (s + n > e)
            return;
        if (V->codec == CO_CVID8)
            fmemcpy(cb, s, 4);          /* Indizes bzw. Grauwerte         */
        else {
            u = n == 6 ? (signed char)s[4] : 0;
            v = n == 6 ? (signed char)s[5] : 0;
            for (k = 0; k < 4; k++) {
                int y = s[k];
                c[k * 3 + 2] = clip8(y + 2 * v);
                c[k * 3 + 1] = clip8(y - u / 2 - v);
                c[k * 3]     = clip8(y + 2 * u);
            }
            vpx(V, c, cb, 4);
        }
        s += n;
    }
}
/* 4x4-Block an x der Zeilen r[0..3] (oben zuerst). v1: jeder der vier
   Punkte von c 2x2 gross; v4: vier Eintraege c[0..3] je 2x2 */
static void cv_v1(BYTE FAR * FAR *r, WORD x, const BYTE FAR *c, WORD px)
{
    WORD k;
    for (k = 0; k < 4; k += 2, c += 2 * px)
        if (px == 1) {
            WORD a = c[0] | ((WORD)c[0] << 8), b = c[1] | ((WORD)c[1] << 8);
            WORD FAR *d = (WORD FAR *)(r[k] + x);
            d[0] = a; d[1] = b;
            d = (WORD FAR *)(r[k + 1] + x);
            d[0] = a; d[1] = b;
        } else if (px == 2) {
            WORD a = ((const WORD FAR *)c)[0], b = ((const WORD FAR *)c)[1];
            WORD FAR *d = (WORD FAR *)(r[k] + x * 2);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
            d = (WORD FAR *)(r[k + 1] + x * 2);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
        } else {
            DWORD a = ((const DWORD FAR *)c)[0], b = ((const DWORD FAR *)c)[1];
            DWORD FAR *d = (DWORD FAR *)(r[k] + x * 4);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
            d = (DWORD FAR *)(r[k + 1] + x * 4);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
        }
}
static void cv_v4(BYTE FAR * FAR *r, WORD x, const BYTE FAR * FAR *c, WORD px)
{
    WORD k;
    x *= px;
    for (k = 0; k < 4; k++) {
        const BYTE FAR *s = c[k];
        BYTE FAR *d = r[k & 2] + x + (k & 1) * 2 * px, FAR *f = r[(k & 2) + 1] + x + (k & 1) * 2 * px;
        if (px == 1) {
            *(WORD FAR *)d = *(const WORD FAR *)s;
            *(WORD FAR *)f = *(const WORD FAR *)(s + 2);
        } else if (px == 2) {
            *(DWORD FAR *)d = *(const DWORD FAR *)s;
            *(DWORD FAR *)f = *(const DWORD FAR *)(s + 4);
        } else {
            ((DWORD FAR *)d)[0] = ((const DWORD FAR *)s)[0];
            ((DWORD FAR *)d)[1] = ((const DWORD FAR *)s)[1];
            ((DWORD FAR *)f)[0] = ((const DWORD FAR *)s)[2];
            ((DWORD FAR *)f)[1] = ((const DWORD FAR *)s)[3];
        }
    }
}
static void cv_blocks(struct vdec FAR *V, WORD st, BYTE id, const BYTE FAR *s, const BYTE FAR *e,
                      WORD x1, WORD y1, WORD x2, WORD y2)
{
    BYTE FAR *b1 = cv_book(V, st, 1), FAR *b4 = cv_book(V, st, 0);
    WORD x, y, k, px = V->px, ent = CV_ENT;
    DWORD fl = 0, m = 0;
    BYTE FAR *r[4], FAR *rr[4];         /* rr: Rand ueber einen Block     */
    BYTE t[4 * 16];
    const BYTE FAR *q[4];
    BYTE rand;
    if (!b1)
        return;
    for (k = 0; k < 4; k++)
        rr[k] = t + k * 16;
    for (y = y1; y < y2; y += 4) {
        rand = 0;
        for (k = 0; k < 4; k++)         /* Zeilen dieses Blockstreifens   */
            if ((r[k] = y + k < V->h ? ROW(V->h - 1 - (y + k)) : 0) == 0)
                rand = 1;
        for (x = x1; x < x2; x += 4) {
            BYTE am;
            if ((id & 1) && !(m >>= 1)) {
                if (s + 4 > e)
                    return;
                fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
                s += 4;
                m = 0x80000000UL;
            }
            if ((id & 1) && !(fl & m))
                continue;               /* Block bleibt                   */
            if (!(id & 2) && !(m >>= 1)) {
                if (s + 4 > e)
                    return;
                fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
                s += 4;
                m = 0x80000000UL;
            }
            am = (BYTE)(rand || x + 4 > V->w);
            if ((id & 2) || !(fl & m)) {        /* v1: Punkt je 2x2       */
                if (s + 1 > e)
                    return;
                cv_v1(am ? rr : r, am ? 0 : x, b1 + *s++ * ent, px);
            } else {                            /* v4: Eintrag je 2x2     */
                if (s + 4 > e)
                    return;
                for (k = 0; k < 4; k++)
                    q[k] = b4 + *s++ * ent;
                cv_v4(am ? rr : r, am ? 0 : x, q, px);
            }
            if (am)                     /* nur, was im Bild liegt         */
                for (k = 0; k < 4; k++)
                    if (r[k])
                        fmemcpy(r[k] + x * px, rr[k], (V->w - x < 4 ? V->w - x : 4) * px);
        }
    }
}
static void d_cvid(struct vdec FAR *V, const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    BYTE fl;
    WORD ns, i, y0 = 0, x1, y1, x2, y2;
    if (n < 10)
        return;
    fl = s[0];
    ns = rb16(s + 8);
    s += 10;
    for (i = 0; i < ns && s + 12 <= e; i++) {
        const BYTE FAR *se, *c;
        DWORD sl = rb24(s + 1);
        if (sl < 12 || sl > (DWORD)(e - s))
            sl = e - s;
        se = s + (WORD)sl;
        y1 = rb16(s + 4);
        x1 = rb16(s + 6);
        y2 = rb16(s + 8);
        x2 = rb16(s + 10);
        if (!y1) {
            y1 = y0;
            y2 += y0;
        }
        if (x2 > V->w) x2 = V->w;
        if (y2 > V->h + 3) y2 = V->h + 3;
        if (!cv_book(V, i, 0))
            return;
        if (i > 0 && i < CV_NS && !(fl & 1))
            fmemcpy(cv_book(V, i, 0), cv_book(V, i - 1, 0), 2 * CV_BOOK);
        for (c = s + 12; c + 4 <= se; ) {
            BYTE id = c[0];
            DWORD cl = rb24(c + 1);
            const BYTE FAR *ce;
            if (cl < 4 || cl > (DWORD)(se - c))
                cl = se - c;
            ce = c + (WORD)cl;
            if (id >= 0x20 && id <= 0x27)
                cv_books(V, cv_book(V, i, (id & 2) != 0), id, c + 4, ce);
            else if (id >= 0x30 && id <= 0x32) {
                cv_blocks(V, i, id, c + 4, ce, x1, y1, x2, y2);
                break;
            }
            c = ce;
        }
        y0 = y2;
        s = se;
    }
}

/* anderes Geraeteformat mit wieder einem Byte je Punkt (neue Systempalette):
   Puffer und Buecher auf die naechsten Farben umschreiben */
void vd_remap(struct vdec FAR *V)
{
    static BYTE __far m[256];
    WORD k;
    gdi_vpx(V->pal, m, 256);
    for (k = 0; k < V->nband; k++)
        remap(V->band[k], (k + 1 < V->nband ? V->rpb : V->h - k * V->rpb) * V->stride, m);
    for (k = 0; k < CV_NS; k++)
        if (V->cvsel[k])
            remap(V->cvsel[k], 2 * CV_BOOK, m);
    vd_devfmt(V);
}
/* verdichtetes Bild s (n Byte) auf das vorige dekodieren */
void vd_frame(struct vdec FAR *V, const BYTE FAR *s, WORD n)
{
    if (V->codec == CO_RLE8)
        d_rle8(V, s, n);
    else if (V->codec == CO_CRAM8)
        d_cram8(V, s, n);
    else if (V->codec == CO_CVID || V->codec == CO_CVID8)
        d_cvid(V, s, n);
    else if (V->codec == CO_CRAM16)
        d_cram16(V, s, n);
}
