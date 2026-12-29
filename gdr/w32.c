/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32.GDR - Ring-3-Teil des Treibers W32.SYS (Tseng ET4000/W32, W32i, W32p):
 * 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht einen 386.
 * Kartenkern drivers/chip/w32.h, Auftraege drivers/w322d.h.
 */
#include "../drivers/w322d.h"

#define G2_BSH(d)   ((d)->k.t.bsh)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.t.acl = (HWREGS)((unsigned long)m->regs << 16 | W32_ACL);
    d->k.t.win = (HWREGS)((unsigned long)m->curs << 16);
    d->k.win = 1;
    w32_id(&d->k.t, (uint8_t)m->rev);
    return 1;
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return w32_adopt(&d->k.t, s->w, s->h, s->pitch, (uint8_t)s->bpp, s->mem_kb);
}

#include "gdrmain.h"
