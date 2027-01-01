/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - gemeinsame Kernel-Definitionen
 */
#ifndef KERN_H
#define KERN_H

#include <i86.h>

#pragma pack(1)

/* ---- GDT-Belegung ------------------------------------------------------ */
#define KCODE       0x08
#define KDATA       0x10
#define VIDEO       0x18
#define GATE_IDX    4               /* -> Selektor 0x20, RPL 3 = 0x23      */
#define TSS_K       0x28
#define SCRATCH     0x30            /* Kernel-Fenster auf beliebigen Speicher */
#define DMABUF      0x38            /* DMA-Puffer fuer Laufwerke           */
#define SCRATCH2    0x40            /* zweites Fenster, z. B. fuer Kopien   */

#define NTASK       96              /* Taskplaetze hoechstens (6.5 Stufe 5: 8 -> 32 -> 96,
                                       benutzbar: TASKS=, kernel.c ntask; mehr passt
                                       nicht: DGROUP + Stapelfenster < 64 KB; ueber 127:
                                       signed char fuer Tasks in Dateitabelle/Pipes) */
#define NSES        32              /* Sitzungen hoechstens (6.5 Stufe 5b, vorher = NTASK) */
#define NBOX        8               /* DOS-Boxen hoechstens: Taskplaetze 0..NBOX-1
                                       (Tabellen in v86.c, redir.c, vdd.c ...) */
#define BOX_KB      640             /* Speicher je Box ohne RMSIZE= (KB) */
#define NDRV        24              /* Geraetetreiber und IFS-Module; 6.3:
                                       6 -> 12 (Box-Module VCOM/VSB/VEMS/VEGA),
                                       12 -> 16 (Netz + Box-Module + SCSI);
                                       6.7: 16 -> 24 (USB: vier bis sechs
                                       Treiber; feste Selektoren +80h) */
#define NXG         12              /* Sperrgruppen ueber 0 (alle Treiber) */
#define KSTACK      2048            /* Kernelstapel je Task in Worten: eine
                                       Seite, ueber das Fenster hinter DGROUP
                                       (6.5 Stufe 5, kstk_* in kernel.c)  */
#define NKSEG       160             /* eigene Kernelsegmente (kseg_alloc); 6.2: 20 -> 28 (acht Loops);
                                       6.6: 28 -> 40 (VirtIO: je Warteschlange
                                       ein DH_DMABUF, je 1.0-Geraet ein
                                       DH_PHYSMAP - alle sechs Treiber zusammen
                                       brauchten mehr; feste Selektoren +60h);
                                       6.8: 40 -> 64 (viele Treiber + GUI +
                                       256 MB: kein Platz mehr fuer eine
                                       Named Pipe, SSH im TERMINAL; +C0h);
                                       6.10: 64 -> 160 (TCP-Ringe bis 42, Netz-
                                       karte 16, Rahmenring 18; +300h)    */
/* 6.5 (Stufe 5, mehr Tasks): erst alles Feste, die Eintraege je Task am
   Ende - die festen Selektoren haengen so nicht mehr an NTASK */
#define DRVC_IDX(i) (9 + 2 * (i))   /* Treibercode, Ring 0                 */
#define DRVC_SEL(i) (DRVC_IDX(i) * 8)
#define DRVD_SEL(i) (DRVC_SEL(i) + 8)           /* Treiberdaten           */
#define KSEG_IDX(i) (9 + 2 * NDRV + (i))
#define KCODE2_IDX  (9 + 2 * NDRV + NKSEG)
#define KCODE2      0x6C8           /* = KCODE2_IDX * 8; build.sh traegt ihn ein */
#define VWIN_IDX    (KCODE2_IDX + 1) /* Fenster in den Speicher einer DOS-Box */
#define VWIN        (VWIN_IDX * 8)  /* (Basis roh, ohne KALIAS; v86.c)     */
#define KCODE3_IDX  (KCODE2_IDX + 2) /* drittes Codesegment (v86.c)        */
#define KCODE3      0x6D8           /* = KCODE3_IDX * 8; build.sh traegt ihn ein */
#define FCACHE_IDX  (KCODE3_IDX + 1) /* FAT-Cache (fat.c), fest bei FCACHE_LIN */
#define FCACHE_SEL  (FCACHE_IDX * 8)
#define CTXWIN_IDX  (KCODE3_IDX + 2) /* Ablage des Kontexts je Task (Phase 6) */
#define CTXWIN      (CTXWIN_IDX * 8)
#define WBUF_IDX    (KCODE3_IDX + 3) /* Schreibpuffer je Task (bc_wb, Phase 6) */
#define WBUF        (WBUF_IDX * 8)
#define LDTD_IDX    (KCODE3_IDX + 4) /* Datenfenster auf die LDTs aller Tasks */
#define LDTD        (LDTD_IDX * 8)
#define KCODE4_IDX  (KCODE3_IDX + 5) /* viertes Codesegment (loop.c u. a.) */
#define KCODE4      0x700           /* = KCODE4_IDX * 8; build.sh traegt ihn ein */
#define KCODEI_IDX  (KCODE3_IDX + 6) /* Startcode (ITEXT), nach dem Start frei */
#define KCODEI      0x708           /* = KCODEI_IDX * 8; build.sh traegt ihn ein */
#define KIDATA_IDX  (KCODE3_IDX + 7) /* Texte des Startcodes (IDATA), ebenso */
#define KIDATA      0x710           /* = KIDATA_IDX * 8; build.sh traegt ihn ein */
#define KSTKPT_IDX  (KCODE3_IDX + 8) /* Seitentabelleneintrag des Stapelfensters */
#define KSTKPT      (KSTKPT_IDX * 8)
#define LDTD2_IDX   (KCODE3_IDX + 9) /* LDTs der Tasks 16-31 (LDTD: 0-15)   */
#define LDTD2       (LDTD2_IDX * 8)
#define KCODE5_IDX  (KCODE3_IDX + 10) /* fuenftes Codesegment (IPC, NE-Lader) */
#define KCODE5      0x728           /* = KCODE5_IDX * 8; build.sh traegt ihn ein */
#define KCODE6_IDX  (KCODE3_IDX + 11) /* Box-Code neben v86.c (DEM u. a.) */
#define KCODE6      0x730           /* = KCODE6_IDX * 8; build.sh traegt ihn ein */
#define BOXDAT_IDX  (KCODE3_IDX + 12) /* Felder der DOS-Boxen (v86.c struct boxdat) */
#define BOXDAT      (BOXDAT_IDX * 8)  /* nur da, solange boxcode.c sie haelt    */
#define BOXDAT_SIZE 4096
#define KPROCFS_IDX (KCODE3_IDX + 13) /* PROCFS.BIN, nur mit PROCFS= (procfs.c) */
#define KPROCFS     0x740           /* = KPROCFS_IDX * 8; build.sh traegt ihn ein */
#define TASKG_IDX   (KCODE3_IDX + 14) /* ab hier je Task: TSS, LDT, Bildschirm, RWIN */
#define TSS_IDX(i)  (TASKG_IDX + (i))
#define LDT_IDX(i)  (TASKG_IDX + NTASK + (i))
#define TD_IDX(i)   (TASKG_IDX + 2 * NTASK + (i))   /* Taskbereich (6.5 Stufe 5b) */
#define SCR_IDX(i)  (TASKG_IDX + 3 * NTASK + (i))   /* Bildschirmpuffer je Sitzung, i < NSES */
#define RWIN_IDX(t) (TASKG_IDX + 3 * NTASK + NSES + (t))   /* Fenster je Box (redir.c), t < NBOX */
#define TSS_SEL(i)  (TSS_IDX(i) * 8)
#define LDT_SEL(i)  (LDT_IDX(i) * 8)
#define SCR_SEL(i)  (SCR_IDX(i) * 8)
#define RWIN_SEL(t) (RWIN_IDX(t) * 8)
#define TD_SEL(t)   (TD_IDX(t) * 8)
#define NGDT        (TASKG_IDX + 3 * NTASK + NSES + NBOX)
#define ISBOX(t)    ((unsigned)(t) < NBOX)      /* Platz kann eine Box sein */
/* KSEG_IDX(0) ist fest die Speicher-Bitmap (MEMMAP_SEL in mem.h) */

