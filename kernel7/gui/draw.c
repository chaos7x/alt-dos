/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Zeichnen
 *
 * Ein DC kennt den sichtbaren Teil seines Fensters als Rechtecke. Jede Zeichnung
 * geht je Rechteck einmal an den Dienst, meistens ist es nur eins. */
#include "gi.h"

/* --- Objekte ---------------------------------------------------------------------- */

enum { O_FREE, O_BRUSH, O_PEN, O_FONT, O_BMP };
struct obj {
    uint8_t type, stock, none, df;      /* none: zeichnet nichts */
    uint32_t c;
    int w;
    union {
        struct bmp *b;
        struct ttspec *tt;              /* Schrift aus \DOS\FONTS */
    };
};
#define OBASE   64                      /* darunter: Farbe des Systems + 1 */
#define NOBJ    256
static struct obj ob[NOBJ];
#define STOCK(i) (OBASE + (HGDIOBJ)(i))

static struct obj *O(HGDIOBJ h) { return h >= OBASE && h < OBASE + NOBJ ? &ob[h - OBASE] : 0; }
static HGDIOBJ obj_new(uint8_t type)
{
    unsigned i;
    for (i = 20; i < NOBJ; i++)
        if (!ob[i].type) {
            ob[i] = (struct obj){ .type = type };
            return OBASE + i;
        }
    return 0;
}
static void stock(void)
{
    static const uint32_t g[5] = { 0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0 };
    unsigned i;
    if (ob[0].type)
        return;
    for (i = 0; i <= 5; i++)
        ob[i] = (struct obj){ .type = O_BRUSH, .stock = 1, .none = i == 5, .c = i < 5 ? g[i] : 0 };
    for (i = 6; i <= 8; i++)
        ob[i] = (struct obj){ .type = O_PEN, .stock = 1, .none = i == 8,
                              .c = i == 6 ? 0xFFFFFF : 0, .w = 1 };
    for (i = 10; i < 18; i++)
        ob[i] = (struct obj){ .type = O_FONT, .stock = 1,
                              .df = i == 10 ? DF_OEM : i == 11 || i == 16 ? DF_FIXED + 4
                                    : i == 12 ? DF_UI : DF_BOLD };
}
uint32_t sysrgb(int i) { return (unsigned)i < NCOLOR ? look->color[i] : 0; }
DWORD GuiGetSysColor(int i) { return SWAPC(sysrgb(i)); }
int brush_rgb(HBRUSH h, uint32_t *c)
{
    struct obj *o = O(h);
    if (h && h < OBASE) {
        *c = sysrgb((int)h - 1);
        return 1;
    }
    if (!o || o->type != O_BRUSH || o->none)
        return 0;
    *c = o->c;
    return 1;
}
HGDIOBJ GuiGetStockObject(int i) { stock(); return STOCK(i); }
HBRUSH GuiCreateSolidBrush(DWORD c)
{
    HGDIOBJ h = obj_new(O_BRUSH);
    if (h)
        O(h)->c = SWAPC(c);
    return h;
}
HPEN GuiCreatePen(int style, int w, DWORD c)
{
    HGDIOBJ h = obj_new(O_PEN);
    if (h) {
        O(h)->c = SWAPC(c);
        O(h)->w = w < 1 ? 1 : w;
        O(h)->none = style == 5;
    }
    return h;
}
HFONT GuiCreateFontIndirect(const LOGFONT *lf)
{
    HGDIOBJ h = obj_new(O_FONT);
    struct ttspec t;
    int fixed = (lf->lfPitchAndFamily & 3) == 1 || !s_icmp(lf->lfFaceName, "Terminal") ||
                !s_icmp(lf->lfFaceName, "Courier") || !s_icmp(lf->lfFaceName, "Fixedsys");
    if (!h)
        return 0;
    O(h)->df = fixed ? DF_FIXED + 4 : lf->lfWeight > 550 ? DF_BOLD : DF_UI;
    if (tt_spec && tt_spec(lf, &t) && (O(h)->tt = GuiAlloc(sizeof t)) != 0)
        *O(h)->tt = t;
    return h;
}
HBITMAP bmp_new(int w, int h)
{
    HGDIOBJ o;
    struct bmp *b;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096)
        return 0;
    o = obj_new(O_BMP);
    b = o ? GuiAlloc(sizeof *b + (unsigned)w * (unsigned)h) : 0;
    if (b) {
        b->w = w;
        b->h = h;
        b->n = 1;                       /* pal[0] = schwarz */
        O(o)->b = b;
        return o;
    }
    if (o)
        O(o)->type = O_FREE;
    return 0;
}
struct bmp *bmp_of(HBITMAP h)
{
    struct obj *o = O(h);
    return o && o->type == O_BMP ? o->b : 0;
}
HBITMAP GuiCreateCompatibleBitmap(HDC dc, int w, int h) { (void)dc; return bmp_new(w, h); }
BOOL GuiBitmapSize(HBITMAP h, int *w, int *y)
{
    struct obj *o = O(h);
    if (!o || o->type != O_BMP)
        return 0;
    *w = o->b->w;
    *y = o->b->h;
    return 1;
}
void GuiDeleteObject(HGDIOBJ h)
{
    struct obj *o = O(h);
    if (!o || o->stock || !o->type)
        return;
    if (o->type == O_BMP)
        GuiFree(o->b);
    if (o->type == O_FONT)
        GuiFree(o->tt);
    o->type = O_FREE;
}
/* --- DC ----------------------------------------------------------------------------- */

#define NDC     16
static struct dc dcs[NDC];
#define DBASE   0x800

