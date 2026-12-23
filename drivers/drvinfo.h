/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DRV_INFO fuer Treiber (DDI, docs/DDI.md). Bindet drvlib.h
 * ein. Nur 286-Befehle (die Treiber laufen auch auf 5.x).
 */
#ifndef DRVINFO_H
#define DRVINFO_H
#include "drvlib.h"

/* DRV_INFO beantworten (DDI, docs/DDI.md): r->buf_sel:buf_off zeigt auf
   eine genullte struct drv_info im Kernel */
static void drv_info_put(struct drv_req __far *r, unsigned char cls,
                         unsigned char bus, unsigned caps, const char *desc,
                         unsigned io, unsigned irq, unsigned dma, unsigned pci)
{
    struct drv_info __far *i = MK_FP(r->buf_sel, r->buf_off);
    unsigned k;
    i->version = DRVI_VERSION;
    i->size = sizeof(struct drv_info);
    i->cls = cls;
    i->bus = bus;
    i->caps = caps;
    for (k = 0; k < sizeof(i->desc) - 1 && desc[k]; k++)
        i->desc[k] = desc[k];
    i->desc[k] = 0;
    i->io = io;
    i->irq = (unsigned char)irq;
    i->dma = (unsigned char)dma;
    i->pci = pci;
    r->status = DRV_OK;
}

#endif
