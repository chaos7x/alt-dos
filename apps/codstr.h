/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codstr.h - Codec-Dienst, Seite der Programme (6.9, docs/CODEC.md
 * "Codec-Dienst"): sucht zu einer Tondatei den Dateileser (*.RDR,
 * codec/reader.h) und den Dekoder (*.COD, codec/codec.h) und spielt sie.
 *
 * Welche es gibt, steht in \DOS\SYSTEM\CODECS.INI, dem Abbild der Registry
 * (HKLM\SYSTEM\CurrentControlSet\Control\MediaCodecs, Wert Modules; REGSRV
 * fuehrt beide zusammen) - so braucht PLAY keinen Registry-Dienst. Dahinter
 * gelten immer die mitgelieferten. Eine Datei je Programm.
 */
#ifndef CODSTR_H
#define CODSTR_H
#include "codblk.h"
#include "../codec/reader.h"

#define CS_WHAT 128
struct cs_mod {
    char kind;                          /* 'R' Dateileser, 'D' Dekoder       */
    char own;                           /* 1 = aus CODECS.INI                */
    char file[64];                      /* ohne Pfad: \DOS\SYSTEM            */
    char what[CS_WHAT];                 /* Endungen bzw. Kennungen; leer =
                                           abgeschaltet                      */
};
#define CS_NMOD 16
extern struct cs_mod cs_mods[CS_NMOD];
extern unsigned cs_nmod;
void cs_list(void);                     /* einlesen (cs_open tut es selbst)  */
void cs_path(char *out, const char *file);      /* voller Pfad, FAPI_PATHLEN */
int  cs_known(const char *name);        /* 1 = ein Leser nennt diese Endung  */
void cs_exts(char *out, unsigned n);     /* "*.MP3;*.M4A..." fuer Dateidialoge */
int  cs_has(const char *list, const char *w);      /* w in der Liste?       */
const char *cs_ext(const char *name);
unsigned cs_rdinfo(const char *path, struct rdr_info *ri);      /* Leser fragen */

/* Datei: cs_open -> CB_* (codblk.h) oder CS_* */
#define CS_FILE     16                  /* Datei nicht da                    */
#define CS_UNKNOWN  17                  /* kein Leser kennt sie              */
#define CS_EMPTY    18                  /* darin ist nichts Spielbares       */
#define CS_NODEC    19                  /* kein Dekoder fuer cs.format       */
#define CS_NORDR    20                  /* Leser fehlt oder passt nicht      */
struct cs_info {
    unsigned long format, rate, bitrate;
    unsigned long total;                /* ms, 0 unbekannt                   */
    unsigned      chans;
    unsigned char seek;                 /* kann springen                     */
};
extern struct cs_info cs;
extern char cs_mod_path[FAPI_PATHLEN];  /* zuletzt versuchtes Modul (Meldung) */
unsigned cs_open(const char *path, unsigned opt, const char *dec);
void cs_close(void);
unsigned long cs_seek(unsigned long ms);        /* -> wirkliche Stelle       */

/* spielen ab der Stelle: cs_run kehrt am Ende zurueck, cs_go laeuft in
   eigenem Thread (cs_busy, cs_result), Schluss mit cs_stop */
#define CSR_END     0
#define CSR_STOP    1
#define CSR_NOAUD   2                   /* Audiogeraet belegt, Format        */
#define CSR_NONE    3                   /* kein Ton in der Datei             */
#define CSR_MEM     4
unsigned cs_run(int measure);           /* measure: ohne Ton, so schnell es geht */
unsigned cs_go(void);                   /* 0 = laeuft                        */
void cs_stop(void);
unsigned long cs_where(void);           /* ms                                */
extern volatile unsigned char cs_busy, cs_result, cs_halt;
extern void (*cs_first)(void);          /* erstes Stueck Ton (cb_req)        */
extern int (*cs_poll)(void);            /* 1 = aufhoeren                     */
extern unsigned cs_gaps;                /* Ring lief leer                    */
extern unsigned long cs_ticks, cs_smp;  /* Takte im Dekoder, Werte je Kanal  */
#endif
