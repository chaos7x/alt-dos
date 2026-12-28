/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - USB-Massenspeicher (Bulk-Only Transport 1.0): die beiden Umschlaege
 * um einen SCSI-Befehl, fuer 6.x und 7.x. Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Ablauf: bot_cbw, 31 Byte hinaus; Daten; 13 Byte CSW herein; bot_csw. Bei
 * STALL der Daten oder des CSW die Leitung wieder oeffnen (CLEAR_FEATURE) und
 * das CSW (noch einmal) lesen. BOT_LOST heisst: Geraet zuruecksetzen (BOT
 * 5.3.4: Klassenanfrage FFh, dann beide Leitungen oeffnen).
 */
#ifndef CHIP_BOT_H
#define CHIP_BOT_H
#include "hw.h"

#define BOT_CBW     31
#define BOT_CSW     13

#define BOT_OK      0
#define BOT_CHECK   1                   /* CHECK CONDITION, REQUEST SENSE fragen */
#define BOT_LOST    2                   /* Antwort unbrauchbar            */
#define BOT_SHORT   3                   /* Sektoren fehlen                */

struct bot {
    uint32_t tag;
    uint8_t  lun;
    uint8_t  badres;                    /* der gemeldete Rest ist Unsinn  */
    uint8_t  op;
};

/* cdb (n Byte) fuer len Byte nach w; in = 1 vom Geraet */
static void bot_cbw(struct bot *b, HWMEM w, const uint8_t *cdb, uint8_t n,
                    uint8_t in, uint32_t len)
{
    uint8_t i;
    hm_wr32(w, 0, 0x43425355UL);        /* "USBC"                         */
    hm_wr32(w, 4, ++b->tag);
    hm_wr32(w, 8, len);
    w[12] = len && in ? 0x80 : 0;
    w[13] = b->lun;
    w[14] = n;
    for (i = 0; i < 16; i++)
        w[15 + i] = i < n ? cdb[i] : 0;
    b->op = cdb[0];
}

/* Antwort s auswerten; got = Bytes, die bei den Daten wirklich ankamen.
   Beim Lesen und Schreiben von Sektoren muessen es alle sein: beim Lesen
   zaehlt, was ankam, beim Schreiben dazu der Rest, den das Geraet nennt. Den
   fuellen manche Sticks mit Unsinn (Linux fuehrt 48 davon); wer es schon bei
   INQUIRY oder READ CAPACITY tut, obwohl alles da ist, dem wird er nicht
   geglaubt */
static uint8_t bot_csw(struct bot *b, HWMEM s, uint8_t in, uint32_t len,
                       uint32_t got)
{
    uint8_t rest = s[8] | s[9] | s[10] | s[11], op = b->op & 0xFD;

    if (hm_rd32(s, 0) != 0x53425355UL || hm_rd32(s, 4) != b->tag || s[12] > 1)
        return BOT_LOST;
    if (s[12])
        return BOT_CHECK;
    if (!len)
        return BOT_OK;
    if (op == 0x28 || op == 0x88) {     /* READ/WRITE (10) und (16)       */
        if (got != len || (!in && rest && !b->badres))
            return BOT_SHORT;
    } else if (rest && got == len && (b->op == 0x12 || b->op == 0x25))
        b->badres = 1;
    return BOT_OK;
}

#endif
