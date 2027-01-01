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

#define NTASK       14              /* Tasks und Sitzungen hoechstens (8 -> 10,
                                       5.7: ein Fenster mit CMD braucht 2;
                                       10 -> 14, 5.9: COREFONT aus der
                                       Systemsteuerung belegte die letzten).
                                       Hoechstens 16 (fpu_used)             */
#define TSS_IDX(i)  (9 + (i))
#define LDT_IDX(i)  (9 + NTASK + (i))
#define SCR_IDX(i)  (9 + 2 * NTASK + (i))   /* Bildschirmpuffer je Sitzung */
#define TSS_SEL(i)  (TSS_IDX(i) * 8)
#define LDT_SEL(i)  (LDT_IDX(i) * 8)
#define SCR_SEL(i)  (SCR_IDX(i) * 8)
#define NDRV        10              /* Geraetetreiber und IFS-Module (6 -> 10,
                                       28.11.2026: mit Netz waren alle belegt) */
#define DRVC_IDX(i) (9 + 3 * NTASK + 2 * (i))   /* Treibercode, Ring 0    */
#define DRVC_SEL(i) (DRVC_IDX(i) * 8)
#define DRVD_SEL(i) (DRVC_SEL(i) + 8)           /* Treiberdaten           */
#define NKSEG       40              /* eigene Kernelsegmente (kseg_alloc); 5.6: 24 -> 40, mit W32.SYS (3 PHYSMAP) und AHA154X war die Warteschlange der GUI nicht mehr anzulegen */
#define KSEG_IDX(i) (9 + 3 * NTASK + 2 * NDRV + (i))
#define KCODE2_IDX  (9 + 3 * NTASK + 2 * NDRV + NKSEG)
#define KCODE2      0x378           /* = KCODE2_IDX * 8; build.sh traegt ihn ein */
#define KCODE3_IDX  (KCODE2_IDX + 1)  /* 5.6: IPC, NE-Lader          */
#define KCODE3      0x380           /* = KCODE3_IDX * 8; build.sh traegt ihn ein */
#define LDTW_IDX(i) (KCODE3_IDX + 1 + (i))    /* Fenster auf die LDT von Task i */
#define LDTW(i)     (LDTW_IDX(i) * 8)
#define NGDT        LDTW_IDX(NTASK)
/* KSEG_IDX(0) ist fest die Speicher-Bitmap (MEMMAP_SEL in mem.h) */

/* Lage von Kernel, DMA-Puffer und Speicher-Bitmap: ab 5.1 kopiert sich
   der Kernel noch im Real Mode nach 1 MB (kmove_prep/kmove), wenn genug
   erweiterter Speicher da ist - 0-640 KB werden frei (Programme, spaeter
   die DOS-Box). Sonst wie 5.0: 10000h, 8000h, 9000h. */
extern unsigned long kcode_lin, kdata_lin, dmabuf_lin, memmap_lin;
extern unsigned char kmoved;        /* Kernel liegt ueber 1 MB           */
#define KMOVE_BASE  0x110000UL      /* hinter der HMA (gehoert der Box)   */
#define DMABUF_LIN  dmabuf_lin      /* keine 64-KB-Grenze                */
#define DMABUF_SIZE 2048            /* ein CD-Block; Platten nutzen 512    */

/* Kernel: Code ab 10000h, Daten ab dem naechsten Paragraphen dahinter */
#define KCODE_LIN   kcode_lin
extern unsigned kcode_size;         /* start.asm: Groesse von CGROUP       */
extern unsigned kcode2_size;        /* start.asm: Groesse von CGROUP2      */
#define KCODE2_LIN  (KCODE_LIN + ((kcode_size + 15) & ~15u))
extern unsigned kcode3_size;        /* start.asm: Groesse von CGROUP3      */
#define KCODE3_LIN  (KCODE2_LIN + ((kcode2_size + 15) & ~15u))
extern unsigned kdata_seg;          /* start.asm: Real-Mode-Segment DGROUP */
extern unsigned kdata_size;         /* start.asm: Groesse von DGROUP       */
#define KDATA_LIN   kdata_lin
#define LIN(p)      (KDATA_LIN + (unsigned short)(p))

