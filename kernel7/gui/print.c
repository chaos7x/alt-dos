/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Drucken
 *
 * Ein Drucker ist ein DC wie jeder andere; was hineingezeichnet wird, kommt als Satz in
 * die Seitendatei (include/page.h), das Bild macht PRINT. draw.c kennt diesen Teil
 * ueber schwache Namen: nur wer GuiCreateDC ruft, bekommt ihn. */
#include "gi.h"
#include "../print/prn.h"

extern uint8_t *tt_block[];             /* gi.h nennt font.c nur schwach: das holt es dazu */
uint8_t **const prn_needs_font = tt_block;

struct prn {
    struct prn_set s;
    uint8_t doc, page;
    struct ttspec base, font;           /* Grundschrift; zuletzt gewaehlte */
    uint8_t have;                       /* font gilt auf dieser Seite */
    struct rc clip;
    int pw, ph;                         /* prn_size */
};

static struct prn *P(HDC h) { struct dc *d = DCP(h); return d ? d->prn : 0; }

/* drv, port wie in der 6.x: dev 0 oder "" ist der Standarddrucker */
HDC GuiCreateDC(const char *drv, const char *dev, const char *port)
{
    static const struct rc all = { -0x100000, -0x100000, 0x100000, 0x100000 };
    struct prn *p = GuiAlloc(sizeof *p);
    LOGFONT lf;
    HDC h = p ? dc_new(0, 0, 0) : 0;
    (void)drv;
    if (!h) {
        GuiFree(p);
        return 0;
    }
    prn_load(&p->s, plain(dev));
    if (port && *port)
        s_cpy(p->s.port, plain(port), sizeof p->s.port);
    /* statt der festen Schriften des Bildschirms, wie in der 6.x: 12 Punkt */
    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -(int)(p->s.dpi / 6);
    s_cpy(lf.lfFaceName, "Courier New", sizeof lf.lfFaceName);
    if (!tt_spec(&lf, &p->base)) {
        dc_free(h);
        GuiFree(p);
        return 0;
    }
    DCP(h)->prn = p;
    DCP(h)->g.r[0] = all;
    return h;
}
void prn_free(struct dc *d)             /* ohne GuiEndDoc wird nichts gedruckt */
{
    if (d->prn->doc)
        pg_close(0);
    GuiFree(d->prn);
}
int GuiStartDoc(HDC h, const char *title)
{
    struct prn *p = P(h);
    if (!p || p->doc || !pg_open(&p->s, title, IS_ANSI))
        return -1;
    p->doc = 1;
    return 1;
}
int GuiStartPage(HDC h)
{
    struct prn *p = P(h);
    if (!p || !p->doc)
        return -1;
    if (!p->page)
        pg_rec(PGF_PAGE, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    p->page = 1;
    p->have = 0;
    memset(&p->clip, 0, sizeof p->clip);
    return 1;
}
int GuiEndPage(HDC h)
{
    struct prn *p = P(h);
    if (!p || !p->page)
        return -1;
    pg_rec(PGF_ENDPAGE, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    p->page = 0;
    return pg_bad() ? -1 : 1;           /* Platte voll */
}
int GuiEndDoc(HDC h)
{
    struct prn *p = P(h);
    if (!p || !p->doc)
        return -1;
    if (p->page)
        GuiEndPage(h);
    p->doc = 0;
    return pg_close(1) ? 1 : -1;
}
int prn_caps(struct dc *d, int i)
{
    const struct prn_set *s = &d->prn->s;
    return i == HORZRES ? (int)s->w : i == VERTRES ? (int)s->h
           : i == LOGPIXELSX || i == LOGPIXELSY ? (int)s->dpi
           : i == BITSPIXEL ? 1 : i == PLANES ? s->color ? 3 : 1
           : i == NUMCOLORS ? s->color ? 8 : 2 : i == 2 ? 2 : 0;        /* TECHNOLOGY: Raster */
}
unsigned prn_font(struct dc *d) { return tt_use(&d->prn->base); }

/* --- Zeichnungen: 1 = gehoert auf die Seite, Ausschnitt ist gesetzt --- */

static int ready(struct dc *d)
{
    struct prn *p = d->prn;
    struct rc c = d->g.r[0];
    if (!p->page || !d->g.n)
        return 0;
    if (c.x0 == -0x100000)
        c = (struct rc){ 0, 0, 0, 0 };
    if (memcmp(&c, &p->clip, sizeof c)) {
        p->clip = c;
        pg_rec(PGF_CLIP, 0, c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0, 0, 0, 0, 0);
    }
    return 1;
}
void prn_fill(struct dc *d, int x, int y, int w, int h, uint32_t c)
{
    if (ready(d))
        pg_rec(PGF_FILL, 0, x, y, w, h, c, 0, 0, 0);
}
void prn_text_out(struct dc *d, int x, int y, const char *s, int n, unsigned f, uint32_t fg,
                  uint32_t bg)
{
    struct prn *p = d->prn;
    struct ttspec t;
    if (n <= 0 || !ready(d))
        return;
    if (f < FT)
        f = prn_font(d);
    tt_get(f, &t);
    if (!p->have || memcmp(&t, &p->font, sizeof t)) {
        p->have = 1;
        p->font = t;
        pg_font(tt_face(&t), (unsigned)(t.ppem * t.mul), tt_style(&t) & 1, tt_style(&t) & 2, t.line);
    }
    pg_rec(PGF_TEXT, 0, x, y, tt_width(f, s, n), tt_height(f), fg, bg, s, (unsigned)n);
}
void prn_mono(struct dc *d, int x, int y, int w, int h, const uint8_t *b, int stride, uint32_t fg)
{
    unsigned n = (unsigned)(w + 7) >> 3;
    int i;
    if (w <= 0 || h <= 0 || !ready(d))
        return;
    pg_rec(PGF_MONO, n, x, y, w, h, fg, 0, 0, n * (unsigned)h);
    for (i = 0; i < h; i++)
        pg_more(b + i * stride, n);
    pg_more("\0\0\0", -(n * (unsigned)h) & 3);
}
void prn_size(struct dc *d, int w, int h)
{
    d->prn->pw = w;
    d->prn->ph = h;
}
void prn_pic(struct dc *d, int x, int y, int w, int h, const uint8_t *px, int stride,
             const uint32_t *pal)
{
    int i;
    if (!ready(d))
        return;
    pg_rec(PGF_PIC, 0, x, y, d->prn->pw ? d->prn->pw : w, d->prn->ph ? d->prn->ph : h,
           (uint32_t)w, (uint32_t)h, 0, 1024 + (unsigned)(w * h));
    pg_more(pal, 1024);
    for (i = 0; i < h; i++)
        pg_more(px + i * stride, (unsigned)w);
    pg_more("\0\0\0", -(unsigned)(w * h) & 3);
}
void prn_rgb(struct dc *d, int x, int y, int w, int h, const uint32_t *px)
{
    if (w > 0 && h > 0 && ready(d))
        pg_rec(PGF_RGB, 0, x, y, d->prn->pw ? d->prn->pw : w, d->prn->ph ? d->prn->ph : h,
               (uint32_t)w, (uint32_t)h, px, (unsigned)(w * h) * 4);
}
