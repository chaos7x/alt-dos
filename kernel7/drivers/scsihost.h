/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was alle SCSI-Controller gemeinsam haben: Geraete suchen,
 * Platten und CD-Laufwerke anmelden, Befehle bauen (scsihost.c). Ein Treiber
 * bringt nur seine Karte in Gang und fuehrt einzelne Befehle aus (run). */
#ifndef SCSIHOST_H
#define SCSIHOST_H

#include "dma.h"

struct shost;

struct sdev {                           /* ein Geraet */
    struct shost *h;
    struct mutex *lock, own;
    uint8_t t, l;                       /* Ziel, LUN */
    uint8_t noflush;
    uint8_t key, asc;                   /* aus dem Sense */
    uint8_t cdb[16];
    uint8_t buf[20] __attribute__((aligned(4)));        /* Sense */
};

enum { S_NONE, S_IN, S_OUT };           /* wie SCSI_NONE ... der Kerne */

struct shost {
    struct mutex lock;
    uint8_t maxseg;                     /* hoechstens DMA_SEGS */
    uint8_t cdb16;                      /* nimmt auch Befehle zu 16 Byte */
    uint8_t parallel;                   /* je Geraet ein Befehl, nicht je Karte */
    uint16_t maxsec;
    /* USB: Geraete kommen und gehen. put gibt h frei, sobald refs 0 ist, lost
     * meldet einen Fehler, nach dem das Medium fehlt (b->changed) */
    void (*put)(struct shost *h);
    void (*lost)(struct shost *h);
    uint16_t refs;
    uint8_t dead;                       /* abgezogen */
    uint8_t out;                        /* je LUN ein Bit: ausgeworfen (eject) */
    uint8_t empty;                      /* scsi_look: da fehlt nur das Medium */
    /* [T] d->cdb ausfuehren, d->lock gehalten. 0; 1 = CHECK CONDITION, key
     * und asc gesetzt; 2 = ebenso, der Sense ist noch zu holen; 3 = gerade
     * beschaeftigt (BUSY, QUEUE FULL); -1 = kein
     * Geraet, Frist um oder anderer Fehler */
    int (*run)(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms);
};

/* maxseg, maxsec, parallel und run gibt der Treiber vor, der Rest ist 0 */
void shost_init(struct shost *h);
/* run mit Sense; Ergebnis 0, 1 oder -1 */
int  scsi_cmd(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
              uint32_t ms);
void scsi_cdb(struct sdev *d, uint8_t op);
/* Geraet t:l ansehen und anmelden; page: eine Seite zum Benutzen, ihre
 * physische Adresse. Bei USB das neue Laufwerk (blk_unplug) oder 0 */
struct blkdev *scsi_look(struct shost *h, unsigned t, unsigned l, uint32_t page);
int  scsi_ready(struct shost *h, unsigned l);   /* TEST UNIT READY; 0 = ja, 2 = kein Medium */
/* die Ziele 0 bis n - 1 ausser der Karte selbst, je LUN 0 */
void scsi_scan(struct shost *h, unsigned n, unsigned self);

static inline unsigned scsi_len(uint8_t op)     /* Laenge des Befehls */
{
    return op < 0x20 ? 6 : op < 0x80 || op >= 0xC0 ? 10 : op < 0xA0 ? 16 : 12;
}

#ifdef CHIP_SCSI_H                      /* Auftrag fuer einen Kartenkern */
static void scsi_fill(struct scsi_req *q, const struct sdev *d,
                      const struct dmaseg *s, unsigned ns, int dir)
{
    unsigned i;
    q->id = d->t;
    q->cdblen = (uint8_t)scsi_len(d->cdb[0]);
    q->dir = (uint8_t)(ns ? dir : SCSI_NONE);
    q->ns = (uint8_t)ns;
    memcpy(q->cdb, d->cdb, sizeof q->cdb);
    for (i = 0; i < ns; i++) {
        q->seg[i].phys = s[i].phys;
        q->seg[i].len = s[i].len;
    }
}

/* Ergebnis des Kerns -> Ergebnis von run */
static int scsi_result(const struct scsi_req *q, struct sdev *d)
{
    if (q->rc == SCSI_BUSY)
        return 3;
    if (q->rc != SCSI_CHECK)
        return q->rc == SCSI_OK ? 0 : -1;
    if (!q->sensed)
        return 2;
    d->key = q->key;
    d->asc = q->asc;
    return 1;
}
#endif
#endif