#define DMABUF_LIN  0x8000UL        /* unter 1 MB, keine 64-KB-Grenze      */
#define DMABUF_SIZE 2048            /* ein CD-Block; Platten nutzen 512    */
#define FCACHE_LIN  (DMABUF_LIN + DMABUF_SIZE)  /* 1 KB FAT-Cache (fat.c)  */
#define FCACHE_SIZE (1024 + 16)     /* + Kennung (fat.c struct fct)        */
void __far fat_op_begin(void);
/* Phase 6: DMABUF gehoert dem laufenden Task - jeder Task hat eine eigene
   Seite unter 16 MB, switch_to legt den Deskriptor um. dmab_phys = ihre
   physische Adresse (fuer Treiber/DMA); vor dem Start der Tasks und ohne
   eigene Seite DMABUF_LIN. */
extern unsigned long dmab_phys;
/* Kontext je Task (Phase 6): Variablen, die eine Operation mit Kernel-
   sperre ueber einen Schlafpunkt hinweg haelt (kernel.c ctx_take) */
struct ctxblk { void *p; unsigned n; };
/* neload.c: NE-Datei ist ein DOS-Programm (Borlands DPMI-Lader)? */
struct ifs_file;
int __far ne_dos(struct ifs_file __far *f, unsigned fx, unsigned char *b);
/* NE-Lader (neload.c, KTEXT5): Startwerte einer NE-EXE */
struct ne_start { unsigned cs, ip, ss, sp, ds; unsigned char lfn; };
int  __far ne_load(int t, int drive, const char *path, struct ne_start *st);
void __far ne_task_end(int t);
unsigned __far ne_getres(int t, unsigned h, unsigned type, unsigned id);
unsigned __far ne_getmod(int t, const char *nm);
unsigned __far ne_segctl(int t, unsigned op, unsigned a, unsigned b, unsigned ds);
struct fapi_procaddr;
unsigned __far ne_modload(int t, const char *name, int drive, const char *path,
                          unsigned short *fr, unsigned *h);
unsigned __far ne_modfree(int t, unsigned h);
unsigned __far ne_procaddr(int t, struct fapi_procaddr *q);
unsigned __far ne_modname(int t, unsigned h, char *buf);
void __far fx_setpath(int t, int drive, const char *path);
unsigned __far ne_r3int(int t, void *f);       /* dpmi_trap: INT n -> Ring 3 */
extern unsigned long ne_ihnd[], ne_nphnd[];
/* Programmarten: progkind.c erkennt, prog_art (kernel.c) laedt */
unsigned __far prog_kind(int drive, const char *path);
#define PK_FX       0                   /* FX - und was niemand kennt     */
#define PK_NE       1                   /* Win16, OS/2 1.x                */
#define PK_DOS      2                   /* .COM, .BAT, MZ                 */
#define PK_IMG      3                   /* Startabbild fuer die Box       */
#define PK_ELF      4                   /* FAPI32 (7.x): FAPI32S.EXE       */
#define PK_ELFW     5                   /* ... mit Fenstern: FAPI32W.EXE   */
#define PK_ART      0x0F
#define PK_BOUND    0x80                /* NE mit brauchbarem DOS-Teil    */
/* dos_session (kernel.c), aus der CONFIG.SYS */
#define DS_SESSION  1                   /* DOSSTART=SESSION               */
#define DS_BOUNDBOX 2                   /* BOUND=BOX                      */
void __far ne_hreset(int t);            /* neload.c: Handler zuruecksetzen */
extern unsigned char ne_sh[64];         /* LDT-Eintraege der DLLs (alle Tasks) */
#define NE_SH(i) ((i) < 512 && (ne_sh[(i) >> 3] & (1 << ((i) & 7))))
extern const struct ctxblk fat_ctx[], redir_ctx[], dem_ctx[];
extern const unsigned fat_nctx, redir_nctx, dem_nctx;
unsigned long __far cd_size(int d);         /* cdra.c: CD-Groesse aus dem PVD */

/* Kernel: Code ab 10000h, Daten ab dem naechsten Paragraphen dahinter */
#define KCODE_LIN   0x10000UL
extern unsigned kcode_size;         /* start.asm: Groesse von CGROUP       */
extern unsigned kcode2_size;        /* start.asm: Groesse von CGROUP2      */
#define KCODE2_LIN  (KCODE_LIN + ((kcode_size + 15) & ~15u))
extern unsigned kcode3_size;        /* start.asm: Groesse von CGROUP3      */
/* CGROUP6 liegt gleich hinter CGROUP3: beide gehoeren der DOS-Box und
   werden zusammen abgegeben und geholt (boxcode.c)                     */
extern unsigned kcode6_size;        /* start.asm: Groesse von CGROUP6      */
extern unsigned kcode4_size;        /* start.asm: Groesse von CGROUP4      */
#define KCODE4_LIN  (KCODE2_LIN + ((kcode2_size + 15) & ~15u))
extern unsigned kcode5_size;        /* start.asm: Groesse von CGROUP5      */
#define KCODE5_LIN  (KCODE4_LIN + ((kcode4_size + 15) & ~15u))
extern unsigned kcodei_size;        /* start.asm: Groesse von CGROUPI      */
#define KCODEI_LIN  (KCODE5_LIN + ((kcode5_size + 15) & ~15u))
extern unsigned kidata_size;        /* start.asm: Groesse von CGROUPD      */
#define KIDATA_LIN  (KCODEI_LIN + ((kcodei_size + 15) & ~15u))
extern unsigned kdata_seg;          /* start.asm: Real-Mode-Segment DGROUP */
extern unsigned kdata_size;         /* start.asm: Groesse von DGROUP       */
#define KDATA_LIN   ((unsigned long)kdata_seg << 4)
#define LIN(p)      (KDATA_LIN + (unsigned short)(p))

struct desc  { unsigned short limit, base_lo; unsigned char base_hi, access; unsigned short rsv; };

#define ACC_KDATA   0x92

extern struct desc gdt[];

/* Kernel-Alias (6.0, fuer die DOS-Boxen): Nach dem Einschalten des Pagings
   sieht der Kernel den physischen Speicher ab linear KALIAS (Seitenver-
   zeichnis 512+i = i). Alle Deskriptoren (GDT, LDTs) bekommen KALIAS +
   physische Adresse; put_desc rechnet das selbst um, sobald k_alias
   gesetzt ist. Der lineare Bereich 0-4 MB gehoert damit frei der
   jeweiligen DOS-Box (eigenes erstes MB, eigenes CR3), der Kernel
   erreicht GDT, IDT, TSS, Stacks und Daten in jedem Adressraum. */
#define KALIAS      0x80000000UL
extern unsigned char k_alias;

/* 486 oder neuer (start.asm, AC-Flag): dann einzelne TLB-Eintraege mit
   INVLPG statt CR3 neu laden (6.6, docs/KERNEL.md). INVLPG nimmt eine
   Adresse ueber DS - mit 32-Bit-Adresse lin - Basis von DS; eine
   Segmentgrenze prueft der Befehl nicht. Nur mit Paging und cpu_486. */
extern unsigned char cpu_486;
void invlpg_ds(unsigned lo, unsigned hi);
#pragma aux invlpg_ds = "shl edx,16" "mov dx,ax" 0x67 0x0F 0x01 0x3A \
    __parm [__ax] [__dx] __modify [__dx];
