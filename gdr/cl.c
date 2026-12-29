/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CL.GDR - Ring-3-Teil des Treibers CIRRUS.SYS (Cirrus Logic GD5429 bis
 * GD5480): 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht einen
 * 386. Kartenkern drivers/chip/cl.h, Auftraege drivers/cl2d.h. Ports hat Ring 3
 * nicht, daher nur Karten mit Registern im Speicher.
 */
#include "../drivers/cl2d.h"

#define G2_BSH(d)   ((d)->k.c.bsh)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.c.mm = (HWREGS)((unsigned long)m->regs << 16);
    d->k.im = (HWREGS)((unsigned long)m->curs << 16);
    d->k.pat = m->curs_at;
    d->k.col = 0;
    return cl_crid(&d->k.c, (uint8_t)m->rev) && d->k.c.kind != CL_5426;
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return cl_adopt(&d->k.c, s->w, s->h, s->pitch, (uint8_t)s->bpp);
}

#include "gdrmain.h"
