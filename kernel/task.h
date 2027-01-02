/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Taskverwaltung: struct task und LDT-Zugriff, gemeinsam fuer
 * die Kernelteile. Vorher nur in kernel.c.
 */
#ifndef TASK_H
#define TASK_H

#define T_FREE  0
#define T_READY 1           /* laeuft oder schlaeft bis 'wake'           */
#define T_WAIT  2           /* wartet auf das Ende eines Kindprogramms   */
#define T_BLOCK 3           /* schlaeft in einem Treiber (DevHlp ProcBlock) */
#define T_SUSP  4           /* Thread angehalten (THREAD_SUSPEND)        */
struct task {
    unsigned char state;
    unsigned long wake;
    int           session;
    int           parent;   /* -1: Sitzungsinhaber                       */
    char          name[13];                       /* fuer die Titelzeile   */
    unsigned char drive;                          /* aktuelles Laufwerk    */
    pg_t          img_unit, code_unit;      /* Seiten: Daten (V1: alles), */
    unsigned      img_cnt, code_cnt;        /* V2: Code, geteilt         */
    unsigned      sig_tramp, sig_mask;          /* DosSetSigHandler      */
    unsigned char std[3];                       /* Eintraege fuer Handle 0-2 */
    unsigned char bg;                           /* EXEC_BG: weckt/schliesst nichts */
    unsigned char nocon;                        /* EXEC_DETACH: ohne Konsole (erbt) */
    unsigned char lfn;                          /* FX_FLAG_LONGNAMES         */
    unsigned char sig_pending, in_sig;
    unsigned char rc;                           /* Rueckgabewert (DosExit)  */
    unsigned char ab;                           /* abgebrochen (Strg+C, Ausnahme) */
    unsigned char child_rc;                     /* des zuletzt beendeten Kindes */
    unsigned char child_ab;                     /* ... und ob abgebrochen   */
/* rc/ab und child_rc/child_ab als ein Wort (spart Code im ersten Segment) */
#define RCAB(t)     (*(unsigned short *)&task[t].rc)
#define CRCAB(t)    (*(unsigned short *)&task[t].child_rc)
    unsigned char hold;                         /* haelt SHUTDOWN auf (fragt) */
    unsigned char want_lock;                    /* braucht die Kernelsperre zurueck */
    unsigned char lock_depth;                   /* ihre Tiefe beim Abgeben  */
    volatile unsigned char block_rc;            /* ProcBlock: 0 geweckt, 1 Frist */
    unsigned long block_id;                     /* ProcBlock: Ereignis       */
    unsigned long block_until;                  /* ProcBlock: Frist, 0 = keine */
    unsigned char v86;                          /* DOS-Box (v86.c)          */
    /* Phase 6, Stufe 3: Sperren je Laufwerk/Treiber */
    unsigned char vkey;                         /* gehaltene Laufwerkssperre + 1 */
    unsigned char eakey;                        /* haelt die EA-Sperre (VK_EA)  */
    unsigned char wait_k;                       /* wartet: Laufwerk + 1, 80h|Treiber */
    unsigned char may_rel;                      /* Treiberauftrag mit eigenem DMABUF:
                                                   ProcBlock gibt die Kernelsperre ab */
    unsigned char kill_req;                     /* beenden, sobald die Operation fertig;
                                                   Bit 1: wird gerade abgebaut */
    unsigned char susp;                         /* THREAD_SUSPREQ: anhalten, sobald
                                                   der Aufruf fertig ist */
    unsigned char lk_quiet;                     /* Sperre freiwillig abgegeben (EXEC,
                                                   Schlafen): kein Plattenzustand offen */
    unsigned long cpu;                          /* Rechenzeit in Takten (PS/TOP) */
    unsigned short nemods;                      /* benutzte DLLs (neload.c) */
    unsigned char prty;                         /* 6.5 Stufe 7: Klasse << 5 | Stufe */
    unsigned long seen;                         /* zuletzt gelaufen/nicht bereit
                                                   (MAXWAIT im Scheduler) */
    unsigned char proc;                         /* 6.5 Stufe 6: Prozess (erster
                                                   Thread) - bei Prozessen = eigener
                                                   Platz, bei Threads der Platz des
                                                   Prozesses */
};
/* Was dem Prozess gehoert (LDT, Speicher, Handles, Verzeichnisse,
   Umgebung, Laufwerk, Signale, Rueckgabewert), steht beim ersten Thread:
   PR(t). Je Thread (Platz): TSS, Kernelstapel, 287, DMABUF/Kontext,
   Sperren, Zustand. */
