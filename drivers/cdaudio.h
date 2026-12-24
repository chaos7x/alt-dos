/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - CD-Audio fuer die Plattentreiber (DRV_CDAUDIO)
 *
 * ATAPI (IDE, AHCI) und SCSI kennen dieselben Befehle (SCSI-2/MMC):
 * READ TOC 43h, PLAY AUDIO MSF 47h, PAUSE/RESUME 4Bh, STOP PLAY 4Eh,
 * READ SUB-CHANNEL 42h, START STOP UNIT 1Bh, dazu seit 6.7 READ CD BEh
 * (CDA_READ: Audiorahmen roh lesen, fuer ISO9660.IFS). cda_cdb() baut den Befehl
 * in einen 12-Byte-Puffer; der Treiber schickt ihn wie READ und gibt
 * die Daten in den Puffer der Anforderung (DMABUF des Kernels).
 * Nachgelesen in den MMC-Entwuerfen (T10) und SCSI-2 (X3.131-1994).
 */
#ifndef CDAUDIO_H
#define CDAUDIO_H
#include "drvlib.h"
#include "../include/fapi_abi.h"

/* LBA -> MSF (Block 0 = 00:02:00), ohne 32-Bit-Division */
static void cda_msf(unsigned char *p, unsigned long l)
{
    unsigned char m = 0, s = 0;
    l += 150;
    while (l >= 4500UL) {
        l -= 4500UL;
        m++;
    }
    while (l >= 75) {
        l -= 75;
        s++;
    }
    p[0] = m;
    p[1] = s;
    p[2] = (unsigned char)l;
}

#define CDA_MAX     32768U              /* mehr verlangt kein Befehl      */

/* Befehl nach c (12 Byte) -> Laenge des Befehls (6, 10 oder 12), 0 =
   unbekannt; cda_n = Byte, die das Laufwerk liefert (statisch: -zu, SS
   ist nicht DS) */
static unsigned cda_n;
static unsigned cda_cdb(unsigned char *c, struct drv_req __far *r)
{
    unsigned i, len = (unsigned)r->blocks[1];
    for (i = 0; i < 12; i++)
        c[i] = 0;
    cda_n = 0;
    switch (r->count) {
    case CDA_TOC:                       /* Format 0, LBA, ab Spur 0       */
        if (len < 4)
            return 0;
        c[0] = 0x43;
        c[7] = (unsigned char)(len >> 8);
        c[8] = (unsigned char)len;
        cda_n = len;
        return 10;
    case CDA_PLAY:
        if (r->blocks[0] <= r->lba)
            return 0;
        c[0] = 0x47;
        cda_msf(c + 3, r->lba);
        cda_msf(c + 6, r->blocks[0]);
        return 10;
    case CDA_PAUSE:
    case CDA_RESUME:
        c[0] = 0x4B;
        c[8] = (unsigned char)(r->count == CDA_RESUME);
        return 10;
    case CDA_STOP:
        c[0] = 0x4E;
        return 10;
    case CDA_STATUS:                    /* Unterkanal Q, aktuelle Stelle  */
        c[0] = 0x42;
        c[2] = 0x40;                    /* SubQ                           */
        c[3] = 0x01;
        c[8] = 16;
        cda_n = 16;
        return 10;
    case CDA_CLOSE:
        c[0] = 0x1B;
        c[4] = 0x03;                    /* LoEj + Start: Lade einziehen   */
        return 6;
    case CDA_READ:                      /* n Rahmen, nur Nutzdaten: bei
                                           CD-DA alle 2352 Byte           */
        i = (unsigned)r->blocks[0];
        if (!i || i > CDA_MAX / CDA_FRAME || len != i * CDA_FRAME)
            return 0;
        c[0] = 0xBE;
        c[1] = 0x04;                    /* erwartet: CD-DA                */
        c[2] = (unsigned char)(r->lba >> 24);
        c[3] = (unsigned char)(r->lba >> 16);
        c[4] = (unsigned char)(r->lba >> 8);
        c[5] = (unsigned char)r->lba;
        c[8] = (unsigned char)i;
        c[9] = 0x10;
        cda_n = len;
        return 12;
    }
    return 0;
}
#endif
