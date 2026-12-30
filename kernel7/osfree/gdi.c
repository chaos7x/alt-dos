/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was Paintbrush aus osfree/ von der GDI braucht und die Oberflaeche nicht hat
 *
 * Eigener Code. Bilder haben ein Byte je Punkt und bis zu 256 Farben (gui/bitmap.c). */
#include "gi.h"
#include "windows.h"
#include "clib.h"

static struct bmp *in(HDC h) { struct dc *d = DCP(h); return d && d->bm ? bmp_of(d->bm) : 0; }

/* --- Bereiche: Laeufe je Zeile --------------------------------------------------------- */

struct w_rgn { int n; struct rc r[]; };
static HRGN clip;                       /* SelectClipRgn, gilt fuer BitBlt in clip_dc */
static HDC clip_dc;

HRGN CreatePolygonRgn(const POINT *p, int n, int mode)
{
    int i, y, y0, y1, k, c, x[64];
    HRGN g = 0;
    (void)mode;
    for (i = 1, y0 = y1 = p[0].y; i < n; i++) {
        y0 = p[i].y < y0 ? p[i].y : y0;
        y1 = p[i].y > y1 ? p[i].y : y1;
    }
    for (;;) {                          /* erst zaehlen */
        for (c = 0, y = y0; y < y1; y++)
            for (k = poly_row(p, n, y, x, 64), i = 0; i + 1 < k; i += 2)
                if (x[i + 1] > x[i]) {
                    if (g)
                        g->r[c] = (struct rc){ x[i], y, x[i + 1], y + 1 };
                    c++;
                }
        if (g || !c)
            return g;
        g = GuiAlloc(sizeof *g + (unsigned)c * sizeof g->r[0]);
        if (!g)
            return 0;
        g->n = c;
    }
}
void OffsetRgn(HRGN g, int x, int y)
{
    int i;
    for (i = 0; i < g->n; i++)
        g->r[i] = (struct rc){ g->r[i].x0 + x, g->r[i].y0 + y, g->r[i].x1 + x, g->r[i].y1 + y };
}
void FillRgn(HDC h, HRGN g, HBRUSH b)
{
    uint32_t c;
    int i;
    if (DCP(h) && brush_rgb(b, &c))
        for (i = 0; i < g->n; i++)
            d_fill(DCP(h), g->r[i].x0, g->r[i].y0, g->r[i].x1 - g->r[i].x0, 1, c);
}
void SelectClipRgn(HDC h, HRGN g)       /* kopiert, der Bereich darf danach wandern */
{
    unsigned n = g ? sizeof *g + (unsigned)g->n * sizeof g->r[0] : 0;
    GuiFree(clip);
    clip = n ? GuiAlloc(n) : 0;
    clip_dc = h;
    if (clip)
        memcpy(clip, g, n);
}
void w_delete(uintptr_t h)
{
    if (h >= 0x10000)
        GuiFree((void *)h);             /* ein Bereich */
    else
        GuiDeleteObject((HGDIOBJ)h);
}

/* --- Kopieren und Zeichnen ------------------------------------------------------------- */

