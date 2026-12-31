/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Tabellen der IPC (sem.c, shrseg.c, ipc7.c, npipe.c) und der
 * seriellen Schnittstellen (comirq.c), die PROCFS mitliest (\\SYSVIPC,
 * \\PIPES, \\TTY\\DRIVER\\SERIAL). Nach fapi_abi.h einbinden.
 */
#ifndef IPCTAB_H
#define IPCTAB_H
#include "mem.h"

/* Systemsemaphoren, sem_sel = 0: noch keine */
#define NSEM        32
struct ksem {
    unsigned char used, set, excl, died;
    signed char   owner;                /* Task, -1 = keiner              */
    unsigned char gen;
    unsigned      cnt;                  /* REQUEST des Besitzers          */
    unsigned char opens[NTASK];
    char          name[FAPI_PATHLEN];
};
extern unsigned sem_sel;
#define KSEM(i) ((struct ksem __far *)MK_FP(sem_sel, (i) * sizeof(struct ksem)))

/* gemeinsame Segmente; Plaetze ab NSHRN haben keinen Namen (Bildpuffer der
   Medien-Bibliothek, 6.10): ihr Eintrag endet vor name */
#define NSHRN       32
#define NSHR        (NSHRN + 320)       /* zwei Bilder 1920 x 1200 x 32   */
struct kshr {
    unsigned char used, rsv;
    unsigned      refs;                 /* LDT-Eintraege darauf           */
    pg_t          pg;                   /* erste Seite                    */
    unsigned      units, limit;
    char          name[FAPI_PATHLEN];   /* "" = ohne Namen (nur GIVE)     */
};
extern unsigned shr_sel;
#define KSHR_X      (sizeof(struct kshr) - FAPI_PATHLEN)
#define KSHR_SZ     (NSHRN * sizeof(struct kshr) + (NSHR - NSHRN) * KSHR_X)
#define KSHR(i) ((struct kshr __far *)MK_FP(shr_sel, (i) < NSHRN ? (i) * sizeof(struct kshr) : \
                 NSHRN * sizeof(struct kshr) + ((i) - NSHRN) * KSHR_X))

/* Warteschlangen */
#define NQUE        24                  /* GUI.EXE und ihre Programme (NWT)  */
#define NQE         64
struct qe {
    unsigned short req, len, seq;
    unsigned long  data;
    unsigned char  prty, pid;
};
struct que {
    unsigned char used, gen, order, owner, n, rsv;
    unsigned short seq;
    struct qe e[NQE];
    char name[FAPI_PATHLEN];
};
extern unsigned que_sel;
#define KQUE(i) ((struct que __far *)MK_FP(que_sel, (i) * sizeof(struct que)))

/* Named Pipes */
#define NNP         8
struct ring { unsigned head, cnt, rem; };   /* rem: Rest der Nachricht   */
struct knp {
    unsigned char used, state, msg, gen;    /* gen: Kunde                 */
    unsigned char srv, cl;                  /* Seite haelt ihr Ende       */
    signed char   cltask;                   /* CALL ohne Handle: Task     */
    unsigned char flags, max;           /* NP_*, Instanzen (0 beliebig)   */
    unsigned char mode[2];              /* NPM_* Diener, Kunde            */
    unsigned long ms;                   /* Vorgabefrist, 0 = keine        */
    struct ring   r[2];                     /* 0: zum Diener, 1: zum Kunden */
    char          name[FAPI_PATHLEN];
};
extern unsigned np_sel;
#define KNP(i)  ((struct knp __far *)MK_FP(np_sel, (i) * sizeof(struct knp)))

/* COM1-4 mit Interrupt */
struct comi {
    unsigned sel;                       /* Ring, 0 = noch keiner         */
    volatile unsigned in, out;          /* in == out: leer               */
    unsigned char opens, retry;         /* retry wie fapi_comcfg         */
    unsigned char fifo;                 /* 16550A: 16 Zeichen            */
    unsigned char mcr;
    volatile unsigned char lost;        /* LSR-Fehlerbits seit der letzten Abfrage */
};
extern struct comi cm[4];
#endif
