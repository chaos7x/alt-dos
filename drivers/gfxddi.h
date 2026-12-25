/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Hilfe fuer Grafiktreiber der Grafik-DDI (docs/DDI.md):
 * DDI_INFO beantworten. Aeltere Aufrufer fragen mit 4 Byte (nur dev/rev),
 * neuere mit sizeof(struct ddi_info); geliefert wird, was in den Puffer
 * passt. Nur 286-Befehle (W32.SYS/CIRRUS.SYS laufen auch auf 5.x).
 */
#ifndef GFXDDI_H
#define GFXDDI_H
#include "drvlib.h"
#include "../include/fapi_abi.h"        /* DDI_*, struct ddi_info */

static struct ddi_info ddi_inf;         /* DS, nicht Stapel (SS != DS)    */

static void ddi_info_put(struct drv_ioc __far *q, unsigned dev, unsigned rev,
                         unsigned caps, unsigned bpps, unsigned vendor,
                         const char *name)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    const unsigned char *s = (const unsigned char *)&ddi_inf;
    unsigned n = q->len, i;

    if (n < 4) {
        q->status = DRV_ERR_CMD;
        return;
    }
    if (n > sizeof(ddi_inf))
        n = sizeof(ddi_inf);
    ddi_inf.dev = dev;
    ddi_inf.rev = rev;
    ddi_inf.ver = DDI_VERSION;
    ddi_inf.size = n;
    ddi_inf.caps = caps;
    ddi_inf.bpps = bpps;
    ddi_inf.vendor = vendor;
    for (i = 0; i < sizeof(ddi_inf.name) - 1 && name[i]; i++)
        ddi_inf.name[i] = name[i];
    for (; i < sizeof(ddi_inf.name); i++)
        ddi_inf.name[i] = 0;
    for (i = 0; i < n; i++)
        u[i] = s[i];
    q->len = n;
    q->status = DRV_OK;
}

#ifndef DDI_ROWS_OWN
/* DDI_ROWS ueber die Kopierroutine des Treibers: je Zeile ein Auftrag
   struct ddi_copy in k. Prueft copy() (Rechteck im Bild, Sitzung vorn) */
static void ddi_rows_do(struct drv_ioc __far *q, struct ddi_copy *k,
                        unsigned (*copy1)(void))
{
    const struct ddi_rows __far *r = MK_FP(q->sel, q->off);
    unsigned x, y, w, h, i, n = q->len;

    q->status = DRV_ERR_CMD;
    if (n < 9)
        return;
    x = r->x; y = r->y; w = r->w; h = r->h;
    if (h > ((n - 8) << 3))
        return;
    q->status = DRV_OK;
    for (i = 1; i < h; i++) {
        if (!(r->bits[i >> 3] & (1 << (i & 7))))
            continue;
        k->sx = k->dx = x;
        k->sy = y + i - 1;
        k->dy = y + i;
        k->w = w;
        k->h = 1;
        if ((q->status = copy1()) != DRV_OK)
            return;
    }
}
#endif

#endif