struct dc *DCP(HDC h) { return h >= DBASE && h < DBASE + NDC && dcs[h - DBASE].used ? &dcs[h - DBASE] : 0; }
HDC dc_new(struct wnd *w, int client, const struct rc *lim)
{
    unsigned i;
    struct dc *d;
    stock();
    for (i = 0; i < NDC && dcs[i].used; i++)
        ;
    if (i == NDC)
        return 0;
    d = &dcs[i];
    d->used = 1;
    d->w = w;
    d->prn = 0;
    d->g.n = 0;
    d->ox = d->oy = 0;
    if (w && w != desk) {
        origin(w, &d->ox, &d->oy);
        if (client) {
            d->ox += w->c.x0;
            d->oy += w->c.y0;
        }
        visible(w, &d->g, client);
        if (lim) {
            struct rc l = { lim->x0 + d->ox, lim->y0 + d->oy, lim->x1 + d->ox, lim->y1 + d->oy };
            int k, n = 0;
            for (k = 0; k < d->g.n; k++) {
                struct rc r = d->g.r[k];
                if (cut(&r, &l))
                    d->g.r[n++] = r;
            }
            d->g.n = n;
        }
    } else if (!w) {                    /* Bild im Speicher: der Ausschnitt ist alles */
        d->g.n = 1;
        d->g.r[0] = (struct rc){ -0x8000, -0x8000, 0x8000, 0x8000 };
    }
    d->fg = 0;
    d->bg = 0xFFFFFF;
    d->opaque = 1;
    d->cx = d->cy = 0;
    d->brush = STOCK(WHITE_BRUSH);
    d->pen = STOCK(BLACK_PEN);
    d->font = w && w->font ? w->font : STOCK(SYSTEM_FONT);
    d->bm = 0;
    return DBASE + i;
}
void dc_free(HDC h)
{
    struct dc *d = DCP(h);
    if (d && d->prn)
        prn_free(d);
    if (d)
        d->used = 0;
}
HDC GuiGetDC(HWND h) { return dc_new(W(h), 1, 0); }
void GuiReleaseDC(HWND h, HDC dc) { (void)h; dc_free(dc); }
HDC GuiCreateCompatibleDC(HDC dc) { (void)dc; return dc_new(0, 0, 0); }
void GuiDeleteDC(HDC dc) { dc_free(dc); }

static struct { int16_t x0, y0, x1, y1; } clips[256];   /* so steht es beim Dienst */
void clip_forget(uint8_t wid) { memset(&clips[wid], 0, sizeof clips[0]); }
void clip_to(uint8_t wid, const struct rc *r)
{
    __typeof__(&clips[0]) c = &clips[wid];
    if (!r) {
        if (EMPTY(*c))
            return;
        clip_forget(wid);
        dsp_clip(wid, 0, 0, 0, 0);
    } else if (r->x0 != c->x0 || r->y0 != c->y0 || r->x1 != c->x1 || r->y1 != c->y1) {
        c->x0 = (int16_t)r->x0;
        c->y0 = (int16_t)r->y0;
        c->x1 = (int16_t)r->x1;
        c->y1 = (int16_t)r->y1;
        dsp_clip(wid, r->x0, r->y0, (unsigned)(r->x1 - r->x0), (unsigned)(r->y1 - r->y0));
    }
}
/* Stellt den Ausschnitt fuer eine Zeichnung in b und dem Rechteck i ein. 0 = nichts zu
 * sehen. *wid: Fenster */
static int part(struct dc *d, int i, const struct rc *b, uint8_t *wid)
{
    struct rc r = d->g.r[i];
    if (!cut(&r, b))
        return 0;
    *wid = top_of(d->w)->wid;
    if (r.x0 == b->x0 && r.y0 == b->y0 && r.x1 == b->x1 && r.y1 == b->y1) {
        __typeof__(&clips[0]) c = &clips[*wid]; /* ganz sichtbar: ein enger Ausschnitt muss weg */
        if (!EMPTY(*c) && (c->x0 > b->x0 || c->y0 > b->y0 || c->x1 < b->x1 || c->y1 < b->y1))
            clip_to(*wid, 0);
    } else
        clip_to(*wid, &d->g.r[i]);
    return 1;
}
static struct bmp *mem(struct dc *d) { return d->bm ? O(d->bm)->b : 0; }

