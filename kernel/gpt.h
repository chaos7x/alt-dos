/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - GUID-Partitionstabelle lesen (gpt.c, KTEXT5)
 */
#ifndef KGPT_H
#define KGPT_H
#include "../include/gpt.h"

/* vol[].part: 1-4 Eintrag im MBR, ab 5 logisches Laufwerk (hoechstens 28),
   GPT_PART + n Eintrag n (ab 0) einer GPT */
#define GPT_PART    128
#define IS_GPTPART(p) ((p) >= GPT_PART)

struct gpt {
    int            dev;
    unsigned long  ent;                 /* erster Sektor der Eintraege   */
    unsigned       n, esize;            /* Eintraege, Bytes je Eintrag   */
    unsigned long  start, size;         /* gpt_entry: letzter Eintrag    */
    unsigned char  type;                /* GT_*                          */
};

/* 1 = Platte hat eine gueltige GPT. 0 ohne EEh im MBR kostet nur Sektor 0;
   beide benutzen DMABUF */
int __far gpt_open(int dev, struct gpt *g);
/* Eintrag i nach g->start/size/type; 0 = leer oder hinter 2 TB */
int __far gpt_entry(struct gpt *g, unsigned i);
/* Wechselplatte: Partition fuer Laufwerk d suchen (rem_locate in fat.c);
   -2 = keine GPT */
int __far gpt_rem(int d);

#endif
