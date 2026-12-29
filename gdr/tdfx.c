/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TDFX.GDR - Ring-3-Teil des Treibers TDFX.SYS (3dfx Banshee, Voodoo3,
 * Velocity): 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht
 * einen 386. Kartenkern drivers/chip/tdfx.h, Auftraege drivers/tdfx2d.h.
 */
#include "../drivers/tdfx2d.h"

#define G2_BSH(d)   ((d)->k.v.sh)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.v.r = (HWREGS)((unsigned long)m->regs << 16);
    return tdfx_known(m->dev);
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return tdfx_adopt(&d->k.v, s->w, s->h, s->pitch, (uint8_t)s->bpp);
}

#include "gdrmain.h"
