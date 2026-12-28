/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.6 - Taskverwaltung und Dateitabelle fuer Kernelteile ausserhalb
 * von kernel.c (IPC aus 6.5: sem.c, shrseg.c, npipe.c, ipc7.c in KTEXT3)
 */
#ifndef TASK_H
#define TASK_H
#include "ifs.h"

/* LDT je Task: Eintrag 0 Code, 1 Daten/Stack, ab 2 per DosAllocSeg */
#define NLDT_MAX    512             /* Eintraege beim Start eines Tasks      */
#define NLDT_MIN    256             /* ... unter 3 MB RAM                    */
#define NLDT_TOP    8192            /* so weit waechst sie (kf_ldt_grow, shrseg.c):
                                       Win16-Programme teilen sich die LDT der
                                       GUI, Word 6 allein braucht 611        */
#if NLDT_MAX > 1024
#error ne_sh reicht nur fuer 1024 gemeinsame Eintraege
#endif
extern unsigned nldt;               /* ldt_init: nach Speichergroesse      */
extern unsigned ldt_n[];            /* Eintraege von Task t                */
extern unsigned ldt_lo[];           /* ab hier sucht ldt_free              */
extern unsigned ldt_u[];            /* gewachsen: eigener Block, sonst 0   */
extern unsigned ldt_base;           /* Block mit den kleinen LDTs          */
#define LDTN(t)     ldt_n[t]
#define LDT_UN(n)   ((n) >> 5)      /* Eintraege -> Einheiten zu 256 Byte  */
int  __far kf_ldt_grow(int t);      /* shrseg.c: 0 = verdoppelt            */
void __far kf_ldt_small(int t);     /* ... wieder klein (Taskende)         */
/* LDT von Task t: eigenes GDT-Fenster je Task (LDTW), Grenze = LDTN     */
#define LDT(t, i)   ((struct desc __far *)MK_FP(LDTW(t), (unsigned)(i) * 8))
/* Codesegment ohne Speicher: P = 0 und Basis CODE_GONE_LO (echte Basen sind
   durch 256 teilbar); neload.c abs_drop */
#define CODE_GONE_LO 0x00A6
#define CODE_GONE(d) (((d)->access & 0x98) == 0x18 && (d)->base_lo == CODE_GONE_LO)
int  __far abs_drop(unsigned n);    /* leeren Win16-Code freigeben         */
unsigned __far disc_one(int t, unsigned i);     /* geladener Win16-Code, */
int __far disc_drop(unsigned n);                /* ebenda                */
extern unsigned short ne_xcpt[NTASK][4];
extern unsigned char ne_innp[NTASK];    /* #NP-Handler laedt gerade Code  */
unsigned __far kf_mem_get_cur(unsigned n, int res);
unsigned __far kf_mem_avail_kb(void);
#define KSTACK 768                      /* Worte je Task; IFS-Module schachteln tief */
extern unsigned short kstack[NTASK][KSTACK];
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
    unsigned char   werr;   /* Stand von vol[].werr, den das Programm kennt */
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
extern unsigned nfiles;
extern struct ofile __far *files;

#endif
