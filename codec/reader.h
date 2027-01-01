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

#define RDR_ABI     0x0102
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
/* Spur (1.1, RD_TRACK -> buf, dahinter ab off die Angaben fuer den Dekoder).
   Alle Zeiten der Spur zaehlen in tnum/tden Sekunden ab dem Anfang des Films;
   bei Bildern mit fester Rate ist das die Bildnummer, bei Ton der Wert */
struct rdr_track {
    unsigned short size;                /* Eingabe: Platz dafuer in buf      */
    unsigned short kind;                /* RK_*                              */
    cod_u32        format;              /* CODEC_ID                          */
    cod_u32        id;                  /* Kennung im Behaelter              */
    char           lang[4];             /* ISO 639-2, leer = unbekannt       */
    cod_u32        tnum, tden;          /* Zeitbasis                         */
    struct cod_t64 total;               /* Laenge darin, 0 = unbekannt       */
    cod_u32        bitrate;
    /* Ton */
    cod_u32        rate, chans, bits;
    /* Bild */
    cod_u32        width, height;
    cod_u32        anum, aden;          /* Seitenverhaeltnis eines Punktes   */
    cod_u32        fnum, fden;          /* Bilder je Sekunde als Bruch, 0 =
                                           wechselnd                         */
    cod_u32        dur;                 /* Dauer eines Bildes in der Zeitbasis */
    cod_u32        tcode, tcflags;      /* Timecode des ersten Bildes, wie in
                                           struct codec_vreq                 */
    unsigned short flags;               /* RT_*                              */
    unsigned short rot;                 /* 1.2, Bild: so viele Viertel im Uhrzeiger-
                                           sinn gedreht zeigen (CV_ROT)      */
    cod_u32        rsv[16];
};
#define RK_VIDEO    1
#define RK_AUDIO    2
#define RK_TEXT     3                   /* vorgesehen                        */
#define RK_TIMECODE 4                   /* vorgesehen                        */
#define RK_DATA     5
#define RT_PACKET   0x0001              /* einzelne Pakete, sonst ein Strom  */
#define RT_BMIH     0x0002              /* 1.2, Bild: die Angaben beginnen mit einem
                                           BITMAPINFOHEADER (40 Byte), dahinter die
                                           des Dekoders (CV_BPP)             */
#define RT_VFR      0x0004              /* 1.2, Bild: Dauer der Bilder wechselt,
                                           ausgelassene Nummern sind normal  */
#define RT_DTS      0x0008              /* 1.2, Bild: die Zeiten zaehlen in der
                                           Reihenfolge der Datei, nicht der
                                           Anzeige (CV_DTS)                  */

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
    /* ab hier 1.1, nur wenn size so weit reicht (RDR_REQMIN); aeltere Leser
       lassen ntracks 0: eine Tonspur wie in 1.0 */
    unsigned short ntracks;             /* RD_OPEN                           */
    unsigned short track;               /* RD_TRACK, RD_SEEKT: diese; RD_NEXT:
                                           zu ihr gehoert das Stueck         */
    unsigned short pflags;              /* RD_NEXT: CP_* (codec.h)           */
    unsigned short pace;                /* nebenher lesen: nach jedem Zugriff auf
                                           die Datei pace-mal so lange warten,
                                           wie er gedauert hat; 0 = nie (aeltere
                                           Leser kennen es nicht)            */
    cod_u32        mask;                /* RD_NEXT: nur Spuren mit gesetztem Bit,
                                           0 = alle                          */
    struct cod_t64 pts;                 /* RD_NEXT mit CP_PTS; RD_SEEKT:
                                           gewuenscht, danach die Zeit des
                                           I-Bildes, mit dem es weitergeht   */
    cod_u32        now;                 /* RD_NEXT, 6.10: so weit ist die Wiedergabe
                                           (ms), 0 = unbekannt. Kommt die Datei nicht
                                           nach, darf der Leser Bilder bis zum
                                           naechsten I-Bild auslassen, damit der Ton
                                           nicht aussetzt; aeltere kennen es nicht */
    cod_u32        rsv[7];
};
#define RDR_REQMIN  44                  /* so lang war der Auftrag in 1.0    */
#pragma pack(pop)

#define RD_MINBUF   0x7000

#define RD_INFO     0
#define RD_OPEN     1                   /* Datei erkennen, Stelle 0          */
#define RD_NEXT     2                   /* naechstes Stueck nach buf, len = 0:
                                           Ende                              */
#define RD_SEEK     3                   /* danach CX_FLUSH; ohne RF_SEEK nur an
                                           den Anfang (pos = 0)              */
/* 1.1, mehrere Spuren: Sie liegen in einer Datei verschraenkt, RD_NEXT liefert
   sie, wie sie kommen; der Rufer verteilt sie */
#define RD_TRACK    4                   /* Spur track beschreiben            */
#define RD_SEEKT    5                   /* alle Spuren: zum letzten I-Bild der
                                           Spur track, das nicht hinter pts
                                           liegt. buf dient als Ablage       */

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
