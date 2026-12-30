/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * codrd.h - Dateileser fuer Dekoderbloecke (docs/CODEC.md): M4A (AAC, ALAC),
 * Ogg (Vorbis), FLAC und ADTS (AAC ohne Behaelter). Er kennt keinen Dekoder,
 * der Dekoder keine Datei. Uebersetzt auch fuer Linux (tests/codec/avrun.c).
 */
#ifndef CODRD_H
#define CODRD_H
#ifdef __linux__
#define CR_FAR
#else
#define CR_FAR __far
#endif
struct cod_file {
    unsigned long format;               /* CODEC_ID                          */
    unsigned long rate, bytes;          /* bytes = Tondaten, 0 unbekannt     */
    unsigned long start;                /* FLAC: dort beginnt der Strom      */
    unsigned      chans;
    unsigned      off, len;             /* Angaben fuer CX_OPEN im Puffer    */
    unsigned char packets;              /* 0 = Strom ab start, 1 = crd_next  */
};
extern struct cod_file crd;

/* vom Rufer: n Byte ab pos lesen -> gelesene Byte */
unsigned crd_read(unsigned long pos, void CR_FAR *p, unsigned n);

/* Datei ab pos (hinter ID3v2) erkennen; legt die Angaben in buf (size Byte)
   ab -> 1, 0 = kenne ich nicht, -1 = erkannt, aber darin nichts Spielbares */
int crd_open(unsigned long pos, unsigned char CR_FAR *buf, unsigned size);
/* naechstes Paket nach buf -> Laenge, 0 = Ende */
unsigned crd_next(unsigned char CR_FAR *buf, unsigned size);
#endif
