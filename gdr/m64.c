/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * M64.GDR - Ring-3-Teil des Treibers MACH64.SYS (ATI Mach64 GX bis Rage XL):
 * 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht einen 386.
 * Kartenkern drivers/chip/m64.h, Auftraege drivers/m642d.h.
 */
#include "../drivers/m642d.h"

#define G2_BSH(d)   ((d)->k.m.bsh)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.m.regs = (HWREGS)((unsigned long)m->regs << 16);
    d->k.rb = 0;
    m64_id(&d->k.m, m->dev, (uint8_t)m->rev);
    return 1;
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return m64_adopt(&d->k.m, s->w, s->h, s->pitch, (uint8_t)s->bpp);
}

#include "gdrmain.h"
