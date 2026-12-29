/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer die ATI-Mach64-Familie auf dem Kern chip/m64.h,
 * gebraucht von MACH64.SYS und M64.GDR.
 */
#ifndef M642D_H
#define M642D_H
#include "chip/m64.h"

struct m64_card {
    struct m64 m;
    uint16_t w, h;
    uint8_t rb;                         /* Lesepuffer nach dem Warten leeren */
};
#define G2_CHIP struct m64_card
#include "gfx2d.h"

static int g2_busy(struct g2d *d)
{
    if (m64_busy(&d->k.m))
        return 1;
    if (d->k.rb) {
        d->k.rb = 0;
        m64_flush(&d->k.m);
    }
    return 0;
}
static uint16_t g2_free(struct g2d *d)
{
    return m64_room(&d->k.m);
}
static void g2_flush(struct g2d *d)
{
    uint16_t i;
    for (i = 0; i < 16384 && m64_busy(&d->k.m); i++)
        if (m64_room(&d->k.m))
            hm_wr32(d->k.m.regs, M64_HOST_DATA, 0UL);
    if (m64_busy(&d->k.m))
        m64_reset(&d->k.m);
}
static void g2_begin(struct g2d *d)
{
    g2_room(d, 11);
    m64_state(&d->k.m);
}

static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
#ifdef M64_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    d->k.rb = 1;
    g2_room(d, 6);
    m64_op(&d->k.m, M64_S_FILL, M64_MIX(rop), 0);
    m64_rect(&d->k.m, x, y, w, h, c);
}

static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    d->k.rb = 1;
    g2_room(d, 11);
    m64_op(&d->k.m, M64_S_FILL, M64_MIX(rop), 0);
    m64_bres(&d->k.m, l, c);
    return 1;
}

static void m2_blt(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                   uint16_t w, uint16_t h)
{
    d->k.rb = 1;
    g2_room(d, 4);
    m64_blit(&d->k.m, sx, sy, dx, dy, w, h);
    if (d->k.m.vtb && !d->bad && g2_idle(d))
        d->bad = 1;
}
static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    uint8_t up = sy < dy;               /* nach unten: von unten          */
    uint8_t back = sy == dy && sx < dx; /* nach rechts in der Zeile       */
    g2_room(d, 4);
    m64_op(&d->k.m, M64_S_BLIT, M64_MIX(rop), 0);
    m64_dir(&d->k.m, (back ? 0 : M64_D_XP) | (up ? 0 : M64_D_YP));
    if (up) {
        sy += h - 1;
        dy += h - 1;
    }
    if (back) {
        sx += w - 1;
        dx += w - 1;
    }
    m2_blt(d, sx, sy, dx, dy, w, h);
    if (up || back) {
        g2_room(d, 1);
        m64_dir(&d->k.m, M64_D_XP | M64_D_YP);
    }
}
static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    g2_room(d, 3);
    m64_op(&d->k.m, M64_S_BLIT, M64_M_COPY, 0);
    m2_blt(d, x, y - 1, x, y, w, 1);
}

/* n Doppelworte Bilddaten ab s */
static void m2_data(struct g2d *d, const uint8_t HWPTR s, uint16_t n)
{
    uint16_t m, step = m64_step(&d->k.m);
    for (; n && !d->bad; n -= m, s += m << 2) {
        m = n > step ? step : n;
        g2_room(d, m);
        m64_data(&d->k.m, s, m);
    }
    g2_room(d, 1);
    m64_clip(&d->k.m);
}

static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    (void)w;
    d->k.rb = 1;
    g2_room(d, 8);
    m64_op(&d->k.m, M64_S_MONO, m->fl & 1 ? M64_MIX(rop) : M64_MIX2(rop), 0);
    m64_cols(&d->k.m, m->fg, m->bg);
    m64_image(&d->k.m, m->x, m->cy0, st << 3, h, m->cx0, m->cx1);
    m2_data(d, s, (uint16_t)hw_mul16(st >> 2, h));
}

static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    d->k.rb = 1;
    g2_room(d, 6);
    m64_op(&d->k.m, M64_S_HOST, M64_MIX(rop), d->k.m.pw);
    m64_image(&d->k.m, m->x, m->y, st >> d->k.m.bsh, m->h, m->x, m->x + m->w);
    m2_data(d, s, (uint16_t)hw_mul16(st >> 2, m->h));
}

#endif
