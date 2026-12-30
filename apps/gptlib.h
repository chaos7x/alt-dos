/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUID-Partitionstabelle (GPT) lesen und schreiben (gptlib.c): fuer
 * partlib.c (FDISK, CFDISK, DISKMAN), SETUP und die Formatierer, die den
 * Typ einer Partition aendern. Format: include/gpt.h.
 */
#ifndef GPTLIB_H
#define GPTLIB_H
#include "../include/gpt.h"

#define GPT_NONE 0                      /* keine (kein EEh im MBR)       */
#define GPT_OK   1
#define GPT_BAD  2                      /* EEh, aber beide Kopien ungueltig */
#define GPT_BIG  3                      /* gueltig, reicht aber ueber das Ende
                                           der Platte (oder 2 TB): nur lesen */

struct gpt {
    unsigned       h;                   /* Handle (DosOpenDisk, DRV_OPEN_LBA) */
    unsigned char *b;                   /* Puffer, 512 Byte              */
    unsigned long  total;               /* Sektoren der Platte           */
    unsigned long  my, ent;             /* Sektor des gelesenen Kopfs, seine Eintraege */
    unsigned long  alt;                 /* wo der hintere Kopf lag       */
    unsigned long  first, last;         /* nutzbar; last nach heutiger
                                           Plattengroesse                */
    unsigned long  nsec;                /* Sektoren der Eintraege        */
    unsigned       n, esize;            /* Eintraege, Bytes je Eintrag   */
    unsigned char  state;               /* GPT_*                         */
    unsigned char  fix;                 /* eine Kopie fehlt oder liegt
                                           nicht am Ende (Platte vergroessert) */
    unsigned char  type, boot;          /* gpt_get: GT_*, Startmerkmal   */
    unsigned long  start, size;         /* gpt_get                       */
};

#ifdef FAPI32
extern unsigned char gpt_ss;            /* vorher setzen: 512 << gpt_ss Byte je Sektor */
#endif

/* MBR (Sektor 0) muss in b stehen -> GPT_* */
int gpt_open(struct gpt *g, unsigned h, unsigned char *b, unsigned long total);
/* Eintrag i; 0 = leer. Hinter 2 TB: size = 0 */
int gpt_get(struct gpt *g, unsigned i);
/* alle Eintraege durchgehen: fn aendert Eintrag i an Ort und Stelle; danach
   beide Kopien schreiben, die hintere ans heutige Plattenende -> 0 ok */
int gpt_put(struct gpt *g, void (*fn)(unsigned i, unsigned char *e));
/* neue, leere Tabelle anlegen (Schutz-MBR schreibt der Aufrufer) -> 0 ok */
int gpt_make(struct gpt *g, unsigned h, unsigned char *b, unsigned long total);
/* beide Koepfe ungueltig machen (zurueck zum MBR) -> 0 ok */
int gpt_kill(struct gpt *g);

void gpt_kind(unsigned char *e, unsigned char type);    /* GT_* -> Kennung */
void gpt_guid(unsigned char *p);        /* neue zufaellige Kennung       */
void gpt_put32(unsigned char *p, unsigned long v);  /* 64 Bit, oben 0    */

/* Partition ab start auf Platte disk (DosQFSInfo.disk): Art auf type
   (GT_DATA, GT_LINUX) und Anfang auf nstart setzen -> 0 ok; b: Puffer */
int gpt_settype(unsigned disk, unsigned long start, unsigned long nstart,
                unsigned char type, unsigned char *b);

#endif