void d_fill(struct dc *d, int x, int y, int w, int h, uint32_t c)
{
    struct rc b = { x + d->ox, y + d->oy, x + d->ox + w, y + d->oy + h };
    struct bmp *m = mem(d);
    int i;
    uint8_t id;
    if (w <= 0 || h <= 0)
        return;
    if (d->prn) {
        prn_fill(d, x, y, w, h, c);
        return;
    }
    if (m) {
        if (d->g.n && cut(&b, &d->g.r[0]))
            b_fill(m, &b, c);
        return;
    }
    for (i = 0; i < d->g.n; i++) {
        struct rc r = d->g.r[i];
        if (cut(&r, &b) && part(d, i, &r, &id))
            dsp_fill(id, r.x0, r.y0, (unsigned)(r.x1 - r.x0), (unsigned)(r.y1 - r.y0), c);
    }
}
void d_edge(struct dc *d, int x, int y, int w, int h, uint32_t c)
{
    d_fill(d, x, y, w, 1, c);
    d_fill(d, x, y + h - 1, w, 1, c);
    d_fill(d, x, y + 1, 1, h - 2, c);
    d_fill(d, x + w - 1, y + 1, 1, h - 2, c);
}
void d_box(struct dc *d, int x, int y, int w, int h, int sunk)
{
    uint32_t a = sunk ? look->shadow : look->light, b = sunk ? look->light : look->shadow;
    d_fill(d, x, y, w, 1, a);
    d_fill(d, x, y, 1, h, a);
    d_fill(d, x, y + h - 1, w, 1, b);
    d_fill(d, x + w - 1, y, 1, h, b);
}
int pen_rgb(HPEN h, uint32_t *c)
{
    struct obj *o = O(h);
    if (!o || o->none)
        return 0;
    *c = o->c;
    return 1;
}
int pen_w(HPEN h) { return O(h) ? O(h)->w : 1; }
#define ISFIX(f) ((f) == DF_FIXED || (f) == DF_OEM)
int font_h(unsigned df) { return df >= FT ? tt_height(df) : ISFIX(df) ? 16 : DF_UI_H; }
unsigned font_df(HFONT f)
{
    struct obj *o = O(f);
    if (o && o->type == O_FONT && o->tt)
        return tt_use(o->tt);
    return !o || o->type != O_FONT ? UF : o->df == DF_FIXED + 4 ? DF_FIXED : o->df;
}
static unsigned dc_df(struct dc *d)     /* Schrift des DC; der Drucker hat nur skalierbare */
{
    unsigned f = font_df(d->font);
    return d->prn && f < FT ? prn_font(d) : f;
}
int text_w(const char *s, int n, unsigned font)
{
    int w = 0;
    if (n < 0)
        n = s_len(s);
    if (font >= FT)
        return tt_width(font, s, n);
    if (ISFIX(font))
        return n * 8;
    while (n--)
        w += ui_width[font - 1][GLYPH(*s++)];
    return w;
}
void d_text(struct dc *d, int x, int y, const char *s, int n, unsigned font, uint32_t fg,
            uint32_t bg)
{
    char b[260];
    int i;
    unsigned df = font == DF_OEM ? DF_FIXED : font;
    struct rc r;
    uint8_t id;
    if (n < 0)
        n = s_len(s);
    if (d->prn) {
        prn_text_out(d, x, y, s, n, font, fg, bg);
        return;
    }
    if (font >= FT) {
        tt_text(d, x, y, s, n, font, fg, bg);
        return;
    }
    while (n > 0) {
        int k = n < 256 ? n : 256;
        r = (struct rc){ x + d->ox, y + d->oy, 0, y + d->oy + font_h(font) };
        r.x1 = r.x0 + text_w(s, k, font);
        for (i = 0; i < k; i++)
            if (!(b[i] = font == DF_OEM ? s[i] : (char)GLYPH(s[i])))
                b[i] = ' ';
        b[k] = 0;
        if (mem(d) && d->g.n)
            b_text(mem(d), &r, &d->g.r[0], b, fg, bg, df);
        else
        for (i = 0; i < d->g.n; i++)
            if (part(d, i, &r, &id))
                dsp_label(id, r.x0, r.y0, b, fg, bg, df);
        x += r.x1 - r.x0;
        s += k;
        n -= k;
    }
}
void d_mono(struct dc *d, int x, int y, int w, int h, const uint8_t *p, int stride, uint32_t fg)
{
    struct rc r = { x + d->ox, y + d->oy, x + d->ox + w, y + d->oy + h };
    int i;
    uint8_t id;
    if (d->prn)
        prn_mono(d, x, y, w, h, p, stride, fg);
    else if (mem(d)) {
        if (d->g.n)
            b_mono(mem(d), x + d->ox, y + d->oy, w, h, &d->g.r[0], p, stride, fg);
    } else
        for (i = 0; i < d->g.n; i++)
            if (part(d, i, &r, &id))
                dsp_mono(id, r.x0, r.y0, (unsigned)w, (unsigned)h, p, (unsigned)stride, fg, DC_NONE);
}
static int amp_strip(char *b, const char *s, int max, int *at)
{
    int n = 0;
    *at = -1;
    for (; *s && n < max - 1; s++) {
        if (*s == '&') {
            if (s[1] != '&') {
                if (*at < 0)
                    *at = n;
                continue;
            }
            s++;
        }
        b[n++] = *s;
    }
    b[n] = 0;
    return n;
}
int amp_w(const char *s, unsigned font)
{
    char b[1024];
    int at, n = amp_strip(b, s, sizeof b, &at);
    return text_w(b, n, font);
}
void d_amp(struct dc *d, int x, int y, const char *s, unsigned font, uint32_t fg)
{
    char b[1024];
    int at, n = amp_strip(b, s, sizeof b, &at);
    d_text(d, x, y, b, n, font, fg, DC_NONE);
    if (at >= 0 && at < n)
        d_fill(d, x + text_w(b, at, font), y + (font >= FT ? tt_ascent(font) + 1 : ISFIX(font) ? 14 : 13),
               text_w(b + at, 1, font) - 1, 1, fg);
}

/* --- Aufrufe -------------------------------------------------------------------------- */

