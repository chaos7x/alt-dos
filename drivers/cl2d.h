/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer die Cirrus GD5426 bis GD5480 auf dem Kern
 * chip/cl.h, gebraucht von CIRRUS.SYS (ueber Ports) und CL.GDR (ueber die
 * Register im Speicher bei B8000h, ab GD5429).
 *
 * Die Einheit nimmt immer nur einen Auftrag; Bilddaten gehen in das Fenster
 * bei A0000h, solange sie darauf wartet. Sie beschneidet nicht, das geschieht
 * hier. Gefuellt wird mit einem Muster aus acht Byte FFh bei k.pat im
 * unsichtbaren Bildspeicher, das die Huelle hinlegt.
 */
#ifndef CL2D_H
#define CL2D_H
#include "chip/cl.h"

struct cl_card {
    struct cl c;
    uint16_t w, h;
    HWREGS im;                          /* Fenster bei A0000h             */
    uint32_t pat;
    uint8_t col;                        /* Farben veraendert              */
    uint8_t n;                          /* angefangene Daten in buf       */
    uint8_t buf[64];
};
#define G2_CHIP struct cl_card
#include "gfx2d.h"

static int g2_busy(struct g2d *d)
{
    if (cl_mbusy(&d->k.c))
        return 1;
    if (d->k.col && d->k.c.mm) {        /* sie koennten zugleich die Regi- */
        cl_col(&d->k.c, 0, 0UL);        /* ster GR00h/GR01h der VGA sein  */
        cl_col(&d->k.c, 1, 0UL);
    }
    d->k.col = 0;
    return 0;
}
static uint16_t g2_free(struct g2d *d)
{
    return !cl_mbusy(&d->k.c);
}
static void g2_flush(struct g2d *d)
{
    cl_reset(&d->k.c);
}
static void g2_begin(struct g2d *d)
{
    (void)d;
}
static uint32_t c2_at(struct g2d *d, uint16_t x, uint16_t y)
{
    return hw_mul16(y, d->k.c.pitch) + (x << d->k.c.bsh);
}

static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
    uint16_t n;
#ifdef CL_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    d->k.col = 1;
    for (; h; h -= n, y += n) {
        n = h > d->k.c.maxh ? d->k.c.maxh : h;
        g2_room(d, 1);
        cl_col(&d->k.c, 1, c);
        cl_run(&d->k.c, d->k.pat, c2_at(d, x, y), w << d->k.c.bsh, n, 0xC0,
               cl_rops[rop]);
    }
}

/* die GD54xx hat keine Linien */
static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    (void)d; (void)l; (void)c; (void)rop;
    return 0;
}
static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    uint8_t back = sy < dy || (sy == dy && sx < dx);
    uint16_t n, e = (w << d->k.c.bsh) - 1;
    uint32_t s, t;
    while (h) {
        n = h > d->k.c.maxh ? d->k.c.maxh : h;
        h -= n;
        g2_room(d, 1);
        if (back) {                     /* vom letzten Byte an            */
            s = c2_at(d, sx, sy + h + n - 1) + e;
            t = c2_at(d, dx, dy + h + n - 1) + e;
        } else {
            s = c2_at(d, sx, sy);
            t = c2_at(d, dx, dy);
            sy += n;
            dy += n;
        }
        cl_run(&d->k.c, s, t, e + 1, n, back, cl_rops[rop]);
    }
}

static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    g2_blit(d, x, y - 1, x, y, w, 1, G2_COPY);
}

/* Zeile aus m Byte ab Bit o; die Zeilen folgen ohne Luecke aufeinander, die
   Karte nimmt aber immer 4 Byte auf einmal: Angefangenes wartet in buf */
static void c2_row(struct g2d *d, const uint8_t HWPTR s, uint16_t st, uint16_t o, uint16_t m)
{
    uint8_t sh = (uint8_t)(o & 7), v, n = d->k.n;
    uint16_t i = o >> 3, k;
    if (!sh && !n && m >= 4) {
        k = m & ~3;
        hm_outs32(d->k.im, s + i, k >> 2);
        i += k;
        m -= k;
    }
    for (; m; m--) {
        v = s[i++];
        if (sh) {
            v <<= sh;
            if (i < st)
                v |= s[i] >> (8 - sh);
        }
        d->k.buf[n++] = v;
        if (n == sizeof(d->k.buf)) {
            n = 0;
            hm_outs32(d->k.im, (const uint8_t HWPTR)d->k.buf, sizeof(d->k.buf) >> 2);
        }
    }
    d->k.n = n;
}

static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    uint8_t tr = m->fl & 1;
    uint16_t n, y = m->cy0, o = m->cx0 - m->x, b = (w + 7) >> 3;
    uint32_t bg = tr ? ~m->fg : m->bg;
    d->k.col = 1;
    while (h && !d->bad) {
        n = h > d->k.c.maxh ? d->k.c.maxh : h;
        h -= n;
        g2_room(d, 1);
        cl_col(&d->k.c, 0, bg);
        cl_col(&d->k.c, 1, m->fg);
        if (tr)
            cl_skip(&d->k.c, (uint16_t)bg);
        cl_run(&d->k.c, 0, c2_at(d, m->cx0, y), w << d->k.c.bsh, n, tr ? 0x8C : 0x84, cl_rops[rop]);
        y += n;
        d->k.n = 0;
        for (; n; n--, s += st)
            c2_row(d, s, st, o, b);
        if (d->k.n)
            hm_outs32(d->k.im, (const uint8_t HWPTR)d->k.buf, (d->k.n + 3) >> 2);
    }
}

static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    uint16_t n, h = m->h, y = m->y;
    while (h && !d->bad) {
        n = h > d->k.c.maxh ? d->k.c.maxh : h;
        h -= n;
        g2_room(d, 1);
        cl_run(&d->k.c, 0, c2_at(d, m->x, y), m->w << d->k.c.bsh, n, 0x04, cl_rops[rop]);
        y += n;
        for (; n; n--, s += st)
            hm_outs32(d->k.im, s, st >> 2);
    }
}

#endif