#define PR(t)       (task[t].proc)
#define ISTHR(t)    (task[t].proc != (unsigned char)(t))

/* Tabelle der offenen Dateien (kernel.c; procfs.c liest mit) */
struct ofile {
    signed char     owner;  /* Task, die das Handle hat, oder -1         */
    unsigned char   refs;   /* Verweise (Handle + Standard-Handles), 0 = frei */
    unsigned char   kind;   /* OF_*                                      */
    unsigned char   pipe;   /* OF_PRD/OF_PWR: Nummer der Pipe            */
    struct ifs_file f;
    unsigned long   pos;
    char            path[IFS_PATHLEN];  /* kanonisch, fuer "in Benutzung" */
    unsigned char   posh;   /* Stelle / 4 GB (FAPI_SEEKL, nur ufs.c)     */
    unsigned char   werr;   /* Stand von vol[].werr, den das Programm kennt */
};
#define OF_FILE 0
#define OF_PRD  1           /* Leseende einer Pipe                      */
#define OF_PWR  2           /* Schreibende einer Pipe                   */
#define OF_CON  3           /* Konsole (Tastatur/Bildschirm der Sitzung) */
#define DASD_LBA  0x80      /* OF_DASD: f.flags, pos in Sektoren (DRV_OPEN_LBA) */
#define DASD_DISK 1         /* OF_DASD mit f.attr = DASD_DISK: ganze Platte,
                               f.drive = Blockgeraet (DosOpenDisk)      */
#define OF_DASD 5           /* Laufwerk als Ganzes (f.drive), pipe = gesperrt;
                               4 markiert eine schon geschlossene Datei      */
#define OF_LPT  6           /* Drucker PRN/LPT1-3 (f.drive = 0-2)        */
#define OF_NUL  7           /* NUL                                      */
#define OF_COM  8           /* COM1-9/AUX (f.drive = 0-8, ab 4 Treiber) */
#define OF_SOCK 9           /* Socket (TCPIP.SYS), f.first = Nummer im Stapel */
#define OF_NPIPE 10         /* Named Pipe (npipe.c): f.first = Platz | Generation << 8,
                               pipe = 0 Diener, 1 Kunde                 */
#define HBASE   3           /* Handles 0-2: Standard, ab 3: eigene Dateien */
#define CONS    0           /* Eintrag 0 ist die Konsole                */
extern struct ofile __far *files;
extern unsigned nfiles;
/* offene Dateien und Verzeichnisse aufzaehlen (oflist.c, fapi_abi.h
   PROC_FILES): only = Prozess oder OFL_ALL */
struct fapi_ofile;
unsigned __far of_list(unsigned only, struct fapi_ofile __far *r);
int __far of_read(int k, unsigned sel, unsigned off, unsigned len);
unsigned __far of_seek(int k, unsigned usel, unsigned p, unsigned how, int l);

/* geladene Treiber (kernel.c) */
struct drvslot {
    unsigned char used;
    unsigned      entry;
    unsigned      unit, cnt;
    unsigned      maxcnt;               /* Bloecke je READ (INIT, >= 1) */
    char          name[13];
};
extern struct drvslot drv[NDRV];

extern struct task task[NTASK];
/* 6.5 Stufe 5: Befehlszeile und aktuelles Verzeichnis je Task im
   Taskbereich (kern.h TD_*) */
