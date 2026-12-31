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

#define CODEC_ABI   0x0102              /* Haupt- und Nebenfassung; Neues nur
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
};
#define CODEC_HEADMIN 72                /* so lang war der Kopf in 1.0       */
#define CF_FPU      0x0001              /* braucht einen Koprozessor         */
#define CF_PACKET   0x0002              /* genau ein Paket je Aufruf, sonst
                                           ein durchgehender Strom           */
#define CF_HALF     0x0004              /* kann CO_HALF                      */
#define CF_MONO     0x0008              /* kann CO_MONO                      */
#define CF_ONE      0x0010              /* hat beschreibbare Variablen: ein Strom
                                           je geladenem Block                */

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

/* Ergebnis (EAX) */
#define CR_OK       0                   /* made kann 0 sein: weiter rufen    */
#define CR_MORE     1                   /* braucht mehr Eingabe              */
#define CR_END      2                   /* CD_LAST: alles ausgegeben         */
#define CR_BAD      3                   /* falscher Auftrag, kein Speicher   */

#endif
