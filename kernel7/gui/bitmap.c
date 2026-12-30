/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Bilder im Speicher und runde Formen
 *
 * Ein Bild hat ein Byte je Punkt und bis zu 256 Farben, die es sich beim Zeichnen
 * merkt; danach gilt die naechste. Zum Dienst geht es als Laeufe (DM_RUNS). */
#include "gi.h"

uint8_t b_color(struct bmp *m, uint32_t c)
{
    int i, best = 0;
    unsigned far = ~0U;
    for (i = m->n - 1; i >= 0; i--)
        if (m->pal[i] == c)
            return (uint8_t)i;
    if (m->n < 256) {
        m->pal[m->n] = c;
        return (uint8_t)m->n++;
    }
    for (i = 0; i < 256; i++) {
        int r = (int)(m->pal[i] >> 16 & 255) - (int)(c >> 16 & 255),
            g = (int)(m->pal[i] >> 8 & 255) - (int)(c >> 8 & 255),
            b = (int)(m->pal[i] & 255) - (int)(c & 255);
        unsigned q = (unsigned)(r * r * 3 + g * g * 6 + b * b);
        if (q < far) {
            far = q;
            best = i;
        }
    }
    return (uint8_t)best;
}
static int inside(const struct bmp *m, struct rc *r)
{
    struct rc a = { 0, 0, m->w, m->h };
    return cut(r, &a);
}
void b_fill(struct bmp *m, const struct rc *r, uint32_t c)
{
    struct rc a = *r;
    int y;
    uint8_t v;
    if (!inside(m, &a))
        return;
    v = b_color(m, c);
    for (y = a.y0; y < a.y1; y++)
        memset(m->px + y * m->w + a.x0, v, (unsigned)(a.x1 - a.x0));
}
void b_invert(struct bmp *m, const struct rc *r)
{
    struct rc a = *r;
    uint8_t to[256], have[32];
    int x, y;
    if (!inside(m, &a))
        return;
    memset(have, 0, sizeof have);
    for (y = a.y0; y < a.y1; y++)
        for (x = a.x0; x < a.x1; x++) {
            uint8_t *p = m->px + y * m->w + x, v = *p;
            if (!(have[v >> 3] >> (v & 7) & 1)) {
                have[v >> 3] |= (uint8_t)(1 << (v & 7));
                to[v] = b_color(m, ~m->pal[v] & 0xFFFFFF);
            }
            *p = to[v];
        }
}
void b_mono(struct bmp *m, int x, int y, int w, int h, const struct rc *lim, const uint8_t *p,
            int stride, uint32_t fg)
{
    struct rc a = { x, y, x + w, y + h };
    uint8_t v;
    int i, k;
    if (!cut(&a, lim) || !inside(m, &a))
        return;
    v = b_color(m, fg);
    for (k = a.y0; k < a.y1; k++)
        for (i = a.x0; i < a.x1; i++)
            if (p[(k - y) * stride + ((i - x) >> 3)] << ((i - x) & 7) & 0x80)
                m->px[k * m->w + i] = v;
}
/* Die Schrift hat der Dienst; wer nie Text in ein Bild setzt, bekommt sie nicht */
void b_text(struct bmp *m, const struct rc *at, const struct rc *lim, const char *s, uint32_t fg,
            uint32_t bg, unsigned font)
{
    static uint8_t *face[3];
    int x = at->x0, y;
    if (!face[font]) {
        unsigned n = font == DF_FIXED ? 256 * 16 : 256 * DF_UI_H * 2;
        uint8_t *f = GuiAlloc(n);
        if (!f)
            return;
        if (!dsp_font(font, f)) {
            GuiFree(f);
            return;
        }
        if (font != DF_FIXED)           /* Bit 15 links: erst das hohe Byte */
            for (y = 0; y < (int)n; y += 2) {
                uint8_t t = f[y];
                f[y] = f[y + 1];
                f[y + 1] = t;
            }
        face[font] = f;
    }
    if (bg != DC_NONE) {
        struct rc r = *at;
        if (cut(&r, lim))
            b_fill(m, &r, bg);
    }
    for (; *s; s++) {
        if (font == DF_FIXED) {
            b_mono(m, x, at->y0, 8, 16, lim, face[0] + (uint8_t)*s * 16, 1, fg);
            x += 8;
        } else {
            b_mono(m, x, at->y0, 16, DF_UI_H, lim, face[font] + (uint8_t)*s * DF_UI_H * 2, 2, fg);
            x += ui_width[font - 1][(uint8_t)*s];
        }
    }
}
void b_icon(struct bmp *m, int x, int y, const struct rc *lim, const struct symbol *s)
{
    static const uint32_t vga[16] = { 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080,
        0x008080, 0xC0C0C0, 0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF,
        0xFFFFFF };
    struct rc a = { x, y, x + 32, y + 32 };
    int i, k;
    if (!cut(&a, lim) || !inside(m, &a))
        return;
    for (k = a.y0; k < a.y1; k++)
        for (i = a.x0; i < a.x1; i++) {
            int o = (k - y) * 32 + i - x;
            if (!(s->mask[o >> 3] << (o & 7) & 0x80))
                m->px[k * m->w + i] = b_color(m, vga[s->px[o >> 1] >> (o & 1 ? 0 : 4) & 15]);
        }
}
void b_pic(struct bmp *m, const struct rc *at, const struct rc *lim, const uint8_t *px, int stride,
           const uint32_t *pal)
{
    struct rc a = *at;
    uint8_t to[256], have[32];
    int x, y;
    if (!cut(&a, lim) || !inside(m, &a))
        return;
    memset(have, 0, sizeof have);
    for (y = a.y0; y < a.y1; y++) {
        const uint8_t *s = px + (y - at->y0) * stride + (a.x0 - at->x0);
        uint8_t *p = m->px + y * m->w + a.x0;
        for (x = a.x0; x < a.x1; x++) {
            uint8_t v = *s++;
            if (!(have[v >> 3] >> (v & 7) & 1)) {
                have[v >> 3] |= (uint8_t)(1 << (v & 7));
                to[v] = b_color(m, pal[v]);
            }
            *p++ = to[v];
        }
    }
}