#define INVLPG(lin) invlpg_ds((unsigned)((lin) - KALIAS - KDATA_LIN), \
                              (unsigned)(((lin) - KALIAS - KDATA_LIN) >> 16))

/* 386-TSS fuer alle Tasks (CR3 je Task, V86 fuer die DOS-Boxen) */
struct tss386 {
    unsigned long link, esp0, ss0, esp1, ss1, esp2, ss2, cr3, eip, eflags;
    unsigned long eax, ecx, edx, ebx, esp, ebp, esi, edi;
    unsigned long es, cs, ss, ds, fs, gs, ldt;
    unsigned short trap, iomap;
    unsigned char  irb[32];             /* VME: INT n umleiten (alles 1 = Falle) */
    unsigned char  iob[126];            /* I/O-Bitmap Ports 0-3DFh + Ende (FFh) */
};
/* Taskbereich (6.5 Stufe 5b): je Taskplatz ein Stueck eigener Speicher,
   angelegt beim ersten Gebrauch des Platzes (kernel.c slot_mem), Zugriff
   ueber TD_SEL(t). Freie Plaetze zeigen auf eine gemeinsame leere Seite.
   kernel.c prueft die Groessen beim Uebersetzen. */
#define TD_TSS      0                   /* struct tss386 (262)           */
#define TD_ARGS     264                 /* Befehlszeile (FAPI_ARGLEN)    */
#define TD_CWD      392                 /* aktuelles Verzeichnis (IFS_PATHLEN) */
#define TD_FPU      656                 /* 287-Zustand (FNSAVE, 94)      */
#define TD_ENV      752                 /* Umgebung (FAPI_ENVSIZE)       */
#define TD_UNI      1776                /* Namensgedaechtnis (fat.c, 1056) */
#define TD_CS       2832                /* Signale: PUSHAD/FS/GS (36 Byte), CS/DS der Weiche (4), SEG_XCPTHND (8), SEG_GPHND (4), Datum (8), Handle-Vererbung (56), XMM0-7 und MXCSR (132, w16proc.c), Rest frei */
#define TD_NE       3096                /* struct neexe (neload.c, <= 128) */
#define TD_MISC     3224                /* sig_save[15], code_key, code_fsize, born, LDTN (task.h) */
#define TD_DCWD     3272                /* Verzeichnisse auf anderen Laufwerken (4 x 262) */
#define TD_PATH     4320                /* Pfad des FX-Programms "X:\..." (IFS_PATHLEN) */
#define TD_LDT      4584                /* LDT, LDTN Eintraege (waechst)  */
#define TSS(t)      ((struct tss386 __far *)MK_FP(TD_SEL(t), TD_TSS))
/* Umgebung (env.c): t < 0 = Systemumgebung im Segment env_sel, sonst im
   Taskbereich */
extern unsigned env_sel;
#define ENVP(t) ((t) < 0 ? (char __far *)MK_FP(env_sel, 0) : \
                           (char __far *)MK_FP(TD_SEL(PR(t)), TD_ENV))
int __far env_find(int t, const char *name, unsigned nl);
int __far env_set(int t, const char *entry);

void set_desc(int idx, unsigned long base, unsigned limit, unsigned char acc);
void scratch_map(unsigned long base, unsigned limit);
void scratch2_map(unsigned long base, unsigned limit);
void win_save(unsigned short *b);          /* SCRATCH/SCRATCH2, 8 Worte   */
void win_restore(const unsigned short *b);

/* ---- Assembler-Routinen (start.asm) ------------------------------------ */
void          outb(unsigned port, unsigned val);
unsigned      inb(unsigned port);
unsigned long get_ticks(void);
void          idle_wait(void);
void          enable_ints(void);
void          zero_seg(unsigned sel, unsigned words);
unsigned      irq_off(void);
void          irq_restore(unsigned flags);
void          halt_forever(void);
void          cpu_reset(void);

/* ---- Start von Festplatte (preload.c, start.asm) ----------------------- */
#define PRE_ERR_FS      1           /* Startpartition nicht FAT16          */
#define PRE_ERR_READ    2           /* BIOS-Lesefehler                     */
#define PRE_ERR_FULL    3           /* Vorladebereich voll                 */
#define PRE_DRIVE       25          /* Z:, nur waehrend CONFIG.SYS         */
extern unsigned char pre_on;        /* Z: gehoert noch dem Vorladen (CONFIG.SYS) */
#define IS_PRE(d)       ((d) == PRE_DRIVE && pre_on)
extern unsigned char boot_drive;    /* BIOS-Nummer, ab 80h Festplatte      */
extern unsigned char pre_err;
extern unsigned long boot_hidden, boot_serial;
extern unsigned char boot_mufs;     /* Micro-FSD: 1 HPFS, 2 ext2/3, 3 exFAT, 4 CD */
extern int npre;
#define PRE_HI          0x7900      /* Vorladebereich ab 79000h (bis 24.12.2026
                                       80000h, 27.12. 7C000h, 28.12. 7D000h); build.sh prueft, dass der
                                       Kernel samt BSS darunter endet     */
extern unsigned pre_seg;            /* Ablage der vorgeladenen Dateien    */
void preload(void);                 /* nur im Real Mode                    */
int  rm_geometry(void);             /* INT 13h/08h fuer boot_drive, 0 = ok */
int  no_pci(const unsigned char __far *p);  /* /PCI:-Bedingung, Real Mode */
int  rm_read(unsigned long lba);    /* ein Sektor nach 0000:8000, 0 = ok   */

extern volatile unsigned char  fdc_irq;
extern volatile unsigned short uptime_s;
extern volatile unsigned short uptime_m;   /* Minuten seit dem Start */
extern unsigned long ent_pool[8];      /* start.asm ENTMIX, FAPI_RANDOM */
extern unsigned ent_i;
extern volatile unsigned char up60;

/* ---- Hilfen (kernel.c) ------------------------------------------------- */
void far_copy(unsigned dsel, unsigned doff, unsigned ssel, unsigned soff, unsigned n);
void delay_ticks(unsigned n);
void panic(const char *msg);
#define PN_LIN 0x120000UL               /* Absturzprotokoll (kernel.c, panic.c):
                                           hinter der Bitmap (bis 128 KB ab 1 MB),
                                           SeaBIOS und Warmstart lassen sie stehen */
unsigned __far pn_check(void);
void __far pn_boot(int d, int ses, unsigned n);
int __far pn_disk(void);
void __far pn_save(const char *msg);
extern unsigned subst_sel;              /* DMESG-Ring (SUBST/JOIN: pt_sel) */
extern unsigned klog_head, klog_len;
extern unsigned char klog_mid;          /* klog.c, sonst klog.h           */
void reboot(void);
/* Kernelsegment ausserhalb von DGROUP (Tabellen, Puffer), genullt;
   -> Selektor oder 0. Fuer alles, was mit der Konfiguration waechst. */
unsigned kseg_alloc(unsigned long bytes);
void reboot_request(void);          /* Strg+Alt+Entf: erst Daten sichern   */
extern volatile unsigned reboot_count;
/* k2misc.c (KTEXT2) */
/* Zaehler und Textfenster von PROCFS (procfs.c): zwei Seiten, nur mit
   PROCFS= angelegt; kst_sel = 0 -> niemand zaehlt. start.asm (stat_tick,
   icnt) kennt die Abstaende von irq, cpu und lcnt */