void BitBlt(HDC h, int x, int y, int w, int hh, HDC s, int sx, int sy, DWORD rop)
{
    int i;
    if (!clip || clip_dc != h) {
        GuiBitBlt(h, x, y, w, hh, s, sx, sy, rop);
        return;
    }
    for (i = 0; i < clip->n; i++) {
        struct rc r = { x, y, x + w, y + hh };
        if (cut(&r, &clip->r[i]))
            GuiBitBlt(h, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, s, sx + r.x0 - x, sy + r.y0 - y, rop);
    }
}
void StretchBlt(HDC h, int x, int y, int w, int hh, HDC s, int sx, int sy, int sw, int sh, DWORD rop)
{
    struct bmp *m = in(s);
    uint8_t *b, *o;
    int i, k, was = -1;
    (void)rop;
    if (!m || w <= 0 || hh <= 0 || sw <= 0 || sh <= 0 || sx < 0 || sy < 0 || sx + sw > m->w || sy + sh > m->h ||
        !(b = GuiAlloc((unsigned)(w * hh))))
        return;
    for (i = 0, o = b; i < hh; i++, o += w) {
        int r = sy + i * sh / hh;
        const uint8_t *q = m->px + r * m->w + sx;
        if (r == was)
            memcpy(o, o - w, (unsigned)w);
        else if (w % sw == 0) {         /* Vergroesserung um ganze Zahlen */
            int z = w / sw;
            uint8_t *p = o;
            for (k = 0; k < sw; k++, p += z)
                memset(p, q[k], (unsigned)z);
        } else
            for (k = 0; k < w; k++)
                o[k] = q[k * sw / w];
        was = r;
    }
    d_pic(DCP(h), x, y, w, hh, b, w, m->pal);
    GuiFree(b);
}
static int rop2 = R2_COPYPEN;
int SetROP2(HDC h, int rop)
{
    int was = rop2;
    (void)h;
    rop2 = rop;
    return was;
}
void Rectangle(HDC h, int l, int t, int r, int b)
{
    int i;
    if (rop2 != R2_NOTXORPEN) {
        GuiRectangle(h, l, t, r, b);
        return;
    }
    for (i = l; i < r; i += 6) {        /* gestrichelt, kehrt den Untergrund um */
        RECT a = { i, t, min(i + 3, r), t + 1 }, z = { i, b - 1, min(i + 3, r), b };
        GuiInvertRect(h, &a);
        GuiInvertRect(h, &z);
    }
    for (i = t + 1; i < b - 1; i += 6) {
        RECT a = { l, i, l + 1, min(i + 3, b - 1) }, z = { r - 1, i, r, min(i + 3, b - 1) };
        GuiInvertRect(h, &a);
        GuiInvertRect(h, &z);
    }
}
void Polyline(HDC h, const POINT *p, int n)
{
    GuiMoveTo(h, p[0].x, p[0].y);
    while (--n > 0) {
        p++;
        GuiLineTo(h, p->x, p->y);
    }
}
void SetWindowOrg(HDC h, int x, int y)
{
    if (DCP(h)) {
        DCP(h)->ox = -x;
        DCP(h)->oy = -y;
    }
}
static struct dc *kept;                 /* eine Stufe reicht */
int SaveDC(HDC h)
{
    if (!kept)
        kept = GuiAlloc(sizeof *kept);
    if (!kept || !DCP(h))
        return 0;
    memcpy(kept, DCP(h), sizeof *kept);
    return 1;
}
void RestoreDC(HDC h, int n)
{
    (void)n;
    if (kept && DCP(h))
        memcpy(DCP(h), kept, sizeof *kept);
}
void IntersectClipRect(HDC h, int l, int t, int r, int b)
{
    struct dc *d = DCP(h);
    struct rc c;
    int i, k = 0;
    if (!d)
        return;
    c = (struct rc){ l + d->ox, t + d->oy, r + d->ox, b + d->oy };
    for (i = 0; i < d->g.n; i++) {
        struct rc a = d->g.r[i];
        if (cut(&a, &c))
            d->g.r[k++] = a;
    }
    d->g.n = k;
}
COLORREF GetPixel(HDC h, int x, int y)
{
    struct bmp *m = in(h);
    if (!m)
        return 0xFFFFFFFF;
    x += DCP(h)->ox;
    y += DCP(h)->oy;
    return x < 0 || y < 0 || x >= m->w || y >= m->h ? 0xFFFFFFFF : SWAPC(m->pal[m->px[y * m->w + x]]);
}
/* Flaeche einer Farbe: je Lauf die Laeufe darueber und darunter merken */
BOOL ExtFloodFill(HDC h, int x, int y, COLORREF c, UINT how)
{
    struct bmp *m = in(h);
    struct seed { int16_t x, y; } *st, *t;
    unsigned n = 1, max = 256;
    uint32_t rgb;
    uint8_t from, to;
    (void)c, (void)how;
    if (!m || x < 0 || y < 0 || x >= m->w || y >= m->h || !brush_rgb(DCP(h)->brush, &rgb))
        return 0;
    from = m->px[y * m->w + x];
    to = b_color(m, rgb);
    if (from == to || !(st = GuiAlloc(max * sizeof *st)))
        return 0;
    st[0] = (struct seed){ (int16_t)x, (int16_t)y };
    while (n) {
        struct seed s = st[--n];
        uint8_t *p = m->px + s.y * m->w;
        int a = s.x, b = s.x, i, k;
        if (p[a] != from)
            continue;
        while (a && p[a - 1] == from)
            a--;
        while (b < m->w - 1 && p[b + 1] == from)
            b++;
        memset(p + a, to, (unsigned)(b - a + 1));
        for (k = -1; k <= 1; k += 2) {
            uint8_t *q = p + k * m->w;
            if (s.y + k < 0 || s.y + k >= m->h)
                continue;
            for (i = a; i <= b; i++)
                if (q[i] == from && (i == a || q[i - 1] != from)) {
                    if (n == max) {
                        t = GuiAlloc(2 * max * sizeof *t);
                        if (!t) {       /* der Rest bleibt, wie er ist */
                            GuiFree(st);
                            return 0;
                        }
                        memcpy(t, st, max * sizeof *t);
                        GuiFree(st);
                        st = t;
                        max *= 2;
                    }
                    st[n++] = (struct seed){ (int16_t)i, (int16_t)(s.y + k) };
                }
        }
    }
    GuiFree(st);
    return 1;
}

