/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * reader.h - Schnittstelle der Dateileser (*.RDR, 6.9, docs/CODEC.md
 * "Codec-Dienst")
 *
 * Ein Dateileser kennt Dateien, aber keine Dekoder: Er erkennt den
 * Behaelter, nennt Kennung (CODEC_ID), Rate und Laenge und reicht die
 * verdichteten Tondaten stueckweise weiter, auch ab einer anderen Stelle.
 * Das Gegenstueck, der Dekoder, steht in codec.h.
 *
 * 6.x: NE-DLL ohne Datensegment (386-Code), geladen mit DosLoadModule;
 * einziger Einsprung RDRENTRY (fern, pascal). Sie liest die Datei selbst
 * ueber den Griff des Rufers. 7.x: dieselbe Quelle als 32-Bit-DLL. Zustand
 * nur im Speicher, den der Rufer gibt (state) - so gehen mehrere Dateien
 * zugleich. Neues nur hinten, size sagt, was der Rufer kennt.
 */
#ifndef READER_H
#define READER_H
#include "codec.h"
#if defined(__linux__) || defined(CODEC_FAR32) || defined(__GNUC__)
#define RD_FAR
#define RD_CALL
#else
#define RD_FAR __far
#define RD_CALL __far __pascal
#endif

#define RDR_ABI     0x0100
#define RDR_ENTRY   "RDRENTRY"

#pragma pack(push, 1)
struct rdr_info {                       /* RD_INFO -> buf                    */
    unsigned short abi;                 /* RDR_ABI                           */
    unsigned short state;               /* Zustand je Datei in Byte          */
    char           name[32];            /* fuer den Benutzer                 */
    char           exts[128];           /* Endungen, mit Leerzeichen getrennt; der
                                           Rufer nennt in bufsize, wie viel Platz
                                           er hat (mindestens 64)            */
};
struct rdr_req {
    unsigned short size;                /* sizeof(struct rdr_req)            */
    unsigned short fn;                  /* RD_*                              */
    unsigned short file;                /* offene Datei, Stelle beliebig     */
    unsigned short flags;               /* RD_OPEN: RO_*; danach RF_*        */
    void RD_FAR   *state;               /* genullt vor RD_OPEN               */
    unsigned char RD_FAR *buf;          /* mindestens RD_MINBUF Byte         */
    unsigned short bufsize;
    /* Ergebnisse */
    unsigned short off, len;            /* RD_OPEN: Angaben fuer CX_OPEN in
                                           buf; RD_NEXT: Laenge des Stuecks  */
    unsigned short chans;               /* 0 = weiss nur der Dekoder         */
    cod_u32        format;              /* CODEC_ID                          */
    cod_u32        rate;                /* 0 = weiss nur der Dekoder         */
    cod_u32        total;               /* Laenge in Werten je Kanal bei rate,
                                           0 = unbekannt                     */
    cod_u32        pos;                 /* RD_SEEK: gewuenschte Stelle in
                                           Werten; danach die wirkliche      */
    cod_u32        bitrate;             /* im Mittel, 0 = unbekannt          */
};
#pragma pack(pop)

#define RD_MINBUF   0x7000

#define RD_INFO     0
#define RD_OPEN     1                   /* Datei erkennen, Stelle 0          */
#define RD_NEXT     2                   /* naechstes Stueck nach buf, len = 0:
                                           Ende                              */
#define RD_SEEK     3                   /* danach CX_FLUSH; ohne RF_SEEK nur an
                                           den Anfang (pos = 0)              */

#define RO_EXT      0x0001              /* die Endung passt: gruendlich suchen */
#define RF_PACKET   0x0001              /* Stuecke sind einzelne Pakete, sonst
                                           ein Strom in beliebigen Stuecken  */
#define RF_SEEK     0x0002

/* Rueckgabe */
#define RDR_OK      0
#define RDR_NOTMINE 1                   /* RD_OPEN: kenne ich nicht          */
#define RDR_EMPTY   2                   /* RD_OPEN: Behaelter erkannt, aber darin
                                           nichts Spielbares                 */
#define RDR_ERR     3                   /* fn unbekannt, Datei kaputt        */

#endif
