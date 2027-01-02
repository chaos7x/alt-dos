/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codstr.h - Codec-Dienst, Seite der Programme (6.9, docs/CODEC.md
 * "Codec-Dienst"): sucht zu einer Tondatei den Dateileser (*.RDR,
 * codec/reader.h) und den Dekoder (*.COD, codec/codec.h). Spielen tut
 * medlib.h.
 *
 * Welche es gibt, steht in \DOS\SYSTEM\CODECS.INI, dem Abbild der Registry
 * (HKLM\SYSTEM\CurrentControlSet\Control\MediaCodecs, Wert Modules; REGSRV
 * fuehrt beide zusammen) - so braucht PLAY keinen Registry-Dienst. Dahinter
 * gelten immer die mitgelieferten.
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
    const char *what;                   /* Endungen bzw. Kennungen; leer =
                                           abgeschaltet                      */
};
#define CS_NMOD 52
extern struct cs_mod cs_mods[CS_NMOD];
extern unsigned cs_nmod;
void cs_list(void);                     /* einlesen (cs_open tut es selbst)  */
void cs_path(char *out, const char *file);      /* voller Pfad, FAPI_PATHLEN */
int  cs_known(const char *name);        /* 1 = ein Leser nennt diese Endung  */
const char *cs_tok(const char *p, char *out, unsigned n);      /* naechstes Wort */
void cs_exts(char *out, unsigned n);     /* "*.MP3;*.M4A..." fuer Dateidialoge */
int  cs_has(const char *list, const char *w);      /* w in der Liste?       */
const char *cs_ext(const char *name);

/* Dateileser laden und nach seinen Angaben fragen: 0, CS_NORDR oder CB_NOMEM
   (kein Speicher, kein Platz in der Tabelle der DLLs) */
#ifdef FAPI32                           /* 7.x: eingebunden, kernel7/fapi/media.c */
typedef short (*RDFN)(struct rdr_req *);
#else
typedef short (__far __pascal *RDFN)(struct rdr_req __far *);
#endif
struct cs_rdr {
    unsigned mod;                       /* 0 = keiner geladen                */
    RDFN     fn;
};
unsigned cs_rdload(struct cs_rdr *d, const char *path, struct rdr_info *ri);
void cs_rdfree(struct cs_rdr *d);

/* Fehler (medlib.h), neben CB_* aus codblk.h */
#define CS_FILE     16                  /* Datei nicht da                    */
#define CS_UNKNOWN  17                  /* kein Leser kennt sie              */
#define CS_EMPTY    18                  /* darin ist nichts Spielbares       */
#define CS_NODEC    19                  /* kein Dekoder fuer das Format      */
#define CS_NORDR    20                  /* Leser fehlt oder passt nicht      */
extern char cs_mod_path[FAPI_PATHLEN];  /* zuletzt versuchtes Modul (Meldung) */
#endif