/* --- Bitmaps und DIB ------------------------------------------------------------------- */

int w_object(HBITMAP b, BITMAP *m)
{
    memset(m, 0, sizeof *m);
    m->bmPlanes = 1;
    m->bmBitsPixel = 24;
    return GuiBitmapSize(b, &m->bmWidth, &m->bmHeight) ? (int)sizeof *m : 0;
}
#define SIX(v)  (((v) * 5 + 127) / 255)
static int cubed(const struct bmp *m) { return m->n >= 216 && m->pal[1] == 0x33 && m->pal[215] == 0xFFFFFF; }
/* mehr als 256 Farben: ab jetzt 6 x 6 x 6 feste, der Rest wird gerastert */
static void cube(struct bmp *m)
{
    uint8_t to[256];
    int i;
    for (i = 0; i < 256; i++)
        to[i] = (uint8_t)(SIX(m->pal[i] >> 16 & 255) * 36 + SIX(m->pal[i] >> 8 & 255) * 6 + SIX(m->pal[i] & 255));
    for (i = 0; i < m->w * m->h; i++)
        m->px[i] = to[m->px[i]];
    for (i = 0; i < 216; i++)
        m->pal[i] = (uint32_t)(i / 36 * 51) << 16 | (uint32_t)(i / 6 % 6 * 51) << 8 | (uint32_t)(i % 6 * 51);
    m->n = 216;
}
static uint8_t raster(uint32_t c, int x, int y)
{
    static const uint8_t th[16] = { 8, 136, 40, 168, 200, 72, 232, 104, 56, 184, 24, 152, 248, 120, 216, 88 };
    unsigned e = th[(y & 3) * 4 + (x & 3)];
    return (uint8_t)(((c >> 16) * 5 + e) / 256 * 36 + ((c >> 8 & 255) * 5 + e) / 256 * 6 + ((c & 255) * 5 + e) / 256);
}
/* RLE8 oder RLE4 in ein Byte je Punkt, unterste Zeile zuerst */
static void unpack(const uint8_t *p, const uint8_t *end, uint8_t *o, int w, int h, int four)
{
    int x = 0, y = 0, i;
    while (p + 2 <= end && y < h) {
        int n = *p++, v = *p++;
        if (n) {
            for (i = 0; i < n; i++, x++)
                if (x < w)
                    o[y * w + x] = (uint8_t)(four ? i & 1 ? v & 15 : v >> 4 : v);
        } else if (!v) {
            x = 0;
            y++;
        } else if (v == 1)
            return;
        else if (v == 2) {
            if (p + 2 > end)
                return;
            x += *p++;
            y += *p++;
        } else {
            for (i = 0; i < v && p + (four ? i / 2 : i) < end; i++, x++)
                if (x < w)
                    o[y * w + x] = four ? p[i / 2] >> (i & 1 ? 0 : 4) & 15 : p[i];
            p += four ? (((v + 1) / 2) + 1) & ~1 : (v + 1) & ~1;
        }
    }
}
int SetDIBits(HDC h, HBITMAP bm, int start, int n, const void *bits, const BITMAPINFO *bi, UINT use)
{
    struct { BITMAPINFOHEADER h; uint32_t c[256]; } t;
    const BITMAPINFOHEADER *i = &bi->bmiHeader;
    struct bmp *m = bmp_of(bm);
    uint8_t *raw = 0, v = 0;
    struct dib d;
    int x, y, w, k;
    (void)h, (void)use;
    if (!m)
        return 0;
    memset(&t, 0, sizeof t);
    if (i->biSize == sizeof(BITMAPCOREHEADER)) {        /* OS/2: Farben zu drei Byte */
        const BITMAPCOREHEADER *c = (const void *)i;
        const uint8_t *q = (const uint8_t *)(c + 1);
        t.h.biWidth = c->bcWidth;
        t.h.biHeight = c->bcHeight;
        t.h.biBitCount = c->bcBitCount;
        for (k = 0; c->bcBitCount < 24 && k < 1 << c->bcBitCount; k++, q += 3)
            t.c[k] = q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16;
    } else {
        t.h = *i;
        if (i->biBitCount < 24)
            memcpy(t.c, bi->bmiColors, i->biClrUsed && i->biClrUsed < 1U << i->biBitCount ? i->biClrUsed * 4
                                                                                          : 4U << i->biBitCount);
        if (i->biCompression) {
            raw = GuiAlloc((unsigned)(((m->w + 3) & ~3) * m->h + m->w * m->h));
            if (!raw)
                return 0;
            /* erst dicht, dann mit den vier Byte Abstand einer DIB */
            unpack(bits, (const uint8_t *)bits + i->biSizeImage, raw + ((m->w + 3) & ~3) * m->h, m->w, m->h,
                   i->biBitCount == 4);
            for (y = 0; y < m->h; y++)
                memcpy(raw + y * ((m->w + 3) & ~3), raw + ((m->w + 3) & ~3) * m->h + y * m->w, (unsigned)m->w);
            bits = raw;
            t.h.biBitCount = 8;
            t.h.biCompression = 0;
        }
    }
    t.h.biSize = sizeof t.h;
    if (!dib_head((const uint8_t *)&t, &d)) {
        GuiFree(raw);
        return 0;
    }
    w = d.w < m->w ? d.w : m->w;
    for (y = 0; y < n; y++) {
        const uint8_t *q = (const uint8_t *)bits + y * d.stride;
        uint32_t was = 0;
        int r = m->h - 1 - start - y;
        if (r < 0 || r >= m->h)
            continue;
        for (x = 0; x < w; x++) {
            uint32_t c = dib_at(&d, q, x);
            if (cubed(m))
                v = raster(c, x, r);
            else if (!x || c != was) {
                v = b_color(m, was = c);
                if (m->pal[v] != c) {   /* kein Platz mehr: diesen Streifen noch einmal */
                    cube(m);
                    y = -1;
                    break;
                }
            }
            m->px[r * m->w + x] = v;
        }
    }
    GuiFree(raw);
    return n;
}
int GetDIBits(HDC h, HBITMAP bm, int start, int n, void *bits, BITMAPINFO *bi, UINT use)
{
    static const uint32_t vga[16] = { 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080,
        0x808080, 0xC0C0C0, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF };
    struct bmp *m = bmp_of(bm);
    int b = bi->bmiHeader.biBitCount, x, y, i, k, stride;
    uint32_t *pal = (uint32_t *)bi->bmiColors;
    uint8_t to[256];
    (void)h, (void)use;
    if (!m || (b != 1 && b != 4 && b != 8 && b != 24))
        return 0;
    if (b == 8) {
        memset(pal, 0, 1024);
        memcpy(pal, m->pal, (unsigned)m->n * 4);
    } else if (b < 8) {                 /* die naechste der festen Farben */
        for (i = 0; i < 1 << b; i++)
            pal[i] = b == 1 ? i ? 0xFFFFFF : 0 : vga[i];
        for (i = 0; i < m->n; i++) {
            unsigned best = ~0U;
            for (k = 0; k < 1 << b; k++) {
                int r = (int)(m->pal[i] >> 16 & 255) - (int)(pal[k] >> 16 & 255),
                    g = (int)(m->pal[i] >> 8 & 255) - (int)(pal[k] >> 8 & 255),
                    l = (int)(m->pal[i] & 255) - (int)(pal[k] & 255);
                unsigned q = (unsigned)(r * r * 3 + g * g * 6 + l * l);
                if (q < best) {
                    best = q;
                    to[i] = (uint8_t)k;
                }
            }
        }
    }
    stride = ((m->w * b + 31) >> 5) * 4;
    for (y = 0; y < n; y++) {
        uint8_t *o = (uint8_t *)bits + y * stride;
        const uint8_t *q = m->px + (m->h - 1 - start - y) * m->w;
        if (m->h - 1 - start - y < 0)
            return y;
        memset(o, 0, (unsigned)stride);
        for (x = 0; x < m->w; x++)
            if (b == 24) {
                uint32_t c = m->pal[q[x]];
                *o++ = (uint8_t)c;
                *o++ = (uint8_t)(c >> 8);
                *o++ = (uint8_t)(c >> 16);
            } else if (b == 8)
                o[x] = q[x];
            else if (b == 4)
                o[x / 2] |= (uint8_t)(to[q[x]] << (x & 1 ? 0 : 4));
            else
                o[x / 8] |= (uint8_t)(to[q[x]] << (7 - (x & 7)));
    }
    return n;
}
int StartDoc(HDC h, const DOCINFO *d) { return GuiStartDoc(h, d->lpszDocName); }

