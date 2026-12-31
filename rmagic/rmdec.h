/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RMAGIC.EXE (16 Bit, FAPI) <-> RMAGIC.BIN (32 Bit, Dekoder und Mischer):
 * Aufteilung des Fensters und Auftragsblock im letzten 64-KB-Platz
 * (docs/REELMAGIC.md).
 */
#ifndef RMDEC_H
#define RMDEC_H

#define RW_SLOTS    128                 /* Fenster 8 MB, belegt je nach Film */
#define RW_CODE     0x010000UL          /* RMAGIC.BIN                     */
#define RW_CODEMAX  0x040000UL
#define RW_STKLOW   0x050000UL          /* 32-Bit-Stapel                  */
#define RW_STKTOP   0x05FFF0UL
#define RW_VGA      0x060000UL          /* Bild der Box (VWG_*)           */
#define RW_VGALEN   0x060000UL
#define RW_OUT      0x0C0000UL          /* fertiges Bild                  */
#define RW_OUTLEN   0x0A0000UL
#define RW_STAGE    0x160000UL          /* Dateipuffer: 64 KB je Film     */
#define RW_HEAP     0x200000UL          /* Speicher je Film               */
#define RW_HEAPLEN  0x178000UL
#define RW_ENV      0x7F0000UL          /* struct rw_env                  */

#define RW_CHUNK    16384               /* Dateipuffer: 4 Stuecke         */
#define RW_FEED     98304UL             /* so viel liegt hoechstens im
                                           Dekoder                        */
#define RW_PCM      4608                /* 1152 Werte, stereo, 16 Bit     */
#define RW_NPCM     8                   /* so viele Rahmen Vorrat         */

/* Auftraege (fn) */
#define RX_OPEN     1                   /* c: Speicher leeren             */
#define RX_FEED     2                   /* c, a = flache Adresse, b = Laenge */
#define RX_END      3                   /* c: Datei zu Ende               */
#define RX_PROBE    4                   /* c, a = Schluessel -> r[0] = 1 ok,
                                           0 braucht mehr, -1 kein MPEG; r[1]
                                           RMF_*, r[2] Breite, r[3] Hoehe,
                                           r[4] Abtastrate                */
#define RX_FLUSH    5                   /* c: Puffer leeren (Springen)    */
#define RX_VIDEO    6                   /* c, a = 1 B-Bilder auslassen, 2 bis
                                           zum naechsten I-Bild, b =
                                           Schluessel -> r[0] = 1 Bild, 0
                                           nichts da, -1 zu Ende          */
#define RX_AUDIO    7                   /* c, a = laut links, b rechts ->
                                           r[0] = 1, Ton in pcm           */
#define RX_START    8                   /* c: Uhr auf null                */
#define RX_CLOCK    9                   /* c, a = 10 ms seit Beginn, b =
                                           geschriebene Tonbytes (0 = ohne
                                           Ton) -> r[0] = faellige Bilder  */
#define RX_MIX      10                  /* c = Film oder -1: Bild mischen  */
#define RX_NOAUDIO  11                  /* c: Ton verwerfen, a 1 = wieder */
#define RX_ROOM     12                  /* c -> r[0] = Platz fuer Daten    */

struct rw_env {
    long           fn, c, a, b;
    long           r[5];
    /* RX_MIX */
    long           kind;                /* Art des Schattens (VWG_*), 0 = kein
                                           VGA-Bild                       */
    long           zorder, alpha;
    long           dx, dy, dw, dh;
    long           ow, oh, fmt;         /* Ausgabe: 320x200 oder 640x480,
                                           Bit je Punkt 15 oder 16        */
    long           pcmno;               /* RX_AUDIO: in diesen Rahmen     */
    unsigned char  pcm[RW_NPCM][RW_PCM];
};
#endif
