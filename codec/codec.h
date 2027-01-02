/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * codec.h - Schnittstelle der Dekoder (6.9, docs/CODEC.md)
 *
 * Ein Dekoder ist flacher 32-Bit-Code ohne Betriebssystem: keine Aufrufe
 * nach aussen, keine beschreibbaren Variablen, kein Laufzeitsystem. Allen
 * Speicher gibt der Rufer. Dieselbe Quelle laeuft damit
 *   - in der 6.x als Block (*.COD), den ein 16-Bit-Programm in ein flaches
 *     Fenster laedt und fern ruft (apps/codblk.h),
 *   - in der 7.x als gewoehnlicher 32-Bit-Code in einer DLL.
 *
 * Trennung von Dateileser und Dekoder: Der Dekoder bekommt nur Tondaten,
 * keine Dateinamen und keine Marken (ID3). Behaelter wie M4A oder Ogg
 * zerlegt ein Dateileser und reicht einzelne Pakete weiter (CF_PACKET).
 */
#ifndef CODEC_H
#define CODEC_H

#define CODEC_ABI   0x0106              /* Haupt- und Nebenfassung; Neues nur
                                           hinten, Nullen heissen "nicht da" */
#define CODEC_BASE  0x10000UL           /* dorthin ist jeder Block gelinkt   */
#define CODEC_PAD   64                  /* so viele lesbare Byte muessen hinter der
                                           Eingabe stehen, am Ende Nullen    */

#ifdef __386__                          /* Watcom 32 Bit                     */
#define CODEC_FAR32 1
#endif
#if defined(CODEC_FAR32) || defined(__GNUC__)
typedef unsigned int   cod_u32;
typedef unsigned char *cod_ptr;         /* im Dekoder: flacher Zeiger        */
#else
typedef unsigned long  cod_u32;
typedef unsigned long  cod_ptr;         /* im 16-Bit-Rufer: Lage im Fenster  */
#endif

/* Zeit oder Zahl mit 64 Bit, hi mit Vorzeichen. Die 6.x rechnet mit 32 Bit
   und lehnt ab, was nicht hineinpasst; die Schnittstelle bleibt gleich */
struct cod_t64 { cod_u32 lo, hi; };

/* Kopf am Anfang des Blocks */
struct codec_head {
    char           magic[4];            /* "ATCD"                            */
    unsigned short abi;                 /* CODEC_ABI                         */
    unsigned short size;                /* Laenge dieses Kopfs               */
    cod_u32        entry;               /* Einsprung (flach): fern rufen, EAX
                                           = struct codec_req, zurueck mit
                                           RETF; alle Segmente flach         */
    cod_u32        work;                /* Arbeitsspeicher je Strom          */
    cod_u32        stack;               /* noetiger Stapel                   */
    cod_u32        outmax;              /* groesstes Stueck Ton in Byte      */
    cod_u32        inmin;               /* so viel Eingabe genuegt immer     */
    unsigned short flags;               /* CF_*                              */
    unsigned short cpu;                 /* mindestens: 386, 486, 586         */
    char           name[16];            /* fuer den Benutzer, mit 0          */
    char           formats[24];         /* Kennungen mit Leerzeichen, mit 0  */
    /* ab hier 1.1, nur wenn size so weit reicht */
    cod_u32        image;               /* Platz ab CODEC_BASE: Datei und dahinter
                                           genullte Variablen; 0 = Dateilaenge */
    /* ab hier 1.2 */
    char           more[40];            /* weitere Kennungen, wenn formats
                                           nicht reicht                      */
    /* ab hier 1.5 */
    cod_u32        wpix;                /* Bild: zu work kommen so viele Byte je
                                           Bildpunkt dazu (struct codec_vreq.wlen).
                                           Gibt es weniger, versucht der Block es
                                           damit; 0 = work genuegt           */
};
#define CODEC_HEADMIN 72                /* so lang war der Kopf in 1.0       */
#define CODEC_HEADMORE (CODEC_HEADMIN + 4 + 40) /* ... mit more (1.2) ...    */
#define CODEC_HEADPIX (CODEC_HEADMORE + 4)      /* ... und mit wpix (1.5)    */
#define CF_FPU      0x0001              /* braucht einen Koprozessor         */
#define CF_PACKET   0x0002              /* genau ein Paket je Aufruf, sonst
                                           ein durchgehender Strom           */
#define CF_HALF     0x0004              /* kann CO_HALF                      */
#define CF_MONO     0x0008              /* kann CO_MONO                      */
#define CF_ONE      0x0010              /* hat beschreibbare Variablen: ein Strom
                                           je geladenem Block                */
#define CF_VIDEO    0x0020              /* 1.3: Bilddekoder, nur CX_V*       */
#define CF_AHEAD    0x0040              /* 1.6: kann CV_AHEAD und nimmt mit
                                           CX_VFEED viele Pakete auf Vorrat  */

