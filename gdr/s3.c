/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S3.GDR - Ring-3-Teil des Treibers S3.SYS (S3 Vision868/968, Trio64V+,
 * Trio64V2): 2D-Einheit im Programm der Oberflaeche, AT-DOS 6.9, braucht
 * einen 386. Kartenkern drivers/chip/s3t.h, Auftraege drivers/s32d.h. Ports hat
 * Ring 3 nicht, daher nur Karten mit Registern im Speicher.
 */
#include "../drivers/s32d.h"

#define G2_BSH(d)   ((d)->k.a.bsh)

static int gm_map(struct g2d *d, const struct ddi_map __far *m)
{
    d->k.a.mm = (HWREGS)(((unsigned long)m->regs << 16) | S3A_REGOFF);
    d->k.im = (HWREGS)((unsigned long)m->curs << 16);
    d->k.a.dev = m->dev;
    d->k.a.cap = S3A_MM;
    d->k.ports = 0;
    return 1;
}
static int gm_setup(struct g2d *d, const struct ddi_setup __far *s)
{
    d->k.w = s->w;
    d->k.h = s->h;
    return s3a_adopt(&d->k.a, s->w, s->h, s->pitch, (uint8_t)s->bpp);
}

#include "gdrmain.h"