struct desc  { unsigned short limit, base_lo; unsigned char base_hi, access; unsigned short rsv; };
#define D_ALIAS     0x0010          /* rsv: Alias-Eintrag (AVL beim 386)   */
#define D_KMOVE     0x0010          /* rsv in der GDT: Segment aus kseg_alloc,
                                       nur ueber den Selektor benutzt - rbox.c
                                       (rb_vacate) darf es verschieben      */
#define D_PIN       0x0020          /* rsv: ein Alias zeigt auf dieses Segment
                                       (SEG_ALIAS/SEG_SETDESC) - nicht
                                       verschieben und nicht auslagern, sonst
                                       behaelt der Alias die alte Basis (das
                                       Bit beachten 286 und 386 nicht)    */
#define ACC_DISC    0x04            /* access (conforming, in Ring 3 ohne
                                       Wirkung; in rsv ist auf dem 386 kein Bit
                                       mehr frei): Codesegment, das der #NP-
                                       Handler neu laedt (SEG_DISCARD)    */

#define ACC_KDATA   0x92
#define ACC_LDT     0x82    /* P, DPL0, LDT                       */

extern struct desc gdt[];

void ldt_load(unsigned sel);        /* LLDT */
#pragma aux ldt_load = 0x0F 0x00 0xD0 parm [ax] modify exact [];
void set_desc(int idx, unsigned long base, unsigned limit, unsigned char acc);
void scratch_map(unsigned long base, unsigned limit);
void scratch2_map(unsigned long base, unsigned limit);
void win_save(unsigned short *b);          /* SCRATCH/SCRATCH2, 8 Worte   */
void win_restore(const unsigned short *b);

/* ---- Assembler-Routinen (start.asm) ------------------------------------ */
void          outb(unsigned port, unsigned val);
unsigned      inb(unsigned port);
unsigned long get_ticks(void);
extern unsigned ent_pool[16];          /* start.asm ENTMIX, FAPI_RANDOM */
extern unsigned ent_i;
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
extern unsigned char boot_hpfs;     /* Micro-FSD: 1 HPFS, 4 Setup-CD */
int __far hd_ra(int dev, unsigned long lba, unsigned n);   /* blkmnt.c (KTEXT3) */
extern int npre;
extern unsigned pre_seg;            /* Ablage der vorgeladenen Dateien    */
void preload(void);                 /* nur im Real Mode                    */
int  rm_geometry(void);             /* INT 13h/08h fuer boot_drive, 0 = ok */
int  rm_read(unsigned long lba);    /* ein Sektor nach 0000:8000, 0 = ok   */

extern volatile unsigned char  fdc_irq;
extern volatile unsigned short uptime_s;
extern volatile unsigned short uptime_m;   /* Minuten seit dem Start */
extern volatile unsigned char up60;

/* ---- Hilfen (kernel.c) ------------------------------------------------- */
void far_copy(unsigned dsel, unsigned doff, unsigned ssel, unsigned soff, unsigned n);
void delay_ticks(unsigned n);
void panic(const char *msg);
void reboot(void);
/* Kernelsegment ausserhalb von DGROUP (Tabellen, Puffer), genullt;
   -> Selektor oder 0. Fuer alles, was mit der Konfiguration waechst. */
unsigned kseg_alloc(unsigned long bytes);
void reboot_request(void);          /* Strg+Alt+Entf: erst Daten sichern   */
extern volatile unsigned reboot_count;
/* DMESG-Ring im Pfadsegment (kernel.c, panic.c) */
/* davor je Task (seit NTASK 14 nicht mehr in DGROUP): Verzeichnis auf dem
   aktuellen Laufwerk ("" = Stamm, "\\DOS"), Argumente, 287-Zustand */
