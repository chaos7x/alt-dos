/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE: was ide.c und idepci.c gemeinsam brauchen */
#ifndef IDE_H
#define IDE_H

#include "dma.h"
#include "../../drivers/chip/ata.h"

#define IDE_PRDS  32                    /* Stuecke je Auftrag */

struct unit;
struct chan {
    struct ata a;                       /* Kern: Ports */
    uint8_t irq, poll, miss;
    uint32_t *prd;                      /* Tabelle, liegt in einer Seite */
    struct unit *u[2];                  /* Platten */
    struct waitobj ev;
    struct mutex *lock, own;            /* CMD 640: beide Kanaele teilen eine */
    struct irqh h;
};
extern struct chan ide_chan[2];

struct unit {
    struct blkdev b;
    struct chan *c;
    struct ata_dev d;                   /* Kern: Adressen, Geometrie, DMA-Art */
    uint8_t noflush;                    /* kennt FLUSH CACHE nicht */
    uint8_t dma;                        /* 1: benutzen, Art in d.mode */
    uint8_t dmabad;
    uint8_t emu;                        /* Platte einer VM */
};

int ide_quirks(void);                   /* [T] beim Start; 1 = nie beide Kanaele
                                         * zugleich (CMD 640) */
int ide_setdma(struct unit *u, uint8_t mode);   /* [T] 1 = angenommen */

#endif