#define TARGS(t)    ((char __far *)MK_FP(TD_SEL(PR(t)), TD_ARGS))
#define TCWD(t)     ((char __far *)MK_FP(TD_SEL(PR(t)), TD_CWD))
extern pg_t td_pg[NTASK];                       /* Taskbereich (0 = keiner) */
extern unsigned char ntask;                     /* TASKS= (16..NTASK)       */
/* seltene Felder im Taskbereich (TD_MISC) statt in struct task */
#define TSIGSAVE(t) ((unsigned short __far *)MK_FP(TD_SEL(t), TD_MISC))   /* Rahmen + AX waehrend des Handlers */
#define TSIGSAVEX(t) ((unsigned short __far *)MK_FP(TD_SEL(t), TD_CS))   /* PUSHAD/FS/GS des Rahmens (6.6, 36 Byte) */
#define TSIGCS(t)   (*(unsigned short __far *)MK_FP(TD_SEL(t), TD_CS + 36))  /* CS, DS beim Aufruf */
#define TSIGDS(t)   (*(unsigned short __far *)MK_FP(TD_SEL(t), TD_CS + 38))  /* von DosSetSigHandler */
#define TXCPT(t)    ((unsigned short __far *)MK_FP(TD_SEL(t), TD_CS + 40))   /* SEG_XCPTHND: IP, CS, SP, SS (CS 0 = aus) */
#define TRTC(t)     ((unsigned long __far *)MK_FP(TD_SEL(t), TD_CS + 52))    /* FAPI_GETDATETIME: Datum/Zeit (0 = keine), Takt dazu */
#define THINH(t)    ((unsigned char __far *)MK_FP(TD_SEL(t), TD_CS + 60))   /* Handles, die Kinder erben (Bit je Eintrag, 28 Byte) */
#define THGOT(t)    ((unsigned char __far *)MK_FP(TD_SEL(t), TD_CS + 88))   /* ... vom Elternprogramm geerbte      */
#define NHBITS      28
#define TGPH(t)     ((unsigned short __far *)MK_FP(TD_SEL(t), TD_CS + 48))   /* SEG_GPHND: IP, CS (0 = aus; Bit 1 von CS 0 = naechsten #GP durchlassen) */
#define TCKEY(t)    (*(unsigned long __far *)MK_FP(TD_SEL(PR(t)), TD_MISC + 32))  /* gleiches Programm? */
#define TCFSIZE(t)  (*(unsigned long __far *)MK_FP(TD_SEL(PR(t)), TD_MISC + 36))
#define TBORN(t)    (*(unsigned long __far *)MK_FP(TD_SEL(t), TD_MISC + 40))  /* Startzeit in Takten */
#define NLDT_MAX    7600            /* LDT-Eintraege je Task (hoechstens):
                                       Taskbereich bis 64 KB (TD_LDT + 8 * n);
                                       wie Windows 3.1 tausende Bloecke
                                       (CorelDRAW-5-Setup: ueber 2000) */
/* Eintraege der LDT des Prozesses (waechst nach Bedarf, kernel.c ldt_grow);
   freie Plaetze zeigen auf die leere Seite -> 0 */
#define LDTN(t)     (*(unsigned __far *)MK_FP(TD_SEL(PR(t)), TD_MISC + 44))
#define TLDTLO(t)   (*(unsigned __far *)MK_FP(TD_SEL(PR(t)), TD_MISC + 46))  /* darunter kein freier LDT-Eintrag (ldt_free) */
extern unsigned nldt;
extern unsigned image_units;            /* Seiten der Programmabbilder (MEM) */
#ifndef NLDT
#define NLDT        nldt
#endif
/* flaches Fenster eines Win32-Programms (SEG_W32WIN): eigener Daten-
   eintrag mit D-Bit, gibt es sonst nicht (SEG_SETDESC: nur Aliase, Code) */
#define D_W32(d)    (((d)->rsv & 0x50) == 0x40 && ((d)->access & 0x18) == 0x10)
#define D_ALIAS     0x0010          /* AVL-Bit (Byte 6): Eintrag ist Alias  */
#define LDT(t, i)   ((struct desc __far *)MK_FP(TD_SEL(PR(t)), TD_LDT + ((unsigned)(i) << 3)))

#endif
