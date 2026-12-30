/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Teil der Platten, die ihre Daten selbst holen
 * (VirtIO, AHCI): Auftraege zerlegen, wiederholen, auf den Interrupt warten.
 * Darauf die CD-Laufwerke, gleich an welchem Anschluss (dma.c). */
#ifndef DMA_H
#define DMA_H

#include "dev.h"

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
    void *edge;                         /* b.ss: Seite fuer angeschnittene Sektoren */
    /* 0 oder -1. n Sektoren in ns Stuecken, bei D_FLUSH beides 0. lba und n zaehlen
     * Sektoren der Platte (512 << b.ss) */
    int (*go)(struct dmadev *d, int op, uint64_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns);
};
/* melden, eintragen; sectors zu 512 << b.ss Byte */
/* vorher, wenn es andere als 512 sein koennen: b.ss setzen; -1 = zu gross (> 4096) */
int  dma_ssize(struct dmadev *d, uint32_t bytes);
void dma_add(struct dmadev *d, uint64_t sectors, const char *what);

/* CD-Laufwerk: Pakete nach SCSI (MMC), der Treiber bringt sie hin */
struct cdrom {
    struct dmadev m;                    /* muss vorn stehen */
    /* cdb: 12 Byte; ns == 0: ohne Daten. 0, -1 = keine Antwort, 1 = Fehler,
     * dann key und asc setzen oder sense auf 1: cdrom.c fragt selbst nach */
    int (*packet)(struct cdrom *c, const uint8_t *cdb,
                  const struct dmaseg *s, unsigned ns, uint32_t ms);
    uint8_t key, asc, sense;
    uint64_t seen;                      /* zuletzt nachgesehen */
    uint8_t buf[32] __attribute__((aligned(4)));        /* Antworten */
};
/* m.lock, m.maxsec, m.maxseg und packet gibt der Treiber vor */
void cd_add(struct cdrom *c, const char *what);
/* Ein Befehl von anderer Stelle: 0, -1 = keine Antwort, sonst CD_KEY und CD_ASC des
 * Fehlers. cd_answer: n Byte Antwort (bis 18) nach out */
#define CD_KEY(r)   ((r) >> 8 & 15)
#define CD_ASC(r)   ((r) & 255)
int  cd_cmd(struct cdrom *c, const uint8_t *cdb, const struct dmaseg *s, unsigned ns,
            uint32_t ms);
int  cd_answer(struct cdrom *c, const uint8_t *cdb, void *out, uint32_t n);
int  cd_media(struct blkdev *b);        /* wie blkdev.media */

#endif
