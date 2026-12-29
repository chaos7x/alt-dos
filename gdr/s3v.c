/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S3V.GDR - Ring-3-Teil des Treibers S3VIRGE.SYS (S3 ViRGE, Trio3D/2X):
 * 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht einen 386.
 * Kartenkern drivers/chip/s3v.h, Auftraege drivers/s3v2d.h.
 */
#include "../drivers/s3v2d.h"

#define G2_BSH(d)   ((d)->k.v.deep == 1 ? 2 : (d)->k.v.deep ? 0 : 1)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.v.regs = (HWREGS)(((unsigned long)m->regs << 16) | S3V_REGOFF);
    d->k.im = (HWREGS)((unsigned long)m->curs << 16);
    return s3v_id(&d->k.v, m->dev);
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return s3v_adopt(&d->k.v, s->w, s->h, s->pitch, (uint8_t)s->bpp);
}

#include "gdrmain.h"
