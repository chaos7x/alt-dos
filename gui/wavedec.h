/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wavedec.h - WAVEDEC.DLL: verdichteter Ton fuer den Strom von mmsystem.c
 * (waveOut, sndPlaySound, MCI waveaudio, Ton der AVI-Dateien), docs/CODEC.md
 * "Tonausgabe der Oberflaeche". Ein Einsprung WAVEDEC (gui/wavedeca.asm);
 * Auftraege nur mit der Sperre des Tonthreads, ein Strom zur Zeit.
 */
#ifndef WAVEDEC_H
#define WAVEDEC_H
#pragma pack(push, 1)
struct wd_req {
    unsigned short fn;                  /* WD_*                              */
    const unsigned char __far *in;      /* OPEN, QUERY: WAVEFORMATEX; PUT: Daten */
    unsigned short n;                   /* Laenge; TAKE: abgeholte Byte; GET:
                                           -> noch nicht dekodierte Eingabe */
    unsigned short sel, off;            /* GET: dort liegt der Ton           */
};
#pragma pack(pop)
/* Ergebnis: OPEN und QUERY 1 = geht, PUT angenommene Byte, GET fertige Byte
   (PCM 16 Bit, hoechstens zwei Kanaele, die Rate halbiert bis 48 kHz; 0 = braucht Daten) */
#define WD_QUERY    1                   /* gibt es einen Dekoder dafuer?     */
#define WD_OPEN     2                   /* derselbe wie eben: nur neu beginnen */
#define WD_PUT      3
#define WD_GET      4
#define WD_TAKE     5
#define WD_LAST     6                   /* es kommt nichts mehr              */
#define WD_FLUSH    7                   /* alles verwerfen                   */
#define WD_FREE     8                   /* Dekoder aus dem Speicher          */
#endif
