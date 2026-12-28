/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE: was ide.c und idepci.c gemeinsam brauchen */
#ifndef IDE_H
#define IDE_H

#include "dma.h"

#define R_ERROR   1                     /* geschrieben: FEATURES */
#define R_COUNT   2
#define R_SECT    3
#define R_CYL_LO  4
#define R_CYL_HI  5
#define R_DRIVE   6
#define R_STATUS  7                     /* lesen quittiert den Interrupt */
#define R_CMD     7

/* Busmaster (SFF-8038i), je Kanal acht Ports */
#define BM_CMD    0                     /* 1 los, 8 in den Speicher */
#define BM_STATUS 2
#define BM_TABLE  4
#define BMS_BUSY  0x01
#define BMS_ERR   0x02                  /* beide loescht eine 1 */
#define BMS_IRQ   0x04
#define BMS_KEEP  0x60                  /* Merker des BIOS je Laufwerk */

#define IDE_PRDS  32                    /* Stuecke je Auftrag */

struct unit;
struct chan {
    uint16_t base, ctl;                 /* ctl: Status ohne Quittung */
    uint16_t bm;                        /* 0: kein Busmaster */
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
    uint8_t sel;                        /* A0h oder B0h */
    uint8_t lba;                        /* 2: auch mit 48 Bit */
    uint8_t multi;                      /* Sektoren je Interrupt */
    uint8_t noflush;                    /* kennt FLUSH CACHE nicht */
    uint8_t dma;                        /* Betriebsart fuer SET FEATURES: 20h + n */
    uint8_t dmabad;                     /* MWDMA, 40h + n UDMA; 0 = PIO */
    uint8_t emu;                        /* Platte einer VM */
    uint16_t cyls, heads, spt;
    uint16_t id63, id88;                /* DMA-Arten aus IDENTIFY */
};

int ide_quirks(void);                   /* [T] beim Start; 1 = nie beide Kanaele
                                         * zugleich (CMD 640) */
int ide_setdma(struct unit *u, uint8_t mode);   /* [T] 1 = angenommen */

#endif