/* --- DIB --------------------------------------------------------------------------- */

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
int dib_head(const uint8_t *p, struct dib *d)
{
    if (le32(p) < 40 || le32(p) > 1024 || le32(p + 16))
        return 0;
    d->w = (int)le32(p + 4);
    d->h = (int)le32(p + 8);
    d->bits = p[14];
    d->used = le32(p + 32);
    if (d->w <= 0 || d->h <= 0 || d->w > 8192 || d->h > 8192 ||
        (d->bits != 1 && d->bits != 4 && d->bits != 8 && d->bits != 24))
        return 0;
    if (d->bits < 24 && (!d->used || d->used > 1U << d->bits))
        d->used = 1U << d->bits;
    if (d->bits == 24)
        d->used = 0;
    d->stride = ((d->w * d->bits + 31) >> 5) * 4;
    d->pal = p + le32(p);
    return 1;
}
uint32_t dib_at(const struct dib *d, const uint8_t *q, int x)    /* q: seine Zeile */
{
    unsigned v;
    if (d->bits == 24)
        return q[x * 3] | (uint32_t)q[x * 3 + 1] << 8 | (uint32_t)q[x * 3 + 2] << 16;
    v = d->bits == 8 ? q[x] : d->bits == 4 ? q[x / 2] >> (x & 1 ? 0 : 4) & 15
        : q[x / 8] >> (7 - (x & 7)) & 1;
    return v < d->used ? le32(d->pal + v * 4) & 0xFFFFFF : 0;
}
HBITMAP GuiLoadDIB(const void *dib, const DWORD *map, unsigned n)
{
    const uint8_t *p = dib, *q;
    struct dib d;
    HBITMAP bm;
    struct bmp *b;
    int x, y;
    if (p[0] == 'B' && p[1] == 'M')
        p += 14;
    if (!dib_head(p, &d))
        return 0;
    bm = bmp_new(d.w, d.h);
    b = bmp_of(bm);
    if (!b)
        return 0;
    for (y = 0, q = d.pal + d.used * 4; y < d.h; y++, q += d.stride)
        for (x = 0; x < d.w; x++) {
            uint32_t c = dib_at(&d, q, x);
            unsigned k;
            for (k = 0; k < n; k++)
                if (c == SWAPC(map[2 * k])) {
                    c = SWAPC(map[2 * k + 1]);
                    break;
                }
            b->px[(d.h - 1 - y) * d.w + x] = b_color(b, c);
        }
    return bm;
}
/* Ein Bild mit mehr als 256 Farben: ins Fenster mit allen, sonst gerastert auf 6 x 6 x 6 */
static int true_color(struct dc *t, int xd, int yd, struct bmp *b, const struct dib *d,
                      const uint8_t *bits, const int *s)        /* s: xs, ys, ws, hs */
{
    static const uint8_t th[16] = { 8, 136, 40, 168, 200, 72, 232, 104, 56, 184, 24, 152, 248, 120, 216, 88 };
    uint32_t *px = GuiAlloc((unsigned)(b->w * b->h) * 4), *o = px;
    int x, y, k;
    if (!px)
        return 0;
    for (y = 0; y < b->h; y++) {
        const uint8_t *q = bits + (s[1] + s[3] - 1 - y * s[3] / b->h) * d->stride;
        for (x = 0; x < b->w; x++)
            *o++ = dib_at(d, q, s[0] + x * s[2] / b->w);
    }
    k = d_true(t, xd, yd, b->w, b->h, px);
    if (!k) {
        for (x = 0; x < 216; x++)
            b->pal[x] = (uint32_t)(x / 36 * 51) << 16 | (uint32_t)(x / 6 % 6 * 51) << 8 | (uint32_t)(x % 6 * 51);
        b->n = 216;
        for (y = 0, o = px; y < b->h; y++)
            for (x = 0; x < b->w; x++, o++) {
                unsigned e = th[(y & 3) * 4 + (x & 3)];
                b->px[y * b->w + x] = (uint8_t)(((*o >> 16) * 5 + e) / 256 * 36 +
                                                ((*o >> 8 & 255) * 5 + e) / 256 * 6 + ((*o & 255) * 5 + e) / 256);
            }
    }
    GuiFree(px);
    return k;
}
/* Quelle ab der unteren Zeile wie bei Windows, auch in anderer Groesse */
int GuiStretchDIBits(HDC dc, int xd, int yd, int wd, int hd, int xs, int ys, int ws, int hs,
                     const void *bits, WORD nbits, const void *bi, WORD nbi, DWORD rop)
{
    struct dc *t = DCP(dc);
    struct dib d;
    struct bmp *b;
    int x, y;
    (void)nbits, (void)nbi, (void)rop;
    if (!t || wd <= 0 || hd <= 0 || (!t->prn && (wd > 4096 || hd > 4096)) || ws <= 0 || hs <= 0 || !dib_head(bi, &d) ||
        xs < 0 || ys < 0 || xs + ws > d.w || ys + hs > d.h)
        return 0;
    if (t->prn && ws * hs < wd * hd) {  /* PRINT vergroessert, das spart die Datei */
        prn_size(t, wd, hd);
        x = GuiStretchDIBits(dc, xd, yd, ws, hs, xs, ys, ws, hs, bits, nbits, bi, nbi, rop);
        prn_size(t, 0, 0);
        return x;
    }
    b = GuiAlloc(sizeof *b + (unsigned)(wd * hd));
    if (!b)
        return 0;
    b->w = wd;
    b->h = hd;
    for (y = 0; y < hd; y++) {
        const uint8_t *q = (const uint8_t *)bits + (ys + hs - 1 - y * hs / hd) * d.stride;
        uint32_t was = 0;
        uint8_t v = 0;
        for (x = 0; x < wd; x++) {
            uint32_t c = dib_at(&d, q, xs + (ws == wd ? x : x * ws / wd));
            if (!x || c != was) {
                v = b_color(b, was = c);
                if (b->pal[v] != c) {
                    const int s[4] = { xs, ys, ws, hs };
                    if (true_color(t, xd, yd, b, &d, bits, s)) {
                        GuiFree(b);
                        return hs;
                    }
                    if (b->n == 216)
                        goto out;
                }
            }
            b->px[y * wd + x] = v;
        }
    }
out:
    d_pic(t, xd, yd, wd, hd, b->px, wd, b->pal);
    GuiFree(b);
    return hs;
}
int GuiSetDIBitsToDevice(HDC dc, int xd, int yd, int w, int h, int xs, int ys, WORD start, WORD n,
                         const void *bits, WORD nbits, const void *bi, WORD nbi)
{
    struct dib d;                       /* bits: n Zeilen ab start, von unten gezaehlt */
    int lo = (int)start, hi = (int)(start + n);
    if (!dib_head(bi, &d))
        return 0;
    if (lo < ys)
        lo = ys;
    if (hi > ys + h)
        hi = ys + h;
    return hi <= lo ? 0 : GuiStretchDIBits(dc, xd, yd + ys + h - hi, w, hi - lo, xs, lo, w, hi - lo,
                                           (const uint8_t *)bits - (int)start * d.stride, nbits, bi, nbi, SRCCOPY);
}