struct kdisk { unsigned long rd, rdsec, rdtk, wr, wrsec, wrtk; };
struct krsc {                           /* IOMEM, IOPORTS: ein Bereich    */
    unsigned long a, e;                 /* erste und letzte Adresse       */
    unsigned char kind, no;             /* procsys.c RK_*                 */
    unsigned      off;
};
#define NKRSC       256
#define NUFS        4                   /* Netzlaufwerke und -drucker (ufs.c) */
#define KUFS_OP     20                  /* UFSOP_* 0..19                   */
struct kufs {
    unsigned long op[KUFS_OP], bad[KUFS_OP];    /* Auftraege, gescheitert */
    unsigned long rd, wr;               /* Byte                            */
    unsigned long hit;                  /* Lesen aus dem letzten Auftrag   */
    unsigned long tk;                   /* Takte, die gewartet wurde       */
    unsigned long recon;                /* neu verbunden                   */
    unsigned      info, max;            /* UFSI_*; laengster Auftrag (Takte) */
};
struct kpio {                           /* je Task, 32 Byte (6.10)        */
    unsigned long rchar, wchar;         /* DosRead/DosWrite: Byte ...     */
    unsigned long syscr, syscw;         /* ... und Aufrufe                */
    unsigned long rdsec, wrsec;         /* Sektoren an die Treiber        */
    unsigned long vol, invol;           /* Taskwechsel: wartet / verdraengt */
};
#define KST_BUF     3584
#define PROF_SZ     65520u              /* PROFILE: 16380 x CS:IP, ~163 s   */
struct kst {
    unsigned long irq[16];              /* 0: Interrupts je IRQ (0 fehlt)  */
    unsigned long cpu[4];               /* 64: Takte: Programme, Kernel,
                                           Leerlauf, DOS-Boxen            */
    unsigned      lcnt;                 /* 80: Takte bis zum Lastwert      */
    unsigned      rsv;
    unsigned long load[3];              /* Last * 2048 (1, 5, 15 Minuten)  */
    unsigned long ctxt;                 /* Taskwechsel                     */
    struct kdisk  disk[16];             /* je Blockgeraet (NBLK)           */
    struct { unsigned long rx, tx; } net[4];    /* Byte je Netzkarte      */
    struct kufs   ufs[NUFS];            /* je Netzlaufwerk (ufs.c)        */
    unsigned long forks;                /* gestartete Tasks                */
    unsigned long btime;                /* Start, Sekunden seit 1970 (0 = noch offen) */
    unsigned long win, pos;             /* Fenster ab, Schreibstelle       */
    unsigned long ser, own;             /* Oeffnungen; wem das Fenster gehoert */
    unsigned      count;                /* 1 = Laenge gefragt (OPEN)       */
    char          buf[KST_BUF];
    struct krsc   rsc[NKRSC];           /* nur waehrend des Erzeugens     */
    struct kpio   io[NTASK];            /* je Task: IO, SCHEDSTAT, STATUS */
    unsigned long bootid[4];            /* SYS\\KERNEL\\RANDOM, 0 = noch nie */
};
extern unsigned kst_sel;
struct uslot {                          /* Netzlaufwerk (ufs.c)            */
    signed char   task;                 /* Dienst, -1 = frei              */
    unsigned char drive, blk, state, quit;
    unsigned char lazy;                 /* LZ_*                           */
    unsigned      seq, sel;
    char          name[80];
};
extern struct uslot ufs_slot[NUFS];
#define KST     ((struct kst __far *)MK_FP(kst_sel, 0))
struct drv_req;
void __far pf_disk(int d, struct drv_req *r, unsigned long t0);
void __far pf_ctxt(void);               /* nur mit kst_sel: current gibt ab */
void __far pf_born(int t);              /* ... Task t beginnt             */
void __far pf_io(int wr, unsigned r);   /* ... DosRead/DosWrite fertig    */
int __far procfs_boot(char *path, unsigned max);  /* cfgboot.c: P: oder C:\\PROC */
unsigned long __far rtc_stamp(void);    /* Datum << 16 | Uhrzeit im FAT-Format */
void __far rtc_user(unsigned long __far *p);    /* FAPI_GETDATETIME        */
int __far rtc_set(unsigned date, unsigned time);    /* 0 = ok              */
void __far rom_str(unsigned long lin, unsigned len, char __far *out, unsigned max);
struct fapi_sysinfo;
void __far sys_info2(struct fapi_sysinfo __far *si, unsigned irq_used, unsigned kurz);  /* MSD */

/* ---- Blockgeraet: Diskette A: (floppy.c) ------------------------------- */
/* floppy.c liegt in KCODE2: alle Einspruenge fern */
int  __far fd_init(unsigned cmos_types);    /* CMOS 10h; 0 = Controller da */
int  __far fd_write(int d, unsigned lba);   /* aus DMABUF in den Spurpuffer */
int  __far fd_read(int d, unsigned lba);    /* Sektor in den DMA-Puffer     */
int  __far fd_sync(void);                   /* Spurpuffer schreiben; -2 = WP */
int  __far fd_sync_own(void);               /* ... nur Daten des laufenden Tasks */
int  __far fd_check(int d);                 /* 1 = gewechselt/neu erkannt   */
unsigned __far fd_size(int d);              /* Sektoren des Formats         */
int  __far fd_type(int d);                  /* CMOS-Typ, 0 = kein Laufwerk  */
int  __far fd_nomedia(int d);               /* 1 = keine Diskette drin      */
int  __far fd_format(int d, unsigned cyl, unsigned head, unsigned blocks);
void __far fd_tick(void);
void __far fd_motor_off(void);
unsigned kseg_dma(unsigned bytes, unsigned long *lin);  /* ohne 64-KB-Grenze */

/* Schlafen im Kernel wie DevHlp ProcBlock/ProcRun (mit gesperrten
   Interrupts rufen, kehrt mit STI zurueck; 0 geweckt, 1 Frist).
   Ereignisse des Kernels: Treibernummer FFh */
unsigned proc_block(unsigned long id, unsigned timeout);
unsigned proc_run(unsigned long id);
#define FD_EVENT    0xFF0006UL          /* Diskette, IRQ 6               */
#define SLEEP_EVENT 0xFF0000UL          /* niemand weckt: nur Frist      */

/* ---- Blockgeraete (kernel.c): Diskette und Einheiten der Treiber ------- */
#define NBLK        16              /* 6.2: 12 -> 16 (acht Loops)       */
#define BLK_FLOPPY  0               /* Geraet 0 ist immer Diskette A:      */
#define IS_FLOPPY(dev) (blk[dev].drv == -1) /* B: ist Geraet 1, wenn da   */
#define DRV_LOOP    (-2)            /* Loop-Laufwerk (loop.c), unit = Platz */
#define DRV_UFS     (-3)            /* Netzlaufwerk (ufs.c), keine Bloecke */
#define DRV_BIOS    (-4)            /* Startlaufwerk ueber INT 13h (biosdisk.c),
                                       unit = BIOS-Laufwerk (80h ...)   */