HGDIOBJ GuiSelectObject(HDC dc, HGDIOBJ h)
{
    struct dc *d = DCP(dc);
    struct obj *o = O(h);
    HGDIOBJ was, *p;
    if (!d || !o)
        return 0;
    p = o->type == O_BRUSH ? &d->brush : o->type == O_PEN ? &d->pen : o->type == O_FONT ? &d->font
        : o->type == O_BMP ? &d->bm : 0;
    if (!p)
        return 0;
    was = *p;
    *p = h;
    return was;
}
void GuiSelectObjectB(HDC dc, HGDIOBJ h) { GuiSelectObject(dc, h); }
void GuiSetTextColor(HDC dc, DWORD c) { if (DCP(dc)) DCP(dc)->fg = SWAPC(c); }
void GuiSetBkColor(HDC dc, DWORD c) { if (DCP(dc)) DCP(dc)->bg = SWAPC(c); }
void GuiSetBkMode(HDC dc, int m) { if (DCP(dc)) DCP(dc)->opaque = m == OPAQUE; }
void GuiFillRect(HDC dc, const RECT *r, HBRUSH b)
{
    uint32_t c;
    if (DCP(dc) && brush_rgb(b, &c))
        d_fill(DCP(dc), r->left, r->top, r->right - r->left, r->bottom - r->top, c);
}
void GuiFrameRect(HDC dc, const RECT *r, HBRUSH b)
{
    uint32_t c;
    if (DCP(dc) && brush_rgb(b, &c))
        d_edge(DCP(dc), r->left, r->top, r->right - r->left, r->bottom - r->top, c);
}
void GuiInvertRect(HDC dc, const RECT *r)
{
    struct dc *d = DCP(dc);
    struct rc q;
    int i;
    uint8_t id;
    if (!d || d->prn)                   /* Papier laesst sich nicht umkehren */
        return;
    q = (struct rc){ r->left + d->ox, r->top + d->oy, r->right + d->ox, r->bottom + d->oy };
    if (mem(d)) {
        if (d->g.n && cut(&q, &d->g.r[0]))
            b_invert(mem(d), &q);
    } else
        for (i = 0; i < d->g.n; i++)
            if (part(d, i, &q, &id))
                dsp_invert(id, q.x0, q.y0, (unsigned)(q.x1 - q.x0), (unsigned)(q.y1 - q.y0));
}
void GuiDrawFocusRect(HDC dc, const RECT *r)
{
    static const uint8_t p[32] = { 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA,
        0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA,
        0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA };
    static const uint8_t v[32] = { 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0,
        0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0 };
    struct dc *d = DCP(dc);
    int i, w = r->right - r->left, h = r->bottom - r->top, k;
    if (!d || w <= 0 || h <= 0)
        return;
    for (i = 0; i < w; i += k) {
        k = w - i < 256 ? w - i : 256;
        d_mono(d, r->left + i, r->top, k, 1, p, 32, d->fg);
        d_mono(d, r->left + i, r->bottom - 1, k, 1, p, 32, d->fg);
    }
    for (i = 0; i < h; i += k) {
        k = h - i < 32 ? h - i : 32;
        d_mono(d, r->left, r->top + i, 1, k, v, 1, d->fg);
        d_mono(d, r->right - 1, r->top + i, 1, k, v, 1, d->fg);
    }
}
void GuiTextOut(HDC dc, int x, int y, const char *s, int n)
{
    struct dc *d = DCP(dc);
    if (d)
        d_text(d, x, y, s, n, dc_df(d), d->fg, d->opaque ? d->bg : DC_NONE);
}
void GuiExtTextOut(HDC dc, int x, int y, WORD fl, const RECT *r, const char *s, int n)
{
    struct dc *d = DCP(dc);
    struct rgn g;
    if (!d)
        return;
    if (fl & ETO_OPAQUE)
        d_fill(d, r->left, r->top, r->right - r->left, r->bottom - r->top, d->bg);
    if (!s || !n)
        return;
    g = d->g;
    if (fl & ETO_CLIPPED) {
        struct rc c = { r->left + d->ox, r->top + d->oy, r->right + d->ox, r->bottom + d->oy };
        int i, k = 0;
        for (i = 0; i < g.n; i++) {
            struct rc a = g.r[i];
            if (cut(&a, &c))
                d->g.r[k++] = a;
        }
        d->g.n = k;
    }
    d_text(d, x, y, s, n, dc_df(d), d->fg,
           fl & ETO_OPAQUE || !d->opaque ? DC_NONE : d->bg);
    d->g = g;
}
DWORD GuiGetTextExtent(HDC dc, const char *s, int n)
{
    unsigned f = DCP(dc) ? dc_df(DCP(dc)) : UF;
    return MAKELONG(text_w(s, n, f), font_h(f));
}
void GuiGetTextMetrics(HDC dc, TEXTMETRIC *tm)
{
    unsigned f = DCP(dc) ? dc_df(DCP(dc)) : UF;
    int i, w = 0, m = 0;
    memset(tm, 0, sizeof *tm);
    tm->tmFirstChar = 32;
    tm->tmLastChar = 255;
    tm->tmBreakChar = 32;
    tm->tmDigitizedAspectX = tm->tmDigitizedAspectY = 96;
    if (f >= FT) {
        tt_metrics(f, tm);
        return;
    }
    for (i = 32; i < 127; i++) {
        int k = ISFIX(f) ? 8 : ui_width[f - 1][i];
        w += k;
        m = k > m ? k : m;
    }
    tm->tmHeight = font_h(f);
    tm->tmDescent = 3;
    tm->tmAscent = tm->tmHeight - 3;
    tm->tmAveCharWidth = w / 95;
    tm->tmMaxCharWidth = m;
    tm->tmWeight = f == DF_BOLD ? FW_BOLD : FW_NORMAL;
    tm->tmPitchAndFamily = ISFIX(f) ? 0 : 1;
}
void GuiGetCharWidth(HDC dc, WORD a, WORD b, int *p)
{
    unsigned f = DCP(dc) ? dc_df(DCP(dc)) : UF;
    if (f >= FT) {
        for (; a <= b; a++) {
            char c = (char)a;
            *p++ = tt_width(f, &c, 1);
        }
        return;
    }
    for (; a <= b; a++)
        *p++ = ISFIX(f) ? 8 : ui_width[f - 1][GLYPH(a)];
}
/* eine Zeile ab s: Zeichen darin, *next = Anfang der naechsten */
static int line_of(const char *s, int n, int w, unsigned f, int wrap, int *next)
{
    int i, last = -1, x = 0;
    for (i = 0; i < n; i++) {
        if (s[i] == '\r' || s[i] == '\n') {
            *next = i + (s[i] == '\r' && i + 1 < n && s[i + 1] == '\n' ? 2 : 1);
            return i;
        }
        x += text_w(s + i, 1, f);
        if (wrap && x > w && i) {
            if (s[i] == ' ')
                last = i;
            if (last > 0) {
                *next = last + 1;
                return last;
            }
        }
        if (s[i] == ' ')
            last = i;
    }
    *next = n;
    return n;
}
#ifndef DT_NOCLIP
#define DT_NOCLIP 0x100
#endif
/* Ausschnitt auf c verkleinern; 0 = es bleibt nichts */
static int narrow(struct dc *d, const RECT *c)
{
    struct rc a = { c->left + d->ox, c->top + d->oy, c->right + d->ox, c->bottom + d->oy };
    int i, n = 0;
    if (mem(d) && !d->g.n) {
        d->g.n = 1;
        d->g.r[0] = a;
        return a.x0 < a.x1;
    }
    for (i = 0; i < d->g.n; i++) {
        struct rc b = d->g.r[i];
        if (cut(&b, &a))
            d->g.r[n++] = b;
    }
    return d->g.n = n;
}
int GuiDrawText(HDC dc, const char *s, int n, RECT *r, WORD fmt)
{
    struct dc *d = DCP(dc);
    unsigned f = d ? dc_df(d) : UF;
    int h = font_h(f), y = r->top, w = r->right - r->left, k, nx, best = 0;
    if (n < 0)
        n = s_len(s);
    if (fmt & DT_SINGLELINE && fmt & DT_VCENTER)
        y += (r->bottom - r->top - h) / 2;
    if (fmt & DT_SINGLELINE && fmt & 8)
        y = r->bottom - h;
    while (n > 0) {
        char b[1024];
        int x = r->left, tw;
        k = fmt & DT_SINGLELINE ? (nx = n, n) : line_of(s, n, w, f, (fmt & DT_WORDBREAK) != 0, &nx);
        k = k > (int)sizeof b - 1 ? (int)sizeof b - 1 : k;
        memcpy(b, s, (unsigned)k);
        b[k] = 0;
        tw = fmt & DT_NOPREFIX ? text_w(b, k, f) : amp_w(b, f);
        best = tw > best ? tw : best;
        if (fmt & DT_CENTER)
            x += (w - tw) / 2;
        else if (fmt & DT_RIGHT)
            x = r->right - tw;
        if (d && !(fmt & DT_CALCRECT)) {
            RECT c = { r->left, y, r->right, y + h };
            struct rgn all;
            int over = tw > w && !(fmt & DT_NOCLIP) && !d->prn;
            if (over) {
                all = d->g;
                if (!narrow(d, &c))
                    goto next;
            }
            if (d->opaque)
                d_fill(d, x, y, tw, h, d->bg);
            if (fmt & DT_NOPREFIX)
                d_text(d, x, y, b, k, f, d->fg, DC_NONE);
            else
                d_amp(d, x, y, b, f, d->fg);
        next:
            if (over)
                d->g = all;
        }
        s += nx;
        n -= nx;
        y += h;
    }
    if (fmt & DT_CALCRECT) {
        r->right = r->left + best;
        r->bottom = y;
    }
    return y - r->top;
}
void GuiDrawTextB(HDC dc, const char *s, int n, const RECT *r, WORD fmt)
{
    RECT t = *r;
    GuiDrawText(dc, s, n, &t, fmt & ~(WORD)DT_CALCRECT);
}
void GuiMoveTo(HDC dc, int x, int y)
{
    if (DCP(dc)) {
        DCP(dc)->cx = x;
        DCP(dc)->cy = y;
    }
}
void GuiLineTo(HDC dc, int x, int y)    /* ohne den letzten Punkt */
{
    struct dc *d = DCP(dc);
    struct obj *o;
    int dx, dy, sx, sy, e, a, b;
    if (!d)
        return;
    o = O(d->pen);
    a = d->cx;
    b = d->cy;
    d->cx = x;
    d->cy = y;
    if (!o || o->none)
        return;
    if (o->w > 1) {                     /* breit: Quadrate um jeden Punkt, auch den letzten */
        int h = o->w / 2, k = a == x || b == y;
        if (k) {
            int l = a < x ? a : x, t = b < y ? b : y;
            d_fill(d, l - h, t - h, a + x - 2 * l + o->w, b + y - 2 * t + o->w, o->c);
            return;
        }
        d_fill(d, x - h, y - h, o->w, o->w, o->c);
    }
    if (a == x || b == y) {
        int x0 = a < x ? a : x + (a != x), y0 = b < y ? b : y + (b != y);
        d_fill(d, x0, y0, a == x ? 1 : (a < x ? x - a : a - x), b == y ? 1 : (b < y ? y - b : b - y), o->c);
        return;
    }
    dx = x > a ? x - a : a - x;
    dy = y > b ? y - b : b - y;
    sx = x > a ? 1 : -1;
    sy = y > b ? 1 : -1;
    e = dx - dy;
    while (a != x || b != y) {
        int e2 = 2 * e;
        d_fill(d, a - o->w / 2, b - o->w / 2, o->w, o->w, o->c);
        if (e2 > -dy) { e -= dy; a += sx; }
        if (e2 < dx) { e += dx; b += sy; }
    }
}
void GuiRectangle(HDC dc, int l, int t, int r, int b)
{
    struct dc *d = DCP(dc);
    uint32_t c;
    struct obj *o;
    if (!d)
        return;
    o = O(d->pen);
    if (brush_rgb(d->brush, &c))
        d_fill(d, l + 1, t + 1, r - l - 2, b - t - 2, c);
    if (o && !o->none && o->w > 1) {
        int p = o->w, h = p / 2;
        d_fill(d, l - h, t - h, r - l - 1 + p, p, o->c);
        d_fill(d, l - h, b - 1 - h, r - l - 1 + p, p, o->c);
        d_fill(d, l - h, t - h, p, b - t - 1 + p, o->c);
        d_fill(d, r - 1 - h, t - h, p, b - t - 1 + p, o->c);
    } else if (o && !o->none)
        d_edge(d, l, t, r - l, b - t, o->c);
}
void GuiSetPixel(HDC dc, int x, int y, DWORD c) { if (DCP(dc)) d_fill(DCP(dc), x, y, 1, 1, SWAPC(c)); }
void GuiPatBlt(HDC dc, int x, int y, int w, int h, DWORD rop)
{
    struct dc *d = DCP(dc);
    uint32_t c = 0;
    if (!d)
        return;
    if (rop == WHITENESS)
        c = 0xFFFFFF;
    else if (rop == DSTINVERT || rop == PATINVERT) {
        RECT r = { x, y, x + w, y + h };
        GuiInvertRect(dc, &r);
        return;
    }
    else if (rop != BLACKNESS && !brush_rgb(d->brush, &c))
        return;
    d_fill(d, x, y, w, h, c);
}
void d_pic(struct dc *d, int x, int y, int w, int h, const uint8_t *px, int stride,
           const uint32_t *pal)
{
    struct rc r = { x + d->ox, y + d->oy, x + d->ox + w, y + d->oy + h };
    int i;
    uint8_t id;
    if (w <= 0 || h <= 0)
        return;
    if (d->prn) {
        prn_pic(d, x, y, w, h, px, stride, pal);
        return;
    }
    if (mem(d)) {
        if (d->g.n)
            b_pic(mem(d), &r, &d->g.r[0], px, stride, pal);
        return;
    }
    for (i = 0; i < d->g.n; i++) {
        struct rc q = d->g.r[i];
        if (cut(&q, &r) && part(d, i, &r, &id)) /* nur die Zeilen, die man sieht */
            dsp_runs(id, r.x0, q.y0, (unsigned)w, (unsigned)(q.y1 - q.y0),
                     px + (q.y0 - r.y0) * stride, (unsigned)stride, pal);
    }
}
/* mehr als 256 Farben: geht nur ins Fenster, im Speicher haben Bilder Nummern */
int d_true(struct dc *d, int x, int y, int w, int h, const uint32_t *px)
{
    struct rc r = { x + d->ox, y + d->oy, x + d->ox + w, y + d->oy + h };
    int i;
    uint8_t id;
    if (d->prn) {
        prn_rgb(d, x, y, w, h, px);
        return 1;
    }
    if (mem(d))
        return 0;
    for (i = 0; i < d->g.n; i++) {
        struct rc q = d->g.r[i];
        if (cut(&q, &r) && part(d, i, &r, &id))
            dsp_image(id, r.x0, q.y0, (unsigned)w, (unsigned)(q.y1 - q.y0), px + (q.y0 - r.y0) * w,
                      (unsigned)w);
    }
    return 1;
}
void GuiBitBlt(HDC dc, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop)
{
    struct dc *d = DCP(dc), *s = DCP(src);
    struct bmp *m = s ? mem(s) : 0;
    (void)rop;                          /* nur SRCCOPY */
    if (!d || !m)
        return;
    sx += s->ox;
    sy += s->oy;
    if (sx < 0) { w += sx; x -= sx; sx = 0; }
    if (sy < 0) { h += sy; y -= sy; sy = 0; }
    w = sx + w > m->w ? m->w - sx : w;
    h = sy + h > m->h ? m->h - sy : h;
    d_pic(d, x, y, w, h, m->px + sy * m->w + sx, m->w, m->pal);
}
int GuiGetDeviceCaps(HDC dc, int i)
{
    if (DCP(dc) && DCP(dc)->prn)
        return prn_caps(DCP(dc), i);
    return i == HORZRES ? GuiGetSystemMetrics(SM_CXSCREEN) : i == VERTRES
           ? GuiGetSystemMetrics(SM_CYSCREEN) : i == BITSPIXEL ? 24 : i == PLANES ? 1
           : i == NUMCOLORS ? -1 : i == LOGPIXELSX || i == LOGPIXELSY ? 96 : 0;
}
/* Symbole sind Zeiger auf struct symbol; 0 zeichnet das des Programms */
void GuiDrawIcon(HDC dc, int x, int y, HICON h)
{
    struct dc *d = DCP(dc);
    const struct symbol *s = h ? GUI_PTR(h) : &dsp_about ? dsp_about.sym : 0;
    struct rc r;
    int i;
    uint8_t id;
    if (!d || !s || d->prn)
        return;
    if (mem(d)) {
        if (d->g.n)
            b_icon(mem(d), x + d->ox, y + d->oy, &d->g.r[0], s);
        return;
    }
    r = (struct rc){ x + d->ox, y + d->oy, x + d->ox + 32, y + d->oy + 32 };
    for (i = 0; i < d->g.n; i++)
        if (part(d, i, &r, &id))
            dsp_icon(id, r.x0, r.y0, s);
}
/* nur die eigenen Symbole, die im Programm stecken */
HICON GuiExtractIcon(const char *file, WORD i)
{
    (void)file;
    return &dsp_about ? (HICON)(uintptr_t)&dsp_about.sym[i] : 0;
}
HICON GuiLoadIcon(WORD id) { (void)id; return 0; }
void GuiDestroyIcon(HICON i) { (void)i; }
/* der Dienst hat bisher nur den Pfeil */
HCURSOR GuiLoadCursor(WORD id) { return id; }
void GuiSetCursor(HCURSOR c) { (void)c; }
void GuiShowCursor(BOOL on) { (void)on; }

