/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Druckerliste aus den Druckmodulen (gui/pdi.c, Druck-DDI) */
#ifndef PDEV_H
#define PDEV_H
#include "../include/pdi.h"

struct pdev {
    char  name[32];             /* Geraetename (WIN.INI, DEVMODE)        */
    char  tech[16];             /* GETTECHNOLOGY                         */
    WORD  caps, dpi, defdpi;    /* PDC_*, hoechste und Vorgabe-Aufloesung */
    WORD  res[5];               /* Aufloesungen, hoechste zuerst, 0 = Ende */
    WORD  work;                 /* Arbeitsbereich je Auftrag             */
    BYTE  dev;                  /* Geraet im Modul                       */
    PDIFN fn;                   /* PDIENTRY des Moduls                   */
};
#define NPDV 12
extern struct pdev __far pdv[NPDV];
extern short pdv_n;             /* Geraete, -1 = noch nicht gesucht      */
short pdi_scan(void);           /* einmal: Module suchen -> Zahl         */
#endif