/* --- Bilder in der Zwischenablage: dort liegen sie als CF_DIB, 8 Bit je Punkt ----------- */

static HBITMAP clip_bm;                 /* gilt bis zum naechsten Mal */
static void clip_drop(void)
{
    if (clip_bm)
        GuiDeleteObject(clip_bm);
    clip_bm = 0;
}
BOOL EmptyClipboard(void) { return 1; } /* das Neue ersetzt das Alte */
BOOL IsClipboardFormatAvailable(UINT f) { return GuiIsClipboardFormatAvailable(f == CF_BITMAP ? CF_DIB : f); }
void SetClipboardData(UINT f, HBITMAP b)        /* b gehoert danach der Zwischenablage */
{
    struct bmp *m = f == CF_BITMAP ? bmp_of(b) : 0;
    unsigned n = m ? 40 + 1024 + (((unsigned)m->w + 3) & ~3U) * (unsigned)m->h : 0;
    BITMAPINFO *i = n ? GuiAlloc(n) : 0;
    if (i) {
        memset(i, 0, 40);
        i->bmiHeader.biSize = 40;
        i->bmiHeader.biWidth = m->w;
        i->bmiHeader.biHeight = m->h;
        i->bmiHeader.biPlanes = 1;
        i->bmiHeader.biBitCount = 8;
        i->bmiHeader.biSizeImage = n - 40 - 1024;
        GetDIBits(0, b, 0, m->h, (char *)i + 40 + 1024, i, 0);
        GuiSetClipboardData(CF_DIB, i, n);
        GuiFree(i);
    }
    clip_drop();
    if (m)
        clip_bm = b;
}
HBITMAP GetClipboardData(UINT f)
{
    unsigned n = f == CF_BITMAP ? GuiGetClipboardSize(CF_DIB) : 0;
    uint8_t *p = n ? GuiAlloc(n) : 0;
    struct dib d;
    unsigned at = 0;
    clip_drop();
    if (p && n >= 40 && GuiGetClipboardData(CF_DIB, 0, p, n) == n && dib_head(p, &d))
        at = (unsigned)(d.pal - p) + d.used * 4;
    /* ein anderes Programm hat es abgelegt: nichts glauben */
    if (at && at <= n && (unsigned)d.stride * (unsigned)d.h <= n - at && (clip_bm = bmp_new(d.w, d.h)) != 0)
        SetDIBits(0, clip_bm, 0, d.h, p + at, (BITMAPINFO *)p, 0);
    GuiFree(p);
    return clip_bm;
}
