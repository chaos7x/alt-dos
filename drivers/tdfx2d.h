/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer 3dfx Banshee, Voodoo3 und Velocity auf dem Kern
 * chip/tdfx.h, gebraucht von TDFX.SYS und TDFX.GDR. Eingeblendet ist eine
 * Seite: die 2D-Register samt Fenster fuer Bilddaten.
 */
#ifndef TDFX2D_H
#define TDFX2D_H
#include "chip/tdfx.h"

struct tdfx_card {
    struct tdfx v;
    uint16_t w, h;
};
#define G2_CHIP struct tdfx_card
#include "gfx2d.h"

static int g2_busy(struct g2d *d)
{
    return tdfx_busy(&d->k.v);
}
static uint16_t g2_free(struct g2d *d)
{
    return tdfx_room(&d->k.v);
}
static void g2_flush(struct g2d *d)
{
    uint16_t i;
    for (i = 0; i < 16384 && tdfx_busy(&d->k.v); i++)
        if (tdfx_room(&d->k.v))
            hm_wr32(d->k.v.r, TD_DATA, 0UL);
}
static void g2_begin(struct g2d *d)
{
    g2_room(d, 10);
    tdfx_state(&d->k.v);
}
static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
#ifdef TDFX_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    g2_room(d, 4);
    d->k.v.rop = rop;
    tdfx_fill(&d->k.v, x, y, w, h, c);
}
static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    g2_room(d, 6);
    d->k.v.rop = rop;
    return tdfx_bres(&d->k.v, l, c);
}
static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    g2_room(d, 6);
    d->k.v.rop = rop;
    tdfx_copy(&d->k.v, sx, sy, dx, dy, w, h);
}
static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    g2_blit(d, x, y - 1, x, y, w, 1, G2_COPY);
}

/* n Doppelworte, so viele am Stueck, wie Plaetze frei sind */
static void td_data(struct g2d *d, const uint8_t HWPTR s, uint16_t n)
{
    uint16_t m;
    while (n) {
        if (!d->slots) {
            g2_room(d, 1);
            if (d->bad)
                return;
            d->slots++;
        }
        m = n < d->slots ? n : d->slots;
        hm_outs32(d->k.v.r + TD_DATA, s, m);
        d->slots -= m;
        s += m << 2;
        n -= m;
    }
}
static void td_bitmap(struct g2d *d, uint16_t h, const uint8_t HWPTR s, uint16_t st)
{
    /* alles in einem Zug: die Zeilen liegen hintereinander */
    td_data(d, s, (uint16_t)(hw_mul16(st, h) >> 2));
}
static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    (void)w;
    g2_room(d, 9);
    d->k.v.rop = rop;
    tdfx_host(&d->k.v, m->x, m->cy0, m->w, h, m->cx0, m->cx1, 1, m->fl & 1, m->fg, m->bg);
    td_bitmap(d, h, s, st);
}
static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    g2_room(d, 9);
    d->k.v.rop = rop;
    tdfx_host(&d->k.v, m->x, m->y, m->w, m->h, m->x, m->x + m->w, 0, 0, 0UL, 0UL);
    td_bitmap(d, m->h, s, st);
}

#endif