/* --- runde und schraege Formen ------------------------------------------------------- */

static unsigned root(unsigned v)        /* ganzzahlige Wurzel */
{
    unsigned r = 0, b = 1U << 30;
    while (b > v)
        b >>= 2;
    for (; b; b >>= 2) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
    }
    return r;
}
/* Ellipse mit den Durchmessern a und b (Rand eingeschlossen): Beginn der Zeile y */
static int bow(int y, int a, int b)
{
    int d = 2 * y + 1 - b;              /* Abstand von der Mitte, doppelt */
    unsigned q = b > 1000 ? 0 : (unsigned)(b * b - d * d);
    unsigned v = q * 64 / (unsigned)b * 64 / (unsigned)b;       /* 0-4096 */
    return (a * 64 - a * (int)root(v) + 64) / 128;
}
/* Ecken mit den Durchmessern ew, eh; ew = Breite, eh = Hoehe gibt eine Ellipse */
struct oval { int l, t, w, h, ew, eh; };
static int oval_at(const struct oval *o, int y)         /* Beginn der Zeile, -1 = keine */
{
    y -= o->t;
    return y < 0 || y >= o->h || o->w <= 0 ? -1
           : o->l + (y < o->eh / 2 ? bow(y, o->ew, o->eh) : o->h - 1 - y < o->eh / 2
                     ? bow(o->h - 1 - y, o->ew, o->eh) : 0);
}
static void rounded(HDC h, int l, int t, int r, int b, int ew, int eh)
{
    struct dc *d = DCP(h);
    uint32_t f = 0, p = 0;
    int y, full, edge, a, i, pw;
    struct oval o = { l, t, r - l, b - t, 0, 0 }, in;
    if (!d || o.w <= 0 || o.h <= 0)
        return;
    o.ew = ew > o.w ? o.w : ew < 1 ? 1 : ew;
    o.eh = eh > o.h ? o.h : eh < 1 ? 1 : eh;
    full = brush_rgb(d->brush, &f);
    edge = pen_rgb(d->pen, &p);
    pw = edge ? pen_w(d->pen) : 0;
    if (pw > 1) {                       /* breiter Stift: halb nach aussen */
        i = pw / 2;
        o = (struct oval){ o.l - i, o.t - i, o.w + 2 * i, o.h + 2 * i, o.ew + 2 * i, o.eh + 2 * i };
        in = (struct oval){ o.l + pw, o.t + pw, o.w - 2 * pw, o.h - 2 * pw, o.ew - 2 * pw, o.eh - 2 * pw };
        in.ew = in.ew < 1 ? 1 : in.ew;
        in.eh = in.eh < 1 ? 1 : in.eh;
    }
    for (y = o.t; y < o.t + o.h; y++) {
        int z = 2 * o.l + o.w;          /* links + rechts */
        a = oval_at(&o, y);
        if (!edge)
            i = a;
        else if (pw > 1)
            i = oval_at(&in, y);
        else {                          /* bis dorthin, wo die Zeile daneben anfaengt */
            int u = oval_at(&o, y - 1), v = oval_at(&o, y + 1);
            i = u < 0 || v < 0 ? -1 : u > v ? u : v;
            i = i >= 0 && i <= a ? a + 1 : i;
        }
        if (i < 0 || 2 * i >= z) {      /* nur Rand */
            d_fill(d, a, y, z - 2 * a, 1, p);
            continue;
        }
        if (full)
            d_fill(d, i, y, z - 2 * i, 1, f);
        if (edge) {
            d_fill(d, a, y, i - a, 1, p);
            d_fill(d, z - i, y, i - a, 1, p);
        }
    }
}
void GuiEllipse(HDC dc, int l, int t, int r, int b) { rounded(dc, l, t, r, b, r - l, b - t); }
void GuiRoundRect(HDC dc, int l, int t, int r, int b, int ew, int eh)
{
    rounded(dc, l, t, r, b, ew, eh);
}
int poly_row(const POINT *p, int n, int y, int *x, int max)     /* Schnitte, nach x geordnet */
{
    int i, j, k = 0, v;
    for (i = 0; i < n; i++) {
        const POINT *a = &p[i], *b = &p[i + 1 < n ? i + 1 : 0];
        if (a->y == b->y)
            continue;
        if (a->y > b->y) {
            const POINT *s = a;
            a = b;
            b = s;
        }
        if (y < a->y || y >= b->y || k == max)
            continue;
        v = a->x + (2 * (y - a->y) + 1) * (b->x - a->x) / (2 * (b->y - a->y));
        for (j = k++; j && x[j - 1] > v; j--)
            x[j] = x[j - 1];
        x[j] = v;
    }
    return k;
}
void GuiPolygon(HDC dc, const POINT *p, int n)  /* abwechselnd gefuellt */
{
    struct dc *d = DCP(dc);
    int y, i, y0, y1, x[64];
    uint32_t c;
    if (!d || n < 2)
        return;
    for (i = 1, y0 = y1 = p[0].y; i < n; i++) {
        y0 = p[i].y < y0 ? p[i].y : y0;
        y1 = p[i].y > y1 ? p[i].y : y1;
    }
    if (brush_rgb(d->brush, &c))
        for (y = y0; y < y1; y++) {
            int k = poly_row(p, n, y, x, 64);
            for (i = 0; i + 1 < k; i += 2)
                d_fill(d, x[i], y, x[i + 1] - x[i], 1, c);
        }
    GuiMoveTo(dc, p[n - 1].x, p[n - 1].y);
    for (i = 0; i < n; i++)
        GuiLineTo(dc, p[i].x, p[i].y);
}