/* Auftrag. Eingaben des Rufers, darunter Ergebnisse des Dekoders */
struct codec_req {
    cod_u32        fn;                  /* CX_*                              */
    cod_ptr        work;                /* head.work Byte, durch 8 teilbar   */
    cod_ptr        in;                  /* Eingabe                           */
    cod_u32        inlen;
    cod_ptr        out;                 /* head.outmax Byte                  */
    cod_u32        opt;                 /* CX_OPEN: CO_*; CX_DECODE: CD_*    */

    cod_u32        used;                /* verbrauchte Eingabe; den Rest beim
                                           naechsten Mal wieder vorlegen     */
    cod_u32        made;                /* Ton in out in Byte                */
    cod_u32        rate;                /* Abtastrate von out                */
    cod_u32        chans;               /* 1 oder 2, verschraenkt, 16 Bit    */
    cod_u32        bitrate;             /* Bit je Sekunde, 0 = unbekannt     */
    cod_u32        errors;              /* uebergangene Fehler seit CX_OPEN  */
    cod_u32        format;              /* 1.1, CX_OPEN: CODEC_ID(...), 0 = der
                                           Block kennt nur eins. rate und chans
                                           nennt dann der Behaelter          */
};
#define CODEC_ID(a, b, c, d) ((cod_u32)(a) | (cod_u32)(b) << 8 | \
                              (cod_u32)(c) << 16 | (cod_u32)(d) << 24)

#define CX_OPEN     1                   /* Strom beginnen. CX_OPEN: in/inlen =
                                           Angaben des Behaelters (AAC, ALAC),
                                           sonst 0                           */
#define CX_DECODE   2                   /* hoechstens ein Stueck Ton         */
#define CX_FLUSH    3                   /* nach einem Sprung in der Datei    */
#define CO_HALF     0x0001              /* halbe Abtastrate, weniger Last    */
#define CO_MONO     0x0002              /* Stereo zu Mono gemischt, ebenso    */
#define CD_LAST     0x0001              /* dahinter kommt nichts mehr        */
#define CD_PART     0x0002              /* CX_DECODE: Paket geht im naechsten Aufruf
                                           weiter (6.10; darf man uebergehen) */

/* ---- Bild (1.3, docs/MEDIEN.md) ------------------------------------------
   Eigener Auftrag mit eigener Struktur; EAX zeigt darauf, fn steht an
   derselben Stelle. size nennt, was der Rufer kennt: ein Dekoder schreibt nie
   dahinter und liest dort Nullen. Reserven sind genullt.
   Zeiten: ganze Zahlen in der Zeitbasis der Spur (struct rdr_track.tnum/tden),
   der Dekoder rechnet nur mit dur weiter. */
struct codec_vreq {
    cod_u32        fn;                  /* CX_V*                             */
    cod_u32        size;                /* sizeof(struct codec_vreq)         */
    cod_ptr        work;                /* head.work Byte, durch 16 teilbar  */
    cod_ptr        in;                  /* CX_VOPEN: Angaben des Behaelters;
                                           CX_VFEED: verdichtete Daten       */
    cod_u32        inlen;
    cod_ptr        out;                 /* CX_VDRAW: hierhin                 */
    cod_u32        outlen;
    cod_u32        opt;                 /* CX_VFEED: CP_*; CX_VDECODE: CV_*  */
    cod_u32        format;              /* CX_VOPEN: CODEC_ID(...)           */
    struct cod_t64 pts;                 /* CX_VFEED mit CP_PTS: Zeit des ersten
                                           Bildes, das in diesem Stueck beginnt;
                                           CX_VDECODE: Zeit des Bildes       */
    struct cod_t64 dur;                 /* CX_VOPEN: Dauer eines Bildes      */
    /* Ergebnisse */
    cod_u32        used;                /* CX_VFEED: angenommen, sonst spaeter
                                           noch einmal vorlegen              */
    cod_u32        made;                /* CX_VDECODE: 1 = neues Bild        */
    cod_u32        type;                /* CVT_*                             */
    cod_u32        serial;              /* zaehlt die Bilder                 */
    cod_u32        errors;
    cod_u32        width, height;       /* 0, solange unbekannt (auch
                                           Eingabe bei CX_VOPEN)             */
    cod_u32        anum, aden;          /* Seitenverhaeltnis eines Punktes   */
    cod_u32        tcode;               /* Timecode des Bildes aus dem Strom:
                                           hh << 24 | mm << 16 | ss << 8 | Bild */
    cod_u32        tcflags;             /* CTC_*                             */
    cod_ptr        plane[4];            /* Ebenen Y, Cb, Cr, Deckung; gueltig bis
                                           zum naechsten CX_VDECODE          */
    cod_u32        pitch[4];
    cod_u32        layout;              /* CVL_*                             */
    cod_u32        depth;               /* Bit je Wert, 8 oder mehr (16 Bit je
                                           Wert, rechtsbuendig)              */
    cod_u32        matrix;              /* 0 unbekannt, 1 BT.601, 2 BT.709,
                                           3 Cinepak (1.4)                   */
    cod_u32        range;               /* 0 = 16..235, 1 = 0..255           */
    /* CX_VDRAW: das zuletzt gelieferte Bild umrechnen */
    cod_u32        dw, dh;              /* so gross waere das ganze Bild     */
    cod_u32        y0, rows;            /* nur diese Zeilen davon, 0 = oben  */
    cod_u32        dpitch;              /* Byte je Zeile                     */
    cod_u32        dfmt;                /* CVF_*                             */
    cod_u32        wlen;                /* 1.5, CX_VOPEN: so gross ist work, wenn
                                           der Kopf wpix nennt               */
    cod_u32        rsv[17];
};
#define CX_VOPEN    16                  /* Strom beginnen                    */
#define CX_VFEED    17                  /* Daten geben                       */
#define CX_VDECODE  18                  /* naechstes Bild in Zeigefolge: CR_OK,
                                           CR_MORE = erst CX_VFEED, CR_END   */