int __far bios_rw(unsigned drive, unsigned long lba, unsigned n, int wr);
int __far bios_attach(void);
#define NLOOP       8               /* 6.2: 4 -> 8                       */
struct blkdev {
    signed char    drv;             /* Treiber, -1 = Diskette im Kernel     */
    unsigned char  unit;
    unsigned long  blocks;
    unsigned       bsize;           /* 512, CD-ROM 2048                    */
    unsigned char  rem;             /* Wechselplatte (ZIP, MO): DRV_MEDIA, 2 = Stick */
    unsigned char  grp;             /* Sperrplatz x + 1 (Treiber, Gruppe), 0 = Treiber */
};
#define IS_REM(dev) (blk[dev].rem)
#define IS_HOT(dev) (blk[dev].rem == 2)     /* 6.6: USB-Stick (DRV_BS_HOTPLUG) */
void __far hot_scan(void);              /* blkmnt.c: Sticks ohne Buchstaben */
void __far hot_drop(int dev);           /* blkmnt.c: Buchstaben von dev frei */
void __far hot_start(void);             /* blkmnt.c: Ende des Starts      */
extern unsigned char hot_on;
extern struct blkdev blk[NBLK];
int __far cd_ra(int dev, unsigned long lba, unsigned n);   /* cdra.c (KTEXT4) */
unsigned __far cd_dda(unsigned bx, unsigned hi, unsigned lo);
int __far hd_ra(int dev, unsigned long lba, unsigned n);   /* ebenso   */
extern int nblk;
/* Loop-Laufwerke (loop.c, KTEXT2) */
extern unsigned loop_sel[NLOOP], loop_fr[2];
int __far loop_read(int dev, unsigned long lba);
int __far loop_write(int dev, unsigned long lba);
int __far loop_drop(int dev);
void __far loop_vsync(int x);
void __far loop_sync_all(void);
int __far loop_room(int dev);
/* net.c (KTEXT4): Netzwerk, Vermittlung Karte <-> Stapel (6.2) */
unsigned __far net_devhlp(unsigned fn, int d, unsigned dsel, unsigned bx, unsigned cx);
void __far net_poll(void);
unsigned __far net_fapi(unsigned usel, unsigned fn, unsigned p, unsigned n);
int __far net_inuse(int d);
void __far net_drop(int d);
unsigned __far net_srw(unsigned id, int wr, unsigned usel, unsigned off, unsigned n);
void __far net_sclose(unsigned id);
unsigned __far kf_sock_new(unsigned id);       /* kernel.c: Socket -> Handle */
unsigned __far kf_sock_id(unsigned h);
/* vdd.c (KTEXT4): Module fuer die DOS-Box (6.3, include/vdd.h) */
struct vdd_call;
unsigned __far vdd_reg(int d, unsigned dsel, unsigned bx);
unsigned __far vdd_svc(int d, unsigned dsel, unsigned bx);
void __far vdd_drop(int d);
unsigned __far vdd_io(int t, unsigned fn, unsigned port, unsigned val, int fgb);
unsigned __far vdd_int(int t, unsigned n, struct vdd_call *c);
unsigned __far vdd_cbq(int t, struct vdd_call *c);
struct v86_frame;
int __far vdd_word(int t, unsigned fn, unsigned port, unsigned *v, int fgb);
void __far vdd_sio(struct v86_frame *f, int t, unsigned op, unsigned rep,
                   unsigned pfx, unsigned w, int fgb);
extern unsigned char vd_word;           /* vdd.c: Modul will Worte       */
unsigned __far ufs_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);
void __far ufs_task_end(int t);
/* comreg.c (KTEXT5): COM5-9 von Treibern (include/comddi.h), n = 4..8 */
unsigned __far comx_reg(int d, unsigned dsel, unsigned bx, unsigned port);
void __far comx_drop(int d);
int __far comx_ok(unsigned n);
int __far comx_io(unsigned n, unsigned sel, unsigned off, unsigned len, int write);
unsigned __far comx_ctl(unsigned n, unsigned sel, unsigned off, int set);
/* lptreg.c (KTEXT5): LPT1-3 von Treibern (include/lptddi.h), n = 0..2 */
unsigned __far lptx_reg(int d, unsigned dsel, unsigned bx, unsigned port);
void __far lptx_drop(int d);
int __far lptx_ok(unsigned n);
int __far lptx_write(unsigned n, unsigned sel, unsigned off, unsigned len, int forever);
void __far lptx_close(unsigned n);
unsigned __far lptx_stat(unsigned n);
unsigned __far comi_open(unsigned n);  /* COM1-4: comirq.c              */
void __far comi_close(unsigned n);
int __far comi_io(unsigned n, unsigned sel, unsigned off, unsigned len, int write);
unsigned __far comi_ctl(unsigned n, unsigned sel, unsigned off, int set);

/* nbq.c (KTEXT5): NetBIOS der Boxen, Bruecke VNETBIOS.SYS <-> NETBIOS.EXE */
unsigned __far nbq_fapi(unsigned usel, unsigned fn, unsigned p, unsigned dsel);
void __far nbq_task_end(int t);
unsigned __far nbq_post(int t, unsigned long lin, unsigned wait, unsigned bx);
unsigned __far nbq_wait(int t, unsigned id);
void __far nbq_gone(int t);
void __far nbq_prog(int t);
struct vdd_call;
unsigned __far nbq_cbq(int t, int take, struct vdd_call *c);
extern unsigned char nbq_cbm;           /* Boxen mit faelligem POST (Bits) */
unsigned __far sem_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);    /* sem.c */
unsigned __far ipc7_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3); /* ipc7.c */
void __far ipc7_end(int t);             /* Prozessende: Zeitgeber, Warteschlangen */
void __far cw_end(int t, int p, unsigned rcab);  /* Prozessende: FAPI_CWAIT */
void __far tmr_poll(void);              /* Zeitgeber faellig?             */
int __far prio_due(void);               /* jemand mit Vorrang faellig?    */
void __far sem_task_end(int t);
unsigned __far shr_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);    /* shrseg.c */
void __far shr_unref(unsigned long pg);
int __far env_user(unsigned dsel, unsigned usel, unsigned off);                  /* k2misc.c */
unsigned __far np_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);     /* npipe.c */
unsigned __far np_open(const char *buf);
void __far np_close(unsigned first, unsigned side);
unsigned __far np_rw(unsigned first, unsigned side, int wr, unsigned usel, unsigned off, unsigned n);
void __far np_task_end(int t);
struct fapi_lock;
struct ifs_file;
int  __far ufs_lock(struct ifs_file __far *f, struct fapi_lock __far *l);
int  __far ufs_lpt(int n);              /* LPTn umgeleitet (NET USE LPT1:) */
int  __far ufs_lpt_write(int n, unsigned key, unsigned sel, unsigned off, unsigned len);
void __far ufs_lpt_close(int n, unsigned key);
int  __far ufs_unc(int d, char *out, unsigned max);  /* NET-USE-Ziel */
void __far vdd_event(int t, unsigned ev, unsigned val);
void __far vdd_tick(int t, int fgb);
unsigned __far vid_hwclass(void);
extern unsigned char vid_class, vid_regs[64];
struct vdd_svc;
unsigned __far v86_noshare(int t);                    /* SHARE=OFF   */
unsigned __far vm_svc(int t, struct vdd_svc *k, unsigned dsel);
unsigned __far v86_vsvc(int t, struct vdd_svc *k, unsigned dsel);           /* loop_attach/loop_info: ifs.h */
/* Auslagerungsdatei (swap.c, KTEXT2): ausgelagerte Seite einer Box =
   Eintrag ohne P, mit PTE_SWP und der Platznummer in Bit 12-31 */
#define PTE_SWP     0x400UL
/* reservierte DPMI-Seite (0501h): Eintrag ohne P mit PTE_LAZY, die Seite
   holt swap_pf erst beim ersten Zugriff (Windows nimmt sich allen freien
   Speicher, benutzt aber nur einen Teil) */
#define PTE_LAZY    0x800UL
extern unsigned long lazy_pg;           /* so reservierte Seiten          */
/* vmem.c: Speicher der Boxen, der ausgelagert werden kann. P mit PTE_LAZY =
   festgehalten (im EMS-Rahmen sichtbar), swap.c laesst die Seite da */
