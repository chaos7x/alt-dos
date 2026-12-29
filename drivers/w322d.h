/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer die Tseng ET4000/W32, W32i und W32p auf dem Kern
 * chip/w32.h, gebraucht von W32.SYS und W32.GDR. Die Einheit nimmt immer nur
 * einen Auftrag; vor dem naechsten muss sie stehen (Muster im Bildspeicher).
 */
#ifndef W322D_H
#define W322D_H
#include "chip/w32.h"

struct w32_card {
    struct w32 t;
    uint16_t w, h;
    uint8_t win;                        /* Fenster 0 nimmt noch Daten     */
};
#define G2_CHIP struct w32_card
#include "gfx2d.h"

static int g2_busy(struct g2d *d)
{
    if (w32_busy(&d->k.t))
        return 1;
    if (d->k.win) {
        d->k.win = 0;
        hm_wr8(d->k.t.acl, 0x13, 0);
    }
    return 0;
}
static uint16_t g2_free(struct g2d *d)
{
    return !w32_busy(&d->k.t);
}
static void g2_flush(struct g2d *d)
{
    uint16_t i;
    for (i = 0; i < 65535 && w32_busy(&d->k.t); i++)
        w32_feed(&d->k.t);
    if (w32_busy(&d->k.t))
        w32_stop(&d->k.t);
}
static void g2_begin(struct g2d *d)
{
    d->k.t.fs = 0;                      /* Ring 0 und Ring 3 wechseln sich ab */
    g2_room(d, 1);
    w32_init(&d->k.t);
    d->slots = 1;                       /* nichts gestartet               */
}

static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
#ifdef W32_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    g2_room(d, 1);
    w32_fill(&d->k.t, x, y, w, h, c, W32_ROPP(rop));
}
static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    g2_room(d, 1);
    if (w32_bres(&d->k.t, l, c, W32_ROPP(rop)))
        return 1;
    d->slots = 1;                       /* nichts gestartet               */
    return 0;
}
static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    g2_room(d, 1);
    d->k.t.rop = rop;
    w32_copy(&d->k.t, sx, sy, dx, dy, w, h);
    d->k.t.rop = 0;
}
static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    g2_blit(d, x, y - 1, x, y, w, 1, G2_COPY);
}
static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    g2_room(d, 1);
    d->k.win = 1;
    d->k.t.rop = rop;
    w32_mono(&d->k.t, m->cx0, m->cy0, w, h, m->fg, m->bg, m->fl & 1);
    d->k.t.rop = 0;
    for (; h; h--, s += st)
        w32_bits(&d->k.t, s, st, m->cx0 - m->x, w);
}
static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    uint16_t h;
    g2_room(d, 1);
    d->k.win = 1;
    d->k.t.rop = rop;
    w32_image(&d->k.t, m->x, m->y, m->w, m->h);
    d->k.t.rop = 0;
    for (h = m->h; h; h--, s += st)
        w32_line(&d->k.t, s, m->w);
}

#endif