#define CX_VFLUSH   19                  /* Sprung: alles vergessen, naechstes
                                           Stueck beginnt mit einem I-Bild   */
#define CX_VDRAW    20
#define CP_PTS      0x0001              /* pts gilt                          */
#define CP_KEY      0x0002              /* unabhaengiges Bild (Behaelter)    */
#define CP_START    0x0004              /* hier beginnt ein Paket            */
#define CP_END      0x0008              /* und hier ist es zu Ende           */
#define CP_LAST     0x0010              /* dahinter kommt nichts mehr        */
#define CP_SIDE     0x0020              /* 1.4: kein Bild, sondern eine neue Farb-
                                           tabelle (AVI "xxpc")              */
#define CP_GAP      0x0040              /* 1.6: davor fehlt etwas (der Spieler
                                           liess Daten aus); was noch nicht zu
                                           einem Bild reichte, ist hinfaellig.
                                           Weiter mit dem naechsten I-Bild.
                                           Aeltere Module uebergehen es      */
#define CV_SSE      0x0100              /* CX_VOPEN, 1.5: das System sichert die
                                           SSE-Register beim Taskwechsel     */
#define CV_STREAM   0x0200              /* CX_VOPEN: Strom ohne Paketgrenzen
                                           (Spur ohne RT_PACKET)             */
#define CV_DTS      0x0800              /* 1.5, CX_VOPEN: Zeiten zaehlen in der
                                           Reihenfolge der Pakete (RT_DTS)   */
#define CV_BPP      0x0400              /* CX_VOPEN: in beginnt mit einem
                                           BITMAPINFOHEADER                  */
#define CV_ROT(n)   ((n) << 12)         /* 1.5, CX_VOPEN: Bild um n Viertel im Uhr-
                                           zeigersinn drehen; Breite, Hoehe und
                                           Seitenverhaeltnis kommen gedreht  */
#define CV_ROTM     0x3000
#define CV_SKIPB    0x0001              /* Bilder auslassen, auf die sich keines
                                           bezieht (Rechner zu langsam)      */
#define CV_SKIPREF  0x0002              /* alles bis zum naechsten I-Bild    */
#define CV_CATCH    0x0004              /* Bilder vor pts nicht liefern, was
                                           niemand braucht nicht dekodieren
                                           (bildgenaues Springen)            */
#define CV_SKIPBI   0x0010              /* 1.6: alle B-Bilder auslassen      */
#define CV_AHEAD    0x0008              /* 1.6, nur mit CF_AHEAD: ein Bild auf
                                           Vorrat dekodieren, keins liefern; made
                                           bleibt 0. CX_VDECODE ohne dies gibt
                                           danach erst den Vorrat heraus. CR_FULL =
                                           der Vorrat ist voll               */
#define CVT_I       1
#define CVT_P       2
#define CVT_B       3
#define CTC_VALID   0x0001              /* tcode gilt                        */
#define CTC_DROP    0x0002              /* Drop-Frame                        */
#define CVL_420     1                   /* Farbe halb so breit und hoch      */
#define CVL_422     2                   /* halb so breit                     */
#define CVL_444     3
#define CVL_RGB     4                   /* nur plane[0]: depth 8 (Farbtabelle),
                                           16 (555), 24 oder 32. pitch darf
                                           negativ sein (1.4)                */
#define CVL_CONV    5                   /* 1.5: andere Ablage, plane nicht
                                           benutzen; CX_VDRAW rechnet um     */
#define CVF_PAL     8                   /* 1 Byte: Farbwuerfel r * 36 + g * 6 + b,
                                           je 0..5, gerastert                */
#define CVF_555     15                  /* 2 Byte                            */
#define CVF_565     16
#define CVF_24      24                  /* B, G, R                           */
#define CVF_32      32                  /* B, G, R, 0                        */

/* Ergebnis (EAX) */
#define CR_OK       0                   /* made kann 0 sein: weiter rufen    */
#define CR_MORE     1                   /* braucht mehr Eingabe              */
#define CR_END      2                   /* CD_LAST: alles ausgegeben         */
#define CR_BAD      3                   /* falscher Auftrag, kein Speicher   */
#define CR_FULL     4                   /* 1.6: kein Platz mehr im Vorrat    */

#endif
