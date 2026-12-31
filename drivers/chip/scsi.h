/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - gemeinsamer Schnitt der SCSI-Kartenkerne (5.x, 6.x, 7.x): ein
 * Auftrag ist ein SCSI-Befehl an ein Ziel. Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Ablauf bei Karten, die den Befehl selbst zu Ende fuehren (Busmaster):
 *   id, cdb, cdblen, dir, ns und seg[] ausfuellen (scsi_begin raeumt auf)
 *   xx_go(c, q) startet; dann warten, bis xx_done(c, q) 1 liefert, rc gilt.
 *   Der Kern wartet nie selbst: das ist Sache der Huelle, geweckt wird sie
 *   von xx_irq(c). Frist um: xx_reset ... wie beim Einrichten.
 *
 * Ein Auftrag je Karte zur Zeit, solange der Kern nichts anderes sagt.
 */
#ifndef CHIP_SCSI_H
#define CHIP_SCSI_H
#include "hw.h"

#ifndef SCSI_SEGS
#define SCSI_SEGS   1                   /* Speicherstuecke, 7.x: mehr     */
#endif

#define SCSI_OK     0
#define SCSI_NODEV  1                   /* niemand antwortet auf die Auswahl */
#define SCSI_CHECK  2                   /* Check Condition                */
#define SCSI_FAIL   3
#define SCSI_BUSY   4                   /* gleich noch einmal versuchen   */

/* SCSI-Status -> SCSI_*: 08h BUSY, 28h QUEUE FULL */
#define SCSI_RC(s)  ((s) == 0 ? SCSI_OK : (s) == 2 ? SCSI_CHECK : \
                     (s) == 8 || (s) == 0x28 ? SCSI_BUSY : SCSI_FAIL)
/* READ(10)/WRITE(10): da muessen alle Daten kommen. Andere Befehle
   (INQUIRY, MODE SENSE) duerfen kuerzer antworten */
#define SCSI_FULL(op) ((op) == 0x28 || (op) == 0x2A)

#define SCSI_NONE   0                   /* dir                            */
#define SCSI_IN     1                   /* vom Geraet                     */
#define SCSI_OUT    2

struct scsi_req {
    uint8_t  id, cdblen, dir, ns;
    uint8_t  lun;                       /* 6.10: nur PVSCSI, MPT, MegaRAID,
                                           die anderen Kerne fragen LUN 0 */
    uint8_t  cdb[12];
    struct { uint32_t phys, len; } seg[SCSI_SEGS];
    /* Ergebnis */
    uint8_t  rc;                        /* SCSI_OK ...                    */
    uint8_t  key, asc;                  /* bei SCSI_CHECK, wenn der       */
    uint8_t  sensed;                    /* Controller selbst gefragt hat:
                                           1. Sonst fragt die Huelle      */
};

/* Sense-Daten, die der Controller selbst geholt hat (p, vorher genullt):
   festes Format 70h/71h, beschreibendes 72h/73h */
static void scsi_sense(struct scsi_req *q, const HWMEM p)
{
    uint8_t f = p[0] & 0x7F;
    if (f == 0x70 || f == 0x71) {
        q->key = p[2] & 15;
        q->asc = p[12];
        q->sensed = 1;
    } else if (f == 0x72 || f == 0x73) {
        q->key = p[1] & 15;
        q->asc = p[2];
        q->sensed = 1;
    }
}

#endif
