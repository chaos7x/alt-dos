/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Kernel, Meilenstein 4
 *
 * 80286 Protected Mode, segmentiert, kooperatives Multitasking.
 * Anwendungen laufen in Ring 3, jede mit eigenem TSS, eigener LDT und
 * ohne IOPL. Hardware und Speicher erreichen sie ausschliesslich ueber
 * die Family API (FAPI) per Call Gate. Programme laufen in Sitzungen mit
 * eigenem Bildschirm; die erste Sitzung startet PROTSHELL= (CMD.EXE /P).
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "../include/fx.h"
#include "mem.h"
#if MEMMAP_SEL != KSEG_IDX(0) * 8
#error MEMMAP_SEL passt nicht zu KSEG_IDX(0)
#endif
#include "ifs.h"
#include "gpt.h"
#include "../include/drv.h"
#include "../include/comddi.h"
#include "../include/lptddi.h"
#include "../include/net.h"
#include "../include/vdd.h"

/* LDT je Task: Eintrag 0 Code, 1 Daten/Stack, ab 2 per DosAllocSeg */
#define NLDT_MIN    64              /* unter 4 MB RAM: 4 MB je Programm    */
unsigned nldt = 512;                    /* LDT am Anfang (ldt_init); waechst bis NLDT_MAX */
#define NLDT        nldt
#define LDT_FIRST_FREE 2
#define USEL(idx)   (((idx) << 3) | 4 | 3)  /* TI=1 (LDT), RPL 3          */
#define UCODE       USEL(0)
#define UDATA       USEL(1)

#define UNITS(n)    PAGES(n)

/* Zugriffsbytes (286) */
#define ACC_KCODE   0x9A    /* P, DPL0, Code, lesbar              */
#define ACC_UCODE   0xFA    /* P, DPL3, Code, lesbar              */
#define ACC_UDATA   0xF2    /* P, DPL3, Daten, schreibbar         */
#define ACC_TSS     0x89    /* P, DPL0, 386-TSS, frei             */
#define ACC_LDT     0x82    /* P, DPL0, LDT                       */
#define ACC_CGATE3  0xE4    /* P, DPL3, 286-Call-Gate             */
#define ACC_IGATE   0x8E    /* P, DPL0, 386-Interrupt-Gate (V86!)  */

struct gate  { unsigned short off, sel; unsigned char wc, access; unsigned short rsv; };

/* ---- Assembler-Routinen (start.asm) ------------------------------------ */
extern void fapi_entry(void);
extern void task_jump(unsigned sel);
extern void pvi_sw(int t);
extern void load_tr(unsigned sel);
extern void fpu_reset(void);
extern void fpu_pm_init(void);
extern unsigned sel_readable(unsigned sel);
extern unsigned sel_writable(unsigned sel);
extern unsigned sel_limit(unsigned sel);

extern unsigned short isr_table[48];
extern unsigned short mem_conv_kb, mem_ext_kb;   /* vom BIOS, im Real Mode */
extern unsigned char cpu_386, bios_date[9], bios_model, vga_ok;
extern unsigned short fpu_ok, bios_equip, bios_ports[7];
extern unsigned pic_mask;               /* unten: gesetztes Bit = maskiert */
extern unsigned char bios_hdcount, bios_fdpt[32];    /* INT 41h/46h vom Start (IDE.SYS) */
extern unsigned char  a20_ok;                     /* im Real Mode geprueft  */
extern unsigned short fapi_dx;                    /* viertes FAPI-Argument  */

/* ---- Kerneldaten ------------------------------------------------------- */
struct desc     gdt[NGDT];
/* feste Selektoren (start.asm, build.sh, mem.h) muessen zur GDT passen */
typedef char gdt_chk1[KCODE2 == KCODE2_IDX * 8 ? 1 : -1];
typedef char gdt_chk2[KCODE3 == KCODE3_IDX * 8 ? 1 : -1];
typedef char gdt_chk4[KCODE4 == KCODE4_IDX * 8 ? 1 : -1];
typedef char gdt_chk8[KCODE6 == KCODE6_IDX * 8 ? 1 : -1];
typedef char gdt_chk5[KCODEI == KCODEI_IDX * 8 ? 1 : -1];
typedef char gdt_chk9[KPROCFS == KPROCFS_IDX * 8 ? 1 : -1];
typedef char gdt_chk6[KCODE5 == KCODE5_IDX * 8 ? 1 : -1];
typedef char gdt_chk6[KIDATA == KIDATA_IDX * 8 ? 1 : -1];
typedef char gdt_chk3[VWIN == 0x6D0 ? 1 : -1];   /* VWIN in start.asm */
typedef char gdt_chk7[KSTKPT == 0x718 ? 1 : -1]; /* KSTKPT in start.asm */
struct gate     idt[48];
unsigned short  gdtr[3], idtr[3];


#include "task.h"                       /* struct task */

struct task           task[NTASK];
static struct tss386  tss_k;
/* LDT jedes Tasks im Taskbereich seines Platzes (6.5 Stufe 5b, slot_mem);
   fruehere 16 Eintraege in DGROUP reichten nur fuer rund 900 KB je
   Programm, danach ein gemeinsamer Block ueber LDTD. */
/* Kernelstapel je Task (6.5 Stufe 5): eine eigene Seite je Taskplatz,
   eingeblendet ueber ein Fenster in der ersten ganzen Seite hinter DGROUP
   (gleiches Segment wie DS - der Kernel-C setzt SS = DS voraus). Der
   Taskwechsel (task_jump) legt den Seitentabelleneintrag um. */
unsigned       kstk_off;                /* Fenster: Offset in DGROUP     */
unsigned long  kstk_lin;                /* ... seine lineare/physische Seite */
unsigned long  kstk_pte;                /* Eintrag fuer den naechsten Task */
static unsigned long kstk_flags;        /* Bits des urspruenglichen Eintrags */
pg_t           kstk_pg[NTASK];          /* Stapelseite je Platz (bleibt)  */
pg_t           td_pg[NTASK];            /* Taskbereich je Platz (bleibt, kern.h TD_*) */
unsigned char  ntask = 32;              /* benutzbare Plaetze (TASKS=)    */
unsigned char td_np;                        /* ... seine Seiten (nach NLDT)   */
static pg_t    td_zero;                 /* leere Seite fuer freie Plaetze */
typedef char td_chk[sizeof(struct tss386) <= TD_ARGS && FAPI_ARGLEN == TD_CWD - TD_ARGS &&
                    IFS_PATHLEN <= TD_FPU - TD_CWD && 94 <= TD_ENV - TD_FPU &&
                    FAPI_ENVSIZE == TD_UNI - TD_ENV && TD_LDT % 8 == 0 &&
                    IFS_PATHLEN <= TD_LDT - TD_PATH ? 1 : -1];
/* procfs: unberuehrte Worte am unteren Ende des Kernelstapels von t */
unsigned __far kstk_unused(int t)
{
    unsigned short w[8];
    unsigned i;
    if (!kstk_pg[t])
        return KSTACK;
    win_save(w);
    scratch_map(PG_LIN(kstk_pg[t]), 4095);
    for (i = 0; i < KSTACK && !((unsigned __far *)MK_FP(SCRATCH, 0))[i]; i++)
        ;
    win_restore(w);
    return i;
}
unsigned              alloc_units;                /* Seiten per DosAllocSeg */
unsigned              image_units;      /* Seiten Programmabbilder (logisch) */
int                   current = -1;   /* auch v86.c */

/* Tabelle der offenen Dateien: eigenes Kernelsegment, Groesse aus FILES=
   (wie MS-DOS: fuer alle Programme zusammen) */
struct ofile __far *files;
unsigned nfiles = 20;            /* FILES=, Vorgabe 20            */
#define NFMAX (0xFFFFu / sizeof(struct ofile))   /* 218 Eintraege */
#define NFILE nfiles

/* ---- Tabellen aufbauen (wird noch im Real Mode aufgerufen) ------------- */
unsigned char k_alias;                  /* paging.c: Kernel sieht ab KALIAS */

static void put_desc(struct desc __far *d, unsigned long base, unsigned short limit,
                     unsigned char acc)
{
    if (k_alias)
        base += KALIAS;
    d->limit   = limit;
    d->base_lo = (unsigned short)base;
    d->base_hi = (unsigned char)(base >> 16);
    d->access  = acc;
    d->rsv     = (unsigned short)((base >> 16) & 0xFF00);   /* 386: Basis 24-31 */
}

/* lineare Basis eines Deskriptors (32 Bit) */
static unsigned long desc_base(const struct desc __far *d)
{
    return (d->base_lo | ((unsigned long)d->base_hi << 16) |
            ((unsigned long)(d->rsv & 0xFF00) << 16)) - (k_alias ? KALIAS : 0);
}

void set_desc(int i, unsigned long base, unsigned limit, unsigned char acc)
{
    put_desc(&gdt[i], base, limit, acc);
}


void gdt_build(void)
{
    struct gate *g;
    int i;

    set_desc(0, 0, 0, 0);
    set_desc(1, KCODE_LIN, ((kcode_size + 15) & ~15u) - 1, ACC_KCODE);
    set_desc(KCODE2_IDX, KCODE2_LIN, kcode2_size ? kcode2_size - 1 : 0, ACC_KCODE);
    /* KCODE3, KCODE6 (DOS-Box): nicht vorhanden bis k3_load (boxcode.c) */
    set_desc(KCODE4_IDX, KCODE4_LIN, kcode4_size ? kcode4_size - 1 : 0, ACC_KCODE);
    set_desc(KCODE5_IDX, KCODE5_LIN, kcode5_size ? kcode5_size - 1 : 0, ACC_KCODE);
    set_desc(KCODEI_IDX, KCODEI_LIN, kcodei_size ? kcodei_size - 1 : 0, ACC_KCODE);
    set_desc(KIDATA_IDX, KIDATA_LIN, kidata_size ? kidata_size - 1 : 0, ACC_KDATA);
    set_desc(2, KDATA_LIN, 0xFFFF, ACC_KDATA);
    set_desc(3, 0xB8000UL, 80 * 50 * 2 - 1, ACC_KDATA);   /* bis 50 Zeilen */

    g = (struct gate *)&gdt[GATE_IDX];          /* FAPI-Call-Gate       */
    g->off    = (unsigned short)fapi_entry;
    g->sel    = KCODE;
    g->wc     = 0;
    g->access = ACC_CGATE3;
    g->rsv    = 0;

    set_desc(5, LIN(&tss_k), sizeof(struct tss386) - 1, ACC_TSS);
    set_desc(6, 0, 0, ACC_KDATA);               /* SCRATCH              */
    set_desc(7, DMABUF_LIN, DMABUF_SIZE - 1, ACC_KDATA);
    set_desc(FCACHE_IDX, FCACHE_LIN, FCACHE_SIZE - 1, ACC_KDATA);  /* FAT-Cache (fat.c) */
    ((int __far *)MK_FP(FCACHE_SEL, 1024))[0] = -1;    /* leer (fct.drive) */
    set_desc(8, 0, 0, ACC_KDATA);               /* SCRATCH2             */
    set_desc(KSEG_IDX(0), MEMMAP_LIN, 8191, ACC_KDATA); /* mem.c-Bitmap    */

    for (i = 0; i < 48; i++) {
        idt[i].off    = isr_table[i];
        idt[i].sel    = KCODE;
        idt[i].wc     = 0;
        idt[i].access = isr_table[i] ? ACC_IGATE : 0;
        idt[i].rsv    = 0;
    }

    gdtr[0] = sizeof(gdt) - 1;
    gdtr[1] = (unsigned short)LIN(gdt);
    gdtr[2] = (unsigned short)(LIN(gdt) >> 16);
    idtr[0] = sizeof(idt) - 1;
    idtr[1] = (unsigned short)LIN(idt);
    idtr[2] = (unsigned short)(LIN(idt) >> 16);
}

/* ---- Kernel-Hilfen ----------------------------------------------------- */
/* Fenster-Selektor auf physischen Speicher: unter MEM_LOW_PG ueber den
   Kernel-Alias, darueber ueber ein Seitenfenster (paging.c pg_win) */
static unsigned long scr_b[2];          /* SCRATCH/SCRATCH2: Kontext     */
static unsigned scr_l[2];
static void swin(unsigned sel, unsigned long base, unsigned limit)
{
    if (sel == SCRATCH || sel == SCRATCH2) {
        scr_b[sel == SCRATCH2] = base;
        scr_l[sel == SCRATCH2] = limit;
    }
    if (base + limit >= PG_LIN(MEM_LOW_PG))
        base = pg_win(sel, base, limit);
    set_desc(sel >> 3, base, limit, ACC_KDATA);
}

void scratch_map(unsigned long base, unsigned limit)
{
    swin(SCRATCH, base, limit);
}

/* SCRATCH/SCRATCH2 sichern und zurueckholen (8 Worte): fuer Kernelteile,
   die ohne Kernelsperre laufen (vio), waehrend ein anderer Task mitten in
   einer Dateioperation ueber die Fenster in einem Treiber schlaeft. Beim
   Taskwechsel laedt die CPU die Segmentregister neu aus der GDT. */
/* Fenster SCRATCH/SCRATCH2 sichern und zurueck (Kernelteile ohne Sperre:
   vio, Fallen der DOS-Boxen). Gesichert werden die Merker scr_b/scr_l,
   zurueck ueber swin - so stimmen Merker, Deskriptor und (ueber 2 GB) der
   Fensterplatz von pg_win wieder; frueher kamen nur die rohen Deskriptoren
   zurueck, die Merker blieben auf dem Wert des Zwischenaufrufs. */
void win_save(unsigned short *b)
{
    *(unsigned long *)b = scr_b[0];
    *(unsigned long *)(b + 2) = scr_b[1];
    b[4] = scr_l[0];
    b[5] = scr_l[1];
}

void win_restore(const unsigned short *b)
{
    swin(SCRATCH, *(const unsigned long *)b, b[4]);
    swin(SCRATCH2, *(const unsigned long *)(b + 2), b[5]);
}

void scratch2_map(unsigned long base, unsigned limit)
{
    swin(SCRATCH2, base, limit);
}

/* far_copy steht in start.asm */

void delay_ticks(unsigned n)
{
    unsigned long until = get_ticks() + n;
    while (get_ticks() < until)
        idle_wait();
}


/* Kernel-Panik: Meldung in der untersten Zeile, Protokoll bei physisch
   PN_LIN ablegen (pn_save), auf eine Taste warten und warm neu starten -
   der naechste Start schreibt es nach \DOS\SYSTEM\PANIC.LOG */
void panic(const char *msg)
{
    static unsigned char in_panic;
    static const char hint[] = "Taste dr\x81" "cken: Neustart - das Protokoll "
        "kommt dann nach \\DOS\\SYSTEM\\PANIC.LOG";
    unsigned short __far *v = MK_FP(VIDEO, 0);
    int c;
    unsigned st;
    irq_off();
    for (c = 0; c < 80; c++)
        v[24 * 80 + c] = 0x4F20;
    for (c = 0; msg[c] && c < 78; c++)
        v[24 * 80 + 1 + c] = 0x4F00 | (unsigned char)msg[c];
    if (in_panic++)                     /* Fehler waehrend der Panik     */
        halt_forever();
    if (a20_ok && mem_ext_kb >= 256) {
        pn_save(msg);                   /* bei PN_LIN, dann PANIC.DAT    */
        pn_disk();
    }
    for (c = 0; c < 80; c++)
        v[23 * 80 + c] = 0x4F20;
    for (c = 0; hint[c]; c++)
        v[23 * 80 + 1 + c] = 0x4F00 | (unsigned char)hint[c];
    for (c = 0; c < 64 && (inb(0x64) & 1); c++)   /* Reste abholen    */
        inb(0x60);
    for (;;) {                          /* Taste (nicht Maus, nicht los) */
        st = inb(0x64);
        if ((st & 1) && !(st & 0x20) && inb(0x60) < 0x80)
            reboot();
    }
}

/* Strg+Alt+Entf: Der Neustart folgt beim naechsten Taskwechsel, wenn
   keine Plattenoperation laeuft (shutdown). Gibt kein Programm ab, startet
   IRQ 0 nach 5 s trotzdem neu; ein zweiter Druck startet sofort neu. */
volatile unsigned reboot_count;
int boot_session;
static unsigned char going_down;    /* system_down laeuft: Strg+Alt+Entf
                                       startet dann sofort neu */

void reboot_request(void)
{
    if (reboot_count || going_down)
        reboot();
    reboot_count = 500;
}

/* alle Dateien schliessen, Platten-Caches leeren; dann Neustart oder
   anhalten (ein 286 kann sich nicht selbst ausschalten - APM gibt es erst
   ab 1992). Beim Anhalten bleibt Strg+Alt+Entf aktiv: Tastatur-IRQ setzt
   reboot_count, IRQ 0 startet nach 5 s neu. */
static void task_end(int t);
static void dmab_free(int t);
static void bc_flush_some(unsigned max);
static int blk_eject(int dev);
static int any_in_op(void);
static int pin_op(int p, int skip);
static int others_in_op(void);
static int in_op(int t);
static void locks_task_end(int t);
static void vol_unlock_cur(void);
#define VK_EA   NVOL                    /* Namenscache von EA DATA. SF   */
#define NVK     (NVOL + 1)
unsigned char vk_owner[NVK];            /* loop.c liest mit              */     /* Task + 1, 0 = frei            */
unsigned char dl_owner[NDRV + 2 + NXG], dl_depth[NDRV + 2 + NXG];   /* [NDRV+1+x]: Gruppe x,
                                           [NE_DL]: NE-Lader (neload.c) */
#define NE_DL   (NDRV + 1 + NXG)
unsigned char bkl_hold;          /* Kernelsperre nie abgeben      */
void vol_lock(int d);
static void drv_lock(int n);
static void drv_unlock(int n);
static void ctx_take(int t);
static void ctx_task_end(int t);
pg_t dmab_pg[NTASK];                   /* DMABUF je Task (Phase 6)      */
unsigned char dmab_np[NTASK];     /* ... Seiten (mit Kontext)       */
static unsigned ctx_pages(void);
static void fpu_task_end(int t);
int __far mod_mount(int drive);         /* modfs.c */
unsigned __far mod_tz(char __far *e, unsigned ds, unsigned bx, unsigned n);
unsigned __far aud_fapi(unsigned usel, unsigned fn, unsigned a, unsigned b);  /* audio.c */
unsigned __far cd_fapi(unsigned usel, int dev, unsigned fn, unsigned p);    /* audio.c */
void __far aud_task_end(int t);
int __far aud_inuse(void);
void __far aud_reset(void);
void __far aud_mixset(void);
void __far aud_mixboot(int drive);
extern int aud_drv;
static void schedule_next(void);
static void klock_enter(void);
void k_sti(void);
#pragma aux k_sti = "sti";

/* Programme mit SIG_SHUTDOWN-Handler duerfen aufraeumen (bis 5 s), danach
   werden alle uebrigen Programme regulaer beendet. Ein Programm, das den
   Benutzer fragen muss (EDIT: speichern?), ruft DosShutdownHold: seine
   Sitzung kommt nach vorn, und der Kernel wartet ohne Frist, bis es endet
   (ein zweites Strg+Alt+Entf startet trotzdem sofort neu). */
static void nap(void);                  /* einen Takt schlafen           */
static void end_programs(void)
{
    unsigned long until;
    int t, n, h;

    for (t = 0, n = 0; t < NTASK; t++)
        if (t != current && task[t].state != T_FREE && (task[t].sig_mask & SIG_SHUTDOWN)) {
            task[t].sig_pending |= SIG_SHUTDOWN;
            task[t].wake = 0;
            n++;
        }
    if (n) {
        vio_kputs(boot_session, "\xFE Programme werden beendet ...\n");
        until = get_ticks() + 500;
        while (n && get_ticks() < until) {
            task[current].wake = 0;
            schedule_next();                    /* die anderen laufen lassen */
            for (t = 0, n = 0, h = 0; t < NTASK; t++)
                if (t != current && task[t].state != T_FREE &&
                    (task[t].sig_mask & SIG_SHUTDOWN)) {
                    n++;
                    if (task[t].hold)
                        h = 1;
                }
            if (h)                              /* jemand fragt: warten  */
                until = get_ticks() + 500;
        }
    }
    /* die Sitzung, in der die Abschlussmeldung steht, bleibt stehen;
       Dateien schliessen nur mit der Kernelsperre (niemand darf mitten in
       einer Plattenoperation beendet werden) - sie bleibt bis zum Ende */
    for (;;) {                                  /* laufende Operationen */
        for (t = 0; t < NTASK; t++)             /* erst zu Ende kommen  */
            if (t != current && task[t].state != T_FREE && in_op(t))
                break;
        if (t == NTASK)
            break;
        nap();
    }
    klock_enter();
    bkl_hold++;                                 /* ab hier keiner mehr   */
    for (t = 0; t < NTASK; t++)
        if (t != current && task[t].state != T_FREE && task[t].session != boot_session)
            task_end(t);
}

/* Taskmanager: nicht beendbar sind der Aufrufer selbst, alle, auf die er
   (ueber seine Aufrufer) wartet, und die Shell der ersten Sitzung (nicht
   die Dienste aus RUN=, die auch dort ohne Aufrufer laufen: nocon) */
static int proc_prot(int t)
{
    int p;
    if (task[t].state == T_FREE)
        return 0;
    if (task[t].parent < 0 && task[t].session == boot_session && !task[t].v86 && !task[t].nocon)
        return 1;
    for (p = current; p >= 0; p = task[p].parent)
        if (p == t)
            return 1;
    return 0;
}

unsigned char apm_none;                 /* APM=OFF: SHUTDOWN schaltet nicht aus (apm.c) */

static void system_down(int restart)
{
    int k;
    reboot_count = 0;
    going_down = 1;
    /* der Neustart laeuft auf dem Stapel des Tasks, der gerade dran war -
       wartete der (Pipe, Semaphore, Kind), kaeme schedule_next in
       end_programs nie hierher zurueck; im Treiber wartete er mit CLI -
       ohne STI liefe die Uhr nicht, die Frist dort endete nie */
    if (current >= 0)
        task[current].state = T_READY;
    k_sti();
    vio_focus(boot_session);
    if (current >= 0)
        end_programs();
    vio_focus(boot_session);
    vio_kputs(boot_session, "\n\xFE Dateien werden geschlossen ...\n");
    for (k = 0; k < NFILE; k++)
        if (files[k].refs && files[k].kind == OF_FILE) {
            ifs_close(&files[k].f);
            files[k].refs = 0;
            files[k].owner = -1;
        }
    blk_flush();                                /* erst alle Daten      */
    ifs_shutdown();                             /* dann Platten "sauber" */
    blk_flush();
    outb(0x3F2, 0x0C);                          /* Diskettenmotor aus   */
    if (restart)
        reboot();
    if (!(apm_none & 1)) {
        if (!(apm_none & 2))
            acpi_off();                         /* ACPI S5, sonst zurueck */
        apm_off();                              /* kehrt nur bei Fehler zurueck */
    }
    vio_kputs(boot_session, "\n  Alle Dateien sind geschlossen.\n"
                            "  Der Rechner kann jetzt ausgeschaltet werden.\n"
                            "  (Strg+Alt+Entf startet neu.)\n");
    for (;;)
        idle_wait();
}

static void shutdown(void)
{
    system_down(1);
}

/* ---- eigene Kernelsegmente -------------------------------------------- */
/* Kernelsegment fuer ISA-DMA: darf keine 64-KB-Grenze ueberschreiten.
   Doppelt belegen, passendes Stueck behalten, Rest zurueck. */
unsigned kseg_dma(unsigned bytes, unsigned long *lin)
{
    unsigned i, n = PAGES(bytes);
    pg_t u, s;

    for (i = 0; i < NKSEG && gdt[KSEG_IDX(i)].access; i++)
        ;
    if (i == NKSEG || !(u = mem_alloc_low(2 * n)))      /* unter 16 MB   */
        return 0;
    s = u;
    if ((u >> 4) != ((u + n - 1) >> 4))
        s = ((u >> 4) + 1) << 4;        /* ab der naechsten 64-KB-Grenze */
    if (s > u)
        mem_free(u, (unsigned)(s - u));
    if (u + 2 * n > s + n)
        mem_free(s + n, (unsigned)(u + 2 * n - (s + n)));
    *lin = PG_LIN(s);
    set_desc(KSEG_IDX(i), *lin, bytes - 1, ACC_KDATA);
    return KSEG_IDX(i) * 8;
}

unsigned kseg_alloc(unsigned long bytes)
{
    unsigned i;
    pg_t u;

    if (bytes == 0 || bytes > 0x10000UL)
        return 0;
    bytes = (bytes + 1) & ~1UL;         /* zero_seg schreibt Worte       */
    for (i = 0; i < NKSEG && gdt[KSEG_IDX(i)].access; i++)
        ;
    if (i == NKSEG)
        return 0;
    u = mem_alloc(PAGES(bytes));
    if (!u)
        return 0;
    set_desc(KSEG_IDX(i), PG_LIN(u), (unsigned)(bytes - 1), ACC_KDATA);
    zero_seg(KSEG_IDX(i) * 8, (unsigned)((bytes + 1) >> 1));
    return KSEG_IDX(i) * 8;
}

/* Warmstart wie Strg+Alt+Entf unter MS-DOS: Kennung 1234h an 0040:0072,
   damit das BIOS den Speichertest ueberspringt, dann CPU-Reset */
void reboot(void)
{
    irq_off();
    /* Hier muss spaeter alles Ungeschriebene auf die Platte (FAT-Schreib-
       Cache, Platten-Cache per FLUSH CACHE / SYNCHRONIZE CACHE). Solange
       der Kernel nur liest, gibt es nichts zu leeren. */
    scratch_map(0, 0x4FF);
    *(unsigned short __far *)MK_FP(SCRATCH, 0x472) = 0x1234;
    outb(0x3F2, 0x0C);                          /* Diskettenmotor aus   */
    cpu_reset();
}

static void hex4(unsigned v, char *b)
{
    static const char h[] = "0123456789ABCDEF";
    b[0] = h[(v >> 12) & 15];
    b[1] = h[(v >> 8) & 15];
    b[2] = h[(v >> 4) & 15];
    b[3] = h[v & 15];
}


static void scopy(char *d, const char *s, int max)
{
    int i;
    for (i = 0; i < max - 1 && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* Kernelmeldung in die Sitzung eines Tasks */
static void tmsg(int t, const char *a, const char *b, const char *c)
{
    int s = task[t].session;
    vio_kputs(s, a);
    if (b) vio_kputs(s, b);
    if (c) vio_kputs(s, c);
}

/* ---- Segmente fuer Anwendungen ----------------------------------------- */
/* Speicher fuer Programme: reicht er nicht, zuerst geparkte DOS-Boxen
   (BOX_PARK, wie NTVDM offen gehalten - je ~750 KB) aufgeben; ihr
   Besitzer startet beim naechsten DOS-Programm eben eine neue */
unsigned char park_owner[NBOX];         /* je Box: Besitzer + 1 (boxld.c) */
static int unpark(void)
{
    unsigned short w[8];
    int i;
    for (i = 0; i < NBOX; i++)
        if (park_owner[i]) {
            park_owner[i] = 0;
            win_save(w);                /* task_end legt SCRATCH um: ohne
                                           Sichern kopierte load_image den
                                           Rest des Programms aus fremdem
                                           Speicher (#GP beim Start)     */
            task_end(i);
            win_restore(w);
            return 1;
        }
    return 0;
}

/* Speicher am Stueck; reicht er nicht: geparkte Boxen, Seiten der Boxen
   umziehen, Seiten der Programme und der Boxen auslagern */
static pg_t mem_getx(unsigned n, int low)
{
    pg_t u;
    unsigned k = 0;
    sa_soft(n);                         /* SWAPPINESS=                   */
    while ((u = low ? mem_alloc_low(n) : mem_alloc(n)) == 0 &&
           (unpark() || swap_make_run(n) ||
            (k++ < 16 && (sa_out(n + 16) || swap_out(n + 16)))))
        ;
    return u;
}
static pg_t mem_get(unsigned n) { return mem_getx(n, 0); }

int __far kf_ldt_grow(int p);                   /* shrseg.c */
pg_t __far kf_mem_get(unsigned n);
/* freier LDT-Eintrag (nicht einer der DLLs, neload.c) oder LDT_NONE;
   ist die LDT voll, waechst sie. Gesucht wird ab dem Merker TLDTLO (wie
   ldt_lo auf 5.x): Excel haelt ueber 200 Segmente, jede Anforderung lief
   alle durch. Freigeben senkt ihn; vergisst es eine Stelle, findet der
   zweite Durchgang den Eintrag vor dem Wachsen doch noch.
   Das oberste Achtel der Anfangsgroesse (448-511 bzw. 56-63) bleibt den
   gemeinsamen Segmenten der DLLs (sh_alloc, neload.c: nur unter 512 und
   in allen Tasks frei). PowerPoint belegt sonst alle 512, und DosLoadModule
   scheitert danach fuer jeden Task (Druckmodul: kein Drucker). Vergeben
   werden sie nur, wenn die LDT nicht mehr wachsen kann. */
#define LDT_NONE 0xFFFFu
void __far x_touch(int t, unsigned i);          /* w16proc.c              */
void __far x_end(int t);
static unsigned ldt_free(int t)
{
    unsigned idx = TLDTLO(t), n, top = nldt > 512 ? 512 : nldt;
    unsigned res = top - (top >> 3);
    if (idx < LDT_FIRST_FREE)
        idx = LDT_FIRST_FREE;
    for (;;) {
        for (n = LDTN(t); idx < n; idx++) {
            if (idx >= res && idx < top)
                idx = top;                      /* kann hinter n liegen  */
            if (idx < n && LDT(t, idx)->access == 0 && !NE_SH(idx)) {
                TLDTLO(t) = idx;
                return idx;
            }
        }
        if (TLDTLO(t) > LDT_FIRST_FREE) {
            idx = TLDTLO(t) = LDT_FIRST_FREE;
            continue;
        }
        if (kf_ldt_grow(PR(t))) {
            if (res == 0xFFFF)
                return LDT_NONE;
            idx = res;                          /* letzte Reserve        */
            res = 0xFFFF;
        }
    }
}

pg_t __far kf_mem_get(unsigned n) { return mem_get(n); }

/* wie mem_get, aber unter 16 MB (DMABUF + Kontext je Task): ohne
   Kontextablage muesste der Task die Kernelsperre ueber jeden Treiber-
   auftrag halten (Lock-Abbau Teil 1) */
static pg_t mem_get_low(unsigned n) { return mem_getx(n, 1); }

static unsigned seg_alloc(int t, unsigned size)          /* size 0 = 64 KB */
{
    unsigned idx, units;
    unsigned long lp;

    units = size ? PAGES(size) : 16;
    idx = ldt_free(t);
    if (idx == LDT_NONE)
        return FAPI_ERROR;                      /* LDT voll             */
    if ((lp = sa_new(units, 1)) == 0)           /* Seiten beim ersten   */
        return FAPI_ERROR;                      /* Zugriff, genullt     */
    sa_desc(LDT(t, idx), lp, size ? size - 1 : 0xFFFF, ACC_UDATA, 0);
    alloc_units += units;
    return USEL(idx);
}
unsigned __far kf_seg_alloc(int t, unsigned size);
unsigned __far kf_seg_alloc(int t, unsigned size) { return seg_alloc(t, size); }

/* LDT-Eintraege, die nur auf fremden Speicher zeigen (VioGetBuf: der
   Sitzungspuffer gehoert dem Kernel) - beim Freigeben kein mem_free.
   Merker: AVL-Bit des Deskriptors (D_ALIAS), frei fuer Software. */

/* Alias-Eintrag umbiegen (Grafik: Bildspeicher <-> Puffer) / entfernen.
   Laeuft nur im Kernel; beim Ruecksprung laedt die CPU DS/ES neu. */
void ldt_set(int t, unsigned sel, unsigned long base, unsigned limit)
{
    unsigned idx = sel >> 3;
    if (t < 0 || t >= NTASK || idx < LDT_FIRST_FREE || idx >= LDTN(t) ||
        !(LDT(t, idx)->rsv & D_ALIAS))
        return;
    put_desc(LDT(t, idx), base, limit, ACC_UDATA);
    LDT(t, idx)->rsv |= D_ALIAS;
}

void ldt_drop(int t, unsigned sel)
{
    unsigned idx = sel >> 3;
    if (t < 0 || t >= NTASK || idx < LDT_FIRST_FREE || idx >= LDTN(t) ||
        !(LDT(t, idx)->rsv & D_ALIAS))
        return;
    LDT(t, idx)->access = 0;
    LDT(t, idx)->rsv = 0;
    x_touch(t, idx);
    if (idx < TLDTLO(t))
        TLDTLO(t) = idx;
}

static unsigned seg_free(int t, unsigned sel)
{
    unsigned idx = sel >> 3, units;
    struct desc __far *d;

    if (!(sel & 4) || idx < LDT_FIRST_FREE || idx >= LDTN(t))
        return FAPI_ERROR;
    d = LDT(t, idx);
    if (d->access == 0)
        return FAPI_ERROR;
    if (idx < TLDTLO(t))
        TLDTLO(t) = idx;
    if (d->rsv & D_ALIAS) {
        unsigned long pg = desc_base(d) >> 12;
        d->rsv = 0;
        d->access = 0;
        shr_unref(pg);                          /* gemeinsames Segment?    */
        return 0;
    }
    if (sa_wend(d))                     /* Fenster (SEG_W32WIN)           */
        return 0;
    units = PAGES((unsigned long)d->limit + 1);
    if (sa_is(d) && (d->rsv & 0x8F))            /* Kachel eines grossen
                                                   Blocks: Grenze bis zum
                                                   Blockende, Platz 16 S. */
        units = 16;
    if (sa_is(d))                               /* Programmbereich       */
        sa_free(sa_lp(d));
    else
        mem_free(desc_base(d) >> 12, units);
    alloc_units -= units;
    d->access = 0;
    return 0;
}
unsigned __far kf_seg_free(int t, unsigned sel);
unsigned __far kf_seg_free(int t, unsigned sel) { return seg_free(t, sel); }
/* gemeinsame Segmente (shrseg.c): Alias-Eintrag im Task t; Speicher frei */
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit)
{
    unsigned idx = ldt_free(t);
    if (idx == LDT_NONE)
        return FAPI_ERROR;
    put_desc(LDT(t, idx), base, limit, ACC_UDATA);
    LDT(t, idx)->rsv |= D_ALIAS;
    return USEL(idx);
}
void __far kf_shr_memfree(pg_t pg, unsigned units)
{
    mem_free(pg, units);
    alloc_units -= units;
}

/* ---- Programmlader ----------------------------------------------------- */
static unsigned rd16(unsigned sel, unsigned off)
{
    unsigned char __far *p = MK_FP(sel, off);
    return p[0] | ((unsigned)p[1] << 8);
}

/* ---- Pfade ------------------------------------------------------------ */
static char up(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

/* Pfad eines Tasks (oder t < 0: Laufwerk A:, Stamm) -> Laufwerk und
   kanonischer Pfad "\A\B" bzw. "\". Laenge der Eingabe bis 260 Zeichen. */
/* Laufwerk fuer Kernel-Pfade ohne Task (CONFIG.SYS, PROTSHELL=) und
   erstes Laufwerk der Programme: A: oder die Startpartition */
int sys_drive = 0;

/* SUBST: Laufwerk X: zeigt auf ein Verzeichnis eines anderen Laufwerks.
   subst_drv[X] = Ziellaufwerk (-1 = keins), Pfad (kanonisch, "\\DOS")
   im Kernelsegment subst_sel, je IFS_PATHLEN Bytes. Programme sehen
   X:-Pfade (aktuelles Verzeichnis, QCurDir); die IFS-Treiber bekommen
   den umgesetzten Pfad auf dem Ziellaufwerk. */
signed char subst_drv[NDRIVE];          /* auch blkmnt.c */
unsigned subst_sel;                     /* DMESG-Ring (auch panic.c, procfs.c);
                                           0 = Kernel noch nicht so weit */
/* Pfade von SUBST (NDRIVE) und JOIN (NVOL) in einem eigenen Segment, erst
   beim ersten SUBST/JOIN (21.12.2026; vorher 14 KB fest im Segment des
   Protokolls, auch ohne SUBST) */
unsigned pt_sel;                        /* auch procfs.c                 */
#define join_sel pt_sel
static unsigned pt_get(void)
{
    if (!pt_sel)
        pt_sel = kseg_alloc((unsigned long)(NDRIVE + NVOL) * IFS_PATHLEN);
    return pt_sel;
}

/* Laufwerk + kanonischer Pfad auf das Ziel umsetzen; -1 = zu lang */
static int subst_map(int *d, char *path)
{
    static char tmp[IFS_PATHLEN];
    unsigned n = 0, k;
    char __far *pre;
    if (*d < 0 || *d >= NDRIVE || subst_drv[*d] < 0)
        return 0;
    pre = MK_FP(pt_sel, *d * IFS_PATHLEN);
    while (pre[n] && n < IFS_PATHLEN - 1)
        tmp[n] = pre[n], n++;
    if (path[1])                            /* nicht nur "\"           */
        for (k = 0; path[k]; k++) {
            if (n >= IFS_PATHLEN - 1)
                return -1;
            tmp[n++] = path[k];
        }
    if (!n)
        tmp[n++] = '\\';
    tmp[n] = 0;
    scopy(path, tmp, IFS_PATHLEN);
    *d = subst_drv[*d];
    return 0;
}

/* Laufwerksnummer fuer Abfragen (freier Platz, Bezeichnung) */
static unsigned subst_real(unsigned d)
{
    return d < NDRIVE && subst_drv[d] >= 0 ? (unsigned)subst_drv[d] : d;
}

/* JOIN (wie MS-DOS 3.1-5.0): Laufwerk X: haengt in einem leeren
   Verzeichnis eines anderen Laufwerks. join_drv[X] = Gastgeber (-1 =
   keins), Pfad (kanonisch gross, "\\CDROM") im Kernelsegment join_sel.
   Pfade unter dem Verzeichnis gehen an X:, X: selbst ist nicht mehr
   erreichbar. Gegenstueck zu subst_map, laeuft danach. */
signed char join_drv[NVOL];             /* auch procfs.c */
#define JOIN_OFF (NDRIVE * IFS_PATHLEN)        /* in pt_sel hinter SUBST */
/* Protokoll der Kernelmeldungen (DMESG): Ring im selben Segment hinter
   den Pfaden (kein eigener GDT-Platz), jede Zeile mit [h:mm:ss] */
/* Aktuelles Verzeichnis anderer Laufwerke (wie MS-DOS: CD A:\\X von C:
   aus) je Task, bis NDCWD Laufwerke; im Taskbereich (TD_DCWD, seit 6.5 -
   vorher im Segment von SUBST/JOIN, mit 96 Plaetzen ueber 64 KB). Satz: Laufwerk (0xFF frei) + Pfad wie task.cwd. */
#define NDCWD    4
#define DCWD_SZ  (1 + IFS_PATHLEN)
#if NDCWD * DCWD_SZ != TD_PATH - TD_DCWD
#error TD_DCWD passt nicht zu NDCWD/DCWD_SZ
#endif
static void fscopy(char __far *d, const char __far *s, unsigned max);
static char __far *dcwd(int t, int d, int create)
{
    char __far *p;
    char __far *fr = 0;
    unsigned i;
    t = PR(t);                              /* gehoert dem Prozess       */
    p = MK_FP(TD_SEL(t), TD_DCWD);
    if (!subst_sel)
        return 0;
    for (i = 0; i < NDCWD; i++, p += DCWD_SZ) {
        if ((unsigned char)p[0] == (unsigned char)d)
            return p + 1;
        if ((unsigned char)p[0] == 0xFF && !fr)
            fr = p;
    }
    if (!create)
        return 0;
    if (!fr) {                              /* voll: aeltesten ersetzen  */
        fr = MK_FP(TD_SEL(t), TD_DCWD);
        far_copy(TD_SEL(t), FP_OFF(fr), TD_SEL(t), FP_OFF(fr) + DCWD_SZ,
                 (NDCWD - 1) * DCWD_SZ);
        fr += (NDCWD - 1) * DCWD_SZ;
    }
    fr[0] = (char)d;
    fr[1] = 0;
    return fr + 1;
}

/* Verzeichnis p des laufenden Programms auf Laufwerk d merken. Der Stamm
   ist die Vorgabe und braucht keinen der wenigen Plaetze */
static void dcwd_put(int d, const char __far *p)
{
    char __far *oc = dcwd(current, d, p[0] != 0);
    if (!oc)
        return;
    if (p[0])
        fscopy(oc, p, IFS_PATHLEN);
    else
        oc[-1] = (char)0xFF;
}

static void dcwd_clear(int t)
{
    unsigned i;
    char __far *p = MK_FP(TD_SEL(PR(t)), TD_DCWD);
    if (subst_sel)
        for (i = 0; i < NDCWD; i++)
            p[i * DCWD_SZ] = (char)0xFF;
}

static void fscopy(char __far *d, const char __far *s, unsigned max)
{
    unsigned i;
    for (i = 0; s[i] && i + 1 < max; i++)
        d[i] = s[i];
    d[i] = 0;
}

unsigned char pre_on;               /* Z: = Vorlade-Laufwerk (CONFIG.SYS) */

static int join_hidden(unsigned d)
{
    return d < NDRIVE && join_drv[d] >= 0;
}

/* Pfad lag unter einem JOIN-Verzeichnis und zeigt jetzt auf X: ->
   Laenge des Verzeichnisses + 1, sonst 0 */
static int join_map(int *d, char *path)
{
    unsigned x, n, k;
    char __far *jp;
    if (!join_sel)
        return 0;
    for (x = 0; x < NVOL; x++) {
        if (join_drv[x] != *d)
            continue;
        jp = MK_FP(join_sel, JOIN_OFF + x * IFS_PATHLEN);
        for (n = 0; jp[n] && up(path[n]) == jp[n]; n++)
            ;
        if (jp[n] || (path[n] && path[n] != '\\'))
            continue;
        if (!path[n])
            path[0] = '\\', path[1] = 0;
        else
            for (k = 0; (path[k] = path[n + k]) != 0; k++)
                ;
        *d = (int)x;
        return n + 1;
    }
    return 0;
}

/* liegt das aktuelle Verzeichnis cwd (Laufwerk d) im JOIN-Verzeichnis
   von x oder darunter? */
static int join_under(int d, const char __far *cwd, unsigned x)
{
    unsigned n;
    char __far *jp = MK_FP(join_sel, JOIN_OFF + x * IFS_PATHLEN);
    if (join_drv[x] != d)
        return 0;
    for (n = 0; jp[n] && up(cwd[n]) == jp[n]; n++)
        ;
    return !jp[n] && (!cwd[n] || cwd[n] == '\\');
}

/* ifs_namepath ueber eine JOIN-Grenze hinweg: Teil bis zum Verzeichnis
   vom Gastgeber, Rest vom eingehaengten Laufwerk */
static char nj_tp[IFS_PATHLEN], nj_rb[IFS_PATHLEN];  /* Kontext (Phase 6) */
#define tp nj_tp
#define rb nj_rb
static int namepath_j(int d, const char *canon, char *out, int shortn)
{
    int rd = d;
    unsigned hl, k, n;
    scopy(tp, canon, IFS_PATHLEN);
    hl = join_map(&rd, tp);
    if (!hl)
        return ifs_namepath(d, canon, out, shortn);
    scopy(rb, canon, IFS_PATHLEN);
    rb[hl - 1] = 0;
    if (ifs_namepath(d, rb, out, shortn))
        return -1;
    if (tp[1]) {
        if (ifs_namepath(rd, tp, rb, shortn))
            return -1;
        for (n = 0; out[n]; n++)
            ;
        for (k = 0; rb[k] && n < IFS_PATHLEN - 1; k++)
            out[n++] = rb[k];
        out[n] = 0;
    }
    return 0;
}
#undef tp
#undef rb

static void set_orig(const char *p);
static int scmp_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static int resolve_v(int t, const char *in, int *drive, char *out);

static int resolve(int t, const char *in, int *drive, char *out)
{
    if (resolve_v(t, in, drive, out) || subst_map(drive, out))
        return -1;
    join_map(drive, out);
    if (t == current)
        vol_lock(*drive);               /* bis zum Ende des Aufrufs      */
    return 0;
}

/* wie resolve, aber ohne SUBST (Pfad aus Sicht des Programms) */
static int resolve_v(int t, const char *in, int *drive, char *out)
{
    const char *p = in, *q;
    int d, n, k;

    if (t >= 0)
        t = PR(t);                          /* Thread: Prozess           */
    d = t >= 0 ? task[t].drive : sys_drive;

    if (p[0] && p[1] == ':') {
        if (up(p[0]) < 'A' || up(p[0]) > 'Z')
            return -1;
        d = up(p[0]) - 'A';
        p += 2;
    }
    if (join_hidden(d))
        return -1;                          /* per JOIN eingehaengt     */
    n = 0;
    out[0] = 0;
    if (*p != '\\' && *p != '/' && t >= 0) {
        char __far *oc = 0;
        if (d == task[t].drive)
            fscopy(out, TCWD(t), IFS_PATHLEN);      /* kanonisch = gross */
        else if ((oc = dcwd(t, d, 0)) != 0)
            fscopy((char __far *)out, oc, IFS_PATHLEN);
        for (k = 0; out[k]; k++)
            out[k] = up(out[k]);
        while (out[n])
            n++;
    }
    while (*p) {
        while (*p == '\\' || *p == '/')
            p++;
        for (q = p; *q && *q != '\\' && *q != '/'; q++)
            ;
        k = (int)(q - p);
        if (k == 0)
            break;
        if (k == 1 && p[0] == '.') {
            /* bleibt */
        } else if (k == 2 && p[0] == '.' && p[1] == '.') {
            while (n > 0 && out[n - 1] != '\\')
                n--;
            if (n > 0)
                n--;                            /* den '\' davor auch   */
            out[n] = 0;
        } else {
            if (n + 1 + k >= IFS_PATHLEN)
                return -1;
            out[n++] = '\\';
            while (p < q)
                out[n++] = up(*p++);
            out[n] = 0;
        }
        p = q;
    }
    if (n == 0) {
        out[0] = '\\';
        out[1] = 0;
    }
    *drive = d;
    return 0;
}

/* Zeichenkette aus Ring 3 holen, hoechstens max - 1 Zeichen; -1 = Fehler */
/* PIT-Teiler fuer hz (37..32767): 1193182 / hz (DIV 32/16, ohne __U4D) */
unsigned pit_div(unsigned hz);
#pragma aux pit_div = "mov dx, 12h" "mov ax, 34DEh" "div bx" parm [bx] value [ax] modify [dx];

static int user_str(unsigned sel, unsigned off, char *buf, int max)
{
    unsigned lim;
    int i;
    if (!sel_readable(sel))
        return -1;
    lim = sel_limit(sel);
    for (i = 0; i < max; i++) {
        if (off + i > lim || off + i < off)
            return -1;
        buf[i] = *(char __far *)MK_FP(sel, off + i);
        if (!buf[i])
            return 0;
    }
    return -1;                                  /* zu lang              */
}

/* ---- Abbilder im FX-Format laden --------------------------------------- */
/* Datei lesen, Kopf pruefen, Segment anlegen und fuellen. SCRATCH2 zeigt
   danach auf das neue Segment. 0 = ok, sonst EXEC_ERR_*                  */
/* V2: Codesegment des geladenen Programms (ld_shared: von einem anderen
   Task uebernommen) */
static pg_t ld_cu;
static unsigned ld_cn, ld_shared;
static unsigned long ld_key, ld_fsize;

/* Schluessel fuer "dasselbe Programm": Laufwerk und kanonischer Pfad */
static unsigned long path_key(int drive, const char *p)
{
    unsigned long k = (unsigned long)drive + 1;
    while (*p)
        k = (k << 5) + k + (unsigned char)*p++;     /* k * 33 + c       */
    return k;
}

/* Summe ueber den Code im Lesepuffer: eine ersetzte Datei gleicher Groesse
   ist nicht mehr dasselbe Programm (sonst liefen die neuen Daten mit dem
   Code der noch laufenden alten Fassung) */
static unsigned long code_sum(unsigned sel, unsigned off, unsigned n);
#pragma aux code_sum = \
    "push ds" "mov ds,ax" "shr cx,1" "xor bx,bx" "xor dx,dx" "cld" \
    "l1: lodsw" "add bx,ax" "adc dx,bx" "loop l1" \
    "mov ax,bx" "pop ds" \
    __parm [__ax] [__si] [__cx] __value [__dx __ax] __modify [__bx __cx __si];

/* Datei ganz in einen Zwischenpuffer (*bu, *bn) lesen -> 0, EXEC_ERR_* */
static int img_read(struct ifs_file *f, pg_t *bu, unsigned *bn, unsigned *bl)
{
    pg_t tu;
    unsigned tn, fx, len;
    int err;

    if (f->size < 64)
        return EXEC_ERR_FORMAT;
    len = f->size > FX_LOADMAX ? FX_LOADMAX : (unsigned)f->size;
    if (f->size > FX_LOADMAX) {          /* groesser: nur FX mit Ressourcen */
        tu = mem_get(1);                /* (Symbole hinter FX_LOADMAX) -  */
        if (tu == 0)                    /* erst der Kopf, damit DOS- und  */
            return EXEC_ERR_NOMEM;      /* NE-Programme nicht umsonst     */
        scratch_map(PG_LIN(tu), MEM_PAGE - 1);      /* gelesen werden     */
        err = ifs_read(f, 0, SCRATCH, 0, 64) != 64 || rd16(SCRATCH, 0) != 0x5A4D ||
              rd16(SCRATCH, 0x3E) || (fx = rd16(SCRATCH, 0x3C)) > FX_LOADMAX - sizeof(struct fx_header) ||
              ifs_read(f, fx, SCRATCH, 0, sizeof(struct fx_header)) != sizeof(struct fx_header) ||
              rd16(SCRATCH, 0) != (FX_SIG0 | FX_SIG1 << 8) ||
              !(rd16(SCRATCH, 14) & FX_FLAG_RES);
        mem_free(tu, 1);
        if (err)
            return EXEC_ERR_FORMAT;
    }

    tn = UNITS(len);                            /* Zwischenpuffer       */
    tu = mem_get(tn);
    if (tu == 0)
        return EXEC_ERR_NOMEM;
    scratch_map(PG_LIN(tu), tn * MEM_PAGE - 1);
    if (ifs_read(f, 0, SCRATCH, 0, len) != (int)len) {
        mem_free(tu, tn);
        return EXEC_ERR_NOTFOUND;
    }
    *bu = tu;
    *bn = tn;
    *bl = len;
    return 0;
}

static int load_image(int drive, const char *path, struct fx_header *h,
                      pg_t *unit, unsigned *cnt, unsigned long *segsize)
{
    struct ifs_file f;
    unsigned long base, seg;
    pg_t tu, u;
    unsigned tn, n, fx, csz, lang, len;
    int err = 0, k;

    if (ifs_open(drive, path, &f))
        return EXEC_ERR_NOTFOUND;
    err = img_read(&f, &tu, &tn, &len);
    ifs_close(&f);                      /* Netzlaufwerk: Handle am Server; */
    if (err)                            /* nicht spaeter (kann schlafen)  */
        return err;
    scratch_map(PG_LIN(tu), tn * MEM_PAGE - 1);
    fx = rd16(SCRATCH, 0x3C);
    if (rd16(SCRATCH, 0) != 0x5A4D || fx > len - sizeof(*h)) {
        mem_free(tu, tn);
        return EXEC_ERR_FORMAT;
    }
    far_copy(KDATA, (unsigned)h, SCRATCH, fx, sizeof(*h));
    if (h->version != FX_VERSION2)
        h->code_size = 0;               /* V1: ein Segment               */
    csz = h->code_size;
    seg = (unsigned long)(h->image_size - csz) + h->bss_size + h->stack_size;
    if (h->sig[0] != FX_SIG0 || h->sig[1] != FX_SIG1 ||
        (h->version != FX_VERSION && h->version != FX_VERSION2) ||
        (unsigned long)h->image_off + h->image_size > len ||
        seg > 0x10000UL || h->image_size == 0 || csz > h->image_size ||
        (csz & 15) || h->entry > (csz ? csz : h->image_size) ||
        (h->version == FX_VERSION2 && csz == 0))
        err = EXEC_ERR_FORMAT;
    if (err) {
        mem_free(tu, tn);
        return err;
    }

    ld_cu = ld_cn = ld_shared = 0;
    lang = 0;                           /* Texte in der Sprache von LANG= */
    if (h->flags & FX_FLAG_RES)         /* einsetzen (nls.c)             */
        lang = nls_patch(h->res_off > len ? len : (unsigned)h->res_off, len,
                         h->image_off, h->image_size);
    n = UNITS(seg);
    if (!(h->flags & FX_FLAG_DRIVER)) { /* Programm: Seiten im Programm- */
        /* sa_new/sa_fill koennen schlafen (auslagern); derweil laedt oder
           beendet eine andere Sitzung Programme. Deshalb die Daten zuerst,
           der geteilte Code zuletzt (sonst gab ihn sein letzter Benutzer
           inzwischen frei), und die ld_*-Werte erst nach dem Schlafen */
        pg_t cu = 0;
        u = sa_new(n, 1);               /* bereich, BSS/Stapel beim      */
        if (u && sa_fill(u, 0, SCRATCH, h->image_off + csz, h->image_size - csz)) {
            sa_free(u);                 /* ersten Zugriff genullt        */
            u = 0;
        }
        if (u && csz) {                 /* V2: Code teilen/laden         */
            unsigned long key = path_key(drive, path) + lang +
                                code_sum(SCRATCH, h->image_off, csz);
            for (k = 0; k < NTASK; k++)
                if (task[k].state != T_FREE && task[k].code_unit &&
                    TCKEY(k) == key && TCFSIZE(k) == f.size)
                    break;
            if (k < NTASK)
                cu = task[k].code_unit;
            else if ((cu = sa_new(UNITS(csz), 0)) == 0 ||
                     sa_fill(cu, 0, SCRATCH, h->image_off, csz)) {
                if (cu)
                    sa_free(cu);
                sa_free(u);
                u = 0;
            }
            ld_cu = cu;
            ld_cn = UNITS(csz);
            ld_shared = k < NTASK;
            ld_key = key;
            ld_fsize = f.size;
        }
        mem_free(tu, tn);
        if (u == 0)
            return EXEC_ERR_NOMEM;
        *unit = u;
        *cnt = n;
        *segsize = seg;
        return 0;
    }
    u = mem_alloc_low(n);               /* Treiber unter 16 MB: ISA-     */
    if (!u)                             /* Busmaster (AHA-154x) holen    */
        u = mem_get(n);                 /* Mailboxen/CCBs aus ihrem DS   */
    if (u == 0) {
        mem_free(tu, tn);
        return EXEC_ERR_NOMEM;
    }
    base = PG_LIN(u);
    /* Fenster ueber alle belegten Seiten (hoechstens 16: 16 * 4096 - 1
       ergibt in 16 Bit genau FFFFh), nicht nur bis seg - 1: zero_seg
       schreibt ganze Seiten, die CPU prueft die Grenze */
    scratch2_map(base, n * MEM_PAGE - 1);
    zero_seg(SCRATCH2, n * (MEM_PAGE / 2));     /* BSS und Stack = 0    */
    if (h->flags & FX_FLAG_GAP) {       /* Treiber: BSS-Luecke bei entry */
        far_copy(SCRATCH2, 0, SCRATCH, h->image_off, h->entry);
        far_copy(SCRATCH2, h->entry + h->bss_size, SCRATCH, h->image_off + h->entry,
                 h->image_size - h->entry);
    } else                              /* V2: Daten hinter dem Code     */
        far_copy(SCRATCH2, 0, SCRATCH, h->image_off + csz, h->image_size - csz);
    if (csz && (ld_cu = drv_cload(h->image_off, csz)) == 0) {
        mem_free(u, n);                 /* V2 (IFS-Module): Code in eigene */
        u = 0;                          /* Seiten, SCRATCH2 zeigt darauf  */
    }
    mem_free(tu, tn);
    if (!u)
        return EXEC_ERR_NOMEM;
    *unit = u;
    *cnt = n;
    *segsize = seg;
    return 0;
}

/* TSS eines neuen Tasks: Ring-0-Stack, Seitenverzeichnis, keine I/O-
   Bitmap (iomap hinter der Grenze: jeder Portzugriff aus Ring 3/V86 ist
   #GP) */
static void tss_init(int t, unsigned long cr3)
{
    struct tss386 __far *ts = TSS(t);
    unsigned short __far *w;
    for (w = (unsigned short __far *)ts; w < (unsigned short __far *)(ts + 1); w++)
        *w = 0;
    ts->ss0   = KDATA;
    ts->esp0  = kstk_off + KSTACK * 2;  /* Fenster (task_jump legt es um) */
    ts->cr3   = cr3;
    ts->iomap = (unsigned short)(FP_OFF(ts->iob) - FP_OFF(ts));
    for (w = (unsigned short __far *)ts->irb; w < (unsigned short __far *)(ts + 1); w++)
        *w = 0xFFFF;                    /* alle Ports gesperrt (#GP), jedes
                                           INT n faengt der Monitor (VME) */
}

/* DOS-Box anlegen (Programm, Startabbild, eigener Box-Kern, DOSBOX.INI,
   Codepage der Box) steht in boxld.c (KTEXT6, nur bei Bedarf im Speicher:
   vor dem ersten Aufruf k3_load, docs/BOXCODE-BEDARF.md); die Daten hier */
unsigned box_kb = BOX_KB;               /* RMSIZE=: Speicher je Box (KB) */
unsigned char lcm_psp[256];             /* Kontext (load_com)            */
struct ifs_file box_img[NBOX];          /* Startabbild je Box            */
unsigned char box_sec[512];             /* Sektorpuffer fuer v86.c       */
extern unsigned char ems_nf[];
char box_prog[13];                      /* load_dos: "NAME.EXT", sonst "" */
char ini_img[13];                       /* DOS_IMAGE= (in \DOS\MDOS), sonst "" */
unsigned box_rm[NBOX], ini_kb;          /* RMSIZE= je Box, zuletzt gelesen (boxld.c) */
char box_iname[NBOX][13];              /* Abbild je Box (box_reuse, v86.c) */
int __far load_dos(int t, int drive, const char *path);
int __far load_mdos(int t);
int __far load_img(int t, int drive, const char *path);
void __far dos_line(int drive, const char *path, const char __far *ua, char __far *a);
int __far box_same(int y, const char *name);
unsigned __far box_cp(unsigned c, unsigned cp);
void __far kf_tss_init(int t, unsigned long cr3) { tss_init(t, cr3); }
void __far kf_task_end(int t) { task_end(t); }

unsigned char dos_session;              /* DS_* (CONFIG.SYS, kern.h)      */
struct ifs_file dk_f;                   /* prog_kind (progkind.c), Kontext */
unsigned char dk_hb[64];

/* Puffer der Lader in boxld.c, Kontext je Task (kern_ctx) */
char dl_sp[IFS_PATHLEN + 2];            /* dos_line                       */
char lm_p[32];                          /* load_mdos                      */
char ld_a[FAPI_ARGLEN], ld_keep[FAPI_ARGLEN];   /* load_dos               */
static int scmp_k(const char *a, const char *b);


/* ---- Programmarten (docs/KERNEL.md) ------------------------------------
   Lader je Art: Programm in Task t laden, 0 = ok, sonst EXEC_ERR_* */

/* NE (Win16, OS/2 1.x): neload.c */
static int start_ne(int t, int drive, const char *path)
{
    struct ne_start st;
    struct tss386 __far *ts;
    int err = ne_load(t, drive, path, &st);
    if (err)
        return err;
    task[t].lfn = st.lfn;
    task[t].img_unit = task[t].code_unit = 0;
    ts = TSS(t);
    tss_init(t, paging_cr3());
    ts->cs = st.cs;
    ts->eip = st.ip;
    ts->ss = st.ss;
    ts->esp = st.sp;
    ts->ds = ts->es = st.ds;
    ts->ldt = LDT_SEL(t);
    ts->eflags = 0x0202;
    return 0;
}

/* DOS-Programm: Box mit dem eingestellten Kern (boxld.c) */
static int start_dos(int t, int drive, const char *path)
{
    int err = k3_load();
    return err ? err : load_dos(t, drive, path);
}

/* Startabbild: Box mit diesem Abbild; FREEDOS.IMG steht fuer COMMAND */
static int start_img(int t, int drive, const char *path)
{
    int err = k3_load();                        /* Box-Code holen         */
    if (err)
        return err;
    if (drive == sys_drive && !scmp_k(path, "\\DOS\\MDOS\\FREEDOS.IMG")) {
        scopy(box_prog, "COMMAND.COM", sizeof(box_prog));  /* CMD, DOSBOX.CMD */
        return load_mdos(t);
    }
    box_iname[t][0] = 0;
    return load_img(t, drive, path);
}

/* FX, das eigene Format */
static int start_fx(int t, int drive, const char *path)
{
    struct fx_header h;
    struct tss386 __far *ts;
    unsigned long seg;
    pg_t u;
    unsigned n;
    int err;

    err = load_image(drive, path, &h, &u, &n, &seg);
    if (err)
        return err;
    if (h.flags & FX_FLAG_DRIVER) {
        mem_free(u, n);
        if (ld_cu)                              /* FX 2: Code             */
            mem_free(ld_cu, UNITS(h.code_size));
        return EXEC_ERR_FORMAT;                 /* Treiber, kein Programm */
    }
    task[t].lfn = (h.flags & FX_FLAG_LONGNAMES) != 0;
    fx_setpath(t, drive, path);                 /* DosGetModName(0)       */
    task[t].img_unit = u;
    task[t].img_cnt  = n;
    image_units     += n;
    task[t].code_unit = ld_cu;
    task[t].code_cnt  = ld_cn;
    TCKEY(t)  = ld_key;
    TCFSIZE(t) = ld_fsize;
    if (ld_cu && !ld_shared)
        image_units += ld_cn;
    for (n = LDTN(t); n--; ) {
        LDT(t, n)->access = 0;
        LDT(t, n)->rsv = 0;
    }
    TLDTLO(t) = 0;
    sa_desc(LDT(t, 0), ld_cu ? ld_cu : u,       /* Programmbereich       */
            (ld_cu ? h.code_size : h.image_size) - 1, ACC_UCODE, 0);
    sa_desc(LDT(t, 1), u, (unsigned)(seg - 1), ACC_UDATA, 0);

    ts = TSS(t);
    tss_init(t, paging_cr3());
    ts->cs    = UCODE;
    ts->eip   = h.entry;
    ts->ss    = UDATA;
    ts->esp   = (unsigned short)seg;    /* 64 KB -> 0, Stack wickelt korrekt */
    ts->ds    = UDATA;
    ts->es    = UDATA;
    ts->ldt   = LDT_SEL(t);
    ts->eflags = 0x0202;        /* IF=1, IOPL=0: kein I/O in Ring 3     */
    return 0;
}

/* FAPI32 (ELF): der Wirt laedt es selbst (docs/FAPI32S.md) */
static int start_wirt(int t, int drive, const char *path, const char *wirt)
{
    int err = start_fx(t, sys_drive, wirt);
    if (!err)
        fx_setpath(t, drive, path);             /* der Wirt fragt danach  */
    return err;
}
static int start_elf(int t, int drive, const char *path)
{
    return start_wirt(t, drive, path, "\\DOS\\SYSTEM\\FAPI32S.EXE");
}
static int start_elfw(int t, int drive, const char *path)       /* mit Fenstern */
{
    return start_wirt(t, drive, path, "\\DOS\\SYSTEM\\FAPI32W.EXE");
}

static const struct prog_art {
    unsigned char box;                  /* braucht einen Box-Platz        */
    int (*load)(int t, int drive, const char *path);
} prog_art[] = {                        /* Reihenfolge PK_* (kern.h)      */
    { 0, start_fx }, { 0, start_ne }, { 1, start_dos }, { 1, start_img },
    { 0, start_elf }, { 0, start_elfw }
};

/* Befehlszeile "PFAD\PROG ARGS" -> Pfad (mit .EXE, falls ohne Endung),
   Anzeigename und Argumente */
static int split_cmd(const char *cmd, char *path, char *name, char __far *args)
{
    int i = 0, last = 0, dot = 0, q = 0;
    char c;

    while (*cmd == ' ')
        cmd++;
    while (*cmd && (q || *cmd != ' ')) {
        if (i >= IFS_PATHLEN - 5)
            return -1;
        c = *cmd++;
        if (c == '"') {                 /* "C:\X Y\PROG.EXE" ARGS       */
            q ^= 1;
            continue;
        }
        if (c == '\\' || c == '/' || c == ':') {
            last = i + 1;
            dot = 0;
        } else if (c == '.') {
            dot = 1;
        }
        path[i++] = c;
    }
    if (!dot) {
        path[i++] = '.'; path[i++] = 'E'; path[i++] = 'X'; path[i++] = 'E';
    }
    path[i] = 0;
    for (i = 0; i < 12 && path[last + i]; i++)
        name[i] = up(path[last + i]);
    name[i] = 0;
    while (*cmd == ' ')
        cmd++;
    fscopy(args, cmd, FAPI_ARGLEN);
    return 0;
}

/* DOSSTART=SESSION (CONFIG.SYS): DOS-Programme wie bei OS/2 in einer
   eigenen Sitzung statt wie NT in der des Aufrufers */
static unsigned box_ctry;               /* COUNTRY= fuer die DOS-Box (0 = 049) */


/* ---- Codepages (CODEPAGE=, CHCP) ----------------------------------------
   Wie OS/2: CODEPAGE=850,437 bereitet bis zu NCP Codepages vor, die erste
   gilt ab dem Start. Seit 6.6 je Sitzung (cp_ses, Index + 1, 0 = 437):
   FAPI_CODEPAGE (CHCP) schaltet die Sitzung des Aufrufers um, neue
   Sitzungen erben sie; Zeichensatz und Tasten folgen der Sitzung vorn
   (cp_hw, vio_focus), Dateinamen der Sitzung des laufenden Tasks
   (fat.c cp_tab, DH_CPTAB). Je
   Codepage \DOS\SYSTEM\CPnnn.FNT (tools/mkcp.py aus den CPI-Dateien von
   FreeDOS): 8x16, 8x8, Unicode 80h-FFh, zusammen in einem Kernelsegment.
   437 ist der Zeichensatz im ROM und die Tabelle in fat.c. */
#define NCP      4
#define CP_SZ    6400
#define CP_UNI   6144
unsigned short __far *cp_ktab;          /* Tabelle der Sitzung vorn, 0 = CP437 (Tasten) */
unsigned long cp_fontlin;               /* Zeichensatz vorn, 0 = ROM (vio.c) */
unsigned cp_sel;                        /* Zeichensaetze + Tabellen (fat.c)  */
unsigned char cp_ses[NSES];             /* je Sitzung: Index + 1, 0 = 437    */
unsigned char cp_defi, cp_hwi;          /* Vorgabe; was die Karte gerade hat */
static unsigned cp_list[NCP];
static unsigned char cp_n;

/* Codepage -> Index + 1 (0 = 437), 0xFF = nicht vorbereitet */
static unsigned cp_idx(unsigned cp)
{
    unsigned i;
    if (cp == 437)
        return 0;
    for (i = 0; i < cp_n && cp_list[i] != cp; i++)
        ;
    return i == cp_n || !cp_sel ? 0xFF : i + 1;
}

static unsigned cp_num(unsigned i)
{
    return i ? cp_list[i - 1] : 437;
}

/* Karte und Tasten auf die Codepage i (Index + 1) stellen (vio_focus) */
void __far cp_hw(unsigned i)
{
    cp_hwi = (unsigned char)i;
    cp_ktab = i ? MK_FP(cp_sel, (i - 1) * CP_SZ + CP_UNI) : 0;
    cp_fontlin = i ? desc_base(&gdt[cp_sel >> 3]) + (i - 1) * CP_SZ : 0;
    kbd_derive();                       /* Tasten liefern die neue Codepage */
}

/* Codepage der Sitzung s setzen; steht sie vorn, gleich auf die Karte */
static int cp_set(int s, unsigned cp)
{
    unsigned i = cp_idx(cp);
    if (i == 0xFF || s < 0 || s >= NSES)
        return -1;
    cp_ses[s] = (unsigned char)i;
    if (s == vio_front() && i != cp_hwi) {   /* (im Fenster: VW_FONT) */
        cp_hw(i);
        vio_refont();
    }
    return 0;
}

/* nach CONFIG.SYS (Startlaufwerk eingehaengt): Zeichensaetze laden */
unsigned char dos_high, dos_umb;        /* DOS=HIGH,UMB: HMA/UMBs der Boxen */
unsigned char ems_none;                 /* EMS_FRAME_LOCATION=: 1 = NONE, ab C8h feste
                                           Lage (Seite), 2 = unbrauchbar (boxumb.c) */
static char dc_p[IFS_PATHLEN], dc_nm[13], dc_ar[FAPI_ARGLEN], dc_cn[IFS_PATHLEN];
static int  dc_d;
static int dos_cmd(const char *cmd)
{
    dc_cn[0] = 0;
    return !split_cmd(cmd, dc_p, dc_nm, dc_ar) && !resolve(current, dc_p, &dc_d, dc_cn) &&
           prog_kind(dc_d, dc_cn) == PK_DOS;
}

/* Box je Sitzung offen halten (wie NTVDM): nach dem Programm parkt
   BOXSHELL (BOX_PARK), der Aufrufer ist ihr Besitzer (park_owner = Task
   + 1). Startet er wieder ein DOS-Programm, bekommt die geparkte Box die
   neue Befehlszeile, sein Laufwerk/Verzeichnis und laeuft weiter - ohne
   neuen FreeDOS-Start. Endet der Besitzer, endet die Box mit. */
static int scmp_k(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a - *b;
}
static void dcwd_copy(int t, int from);
static void std_set(int t, int from);
static void nocon_std(int t);
static int of_alloc(void);
unsigned __far of_dup(int k);              /* shrseg.c */
void __far of_sync(int k);
int __far kf_of_alloc(void);
int __far hnd_got(int t, unsigned k);      /* Vererbung der Handles */
void __far hnd_mark(unsigned k, int on);
void __far hnd_drop(unsigned k);
void __far hnd_inherit(int t, int from);
void __far hnd_end(int t);
static int box_reuse(const char *cmd, int s)
{
    int y, d;
    for (y = 0; y < NBOX; y++)
        if (park_owner[y] == current + 1 && task[y].state == T_WAIT)
            break;
    if (y == NBOX)
        return -1;
    d = dos_cmd(cmd);
    if (!d && !(dc_d == sys_drive && !scmp_k(dc_cn, "\\DOS\\MDOS\\FREEDOS.IMG")))
        return -1;
    if (!box_same(y, d ? dc_cn : "COMMAND.COM"))
        return -1;                      /* anderes DOS: neue Box         */
    if (park_owner[y] != current + 1)
        return -1;                      /* derweil aufgegeben (unpark)   */
    park_owner[y] = 0;
    if (d)
        dos_line(dc_d, dc_cn, dc_ar, TARGS(y));
    else
        fscopy(TARGS(y), dc_ar, FAPI_ARGLEN);       /* COMMAND: interaktiv */
    scopy(task[y].name, d ? dc_nm : "COMMAND.COM", sizeof(task[y].name));
    task[y].drive = task[PR(current)].drive;
    fscopy(TCWD(y), TCWD(current), IFS_PATHLEN);
    dcwd_copy(y, current);
    std_set(y, current);                /* Umleitung des Aufrufers       */
    far_copy(TD_SEL(y), TD_ENV, TD_SEL(PR(current)), TD_ENV, FAPI_ENVSIZE);  /* BOXINI= */
    task[y].nocon = task[current].nocon;
    if (task[y].nocon)
        nocon_std(y);
    task[y].parent = current;
    task[y].session = s;
    v86_start(y, task[current].bg || task[y].nocon ? -1 : s);   /* Pipe: ohne */
    task[y].state = T_READY;
    return y;
}

/* ---- Umgebung ----------------------------------------------------------
   Je Task FAPI_ENVSIZE Bytes "NAME=WERT\0...\0\0" in einem gemeinsamen
   Kernelsegment, dahinter die Systemumgebung (t < 0): COMSPEC und SET= aus
   CONFIG.SYS. Ein neues Programm erbt die Umgebung seines Aufrufers. */
unsigned env_sel;
/* ENVP: kern.h; env_find, env_set: env.c (KTEXT4) */

/* DMABUF + Kontext je Platz (Phase 6), auch fuer Threads. -> 1: mit
   Auslagerungsdatei, aber ohne Platz fuer den Kontext. So darf der Task
   nicht laufen: ohne Kontext gibt er die Kernelsperre beim Warten auf den
   Riegel der Auslagerung (swap_excl) nicht ab, dessen Inhaber wartet aber
   auf sie - das System stand (vier Boxen mit 2 MB, 6.9) */
extern unsigned sw_sel;
static int dmab_new(int t)
{
    dmab_np[t] = ctx_pages();
    dmab_pg[t] = mem_get_low(dmab_np[t]);
    if (!dmab_pg[t])                            /* ohne Kontext: nur DMABUF */
        dmab_pg[t] = mem_alloc_low(dmab_np[t] = 1);
    else {                                      /* eigener FAT-Cache: leer */
        set_desc(CTXWIN_IDX, PG_LIN(dmab_pg[t]) + DMABUF_SIZE + 1024, 15, ACC_KDATA);
        zero_seg(CTXWIN, 8);
        ((int __far *)MK_FP(CTXWIN, 0))[0] = -1;
        return 0;
    }
    if (!sw_sel)
        return 0;
    dmab_free(t);
    return 1;
}

/* neuen Task anlegen und laden. Laufwerk und Verzeichnis erbt er von
   'from' (oder A:\ bei from < 0). -> Tasknummer oder -(EXEC_ERR_*)    */
static void of_ref(int k);
static void of_release(int k);

static void dcwd_copy(int t, int from)
{
    if (subst_sel)
        far_copy(TD_SEL(t), TD_DCWD, TD_SEL(PR(from)), TD_DCWD, NDCWD * DCWD_SZ);
}

static char tc_path[IFS_PATHLEN], tc_canon[IFS_PATHLEN];  /* Kontext */
#define path tc_path
#define canon tc_canon
static unsigned char exec_nocon;        /* naechster task_create: DETACH  */
static unsigned exec_env, exec_envsel;  /* ... EXEC_ENV: Umgebungsblock   */

/* Losgeloester Task: Eingabe von der Konsole wird NUL (wie "< NUL") */
static void nocon_std(int t)
{
    int k;
    if (files[task[t].std[0]].kind != OF_CON || (k = of_alloc()) < 0)
        return;
    files[k].kind = OF_NUL;
    files[k].owner = -1;
    of_release(task[t].std[0]);
    task[t].std[0] = (unsigned char)k;
}

/* Hoechster je vergebener Platz + 1: die Schleifen des Schedulers laufen
   nur bis dorthin statt ueber alle NTASK (96) - jeder Taskwechsel ging
   sonst dreimal durch die ganze Tabelle (GUI mit Kunden auf dem 386) */
int task_top;
static unsigned char kill_any;          /* ein vertagtes Beenden steht an */

/* freier Taskplatz in [von, bis) oder -1. Der Platz bleibt T_FREE, bis das
   Programm geladen ist, und das Laden schlaeft (Platte, Laufwerkssperre):
   'hold' merkt so lange, wer ihn vergeben bekam - sonst bekaemen zwei
   gleichzeitige Starts denselben Platz, ein Programm ginge verloren und
   sein Aufrufer wartete ewig. Frei mit task[t].hold = 0; stirbt der
   Aufrufer vorher, raeumt task_end auf. */
#define SLOT_MARK ((unsigned char)(current + 2))    /* 0/1: hold selbst  */
static int free_slot(int von, int bis)
{
    int t;
    for (t = von; t < bis; t++)
        if (task[t].state == T_FREE && task[t].hold <= 1) {
            task[t].hold = SLOT_MARK;
            if (t >= task_top)
                task_top = t + 1;
            return t;
        }
    return -1;
}

/* Speicher eines Taskplatzes beim ersten Gebrauch (6.5 Stufe 5): Kernel-
   stapel und Taskbereich (TSS, LDT, Befehlszeile, Umgebung ... kern.h
   TD_*). Beides bleibt beim Platz - ein endender Task laeuft noch auf
   seinem Stapel. 0 = ok */
static int slot_mem(int t)
{
    if (!kstk_pg[t]) {                          /* Kernelstapel             */
        if (!(kstk_pg[t] = mem_get(1)))
            return 1;
        scratch_map(PG_LIN(kstk_pg[t]), 4095);
        zero_seg(SCRATCH, 2048);                /* (procfs: Fuellstand)   */
    }
    if (!td_pg[t]) {                            /* Taskbereich              */
        if (!(td_pg[t] = mem_get(td_np)))
            return 1;
        set_desc(TD_IDX(t), PG_LIN(td_pg[t]), (td_np << 12) - 1, ACC_KDATA);
        zero_seg(TD_SEL(t), td_np << 11);
        *(unsigned __far *)MK_FP(TD_SEL(t), TD_MISC + 44) = nldt; /* LDTN */
        set_desc(TSS_IDX(t), PG_LIN(td_pg[t]) + TD_TSS, sizeof(struct tss386) - 1, ACC_TSS);
        set_desc(LDT_IDX(t), PG_LIN(td_pg[t]) + TD_LDT, NLDT * 8 - 1, ACC_LDT);
        *(unsigned char __far *)MK_FP(TD_SEL(t), TD_NE) = 0xFF;  /* neexe.drive */
    }
    return 0;
}

static int task_create(const char *cmd, int session, int parent, int from)
{
    int t, err, d, b;
    unsigned n;
    unsigned char nc = exec_nocon;              /* vor dem Laden: dabei   */
    unsigned eo = exec_env, ev = exec_envsel;   /* EXEC_ENV               */

    exec_envsel = 0;
    exec_nocon = 0;                             /* starten auch andere    */
    /* 6.5 (Stufe 5): Boxen nur in den Plaetzen 0..NBOX-1 (Tabellen in
       v86.c usw.), andere Programme zuerst dahinter */
    t = free_slot(NBOX, ntask);
    if (t < 0 && (t = free_slot(0, NBOX)) < 0)
        return -EXEC_ERR_NOSLOT;
    if (slot_mem(t)) {
        err = EXEC_ERR_NOMEM;
        goto fail;
    }
    task[t].proc = (unsigned char)t;            /* eigener Prozess        */
    if (ev && env_user(TD_SEL(t), ev, eo)) {    /* gleich holen: das Laden */
        err = EXEC_ERR_ENV;                     /* schlaeft                */
        goto fail;
    }
    if (split_cmd(cmd, path, task[t].name, TARGS(t)) ||
        resolve(from, path, &d, canon)) {
        err = EXEC_ERR_NOTFOUND;
        goto fail;
    }
    n = prog_kind(d, canon);
again:
    if (prog_art[n & PK_ART].box && !ISBOX(t)) {
        if ((b = free_slot(0, NBOX)) < 0) {     /* alle Box-Plaetze belegt */
            err = EXEC_ERR_NOSLOT;
            goto fail;
        }
        far_copy(KDATA, (unsigned)task[b].name, KDATA, (unsigned)task[t].name,
                 sizeof(task[t].name));
        if (!(err = slot_mem(b) ? EXEC_ERR_NOMEM : 0)) {
            fscopy(TARGS(b), TARGS(t), FAPI_ARGLEN);
            far_copy(TD_SEL(b), TD_ENV, TD_SEL(t), TD_ENV, FAPI_ENVSIZE);
        }
        task[t].hold = 0;
        t = b;
        if (err)
            goto fail;
    }
    task[t].v86 = 0;
    err = dmab_new(t) ? EXEC_ERR_NOMEM :        /* vor dem Laden: danach  */
          prog_art[n & PK_ART].load(t, d, canon);       /* fehlt der Platz */
    if (err)
        dmab_free(t);
    if (err == EXEC_ERR_DLL && (n & PK_BOUND)) {
        n = PK_DOS;                             /* gebunden, Import fehlt: */
        goto again;                             /* DOS-Teil in einer Box   */
    }
    if (err) {
fail:
        task[t].hold = 0;                       /* Platz wieder frei      */
        return -err;
    }
    task[t].drive = from >= 0 ? task[PR(from)].drive : (unsigned char)sys_drive;
    if (!ev)
        far_copy(TD_SEL(t), TD_ENV, FP_SEG(ENVP(from)), FP_OFF(ENVP(from)), FAPI_ENVSIZE);
    if (from >= 0) {
        fscopy(TCWD(t), TCWD(from), IFS_PATHLEN);
        dcwd_copy(t, from);
    } else {
        TCWD(t)[0] = 0;
        dcwd_clear(t);
    }
    task[t].session = session;
    task[t].parent  = parent;
    task[t].prty    = PRTYC_REGULAR << 5;       /* normal, Stufe 0 (erst hier:
                                                   Boxen wechseln oben den Platz) */
    task[t].wake    = 0;
    task[t].cpu     = 0;
    TBORN(t)    = get_ticks();
    if (kst_sel)                        /* PROCFS: STAT                  */
        pf_born(t);
    task[t].sig_tramp = task[t].sig_mask = 0;
    task[t].sig_pending = task[t].in_sig = 0;
    task[t].bg = task[t].susp = 0;              /* (susp: beendeter Thread) */
    task[t].nocon = nc ||                       /* DETACH, auch die Kinder */
        (from >= 0 && task[from].nocon && task[from].session == session);
    RCAB(t) = 0;
    CRCAB(t) = 0;
    task[t].want_lock = 0;
    std_set(t, from >= 0 && task[from].nocon && task[from].session != session ?
               -1 : from);                      /* Standard-Handles erben; neue
                                                   Sitzung eines losgeloesten
                                                   Aufrufers (CONHOST): Konsole */
    hnd_inherit(t, from >= 0 && task[from].session == session ? from : -1);
    if (task[t].nocon)
        nocon_std(t);
    if (task[t].v86)                            /* Vollbild, B800 = Puffer;  */
        v86_start(t, task[t].nocon || (from >= 0 && task[from].bg && task[from].session == session) ? -1 : session);
    task[t].hold    = 0;
    task[t].state   = T_READY;
    return t;
}
#undef path
#undef canon

/* ---- Task-Ende --------------------------------------------------------- */
/* Thread (6.5 Stufe 6): nur was zum Platz gehoert - LDT, Speicher, Dateien
   usw. bleiben beim Prozess */
static void thread_end(int t)
{
    int i;
    fpu_task_end(t);
    dmab_free(t);
    locks_task_end(t);
    ufs_task_end(t);
    sem_task_end(t);
    np_task_end(t);
    for (i = 0; i < NTASK; i++)
        if (task[i].state == T_FREE) {
            if (task[i].hold == (unsigned char)(t + 2))
                task[i].hold = 0;               /* mitten im EXEC beendet */
        } else if (task[i].parent == t)
            task[i].parent = -1;
    task[t].state = T_FREE;
    vio_task_end(task[t].session, t);
    task[t].proc = (unsigned char)t;
}

int __far kf_dying(int t);              /* k2misc.c                      */
static void task_end(int t)
{
    unsigned idx;
    int p = task[t].parent, s = task[t].session, i;

    if (ISTHR(t)) {
        thread_end(t);
        return;
    }
    if (kf_dying(t))                        /* wird schon abgebaut       */
        return;
    for (i = 0; i < NTASK; i++)             /* Prozess: erst seine Threads */
        if (i != t && task[i].state != T_FREE && task[i].proc == (unsigned char)t)
            thread_end(i);
    if (ISBOX(t))
        park_owner[t] = 0;
    for (i = 0; i < NBOX; i++)              /* geparkte Box des Besitzers */
        if (park_owner[i] == t + 1) {
            park_owner[i] = 0;
            task_end(i);
        }
    x_end(t);                               /* Win16-Prozess (w16proc.c)  */
    fpu_task_end(t);
    aud_task_end(t);
    if (task[t].v86) {                      /* DOS-Box: Speicher, CR3   */
        v86_destroy(t);                     /* (merkt sich ihren Text)  */
    }
    for (idx = LDT_FIRST_FREE; idx < LDTN(t); idx++)
        if (LDT(t, idx)->access != 0)
            seg_free(t, USEL(idx));
    if (task[t].nemods)
        ne_task_end(t);                     /* DLLs (NE-Lader)           */
    if (task[t].img_unit) {                 /* Programmbereich (segpg.c) */
        sa_free(task[t].img_unit);
        image_units -= task[t].img_cnt;
        task[t].img_unit = 0;
    }
    if (task[t].code_unit) {                /* Code: nur der letzte gibt frei */
        for (i = 0; i < NTASK; i++)
            if (i != t && task[i].code_unit == task[t].code_unit)
                break;                      /* auch wer noch laedt (T_FREE) */
        if (i == NTASK) {
            sa_free(task[t].code_unit);
            image_units -= task[t].code_cnt;
        }
        task[t].code_unit = 0;
    }
    for (i = 0; i < (int)NFILE; i++)       /* eigene Handles schliessen */
        if (files[i].refs && files[i].owner == t) {
            files[i].owner = -1;
            of_release(i);                  /* Datei: Groesse ins Verzeichnis */
        }
    hnd_end(t);                             /* geerbte Handles            */
    std_set(t, -1);                         /* Standard-Handles freigeben */
    dmab_free(t);                           /* eigener DMABUF             */
    locks_task_end(t);
    ufs_task_end(t);                        /* Dienst eines Netzlaufwerks */
    nbq_task_end(t);                        /* NetBIOS-Dienst bzw. -Box    */
    sem_task_end(t);                        /* Semaphoren freigeben       */
    ipc7_end(t);                            /* Zeitgeber, Warteschlangen  */
    cw_end(t, task[t].bg == 2 ? p : -1, RCAB(t));   /* FAPI_CWAIT (ipc7.c) */
    np_task_end(t);                         /* DosCallNmPipe unterwegs    */
    for (i = 0; i < NTASK; i++)
        if (task[i].state == T_FREE) {
            if (task[i].hold == (unsigned char)(t + 2))
                task[i].hold = 0;               /* mitten im EXEC beendet */
        } else if (task[i].parent == t)
            task[i].parent = -1;
    task[t].state = T_FREE;
    task[t].kill_req = 0;
    vio_task_end(s, t);                     /* Vollbild zuruecknehmen   */
    if (task[t].v86) {                      /* Text der Box stehen lassen */
        v86_replay(p >= 0 && task[p].session == s && !task[p].bg ? s : -1);
        task[t].v86 = 0;
    }

    if (p >= 0)
        CRCAB(p) = RCAB(t);                 /* fuer ERRORLEVEL          */
    if (task[t].bg)
        ;                                   /* Hintergrund (Pipe): niemand wartet */
    else if (p >= 0 && task[p].state == T_WAIT)
        task[p].state = T_READY;            /* Aufrufer macht weiter     */
    else if (p < 0) {
        /* Sitzungsinhaber beendet: Sitzung schliessen. Losgeloeste
           Programme halten sie nicht offen, sie ziehen in die erste um -
           REGSRV liess sonst nach START GUI eine leere Sitzung zurueck,
           die nie mehr endete (26.12.2026) */
        for (i = 0; i < NTASK; i++)
            if (task[i].state != T_FREE && task[i].session == s &&
                (!task[i].nocon || s == boot_session))
                break;
        if (i == NTASK) {
            for (i = 0; i < NTASK; i++)
                if (task[i].state != T_FREE && task[i].session == s)
                    task[i].session = boot_session;
            vio_close(s);
        }
    }
}

/* warten, bis ein anderer fertig ist: einen Takt schlafen, mit Interrupts.
   Eine Ausnahme kommt mit gesperrten herein; blieb der Task dabei bereit,
   kam nie das HLT mit STI dran, und der andere wartete ewig auf seine Karte
   (01.01.2027: ganzes System stand, weil ein Thread abbrach, waehrend ein
   zweiter vom Netz las) */
static void nap(void)
{
    k_sti();
    task[current].wake = get_ticks() + 1;
    schedule_next();
}

/* Prozess p beendet sich selbst (DosExit, Ausnahme in einem seiner
   Threads): andere Threads, die mitten in einer Operation stehen, erst zu
   Ende kommen lassen, dann alles beenden. Mit Kernelsperre; kehrt nicht
   zurueck. */
static void proc_quit(int p)
{
    while (pin_op(p, current))
        nap();
    task_end(p);
    schedule_next();
}

/* das laufende Programm abbrechen (Ausnahme, vertagtes Beenden) */
static void cur_kill(void)
{
    RCAB(PR(current)) = 0x1FF;
    klock_enter();                      /* task_end schliesst Dateien    */
    proc_quit(PR(current));             /* mit allen Threads             */
}

/* ---- 287 je Task ----------------------------------------------------------
   Wie OS/2 1.x: der Zustand wird erst getauscht, wenn ein anderer Task
   wirklich einen 287-Befehl ausfuehrt. Der 286 setzt bei jedem
   Hardware-Taskwechsel MSW.TS, der naechste 287-Befehl loest #NM aus
   (start.asm exc7, mit MP auch WAIT). fpu_owner: wessen Zustand gerade
   im 287 steht. */
int fpu_owner = -1;
unsigned char fpu_used[NTASK];   /* Task t hat einen Zustand       */

/* x87-Emulator (6.6, EMU387.SYS, DH_FPUEMU, docs/OPTIMIERUNG.md D3):
   ohne 387 steht MSW.EM, jeder ESC-Befehl kommt als #NM; exc7 ruft dann
   fpu_emu mit dem Registerrahmen. Der Zustand je Task liegt wie beim 387
   in TD_FPU, der Treiber haelt den des letzten Tasks bei sich. */
static void kseg_give(int k);
static int drv_of(unsigned dsel);
extern void drv_call(unsigned code_sel, unsigned data_sel, unsigned entry,
                     unsigned req_off);
unsigned short emu_ent, emu_drv; /* Einsprung, Treiber + 1        */
unsigned char emu_nobox;         /* /NB: Boxen ueberspringen ESC  */

unsigned __far emu_reg(int d, unsigned ent, unsigned fl);        /* w16proc.c */

int __far x_fpu(int t);                 /* w16proc.c: GUI und Win16-Prozess
                                           sind fuer den 387 einer         */
void __far fpu_take(int t);             /* w16proc.c: Zustand tauschen     */
int fpu_nm(void)                        /* aus exc7, TS ist schon geloescht */
{
    int t = current;
    if (!fpu_ok || current < 0)         /* kein 387: Emulator (2) oder   */
        return emu_ent && current >= 0 &&   /* Programm abbrechen (1)    */
               !(emu_nobox && ISBOX(current)) ? 2 : 1;
    fpu_take(x_fpu(t));
    return 0;
}

static void fpu_task_end(int t)
{
    fpu_used[t] = 0;
    if (fpu_owner == t) {               /* Rest (auch Fehler) wegwerfen  */
        fpu_owner = -1;
        if (fpu_ok)
            fpu_reset();
    }
}

/* ---- DMA-Puffer je Task (Phase 6) --------------------------------------
   Jeder Task bekommt eine eigene Seite unter 16 MB als DMABUF (ISA-DMA,
   keine 64-KB-Grenze in einer Seite); switch_to legt den Deskriptor um.
   So kann spaeter ein Task in einem Treiber schlafen, waehrend ein anderer
   DMABUF benutzt. Ohne Speicher bleibt es beim gemeinsamen Puffer bei
   DMABUF_LIN (wie bisher; mit der einen Kernelsperre unbedenklich). */
unsigned long dmab_phys = DMABUF_LIN;
static unsigned long wbuf_phys;         /* Schreibpuffer des Tasks (bc_wb) */
#define WBUF_OFF 3584                   /* hinter dem FAT-Cache          */
static int lc_dev;

static void dmab_set(int t)
{
    int own = t >= 0 && dmab_pg[t] && dmab_np[t] > 1;
    dmab_phys = t >= 0 && dmab_pg[t] ? PG_LIN(dmab_pg[t]) : DMABUF_LIN;
    set_desc(7, dmab_phys, DMABUF_SIZE - 1, ACC_KDATA);
    set_desc(FCACHE_IDX, own ? dmab_phys + DMABUF_SIZE : FCACHE_LIN,  /* FAT-Cache */
             FCACHE_SIZE - 1, ACC_KDATA);                             /* je Task  */
    wbuf_phys = own ? dmab_phys + WBUF_OFF : 0;                       /* Schreib- */
    set_desc(WBUF_IDX, wbuf_phys, own ? 511 : 0, ACC_KDATA);          /* puffer   */
    lc_dev = -1;                    /* "Sektor steht in DMABUF" gilt je Task */
}

static void dmab_free(int t)
{
    ctx_task_end(t);
    if (dmab_pg[t]) {
        mem_free(dmab_pg[t], dmab_np[t]);
        dmab_pg[t] = 0;
        if (t == current)
            dmab_set(-1);           /* Rest von task_end: gemeinsamer Puffer */
    }
}

/* ---- Scheduler (kooperativ) -------------------------------------------- */
static void switch_to(int t)
{
    kstk_pte = PG_LIN(kstk_pg[t]) | kstk_flags;   /* task_jump: Stapelfenster */
    current = t;
    dmab_set(t);
    pvi_sw(t);                      /* CR4.PVI je Task (DPMI-Boxen)   */
    task_jump(TSS_SEL(t));          /* Hardware-Taskwechsel ueber das TSS */
}

void __far kf_switch_to(int t) { switch_to(t); }        /* w16proc.c     */
static void sched(int keep);
void __far kf_xsched(void) { sched(0); }

/* Strg+C: aktives Programm der Vordergrund-Sitzung beenden. Der Inhaber
   der ersten Sitzung (die Shell aus PROTSHELL=) ist geschuetzt. */
int klock;
unsigned klock_depth;

static void do_break(int s)              /* Sitzung                    */
{
    int t;
    unsigned char rq = kbd_break_req;
    kbd_break_req = 0;
    if (rq != 1)                            /* VW_KEY: 2 + Sitzung        */
        s = rq - 2;
    for (t = 0; t < NTASK; t++)
        if ((task[t].state == T_READY || task[t].state == T_BLOCK) &&
            task[t].session == s && !task[t].nocon)     /* losgeloeste (RUN=, */
            break;                          /* DETACH) haben keine Konsole */
    if (t == NTASK)
        return;
    t = PR(t);                                  /* Thread: sein Prozess    */
    if (klock >= 0 || any_in_op()) {            /* Plattenoperation laeuft: */
        kbd_break_req = rq;                     /* spaeter nochmal          */
        return;
    }
    if (task[t].sig_mask & SIG_BREAK) {         /* Programm faengt Strg+C */
        if (task[t].sig_tramp) {                /* ohne Weiche: ignoriert */
            task[t].sig_pending |= SIG_BREAK;
            task[t].wake = 0;
        }
        return;
    }
    if (task[t].parent < 0 && s == 0)
        return;
    vio_kputs(s, "^C\n");
    RCAB(t) = 0x1FF;
    if (current >= 0) {                         /* Dateien schliessen: Sperre */
        klock = current;
        klock_depth = 1;
        ctx_take(-2);                           /* Kernel, nicht der Task */
        bkl_hold++;
    }
    task_end(t);
    if (current >= 0) {
        bkl_hold--;
        klock = -1;
        vol_unlock_cur();
    }
}

/* Beginn der laufenden Zeitscheibe. Kooperativ heisst bei AT-DOS: Ein
   Programm gibt die CPU an FAPI-Aufrufen ab. Ist seine Scheibe (SLICE
   Takte) um oder wartet Strg+C/Alt+Esc, kommen beim Ruecksprung aus der
   FAPI die anderen dran - so legt GREP -R ueber eine grosse Platte das
   System nicht lahm. Wer rechnet, ohne die FAPI zu rufen, haelt es weiter
   an (praeemptiv erst ab DOS 6.0). */
#define SLICE 5                         /* 50 ms                         */
unsigned long slice_start;
void __far mem_detail(struct fapi_meminfo __far *p);      /* k2misc.c (MEM) */
void __far proc_mem(int t, struct fapi_proc3 __far *q);
void __far sig_frame(int t, int save);
void __far proc_fill(int t, struct fapi_proc __far *pi, int info2,
                     unsigned hdr, unsigned long now, unsigned long run);

/* ---- Kernelsperre -------------------------------------------------------
   Seit Treiber per ProcBlock schlafen, kann mitten in einer Dateisystem-
   oder Plattenoperation ein anderer Task laufen. DMABUF, FAT- und
   Sektor-Cache, die Anforderung 'req', die Fenster SCRATCH/SCRATCH2 und die
   statischen Puffer von fapi_inner sind aber gemeinsam. Deshalb haelt ein
   Task die Sperre fuer jeden FAPI-Aufruf ausser einer Liste harmloser
   (fapi_nolock). An jedem freiwilligen Wartepunkt (schedule_next) gibt er
   sie ab und bekommt sie vom Scheduler zurueck, bevor er weiterlaeuft -
   nur ProcBlock behaelt sie: wer im Treiber schlaeft, bleibt Herr ueber
   die Geraete. Andere Tasks rechnen weiter und duerfen Bildschirm,
   Tastatur, Umgebung usw. benutzen. Vor dem Start der Tasks (current < 0)
   gibt es keine Sperre. */
int klock = -1;                         /* Inhaber, -1 = frei            */
unsigned klock_depth;
static volatile unsigned char run_flag; /* ProcRun hat jemanden geweckt  */
volatile unsigned char resched_req;  /* ... beim naechsten FAPI-Ende wechseln */
/* zuletzt von einem Treiber geweckter Task (ProcRun): kommt beim naechsten
   Wechsel zuerst dran - sonst wartete ein Plattenauftrag je Sektor, bis
   alle Rechner ihre ganze Scheibe hatten (XCOPY neben zwei rechnenden
   Threads: 8 Dateien in 2 Minuten). Wie bei OS/2 und Linux: wer auf E/A
   gewartet hat, darf zuerst. */
volatile signed char run_pref = -1;    /* auch ufs.c                     */
extern volatile unsigned long ticks;      /* start.asm                     */
extern unsigned char prio_t, prio_skip; /* prio_due, ipc7.c               */
extern signed char x_w;                 /* w16proc.c                      */

static void sched(int keep);

static void klock_enter(void)
{
    if (current < 0)
        return;
    if (klock == current) {
        klock_depth++;
        return;
    }
    if (klock < 0) {
        klock = current;
        klock_depth = 1;
        ctx_take(current);
        return;
    }
    task[current].want_lock = 1;        /* Scheduler gibt sie uns        */
    task[current].lock_depth = 0;
    task[current].wake = 0;
    sched(0);
}

static void klock_leave(void)
{
    if (current < 0 || klock != current)
        return;
    if (klock_depth == 1 && task[current].vkey)
        loop_vsync(task[current].vkey - 1);     /* gepackter Cluster    */
    if (--klock_depth == 0) {
        klock = -1;
        vol_unlock_cur();               /* Operation fertig              */
    }
}

static void schedule_next(void)
{
    sched(0);
}

/* ---- Sperren je Laufwerk und Treiber (Phase 6, Stufe 3) ------------------
   Die Kernelsperre (klock) bleibt, wird aber wie der Big Kernel Lock von
   Linux 2.0 abgegeben, waehrend ein Task in einem Treiber auf das Geraet
   wartet (ProcBlock, nur bei Auftraegen in seinen eigenen DMABUF). Was
   dabei weiterlaufen darf, schuetzen zwei weitere Sperren:
   - je Laufwerk (vk_owner): von resolve() bzw. dem ersten IFS-Aufruf bis
     zum Ende des FAPI-Aufrufs; ein Task haelt hoechstens eine (vor einer
     anderen gibt er seine ab - keine Verklemmung). Je Laufwerk eine, auch
     fuer FAT12/16 (bis Phase 6 Rest teilten die sich VK_FAT).
   - der Namenscache von EA DATA. SF (fat.c, gemeinsam fuer alle EA-
     Laufwerke): VK_EA, genommen bei ea_load/ea_add/ea_del, abgegeben mit
     der Laufwerkssperre - also auch beim Wechsel auf ein anderes
     Laufwerk, sonst koennte A (EA, wartet auf Laufwerk von B) und B
     (Laufwerk, wartet auf EA) sich verklemmen.
   - je Treiber (dl_owner): vom Fuellen des Auftrags bis zur Antwort;
     [NDRV] ist frei (bis 6.1 eine Sperre fuer alle IFS-Module - seit 6.2
     liegt ireq im Kontext je Task und das Modul haelt Zustand je Geraet,
     die Laufwerkssperre reicht).
   Reihenfolge Laufwerk -> Treiber; gewartet wird immer ohne die
   Kernelsperre. Hausarbeit des Schedulers (Strg+C, Taskmanager, Neustart,
   kill_req) nur, wenn niemand mitten in einer Operation steht. */

static int in_op(int t)                 /* mitten in einer Plattenoperation? */
{
    return klock == t || (task[t].lock_depth && !task[t].lk_quiet);
}

/* ein Thread des Prozesses p ausser 'skip' mitten in einer Operation? */
static int pin_op(int p, int skip)
{
    int i;
    for (i = 0; i < task_top; i++)
        if (i != skip && task[i].state != T_FREE && PR(i) == p && in_op(i))
            return 1;
    return 0;
}

static int others_in_op(void)
{
    int t;
    for (t = 0; t < task_top; t++)
        if (t != current && task[t].state != T_FREE && in_op(t))
            return 1;
    return 0;
}

static int any_in_op(void)
{
    int t;
    for (t = 0; t < task_top; t++)
        if (task[t].state != T_FREE && in_op(t))
            return 1;
    return 0;
}

static int vol_key(int d)
{
    return d;
}

/* wartet jemand auf die Sperre w (wait_k-Kodierung)? -> Task, sonst -1.
   Reihum ab dem Freigebenden: wer freigibt und sofort wieder will, kommt
   sonst immer zuerst (CMD verhungerte neben XCOPY an der Treibersperre) */
static int lock_waiter(unsigned w)
{
    int n, t = current;                 /* ohne Division: % NTASK war auf
                                           dem 386 bei jeder Freigabe 96
                                           IDIV (8 % der Zeit, PROFILE) */
    for (n = 0; n < task_top; n++) {
        if (++t >= task_top)
            t = 0;
        if (task[t].state != T_FREE && task[t].wait_k == w)
            return t;
    }
    return -1;
}

static void vol_unlock_cur(void)
{
    struct task *tk;
    int w;
    if (current < 0)
        return;
    tk = &task[current];
    if (tk->vkey && vk_owner[tk->vkey - 1] == current + 1) {
        w = lock_waiter(tk->vkey);      /* direkt weiterreichen          */
        vk_owner[tk->vkey - 1] = (unsigned char)(w >= 0 ? w + 1 : 0);
    }
    tk->vkey = 0;
    if (tk->eakey && vk_owner[VK_EA] == current + 1) {
        w = lock_waiter(VK_EA + 1);
        vk_owner[VK_EA] = (unsigned char)(w >= 0 ? w + 1 : 0);
    }
    tk->eakey = 0;
}

/* EA-Namenscache (fat.c) bis zum Ende der Laufwerksoperation */
void ea_lock(void)
{
    struct task *tk;
    if (current < 0 || klock != current)
        return;
    tk = &task[current];
    if (tk->eakey)
        return;
    while (vk_owner[VK_EA] && vk_owner[VK_EA] != current + 1) {
        tk->wait_k = (unsigned char)(VK_EA + 1);
        tk->wake = 0;
        sched(bkl_hold ? 1 : 2);
    }
    tk->wait_k = 0;
    vk_owner[VK_EA] = (unsigned char)(current + 1);
    tk->eakey = 1;
}

void vol_lock(int d)
{
    struct task *tk;
    int k;
    if (current < 0 || klock != current || d < 0 || d >= NVOL)
        return;
    tk = &task[current];
    k = vol_key(d);
    if (tk->vkey == k + 1)
        return;
    if (tk->vkey)
        loop_vsync(tk->vkey - 1);
    vol_unlock_cur();
    while (vk_owner[k] && vk_owner[k] != current + 1) {
        tk->wait_k = (unsigned char)(k + 1);
        tk->wake = 0;
        sched(bkl_hold ? 1 : 2);
    }
    tk->wait_k = 0;
    vk_owner[k] = (unsigned char)(current + 1);
    tk->vkey = (unsigned char)(k + 1);
    fat_op_begin();                     /* FAT-Cache des Tasks verwerfen */
}

static void drv_lock(int n)
{
    struct task *tk;
    if (current < 0)
        return;
    tk = &task[current];
    if (dl_owner[n] == current + 1) {
        dl_depth[n]++;
        return;
    }
    while (dl_owner[n] && dl_owner[n] != current + 1) {
        tk->wait_k = (unsigned char)(0x80 | n);
        tk->wake = 0;
        sched(klock == current && !bkl_hold ? 2 : 1);
    }
    tk->wait_k = 0;
    dl_owner[n] = (unsigned char)(current + 1);
    dl_depth[n] = 1;
}

static void drv_unlock(int n)
{
    int w;
    if (current >= 0 && dl_owner[n] == current + 1 && !--dl_depth[n]) {
        w = lock_waiter(0x80 | n);      /* direkt weiterreichen          */
        dl_owner[n] = (unsigned char)(w >= 0 ? w + 1 : 0);
        if (w >= 0)
            dl_depth[n] = 1;
    }
}

static void locks_task_end(int t)       /* Sicherheitsnetz              */
{
    int i;
    for (i = 0; i < NVK; i++)
        if (vk_owner[i] == t + 1)
            vk_owner[i] = 0;
    for (i = 0; i <= NE_DL; i++)
        if (dl_owner[i] == t + 1)
            dl_owner[i] = 0;
    task[t].vkey = task[t].eakey = task[t].wait_k = task[t].may_rel = 0;
    ne_hreset(t);                               /* SEG_INTHND/NPHND/XCPTHND */
    task[t].lock_depth = 0;
}

/* kann t jetzt laufen? (wartet auf eine Sperre) */
static int lock_wait(int t)
{
    unsigned k = task[t].wait_k;
    if (!k)
        return 0;
    if (k & 0x80)
        return dl_owner[k & 0x7F] && dl_owner[k & 0x7F] != t + 1;
    return vk_owner[k - 1] && vk_owner[k - 1] != t + 1;
}

/* Takt-Interrupt hat ein Programm in Ring 3 unterbrochen (start.asm irq0,
   EOI ist schon geschickt): wie beim Ruecksprung aus der FAPI wechseln,
   wenn die Scheibe um ist oder Strg+C/Alt+Esc/Neustart/Wecken anstehen */
void k_cli(void);
#pragma aux k_cli = "cli";
void k_hlt(void);
#pragma aux k_hlt = "sti" "hlt";

void preempt(void)
{
    k_sti();                            /* Netz auch bei Rechenprogrammen; */
    net_poll();                         /* mit Interrupts (EOI ist durch):   */
    tmr_poll();                         /* Zeitgeber (ipc7.c)            */
    k_cli();                            /* eine Flut verschluckte sonst Takte -
                                           ein Takt darin landet im Kernel
                                           und ruft preempt nicht erneut   */
    if (current >= 0 &&
        (kbd_break_req || kbd_switch_req || kbd_tm_req || reboot_count || resched_req ||
         get_ticks() - slice_start >= SLICE || prio_due()))
        schedule_next();
}

static int tm_name(const char *n)
{
    const char *m = "TASKMAN.EXE";
    while (*m && (*n == *m || *n == *m + 32))
        n++, m++;
    return !*m && !*n;
}

/* Strg+Umschalt+Esc (aus dem Scheduler, wie do_break): Taskmanager nach vorn -
   laeuft schon einer, dessen Sitzung, sonst X:\DOS\COMMAND\TASKMAN.EXE vom
   Startlaufwerk in einer neuen Sitzung. Laden braucht die Kernelsperre
   (sched ruft nur, wenn sie frei ist). So kommt man auch an eine
   haengende DOS-Box im Vordergrund heran. */
static void taskman_key(void)
{
    static char cmd[] = "C:\\DOS\\COMMAND\\TASKMAN.EXE";
    int t, ns;
    for (t = 0; t < NTASK; t++)
        if (task[t].state != T_FREE && tm_name(task[t].name)) {
            vio_focus(task[t].session);
            return;
        }
    ns = vio_open("");
    if (ns < 0)
        return;
    cmd[0] = (char)('A' + sys_drive);
    klock = current;
    klock_depth = 1;
    ctx_take(-2);
    bkl_hold++;
    t = task_create(cmd, ns, -1, -1);
    bkl_hold--;
    klock = -1;
    vol_unlock_cur();
    if (t < 0) {
        vio_close(ns);
        return;
    }
    vio_title(ns, task[t].name);
    vio_focus(ns);
}

/* Taskmanager-Beenden, das warten musste (Task stand mitten in einer
   Operation): wie do_break aus dem Scheduler */
static void kill_pending(void)
{
    int t;
    if (!kill_any)
        return;
    kill_any = 0;
    for (t = 0; t < task_top; t++)
        if (task[t].state != T_FREE && task[t].kill_req == 1) {
            klock = current;
            klock_depth = 1;
            ctx_take(-2);
            bkl_hold++;
            RCAB(t) = 0x1FF;
            task_end(t);
            bkl_hold--;
            klock = -1;
            vol_unlock_cur();
        }
}

/* keep = 0: Kernelsperre abgeben (freiwillig, auch die Laufwerkssperre),
   1: behalten, 2: abgeben, Laufwerks-/Treibersperren behalten (Warten im
   Treiber oder auf eine Sperre) */
static void sched_in(int keep);

/* Waehrend ein Task schlaeft (mit oder ohne Kernelsperre), laufen andere -
   auch die Fallen der DOS-Boxen ohne Sperre - und legen SCRATCH/SCRATCH2
   um. Seine Fenster kommen beim Aufwachen zurueck (Anlass: unter
   Speicherdruck mit zwei Boxen las load_image von MEM.EXE in fremden
   Speicher - "Kein FAPI-Programm" - und far_copy endete in #GP). */
static void sched(int keep)
{
    unsigned short w[8];
    win_save(w);
    sched_in(keep);
    win_restore(w);
}

static void sched_in(int keep)
{
    int n, t, any, b;
    unsigned bp, p;
    unsigned long now, bs;
    unsigned f;
    struct task *tk;

    resched_req = 0;
    if (current >= 0) {
        if (task[current].state != T_FREE && slice_start)
            task[current].cpu += get_ticks() - slice_start; /* PS/TOP */
        task[current].seen = get_ticks();       /* lief bis eben          */
    }
    if (keep != 1 && current >= 0 && klock == current) {
        task[current].want_lock = 1;    /* abgeben, spaeter zurueck      */
        task[current].lock_depth = (unsigned char)klock_depth;
        task[current].lk_quiet = (unsigned char)!keep;
        klock = -1;
        if (!keep)
            vol_unlock_cur();
    }
    for (;;) {
        run_flag = 0;
        if (kbd_switch_req) {
            unsigned char k = kbd_switch_req;
            kbd_switch_req = 0;
            if (k == 2)
                vio_winfull();          /* Alt+Eingabe (6.6)        */
            else
                vio_next();
        }
        if (kbd_break_req) {
            do_break(vio_fg());
        }
        if (kbd_tm_req && klock < 0 && current >= 0 && !any_in_op()) {
            kbd_tm_req = 0;             /* Strg+Umschalt+Esc: Taskmanager */
            taskman_key();
        }
        if (reboot_count && klock < 0 && !any_in_op())  /* nicht mitten in */
            shutdown();                 /* einer Plattenoperation         */
        if (kill_any && klock < 0 && current >= 0 && !any_in_op())
            kill_pending();             /* Taskmanager: vertagtes Beenden */
        now = get_ticks();
        fd_tick();                      /* Diskettenmotoren aus          */
        k3_poll();                      /* DOS-Boxen: Bild geaendert?    */
        net_poll();                     /* Netz: Nachlauf des Stapels    */
        vio_flush();                    /* Programm wartet: Bild zeigen  */
        vio_status();
        tmr_poll();                     /* Zeitgeber (ipc7.c)            */
        any = 0;
        /* 6.5 Stufe 7: bereit ist, wer laufen kann; davon der mit der
           hoechsten Prioritaet (Klasse << 5 | Stufe), bei gleicher der
           von einem Treiber eben Geweckte, sonst wer am laengsten wartet,
           sonst reihum (reihum allein reicht nicht: jeder kurz geweckte
           Thread verschob den Anfang, eine rechnende DOS-Box kam so immer
           wieder vor ihrem Nachbarn dran). Wer 3 s bereit war, ohne
           dranzukommen, geht einmal vor (wie MAXWAIT bei OS/2); der
           Prozess der Win16-Programme (w16proc.c) schon nach 80 ms */
        b = -1;
        bp = 0;
        bs = 0;
        t = current < 0 || current >= task_top ? task_top - 1 : current;
        for (n = 1; n <= task_top; n++) {
            if (++t >= task_top)
                t = 0;
            tk = &task[t];
            if (tk->state == T_FREE)
                continue;
            any = 1;
            if (tk->state == T_BLOCK && tk->block_until && now >= tk->block_until) {
                f = irq_off();
                if (tk->state == T_BLOCK) {     /* Frist um              */
                    tk->block_rc = 1;
                    tk->state = T_READY;
                }
                irq_restore(f);
            }
            if (tk->state != T_READY || tk->wake > now) {
                tk->seen = now;
                continue;
            }
            if (tk->want_lock && klock >= 0 && klock != t)
                continue;               /* wartet auf die Kernelsperre   */
            if (lock_wait(t))
                continue;               /* ... auf Laufwerk/Treiber      */
            p = now - tk->seen >= (t == x_w ? 8 : 300) ? 0x200 : (unsigned)tk->prty << 1 | (t == run_pref);
            if (tk->vkey && p < (PRTYC_REGULAR << 6 | 63))
                p = PRTYC_REGULAR << 6 | 63;    /* haelt ein Laufwerk: erst
                                           fertig werden, sonst warten alle
                                           anderen auf den Nachrangigen  */
            if (p > bp || b < 0 || (p == bp && tk->seen < bs)) {
                b = t;
                bp = p;
                bs = tk->seen;
            }
        }
        if (b >= 0) {
            t = b;
            tk = &task[t];
            run_pref = -1;
            prio_skip = bp >= 0x200;
            tk->seen = now;
            if (t != current) {
                if (kst_sel)            /* PROCFS: STAT                  */
                    pf_ctxt();
                switch_to(t);
            }
            /* hier laeuft der gewaehlte Task weiter */
            tk = &task[current];
            if (tk->want_lock) {
                ctx_take(current);      /* Puffer der Operation zurueck   */
                tk->want_lock = 0;
                klock = current;
                klock_depth = tk->lock_depth ? tk->lock_depth : 1;
                tk->lock_depth = 0;
            }
            slice_start = get_ticks();  /* (wieder) dran: neue Zeitscheibe */
            return;
        }
        if (!any)
            panic("Alle Programme beendet - System angehalten.");
        vio_idle();                     /* Grafikzeiger im Ruecklauf     */
        f = irq_off();                  /* ohne Luecke zwischen Pruefen  */
        if (!run_flag)                  /* und HLT                        */
            idle_wait();                /* alle warten: HLT bis zum Takt  */
        irq_restore(f);
    }
}

/* DevHlp ProcBlock: mit gesperrten Interrupts gerufen, nachdem der Treiber
   seine Bedingung geprueft hat - so geht kein Wecken verloren. Vor dem
   Start der Tasks wartet der Kernel selbst mit HLT. -> 0 geweckt, 1 Frist */
static unsigned long kblock_id;
static volatile unsigned char kblock_on;

unsigned proc_block(unsigned long id, unsigned timeout)
{
    unsigned long until = timeout ? get_ticks() + timeout : 0;
    struct task *tk;

    if (current < 0) {
        kblock_id = id;
        kblock_on = 1;
        for (;;) {
            irq_off();
            if (!kblock_on)
                break;
            if (until && get_ticks() >= until) {
                kblock_on = 0;
                enable_ints();
                return 1;
            }
            idle_wait();                /* STI; HLT                      */
        }
        enable_ints();
        return 0;
    }
    tk = &task[current];
    tk->block_id = id;
    tk->block_until = until;
    tk->block_rc = 0;
    tk->state = T_BLOCK;
    sched(tk->may_rel && !bkl_hold && klock == current ? 2 : 1);
    enable_ints();
    return tk->block_rc;
}

/* Diskette (IRQ 6, start.asm): wartenden Task wecken */
void fdc_isr(void)
{
    proc_run(FD_EVENT);
}

/* DevHlp ProcRun, auch aus Interruptroutinen: nur Zustaende setzen */
unsigned proc_run(unsigned long id)
{
    unsigned n = 0, f = irq_off();
    int t;

    for (t = 0; t < task_top; t++)
        if (task[t].state == T_BLOCK && task[t].block_id == id) {
            task[t].block_rc = 0;
            task[t].state = T_READY;
            run_pref = (signed char)t;
            n++;
        }
    if (kblock_on && kblock_id == id) {
        kblock_on = 0;
        n++;
    }
    if (n) {
        run_flag = 1;
        resched_req = 1;
    }
    irq_restore(f);
    return n;
}

static int bc_due(void);
static int bc_late(void);
static void bc_flush(void);
static void bc_regrow(void);
static int bc_short(void);
static void cache_info(struct fapi_cacheinfo __far *ci, unsigned size);
/* will ausser dem laufenden Task jemand rechnen? */
static int others_ready(void)
{
    unsigned long now = get_ticks();
    int t;
    for (t = 0; t < task_top; t++)
        if (t != current && task[t].state == T_READY && task[t].wake <= now)
            return 1;
    return 0;
}

/* Leerlauf (DosSleep, Warten auf Tasten, Schlange der Oberflaeche leer) */
static void idle_write(void)
{
    if (klock < 0 || klock == current) {
        klock_enter();                  /* Leerlauf: verzoegerte Daten   */
        if (bc_due() && !others_in_op() &&  /* schreiben, wenn Frist um - */
            (bc_late() || !others_ready())) /* nicht neben einem, der     */
            bc_flush_some(4);           /* rechnet. Nur ein Stueck: wer auf
                                           Tasten wartet, soll sie bald
                                           sehen                        */
        bc_regrow();                    /* abgegebene Stuecke zurueck    */
        if (sa_due() && !others_in_op() && !others_ready())
            sa_idle();                  /* Auslagern auf Vorrat (6.7)    */
        klock_leave();
    }
}

static void sleep_ticks(unsigned n)
{
    idle_write();
    task[current].wake = get_ticks() + n;
    schedule_next();
}

/* ---- Zeiger aus Ring 3 pruefen ----------------------------------------- */
static unsigned pci_nr;                 /* PCI-Geraete (0 = kein PCI)   */

/* LAR -> Zugriffsrechte (Bit 15 = P), 0 = ungueltig */
static unsigned sel_lar(unsigned sel);
#pragma aux sel_lar = 0x0F 0x02 0xC0 0x74 0x02 0x31 0xC0 __parm [__ax] __value [__ax];

static int user_ok(unsigned sel, unsigned off, unsigned len, int write)
{
    unsigned lim;
    if (write ? !sel_writable(sel) : !sel_readable(sel))
        return 0;
    if (!(sel_lar(sel) & 0x8000u))      /* nicht da (verworfen, Laden bei */
        return 0;                       /* Bedarf): sonst #NP im Kernel  */
    if (len == 0)
        return 1;
    lim = sel_limit(sel);
    return off <= lim && len - 1 <= lim - off;
}

/* ---- Dateien in Benutzung ---------------------------------------------- */
static int scmp(const char __far *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a - *b;
}

/* a liegt in b oder ist b ("\\DOS\\X" in "\\DOS"); "\\" enthaelt alles */
static int path_in(const char __far *a, const char *b)
{
    int i;
    if (b[0] == '\\' && b[1] == 0)
        return 1;
    for (i = 0; b[i]; i++)
        if (up(a[i]) != up(b[i]))           /* cwd in Originalschreibung */
            return 0;
    return a[i] == 0 || a[i] == '\\';
}

/* offene Datei oder aktuelles Verzeichnis eines Tasks in canon? */
static int in_use(int d, const char *canon, int dirs)
{
    int k;
    for (k = 0; k < NFILE; k++)
        if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == d &&
            (dirs ? path_in(files[k].path, canon) : scmp(files[k].path, canon) == 0))
            return 1;
    if (dirs)
        for (k = 0; k < NTASK; k++)
            if (task[k].state != T_FREE) {
                char __far *oc;
                if (task[PR(k)].drive == d && TCWD(k)[0] && path_in(TCWD(k), canon))
                    return 1;
                if (task[PR(k)].drive != d && (oc = dcwd(k, d, 0)) != 0 && oc[0] &&
                    path_in(oc, canon))
                    return 1;
            }
    if (dirs && pt_sel)                     /* Ziel von SUBST darunter?  */
        for (k = 0; k < NDRIVE; k++)
            if (subst_drv[k] == d && path_in(MK_FP(pt_sel, k * IFS_PATHLEN), canon))
                return 1;
    if (dirs && join_sel)                   /* Laufwerk darunter (JOIN)? */
        for (k = 0; k < NVOL; k++)
            if (join_drv[k] == d &&
                path_in(MK_FP(join_sel, JOIN_OFF + k * IFS_PATHLEN), canon))
                return 1;
    return 0;
}

/* zum Schreiben offen (anderes Handle)? Wie OS/2 im Normalfall: lesen
   duerfen viele, aber nicht, waehrend jemand schreibt - sonst sieht der
   Leser eine halbe Datei (FC waehrend XCOPY in einer anderen Sitzung) */
static int open_for_write(int d, const char *canon)
{
    int k;
    for (k = 0; k < NFILE; k++)
        if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == d &&
            (files[k].f.flags & IFS_F_WRITE) && scmp(files[k].path, canon) == 0)
            return 1;
    return 0;
}

/* Eintrag k: Laufwerk der offenen Datei bzw. des offenen Laufwerks, -1 =
   keins; ganze Platte (DosOpenDisk, f.drive = Geraet): -2 - Geraet */
static int of_vol(int k)
{
    struct ofile __far *o = &files[k];
    if (!o->refs || (o->kind != OF_FILE && o->kind != OF_DASD))
        return -1;
    return o->kind == OF_DASD && o->f.attr == DASD_DISK ? -2 - o->f.drive : o->f.drive;
}

static unsigned ifs_err(int rc)
{
    switch (rc) {
    case IFS_WP:     return FAPI_ERR_WP;
    case IFS_FULL:   return FAPI_ERR_FULL;
    case IFS_EXIST:  return FAPI_ERR_EXIST;
    case IFS_DENIED: return FAPI_ERR_DENIED;
    case IFS_LOCKED: return FAPI_ERR_LOCKED;
    case IFS_INUSE:  return FAPI_ERR_INUSE;
    case IFS_WERR:   return FAPI_ERR_WRITE;
    }
    return FAPI_ERROR;
}

/* ---- FAPI-Verteiler ---------------------------------------------------- */
/* ---- Handles, Konsole, Pipes -------------------------------------------
   Eintraege der Dateitabelle zaehlen Verweise: das Handle des Besitzers und
   jedes Standard-Handle (0-2) eines Programms, das darauf zeigt. Kinder
   erben die Standard-Handles. Freigegeben wird bei 0 Verweisen. */
#define NPIPE   4
#define PIPESZ  2048
static struct pipe {
    unsigned       head, count;
    unsigned char  used, rd, wr;        /* Eintraege der beiden Enden    */
} pipes[NPIPE];
static unsigned pipe_sel;
unsigned __far kseg_tab(unsigned *slot, unsigned long bytes);   /* segpg.c */

static int of_alloc(void)
{
    unsigned k;
    for (k = 1; k < NFILE; k++)
        if (!files[k].refs) {
            files[k].refs = 1;
            files[k].owner = (signed char)(current < 0 ? -1 : PR(current));
            files[k].kind = OF_FILE;
            files[k].posh = 0;
            files[k].pos = 0;
            files[k].pipe = 0;
            files[k].path[0] = 0;
            return (int)k;
        }
    return -1;
}

int __far kf_of_alloc(void) { return of_alloc(); }     /* shrseg.c    */
int __far of_twin(int k);               /* shrseg.c    */
static void of_release(int k)
{
    struct ofile __far *o = &files[k];
    int t;
    if (k == CONS || !o->refs)
        return;
    if (o->refs > 1) {
        o->refs--;
        return;
    }
    /* letzter Verweis: refs bleibt 1, bis alles zu ist - ifs_close
       wartet auf die Laufwerkssperre (net_sclose, ufs_lpt_close auf den
       Dienst); mit refs = 0 vergab of_alloc den Eintrag in der Zeit an
       einen anderen Task, und das Schliessen traf dessen Datei (die
       eigene behielt Groesse 0 - drei gleichzeitig gestartete Befehle
       des AT-Dienstes, 23.11.2026) */
    o->owner = -1;
    if (o->kind == OF_FILE)
        ifs_close(&o->f);
    else if (o->kind == OF_COM && o->f.drive < 4)
        comi_close(o->f.drive);
    else if (o->kind == OF_DASD && o->f.attr == DASD_DISK) {
        if (o->pipe & DRV_OPEN_LOCK) {  /* ganze Platte: alle Laufwerke  */
            int d;                      /* darauf frei und neu einlesen  */
            blk_flush();
            for (d = 0; d < NVOL; d++)
                if (vol_present(d) && vol[d].blk == o->f.drive && vol[d].locked) {
                    vol[d].locked = 0;
                    vol_reset(d);
                }
        }
    } else if (o->kind == OF_DASD) {
        if (o->pipe) {                  /* Sperre aufheben, neu einlesen */
            unsigned char was = vol[o->f.drive].in_use;
            vol[o->f.drive].locked = 0;
            werr_rel(o->f.drive, o->f.fsdata != 0);     /* blk_flush      */
            vol_reset(o->f.drive);
            if (was)                    /* Sauber-Bit ist geloescht: beim */
                vol[o->f.drive].in_use = 1; /* Herunterfahren wieder setzen */
        }
    } else if (o->kind >= OF_PRD && o->kind <= OF_PWR) {
        t = of_twin(k);                 /* Kopie des Endes, 0 = zu; der  */
        if (o->kind == OF_PRD)          /* Eintrag k kann gleich danach  */
            pipes[o->pipe].rd = (unsigned char)t;       /* eine andere   */
        else                            /* Datei sein                    */
            pipes[o->pipe].wr = (unsigned char)t;
        if (!pipes[o->pipe].rd && !pipes[o->pipe].wr)
            pipes[o->pipe].used = 0;
    } else if ((o->kind == OF_SOCK || o->kind == OF_NPIPE) && of_twin(k))
        ;
    else if (o->kind == OF_SOCK)
        net_sclose((unsigned)o->f.first);   /* Socket im Stapel schliessen */
    else if (o->kind == OF_NPIPE)
        np_close((unsigned)o->f.first, o->pipe);
    else if (o->kind == OF_LPT && ufs_lpt(o->f.drive))
        ufs_lpt_close(o->f.drive, k + 1);   /* Netzdrucker: Auftrag zu   */
    else if (o->kind == OF_LPT && lptx_ok(o->f.drive))
        lptx_close(o->f.drive);             /* USB-Drucker (lptreg.c)    */
    o->refs = 0;
}

void __far kf_of_release(int k) { of_release(k); }     /* shrseg.c    */

static void of_ref(int k)
{
    if (k != CONS)
        files[k].refs++;
}

/* Handles 0-2 von t: alte freigeben, die von from (< 0: Konsole) nehmen */
static void std_set(int t, int from)
{
    int i;
    for (i = 0; i < 3; i++) {
        of_release(task[t].std[i]);
        task[t].std[i] = from >= 0 ? task[PR(from)].std[i] : CONS;
        of_ref(task[t].std[i]);
    }
}

static const char *drv_name(int d);

void __far disk_geo(int want, unsigned *h, unsigned *s, unsigned char *gap);  /* biosdisk.c */

/* Platte Nummer n (0 = erste Festplatte; Diskette und CD zaehlen nicht)
   -> Blockgeraet oder -1 */
static int disk_blk(unsigned n)
{
    int dev;
    for (dev = 1; dev < nblk; dev++)
        if (blk[dev].bsize == 512 && blk[dev].drv >= 0 && n-- == 0)  /* B:, Loop nicht */
            return dev;
    return -1;
}

unsigned __far dasd_read(int dev, unsigned long lba, unsigned len, unsigned long left,
                         int seq, unsigned sel, unsigned off);
/* DosRead/DosWrite auf ein ganzes Laufwerk: ganze Sektoren ab pos */
static int dasd_rw(int k, unsigned sel, unsigned off, unsigned len, int write)
{
    struct ofile __far *o = &files[k];
    int d = o->f.drive, whole = o->f.attr == DASD_DISK;
    int dev = whole ? d : vol[d].blk;
    unsigned bs = blk[dev].bsize, done = 0;
    unsigned long lba, total, start = whole ? 0 : vol[d].start;

    if (write && !o->pipe)
        return -1;                      /* nur mit Sperre             */
    if (write && !len)                  /* 0 Byte: alles auf die Platte */
        blk_flush();
    if (write && (o->pipe & DRV_OPEN_TABLE) &&      /* Sektor in einem Laufwerk? */
        vol_covers(dev, o->pos, len >> 9))
        return -1;
    len &= ~(bs - 1);
    if (o->f.flags & DASD_LBA)          /* Stelle in Sektoren (ueber 4 GB) */
        lba = o->pos;
    else if ((unsigned)o->pos & (bs - 1))
        return -1;
    else
        lba = o->pos >> (bs == 2048 ? 11 : 9);
    total = whole ? blk[dev].blocks : vol[d].psize ? vol[d].psize : blk[dev].blocks;
    if (!write && lba < total && len) {     /* am Stueck (cdra.c)      */
        done = dasd_read(dev, start + lba, len, total - lba, o->f.cache_pos == lba, sel, off);
        if (!done)
            return -1;
        o->f.cache_pos = lba + done / bs;
    }
    while (write && done < len && lba < total) {
        far_copy(DMABUF, 0, sel, off + done, bs);
        o->f.fsdata = 1;                /* fuer werr_rel               */
        if (blk_write(dev, start + lba))
            return done ? (int)done : -1;
        done += bs;
        lba++;
    }
    if (write && IS_FLOPPY(dev) && fd_sync_own())
        return -1;                      /* Spurpuffer nicht geschrieben */
    o->pos += o->f.flags & DASD_LBA ? done / bs : done;
    return (int)done;
}

/* Handle des laufenden Programms -> Eintrag, -1 = ungueltig */
static int h2e(unsigned h)
{
    if (h < HBASE)
        return task[PR(current)].std[h];
    h -= HBASE;
    if (h >= NFILE || !files[h].refs ||
        (files[h].owner != PR(current) && !hnd_got(PR(current), h)))
        return -1;
    return (int)h;
}

int __far kf_h2e(unsigned h) { return h2e(h); }        /* werr.c      */

/* DOS-Box (redir.c): Datum/Uhrzeit (what Bit 0) bzw. Attribut (Bit 1)
   einer offenen Datei, die das Dateisystem beim Schliessen eintraegt -
   DOS setzt 5701h nur im SFT, ein Attribut beim Anlegen (3Ch CX) kennt
   FAPI_CREATE nicht */
int __far kf_hmeta(unsigned h, unsigned what, unsigned attr, unsigned date, unsigned time)
{
    int k = h2e(h);
    if (k < 0 || files[k].kind != OF_FILE ||
        blk[vol[files[k].f.drive].blk].bsize == 2048)   /* CD: fsdata ist */
        return -1;                      /* dort der Anfang der Datei      */
    if (what & 1) {
        files[k].f.fsdata = ((unsigned long)date << 16) | time;
        files[k].f.flags |= IFS_F_TIME;
    }
    if (what & 2) {
        files[k].f.attr = (unsigned char)attr;
        files[k].f.flags |= IFS_F_ATTR;
    }
    return 0;
}

/* erster Cluster der Datei hinter Handle h (DEM, Box 440Dh 0871h) */
unsigned long __far kf_hfirst(unsigned h)
{
    int k = h2e(h);
    return k < 0 || files[k].kind != OF_FILE ? 0 : files[k].f.first;
}

/* Sockets (net.c): Eintrag fuer Socket id anlegen -> Handle, Handle ->
   id (FFFFh = kein Socket des laufenden Programms). Ohne Kernelsperre:
   of_alloc schlaeft nicht und belegt den Eintrag sofort. */
unsigned __far kf_sock_new(unsigned id)
{
    int k = of_alloc();
    if (k < 0)
        return 0xFFFF;
    files[k].kind = OF_SOCK;
    files[k].f.first = id;
    return k + HBASE;
}

/* Named Pipes (npipe.c): Eintrag anlegen -> Handle; Handle -> Kennung */
unsigned __far kf_np_new(unsigned first, unsigned side)
{
    int k = of_alloc();
    if (k < 0)
        return 0xFFFF;
    files[k].kind = OF_NPIPE;
    files[k].pipe = (unsigned char)side;
    files[k].f.first = first;
    return k + HBASE;
}
int __far kf_np_get(unsigned h, unsigned *first, unsigned *side)
{
    int k = current >= 0 ? h2e(h) : -1;
    if (k < 0 || files[k].kind != OF_NPIPE)
        return 0;
    *first = (unsigned)files[k].f.first;
    *side = files[k].pipe;
    return 1;
}

unsigned __far kf_sock_id(unsigned h)
{
    int k = current >= 0 ? h2e(h) : -1;
    return k >= 0 && files[k].kind == OF_SOCK ? (unsigned)files[k].f.first : 0xFFFF;
}

static void yield(void)
{
    task[current].wake = 0;
    schedule_next();
}
void __far kf_yield(void) { yield(); }     /* comreg.c */

int __far dev_name(const char *canon);           /* env.c: PRN, COM1 ... */
int __far res_name(const char *canon);
extern unsigned short irq_hcs[48];
static unsigned char lpt_retry[3];

static int com_io(int k, unsigned sel, unsigned off, unsigned len, int write)
{
    unsigned n = files[k].f.drive;
    return n > 3 ? comx_io(n, sel, off, len, write)     /* COM5-9: Treiber */
                 : comi_io(n, sel, off, len, write);    /* comirq.c        */
}

static unsigned dev_open(int dn)
{
    int k;
    if (dn == 15) {                         /* CON: eigener Eintrag      */
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        files[k].kind = OF_CON;
        files[k].pos = 0;
        files[k].path[0] = 0;
        return k + HBASE;
    }
    if (dn >= 20) {                         /* COM5-9 (comreg.c)         */
        if (!comx_ok(dn - 16))
            return FAPI_ERROR;
    } else if (dn < 9 && !bios_ports[3 + dn] && !ufs_lpt(dn - 1) && !lptx_ok(dn - 1))
        return FAPI_ERROR;                  /* kein solcher Anschluss    */
    k = of_alloc();
    if (k < 0)
        return FAPI_ERROR;
    if (dn > 10 && dn < 20) {               /* belegt z. B. serielle Maus */
        unsigned r = comi_open(dn - 11);
        if (r) {
            files[k].refs = 0;
            return r;
        }
    }
    files[k].kind = dn > 10 ? OF_COM : dn == 9 ? OF_NUL : OF_LPT;
    files[k].f.drive = (unsigned char)(dn >= 20 ? dn - 16 : dn > 10 ? dn - 11 : dn - 1);
    files[k].pos = 0;
    files[k].path[0] = 0;
    return k + HBASE;
}

/* Zeichen an den Drucker (Parallelport, Abfragebetrieb): Status Bit 7 =
   nicht BUSY, Bit 5 Papierende, Bit 3 = 0 Fehler/aus; Strobe ueber
   Steuerregister Bit 0. Waehrend BUSY laufen andere Tasks weiter; nach
   30 s ohne Fortschritt -> Fehler. -> Bytes, -1 = nicht bereit */
static int lpt_write(int k, unsigned sel, unsigned off, unsigned len)
{
    unsigned base = bios_ports[4 + files[k].f.drive], i, n, st;
    unsigned char __far *p;
    unsigned long t0;

    if (ufs_lpt(files[k].f.drive))          /* NET USE LPTn: an den Dienst */
        return ufs_lpt_write(files[k].f.drive, k + 1, sel, off, len);
    if (lptx_ok(files[k].f.drive))          /* Treiber (lptreg.c)        */
        return lptx_write(files[k].f.drive, sel, off, len, lpt_retry[files[k].f.drive]);
    if (!base)                              /* abgezogen bzw. NET USE /D */
        return -1;
    for (i = 0; i < len; i++) {
        t0 = get_ticks();
        for (n = 0; !((st = inb(base + 1)) & 0x80); n++)
            if (n > 100) {                  /* belegt: andere vorlassen  */
                if (get_ticks() - t0 > 3000 && !lpt_retry[files[k].f.drive])
                    return i ? (int)i : -1;     /* MODE LPTn ,,P: endlos */
                yield();
                n = 0;
            }
        if ((st & 0x20) || !(st & 0x08))
            return i ? (int)i : -1;         /* Papierende, Fehler, aus   */
        p = MK_FP(sel, off);
        outb(base, p[i]);
        outb(base + 2, 0x0D);               /* Strobe (Init aus, Select) */
        outb(base + 2, 0x0C);
    }
    return (int)len;
}

static int sig_waiting(void)
{
    return (task[current].sig_pending & task[current].sig_mask) != 0;
}

/* Taste fuer die Sitzung s: aus der Ferne (VW_KEY) oder, wenn sie die
   Tastatur hat, von dort; -1 = keine. take = 0: nur ansehen */
static int ses_key(int s, int take)
{
    int k = vio_rkey(s, take);
    if (k < 0 && vio_fg() == s)
        k = take ? kbd_get() : kbd_peek();
    return k;
}

/* Ausgabe eines Programms. Schaut ein Wirt aus der Ferne zu (SSHSRV), geht
   sie zeilenweise und wartet auf ihn, damit keine Zeile ungesehen
   hinausrollt; hoechstens 2 s, falls er haengt */
static void con_tty(int s, unsigned sel, unsigned off, unsigned n)
{
    const char __far *p = MK_FP(sel, 0);
    unsigned k, w = 200;
    while (n && vio_remote(s)) {
        while (w && vio_rwait(s, 0) && !sig_waiting()) {
            sleep_ticks(1);
            w--;
        }
        for (k = 0; k < n && k < 80; )
            if (p[off + k++] == '\n')
                break;
        vio_tty(s, sel, off, k);
        vio_rwait(s, k == 80 || p[off + k - 1] == '\n');
        off += k;
        n -= k;
    }
    if (n)
        vio_tty(s, sel, off, n);
}

/* Zeile von der Tastatur (mit Echo), wie DOS beim Lesen von der Konsole */
static int con_read(unsigned sel, unsigned off, unsigned len)
{
    char cl[130];                       /* Kernelstapel (SS = DS): static
                                           teilten sich zwei Sitzungen, die
                                           zugleich lesen, einen Puffer  */
    int s = task[current].session, k;
    unsigned n = 0;

    if (task[current].nocon)
        return 0;                       /* DETACH: Dateiende wie NUL     */
    for (;;) {
        if ((k = ses_key(s, 1)) < 0) {
            if (sig_waiting())
                return 0;
            sleep_ticks(1);
            continue;
        }
        k &= 0xFF;
        if (k == 13) {
            cl[n++] = '\r';
            cl[n++] = '\n';
            vio_tty(s, KDATA, (unsigned)"\n", 1);
            break;
        }
        if (k == 26 && n == 0)
            return 0;                   /* Strg+Z: Dateiende            */
        if (k == 8) {
            if (n) {
                n--;
                vio_tty(s, KDATA, (unsigned)"\b \b", 3);
            }
        } else if (k >= 32 && n < sizeof(cl) - 2) {
            cl[n++] = (char)k;
            vio_tty(s, KDATA, (unsigned)&cl[n - 1], 1);
        }
    }
    if (n > len)
        n = len;
    far_copy(sel, off, KDATA, (unsigned)cl, n);
    return (int)n;
}

static int pipe_read(int k, unsigned sel, unsigned off, unsigned len)
{
    struct pipe *p = &pipes[files[k].pipe];
    unsigned n, first;

    while (!p->count) {
        if (!p->wr || sig_waiting())
            return 0;                   /* kein Schreiber mehr: Ende     */
        yield();
    }
    n = len < p->count ? len : p->count;
    first = PIPESZ - p->head;
    if (first > n)
        first = n;
    far_copy(sel, off, pipe_sel, files[k].pipe * PIPESZ + p->head, first);
    if (n > first)
        far_copy(sel, off + first, pipe_sel, files[k].pipe * PIPESZ, n - first);
    p->head = (p->head + n) % PIPESZ;
    p->count -= n;
    return (int)n;
}

static int pipe_write(int k, unsigned sel, unsigned off, unsigned len)
{
    struct pipe *p = &pipes[files[k].pipe];
    unsigned done = 0, n, tail, first;

    while (done < len) {
        if (!p->rd)
            return done ? (int)done : -1;   /* niemand liest mehr       */
        if (p->count == PIPESZ) {
            if (sig_waiting())
                return (int)done;
            yield();
            continue;
        }
        n = PIPESZ - p->count;
        if (n > len - done)
            n = len - done;
        tail = (p->head + p->count) % PIPESZ;
        first = PIPESZ - tail;
        if (first > n)
            first = n;
        far_copy(pipe_sel, files[k].pipe * PIPESZ + tail, sel, off + done, first);
        if (n > first)
            far_copy(pipe_sel, files[k].pipe * PIPESZ, sel, off + done + first, n - first);
        p->count += n;
        done += n;
    }
    return (int)done;
}

/* ---- Signale ----------------------------------------------------------
   Rahmen des laufenden FAPI-Aufrufs oben auf dem Kernelstack (start.asm,
   fapi_entry_): DI SI BP SP BX DX CX AX ES DS IP CS SP SS = 14 Worte. */
#define FRAME(t) ((unsigned short *)(kstk_off + (KSTACK - 14) * 2))   /* nur current */
/* darunter (6.6) PUSHAD/FS/GS: sig_frame (k2misc.c) sichert beides */

static unsigned sig_deliver(unsigned r)
{
    struct task *tk;
    unsigned short *fr;
    unsigned sig;

    if (current < 0)
        return r;
    tk = &task[current];
    fr = FRAME(current);
    if (tk->in_sig && fr[13] == TSIGSAVE(current)[13] && fr[12] >= TSIGSAVE(current)[12])
        tk->in_sig = 0;                         /* Handler per longjmp verlassen:
                                                   der Stapel ist wieder so weit
                                                   abgebaut wie vor dem Signal */
    if (tk->state == T_FREE || tk->in_sig || !tk->sig_tramp)
        return r;
    sig = tk->sig_pending & tk->sig_mask;
    if (!sig)
        return r;
    sig = (sig & SIG_SHUTDOWN) ? SIG_SHUTDOWN : SIG_BREAK;
    tk->sig_pending &= (unsigned char)~sig;
    sig_frame(current, 1);
    TSIGSAVE(current)[14] = (unsigned short)r;
    tk->in_sig = 1;
    fr[10] = tk->sig_tramp;                     /* IP: Weiche            */
    fr[11] = TSIGCS(current);                   /* CS, DS des Aufrufs von */
    fr[8] = fr[9] = TSIGDS(current);            /* DosSetSigHandler (NE, */
                                                /* GUI.EXE: mehrere Segmente) */
    return sig;                                 /* AX = Signal           */
}

/* Thread im Prozess des Aufrufers (THREAD_CREATE) -> Nummer oder FAPI_* */
static int sel_ok(int p, unsigned sel, unsigned char want)
{
    struct desc __far *d;
    if ((sel & 7) != 7 || (sel >> 3) >= LDTN(p))
        return 0;
    d = LDT(p, sel >> 3);
    return (d->access & 0x98) == want && (want == 0x98 || (d->access & 2));
}

static unsigned thread_create(unsigned usel, unsigned off)
{
    struct fapi_thread __far *a = MK_FP(usel, off);
    struct tss386 __far *ts;
    unsigned short *fr = FRAME(current);
    unsigned cs, ds, ss;
    int p = PR(current), t;
    unsigned char *b;

    if (task[p].v86 || !user_ok(usel, off, sizeof(*a), 0))
        return FAPI_ERROR;
    cs = a->cs ? a->cs : fr[11];
    ds = a->ds ? a->ds : usel;
    ss = a->ss ? a->ss : ds;
    if (!sel_ok(p, cs, 0x98) || !sel_ok(p, ds, 0x90) || !sel_ok(p, ss, 0x90))
        return FAPI_ERROR;
    if ((t = free_slot(NBOX, ntask)) < 0)
        return FAPI_ERR_FULL;
    if (slot_mem(t)) {
        task[t].hold = 0;
        return FAPI_ERR_FULL;
    }
    for (b = (unsigned char *)&task[t]; b < (unsigned char *)&task[t + 1]; b++)
        *b = 0;
    task[t].hold = SLOT_MARK;                   /* dmab_new kann schlafen */
    task[t].proc = (unsigned char)p;
    task[t].prty = task[p].prty;
    task[t].session = task[p].session;
    task[t].parent = p;
    far_copy(KDATA, (unsigned)task[t].name, KDATA, (unsigned)task[p].name,
             sizeof(task[t].name));
    task[t].lfn = task[p].lfn;
    task[t].nocon = task[p].nocon;
    task[t].bg = task[p].bg;
    TBORN(t) = get_ticks();
    if (kst_sel)                        /* PROCFS: STAT                  */
        pf_born(t);
    if (dmab_new(t)) {
        task[t].hold = 0;
        return FAPI_ERR_FULL;
    }
    ts = TSS(t);
    tss_init(t, paging_cr3());
    ts->cs = cs;
    ts->eip = a->ip;
    ts->ss = ss;
    ts->esp = a->sp;
    ts->ds = ts->es = ds;
    ts->ldt = LDT_SEL(p);
    ts->eflags = 0x0202;
    task[t].hold = 0;
    task[t].state = T_READY;
    return (unsigned)t;
}

static unsigned thread_fapi(unsigned usel, unsigned op, unsigned a)
{
    int t = (int)a;
    switch (op) {
    case THREAD_CREATE:
        return thread_create(usel, a);
    case THREAD_EXIT:
        if (!ISTHR(current)) {                  /* erster Thread: Prozess */
            task[current].rc = (unsigned char)a;
            proc_quit(current);
        }
        task_end(current);
        schedule_next();
        return 0;                               /* nie erreicht          */
    case THREAD_SELF:
        return (unsigned)current;
    }
    if (a >= NTASK || task[t].state == T_FREE || PR(t) != PR(current))
        return op == THREAD_STATE ? 0 : FAPI_ERROR;
    switch (op) {
    case THREAD_STATE:
        return task[t].state;
    case THREAD_SUSPEND:
    case THREAD_SUSPREQ:
        if (t == current)
            return FAPI_ERROR;
        if (task[t].state != T_READY || in_op(t)) {
            if (task[t].state == T_SUSP)
                return 0;
            if (op == THREAD_SUSPEND)
                return FAPI_ERR_INUSE;
            task[t].susp = 1;                   /* wartet im Kernel      */
            return 0;
        }
        task[t].state = T_SUSP;
        return 0;
    case THREAD_RESUME:
        task[t].susp = 0;
        if (task[t].state == T_SUSP)
            task[t].state = T_READY;
        return 0;
    }
    return FAPI_ERROR;
}

static unsigned fapi_inner(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                           unsigned a3);

/* Aufrufe, die weder Dateisystem noch Laufwerke, DMABUF, SCRATCH oder die
   statischen Puffer von fapi_inner beruehren: sie laufen auch, waehrend ein
   anderer Task in einem Treiber schlaeft. Alles andere nimmt die
   Kernelsperre (im Zweifel sperren). Lesen/Schreiben auf Konsole und Pipe
   gehoert dazu - sonst haelt ein GREP im Hintergrund jede Ausgabe auf. */
static int fapi_nolock(unsigned fn, unsigned a1)
{
    int k;
    switch (fn) {
    case FAPI_GETVERSION: case FAPI_VIOWRTSTR: case FAPI_VIOWRTSTRATT:
    case FAPI_VIOWRTTTY: case FAPI_VIOCLS: case FAPI_VIOSETMODE: case FAPI_VIOSETANSI:
    case FAPI_VIOSETLINES: case FAPI_VIOGETROWS: case FAPI_VIOSETCURPOS:
    case FAPI_KBDSHIFT: case FAPI_KBDCHARIN: case FAPI_KBDPEEK:
    case FAPI_KBDRATE: case FAPI_KBDGETLAYOUT: case FAPI_MEMINFO: case FAPI_GETARGS:
    case FAPI_QCHILDRC: case FAPI_QCURDISK:
    case FAPI_GETENV: case FAPI_ENVENTRY:    /* SETENV: fi_buf */
    case FAPI_GETDATETIME: case FAPI_SETDATETIME: case FAPI_SETSIGHANDLER:
    case FAPI_SIGRETURN: case FAPI_YIELD: case FAPI_SLEEP:
    case FAPI_SHUTDOWNHOLD: case FAPI_MOUOPEN: case FAPI_MOUREADEVENT:
    case FAPI_MOUSHOWPTR: case FAPI_CLIPPUT: case FAPI_CLIPGET:
    case FAPI_VIOGETBUF: case FAPI_VIOSHOWBUF: case FAPI_VIOWIN:
    case FAPI_VIOGETPHYSBUF: case FAPI_VIOSETPAL: case FAPI_VIOSETPLANE:
    case FAPI_VIOSETPAGE: case FAPI_AUDIO:     /* Ton wartet auf die Karte */
    case FAPI_QTICKS: case FAPI_NET:          /* Netz: eigene Sperren  */
    case FAPI_RANDOM: case FAPI_UFS:            /* UFS: eigenes Warten   */
    case FAPI_SEM:                              /* Semaphoren (sem.c)    */
    case FAPI_NPIPE:                            /* Named Pipes (npipe.c) */
    case FAPI_QUEUE: case FAPI_PRTY: case FAPI_TIMER:   /* ipc7.c       */
    case FAPI_CWAIT:
    case FAPI_BEEP:                             /* wartet die Tondauer   */
    /* 6.5 (docs/BIGLOCK.md): schlafen nie und fassen keinen Puffer des
       Kontexts (fi_buf, fi_u ...) an - ohne Sperre und ohne dass ein
       Task mitten in einer Operation dafuer seinen Stand tauschen muss */
    case FAPI_QHANDTYPE: case FAPI_SEEK: case FAPI_SEEKL:
    case FAPI_DUP: case FAPI_CACHEINFO:
        return 1;
    case FAPI_VIOSETGFX:                        /* einschalten holt den Puffer */
        return a1 == 0;                         /* ueber mem_get (Auslagern) */
    case FAPI_NBQ:                              /* NetBIOS-Dienst: nur das */
        return a1 == NBQ_GET;                   /* Warten auf Auftraege    */
    case FAPI_READ:
    case FAPI_WRITE:
        k = h2e(a1);
        return k >= 0 && (files[k].kind == OF_CON || files[k].kind == OF_PRD ||
                          files[k].kind == OF_PWR || files[k].kind == OF_SOCK ||
                          files[k].kind == OF_NPIPE);
    }
    return 0;
}

unsigned fapi_dispatch(unsigned fn, unsigned usel, unsigned a1, unsigned a2)
{
    /* viertes Argument (DX) sofort sichern: fapi_dx ist global, und beim
       Warten auf die Kernelsperre laufen andere Tasks, deren FAPI-Aufrufe
       es ueberschreiben (so bekam DosWrite die Laenge eines anderen) */
    unsigned a3 = fapi_dx, r;
    /* ifs_notready gehoert zum Kontext je Task, gilt also nur unter der
       Kernelsperre. Aufrufe ohne sie fassen kein Laufwerk an und duerfen
       ihn nicht lesen: er stand noch vom letzten Aufruf eines anderen
       Programms, und eine Wartezeit (DosQueue, FAPI_ERR_TIMEOUT), die
       genau dann ablief, meldete "nicht bereit" - der Programm-Manager
       beendete sich still, waehrend Excel lud und das ZIP-Laufwerk leer
       war (vom Nutzer gemeldet, 23.12.2026) */
    if (fapi_nolock(fn, a1)) {
        r = fapi_inner(fn, usel, a1, a2, a3);
        /* die ruhende Oberflaeche wartet an ihrer Schlange, nicht in
           sleep_ticks (5.x: verzoegerte Daten blieben liegen, bis
           wieder jemand auf eine Datei zugriff, 23.12.2026). Auch der
           abgegebene Cache waechst nur hier wieder (28.12.2026) */
        if (fn == FAPI_QUEUE && r && (bc_due() || sa_due() || bc_short()))
            idle_write();
    } else {
        klock_enter();
        ifs_notready = 0;
        r = fapi_inner(fn, usel, a1, a2, a3);
        if (ifs_notready && r >= FAPI_ERR_FIRST)
            r = FAPI_ERR_NOTREADY;      /* Diskettenlaufwerk leer        */
        if (bc_late())                  /* Frist um: verzoegerte Daten,  */
            bc_flush_some(4);           /* je Aufruf ein Stueck (Phase 6:
                                           sonst schreibt ein Task, der nur
                                           den Prompt will, fuer alle)   */
        fd_sync_own();                  /* Spurpuffer der Diskette: nach */
        klock_leave();                  /* jedem Aufruf auf der Scheibe  */
    }
    if (kst_sel && (fn == FAPI_READ || fn == FAPI_WRITE))
        pf_io(fn == FAPI_WRITE, r);     /* PROCFS: <Nr>\\IO               */
    if (kbd_break_req || kbd_switch_req || kbd_tm_req || reboot_count || resched_req ||
        get_ticks() - slice_start >= SLICE ||
        ((unsigned char)ticks != prio_t && prio_due())) {
        task[current].wake = 0;
        schedule_next();                /* Zeitscheibe um: andere zuerst */
    }
    /* PROC_KILL kam mitten im Aufruf: jetzt selbst gehen. kill_pending wartet,
       bis im ganzen System niemand in einer Plattenoperation steht - lasen
       mehrere vom Netzlaufwerk, kam dieser Moment nie (31.12.2026)      */
    if (task[PR(current)].kill_req == 1)
        cur_kill();
    if (task[current].susp) {           /* THREAD_SUSPREQ kam im Aufruf  */
        task[current].susp = 0;
        task[current].state = T_SUSP;
        schedule_next();
    }
    return sig_deliver(r);
}

int __far fat_geom(int d, unsigned *spc, unsigned long *clusters);
static unsigned char fapi_kcall;        /* box_fapi: Puffer des Kernels */
/* Puffer von fapi_inner: gehoeren zum Kontext je Task (Phase 6); die der
   einzelnen Faelle teilen sich eine Union (nie gleichzeitig) */
static char fi_buf[FAPI_PATHLEN], fi_canon[IFS_PATHLEN];
static struct ifs_dirent fi_de;
static union {
    char canon2[IFS_PATHLEN];
    struct { char real[IFS_PATHLEN]; struct ifs_dirent jde; } r;
    unsigned long kb[4];                /* Bytes, KB, Cluster, Sektoren je */
    struct { char lb[12], nl[12]; unsigned long ser; } l;
    unsigned long ns;
    unsigned short hh[2];
    struct { char qb[IFS_PATHLEN + 2], cw[IFS_PATHLEN], uc[IFS_PATHLEN]; } q;
} fi_u;
#define buf fi_buf
#define canon fi_canon
#define de fi_de
static unsigned drv_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);
static unsigned loop_glue(unsigned usel, unsigned a1, unsigned a2, unsigned a3);

/* EXECPGM: Programm aus buf starten; die Angaben fuer task_create erst hier
   in die gemeinsamen Variablen (auf dem Weg hierher kann der Aufruf
   schlafen, und ein anderer Start setzte sie um) */
static int exec_new(int session, int parent, int nocon, unsigned eo, unsigned ev)
{
    exec_nocon = (unsigned char)nocon;
    exec_env = eo;
    exec_envsel = ev;
    return task_create(buf, session, parent, current);
}

static unsigned fapi_inner(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                           unsigned a3)
{
    int row, col, s = task[current].session, t, k;
    int d;

    if (fapi_kcall)
        fapi_kcall = 0;                         /* gilt nur fuer diesen Aufruf:
                                                   schlaeft er, saehe ihn sonst
                                                   der naechste Task          */
    else
        usel |= 3;                              /* Aufrufer ist Ring 3  */
    switch (fn) {
    case FAPI_GETVERSION:
        return FAPI_VERSION;

    case FAPI_VIOWRTSTR:
    case FAPI_VIOWRTSTRATT:
        if (!sel_readable(usel))
            return FAPI_ERROR;
        row = a2 >> 8;
        col = a2 & 0xFF;
        if (row >= vio_rows(s) || col >= SCOLS)
            return FAPI_ERROR;
        vio_str(s, row, col, usel, a1, sel_limit(usel),
                fn == FAPI_VIOWRTSTR ? 0x07 : (unsigned char)a3);
        return 0;

    case FAPI_VIOWRTTTY:
        if (!user_ok(usel, a1, a2, 0))
            return FAPI_ERROR;
        con_tty(s, usel, a1, a2);
        return 0;

    case FAPI_VIOCLS:
        vio_cls(s);
        return 0;

    case FAPI_VIOSETANSI:
        return (unsigned)vio_ansi(s, a1);

    case FAPI_VIOSETMODE:
        vio_setmode(s, (int)a1, current);
        return vio_rows(s);

    case FAPI_VIOSETLINES:
        k = vio_setlines(s, (int)a1);
        return k < 0 ? FAPI_ERROR : (unsigned)k;

    case FAPI_VIOGETROWS:
        return vio_rows(s);

    case FAPI_SHUTDOWNHOLD:                     /* nur waehrend SHUTDOWN */
        if (!going_down || !(task[PR(current)].sig_mask & SIG_SHUTDOWN))
            return FAPI_ERROR;
        task[PR(current)].hold = 1;
        vio_focus(s);
        return 0;

    case FAPI_VIOSETCURPOS:
        if (a1 == 0xFFFE)                       /* fragen (OS/2-Schicht)  */
            return vio_getcur(s);
        vio_setcur(s, a1 >> 8, a1 & 0xFF);
        return 0;

    case FAPI_KBDSHIFT:
        return a1 ? kbd_lsh : kbd_shift();      /* 1: bei der letzten Taste */

    case FAPI_KBDRATE:
        return kbd_rate(a1);

    case FAPI_KBDCHARIN:
        if (task[current].nocon)
            return FAPI_ERR_NOCON;              /* DETACH: keine Tastatur */
        for (;;) {
            if ((k = ses_key(s, 1)) >= 0)
                return k;
            if (task[current].sig_pending & task[current].sig_mask)
                return 0;                       /* Signal: Zustellung    */
            sleep_ticks(1);                     /* bis zur naechsten Taste */
        }

    case FAPI_KBDPEEK:
        if (!task[current].nocon && (k = ses_key(s, 0)) >= 0)
            return k;
        return 0;

    case FAPI_MEMINFO: {
        struct fapi_meminfo __far *p;
        unsigned long tk = mem_ram_kb(), fk = mem_free_kb();
        if (a2 > sizeof(*p))
            a2 = sizeof(*p);
        if (!user_ok(usel, a1, a2 >= MEMINFO_V60 ? a2 : 10, 1))
            return FAPI_ERROR;
        p = MK_FP(usel, a1);
        p->total_kb = tk > 0xFFFFUL ? 0xFFFF : (unsigned)tk;   /* alte Programme */
        p->free_kb = fk > 0xFFFFUL ? 0xFFFF : (unsigned)fk;
        p->kernel_kb = (unsigned)((KDATA_LIN + kdata_size - KCODE_LIN + 1023) >> 10) -
                       (kinit_pg << 2) + k3_kb; /* Startcode frei (ITEXT),
                                                   Box-Code (boxcode.c) */
        {   /* Programmbereich: nur vorhandene Seiten zaehlen */
            unsigned long a = alloc_units, i = image_units, n = sa_lazy + sa_swp;
            if (a >= n)
                a -= n;
            else {
                i -= n - a;
                a = 0;
            }
            p->apps_kb = (unsigned)i * 4;
            p->alloc_kb = (unsigned)a * 4;
        }
        if (a2 >= MEMINFO_V60) {        /* 6.0: CX = Groesse, 32 Bit    */
            p->total_kb32 = tk;
            p->free_kb32 = fk;
        }
        if (a2 >= MEMINFO_V60B)
            p->box_kb = box_pages() << 2;
        if (a2 >= MEMINFO_V61)
            swap_info(&p->swap_kb, &p->swapped_kb);
        if (a2 >= MEMINFO_V65)
            mem_detail(p);                      /* k2misc.c: Gruppen (MEM) */
        return 0;
    }

    case FAPI_ALLOCSEG:
        return seg_alloc(current, a1);

    case FAPI_FREESEG:
        a2 = seg_free(current, a1);
        x_touch(PR(current), a1 >> 3);
        return a2;

    case FAPI_EXECPGM:
        if (user_str(usel, a1, buf, sizeof(buf)))
            return EXEC_ERR_NOTFOUND;
        d = (int)a3;                            /* eigene Umgebung (6.8): */
        row = a2 & EXEC_ENV ? usel : 0;         /* bis exec_new hier - die */
                                                /* Wege dahin schlafen     */
        a3 = a2 & EXEC_PID;                     /* PID zurueck (6.6)     */
        a2 &= ~(EXEC_PID | EXEC_ENV);
        if ((a2 & ~EXEC_REMOTE) == EXEC_WINDOW) {
            a3 = a2 & EXEC_REMOTE;              /* Wirt in der Ferne (6.9) */
            a2 = EXEC_WINDOW;
        }
        if (a2 == EXEC_SYNC && (dos_session & DS_SESSION) && dos_cmd(buf))
            a2 = EXEC_ASYNC;                    /* DOSSTART=SESSION      */
        if (a2 == EXEC_ASYNC || a2 == EXEC_WINDOW) {
            int ns = vio_open("");
            if (ns < 0) {                       /* Bildschirmpuffer: wie  */
                pg_t u = mem_get(PAGES(SBYTES)); /* fuer Programme Platz  */
                if (!u)                         /* schaffen (bis 6.7 kam  */
                    return EXEC_ERR_NOMEM;      /* bei 4 MB neben einer   */
                mem_free(u, PAGES(SBYTES));     /* DOS-Box kein zweites   */
                if ((ns = vio_open("")) < 0)    /* Fenster mehr)          */
                    return EXEC_ERR_NOMEM;
            }
            k = vio_setlines(s, 0);             /* Zeilenzahl erben     */
            cp_ses[ns] = cp_ses[s];             /* ... und Codepage     */
            if (k > 25)
                vio_setlines(ns, k);
            t = exec_new(ns, -1, 0, d, row);
            if (t < 0) {
                vio_close(ns);
                return -t;
            }
            vio_title(ns, task[t].name);
            if (a2 == EXEC_WINDOW) {            /* 6.6: im Fenster der GUI */
                vio_winexec(ns, current, a3 ? -1 : s);
                return 0x8000 | ns;
            }
            vio_focus(ns);
            return a3 ? EXEC_PIDRET | (t + 1) : 0;
        }
        if (a2 == EXEC_REPLACE) {               /* wie execve            */
            int me = PR(current);
            t = exec_new(s, task[me].parent, 0, d, row);
            if (t < 0)
                return -t;
            task[t].bg = task[me].bg;           /* Pipe-Teil bleibt einer */
            task[me].bg = 1;                    /* Aufrufer nicht wecken  */
            task[me].parent = -2;               /* Sitzung nicht schliessen
                                                   (t lebt darin)         */
            proc_quit(me);
            return 0;                           /* nie erreicht          */
        }
        if (a2 == EXEC_SYNC && !row && box_reuse(buf, s) >= 0) {
            task[current].state = T_WAIT;       /* geparkte Box macht's  */
            schedule_next();
            return 0;
        }
        t = exec_new(s, current, a2 == EXEC_DETACH, d, row);
        if (t < 0)
            return -t;
        if (a2 == EXEC_BG || a2 == EXEC_DETACH) {                    /* Pipe: nicht warten    */
            task[t].bg = a3 ? 2 : 1;            /* 2: Ende fuer FAPI_CWAIT */
            return a3 ? EXEC_PIDRET | (t + 1) : 0;
        }
        task[current].state = T_WAIT;           /* bis das Kind endet   */
        schedule_next();
        return 0;

    case FAPI_GETARGS:
        if (!user_ok(usel, a1, FAPI_ARGLEN, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, TD_SEL(PR(current)), TD_ARGS, FAPI_ARGLEN);
        return 0;

    case FAPI_OPEN:
        if (user_str(usel, a1, buf, sizeof(buf)))
            return FAPI_ERROR;
        if ((buf[0] == '\\' || buf[0] == '/') && (t = (int)np_open(buf)) != (int)0xFFFE)
            return (unsigned)t;                 /* \PIPE\name (npipe.c)  */
        if (resolve(current, buf, &d, canon))
            return FAPI_ERROR;
        if ((t = dev_name(canon)) != 0)
            return dev_open(t);
        if (((a2 & 3) ? in_use(d, canon, 0) : open_for_write(d, canon)) ||
            mod_same(d, canon, a2 & 3))
            return FAPI_ERR_INUSE;
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        ifs_share = (unsigned char)((a2 & 3 ? 2 : 0) | (a2 & OPEN_SHARE_MASK));
        t = ifs_open(d, canon, &files[k].f);
        ifs_share = 0x80;
        if (t) {
            files[k].refs = 0;
            files[k].owner = -1;
            return t == IFS_INUSE ? FAPI_ERR_INUSE : FAPI_ERROR;
        }
        if (a2 & 3) {                           /* OPEN_RW               */
            if (files[k].f.attr & (ATTR_RO | ATTR_DIR)) {
                files[k].refs = 0;
                files[k].owner = -1;
                return FAPI_ERR_DENIED;
            }
            files[k].f.flags |= IFS_F_WRITE;
        }
        far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)canon, IFS_PATHLEN);
        of_wsee(k);
        return k + HBASE;

    case FAPI_CREATE:
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve(current, buf, &d, canon))
            return FAPI_ERROR;
        if ((t = dev_name(canon)) != 0)
            return dev_open(t);
        if (res_name(canon))
            return FAPI_ERR_DENIED;             /* CON, COM5 ... als Datei */
        if (in_use(d, canon, 0) || mod_same(d, canon, 1))
            return FAPI_ERR_INUSE;
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        ifs_share = (unsigned char)(2 | (a2 & OPEN_SHARE_MASK));
        if ((a2 & 1) && (t = ifs_open(d, canon, &files[k].f)) == 0) {
            ifs_share = 0x80;
            if (files[k].f.attr & (ATTR_RO | ATTR_DIR)) {   /* anhaengen (>>) */
                files[k].refs = 0;
                files[k].owner = -1;
                return FAPI_ERR_DENIED;
            }
            files[k].f.flags |= IFS_F_WRITE;
            files[k].pos = files[k].f.size;
        } else if ((a2 & 1) && t == IFS_INUSE) {        /* Netz: anderer   */
            ifs_share = 0x80;                           /* Rechner hat sie */
            files[k].refs = 0;
            files[k].owner = -1;
            return FAPI_ERR_INUSE;
        } else if (set_orig(buf), t = ifs_create(d, canon, &files[k].f), ifs_orig[0] = 0,
                   ifs_share = 0x80, t != 0) {
            files[k].refs = 0;
            files[k].owner = -1;
            return ifs_err(t);
        }
        far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)canon, IFS_PATHLEN);
        of_wsee(k);
        return k + HBASE;

    case FAPI_WRITE:
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        if (a3 > 0x7FFF)
            a3 = 0x7FFF;
        if (!user_ok(usel, a2, a3, 0))
            return FAPI_ERROR;
        switch (files[k].kind) {
        case OF_CON:
            con_tty(s, usel, a2, a3);
            return a3;
        case OF_PWR:
            t = pipe_write(k, usel, a2, a3);
            return t < 0 ? FAPI_ERROR : (unsigned)t;
        case OF_PRD:
            return FAPI_ERROR;
        case OF_DASD:
            t = of_werr(k, dasd_rw(k, usel, a2, a3, 1));
            return t < 0 ? ifs_err(t) : (unsigned)t;
        case OF_NUL:
            return a3;
        case OF_LPT:
            t = lpt_write(k, usel, a2, a3);
            return t < 0 ? FAPI_ERR_NOTREADY : (unsigned)t;
        case OF_COM:
            t = com_io(k, usel, a2, a3, 1);
            return t < 0 ? FAPI_ERR_NOTREADY : (unsigned)t;
        case OF_SOCK:
            return net_srw((unsigned)files[k].f.first, 1, usel, a2, a3);
        case OF_NPIPE:
            return np_rw((unsigned)files[k].f.first, files[k].pipe, 1, usel, a2, a3);
        }
        /* erst die Laufwerkssperre, dann die Stelle lesen: teilen sich zwei
           Tasks einen Eintrag (DETACH mit Umleitung), schrieb der, der in
           VLOCK gewartet hatte, sonst an der alten Stelle ueber den anderen */
        vol_lock(files[k].f.drive);
        t = files[k].posh ? IFS_FULL :
            ifs_write(&files[k].f, files[k].pos, usel, a2, a3);
        of_sync(k);
        if (t >= 0)
            t = of_werr(k, t);          /* verzoegert: jetzt melden      */
        if (t < 0)                      /* (nicht "Datei nicht gefunden"; nur
                                           zum Lesen offen: FAPI_ERROR)   */
            return ifs_err(t == IFS_ERR && (files[k].f.flags & IFS_F_WRITE) ? IFS_WERR : t);
        files[k].pos += t;
        return t;

    case FAPI_DELETE:
    case FAPI_MKDIR:
    case FAPI_RMDIR:
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve(current, buf, &d, canon))
            return FAPI_ERROR;
        if (fn != FAPI_MKDIR && (in_use(d, canon, fn == FAPI_RMDIR) ||
                                 fn == FAPI_DELETE && mod_same(d, canon, 1)))
            return FAPI_ERR_INUSE;
        if (fn == FAPI_MKDIR && res_name(canon))
            return FAPI_ERR_DENIED;
        t = fn == FAPI_DELETE ? ifs_remove(d, canon) :
            fn == FAPI_MKDIR  ? (set_orig(buf), ifs_mkdir(d, canon)) : ifs_rmdir(d, canon);
        ifs_orig[0] = 0;
        return t ? ifs_err(t) : 0;

    case FAPI_MOVE: {
        int d2;
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve(current, buf, &d, canon) ||
            user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d2, fi_u.canon2) || d != d2)
            return FAPI_ERROR;
        if (path_in(fi_u.canon2, canon) && !scmp_eq(canon, fi_u.canon2))
            return FAPI_ERROR;                  /* in sich selbst (gleicher
                                                   Pfad: nur Schreibung) */
        if (in_use(d, canon, 1) || fat_same(d, canon, 1))
            return FAPI_ERR_INUSE;
        if (res_name(fi_u.canon2))
            return FAPI_ERR_DENIED;
        set_orig(buf);                          /* Ziel in Originalschreibung */
        t = ifs_move(d, canon, fi_u.canon2);
        ifs_orig[0] = 0;
        return t ? ifs_err(t) : 0;
    }

    case FAPI_COMCTL: {                         /* MODE COMn / LPTn      */
        struct fapi_comcfg __far *cf;
        unsigned n = a1 & 0x0F, base;
        int lpt = (a1 & 0x10) != 0;
        if (!user_ok(usel, a2, sizeof(*cf), 1) || n > (lpt ? 2u : 8u))
            return FAPI_ERROR;
        cf = MK_FP(usel, a2);
        if (!lpt)
            return n > 3 ? comx_ctl(n, usel, a2, a3) : comi_ctl(n, usel, a2, a3);
        base = lptx_ok(n) ? 0 : bios_ports[4 + n];
        if (!base && !lptx_ok(n))
            return FAPI_ERROR;
        if (a3)
            lpt_retry[n] = cf->retry;
        cf->retry = lpt_retry[n];
        cf->lsr = (unsigned char)(base ? inb(base + 1) : lptx_stat(n));     /* Druckerstatus */
        cf->msr = 0;
        cf->base = base;
        return 0;
    }

    case FAPI_VESA:
        if (!user_ok(usel, a3, sizeof(struct fapi_vesamode), 1))
            return FAPI_ERROR;
        return vesa_fapi(s, current, a1, a2, MK_FP(usel, a3));
    case FAPI_BUSINFO:
        if (a1 == BUS_PCI) {
            if (!user_ok(usel, a3, sizeof(struct fapi_pcidev), 1) ||
                pci_info(a2, MK_FP(usel, a3)))
                return FAPI_ERROR;
            return 0;
        }
        if (a1 == BUS_PNP) {
            if (!user_ok(usel, a3, sizeof(struct fapi_pnpdev), 1) ||
                pnp_info(a2, MK_FP(usel, a3)))
                return FAPI_ERROR;
            return 0;
        }
        if (a1 == BUS_RES) {
            struct fapi_res __far *r = MK_FP(usel, a3);
            unsigned ty, st, ln;
            int dv;
            if (!user_ok(usel, a3, sizeof(struct fapi_res), 1) ||
                (dv = res_get(a2, &ty, &st, &ln)) < 0)
                return FAPI_ERROR;
            r->type = (unsigned char)ty;
            r->rsv = 0;
            r->start = st;
            r->len = ln;
            for (k = 0; k < 12 && drv_name(dv)[k]; k++)
                r->owner[k] = drv_name(dv)[k];
            r->owner[k] = 0;
            return 0;
        }
        return FAPI_ERROR;

    case FAPI_PROC: {                           /* Taskmanager           */
        struct fapi_proc __far *pi = MK_FP(usel, a3);
        if (a1 == PROC_FILES)                   /* LSOF (oflist.c)       */
            return user_ok(usel, a3, sizeof(struct fapi_ofile), 1) ?
                   of_list(a2, (struct fapi_ofile __far *)pi) : FAPI_ERROR;
        if (a2 >= NTASK)
            return FAPI_ERROR;
        t = (int)a2;
        if (a1 == PROC_INFO || a1 == PROC_INFO2 || a1 == PROC_INFO3) {
            unsigned long nw = get_ticks();
            if (!user_ok(usel, a3, a1 == PROC_INFO3 ? sizeof(struct fapi_proc3) :
                                   a1 == PROC_INFO2 ? sizeof(struct fapi_proc2) :
                                   sizeof(struct fapi_proc), 1))
                return FAPI_ERROR;
            if (a1 == PROC_INFO3)
                proc_mem(t, (struct fapi_proc3 __far *)pi);
            proc_fill(t, pi, a1 != PROC_INFO,
                      (ISTHR(t) ? 3 : !task[t].v86 ? 0 : park_owner[t] ? 2 : 1) |
                      ((t == current ? PROC_SELF : 0) |
                       (proc_prot(t) ? PROC_PROT : 0)) << 8,
                      nw, t == current ? nw - slice_start : 0);
            return 0;
        }
        if (a1 != PROC_KILL || task[t].state == T_FREE)
            return FAPI_ERROR;
        t = PR(t);                              /* Thread: ganzer Prozess */
        if (proc_prot(t))
            return FAPI_ERR_DENIED;
        if (pin_op(t, current)) {               /* mitten in einer Platten- */
            task[t].kill_req |= 1;      /* operation: danach       */
            kill_any = 1;
            return 0;
        }
        RCAB(t) = 0x1FF;                       /* wie Strg+C            */
        task_end(t);                            /* Kernelsperre haben wir */
        return 0;
    }

    case FAPI_SYSINFO:
        if (!user_ok(usel, a1, sizeof(struct fapi_sysinfo), 1))
            return FAPI_ERROR;
        sys_info2(MK_FP(usel, a1), ~pic_mask & ~4u, a2 == 1);  /* k2misc.c; 1: ohne BIOS-Texte */
        return 0;

    case FAPI_SUBST: {                          /* SUBST X: Pfad / X: /D */
        if (a1 >= NDRIVE || IS_PRE(a1) || vol_present(a1))
            return FAPI_ERROR;                  /* echtes Laufwerk       */
        if (!a2) {                              /* aufheben              */
            if (subst_drv[a1] < 0)
                return FAPI_ERROR;
            for (k = 0; k < NTASK; k++)
                if (task[k].state != T_FREE && task[PR(k)].drive == a1)
                    return FAPI_ERR_INUSE;      /* aktuelles Laufwerk    */
            for (k = 0; k < NTASK; k++)         /* gemerkte Verzeichnisse */
                if (task[k].state != T_FREE) {  /* gehoeren zum alten Ziel */
                    char __far *oc = dcwd(k, (int)a1, 0);
                    if (oc)
                        oc[-1] = (char)0xFF;
                }
            subst_drv[a1] = -1;
            return 0;
        }
        if (subst_drv[a1] >= 0 || !pt_get() ||
            user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d, fi_u.r.real) || !ifs_isdir(d, fi_u.r.real))
            return FAPI_ERROR;
        if (fi_u.r.real[1] == 0)
            fi_u.r.real[0] = 0;                        /* Stamm: leerer Vorsatz */
        far_copy(pt_sel, a1 * IFS_PATHLEN, KDATA, (unsigned)fi_u.r.real, IFS_PATHLEN);
        subst_drv[a1] = (signed char)d;
        return 0;
    }

    case FAPI_JOIN: {                           /* JOIN X: Pfad / X: /D  */
        if (a1 >= (a2 ? NDRIVE : NVOL) || a1 == VOL_HID || IS_PRE(a1))
            return FAPI_ERROR;
        if (!a2) {                              /* aufheben              */
            if (join_drv[a1] < 0)
                return FAPI_ERROR;
            for (k = 0; k < NTASK; k++)         /* steht jemand darin?   */
                if (task[k].state != T_FREE && join_under(task[PR(k)].drive, TCWD(k), a1))
                    return FAPI_ERR_INUSE;
            for (k = 1; k < NFILE; k++)         /* offene Dateien dort?  */
                if (of_vol(k) == (int)a1)
                    return FAPI_ERR_INUSE;
            join_drv[a1] = -1;
            return 0;
        }
        if (join_drv[a1] >= 0 || !pt_get() || !vol_present(a1) || !vol[a1].used || a1 == sys_drive ||
            subst_drv[a1] >= 0)
            return FAPI_ERROR;
        for (k = 0; k < NDRIVE; k++)            /* traegt selbst einen JOIN */
            if (join_drv[k] == (signed char)a1 || (subst_drv[k] == (signed char)a1))
                return FAPI_ERR_INUSE;
        for (k = 0; k < NTASK; k++)
            if (task[k].state != T_FREE && task[PR(k)].drive == a1)
                return FAPI_ERR_INUSE;          /* aktuelles Laufwerk    */
        for (k = 1; k < NFILE; k++)             /* offene Dateien dort?  */
            if (of_vol(k) == (int)a1)
                return FAPI_ERR_INUSE;
        if (user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d, fi_u.r.real) || d == (int)a1 || d >= NDRIVE || !fi_u.r.real[1])
            return FAPI_ERROR;                  /* nicht der Stamm       */
        if (!ifs_isdir(d, fi_u.r.real)) {              /* fehlt: anlegen        */
            set_orig(buf);
            if (ifs_mkdir(d, fi_u.r.real) || !ifs_isdir(d, fi_u.r.real))
                return FAPI_ERROR;
        }
        for (k = 0; ifs_readdir(d, fi_u.r.real, k, &fi_u.r.jde) == 0; k++)
            if (!(fi_u.r.jde.name[0] == '.' && (!fi_u.r.jde.name[1] ||
                  (fi_u.r.jde.name[1] == '.' && !fi_u.r.jde.name[2]))))
                return FAPI_ERR_DENIED;         /* nicht leer            */
        for (k = 0; fi_u.r.real[k]; k++)
            fi_u.r.real[k] = up(fi_u.r.real[k]);
        far_copy(join_sel, JOIN_OFF + a1 * IFS_PATHLEN, KDATA, (unsigned)fi_u.r.real, IFS_PATHLEN);
        join_drv[a1] = (signed char)d;
        return 0;
    }

    case FAPI_CACHEINFO: {
        struct fapi_cacheinfo __far *ci;
        if (!user_ok(usel, a1, a2 >= sizeof(*ci) ? sizeof(*ci) : CACHEINFO_V50, 1))
            return FAPI_ERROR;
        ci = MK_FP(usel, a1);
        cache_info(ci, a2);
        return 0;
    }

    case FAPI_QJOIN: {                          /* -> "C:\CDROM"         */
        char __far *jp;
        if (a1 >= NVOL || join_drv[a1] < 0 || !user_ok(usel, a2, IFS_PATHLEN + 2, 1))
            return FAPI_ERROR;
        jp = MK_FP(join_sel, JOIN_OFF + a1 * IFS_PATHLEN);
        buf[0] = (char)('A' + join_drv[a1]);
        buf[1] = ':';
        for (k = 0; jp[k] && k < IFS_PATHLEN - 1; k++)
            buf[2 + k] = jp[k];
        buf[2 + k] = 0;
        far_copy(usel, a2, KDATA, (unsigned)buf, k + 3);
        return 0;
    }

    case FAPI_QSUBST: {                         /* -> "C:\DOS"         */
        char __far *pre;
        if (a1 >= NDRIVE || subst_drv[a1] < 0 || !user_ok(usel, a2, IFS_PATHLEN + 2, 1))
            return FAPI_ERROR;
        pre = MK_FP(pt_sel, a1 * IFS_PATHLEN);
        buf[0] = (char)('A' + subst_drv[a1]);
        buf[1] = ':';
        for (k = 0; pre[k] && k < IFS_PATHLEN - 1; k++)
            buf[2 + k] = pre[k];
        if (!k)
            buf[2 + k++] = '\\';
        buf[2 + k] = 0;
        far_copy(usel, a2, KDATA, (unsigned)buf, k + 3);
        return 0;
    }

    case FAPI_FREESPACE: {
        k = (a1 & FREESPACE_GEO) ? 14 : (a1 & FREESPACE_KB) ? 8 : 4;
        a1 &= 0xFF;
        if (a1 >= NDRIVE || join_hidden(a1) || !user_ok(usel, a2, k, 1) || ifs_space(subst_real(a1), fi_u.kb))
            return FAPI_ERROR;
        if (k == 14 && fat_geom(subst_real(a1), (unsigned *)&fi_u.kb[3], &fi_u.kb[2]))
            fi_u.kb[2] = 0, *(unsigned *)&fi_u.kb[3] = 0;
        far_copy(usel, a2, KDATA, (unsigned)fi_u.kb, k);
        return 0;
    }

    case FAPI_READ:
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        if (a3 > 0x7FFF)
            a3 = 0x7FFF;
        if (!user_ok(usel, a2, a3, 1))
            return FAPI_ERROR;
        switch (files[k].kind) {
        case OF_CON:
            return (unsigned)con_read(usel, a2, a3);
        case OF_PRD:
            return (unsigned)pipe_read(k, usel, a2, a3);
        case OF_PWR:
            return FAPI_ERROR;
        case OF_DASD:
            t = dasd_rw(k, usel, a2, a3, 0);
            return t < 0 ? FAPI_ERROR : (unsigned)t;
        case OF_NUL:
        case OF_LPT:
            return 0;                       /* nichts zu lesen           */
        case OF_COM:
            return (unsigned)com_io(k, usel, a2, a3, 0);
        case OF_SOCK:
            return net_srw((unsigned)files[k].f.first, 0, usel, a2, a3);
        case OF_NPIPE:
            return np_rw((unsigned)files[k].f.first, files[k].pipe, 0, usel, a2, a3);
        }
        t = of_read(k, usel, a2, a3);
        return t >= 0 ? t : t == IFS_LOCKED ? FAPI_ERR_LOCKED : FAPI_ERROR;

    case FAPI_CLOSE:
        if (a1 < HBASE) {                       /* Standard-Handle: wieder Konsole */
            of_release(task[PR(current)].std[a1]);
            task[PR(current)].std[a1] = CONS;
            return 0;
        }
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        hnd_drop(k);
        t = 0;
        if (files[k].refs == 1 && files[k].kind == OF_FILE) {
            t = of_werr(k, ifs_close(&files[k].f)); /* Fehler melden koennen */
            files[k].kind = OF_CON + 1;         /* nicht noch einmal     */
        }
        of_release(k);
        return t ? ifs_err(t) : 0;

    case FAPI_QHANDTYPE:
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        return files[k].kind == OF_CON ? HT_CONSOLE :
               files[k].kind == OF_FILE ? HT_FILE :
               files[k].kind == OF_NPIPE ? HT_PIPE :
               files[k].kind >= OF_LPT ? HT_DEVICE :
               files[k].kind == OF_DASD ? HT_DRIVE : HT_PIPE;

    case FAPI_SETFINFO: {
        struct fapi_finfo __far *fi;
        if (user_str(usel, a1, buf, sizeof(buf)) || resolve(current, buf, &d, canon) ||
            !user_ok(usel, a2, sizeof(*fi), 0))
            return FAPI_ERROR;
        if (in_use(d, canon, 0))
            return FAPI_ERR_INUSE;      /* offene Datei: Eintrag gehoert ihr */
        fi = MK_FP(usel, a2);
        t = ifs_setinfo(d, canon, fi->mask, fi->attr, fi->date, fi->time);
        return t ? ifs_err(t) : 0;
    }

    case FAPI_SETDATETIME: {
        unsigned short __far *p;
        if (!user_ok(usel, a1, 4, 0))
            return FAPI_ERROR;
        p = MK_FP(usel, a1);
        return rtc_set(p[0], p[1]) ? FAPI_ERROR : 0;
    }

    case FAPI_LABEL: {
        struct fapi_label __far *fl;
        if (!a3)                                /* lesen: SUBST-Ziel     */
            a1 = subst_real(a1);
        if (a1 >= NDRIVE || IS_PRE(a1) || !vol_present(a1) || join_hidden(a1) ||
            !user_ok(usel, a2, sizeof(*fl), 1))
            return FAPI_ERROR;
        if (a3 && user_str(usel, a3, fi_u.l.nl, sizeof(fi_u.l.nl)))
            return FAPI_ERROR;
        if (vol[a1].drv == &mod_driver && mod_mount(a1) && blk_nomedia(vol[a1].blk))
            return FAPI_ERROR;                  /* keine CD: "nicht bereit" */
        t = ifs_label(a1, fi_u.l.lb, &fi_u.l.ser, a3 ? fi_u.l.nl : 0);
        if (t)
            return ifs_err(t);
        fl = MK_FP(usel, a2);
        far_copy(usel, a2, KDATA, (unsigned)fi_u.l.lb, 12);
        fl->serial = fi_u.l.ser;
        return 0;
    }

    case FAPI_FHINFO: {                 /* wie DosQ/SetFileInfo (6.6) */
        struct fapi_fhinfo __far *fh;
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_FILE || a3 > 1 ||
            !user_ok(usel, a2, sizeof(*fh), !a3))
            return FAPI_ERROR;
        fh = MK_FP(usel, a2);
        if (a3)                                 /* beim Schliessen        */
            return kf_hmeta(a1, (fh->mask & 2) >> 1 | (fh->mask & 1) << 1,
                            fh->attr, fh->date, fh->time) ? FAPI_ERROR : 0;
        fh->date = fh->time = 0;
        if (files[k].f.flags & IFS_F_TIME) {    /* schon gesetzt          */
            fh->date = (unsigned)(files[k].f.fsdata >> 16);
            fh->time = (unsigned)files[k].f.fsdata;
        } else {                                /* Eintrag im Verzeichnis */
            far_copy(KDATA, (unsigned)canon, FP_SEG(files), FP_OFF(files[k].path), IFS_PATHLEN);
            for (t = row = 0; canon[t]; t++)
                if (canon[t] == '\\')
                    row = t;                    /* letzter Trenner        */
            scopy(fi_buf, canon + row + 1, sizeof(fi_buf));
            canon[row ? row : 1] = 0;
            for (col = 0; de.sname[0] = 0, ifs_readdir(files[k].f.drive, canon, col, &de) == 0; col++) {
                for (t = 0; de.name[t] && up(de.name[t]) == up(fi_buf[t]); t++)
                    ;
                for (d = 0; de.sname[d] && up(de.sname[d]) == up(fi_buf[d]); d++)
                    ;
                if ((!de.name[t] && !fi_buf[t]) || (de.sname[0] && !de.sname[d] && !fi_buf[d])) {
                    fh->date = de.date;
                    fh->time = de.time;
                    break;
                }
            }
        }
        fh->attr = files[k].f.attr;
        fh->size = files[k].f.size;
        fh->mask = 0;
        return 0;
    }

    case FAPI_QCHILDRC:                 /* BX = 1: Bit 8 = abgebrochen */
        return a1 == 1 ? CRCAB(current) : task[current].child_rc;

    case FAPI_OPENDRIVE:
        if (a1 >= NDRIVE || IS_PRE(a1) || !vol_present(a1) || vol[a1].locked || join_hidden(a1))
            return a1 < NDRIVE && vol[a1].locked ? FAPI_ERR_INUSE : FAPI_ERROR;
        if (a2 & DRV_OPEN_LOCK) {
            vol_lock(a1);                       /* nichts mehr unterwegs */
            if (blk[vol[a1].blk].bsize != 512)
                return FAPI_ERR_WP;
            for (k = 1; k < NFILE; k++)         /* offene Dateien dort?  */
                if (of_vol(k) == (int)a1 &&
                    !((a2 & DRV_OPEN_OWNER) && files[k].owner == PR(current)))
                    return FAPI_ERR_INUSE;
            mod_unbusy(a1);                     /* Modul: sauber abmelden */
        }
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        files[k].kind = OF_DASD;
        files[k].f.drive = (unsigned char)a1;
        files[k].f.attr = 0;
        files[k].f.flags = (unsigned char)(a2 & DRV_OPEN_LBA ? DASD_LBA : 0);
        files[k].pipe = (unsigned char)(a2 & DRV_OPEN_LOCK);
        if (a2 & DRV_OPEN_LOCK)                 /* 1 = niemand, sonst der */
            vol[a1].locked = (unsigned char)(a2 & DRV_OPEN_OWNER ? current + 2 : 1);
        files[k].f.fsdata = 0;                  /* noch nichts geschrieben */
        if (IS_FLOPPY(vol[a1].blk) || IS_REM(vol[a1].blk))
            blk_media(vol[a1].blk);             /* gewechselt? neu lesen */
        of_wsee(k);
        return k + HBASE;

    case FAPI_DISKINFO: {                       /* fuer FDISK            */
        struct fapi_diskinfo __far *di;
        int dev = disk_blk(a1), n;
        if (dev < 0 || !user_ok(usel, a2, sizeof(*di), 1))
            return FAPI_ERROR;
        di = MK_FP(usel, a2);
        di->sectors = blk[dev].blocks;
        di->bsize = blk[dev].bsize;
        for (n = 0; n < 12 && drv_name(blk[dev].drv)[n]; n++)
            di->driver[n] = drv_name(blk[dev].drv)[n];
        di->driver[n] = 0;
        di->unit = blk[dev].unit;
        for (n = 0, k = 0; k < NVOL; k++)
            if (vol_present(k) && vol[k].blk == dev)
                n++;
        di->nvol = (unsigned char)n;
        di->rsv = 0;
        {
            unsigned gh, gs;
            unsigned char gg;
            disk_geo(dev, &gh, &gs, &gg);
            di->heads = gh;
            di->spt = gs;
            di->rsv = gg;
        }
        return 0;
    }

    case FAPI_CODEPAGE:                         /* CHCP                  */
        if (a1 == 0)
            return cp_num(cp_ses[s]);
        if (a1 == 0xFFFF)
            return a2 < cp_n ? cp_list[a2] : 0;
        return cp_set(s, a1) ? FAPI_ERROR : 0;
    case FAPI_DRIVER:                           /* DEVLOAD               */
        return drv_fapi(usel, a1, a2, a3);

    case FAPI_LOOP:                             /* Datei als Laufwerk    */
        return loop_glue(usel, a1, a2, a3);

    case FAPI_NET:                              /* Netzwerk (TCPIP.SYS)  */
        return net_fapi(usel, a1, a2, a3);

    case FAPI_KLOG:                             /* DMESG                 */
        if (a2 && !user_ok(usel, a1, a2, 1))
            return FAPI_ERROR;
        return klog_read(usel, a1, a2, a3);

    case FAPI_CDAUDIO:                          /* CD-Audio (audio.c)    */
    case FAPI_EJECT: {                          /* Medium auswerfen      */
        int dev, st;
        /* CD-Audio: erst die Geraeteart, ohne vol_present - eine leere
           Wechselplatte (ZIP) meldete sonst "nicht bereit" und galt den
           CD-Spielern als CD-Laufwerk ohne CD (Nutzer, P3B-F AIC7XXX) */
        if (fn == FAPI_CDAUDIO && a1 < NDRIVE && (vol[a1].present || vol[a1].used) &&
            (dev = vol[a1].blk) >= 0 && dev < nblk && blk[dev].bsize != 2048)
            return FAPI_ERR_DENIED;
        if (a1 >= NDRIVE || IS_PRE(a1) || !vol_present(a1) || join_hidden(a1) ||
            subst_real(a1) != a1)
            return FAPI_ERROR;
        dev = vol[a1].blk;
        if (dev < 0 || dev >= nblk || IS_FLOPPY(dev) ||
            (!IS_REM(dev) && blk[dev].bsize != 2048))
            return FAPI_ERR_DENIED;
        if (fn == FAPI_CDAUDIO)
            return blk[dev].bsize == 2048 ? cd_fapi(usel, dev, a2, a3) : FAPI_ERR_DENIED;
        for (k = 1; k < NFILE; k++)
            if ((t = of_vol(k)) == -2 - dev || (t >= 0 && vol[t].blk == dev))
                return FAPI_ERR_INUSE;
        vol_lock(a1);                           /* nichts mehr unterwegs */
        for (k = 0; k < NVOL; k++)              /* Sauber-Bit wie beim     */
            if (vol[k].blk == dev && vol[k].drv == &fat_driver)
                ifs_clean(k);                   /* Herunterfahren          */
        st = blk_eject(dev);
        if (st == DRV_ERR_CMD)
            return FAPI_ERR_DENIED;
        if (IS_HOT(dev)) {                      /* Stick: abgemeldet, der */
            hot_drop(dev);                      /* Buchstabe wird frei    */
            return st == DRV_OK ? 0 : FAPI_ERROR;
        }
        for (k = 0; k < NVOL; k++)              /* FAT neu einhaengen; das */
            if (vol_present(k) && vol[k].blk == dev && vol[k].drv == &fat_driver)
                vol_reset(k);                   /* CD-Modul prueft selbst */
        return st == DRV_OK ? 0 : FAPI_ERROR;
    }

    case FAPI_OPENDISK: {                       /* ganze Platte (FDISK)  */
        int dev = disk_blk(a1), d;
        if (dev < 0)
            return FAPI_ERROR;
        if (a2 & DRV_OPEN_LOCK) {               /* nichts offen darauf?  */
            for (k = 1; k < NFILE; k++)
                if (files[k].refs && files[k].kind == OF_FILE &&
                    vol[files[k].f.drive].blk == dev)
                    return FAPI_ERR_INUSE;
                else if (files[k].refs && files[k].kind == OF_DASD &&
                         (files[k].f.attr == DASD_DISK ? files[k].f.drive == dev
                                                       : vol[files[k].f.drive].blk == dev))
                    return FAPI_ERR_INUSE;
        }
        if ((a2 & DRV_OPEN_TABLE) && (a2 & (DRV_OPEN_LOCK | DRV_OPEN_LBA)) != DRV_OPEN_LBA)
            return FAPI_ERROR;
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        files[k].kind = OF_DASD;
        files[k].f.drive = (unsigned char)dev;
        files[k].f.attr = DASD_DISK;
        of_wsee(k);
        files[k].f.flags = (unsigned char)(a2 & DRV_OPEN_LBA ? DASD_LBA : 0);
        files[k].pipe = (unsigned char)(a2 & (DRV_OPEN_LOCK | DRV_OPEN_TABLE));
        if (a2 & DRV_OPEN_LOCK)
            for (d = 0; d < NVOL; d++)
                if (vol_present(d) && vol[d].blk == dev) {
                    vol_lock(d);                /* nichts mehr unterwegs */
                    ifs_clean(d);               /* sauber abmelden, bevor
                                       sich die Partition aendern kann */
                    vol[d].locked = 1;
                }
        return k + HBASE;
    }

    case FAPI_FMTTRACK: {
        struct fapi_fmttrack __far *ft;
        int dev;
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_DASD || !files[k].pipe ||
            files[k].f.attr == DASD_DISK || !user_ok(usel, a2, sizeof(*ft), 0))
            return FAPI_ERROR;
        dev = vol[files[k].f.drive].blk;
        if (!IS_FLOPPY(dev))
            return FAPI_ERROR;
        ft = MK_FP(usel, a2);
        t = fd_format(blk[dev].unit, ft->cyl, ft->head, ft->blocks);
        if (blk[dev].blocks != fd_size(blk[dev].unit)) {
            blk[dev].blocks = fd_size(blk[dev].unit);
            blk_invalidate();               /* anderes Format: Cache weg */
        }
        return t == 0 ? 0 : t == -2 ? FAPI_ERR_WP : FAPI_ERROR;
    }

    case FAPI_SEEK:
    case FAPI_SEEKL:
        if ((k = h2e(a1)) < 0 || !user_ok(usel, a2, fn == FAPI_SEEK ? 4 : 8, 1))
            return FAPI_ERROR;                  /* schreibt die Stelle zurueck */
        return of_seek(k, usel, a2, a3, fn == FAPI_SEEKL);

    case FAPI_NEWSIZE: {
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_FILE || !user_ok(usel, a2, 4, 0))
            return FAPI_ERROR;
        far_copy(KDATA, (unsigned)&fi_u.ns, usel, a2, 4);
        t = ifs_setsize(&files[k].f, fi_u.ns);
        of_sync(k);
        if (t)
            return ifs_err(t);
        if (files[k].posh || files[k].pos > fi_u.ns)
            files[k].pos = fi_u.ns, files[k].posh = 0;
        return 0;
    }

    case FAPI_QFSINFO: {
        struct fapi_fsinfo __far *fi;
        const char *nm;
        int dv, np;
        k = a1 & QFS_HIDDEN;                    /* auch JOIN und MOUNT=  */
        np = a1 & QFS_NOPROBE;                  /* Diskette nicht ansehen */
        a1 &= ~(QFS_HIDDEN | QFS_NOPROBE);
        if (a1 >= (k ? NVOL : NDRIVE) || IS_PRE(a1))
            return FAPI_ERROR;
        np = np && a1 < 2 && vol[a1].present && IS_FLOPPY(vol[a1].blk);
        if ((!np && !vol_present(a1)) ||
            (!k && join_hidden(a1)) || !user_ok(usel, a2, sizeof(*fi), 1))
            return FAPI_ERROR;
        fi = MK_FP(usel, a2);
        dv = vol[a1].blk;
        if (!np && IS_FLOPPY(dv) && !vol[a1].locked && blk_media(dv) == 1)
            vol_reset(a1);                  /* andere Diskette: neu      */
        if (IS_REM(dv) && !vol[a1].locked && vol_check(a1))
            ifs_notready = 0;               /* Wechselplatte: nur FSI_NOMEDIA */
        if (vol[a1].drv == &mod_driver && mod_mount(a1))
            ifs_notready = 0;               /* nur FSI_NOMEDIA, kein Fehler */
        nm = vol[a1].drv == &mod_driver ? drv_name(vol[a1].mod) : vol[a1].drv->name;
        for (k = 0; nm[k] && nm[k] != '.' && k < (int)sizeof(fi->fsname) - 1; k++)
            fi->fsname[k] = nm[k];
        fi->fsname[k] = 0;
        if (vol[a1].drv == &fat_driver && vol[a1].fat16 == 2) {
            fi->fsname[3] = '3'; fi->fsname[4] = '2'; fi->fsname[5] = 0;  /* FAT32 */
        }
        if (!vol[a1].used) {                /* nicht formatiert         */
            fi->fsname[0] = 'R'; fi->fsname[1] = 'A'; fi->fsname[2] = 'W';
            fi->fsname[3] = 0;
        }
        fi->sectors = vol[a1].psize ? vol[a1].psize : blk[dv].blocks;
        if (blk[dv].bsize == 2048 && !blk_nomedia(dv))
            fi->sectors = cd_size(a1);  /* CD: Groesse aus dem PVD */
        fi->hidden = vol[a1].start;
        fi->ptype = vol[a1].ptype;
        fi->bsize = blk[dv].bsize;
        fi->disk = 0;                       /* Platte n + 1 (DosDiskInfo) */
        if (blk[dv].bsize == 512 && blk[dv].drv >= 0 && dv > 0) {
            int dk, m = 0;
            for (dk = 1; dk < dv; dk++)
                if (blk[dk].bsize == 512 && blk[dk].drv >= 0)
                    m++;
            fi->disk = (unsigned char)(m + 1);
        }
        fi->flags = (IS_FLOPPY(dv) ? FSI_REMOVABLE : 0) | (blk[dv].bsize != 512 ? FSI_READONLY : 0) |
                    (vol[a1].was_dirty ? FSI_DIRTY : 0) | (blk_nomedia(dv) ? FSI_NOMEDIA : 0) |
                    (IS_REM(dv) ? FSI_REMDISK : 0) | (blk[dv].drv == DRV_UFS ? FSI_REMOTE : 0) |
                    (IS_GPTPART(vol[a1].part) ? FSI_GPT : 0);
        return 0;
    }

    case FAPI_DUP2:
        if (a2 >= HBASE)
            return FAPI_ERROR;
        k = a1 == 0xFFFF ? CONS : h2e(a1);
        if (k < 0)
            return FAPI_ERROR;
        of_ref(k);
        of_release(task[PR(current)].std[a2]);
        task[PR(current)].std[a2] = (unsigned char)k;
        return 0;

    case FAPI_DUP:
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        if (a2 == DUP_INHERIT || a2 == DUP_NOINHERIT) {
            if (a1 >= HBASE)                    /* 0-2 erben Kinder immer */
                hnd_mark(k, a2 == DUP_INHERIT);
            return 0;
        }
        return of_dup(k);

    case FAPI_PIPE: {
        int r, w, p;
        if (!user_ok(usel, a1, 4, 1))
            return FAPI_ERROR;
        if (!kseg_tab(&pipe_sel, NPIPE * PIPESZ))   /* Puffer mit der ersten */
            return FAPI_ERROR;                  /* Pipe; kann schlafen   */
        for (p = 0; p < NPIPE && pipes[p].used; p++)
            ;
        if (p == NPIPE || (r = of_alloc()) < 0)
            return FAPI_ERROR;
        if ((w = of_alloc()) < 0) {
            files[r].refs = 0;
            return FAPI_ERROR;
        }
        files[r].kind = OF_PRD;
        files[w].kind = OF_PWR;
        files[r].pipe = files[w].pipe = (unsigned char)p;
        pipes[p].used = 1;
        pipes[p].head = pipes[p].count = 0;
        pipes[p].rd = (unsigned char)r;
        pipes[p].wr = (unsigned char)w;
        fi_u.hh[0] = (unsigned short)(r + HBASE);
        fi_u.hh[1] = (unsigned short)(w + HBASE);
        far_copy(usel, a1, KDATA, (unsigned)fi_u.hh, 4);
        return 0;
    }

    case FAPI_FINDENTRY: {                      /* CX Bit 15: mit 8.3-Namen */
        unsigned dl = a2 & FIND_SNAME ? sizeof(de) : sizeof(struct fapi_dirent);
        unsigned ln = task[current].lfn | (a2 & FIND_LNAME);
        a2 &= ~(FIND_SNAME | FIND_LNAME);
        if (!user_ok(usel, a1, dl, 1))
            return FAPI_ERROR;
        if (a3 == 0)
            buf[0] = 0;                         /* aktuelles Verzeichnis */
        else if (user_str(usel, a3, buf, sizeof(buf)))
            return FAPI_ERROR;
        de.sname[0] = 0;                        /* IFS-Module kennen es nicht */
        if (resolve(current, buf, &d, canon) || ifs_readdir(d, canon, a2, &de))
            return FAPI_ERROR;
        if (usel == KDATA)
            de.attr &= ~DIRA_LINK;              /* DOS-Box: unbekannt    */
        if (!ln && de.sname[0])                 /* altes Programm: 8.3   */
            scopy(de.name, de.sname, sizeof(de.sname));
        far_copy(usel, a1, KDATA, (unsigned)&de, dl);
        return 0;
    }

    case FAPI_CHDIR: {
        int rd;
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve_v(current, buf, &d, canon))
            return FAPI_ERROR;
        rd = d;
        scopy(fi_u.r.real, canon, IFS_PATHLEN);
        if (subst_map(&rd, fi_u.r.real))
            return FAPI_ERROR;
        join_map(&rd, fi_u.r.real);
        if (!ifs_isdir(rd, fi_u.r.real))
            return FAPI_ERROR;
        /* gespeichert wird die Schreibung vom Datentraeger (lange Namen:
           "\\Neuer Ordner"), verglichen wird ohne Gross/klein */
        if (subst_drv[d] < 0 && canon[1] && namepath_j(d, canon, fi_u.r.real, 0) == 0)
            scopy(canon, fi_u.r.real, IFS_PATHLEN);
        if (d != task[PR(current)].drive) {     /* anderes Laufwerk: merken */
            dcwd_put(d, canon[1] ? canon : "");
            return 0;
        }
        fscopy(TCWD(current), canon[1] ? canon : "", IFS_PATHLEN);
        return 0;
    }

    case FAPI_QCURDIR: {                        /* "C:\DOS"            */
        /* Programme ohne FX_FLAG_LONGNAMES bekommen den Pfad in 8.3-Namen
           und hoechstens 130 Bytes (so stand es bisher in fapi_abi.h) */
        /* CX = Laufwerk + 1 (0 = aktuelles): Verzeichnis dort (CD X:) */
        unsigned n, ln = task[current].lfn | (a2 & CURDIR_LNAME);
        a2 &= ~CURDIR_LNAME;
        d = task[PR(current)].drive;
        if (a2 && a2 - 1 != (unsigned)d) {
            char __far *oc;
            d = (int)a2 - 1;
            if (d >= NDRIVE || join_hidden(d) || (!vol_present(d) && subst_drv[d] < 0))
                return FAPI_ERROR;
            fi_u.q.cw[0] = 0;
            if ((oc = dcwd(current, d, 0)) != 0)
                fscopy((char __far *)fi_u.q.cw, oc, IFS_PATHLEN);
        } else
            fscopy(fi_u.q.cw, TCWD(current), IFS_PATHLEN);
        fi_u.q.qb[0] = (char)('A' + d);
        fi_u.q.qb[1] = ':';
        scopy(fi_u.q.qb + 2, fi_u.q.cw[0] ? fi_u.q.cw : "\\", IFS_PATHLEN);
        if (!ln && subst_drv[d] < 0 && fi_u.q.cw[0]) {
            for (n = 0; fi_u.q.cw[n]; n++)
                fi_u.q.uc[n] = up(fi_u.q.cw[n]);
            fi_u.q.uc[n] = 0;
            namepath_j(d, fi_u.q.uc, fi_u.q.qb + 2, 1);
        }
        for (n = 0; fi_u.q.qb[n]; n++)
            ;
        if ((!ln && n > 129) || !user_ok(usel, a1, n + 1, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, KDATA, (unsigned)fi_u.q.qb, n + 1);
        return 0;
    }

    case FAPI_SELECTDISK:                       /* A: ggf. erst einhaengen */
        if (a1 >= NDRIVE || IS_PRE(a1) || join_hidden(a1) || (!vol_present(a1) && subst_drv[a1] < 0))
            return FAPI_ERROR;
        if (vol_present(a1) && IS_FLOPPY(vol[a1].blk) && !vol[a1].locked) {
            blk_media(vol[a1].blk);
            if (blk_nomedia(vol[a1].blk))
                return FAPI_ERR_NOTREADY;       /* keine Diskette        */
        }
        if (vol_present(a1) && vol[a1].drv == &mod_driver && mod_mount(a1) &&
            blk_nomedia(vol[a1].blk))
            return FAPI_ERR_NOTREADY;           /* keine CD              */
        if (vol_present(a1) && IS_REM(vol[a1].blk) && !vol[a1].locked &&
            vol_check(a1) && blk_nomedia(vol[a1].blk))
            return FAPI_ERR_NOTREADY;           /* kein ZIP/MO-Medium    */
        if (a1 != task[PR(current)].drive) {    /* Verzeichnisse tauschen */
            char __far *oc = dcwd(current, (int)a1, 0);
            fi_u.q.cw[0] = 0;                   /* erst das neue holen: sein */
            if (oc) {                           /* Platz wird frei        */
                fscopy(fi_u.q.cw, oc, IFS_PATHLEN);
                oc[-1] = (char)0xFF;
            }
            dcwd_put(task[PR(current)].drive, TCWD(current));
            task[PR(current)].drive = (unsigned char)a1;
            fscopy(TCWD(current), fi_u.q.cw, IFS_PATHLEN);
            if (fi_u.q.cw[0] && resolve(current, ".", &d, canon) == 0 &&
                !ifs_isdir(d, canon))
                TCWD(current)[0] = 0;           /* gibt es nicht mehr     */
        }
        return 0;

    case FAPI_QCURDISK:
        return task[PR(current)].drive;

    case FAPI_KBDSETLAYOUT: {                   /* -> fehlende Zeichen   */
        int r;
        if (a1 == 0)
            r = kbd_set_layout(0, 0);
        else if (!user_ok(usel, a1, 4, 0) ||
                 !user_ok(usel, a1, ((unsigned char __far *)MK_FP(usel, a1))[3] == 2 ?
                          KBL2_SIZE_BYTES : KBL_SIZE_BYTES, 0))
            return FAPI_ERROR;
        else
            r = kbd_set_layout(usel, a1);
        return r < 0 ? FAPI_ERROR : (unsigned)r;
    }

    case FAPI_KBDGETLAYOUT:
        if (!user_ok(usel, a1, 4, 1) || !kbd_sel)
            return FAPI_ERROR;
        far_copy(usel, a1, kbd_sel, 4, 4);
        return 0;

    case FAPI_GETENV: {
        static char name[64];
        char __far *e;
        unsigned nl, i;
        if (user_str(usel, a1, name, sizeof(name)))
            return FAPI_ERROR;
        for (nl = 0; name[nl]; nl++)
            name[nl] = up(name[nl]);
        k = env_find(current, name, nl);
        if (k < 0)
            return FAPI_ERROR;
        e = ENVP(current) + k + nl + 1;
        for (i = 0; e[i]; i++)
            ;
        if (a3 == 0 || !user_ok(usel, a2, a3, 1))
            return FAPI_ERROR;
        far_copy(usel, a2, FP_SEG(e), FP_OFF(e), i + 1 <= a3 ? i + 1 : a3);
        if (i >= a3)                    /* gekuerzt: mit Nullbyte        */
            *(char __far *)MK_FP(usel, a2 + a3 - 1) = 0;
        return i;
    }

    case FAPI_GETDATETIME: {
        if (!user_ok(usel, a1, 4, 1))
            return FAPI_ERROR;
        rtc_user((unsigned long __far *)MK_FP(usel, a1));
        return 0;
    }

    case FAPI_SETENV:
        if (user_str(usel, a1, buf, sizeof(buf)))
            return FAPI_ERROR;
        k = current;                    /* ENV_CALLER: beim Aufrufer     */
        if (a2 == ENV_CALLER && task[k].parent >= 0 && task[task[k].parent].state != T_FREE)
            k = task[k].parent;
        k = env_set(k, buf);
        return k == 0 ? 0 : k == -2 ? FAPI_ERR_FULL : FAPI_ERROR;

    case FAPI_ENVENTRY: {
        char __far *e = ENVP(current);
        unsigned i = 0, n = 0, l;
        while (e[i] && n < a1) {
            while (e[i++])
                ;
            n++;
        }
        if (!e[i] || a3 == 0 || !user_ok(usel, a2, a3, 1))
            return FAPI_ERROR;
        for (l = 0; e[i + l]; l++)
            ;
        far_copy(usel, a2, FP_SEG(e), FP_OFF(e) + i, l + 1 <= a3 ? l + 1 : a3);
        return l;
    }

    case FAPI_SHUTDOWN:
        system_down(a1 != 0);
        return 0;

    case FAPI_SETSIGHANDLER:
        if (a1 && a1 > sel_limit(FRAME(current)[11]))
            return FAPI_ERROR;
        t = PR(current);                        /* Signale: erster Thread */
        task[t].sig_tramp = a1;
        TSIGCS(t) = FRAME(current)[11];         /* Weiche im Segment des */
        TSIGDS(t) = FRAME(current)[9];          /* Aufrufers, sein DS    */
        task[t].sig_mask = a1 ? a2 & (SIG_BREAK | SIG_SHUTDOWN)
                         : (a2 & SIG_IGNORE) ? a2 & SIG_BREAK : 0;
        return 0;

    case FAPI_SIGRETURN: {
        struct task *tk = &task[current];
        if (!tk->in_sig)
            return FAPI_ERROR;
        sig_frame(current, 0);
        tk->in_sig = 0;
        return TSIGSAVE(current)[14];                /* Ergebnis des unterbrochenen Aufrufs */
    }

    case FAPI_MOUOPEN:
        if (task[current].nocon)
            return FAPI_ERR_NOCON;
        return vio_mou_open(s, current);

    case FAPI_MOUREADEVENT: {
        static unsigned char ev[10];            /* nolock: nur kurz benutzt */
        unsigned char __far *p;
        unsigned n = (a2 & MOU_TIME) ? 10 : (a2 & MOU_XY) ? 8 : 4;  /* x/y 8, Zeit 10 */
        if (!user_ok(usel, a1, n, 1))
            return FAPI_ERROR;
        for (;;) {
            if (vio_mou_read(s, ev, a2 & MOU_PEEK)) {
                p = MK_FP(usel, a1);
                for (k = 0; k < (int)n; k++)
                    p[k] = ev[k];
                return 0;
            }
            if (!(a2 & MOU_WAIT) || sig_waiting())
                return 1;
            sleep_ticks(1);                     /* bis zum naechsten Takt */
        }
    }

    case FAPI_MOUSHOWPTR:
        if (a1 > 1)                             /* 6.7: MOU_ACCEL/_ISFG   */
            return vio_mou_ctl(s, a1, a2, a3);
        vio_mou_show(s, a1);
        return 0;

    case FAPI_VIOWIN:                           /* 6.6: Sitzung im Fenster */
        if (a1 == VW_FRONT) {
            vio_focus(s);
            return 0;
        }
        k = a1 == VW_INFO ? sizeof(struct fapi_viowin) : a1 == VW_FONT ? 4096 :
            a1 == VW_GFX ? sizeof(struct fapi_viogfx) :
            a1 == VW_GSTAT ? sizeof(struct fapi_viogst) :
            a1 == VW_GMOUSE ? sizeof(struct fapi_viogmou) :
            a1 == VW_SNAP ? sizeof(struct fapi_viosnap) : 0;
        if (k && !user_ok(usel, a3, k, 1))
            return FAPI_ERROR;
        if (a1 == VW_KEY && a3 == VW_BREAK && (a2 & 0x7FFF) < NSES &&
            !k3_boxses(a2 & 0x7FFF) && !ctrlc_key(a2 & 0x7FFF)) {
            if (kbd_break_req)
                return FAPI_ERR_AGAIN;
            if (!vio_hosts(a2 & 0x7FFF, current))
                return FAPI_ERROR;              /* nicht unsere Sitzung   */
            kbd_break_req = (unsigned char)(2 + (a2 & 0x7FFF));
            return 0;
        }
        for (t = 0; t < NTASK && !(task[t].state != T_FREE &&
                                   task[t].session == (int)(a2 & 0x7FFF)); t++)
            ;
        if ((k = (int)vio_win(a1, a2, MK_FP(usel, a3), current, t)) != 0)
            return (unsigned)k;
        if (a1 != VW_GETBUF)
            return 0;
        s = a2 & 0x7FFF;                        /* Alias wie VIOGETBUF   */
        /* weiter */
    case FAPI_VIOGETBUF: {                      /* LVB wie bei OS/2 1.x  */
        unsigned idx = ldt_free(current);
        if (idx == LDT_NONE)
            return FAPI_ERROR;
        put_desc(LDT(current, idx), vio_buf_lin(s), SBYTES - 1, ACC_UDATA);
        LDT(current, idx)->rsv |= D_ALIAS;
        return USEL(idx);
    }

    case FAPI_VIOSHOWBUF:
        vio_showbuf(s, a1, a2);
        return 0;

    case FAPI_VIOSETGFX:
        return vio_setgfx(s, current, a1) ? FAPI_ERROR : 0;

    case FAPI_VIOGETPHYSBUF: {                  /* wie OS/2 VioGetPhysBuf */
        unsigned idx;
        if (!vio_is_gfx(s))
            return FAPI_ERROR;
        idx = ldt_free(current);
        if (idx == LDT_NONE)
            return FAPI_ERROR;
        put_desc(LDT(current, idx), vio_gfx_base(s), vio_gfx_limit(s), ACC_UDATA);
        LDT(current, idx)->rsv |= D_ALIAS;
        vio_gfx_reg(s, current, USEL(idx));
        return USEL(idx);
    }

    case FAPI_VIOSETPLANE:
        {                               /* VESA_SETNS: 1 = neu zeichnen */
            int r = vio_setplane(s, a1, current, usel, a2);
            return r < 0 ? FAPI_ERROR : (unsigned)r;
        }

    case FAPI_VIOSETPAGE:
        return vio_setpage(s, a1) ? FAPI_ERROR : 0;

    case FAPI_AUDIO:
        return aud_fapi(usel, a1, a2, a3);

    case FAPI_QTICKS:
        return (unsigned)get_ticks();

    case FAPI_FILELOCK:                         /* Bereichssperre (ufs.c) */
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_FILE ||
            !user_ok(usel, a2, sizeof(struct fapi_lock), 0))
            return FAPI_ERROR;
        t = ufs_lock(&files[k].f, MK_FP(usel, a2));
        return t ? ifs_err(t) : 0;
    case FAPI_BEEP:                             /* wie OS/2 DosBeep       */
        if (a1 < 37 || a1 > 32767)
            return FAPI_ERROR;
        k = pit_div(a1);
        outb(0x43, 0xB6);                       /* Kanal 2, Rechteck      */
        outb(0x42, k & 0xFF);
        outb(0x42, k >> 8);
        outb(0x61, inb(0x61) | 3);
        sleep_ticks((a2 + 9) / 10);
        outb(0x61, inb(0x61) & ~3);
        return 0;
    case FAPI_SETTITLE:                         /* CMD TITLE              */
        if (a1 && user_str(usel, a1, buf, 41))
            return FAPI_ERROR;
        vio_title(task[current].session, a1 && buf[0] ? buf : task[current].name);
        return 0;
    case FAPI_GETRES:                           /* Ressource (neload.c)   */
        return ne_getres(PR(current), a1, a2, a3);
    case FAPI_GETMOD:                           /* DLL-Kennung (neload.c) */
        if (user_str(usel, a1, buf, 16))
            return 0;
        return ne_getmod(PR(current), buf);
    case FAPI_SEGCTL:                           /* GUI-Lader (neload.c)   */
        return ne_segctl(PR(current), a1, a2, a3, usel);
    case FAPI_MODULE:                           /* DosLoadModule (neload.c) */
        switch (a1) {
        case MODULE_LOAD: {
            int d = -1, j;
            unsigned h = 0, r;
            if (user_str(usel, a2, buf, FAPI_PATHLEN) || !user_ok(usel, a3, 2, 1))
                return FAPI_ERROR;
            for (j = 0; buf[j]; j++)
                if (buf[j] == ':' || buf[j] == '\\')
                    break;
            canon[0] = 0;
            if (buf[j]) {
                if (resolve(current, buf, &d, canon))
                    return FAPI_ERROR;
            } else {                            /* aktuelles Verzeichnis  */
                static const char ext[] = ".DLL";
                for (j = 0; buf[j] && buf[j] != '.'; j++)
                    ;
                if (j <= 8)
                    for (t = 0; t < 5; t++)
                        buf[j + t] = ext[t];
                if (j > 8 || resolve(current, buf, &d, canon))
                    d = -1, canon[0] = 0;
            }
            r = ne_modload(PR(current), buf, d, canon, FRAME(current), &h);
            if (!r)
                *(unsigned short __far *)MK_FP(usel, a3) = h;
            return r;
        }
        case MODULE_FREE:
            return ne_modfree(PR(current), a2);
        case MODULE_PROCADDR: {
            struct fapi_procaddr pa;            /* Kernelstapel (SS = DS) */
            unsigned r;
            if (!user_ok(usel, a2, sizeof pa, 1))
                return FAPI_ERROR;
            far_copy(KDATA, (unsigned)&pa, usel, a2, sizeof pa);
            pa.name[sizeof pa.name - 1] = 0;
            r = ne_procaddr(PR(current), &pa);
            if (!r)
                far_copy(usel, a2, KDATA, (unsigned)&pa, sizeof pa);
            return r;
        }
        case MODULE_NAME:
            if (!user_ok(usel, a3, FAPI_PATHLEN, 1) || ne_modname(PR(current), a2, canon))
                return FAPI_ERROR;
            for (t = 0; canon[t] && t < FAPI_PATHLEN - 1; t++)
                ;
            far_copy(usel, a3, KDATA, (unsigned)canon, t + 1);
            return 0;
        }
        return FAPI_ERROR;
    case FAPI_UNINAME:                          /* BACKUP/RESTORE (fat.c) */
        if (a1 > 1 || user_str(usel, a2, buf, 256) || !user_ok(usel, a3, 512, !a1))
            return FAPI_ERROR;
        t = uni_fapi(a1, buf, usel, a3);
        return t < 0 ? FAPI_ERROR : t;
    case FAPI_JOYSTICK:                         /* Gameport (v86.c)       */
        return user_ok(usel, a1, sizeof(struct fapi_joy), 1) ? joy_fapi(usel, a1) : FAPI_ERROR;
    case FAPI_UFS:                              /* NET USE (ufs.c)        */
        return ufs_fapi(usel, a1, a2, a3);
    case FAPI_NBQ:                              /* NetBIOS der Boxen (nbq.c) */
        return nbq_fapi(usel, a1, a2, a3);
    case FAPI_BUFRESET:                         /* werr.c                 */
        return buf_reset(a1);
    case FAPI_LINK:                             /* Links (modfs.c)        */
        return lnk_fapi(usel, a1, a2, a3);
    case FAPI_SEM:                              /* Semaphoren (sem.c)     */
        return sem_fapi(usel, a1, a2, a3);
    case FAPI_SHRSEG:                           /* gemeinsame Segmente    */
        return shr_fapi(usel, a1, a2, a3);
    case FAPI_NPIPE:                            /* Named Pipes (npipe.c)  */
        return np_fapi(usel, a1, a2, a3);
    case FAPI_QUEUE: case FAPI_PRTY: case FAPI_TIMER:   /* Stufe 7 (ipc7.c) */
    case FAPI_CWAIT:                            /* DosCWait (ipc7.c)      */
        return ipc7_fapi(fn, usel, a1, a2, a3);

    case FAPI_RANDOM:                           /* Pool aus start.asm     */
        if (a2 > 34)
            a2 = 34;
        if (!user_ok(usel, a1, a2, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, KDATA, (unsigned)ent_pool, a2);
        return a2;

    case FAPI_VIOSETPAL:
        if (a2 == 0 || a2 > 256 || !user_ok(usel, a3, a2 * 3, 0))
            return FAPI_ERROR;
        vio_setpal(s, a1, a2, usel, a3);
        return 0;

    case FAPI_CLIPPUT:
    case FAPI_CLIPGET:
        if (a1 == 0)
            a1 = usel;
        a1 |= 3;
        if (!user_ok(a1, a2, a3, fn == FAPI_CLIPGET))
            return FAPI_ERROR;
        return fn == FAPI_CLIPPUT ? vio_clip_put(a1, a2, a3)
                                  : vio_clip_get(a1, a2, a3);

    case FAPI_YIELD:
        schedule_next();
        return 0;

    case FAPI_SLEEP:
        sleep_ticks((a1 + 9) / 10);
        return 0;

    case FAPI_EXIT:                             /* ganzer Prozess         */
        task[PR(current)].rc = (unsigned char)a1;
        proc_quit(PR(current));
        return 0;                               /* nie erreicht         */

    case FAPI_THREAD:
        return thread_fapi(usel, a1, a2);

    case FAPI_POWER:                            /* APM (apm.c)            */
        return apm_fapi(usel, a1, a2, a3);

    case FAPI_DEVIOCTL:                         /* Treiberaufruf (apm.c)  */
        return dev_ioctl(usel, a1);
    }
    return FAPI_ERROR;
}
#undef buf
#undef canon
#undef de

/* ---- Kontext je Task (Phase 6, Stufe 2) ---------------------------------
   Was eine Operation mit Kernelsperre ueber einen Schlafpunkt hinweg in
   statischen Variablen haelt (Pfadpuffer, Sammler fuer lange Namen,
   Fenster SCRATCH/SCRATCH2 ...), steht in diesen Tabellen. Gibt ein Task
   die Sperre mitten in einer Operation ab (want_lock) und nimmt sie ein
   anderer, sichert ctx_take den Stand des alten Besitzers hinter dessen
   DMABUF (Selektor CTXWIN) und holt ihn zurueck, sobald er die Sperre
   wieder hat - wie beim 287 nur, wenn es wirklich noetig ist. Gemeinsame
   Caches (FAT-Cache, Platten-Cache, Verzeichnis-/EA-Cache) gehoeren NICHT
   hinein: was ein anderer dort aendert, muss bleiben. */
struct ifs_req ireq;                    /* Auftrag an ein IFS-Modul      */
static const struct ctxblk kern_ctx[] = {
    { &ireq, sizeof(ireq) },
    { nj_tp, sizeof(nj_tp) }, { nj_rb, sizeof(nj_rb) },
    { lcm_psp, sizeof(lcm_psp) }, { &dk_f, sizeof(dk_f) }, { dk_hb, sizeof(dk_hb) },
    { dl_sp, sizeof(dl_sp) }, { ld_a, sizeof(ld_a) }, { ld_keep, sizeof(ld_keep) },
    { tc_path, sizeof(tc_path) }, { tc_canon, sizeof(tc_canon) },
    { fi_buf, sizeof(fi_buf) }, { fi_canon, sizeof(fi_canon) },
    { &fi_de, sizeof(fi_de) }, { &fi_u, sizeof(fi_u) },
    { dc_p, sizeof(dc_p) }, { dc_nm, sizeof(dc_nm) }, { dc_ar, sizeof(dc_ar) },
    { dc_cn, sizeof(dc_cn) }, { &dc_d, sizeof(dc_d) },
    { scr_b, sizeof(scr_b) }, { scr_l, sizeof(scr_l) }, { box_sec, sizeof(box_sec) }
};
#define NCTXT 4
static const struct ctxblk *const ctx_tab[NCTXT] = { kern_ctx, fat_ctx, redir_ctx, dem_ctx };
static unsigned ctx_cnt[NCTXT] = { sizeof(kern_ctx) / sizeof(kern_ctx[0]) };
static unsigned ctx_len;                /* Summe aller Bloecke           */
#define CTX_OFF 4096                    /* DMABUF 2 KB, FAT-Cache, WBUF, Kontext */
static int ctx_owner = -1;              /* wessen Stand in den Variablen steht */
static unsigned char ctx_saved[NTASK];

static unsigned ctx_pages(void)
{
    unsigned m, i;
    if (!ctx_len) {
        ctx_cnt[1] = fat_nctx;
        ctx_cnt[2] = redir_nctx;
        ctx_cnt[3] = dem_nctx;
        for (m = 0; m < NCTXT; m++)
            for (i = 0; i < ctx_cnt[m]; i++)
                ctx_len += ctx_tab[m][i].n;
    }
    return (unsigned)PAGES((unsigned long)CTX_OFF + ctx_len);
}

/* save = 1: Variablen -> Ablage von t, sonst zurueck */
static void ctx_copy(int t, int save)
{
    unsigned m, i, off = 0;
    set_desc(CTXWIN_IDX, PG_LIN(dmab_pg[t]) + CTX_OFF, ctx_len - 1, ACC_KDATA);
    for (m = 0; m < NCTXT; m++)
        for (i = 0; i < ctx_cnt[m]; i++) {
            const struct ctxblk *b = &ctx_tab[m][i];
            if (save)
                far_copy(CTXWIN, off, KDATA, (unsigned)b->p, b->n);
            else
                far_copy(KDATA, (unsigned)b->p, CTXWIN, off, b->n);
            off += b->n;
        }
    if (!save) {                        /* Fenster wieder dorthin legen  */
        swin(SCRATCH, scr_b[0], scr_l[0]);
        swin(SCRATCH2, scr_b[1], scr_l[1]);
    }
}

static int ctx_room(int t)
{
    return t >= 0 && dmab_pg[t] && dmab_np[t] == ctx_pages();
}

/* t bekommt die Sperre (-2: der Kernel selbst, z. B. task_end aus do_break) */
static void ctx_take(int t)
{
    int o = ctx_owner;
    if (o == t)
        return;
    if (o >= 0 && task[o].state != T_FREE && task[o].want_lock && !ctx_saved[o] &&
        ctx_room(o)) {
        ctx_copy(o, 1);                 /* o steht mitten in einer Operation */
        ctx_saved[o] = 1;
    }
    if (t >= 0 && ctx_saved[t]) {
        ctx_copy(t, 0);
        ctx_saved[t] = 0;
    }
    ctx_owner = t;
}

static void ctx_task_end(int t)
{
    ctx_saved[t] = 0;
    if (ctx_owner == t)
        ctx_owner = -1;
}

/* FAPI-Aufruf fuer den Redirector der DOS-Boxen (redir.c): Puffer ueber
   usel (KDATA oder das Fenster der Box), mit Kernelsperre */
unsigned box_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    unsigned r;
    /* nur was nie schlaeft: der Dateidienst der Box (dem.c) haelt seinen
       Stand ueber mehrere Aufrufe im Kontext - schliefe einer ohne Sperre
       (Konsole lesen), tauschte ihn niemand */
    if (fn == FAPI_SEEK || fn == FAPI_SEEKL || fn == FAPI_QHANDTYPE || fn == FAPI_DUP) {
        fapi_kcall = 1;
        return fapi_inner(fn, usel, a1, a2, a3);
    }
    klock_enter();
    ifs_notready = 0;                   /* wie fapi_dispatch: mit Sperre */
    fapi_kcall = 1;                     /* KDATA/Fenster mit RPL 0; fapi_inner
                                           nimmt es beim Eintritt zurueck */
    r = fapi_inner(fn, usel, a1, a2, a3);
    if (ifs_notready && r >= FAPI_ERR_FIRST)
        r = FAPI_ERR_NOTREADY;
    if (bc_late())
        bc_flush_some(4);
    fd_sync_own();
    klock_leave();
    return r;
}


/* Dienste fuer den V86-Monitor (v86.c, zweites Codesegment) */
int box_ctl(unsigned op, unsigned a)
{
    switch (op) {
    case BOX_TASK:
        return current;
    case BOX_SESSION:
        return task[current].session;
    case BOX_SLEEP:
        sleep_ticks(a);
        return 0;
    case BOX_WAKE:                      /* Taste fuer eine schlafende Box */
        if (a < NBOX && task[a].state == T_READY && task[a].wake) {
            task[a].wake = 0;           /* aus der Tasten-IRQ: wie ProcRun */
            run_flag = 1;               /* gleich umschalten, nicht erst  */
            resched_req = 1;            /* zum naechsten Takt             */
        }
        return 0;
    case BOX_DUE:
        tmr_poll();                     /* wie preempt()                 */
        if (resched_req || get_ticks() - slice_start >= SLICE || prio_due())
            schedule_next();
        return 0;
    case BOX_READ: {                    /* Sektor a des Startabbilds     */
        int r;
        unsigned k, j, bcp;
        static const char cpat[] = "COUNTRY=049,437,";
        klock_enter();
        r = ifs_read(&box_img[current], (unsigned long)a << 9, KDATA,
                     (unsigned)box_sec, 512) != 512;
        klock_leave();
        /* Land aus der CONFIG.SYS von AT-DOS in die Box-CONFIG.SYS des
           Abbilds tragen (nur im gelesenen Sektor, die Datei bleibt) */
        bcp = cp_num(cp_ses[task[current].session]);  /* der Box-Sitzung */
        if (!r && ((box_ctry && box_ctry != 49) || bcp != 437))
            for (k = 0; k + 16 <= 512; k++) {
                for (j = 0; j < 16 && box_sec[k + j] == cpat[j]; j++)
                    ;
                if (j == 16) {
                    if (box_ctry) {
                        box_sec[k + 8] = (char)('0' + box_ctry / 100 % 10);
                        box_sec[k + 9] = (char)('0' + box_ctry / 10 % 10);
                        box_sec[k + 10] = (char)('0' + box_ctry % 10);
                    }
                    j = box_cp(box_ctry ? box_ctry : 49, bcp);
                    box_sec[k + 12] = (char)('0' + j / 100 % 10);  /* Codepage */
                    box_sec[k + 13] = (char)('0' + j / 10 % 10);
                    box_sec[k + 14] = (char)('0' + j % 10);
                    break;
                }
            }
        return r;
    }
    case BOX_ARGS:
        return TD_ARGS;
    case BOX_DRIVES: {                  /* Laufwerke fuer den Redirector */
        unsigned m = 0, d;              /* (A:/B: ohne Zugriff aufs Medium) */
        for (d = 0; d < 26; d++)
            if ((d >> 4) == a && (d < 2 ? vol[d].used || vol[d].present ||
                                          (floppy_lazy & (1 << d)) : vol_present(d)))
                m |= 1u << (d & 15);
        return (int)m;
    }
    case BOX_SYSDRV:
        return sys_drive;
    case BOX_STDRED: {                  /* prog > datei aus CMD          */
        int m = 0, i;
        for (i = 0; i < 3; i++)
            if (files[task[PR(current)].std[i]].kind != OF_CON)
                m |= 1 << i;
        return m;
    }
    case BOX_LOCK:
        if (a)
            klock_enter();
        else
            klock_leave();
        return 0;
    case BOX_PARK: {                    /* Programm fertig, a = Wert     */
        int p;
        klock_enter();
        std_set(current, -1);           /* Umleitung zu (Datei frei); kann
                                           schlafen, der Aufrufer enden  */
        klock_leave();
        p = task[current].parent;
        if (p >= 0 && task[p].session == task[current].session && !task[current].bg) {
            v86_park(current);
            CRCAB(p) = (unsigned char)a;
            if (task[p].state == T_WAIT)
                task[p].state = T_READY;
            task[current].parent = -1;
            park_owner[current] = (unsigned char)(p + 1);
            task[current].state = T_WAIT;   /* bis box_reuse weckt       */
            schedule_next();
            return 0;
        }
    }                                   /* sonst beenden:                */
    /* fall through */
    case BOX_EXIT:
        task[current].rc = (unsigned char)a;
        klock_enter();                  /* task_end schliesst Dateien    */
        task_end(current);
        schedule_next();
    }
    return 0;
}

/* ---- Ausnahmebehandlung ------------------------------------------------ */
static const char *exc_name(unsigned v)
{
    switch (v) {
    case 0:  return "#DE Division durch Null";
    case 6:  return "#UD Ungueltiger Befehl";
    case 8:  return "#DF Doppelfehler";
    case 10: return "#TS Ungueltiges TSS";
    case 11: return "#NP Segment nicht vorhanden";
    case 12: return "#SS Stackfehler";
    case 13: return "#GP Allgemeine Schutzverletzung";
    case 14: return "#PF Seitenfehler";
    case 7:  return "#NM Kein Koprozessor";
    case 16: return "#MF Koprozessorfehler";
    }
    return "Ausnahme\0";
}

unsigned long read_cr2(void);
#pragma aux read_cr2 = "mov eax,cr2" "mov edx,eax" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __dx];

unsigned char fault_vm;                 /* start.asm: Ausnahme aus V86   */

char box_fmsg[88];                      /* letzter Abbruch einer DOS-Box (v86_replay) */

static int scat(char *d, int j, const char *s, int max)
{
    while (*s && j < max)
        d[j++] = *s++;
    d[j] = 0;
    return j;
}

void fault(unsigned vec, unsigned err, unsigned cs, unsigned ip)
{
    static char msg[] = " bei xxxx:xxxx (Fehlercode xxxxh)";
    static char kmsg[80];
    const char *m = msg;
    int vm = fault_vm;
    unsigned n;

    fault_vm = 0;
    hex4(cs, msg + 5);
    hex4(ip, msg + 10);
    hex4(err, msg + 27);
    if (vec == 14) {                    /* Seitenfehler: Adresse aus CR2 */
        static char pf[] = " bei xxxx:xxxx, Adresse xxxxxxxxh";
        unsigned long ad = read_cr2();
        hex4(cs, pf + 5);
        hex4(ip, pf + 10);
        hex4((unsigned)(ad >> 16), pf + 24);
        hex4((unsigned)ad, pf + 28);
        m = pf;
    }

    if (vm) {                           /* Vollbild der Box ist gleich weg: */
        scat(box_fmsg, scat(box_fmsg, 0, exc_name(vec), 40), m, 86);  /* fuer CMD merken */
        klog_lvl = KL_WARN;
        klog(KDATA, (unsigned)"DOS-Box abgebrochen: ", 21);
        for (n = 0; box_fmsg[n]; n++)
            ;
        klog(KDATA, (unsigned)box_fmsg, n);
        klog(KDATA, (unsigned)"\n", 1);
    }
    if (((cs & 3) == 3 || vm) && current >= 0) {
        /* Fehler in einer Anwendung oder DOS-Box: nur sie beenden */
        klog_lvl = KL_ERR;
        tmsg(current, "\n", task[current].name, ": ");
        tmsg(current, exc_name(vec), m, "\nProgramm abgebrochen.\n");
        cur_kill();
    }
    scat(kmsg, scat(kmsg, scat(kmsg, 0, "KERNEL PANIC: ", 79), exc_name(vec), 79), m, 79);
    panic(kmsg);
}

/* ---- Hardware ---------------------------------------------------------- */
unsigned pic_mask = 0xFFBC;     /* (auch comirq.c) gesetztes Bit = IRQ maskiert  */

static void pic_update(void)
{
    unsigned f = irq_off();
    outb(0x21, pic_mask & 0xFF);
    outb(0xA1, pic_mask >> 8);
    irq_restore(f);
}


/* ---- Blockgeraete ----------------------------------------------------- */
struct blkdev blk[NBLK];
int nblk;
unsigned char blk_nm[NBLK];    /* letztes Lesen: kein Medium (CD) */
static unsigned char blk_chg[NBLK];   /* Wechselplatte: Unit Attention   */
static unsigned blk_rt[NBLK];         /* Wechselplatte: letzte Frage (Takt) */

extern void drv_call(unsigned code_sel, unsigned data_sel, unsigned entry,
                     unsigned req_off);
extern void devhlp_entry(void);
extern unsigned short devhlp_dx;

struct drvslot drv[NDRV];
static struct drv_req req;

int boot_session;

static const char *drv_name(int d)
{
    return drv[d].name;
}

/* Auftrag je Treiber (Phase 6): nur der Kopf bis blocks[1] - READ/WRITE/
   FLUSH enden bei 'count', DRV_CDAUDIO uebergibt zwei Werte in blocks[]
   (bis 30.12.2026 nur 28 Byte: blk_cmd schrieb damit Einheit, Status und
   Sektornummer im Auftrag der naechsten Gruppe um). Die uebrigen
   INIT-Felder bleiben in 'req' */
#define DRQ_SIZE 36
typedef char drq_passt[(unsigned)&((struct drv_req *)0)->blocks[2] <= DRQ_SIZE ? 1 : -1];
static unsigned char drq[NDRV + NXG][DRQ_SIZE];   /* [NDRV+x]: Gruppe x+1 */
#define DRQ(d) ((struct drv_req *)drq[d])
/* Sperre und Auftrag eines Blockgeraets: je Treiber; meldet der Treiber
   fuer eine Einheit eine Sperrgruppe 1-7 (IDE-Kanal, SCSI-Ziel), bekommt
   jedes Paar (Treiber, Gruppe) einen eigenen Platz x (blk[].grp = x + 1)
   mit eigener Sperre und eigenem Auftrag - die Gruppen arbeiten dann
   gleichzeitig im Treiber. Sind alle NXG Plaetze vergeben, bleibt es bei
   der Sperre des Treibers (richtig, nur nacheinander). */
signed char xg_drv[NXG];         /* Treiber des Platzes          */
unsigned char xg_grp[NXG];       /* Gruppe 1-7, 0 = Platz frei   */
#define DLB(dev)  (blk[dev].grp ? NDRV + blk[dev].grp : blk[dev].drv)
#define DRQB(dev) ((struct drv_req *)drq[blk[dev].grp ? NDRV + blk[dev].grp - 1 : blk[dev].drv])

static unsigned char xg_slot(int d, unsigned g)  /* -> blk[].grp */
{
    unsigned x, f = NXG;
    if (!g)
        return 0;
    for (x = 0; x < NXG; x++) {
        if (xg_drv[x] == d && xg_grp[x] == g)
            return (unsigned char)(x + 1);
        if (!xg_grp[x] && f == NXG)
            f = x;
    }
    if (f == NXG)
        return 0;
    xg_drv[f] = (signed char)d;
    xg_grp[f] = (unsigned char)g;
    return (unsigned char)(f + 1);
}

static void drv_request(int d, struct drv_req *r)  /* Sperre wird gehalten */
{
    unsigned long t0 = get_ticks();
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)r);
    if (kst_sel)                        /* PROCFS: DISKSTATS             */
        pf_disk(d, r, t0);
    if (r->status != DRV_OK)
        klog_disk(d, r);                /* DMESG: Lese-/Schreibfehler     */
}

/* ufs.c (Netzlaufwerk): auf die Antwort des Dienstes warten - wie im
   Treiber darf ein anderer Task die Kernelsperre haben (mit CLI rufen) */
static int ctx_room(int t);
unsigned __far kf_ufs_block(unsigned long id, unsigned t)
{
    unsigned r;
    if (current < 0)
        return proc_block(id, t);
    task[current].may_rel = (unsigned char)ctx_room(current);
    r = proc_block(id, t);
    task[current].may_rel = 0;
    return r;
}
unsigned __far kf_proc_run(unsigned long id) { return proc_run(id); }
unsigned __far kf_sig_waiting(void)
{
    return current >= 0 && (task[current].sig_pending & task[current].sig_mask) != 0;
}
void __far kf_sleep_ticks(unsigned n) { sleep_ticks(n); }   /* audio.c */
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr)
{
    return user_ok(sel, off, n, wr);
}
void __far kf_kseg_free(unsigned sel)
{
    mem_free(desc_base(&gdt[sel >> 3]) >> 12, PAGES(sel_limit(sel) + 1UL));
    gdt[sel >> 3].access = 0;
}

/* Diskette (floppy.c): eigene Sperre statt der Kernelsperre - Platz
   dl_owner[NDRV] (seit 6.2 frei). Solange ein Task sie haelt, gibt
   proc_block die Kernelsperre ab wie bei einem Treiberauftrag. */
static int ctx_room(int t);
void __far kf_fd_lock(void)
{
    if (current < 0)
        return;
    drv_lock(NDRV);
    task[current].may_rel = (unsigned char)ctx_room(current);
}
/* Ladersperre des NE-Laders (statt der Kernelsperre ueber das ganze
   Laden): vorher die Laufwerkssperre abgeben - wer gerade laedt, braucht
   sie zum Lesen (die Dateizugriffe nehmen sie danach selbst wieder) */
void __far kf_ne_lock(int on)
{
    if (current < 0)
        return;
    if (on) {
        vol_unlock_cur();
        drv_lock(NE_DL);
    } else
        drv_unlock(NE_DL);
}
int __far kf_ne_other(void)
{
    return dl_owner[NE_DL] && dl_owner[NE_DL] != current + 1;
}
void __far kf_fd_unlock(void)
{
    if (current < 0)
        return;
    task[current].may_rel = 0;
    drv_unlock(NDRV);
}

/* Auftrag in den eigenen DMABUF: waehrend der Treiber wartet, duerfen
   andere Tasks die Kernelsperre haben (proc_block) */
static int ctx_room(int t);
static void drv_request_rel(int d, struct drv_req *r)
{
    if (current < 0) {
        drv_request(d, r);
        return;
    }
    task[current].may_rel = (unsigned char)ctx_room(current);
    drv_request(d, r);
    task[current].may_rel = 0;
}

/* zuletzt gelesener oder geschriebener Sektor, steht noch in DMABUF
   (des laufenden Tasks; dmab_set vergisst ihn beim Wechsel) */
static int lc_dev = -1;
static unsigned long lc_lba;
static unsigned char blk_dirty[NBLK];   /* seit dem letzten Leeren beschrieben */

/* ---- Platten-Cache (CACHE=), wie SMARTDRV ------------------------------
   Daten in einem Stueck erweiterten Speichers (bc_lin), Bloecke zu 2 KB
   (4 Sektoren, Blockanfang lba & ~3), Zugriff ueber ein eigenes GDT-Fenster
   (bc_wsel), das vor jedem Zugriff auf den Block gelegt wird. Verwaltung
   (je Block 10 Byte + Hash-Tabelle) in einem Kernelsegment. Nur 512er-
   Geraete. Verdraengt wird nach dem Uhr-Verfahren (ref-Bit); Vorausgelesenes
   ("Strom", fat_read) kommt ohne ref-Bit herein und geht zuerst.
   Schreiben: Festplatten verzoegert (bc_delay Takte, CACHE=n,s), die Daten
   gehen beim Verdraengen, nach Ablauf der Frist (bc_lazy: Ende eines FAPI-
   Aufrufs mit Sperre, Warten auf Tasten) und in blk_flush auf die Platte;
   Disketten und bc_sync (Sauber-Bit) sofort. Verzoegert geschriebene
   Sektoren werden nie von vorausgelesenen ueberschrieben. */
#include "bcache.h"
unsigned              bc_n, bc_ndirty;
unsigned              bc_wsel;
static unsigned       bc_hand, bc_delay;
static unsigned long  bc_since, bc_round, bc_grow_t;
static unsigned bc_fmiss;               /* bc_flush_some: Fehlgriffe     */
/* Daten in einzelnen Seiten (4 KB = 2 Bloecke, 25.11.2026; vorher Stuecke
   zu 16 KB): bei Speichermangel gibt mem_alloc saubere Seiten zurueck
   (bc_reclaim), im Leerlauf waechst der Cache wieder (bc_regrow). Bloecke
   fehlender Seiten haben dev = -2. Die Seitennummer steht im geraden
   Eintrag (pg). Eintraege in bis zu BC_NSEG Kernelsegmenten zu je
   BC_PER, die Hash-Koepfe im ersten dahinter (bc_hoff) - bis 32 MB. */
#define BC_MAXKB    32768u              /* 16.384 Bloecke                */
unsigned              bc_esel[BC_NSEG], bc_hoff;
/* Eintragssegmente erst, wenn der Cache sie braucht (18.12.2026): bc_n
   zaehlt nur die angelegten Eintraege, bc_nmax die fuer die Hoechst-
   groesse. Vorher lagen bei viel RAM gleich 228 KB Eintraege fuer 32 MB
   da, auch wenn der Cache erst 1 MB gross war. */
unsigned              bc_nmax;          /* auch segpg.c (sa_soft)       */
static unsigned       bc_nseg;
unsigned              bc_nch, bc_present;     /* Seiten: alle / da   */
static unsigned       bc_growing;
#define BC_PG(c)    (BCE((c) << 1)->pg)
#define BC_LIN(i)   (PG_LIN(BCE((i) & ~1u)->pg) + ((unsigned)((i) & 1) << 11))
unsigned char         bc_sync;          /* fat.c: sofort schreiben       */
unsigned long         bc_hits, bc_miss;
static unsigned       cache_kb = 0xFFFF, cache_s = 5;   /* CACHE=kb,s,max */
static unsigned       cache_max = 0xFFFF;               /* 0xFFFF = nach Speicher */
unsigned              bc_minch;
static unsigned       bc_rsv;                 /* Mindeststuecke, Reserve KB */
static struct bce __far *bc_e(unsigned i)
{
    return (struct bce __far *)MK_FP(bc_esel[i >> 12], (i & (BC_PER - 1)) * sizeof(struct bce));
}

static void bc_unlink(unsigned i);
static pg_t bc_reclaim(unsigned pages);

/* eine fehlende Seite holen; 0 = ok (auch segpg.c sa_grow) */
int __far bc_chunk_get(unsigned c)
{
    pg_t u;
    bc_growing = 1;                     /* kein bc_reclaim waehrenddessen */
    u = mem_alloc_top();
    bc_growing = 0;
    if (!u)
        return -1;
    BC_PG(c) = u;
    BCE(c << 1)->dev = BCE((c << 1) + 1)->dev = -1;
    bc_present++;
    return 0;
}

/* naechstes Eintragssegment anlegen (je 4096 Eintraege = 8 MB Cache,
   im ersten dahinter die Hash-Koepfe); 0 = ok. Die neuen Bloecke fehlen
   (dev = -2), bc_regrow holt ihre Seiten. */
static int bc_seg_add(void)
{
    unsigned s = bc_nseg, c, i;
    if (s >= BC_NSEG || bc_n >= bc_nmax)
        return -1;
    c = bc_nmax - bc_n > BC_PER ? BC_PER : bc_nmax - bc_n;
    bc_growing = 1;                     /* kein bc_reclaim waehrenddessen */
    bc_esel[s] = kseg_alloc((unsigned long)(c * sizeof(struct bce) +
                                            (s ? 0 : BC_HASH * 2)));
    bc_growing = 0;
    if (!bc_esel[s])
        return -1;
    if (!s)
        bc_hoff = c * sizeof(struct bce);
    bc_nseg++;
    for (i = bc_n; i < bc_n + c; i++) {
        BCE(i)->dev = -2;
        BCE(i)->pg = 0;
    }
    bc_n += c;
    bc_nch = bc_n >> 1;
    return 0;
}

static unsigned bc_bsel;                /* 512 Byte unter 16 MB (bc_wb)  */
static unsigned long bc_bphys;

/* Speicher, den der Cache ueber seiner Mindestgroesse haelt (geht bei
   Bedarf zurueck) - zaehlt fuer DPMI/XMS der Boxen als frei */
unsigned long mem_avail_kb(void)
{
    unsigned long f = mem_free_kb();
    if (bc_present > bc_minch)
        f += (unsigned long)(bc_present - bc_minch) << 2;
    return f;
}

unsigned blk_cache_kb(void)
{
    return bc_present << 2;
}

/* Speichermangel: saubere Seiten von hinten freigeben, bis units Platz
   gemacht sind. Nur Tabellen, keine Plattenzugriffe. */
/* so viele Seiten behaelt der Cache auch bei Speichermangel: FAT, Stamm
   und die oft gelesenen Verzeichnisse - ohne sie ging mit 4 MB jede
   Namenssuche auf die Platte (Office-Setup: 220.000 Lesezugriffe je
   Minute auf dieselben Sektoren, 06.12.2026) */
#define BC_FLOOR 16

static pg_t bc_reclaim(unsigned units)
{
    unsigned c, k, freed = 0;
    struct bce __far *e;
    if (bc_growing)
        return 0;
    for (c = bc_nch; c-- > 0 && freed < units && bc_present > BC_FLOOR; ) {
        if (!BC_PG(c) || (mem_low_req && BC_PG(c) >= 0x1000))
            continue;                   /* fehlt / hilft ISA-DMA nicht   */
        for (k = 0; k < 2; k++)
            if (BCE((c << 1) + k)->dirty || (BCE((c << 1) + k)->ref & 0x80))
                break;
        if (k < 2)
            continue;                   /* noch Ungeschriebenes drin     */
        for (k = 0; k < 2; k++) {
            e = BCE((c << 1) + k);
            if (e->dev >= 0)
                bc_unlink((c << 1) + k);
            e->dev = -2;
        }
        mem_free(BC_PG(c), 1);
        BC_PG(c) = 0;
        bc_present--;
        freed++;
    }
    return freed;
}

/* letzter Versuch 0,9 s her? */
static int bc_short(void)
{
    return get_ticks() - bc_grow_t >= 91;
}

/* im Leerlauf (mit Kernelsperre, alle 0,9 s): fehlende Stuecke holen -
   bis zur Mindestgroesse, solange 256 KB frei bleiben, darueber nur,
   solange die Reserve (bc_rsv) frei bleibt; je Durchgang hoechstens
   1 MB, damit der Cache nach und nach waechst */
static void bc_regrow(void)
{
    unsigned c, n = 0;
    if (!bc_short())
        return;
    bc_grow_t = get_ticks();
    if (bc_present == bc_nch) {         /* alles da: naechstes Segment,  */
        if (mem_free_kb() < bc_rsv + 16UL + 60 || bc_seg_add())  /* wenn */
            return;                     /* die Reserve frei bleibt       */
    }
    for (c = 0; c < bc_nch && n < 256; c++)
        if (!BC_PG(c)) {
            if (mem_free_kb() < (bc_present < bc_minch ? 256 + 16 : bc_rsv + 16UL) ||
                bc_chunk_get(c))
                return;
            n++;
        }
}

static void cache_info(struct fapi_cacheinfo __far *ci, unsigned size)
{
    ci->kb = bc_present << 2;           /* gerade belegt (kann schrumpfen) */
    if (size >= sizeof(*ci)) {          /* 6.0: Grenzen des dynamischen Caches */
        ci->min_kb = bc_minch << 2;
        ci->max_kb = (bc_nmax >> 1) << 2;
    }
    ci->delay_s = bc_n && bc_delay ? cache_s : 0;
    ci->hits = bc_hits;
    ci->misses = bc_miss;
    ci->dirty = bc_ndirty;
}

static unsigned bc_hash(int dev, unsigned long blba)
{
    return BC_HASHV(dev, (unsigned)blba, (unsigned)(blba >> 16));
}

static void bc_win(unsigned i)          /* Fenster auf Block i            */
{
    swin(bc_wsel, BC_LIN(i), 2047);
}

static unsigned bc_lookup(int dev, unsigned long blba)
{
    unsigned i = BCH(bc_hash(dev, blba));
    while (i != BC_END && (BCE(i)->dev != dev || BCE(i)->lba != blba))
        i = BCE(i)->next;
    return i;
}

static void bc_unlink(unsigned i)
{
    struct bce __far *e = BCE(i);
    unsigned h = bc_hash(e->dev, e->lba), k = BCH(h);
    if (k == i)
        BCH(h) = e->next;
    else {
        while (k != BC_END && BCE(k)->next != i)
            k = BCE(k)->next;
        if (k != BC_END)
            BCE(k)->next = e->next;
    }
    e->dev = -1;
}

static int bc_writeback(int dev);

/* verzoegerte Sektoren eines Blocks auf die Platte. Der Block ist dabei
   "belegt" (ref Bit 7): nicht verdraengen, nicht freigeben, nicht ein
   zweites Mal schreiben. Mit eigener Ablage (Phase 6) geht jeder Sektor
   ueber den Schreibpuffer des Tasks (WBUF, 512 Byte), und der Treiber darf
   die Kernelsperre abgeben; das Geaendert-Bit wird vorher geloescht - wer
   waehrenddessen in den Block schreibt, setzt es neu, und es wird spaeter
   geschrieben. Ohne eigene Ablage direkt aus dem Cache-Fenster (bc_wsel ist
   gemeinsam, also mit Sperre). Kann der Treiber mehrere Bloecke (used & 4 =
   DRV_CNT_WMULTI), schreibt zuerst bc_gather (cdra.c) bis zu 64 auf der
   Platte benachbarte Sektoren in einem Auftrag; nach einem Fehler dort
   hier Sektor fuer Sektor. */
int __far bc_gather(unsigned i, unsigned s, unsigned max);
static void bc_wb(unsigned i)
{
    struct bce __far *e = BCE(i);
    int dev = e->dev, own = current >= 0 && ctx_room(current);
    struct blkdev *b = &blk[dev];
    struct drv_req *r = DRQB(dev);
    unsigned s, tries, bit, n, had;

    e->ref |= 0x80;
    drv_lock(DLB(dev));
    had = e->dirty;                     /* 0: blk_write war schneller und */
                                        /* hat den Block schon abgezogen */
    for (s = 0; s < 4; s++) {
        bit = 1 << s;
        if (!(e->dirty & bit))
            continue;
        if ((drv[b->drv].used & 4) && (n = bc_gather(i, s, drv[b->drv].maxcnt)) != 0) {
            s += n - 1;
            continue;
        }
        e->dirty &= ~bit;
        for (tries = 0; tries < 2; tries++) {
            bc_win(i);
            r->cmd = DRV_WRITE;
            r->unit = b->unit;
            r->count = 1;
            r->status = DRV_ERR_IO;
            r->lba = e->lba + s;
            if (own) {
                far_copy(WBUF, 0, bc_wsel, s << 9, 512);
                r->buf_phys = wbuf_phys;
                r->buf_sel = WBUF;
                r->buf_off = 0;
                drv_request_rel(b->drv, r);
            } else if (bc_bsel && BC_LIN(i) + (s << 9) >= 0xFFFE00UL) {
                far_copy(bc_bsel, 0, bc_wsel, s << 9, 512); /* ISA-DMA  */
                r->buf_phys = bc_bphys;     /* (AHA-154x) erreicht nur   */
                r->buf_sel = bc_bsel;       /* 16 MB - drv_request haelt */
                r->buf_off = 0;             /* die Kernelsperre, niemand */
                drv_request(b->drv, r);     /* sonst nimmt den Puffer    */
            } else {
                r->buf_phys = BC_LIN(i) + (s << 9);
                r->buf_sel = bc_wsel;
                r->buf_off = s << 9;
                drv_request(b->drv, r);
            }
            if (r->status == DRV_OK)
                break;
        }
        if (r->status != DRV_OK) {
            werr_lost(dev, e->lba + s);
            if (!(e->dirty & bit))
                e->valid &= ~bit;
        }
    }
    blk_dirty[dev] = 1;
    drv_unlock(DLB(dev));
    e->ref &= 0x7F;
    if (had && !e->dirty && bc_ndirty)
        bc_ndirty--;
}

/* fuer bc_gather (cdra.c): Fenster auf Block i; n Sektoren schreiben, die
   Sperre des Geraets haelt der Aufrufer -> 0 = ok */
void __far kf_bc_win(unsigned i) { bc_win(i); }
int __far kf_dev_write(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel)
{
    struct drv_req *r = DRQB(dev);
    r->cmd = DRV_WRITE;
    r->unit = blk[dev].unit;
    r->count = (unsigned char)n;
    r->status = DRV_ERR_IO;
    r->lba = lba;
    r->buf_phys = phys;
    r->buf_sel = sel;
    r->buf_off = 0;
    drv_request_rel(blk[dev].drv, r);
    return r->status;
}
/* ... mit Sperre und Folgen wie blk_write, fuer rem_write (cdra.c)         */
int __far kf_rem_write(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel)
{
    int rc;
    drv_lock(DLB(dev));
    rc = kf_dev_write(dev, lba, n, phys, sel);
    if (rc == DRV_ERR_CHANGED || rc == DRV_ERR_NOTREADY)
        blk_chg[dev] = 1;
    drv_unlock(DLB(dev));
    if (rc == DRV_OK)
        blk_dirty[dev] = 1;
    lc_dev = -1;
    return rc;
}

/* Platz fuer einen Block: frei, sonst ohne ref-Bit und sauber, sonst ohne
   ref-Bit (vorher schreiben) */
static unsigned bc_victim(void)
{
    unsigned n, i, dirty_c = BC_END;
    struct bce __far *e;
    for (n = 0; n < 2 * bc_n; n++) {
        i = bc_hand;
        if (++bc_hand >= bc_n)
            bc_hand = 0;
        e = BCE(i);
        if (e->dev == -1)
            return i;
        if (e->dev < 0)
            continue;                   /* Seite fehlt                   */
        if (e->ref & 0x80)
            continue;                   /* wird gerade geschrieben       */
        if (e->ref) {
            e->ref = 0;
            continue;
        }
        if (!e->dirty)
            return i;
        if (dirty_c == BC_END)
            dirty_c = i;
    }
    return dirty_c;                     /* BC_END: kein Platz            */
}

/* Sektor aus DMABUF+off in den Cache legen (oder dort erneuern) -> Block.
   stream Bit 0: vorausgelesen (ohne ref-Bit), Bit 1: von der Platte - beide
   ueberschreiben nie, was schon im Cache steht (Phase 6: waehrend ein Task
   liest, darf ein anderer schreiben; auch schon Zurueckgeschriebenes ist
   neuer als das vorher Gelesene, 24.12.2026) */
static unsigned bc_put(int dev, unsigned long lba, unsigned off, int stream)
{
    unsigned long blba = lba & ~3UL;
    unsigned s = (unsigned)lba & 3, i, h;
    struct bce __far *e;
    if (!bc_n || blk[dev].bsize != 512)
        return BC_END;
    i = bc_lookup(dev, blba);
    while (i == BC_END) {
        unsigned v = bc_victim();
        if (v == BC_END)
            return BC_END;
        e = BCE(v);
        if (e->dev >= 0 && e->dirty) {
            bc_wb(v);                   /* kann schlafen: danach alles   */
            i = bc_lookup(dev, blba);   /* neu pruefen                   */
            continue;
        }
        if (e->dev >= 0)
            bc_unlink(v);
        i = v;
        e->lba = blba;
        e->dev = (signed char)dev;
        e->valid = e->dirty = e->ref = 0;
        h = bc_hash(dev, blba);
        e->next = BCH(h);
        BCH(h) = i;
        break;
    }
    e = BCE(i);
    if ((stream & 3) && ((e->dirty | e->valid) & (1 << s)))
        return i;                       /* Cache ist neuer als die Platte */
    if (!(stream & 1))
        e->ref |= 1;
    bc_win(i);
    far_copy(bc_wsel, s << 9, DMABUF, off, 512);
    e->valid |= 1 << s;
    return i;
}

static void bc_drop_dev(int dev)        /* Diskette gewechselt           */
{
    unsigned i;
    for (i = 0; i < bc_n; i++)
        if (BCE(i)->dev == dev && !BCE(i)->dirty)
            bc_unlink(i);
}

/* alle verzoegerten Daten schreiben */
static void bc_flush(void)
{
    unsigned i;
    unsigned n = 0;
    for (i = 0; i < bc_n; i++)
        if (BCE(i)->dev >= 0 && BCE(i)->dirty && !(BCE(i)->ref & 0x80))
            bc_wb(i);
    for (i = 0; i < bc_n; i++)          /* waehrenddessen neu Geschriebenes */
        if (BCE(i)->dev >= 0 && (BCE(i)->dirty || (BCE(i)->ref & 0x80)))
            n++;
    bc_ndirty = n;
}

/* im Leerlauf: hoechstens max Bloecke schreiben (reihum ab bc_fpos) */
static unsigned bc_fpos;
/* Je Aufruf hoechstens BC_FSCAN Eintraege ansehen: bei wenigen
   geaenderten Bloecken lief die Suche sonst in einem FAPI-Aufruf ueber den
   ganzen Cache (8 MB = 4.096 Eintraege, ~40 ms auf dem 386) - bezahlt hat
   der, der gerade zufaellig rief (in 86Box: die GUI beim Neuzeichnen).
   bc_fmiss zaehlt ueber Aufrufe hinweg; erst eine ganze Runde ohne Fund
   heisst: nichts mehr geaendert. Jedes neue Verzoegert-Schreiben (blk_write)
   setzt bc_fmiss auf 0 - sonst zaehlte ein Block, der erst geaendert wurde,
   nachdem die Runde an ihm vorbei war, als gesehen: bc_ndirty fiel auf 0,
   und er blieb bis zum naechsten Schreiben im Speicher (86Box, 16.12.2026:
   Teile einer unter PowerPoint kopierten Datei fehlten nach dem Abschalten
   noch Minuten spaeter). Ein Block, der gerade geschrieben wird (ref-Bit
   80h), zaehlt nicht als Fehlgriff. bc_since rueckt mit jeder Runde nach:
   kommen laufend neue Daten, fiele bc_ndirty nie auf 0, und die Frist
   waere von da an immer abgelaufen (22.12.2026). */
#define BC_FSCAN 256
static void bc_flush_some(unsigned max)
{
    unsigned n;
    for (n = 0; n < BC_FSCAN && max; n++) {
        unsigned i = bc_fpos;
        if (!i) {                       /* Runde um: was vor ihrem Beginn */
            bc_since = bc_round;        /* geaendert war, ist geschrieben */
            bc_round = get_ticks();
        }
        if (++bc_fpos >= bc_n)
            bc_fpos = 0;
        if (BCE(i)->dev >= 0 && BCE(i)->dirty) {
            if (!(BCE(i)->ref & 0x80)) {
                bc_wb(i);
                max--;
            }
            bc_fmiss = 0;
        } else if (++bc_fmiss >= bc_n) {    /* ganze Runde ohne Fund     */
            bc_ndirty = 0;
            bc_fmiss = 0;
            return;
        }
    }
}

/* Mehr als die Haelfte der Bloecke wartet auf das Schreiben (bc_present zaehlt
   Stuecke zu zwei Bloecken): nicht erst die Frist abwarten. Sonst fuellte
   beim Kopieren mit 4 MB Ungeschriebenes den ganzen Cache, FAT und
   Verzeichnisse flogen hinaus und wurden dauernd neu gelesen (386DX/40 in
   86Box, 30.12.2026: 146 Dateien 32 statt 14 s) */
static int bc_full(void)
{
    return bc_ndirty > bc_present;
}

/* Frist abgelaufen? Dann schreiben (mit Kernelsperre gerufen) */
static int bc_due(void)
{
    return bc_ndirty && (bc_full() || get_ticks() - bc_since >= bc_delay);
}

/* Am Ende eines FAPI-Aufrufs erst nach der doppelten Frist: im Leerlauf
   (sleep_ticks) schreibt der Kernel schon nach der einfachen. Sonst zahlte
   ein Programmstart, der gerade auf die Frist fiel, fuer die Daten davor
   (NOTEPAD auf dem P3B-F 40 statt 31 ms). */
static int bc_late(void)
{
    return bc_ndirty && (bc_full() || get_ticks() - bc_since >= 2UL * bc_delay);
}

static int bc_writeback(int dev)
{
    return bc_delay && !bc_sync && blk[dev].drv >= 0 && !IS_REM(dev);
}

/* Diskette gewechselt? Der Treiber erkennt Wechsel und Format; dann
   Groesse neu und ihre Cache-Eintraege weg. -> 1 gewechselt/neu */
/* Wechselplatte (SCSI-ZIP/MO): Treiber fragen (TEST UNIT READY), aber
   hoechstens alle 2 s (ohne Medium 1 s) - einen Wechsel dazwischen meldet
   das Geraet beim naechsten Zugriff als Unit Attention (blk_chg). */
static int rem_media(int dev)
{
    struct blkdev *b = &blk[dev];
    struct drv_req *r;
    unsigned now = get_ticks() | 1, st, ch;
    unsigned long cap;

    if (!blk_chg[dev] && blk_rt[dev] && now - blk_rt[dev] < (blk_nm[dev] ? 100u : 200u))
        return 0;
    drv_lock(DLB(dev));
    r = DRQB(dev);
    r->cmd = DRV_MEDIA;
    r->unit = b->unit;
    r->count = 0;
    r->status = DRV_ERR_IO;
    r->lba = 0;
    r->buf_phys = dmab_phys;
    r->buf_sel = DMABUF;
    r->buf_off = 0;
    drv_request_rel(b->drv, r);         /* eigener DMABUF: Sperre darf weg */
    st = r->status;
    ch = r->count;
    cap = r->lba;
    drv_unlock(DLB(dev));
    blk_rt[dev] = now;
    if (st == DRV_ERR_NOTREADY) {
        ch = !blk_nm[dev];
        blk_nm[dev] = 1;
        blk_chg[dev] = 0;
    } else if (st == DRV_OK) {
        ch = ch || blk_nm[dev] || blk_chg[dev];
        blk_nm[dev] = 0;
        blk_chg[dev] = 0;
        if (ch && cap)
            b->blocks = cap;
    } else
        return 0;
    if (ch) {
        lc_dev = -1;
        bc_drop_dev(dev);
    }
    return ch;
}

/* Medium auswerfen (FAPI_EJECT): Treiberbefehl DRV_EJECT, danach gilt
   das Medium als weg (Cache des Geraets verworfen) -> Treiberstatus */
/* Befehl ohne Blockdaten an ein Geraet (EJECT, CDAUDIO: fn, a, b, Laenge
   der Antwort in DMABUF bzw. dr_sel) -> Treiberstatus */
unsigned long dr_phys;                  /* cdra.c: anderer Puffer (sonst  */
unsigned dr_sel;                        /* DMABUF), gilt fuer einen Aufruf */
int __far blk_cmd(int dev, unsigned char cmd, unsigned char fn, unsigned long a,
                  unsigned long b, unsigned len)
{
    struct drv_req *r;
    int st;
    unsigned ds = dr_sel;
    unsigned long dp = dr_phys;
    dr_sel = 0;                         /* vor dem ersten Schlafpunkt     */
    if (!ds) {
        ds = DMABUF;
        dp = dmab_phys;
    }
    drv_lock(DLB(dev));
    lc_dev = -1;                        /* Antwort ueberschreibt DMABUF: */
    r = DRQB(dev);                      /* der Sektor darin gilt nicht mehr */
    r->cmd = cmd;
    r->unit = blk[dev].unit;
    r->status = DRV_ERR_CMD;
    r->count = fn;
    r->lba = a;
    r->blocks[0] = b;
    r->blocks[1] = len;
    r->buf_phys = dp;
    r->buf_sel = ds;
    r->buf_off = 0;
    drv_request_rel(blk[dev].drv, r);   /* eigener DMABUF: Sperre darf weg */
    st = r->status;
    drv_unlock(DLB(dev));
    return st;
}

static int blk_eject(int dev)
{
    int st = blk_cmd(dev, DRV_EJECT, 0, 0, 0, 0);
    if (st != DRV_ERR_CMD) {
        lc_dev = -1;
        bc_drop_dev(dev);
        blk_nm[dev] = 1;
        blk_chg[dev] = 1;
    }
    return st;
}

int blk_media(int dev)
{
    int r;
    if (dev >= 0 && dev < nblk && IS_REM(dev))
        return rem_media(dev);
    if (dev < 0 || !IS_FLOPPY(dev))
        return 0;
    r = fd_check(blk[dev].unit);
    blk[dev].blocks = fd_size(blk[dev].unit);
    if (r) {
        lc_dev = -1;
        bc_drop_dev(dev);
    }
    return r;
}

/* kein Medium: Diskette (Wechselleitung/READ ID) oder CD (der Treiber
   meldet beim letzten Lesen DRV_ERR_NOTREADY) */
int blk_nomedia(int dev)
{
    if (dev < 0)
        return 0;
    if (IS_FLOPPY(dev))
        return fd_nomedia(blk[dev].unit);
    return blk_nm[dev];
}

/* Diskette kann gewechselt sein: ihre Eintraege weg */
void blk_invalidate(void)
{
    int dev;
    lc_dev = -1;
    for (dev = 0; dev < nblk; dev++)
        if (IS_FLOPPY(dev))
            bc_drop_dev(dev);
}

/* Treiberaufruf: n Bloecke ab lba nach DMABUF; 0 = ok */
static int dev_read(int dev, unsigned long lba, unsigned n)
{
    struct blkdev *b = &blk[dev];
    struct drv_req *r;
    int rc;
    unsigned ds = dr_sel;
    unsigned long dp = dr_phys;
    dr_sel = 0;                         /* vor dem ersten Schlafpunkt     */

    if (b->drv == DRV_BIOS)             /* Rueckfall (biosdisk.c)        */
        return bios_rw(b->unit, lba, n, 0);
    if (b->drv < 0)
        return fd_read(b->unit, (unsigned)lba) ? -1 : 0;   /* immer einer */
    drv_lock(DLB(dev));
    r = DRQB(dev);
    r->cmd = DRV_READ;
    r->unit = b->unit;
    r->count = (unsigned char)n;
    r->status = DRV_ERR_IO;
    r->lba = lba;
    r->buf_phys = ds ? dp : dmab_phys;  /* nach drv_lock: unser DMABUF   */
    r->buf_sel = ds ? ds : DMABUF;
    r->buf_off = 0;
    drv_request_rel(b->drv, r);
    blk_nm[dev] = r->status == DRV_ERR_NOTREADY;    /* CD: keine drin */
    if (r->status == DRV_ERR_CHANGED)
        blk_chg[dev] = 1;
    rc = r->status == DRV_OK ? 0 : -1;
    drv_unlock(DLB(dev));
    return rc;
}

/* Sektor lba nach DMABUF (Offset 0). Fehlt er im Cache, liest es bis zu n
   Sektoren am Stueck und legt die folgenden als Strom-Eintraege ab. */
int blk_read_n(int dev, unsigned long lba, unsigned n)
{
    struct blkdev *b;
    unsigned k, max, i, s;

    if (dev == lc_dev && lba == lc_lba)
        return 0;
    if (dev < 0 || dev >= nblk)
        return -1;
    b = &blk[dev];
    if (lba >= b->blocks)
        return -1;
    lc_dev = -1;
    if (b->drv == DRV_LOOP) {           /* Loop: liest ueber den Traeger */
        if (loop_read(dev, lba))
            return -1;
        lc_dev = dev;
        lc_lba = lba;
        return 0;
    }
    s = (unsigned)lba & 3;
    if (bc_n && b->bsize == 512 && (i = bc_lookup(dev, lba & ~3UL)) != BC_END &&
        (BCE(i)->valid & (1 << s))) {
        bc_win(i);
        far_copy(DMABUF, 0, bc_wsel, s << 9, 512);
        if (n == 1)
            BCE(i)->ref |= 1;
        bc_hits++;
        lc_dev = dev;
        lc_lba = lba;
        return 0;
    }
    bc_miss++;
    if (b->bsize == 2048 && (drv[b->drv].used & 2))
        return cd_ra(dev, lba, n);      /* CD: 32 KB am Stueck (cdra.c)  */
    max = b->drv == DRV_BIOS ? 4 : b->drv < 0 ? 1 : drv[b->drv].maxcnt;
    if (b->bsize != 512 || !bc_n)
        max = 1;                        /* ohne Cache haette es keinen Sinn */
    if (n > max)
        n = max;
    if (n < 1)
        n = 1;
    if (b->blocks - lba < n)
        n = (unsigned)(b->blocks - lba);
    /* nur bis zum ersten Sektor, der schon im Cache steht: ist er geaendert,
       hat die Platte noch den alten Inhalt, und das Ablegen (bc_put) kann
       ihn gerade zurueckschreiben und verdraengen - dann kam das Alte in den
       Cache (24.12.2026, UGROW: drei Sektoren Nullen) */
    for (k = 1; k < n; k++)
        if ((i = bc_lookup(dev, (lba + k) & ~3UL)) != BC_END &&
            (BCE(i)->valid & (1 << ((unsigned)(lba + k) & 3))))
            n = k;
    if (n > DMABUF_SIZE / 512) {
        if (hd_ra(dev, lba, n))         /* bis 64 am Stueck (cdra.c)     */
            goto put;
        n = DMABUF_SIZE / 512;
    }
    if (dev_read(dev, lba, n)) {
        if (n == 1 || dev_read(dev, lba, 1))    /* Fehler: einzeln nochmal */
            return -1;
        n = 1;
    }
    bc_put(dev, lba, 0, (n > 1) | 2);   /* 2: von der Platte gelesen     */
    for (k = 1; k < n; k++)
        bc_put(dev, lba + k, k << 9, 1);
put:
    if (bc_n && b->bsize == 512 && (i = bc_lookup(dev, lba & ~3UL)) != BC_END &&
        (BCE(i)->dirty & (1 << s))) {   /* kann nicht sein, sicher ist sicher */
        bc_win(i);
        far_copy(DMABUF, 0, bc_wsel, s << 9, 512);
    }
    lc_dev = dev;
    lc_lba = lba;
    return 0;
}
/* Vorauslesen (cdra.c hd_ra): Sektor sel:off in den Cache */
void __far kf_bc_fill(int dev, unsigned long lba, unsigned sel, unsigned off, int st)
{
    far_copy(DMABUF, 0, sel, off, 512);
    bc_put(dev, lba, 0, st);
}
int __far kf_dev_read(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel)
{
    dr_phys = phys;
    dr_sel = sel;
    return dev_read(dev, lba, n);
}

int blk_read(int dev, unsigned long lba)
{
    return blk_read_n(dev, lba, 1);
}

/* DMABUF in einen Sektor schreiben (Festplatte: verzoegert im Cache).
   0 = ok, -1 Fehler, -2 schreibgeschuetzt */
int blk_write(int dev, unsigned long lba)
{
    struct blkdev *b = &blk[dev];
    int rc;
    unsigned i, bit = 1 << ((unsigned)lba & 3);

    lc_dev = -1;
    if (dev < 0 || dev >= nblk || lba >= b->blocks)
        return -1;
    if (b->bsize != 512)
        return -2;                      /* CD-ROM, ISO-Loop           */
    if (b->drv == DRV_LOOP)
        return loop_write(dev, lba);    /* ueber den Traeger          */
    if (bc_n && bc_writeback(dev)) {    /* verzoegert                 */
        i = bc_put(dev, lba, 0, 0);
        if (i != BC_END) {
            if (!BCE(i)->dirty) {
                if (!bc_ndirty)
                    bc_since = bc_round = get_ticks();
                bc_ndirty++;
            }
            BCE(i)->dirty |= bit;
            bc_fmiss = 0;               /* Runde neu (bc_flush_some)     */
            lc_dev = dev;
            lc_lba = lba;
            return 0;
        }
    }
    if (b->drv < 0) {
        rc = b->drv == DRV_BIOS ? bios_rw(b->unit, lba, 1, 1) :
             fd_write(b->unit, (unsigned)lba);
    } else {
        drv_lock(DLB(dev));
        rc = kf_dev_write(dev, lba, 1, dmab_phys, DMABUF);
        if (rc == DRV_ERR_CHANGED || rc == DRV_ERR_NOTREADY)
            blk_chg[dev] = 1;
        rc = rc == DRV_OK ? 0 : rc == DRV_ERR_WP ? -2 : -1;
        if (rc == -1)
            werr_bad(dev, lba);         /* der Rufer erfaehrt es selbst  */
        drv_unlock(DLB(dev));
        if (!rc)
            blk_dirty[dev] = 1;
    }
    if (bc_n && b->bsize == 512 && (i = bc_lookup(dev, lba & ~3UL)) != BC_END) {
        if (rc)
            BCE(i)->valid &= ~bit;      /* Inhalt unsicher            */
        else if (BCE(i)->dirty & bit) { /* jetzt auf der Platte       */
            BCE(i)->dirty &= ~bit;
            if (!BCE(i)->dirty && bc_ndirty)
                bc_ndirty--;
        }
    }
    if (rc)
        return rc;
    bc_put(dev, lba, 0, 0);
    lc_dev = dev;                       /* DMABUF entspricht jetzt dem Sektor */
    lc_lba = lba;
    return 0;
}

/* Schreib-Caches der Platten leeren (FLUSH CACHE / SYNCHRONIZE CACHE).
   Was dabei verloren geht, merkt werr.c je Laufwerk */
void blk_flush(void)
{
    int dev, d;
    unsigned x, m;
    loop_sync_all();                    /* gepackte Cluster der Loops    */
    bc_flush();                         /* verzoegerte Daten zuerst      */
    fd_sync();                          /* Spurpuffer der Diskette       */
    for (dev = 1; dev < nblk; dev++)    /* was ein anderer Task gerade   */
        if (blk[dev].drv >= 0) {        /* schreibt, gehoert dazu        */
            drv_lock(DLB(dev));
            drv_unlock(DLB(dev));
        }
    for (dev = 1; dev < nblk; dev++) {
        if (!blk_dirty[dev] || blk[dev].drv < 0)
            continue;                   /* Diskette, INT 13h: kein FLUSH */
        d = blk[dev].drv;
        for (m = 0; dev < nblk; dev++)  /* je Treiber einmal          */
            if (blk[dev].drv == d && blk_dirty[dev]) {
                blk_dirty[dev] = 0;
                m |= 1U << dev;
            }
        drv_lock(d);                    /* alle Gruppen: FLUSH geht an  */
        for (x = 0; x < NXG; x++)       /* alle Einheiten (aufsteigend) */
            if (xg_grp[x] && xg_drv[x] == d)
                drv_lock(NDRV + 1 + x);
        DRQ(d)->cmd = DRV_FLUSH;
        DRQ(d)->status = DRV_ERR_IO;
        DRQ(d)->lba = 0;
        drv_request_rel(d, DRQ(d));
        if (DRQ(d)->status == DRV_ERR_IO)
            werr_flush(m, DRQ(d)->lba);
        for (x = NXG; x-- > 0; )
            if (xg_grp[x] && xg_drv[x] == d)
                drv_unlock(NDRV + 1 + x);
        drv_unlock(d);
        dev = 0;                        /* von vorn: naechster Treiber */
    }
}

/* ---- Auslagerung (swap.c): Hilfen im ersten Segment -------------------- */
extern unsigned sw_buf;
extern unsigned long sw_bphys;
void __far kf_klock_enter(void) { klock_enter(); }

/* MSCDEX in der DOS-Box (redir.c): Laufwerk d ein CD-Laufwerk (Blockgroesse
   2048, auch ISO-Loop)? -> Bloecke, 0 = nein */
unsigned long __far kf_cd_blocks(int d)
{
    int dev;
    if (d < 0 || d >= NDRIVE)
        return 0;
    dev = vol[d].blk;                   /* erst die Art: vol_present fragt
                                           bei Disketten das Laufwerk (MSCDEX-
                                           Abfrage je Laufwerk, ~0,4 s)     */
    if (dev < 0 || dev >= nblk || blk[dev].bsize != 2048 ||
        !vol_present(d) || join_hidden(d) || subst_real(d) != (unsigned)d)
        return 0;
    return blk[dev].blocks ? blk[dev].blocks : 1;
}

/* kf_cd_read steht in cdra.c */

void __far kf_klock_leave(void) { klock_leave(); }
void __far kf_blk_flush(void) { blk_flush(); }

/* n Sektoren ab lba direkt ueber den Treiber von/nach sw_buf:off (ohne
   Cache - die Sektoren der Auslagerungsdatei liest sonst niemand) */
int __far kf_swap_rw(int dev, unsigned long lba, unsigned n, unsigned off, int wr)
{
    struct drv_req *r;
    int g = DLB(dev), d = blk[dev].drv;
    unsigned k;

    if (current >= 0 && dl_owner[g] == current + 1)
        return -1;                      /* mitten im eigenen Auftrag     */
    drv_lock(g);
    r = DRQB(dev);
    while (n) {
        k = n < drv[d].maxcnt || !drv[d].maxcnt ? n : drv[d].maxcnt;
        if (wr && !(drv[d].used & 4))
            k = 1;                      /* Schreiben je Sektor wie blk_write,
                                           ausser der Treiber meldet
                                           DRV_CNT_WMULTI (frueher kam von
                                           jeder ausgelagerten Seite nur der
                                           erste Sektor an) */
        r->cmd = wr ? DRV_WRITE : DRV_READ;
        r->unit = blk[dev].unit;
        r->count = (unsigned char)k;
        r->status = DRV_ERR_IO;
        r->lba = lba;
        r->buf_phys = sw_bphys + off;
        r->buf_sel = sw_buf;
        r->buf_off = off;
        drv_request(d, r);
        if (r->status != DRV_OK)
            break;
        lba += k;
        off += k << 9;
        n -= k;
    }
    drv_unlock(g);
    if (wr && !n)
        blk_dirty[dev] = 1;
    return n ? -1 : 0;
}

/* Absturzprotokoll (panic.c): Sektoren direkt ueber den Treiber, ohne
   Sperre und Cache - nur wenn gerade niemand in diesem Treiber steckt.
   Aufrufer: panic (current = -1, Interrupts an). -> 0 gut */
int __far kf_pn_io(int dev, unsigned long lba, unsigned n, unsigned long phys,
                   unsigned sel, int wr)
{
    struct drv_req *r;
    int d = blk[dev].drv;
    if (d < 0 || d >= NDRV || dl_owner[DLB(dev)] || dl_owner[d])
        return -1;
    r = DRQB(dev);
    r->cmd = wr ? DRV_WRITE : DRV_READ;
    r->unit = blk[dev].unit;
    r->count = (unsigned char)n;
    r->status = DRV_ERR_IO;
    r->lba = lba;
    r->buf_phys = phys;
    r->buf_sel = sel;
    r->buf_off = 0;
    drv_request(d, r);
    return r->status == DRV_OK ? 0 : -1;
}

/* Interruptroutinen der Treiber (start.asm: irq_common) */
extern unsigned char kbd_aux;           /* start.asm: PS/2-Maus aktiv    */
extern unsigned short irq_hoff[48], irq_hcs[48], irq_hds[48];

/* Treiber zu seinem Datenselektor, -1 = keiner */
static int drv_of(unsigned dsel)
{
    int d;
    for (d = 0; d < NDRV; d++)
        if (drv[d].used && DRVD_SEL(d) == (dsel & ~3))
            return d;
    return -1;
}

unsigned char kseg_own[NKSEG];  /* Treiber + 1, der es holte (DevHlp) */
static signed char mou_drv = -1;        /* Maustreiber (DH_MOUREG)        */

/* DevHlp: Dienste des Kernels fuer Treiber */
unsigned devhlp_dispatch(unsigned fn, unsigned dsel, unsigned bx, unsigned cx)
{
    const char __far *p;
    unsigned n;
    int d;

    switch (fn) {
    case DH_SETIRQ:                     /* Tabelle in apm.c (irq_set)     */
        if (irq_set(drv_of(dsel), bx, cx))
            return 1;
        bx &= 15;
        pic_mask &= ~(1u << bx);
        if (bx >= 8)
            pic_mask &= ~4u;            /* Kaskade zum zweiten PIC       */
        pic_update();
        return 0;
    case DH_UNSETIRQ:
        if ((n = irq_unset(drv_of(dsel), bx)) == 0) {
            pic_mask |= 1u << bx;       /* niemand mehr am IRQ            */
            pic_update();
        }
        return n == 1;
    case DH_PROCBLOCK:
        d = drv_of(dsel);
        return proc_block(((unsigned long)(d & 0xFF) << 16) | bx, cx);
    case DH_PROCRUN:
        d = drv_of(dsel);
        return proc_run(((unsigned long)(d & 0xFF) << 16) | bx);
    case DH_MOUREG:
        mou_drv = (signed char)drv_of(dsel);
        vio_mou_reg(bx, cx);
        return 0;
    case DH_MOUEVENT:
    case DH_MOUEVENT2:
    case DH_MOUABS:
        return vio_mou_event(fn, bx, cx, dsel);
    case DH_KBDLOCK:
        kbd_aux = (unsigned char)((bx & 2) != 0);
        if (bx & 1)
            pic_mask |= 2u;
        else
            pic_mask &= ~2u;
        pic_update();
        return 0;
    case DH_BLKREAD:
        return blk_read_n((int)(bx & 0xFF), ((unsigned long)devhlp_dx << 16) | cx, (bx >> 8) + 1) ? 1 : 0;
    case DH_PAGES:                      /* 6.6: Seiten fuer den Balloon   */
        return drv_pages(bx, dsel, devhlp_dx);
    case DH_GFXFG:                      /* 6.6: Grafik vorn (MGA.SYS)     */
        if (current < 0)                /* BX = 1: Sitzung + 1 immer      */
            return 0;
        return bx || gfx_isfg(task[current].session) ? task[current].session + 1 : 0;
    case DH_GFXMAP:                     /* 6.9: Register fuer Ring 3      */
        return gfx_map(bx, cx);
    case DH_GFXLIN:                     /* 6.9: linearer Bildspeicher     */
        return vesa_linreg(devhlp_dx, cx, bx);
    case DH_GFXREG:                     /* 6.6: Grafiktreiber (apm.c)     */
        gfx_drv = bx ? (signed char)drv_of(dsel) : -1;
        return 0;
    case DH_ENTROPY:                    /* 6.6: Zufall vom Wirt (apm.c)   */
        ent_feed(dsel, bx, cx);
        return 0;
    case DH_TZ:                         /* 6.6: TZ des Aufrufers (modfs) */
        return mod_tz(ENVP(current), dsel, bx, cx);
    case DH_FPUEMU:                     /* 6.6: x87-Emulator             */
        bx = emu_reg(drv_of(dsel), bx, cx);
        pic_update();
        return bx;
    case DH_GFXMODE:                    /* 6.6: Zusatzmodi (vesa.c)      */
        return vesa_xmodes(dsel, bx, cx);
    case DH_BLKSYNC:                    /* 6.6: Schranke fuers Journal,  */
        lc_dev = -1;                    /* BX = 1: nur DMABUF vergessen  */
        if (!bx)
            blk_flush();
        return (bx & 0xFF) == 2 ? werr_sync(bx >> 8, ((unsigned long)devhlp_dx << 16) | cx) : 0;
    case DH_BLKWRITE:                   /* 6.6: IFS-Module schreiben     */
        return blk_write((int)bx, ((unsigned long)devhlp_dx << 16) | cx) ? 1 : 0;
    case DH_PUTS:
        p = MK_FP(dsel, bx);
        for (n = 0; n < 200 && p[n]; n++)
            ;
        vio_tty(boot_session, dsel, bx, n);
        klog(dsel, bx, n);
        return 0;
    case DH_TICKS:
        return (unsigned)get_ticks();
    case DH_DELAY:
        delay_ticks(bx);
        return 0;
    case DH_CPTAB: {                    /* Unicode-Tabelle der Codepage  */
        unsigned short __far *t = cp_tab(); /* (Sitzung des Aufrufers)   */
        return bx ? FP_OFF(t) : FP_SEG(t);
    }
    case DH_UNINOTE:                    /* Unicode-Original eines Namens */
        uni_note_ext(dsel, bx, cx, devhlp_dx);
        return 0;
    case DH_PHYSMAP: {                  /* Geraeteregister einblenden    */
        unsigned short w[8];
        unsigned long ph = ((unsigned long)devhlp_dx << 16) | cx, b;
        unsigned long sz = bx ? bx : 0x10000UL;
        for (n = 0; n < NKSEG && gdt[KSEG_IDX(n)].access; n++)
            ;
        if (n == NKSEG)
            return 0;
        win_save(w);
        b = pg_mmio(ph, (unsigned)(((ph & 0xFFF) + sz + 0xFFF) >> 12));
        win_restore(w);
        if (!b)
            return 0;
        set_desc(KSEG_IDX(n), b, (unsigned)(sz - 1), ACC_KDATA);
        kseg_own[n] = (unsigned char)(0x80 | (drv_of(dsel) + 1));
        return KSEG_IDX(n) * 8;
    }
    case DH_PHYSFREE:
        n = (bx >> 3) - KSEG_IDX(0);
        if (n >= NKSEG || kseg_own[n] != (unsigned char)(0x80 | (drv_of(dsel) + 1)))
            return 1;
        kseg_give(n);
        return 0;
    case DH_KSEG:                       /* Kernelsegment ohne DMA-Bedingung */
        n = kseg_alloc(bx ? bx : 0x10000UL);
        goto kown;
    case DH_DMABUF: {
        static unsigned long lin;
        n = kseg_dma(bx, &lin);
        if (n)
            *(unsigned long __far *)MK_FP(dsel, cx) = lin;
    kown:
        if (n)                          /* DEVLOAD /U gibt es frei        */
            kseg_own[(n >> 3) - KSEG_IDX(0)] = (unsigned char)(drv_of(dsel) + 1);
        return n;
    }
    case DH_AUDREG:                     /* BX = 1 (6.8): nur fragen      */
        d = drv_of(dsel);
        if (bx == 1)
            return aud_drv >= 0 && aud_drv != d;
        if (aud_drv >= 0 && aud_drv != d && aud_inuse())
            return 1;
        aud_drv = d;
        return aud_drv < 0;
    case DH_PCIFIND:
        return pci_find(bx, cx, devhlp_dx);
    case DH_PCICLASS:
        return pci_findclass(bx, devhlp_dx);
    case DH_PCIREAD:
        *(unsigned long __far *)MK_FP(dsel, devhlp_dx) = pci_read(bx, cx & 0xFF);
        return !pci_nr;
    case DH_PCIWRITE:
        pci_write(bx, cx & 0xFF, *(unsigned long __far *)MK_FP(dsel, devhlp_dx), cx >> 8);
        return !pci_nr;
    case DH_CLAIM:
        d = drv_of(dsel);
        return d < 0 ? 2 : res_claim(d, bx, cx, devhlp_dx);
    case DH_BIOSDISK:
        if (bx > 1 || bx >= bios_hdcount)
            return 1;
        for (n = 0; n < 16; n++)
            ((unsigned char __far *)MK_FP(dsel, cx))[n] = bios_fdpt[bx * 16 + n];
        return 0;
    }
    if (fn == DH_KLOG) {
        if (cx > 200)
            cx = 200;
        klog(dsel, bx, cx);
        return 0;
    }
    if (fn == DH_VDDREG)                        /* Box-Modul (vdd.c)    */
        return vdd_reg(drv_of(dsel), dsel, bx);
    if (fn == DH_VDDSVC)
        return vdd_svc(drv_of(dsel), dsel, bx);
    if (fn == DH_VERSION)                       /* 6.7: DHV_*           */
        return bx == DHV_KERNEL ? FAPI_VERSION : bx == DHV_DDI ? DRV_VERSION : 0xFFFF;
    if (fn == DH_KBDEVENT)                      /* 6.7: USB-Tastatur    */
        return kbd_event(bx);
    if (fn == DH_CDDA) {                        /* 6.7: Audio-CD (cdra.c) */
        lc_dev = -1;
        return cd_dda(bx, devhlp_dx, cx);
    }
    if (fn == DH_COMREG)                        /* 6.7: COM5-9 (comreg.c) */
        return comx_reg(drv_of(dsel), dsel, bx, cx);
    if (fn == DH_LPTREG)                        /* 6.9: LPT1-3 (lptreg.c) */
        return lptx_reg(drv_of(dsel), dsel, bx, cx);
    if ((fn >= DH_NETREG && fn <= DH_NETKICK) ||    /* Netzwerk (net.c),    */
        fn == DH_NETTAP || fn == DH_IDCREG || fn == DH_ATTACHDD || fn == DH_POLL ||
        fn == DH_MEMERR)  /* IDC, Nachlauf */
        return net_devhlp(fn, drv_of(dsel), dsel, bx, cx);
    return 0xFFFF;
}

/* nachgeladene Dateisysteme (IFS=): Treiberplatz und Medienklassen */
#define NIFSMOD 4
struct ifsmodent ifsmod[NIFSMOD];
int nifsmod;

static unsigned ld_new;                 /* Bit n: Blockgeraet n neu       */

/* Segment k eines Treibers zurueck (DH_KSEG, DH_DMABUF, DH_PHYSMAP) */
static void kseg_give(int k)
{
    unsigned long b = desc_base(&gdt[KSEG_IDX(k)]);
    unsigned np = (unsigned)(((b & 0xFFF) + sel_limit(KSEG_IDX(k) * 8) + 0x1000UL) >> 12);
    if (kseg_own[k] & 0x80) {           /* eingeblendete Register        */
        unsigned short w[8];
        win_save(w);
        pg_mmio_free(b, np);
        win_restore(w);
    } else
        mem_free(b >> 12, np);
    gdt[KSEG_IDX(k)].access = 0;
    kseg_own[k] = 0;
}

/* Treiber d ist weg (entladen oder INIT gescheitert): alles zurueck, was
   er ueber DevHlp angemeldet oder geholt hat, dann sein Platz */
static void drv_drop(int d)
{
    int k;

    for (k = 3; k < 16; k++)            /* IRQ, falls noch eingehaengt   */
        if (irq_unset(d, k) == 0) {
            pic_mask |= 1u << k;
            pic_update();
        }
    res_free(d, 0, 0);
    for (k = 0; k < NKSEG; k++)         /* DMA-Puffer, Kernelsegmente    */
        if ((kseg_own[k] & 0x7F) == d + 1)
            kseg_give(k);
    if (aud_drv == d)
        aud_reset();
    net_drop(d);
    comx_drop(d);
    lptx_drop(d);
    vdd_drop(d);
    if (mou_drv == d) {
        vio_mou_unreg();
        mou_drv = -1;
    }
    if (gfx_drv == d) {
        gfx_drv = -1;
        vesa_xmodes(KDATA, 0, 0);       /* seine Zusatzmodi (DH_GFXMODE) */
    }
    drv_free(d);
    drv[d].used = 0;
}

/* Treiber oder IFS-Modul laden und initialisieren;
   -> Anzahl Einheiten (IFS: 1) oder -1 */
static int load_driver(const char *line, int is_ifs)
{
    static char path[IFS_PATHLEN], canon[IFS_PATHLEN];
    struct fx_header h;
    unsigned long base, seg;
    pg_t u;
    unsigned n, entry;
    int d, k, j, drive, err;
    const char *args = line;

    for (d = 0; d < NDRV; d++)
        if (!drv[d].used)
            break;
    if (d == NDRV)
        return -1;
    for (k = 0; *args && *args != ' ' && k < IFS_PATHLEN - 1; k++)
        path[k] = *args++;
    path[k] = 0;
    while (*args == ' ')
        args++;
    if (resolve(current, path, &drive, canon))
        return -1;
    err = load_image(drive, canon, &h, &u, &n, &seg);
    for (k = 0; path[k] && path[k] != '\\' && path[k] != ':'; k++)
        ;
    if (err == EXEC_ERR_NOTFOUND && !path[k]) {    /* nur Name: \DOS\SYSTEM, \DOS */
        static char alt[IFS_PATHLEN];
        scopy(alt, "\\DOS\\SYSTEM", sizeof(alt));
        scopy(alt + 11, canon, sizeof(alt) - 11);
        err = load_image(drive, alt, &h, &u, &n, &seg);
        if (err == EXEC_ERR_NOTFOUND) {
            scopy(alt + 4, canon, sizeof(alt) - 4);
            err = load_image(drive, alt, &h, &u, &n, &seg);
        }
    }
    if (err) {
        klog_lvl = KL_WARN;
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, err == EXEC_ERR_NOTFOUND ? ": nicht gefunden\n" :
                                err == EXEC_ERR_NOMEM ? ": kein Speicher\n" :
                                                        ": kein Treiber\n");
        return -1;
    }
    if (!(h.flags & FX_FLAG_DRIVER)) {  /* Programm statt Treiber: Seiten */
        if (ld_cu && !ld_shared)        /* im Programmbereich             */
            sa_free(ld_cu);
        sa_free(u);
        u = 0;
    }
    base = PG_LIN(u);
    if (u)                              /* FX 2: Code in eigenen Seiten  */
        drv_desc(d, base, seg, ld_cu, h.code_size);
    /* Kopf am Anfang des Codes (SCRATCH2): "DRV1", Einsprung */
    if (!u || rd16(SCRATCH2, 0) != 0x5244 ||
        rd16(SCRATCH2, 2) != 0x3156 || (entry = rd16(SCRATCH2, 4)) >= h.image_size) {
        if (u)
            drv_free(d);
        klog_lvl = KL_WARN;
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, ": kein Treiber\n");
        return -1;
    }
    drv[d].used = 1;
    for (k = 0, j = 0; path[k]; k++)                /* Name ohne Pfad    */
        if (path[k] == '\\' || path[k] == ':')
            j = k + 1;
    scopy(drv[d].name, path + j, sizeof(drv[d].name));   /* n = Seiten! */
    drv[d].entry = entry;

    req.cmd = DRV_INIT;
    req.status = DRV_ERR_NODEV;
    req.units = 0;
    req.count = 0;
    req.lba = 0;
    req.base = base;
    req.buf_phys = dmab_phys;
    req.buf_sel = DMABUF;
    req.buf_off = 0;
    req.devhlp_off = (unsigned)devhlp_entry;
    req.devhlp_sel = KCODE;
    for (k = 0; k < DRV_MAXUNITS; k++)
        req.bsize[k] = 0;
    scopy(req.args, args, sizeof(req.args));
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&req);   /* INIT */

    if (req.status != DRV_OK || (req.units == 0 && is_ifs)) {
        /* nichts gefunden: Treiber wieder entfernen (DRV_OK mit 0
           Einheiten: Treiber ohne Blockgeraete, z. B. MOUSE.SYS) */
        drv_drop(d);
        klog_lvl = is_ifs ? KL_ERR : KL_NOTICE;
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, is_ifs ? ": Initialisierung fehlgeschlagen\n"
                                       : ": kein Ger\x84t gefunden\n");
        return 0;
    }
    drv_trim(d, req.buf_off);           /* INIT-Code weg (dcrt0, ITEXT)  */
    drv[d].maxcnt = req.count & 0x3F ? req.count & 0x3F : 1;
    if ((unsigned)req.lba)              /* mehr als 63 (6.10, drv.h)     */
        drv[d].maxcnt = (unsigned)req.lba & 0x7F;
    drv[d].used |= (unsigned char)((req.count >> 6) & 2);  /* 80h: CD-Bloecke am Stueck */
    if (req.count & DRV_CNT_WMULTI)
        drv[d].used |= 4;               /* WRITE mit count Bloecken      */
    if (!is_ifs)
        drv_info_load(d);               /* DDI: wer, was (apm.c)          */
    if (is_ifs) {
        if (nifsmod < NIFSMOD) {
            ifsmod[nifsmod].drv = d;
            ifsmod[nifsmod].classes = req.units;
            nifsmod++;
        }
        return 1;
    }
    ld_new = 0;
    for (k = 0; k < req.units; k++) {
        for (j = 1; j < nblk && !(blk[j].bsize == 0 && blk[j].drv == NDRV); j++)
            ;                           /* Luecke von DEVLOAD /U?        */
        if (j == nblk) {
            if (nblk == NBLK)
                break;
            nblk++;
        }
        ld_new |= 1u << j;
        blk[j].drv = (signed char)d;
        blk[j].unit = (unsigned char)k;
        blk[j].blocks = req.blocks[k];
        blk[j].bsize = (req.bsize[k] & 0x0FFE) ? req.bsize[k] & 0x0FFE : 512;
        blk[j].rem = (unsigned char)(req.bsize[k] >> 15);
        if (blk[j].rem && (req.bsize[k] & DRV_BS_HOTPLUG))
            blk[j].rem = 2;             /* USB-Stick: Buchstabe bei Bedarf */
        blk[j].grp = xg_slot(d, (req.bsize[k] >> 12) & 7);
    }
    return req.units;
}

/* Partitionstabelle lesen und einhaengen: blkmnt.c (KTEXT2) */
extern int next_drive;
int __far nd_free(void);
void __far mount_one(int dev, unsigned long start, unsigned long size,
                     unsigned char type, unsigned part);
void __far mount_disk(int dev);
unsigned __far part_rescan(int dev);    /* blkmnt.c                       */
unsigned __far vol_assign(unsigned from, unsigned to);

/* Startpartition unter den eingehaengten Laufwerken: gleicher Startsektor
   und gleiche Seriennummer wie der Bootsektor, den das BIOS geladen hat */

/* ---- Start ------------------------------------------------------------- */
/* CONFIG.SYS bis 16 KB (vorher 512 Byte in DGROUP, dann 4 KB, bis
   13.12.2026 8 KB - eine laengere Datei wird mit Meldung ganz
   uebergangen) in einem Kernelsegment, das nach dem Lesen der letzten
   Zeile wieder frei wird (DGROUP ist knapp, GDT-Plaetze auch) */
#define CFG_MAX 16384
unsigned cfg_sel;
static void cfg_release(void);


/* Kernelsegment zurueck: Seiten frei, GDT-Platz leer */

/* naechste Zeile aus CONFIG.SYS: REM und Leerzeilen zaehlen nicht */


/* ---- Bruecke zu nachgeladenen Dateisystemen --------------------------- */
/* mod_driver und die Aufrufe stehen seit 6.6 in modfs.c (KTEXT5); hier nur
   der Aufruf des Moduls mit ireq (Kontext je Task) */
void __far kt_modreq(int d)
{
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&ireq);
}

/* Treiber d mit Anforderung im Kernel-DS rufen (audio.c, KTEXT5) */
void __far kt_drvreq(int d, unsigned req)
{
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, req);
}

/* CD-Laufwerke bekommen Buchstaben, wenn ein IFS-Modul CDs kann. Der
   Datentraeger wird erst beim Zugriff geprueft (er kann fehlen/wechseln). */
static void cd_drives(void)
{
    int dev, m;

    for (dev = 1; dev < nblk && nd_free() && next_drive < PRE_DRIVE; dev++) {
        if (blk[dev].bsize != 2048)
            continue;
        for (m = 2; m < NVOL && !(vol[m].used && vol[m].blk == dev &&
                                    vol[m].drv == &mod_driver); m++)
            ;
        if (m < NVOL)
            continue;                   /* hat schon einen (DEVLOAD)     */
        for (m = 0; m < nifsmod && !(ifsmod[m].classes & IFS_CLASS_CD); m++)
            ;
        if (m == nifsmod) {
            if (current < 0)            /* nur beim Start melden          */
                vio_kputs(boot_session, "\xFE CD-ROM ohne Dateisystem (IFS=ISO9660.IFS fehlt)\n");
            continue;
        }
        vol[next_drive].used = 1;
        vol[next_drive].blk = dev;
        vol[next_drive].start = 0;
        vol[next_drive].drv = &mod_driver;
        vol[next_drive].mod = ifsmod[m].drv;
        vol[next_drive].part = 0;
        next_drive++;
    }
}

/* FAPI 58h: Treiber und IFS-Module zur Laufzeit laden (DEVLOAD), entladen
   und auflisten. Meldungen von Kernel und Treiber gehen in die Sitzung des
   Aufrufers; die Kernelsperre bleibt bis zum Ende (bkl_hold). */
static int drv_ifs(int d)               /* -> Platz in ifsmod oder -1     */
{
    int k;
    for (k = 0; k < nifsmod; k++)
        if (ifsmod[k].drv == d)
            return k;
    return -1;
}

/* Laufwerke eines Treibers (seine Blockgeraete) bzw. IFS-Moduls */
static unsigned long drv_mask(int d)
{
    unsigned long m = 0;
    int x, ifs = drv_ifs(d) >= 0;
    for (x = 2; x < NVOL; x++)
        if ((vol[x].used || vol[x].present) && !IS_PRE(x) &&
            (ifs ? vol[x].drv == &mod_driver && vol[x].mod == d
                 : blk[vol[x].blk].drv == d))
            m |= 1UL << x;
    return m;
}

/* geladener Treiber mit diesem Namen ("NCR8XX.SYS", auch ohne Endung) */
static int drv_byname(const char *p)
{
    int d;
    unsigned i;
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        for (i = 0; drv[d].name[i] && up(drv[d].name[i]) == up(p[i]); i++)
            ;
        if ((!p[i] || p[i] == ' ') && (!drv[d].name[i] || drv[d].name[i] == '.'))
            return d;
    }
    return -1;
}

/* entladen: nichts darf mehr auf seinen Laufwerken stehen; der Treiber
   haelt die Hardware an (DRV_DEINIT), den Rest raeumt der Kernel auf */
/* Laufwerke m (Bitmaske) abmelden duerfen? Treiber d (-1: Loop) -> 0 */
static unsigned drives_busy(unsigned long m, int d)
{
    int x, k;
    if (m & (1UL << sys_drive))
        return FAPI_ERR_DENIED;
    for (k = 1; k < NFILE; k++)
        if (files[k].refs && (files[k].kind == OF_FILE || files[k].kind == OF_DASD) &&
            (files[k].kind == OF_DASD && files[k].f.attr == DASD_DISK
                 ? d >= 0 && blk[files[k].f.drive].drv == d
                 : (m >> files[k].f.drive) & 1))
            return FAPI_ERR_INUSE;
    for (k = 0; k < NTASK; k++)
        if (task[k].state != T_FREE && ((m >> task[PR(k)].drive) & 1))
            return FAPI_ERR_INUSE;
    for (x = 0; x < NVOL; x++)          /* verdeckte: nur JOIN           */
        if ((x < NDRIVE && subst_drv[x] >= 0 && ((m >> subst_drv[x]) & 1)) ||
            (join_drv[x] >= 0 && (((m >> join_drv[x]) & 1) || ((m >> x) & 1))))
            return FAPI_ERR_INUSE;
    return 0;
}

unsigned __far kf_drv_busy(int d)       /* NET USE /DELETE: Laufwerk frei? */
{
    return drives_busy(1UL << d, -1);
}

static unsigned drv_unload(int d)
{
    unsigned long m = drv_mask(d);
    int x, k, mi = drv_ifs(d);
    unsigned f;

    if ((f = drives_busy(m, mi < 0 ? d : -1)) != 0)
        return f;
    if (net_inuse(d))                   /* Karte, an der TCPIP.SYS haengt */
        return FAPI_ERR_INUSE;
    if (aud_drv == d && aud_inuse())
        return FAPI_ERR_INUSE;
    for (x = 2; x < NVOL; x++)          /* Sauber-Bit, alles auf die Platte; */
        if ((m >> x) & 1)               /* Module: IFSM_STATE 0 (ext3: Journal */
            ifs_clean(x);               /* leeren), vor dem Austragen     */
    blk_flush();
    if (mi < 0) {                       /* Treiber: Hardware anhalten    */
        drv_lock(d);
        for (k = 0; k < NXG; k++)
            if (xg_grp[k] && xg_drv[k] == d)
                drv_lock(NDRV + 1 + k);
        req.cmd = DRV_DEINIT;
        req.status = DRV_ERR_CMD;
        drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&req);
        for (k = NXG; k-- > 0; )
            if (xg_grp[k] && xg_drv[k] == d)
                drv_unlock(NDRV + 1 + k);
        drv_unlock(d);
        if (req.status != DRV_OK)
            return FAPI_ERR_NOTREADY;   /* kennt DRV_DEINIT nicht        */
    } else {                            /* IFS-Modul: Platz in ifsmod    */
        nifsmod--;
        ifsmod[mi].drv = ifsmod[nifsmod].drv;
        ifsmod[mi].classes = ifsmod[nifsmod].classes;
    }
    for (x = 2; x < NVOL; x++)
        if ((m >> x) & 1)
            vol_drop(x);
    for (k = 1; k < nblk; k++)          /* Luecken; load_driver fuellt sie */
        if (blk[k].drv == d && mi < 0) {
            bc_drop_dev(k);
            blk[k].drv = NDRV;
            blk[k].bsize = 0;
            blk[k].blocks = 0;
            blk[k].rem = blk[k].grp = 0;
            blk_nm[k] = blk_chg[k] = 0;
        }
    for (k = 0; k < NXG; k++)
        if (xg_drv[k] == d)
            xg_grp[k] = 0;
    drv_drop(d);
    return 0;
}

/* ---- Loop-Laufwerke (FAPI 59h): Bindeglied zu loop.c ------------------ */
/* Datei als Eintrag des Kernels in der Dateitabelle (Auslagerung):
   zum Schreiben markiert - niemand sonst kann sie oeffnen oder loeschen */
struct ifs_file __far * __far kf_kopen(int d, const char *canon, int create)
{
    int k = of_alloc();
    if (k < 0)
        return 0;
    files[k].owner = -1;
    if (create ? ifs_create(d, canon, &files[k].f) : ifs_open(d, canon, &files[k].f)) {
        files[k].refs = 0;
        return 0;
    }
    files[k].f.flags |= IFS_F_WRITE;
    far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)canon, IFS_PATHLEN);
    return &files[k].f;
}

/* Gegenstueck zu kf_kopen: schliessen und Eintrag freigeben */
void __far kf_kclose(struct ifs_file __far *f)
{
    unsigned k;
    ifs_close(f);
    for (k = 0; k < nfiles; k++)
        if (&files[k].f == f)
            files[k].refs = 0;
}

static unsigned long loop_mask(int dev)
{
    unsigned long m = 0;
    int x;
    for (x = 2; x < NDRIVE; x++)
        if ((vol[x].used || vol[x].present) && vol[x].blk == dev)
            m |= 1UL << x;
    return m;
}

static void loop_undo(int dev, unsigned long m)
{
    int x, k;
    for (x = 2; x < NDRIVE; x++)
        if ((m >> x) & 1) {
            ifs_clean(x);               /* beschreibbar: Sauber-Bit   */
            vol_drop(x);
        }
    lc_dev = -1;
    if (dev >= 0 && (k = loop_drop(dev)) >= 0)
        of_release(k);
    for (k = 0; k < 2; k++)
        if (loop_fr[k]) {
            mem_free(desc_base(&gdt[loop_fr[k] >> 3]) >> 12,
                     PAGES(sel_limit(loop_fr[k]) + 1UL));
            gdt[loop_fr[k] >> 3].access = 0;
            loop_fr[k] = 0;
        }
}

static unsigned loop_att(unsigned a3);
static void loop_boot(void);
static unsigned char boot_late;     /* 1: Auslagerungsdatei/LOOP= wegen
                                       einer Pruefung ausgelassen       */

/* Auslagerungsdatei (SWAPPATH=) und LOOP= aus CONFIG.SYS: beim Start,
   oder nach der Pruefung beim Start (LOOP_BOOTLATE, CMD /P) */
static void swap_loop(char *msg)
{
    int i = env_find(-1, "SWAPPATH", 8);
    swap_boot(i < 0 ? 0 : (const char __far *)(ENVP(-1) + i + 9),
              sys_drive, msg, fi_canon);
    if (k3_res)
        k3_load();                      /* BOXCODE=RESIDENT (boxcode.c)   */
    if (msg[0])
        vio_kputs(boot_session, msg);
    loop_boot();
}

/* \AUTOCHK.LST des Startlaufwerks nennt eine Umwandlung (CONVERT hat
   das Laufwerk nicht sperren koennen): dann bleiben Auslagerungsdatei
   und LOOP= zu, CMD.EXE /P wandelt um und startet neu (wie NT). -> 1;
   2 = nur eine Pruefung vorgemerkt (CHKDSK /F konnte nicht sperren):
   ebenso zu, sonst haelt die Auslagerungsdatei C: wieder offen */
static unsigned loop_glue(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    struct fapi_loopinfo __far *li;
    unsigned long m;
    int k, dev;
    unsigned r;

    if (a1 == LOOP_INFO) {
        li = MK_FP(usel, a3);
        if (!user_ok(usel, a3, sizeof(*li), 1) || (k = loop_info(a2, li)) == -2)
            return FAPI_ERROR;
        li->path[0] = 0;
        if (k >= 0) {
            li->cdrive = files[k].f.drive;
            far_copy(usel, FP_OFF(li->path), FP_SEG(files), FP_OFF(files[k].path),
                     IFS_PATHLEN);
        }
        return 0;
    }
    if (a1 == LOOP_BOOTLATE) {          /* nach AUTOCHECK (CMD /P)       */
        if (!boot_late)
            return FAPI_ERROR;
        boot_late = 0;
        swap_loop(fi_u.q.qb);
        return 0;
    }
    if (a1 == LOOP_DETACH) {
        if (a2 >= NDRIVE || !vol_present(a2) || blk[dev = vol[a2].blk].drv != DRV_LOOP)
            return FAPI_ERROR;
        m = loop_mask(dev);
        if ((r = drives_busy(m, -1)) != 0)
            return r == FAPI_ERR_DENIED ? FAPI_ERR_INUSE : r;
        loop_undo(dev, m);
        return 0;
    }
    if (a1 != LOOP_ATTACH || user_str(usel, a2, fi_buf, FAPI_PATHLEN))
        return FAPI_ERROR;
    return loop_att(a3);
}

/* LOOP=[X:,]Datei[,/RO] aus CONFIG.SYS (LOOP1..LOOP8 in der System-
   umgebung) beim Start einhaengen */
static void loop_boot(void)
{
    static char nm[] = "LOOP1";
    char *p, *q;
    int i;
    unsigned a3, r;

    for (nm[4] = '1'; nm[4] <= '0' + NLOOP; nm[4]++) {
        if ((i = env_find(-1, nm, 5)) < 0)
            continue;
        fscopy((char __far *)fi_buf, (ENVP(-1) + i + 6), FAPI_PATHLEN);
        p = fi_buf;
        a3 = 0;
        if (p[0] && p[1] == ':' && p[2] == ',') {
            a3 = (unsigned)(up(p[0]) - 'A');
            p += 3;
        }
        for (q = p; *q && *q != ','; q++)
            ;
        if (*q) {
            *q++ = 0;
            while (*q == ' ')
                q++;
            if (q[0] == '/' && up(q[1]) == 'R')
                a3 |= LOOP_RO;
        }
        for (q = fi_buf; (*q = *p) != 0; q++, p++)
            ;                           /* Pfad an den Anfang          */
        vio_kputs(boot_session, "\xFE LOOP ");
        vio_kputs(boot_session, fi_buf);
        r = loop_att(a3);
        if (r < FAPI_ERR_FIRST) {
            static char dl[] = " -> X:\n";
            dl[4] = (char)('A' + r);
            vio_kputs(boot_session, dl);
        } else
            vio_kputs(boot_session, ": geht nicht\n");
    }
}

/* Datei fi_buf als Loop-Laufwerk einhaengen; a3 = Laufwerk | LOOP_RO */
static unsigned loop_att(unsigned a3)
{
    unsigned long m;
    int d, k, dev, old;
    unsigned r;

    if (resolve(current, fi_buf, &d, fi_canon) || dev_name(fi_canon))
        return FAPI_ERROR;
    if (open_for_write(d, fi_canon))
        return FAPI_ERR_INUSE;
    if ((k = of_alloc()) < 0)
        return FAPI_ERR_FULL;
    files[k].owner = -1;                /* gehoert dem Kernel, nicht dem Task */
    if (ifs_open(d, fi_canon, &files[k].f)) {
        files[k].refs = 0;
        return FAPI_ERROR;
    }
    far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)fi_canon, IFS_PATHLEN);
    if ((dev = loop_attach(k, &files[k].f, d, a3 & LOOP_RO)) < 0) {
        of_release(k);
        if (loop_fr[0])
            loop_undo(-1, 0);
        return (unsigned)dev;
    }
    old = next_drive;
    a3 &= 0xFF;
    next_drive = a3 >= 2 && a3 < NDRIVE ? a3 : 2;
    r = FAPI_ERR_EXIST;
    if (nd_free() && (!a3 || next_drive == (int)a3)) {
        r = FAPI_ERR_NOTREADY;
        if (blk[dev].bsize == 2048)
            cd_drives();
        else if (blk_read(dev, 0) == 0) {
            unsigned char __far *b = MK_FP(DMABUF, 0);
            if ((b[0] == 0xEB || b[0] == 0xE9) && rd16(DMABUF, 11) == 512)
                mount_one(dev, 0, blk[dev].blocks, 0, 0);   /* Diskette, Partition */
            else
                mount_disk(dev);        /* Platte mit Partitionstabelle  */
        }
    }
    next_drive = old;
    m = loop_mask(dev);
    for (d = 2; d < NDRIVE; d++)
        if (((m >> d) & 1) && vol[d].used)
            return d;
    loop_undo(dev, m);
    return r;
}

static unsigned drv_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    static unsigned char busy;
    int d, k, old, n;
    unsigned i;

    if (a1 == DRVL_DDI)
        return drv_info_user(usel, a2, a3);
    if (a1 == DRVL_INFO) {
        struct fapi_drvinfo __far *di = MK_FP(usel, a3);
        if (a2 >= NDRV || !user_ok(usel, a3, sizeof(*di), 1))
            return FAPI_ERROR;
        d = (int)a2;
        di->units = 0;
        di->kind = !drv[d].used ? 0 : drv_ifs(d) >= 0 ? 2 : 1;
        for (k = 0; k < 13; k++)
            di->name[k] = drv[d].used ? drv[d].name[k] : 0;
        for (k = 1; k < nblk; k++)
            if (drv[d].used && blk[k].drv == d)
                di->units++;
        di->rsv = 0;
        di->drives = drv[d].used ? drv_mask(d) : 0;
        return 0;
    }
    if (a1 == DRVL_RESCAN || a1 == DRVL_ASSIGN) {   /* Partitionstabelle  */
        if (a1 == DRVL_RESCAN && (d = disk_blk(a2)) < 0)   /* neu lesen,  */
            return FAPI_ERROR;                             /* Buchstabe   */
        if (busy)
            return FAPI_ERR_INUSE;
        busy = 1;
        bkl_hold++;
        i = a1 == DRVL_ASSIGN ? vol_assign(a2, a3) : part_rescan(d);
        bkl_hold--;
        busy = 0;
        return i;
    }
    if (user_str(usel, a2, fi_buf, FAPI_ARGLEN))
        return FAPI_ERROR;
    if (busy)
        return FAPI_ERR_INUSE;
    if (a1 == DRVL_UNLOAD) {
        if ((d = drv_byname(fi_buf)) < 0)
            return FAPI_ERROR;
        busy = 1;
        bkl_hold++;
        i = drv_unload(d);
        bkl_hold--;
        busy = 0;
        return i;
    }
    if (a1 != DRVL_LOAD)
        return FAPI_ERROR;
    for (i = 0, k = 0; fi_buf[i] && fi_buf[i] != ' '; i++)   /* Dateiname */
        if (fi_buf[i] == '\\' || fi_buf[i] == ':')
            k = (int)i + 1;
    if (drv_byname(fi_buf + k) >= 0)
        return FAPI_ERR_EXIST;
    for (d = 0; d < NDRV && drv[d].used; d++)
        ;
    if (d == NDRV || ((a3 & DRVL_IFS) && nifsmod == NIFSMOD))
        return FAPI_ERR_FULL;
    busy = 1;
    bkl_hold++;
    old = boot_session;
    boot_session = task[current].session;
    next_drive = 2;                     /* Luecken von DEVLOAD /U zuerst */
    n = load_driver(fi_buf, a3 & DRVL_IFS);
    if (aud_drv == d)
        aud_mixset();                   /* gemerkte Lautstaerken          */
    if (n > 0 && !(a3 & DRVL_IFS))
        for (k = 1; k < nblk; k++)
            if (ld_new & (1u << k))
                mount_disk(k);
    if (n > 0 && (a3 & DRVL_IFS))
        mount_mods();                   /* 6.6: Partitionen fuer das Modul */
    if (n > 0) {
        cd_drives();
        hot_scan();                     /* USB-Speicher, der schon steckt */
    }
    boot_session = old;
    bkl_hold--;
    busy = 0;
    return n < 0 ? FAPI_ERROR : drv[d].used ? (unsigned)d : FAPI_ERR_NOTREADY;
}

/* CONFIG.SYS wie MS-DOS. Wirksam: DEVICE=, DEVICEHIGH= (wie DEVICE, im
   Protected Mode ist alles "hoch"), IFS=, FILES=, CACHE=kb[,s] (Platten-
   Cache, s Sekunden verzoegertes Schreiben, 0 = sofort; BUFFERS=n ohne
   CACHE= gibt n * 512 Byte, mindestens 16 KB). Angenommen
   und ohne Bedeutung im Protected Mode: STACKS=, FCBS=, BREAK=,
   LASTDRIVE=, DOS=, SHELL=, COUNTRY=, INSTALL=, NUMLOCK=, SWITCHES=, SET=
   und die Menuebefehle von MS-DOS 6. Anderes wird gemeldet und uebergangen. */
static unsigned nbuffers = 15;          /* BUFFERS=, fuer den Platten-Cache */

/* letzten Pfadteil in Originalschreibung fuer das Dateisystem merken */
static void set_orig(const char *p)
{
    const char *b = p;
    unsigned k;
    for (; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    for (k = 0; b[k] && k < IFS_NAMELEN - 1; k++)
        ifs_orig[k] = b[k];
    ifs_orig[k] = 0;
}
/* Pfad eines Programms fuer modfs.c: Text nach out; mit d aufgeloest,
   letzter Teil in Originalschreibung nach ifs_orig */
int __far kf_upath(unsigned usel, unsigned off, int *d, char *out)
{
    if (user_str(usel, off, d ? fi_buf : out, IFS_PATHLEN))
        return -1;
    if (!d)
        return 0;
    set_orig(fi_buf);
    return resolve(current, fi_buf, d, out);
}
char protshell[FAPI_ARGLEN] = "CMD.EXE /P";   /* PROTSHELL=   */



/* NAME=Wert mehrfach (LOOP=, RUN=): als NAMEn=Wert (n = 1, 2, ...) in
   die Systemumgebung; v zeigt hinter das '=' in line, pl = Laenge von NAME */
#define NRUN 8

/* RUN= aus CONFIG.SYS: Programme losgeloest starten wie bei OS/2 - ohne
   Tastatur, Ein- und Ausgabe NUL, kein Elternteil; Name ohne Pfad wird
   im Stamm, in \DOS und \DOS\SYSTEM des Startlaufwerks gesucht */


/* Laufwerke mit ihren endgueltigen Buchstaben anzeigen (nach vol_move) */
static int fd_ok;


void __far list_drives(int fdok, int bs);    /* k2misc.c */
void __far vol_order(void);
const char * __far kf_drv_name(int d) { return drv_name(d); }

static unsigned pn_n;                    /* Laenge des Absturzprotokolls */

/* Ab hier Taskwechsel (docs/BIGLOCK.md, "Start des Taskwechsels"): bis
   dahin laeuft der Start ohne Tasks (current = -1, keine Kernelsperre,
   irq0 wechselt nicht) - Treiber, CONFIG.SYS mit BASEDEV=, Laufwerke,
   Auslagerungsdatei. Der eine Punkt, ab dem Sperren gelten; in 7.0
   startet er auch die weiteren CPU-Kerne. Kein Systemaufruf. */
static void sched_start(void)
{
    load_tr(TSS_K);
    schedule_next();                /* kehrt nie zurueck                 */
}



/* ==== Startcode (ITEXT, docs/INIT-SEGMENT.md Stufe 2) ====================
   Was nur beim Start laeuft, steht hier am Ende von kernel.c im Segment
   ITEXT; kinit_done gibt es danach frei. Nahe Aufrufe ins erste Code-
   segment gehen ueber die Thunks kt_* (fern, im ersten Segment) - die
   #define unten lenken sie um. initcheck.py prueft beim Bau, dass kein
   Aufruf nah ueber die Grenze geht und niemand sonst ITEXT ruft. */
static int __far kt_bc_chunk_get(unsigned c) { return bc_chunk_get(c); }
static int __far kt_bc_seg_add(void) { return bc_seg_add(); }
static unsigned __far kt_pt_get(void) { return pt_get(); }
static int __far kt_blk_media(int d) { return blk_media(d); }
static void __far kt_cd_drives(void) { cd_drives(); }
static unsigned __far kt_cp_idx(unsigned cp) { return cp_idx(cp); }
static void __far kt_dcwd_clear(int t) { dcwd_clear(t); }
static unsigned long __far kt_desc_base(const struct desc __far *d) { return desc_base(d); }
static void __far kt_enable_ints(void) { enable_ints(); }
static void __far kt_fscopy(char __far *d, const char __far *x, unsigned m) { fscopy(d, x, m); }
static unsigned __far kt_inb(unsigned p) { return inb(p); }
static unsigned __far kt_kseg_alloc(unsigned long b) { return kseg_alloc(b); }
static unsigned __far kt_kseg_dma(unsigned b, unsigned long *l) { return kseg_dma(b, l); }
static int __far kt_load_driver(const char *l, int i) { return load_driver(l, i); }
static int __far kt_of_alloc(void) { return of_alloc(); }
static void __far kt_of_release(int k) { of_release(k); }
static void __far kt_outb(unsigned p, unsigned v) { outb(p, v); }
static void __far kt_panic(const char *m) { panic(m); }
static void __far kt_pic_update(void) { pic_update(); }
static int __far kt_scat(char *d, int j, const char *x, int m) { return scat(d, j, x, m); }
static void __far kt_swap_loop(char *m) { swap_loop(m); }
static int __far kt_task_create(const char *c, int s, int p, int f) { return task_create(c, s, p, f); }
static char __far kt_up(char c) { return up(c); }
static void __far kt_zero_seg(unsigned s, unsigned w) { zero_seg(s, w); }
static void __far kt_kbd_init(void) { kbd_init(); }
static void __far kt_fpu_pm_init(void) { fpu_pm_init(); }
/* Stapelfenster (nach paging_init): Deskriptor KSTKPT auf den Eintrag der
   Seitentabelle, der kstk_lin abbildet (Kernel-Alias und 1:1 teilen sich
   die Tabellen) */
static void __far kt_kstk_init(void)
{
    unsigned long pde;
    scratch_map(paging_cr3(), 4095);
    pde = ((unsigned long __far *)MK_FP(SCRATCH, 0))[(unsigned)(kstk_lin >> 22)] & ~0xFFFUL;
    set_desc(KSTKPT_IDX, pde + ((kstk_lin >> 12) & 0x3FF) * 4, 3, ACC_KDATA);
    kstk_flags = *(unsigned long __far *)MK_FP(KSTKPT, 0) & 0xFFFUL;
}
#define bc_chunk_get kt_bc_chunk_get
#define bc_seg_add kt_bc_seg_add
#define pt_get kt_pt_get
#define blk_media kt_blk_media
#define cd_drives kt_cd_drives
#define cp_idx kt_cp_idx
#define dcwd_clear kt_dcwd_clear
#define desc_base kt_desc_base
#define enable_ints kt_enable_ints
#define fscopy kt_fscopy
#define inb kt_inb
#define kseg_alloc kt_kseg_alloc
#define kseg_dma kt_kseg_dma
#define load_driver kt_load_driver
#define of_alloc kt_of_alloc
#define of_release kt_of_release
#define outb kt_outb
#define panic kt_panic
#define pic_update kt_pic_update
#define scat kt_scat
#define swap_loop kt_swap_loop
#define task_create kt_task_create
#define up kt_up
#define zero_seg kt_zero_seg
static void __far kt_set_desc(int i, unsigned long b, unsigned l, unsigned char a) { set_desc(i, b, l, a); }
static unsigned __far kt_rd16(unsigned s, unsigned o) { return rd16(s, o); }
static int __far kt_blk_read(int d, unsigned long l) { return blk_read(d, l); }
static void __far kt_scopy(char *d, const char *s, int m) { scopy(d, s, m); }
/* Ende des Starts: kmain liegt in ITEXT - erst hier im ersten Segment den
   Startcode freigeben (kinit_done kehrt hierher zurueck), dann der
   Scheduler; zurueck nach kmain geht es nie */
static void __far kt_boot_end(void)
{
    kinit_done();                       /* kehrt mit gesperrten Interrupts   */
    k_sti();                            /* zurueck                           */
    sched_start();
}
#define set_desc kt_set_desc
#define rd16 kt_rd16
#define blk_read kt_blk_read
#define scopy kt_scopy
#define kbd_init kt_kbd_init
#define fpu_pm_init kt_fpu_pm_init
#pragma code_seg("ITEXT", "CODE")
/* Texte des Startcodes liegen in IDATA (nach dem Start frei): in
   kleinen Stuecken ueber den Stapel ausgeben (Startstapel knapp) */
static const char __based(__segname("IDATA")) ks_1[] = "\xFE fehlt: ";
static const char __based(__segname("IDATA")) ks_2[] = "\n";
static const char __based(__segname("IDATA")) ks_3[] = "\xFE CONFIG.SYS gr\x94\xE1" "er als 16 KB - \x81" "bergangen\n";
static const char __based(__segname("IDATA")) ks_4[] = "\xFE RUN=";
static const char __based(__segname("IDATA")) ks_5[] = " - ";
static const char __based(__segname("IDATA")) ks_6[] = "\n";
static const char __based(__segname("IDATA")) ks_7[] = "\n";
static const char __based(__segname("IDATA")) ks_8[] = "\xFE CONFIG.SYS: Umgebung voll\n";
static const char __based(__segname("IDATA")) ks_9[] = "\n";
static const char __based(__segname("IDATA")) ks_10[] = "\xFE IFS=";
static const char __based(__segname("IDATA")) ks_11[] = "\n";
static const char __based(__segname("IDATA")) ks_12[] = "\xFE CONFIG.SYS: unbekannt: ";
static const char __based(__segname("IDATA")) ks_13[] = "\n";
static const char __based(__segname("IDATA")) ks_14[] = "AT-DOS " ATDOS_VER " - 80386, 16-Bit Protected Mode\n";
static const char __based(__segname("IDATA")) ks_15[] = ", Paging an (";
static const char __based(__segname("IDATA")) ks_16[] = ", Paging aus\n";
static const char __based(__segname("IDATA")) ks_17[] = "\xFE Laufwerk A: Diskette ";
static const char __based(__segname("IDATA")) ks_18[] = "\xFE Start von Festplatte, ";
static const char __based(__segname("IDATA")) ks_19[] = " Datei(en) vorgeladen\n";
static const char __based(__segname("IDATA")) ks_20[] = "\xFE Startlaufwerk C:\n";
static const char __based(__segname("IDATA")) ks_20c[] = "\xFE Startlaufwerk: Setup-CD (ISO 9660)\n";
static const char __based(__segname("IDATA")) ks_21[] = "\xFE PROTSHELL=";
static const char __based(__segname("IDATA")) ks_22[] = " - ";
static const char __based(__segname("IDATA")) ks_23[] = ", nehme CMD.EXE /P\n";
static const char __based(__segname("IDATA")) ks_24[] = "\n";
static const char __based(__segname("IDATA")) ks_25[] = "\xFE DEVICE=";
static const char __based(__segname("IDATA")) ks_26[] = "\xFE BASEDEV=";
static const char __based(__segname("IDATA")) ks_27[] = "\xFE A20 frei, ";
static const char __based(__segname("IDATA")) ks_28[] = "\xFE A20 GESPERRT, nur unter 1 MB, ";
static const char __based(__segname("IDATA")) ks_29[] = " MB Arbeitsspeicher frei";
static const char __based(__segname("IDATA")) ks_30[] = " KB Arbeitsspeicher frei";
static const char __based(__segname("IDATA")) ks_31[] = ", FAT16\n";
static const char __based(__segname("IDATA")) ks_32[] = ", FAT12\n";
static const char __based(__segname("IDATA")) ks_33[] = "\xFE Umwandlung vorgemerkt - ohne "
                  "Auslagerungsdatei und LOOP=\n";
static const char __based(__segname("IDATA")) ks_34[] = "\xFE Pr\x81" "fung beim Start - "
                  "Auslagerungsdatei und LOOP= erst danach\n";
static const char __based(__segname("IDATA")) ks_35[] = "SET";
static const char __based(__segname("IDATA")) ks_lib[] = "LIBPATH";
static const char __based(__segname("IDATA")) ks_36[] = "DEVICE";
static const char __based(__segname("IDATA")) ks_37[] = "DEVICEHIGH";
static const char __based(__segname("IDATA")) ks_38[] = "IFS";
static const char __based(__segname("IDATA")) ks_39[] = "FILES";
static const char __based(__segname("IDATA")) ks_40[] = "AUTOCHECK";
static const char __based(__segname("IDATA")) ks_41[] = "PROTSHELL";
static const char __based(__segname("IDATA")) ks_42[] = "BUFFERS";
static const char __based(__segname("IDATA")) ks_43[] = "CACHE";
static const char __based(__segname("IDATA")) ks_44[] = "DOS";
static const char __based(__segname("IDATA")) ks_45[] = "RMSIZE";
static const char __based(__segname("IDATA")) ks_46[] = "EMS_FRAME_LOCATION";
static const char __based(__segname("IDATA")) ks_47[] = "APM";
static const char __based(__segname("IDATA")) ks_48[] = "ACPI";
static const char __based(__segname("IDATA")) ks_49[] = "DOSSTART";
static const char __based(__segname("IDATA")) ks_50[] = "COUNTRY";
static const char __based(__segname("IDATA")) ks_51[] = "CODEPAGE";
static const char __based(__segname("IDATA")) ks_52[] = "LOOP";
static const char __based(__segname("IDATA")) ks_53[] = "RUN";
static const char __based(__segname("IDATA")) ks_54[] = "SWAPPATH";
static const char __based(__segname("IDATA")) ks_swn[] = "SWAPPINESS";
static const char __based(__segname("IDATA")) ks_55[] = "LONGNAMES";
static const char __based(__segname("IDATA")) ks_bxc[] = "BOXCODE";
static const char __based(__segname("IDATA")) ks_56[] = "\\AUTOCHK.LST";
static const char __based(__segname("IDATA")) ks_57[] = "AUTOCHECK=";
static const char __based(__segname("IDATA")) ks_58[] = "COMSPEC=A:\\CMD.EXE";
static const char __based(__segname("IDATA")) ks_59[] = "MDOS=A:\\DOS\\MDOS";
static const char __based(__segname("IDATA")) ks_60[] = "TEMP=A:\\TEMP";
static const char __based(__segname("IDATA")) ks_61[] = "TMP=A:\\TEMP";
static const char __based(__segname("IDATA")) ks_62[] = "PATH=A:\\DOS\\COMMAND;A:\\DOS;A:\\";
static const char __based(__segname("IDATA")) ks_63[] = "CMD.EXE /P";
static const char __based(__segname("IDATA")) ks_64[] = "kein Speicher fuer die LDTs";
static const char __based(__segname("IDATA")) ks_65[] = "Kein Speicher fuer die erste Sitzung.";
static const char __based(__segname("IDATA")) ks_66[] = "Kein Speicher f\x81r die Umgebung.";
static const char __based(__segname("IDATA")) ks_67[] = "Diskettencontroller antwortet nicht.";
static const char __based(__segname("IDATA")) ks_68[] = "Diskette A: hat kein lesbares FAT-Dateisystem.";
static const char __based(__segname("IDATA")) ks_69[] = "Startpartition nicht gefunden - Treiber in CONFIG.SYS?";
static const char __based(__segname("IDATA")) ks_70[] = "Kein Speicher f\x81r die Dateitabelle (FILES=).";
static const char __based(__segname("IDATA")) ks_72[] = "Kein Befehlsinterpreter.";
static const char __based(__segname("IDATA")) ks_73[] = "nicht gefunden";
static const char __based(__segname("IDATA")) ks_74[] = "kein Speicher";
static const char __based(__segname("IDATA")) ks_75[] = "kein FAPI-Programm";
static const char __based(__segname("IDATA")) ks_76[] = "keine Task frei";
static const char __based(__segname("IDATA")) ks_77[] = "360 KB";
static const char __based(__segname("IDATA")) ks_78[] = "720 KB";
static const char __based(__segname("IDATA")) ks_79[] = "1,2 MB";
static const char __based(__segname("IDATA")) ks_80[] = "2,88 MB";
static const char __based(__segname("IDATA")) ks_81[] = "1,44 MB";
static const char __based(__segname("IDATA")) ks_82[] = "  Startpartition ist nicht FAT16/FAT32\n";
static const char __based(__segname("IDATA")) ks_83[] = "  Vorladebereich voll - Rest von der Startpartition\n";
static const char __based(__segname("IDATA")) ks_84[] = "  BIOS-Lesefehler beim Vorladen\n";
static const char __based(__segname("IDATA")) ks_85[] = "TASKS";
static const char __based(__segname("IDATA")) ks_86[] = "BOUND";
static const char __based(__segname("IDATA")) ks_mnt[] = "MOUNT";
static const char __based(__segname("IDATA")) ks_mnt1[] = "  MOUNT=";
static const char __based(__segname("IDATA")) ks_mnt2[] = " - Laufwerk nicht gefunden\n";
static const char __based(__segname("IDATA")) ks_mnt3[] = " - unsauber, erst CHKDSK; bleibt ";
static const char __based(__segname("IDATA")) ks_mnt4[] = " - Pfad falsch oder Verzeichnis nicht leer\n";
static const char __based(__segname("IDATA")) ks_mnt5[] = " - war ";
static const char __based(__segname("IDATA")) ks_quiet[] =
    "STACKS\0FCBS\0BREAK\0LASTDRIVE\0DOS\0SHELL\0COUNTRY\0INSTALL\0"
    "INSTALLHIGH\0NUMLOCK\0SWITCHES\0SET\0MENUITEM\0MENUDEFAULT\0"
    "MENUCOLOR\0SUBMENU\0INCLUDE\0DRIVPARM\0PNP\0";
/* LONGNAMES= (0), dann VFAT (14), EA (19), AUTO (22), "-" (27) */
static const char __based(__segname("IDATA")) ks_lfn[] =
    "LONGNAMES=\0\0\0\0VFAT\0EA\0AUTO\0-";
static void ks_i(int s, const char __far *t)
{
    char b[33];
    unsigned i;
    while (*t) {
        for (i = 0; i < 32 && t[i]; i++)
            b[i] = t[i];
        b[i] = 0;
        vio_kputs(s, b);
        t += i;
    }
}
static void pn_i(const char __far *t)  /* Panik mit Text aus IDATA      */
{
    fscopy(fi_buf, t, 80);
    panic(fi_buf);
}


/* LDT-Groesse und Taskbereiche (6.5 Stufe 5b): jede LDT liegt im Bereich
   ihres Taskplatzes (slot_mem). Freie Plaetze zeigen auf eine gemeinsame
   leere Seite (nur Lesen: leere Befehlszeile, kein Verzeichnis). */
static void ldt_init(void)
{
    unsigned i;
    /* mit wenig Speicher bekaeme ein Programm ohnehin nicht 512 Segmente
       zu 64 KB: dann 64 Eintraege (eine Seite je Taskbereich statt zwei) */
    if (mem_ram_kb() < 3584)
        nldt = NLDT_MIN;
    /* sonst 512 (drei Seiten je Taskbereich); wer mehr braucht (GUI.EXE
       mit Excel, CorelDRAW-5-Setup), dem waechst sie bis NLDT_MAX (ldt_grow) */
    /* TASKS= (CONFIG.SYS) ohne Angabe nach Speicher, wie THREADS= bei OS/2:
       ein Platz kostet erst etwas, wenn er benutzt wird (slot_mem) */
    ntask = mem_ram_kb() < 8192 ? 32 : mem_ram_kb() < 32768 ? 64 : NTASK;
    td_np = (unsigned char)PAGES((unsigned long)TD_LDT + NLDT * 8);
    if (!(td_zero = mem_alloc(1)))
        pn_i(ks_64);
    for (i = 0; i < NTASK; i++) {
        set_desc(TD_IDX(i), PG_LIN(td_zero), 4095, ACC_KDATA);
        task[i].proc = (unsigned char)i;    /* jeder Platz sein Prozess  */
    }
    zero_seg(TD_SEL(0), 2048);
}

static void udec(unsigned v, char *b)          /* ohne fuehrende Nullen */
{
    char t[6];
    int i = 0, j = 0;
    do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i)
        b[j++] = t[--i];
    b[j] = 0;
}

static void cp_load(int s)
{
    static char nm[] = "\\DOS\\SYSTEM\\CP000.FNT";
    struct ifs_file f;
    unsigned i, c;
    if (!cp_n || !(cp_sel = kseg_alloc((unsigned)(cp_n * CP_SZ))))
        return;
    for (i = 0; i < cp_n; i++) {
        if ((c = cp_list[i]) == 437)
            continue;
        nm[14] = (char)('0' + c / 100 % 10);
        nm[15] = (char)('0' + c / 10 % 10);
        nm[16] = (char)('0' + c % 10);
        if (c > 999 || ifs_open(sys_drive, nm, &f) ||
            ifs_read(&f, 0, cp_sel, i * CP_SZ, CP_SZ) != CP_SZ) {
            ks_i(s, ks_1);     /* (DGROUP ist knapp)   */
            vio_kputs(s, nm);
            ks_i(s, ks_2);
            cp_list[i] = 0;
        }
    }
    if (cp_list[0] && (i = cp_idx(cp_list[0])) != 0xFF) {
        cp_defi = (unsigned char)i;     /* gilt fuer alle Sitzungen, die */
        for (c = 0; c < NSES; c++)      /* es schon gibt                 */
            cp_ses[c] = (unsigned char)i;
        cp_hw(i);
        vio_refont();
    }
}

static void pic_pit_init(void)
{
    /* PICs auf Vektor 20h/28h legen, sonst kollidiert IRQ0 mit #DF */
    outb(0x20, 0x11); outb(0xA0, 0x11);
    outb(0x21, 0x20); outb(0xA1, 0x28);
    outb(0x21, 0x04); outb(0xA1, 0x02);
    outb(0x21, 0x01); outb(0xA1, 0x01);
    outb(0x21, pic_mask & 0xFF);            /* IRQ 0 Takt, 1 Tastatur, 6 Diskette */
    outb(0xA1, pic_mask >> 8);

    /* PIT Kanal 0: 100 Hz */
    outb(0x43, 0x34);                   /* Modus 2: Zaehler linear (v86.c misst damit) */
    outb(0x40, 11932 & 0xFF);
    outb(0x40, 11932 >> 8);
}

void blk_cache_init(unsigned kb)
{
    unsigned i, w, max = cache_max;
    unsigned long ram = mem_ram_kb();
    /* Dynamisch (wie NT): kb ist die Mindestgroesse; darueber waechst der
       Cache in freien Speicher bis max (ohne Angabe: halber Speicher,
       hoechstens 32 MB) und gibt bei Bedarf saubere Seiten wieder ab
       (bc_reclaim). Frei bleiben immer bc_rsv KB fuer Programme. */
    if (max == 0xFFFF)
        max = ram / 2 > BC_MAXKB ? BC_MAXKB : (unsigned)(ram / 2);
    if (kb > BC_MAXKB)
        kb = BC_MAXKB;
    if (max > BC_MAXKB)
        max = BC_MAXKB;
    if (max < kb)
        max = kb;
    kb &= ~3u;                          /* ganze Seiten                  */
    max &= ~3u;
    bc_rsv = ram / 8 < 512 ? 512 : ram / 8 > 4096 ? 4096 : (unsigned)(ram / 8);
    bc_n = bc_nch = bc_nseg = 0;
    if (max < 4)
        return;
    w = kseg_alloc(16);                 /* nur fuer den Deskriptor       */
    if (!w)
        return;
    bc_nmax = max >> 1;                 /* Bloecke fuer die Hoechstgroesse */
    bc_minch = kb >> 2;
    if (bc_minch > (bc_nmax >> 1))
        bc_minch = bc_nmax >> 1;
    do                                  /* Eintraege fuer die Mindest-   */
        if (bc_seg_add()) {             /* groesse gleich, der Rest mit  */
            if (!bc_nseg)               /* dem Cache (bc_regrow)         */
                return;
            bc_nmax = bc_n;             /* kein Platz: kleiner           */
            break;
        }
    while (bc_nch < bc_minch);
    if (bc_minch > bc_nch)
        bc_minch = bc_nch;
    bc_wsel = win_csel = w;
    if (mem_top_pg() > 0x1000)          /* ueber 16 MB: Umweg fuer ISA-  */
        bc_bsel = kseg_dma(512, &bc_bphys); /* Busmaster (bc_wb)        */
    for (i = 0; i < BC_HASH; i++)
        BCH(i) = BC_END;
    for (i = 0; i < bc_minch; i++)      /* so viel, wie der Speicher hergibt */
        if (bc_chunk_get(i))
            break;
    bc_delay = (cache_s > 60 ? 60 : cache_s) * 100;     /* Takte (100 Hz) */
    mem_reclaim = bc_reclaim;
}

static int find_boot_vol(void)
{
    int d;
    unsigned o;
    for (d = 2; d < NDRIVE; d++) {
        if (boot_mufs == 4) {           /* Setup-CD: PVD (Block 16) wie im */
            if (vol[d].used && vol[d].drv == &mod_driver &&    /* Ersatz-BPB */
                blk[vol[d].blk].bsize == 2048 &&               /* (cdboot) */
                (blk_read(vol[d].blk, 16) == 0 || blk_read(vol[d].blk, 16) == 0) &&
                rd16(DMABUF, 80) == (unsigned)boot_serial &&
                rd16(DMABUF, 82) == (unsigned)(boot_serial >> 16) &&
                rd16(DMABUF, 821) == (unsigned)boot_hidden &&
                rd16(DMABUF, 823) == (unsigned)(boot_hidden >> 16))
                return d;
            continue;
        }
        o = boot_mufs == 3 ? 100 : vol[d].fat16 == 2 ? 67 : 39;  /* exFAT: Byte 100 */
        if (vol[d].used && (vol[d].drv == &fat_driver || vol[d].drv == &mod_driver) &&
            vol[d].start == boot_hidden && blk_read(vol[d].blk, vol[d].start) == 0 &&
            rd16(DMABUF, o) == (unsigned)boot_serial &&
            rd16(DMABUF, o + 2) == (unsigned)(boot_serial >> 16))
            return d;
    }
    return -1;
}

static int read_cfg(const char *name)
{
    struct ifs_file f;
    if (ifs_open(sys_drive, name, &f))
        return -1;
    if (f.size > CFG_MAX) {             /* sonst still ohne Treiber      */
        ks_i(boot_session, ks_3);
        return -1;
    }
    if (!cfg_sel && (cfg_sel = kseg_alloc(CFG_MAX)) == 0)
        return -1;
    if (ifs_read(&f, 0, cfg_sel, 0, (unsigned)f.size) != (int)f.size) {
        cfg_release();
        return -1;
    }
    return (int)f.size;
}

static void cfg_release(void)
{
    if (!cfg_sel)
        return;
    mem_free(desc_base(&gdt[cfg_sel >> 3]) >> 12, PAGES(CFG_MAX));
    gdt[cfg_sel >> 3].access = 0;
    cfg_sel = 0;
}

static int next_line(unsigned *p, unsigned len, char *out)
{
    const char __far *startup = MK_FP(cfg_sel, 0);
    unsigned k;
    while (*p < len) {
        k = 0;
        while (*p < len && (startup[*p] == ' ' || startup[*p] == '\t'))
            (*p)++;
        while (*p < len && startup[*p] != '\r' && startup[*p] != '\n') {
            if (k < FAPI_ARGLEN - 1)
                out[k++] = startup[*p] == '\t' ? ' ' : startup[*p];
            (*p)++;
        }
        while (*p < len && (startup[*p] == '\r' || startup[*p] == '\n'))
            (*p)++;
        out[k] = 0;
        if (k == 0)
            continue;
        if (k >= 3 && (out[0] | 32) == 'r' && (out[1] | 32) == 'e' &&
            (out[2] | 32) == 'm' && (k == 3 || out[3] == ' '))
            continue;
        return 1;
    }
    return 0;                           /* config_sys gibt cfg_sel frei  */
}

static const char __far *exec_err(int e)
{
    switch (e) {
    case EXEC_ERR_NOTFOUND: return (const char __far *)ks_73;
    case EXEC_ERR_NOMEM:    return (const char __far *)ks_74;
    case EXEC_ERR_FORMAT:   return (const char __far *)ks_75;
    }
    return (const char __far *)ks_76;
}

static int conv_pending(void)
{
    int k = of_alloc(), r = 0;
    unsigned n, i;
    if (k < 0)
        return 0;
    files[k].owner = -1;
    fscopy(fi_buf, ks_56, sizeof(fi_buf));
    if (ifs_open(sys_drive, fi_buf, &files[k].f) == 0) {
        n = (unsigned)ifs_read(&files[k].f, 0, KDATA, (unsigned)fi_buf, 255);
        ifs_close(&files[k].f);
        if (n > 255)
            n = 0;
        for (i = 0; i + 3 < n; i++)
            if (fi_buf[i + 1] == ':' && !r)
                r = 2;                  /* Pruefung vorgemerkt          */
            else if (fi_buf[i] == '/' && up(fi_buf[i + 1]) == 'C' && up(fi_buf[i + 2]) == 'O')
                r = 1;
    }
    files[k].refs = 0;
    return r;
}

static int kw(const char *l, const char __far *k)
{
    while (*k && *l == *k)
        l++, k++;
    return *k == 0 && *l == 0;
}

static unsigned num_arg(const char *v)
{
    unsigned n = 0;
    while (*v == ' ')                   /* CACHE=1024, 5                */
        v++;
    while (*v >= '0' && *v <= '9')
        n = n * 10 + (unsigned)(*v++ - '0');
    return n;
}

static void cfg_nth(char *line, const char *v, unsigned pl, unsigned char *cn,
                    unsigned max)
{
    char *d = line + pl + 2;
    unsigned k = 1, i;
    while (v[k - 1])
        k++;
    if (*cn < max && k < FAPI_ARGLEN - pl - 2) {
        if (d > v)
            while (k--)
                d[k] = v[k];
        else
            for (i = 0; i < k; i++)
                d[i] = v[i];
        line[pl] = (char)('1' + (*cn)++);
        line[pl + 1] = '=';
        env_set(-1, line);
    }
}

/* NAME=v in die Systemumgebung; v steht in line hinter dem "=", auch mit
   Leerzeichen davor (SWAPPATH = C:\SWAP) */
static void cfg_env(char *line, unsigned n, const char *v)
{
    line[n] = '=';
    scopy(line + n + 1, v, (int)(FAPI_ARGLEN - n - 1));
    if (env_set(-1, line))
        ks_i(boot_session, ks_8);
}

static void run_boot(int s0)
{
    static char nm[] = "RUN1";
    static const char *const dirs[] = { "", "\\DOS\\COMMAND\\", "\\DOS\\", "\\DOS\\SYSTEM\\" };
    char *c = fi_buf + FAPI_PATHLEN - FAPI_ARGLEN;  /* Befehl hinten,   */
    int i, t, k, j;                                 /* Pfad davor       */

    for (nm[3] = '1'; nm[3] <= '0' + NRUN; nm[3]++) {
        if ((i = env_find(-1, nm, 4)) < 0)
            continue;
        fscopy((char __far *)c, (ENVP(-1) + i + 5), FAPI_ARGLEN);
        for (j = 0; c[j] && c[j] != ' ' && c[j] != '\\' && c[j] != ':'; j++)
            ;
        t = -EXEC_ERR_NOTFOUND;         /* ohne Pfad: Stamm, \DOS\COMMAND */
        for (k = 0; k < 4 && t == -EXEC_ERR_NOTFOUND && (!k || (c[j] != '\\' && c[j] != ':')); k++) {
            scopy(fi_buf, dirs[k], 14);
            scat(fi_buf, scat(fi_buf, 0, fi_buf, FAPI_ARGLEN), c, FAPI_PATHLEN);
            exec_nocon = 1;
            t = task_create(fi_buf, s0, -1, -1);
            fscopy((char __far *)c, (ENVP(-1) + i + 5), FAPI_ARGLEN);
        }
        exec_nocon = 0;
        if (t == -EXEC_ERR_NOTFOUND && (sys_drive < 2 || boot_mufs == 4))
            continue;                   /* Setup-Medium: liegt auf einer  */
        ks_i(s0, ks_4);                 /* spaeteren Diskette             */
        vio_kputs(s0, c);
        if (t < 0) {
            ks_i(s0, ks_5);
            ks_i(s0, exec_err(-t));
            ks_i(s0, ks_6);
            continue;
        }
        ks_i(s0, ks_7);
        task[t].bg = 1;
        for (k = 1; k < 3; k++)         /* Ausgaben nach NUL            */
            if ((j = of_alloc()) >= 0) {
                files[j].kind = OF_NUL;
                files[j].owner = -1;
                of_release(task[t].std[k]);
                task[t].std[k] = (unsigned char)j;
            }
    }
}

/* DEVICE=/IFS= beim Plattenstart: nicht vorgeladen (Vorladebereich voll)
   -> von der Startpartition, die nach den BASEDEV=-Zeilen eingehaengt ist
   (bei HPFS nach IFS=HPFS.IFS ueber mount_mods). Nur Namen ohne
   Laufwerk; gesucht wie in load_driver: Pfad, \DOS\SYSTEM, \DOS.
   -> Zeile mit "X:\Pfad" oder unveraendert */
static const char __based(__segname("IDATA")) ks_dsys[] = "\\DOS\\SYSTEM";
static const char __based(__segname("IDATA")) ks_ddos[] = "\\DOS";
static const char *cfg_drvpath(const char *v)
{
    static char out[FAPI_ARGLEN], w[72], c[84];
    struct ifs_file f;
    unsigned k, n, t, bare = 1;
    int d;

    if (!pre_on)
        return v;
    for (n = 0; v[n] && v[n] != ' '; n++)
        if (v[n] == ':')
            return v;                   /* mit Laufwerk: wie geschrieben */
    if (n == 0 || n > 64)
        return v;
    k = 0;
    if (v[0] != '\\')
        w[k++] = '\\';
    for (t = 0; t < n; t++) {
        w[k++] = up(v[t]);
        if (t && v[t] == '\\')
            bare = 0;
    }
    w[k] = 0;
    if (v[0] == '\\')
        bare = 0;
    if (!ifs_open(PRE_DRIVE, w, &f))
        return v;                       /* vorgeladen                   */
    if ((d = find_boot_vol()) < 0) {
        if (boot_mufs == 4) {           /* Setup-CD: jetzt schon einhaengen */
            for (t = 0; t < nifsmod && !(ifsmod[t].classes & IFS_CLASS_CD); t++)
                ;
            if (t == nifsmod)
                load_driver("ISO9660.IFS", 1);
            cd_drives();
        } else
            mount_mods();               /* HPFS: Modul schon geladen?   */
        if ((d = find_boot_vol()) < 0)
            return v;
    }
    for (t = 0; t < (bare ? 3u : 1u); t++) {
        c[0] = 0;
        if (t)
            fscopy(c, t == 1 ? (const char __far *)ks_dsys : (const char __far *)ks_ddos,
                   sizeof(c));
        for (k = 0; c[k]; k++)
            ;
        scopy(c + k, w, sizeof(c) - k);
        if (!ifs_open(d, c, &f)) {
            out[0] = (char)('A' + d);
            out[1] = ':';
            scopy(out + 2, c, sizeof(out) - 2);
            for (k = 0; out[k]; k++)
                ;
            scopy(out + k, v + n, sizeof(out) - k);
            return out;
        }
    }
    return v;
}

/* IFS=-Zeile doppelt (z. B. von Hand und von CONVERT): Modul gleichen
   Namens schon geladen? -> Treibernummer + 1, 0 = nein */
static const char __based(__segname("IDATA")) ks_dup[] = "  schon geladen\n";
static int cfg_dupifs(const char *v)
{
    unsigned s = 0, n, k;
    int d;
    for (n = 0; v[n] && v[n] != ' '; n++)
        if (v[n] == '\\' || v[n] == ':')
            s = n + 1;
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        for (k = 0; s + k < n && drv[d].name[k] && up(drv[d].name[k]) == up(v[s + k]); k++)
            ;
        if (s + k == n && !drv[d].name[k])
            return d + 1;
    }
    return 0;
}

/* Start von HPFS (ext2/3 ebenso, EXT.IFS): das Modul vor allen Treibern laden (bis 17.12.2026
   nach den BASEDEV=-Zeilen), nicht erst bei seiner IFS=-Zeile - sonst ist
   C: fuer DEVICE=-Zeilen davor, die nicht mehr vorgeladen sind, noch
   nicht lesbar (cfg_drvpath). Ebenso bei einer aktiven Zeile
   IFS=HPFS.IFS (cfg_hpfs_line, 17.12.2026): HPFS-Partitionen bekommen
   ihre Buchstaben dann mit den FAT-Partitionen derselben Platte, wenn
   deren Treiber (BASEDEV=) laedt. buf: freier Zeilenpuffer.
   -> cfg_dupifs-Wert des selbst geladenen Moduls, 0 = keins */
static int cfg_hpfs_mod(char *buf, int size)
{
    int i;
    if (boot_mufs && boot_mufs != 4)    /* Start von HPFS, ext2/3, exFAT; */
        scopy(buf, boot_mufs == 1 ? "HPFS.IFS" :   /* Setup-CD wie Platte */
                   boot_mufs == 3 ? "EXFAT.IFS" : "EXT.IFS", FAPI_ARGLEN);
    else if (!cfg_hpfs_line(size, buf, FAPI_ARGLEN))
        return 0;
    for (i = 0; i < nifsmod && !(ifsmod[i].classes & IFS_CLASS_DISK); i++)
        ;
    if (i == nifsmod) {
        ks_i(boot_session, ks_10);
        vio_kputs(boot_session, buf);
        ks_i(boot_session, ks_11);
        load_driver(cfg_drvpath(buf), 1);
        return cfg_dupifs(buf);
    }
    return 0;
}

static void config_sys(void)
{
    static char line[FAPI_ARGLEN];
    unsigned p, n;
    int size, dev0, i, pass, hp_auto = 0;
    char *v;

    cfg_wait();                         /* F5/F8 (cfgboot.c)             */
    size = read_cfg("\\CONFIG.SYS");
    if (size > 0 && !boot_lang && (boot_lang = lang_cfg(MK_FP(cfg_sel, 0), size)) != 0) {
        cfg_lang(boot_lang);            /* Start von Diskette             */
        vio_refont();                   /* Titel- und Statuszeile        */
    }
    cfg_pnp(size);                      /* vor der ersten DEVICE=-Zeile  */
    if (size < 0)
        return;
    hp_auto = cfg_hpfs_mod(line, size); /* HPFS-Modul vor den Treibern  */
    for (pass = 0; pass < 2; pass++)    /* erst BASEDEV=, dann der Rest  */
    for (p = 0; next_line(&p, (unsigned)size, line); ) {
        if (line[0] == ';' || cfg_skip(line, pass))
            continue;
        for (v = line; *v && *v != '='; v++)
            ;
        if (!*v)
            continue;                   /* [MENU]-Abschnitte u. ae.     */
        *v++ = 0;
        while (*v == ' ')
            v++;
        for (i = 0; line[i] && line[i] != ' ' && line[i] != '\t'; i++)
            line[i] = up(line[i]);
        if (line[i]) {                  /* SET NAME=WERT (MS-DOS 6)     */
            static char ent[FAPI_ARGLEN];
            char *nm = line + i;
            unsigned k2 = 0;
            line[i] = 0;
            if (kw(line, ks_35)) {
                while (*++nm == ' ' || *nm == '\t')
                    ;
                while (*nm && k2 < sizeof(ent) - 2)
                    ent[k2++] = *nm++;
                ent[k2++] = '=';
                scopy(ent + k2, v, sizeof(ent) - k2);
                if (env_set(-1, ent))
                    ks_i(boot_session, ks_8);
                continue;
            }
        }
        line[i] = 0;                    /* "DEVICEHIGH /L:1 " -> Wort   */
        if (kw(line, ks_lib)) {         /* LIBPATH= wie bei OS/2: DLLs   */
            cfg_env(line, (unsigned)i, v);
            continue;
        }
        if (kw(line, ks_36) || kw(line, ks_37) || !pass) {
            while (*v == '/' || (up(v[0]) == 'S' && up(v[1]) == 'I' && up(v[2]) == 'Z' &&
                                 up(v[3]) == 'E' && v[4] == '=')) {
                while (*v && *v != ' ')             /* /L:1,1234 SIZE=... */
                    v++;
                while (*v == ' ')
                    v++;
            }
            ks_i(boot_session, pass ? (const char __far *)ks_25 : (const char __far *)ks_26);
            vio_kputs(boot_session, v);
            ks_i(boot_session, ks_9);
            dev0 = nblk;
            if (load_driver(cfg_drvpath(v), 0) > 0)
                for (i = dev0; i < nblk; i++)
                    mount_disk(i);
        } else if (kw(line, ks_38)) {
            cfg_ifsalias(v);            /* EXT2.IFS -> EXT.IFS          */
            i = cfg_dupifs(v);
            if (i && i == hp_auto)      /* beim HPFS-Start schon selbst  */
                continue;               /* geladen: Zeile still (Nutzer) */
            ks_i(boot_session, ks_10);
            vio_kputs(boot_session, v);
            ks_i(boot_session, ks_11);
            if (i)
                ks_i(boot_session, ks_dup);
            else
                load_driver(cfg_drvpath(v), 1);
        } else if (kw(line, ks_39)) {
            n = num_arg(v);
            nfiles = n < 8 ? 8 : n > NFMAX ? NFMAX : n;   /* ein Segment */
        } else if (kw(line, ks_40)) {     /* wie OS/2 /AUTOCHECK:  */
            static char ac[40];
            fscopy(ac, ks_57, sizeof(ac));
            fscopy(ac + 10, *v ? (const char __far *)v : (const char __far *)ks_lfn + 27,
                   sizeof(ac) - 10);
            env_set(-1, ac);
        } else if (kw(line, ks_41)) {
            scopy(protshell, v, sizeof(protshell));
        } else if (kw(line, ks_42)) {
            n = num_arg(v);
            nbuffers = n < 1 ? 1 : n > 99 ? 99 : n;
        } else if (kw(line, ks_43)) {        /* CACHE=1024[,5]         */
            const char *q = v;
            cache_kb = num_arg(v);
            while (*q && *q != ',')
                q++;
            if (*q == ',') {
                cache_s = num_arg(++q);
                while (*q && *q != ',')
                    q++;
                if (*q == ',')              /* dritter Wert: Hoechstgroesse */
                    cache_max = num_arg(q + 1);
            }
        } else if (kw(line, ks_44)) {          /* wie OS/2: fuer alle DOS-Boxen */
            const char *q;
            for (q = v; *q; q++) {
                if (up(q[0]) == 'H' && up(q[1]) == 'I')
                    dos_high = 1;
                if (up(q[0]) == 'U' && up(q[1]) == 'M' && (q == v || up(q[-1]) != 'O'))
                    dos_umb = 1;
            }
        } else if (kw(line, ks_85)) {       /* Taskplaetze, wie THREADS= */
            n = num_arg(v);
            ntask = (unsigned char)(n < 16 ? 16 : n > NTASK ? NTASK : n);
        } else if (kw(line, ks_45)) {       /* KB je Box, wie OS/2   */
            box_kb = num_arg(v);
            if (box_kb < 256 || box_kb > BOX_KB)
                box_kb = BOX_KB;
        } else if (kw(line, ks_46)) {  /* NONE, AUTO, C800 bis E000 wie OS/2 */
            for (n = i = 0; i < 4 && v[i]; i++)
                n = (n << 4) | (unsigned)((v[i] <= '9' ? v[i] : up(v[i]) - 7) - '0');
            ems_none = up(v[0]) == 'N' ? 1 : up(v[0]) == 'A' ? 0 :
                       n >= 0xC800 && n <= 0xE000 && !(n & 0x3FF) ?
                       (unsigned char)(n >> 8) : 2;
        } else if (kw(line, ks_47)) {          /* OFF: nicht ausschalten */
            apm_none = up(v[0]) == 'O' && up(v[1]) == 'F';
        } else if (kw(line, ks_48)) {         /* OFF: nur ueber APM aus  */
            if (up(v[0]) == 'O' && up(v[1]) == 'F')
                apm_none |= 2;
        } else if (kw(line, ks_86)) {     /* BOX: gebundene in die Box */
            if (up(v[0]) == 'B')
                dos_session |= DS_BOUNDBOX;
        } else if (kw(line, ks_49)) {     /* SESSION wie OS/2, sonst NT */
            if (up(v[0]) == 'S')
                dos_session |= DS_SESSION;
        } else if (kw(line, ks_50)) {      /* nnn[,cp[,datei]]        */
            static char cv[12] = "COUNTRY=";
            unsigned n = 0;
            for (i = 0; v[i] >= '0' && v[i] <= '9' && i < 3; i++)
                n = n * 10 + (unsigned)(v[i] - '0');
            if (n) {                            /* fuer Programme (country.h) */
                cv[8] = (char)('0' + n / 100 % 10);
                cv[9] = (char)('0' + n / 10 % 10);
                cv[10] = (char)('0' + n % 10);
                env_set(-1, cv);
                box_ctry = n;                   /* und fuer die DOS-Box   */
            }
        } else if (kw(line, ks_51)) {     /* 850,437 wie OS/2        */
            unsigned n;
            cp_n = 0;
            for (i = 0; v[i] && cp_n < NCP; ) {
                for (n = 0; v[i] >= '0' && v[i] <= '9'; i++)
                    n = n * 10 + (unsigned)(v[i] - '0');
                if (n)
                    cp_list[cp_n++] = n;
                while (v[i] && (v[i] < '0' || v[i] > '9'))
                    i++;
            }
        } else if (kw(line, ks_52)) {         /* LOOP=[X:,]Datei[,/RO]   */
            static unsigned char loop_cn;      /* -> LOOP1..LOOP8 in der  */
            cfg_nth(line, v, 4, &loop_cn, NLOOP);   /* Systemumgebung     */
        } else if (kw(line, ks_53)) {          /* RUN=Programm [Arg.] wie */
            static unsigned char run_cn;       /* OS/2 -> RUN1..RUN8      */
            cfg_nth(line, v, 3, &run_cn, NRUN);
        } else if (kw(line, ks_54)) {     /* wie OS/2: Ort, KB       */
            cfg_env(line, 8, v);
        } else if (kw(line, ks_swn)) {   /* 0-100, segpg.c sa_soft     */
            unsigned n = 0;
            for (i = 0; v[i] >= '0' && v[i] <= '9' && n <= 100; i++)
                n = n * 10 + (unsigned)(v[i] - '0');
            swappiness = (unsigned char)(n > 100 ? 100 : n);
        } else if (kw(line, ks_mnt)) {   /* MOUNT=Bez.,Pfad -> MOUNTn= */
            static unsigned char nmnt;  /* in der Systemumgebung; kmain */
            unsigned j = 0;             /* haengt sie ein (mount_cfg)  */
            while (v[j] && j < FAPI_ARGLEN - 8)
                j++;
            v[j] = 0;
            if (nmnt < NMOUNT) {
                for (j++; j-- > 0; )    /* nach line + 7 (rueckwaerts) */
                    line[7 + j] = v[j];
                line[5] = (char)('1' + nmnt++);
                line[6] = '=';
                env_set(-1, line);
            }
        } else if (kw(line, ks_bxc)) {   /* RESIDENT: Box-Code bleibt */
            k3_res = up(v[0]) == 'R';   /* im Speicher (boxcode.c)  */
        } else if (kw(line, ks_55)) {    /* AUTO, VFAT, EA          */
            static char lv[16];
            lfn_cfg = (up(v[0]) == 'V') ? 1 : (up(v[0]) == 'E') ? 2 : 0;
            fscopy(lv, ks_lfn, sizeof(lv));
            fscopy(lv + 10, lfn_cfg == 1 ? (const char __far *)ks_lfn + 14 :
                   lfn_cfg == 2 ? (const char __far *)ks_lfn + 19 : (const char __far *)ks_lfn + 22,
                   sizeof(lv) - 10);
            env_set(-1, lv);                    /* fuer CONVERT           */
        } else {
            const char __far *q = ks_quiet;   /* Woerter mit 0 getrennt */
            while (*q && !kw(line, q))
                while (*q++)
                    ;
            if (!*q) {
                ks_i(boot_session, ks_12);
                vio_kputs(boot_session, line);
                ks_i(boot_session, ks_13);
            }
        }
    }
    cfg_release();
    fat_lfncfg();                       /* LONGNAMES= gilt auch fuer sie */
    mount_mods();                       /* 6.6: Partitionen fuer IFS-Module */
    vol_order();                        /* ... in Plattenreihenfolge     */
    cd_drives();
}

static const char __far *fd_name(unsigned blocks)
{
    return blocks == 720 ? (const char __far *)ks_77: blocks == 1440 ? (const char __far *)ks_78: blocks == 2400 ? (const char __far *)ks_79:
           blocks == 5760 ? (const char __far *)ks_80: (const char __far *)ks_81;
}

/* Laufwerk h, Verzeichnis path (kanonisch, gross): verdeckten Platz s
   dort per JOIN einhaengen. Fehlt das Verzeichnis, legt es der Start an
   (nicht auf unsauberem Laufwerk; sys: mit Attribut System). Nur leere
   Verzeichnisse - sonst -1, nichts eingehaengt. */
static int hid_join(int s, int h, char *path, int sys)
{
    unsigned k;
    char __far *jp;
    if (!ifs_isdir(h, path) && !vol[h].was_dirty && !ifs_mkdir(h, path) && sys)
        ifs_setinfo(h, path, 1, 0x04, 0, 0);    /* System: DIR ohne /A  */
    for (k = 0; ifs_readdir(h, path, k, &fi_u.r.jde) == 0; k++)
        if (!(fi_u.r.jde.name[0] == '.' && (!fi_u.r.jde.name[1] ||
              (fi_u.r.jde.name[1] == '.' && !fi_u.r.jde.name[2]))))
            return -1;                          /* nicht leer           */
    if (!pt_get())
        return -1;
    jp = MK_FP(join_sel, JOIN_OFF + s * IFS_PATHLEN);
    for (k = 0; (jp[k] = path[k]) != 0; k++)    /* far_copy: _TEXT      */
        ;
    join_drv[s] = (signed char)h;
    return 0;
}

/* MOUNT=Bezeichnung,X:\Pfad aus der CONFIG.SYS (Systemumgebung MOUNT1..):
   das Laufwerk mit dieser Bezeichnung (oder Seriennummer XXXX-XXXX) auf
   einen verdeckten Platz legen und im Pfad einhaengen - sein Buchstabe
   wird frei. Seit 6.7 auch MOUNT=Bezeichnung,X: (fester Buchstabe; hat ihn
   schon ein anderes Laufwerk, tauschen die beiden) und MOUNT=Bezeichnung,-
   (kein Buchstabe, verdeckter Platz ohne JOIN). Unsaubere Laufwerke bleiben, wo sie sind (AUTOCHECK braucht
   den Buchstaben). line: Puffer FAPI_ARGLEN. */
static void mount_cfg(char *line)
{
    char nm[7], lb[13], want[13];
    const char __far *e;
    unsigned long ser, wser;
    unsigned n, c, j;
    int d, h, s, isser, how;            /* how: 0 Pfad, 1 Buchstabe, 2 keiner */

    nm[0] = 'M'; nm[1] = 'O'; nm[2] = 'U'; nm[3] = 'N'; nm[4] = 'T'; nm[6] = 0;
    for (n = 1; n <= NMOUNT; n++) {
        nm[5] = (char)('0' + n);
        if ((d = env_find(-1, nm, 6)) < 0)
            continue;
        e = (const char __far *)MK_FP(env_sel, d + 7);
        for (c = 0; e[c] && c < FAPI_ARGLEN - 1; c++)
            line[c] = e[c];
        line[c] = 0;
        ks_i(boot_session, ks_mnt1);
        vio_kputs(boot_session, line);
        for (c = 0; line[c] && line[c] != ','; c++)
            ;
        j = c;
        while (j && line[j - 1] == ' ')
            j--;
        for (h = 0; h < (int)j && h < 12; h++)
            want[h] = up(line[h]);
        want[h] = 0;
        isser = h == 9 && want[4] == '-';
        wser = 0;
        for (h = 0; isser && want[h]; h++)      /* XXXX-XXXX             */
            if (h != 4) {
                char x = want[h];
                if (!((x >= '0' && x <= '9') || (x >= 'A' && x <= 'F')))
                    isser = 0;
                wser = (wser << 4) | (unsigned)(x <= '9' ? x - '0' : x - 'A' + 10);
            }
        h = -1;                                 /* Pfad X:\...           */
        how = 0;
        if (line[c]) {
            for (c++; line[c] == ' '; c++)
                ;
            for (j = c; line[j] && line[j] != ' '; j++)
                ;
            if (line[c] == '-' && j == c + 1)
                how = 2;
            else if (j == c + 2 && line[c + 1] == ':') {
                how = 1;                        /* X: - Ziel              */
                h = up(line[c]) - 'A';
                if (h < 2 || h >= PRE_DRIVE || h == sys_drive || subst_drv[h] >= 0 ||
                    join_drv[h] >= 0)
                    h = -1;
            }
        }
        if (line[c] && !how) {
            if (line[c + 1] == ':' && line[c + 2] == '\\')
                h = up(line[c]) - 'A';
            for (j = 0; line[c + 2 + j]; j++)  /* letzter Teil in seiner  */
                ;                               /* Schreibung (mkdir)    */
            while (j > 1 && line[c + 1 + j] == '\\')
                j--;
            for (s = (int)j; s > 0 && line[c + 1 + s] != '\\'; s--)
                ;
            for (d = 0; s + d < (int)j && d < IFS_NAMELEN - 1; d++)
                ifs_orig[d] = line[c + 2 + s + d];
            ifs_orig[d] = 0;
            for (j = 0; line[c + 2 + j]; j++) { /* kanonisch nach line    */
                char x = up(line[c + 2 + j]);
                line[j] = x == '/' ? '\\' : x;
            }
            while (j > 1 && line[j - 1] == '\\')
                j--;
            line[j] = 0;
            if (j < 2 || h < 0 || h >= NDRIVE || !vol[h].used)
                h = -1;
        }
        for (d = 2; d < NDRIVE && (h >= 0 || how == 2); d++) {
            if (!vol[d].used || IS_PRE(d) || d == sys_drive || (!how && d == h) || join_drv[d] >= 0 ||
                ifs_label(d, lb, &ser, 0))
                continue;
            for (j = 0; j < 12 && lb[j]; j++)
                ;
            while (j && lb[j - 1] == ' ')
                j--;
            lb[j] = 0;
            for (j = 0; lb[j] && up(lb[j]) == want[j]; j++)
                ;
            if (isser ? ser == wser : (!lb[j] && !want[j]))
                break;
        }
        for (s = VOL_MNT; s < NVOL && vol[s].used; s++)
            ;
        if (how != 2 && h < 0 || (how != 1 && s >= NVOL))
            ks_i(boot_session, ks_mnt4);
        else if (d >= NDRIVE)
            ks_i(boot_session, ks_mnt2);
        else if (vol[d].was_dirty && how != 1) {
            ks_i(boot_session, ks_mnt3);
            nm[0] = (char)('A' + d);
            nm[1] = ':';
            nm[2] = '\n';
            nm[3] = 0;
            vio_kputs(boot_session, nm);
            nm[0] = 'M'; nm[1] = 'O'; nm[2] = 'U'; nm[3] = 'N';
        } else if (!how && hid_join(s, h, line, 0))
            ks_i(boot_session, ks_mnt4);
        else {
            if (how == 1)
                s = h;                          /* belegt: tauschen       */
            if (s != d)
                vol_swap(d, s);                 /* Buchstabe d wird frei  */
            ks_i(boot_session, ks_mnt5);
            nm[0] = (char)('A' + d);
            nm[1] = ':';
            nm[2] = '\n';
            nm[3] = 0;
            vio_kputs(boot_session, nm);
            nm[0] = 'M'; nm[1] = 'O'; nm[2] = 'U'; nm[3] = 'N';
        }
    }
    ifs_orig[0] = 0;
}

void __far kmain(void)
{
    char line[FAPI_ARGLEN], num[6];
    unsigned k;
    int s0, t, i;

    pic_pit_init();
    if (fpu_ok) {                       /* 287: Protected Mode, IRQ 13 frei */
        fpu_pm_init();
        pic_mask &= ~((1u << 13) | 4u);
        pic_update();
    } else {                            /* ohne 387 MSW.EM: jeder ESC-Befehl
                                           trappt (#NM, nicht erst nach TS),
                                           Boxen ueberspringen ihn (v86.c
                                           esc_len), Programme brechen ab */
        __asm {
            smsw ax
            or al, 4
            lmsw ax
        }
    }

    /* 286-Deskriptoren haben 24 Bit Basis: mehr als 16 MB gibt es fuer
       AT-DOS 5.0 nicht, auch wenn ein 486 mit 128 MB darunter steckt */
    if (mem_conv_kb > 640)
        mem_conv_kb = 640;
    if (!a20_ok)                        /* ohne A20 nichts ueber 1 MB    */
        mem_ext_kb = e820_n = e801_lo = e801_hi = 0;
    /* frei ab dem Ende der Kernel-Daten (Code und Daten liegen ab 10000h) */
    /* vorgeladene Treiber ab PRE_HI (preload.c) erst nach CONFIG.SYS
       freigeben: bis dahin endet der konventionelle Speicher dort */
    kstk_lin = (KDATA_LIN + kdata_size + MEM_PAGE - 1) & ~(MEM_PAGE - 1UL);
    kstk_off = (unsigned)(kstk_lin - KDATA_LIN);    /* Stapelfenster: eine */
    if (kstk_lin - KDATA_LIN + MEM_PAGE > 0x10000UL)    /* Seite, gehoert  */
        panic("DGROUP zu gross fuer das Stapelfenster");   /* nie mem   */
    mem_init((kstk_lin >> 12) + 1,
             (npre && pre_seg == PRE_HI) ? PRE_HI / 64 : mem_conv_kb);
    if (a20_ok && mem_ext_kb >= 256 && (pn_n = pn_check()) != 0)
        mem_take(PN_LIN >> 12);         /* Absturzprotokoll: bis pn_boot */
    ldt_init();                         /* LDTs der Tasks (vor paging:   */
                                        /* alias_on rechnet sie um)      */
    paging_init();                      /* 1:1, Seitentabellen aus mem   */
    tss_k.cr3 = paging_cr3();           /* (die CPU schreibt CR3 nie zurueck) */
    kt_kstk_init();
    for (i = 0; i < NDRIVE; i++)        /* vor dem ersten resolve()   */
        subst_drv[i] = -1;
    klog_init();                        /* Protokoll (klog.c); SUBST/JOIN pt_get */
    for (i = 0; i < NVOL; i++)
        join_drv[i] = -1;
    for (i = 0; i < NTASK; i++)
        dcwd_clear(i);

    s0 = vio_open("SYSTEM");
    if (s0 < 0)
        pn_i(ks_65);
    boot_session = s0;
    cfg_lang(boot_lang);                /* SET LANG= (preload.c)          */
    vio_focus(s0);
    outb(0x3D4, 0x0A); outb(0x3D5, 0x0D);       /* Cursor: Unterstrich   */
    outb(0x3D4, 0x0B); outb(0x3D5, 0x0E);

    ks_i(s0, ks_14);
    ks_i(s0, a20_ok ? (const char __far *)ks_27 : (const char __far *)ks_28);
    {
        unsigned long fk = mem_free_kb();
        udec(fk > 0xFFFFUL ? (unsigned)(fk >> 10) : (unsigned)fk, num);
        vio_kputs(s0, num);
        ks_i(s0, fk > 0xFFFFUL ? (const char __far *)ks_29 : (const char __far *)ks_30);
    }
    if (paging_tables()) {
        udec(paging_tables(), num);
        ks_i(s0, ks_15);
        vio_kputs(s0, num);
        vio_kputs(s0, paging_tables() == 1 ? " Seitentabelle)\n" : " Seitentabellen)\n");
    } else
        ks_i(s0, ks_16);

    enable_ints();                  /* Diskette und Tastatur per IRQ     */
    kbd_init();
    klog_boot();
    env_sel = kseg_alloc(FAPI_ENVSIZE);         /* Systemumgebung; die der */
    if (!env_sel)                               /* Tasks im Taskbereich    */
        pn_i(ks_66);
    /* Disketten: Typen aus dem CMOS (10h); A: ist Geraet 0, B: Geraet 1 */
    outb(0x70, 0x10);                   /* CMOS: Diskettentypen */
    k = inb(0x71);
    if (!(boot_drive & 0x80) && !(k & 0xF0))
        k |= 0x40;                          /* von A: gestartet: 1,44 MB */
    blk[BLK_FLOPPY].drv = -1;
    blk[BLK_FLOPPY].unit = 0;
    blk[BLK_FLOPPY].blocks = 2880;
    blk[BLK_FLOPPY].bsize = 512;
    nblk = 1;
    fd_ok = fd_init((unsigned)k) == 0;
    pci_nr = pci_init();                /* PCI-Geraete fuer die Treiber  */
    klog_pci();
    if (fd_ok && fd_type(1)) {
        blk[1].drv = -1;
        blk[1].unit = 1;
        blk[1].blocks = fd_size(1);
        blk[1].bsize = 512;
        nblk = 2;
        floppy_lazy |= 2;                   /* B: beim ersten Zugriff    */
        vol[1].present = 1;
        vol[1].blk = 1;
        vol[1].drv = &fat_driver;
    }
    if (!(boot_drive & 0x80)) {
        /* Start von Diskette: A: ist Pflicht */
        if (!fd_ok)
            pn_i(ks_67);
        vol[0].present = 1;
        blk_media(BLK_FLOPPY);
        if (ifs_mount(0, BLK_FLOPPY, 0, &fat_driver))
            pn_i(ks_68);
        ks_i(s0, ks_17);
        ks_i(s0, fd_name(fd_size(0)));
        ks_i(s0, vol[0].fat16 ? (const char __far *)ks_31 : (const char __far *)ks_32);
        /* wie beim Start von Platte: hat DosQFSInfo das leere Laufwerk
           ausgehaengt, haengt der naechste Zugriff die neue Diskette ein
           (bis 28.12.2026 blieb A: danach "Datei nicht gefunden") */
        floppy_lazy |= 1;
        vol[0].present = 1;
        config_sys();
    } else {
        /* Start von Festplatte: A: erst beim ersten Zugriff einhaengen */
        if (fd_ok && fd_type(0)) {
            floppy_lazy |= 1;
            vol[0].present = 1;             /* auch unformatiert (FORMAT) */
            vol[0].blk = BLK_FLOPPY;
            vol[0].drv = &fat_driver;
        }
        ks_i(s0, ks_18);
        udec(npre, num);
        vio_kputs(s0, num);
        ks_i(s0, ks_19);
        if (pre_err)
            ks_i(s0, pre_err == PRE_ERR_FS ? (const char __far *)ks_82:
                          pre_err == PRE_ERR_FULL ? (const char __far *)ks_83:
                                                    (const char __far *)ks_84);
        ifs_mount(PRE_DRIVE, -1, 0, &pre_driver);
        pre_on = 1;
        sys_drive = PRE_DRIVE;
        config_sys();
        vol[PRE_DRIVE].used = pre_on = 0;       /* Z: frei (NET USE)    */
        if (npre && pre_seg == PRE_HI && mem_conv_kb > PRE_HI / 64)
            mem_free(PRE_HI >> 8, mem_conv_kb / 4 - (PRE_HI >> 8));   /* frei */
        sys_drive = find_boot_vol();
        if (sys_drive < 0 && boot_mufs != 4 && bios_attach() >= 0)  /* Rueckfall: INT 13h */
            sys_drive = find_boot_vol();
        if (sys_drive < 0)
            pn_i(ks_69);
        ks_i(s0, boot_mufs == 4 ? (const char __far *)ks_20c : (const char __far *)ks_20);
        if (sys_drive != 2 && boot_mufs != 4) { /* immer C:, Rest rueckt nach;
                                                   die Setup-CD bleibt hinter
                                                   den Platten (wie NT) */
            vol_move(sys_drive, 2);
            sys_drive = 2;
        }
    }

    /* unterhalb des Kernels (10000h) nach dem Start frei: 1000h-5FFFh
       (Vorladebereich ab 0600h, ist verbraucht) und B000h-FFFFh. Bleiben:
       Seite 0 (IVT, BIOS-Daten), 6000h-7FFFh (Real-Mode-Stapel, -Register
       und -Puffer fuer Video-BIOS/APM, Bootsektor bei 7C00h), 8000h
       (DMABUF/FAT-Cache ohne eigene Seite), 9000h-AFFFh (Bitmap) */
    mem_free(0x1, 5);
    mem_free(0xB, 5);
    /* Dateitabelle nach FILES=. Die Tabelle gilt fuer alle Programme
       zusammen, auch fuer jede Datei, die eine DOS-Box (Windows) oeffnet -
       FILES=30 aus MS-DOS-Zeiten reichte dort nicht ("Zur Zeit werden zu
       viele Dateien benutzt"). Ab 4 MB daher mindestens 64, ab 8 MB 120
       (je Eintrag ~300 Byte). */
    {
        unsigned long r = mem_ram_kb();
        unsigned mn = r >= 8192UL ? 120 : r >= 4096UL ? 64 : 0;
        if (nfiles < mn)
            nfiles = mn;
    }
    k = kseg_alloc(nfiles * sizeof(struct ofile));   /* < 64 KB, ohne __U4M */
    if (!k)
        pn_i(ks_70);
    files = MK_FP(k, 0);
    for (i = 0; i < (int)nfiles; i++)
        files[i].owner = -1;                    /* refs = 0: frei        */
    files[CONS].kind = OF_CON;                  /* Eintrag 0: Konsole    */
    /* vor den Sticks: was dort schiefgeht, steht danach im Protokoll auf
       der Platte (nicht jedes BIOS laesst den Speicher stehen, 02.01.2027) */
    pn_boot(sys_drive, boot_session, pn_n);     /* letzter Absturz ->    */
                                                /* \DOS\SYSTEM\PANIC.LOG,  */
                                                /* PANIC.DAT vorbereiten  */
    hot_start();                        /* USB-Sticks hinter die festen   */
    klog_vols();
    list_drives(fd_ok, boot_session);
    if (cache_kb == 0xFFFF) {           /* ohne CACHE=: nach Speicher    */
        cache_kb = mem_ext_kb >= 4096 ? 1024 : mem_ext_kb >= 1536 ? 256 :
                   mem_ext_kb >= 512 ? 128 : 32;
        if (cache_kb < nbuffers / 2)
            cache_kb = nbuffers / 2;
    }
    blk_cache_init(cache_kb);           /* nach CONFIG.SYS: CACHE=       */

    /* Systemumgebung: COMSPEC wie bei MS-DOS */
    fscopy(line, ks_58, sizeof(line));
    line[8] = (char)('A' + sys_drive);
    env_set(-1, line);
    fscopy(line, ks_59, sizeof(line));
    line[5] = (char)('A' + sys_drive);  /* Ordner der DOS-Box            */
    env_set(-1, line);
    {                                           /* TEMP/TMP wie Windows:  */
        char td = (char)('A' + sys_drive);      /* Startlaufwerk, von     */
        if ((sys_drive < 2 || boot_mufs == 4) && sys_drive != 2 &&
            vol_present(2) && vol[2].used)
            td = 'C';                           /* Diskette/CD lieber C:  */
        if (env_find(-1, "TEMP", 4) < 0) {
            fscopy(line, ks_60, sizeof(line));
            line[5] = td;
            env_set(-1, line);
        }
        if (env_find(-1, "TMP", 3) < 0) {
            fscopy(line, ks_61, sizeof(line));
            line[4] = td;
            env_set(-1, line);
        }
    }
    if (env_find(-1, "PATH", 4) < 0) {          /* X:\DOS\COMMAND;X:\DOS;X:\ */
        fscopy(line, ks_62, sizeof(line));
        line[5] = line[20] = line[27] = (char)('A' + sys_drive);
        env_set(-1, line);
    }

    aud_mixboot(sys_drive);                     /* MIXER.INI -> Regler   */
    if ((i = procfs_boot(line, sizeof(line))) >= 0)    /* PROCFS=C:\PROC */
        ifs_orig[0] = 0, hid_join(VOL_HID, i, line, 1);
    mount_cfg(line);                            /* MOUNT=Bez.,Pfad       */
    if (boot_f5)
        ;                                       /* Notstart: nichts davon */
    else if ((i = conv_pending()) != 0 || vol[sys_drive].was_dirty) {
        ks_i(boot_session, i == 1 ? (const char __far *)ks_33 : (const char __far *)ks_34);
        boot_late = 1;                          /* CMD /P holt sie nach    */
    } else                                      /* nichts darf offen sein */
        swap_loop(line);
    files[CONS].refs = 255;

    /* Befehlsinterpreter aus PROTSHELL= (Vorgabe CMD.EXE /P) in der
       ersten Sitzung; er fuehrt AUTOEXEC.CMD aus. SHELL= bleibt wie bei
       OS/2 dem Befehlsinterpreter der DOS-Box (ab 6.0) vorbehalten.
       Fehlt er (alte CONFIG.SYS mit COMMAND.EXE nach dem Umbenennen),
       wird CMD.EXE /P genommen. */
    cp_load(s0);                                /* CODEPAGE=: Zeichensaetze */
    cfg_step();
    t = task_create(protshell, s0, -1, -1);
    if (t < 0) {
        ks_i(s0, ks_21);
        vio_kputs(s0, protshell);
        ks_i(s0, ks_22);
        ks_i(s0, exec_err(-t));
        ks_i(s0, ks_23);
        fscopy(protshell, ks_63, sizeof(protshell));
        cfg_step();
        t = task_create(protshell, s0, -1, -1);
        if (t < 0)
            pn_i(ks_72);
    }
    vio_title(s0, task[t].name);
    if (!boot_late)                             /* sonst nach der Pruefung */
        run_boot(s0);                           /* (CMD /P): RUN= aus CONFIG.SYS */
    fd_motor_off();
    ks_i(s0, ks_24);
    vio_focus(s0);

    kt_boot_end();                  /* Startcode frei, Scheduler; kein
                                       Ruecksprung hierher (ITEXT weg)   */                  /* kehrt nie zurueck                 */
}
#pragma code_seg("_TEXT", "CODE")