#define VM_LP       0x3E000UL           /* Modulbereich (EMS): 32 MB unter 1 GB */
#define VM_NPG      0x2000U
unsigned long __far vm_room(void);      /* Seiten: RAM + Datei - zugesagt  */
int __far vm_res(int t, unsigned long lp, unsigned n, unsigned long fl);
unsigned __far swap_outr(unsigned n, unsigned rounds);
unsigned __far swap_out(unsigned n);    /* n Seiten hinaus -> geschafft */
extern unsigned char swappiness;        /* 0-100, segpg.c sa_soft     */
void __far sa_soft(unsigned n);        /* vor einer Anforderung       */
unsigned __far swap_make_run(unsigned n);   /* n Seiten am Stueck freiraeumen */
int __far swap_run_alloc(unsigned k);        /* k Plaetze am Stueck -> erster */
void __far swap_run_free(unsigned s, unsigned k);
/* boxcode.c: Box-Code (KTEXT3, KTEXT6) nur bei Bedarf, docs/BOXCODE-BEDARF.md */
extern unsigned char k3_on, k3_res;
extern int k3_kb;                           /* MEM: Kernel um so viel KB anders */
extern unsigned long k3_pg, k6_pg;          /* Seiten des Box-Codes, 0 = nicht da */
int __far k3_load(void);                    /* Box-Start: 0 = da, sonst EXEC_ERR_* */
void k3_poll(void);                         /* Scheduler (statt v86_poll) */
void k3_key(unsigned sc);                   /* kbd_irq (statt v86_key)    */
int  k3_fgbox(void);                        /* kbd.c (statt v86_fgbox)    */
int  k3_boxses(int s);                      /* Box mit DOS in Sitzung s?  */
int __far swap_pf(void);                /* Seitenfehler: 1 = eingelagert */
int __far swap_need(int t, unsigned long lp);
void __far swap_slot_free(unsigned long e);
void __far swap_info(unsigned long __far *total_kb, unsigned long __far *used_kb);
void __far swap_boot(const char __far *spec, int sys, char *msg, char *sw_path);
int __far swap_excl(int on);                     /* swap.c: Riegel        */
/* Programmspeicher in Seiten (segpg.c, KTEXT5): Segmente der Programme im
   Programmbereich linear 1-2 GB, je 64-KB-Platz, Seiten einzeln */
unsigned long __far sa_new(unsigned n, int lazy);   /* -> lineare Seite, 0 */
unsigned long __far sa_wnew(unsigned k);        /* Fenster fuer Win32     */
unsigned __far sa_wmem(unsigned long lp, unsigned n);
unsigned __far sa_wset(unsigned long lp, unsigned n, unsigned op);
int __far sa_wlive(unsigned long lp);   /* da und beschreibbar            */
unsigned __far sa_wfree(unsigned long lp, unsigned k);
unsigned long __far sa_new_run(unsigned k, unsigned nl); /* k Plaetze am Stueck */
void __far sa_free(unsigned long lp);
int __far sa_resize(unsigned long lp, unsigned n);  /* -1 kein Platz */
int __far sa_fill(unsigned long lp, unsigned off, unsigned ssel, unsigned soff, unsigned n);
int __far sa_pf(unsigned long a);                   /* Seitenfehler       */
int __far sa_due(void);                 /* Auslagern auf Vorrat: faellig?  */
void __far sa_idle(void);               /* ein Schritt davon im Leerlauf   */
void __far sa_vinfo(unsigned long *out, unsigned long *runs);
unsigned __far sa_out(unsigned n);                  /* n Seiten auslagern */
int __far sa_is(const struct desc __far *d);
int __far sa_wend(struct desc __far *d);        /* Fenster freigeben, 0 = keins */
unsigned long __far sa_lp(const struct desc __far *d);
unsigned long __far sa_phys(unsigned long lin);
void __far sa_desc(struct desc __far *d, unsigned long lp, unsigned limit,
                   unsigned char acc, unsigned rsvbits);
void __far sa_box_pd(unsigned sel);
extern unsigned sa_used;
extern unsigned long sa_res, sa_lazy, sa_swp, sa_outs, sa_ins, sa_drops;
void __far sa_discard(unsigned long lp);            /* SEG_DISCARD */
void __far sa_fresh(unsigned long lp, unsigned n);  /* SEG_FRESH */
void vol_lock(int d);                       /* Phase 6: Laufwerkssperre */
int  blk_read(int dev, unsigned long lba);  /* -> DMABUF, 0 = ok         */
int  blk_read_n(int dev, unsigned long lba, unsigned n);  /* dazu n-1 voraus */
int  blk_write(int dev, unsigned long lba); /* DMABUF ->, -2 = schreibgesch. */
void blk_flush(void);               /* Platten-Caches leeren              */
void blk_invalidate(void);          /* Diskette aus dem Cache (Wechsel)    */
int  blk_media(int dev);            /* Diskette gewechselt? 1 = ja (neu)   */
int  blk_nomedia(int dev);          /* Diskettenlaufwerk leer? (nach blk_media) */
extern unsigned char ifs_notready;  /* im FAPI-Aufruf: Laufwerk leer       */
void blk_cache_init(unsigned kb);   /* CACHE=: Platten-Cache in KB         */
unsigned long mem_avail_kb(void);  /* frei + abgebbarer Cache            */
unsigned blk_cache_kb(void);
extern unsigned char bc_sync;       /* 1: blk_write sofort (Sauber-Bit)    */

/* ---- Sitzungen und Konsole (vio.c) ------------------------------------- */
#define SROWS       23              /* Zeilen 1-23, 0 Titel, 24 Status     */
#define SCOLS       80
#define SLINES_MAX  50              /* Bildschirmzeilen hoechstens (VGA)   */
#define SBYTES      (SLINES_MAX * SCOLS * 2)    /* Puffer reicht fuer alles */

int __far vio_open(const char *title);   /* -> Sitzung oder -1                  */
void __far vio_close(int s);
void __far vio_title(int s, const char *title);
void __far vio_focus(int s);
void __far vio_next(void);
int __far vio_fg(void);
int __far vio_ovhost(void);             /* Sitzung des Mischbilds vorn (VW_OVER) */
int __far vio_front(void);              /* Sitzung auf dem Bildschirm    */
unsigned short __far * __far cp_tab(void);  /* fat.c: Codepage des Tasks */
int __far vio_used(int s);
void __far vio_cls(int s);
void __far vio_tty(int s, unsigned sel, unsigned off, unsigned len);
void __far vio_str(int s, int row, int col, unsigned sel, unsigned off,
             unsigned limit, unsigned char attr);
void __far vio_kputs(int s, const char *str);     /* Kerneltext als TTY        */
#include "klog.h"                       /* Protokoll (DMESG)              */
int __far vio_ansi(int s, unsigned on);          /* ANSI an/aus, 2 = abfragen */
void __far vio_status(void);
void __far vio_flush(void);               /* Schattenpuffer -> Bildspeicher      */
int __far vio_rows(int s);               /* Zeilen der Sitzung (z. B. 23/25)    */
int __far vio_setlines(int s, int n);    /* 25/43/50 Bildschirmzeilen, 0 = fragen
                                       -> Zeilenzahl oder -1                 */