/* --- Rollbalken ---------------------------------------------------------------------------- */

static void sfill(struct dc *d, int x, int y, int at, int len, int from, int thick, int across, uint32_t c)
{
    if (across)
        d_fill(d, x + at, y + from, len, thick, c);
    else
        d_fill(d, x + from, y + at, thick, len, c);
}
static void arrow(struct dc *d, int x, int y, int k)
{
    static const uint8_t a[4][8] = {
        { 0x10, 0x38, 0x7C, 0xFE, 0x38, 0x38, 0x38, 0 }, { 0x38, 0x38, 0x38, 0xFE, 0x7C, 0x38, 0x10, 0 },
        { 0x10, 0x30, 0x7E, 0xFE, 0x7E, 0x30, 0x10, 0 }, { 0x10, 0x18, 0xFC, 0xFE, 0xFC, 0x18, 0x10, 0 } };
    d_fill(d, x, y, SBW, SBW, look->face);
    d_edge(d, x, y, SBW, SBW, look->frame);
    d_box(d, x + 1, y + 1, SBW - 2, SBW - 2, 0);
    d_mono(d, x + 5, y + 5, 8, 8, a[k], 1, look->face_text);
}
static int thumb_at(const struct sb *s, int len)
{
    int way = len - 3 * SBW + 2;
    return s->hi > s->lo && way > 0 ? (int)((int64_t)way * (s->pos - s->lo) / (s->hi - s->lo)) + SBW - 1 : -1;
}
void d_sb(struct dc *d, int x, int y, int len, int across, const struct sb *s)
{
    int t = thumb_at(s, len), e = len - SBW;
    if (len < 2 * SBW) {
        sfill(d, x, y, 0, len, 0, SBW, across, look->face);
        return;
    }
    arrow(d, x, y, across ? 2 : 0);
    arrow(d, across ? x + e : x, across ? y : y + e, across ? 3 : 1);
    sfill(d, x, y, SBW, e - SBW, 0, 1, across, look->frame);
    sfill(d, x, y, SBW, e - SBW, SBW - 1, 1, across, look->frame);
    if (t < 0)
        sfill(d, x, y, SBW, e - SBW, 1, SBW - 2, across, look->scroll);
    else {
        int tx = across ? x + t : x, ty = across ? y : y + t;
        sfill(d, x, y, SBW, t - SBW, 1, SBW - 2, across, look->scroll);
        sfill(d, x, y, t + SBW, e - t - SBW, 1, SBW - 2, across, look->scroll);
        d_fill(d, tx, ty, SBW, SBW, look->face);
        d_edge(d, tx, ty, SBW, SBW, look->frame);
        d_box(d, tx + 1, ty + 1, SBW - 2, SBW - 2, 0);
    }
}
static void sb_msg(struct wnd *w, int bar, int across, int code, int pos)
{
    HWND h = w->h, to = bar == SB_CTL ? GuiGetParent(h) : h;
    send(to, across ? WM_HSCROLL : WM_VSCROLL, (WORD)code, MAKELONG(pos, bar == SB_CTL ? h : 0));
    if (W(h))
        GuiUpdateWindow(h);
    if (W(to))
        GuiUpdateWindow(to);
}
/* x, y: Ecke der Leiste ab der des Fensters, mx, my: Zeiger ebenso */
void sb_track(struct wnd *w, struct sb *s, int bar, int x, int y, int len, int across, int mx, int my)
{
    int at = across ? mx - x : my - y, t = thumb_at(s, len), code, grab, bx, by, last = s->pos;
    HWND h = w->h;
    uint32_t due = ms_now() + 300;
    MSG m;
    if (s->hi <= s->lo)
        return;
    bx = m_x - mx + x;                  /* Leiste am Bildschirm */
    by = m_y - my + y;
    code = at < SBW ? SB_LINEUP : at >= len - SBW ? SB_LINEDOWN : at < t ? SB_PAGEUP
           : at >= t + SBW ? SB_PAGEDOWN : SB_THUMBTRACK;
    grab = at - t;
    GuiSetCapture(h);
    if (code != SB_THUMBTRACK)
        sb_msg(w, bar, across, code, 0);
    while (W(h) == w && m_buttons & 1 && h_capture == h) {
        int in, now;
        pump(code == SB_THUMBTRACK ? NK_FOREVER : 50);
        while (GuiPeekMessage(&m, h, WM_MOUSEMOVE, WM_MBUTTONDBLCLK, PM_REMOVE))
            ;
        if (W(h) != w)
            return;
        at = across ? m_x - bx : m_y - by;
        in = across ? m_y - by : m_x - bx;
        if (code == SB_THUMBTRACK) {
            int way = len - 3 * SBW + 2, p = at - grab - SBW + 1;
            p = p < 0 ? 0 : p > way ? way : p;
            now = in < -100 || in > SBW + 100 ? last
                  : s->lo + (int)(((int64_t)p * (s->hi - s->lo) + way / 2) / (way ? way : 1));
            if (now != s->pos)
                sb_msg(w, bar, across, SB_THUMBTRACK, now);
        } else if ((int32_t)(ms_now() - due) >= 0) {
            t = thumb_at(s, len);
            now = at < 0 || at >= len || in < 0 || in >= SBW ? -1 : at < SBW ? SB_LINEUP
                  : at >= len - SBW ? SB_LINEDOWN : at < t ? SB_PAGEUP : at >= t + SBW ? SB_PAGEDOWN : -1;
            if (now == code)
                sb_msg(w, bar, across, code, 0);
            due = ms_now() + 50;
        }
    }
    if (W(h) != w)
        return;
    if (h_capture == h)
        GuiReleaseCapture();
    if (code == SB_THUMBTRACK)
        sb_msg(w, bar, across, SB_THUMBPOSITION, s->pos);
    if (W(h) == w)
        sb_msg(w, bar, across, SB_ENDSCROLL, 0);
}