#define TX_CWD   0
#define TX_ARGS  IFS_PATHLEN
#define TX_FPU   (TX_ARGS + FAPI_ARGLEN)
#define TX_SZ    (TX_FPU + 97)      /* 96 (Emulator), gerade Laenge      */
#define TX_OFF   (2u * NDRIVE * IFS_PATHLEN + NTASK * 4u * (1 + IFS_PATHLEN))
#define TX(t, o) (TX_OFF + (unsigned)(t) * TX_SZ + (o))
#define KLOG_OFF ((TX_OFF + NTASK * TX_SZ + 15u) & ~15u)
void __far pn_boot(int d, int dev, int ses);    /* panic.c */
unsigned long __far rtc_stamp(void);    /* k2misc.c; Datum << 16 | Uhrzeit im FAT-Format */

/* ---- Blockgeraet: Diskette A: (floppy.c) ------------------------------- */
/* floppy.c liegt in KCODE2: alle Einspruenge fern */
int  __far fd_init(unsigned cmos_types);    /* CMOS 10h; 0 = Controller da */
int  __far fd_write(int d, unsigned lba);   /* aus DMABUF in den Spurpuffer */
int  __far fd_read(int d, unsigned lba);    /* Sektor in den DMA-Puffer     */
int  __far fd_sync(void);                   /* Spurpuffer schreiben; -2 = WP */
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
#define NBLK        12
#define BLK_FLOPPY  0               /* Geraet 0 ist immer Diskette A:      */
#define IS_FLOPPY(dev) (blk[dev].drv == -1) /* B: ist Geraet 1, wenn da   */
#define DRV_UFS     (-3)            /* NET USE (ufs.c)                    */
#define DRV_LOOP    (-2)            /* Loop-Laufwerk (loop.c), unit = Platz */
#define NLOOP       4
/* Loop-Laufwerke (loop.c, KTEXT2; aus 6.1) */
extern unsigned loop_sel[NLOOP], loop_fr[2];
int __far loop_read(int dev, unsigned long lba);
int __far loop_write(int dev, unsigned long lba);
int __far loop_drop(int dev);
void __far loop_sync_all(void);
int __far loop_room(int dev);
/* comirq.c (KTEXT3): COM1-4 mit Empfang ueber den Interrupt */
unsigned __far comi_open(unsigned n);
void __far comi_close(unsigned n);
int __far comi_io(unsigned n, unsigned sel, unsigned off, unsigned len, int write);
unsigned __far comi_ctl(unsigned n, unsigned sel, unsigned off, int set);

