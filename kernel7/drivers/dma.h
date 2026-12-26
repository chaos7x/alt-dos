/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Teil der Platten, die ihre Daten selbst holen
 * (VirtIO, AHCI): Auftraege zerlegen, wiederholen, auf den Interrupt warten */
#ifndef DMA_H
#define DMA_H

#include "fs.h"
#include "nkapi.h"

/* Warten auf ein Geraet. Bleibt der Interrupt dreimal aus, obwohl es fertig
 * ist, wird nur noch abgefragt (UEFI-Rechner leiten INTx nicht immer an den
 * 8259A). Vor dem Auftrag event_reset(&w->ev). */
struct irqwait {
    struct waitobj ev;
    uint8_t poll, miss;
    struct irqh h;
};
void irqwait_init(struct irqwait *w, unsigned irq, void (*fn)(void *),
                  void *arg);           /* irq 0: abfragen */
/* [T] bis done(arg); 0 oder -1 nach ms */
int  irqwait(struct irqwait *w, int (*done)(void *), void *arg, uint32_t ms);

struct dmaseg { uint32_t phys, len; };
#define DMA_SEGS 20                     /* RUN in cache.c und der Rand */

enum { D_READ, D_WRITE, D_FLUSH };

struct dmadev {
    struct blkdev b;                    /* muss vorn stehen */
    struct mutex *lock;                 /* ein Auftrag je Geraet */
    uint16_t maxsec;
    uint8_t maxseg;                     /* hoechstens DMA_SEGS */
    uint8_t err;                        /* fuer die Meldung */
    /* 0 oder -1. n Sektoren in ns Stuecken, bei D_FLUSH beides 0 */
    int (*go)(struct dmadev *d, int op, uint32_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns);
};
/* Sektoren (mehr als 2 TB: nur die ersten), melden, eintragen */
void dma_add(struct dmadev *d, uint64_t sectors, const char *what);

#endif