/* --- Rahmen eines Fensters ---------------------------------------------------------------------- */

static void pic(struct dc *d, int x, int y, int n)
{
    static const uint8_t p[][8] = LOOK_PICS;
    d_mono(d, x, y, 8, 8, p[n], 1, look->face_text);
}
#define CB      18                      /* Kaestchen im Titel */
void nc_paint(struct wnd *w)
{
    HDC h = dc_new(w, 0, 0);
    struct dc *d = DCP(h);
    int cw = w->c.x1 - w->c.x0, ch = w->c.y1 - w->c.y0;
    if (!d)
        return;
    if (w->parent == desk && !w->popup) {
        if (w->c.y0)
            menubar_paint(w, d);
    } else if (w->mini) {
        send(w->parent->h, WM_USER + 1, w->h, h);       /* MDI: Symbol */
        dc_free(h);
        return;
    } else if (w->c.y0 >= CAPH) {       /* Fenster im Fenster */
        int on = w->parent->mdi_active == w->h && top_of(w)->active, y = FRW, tw;
        uint32_t c = on ? look->on : look->off, f = on ? look->edge : look->edge_off;
        char b[256];
        int room = w->w - 2 * FRW - 3 * CB - 4;
        d_edge(d, 0, 0, w->w, w->h_, look->frame);
        d_edge(d, 1, 1, w->w - 2, w->h_ - 2, f);
        d_edge(d, 2, 2, w->w - 4, w->h_ - 4, f);
        d_edge(d, 3, 3, w->w - 6, w->h_ - 6, look->frame);
        d_fill(d, FRW, y, w->w - 2 * FRW, CB, c);
        d_fill(d, FRW, y + CB, w->w - 2 * FRW, 1, look->frame);
        d_fill(d, FRW, y, CB, CB, look->face);
        d_edge(d, FRW + 4, y + 7, 10, 4, look->frame);
        d_fill(d, FRW + 5, y + 8, 8, 2, look->light);
        d_fill(d, FRW + CB, y, 1, CB, look->frame);
        d_fill(d, w->w - FRW - 2 * CB - 1, y, 1, CB, look->frame);
        d_fill(d, w->w - FRW - CB - 1, y, 1, CB, look->frame);
        d_fill(d, w->w - FRW - 2 * CB, y, CB - 1, CB, look->face);
        d_fill(d, w->w - FRW - CB, y, CB, CB, look->face);
        d_box(d, w->w - FRW - 2 * CB, y, CB - 1, CB, 0);
        d_box(d, w->w - FRW - CB, y, CB, CB, 0);
        pic(d, w->w - FRW - 2 * CB + 5, y + 5, look->nt ? LP_NT + LP_MINI : LP_MINI);
        pic(d, w->w - FRW - CB + 5, y + 5, look->nt ? LP_NT + LP_ZOOM : LP_ZOOM);
        s_cpy(b, w->text, sizeof b);
        while (*b && text_w(b, -1, DF_BOLD) > room)
            b[s_len(b) - 1] = 0;
        tw = text_w(b, -1, DF_BOLD);
        d_text(d, FRW + CB + 4 + (look->nt ? (room - tw) / 2 : 0), y + 2, b, -1, DF_BOLD,
               on ? look->on_text : look->off_text, DC_NONE);
    } else if (w->c.x0) {
        if (w->parent->dlg && !w->popup)
            d_box(d, 0, 0, w->w, w->h_, 1);
        else
            d_edge(d, 0, 0, w->w, w->h_, look->frame);
    }
    if (w->style & WS_VSCROLL)
        d_sb(d, w->c.x1 - 1 + (w->c.x0 ? 1 : 0), w->c.y0 - (w->c.x0 == 1), ch + (w->c.x0 == 1 ? 2 : 0) +
             (w->style & WS_HSCROLL ? -(w->c.x0 == 1) : 0), 0, &w->sb[SB_VERT]);
    if (w->style & WS_HSCROLL)
        d_sb(d, w->c.x0 - (w->c.x0 == 1), w->c.y1 - 1 + (w->c.x0 ? 1 : 0), cw + (w->c.x0 == 1 ? 2 : 0) +
             (w->style & WS_VSCROLL ? -(w->c.x0 == 1) : 0), 1, &w->sb[SB_HORZ]);
    if ((w->style & (WS_VSCROLL | WS_HSCROLL)) == (WS_VSCROLL | WS_HSCROLL))
        d_fill(d, w->c.x1, w->c.y1, SBW, SBW, look->face);
    dc_free(h);
}