/* net.c (KTEXT2): Netzwerk, Vermittlung Karte <-> Stapel (5.5, aus 6.2) */
unsigned __far net_devhlp(unsigned fn, int d, unsigned dsel, unsigned bx, unsigned cx);
void __far net_poll(void);
unsigned __far net_fapi(unsigned usel, unsigned fn, unsigned p, unsigned n);
int __far net_inuse(int d);
void __far net_drop(int d);
unsigned __far net_srw(unsigned id, int wr, unsigned usel, unsigned off, unsigned n);
void __far net_sclose(unsigned id);
unsigned __far kf_sock_new(unsigned id);       /* kernel.c: Socket -> Handle */
unsigned __far kf_sock_id(unsigned h);
struct blkdev {
    signed char    drv;             /* Treiber, -1 = Diskette im Kernel     */
    unsigned char  unit;
    unsigned long  blocks;
    unsigned       bsize;           /* 512, CD-ROM 2048                    */
    unsigned char  rem;             /* Wechselplatte (ZIP, MO): DRV_MEDIA  */
};
#define IS_REM(dev) (blk[dev].rem)
extern struct blkdev blk[NBLK];
extern int nblk;
int  blk_read(int dev, unsigned long lba);  /* -> DMABUF, 0 = ok         */
int __far cd_ra(int dev, unsigned long lba, unsigned n);
int  blk_read_n(int dev, unsigned long lba, unsigned n);  /* dazu n-1 voraus */
int  blk_write(int dev, unsigned long lba); /* DMABUF ->, -2 = schreibgesch. */
void blk_flush(void);               /* Platten-Caches leeren              */
void blk_invalidate(void);          /* Diskette aus dem Cache (Wechsel)    */
int  blk_media(int dev);            /* Diskette gewechselt? 1 = ja (neu)   */
int  blk_nomedia(int dev);          /* Diskettenlaufwerk leer? (nach blk_media) */
extern unsigned char ifs_notready;  /* im FAPI-Aufruf: Laufwerk leer       */
void blk_cache_init(unsigned kb);   /* CACHE=: Platten-Cache in KB         */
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
int __far vio_fg(void);                /* Sitzung mit den Tasten           */
int __far vio_front(void);             /* Sitzung auf dem Bildschirm       */
void __far vio_winexec(int s, int t, int host);     /* 5.7: Sitzung im Fenster */
int  __far vio_winkey(void);                        /* Alt+Eingabe zustaendig? */
void __far vio_unwin(void);                         /* Tasten zurueck an die GUI */
void __far vio_winfull(void);                       /* Alt+Eingabe ausfuehren  */
unsigned __far vio_win(unsigned sub, unsigned s, void __far *p, int t, int ftask);
extern signed char kwin;               /* Fenster-Sitzung mit dem Fokus, -1 */
int __far vio_used(int s);
void __far vio_cls(int s);
void __far vio_tty(int s, unsigned sel, unsigned off, unsigned len);
void __far vio_str(int s, int row, int col, unsigned sel, unsigned off,
             unsigned limit, unsigned char attr);
void __far vio_kputs(int s, const char *str);     /* Kerneltext als TTY        */
void klog(unsigned sel, unsigned off, unsigned n);  /* ins Protokoll (DMESG)  */
int __far vio_ansi(int s, unsigned on);          /* ANSI an/aus, 2 = abfragen */
void __far vio_status(void);
void __far vio_flush(void);               /* Schattenpuffer -> Bildspeicher      */
int __far vio_rows(int s);               /* Zeilen der Sitzung (z. B. 23/25)    */
int __far vio_setlines(int s, int n);    /* 25/43/50 Bildschirmzeilen, 0 = fragen
                                       -> Zeilenzahl oder -1                 */
void __far vio_setmode(int s, int full, int owner);   /* owner: Task oder -1 */
void __far vio_task_end(int s, int t);    /* Vollbild des Tasks zuruecknehmen   */
void __far vio_setcur(int s, int row, int col);       /* row 0xFF = verbergen */
unsigned __far vio_getcur(int s);                     /* Zeile << 8 | Spalte */
void __far vio_mou_reg(unsigned buttons);             /* Maus angemeldet       */
void __far vio_mou_unreg(void);                           /* Maustreiber entladen */
void __far vio_mou_event(unsigned buttons, int dx, int dy);  /* aus dem Interrupt */
unsigned __far vio_mou_open(int s, int t);            /* -> Tasten, 0 = keine  */
int __far vio_mou_read(int s, unsigned char *e, int peek);  /* 1 = Ereignis (10 Byte) */
extern volatile unsigned char mou_new;  /* SEG_PTRHND: Mausereignis wartet */
extern signed char ne_pht;              /* ... Task des Handlers, -1 keiner */
void __far vio_mou_show(int s, int on);
unsigned __far vio_mou_ctl(int s, unsigned fn, unsigned v);
int __far vio_paste(int take);                       /* Konsolenmaus: einfuegen */
unsigned long __far vio_buf_lin(int s);               /* VioGetBuf: Pufferbasis */
void __far vio_showbuf(int s, unsigned a, unsigned b);
unsigned short __far * __far cp_tab(void);  /* fat.c: Codepage des Tasks */
void __far vio_refont(void);                          /* Zeichensatz der Codepage laden */
int __far vio_setgfx(int s, int t, unsigned mode);   /* 13h / 0 = Text        */
unsigned long __far vio_gfx_base(int s);
unsigned __far vio_gfx_limit(int s);
int __far vio_setplane(int s, unsigned p, int t, unsigned sel, unsigned off);
int __far vio_vesa(int s, int t, unsigned sub, unsigned n, unsigned sel, unsigned off);

