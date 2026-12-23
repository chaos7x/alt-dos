/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.6 - Taskverwaltung und Dateitabelle fuer Kernelteile ausserhalb
 * von kernel.c (IPC aus 6.5: sem.c, shrseg.c, npipe.c, ipc7.c in KTEXT3)
 */
#ifndef TASK_H
#define TASK_H
#include "ifs.h"

/* LDT je Task: Eintrag 0 Code, 1 Daten/Stack, ab 2 per DosAllocSeg */
#define NLDT_MAX    816             /* LDT-Eintraege je Task; Word 6 braucht 611,
                                       Access 2.0 595. NTASK * NLDT * 8 muss in
                                       LDTD (64 KB) passen; 5.6.1 mit NTASK 8: 1024 */
#if NTASK * NLDT_MAX > 8192
#error LDTs aller Tasks passen nicht in LDTD (64 KB)
#endif
#define NLDT_MIN    256             /* unter 3 MB RAM (vorher 64 unter 3,5 MB) */
extern unsigned nldt;               /* ldt_init: nach Speichergroesse      */
#define NLDT        nldt
/* LDTs aller Tasks am Stueck im Segment LDTD (ldt_init) */
#define LDT(t, i)   ((struct desc __far *)MK_FP(LDTD, ((unsigned)(t) * NLDT + (i)) * 8))
#define LDT_FIRST_FREE 2
#define USEL(idx)   (((idx) << 3) | 4 | 3)  /* TI=1 (LDT), RPL 3          */
#define UCODE       USEL(0)
#define UDATA       USEL(1)

#define T_FREE  0
#define PR(t)   (t)                 /* 5.x: ein Thread je Prozess         */

struct task {
    unsigned char state;
    unsigned long wake;
    int           session;
    int           parent;   /* -1: Sitzungsinhaber                       */
    char          name[13];                       /* fuer die Titelzeile   */
    char          args[FAPI_ARGLEN];
    unsigned char drive;                          /* aktuelles Laufwerk    */
    char          cwd[IFS_PATHLEN];               /* "" = Stamm, "\DOS"   */
    unsigned      img_unit, img_cnt;        /* Datensegment (V1: alles)  */
    unsigned      code_unit, code_cnt;      /* V2: Codesegment, geteilt  */
    unsigned long code_key, code_fsize;     /* gleiches Programm?        */
    unsigned      sig_tramp, sig_mask;          /* DosSetSigHandler      */
    unsigned      sig_cs, sig_ds;               /* ... CS/DS des Aufrufers (NE) */
    unsigned char std[3];                       /* Eintraege fuer Handle 0-2 */
    unsigned char bg;                           /* EXEC_BG: weckt/schliesst nichts */
    unsigned char lfn;                          /* FX_FLAG_LONGNAMES         */
    unsigned char sig_pending, in_sig;
    unsigned short sig_save[15];                /* Rahmen + AX waehrend des Handlers */
    unsigned char rc;                           /* Rueckgabewert (DosExit)  */
    unsigned char ab;                           /* abgebrochen (Strg+C, Ausnahme) */
    unsigned char child_rc;                     /* des zuletzt beendeten Kindes */
    unsigned char child_ab;                     /* ... und ob abgebrochen   */
    unsigned long cpu;                          /* Rechenzeit in Takten (PS/TOP) */
    unsigned long born;                         /* Startzeit in Takten      */
    unsigned char hold;                         /* haelt SHUTDOWN auf (fragt) */
    unsigned char want_lock;                    /* braucht die Kernelsperre zurueck */
    unsigned char lock_depth;                   /* ihre Tiefe beim Abgeben  */
    unsigned char kwait;                        /* wartet in KbdCharIn      */
    volatile unsigned char block_rc;            /* ProcBlock: 0 geweckt, 1 Frist */
    unsigned long block_id;                     /* ProcBlock: Ereignis       */
    unsigned long block_until;                  /* ProcBlock: Frist, 0 = keine */
    unsigned char code_gone;                    /* Code verworfen (5.4)     */
    unsigned char nocon;                        /* EXEC_DETACH: ohne Konsole (erbt) */
    unsigned char prty;                         /* 5.6: Klasse << 5 | Stufe (ipc7.c) */
    unsigned short nemods;                      /* 5.6: benutzte DLLs (neload.c) */
};

extern struct task task[NTASK];

struct ofile {
    signed char     owner;  /* Task, die das Handle hat, oder -1         */
    unsigned char   refs;   /* Verweise (Handle + Standard-Handles), 0 = frei */
    unsigned char   kind;   /* OF_*                                      */
    unsigned char   pipe;   /* OF_PRD/OF_PWR: Nummer der Pipe            */
    struct ifs_file f;
    unsigned long   pos;
    char            path[IFS_PATHLEN];  /* kanonisch, fuer "in Benutzung" */
};
#define OF_FILE 0
#define OF_PRD  1           /* Leseende einer Pipe                      */
#define OF_PWR  2           /* Schreibende einer Pipe                   */
#define OF_CON  3           /* Konsole (Tastatur/Bildschirm der Sitzung) */
#define OF_NPIPE 10         /* Named Pipe (npipe.c), f.first = Instanz, pipe = Seite */
#define DASD_DISK 1         /* OF_DASD mit f.attr = DASD_DISK: ganze Platte,
                               f.drive = Blockgeraet (DosOpenDisk)      */
#define DASD_LBA  0x80      /* OF_DASD: f.flags, pos in Sektoren (DRV_OPEN_LBA) */
#define OF_DASD 5           /* Laufwerk als Ganzes (f.drive), pipe = gesperrt;
                               4 markiert eine schon geschlossene Datei      */
#define OF_LPT  6           /* Drucker PRN/LPT1-3 (f.drive = 0-2)        */
#define OF_NUL  7           /* NUL                                      */
#define OF_COM  8           /* COM1-4/AUX (f.drive = 0-3)               */
#define OF_SOCK 9           /* Socket (TCPIP.SYS), f.first = Nummer im Stapel */
#define HBASE   3           /* Handles 0-2: Standard, ab 3: eigene Dateien */
#define CONS    0           /* Eintrag 0 ist die Konsole                */
extern struct ofile __far *files;

#endif