void __far vio_setmode(int s, int full, int owner);   /* owner: Task oder -1 */
void __far vio_task_end(int s, int t);    /* Vollbild des Tasks zuruecknehmen   */
void __far vio_winexec(int s, int t, int host);     /* 6.6: Sitzung im Fenster */
int  __far vio_winkey(void);                        /* Alt+Eingabe zustaendig? */
void __far vio_unwin(void);                         /* Tasten zurueck an die GUI */
void __far vio_winfull(void);                       /* Alt+Eingabe ausfuehren  */
unsigned __far vio_win(unsigned sub, unsigned s, void __far *p, int t, int ftask);
void __far vio_setcur(int s, int row, int col);       /* row 0xFF = verbergen */
unsigned __far vio_getcur(int s);                     /* Zeile << 8 | Spalte */
void __far vio_mou_reg(unsigned buttons, unsigned irq);   /* Maus angemeldet    */
void __far vio_mou_unreg(void);                           /* Maustreiber entladen */
extern unsigned char mou_kind, mou_irqn;        /* INT 33h 24h           */
unsigned __far vio_mou_event(unsigned fn, unsigned buttons, unsigned x, unsigned src);  /* DH_MOUEVENT.. */
int __far vio_mou_at(int s, unsigned *x, unsigned *y);   /* DOS-Box: Stelle, 1 = neu */
unsigned __far vio_mou_open(int s, int t);            /* -> Tasten, 0 = keine  */
int __far vio_mou_read(int s, unsigned char *e, int peek);  /* 1 = Ereignis (10 Byte) */
extern volatile unsigned char mou_new;  /* SEG_PTRHND: Mausereignis wartet */
extern unsigned long ne_tk;             /* SEG_W32TICK, 0 = aus           */
extern signed char ne_pht;              /* ... Task des Handlers, -1 keiner */
void __far vio_mou_show(int s, int on);
unsigned __far vio_mou_ctl(int s, unsigned fn, unsigned v, unsigned y);
unsigned __far vio_mou_delta(int s, int *dx, int *dy);    /* DOS-Box: Mickeys */
void __far vio_mou_pos(int s, int row, int col);
void __far vio_mou_close(int s, int t);
int __far vio_rkey(int s, int take);                /* VW_KEY (6.9)     */
int __far vio_rwait(int s, int add);                         /* VW_SNAP: Ausgabe warten */
int __far vio_hosts(int s, int t);                  /* t ist der Wirt    */
int __far vio_remote(int s);
int __far vio_paste(int take);                       /* Konsolenmaus: einfuegen */
unsigned long __far vio_buf_lin(int s);               /* VioGetBuf: Pufferbasis */
void __far vio_showbuf(int s, unsigned a, unsigned b);
void __far vio_dirty(int s);                          /* ganze Sitzung neu zeigen */
void __far vio_refont(void);                          /* Zeichensatz der Codepage laden */
/* paging.c (KTEXT2): Seitentabellen 1:1 und Alias ab KALIAS, CR0.PG */
unsigned __far paging_init(void);              /* -> Seitentabellen, 0 = aus */
unsigned __far paging_tables(void);
unsigned long __far paging_cr3(void);          /* Seitenverzeichnis des Kernels */
unsigned long __far pg_win(unsigned sel, unsigned long base, unsigned limit);
unsigned long __far pg_lfb(unsigned long phys, unsigned pages);   /* VESA */
int __far pg_lfb_tab(unsigned pages);   /* Tabellen fuer grosse Bilder, 0 = nein */
unsigned long __far pg_mmio(unsigned long phys, unsigned pages); /* Geraeteregister */
void __far pg_mmio_free(unsigned long base, unsigned pages);
#define VB_SPLIT 0x100                  /* gmul: Fenster A schreiben, B lesen */
#define VB_DRV   0x200                  /* ... linear, stellt der Treiber ein
                                           (DH_GFXLIN)                    */
int __far vio_setvesa(int s, int t, struct fapi_vesamode __far *o, unsigned pages,
                      unsigned long phys, unsigned gmul, int nosave);
extern unsigned win_csel;                       /* Cache-Fenster fuer pg_win */

/* v86.c (KTEXT2): DOS-Boxen (V86) */
struct v86_frame;
unsigned long __far v86_create(int t, unsigned kb);    /* -> CR3, 0 = kein Speicher */
void __far v86_copy(int t, unsigned long lin, unsigned sel, unsigned off, unsigned n);
void __far v86_xfer(int t, unsigned long lin, unsigned sel, unsigned off, unsigned n, int rd);
void __far v86_destroy(int t);
unsigned __far v86_exc(struct v86_frame *f);           /* 0 = erledigt  */
void __far nls_ne(unsigned seg, unsigned long size, unsigned p, unsigned end);
unsigned __far nls_lang(void);
void __far cfg_lang(unsigned lang);     /* Kerneltexte, cfgboot.c (Startcode) */
unsigned __far lang_cfg(const char __far *c, unsigned n);   /* preload.c     */
extern unsigned boot_lang;
unsigned __far nls_patch(unsigned res_off, unsigned fsize,  /* nls.c (KTEXT5) */
                         unsigned image_off, unsigned image_size);
unsigned __far joy_fapi(unsigned usel, unsigned off);  /* v86.c, Gameport */
void __far v86_start(int t, int s);     /* Sitzung fest: Vollbild, B800  */
void __far v86_replay(int s);           /* Text der beendeten Box zeigen */
void __far v86_park(int t);             /* Box offen halten: Vollbild weg */
extern unsigned long v86_pg[NBOX];      /* Seiten je DOS-Box im Speicher   */
unsigned long __far box_pages(void);    /* ... alle zusammen, k2misc.c     */
extern unsigned char dos_high, dos_umb; /* DOS=HIGH,UMB (CONFIG.SYS)      */
void __far v86_poll(void);              /* Scheduler: Bildschirm geaendert? */
void __far v86_key(unsigned sc);        /* kbd_irq: Scancode             */
struct v86_iret;
void __far v86_tick(struct v86_iret *r);    /* irq0 aus der Box          */
int box_ctl(unsigned op, unsigned a);                  /* kernel.c, fuer v86.c */
#define BOX_AUD_FM  0xFF                /* box_aud: Box nimmt (1)/gibt (0) den OPL */
#define BOX_AUD_FMQ 0xFE                /* box_aud: wie viele FAPI-Programme haben FM offen? */
#define BOX_TASK    0                   /* -> current                   */
#define BOX_SESSION 1                   /* -> Sitzung von current        */
#define BOX_SLEEP   2                   /* a Takte schlafen              */
#define BOX_EXIT    3                   /* Box beenden, Rueckgabewert a  */
#define BOX_READ    4                   /* Sektor a des Startabbilds nach box_sec, 0 = ok */
#define BOX_ARGS    5                   /* -> Befehlszeile (Offset TD_ARGS)  */
#define BOX_DRIVES  6                   /* a=0: Laufwerke A-P, 1: Q-Z (Bitmaske) */
#define BOX_LOCK    7                   /* a=1 Kernelsperre nehmen, 0 abgeben */
#define BOX_SYSDRV  8                   /* -> Startlaufwerk (0 = A:)       */
#define BOX_PARK    9                   /* a = Rueckgabewert: parken/beenden */
#define BOX_STDRED  10                  /* -> Bit i: Handle i umgeleitet (nicht Konsole) */
#define BOX_WAKE    11                  /* Box a aus dem Leerlauf-Schlaf wecken (IRQ) */
#define BOX_DUE     12                  /* abgeben, wenn die Zeitscheibe um ist oder
                                           jemand geweckt wurde (v86.c box_due) */
extern volatile unsigned char resched_req;  /* kernel.c                      */
unsigned box_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3);
extern unsigned char box_sec[512];
void __far v86_disk(int t, unsigned spt, unsigned heads, unsigned secs);
int __far v86_fgbox(int s);             /* Sitzung ist eine Box mit DOS */
int __far ctrlc_key(int s);             /* Sitzung ignoriert Strg+C (GUI) */