/* pci.c (KTEXT3): PCI ab dem 386, geteilte Interrupts */
struct fapi_pcidev;
void __far pci_init(void);
int __far pci_info(unsigned i, struct fapi_pcidev __far *p);
unsigned __far pci_devhlp(unsigned fn, unsigned dsel, unsigned bx, unsigned cx, unsigned dx);
unsigned __far pci_claim(int d, unsigned loc);
void __far pci_drop(int d);
unsigned __far irq_set(int d, unsigned irq, unsigned off);
unsigned __far irq_unset(int d, unsigned irq);
unsigned __far vio_svlim(int s, int y);
int __far vio_gdir_bg(int t);
int __far gfx_isfg(int s);
void __far gfx_note(int s, unsigned w, unsigned h, unsigned pitch);
extern unsigned char gdir_t1;           /* Task + 1 mit IOPL 3 (start.asm)  */
int __far vio_setpage(int s, unsigned p);
void __far rom_str(unsigned long lin, unsigned len, char __far *out, unsigned max); /* k2misc.c */
void __far vio_idle(void);
int __far vio_gfx_reg(int s, int t, unsigned sel);
int __far vio_is_gfx(int s);
void __far vio_setpal(int s, unsigned first, unsigned n, unsigned sel, unsigned off);
void ldt_drop(int t, unsigned sel);
unsigned __far vio_clip_put(unsigned sel, unsigned off, unsigned len);
unsigned __far vio_clip_get(unsigned sel, unsigned off, unsigned max);

/* ---- Tastatur (kbd.c) -------------------------------------------------- */
void kbd_init(void);
extern unsigned char bios_kbf;       /* 0040:0017 beim Start (start.asm) */
extern unsigned char boot_f8;        /* 1 = F8: CONFIG.SYS schrittweise   */
extern unsigned char boot_f5;        /* 1 = F5: Notstart (docs/NOTSTART.md) */
void __far cfg_wait(int s);          /* k2misc.c (KTEXT2): CONFIG.SYS-Start */
int  __far cfg_skip(const char *l, int pass, int s);
void __far cfg_step(char *p);
int  kbd_get(void);                 /* Zeichen | Scancode << 8, -1 = leer  */
int  kbd_peek(void);
void kbd_irq(unsigned sc);          /* Scancode verarbeiten (IRQ 1)       */
unsigned kbd_shift(void);           /* KBDSHIFT_*                          */
void kbd_flush(void);
void __far vio_rehw(void);
extern unsigned char vio_frozen;     /* 5.1: Bildschirm gehoert der Box */
int  kbd_set_layout(unsigned sel, unsigned off);   /* fehlende Zeichen, -1 */
int  kbd_derive(void);                  /* nach CHCP                        */
extern unsigned kbd_sel;                /* Belegung (Kennung bei Offset 4)  */
unsigned __far cp_from_uni(unsigned u); /* fat.c: Unicode -> aktive Codepage */
unsigned __far cp437_uni(unsigned c);   /* fat.c: CP437 -> Unicode          */
extern volatile unsigned char kbd_switch_req, kbd_break_req, kbd_tm_req;
#define KBD_NBUF 32
extern unsigned short kbd_buf[KBD_NBUF];
extern unsigned char  kbd_head, kbd_tail;
extern volatile unsigned gk_cad;        /* Strg+Alt+Entf ungelesen: Takte bis zum Neustart */
void __far vio_prt_key(unsigned k);     /* vio.c: Druck, Strg+Untbr an die GUI */
int  __far vio_gui_key(unsigned k);     /* vio.c: Strg+Umschalt+Esc/Strg+Alt+Entf an die GUI */