/* --- Maus auf dem Rahmen ---------------------------------------------------------------------------- */

static void drag_loop(struct wnd *w, int edges)         /* 0 = verschieben, sonst 1 2 4 8 */
{
    HWND h = w->h;
    int gx = m_x, gy = m_y, x = w->x, y = w->y, cx = w->w, cy = w->h_, lx = gx, ly = gy;
    MSG m;
    GuiSetCapture(h);
    while (W(h) == w && m_buttons & 1 && h_capture == h) {
        pump(NK_FOREVER);
        while (GuiPeekMessage(&m, h, WM_MOUSEMOVE, WM_MBUTTONDBLCLK, PM_REMOVE))
            ;
        if (W(h) != w || (m_x == lx && m_y == ly))
            continue;
        lx = m_x;
        ly = m_y;
        if (!edges) {
            int ny = y + ly - gy;
            place(w, x + lx - gx, ny < 0 ? 0 : ny, cx, cy);
        } else {
            int dx = lx - gx, dy = ly - gy, a = x, b = y, c = cx, e = cy;
            if (edges & 1) { a += dx; c -= dx; }
            if (edges & 4) c += dx;
            if (edges & 2) { b += dy; e -= dy; }
            if (edges & 8) e += dy;
            if (c < 110) { if (edges & 1) a -= 110 - c; c = 110; }
            if (e < 50) { if (edges & 2) b -= 50 - e; e = 50; }
            place(w, a, b, c, e);
        }
        while (GuiPeekMessage(&m, 0, WM_PAINT, WM_PAINT, PM_REMOVE))
            GuiDispatchMessage(&m);
    }
    if (W(h) == w && h_capture == h)
        GuiReleaseCapture();
}
int nc_mouse(struct wnd *w, int x, int y, unsigned msg)
{
    int down = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK, dbl = msg == WM_LBUTTONDBLCLK;
    int b1 = w->c.x0 == 1, cw = w->c.x1 - w->c.x0, ch = w->c.y1 - w->c.y0;
    if (!down)
        return 0;
    if (w->parent == desk && !w->popup && y < w->c.y0)
        return menubar_mouse(w, x, y);
    if (w->mini) {
        if (dbl)
            mdi_sys(w, SC_RESTORE);
        else
            drag_loop(w, 0);
        return 1;
    }
    if (w->style & WS_VSCROLL && x >= w->c.x1 && y < w->c.y1) {
        sb_track(w, &w->sb[SB_VERT], SB_VERT, w->c.x1 - 1 + (w->c.x0 != 0), w->c.y0 - b1, ch + 2 * b1, 0, x, y);
        return 1;
    }
    if (w->style & WS_HSCROLL && y >= w->c.y1 && x < w->c.x1) {
        sb_track(w, &w->sb[SB_HORZ], SB_HORZ, w->c.x0 - b1, w->c.y1 - 1 + (w->c.x0 != 0), cw + 2 * b1, 1, x, y);
        return 1;
    }
    if (w->c.y0 < CAPH)
        return 0;
    if (x < FRW || y < FRW || x >= w->w - FRW || y >= w->h_ - FRW) {
        int k = 16, e = (x < k ? 1 : 0) | (y < k ? 2 : 0) | (x >= w->w - k ? 4 : 0) | (y >= w->h_ - k ? 8 : 0);
        if (x >= FRW && x < w->w - FRW && x >= k && x < w->w - k) e &= 10;
        if (y >= FRW && y < w->h_ - FRW && y >= k && y < w->h_ - k) e &= 5;
        drag_loop(w, e);
        return 1;
    }
    x -= FRW;
    if (x < CB)
        dbl ? (void)mdi_sys(w, SC_CLOSE) : (void)mdi_sys(w, SC_KEYMENU);
    else if (x >= w->w - 2 * FRW - CB)
        mdi_sys(w, SC_MAXIMIZE);
    else if (x >= w->w - 2 * FRW - 2 * CB - 1)
        mdi_sys(w, SC_MINIMIZE);
    else if (dbl)
        mdi_sys(w, SC_MAXIMIZE);
    else
        drag_loop(w, 0);
    return 1;
}