/* bus.c (KTEXT2): PCI und Belegungsliste */
struct fapi_pcidev;
unsigned __far pci_init(void);                 /* -> Anzahl PCI-Geraete, 0 = kein PCI */
unsigned long __far pci_read(unsigned loc, unsigned reg);
void __far pci_write(unsigned loc, unsigned reg, unsigned long v, unsigned size);
unsigned __far pci_find(unsigned vendor, unsigned device, unsigned n);
unsigned __far pci_findclass(unsigned cs, unsigned n);
int __far pci_info(unsigned i, struct fapi_pcidev __far *p);
/* pnp.c (KTEXT2): ISA Plug and Play beim Start */
struct fapi_pnpdev;
unsigned __far pnp_init(void);                 /* -> Anzahl logischer Geraete */
int __far pnp_info(unsigned i, struct fapi_pnpdev __far *p);
void __far pnp_line(unsigned i, char __far *buf);  /* Startmeldung       */
/* vesa.c (KTEXT2): VBE ueber einen kurzen Real-Mode-Aufruf */
unsigned __far apm_ver(void);               /* vesa.c: APM-Version (12h = 1.2) */
int __far apm_off(void);                   /* vesa.c: APM aus, nur bei Fehler zurueck */
int __far acpi_off(void);                  /* vesa.c: ACPI S5, nur bei Fehler zurueck */
void __far pci_pm(int wake);                /* bus.c: PCI-Koepfe sichern/zurueck */
int __far gfx_isfg(int s);                 /* vgagfx.c: DH_GFXFG */
unsigned __far vesa_linreg(unsigned hi, unsigned lo, unsigned kb);  /* vesa.c: DH_GFXLIN */
int __far gfx_vesaused(void);           /* vgagfx.c: Sitzung im VESA-Modus? */
unsigned __far gfx_map(unsigned ksel, unsigned slot);  /* vgagfx.c: DH_GFXMAP */
void __far pg_mmio_user(unsigned long base, unsigned pages);  /* paging.c */
int __far gfx_textfg(void);                /* vgagfx.c: Text vorn (vesa.c) */
void __far gfx_textback(void);             /* vgagfx.c: Text neu einstellen */
unsigned __far vesa_xmodes(unsigned sel, unsigned off, unsigned n);  /* vesa.c: DH_GFXMODE */
extern signed char gfx_drv;                 /* apm.c: DH_GFXREG, -1 = keiner */
void __far gfx_note(int s, unsigned mode, unsigned w, unsigned h,
                    unsigned pitch, unsigned bpp);  /* apm.c: DRV_GFX */
void __far vio_pm(int wake);                /* vgagfx.c: Bild vor/nach dem Schlaf */
void __far apm_call(void *r, unsigned ax, unsigned bx, unsigned cx, int bios);  /* vesa.c */
void __far apm_poll(void);                  /* apm.c: Ereignisse (aus tmr_poll) */
unsigned __far apm_fapi(unsigned usel, unsigned fn, unsigned p, unsigned n);    /* FAPI_POWER */
unsigned __far dev_ioctl(unsigned usel, unsigned p);   /* FAPI_DEVIOCTL (apm.c) */
void __far drv_info_load(int d);            /* apm.c: DRV_INFO nach DRV_INIT */
unsigned __far drv_info_user(unsigned usel, unsigned d, unsigned p);  /* DRVL_DDI */
void __far ent_feed(unsigned sel, unsigned off, unsigned n);  /* DH_ENTROPY (apm.c) */
unsigned __far drv_pages(unsigned op, unsigned sel, unsigned off);  /* DH_PAGES (apm.c) */
unsigned __far irq_set(int d, unsigned irq, unsigned off);  /* DH_SETIRQ (apm.c) */
unsigned __far irq_unset(int d, unsigned irq);  /* 0 = IRQ frei, 1 = nicht da, 2 = andere */
/* SVGA-Zustand der DOS-Boxen (vesa.c, fuer vgagfx.c) */
struct vbox { unsigned long bytes, phys; unsigned gmul; unsigned char split; };
int __far vesa_boxinfo(unsigned m, struct vbox __far *o);
void __far vio_raw_mode(int s, unsigned m);    /* vgagfx.c: BIOS-Modus der Box */
unsigned __far vesa_boxq(unsigned ax, unsigned cx, unsigned long sig,
                         unsigned char __far *out);    /* VBE-Abfrage einer Box */
unsigned __far vesa_state(unsigned op, unsigned long lin);
unsigned __far vesa_getbank(unsigned w);
void __far vesa_setwin(unsigned w, unsigned n);
unsigned __far vesa_fapi(int s, int t, unsigned sub, unsigned n,
                         struct fapi_vesamode __far *o);
unsigned __far res_claim(int drv, unsigned type, unsigned start, unsigned len);
void __far res_free(int drv, unsigned type, unsigned start);
int __far res_get(unsigned i, unsigned *type, unsigned *start, unsigned *len);

int __far vio_setgfx(int s, int t, unsigned mode);   /* 13h / 0 = Text        */
unsigned long __far vio_gfx_base(int s);
unsigned __far vio_gfx_limit(int s);
int __far vio_setplane(int s, unsigned p, int t, unsigned sel, unsigned off);
int __far vio_gdir_bg(int t);
int __far vio_setpage(int s, unsigned p);
void __far vio_idle(void);
int __far vio_gfx_reg(int s, int t, unsigned sel);
int __far vio_is_gfx(int s);
void __far vio_setpal(int s, unsigned first, unsigned n, unsigned sel, unsigned off);
void ldt_set(int t, unsigned sel, unsigned long base, unsigned limit);
void ldt_drop(int t, unsigned sel);
unsigned __far vio_clip_put(unsigned sel, unsigned off, unsigned len);
unsigned __far vio_clip_get(unsigned sel, unsigned off, unsigned max);

/* ---- Tastatur (kbd.c) -------------------------------------------------- */
void kbd_init(void);
extern unsigned char bios_kbf;       /* 0040:0017 beim Start (start.asm) */
extern unsigned char boot_f8;        /* 1 = F8: CONFIG.SYS schrittweise   */
extern unsigned char boot_f5;        /* 1 = F5: Notstart (docs/NOTSTART.md) */
void __far kinit_done(void);        /* k2misc.c: ITEXT freigeben       */
extern unsigned kinit_pg;           /* davon freigegebene Seiten (MEM)  */
void __far cfg_wait(void);           /* cfgboot.c (KTEXT4): CONFIG.SYS-Start */
int  __far cfg_skip(const char *l, int pass);
void __far cfg_step(void);
void __far cfg_pnp(int size);
int  __far cfg_hpfs_line(int size, char *out, unsigned max);
void __far cfg_ifsalias(char *v);      /* IFS=EXT2.IFS -> EXT.IFS (cfgboot.c) */
int  kbd_get(void);                 /* Zeichen | Scancode << 8, -1 = leer  */
int  kbd_peek(void);
unsigned kbd_rate(unsigned v);      /* Tastatur F3h, FFFFh = abfragen      */
unsigned kbd_event(unsigned sc);    /* DH_KBDEVENT (USB-Tastatur)          */
unsigned kbd_shift(void);           /* KBDSHIFT_*                          */
extern unsigned char kbd_lsh;       /* KBDSHIFT_* der zuletzt geholten Taste */
void kbd_flush(void);
#define KBD_NBUF 32                     /* Tastenring (kbd.c)            */
extern unsigned short kbd_buf[KBD_NBUF];
extern unsigned char  kbd_bufsh[KBD_NBUF], kbd_head, kbd_tail;
void __far vio_prt_key(unsigned k);   /* vio.c: Druck, Strg+Untbr an die GUI */
int  __far vio_gui_key(unsigned k);     /* vio.c: Strg+Umschalt+Esc/Strg+Alt+Entf an die GUI */
int  kbd_set_layout(unsigned sel, unsigned off);   /* fehlende Zeichen, -1 */
int  kbd_derive(void);                  /* nach CHCP                        */
extern unsigned kbd_sel;                /* Belegung (Kennung bei Offset 4)  */
unsigned __far cp_from_uni(unsigned u); /* fat.c: Unicode -> aktive Codepage */
unsigned __far cp437_uni(unsigned c);   /* fat.c: CP437 -> Unicode          */
extern volatile unsigned char kbd_switch_req, kbd_break_req, kbd_tm_req;

#endif