/* 5.6: IPC aus 6.5 (KTEXT3) */
unsigned __far sem_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);    /* sem.c */
unsigned __far ipc7_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3); /* ipc7.c */
void __far ipc7_end(int t);             /* Prozessende: Zeitgeber, Warteschlangen */
void __far cw_end(int t, int p, unsigned rcab);  /* Prozessende: FAPI_CWAIT */
void __far tmr_poll(void);              /* Zeitgeber faellig?             */
void __far sem_task_end(int t);
unsigned __far shr_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);    /* shrseg.c */
void __far shr_unref(unsigned u);   /* 5.x: erste Einheit */
int __far ctrlc_key(void);              /* Vordergrund ignoriert Strg+C (GUI) */
struct fapi_meminfo;
struct fapi_proc;
void __far mem_detail(struct fapi_meminfo __far *p);
unsigned __far mem_kb3(unsigned long __far *p);     /* k2misc.c, DH_PAGES */   /* k2misc.c (MEM) */
unsigned __far mm_map(struct fapi_memblk __far *p, unsigned max);   /* memmap.c */
unsigned __far mm_name(unsigned kind, unsigned idx, char __far *b);
void __far proc_fill5(int t, struct fapi_proc __far *pi, unsigned lvl,
                      unsigned flags, unsigned long run);
/* NE-Lader (neload.c, KTEXT3, aus 6.5): Startwerte einer NE-EXE */
struct ne_start { unsigned cs, ip, ss, sp, ds; unsigned char lfn; };
int  __far ne_load(int t, int drive, const char *path, struct ne_start *st);
unsigned __far ne_env(int t, int drive, const char *path, const char __far *e,
                      const char __far *a, unsigned *bx);
void __far ne_task_end(int t);
unsigned __far ne_getres(int t, unsigned h, unsigned type, unsigned id);
unsigned __far ne_getmod(int t, const char *nm);
unsigned __far ne_segctl(int t, unsigned op, unsigned a, unsigned b, unsigned ds);
void __far ne_hreset(int t);           /* task_end: Handler des Platzes aus */
struct fapi_procaddr;
unsigned __far ne_modload(int t, const char *name, int drive, const char *path,
                          unsigned short *fr, unsigned *h);
unsigned __far ne_modfree(int t, unsigned h);
unsigned __far ne_procaddr(int t, struct fapi_procaddr *q);
unsigned __far ne_modname(int t, unsigned h, char *buf);
unsigned __far ne_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                       unsigned a3, unsigned short *fr);
void __far ne_ptr(unsigned *f);            /* irq0: Mauszeiger der GUI (SEG_PTRHND) */
unsigned __far ne_r3int(int t, unsigned *f);   /* start.asm r3_try: Ausnahme aus Ring 3 */
extern unsigned long ne_ihnd[];
extern unsigned char ne_sh[128];        /* LDT-Eintraege der DLLs (alle Tasks) */
extern unsigned nldt;                   /* gemeinsame Eintraege nur darunter */
#define NE_SH(i) ((i) < nldt && (ne_sh[(i) >> 3] & (1 << ((i) & 7))))
unsigned __far np_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);     /* npipe.c */
unsigned __far np_open(const char *buf);
void __far np_close(unsigned first, unsigned side);
unsigned __far np_rw(unsigned first, unsigned side, int wr, unsigned usel, unsigned off, unsigned n);
void __far np_task_end(int t);

#endif

unsigned __far ufs_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);
void __far ufs_task_end(int t);
int  __far ufs_busy(int t);             /* Dienst t bearbeitet einen Auftrag */
void __far kf_ufs_in(int t);            /* kernel.c: Dienst einlagern     */
int  __far ufs_lpt(int n);              /* LPTn umgeleitet (NET USE LPT1:) */
int  __far ufs_lpt_write(int n, unsigned key, unsigned sel, unsigned off, unsigned len);
void __far ufs_lpt_close(int n, unsigned key);
unsigned kbd_rate(unsigned v);      /* Tastatur F3h, FFFFh = abfragen      */
