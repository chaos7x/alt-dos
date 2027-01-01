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
#if KCODE3 != KCODE3_IDX * 8
#error KCODE3 passt nicht zu KCODE3_IDX (auch build.sh anpassen)
#endif
#if KCODE2 != KCODE2_IDX * 8
#error KCODE2 passt nicht zu KCODE2_IDX (auch build.sh anpassen)
#endif
#include "ifs.h"
#include "../include/drv.h"
#include "../include/net.h"

#include "task.h"
unsigned nldt = NLDT_MAX;           /* ldt_init: nach Speichergroesse      */
unsigned ldt_n[NTASK], ldt_lo[NTASK], ldt_u[NTASK], ldt_base;      /* task.h */

#define UNITS(n)    ((unsigned)(((n) + MEM_UNIT - 1) / MEM_UNIT))

/* Zugriffsbytes (286) */
#define ACC_KCODE   0x9A    /* P, DPL0, Code, lesbar              */
#define ACC_UCODE   0xFA    /* P, DPL3, Code, lesbar              */
#define ACC_UDATA   0xF2    /* P, DPL3, Daten, schreibbar         */
#define ACC_TSS     0x81    /* P, DPL0, 286-TSS, frei             */
#define ACC_CGATE3  0xE4    /* P, DPL3, 286-Call-Gate             */
#define ACC_IGATE   0x86    /* P, DPL0, 286-Interrupt-Gate        */

struct gate  { unsigned short off, sel; unsigned char wc, access; unsigned short rsv; };
struct tss286 {
    unsigned short link, sp0, ss0, sp1, ss1, sp2, ss2;
    unsigned short ip, flags, ax, cx, dx, bx, sp, bp, si, di;
    unsigned short es, cs, ss, ds, ldt;
};

/* ---- Assembler-Routinen (start.asm) ------------------------------------ */
extern void fapi_entry(void);
extern void task_jump(unsigned sel);
extern void load_tr(unsigned sel);
extern void fpu_save(unsigned sel, unsigned off);
extern void fpu_restore(unsigned sel, unsigned off);
extern void fpu_reset(void);
extern void fpu_pm_init(void);
extern unsigned sel_readable(unsigned sel);
extern unsigned sel_writable(unsigned sel);
extern unsigned sel_limit(unsigned sel);

extern unsigned short isr_table[48];
extern unsigned short mem_conv_kb, mem_ext_kb;   /* vom BIOS, im Real Mode */
extern unsigned char cpu_386, bios_date[9], bios_model, vga_ok;
extern unsigned short fpu_ok, bios_equip, bios_ports[7];
static void sys_info(struct fapi_sysinfo __far *si, unsigned kurz);
extern unsigned char bios_hdcount, bios_fdpt[32];    /* INT 41h/46h vom Start (IDE.SYS) */
extern unsigned char  a20_ok;                     /* im Real Mode geprueft  */
extern unsigned short fapi_dx;                    /* viertes FAPI-Argument  */

/* ---- Kerneldaten ------------------------------------------------------- */
struct desc     gdt[NGDT];
struct gate     idt[48];
unsigned short  gdtr[3], idtr[3];

/* T_FREE steht in task.h */
#define T_READY 1           /* laeuft oder schlaeft bis 'wake'           */
#define T_WAIT  2           /* wartet auf das Ende eines Kindprogramms   */
#define T_BLOCK 3           /* schlaeft in einem Treiber (DevHlp ProcBlock) */


struct task           task[NTASK];   /* auch ipc7.c, shrseg.c (task.h) */
/* rc/ab und child_rc/child_ab als ein Wort (spart Code im ersten Segment) */
#define RCAB(t)     (*(unsigned short *)&task[t].rc)
#define CRCAB(t)    (*(unsigned short *)&task[t].child_rc)
static struct tss286  tss_k;
static struct tss286  tss[NTASK];
unsigned short kstack[NTASK][KSTACK];      /* Ring-0-Stack je Task  */
unsigned              alloc_units;                /* per DosAllocSeg       */
unsigned              image_units;                /* Programmabbilder      */
int                   current = -1;   /* auch fat.c (Unicode-Gedaechtnis) */

/* Tabelle der offenen Dateien: eigenes Kernelsegment, Groesse aus FILES=
   (wie MS-DOS: fuer alle Programme zusammen) */
struct ofile __far *files;          /* auch task.h */
unsigned nfiles = 20;            /* FILES=, Vorgabe 20            */
#define NFILE nfiles

/* ---- Tabellen aufbauen (wird noch im Real Mode aufgerufen) ------------- */
static void put_desc(struct desc __far *d, unsigned long base, unsigned short limit,
                     unsigned char acc)
{
    d->limit   = limit;
    d->base_lo = (unsigned short)base;
    d->base_hi = (unsigned char)(base >> 16);
    d->access  = acc;
    d->rsv     = 0;
}

void set_desc(int i, unsigned long base, unsigned limit, unsigned char acc)
{
    put_desc(&gdt[i], base, limit, acc);
}

unsigned long kcode_lin = 0x10000UL, kdata_lin, dmabuf_lin = 0x8000UL, memmap_lin = 0x9000UL;
unsigned char kmoved, kmove_fail;

/* noch im Real Mode (aus gdt_build): Kernel nach 1 MB legen, wenn
   mindestens 512 KB erweiterter Speicher da sind. Nur die Adressen - kopiert
   wird danach in start.asm (kmove, INT 15h/87h), die GDT entsteht gleich
   mit den neuen Basen. Reihenfolge ab KMOVE_BASE: DMA-Puffer (2 KB, auf
   4 KB), Bitmap (8 KB), Kernel ab +12 KB (Code, Daten wie bei 10000h). */
static void kmove_prep(void)
{
    kcode_lin = 0x10000UL;
    kdata_lin = (unsigned long)kdata_seg << 4;
    dmabuf_lin = 0x8000UL;
    memmap_lin = 0x9000UL;
    kmoved = 0;
    if (kmove_fail || !a20_ok || mem_ext_kb < 512)
        return;
    dmabuf_lin = KMOVE_BASE;
    memmap_lin = KMOVE_BASE + 0x1000UL;
    kdata_lin = KMOVE_BASE + 0x3000UL + (kdata_lin - kcode_lin);
    kcode_lin = KMOVE_BASE + 0x3000UL;
    kmoved = 1;
}

void gdt_build(void)
{
    struct gate *g;
    int i;

    kmove_prep();

    set_desc(0, 0, 0, 0);
    set_desc(1, KCODE_LIN, ((kcode_size + 15) & ~15u) - 1, ACC_KCODE);
    set_desc(KCODE2_IDX, KCODE2_LIN, kcode2_size ? kcode2_size - 1 : 0, ACC_KCODE);
    set_desc(KCODE3_IDX, KCODE3_LIN, kcode3_size ? kcode3_size - 1 : 0, ACC_KCODE);
    set_desc(2, KDATA_LIN, 0xFFFF, ACC_KDATA);
    set_desc(3, 0xB8000UL, 80 * 50 * 2 - 1, ACC_KDATA);   /* bis 50 Zeilen */

    g = (struct gate *)&gdt[GATE_IDX];          /* FAPI-Call-Gate       */
    g->off    = (unsigned short)fapi_entry;
    g->sel    = KCODE;
    g->wc     = 0;
    g->access = ACC_CGATE3;
    g->rsv    = 0;

    set_desc(5, LIN(&tss_k), sizeof(struct tss286) - 1, ACC_TSS);
    set_desc(6, 0, 0, ACC_KDATA);               /* SCRATCH              */
    set_desc(7, DMABUF_LIN, DMABUF_SIZE - 1, ACC_KDATA);
    set_desc(8, 0, 0, ACC_KDATA);               /* SCRATCH2             */
    set_desc(KSEG_IDX(0), MEMMAP_LIN, 8191, ACC_KDATA); /* mem.c-Bitmap    */
    for (i = 0; i < NTASK; i++) {
        set_desc(TSS_IDX(i), LIN(&tss[i]), sizeof(struct tss286) - 1, ACC_TSS);
    }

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
void scratch_map(unsigned long base, unsigned limit)
{
    set_desc(SCRATCH >> 3, base, limit, ACC_KDATA);
}

/* SCRATCH/SCRATCH2 sichern und zurueckholen (8 Worte): fuer Kernelteile,
   die ohne Kernelsperre laufen (vio), waehrend ein anderer Task mitten in
   einer Dateioperation ueber die Fenster in einem Treiber schlaeft. Beim
   Taskwechsel laedt die CPU die Segmentregister neu aus der GDT. */
void win_save(unsigned short *b)
{
    unsigned short *a = (unsigned short *)&gdt[SCRATCH >> 3];
    unsigned short *c = (unsigned short *)&gdt[SCRATCH2 >> 3];
    int i;
    for (i = 0; i < 4; i++) {
        b[i] = a[i];
        b[4 + i] = c[i];
    }
}

void win_restore(const unsigned short *b)
{
    unsigned short *a = (unsigned short *)&gdt[SCRATCH >> 3];
    unsigned short *c = (unsigned short *)&gdt[SCRATCH2 >> 3];
    int i;
    for (i = 0; i < 4; i++) {
        a[i] = b[i];
        c[i] = b[4 + i];
    }
}

void scratch2_map(unsigned long base, unsigned limit)
{
    set_desc(SCRATCH2 >> 3, base, limit, ACC_KDATA);
}

/* far_copy steht in start.asm */

void delay_ticks(unsigned n)
{
    unsigned long until = get_ticks() + n;
    while (get_ticks() < until)
        idle_wait();
}

int __far pn_save(const char *msg, const char *tname);   /* panic.c */
static const char *pn_task(void);

/* Kernel-Panik: Meldung in der untersten Zeile, Protokoll nach
   PANIC.DAT (panic.c), auf eine Taste warten und neu starten - der
   naechste Start haengt es an \DOS\SYSTEM\PANIC.LOG */
void panic(const char *msg)
{
    static unsigned char in_panic;
    static const char hint[] = "Taste dr\x81" "cken: Neustart - Protokoll "
        "in \\DOS\\SYSTEM\\PANIC.LOG";
    unsigned short __far *v = MK_FP(VIDEO, 0);
    int c;
    unsigned st;
    irq_off();
    for (c = 0; c < 80; c++)
        v[24 * 80 + c] = 0x4F20;
    for (c = 0; msg[c] && c < 78; c++)
        v[24 * 80 + 1 + c] = 0x4F00 | (unsigned char)msg[c];
    if (in_panic++ || pn_save(msg, pn_task()))  /* nichts geschrieben:   */
        halt_forever();                         /* anhalten wie bisher   */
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
unsigned __far rb_load(unsigned sel, unsigned len);
unsigned __far rb_boot(unsigned kb);
unsigned __far rb_img(unsigned sel, unsigned off, unsigned len);
unsigned __far rb_run(void);
void __far rb_free(void);
unsigned __far rb_reclaim(unsigned units);
unsigned __far rb_regs(unsigned sel, unsigned off, unsigned set);
unsigned __far rb_mem(unsigned sel, unsigned long lin, unsigned buf, unsigned len, unsigned wr);
unsigned __far rb_fapi(unsigned a1, unsigned a2, unsigned a3, unsigned usel);
int __far rb_cfg(const char *k, const char *v);
extern int rb_task;
static void fpu_task_end(int t);
int __far mod_mount(int drive);   /* modfs.c */
unsigned __far aud_fapi(unsigned usel, unsigned fn, unsigned a, unsigned b);  /* audio.c */
unsigned __far cd_fapi(unsigned usel, int dev, unsigned fn, unsigned p);    /* audio.c */
void __far aud_task_end(int t);
int __far aud_reg(int d);
int __far aud_other(int d);
int __far aud_busy(int d);
void __far aud_gone(int d);
void __far aud_mixset(void);
void __far aud_mixboot(int drive);
static void schedule_next(void);
static void klock_leave(void);
static unsigned mem_get(unsigned n);
unsigned char mem_noswap;               /* MEMMAN=NOSWAP: nichts verwerfen */
int klock = -1;                         /* Kernelsperre, -1 = frei (unten) */
int seg_cur;                            /* seg_compact: eigene Segmente  */
static int seg_drop_sw(int t, unsigned idx);
static struct drv_req req;
static void drv_request(int d);
static int of_alloc(void);
static char swappath[IFS_PATHLEN];      /* SWAPPATH= aus der CONFIG.SYS   */
static void klock_enter(void);

/* Programme mit SIG_SHUTDOWN-Handler duerfen aufraeumen (bis 5 s), danach
   werden alle uebrigen Programme regulaer beendet. Ein Programm, das den
   Benutzer fragen muss (EDIT: speichern?), ruft DosShutdownHold: seine
   Sitzung kommt nach vorn, und der Kernel wartet ohne Frist, bis es endet
   (ein zweites Strg+Alt+Entf startet trotzdem sofort neu). */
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
    klock_enter();
    for (t = 0; t < NTASK; t++)
        if (t != current && task[t].state != T_FREE && task[t].session != boot_session)
            task_end(t);
}

/* Taskmanager: nicht beendbar sind der Aufrufer selbst, alle, auf die er
   (ueber seine Aufrufer) wartet, und die Shell der ersten Sitzung (nicht
   die Dienste aus RUN=, die auch dort ohne Aufrufer laufen: Eingabe NUL,
   nocon_std) */
static int proc_prot(int t)
{
    int p;
    if (task[t].state == T_FREE)
        return 0;
    if (task[t].parent < 0 && task[t].session == boot_session &&
        files[task[t].std[0]].kind != OF_NUL)
        return 1;
    for (p = current; p >= 0; p = task[p].parent)
        if (p == t)
            return 1;
    return 0;
}

static void system_down(int restart)
{
    int k;
    reboot_count = 0;
    going_down = 1;
    /* der Neustart laeuft auf dem Stapel des Tasks, der gerade dran war -
       wartete der (Warteschlange, Kind), kaeme schedule_next in
       end_programs nie hierher zurueck; aus ProcBlock kommt der Scheduler
       mit CLI - ohne STI steht die Uhr, die Frist dort endet nie (wie main) */
    if (current >= 0)
        task[current].state = T_READY;
    enable_ints();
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
    unsigned i, u, n = (bytes + MEM_UNIT - 1) >> 8, s;
    unsigned long a;

    for (i = 0; i < NKSEG && gdt[KSEG_IDX(i)].access; i++)
        ;
    if (i == NKSEG || !(u = mem_alloc_hi(2 * n)))
        return 0;
    a = (unsigned long)u << 8;
    s = u;
    if ((a >> 16) != ((a + bytes - 1) >> 16))
        s = (unsigned)(((a >> 16) + 1) << 8);   /* ab der naechsten Grenze */
    if (s > u)
        mem_free(u, s - u);
    if (u + 2 * n > s + n)
        mem_free(s + n, u + 2 * n - (s + n));
    *lin = (unsigned long)s << 8;
    set_desc(KSEG_IDX(i), *lin, bytes - 1, ACC_KDATA);
    return KSEG_IDX(i) * 8;
}

unsigned kseg_alloc(unsigned long bytes)
{
    unsigned i, u, n;

    if (bytes == 0 || bytes > 0x10000UL)
        return 0;
    bytes = (bytes + 1) & ~1UL;         /* zero_seg schreibt Worte       */
    for (i = 0; i < NKSEG && gdt[KSEG_IDX(i)].access; i++)
        ;
    if (i == NKSEG)
        return 0;
    n = (unsigned)((bytes + MEM_UNIT - 1) >> 8);
    u = mem_alloc(n);
    if (!u)
        return 0;
    set_desc(KSEG_IDX(i), (unsigned long)u << 8, (unsigned)(bytes - 1), ACC_KDATA);
    gdt[KSEG_IDX(i)].rsv = D_KMOVE;     /* set_desc (bc_wsel) loescht es */
    zero_seg(KSEG_IDX(i) * 8, (unsigned)((bytes + 1) >> 1));
    return KSEG_IDX(i) * 8;
}

/* ---- Echtzeituhr (CMOS) ------------------------------------------------ */
static unsigned cmos(unsigned r)
{
    outb(0x70, (unsigned char)r);
    return inb(0x71);
}

/* rtc_stamp/rtc_set: kernel/k2misc.c (KTEXT2) */
int __far rtc_set(unsigned date, unsigned time);
void __far rtc_user(unsigned long __far *p);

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

static void udec(unsigned v, char *b)          /* ohne fuehrende Nullen */
{
    char t[6];
    int i = 0, j = 0;
    do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i)
        b[j++] = t[--i];
    b[j] = 0;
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

/* Kleine LDTs aller Tasks am Stueck: nldt Eintraege je Task, unter 3 MB
   RAM 256. Die der GUI traegt alle Win16-Programme und waechst nach Bedarf
   (kf_ldt_grow) */
static void ldt_init(void)
{
    unsigned i, u;
    if ((unsigned long)mem_conv_kb + mem_ext_kb < 3072)
        nldt = NLDT_MIN;
    ldt_base = mem_alloc(LDT_UN(nldt) * NTASK);
    if (!ldt_base)
        panic("Kein Speicher fuer die LDTs.");
    for (i = 0; i < NTASK; i++) {
        u = ldt_base + LDT_UN(nldt) * i;
        LDTN(i) = nldt;
        set_desc(LDTW_IDX(i), (unsigned long)u << 8, nldt * 8 - 1, ACC_KDATA);
        set_desc(LDT_IDX(i), (unsigned long)u << 8, nldt * 8 - 1, ACC_LDT);
        zero_seg(LDTW(i), nldt * 4);
    }
}

/* ---- Segmente fuer Anwendungen ----------------------------------------- */
/* Freier LDT-Eintrag; ist keiner da, waechst die LDT. Die Suche beginnt,
   wo die letzte fuendig wurde (ueber 2.000 Eintraege jedes Mal von vorn
   waeren auf dem 286 Millisekunden je DosAllocSeg). Das oberste Achtel der
   Anfangsgroesse bleibt den gemeinsamen Segmenten der DLLs (sh_alloc,
   neload.c: muessen in allen Tasks frei sein) und wird erst vergeben, wenn
   die LDT nicht mehr wachsen kann */
#define LDT_NONE 0xFFFFU
static unsigned ldt_free(int t)
{
    unsigned idx = ldt_lo[t], n, res = nldt - (nldt >> 3);
    if (idx < LDT_FIRST_FREE)
        idx = LDT_FIRST_FREE;
    for (;;) {
        for (n = LDTN(t); idx < n; idx++) {
            if (idx >= res && idx < nldt) {
                idx = nldt - 1;
                continue;
            }
            if (LDT(t, idx)->access == 0 && !NE_SH(idx)) {
                ldt_lo[t] = idx;
                return idx;
            }
        }
        if (ldt_lo[t] > LDT_FIRST_FREE) {       /* noch einmal von vorn  */
            idx = ldt_lo[t] = LDT_FIRST_FREE;
            continue;
        }
        if (kf_ldt_grow(t)) {
            if (res == 0xFFFF)
                return LDT_NONE;
            idx = res;                          /* letzte Reserve        */
            res = 0xFFFF;
        }
    }
}

/* idx ist frei geworden: ldt_free sucht wieder ab hier */
static void ldt_low(int t, unsigned idx)
{
    if (idx < ldt_lo[t])
        ldt_lo[t] = idx;
}

/* Alias-Eintrag auf fremden Speicher (D_ALIAS: seg_free gibt ihn nicht frei) */
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit)
{
    unsigned idx = ldt_free(t);
    if (idx == LDT_NONE)
        return FAPI_ERROR;
    put_desc(LDT(t, idx), base, limit, ACC_UDATA);
    LDT(t, idx)->rsv |= D_ALIAS;
    return USEL(idx);
}

static unsigned seg_alloc(int t, unsigned size)          /* size 0 = 64 KB */
{
    unsigned idx, units, u;
    unsigned long base;

    units = size ? (size >> 8) + ((size & 0xFF) != 0) : 256;
    seg_cur = 1;                                /* wie unten: LDT waechst */
    idx = ldt_free(t);
    seg_cur = 0;
    if (idx == LDT_NONE)
        return FAPI_ERROR;                      /* LDT voll             */
    u = kf_mem_get_cur(units, ne_innp[t]);      /* eigene Segmente duerfen
                                                   umziehen (MEMMAN=MOVE) */
    if (u == 0)
        return FAPI_ERROR;                      /* kein Speicher        */

    base = (unsigned long)u << 8;
    scratch_map(base, units * MEM_UNIT - 1);
    zero_seg(SCRATCH, units * (MEM_UNIT / 2));  /* nie fremde Altdaten  */

    put_desc(LDT(t, idx), base, size ? size - 1 : 0xFFFF, ACC_UDATA);
    alloc_units += units;
    return USEL(idx);
}

/* LDT-Eintraege, die nur auf fremden Speicher zeigen (VioGetBuf: der
   Sitzungspuffer gehoert dem Kernel) - beim Freigeben kein mem_free.
   Merker (5.6, wie main): Bit 4 von Byte 6 (D_ALIAS) - beim 386 das
   AVL-Bit, frei fuer Software; der 286 wertet das Wort nicht aus. */

/* Alias-Eintrag umbiegen (Grafik: Bildspeicher <-> Puffer) / entfernen.
   Laeuft nur im Kernel; beim Ruecksprung laedt die CPU DS/ES neu. */
/* ldt_set (Alias umbiegen) steht seit Block 8 in vgagfx.c (KTEXT2) */
void ldt_drop(int t, unsigned sel)
{
    unsigned idx = sel >> 3;
    if (t < 0 || t >= NTASK || idx < LDT_FIRST_FREE || idx >= LDTN(t) ||
        !(LDT(t, idx)->rsv & D_ALIAS))
        return;
    LDT(t, idx)->access = 0;
    LDT(t, idx)->rsv = 0;
    ldt_low(t, idx);
}

static unsigned seg_free(int t, unsigned sel)
{
    unsigned idx = sel >> 3, units, start;
    struct desc __far *d;

    if (!(sel & 4) || idx < LDT_FIRST_FREE || idx >= LDTN(t))
        return FAPI_ERROR;
    d = LDT(t, idx);
    if (d->access == 0)
        return FAPI_ERROR;
    ldt_low(t, idx);
    if (seg_drop_sw(t, idx))                    /* ausgelagert (5.4)     */
        return 0;
    start = (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
    if (d->rsv & D_ALIAS) {
        d->rsv = 0;
        d->access = 0;
        shr_unref(start);                       /* gemeinsames Segment?  */
        return 0;
    }
    units = (d->limit >> 8) + 1;
    if (!CODE_GONE(d)) {
        mem_free(start, units);
        alloc_units -= units;
    }
    d->access = 0;
    return 0;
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
signed char subst_drv[NDRIVE];
static unsigned subst_sel;
#define CWD(t) ((char __far *)MK_FP(subst_sel, TX(t, TX_CWD)))

/* Laufwerk + kanonischer Pfad auf das Ziel umsetzen; -1 = zu lang */
static int subst_map(int *d, char *path)
{
    static char tmp[IFS_PATHLEN];
    unsigned n = 0, k;
    char __far *pre;
    if (*d < 0 || *d >= NDRIVE || subst_drv[*d] < 0)
        return 0;
    pre = MK_FP(subst_sel, *d * IFS_PATHLEN);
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
static signed char join_drv[NDRIVE];
static unsigned join_sel;                   /* = subst_sel, hintere Haelfte */
#define JOIN_OFF (NDRIVE * IFS_PATHLEN)
/* Protokoll der Kernelmeldungen (DMESG): Ring im selben Segment hinter
   den Pfaden (kein eigener GDT-Platz), jede Zeile mit [h:mm:ss] */
/* KLOG_OFF steht in kern.h (auch panic.c) */
#define klog_head pn_khead
#define klog_len  pn_klen
#define klog_mid  pn_kmid
unsigned pn_khead, pn_klen;             /* naechste Stelle, belegt       */
unsigned char pn_kmid;                  /* mitten in einer Zeile          */
unsigned pn_ksel;                       /* = subst_sel (fuer panic.c)     */

static void kl_put(char c)
{
    char __far *r = MK_FP(subst_sel, KLOG_OFF);
    r[klog_head] = c;
    klog_head = (klog_head + 1) & (KLOG_SIZE - 1);
    if (klog_len < KLOG_SIZE)
        klog_len++;
}

static void kl_dec(unsigned v, int two)
{
    char b[6];
    int n = 0;
    do {
        b[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    if (two && n < 2)
        b[n++] = '0';
    while (n)
        kl_put(b[--n]);
}

void klog(unsigned sel, unsigned off, unsigned n)
{
    const char __far *s = MK_FP(sel, off);
    unsigned m;
    char c;

    if (!subst_sel)
        return;
    while (n--) {
        c = *s++;
        if (!klog_mid && c != '\r' && c != '\n') {   /* Zeilenanfang: Zeit */
            m = uptime_m;
            kl_put('[');
            kl_dec(m / 60, 0);
            kl_put(':');
            kl_dec(m % 60, 1);
            kl_put(':');
            kl_dec(up60, 1);
            kl_put(']');
            kl_put(' ');
            klog_mid = 1;
        }
        if (c == '\n') {
            kl_put('\r');
            klog_mid = 0;
        } else if (c == '\r')
            continue;
        kl_put(c);
    }
}

/* FAPI_KLOG: ab Stelle pos (von der aeltesten) bis len Bytes kopieren */
static unsigned klog_read(unsigned usel, unsigned buf, unsigned len, unsigned pos)
{
    unsigned st, k, n = 0;
    if (!len) {
        if (pos == 0xFFFF)
            klog_len = klog_mid = 0;
        return klog_len;
    }
    if (pos >= klog_len)
        return 0;
    if (len > klog_len - pos)
        len = klog_len - pos;
    st = (klog_head - klog_len + pos) & (KLOG_SIZE - 1);
    while (n < len) {                   /* hoechstens zwei Stuecke       */
        k = KLOG_SIZE - st;
        if (k > len - n)
            k = len - n;
        far_copy(usel, buf + n, subst_sel, KLOG_OFF + st, k);
        n += k;
        st = (st + k) & (KLOG_SIZE - 1);
    }
    return n;
}

/* Aktuelles Verzeichnis anderer Laufwerke (wie MS-DOS: CD A:\\X von C:
   aus) je Task, bis NDCWD Laufwerke; im selben Kernelsegment hinter SUBST
   und JOIN. Satz: Laufwerk (0xFF frei) + Pfad wie TX_CWD. */
#define NDCWD    4
#define DCWD_SZ  (1 + IFS_PATHLEN)
#if NDCWD * DCWD_SZ != 4 * (1 + IFS_PATHLEN)
#error KLOG_OFF passt nicht zu NDCWD/DCWD_SZ
#endif
#define DCWD_OFF (2 * NDRIVE * IFS_PATHLEN)
static void fscopy(char __far *d, const char __far *s, unsigned max);
static char __far *dcwd(int t, int d, int create)
{
    char __far *p = MK_FP(subst_sel, DCWD_OFF + (unsigned)t * NDCWD * DCWD_SZ);
    char __far *fr = 0;
    unsigned i;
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
        fr = MK_FP(subst_sel, DCWD_OFF + (unsigned)t * NDCWD * DCWD_SZ);
        far_copy(subst_sel, FP_OFF(fr), subst_sel, FP_OFF(fr) + DCWD_SZ,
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
    char __far *p = MK_FP(subst_sel, DCWD_OFF + (unsigned)t * NDCWD * DCWD_SZ);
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
    for (x = 0; x < NDRIVE; x++) {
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
static int namepath_j(int d, const char *canon, char *out, int shortn)
{
    static char tp[IFS_PATHLEN], rb[IFS_PATHLEN];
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
    return 0;
}

/* wie resolve, aber ohne SUBST (Pfad aus Sicht des Programms) */
static int resolve_v(int t, const char *in, int *drive, char *out)
{
    const char *p = in, *q;
    int d = t >= 0 ? task[t].drive : sys_drive, n, k;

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
            fscopy((char __far *)out, CWD(t), IFS_PATHLEN); /* kanonisch = gross */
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
static unsigned ld_cu, ld_cn, ld_shared;
static unsigned long ld_key, ld_fsize;

/* Schluessel fuer "dasselbe Programm": Laufwerk und kanonischer Pfad */
static unsigned long path_key(int drive, const char *p)
{
    unsigned long k = (unsigned long)drive + 1;
    while (*p)
        k = (k << 5) + k + (unsigned char)*p++;     /* k * 33 + c       */
    return k;
}

/* ---- Code verwerfen (5.4, aus 6.1 codeswap.c) ---------------------------
   Der Code eines FX-Programms (Version 2: eigenes Codesegment, LDT-
   Eintrag 0, unter Instanzen geteilt) steht unveraendert in seiner EXE.
   Wird der Speicher knapp (mem_get, nach dem Platten-Cache), gibt
   code_drop den Code eines Programms frei, das gerade nicht laeuft und
   dessen Codesegment seit der letzten Runde nicht benutzt wurde (Accessed-
   Bit, Uhr-Verfahren, wie Windows 3.x im Standardmodus und OS/2 1.x).
   Der Deskriptor wird "nicht vorhanden"; laedt die CPU den Selektor
   wieder (beim RETF zurueck aus der FAPI oder beim Taskwechsel), kommt
   #NP (Vektor 11, Fehlercode 0004h) - code_np laedt den Code aus der EXE
   neu und der Befehl laeuft noch einmal. Eine Pruefsumme schuetzt vor
   einer inzwischen ueberschriebenen EXE. Nie von Wechselmedien. */
#define CS_ENT  (IFS_PATHLEN + 3)       /* Laufwerk, Pruefsumme, Pfad    */
static unsigned cs_sel;
#define CSE(t)  ((unsigned char __far *)MK_FP(cs_sel, (t) * CS_ENT))
static unsigned ld_sum, code_pin;       /* Summe beim Laden; nicht verwerfen */
static unsigned code_drops, code_loads; /* Zaehler (MEM)                  */

/* Summe der n >> 1 Worte ab sel:off (jedes Nachladen rechnet sie) */
static unsigned code_sum(unsigned sel, unsigned off, unsigned n);
#pragma aux code_sum = "mov es,ax" "xor ax,ax" "shr cx,1" "jcxz l2" \
    "l1: add ax,es:[di]" "inc di" "inc di" "loop l1" "l2:" \
    __parm [__ax] [__di] [__cx] __value [__ax] __modify [__es __di __cx];

static void code_note(int t, int drive, const char *path, unsigned sum)
{
    unsigned char __far *e;
    unsigned i;
    if (!cs_sel && !(cs_sel = kseg_alloc((unsigned long)NTASK * CS_ENT)))
        return;
    e = CSE(t);
    e[0] = (unsigned char)drive;
    e[1] = (unsigned char)sum;
    e[2] = (unsigned char)(sum >> 8);
    for (i = 0; i < IFS_PATHLEN - 1 && path[i]; i++)
        e[3 + i] = path[i];
    e[3 + i] = 0;
}

static int code_removable(unsigned d)   /* Laufwerk auf Wechselmedium?   */
{
    int b;
    if (d >= NDRIVE)
        return 1;
    b = vol[d].blk;
    return b < 0 || b >= nblk || IS_FLOPPY(b) || blk[b].rem || blk[b].bsize == 2048;
}

static int code_sharer(int k, int t)    /* teilt k den Code von t?       */
{
    return task[k].state != T_FREE && task[k].code_unit &&
           task[k].code_unit == task[t].code_unit;
}

/* einen Code verwerfen -> 1 */
static int code_drop(void)
{
    int t, k, pass, busy;
    unsigned u;

    if (!cs_sel || mem_noswap)
        return 0;
    for (pass = 0; pass < 2; pass++)
        for (t = 0; t < NTASK; t++) {
            if (task[t].state == T_FREE || !task[t].code_unit ||
                task[t].code_unit == code_pin || CSE(t)[3] == 0 ||
                code_removable(CSE(t)[0]))
                continue;
            busy = 0;
            for (k = 0; k < NTASK; k++)
                /* noch nie gelaufen (TSS steht in Ring 3): fehlt der Code
                   beim ersten Taskwechsel, endet das in QEMU mit #TS im
                   Kernel - wie bei SS in seg_out */
                if (code_sharer(k, t) && (k == current || CSE(k)[3] == 0 || (tss[k].cs & 3) ||
                                          (LDT(k, 0)->access & 1)))
                    busy = 1;
            if (busy) {                 /* zweite Chance: A-Bits weg     */
                for (k = 0; k < NTASK; k++)
                    if (code_sharer(k, t) && k != current)
                        LDT(k, 0)->access &= (unsigned char)~1;
                continue;
            }
            u = task[t].code_unit;
            for (k = 0; k < NTASK; k++)
                if (k != t && code_sharer(k, t)) {
                    task[k].code_unit = 0;
                    task[k].code_gone = 1;
                    LDT(k, 0)->access &= (unsigned char)~0x80;
                }
            task[t].code_unit = 0;
            task[t].code_gone = 1;
            LDT(t, 0)->access &= (unsigned char)~0x80;
            mem_free(u, task[t].code_cnt);
            image_units -= task[t].code_cnt;
            code_drops++;
            return 1;
        }
    return 0;
}

/* ---- Segmente verschieben (5.4, wie OS/2 1.x MEMMAN=MOVE) ---------------
   mem_get findet keine n Einheiten am Stueck, obwohl genug frei ist
   (Segmente brauchen ihren Speicher am Stueck). Gesucht wird ein Fenster
   aus n Einheiten, in dem jede frei ist oder zu einem verschiebbaren
   Datensegment gehoert; diese ziehen um, nur die Basis im Deskriptor
   aendert sich - der Kernel fasst Programmsegmente ueber Selektoren an,
   ein Taskwechsel laedt die Register neu. Verschiebbar: LDT-Eintrag 1
   und DosAllocSeg-Segmente von FX-Programmen, keine Aliase, nicht der
   Task, der die Kernelsperre haelt (er koennte eine lineare Adresse
   halten); den laufenden nur aus seg_alloc (seg_cur). */

#include "segmove.h"                    /* seg_start, seg_movable */
/* seg_compact, seg_slide: segmove.c (KTEXT3) */

/* ---- Datensegmente auslagern (5.4, wie OS/2 1.x MEMMAN=SWAP) ----------
   Nur mit SWAPPATH= in der CONFIG.SYS: Datei SWAPPER.DAT (versteckt,
   System) fester Groesse, beim Start angelegt und vom Kernel offen
   gehalten; ihre Lage auf der Platte (ifs_bmap) steht in einem Kernel-
   segment, gelesen und geschrieben wird direkt ueber den Treiber in einen
   eigenen 4-KB-Puffer, am Platten-Cache vorbei. Plaetze zu 4 KB, ein
   Segment belegt k Plaetze, verkettet in SWN. Ausgelagert: Deskriptor P = 0, Typ
   und Grenze bleiben, base_lo = erster Platz, base_hi = SW_MARK. Laedt
   jemand den Selektor (Programm, oder der Kernel beim Ruecksprung bzw.
   beim Zugriff auf Puffer), kommt #NP (11) bzw. #SS (12) mit dem
   Selektor als Fehlercode; seg_np holt das Segment zurueck und der Befehl
   laeuft noch einmal. Hinaus geht nur, was ein anderer, nicht gerade im
   Kernel arbeitender FX-Task hat und seit der letzten Runde nicht benutzt
   wurde (Accessed-Bit, Uhr). */
#define SW_MARK 0xA5
static unsigned sw_sel, sw_buf, sw_n, sw_slots, sw_bm, sw_used, sw_lo;
static int sw_dev = -1, sw_ct;
static unsigned sw_ci = 1;
static unsigned long sw_bphys;
/* Reserve: SW_RES Plaetze (256 KB) nimmt nur, wer zurueckholt (seg_np)
   oder Code nachlaedt (sw_inres). Bis 24.12.2026 lagen sie fest am Ende der
   Datei: jedes Zurueckholen gab vorn Plaetze frei, die der naechste neue
   Speicher nahm, und nach einer Weile war die Reserve weg - RAM und Datei
   ganz voll, ein ausgelagertes Segment kam nie mehr zurueck, und die ganze
   Oberflaeche endete. Jetzt zaehlt die Summe: neuer Speicher (mem_room)
   laesst frei + Plaetze immer SW_RES uebrig. */
#define SW_RES 64
static unsigned char sw_inres;
#define SWX(k)  ((unsigned long __far *)MK_FP(sw_sel, (k) * 8))
/* je Platz: 0 = frei, SW_END = letzter des Segments, sonst naechster + 1 */
#define SW_END  0xFFFFu
#define SWN(s)  (((unsigned __far *)MK_FP(sw_sel, sw_bm))[s])

static unsigned drv_runmax(int d, int wr);
/* 4-KB-Platz s schreiben (wr = 1) bzw. lesen, ueber den Puffer sw_buf */
static int sw_slot(unsigned s, int wr)
{
    unsigned long u = (unsigned long)s << 3, c, run;
    unsigned done = 0, k, i, lo, hi, m;
    struct blkdev *b = &blk[sw_dev];

    while (done < 8) {
        lo = 0;
        hi = sw_n;
        while (hi - lo > 1) {
            m = (lo + hi) >> 1;
            if (SWX(m)[0] <= u)
                lo = m;
            else
                hi = m;
        }
        c = SWX(lo)[1] + (u - SWX(lo)[0]);
        run = (lo + 1 < sw_n ? SWX(lo + 1)[0] : (unsigned long)sw_slots << 3) - u;
        k = 8 - done;
        if (run < k)
            k = (unsigned)run;
        if (!k)
            return -1;
        for (i = 0; i < k; i += m) {
            /* am Stueck bis zur Hoechstzahl des Treibers, Schreiben nur
               mit DRV_CNT_WMULTI (main 8530906), sonst je Sektor */
            m = drv_runmax(b->drv, wr);
            if (m > k - i)
                m = k - i;
            req.cmd = wr ? DRV_WRITE : DRV_READ;
            req.unit = b->unit;
            req.count = (unsigned char)m;
            req.status = DRV_ERR_IO;
            req.lba = c + i;
            req.buf_phys = sw_bphys + ((done + i) << 9);
            req.buf_sel = sw_buf;
            req.buf_off = (done + i) << 9;
            drv_request(b->drv);
            if (req.status != DRV_OK)
                return -1;
        }
        done += k;
        u += k;
    }
    return 0;
}

static int sw_run_alloc(unsigned k)     /* k Plaetze -> erster, -1 */
{
    unsigned s, p = SW_END, r = 0;
    if (sw_slots - sw_used < k + (sw_inres ? 0 : SW_RES))
        return -1;
    sw_used += k;
    for (s = sw_lo; k; s++) {
        if (SWN(s))
            continue;
        SWN(s) = SW_END;
        if (p == SW_END)
            r = s;
        else
            SWN(p) = s + 1;
        p = s;
        k--;
    }
    sw_lo = s;                          /* davor ist nichts frei         */
    return (int)r;
}

static void sw_run_free(unsigned s)     /* Kette ab s                    */
{
    unsigned n;
    do {
        n = SWN(s);
        SWN(s) = 0;
        sw_used--;
        if (s < sw_lo)
            sw_lo = s;
        s = n - 1;
    } while (n != SW_END);
}

static int sw_out(const struct desc __far *d)  /* ausgelagert?                 */
{
    return !(d->access & 0x80) && (d->access & 0x18) == 0x10 && d->base_hi == SW_MARK;
}

/* Segment (t, i) mit units Einheiten: Plaetze */
static unsigned sw_k(unsigned units)
{
    return (unsigned)(((unsigned long)units * MEM_UNIT + 4095) >> 12);
}

static unsigned seg_ucnt(int t, unsigned i)
{
    return i == 1 ? task[t].img_cnt : (LDT(t, i)->limit >> 8) + 1;
}

/* ein Segment hinausschreiben oder ein Win16-Codesegment verwerfen, beide
   nach derselben Uhr (was laenger nicht benutzt wurde, geht zuerst) -> 1 */
static int sw_pin = -1;                 /* Dienst, der gerade zurueckkommt */

static int seg_out(void)
{
    unsigned long n;
    unsigned i, units, k, j, len, st, s;
    int t, sl;
    struct desc __far *d;

    if (!sw_sel || mem_noswap)
        return 0;
    for (t = 0, n = 0; t < NTASK; t++)
        n += 2UL * LDTN(t);
    for (; n; n--) {
        if (++sw_ci >= LDTN(sw_ct) || task[sw_ct].state == T_FREE) {
            sw_ci = 1;
            if (++sw_ct >= NTASK)
                sw_ct = 0;
        }
        t = sw_ct;
        i = sw_ci;
        /* eigene Segmente nur beim Zurueckholen (seg_np: seg_cur), dann
           nie Segment 1 (DS/SS) - sonst kaeme ein Programm, dessen eigene
           Segmente das RAM fuellen, nie wieder an seine ausgelagerten */
        if (t == sw_pin || (t == current && (!seg_cur || i == 1)))
            continue;
        if (!(LDT(t, i)->access & 0x80))
            continue;                   /* leer oder nicht im RAM        */
        if (disc_one(t, i))
            return 1;
        if (!seg_movable(t, i))
            continue;
        /* Task noch nie gelaufen (TSS steht in Ring 3): sein SS laedt
           erst der Taskwechsel, und ein fehlendes SS im TSS ist #TS
           (QEMU) statt #SS - nicht abfangbar, also nicht auslagern */
        if ((tss[t].cs & 3) && i == (tss[t].ss >> 3))
            continue;
        d = LDT(t, i);
        if (d->access & 1) {            /* zweite Chance                 */
            d->access &= (unsigned char)~1;
            continue;
        }
        units = seg_ucnt(t, i);
        k = sw_k(units);
        if ((sl = sw_run_alloc(k)) < 0)
            continue;
        st = seg_start(d);
        /* P = 0 schon vor dem ersten Platz: waehrend der Treiber auf die
           Platte wartet, laeuft der Besitzer weiter - schrieb er dabei ins
           Segment, war der schon geschriebene Platz veraltet (die ersten
           4 KB eines frischen Segments kamen als Nullen zurueck). Jetzt
           landet sein Zugriff in seg_np und wartet dort auf klock. */
        d->access &= (unsigned char)~0x80;
        for (j = 0, s = (unsigned)sl; j < k; j++, s = SWN(s) - 1) {
            len = units * MEM_UNIT - j * 4096U;
            if (len > 4096 || len == 0)
                len = 4096;
            scratch_map(((unsigned long)st << 8) + ((unsigned long)j << 12), len - 1);
            far_copy(sw_buf, 0, SCRATCH, 0, len);
            if (sw_slot(s, 1)) {
                d->access |= 0x80;
                sw_run_free((unsigned)sl);
                return 0;
            }
        }
        d->base_lo = (unsigned)sl;
        d->base_hi = SW_MARK;
        mem_free(st, units);
        if (i == 1) {
            task[t].img_unit = 0;
            image_units -= units;
        } else
            alloc_units -= units;
        return 1;
    }
    return 0;
}

/* #NP/#SS fuer (t, idx) aus Code mit Selektor cs: ausgelagert? ->
   zurueckholen, 1. Kein Speicher: hat das Programm einen Ausnahme-Handler
   (die GUI), bekommt er die Ausnahme (0) und beendet nur das eine
   Win16-Programm */
static int seg_np(int t, unsigned idx, unsigned cs)
{
    struct desc __far *d;
    unsigned units, k, j, len, s, u;

    if (idx == 0 || idx >= LDTN(t) || !sw_sel)
        return 0;
    d = LDT(t, idx);
    if ((d->access & 0x98) != 0x10)     /* nur fehlende Datensegmente     */
        return 0;
    klock_enter();                      /* laeuft gerade seg_out darauf,  */
    if (!sw_out(d)) {                   /* ist es danach fertig           */
        klock_leave();
        return (d->access & 0x80) != 0; /* Schreibfehler: wieder da       */
    }
    units = seg_ucnt(t, idx);
    k = sw_k(units);
    u = kf_mem_get_cur(units, 1);       /* eigene Segmente duerfen weichen */
    if (!u) {
        if ((cs & 3) && ne_xcpt[t][1]) {
            klock_leave();
            return 0;
        }
        tmsg(t, "\n", task[t].name, ": ");
        tmsg(t, "Ausgelagertes Segment: kein Speicher", "", "\nProgramm abgebrochen.\n");
        RCAB(t) = 0x1FF;
        task_end(t);
        schedule_next();                /* kehrt nicht zurueck           */
    }
    for (j = 0, s = d->base_lo; j < k; j++, s = SWN(s) - 1) {
        len = units * MEM_UNIT - j * 4096U;
        if (len > 4096 || len == 0)
            len = 4096;
        if (sw_slot(s, 0))
            panic("Auslagerungsdatei nicht lesbar.");
        scratch_map(((unsigned long)u << 8) + ((unsigned long)j << 12), len - 1);
        far_copy(SCRATCH, 0, sw_buf, 0, len);
    }
    sw_run_free(d->base_lo);
    d->base_lo = (unsigned short)((unsigned long)u << 8);
    d->base_hi = (unsigned char)(u >> 8);
    d->access |= 0x81;
    if (idx == 1) {
        task[t].img_unit = u;
        image_units += units;
    } else
        alloc_units += units;
    klock_leave();
    return 1;
}

/* Ring-3-Dateisystem (ufs.c): der Dienst t soll gleich einen Auftrag
   bearbeiten, waehrend der Auftraggeber die Kernelsperre behaelt. Seine
   ausgelagerten Segmente jetzt holen - seg_np wartete sonst auf die Sperre,
   beide standen bis zum Ende der Frist (30 s). 16 Eintraege reichen */
void __far kf_ufs_in(int t)
{
    unsigned short w[8];
    unsigned i;
    if (!sw_sel)
        return;
    win_save(w);
    sw_pin = t;
    for (i = 1; i < 16 && i < LDTN(t); i++)
        if (sw_out(LDT(t, i)))
            seg_np(t, i, 0);
    sw_pin = -1;
    win_restore(w);
}

/* DosAllocSeg/DosFreeSeg eines solchen Dienstes: ohne die Sperre, dafuer
   nur aus freiem Speicher (ohne Auslagern) */
static unsigned seg_srv(unsigned fn, unsigned a)
{
    unsigned short w[8];
    unsigned u;
    if (fn == FAPI_FREESEG)
        return seg_free(current, a);
    if ((u = mem_alloc(256)) == 0)
        return FAPI_ERROR;
    mem_free(u, 256);
    win_save(w);
    u = seg_alloc(current, a);
    win_restore(w);
    return u;
}

/* DosFreeSeg/Programmende: ausgelagertes Segment -> Plaetze frei, 1 */
static int seg_drop_sw(int t, unsigned idx)
{
    struct desc __far *d = LDT(t, idx);
    if (!sw_sel || !sw_out(d))
        return 0;
    sw_run_free(d->base_lo);
    d->access = 0;
    return 1;
}

/* Start: SWAPPATH=[X:]\Verzeichnis [KB] (Vorgabe 2 x RAM, 1-8 MB) */
/* \AUTOCHK.LST des Startlaufwerks nennt eine Pruefung (CHKDSK /F konnte
   nicht sperren): dann bleiben Auslagerungsdatei und LOOP= in diesem Start
   zu, sonst halten sie das Laufwerk wieder offen (aus main) */
static int chk_pending(void)
{
    static char p[16], b[256];
    int k = of_alloc(), r = 0;
    unsigned n, i;
    if (k < 0)
        return 0;
    files[k].owner = -1;
    scopy(p, "\\AUTOCHK.LST", sizeof(p));
    if (ifs_open(sys_drive, p, &files[k].f) == 0) {
        n = (unsigned)ifs_read(&files[k].f, 0, KDATA, (unsigned)b, 255);
        ifs_close(&files[k].f);
        if (n > 255)
            n = 0;
        for (i = 0; i + 1 < n; i++)
            if (b[i + 1] == ':')
                r = 1;
    }
    files[k].refs = 0;
    return r;
}

void __far swap_auto(char *sp);          /* blkmnt.c: bis 8 MB RAM     */
static void swap_boot(const char *spec)
{
    static char p[IFS_PATHLEN], msg[80];
    unsigned i = 0, j = 0, kb = 0, slots;
    int d = sys_drive, n, k;
    struct ifs_file __far *f;

    while (spec[i] == ' ')
        i++;
    if (spec[i] && spec[i + 1] == ':') {
        d = up(spec[i]) - 'A';
        i += 2;
    }
    if (spec[i] != '\\')
        p[j++] = '\\';
    while (spec[i] && spec[i] != ' ' && j < IFS_PATHLEN - 14)
        p[j++] = up(spec[i++]);
    while (spec[i] == ' ')
        i++;
    for (; spec[i] >= '0' && spec[i] <= '9'; i++)      /* bis 8192      */
        kb = kb < 6553 ? kb * 10 + (spec[i] - '0') : 0xFFFF;
    if (!kb)
        kb = mem_free_kb() * 2;
    if (kb < 1024)
        kb = 1024;
    if (kb > 8192)
        kb = 8192;
    if (j > 0 && p[j - 1] == '\\')
        j--;
    if (d < 2 || d >= NDRIVE || !vol[d].used ||
        (vol[d].drv != &fat_driver && !(vol[d].drv == &mod_driver && vol[d].start)) ||
        IS_FLOPPY(vol[d].blk) || blk[vol[d].blk].rem)
        goto bad;
    if (j) {
        p[j] = 0;
        if (!ifs_isdir(d, p) && !ifs_mkdir(d, p))
            ifs_setinfo(d, p, 1, 0x06, 0, 0);   /* neu: wie die Datei   */
    }
    scopy(p + j, "\\SWAPPER.DAT", sizeof(p) - j);
    if ((k = of_alloc()) < 0)
        goto bad;
    files[k].owner = -1;
    f = &files[k].f;
    if (ifs_open(d, p, f) && ifs_create(d, p, f)) {
        files[k].refs = 0;
        goto bad;
    }
    f->flags |= IFS_F_WRITE;
    far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)p, IFS_PATHLEN);
    if (f->size != (unsigned long)kb << 10) {
        if (ifs_setsize(f, (unsigned long)kb << 10)) {
            ifs_setsize(f, 0);          /* halb angelegt belegte sie den */
            ifs_close(f);               /* ganzen freien Platz           */
            files[k].refs = 0;
            ifs_remove(d, p);
            goto bad;
        }
        ifs_close(f);
        ifs_setinfo(d, p, 1, 0x06, 0, 0);   /* versteckt + System    */
        if (ifs_open(d, p, f))
            goto bad;
        f->flags |= IFS_F_WRITE;
    }
    blk_flush();                        /* nichts Geaendertes im Cache   */
    n = ifs_bmap(f, 0, 0, 0);
    slots = kb >> 2;
    if (n <= 0 || n > 4000)
        goto bad;
    if (!(sw_buf = kseg_dma(4096, &sw_bphys)) ||
        !(sw_sel = kseg_alloc((unsigned long)n * 8 + slots * 2))) {
        sw_sel = 0;
        goto bad;
    }
    sw_dev = vol[d].blk;
    sw_n = (unsigned)n;
    sw_slots = slots;
    sw_bm = n * 8;
    ifs_bmap(f, sw_sel, 0, n);
    scopy(msg, "\xFE Auslagerungsdatei ", sizeof(msg));
    for (i = 0; msg[i]; i++)
        ;
    msg[i++] = (char)('A' + d);
    msg[i++] = ':';
    msg[i] = 0;
    vio_kputs(boot_session, msg);
    vio_kputs(boot_session, p);
    vio_kputs(boot_session, "\n");
    return;
bad:
    vio_kputs(boot_session, "\xFE Keine Auslagerungsdatei (Laufwerk, Platz?)\n");
}

/* Speicher fuer Programme: erst mem_alloc (gibt Cache ab), dann
   Segmente zusammenschieben, dann Code verwerfen */
/* seg_compact/seg_out legen SCRATCH/SCRATCH2 um - der Aufrufer (z. B.
   load_image: EXE im Zwischenpuffer hinter SCRATCH) findet sie danach wie
   vorher (wie main swap.c, win_save) */
/* Darf neuer Speicher (n Einheiten) vergeben werden, ohne die Reserve zum
   Zurueckholen anzutasten? Sonst erst geladenen Win16-Code verwerfen */
static int mem_room(unsigned n)
{
    if (sw_inres || !sw_sel)
        return 1;
    while (kf_mem_avail_kb() + ((sw_slots - sw_used) << 2) < (n >> 2) + SW_RES * 4)
        if (!disc_drop(n))
            return 0;
    return 1;
}

static unsigned mem_get(unsigned n)
{
    unsigned u, at = n >> 2;
    unsigned short w[8];
    if (!mem_room(n))
        return 0;
    if ((u = mem_alloc(n)) != 0)
        return u;
    win_save(w);
    /* seg_compact geht durch die ganze Speicherkarte und alle LDTs: erst,
       wenn genug frei ist, und nach einem Fehlschlag erst wieder, wenn n
       Einheiten dazugekommen sind. Vorher lief es nach jedem ausgelagerten
       Segment; Word lud auf dem SCAT mit 4 MB 13 Minuten (28.12.2026).
       Auf Vorrat auslagern (64 KB ueber n) brachte nichts */
    while (!(u = mem_alloc(n))) {
        if (abs_drop(n))
            continue;
        if (mem_free_kb() >= at) {
            if (seg_compact(n))
                continue;
            at = mem_free_kb() + (n >> 2) + 1;
        }
        if (!code_drop() && !seg_out() && !seg_compact(n) && !seg_slide(n))
            break;
    }
    win_restore(w);
    return u;
}

/* Code von t aus der EXE neu laden (oder von einem Teilhaber); 0 = ok */
static int code_load(int t)
{
    static struct ifs_file f;
    static struct fx_header h;
    static char p[IFS_PATHLEN];
    unsigned char __far *e = CSE(t);
    unsigned i, n = task[t].code_cnt, fx, op = 0;
    unsigned u;
    int k, r = -1;

    for (k = 0; k < NTASK; k++)         /* anderer Task hat ihn schon    */
        if (k != t && task[k].state != T_FREE && task[k].code_unit &&
            task[k].code_key == task[t].code_key && task[k].code_fsize == task[t].code_fsize) {
            u = task[k].code_unit;
            goto share;
        }
    for (i = 0; i < IFS_PATHLEN - 1 && e[3 + i]; i++)
        p[i] = (char)e[3 + i];
    p[i] = 0;
    sw_inres = 1;
    u = mem_get(n);
    sw_inres = 0;
    if (!u)
        return -1;
    if (ifs_open(e[0], p, &f) || (op = 1, f.size != task[t].code_fsize) ||
        ifs_read(&f, 0x3C, KDATA, (unsigned)&fx, 2) != 2 ||
        ifs_read(&f, fx, KDATA, (unsigned)&h, sizeof(h)) != (int)sizeof(h))
        goto out;
    scratch_map((unsigned long)u << 8, n * MEM_UNIT - 1);
    if (h.code_size == 0 || UNITS(h.code_size) != n ||
        ifs_read(&f, h.image_off, SCRATCH, 0, h.code_size) != (int)h.code_size)
        goto out;
    if (code_sum(SCRATCH, 0, h.code_size) != (e[1] | ((unsigned)e[2] << 8)))
        goto out;
    r = 0;
out:
    if (op)
        ifs_close(&f);
    if (r) {
        mem_free(u, n);
        return r;
    }
    image_units += n;
    code_loads++;
share:
    for (k = 0; k < NTASK; k++)
        if (task[k].state != T_FREE && task[k].code_gone &&
            task[k].code_key == task[t].code_key && task[k].code_fsize == task[t].code_fsize) {
            task[k].code_unit = u;
            task[k].code_gone = 0;
            LDT(k, 0)->base_lo = (unsigned short)((unsigned long)u << 8);
            LDT(k, 0)->base_hi = (unsigned char)(u >> 8);
            LDT(k, 0)->access |= 0x80;
        }
    return 0;
}

/* #NP (start.asm exc11) mit Fehlercode err: verworfener Code des
   laufenden Tasks? -> 1 nachgeladen (Befehl wiederholen), 0 nicht
   zustaendig (dann wie jede Ausnahme) */
static unsigned np_do(unsigned err, unsigned cs)
{
    int t = current, r;
    if (t >= 0 && (err & 4) && (err >> 3) && seg_np(t, err >> 3, cs))
        return 1;                       /* ausgelagertes Datensegment    */
    if (t < 0 || !task[t].code_gone || (err & 0xFFFC) != 4 || !cs_sel)
        return 0;
    klock_enter();
    r = task[t].code_gone ? code_load(t) : 0;   /* vielleicht schon da   */
    if (r) {
        tmsg(t, "\n", task[t].name, ": ");
        tmsg(t, "Programmcode nicht nachladbar (EXE ge\x84ndert oder fehlt, "
                "kein Speicher)", "", "\nProgramm abgebrochen.\n");
        RCAB(t) = 0x1FF;
        task_end(t);                    /* haelt die Sperre noch         */
        schedule_next();                /* kehrt nicht zurueck           */
    }
    klock_leave();
    return 1;
}

/* Der Fehler kann mitten in einer Kernelkopie kommen (far_copy: ES =
   SCRATCH steht schon, dann erst laedt DS den fehlenden Puffer des
   Programms). seg_np legt SCRATCH um, und exc11 laedt ES beim Ruecksprung
   neu - die Kopie ginge an fremden Speicher. Darum die Fenster erhalten
   (Merkliste (134), wie main 54e0675e) */
unsigned code_np(unsigned err, unsigned cs)
{
    unsigned short w[8];
    unsigned r;
    win_save(w);
    r = np_do(err, cs);
    win_restore(w);
    return r;
}

/* Datei ganz in einen Zwischenpuffer (*bu, *bn) lesen -> 0, EXEC_ERR_* */
static int img_read(struct ifs_file *f, unsigned *bu, unsigned *bn)
{
    unsigned tu;
    unsigned tn;

    if (f->size < 64 || f->size > 0xFF00UL)
        return EXEC_ERR_FORMAT;

    tn = UNITS(f->size);                         /* Zwischenpuffer       */
    tu = mem_get(tn);
    if (tu == 0)
        return EXEC_ERR_NOMEM;
    scratch_map((unsigned long)tu << 8, tn * MEM_UNIT - 1);
    if (ifs_read(f, 0, SCRATCH, 0, (unsigned)f->size) != (int)f->size) {
        mem_free(tu, tn);
        return EXEC_ERR_NOTFOUND;
    }
    *bu = tu;
    *bn = tn;
    return 0;
}

static int load_image(int drive, const char *path, struct fx_header *h,
                      unsigned *unit, unsigned *cnt, unsigned long *segsize)
{
    struct ifs_file f;
    unsigned long base, seg;
    unsigned tu, tn, u, n, fx, csz;
    int err = 0, k;

    if (ifs_open(drive, path, &f))
        return EXEC_ERR_NOTFOUND;
    err = img_read(&f, &tu, &tn);
    ifs_close(&f);                      /* Netzlaufwerk: Handle am Server; */
    if (err)                            /* nicht spaeter (kann schlafen)  */
        return err;
    scratch_map((unsigned long)tu << 8, tn * MEM_UNIT - 1);
    fx = rd16(SCRATCH, 0x3C);
    if (rd16(SCRATCH, 0) != 0x5A4D || fx > (unsigned)f.size - sizeof(*h)) {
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
        (unsigned long)h->image_off + h->image_size > f.size ||
        seg > 0x10000UL || h->image_size == 0 || csz > h->image_size ||
        (csz & 15) || h->entry > (csz ? csz : h->image_size) ||
        (h->version == FX_VERSION2 && csz == 0))
        err = EXEC_ERR_FORMAT;
    if (err) {
        mem_free(tu, tn);
        return err;
    }

    ld_cu = ld_cn = ld_shared = 0;
    if (csz)                            /* fuer das Nachladen (5.4)      */
        ld_sum = code_sum(SCRATCH, h->image_off, csz);
    if (csz && !(h->flags & FX_FLAG_DRIVER)) {  /* V2: Code teilen     */
        ld_key = path_key(drive, path) + ld_sum;    /* ersetzte Datei
                       gleicher Groesse ist nicht mehr dasselbe Programm */
        ld_fsize = f.size;
        for (k = 0; k < NTASK; k++)
            if (task[k].state != T_FREE && task[k].code_unit &&
                task[k].code_key == ld_key && task[k].code_fsize == ld_fsize) {
                ld_cu = task[k].code_unit;
                ld_cn = task[k].code_cnt;
                ld_shared = 1;
                break;
            }
    }
    if (csz) {                          /* V2: Code laden                */
        if (!ld_shared) {
            ld_cn = UNITS(csz);
            code_pin = 0;
            ld_cu = mem_get(ld_cn);
            if (ld_cu == 0) {
                mem_free(tu, tn);
                return EXEC_ERR_NOMEM;
            }
            scratch2_map((unsigned long)ld_cu << 8, ld_cn * MEM_UNIT - 1);
            far_copy(SCRATCH2, 0, SCRATCH, h->image_off, csz);
        }
    }
    n = UNITS(seg);
    code_pin = ld_cu;                   /* geteilten Code nicht verwerfen */
    u = mem_get(n);
    code_pin = 0;
    if (u == 0) {
        if (csz && !ld_shared)
            mem_free(ld_cu, ld_cn);
        mem_free(tu, tn);
        return EXEC_ERR_NOMEM;
    }
    base = (unsigned long)u << 8;
    /* Fenster ueber alle belegten Einheiten, nicht nur bis seg - 1:
       zero_seg schreibt ganze Einheiten, ein echter 286 prueft die Grenze */
    scratch2_map(base, n * MEM_UNIT - 1);
    zero_seg(SCRATCH2, n * (MEM_UNIT / 2));     /* BSS und Stack = 0    */
    if (h->flags & FX_FLAG_GAP) {       /* Treiber: BSS-Luecke bei entry */
        far_copy(SCRATCH2, 0, SCRATCH, h->image_off, h->entry);
        far_copy(SCRATCH2, h->entry + h->bss_size, SCRATCH, h->image_off + h->entry,
                 h->image_size - h->entry);
    } else
        far_copy(SCRATCH2, 0, SCRATCH, h->image_off + csz, h->image_size - csz);
    mem_free(tu, tn);
    if (csz && (h->flags & FX_FLAG_DRIVER))     /* FX 2: Kopf "DRV1" im Code */
        scratch2_map((unsigned long)ld_cu << 8, ld_cn * MEM_UNIT - 1);
    *unit = u;
    *cnt = n;
    *segsize = seg;
    return 0;
}

/* Programm in Task t laden. 0 = ok, sonst EXEC_ERR_* */
static int load_program(int t, int drive, const char *path)
{
    struct fx_header h;
    struct tss286 *ts;
    unsigned short *w;
    unsigned long base, seg;
    unsigned u, n;
    int err;
    struct ne_start st;

    err = load_image(drive, path, &h, &u, &n, &seg);
    if (err == EXEC_ERR_FORMAT) {               /* NE (Windows/OS/2)?    */
        if ((err = ne_load(t, drive, path, &st)) != 0)
            return err;
        task[t].lfn = st.lfn;
        task[t].img_unit = task[t].code_unit = 0;
        task[t].code_gone = 0;
        goto tss;
    }
    if (err)
        return err;
    if (h.flags & FX_FLAG_DRIVER) {
        mem_free(u, n);
        if (ld_cu && !ld_shared)
            mem_free(ld_cu, ld_cn);
        return EXEC_ERR_FORMAT;                 /* Treiber, kein Programm */
    }
    base = (unsigned long)u << 8;
    task[t].lfn = (h.flags & FX_FLAG_LONGNAMES) != 0;
    task[t].img_unit = u;
    task[t].img_cnt  = n;
    image_units     += n;
    task[t].code_unit = ld_cu;
    task[t].code_cnt  = ld_cn;
    task[t].code_key  = ld_key;
    task[t].code_fsize = ld_fsize;
    if (ld_cu && !ld_shared)
        image_units += ld_cn;
    for (n = 0; n < LDTN(t); n++)
        LDT(t, n)->access = 0;
    ldt_lo[t] = 0;
    task[t].code_gone = 0;
    if (ld_cu) {                                /* V2: eigenes Codesegment */
        put_desc(LDT(t, 0), (unsigned long)ld_cu << 8, h.code_size - 1, ACC_UCODE);
        LDT(t, 0)->access |= 1;                  /* zweite Chance beim Start */
        code_note(t, drive, path, ld_sum);
    }
    else
        put_desc(LDT(t, 0), base, h.image_size - 1, ACC_UCODE);
    put_desc(LDT(t, 1), base, (unsigned)(seg - 1), ACC_UDATA);
    st.cs = UCODE;
    st.ip = h.entry;
    st.ss = st.ds = UDATA;
    st.sp = (unsigned short)seg;        /* 64 KB -> 0, Stack wickelt korrekt */
tss:
    ts = &tss[t];
    for (w = (unsigned short *)ts; w < (unsigned short *)(ts + 1); w++)
        *w = 0;
    ts->ss0   = KDATA;
    ts->sp0   = (unsigned short)&kstack[t][KSTACK];
    ts->cs    = st.cs;
    ts->ip    = st.ip;
    ts->ss    = st.ss;
    ts->sp    = st.sp;
    ts->ds    = ts->es = st.ds;
    ts->ldt   = LDT_SEL(t);
    ts->flags = 0x0202;         /* IF=1, IOPL=0: kein I/O in Ring 3     */
    return 0;
}

/* Befehlszeile "PFAD\PROG ARGS" -> Pfad (mit .EXE, falls ohne Endung),
   Anzeigename und Argumente */
static int split_cmd(const char *cmd, char *path, char *name, char *args)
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
    scopy(args, cmd, FAPI_ARGLEN);
    return 0;
}

/* ---- Codepages (CODEPAGE=, CHCP) ----------------------------------------
   Wie OS/2: CODEPAGE=850,437 bereitet bis zu NCP Codepages vor, die erste
   gilt ab dem Start. Je Sitzung (cp_ses, Index + 1, 0 = 437, wie main
   6.6): FAPI_CODEPAGE (CHCP) schaltet die Sitzung des Aufrufers um, neue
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
unsigned char cp_ses[NTASK];            /* je Sitzung: Index + 1, 0 = 437    */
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
void cp_hw(unsigned i)
{
    cp_hwi = (unsigned char)i;
    cp_ktab = i ? MK_FP(cp_sel, (i - 1) * CP_SZ + CP_UNI) : 0;
    cp_fontlin = i ? ((unsigned long)gdt[cp_sel >> 3].base_hi << 16 |
                      gdt[cp_sel >> 3].base_lo) + (i - 1) * CP_SZ : 0;
    kbd_derive();                       /* Tasten liefern die neue Codepage */
}

/* Codepage der Sitzung s setzen; steht sie vorn, gleich auf die Karte */
static int cp_set(int s, unsigned cp)
{
    unsigned i = cp_idx(cp);
    if (i == 0xFF || s < 0 || s >= NTASK)
        return -1;
    cp_ses[s] = (unsigned char)i;
    if (s == vio_front() && i != cp_hwi) {  /* (im Fenster: VW_FONT)   */
        cp_hw(i);
        vio_refont();
    }
    return 0;
}

/* nach CONFIG.SYS (Startlaufwerk eingehaengt): Zeichensaetze laden */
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
            vio_kputs(s, "\xFE fehlt: ");     /* (DGROUP ist knapp)   */
            vio_kputs(s, nm);
            vio_kputs(s, "\n");
            cp_list[i] = 0;
        }
    }
    if (cp_list[0] && (i = cp_idx(cp_list[0])) != 0xFF) {
        cp_defi = (unsigned char)i;     /* gilt fuer alle Sitzungen, die */
        for (c = 0; c < NTASK; c++)     /* es schon gibt                 */
            cp_ses[c] = (unsigned char)i;
        cp_hw(i);
        vio_refont();
    }
}

unsigned __far of_dup(int k);              /* shrseg.c */
void __far of_sync(int k);
int __far kf_of_alloc(void);
/* ---- Umgebung ----------------------------------------------------------
   Je Task FAPI_ENVSIZE Bytes "NAME=WERT\0...\0\0" in einem gemeinsamen
   Kernelsegment, dahinter die Systemumgebung (t < 0): COMSPEC und SET= aus
   CONFIG.SYS. Ein neues Programm erbt die Umgebung seines Aufrufers. */
static unsigned env_sel;

static unsigned env_off(int t)
{
    return (t < 0 ? NTASK : t) * FAPI_ENVSIZE;
}

/* Laenge des belegten Teils (ohne die abschliessende Null) */
static unsigned env_used(int t)
{
    char __far *e = MK_FP(env_sel, env_off(t));
    unsigned n = 0;
    while (e[n] && n < FAPI_ENVSIZE - 1)
        while (e[n++] && n < FAPI_ENVSIZE - 1)
            ;
    return n;
}

/* Eintrag zu name (Laenge nl, Grossbuchstaben) suchen -> Offset im Block */
static int env_find(int t, const char *name, unsigned nl)
{
    char __far *e = MK_FP(env_sel, env_off(t));
    unsigned i = 0, k;
    while (e[i]) {
        for (k = 0; k < nl && e[i + k] == name[k]; k++)
            ;
        if (k == nl && e[i + k] == '=')
            return (int)i;
        while (e[i++])
            ;
    }
    return -1;
}

/* "NAME=WERT" setzen; leerer Wert loescht. 0 = ok, -1 Format, -2 voll */
static int env_set(int t, const char *entry);
int __far kf_env_set(const char *e) { return env_set(-1, e); }   /* k2misc.c */
static int env_set(int t, const char *entry)
{
    static char name[64];
    char __far *e = MK_FP(env_sel, env_off(t));
    unsigned nl, used, len, i;
    int at;

    for (nl = 0; entry[nl] && entry[nl] != '=' && nl < sizeof(name) - 1; nl++)
        name[nl] = up(entry[nl]);
    while (nl > 0 && name[nl - 1] == ' ')
        nl--;
    if (nl == 0 || entry[nl] != '=' && entry[nl] != ' ')
        return -1;
    while (*entry && *entry != '=')
        entry++;
    if (!*entry)
        return -1;
    entry++;
    at = env_find(t, name, nl);
    used = env_used(t);
    if (at >= 0) {                      /* alten Eintrag entfernen       */
        for (len = 0; e[at + len]; len++)
            ;
        len++;
        for (i = (unsigned)at; i + len <= used; i++)
            e[i] = e[i + len];
        used -= len;
        e[used] = 0;
    }
    for (len = 0; entry[len]; len++)
        ;
    if (len == 0)
        return 0;                       /* nur loeschen                  */
    if (used + nl + 1 + len + 2 > FAPI_ENVSIZE)
        return -2;
    for (i = 0; i < nl; i++)
        e[used++] = name[i];
    e[used++] = '=';
    for (i = 0; i < len; i++)
        e[used++] = entry[i];
    e[used++] = 0;
    e[used] = 0;
    return 0;
}

/* neuen Task anlegen und laden. Laufwerk und Verzeichnis erbt er von
   'from' (oder A:\ bei from < 0). -> Tasknummer oder -(EXEC_ERR_*)    */
static void of_ref(int k);
static void of_release(int k);
static int of_alloc(void);
static unsigned char exec_nocon;        /* naechster task_create: DETACH  */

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

static int task_create(const char *cmd, int session, int parent, int from)
{
    static char path[IFS_PATHLEN], canon[IFS_PATHLEN], targs[FAPI_ARGLEN];
    int t, err, d, i;

    for (t = 0; t < NTASK; t++)
        if (task[t].state == T_FREE)
            break;
    if (t == NTASK)
        return -EXEC_ERR_NOSLOT;
    if (split_cmd(cmd, path, task[t].name, targs) ||
        resolve(from, path, &d, canon))
        return -EXEC_ERR_NOTFOUND;
    err = load_program(t, d, canon);
    if (err)
        return -err;
    task[t].drive = from >= 0 ? task[from].drive : (unsigned char)sys_drive;
    far_copy(subst_sel, TX(t, TX_ARGS), KDATA, (unsigned)targs, FAPI_ARGLEN);
    far_copy(env_sel, env_off(t), env_sel, env_off(from), FAPI_ENVSIZE);
    if (!task[t].img_unit) {                    /* NE: AX/BX Umgebung wie */
        unsigned bx = 0;                        /* OS/2 1.x (neload.c)    */
        tss[t].ax = ne_env(t, d, canon, MK_FP(env_sel, env_off(t)), targs, &bx);
        tss[t].bx = bx;
    }
    if (from >= 0) {
        fscopy(CWD(t), CWD(from), IFS_PATHLEN);
        if (subst_sel)
            far_copy(subst_sel, DCWD_OFF + (unsigned)t * NDCWD * DCWD_SZ, subst_sel,
                     DCWD_OFF + (unsigned)from * NDCWD * DCWD_SZ, NDCWD * DCWD_SZ);
    } else {
        CWD(t)[0] = 0;
        dcwd_clear(t);
    }
    task[t].session = session;
    task[t].parent  = parent;
    task[t].wake    = 0;
    task[t].sig_tramp = task[t].sig_mask = 0;
    task[t].sig_pending = task[t].in_sig = 0;
    task[t].bg = 0;
    task[t].prty = from >= 0 ? task[from].prty : (unsigned char)(PRTYC_REGULAR << 5);
    RCAB(t) = 0;
    CRCAB(t) = 0;
    task[t].cpu = 0;
    task[t].born = get_ticks();
    task[t].hold = 0;
    task[t].want_lock = 0;
    for (i = 0; i < 3; i++) {                   /* Standard-Handles erben */
        task[t].std[i] = from >= 0 && !(task[from].nocon && task[from].session != session) ?
                         task[from].std[i] : CONS;  /* neue Sitzung eines los- */
        of_ref(task[t].std[i]);                 /* geloesten Aufrufers     */
    }                                           /* (CONHOST): Konsole      */
    task[t].nocon = exec_nocon ||               /* DETACH, auch die Kinder */
        (from >= 0 && task[from].nocon && task[from].session == session);
    exec_nocon = 0;
    if (task[t].nocon)
        nocon_std(t);
    task[t].state   = T_READY;
    return t;
}

/* ---- Task-Ende --------------------------------------------------------- */
static void task_end(int t)
{
    unsigned idx;
    int p = task[t].parent, s = task[t].session, i;

    fpu_task_end(t);
    if (t == rb_task)
        rb_free();
    aud_task_end(t);
    ufs_task_end(t);
    sem_task_end(t);                        /* Semaphoren freigeben (5.6) */
    ipc7_end(t);                            /* Zeitgeber, Warteschlangen  */
    cw_end(t, task[t].bg == 2 ? p : -1, RCAB(t));   /* FAPI_CWAIT (ipc7.c) */
    np_task_end(t);                         /* Named Pipes               */
    for (idx = LDT_FIRST_FREE; idx < LDTN(t); idx++)
        if (LDT(t, idx)->access != 0)
            seg_free(t, USEL(idx));
    seg_drop_sw(t, 1);                          /* ausgelagert (5.4)     */
    if (task[t].nemods)
        ne_task_end(t);                         /* DLLs (NE-Lader, 5.6)  */
    ne_hreset(t);
    if (task[t].img_unit) {
        mem_free(task[t].img_unit, task[t].img_cnt);
        image_units -= task[t].img_cnt;
        task[t].img_unit = 0;
    }
    if (task[t].code_unit) {                /* Code: nur der letzte gibt frei */
        for (i = 0; i < NTASK; i++)
            if (i != t && task[i].code_unit == task[t].code_unit)
                break;                      /* auch wer noch laedt (T_FREE) */
        if (i == NTASK) {
            mem_free(task[t].code_unit, task[t].code_cnt);
            image_units -= task[t].code_cnt;
        }
        task[t].code_unit = 0;
    }
    for (i = 0; i < (int)NFILE; i++)       /* eigene Handles schliessen */
        if (files[i].refs && files[i].owner == t) {
            files[i].owner = -1;
            of_release(i);                  /* Datei: Groesse ins Verzeichnis */
        }
    for (i = 0; i < 3; i++) {               /* Standard-Handles freigeben */
        of_release(task[t].std[i]);
        task[t].std[i] = CONS;
    }
    for (i = 0; i < NTASK; i++)
        if (task[i].state != T_FREE && task[i].parent == t)
            task[i].parent = -1;
    task[t].state = T_FREE;
    vio_task_end(s, t);                     /* Vollbild zuruecknehmen   */
    kf_ldt_small(t);

    if (p >= 0)
        CRCAB(p) = RCAB(t);      /* fuer ERRORLEVEL          */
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

/* ---- 287 je Task ----------------------------------------------------------
   Wie OS/2 1.x: der Zustand wird erst getauscht, wenn ein anderer Task
   wirklich einen 287-Befehl ausfuehrt. Der 286 setzt bei jedem
   Hardware-Taskwechsel MSW.TS, der naechste 287-Befehl loest #NM aus
   (start.asm exc7, mit MP auch WAIT). fpu_owner: wessen Zustand gerade
   im 287 steht. */
                                        /* TX_FPU: FNSAVE im 16-Bit-Format
                                           (94), der Emulator braucht 96 */
static int fpu_owner = -1;
static unsigned char fpu_used;          /* Bit t: Task t hat einen Zustand */

/* x87-Emulator (aus main 6.6, EMU387.SYS, DH_FPUEMU, Merkliste (78)):
   ohne 287 steht MSW.EM, jeder ESC-Befehl kommt als #NM; exc7 ruft dann
   fpu_emu mit dem Registerrahmen (struct emu_regs, 286-Form). Der
   Zustand je Task liegt in TX_FPU wie beim 287, der Treiber haelt den
   des letzten Tasks bei sich. Keine DOS-Boxen im V86 auf dem 286. */
static int drv_of(unsigned dsel);
static unsigned dev_ioctl(unsigned usel, unsigned p);
static unsigned short emu_ent, emu_drv; /* Einsprung, Treiber + 1        */

static void emu_msw(void)               /* EM an, MP aus (auch nach Box) */
{
    __asm {
        smsw ax
        and al, 0F5h
        or al, 4
        lmsw ax
    }
}

static unsigned emu_reg(unsigned dsel, unsigned ent, unsigned fl)
{
    int d = drv_of(dsel);
    if (d < 0 || emu_ent)
        return 2;
    if (fpu_ok) {                       /* mit 287 nur auf Wunsch (/F)    */
        if (!(fl & EMU_FORCE))
            return 1;
        if (fpu_owner >= 0)
            fpu_reset();
        fpu_owner = -1;
        fpu_used = 0;
        fpu_ok = 0;
    }
    emu_msw();
    emu_drv = (unsigned short)(d + 1);
    emu_ent = ent;
    return 0;
}

extern void drv_call(unsigned code_sel, unsigned data_sel, unsigned entry,
                     unsigned req_off);
int fpu_emu(unsigned short *fr)         /* aus exc7: es ds PUSHA ip cs ... */
{
    struct emu_req q;
    int t = current;
    if (!(fr[11] & 3))
        return 1;                       /* Kernel: nie                    */
    q.flags = 0;
    if (!(fpu_used & (1u << t))) {
        fpu_used |= 1u << t;
        q.flags = EMR_NEW;
    }
    q.task = t;
    q.status = 1;
    q.regs_off = (unsigned)fr;
    q.regs_sel = KDATA;
    q.st_off = TX(t, TX_FPU);
    q.st_sel = subst_sel;
    q.vsel = 0;
    drv_call(DRVC_SEL(emu_drv - 1), DRVD_SEL(emu_drv - 1), emu_ent, (unsigned)&q);
    return q.status;
}

int fpu_nm(void)                        /* aus exc7, TS ist schon geloescht */
{
    if (!fpu_ok || current < 0)         /* kein 287: Emulator (2) oder   */
        return emu_ent && current >= 0 ? 2 : 1; /* Programm abbrechen (1) */
    if (fpu_owner == current)
        return 0;
    if (fpu_owner >= 0)
        fpu_save(subst_sel, TX(fpu_owner, TX_FPU));
    if (fpu_used & (1u << current))
        fpu_restore(subst_sel, TX(current, TX_FPU));
    else {
        fpu_reset();                    /* frischer 287 (FNINIT) ...      */
        __asm { clts }                  /* ... TS wieder weg: wir sind es */
        fpu_used |= 1u << current;
    }
    fpu_owner = current;
    return 0;
}

static void fpu_task_end(int t)
{
    fpu_used &= ~(1u << t);
    if (fpu_owner == t) {               /* Rest (auch Fehler) wegwerfen  */
        fpu_owner = -1;
        if (fpu_ok)
            fpu_reset();
    }
}

/* ---- Scheduler (kooperativ) -------------------------------------------- */
static void switch_to(int t)
{
    current = t;
    task_jump(TSS_SEL(t));          /* Hardware-Taskwechsel ueber das TSS */
}

/* Strg+C: aktives Programm der Vordergrund-Sitzung beenden. Der Inhaber
   der ersten Sitzung (die Shell aus PROTSHELL=) ist geschuetzt. */
static unsigned klock_depth;

static int task_create(const char *cmd, int session, int parent, int from);

static int tm_name(const char *n)
{
    const char *m = "TASKMAN.EXE";
    while (*m && (*n == *m || *n == *m + 32))
        n++, m++;
    return !*m && !*n;
}

/* Strg+Umschalt+Esc (aus dem Scheduler, wie do_break): Taskmanager nach vorn -
   laeuft schon einer, dessen Sitzung, sonst X:\DOS\TASKMAN.EXE vom
   Startlaufwerk in einer neuen Sitzung. Laden braucht die Kernelsperre
   (sched ruft nur, wenn sie frei ist). Kooperativ: ein Programm, das ohne
   FAPI-Aufruf rechnet, gibt den Prozessor nie ab - dann hilft auch das
   nicht. */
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
    t = task_create(cmd, ns, -1, -1);
    klock = -1;
    if (t < 0) {
        vio_close(ns);
        return;
    }
    vio_title(ns, task[t].name);
    vio_focus(ns);
}

static void do_break(void)
{
    int s = vio_fg(), t;
    for (t = 0; t < NTASK; t++)
        if ((task[t].state == T_READY || task[t].state == T_BLOCK) &&
            task[t].session == s && !task[t].nocon)     /* losgeloeste (RUN=, */
            break;                          /* DETACH) haben keine Konsole */
    if (t == NTASK)
        return;
    if (klock >= 0) {                           /* Plattenoperation laeuft: */
        kbd_break_req = 1;                      /* spaeter nochmal          */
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
    }
    task_end(t);
    if (current >= 0)
        klock = -1;
}

/* Beginn der laufenden Zeitscheibe. Kooperativ heisst bei AT-DOS: Ein
   Programm gibt die CPU an FAPI-Aufrufen ab. Ist seine Scheibe (SLICE
   Takte) um oder wartet Strg+C/Alt+Esc, kommen beim Ruecksprung aus der
   FAPI die anderen dran - so legt GREP -R ueber eine grosse Platte das
   System nicht lahm. Wer rechnet, ohne die FAPI zu rufen, haelt es weiter
   an (praeemptiv erst ab DOS 6.0). */
#define SLICE 5                         /* 50 ms                         */
unsigned long slice_start;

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
static unsigned klock_depth;
static volatile unsigned char run_flag; /* ProcRun hat jemanden geweckt  */
static volatile unsigned char resched_req;  /* ... beim naechsten FAPI-Ende wechseln */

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
    if (klock_depth == 1)
        loop_sync_all();                /* gepackter Cluster der Loops   */
    if (--klock_depth == 0)
        klock = -1;
}

static void schedule_next(void)
{
    sched(0);
}

/* keep = 1: Sperre behalten (ProcBlock) */
static void sched(int keep)
{
    int n, t, any;
    unsigned long now;
    unsigned f;
    struct task *tk;

    resched_req = 0;
    if (current >= 0 && task[current].state != T_FREE && slice_start)
        task[current].cpu += get_ticks() - slice_start;     /* PS/TOP */
    if (!keep && current >= 0 && klock == current) {
        task[current].want_lock = 1;    /* abgeben, spaeter zurueck      */
        task[current].lock_depth = (unsigned char)klock_depth;
        klock = -1;
    }
    for (;;) {
        run_flag = 0;
        if (kbd_switch_req) {
            unsigned char k = kbd_switch_req;
            kbd_switch_req = 0;
            if (k == 2)
                vio_winfull();          /* Alt+Eingabe (5.7)            */
            else
                vio_next();
        }
        if (kbd_break_req) {
            kbd_break_req = 0;
            do_break();
        }
        if (kbd_tm_req && klock < 0 && current >= 0) {
            kbd_tm_req = 0;             /* Strg+Umschalt+Esc: Taskmanager */
            taskman_key();
        }
        if (reboot_count && klock < 0)  /* nicht mitten in einer Plattenoperation */
            shutdown();
        now = get_ticks();
        fd_tick();                      /* Diskettenmotoren aus          */
        net_poll();                     /* Netz: Nachlauf des Stapels    */
        tmr_poll();                     /* Zeitgeber (ipc7.c, 5.6)       */
        vio_flush();                    /* Programm wartet: Bild zeigen  */
        vio_status();
        any = 0;
        for (n = 1; n <= NTASK; n++) {
            t = (current + n + NTASK) % NTASK;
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
            if (tk->state != T_READY || tk->wake > now)
                continue;
            if (tk->want_lock && klock >= 0 && klock != t)
                continue;               /* wartet auf die Kernelsperre   */
            if (t != current)
                switch_to(t);
            /* hier laeuft der gewaehlte Task weiter */
            tk = &task[current];
            if (tk->want_lock) {
                tk->want_lock = 0;
                klock = current;
                klock_depth = tk->lock_depth ? tk->lock_depth : 1;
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
    sched(1);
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

    for (t = 0; t < NTASK; t++)
        if (task[t].state == T_BLOCK && task[t].block_id == id) {
            task[t].block_rc = 0;
            task[t].state = T_READY;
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
static int bc_short(void);
static int bc_late(void);
static void bc_flush(void);
static void bc_regrow(void);
static void cache_info(struct fapi_cacheinfo __far *ci, unsigned size);
/* will ausser dem laufenden Task jemand rechnen? */
static int others_ready(void)
{
    unsigned long now = get_ticks();
    int t;
    for (t = 0; t < NTASK; t++)
        if (t != current && task[t].state == T_READY && task[t].wake <= now)
            return 1;
    return 0;
}

/* Leerlauf (DosSleep, Warten auf Tasten, Schlange der Oberflaeche leer) */
static void idle_write(void)
{
    if (klock < 0 || klock == current) {
        klock_enter();                  /* Leerlauf: verzoegerte Daten   */
        if (bc_due() &&                 /* schreiben, wenn Frist um;     */
            (bc_late() || !others_ready())) /* nicht, wenn wer rechnet  */
            bc_flush();
        bc_regrow();                    /* abgegebene Stuecke zurueck    */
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
static int user_ok(unsigned sel, unsigned off, unsigned len, int write)
{
    unsigned lim;
    if (write ? !sel_writable(sel) : !sel_readable(sel))
        return 0;
    if (len == 0)
        return 1;
    lim = sel_limit(sel);
    return off <= lim && len - 1 <= lim - off;
}
int __far kf_user_ok(unsigned sel, unsigned off, unsigned len, int write)
{
    return user_ok(sel, off, len, write);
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
                if (task[k].drive == d && CWD(k)[0] && path_in(CWD(k), canon))
                    return 1;
                if (task[k].drive != d && (oc = dcwd(k, d, 0)) != 0 && oc[0] &&
                    path_in(oc, canon))
                    return 1;
            }
    if (dirs && subst_sel)                     /* Ziel von SUBST darunter?  */
        for (k = 0; k < NDRIVE; k++)
            if (subst_drv[k] == d && path_in(MK_FP(subst_sel, k * IFS_PATHLEN), canon))
                return 1;
    if (dirs && join_sel)                   /* Laufwerk darunter (JOIN)? */
        for (k = 0; k < NDRIVE; k++)
            if (join_drv[k] == d &&
                path_in(MK_FP(join_sel, JOIN_OFF + k * IFS_PATHLEN), canon))
                return 1;
    return fat_same(d, canon, 1);       /* Kurzname / langer Name        */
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
    return fat_same(d, canon, 0);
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

static int of_alloc(void)
{
    unsigned k;
    for (k = 1; k < NFILE; k++)
        if (!files[k].refs) {
            files[k].refs = 1;
            files[k].owner = (signed char)current;
            files[k].kind = OF_FILE;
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
    /* letzter Verweis: refs bleibt 1, bis alles zu ist - das Schliessen
       kann im Treiber schlafen; mit refs = 0 vergab of_alloc den Eintrag
       in der Zeit an einen anderen Task, und das Schliessen traf dessen
       Datei (aus 6.3, 23.11.2026) */
    o->owner = -1;
    if (o->kind == OF_FILE)
        ifs_close(&o->f);
    else if (o->kind == OF_COM)
        comi_close(o->f.drive);
    else if (o->kind == OF_DASD && o->f.attr == DASD_DISK) {
        if (o->pipe & DRV_OPEN_LOCK) {  /* ganze Platte: alle Laufwerke  */
            int d;                      /* darauf frei und neu einlesen  */
            blk_flush();
            for (d = 0; d < NDRIVE; d++)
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
    o->refs = 0;
}

static void of_ref(int k)
{
    if (k != CONS)
        files[k].refs++;
}

static const char *drv_name(int d);

/* Geometrie des BIOS fuer Blockgeraet want (0/0 = unbekannt). Zuordnung
   ueber die Groesse: BIOS-Platten in der Reihenfolge der eigenen Platten,
   jeweils die, deren Zylinder x Koepfe x Sektoren am knappsten unter der
   echten Groesse liegt (hoechstens 4 Zylinder; bei 1024 Zylindern hat das
   BIOS gekappt, dann zaehlt nur, dass sie kleiner ist) */
extern unsigned char bios_geo_h[4], bios_geo_s[4];
extern unsigned short bios_geo_c[4];

static void disk_geo(int want, unsigned *h, unsigned *s, unsigned char *gap)
{
    unsigned char used[4];
    unsigned long cap, diff, bd;
    unsigned i, k, hs;
    int dev, best;

    for (i = 0; i < 4; i++)
        used[i] = 0;
    *h = *s = 0;
    *gap = 0;
    for (dev = 1; dev < nblk; dev++) {
        if (blk[dev].bsize != 512)
            continue;
        best = -1;
        bd = 0xFFFFFFFFUL;
        for (i = 0; i < 4 && i < bios_hdcount; i++) {
            if (used[i] || !bios_geo_s[i])
                continue;
            hs = (bios_geo_h[i] + 1) * bios_geo_s[i];
            for (cap = 0, k = 0; k < bios_geo_c[i]; k++)    /* ohne __U4M */
                cap += hs;
            if (cap > blk[dev].blocks)
                continue;
            diff = blk[dev].blocks - cap;
            if ((diff <= ((unsigned long)hs << 2) || bios_geo_c[i] >= 1024) && diff < bd) {
                bd = diff;
                best = (int)i;
            }
        }
        if (best < 0)
            continue;
        used[best] = 1;
        if (dev == want) {
            *h = bios_geo_h[best] + 1;
            *s = bios_geo_s[best];
            if (bios_geo_c[best] < 1024) {  /* Zylinder, die das BIOS nicht
                                               sieht (MS-DOS liest dort nicht) */
                hs = *h * *s;
                for (diff = bd; diff >= hs; diff -= hs)
                    (*gap)++;
            }
            return;
        }
    }
}

/* Platte Nummer n (0 = erste Festplatte; Diskette und CD zaehlen nicht)
   -> Blockgeraet oder -1 */
static int disk_blk(unsigned n)
{
    int dev;
    for (dev = 1; dev < nblk; dev++)
        if (blk[dev].bsize == 512 && blk[dev].drv >= 0 && n-- == 0)   /* B: nicht */
            return dev;
    return -1;
}

/* DosRead/DosWrite auf ein ganzes Laufwerk: ganze Sektoren ab pos */
static int dasd_rw(int k, unsigned sel, unsigned off, unsigned len, int write)
{
    struct ofile __far *o = &files[k];
    int d = o->f.drive, whole = o->f.attr == DASD_DISK;
    int dev = whole ? d : vol[d].blk;
    unsigned bs = blk[dev].bsize, done = 0, n;
    unsigned long lba, total, start = whole ? 0 : vol[d].start;

    if (write && !o->pipe)
        return -1;                      /* nur mit Sperre             */
    len &= ~(bs - 1);
    if (o->f.flags & DASD_LBA)          /* Stelle in Sektoren (UHPFS)    */
        lba = o->pos;
    else if ((unsigned)o->pos & (bs - 1))
        return -1;
    else
        lba = o->pos >> (bs == 2048 ? 11 : 9);
    total = whole ? blk[dev].blocks : vol[d].psize ? vol[d].psize : blk[dev].blocks;
    while (done < len && lba < total) {
        if (write) {
            far_copy(DMABUF, 0, sel, off + done, bs);
            o->f.fsdata = 1;            /* fuer werr_rel               */
            if (blk_write(dev, start + lba))
                return done ? (int)done : -1;
        } else {
            n = (len - done) / bs;      /* Rest am Stueck vorauslesen  */
            if (n > total - lba)
                n = (unsigned)(total - lba);
            if (blk_read_n(dev, start + lba, n))
                return done ? (int)done : -1;
            far_copy(sel, off + done, DMABUF, 0, bs);
        }
        done += bs;
        lba++;
    }
    if (write && IS_FLOPPY(dev) && fd_sync())
        return -1;                      /* Spurpuffer nicht geschrieben */
    o->pos += o->f.flags & DASD_LBA ? done / bs : done;
    return (int)done;
}

/* Handle des laufenden Programms -> Eintrag, -1 = ungueltig */
static int h2e(unsigned h)
{
    if (h < HBASE)
        return task[current].std[h];
    h -= HBASE;
    if (h >= NFILE || !files[h].refs || files[h].owner != current)
        return -1;
    return (int)h;
}
int __far kf_h2e(unsigned h) { return h2e(h); }     /* werr.c         */

/* Sockets (net.c): Eintrag fuer Socket id anlegen -> Handle, Handle ->
   id (FFFFh = kein Socket des laufenden Programms) */
unsigned __far kf_sock_new(unsigned id)
{
    int k = of_alloc();
    if (k < 0)
        return 0xFFFF;
    files[k].kind = OF_SOCK;
    files[k].f.first = id;
    return k + HBASE;
}

unsigned __far kf_sock_id(unsigned h)
{
    int k = current >= 0 ? h2e(h) : -1;
    return k >= 0 && files[k].kind == OF_SOCK ? (unsigned)files[k].f.first : 0xFFFF;
}

/* net.c (KTEXT2): laufender Task und sein Programmname (Firewall) */
unsigned __far kf_net_who(char *prog)
{
    unsigned k = 0;
    if (current >= 0)
        for (; k < 13 && task[current].name[k]; k++)
            prog[k] = task[current].name[k];
    prog[k] = 0;
    return (unsigned)current;
}

static void yield(void)
{
    task[current].wake = 0;
    schedule_next();
}

/* Geraetenamen wie bei MS-DOS (in jedem Verzeichnis, Endung egal):
   PRN/LPT1 -> 1, LPT2 -> 2, LPT3 -> 3, NUL -> 9, sonst 0 */
static int dev_name(const char *canon)
{
    const char *b = canon, *p;
    for (p = canon; *p; p++)
        if (*p == '\\')
            b = p + 1;
    if (b[0] == 'P' && b[1] == 'R' && b[2] == 'N' && (!b[3] || b[3] == '.'))
        return 1;
    if (b[0] == 'N' && b[1] == 'U' && b[2] == 'L' && (!b[3] || b[3] == '.'))
        return 9;
    if (b[0] == 'L' && b[1] == 'P' && b[2] == 'T' && b[3] >= '1' && b[3] <= '3' &&
        (!b[4] || b[4] == '.'))
        return b[3] - '0';
    if (b[0] == 'A' && b[1] == 'U' && b[2] == 'X' && (!b[3] || b[3] == '.'))
        return 11;                          /* AUX = COM1                */
    if (b[0] == 'C' && b[1] == 'O' && b[2] == 'M' && b[3] >= '1' && b[3] <= '4' &&
        (!b[4] || b[4] == '.'))
        return 10 + (b[3] - '0');           /* COM1-4 -> 11-14           */
    return 0;
}

/* Geraetename wie MS-DOS/Windows (auch mit Endung): CON PRN AUX NUL,
   COM1-9, LPT1-9 - als Datei- oder Verzeichnisname verboten */
static int res_name(const char *canon)
{
    const char *b = canon, *p;
    unsigned n;
    for (p = canon; *p; p++)
        if (*p == '\\')
            b = p + 1;
    for (n = 0; b[n] && b[n] != '.'; n++)
        ;
    if (n == 3)
        return (b[0] == 'C' && b[1] == 'O' && b[2] == 'N') ||
               (b[0] == 'P' && b[1] == 'R' && b[2] == 'N') ||
               (b[0] == 'A' && b[1] == 'U' && b[2] == 'X') ||
               (b[0] == 'N' && b[1] == 'U' && b[2] == 'L');
    return n == 4 && b[3] >= '1' && b[3] <= '9' &&
           ((b[0] == 'C' && b[1] == 'O' && b[2] == 'M') ||
            (b[0] == 'L' && b[1] == 'P' && b[2] == 'T'));
}

extern unsigned short irq_hcs[16];
static unsigned char lpt_retry[3];

#define com_io(k, s, o, l, w) comi_io(files[k].f.drive, (s), (o), (l), (w))    /* comirq.c */

static unsigned dev_open(int dn)
{
    int k;
    if (dn < 9 && !bios_ports[3 + dn] && !ufs_lpt(dn - 1))
        return FAPI_ERROR;                  /* kein solcher Anschluss    */
    k = of_alloc();
    if (k < 0)
        return FAPI_ERROR;
    if (dn > 10) {                          /* belegt z. B. serielle Maus */
        unsigned r = comi_open(dn - 11);
        if (r) {
            files[k].refs = 0;
            return r;
        }
    }
    files[k].kind = dn > 10 ? OF_COM : dn == 9 ? OF_NUL : OF_LPT;
    files[k].f.drive = (unsigned char)(dn > 10 ? dn - 11 : dn - 1);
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

/* Zeile von der Tastatur (mit Echo), wie DOS beim Lesen von der Konsole */
static int con_read(unsigned sel, unsigned off, unsigned len)
{
    char cl[130];                       /* Kernelstapel (SS = DS): static
                                           teilten sich zwei Sitzungen, die
                                           zugleich lesen, einen Puffer  */
    int s = task[current].session, k;
    unsigned n = 0;

    for (;;) {
        if (vio_fg() != s || (k = kbd_get()) < 0) {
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
#define FRAME(t) (&kstack[t][KSTACK - 14])

static unsigned sig_deliver(unsigned r)
{
    struct task *tk;
    unsigned short *fr;
    unsigned sig, i;

    if (current < 0)
        return r;
    tk = &task[current];
    fr = FRAME(current);
    if (tk->in_sig && fr[13] == tk->sig_save[13] && fr[12] >= tk->sig_save[12])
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
    for (i = 0; i < 14; i++)
        tk->sig_save[i] = fr[i];
    tk->sig_save[14] = (unsigned short)r;
    tk->in_sig = 1;
    fr[10] = tk->sig_tramp;                     /* IP: Weiche            */
    fr[11] = tk->sig_cs;                        /* CS, DS des Aufrufs von */
    fr[8] = fr[9] = tk->sig_ds;                 /* DosSetSigHandler (NE:  */
                                                /* mehrere Segmente, 5.7) */
    return sig;                                 /* AX = Signal           */
}

static int blk_eject(int dev);
static unsigned drv_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3);
static unsigned char boot_late;     /* 1: Pruefung beim Start, RUN= startet
                                       erst CMD /P danach (LOOP_BOOTLATE) */
static unsigned loop_glue(unsigned usel, unsigned a1, unsigned a2, unsigned a3);
static unsigned drives_busy(unsigned long m, int d);
/* PIT-Teiler fuer hz (37..32767): 1193182 / hz (DIV 32/16, ohne __U4D) */
unsigned pit_div(unsigned hz);
#pragma aux pit_div = "mov dx, 12h" "mov ax, 34DEh" "div bx" parm [bx] value [ax] modify [dx];

static unsigned fapi_inner(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                           unsigned a3);

/* Aufrufe, die weder Dateisystem noch Laufwerke, DMABUF, SCRATCH oder die
   statischen Puffer von fapi_inner beruehren: sie laufen auch, waehrend ein
   anderer Task in einem Treiber schlaeft. Alles andere nimmt die
   Kernelsperre (im Zweifel sperren). Lesen/Schreiben auf Konsole und Pipe
   gehoert dazu - sonst haelt ein GREP im Hintergrund jede Ausgabe auf. */
/* Drucker an einem Dienst (NET USE LPTn): LPR legt fuer LPD waehrend des
   Auftrags eine Spooldatei an, der Auftraggeber darf also nicht sperren
   (5.9: sonst warteten beide 30 s aufeinander) */
static int lpt_net(int k)
{
    return files[k].kind == OF_LPT && ufs_lpt(files[k].f.drive);
}

static int fapi_nolock(unsigned fn, unsigned a1)
{
    int k;
    switch (fn) {
    case FAPI_GETVERSION: case FAPI_VIOWRTSTR: case FAPI_VIOWRTSTRATT:
    case FAPI_VIOWRTTTY: case FAPI_VIOCLS: case FAPI_VIOSETMODE: case FAPI_VIOSETANSI:
    case FAPI_VIOSETLINES: case FAPI_VIOGETROWS: case FAPI_VIOSETCURPOS:
    case FAPI_KBDSHIFT: case FAPI_KBDCHARIN: case FAPI_KBDPEEK:
    case FAPI_KBDRATE: case FAPI_KBDGETLAYOUT: case FAPI_MEMINFO: case FAPI_GETARGS:
    case FAPI_BEEP:                             /* wartet die Tondauer   */
    case FAPI_QCHILDRC: case FAPI_QCURDISK:   /* QCURDIR liest u. U. die Platte */
    case FAPI_GETENV: case FAPI_ENVENTRY:    /* SETENV: fi_buf */
    case FAPI_GETDATETIME: case FAPI_SETDATETIME: case FAPI_SETSIGHANDLER:
    case FAPI_SIGRETURN: case FAPI_YIELD: case FAPI_SLEEP:
    case FAPI_SHUTDOWNHOLD: case FAPI_MOUOPEN: case FAPI_MOUREADEVENT:
    case FAPI_MOUSHOWPTR: case FAPI_CLIPPUT: case FAPI_CLIPGET:
    case FAPI_VIOGETBUF: case FAPI_VIOSHOWBUF: case FAPI_VIOSETGFX: case FAPI_VIOWIN:
    case FAPI_VIOGETPHYSBUF: case FAPI_VIOSETPAL: case FAPI_VIOSETPLANE:
    case FAPI_VIOSETPAGE: case FAPI_AUDIO:     /* Ton wartet auf die Karte */
    case FAPI_QTICKS: case FAPI_NET: case FAPI_UFS:          /* Netz: eigene Sperren  */
    case FAPI_RANDOM:
    case FAPI_SEM: case FAPI_NPIPE:             /* 5.6: IPC aus 6.5      */
    case FAPI_QUEUE: case FAPI_PRTY: case FAPI_TIMER: case FAPI_THREAD:
    case FAPI_CWAIT:
        return 1;
    case FAPI_CLOSE:                            /* SMBCLI verbindet neu, */
        k = a1 < HBASE ? -1 : h2e(a1);          /* waehrend der Auftrag- */
        return k >= 0 && (files[k].kind == OF_SOCK || lpt_net(k)); /* geber sperrt */
    case FAPI_READ:
    case FAPI_WRITE:
        k = h2e(a1);
        return k >= 0 && (files[k].kind == OF_CON || files[k].kind == OF_PRD ||
                          files[k].kind == OF_PWR || files[k].kind == OF_SOCK ||
                          files[k].kind == OF_NPIPE || lpt_net(k));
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
    if ((fn == FAPI_ALLOCSEG || fn == FAPI_FREESEG) && ufs_busy(current))
        r = seg_srv(fn, a1);
    else if (fapi_nolock(fn, a1)) {
        r = fapi_inner(fn, usel, a1, a2, a3);
        /* die ruhende Oberflaeche wartet an ihrer Schlange, nicht in
           sleep_ticks: verzoegerte Daten blieben sonst liegen, bis
           wieder jemand auf eine Datei zugriff (23.12.2026). Ebenso
           waechst der Cache nur hier wieder: ganz abgegeben hatte er nie
           etwas zu schreiben und blieb leer, bei 1,1 MB freiem Speicher
           (vom Nutzer gemeldet, 28.12.2026) */
        if (fn == FAPI_QUEUE && r && (bc_due() || bc_short()))
            idle_write();
    } else {
        klock_enter();
        ifs_notready = 0;
        r = fapi_inner(fn, usel, a1, a2, a3);
        if (ifs_notready && r >= FAPI_ERR_FIRST)
            r = FAPI_ERR_NOTREADY;      /* Diskettenlaufwerk leer        */
        if (bc_late())
            bc_flush();                 /* Frist um: verzoegerte Daten   */
        fd_sync();                      /* Spurpuffer der Diskette: nach */
        klock_leave();                  /* jedem Aufruf auf der Scheibe  */
    }
    if (kbd_break_req || kbd_switch_req || kbd_tm_req || reboot_count || resched_req ||
        get_ticks() - slice_start >= SLICE) {
        task[current].wake = 0;
        schedule_next();                /* Zeitscheibe um: andere zuerst */
    }
    return sig_deliver(r);
}

static unsigned fapi_inner(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                           unsigned a3)
{
    int row, col, s = task[current].session, t, k;
    static char buf[FAPI_PATHLEN], canon[IFS_PATHLEN];
    static struct ifs_dirent de;
    int d;

    usel |= 3;                                  /* Aufrufer ist Ring 3  */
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
        vio_tty(s, usel, a1, a2);
        return 0;

    case FAPI_VIOCLS:
        vio_cls(s);
        return 0;

    case FAPI_VIOSETANSI:
        return (unsigned)vio_ansi(s, a1);

    case FAPI_VIOSETMODE:
        vio_setmode(s, a1 != 0, current);
        return vio_rows(s);

    case FAPI_VIOSETLINES:
        k = vio_setlines(s, (int)a1);
        return k < 0 ? FAPI_ERROR : (unsigned)k;

    case FAPI_VIOGETROWS:
        return vio_rows(s);

    case FAPI_SHUTDOWNHOLD:                     /* nur waehrend SHUTDOWN */
        if (!going_down || !(task[current].sig_mask & SIG_SHUTDOWN))
            return FAPI_ERROR;
        task[current].hold = 1;
        vio_focus(s);
        return 0;

    case FAPI_VIOSETCURPOS:
        if (a1 == 0xFFFE)                       /* fragen (OS/2-Schicht)  */
            return vio_getcur(s);
        vio_setcur(s, a1 >> 8, a1 & 0xFF);
        return 0;

    case FAPI_KBDSHIFT:
        return kbd_shift();

    case FAPI_KBDRATE:
        return kbd_rate(a1);

    case FAPI_KBDCHARIN:
        if (task[current].nocon)
            return FAPI_ERR_NOCON;              /* DETACH: keine Tastatur */
        for (;;) {
            if (vio_fg() == s && (k = kbd_get()) >= 0)
                return k;
            if (task[current].sig_pending & task[current].sig_mask)
                return 0;                       /* Signal: Zustellung    */
            task[current].kwait = 1;            /* (RBOX: braucht keine   */
            sleep_ticks(1);                     /* Ausfluege, die Tasten  */
            task[current].kwait = 0;            /* hat die Box)           */
        }

    case FAPI_KBDPEEK:
        if (!task[current].nocon && vio_fg() == s && (k = kbd_peek()) >= 0)
            return k;
        return 0;

    case FAPI_MEMINFO: {
        unsigned short __far *p;
        if (!user_ok(usel, a1, 10, 1))
            return FAPI_ERROR;
        p = MK_FP(usel, a1);
        p[0] = mem_conv_kb + mem_ext_kb;
        p[1] = mem_free_kb();
        p[2] = (unsigned)((KDATA_LIN + kdata_size - KCODE_LIN + 1023) >> 10);
        p[3] = image_units / 4;
        p[4] = alloc_units / 4;
        if (a2 >= MEMINFO_V61 && user_ok(usel, a1, MEMINFO_V61, 1)) {
            ((unsigned long __far *)(p + 11))[0] = sw_sel ? (unsigned long)sw_slots << 2 : 0;
            ((unsigned long __far *)(p + 11))[1] = (unsigned long)sw_used << 2;
        }                               /* SWAPPATH= (Lage wie 6.1)      */
        if (a2 >= MEMINFO_V65 && user_ok(usel, a1, MEMINFO_V65, 1))
            mem_detail((struct fapi_meminfo __far *)p);    /* k2misc.c (MEM) */
        return 0;
    }

    case FAPI_ALLOCSEG:
        return seg_alloc(current, a1);

    case FAPI_FREESEG:
        return seg_free(current, a1);

    case FAPI_EXECPGM:
        if (user_str(usel, a1, buf, sizeof(buf)))
            return EXEC_ERR_NOTFOUND;
        a3 = a2 & EXEC_PID;                     /* PID zurueck (5.7)     */
        a2 &= ~EXEC_PID;
        if (a2 == EXEC_ASYNC || a2 == EXEC_WINDOW) {
            int ns = vio_open("");
            if (ns < 0) {                       /* Bildschirmpuffer: wie  */
                unsigned u = mem_get(UNITS(SBYTES));    /* fuer Programme */
                if (!u)                         /* Platz schaffen (Aus-   */
                    return EXEC_ERR_NOMEM;      /* lagern)                */
                mem_free(u, UNITS(SBYTES));
                if ((ns = vio_open("")) < 0)
                    return EXEC_ERR_NOMEM;
            }
            k = vio_setlines(s, 0);             /* Zeilenzahl erben     */
            cp_ses[ns] = cp_ses[s];             /* ... und Codepage     */
            if (k > 25)
                vio_setlines(ns, k);
            t = task_create(buf, ns, -1, current);
            if (t < 0) {
                vio_close(ns);
                return -t;
            }
            vio_title(ns, task[t].name);
            if (a2 == EXEC_WINDOW) {            /* 5.7: im Fenster der GUI */
                vio_winexec(ns, current, s);
                return 0x8000 | ns;
            }
            vio_focus(ns);
            return a3 ? EXEC_PIDRET | (t + 1) : 0;
        }
        if (a2 == EXEC_REPLACE) {               /* wie execve (main 6.6) */
            t = task_create(buf, s, task[current].parent, current);
            if (t == -EXEC_ERR_NOMEM) {
                /* beide zugleich passen nicht (GUI-Neustart mit 4 MB nach
                   Word): erst die Segmente des Aufrufers freigeben. Danach
                   gibt es kein Zurueck, scheitert es, endet er mit Fehler */
                for (k = LDT_FIRST_FREE; k < LDTN(current); k++)
                    if (LDT(current, k)->access != 0)
                        seg_free(current, USEL(k));
                t = task_create(buf, s, task[current].parent, current);
                if (t < 0) {
                    task[current].rc = -t;
                    task_end(current);
                    schedule_next();
                    return 0;                   /* nie erreicht          */
                }
            }
            if (t < 0)
                return -t;
            task[t].bg = task[current].bg;      /* Pipe-Teil bleibt einer */
            task[current].bg = 1;               /* Aufrufer nicht wecken  */
            task[current].parent = -2;          /* Sitzung bleibt offen   */
            task_end(current);
            schedule_next();
            return 0;                           /* nie erreicht          */
        }
        exec_nocon = a2 == EXEC_DETACH;
        t = task_create(buf, s, current, current);
        exec_nocon = 0;
        if (t < 0)
            return -t;
        if (a2 == EXEC_BG || a2 == EXEC_DETACH) {   /* Pipe/DETACH: nicht warten */
            task[t].bg = a3 ? 2 : 1;            /* 2: Ende fuer FAPI_CWAIT */
            return a3 ? EXEC_PIDRET | (t + 1) : 0;
        }
        task[current].state = T_WAIT;           /* bis das Kind endet   */
        schedule_next();
        return 0;

    case FAPI_GETARGS:
        if (!user_ok(usel, a1, FAPI_ARGLEN, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, subst_sel, TX(current, TX_ARGS), FAPI_ARGLEN);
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
        if (a2 ? in_use(d, canon, 0) : open_for_write(d, canon))
            return FAPI_ERR_INUSE;
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        if (ifs_open(d, canon, &files[k].f)) {
            files[k].refs = 0;
            files[k].owner = -1;
            return FAPI_ERROR;
        }
        if (a2) {                               /* OPEN_RW               */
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
        if (in_use(d, canon, 0))
            return FAPI_ERR_INUSE;
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        if (a2 == 1 && ifs_open(d, canon, &files[k].f) == 0) {
            if (files[k].f.attr & (ATTR_RO | ATTR_DIR)) {   /* anhaengen (>>) */
                files[k].refs = 0;
                files[k].owner = -1;
                return FAPI_ERR_DENIED;
            }
            files[k].f.flags |= IFS_F_WRITE;
            files[k].pos = files[k].f.size;
        } else if (set_orig(buf), t = ifs_create(d, canon, &files[k].f), ifs_orig[0] = 0, t != 0) {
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
            vio_tty(s, usel, a2, a3);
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
        t = ifs_write(&files[k].f, files[k].pos, usel, a2, a3);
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
        if (fn != FAPI_MKDIR && in_use(d, canon, fn == FAPI_RMDIR))
            return FAPI_ERR_INUSE;
        if (fn == FAPI_MKDIR && res_name(canon))
            return FAPI_ERR_DENIED;
        t = fn == FAPI_DELETE ? ifs_remove(d, canon) :
            fn == FAPI_MKDIR  ? (set_orig(buf), ifs_mkdir(d, canon)) : ifs_rmdir(d, canon);
        ifs_orig[0] = 0;
        return t ? ifs_err(t) : 0;

    case FAPI_MOVE: {
        static char canon2[IFS_PATHLEN];
        int d2;
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve(current, buf, &d, canon) ||
            user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d2, canon2) || d != d2)
            return FAPI_ERROR;
        if (path_in(canon2, canon) && !scmp_eq(canon, canon2))
            return FAPI_ERROR;                  /* in sich selbst (gleicher
                                                   Pfad: nur Schreibung) */
        if (in_use(d, canon, 1))
            return FAPI_ERR_INUSE;
        if (res_name(canon2))
            return FAPI_ERR_DENIED;
        set_orig(buf);                          /* Ziel in Originalschreibung */
        t = ifs_move(d, canon, canon2);
        ifs_orig[0] = 0;
        return t ? ifs_err(t) : 0;
    }

    case FAPI_COMCTL: {                         /* MODE COMn / LPTn      */
        struct fapi_comcfg __far *cf;
        unsigned n = a1 & 0x0F, base;
        int lpt = (a1 & 0x10) != 0;
        if (!user_ok(usel, a2, sizeof(*cf), 1) || n > (lpt ? 2u : 3u))
            return FAPI_ERROR;
        cf = MK_FP(usel, a2);
        if (!lpt)
            return comi_ctl(n, usel, a2, a3 != 0);      /* comirq.c       */
        base = bios_ports[4 + n];
        if (!base)
            return FAPI_ERROR;
        if (a3)
            lpt_retry[n] = cf->retry;
        cf->retry = lpt_retry[n];
        cf->lsr = (unsigned char)inb(base + 1);         /* Druckerstatus  */
        cf->msr = 0;
        cf->base = base;
        return 0;
    }

    case FAPI_PROC: {                           /* Taskmanager           */
        struct fapi_proc __far *pi = MK_FP(usel, a3);
        if (a1 == PROC_MEMMAP)                  /* MEM /D (memmap.c)     */
            return a2 && a2 <= 4096 && user_ok(usel, a3, a2 * sizeof(struct fapi_memblk), 1) ?
                   mm_map((struct fapi_memblk __far *)pi, a2) : FAPI_ERROR;
        if (a1 == PROC_MEMNAME)
            return user_ok(usel, a3, MB_NAMELEN, 1) ?
                   mm_name(a2 >> 8, a2 & 255, (char __far *)pi) : FAPI_ERROR;
        if (a2 >= NTASK)
            return FAPI_ERROR;
        t = (int)a2;
        if (a1 != PROC_KILL && a1 <= PROC_INFO3) { /* PROC_INFO .. PROC_INFO3 */
            if (!user_ok(usel, a3, a1 == PROC_INFO3 ? sizeof(struct fapi_proc3) :
                                   a1 == PROC_INFO2 ? sizeof(struct fapi_proc2) :
                                   sizeof(struct fapi_proc), 1))
                return FAPI_ERROR;
            proc_fill5(t, pi, a1, (t == current ? PROC_SELF : 0) |
                                  (proc_prot(t) ? PROC_PROT : 0),
                       t == current ? get_ticks() - slice_start : 0);
            return 0;
        }
        if (a1 != PROC_KILL || task[t].state == T_FREE)
            return FAPI_ERROR;
        if (proc_prot(t))
            return FAPI_ERR_DENIED;
        RCAB(t) = 0x1FF;                       /* wie Strg+C            */
        task_end(t);                            /* Kernelsperre haben wir */
        return 0;
    }

    case FAPI_RBOX:                             /* 5.1: rbox.c (KTEXT2)  */
        return rb_fapi(a1, a2, a3, usel);

    case FAPI_SYSINFO:
        if (!user_ok(usel, a1, sizeof(struct fapi_sysinfo), 1))
            return FAPI_ERROR;
        sys_info(MK_FP(usel, a1), a2 == 1);    /* a2 = 1: ohne BIOS-Texte   */
        return 0;

    case FAPI_SUBST: {                          /* SUBST X: Pfad / X: /D */
        static char real[IFS_PATHLEN];
        if (a1 >= NDRIVE || IS_PRE(a1) || vol_present(a1))
            return FAPI_ERROR;                  /* echtes Laufwerk       */
        if (!a2) {                              /* aufheben              */
            if (subst_drv[a1] < 0)
                return FAPI_ERROR;
            for (k = 0; k < NTASK; k++)
                if (task[k].state != T_FREE && task[k].drive == a1)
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
        if (subst_drv[a1] >= 0 || !subst_sel ||
            user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d, real) || !ifs_isdir(d, real))
            return FAPI_ERROR;
        if (real[1] == 0)
            real[0] = 0;                        /* Stamm: leerer Vorsatz */
        far_copy(subst_sel, a1 * IFS_PATHLEN, KDATA, (unsigned)real, IFS_PATHLEN);
        subst_drv[a1] = (signed char)d;
        return 0;
    }

    case FAPI_JOIN: {                           /* JOIN X: Pfad / X: /D  */
        static char real[IFS_PATHLEN];
        static struct ifs_dirent jde;
        if (a1 >= NDRIVE || IS_PRE(a1))
            return FAPI_ERROR;
        if (!a2) {                              /* aufheben              */
            if (join_drv[a1] < 0)
                return FAPI_ERROR;
            for (k = 0; k < NTASK; k++)         /* steht jemand darin?   */
                if (task[k].state != T_FREE && join_under(task[k].drive, CWD(k), a1))
                    return FAPI_ERR_INUSE;
            for (k = 1; k < NFILE; k++)         /* offene Dateien dort?  */
                if (of_vol(k) == (int)a1)
                    return FAPI_ERR_INUSE;
            join_drv[a1] = -1;
            return 0;
        }
        if (join_drv[a1] >= 0 || !join_sel || !vol_present(a1) || !vol[a1].used || a1 == sys_drive ||
            subst_drv[a1] >= 0)
            return FAPI_ERROR;
        for (k = 0; k < NDRIVE; k++)            /* traegt selbst einen JOIN */
            if (join_drv[k] == (signed char)a1 || (subst_drv[k] == (signed char)a1))
                return FAPI_ERR_INUSE;
        for (k = 0; k < NTASK; k++)
            if (task[k].state != T_FREE && task[k].drive == a1)
                return FAPI_ERR_INUSE;          /* aktuelles Laufwerk    */
        for (k = 1; k < NFILE; k++)             /* offene Dateien dort?  */
            if (of_vol(k) == (int)a1)
                return FAPI_ERR_INUSE;
        if (user_str(usel, a2, buf, sizeof(buf)) ||
            resolve(current, buf, &d, real) || d == (int)a1 || !real[1])
            return FAPI_ERROR;                  /* nicht der Stamm       */
        if (!ifs_isdir(d, real)) {              /* fehlt: anlegen        */
            set_orig(buf);
            if (ifs_mkdir(d, real) || !ifs_isdir(d, real))
                return FAPI_ERROR;
        }
        for (k = 0; ifs_readdir(d, real, k, &jde) == 0; k++)
            if (!(jde.name[0] == '.' && (!jde.name[1] ||
                  (jde.name[1] == '.' && !jde.name[2]))))
                return FAPI_ERR_DENIED;         /* nicht leer            */
        for (k = 0; real[k]; k++)
            real[k] = up(real[k]);
        far_copy(join_sel, JOIN_OFF + a1 * IFS_PATHLEN, KDATA, (unsigned)real, IFS_PATHLEN);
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
        if (a1 >= NDRIVE || join_drv[a1] < 0 || !user_ok(usel, a2, IFS_PATHLEN + 2, 1))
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
        pre = MK_FP(subst_sel, a1 * IFS_PATHLEN);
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
        static unsigned long kb[2];     /* Bytes, KB (FREESPACE_KB)      */
        k = (a1 & FREESPACE_KB) ? 8 : 4;
        a1 &= 0xFF;
        if (a1 >= NDRIVE || join_hidden(a1) || !user_ok(usel, a2, k, 1) || ifs_space(subst_real(a1), kb))
            return FAPI_ERROR;
        far_copy(usel, a2, KDATA, (unsigned)kb, k);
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
        t = ifs_read(&files[k].f, files[k].pos, usel, a2, a3);
        if (t < 0)
            return FAPI_ERROR;
        files[k].pos += t;
        return t;

    case FAPI_CLOSE:
        if (a1 < HBASE) {                       /* Standard-Handle: wieder Konsole */
            of_release(task[current].std[a1]);
            task[current].std[a1] = CONS;
            return 0;
        }
        if ((k = h2e(a1)) < 0)
            return FAPI_ERROR;
        files[k].owner = -1;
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
        static char lb[12], nl[12];
        static unsigned long ser;
        struct fapi_label __far *fl;
        if (!a3)                                /* lesen: SUBST-Ziel     */
            a1 = subst_real(a1);
        if (a1 >= NDRIVE || IS_PRE(a1) || !vol_present(a1) || join_hidden(a1) ||
            !user_ok(usel, a2, sizeof(*fl), 1))
            return FAPI_ERROR;
        if (a3 && user_str(usel, a3, nl, sizeof(nl)))
            return FAPI_ERROR;
        if (vol[a1].drv == &mod_driver && mod_mount(a1) && blk_nomedia(vol[a1].blk))
            return FAPI_ERROR;                  /* keine CD: "nicht bereit" */
        t = ifs_label(a1, lb, &ser, a3 ? nl : 0);
        if (t)
            return ifs_err(t);
        fl = MK_FP(usel, a2);
        far_copy(usel, a2, KDATA, (unsigned)lb, 12);
        fl->serial = ser;
        return 0;
    }

    case FAPI_UNINAME:                          /* BACKUP/RESTORE (fat.c) */
        if (a1 > 1 || user_str(usel, a2, buf, 256) || !user_ok(usel, a3, 512, !a1))
            return FAPI_ERROR;
        t = uni_fapi(a1, buf, usel, a3);
        return t < 0 ? FAPI_ERROR : t;

    case FAPI_BEEP:                             /* wie OS/2 DosBeep (aus 6.3) */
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

    case FAPI_FHINFO: {                 /* wie DosQ/SetFileInfo (5.7) */
        struct fapi_fhinfo __far *fh;
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_FILE || a3 > 1 ||
            !user_ok(usel, a2, sizeof(*fh), !a3))
            return FAPI_ERROR;
        fh = MK_FP(usel, a2);
        if (a3) {                               /* beim Schliessen        */
            if (fh->mask & 2) {
                if (blk[vol[files[k].f.drive].blk].bsize == 2048)
                    return FAPI_ERROR;          /* CD: fsdata = Dateianfang */
                files[k].f.fsdata = ((unsigned long)fh->date << 16) | fh->time;
                files[k].f.flags |= IFS_F_TIME;
            }
            if (fh->mask & 1) {
                files[k].f.attr = (unsigned char)fh->attr;
                files[k].f.flags |= IFS_F_ATTR;
            }
            return 0;
        }
        fh->date = fh->time = 0;
        if (files[k].f.flags & IFS_F_TIME) {    /* schon gesetzt          */
            fh->date = (unsigned)(files[k].f.fsdata >> 16);
            fh->time = (unsigned)files[k].f.fsdata;
        } else {                                /* Eintrag im Verzeichnis */
            far_copy(KDATA, (unsigned)canon, FP_SEG(files), FP_OFF(files[k].path), IFS_PATHLEN);
            for (t = row = 0; canon[t]; t++)
                if (canon[t] == '\\')
                    row = t;                    /* letzter Trenner        */
            scopy(buf, canon + row + 1, sizeof(buf));
            canon[row ? row : 1] = 0;
            for (col = 0; de.sname[0] = 0, ifs_readdir(files[k].f.drive, canon, col, &de) == 0; col++) {
                for (t = 0; de.name[t] && up(de.name[t]) == up(buf[t]); t++)
                    ;
                for (d = 0; de.sname[d] && up(de.sname[d]) == up(buf[d]); d++)
                    ;
                if ((!de.name[t] && !buf[t]) || (de.sname[0] && !de.sname[d] && !buf[d])) {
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
        a3 = a2 & DRV_OPEN_LBA;         /* Stelle in Sektoren (UHPFS); k  */
                                        /* wird unten als Zaehler benutzt */
        a2 &= DRV_OPEN_LOCK;
        if (a1 >= NDRIVE || IS_PRE(a1) || !vol_present(a1) || vol[a1].locked || join_hidden(a1))
            return a1 < NDRIVE && vol[a1].locked ? FAPI_ERR_INUSE : FAPI_ERROR;
        if (a2 == DRV_OPEN_LOCK) {
            if (blk[vol[a1].blk].bsize != 512)
                return FAPI_ERR_WP;
            for (k = 1; k < NFILE; k++)         /* offene Dateien dort?  */
                if (of_vol(k) == (int)a1)
                    return FAPI_ERR_INUSE;
        }
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        files[k].kind = OF_DASD;
        files[k].f.drive = (unsigned char)a1;
        files[k].f.attr = 0;
        files[k].f.flags = (unsigned char)(a3 ? DASD_LBA : 0);
        files[k].pipe = (unsigned char)(a2 == DRV_OPEN_LOCK);
        if (a2 == DRV_OPEN_LOCK)
            vol[a1].locked = 1;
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
        for (n = 0, k = 0; k < NDRIVE; k++)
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
    case FAPI_LOOP:                             /* Datei als Laufwerk    */
        return loop_glue(usel, a1, a2, a3);

    case FAPI_DRIVER:                           /* DEVLOAD               */
        return drv_fapi(usel, a1, a2, a3);

    case FAPI_NET:                              /* Netzwerk (TCPIP.SYS)  */
        return net_fapi(usel, a1, a2, a3);

    case FAPI_UFS:                              /* NET USE (ufs.c)       */
        return ufs_fapi(usel, a1, a2, a3);

    case FAPI_GETRES: case FAPI_GETMOD:         /* 5.6: NE-Lader (neload.c) */
    case FAPI_SEGCTL: case FAPI_MODULE:
        return ne_fapi(fn, usel, a1, a2, a3, FRAME(current));
    case FAPI_SEM:                              /* 5.6: IPC aus 6.5      */
        return sem_fapi(usel, a1, a2, a3);
    case FAPI_SHRSEG:
        return shr_fapi(usel, a1, a2, a3);
    case FAPI_NPIPE:
        return np_fapi(usel, a1, a2, a3);
    case FAPI_BUFRESET:                         /* werr.c                 */
        return buf_reset(a1);
    case FAPI_QUEUE: case FAPI_PRTY: case FAPI_TIMER:
    case FAPI_CWAIT:                            /* DosCWait (ipc7.c)      */
        return ipc7_fapi(fn, usel, a1, a2, a3);
    case FAPI_THREAD:                           /* 5.x: ein Thread je Task */
        if (a1 == THREAD_SELF)
            return (unsigned)current;
        if (a1 == THREAD_STATE)
            return a2 < NTASK && task[a2].state != T_FREE ? (a2 == (unsigned)current ? 1 : 3) : 0;
        if (a1 == THREAD_EXIT && current >= 0) {
            task[current].rc = (unsigned char)a2;
            task_end(current);
            schedule_next();
        }
        return FAPI_ERROR;

    case FAPI_RANDOM:                           /* Pool aus start.asm     */
        if (a2 > 34)
            a2 = 34;
        if (!user_ok(usel, a1, a2, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, KDATA, (unsigned)ent_pool, a2);
        return a2;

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
        for (k = 0; k < NDRIVE; k++)            /* Sauber-Bit wie beim     */
            if (vol[k].blk == dev && vol[k].drv == &fat_driver)
                ifs_clean(k);                   /* Herunterfahren          */
        st = blk_eject(dev);
        if (st == DRV_ERR_CMD)
            return FAPI_ERR_DENIED;
        for (k = 0; k < NDRIVE; k++)            /* FAT neu einhaengen; das */
            if (vol_present(k) && vol[k].blk == dev && vol[k].drv == &fat_driver)
                vol_reset(k);                   /* CD-Modul prueft selbst */
        return st == DRV_OK ? 0 : FAPI_ERROR;
    }

    case FAPI_OPENDISK: {                       /* ganze Platte (FDISK)  */
        int dev = disk_blk(a1), d, lb = a2 & DRV_OPEN_LBA;
        a2 &= DRV_OPEN_LOCK;
        if (dev < 0)
            return FAPI_ERROR;
        if (a2 == DRV_OPEN_LOCK) {              /* nichts offen darauf?  */
            for (k = 1; k < NFILE; k++)
                if (files[k].refs && files[k].kind == OF_FILE &&
                    vol[files[k].f.drive].blk == dev)
                    return FAPI_ERR_INUSE;
                else if (files[k].refs && files[k].kind == OF_DASD &&
                         (files[k].f.attr == DASD_DISK ? files[k].f.drive == dev
                                                       : vol[files[k].f.drive].blk == dev))
                    return FAPI_ERR_INUSE;
        }
        k = of_alloc();
        if (k < 0)
            return FAPI_ERROR;
        files[k].kind = OF_DASD;
        files[k].f.drive = (unsigned char)dev;
        files[k].f.attr = DASD_DISK;
        files[k].f.flags = (unsigned char)(lb ? DASD_LBA : 0);
        of_wsee(k);
        files[k].pipe = (unsigned char)(a2 == DRV_OPEN_LOCK);
        if (a2 == DRV_OPEN_LOCK)
            for (d = 0; d < NDRIVE; d++)
                if (vol_present(d) && vol[d].blk == dev) {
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

    case FAPI_SEEK: {
        unsigned long __far *p;
        if ((k = h2e(a1)) < 0 || !user_ok(usel, a2, 4, 1))
            return FAPI_ERROR;                  /* schreibt die Stelle zurueck */
        if (files[k].kind != OF_FILE && files[k].kind != OF_DASD)
            return FAPI_ERROR;
        p = MK_FP(usel, a2);
        if (a3 == 1)                            /* DX: 1 ab hier, 2 ab Ende */
            *p += files[k].pos;                 /* (DosChgFilePtr, OS/2)  */
        else if (a3 == 2 && files[k].kind == OF_FILE)
            *p += files[k].f.size;
        files[k].pos = *p;
        if (files[k].kind == OF_FILE && files[k].pos > files[k].f.size)
            *p = files[k].pos = files[k].f.size;    /* keine Loecher; die  */
        return 0;                               /* echte Stelle zurueck  */
    }

    case FAPI_NEWSIZE: {
        static unsigned long ns;
        if ((k = h2e(a1)) < 0 || files[k].kind != OF_FILE || !user_ok(usel, a2, 4, 0))
            return FAPI_ERROR;
        far_copy(KDATA, (unsigned)&ns, usel, a2, 4);
        t = ifs_setsize(&files[k].f, ns);
        of_sync(k);
        if (t)
            return ifs_err(t);
        if (files[k].pos > ns)
            files[k].pos = ns;
        return 0;
    }

    case FAPI_QFSINFO: {
        struct fapi_fsinfo __far *fi;
        const char *nm;
        int dv, np;
        k = a1 & QFS_HIDDEN;                    /* auch JOIN             */
        np = a1 & QFS_NOPROBE;                  /* Diskette nicht ansehen */
        a1 &= ~(QFS_HIDDEN | QFS_NOPROBE);
        if (a1 >= NDRIVE || IS_PRE(a1))
            return FAPI_ERROR;
        np = np && a1 < 2 && vol[a1].present && IS_FLOPPY(vol[a1].blk);
        if ((!np && !vol_present(a1)) || (!k && join_hidden(a1)) ||
            !user_ok(usel, a2, sizeof(*fi), 1))
            return FAPI_ERROR;
        if (a3 == 1 && !user_ok(usel, a2, sizeof(struct fapi_fsinfo2), 1))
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
        if (!vol[a1].used) {                /* nicht formatiert         */
            fi->fsname[0] = 'R'; fi->fsname[1] = 'A'; fi->fsname[2] = 'W';
            fi->fsname[3] = 0;
        }
        fi->sectors = vol[a1].psize ? vol[a1].psize : blk[dv].blocks;
        fi->hidden = vol[a1].start;
        fi->ptype = vol[a1].ptype;
        fi->bsize = blk[dv].bsize;
        fi->flags = (IS_FLOPPY(dv) ? FSI_REMOVABLE : 0) | (blk[dv].bsize != 512 ? FSI_READONLY : 0) |
                    (vol[a1].was_dirty ? FSI_DIRTY : 0) | (blk_nomedia(dv) ? FSI_NOMEDIA : 0) |
                    (IS_REM(dv) ? FSI_REMDISK : 0) |
                    (blk[dv].drv == DRV_UFS ? FSI_REMOTE : 0);
        fi->disk = 0;                       /* Platte n + 1 (DosDiskInfo) */
        if (blk[dv].bsize == 512 && blk[dv].drv >= 0 && dv > 0) {
            int dk, m = 0;
            for (dk = 1; dk < dv; dk++)
                if (blk[dk].bsize == 512 && blk[dk].drv >= 0)
                    m++;
            fi->disk = (unsigned char)(m + 1);
        }
        if (a3 == 1) {                      /* Aufteilung (Redirector)  */
            struct fapi_fsinfo2 __far *f2 = (struct fapi_fsinfo2 __far *)fi;
            int fat = vol[a1].used && vol[a1].drv == &fat_driver;
            f2->spc = fat ? vol[a1].spc : 0;
            f2->clusters = fat ? vol[a1].clusters : 0;
        }
        return 0;
    }

    case FAPI_DUP2:
        if (a2 >= HBASE)
            return FAPI_ERROR;
        k = a1 == 0xFFFF ? CONS : h2e(a1);
        if (k < 0)
            return FAPI_ERROR;
        of_ref(k);
        of_release(task[current].std[a2]);
        task[current].std[a2] = (unsigned char)k;
        return 0;

    case FAPI_DUP:
        return (k = h2e(a1)) < 0 ? FAPI_ERROR : of_dup(k);

    case FAPI_PIPE: {
        static unsigned short hh[2];
        int r, w, p;
        if (!user_ok(usel, a1, 4, 1))
            return FAPI_ERROR;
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
        hh[0] = (unsigned short)(r + HBASE);
        hh[1] = (unsigned short)(w + HBASE);
        far_copy(usel, a1, KDATA, (unsigned)hh, 4);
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
        if (!ln && de.sname[0])                 /* altes Programm: 8.3   */
            scopy(de.name, de.sname, sizeof(de.sname));
        far_copy(usel, a1, KDATA, (unsigned)&de, dl);
        return 0;
    }

    case FAPI_CHDIR: {
        static char real[IFS_PATHLEN];
        int rd;
        if (user_str(usel, a1, buf, sizeof(buf)) ||
            resolve_v(current, buf, &d, canon))
            return FAPI_ERROR;
        rd = d;
        scopy(real, canon, IFS_PATHLEN);
        if (subst_map(&rd, real))
            return FAPI_ERROR;
        join_map(&rd, real);
        if (!ifs_isdir(rd, real))
            return FAPI_ERROR;
        /* gespeichert wird die Schreibung vom Datentraeger (lange Namen:
           "\\Neuer Ordner"), verglichen wird ohne Gross/klein */
        if (subst_drv[d] < 0 && canon[1] && namepath_j(d, canon, real, 0) == 0)
            scopy(canon, real, IFS_PATHLEN);
        if (d != task[current].drive) {         /* anderes Laufwerk: merken */
            dcwd_put(d, canon[1] ? canon : "");
            return 0;
        }
        fscopy(CWD(current), (char __far *)(canon[1] ? canon : ""), IFS_PATHLEN);
        return 0;
    }

    case FAPI_QCURDIR: {                        /* "C:\DOS"            */
        /* Programme ohne FX_FLAG_LONGNAMES bekommen den Pfad in 8.3-Namen
           und hoechstens 130 Bytes (so stand es bisher in fapi_abi.h) */
        /* CX = Laufwerk + 1 (0 = aktuelles): Verzeichnis dort (CD X:) */
        static char qb[IFS_PATHLEN + 2], cw[IFS_PATHLEN];
        unsigned n, ln = task[current].lfn | (a2 & CURDIR_LNAME);
        a2 &= ~CURDIR_LNAME;
        d = task[current].drive;
        if (a2 && a2 - 1 != (unsigned)d) {
            char __far *oc;
            d = (int)a2 - 1;
            if (d >= NDRIVE || join_hidden(d) || (!vol_present(d) && subst_drv[d] < 0))
                return FAPI_ERROR;
            cw[0] = 0;
            if ((oc = dcwd(current, d, 0)) != 0)
                fscopy((char __far *)cw, oc, IFS_PATHLEN);
        } else
            fscopy((char __far *)cw, CWD(current), IFS_PATHLEN);
        qb[0] = (char)('A' + d);
        qb[1] = ':';
        scopy(qb + 2, cw[0] ? cw : "\\", IFS_PATHLEN);
        if (!ln && subst_drv[d] < 0 && cw[0]) {
            static char uc[IFS_PATHLEN];
            for (n = 0; cw[n]; n++)
                uc[n] = up(cw[n]);
            uc[n] = 0;
            namepath_j(d, uc, qb + 2, 1);
        }
        for (n = 0; qb[n]; n++)
            ;
        if ((!ln && n > 129) || !user_ok(usel, a1, n + 1, 1))
            return FAPI_ERROR;
        far_copy(usel, a1, KDATA, (unsigned)qb, n + 1);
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
        if (a1 != task[current].drive) {        /* Verzeichnisse tauschen */
            char __far *oc = dcwd(current, (int)a1, 0);
            canon[0] = 0;                       /* erst das neue holen: sein */
            if (oc) {                           /* Platz wird frei        */
                fscopy((char __far *)canon, oc, IFS_PATHLEN);
                oc[-1] = (char)0xFF;
            }
            dcwd_put(task[current].drive, CWD(current));
            task[current].drive = (unsigned char)a1;
            fscopy(CWD(current), (char __far *)canon, IFS_PATHLEN);
            if (CWD(current)[0] && resolve(current, ".", &d, canon) == 0 &&
                !ifs_isdir(d, canon))
                CWD(current)[0] = 0;       /* gibt es nicht mehr     */
        }
        return 0;

    case FAPI_QCURDISK:
        return task[current].drive;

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
        k = a2 >= KBL_BYTES ? KBL_BYTES : 4;    /* CX: ganze Tabelle (5.1) */
        if (!user_ok(usel, a1, k, 1) || !kbd_sel)
            return FAPI_ERROR;
        far_copy(usel, a1, kbd_sel, k == 4 ? 4 : 0, k);
        if (k != 4)                         /* Box: Zeichen der Codepage, */
            ((unsigned char __far *)MK_FP(usel, a1))[3] = 1;   /* Version 1 */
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
        e = MK_FP(env_sel, env_off(current) + k + nl + 1);
        for (i = 0; e[i]; i++)
            ;
        if (a3 == 0 || !user_ok(usel, a2, a3, 1))
            return FAPI_ERROR;
        far_copy(usel, a2, env_sel, FP_OFF(e), i + 1 <= a3 ? i + 1 : a3);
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
        char __far *e = MK_FP(env_sel, env_off(current));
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
        far_copy(usel, a2, env_sel, FP_OFF(e) + i, l + 1 <= a3 ? l + 1 : a3);
        return l;
    }

    case FAPI_SHUTDOWN:
        system_down(a1 != 0);
        return 0;

    case FAPI_SETSIGHANDLER:
        if (a1 && a1 > sel_limit(FRAME(current)[11]))
            return FAPI_ERROR;
        task[current].sig_tramp = a1;
        task[current].sig_cs = FRAME(current)[11];  /* Weiche im Segment des */
        task[current].sig_ds = FRAME(current)[9];   /* Aufrufers, sein DS    */
        task[current].sig_mask = a1 ? a2 & (SIG_BREAK | SIG_SHUTDOWN)
                               : (a2 & SIG_IGNORE) ? a2 & SIG_BREAK : 0;
        return 0;

    case FAPI_SIGRETURN: {
        struct task *tk = &task[current];
        unsigned short *fr = FRAME(current);
        unsigned i;
        if (!tk->in_sig)
            return FAPI_ERROR;
        for (i = 0; i < 14; i++)
            fr[i] = tk->sig_save[i];
        tk->in_sig = 0;
        return tk->sig_save[14];                /* Ergebnis des unterbrochenen Aufrufs */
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
            return vio_mou_ctl(s, a1, a2);
        vio_mou_show(s, a1);
        return 0;

    case FAPI_VIOWIN:                           /* 5.7: Sitzung im Fenster */
        k = a1 == VW_INFO ? sizeof(struct fapi_viowin) : a1 == VW_FONT ? 4096 : 0;
        if (k && !user_ok(usel, a3, k, 1))
            return FAPI_ERROR;
        for (t = 0; t < NTASK && !(task[t].state != T_FREE &&
                                   task[t].session == (int)(a2 & 0x7FFF)); t++)
            ;
        if (vio_win(a1, a2, MK_FP(usel, a3), current, t))
            return FAPI_ERROR;
        if (a1 != VW_GETBUF)
            return 0;
        s = a2 & 0x7FFF;                        /* Alias wie VIOGETBUF   */
        /* weiter */
    case FAPI_VIOGETBUF:                        /* LVB wie bei OS/2 1.x  */
        return kf_seg_alias(current, vio_buf_lin(s), SBYTES - 1);

    case FAPI_VIOSHOWBUF:
        vio_showbuf(s, a1, a2);
        return 0;

    case FAPI_VIOSETGFX:
        return vio_setgfx(s, current, a1) ? FAPI_ERROR : 0;

    case FAPI_VIOGETPHYSBUF: {                  /* wie OS/2 VioGetPhysBuf */
        unsigned idx;
        if (!vio_is_gfx(s) ||
            (idx = kf_seg_alias(current, vio_gfx_base(s), vio_gfx_limit(s))) == FAPI_ERROR)
            return FAPI_ERROR;
        vio_gfx_reg(s, current, idx);
        return idx;
    }

    case FAPI_VIOSETPLANE: {                    /* SVGA8: 1 = neu zeichnen */
        int r = vio_setplane(s, a1, current, usel, a2);
        return r < 0 ? FAPI_ERROR : r;
    }

    case FAPI_VESA:                             /* SVGA8-Modi (Merkliste 66) */
        if (!user_ok(usel, a3, sizeof(struct fapi_vesamode), 1) ||
            vio_vesa(s, current, a1, a2, usel, a3))
            return FAPI_ERROR;
        return 0;

    case FAPI_VIOSETPAGE:
        return vio_setpage(s, a1) ? FAPI_ERROR : 0;

    case FAPI_BUSINFO:                          /* PCI (5.9, pci.c)        */
        if (a1 != BUS_PCI || !user_ok(usel, a3, sizeof(struct fapi_pcidev), 1) ||
            pci_info(a2, MK_FP(usel, a3)))
            return FAPI_ERROR;
        return 0;

    case FAPI_DEVIOCTL:                         /* Treiberaufruf (aus 6.6) */
        return dev_ioctl(usel, a1);

    case FAPI_AUDIO:
        return aud_fapi(usel, a1, a2, a3);

    case FAPI_QTICKS:
        return (unsigned)get_ticks();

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

    case FAPI_EXIT:
        task[current].rc = (unsigned char)a1;
        task_end(current);
        schedule_next();
        return 0;                               /* nie erreicht         */
    }
    return FAPI_ERROR;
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
    case 7:  return "#NM Kein Koprozessor";
    case 16: return "#MF Koprozessorfehler";
    }
    return "Ausnahme";
}

void fault(unsigned vec, unsigned err, unsigned cs, unsigned ip)
{
    static char msg[] = " bei xxxx:xxxx (Fehlercode xxxxh)";
    static char kmsg[80];
    int i, j;

    hex4(cs, msg + 5);
    hex4(ip, msg + 10);
    hex4(err, msg + 27);

    if ((cs & 3) == 3 && current >= 0) {
        /* Fehler in einer Anwendung: nur dieses Programm beenden */
        tmsg(current, "\n", task[current].name, ": ");
        tmsg(current, exc_name(vec), msg, "\nProgramm abgebrochen.\n");
        RCAB(current) = 0x1FF;
        klock_enter();                  /* task_end schliesst Dateien    */
        task_end(current);
        schedule_next();
    }
    j = 0;
    for (i = 0; "KERNEL PANIC: "[i]; i++) kmsg[j++] = "KERNEL PANIC: "[i];
    for (i = 0; exc_name(vec)[i]; i++) kmsg[j++] = exc_name(vec)[i];
    for (i = 0; msg[i] && j < 79; i++) kmsg[j++] = msg[i];
    kmsg[j] = 0;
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
    outb(0x43, 0x36);
    outb(0x40, 11932 & 0xFF);
    outb(0x40, 11932 >> 8);
}

/* ---- 5.1: Kompatibilitaetsbox, Wechsel der Hardware ------------------ */
/* Der Rest steht in rbox.c (KTEXT2). rb_hw: alles, was vor und nach dem
   Ausflug in den Real Mode Hilfen des ersten Segments braucht. */
extern unsigned rb_enter(void);
extern void a20_on(void);
extern unsigned char rb_fault;          /* start.asm: 286 per Dreifachfehler */
void __far rb_mods_to_box(void);        /* rbox.c                        */
void __far rb_mods_from_box(void);

void __far kf_sleep_ticks(unsigned n) { sleep_ticks(n); }
int __far kf_cur(void) { return current; }
int __far kf_cur_ses(void) { return task[current].session; }
void __far kf_vio_focus(int s) { vio_focus(s); }

/* A20 offen? 0:0500 und 1 MB + 0500 sind dann verschiedene Zellen. Nur
   wenn nicht, ueber den 8042 einschalten (jeder Befehl dorthin dauert) */
static int a20_is_on(void)
{
    unsigned char __far *lo = MK_FP(SCRATCH, 0x500);
    unsigned char __far *hi = MK_FP(SCRATCH2, 0x500);
    unsigned char a, b;
    int on;
    scratch_map(0, 0xFFFF);
    scratch2_map(0x100000UL, 0xFFFF);
    a = *lo;
    b = *hi;
    *lo = 0;
    *hi = 0xFF;
    on = *lo == 0;
    *hi = b;
    *lo = a;
    return on;
}

extern void irq_replay(unsigned n);
unsigned short rb_drvirq;               /* IRQs der AT-DOS-Treiber (Maske)  */
unsigned char rb_slice = 0xFF;          /* RBSLICE=: AT-DOS je n BIOS-Takte,
                                           FFh = 2 (386) bzw. 4 (286)      */

void __far kf_yield(void) { yield(); }

/* RBOX: will ausser dem Box-Task noch ein Programm Rechenzeit? Wer nur auf
   Tasten wartet (die gehen an die Box) oder auf ein Kind, nicht. */
unsigned __far kf_rb_busy(void)
{
    int t;
    for (t = 0; t < NTASK; t++)
        if (t != current && (task[t].state == T_BLOCK ||
                             (task[t].state == T_READY && !task[t].kwait)))
            return 1;
    return 0;
}

unsigned char rb_svc;                   /* vbe12.c: BIOS-Ausflug, kein Neustart */
void __far kf_rb_hw(unsigned long lin)
{
    unsigned irr, n;
    if (!rb_svc)
        blk_flush();                        /* die Box kann neu starten */
    if (fpu_owner >= 0) {
        fpu_save(subst_sel, TX(fpu_owner, TX_FPU));
        fpu_owner = -1;
    }
    irq_off();                              /* bis zur Box: Umschalt- */
    rb_mods_to_box();                       /* tasten abgleichen      */
    if (cpu_386) {                          /* Rueckweg ueber PE loeschen */
        set_desc(SCRATCH >> 3, lin, 0xFFFF, ACC_KDATA);
        set_desc(SCRATCH2 >> 3, lin, 0xFFFF, ACC_KCODE);
    }
    rb_enter();                             /* kommt mit IF = 0 zurueck */
    rb_mods_from_box();
    outb(0x20, 0x0A);                       /* IRR: was kam fuer AT-DOS- */
    irr = inb(0x20);                        /* Treiber, waehrend die Box */
    outb(0xA0, 0x0A);                       /* lief (dort maskiert)?    */
    irr |= inb(0xA0) << 8;
    /* Alt+Esc kommt mitten aus dem Tastatur-Interrupt des BIOS (INT 15h/
       4Fh): das AT-BIOS hat die Tastatur am 8042 abgeschaltet (ADh) und
       schaltet sie erst am Ende wieder ein - das holen wir nach */
    {
        unsigned n = 0;
        while ((inb(0x64) & 2) && --n)
            ;
        outb(0x64, 0xAE);
    }
    pic_pit_init();
    if ((inb(0x64) & 0x21) == 1)            /* wartende Taste: der neu  */
        kbd_irq(inb(0x60));                 /* eingestellte PIC saehe sie */
    else if (inb(0x64) & 1)                 /* nie (Alt+Esc bei RBTIME   */
        inb(0x60);                          /* ging so verloren); Maus weg */
    if (!a20_is_on())                       /* nach INT 15h/87h aus     */
        a20_on();
    irr &= rb_drvirq;                       /* nachholen (der neu einge- */
    for (n = 3; irr >> n; n++)              /* stellte PIC saehe die     */
        if ((irr >> n) & 1)                 /* hohen Leitungen nie)      */
            irq_replay(n);
    if (fpu_ok) {
        fpu_pm_init();
        fpu_reset();
    } else if (emu_ent)
        emu_msw();                          /* Reset loescht MSW.EM     */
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

static struct {
    unsigned char used;
    unsigned      entry;
    unsigned      unit, cnt;
    unsigned      cunit, ccnt;          /* FX 2 (IFS-Module): Code getrennt */
    unsigned      maxcnt;               /* Bloecke je READ (INIT, >= 1) */
    char          name[13];
} drv[NDRV];
static struct drv_req req;
int boot_session;

static const char *drv_name(int d)
{
    return drv[d].name;
}

static char rom_names[129];             /* 1 = gelesen, BIOS, Grafik-BIOS */
static void sys_info(struct fapi_sysinfo __far *si, unsigned kurz)
{
    unsigned i, k;
    si->cpu = cpu_386 ? 3 : 2;
    si->fpu = (unsigned char)fpu_ok;
    si->vga = vga_ok;
    si->model = bios_model;
    for (i = 0; i < 8; i++)
        si->bios_date[i] = bios_date[i];
    si->bios_date[8] = 0;
    si->fdtype[0] = (unsigned char)fd_type(0);
    si->fdtype[1] = (unsigned char)fd_type(1);
    si->rsv = 0;
    si->equip = bios_equip;
    for (i = 0; i < 4; i++)
        si->com[i] = bios_ports[i];
    for (i = 0; i < 3; i++)
        si->lpt[i] = bios_ports[4 + i];
    si->conv_kb = mem_conv_kb;
    si->ext_kb = mem_ext_kb;
    si->kernel_kb = (unsigned)((KDATA_LIN + kdata_size - KCODE_LIN + 1023) >> 10);
    si->irq_used = ~pic_mask & ~4u;         /* ohne Kaskade               */
    si->uptime_s = uptime_s;
    if (!rom_names[0] && !kurz) {       /* ROM nur einmal absuchen (0,6 s */
        rom_str(0xF0000UL, 0xFFFF, rom_names + 1, 64);      /* 286/25)   */
        rom_str(0xC0000UL, 0x0800, rom_names + 65, 64);
        rom_names[0] = 1;
    }
    for (i = 0; i < 64; i++) {
        si->bios_name[i] = rom_names[1 + i];
        si->vbios_name[i] = rom_names[65 + i];
    }
    for (i = 0; i < 6; i++) {
        si->drivers[i][0] = 0;
        if (i < NDRV && drv[i].used)
            for (k = 0; k < 12 && drv[i].name[k]; k++)
                si->drivers[i][k] = drv[i].name[k], si->drivers[i][k + 1] = 0;
    }
}

static unsigned char drv_busy;          /* jemand steckt im Treiber       */
static void drv_request(int d)
{
    drv_busy++;
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&req);
    drv_busy--;
}

/* Absturzprotokoll (panic.c): ein Sektor direkt ueber den Treiber, nur
   wenn gerade niemand darin steckt. current = -1: der Treiber wartet in
   der HLT-Schleife statt im Scheduler. */
static const char *pn_task(void)
{
    return current >= 0 ? task[current].name : 0;
}
int __far kf_pn_io(int dev, unsigned long lba, unsigned long phys,
                   unsigned sel, unsigned off, int wr)
{
    int d = blk[dev].drv;
    if (d < 0 || d >= NDRV || drv_busy)
        return -1;
    current = -1;
    req.cmd = wr ? DRV_WRITE : DRV_READ;
    req.unit = blk[dev].unit;
    req.count = 1;
    req.status = DRV_ERR_IO;
    req.lba = lba;
    req.buf_phys = phys;
    req.buf_sel = sel;
    req.buf_off = off;
    drv_request(d);
    return req.status == DRV_OK ? 0 : -1;
}

/* zuletzt gelesener oder geschriebener Sektor, steht noch in DMABUF */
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
#define BC_HASH     1024
#define BC_END      0xFFFFu
struct bce {
    unsigned long lba;                  /* erster Sektor des Blocks      */
    signed char   dev;                  /* -1 = frei                     */
    unsigned char valid, dirty, ref;    /* Bit s: Sektor lba + s         */
    unsigned      next;                 /* Hash-Kette                    */
};
unsigned              bc_wsel;          /* memmap.c                      */
static unsigned       bc_msel, bc_n, bc_hand, bc_ndirty, bc_delay;
static unsigned long  bc_since, bc_grow_t;
/* Daten in Stuecken zu 16 KB (8 Bloecke, 64 Einheiten), einzeln belegt:
   bei Speichermangel gibt mem_alloc saubere Stuecke zurueck (bc_reclaim),
   im Leerlauf waechst der Cache wieder bis zur CACHE=-Groesse (bc_regrow).
   Bloecke fehlender Stuecke haben dev = -2. Vorbereitung fuer den
   dynamischen Cache von 6.0 (dort mit Seiten statt Stuecken). */
#define BC_CHB      8                   /* Bloecke je Stueck             */
#define BC_CHU      64                  /* Einheiten je Stueck (16 KB)   */
#define BC_MAXCH    512                 /* 8 MB                          */
#define BC_FLOOR    4                   /* 64 KB behaelt er immer (6.x) */
unsigned              bc_unit[BC_MAXCH], bc_nch;        /* memmap.c        */
static unsigned       bc_present, bc_growing;
#define BC_LIN(i)   (((unsigned long)bc_unit[(i) >> 3] << 8) + ((unsigned)((i) & 7) << 11))
unsigned char         bc_sync;          /* fat.c: sofort schreiben       */
unsigned long         bc_hits, bc_miss;
static unsigned       cache_kb = 0xFFFF, cache_s = 5;   /* CACHE=kb,s,max */
static unsigned       cache_max = 0xFFFF;               /* 0xFFFF = nach Speicher */
static unsigned       bc_minch, bc_rsv;                 /* Mindeststuecke, Reserve KB */
#define BCE(i)  ((struct bce __far *)MK_FP(bc_msel, (unsigned)(i) * sizeof(struct bce)))
#define BCH(h)  (((unsigned __far *)MK_FP(bc_msel, bc_n * sizeof(struct bce)))[h])

static void bc_unlink(unsigned i);
static unsigned bc_reclaim(unsigned units);

/* ein fehlendes Stueck holen; 0 = ok */
static int bc_chunk_get(unsigned c)
{
    unsigned u, k;
    bc_growing = 1;                     /* kein bc_reclaim waehrenddessen */
    u = mem_alloc(BC_CHU);
    bc_growing = 0;
    if (!u)
        return -1;
    bc_unit[c] = u;
    for (k = 0; k < BC_CHB; k++)
        BCE(c * BC_CHB + k)->dev = -1;
    bc_present++;
    return 0;
}

void blk_cache_init(unsigned kb)
{
    unsigned i, w, max = cache_max;
    unsigned ram = mem_conv_kb + mem_ext_kb;
    /* Dynamisch (wie NT, aus 6.0): kb ist die Mindestgroesse; darueber
       waechst der Cache in freien Speicher bis max (ohne Angabe: halber
       Speicher, hoechstens 8 MB) und gibt bei Bedarf saubere Stuecke
       wieder ab (bc_reclaim). Frei bleiben immer bc_rsv KB. */
    if (max == 0xFFFF)
        max = ram / 2 > 8192 ? 8192 : ram / 2;
    if (kb > 8192)
        kb = 8192;
    if (max > 8192)
        max = 8192;
    if (max < kb)
        max = kb;
    kb &= ~15u;                         /* ganze Stuecke                 */
    max &= ~15u;
    bc_rsv = ram / 8 < 512 ? 512 : ram / 8 > 4096 ? 4096 : ram / 8;
    bc_n = 0;
    if (max < 16)
        return;
    w = kseg_alloc(16);                 /* nur fuer den Deskriptor       */
    bc_msel = kseg_alloc((unsigned long)((max >> 1) * sizeof(struct bce) + BC_HASH * 2));
    if (!w || !bc_msel)
        return;
    bc_wsel = w;
    bc_n = max >> 1;
    bc_nch = bc_n / BC_CHB;
    bc_minch = kb >> 4;
    for (i = 0; i < bc_n; i++)
        BCE(i)->dev = -2;
    for (i = 0; i < BC_HASH; i++)
        BCH(i) = BC_END;
    for (i = 0; i < bc_minch; i++)      /* so viel, wie der Speicher hergibt */
        if (bc_chunk_get(i))
            break;
    bc_delay = (cache_s > 60 ? 60 : cache_s) * 100;     /* Takte (100 Hz) */
    mem_reclaim = bc_reclaim;
}

unsigned blk_cache_kb(void)
{
    return bc_present << 4;
}

/* frei + Cache ueber der Mindestgroesse (gibt er bei Bedarf ab) */
unsigned __far kf_mem_avail_kb(void)
{
    return mem_free_kb() + ((bc_present > bc_minch ? bc_present - bc_minch : 0) << 4);
}

/* Speichermangel: saubere Stuecke von hinten freigeben, bis units Platz
   gemacht sind. Nur Tabellen, keine Plattenzugriffe. */
static unsigned bc_reclaim(unsigned units)
{
    unsigned c, k, freed = 0;
    struct bce __far *e;
    if (bc_growing)
        return 0;
    for (c = bc_nch; c-- > 0 && freed < units && bc_present > BC_FLOOR; ) {
        if (!bc_unit[c])
            continue;
        for (k = 0; k < BC_CHB; k++)
            if (BCE(c * BC_CHB + k)->dirty)
                break;
        if (k < BC_CHB)
            continue;                   /* noch Ungeschriebenes drin     */
        for (k = 0; k < BC_CHB; k++) {
            e = BCE(c * BC_CHB + k);
            if (e->dev >= 0)
                bc_unlink(c * BC_CHB + k);
            e->dev = -2;
        }
        mem_free(bc_unit[c], BC_CHU);
        bc_unit[c] = 0;
        bc_present--;
        freed += BC_CHU;
    }
    if (freed < units)                  /* dann Stuecke des Box-Abbilds */
        freed += rb_reclaim(units - freed);
    return freed;
}

/* fehlen Stuecke, und ist der letzte Versuch 0,9 s her? */
static int bc_short(void)
{
    return bc_present != bc_nch && get_ticks() - bc_grow_t >= 91;
}

/* im Leerlauf (mit Kernelsperre): fehlende Stuecke zurueckholen, wenn
   genug frei ist (256 KB bleiben fuer Programme) */
static void bc_regrow(void)
{
    unsigned c, n = 0;
    if (!bc_short())
        return;
    bc_grow_t = get_ticks();
    for (c = 0; c < bc_nch && n < 64; c++)  /* je Durchgang hoechstens 1 MB */
        if (!bc_unit[c]) {
            if (mem_free_kb() < (bc_present < bc_minch ? 256 + 16 : bc_rsv + 16) ||
                bc_chunk_get(c))
                return;
            n++;
        }
}

static void cache_info(struct fapi_cacheinfo __far *ci, unsigned size)
{
    ci->kb = bc_present << 4;           /* gerade belegt (kann schrumpfen) */
    if (size >= sizeof(*ci)) {          /* Grenzen des dynamischen Caches */
        ci->min_kb = bc_minch << 4;
        ci->max_kb = bc_nch << 4;
    }
    ci->delay_s = bc_n && bc_delay ? cache_s : 0;
    ci->hits = bc_hits;
    ci->misses = bc_miss;
    ci->dirty = bc_ndirty;
}

static unsigned bc_hash(int dev, unsigned long blba)
{
    unsigned lo = (unsigned)blba, hi = (unsigned)(blba >> 16);
    return ((lo >> 2) ^ (lo >> 12) ^ (hi << 4) ^ ((unsigned)dev << 7)) & (BC_HASH - 1);
}

static void bc_win(unsigned i)          /* Fenster auf Block i            */
{
    set_desc(bc_wsel >> 3, BC_LIN(i), 2047, ACC_KDATA);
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

/* verzoegerte Sektoren auf die Platte, direkt aus dem Cache: was im Speicher
   (gleiches 16-KB-Stueck) und auf der Platte dahinter liegt, geht mit */
static void bc_wb(unsigned i)
{
    struct bce __far *e = BCE(i), __far *q;
    int dev = e->dev;
    struct blkdev *b = &blk[dev];
    unsigned s, n, k, tries, j, max;

    max = b->drv >= 0 && (drv[b->drv].used & 4) ? drv[b->drv].maxcnt : 1;
    if (max > 16)
        max = 16;

    for (s = 0; s < 4; s++) {
        if (!(e->dirty & (1 << s)))
            continue;
        for (n = 1; n < max; n++) {
            j = i + ((s + n) >> 2);
            if ((j ^ i) & ~(BC_CHB - 1))
                break;
            q = BCE(j);
            if (q->dev != dev || q->lba != e->lba + ((s + n) & ~3U) ||
                !(q->dirty & (1 << ((s + n) & 3))))
                break;
        }
        for (tries = 0; tries < 2; tries++) {
            k = tries ? 1 : n;
            set_desc(bc_wsel >> 3, BC_LIN(i), (s + n) * 512 - 1, ACC_KDATA);
            req.cmd = DRV_WRITE;
            req.unit = b->unit;
            req.count = (unsigned char)k;
            req.status = DRV_ERR_IO;
            req.lba = e->lba + s;
            req.buf_phys = BC_LIN(i) + (s << 9);
            req.buf_sel = bc_wsel;
            req.buf_off = s << 9;
            drv_request(b->drv);
            if (req.status == DRV_OK)
                break;
        }
        if (req.status != DRV_OK) {
            werr_lost(dev, e->lba + s);
            e->valid &= ~(1 << s);
        }
        for (j = 0; j < k; j++) {
            q = BCE(i + ((s + j) >> 2));
            q->dirty &= ~(1 << ((s + j) & 3));
            if (!q->dirty && q != e && bc_ndirty)
                bc_ndirty--;
        }
        blk_dirty[dev] = 1;
        s += k - 1;
        if (s >= 3)
            break;
    }
    if (bc_ndirty)
        bc_ndirty--;
}

/* Platz fuer einen Block: frei, sonst ohne ref-Bit und sauber, sonst ohne
   ref-Bit (vorher schreiben) */
static unsigned bc_victim(void)
{
    unsigned n, i, dirty_c = BC_END;
    struct bce __far *e;
    if (!bc_present)                    /* Cache ganz abgegeben: sonst   */
        return BC_END;                  /* lief jeder Sektor leer durch  */
    for (n = 0; n < 2 * bc_n; n++) {
        i = bc_hand;
        if (++bc_hand >= bc_n)
            bc_hand = 0;
        e = BCE(i);
        if (e->dev == -1)
            return i;
        if (e->dev < 0) {               /* Stueck fehlt: ganz auslassen  */
            i = BC_CHB - 1 - (i & (BC_CHB - 1));
            n += i;
            if ((bc_hand += i) >= bc_n)
                bc_hand = 0;
            continue;
        }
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

/* Sektor aus DMABUF+off in den Cache legen (oder dort erneuern) -> Block */
static unsigned bc_put(int dev, unsigned long lba, unsigned off, int stream)
{
    unsigned long blba = lba & ~3UL;
    unsigned s = (unsigned)lba & 3, i, h;
    struct bce __far *e;
    if (!bc_n || blk[dev].bsize != 512)
        return BC_END;
    i = bc_lookup(dev, blba);
    if (i == BC_END) {
        i = bc_victim();
        if (i == BC_END)
            return BC_END;
        e = BCE(i);
        if (e->dev >= 0) {
            if (e->dirty)
                bc_wb(i);
            bc_unlink(i);
        }
        e->lba = blba;
        e->dev = (signed char)dev;
        e->valid = e->dirty = e->ref = 0;
        h = bc_hash(dev, blba);
        e->next = BCH(h);
        BCH(h) = i;
    }
    e = BCE(i);
    if (stream && ((e->dirty | e->valid) & (1 << s)))
        return i;                       /* Cache ist neuer als die Platte */
    if (!stream)
        e->ref = 1;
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
    for (i = 0; i < bc_n && bc_ndirty; i++)
        if (BCE(i)->dev >= 0 && BCE(i)->dirty)
            bc_wb(i);
    bc_ndirty = 0;
}

/* Mehr als die Haelfte der Bloecke wartet auf das Schreiben: nicht erst die
   Frist abwarten, sonst fuellt beim Kopieren Ungeschriebenes einen kleinen
   Cache, FAT und Verzeichnisse fliegen hinaus (wie 6.x, 30.12.2026) */
static int bc_full(void)
{
    return bc_ndirty > bc_present * (BC_CHB / 2);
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
    return bc_delay && !bc_sync && !IS_FLOPPY(dev) && !IS_REM(dev);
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
    r = &req;                           /* 5.x: ein Auftrag fuer alle  */
    r->cmd = DRV_MEDIA;
    r->unit = b->unit;
    r->count = 0;
    r->status = DRV_ERR_IO;
    r->lba = 0;
    r->buf_phys = DMABUF_LIN;
    r->buf_sel = DMABUF;
    r->buf_off = 0;
    drv_request(b->drv);
    st = r->status;
    ch = r->count;
    cap = r->lba;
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
   der Antwort in DMABUF) -> Treiberstatus */
int __far blk_cmd(int dev, unsigned char cmd, unsigned char fn, unsigned long a,
                  unsigned long b, unsigned len)
{
    lc_dev = -1;                        /* DMABUF gilt nicht mehr als Sektor */
    req.cmd = cmd;
    req.unit = blk[dev].unit;
    req.status = DRV_ERR_CMD;
    req.count = fn;
    req.lba = a;
    req.blocks[0] = b;
    req.blocks[1] = len;
    req.buf_phys = DMABUF_LIN;
    req.buf_sel = DMABUF;
    req.buf_off = 0;
    drv_request(blk[dev].drv);
    return req.status;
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
static unsigned long dr_phys;            /* Ziel von dev_read (hd_ra), */
static unsigned dr_sel;                 /* 0 = DMABUF                    */
/* Bloecke je Auftrag an Treiber d; Schreiben am Stueck nur mit
   DRV_CNT_WMULTI (main 8530906), sonst je Block */
static unsigned drv_runmax(int d, int wr)
{
    if (d < 0 || (wr && !(drv[d].used & 4)))
        return 1;
    return drv[d].maxcnt;
}
static int dev_read(int dev, unsigned long lba, unsigned n)
{
    struct blkdev *b = &blk[dev];

    if (b->drv == -1)
        return fd_read(b->unit, (unsigned)lba) ? -1 : 0;   /* immer einer */
    req.cmd = DRV_READ;
    req.unit = b->unit;
    req.count = (unsigned char)n;
    req.status = DRV_ERR_IO;
    req.lba = lba;
    req.buf_phys = dr_sel ? dr_phys : DMABUF_LIN;
    req.buf_sel = dr_sel ? dr_sel : DMABUF;
    req.buf_off = 0;
    dr_sel = 0;
    drv_request(b->drv);
    blk_nm[dev] = req.status == DRV_ERR_NOTREADY;   /* CD: keine drin */
    if (req.status == DRV_ERR_CHANGED)
        blk_chg[dev] = 1;
    return req.status == DRV_OK ? 0 : -1;
}

/* Sektor lba nach DMABUF (Offset 0). Fehlt er im Cache, liest es bis zu n
   Sektoren am Stueck und legt die folgenden als Strom-Eintraege ab. */
/* Liegt der Sektor im Platten-Cache: ab Byte b hoechstens len Byte, bis zum
   Ende seines Cache-Blocks, gleich nach sel:off -> Zahl, 0 = blk_read_n.
   Der Weg ueber den DMA-Puffer kopierte jeden Sektor zweimal (Word liest
   beim Start 5 MB aus dem Cache). ein = einzeln gelesen (Merker ref) */
unsigned __far kf_blk_copy(int dev, unsigned long lba, unsigned sel, unsigned off,
                           unsigned b, unsigned len, int ein)
{
    unsigned i, s = (unsigned)lba & 3, n;
    if (dev < 0 || dev >= nblk || !bc_n || blk[dev].bsize != 512 || blk[dev].drv == DRV_LOOP ||
        (dev == lc_dev && lba == lc_lba && b + len <= 512) || lba >= blk[dev].blocks ||
        (i = bc_lookup(dev, lba & ~3UL)) == BC_END)
        return 0;
    for (n = s; n < 4 && (BCE(i)->valid & (1 << n)); n++)
        ;
    if (n == s)
        return 0;
    n = ((n - s) << 9) - b;
    if (n > len)
        n = len;
    bc_win(i);
    far_copy(sel, off, bc_wsel, (s << 9) + b, n);
    if (ein)
        BCE(i)->ref = 1;
    bc_hits++;
    return n;
}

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
            BCE(i)->ref = 1;
        bc_hits++;
        lc_dev = dev;
        lc_lba = lba;
        return 0;
    }
    if (b->bsize != 512 && b->drv >= 0) {    /* CD (blkmnt.c)            */
        if (cd_ra(dev, lba, n))
            return -1;
        lc_dev = dev;
        lc_lba = lba;
        return 0;
    }
    bc_miss++;
    max = b->drv == -1 ? 1 : drv[b->drv].maxcnt;
    if (b->bsize != 512 || !bc_n || !bc_present)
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
       Cache (main f47c7378, 24.12.2026) */
    for (k = 1; k < n; k++)
        if ((i = bc_lookup(dev, (lba + k) & ~3UL)) != BC_END &&
            (BCE(i)->valid & (1 << ((unsigned)(lba + k) & 3))))
            n = k;
    if (n > DMABUF_SIZE / 512) {
        if (hd_ra(dev, lba, n))         /* bis 16 am Stueck (blkmnt.c)   */
            goto put;
        n = DMABUF_SIZE / 512;
    }
    if (dev_read(dev, lba, n)) {
        if (n == 1 || dev_read(dev, lba, 1))    /* Fehler: einzeln nochmal */
            return -1;
        n = 1;
    }
    bc_put(dev, lba, 0, n > 1);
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

/* Vorauslesen (blkmnt.c hd_ra): n Sektoren nach phys/sel, Sektor
   sel:off in den Cache */
int __far kf_dev_read(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel)
{
    dr_phys = phys;
    dr_sel = sel;
    return dev_read(dev, lba, n);
}
void __far kf_bc_fill(int dev, unsigned long lba, unsigned sel, unsigned off, int st)
{
    far_copy(DMABUF, 0, sel, off, 512);
    bc_put(dev, lba, 0, st);
}

/* CD: Bloecke je Befehl, 0 = Treiber kann nur einzeln (blkmnt.c) */
unsigned __far kf_cdrun(int dev)
{
    int d = blk[dev].drv;
    return drv[d].used & 8 ? drv[d].maxcnt : 0;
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
                    bc_since = get_ticks();
                bc_ndirty++;
            }
            BCE(i)->dirty |= bit;
            lc_dev = dev;
            lc_lba = lba;
            return 0;
        }
    }
    if (b->drv == -1) {
        rc = fd_write(b->unit, (unsigned)lba);
    } else {
        req.cmd = DRV_WRITE;
        req.unit = b->unit;
        req.count = 1;
        req.status = DRV_ERR_IO;
        req.lba = lba;
        req.buf_phys = DMABUF_LIN;
        req.buf_sel = DMABUF;
        req.buf_off = 0;
        drv_request(b->drv);
        rc = req.status == DRV_OK ? 0 : req.status == DRV_ERR_WP ? -2 : -1;
        if (rc == -1)
            werr_bad(dev, lba);         /* der Rufer erfaehrt es selbst  */
        if (req.status == DRV_ERR_CHANGED || req.status == DRV_ERR_NOTREADY)
            blk_chg[dev] = 1;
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
    unsigned m;
    loop_sync_all();                    /* gepackte Cluster der Loops    */
    bc_flush();                         /* verzoegerte Daten zuerst      */
    fd_sync();                          /* Spurpuffer der Diskette       */
    for (dev = 1; dev < nblk; dev++) {
        if (!blk_dirty[dev] || IS_FLOPPY(dev))
            continue;
        d = blk[dev].drv;
        for (m = 0; dev < nblk; dev++)  /* je Treiber einmal          */
            if (blk[dev].drv == d && blk_dirty[dev]) {
                blk_dirty[dev] = 0;
                m |= 1U << dev;
            }
        req.cmd = DRV_FLUSH;
        req.status = DRV_ERR_IO;
        req.lba = 0;
        drv_request(d);
        if (req.status == DRV_ERR_IO)
            werr_flush(m, req.lba);
        dev = 0;                        /* von vorn: naechster Treiber */
    }
}

/* Ton (FAPI_AUDIO): kernel/audio.c (KTEXT2) */
void __far kf_aud_drvcall(int d, unsigned q)
{
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, q);
}
int __far kf_task_ses(int t) { return task[t].session; }

/* Interruptroutinen der Treiber (start.asm: irq_common) */
extern unsigned char kbd_aux;           /* start.asm: PS/2-Maus aktiv    */

/* Treiber zu seinem Datenselektor, -1 = keiner */

static int drv_of(unsigned dsel)
{
    int d;
    for (d = 0; d < NDRV; d++)
        if (drv[d].used && DRVD_SEL(d) == (dsel & ~3))
            return d;
    return -1;
}

/* DevHlp: Dienste des Kernels fuer Treiber */
unsigned char kseg_own[NKSEG];         /* Treiber + 1, der es holte (DevHlp);
                                           | 80h: eingeblendet (DH_PHYSMAP) */
static signed char mou_drv = -1;        /* Maustreiber (DH_MOUREG)        */
static signed char gfx_drv = -1;        /* Grafiktreiber (DH_GFXREG)      */

/* DH_PHYSMAP: Geraetespeicher (Video-ROM, MMU-Fenster) als Kerneldaten-
   Deskriptor - ohne Paging nur Basis und Grenze. Ab dem 386 hat der
   Deskriptor auch die Bits 24-31 der Basis (Byte 7, auf dem 286 immer 0):
   so sind PCI-Karten oberhalb von 16 MB erreichbar. -> Selektor, 0 = nichts */
static unsigned phys_map(unsigned dsel, unsigned bx, unsigned long ph)
{
    unsigned n;
    unsigned long sz = bx ? bx : 0x10000UL;
    if (!cpu_386 && ph + sz > 0x1000000UL)
        return 0;
    for (n = 0; n < NKSEG && gdt[KSEG_IDX(n)].access; n++)
        ;
    if (n == NKSEG)
        return 0;
    set_desc(KSEG_IDX(n), ph, (unsigned)(sz - 1), ACC_KDATA);
    gdt[KSEG_IDX(n)].rsv = (unsigned)(ph >> 16) & 0xFF00;
    kseg_own[n] = (unsigned char)(0x80 | (drv_of(dsel) + 1));
    return KSEG_IDX(n) * 8;
}

/* DRV_GFX an den Grafiktreiber (W32.SYS): s >= 0 = Sitzung s steht eben
   im 256-Farben-Modus vorn, s < 0 = das Bild geht gleich weg. Aus
   vgagfx.c (gfx_in/gfx_out/hw_text); der Treiber wartet nicht */
static struct drv_req greq;
void __far gfx_note(int s, unsigned w, unsigned h, unsigned pitch)
{
    int d = gfx_drv;
    if (d < 0 || !drv[d].used)
        return;
    greq.cmd = DRV_GFX;
    greq.unit = (unsigned char)(s >= 0);
    greq.count = (unsigned char)(s + 1);
    greq.status = DRV_ERR_CMD;
    greq.lba = 0x101;
    greq.blocks[0] = ((unsigned long)h << 16) | w;
    greq.blocks[1] = (8UL << 16) | pitch;
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&greq);
}

/* FAPI_DEVIOCTL (aus 6.6): das Programm nennt den Treiber beim Namen;
   der Treiber bekommt DRV_IOCTL mit dem Puffer als Fernzeiger (LDT des
   Programms ist geladen) und wartet nicht */
static struct drv_ioc dq;
static unsigned dev_ioctl(unsigned usel, unsigned p)
{
    struct fapi_devioctl __far *o = MK_FP(usel, p);
    unsigned d, k;

    if (!user_ok(usel, p, sizeof(*o), 1) || (o->len && !user_ok(usel, o->buf, o->len, 1)))
        return FAPI_ERROR;
    /* Grafik-DDI (main 6a50c5f, docs/DDI.md): fester Name fuer den mit
       DH_GFXREG angemeldeten Grafiktreiber */
    for (k = 0; k < 8 && up(o->name[k]) == "DISPLAY$"[k]; k++)
        ;
    if (k == 8 && !o->name[8]) {
        if (gfx_drv < 0)
            return FAPI_ERROR;
        d = (unsigned)gfx_drv;
        goto call;
    }
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        for (k = 0; k < 12 && o->name[k] && up(o->name[k]) == up(drv[d].name[k]); k++)
            ;
        if ((k == 12 || !o->name[k]) && (!drv[d].name[k] || drv[d].name[k] == '.'))
            break;
    }
    if (d < NDRV) {                     /* IFS-Module haben eine andere   */
        for (k = 0; drv[d].name[k] && drv[d].name[k] != '.'; k++)
            ;                           /* Anforderung                    */
        if (drv[d].name[k] == '.' && drv[d].name[k + 1] == 'I')
            d = NDRV;
    }
    if (d == NDRV)
        return FAPI_ERROR;
call:
    dq.cmd = DRV_IOCTL;
    dq.fn = o->fn;
    dq.status = DRV_ERR_CMD;
    dq.len = o->len;
    dq.off = o->buf;
    dq.sel = usel;
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&dq);
    o->len = dq.len;
    return dq.status == DRV_OK ? 0 : dq.status == DRV_ERR_NOTREADY ? FAPI_ERR_NOTREADY
                                                                  : FAPI_ERROR;
}

unsigned devhlp_dispatch(unsigned fn, unsigned dsel, unsigned bx, unsigned cx)
{
    const char __far *p;
    unsigned n;
    int d;

    if (fn >= DH_NETREG && fn <= DH_NETKICK)    /* Netzwerk (net.c)     */
        return net_devhlp(fn, drv_of(dsel), dsel, bx, cx);
    switch (fn) {
    case DH_SETIRQ:
        if (irq_set(drv_of(dsel), bx, cx))      /* pci.c                 */
            return 1;
        bx &= 15;
        pic_mask &= ~(1u << bx);
        if (bx >= 8)
            pic_mask &= ~4u;            /* Kaskade zum zweiten PIC       */
        pic_update();
        return 0;
    case DH_UNSETIRQ:
        n = irq_unset(drv_of(dsel), bx);
        if (n == 0) {
            pic_mask |= 1u << bx;
            pic_update();
        }
        return n & 1;
    case DH_PROCBLOCK:
        d = drv_of(dsel);
        return proc_block(((unsigned long)(d & 0xFF) << 16) | bx, cx);
    case DH_PROCRUN:
        d = drv_of(dsel);
        return proc_run(((unsigned long)(d & 0xFF) << 16) | bx);
    case DH_MOUREG:
        mou_drv = (signed char)drv_of(dsel);
        vio_mou_reg(bx);
        return 0;
    case DH_MOUEVENT:
        bx &= 0xFF;                     /* Rad nur mit DH_MOUEVENT2      */
        /* fallthrough */
    case DH_MOUEVENT2:
        vio_mou_event(bx, (int)cx, (int)devhlp_dx);
        return 0;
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
    case DH_BLKWRITE:                   /* IFS-Module schreiben (HPFS)   */
        return blk_write((int)bx, ((unsigned long)devhlp_dx << 16) | cx) ? 1 : 0;
    case DH_VERSION:                    /* 6.7: DHV_*                    */
        return bx == DHV_KERNEL ? FAPI_VERSION : bx == DHV_DDI ? DRV_VERSION : 0xFFFF;
    case DH_PUTS:
        p = MK_FP(dsel, bx);
        for (n = 0; n < 200 && p[n]; n++)
            ;
        vio_tty(boot_session, dsel, bx, n);
        klog(dsel, bx, n);
        return 0;
    case DH_FPUEMU:                     /* x87-Emulator (EMU387.SYS)     */
        return emu_reg(dsel, bx, cx);
    case DH_PHYSMAP:                    /* Geraetespeicher einblenden    */
        return phys_map(dsel, bx, ((unsigned long)devhlp_dx << 16) | cx);
    case DH_GFXFG:                      /* Grafik vorn (W32.SYS)         */
        if (current < 0)                /* BX = 1: Sitzung + 1 immer      */
            return 0;
        return bx || gfx_isfg(task[current].session) ? task[current].session + 1 : 0;
    case DH_GFXREG:                     /* Grafiktreiber (gfx_note)      */
        gfx_drv = bx ? (signed char)drv_of(dsel) : -1;
        return 0;
    case DH_KLOG:                       /* nur ins Protokoll (DMESG)     */
        klog(dsel, bx, cx > 200 ? 200 : cx);
        return 0;
    case DH_TICKS:
        return (unsigned)get_ticks();
    case DH_DELAY:
        delay_ticks(bx);
        return 0;
    case DH_CPTAB:                      /* Unicode-Tabelle der Codepage  */
    {
        unsigned short __far *t = cp_tab(); /* (Sitzung des Aufrufers)   */
        return bx ? FP_OFF(t) : FP_SEG(t);
    }
    case DH_UNINOTE:                    /* Unicode-Original eines Namens */
        uni_note_ext(dsel, bx, cx, devhlp_dx);
        return 0;
    case DH_PAGES:                      /* freier Speicher (TCPIP.SYS)    */
        if (bx != 2)
            return FAPI_ERROR;
        return mem_kb3((unsigned long __far *)MK_FP(dsel, devhlp_dx));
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
    case DH_AUDREG:                     /* BX = 1: nur fragen (wie 6.8)  */
        if (bx == 1)
            return aud_other(drv_of(dsel));
        return aud_reg(drv_of(dsel));
    case DH_BIOSDISK:
        if (bx > 1 || bx >= bios_hdcount)
            return 1;
        for (n = 0; n < 16; n++)
            ((unsigned char __far *)MK_FP(dsel, cx))[n] = bios_fdpt[bx * 16 + n];
        return 0;
    case DH_CLAIM:                      /* 5.x: keine Belegungsliste, nur */
        return bx == RES_PCI ? pci_claim(drv_of(dsel), cx) : 0; /* PCI    */
    case DH_PCIFIND:                    /* pci.c, ohne PCI FFFFh bzw. 1  */
    case DH_PCICLASS:
    case DH_PCIREAD:
    case DH_PCIWRITE:
        return pci_devhlp(fn, dsel, bx, cx, devhlp_dx);
    }
    return 0xFFFF;
}

/* nachgeladene Dateisysteme (IFS=): Treiberplatz und Medienklassen */
#define NIFSMOD 4                       /* ISO9660, HPFS, ...             */
struct ifsmodent ifsmod[NIFSMOD];
int nifsmod;

/* Treiber d ist weg (entladen oder INIT gescheitert): alles zurueck, was
   er ueber DevHlp angemeldet oder geholt hat, dann sein Platz (wie main,
   9291bcfa: vorher blieben nach gescheitertem INIT IRQ-Routine und
   Segmente stehen und zeigten in freien Speicher) */
static void drv_drop(int d)
{
    unsigned long b;
    int k;

    for (k = 3; k < 16; k++)            /* IRQ, falls noch eingehaengt   */
        if (irq_unset(d, k) == 0) {
            pic_mask |= 1u << k;
            pic_update();
        }
    pci_drop(d);
    if (gfx_drv == d)
        gfx_drv = -1;
    for (k = 0; k < NKSEG; k++)         /* DMA-Puffer, Kernelsegmente    */
        if (kseg_own[k] == (0x80 | (d + 1))) {
            gdt[KSEG_IDX(k)].access = 0;        /* nur eingeblendet      */
            kseg_own[k] = 0;
        } else if (kseg_own[k] == d + 1) {
            struct desc *g = &gdt[KSEG_IDX(k)];
            b = (unsigned long)g->base_lo | ((unsigned long)g->base_hi << 16);
            mem_free((unsigned)(b >> 8), (unsigned)(((unsigned long)g->limit + MEM_UNIT) >> 8));
            g->access = 0;
            kseg_own[k] = 0;
        }
    aud_gone(d);
    if (mou_drv == d) {
        vio_mou_unreg();
        mou_drv = -1;
    }
    net_drop(d);
    mem_free(drv[d].unit, drv[d].cnt);
    if (drv[d].cunit)
        mem_free(drv[d].cunit, drv[d].ccnt);
    gdt[DRVC_IDX(d)].access = 0;
    gdt[DRVC_IDX(d) + 1].access = 0;
    drv[d].used = 0;
}

/* Treiber oder IFS-Modul laden und initialisieren;
   -> Anzahl Einheiten (IFS: 1) oder -1 */
static unsigned ld_new;                 /* Bit n: Blockgeraet n neu       */
static int load_driver(const char *line, int is_ifs)
{
    static char path[IFS_PATHLEN], canon[IFS_PATHLEN];
    struct fx_header h;
    unsigned long base, seg;
    unsigned u, n, entry;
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
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, err == EXEC_ERR_NOTFOUND ? ": nicht gefunden\n" :
                                err == EXEC_ERR_NOMEM ? ": kein Speicher\n" :
                                                        ": kein Treiber\n");
        return -1;
    }
    if (!(h.flags & FX_FLAG_DRIVER) && ld_cu && !ld_shared)
        mem_free(ld_cu, ld_cn);         /* Programm (V2) statt Treiber   */
    if (!(h.flags & FX_FLAG_DRIVER))
        ld_cu = 0;
    /* Kopf am Anfang des Codes: "DRV1", Einsprung (FX 2: eigener Code) */
    if (!(h.flags & FX_FLAG_DRIVER) || rd16(SCRATCH2, 0) != 0x5244 ||
        rd16(SCRATCH2, 2) != 0x3156 || (entry = rd16(SCRATCH2, 4)) >= h.image_size) {
        mem_free(u, n);
        if (ld_cu)
            mem_free(ld_cu, ld_cn);
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, ": kein Treiber\n");
        return -1;
    }
    base = (unsigned long)u << 8;
    if (ld_cu)                          /* FX 2: Code in eigenem Speicher */
        set_desc(DRVC_IDX(d), (unsigned long)ld_cu << 8, h.code_size - 1, ACC_KCODE);
    else
        set_desc(DRVC_IDX(d), base, (unsigned)(seg - 1), ACC_KCODE);
    set_desc(DRVC_IDX(d) + 1, base, (unsigned)(seg - 1), ACC_KDATA);
    drv[d].used = 1;
    for (k = 0, j = 0; path[k]; k++)                /* Name ohne Pfad    */
        if (path[k] == '\\' || path[k] == ':')
            j = k + 1;
    scopy(drv[d].name, path + j, sizeof(drv[d].name));
    drv[d].entry = entry;
    drv[d].unit = u;
    drv[d].cnt = n;
    drv[d].cunit = ld_cu;
    drv[d].ccnt = ld_cn;

    req.cmd = DRV_INIT;
    req.status = DRV_ERR_NODEV;
    req.units = 0;
    req.count = 0;
    req.base = base;
    req.buf_phys = DMABUF_LIN;
    req.buf_sel = DMABUF;
    req.buf_off = 0;
    req.devhlp_off = (unsigned)devhlp_entry;
    req.devhlp_sel = KCODE;
    for (k = 0; k < DRV_MAXUNITS; k++)
        req.bsize[k] = 0;
    scopy(req.args, args, sizeof(req.args));
    drv_request(d);

    if (req.status != DRV_OK || (req.units == 0 && is_ifs)) {
        /* nichts gefunden: Treiber wieder entfernen (DRV_OK mit 0
           Einheiten: Treiber ohne Blockgeraete, z. B. MOUSE.SYS) */
        drv_drop(d);
        vio_kputs(boot_session, "  ");
        vio_kputs(boot_session, path);
        vio_kputs(boot_session, is_ifs ? ": Initialisierung fehlgeschlagen\n"
                                       : ": kein Ger\x84t gefunden\n");
        return 0;
    }
    if (ld_cu && req.buf_off && req.buf_off < h.code_size) {  /* FX 2:  */
        unsigned keep = UNITS((unsigned long)req.buf_off);  /* nur Code  */
        set_desc(DRVC_IDX(d), (unsigned long)ld_cu << 8, req.buf_off - 1, ACC_KCODE);
        if (keep < ld_cn) {
            mem_free(ld_cu + keep, ld_cn - keep);
            drv[d].ccnt = keep;
        }
    } else if (!ld_cu && req.buf_off && req.buf_off < seg) {  /* Startcode weg (aus 6.4): */
        unsigned keep = UNITS((unsigned long)req.buf_off);  /* dcrt0 meldet  */
        set_desc(DRVC_IDX(d), base, req.buf_off - 1, ACC_KCODE);  /* ITEXT   */
        set_desc(DRVC_IDX(d) + 1, base, req.buf_off - 1, ACC_KDATA);
        if (keep < n) {
            mem_free(u + keep, n - keep);
            n = keep;
            drv[d].cnt = n;
        }
    }
    drv[d].maxcnt = req.count & 0x3F ? req.count & 0x3F : 1;
    if (req.count & DRV_CNT_CDRUN)
        drv[d].used |= 8;
    if (req.count & DRV_CNT_WMULTI)
        drv[d].used |= 4;               /* WRITE mit count Bloecken      */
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
        blk[j].bsize = (req.bsize[k] & 0x0FFF) ? req.bsize[k] & 0x0FFF : 512;  /* Bits 12-14: Sperrgruppe (6.0) */
        blk[j].rem = (unsigned char)(req.bsize[k] >> 15);
    }
    return req.units;
}

/* Startpartition unter den eingehaengten Laufwerken: gleicher Startsektor
   und gleiche Seriennummer wie der Bootsektor, den das BIOS geladen hat */
static int find_boot_vol(void)
{
    int d;
    for (d = 2; d < NDRIVE; d++) {
        if (boot_hpfs == 4) {           /* Setup-CD: PVD (Block 16) wie im */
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
        if (vol[d].used && (vol[d].drv == &fat_driver || vol[d].drv == &mod_driver) &&
            vol[d].start == boot_hidden && blk_read(vol[d].blk, vol[d].start) == 0 &&
            rd16(DMABUF, 39) == (unsigned)boot_serial &&
            rd16(DMABUF, 41) == (unsigned)(boot_serial >> 16))
            return d;
    }
    return -1;
}

/* ---- Start ------------------------------------------------------------- */
/* CONFIG.SYS bis 16 KB (vorher 512 Byte in DGROUP, dann 4 KB, bis
   15.12.2026 8 KB in DGROUP - eine laengere Datei wird mit Meldung ganz
   uebergangen) in einem Kernelsegment, das nach dem Lesen der letzten
   Zeile wieder frei wird (wie main e91a3ec; DGROUP ist knapp) */
#define CFG_MAX 16384
static unsigned cfg_sel;

static void cfg_release(void)
{
    struct desc *d;
    if (!cfg_sel)
        return;
    d = &gdt[cfg_sel >> 3];
    mem_free((unsigned)((((unsigned long)d->base_hi << 16) | d->base_lo) >> 8),
             (unsigned)((CFG_MAX + MEM_UNIT - 1) >> 8));
    d->access = 0;
    cfg_sel = 0;
}

/* Datei vom Startlaufwerk nach cfg_sel:0 lesen; -> Laenge oder -1 */
static int read_cfg(const char *name)
{
    struct ifs_file f;
    if (ifs_open(sys_drive, name, &f))
        return -1;
    if (f.size > CFG_MAX) {             /* sonst still ohne Treiber      */
        vio_kputs(boot_session, "\xFE CONFIG.SYS gr\x94\xE1" "er als 16 KB - \x81" "bergangen\n");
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

/* naechste Zeile aus CONFIG.SYS: REM und Leerzeilen zaehlen nicht */
static int next_line(unsigned *p, unsigned len, char *out)
{
    const char __far *startup = (const char __far *)((unsigned long)cfg_sel << 16);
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
    return 0;
}

static const char *exec_err(int e)
{
    switch (e) {
    case EXEC_ERR_NOTFOUND: return "nicht gefunden";
    case EXEC_ERR_NOMEM:    return "kein Speicher";
    case EXEC_ERR_FORMAT:   return "kein FAPI-Programm";
    }
    return "keine Task frei";
}

/* ---- Bruecke zu nachgeladenen Dateisystemen (mod_driver: modfs.c) --- */
struct ifs_req ireq;

void __far kt_modreq(int d)             /* Modul d mit ireq rufen         */
{
    drv_call(DRVC_SEL(d), DRVD_SEL(d), drv[d].entry, (unsigned)&ireq);
}

/* CD-Laufwerke bekommen Buchstaben, wenn ein IFS-Modul CDs kann. Der
   Datentraeger wird erst beim Zugriff geprueft (er kann fehlen/wechseln). */
static void cd_drives(void)
{
    int dev, m;

    for (dev = 1; dev < nblk && nd_free() && next_drive < PRE_DRIVE; dev++) {
        if (blk[dev].bsize != 2048)
            continue;
        for (m = 2; m < NDRIVE && !(vol[m].used && vol[m].blk == dev &&
                                    vol[m].drv == &mod_driver); m++)
            ;
        if (m < NDRIVE)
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
   und auflisten (aus 6.1). Meldungen von Kernel und Treiber gehen in die
   Sitzung des Aufrufers; die Kernelsperre haelt der Aufruf ohnehin. */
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
    for (x = 2; x < NDRIVE; x++)
        if ((vol[x].used || vol[x].present) && !IS_PRE(x) &&
            (ifs ? vol[x].drv == &mod_driver && vol[x].mod == d
                 : blk[vol[x].blk].drv == d))
            m |= 1UL << x;
    return m;
}

/* geladener Treiber mit diesem Namen ("SB16.SYS", auch ohne Endung) */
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
static unsigned drv_unload(int d)
{
    unsigned long m = drv_mask(d);
    int x, k, mi = drv_ifs(d);
    unsigned f;

    if ((f = drives_busy(m, mi < 0 ? d : -1)) != 0)
        return f;
    if (net_inuse(d))                   /* Karte, an der TCPIP.SYS haengt */
        return FAPI_ERR_INUSE;
    if (aud_busy(d))
        return FAPI_ERR_INUSE;
    for (x = 2; x < NDRIVE; x++)        /* Sauber-Bit, alles auf die Platte */
        if (((m >> x) & 1) && vol[x].drv == &fat_driver)
            ifs_clean(x);
    blk_flush();
    if (mi < 0) {                       /* Treiber: Hardware anhalten    */
        req.cmd = DRV_DEINIT;
        req.status = DRV_ERR_CMD;
        drv_request(d);
        if (req.status != DRV_OK)
            return FAPI_ERR_NOTREADY;   /* kennt DRV_DEINIT nicht        */
    } else {                            /* IFS-Modul: Platz in ifsmod    */
        nifsmod--;
        ifsmod[mi].drv = ifsmod[nifsmod].drv;
        ifsmod[mi].classes = ifsmod[nifsmod].classes;
    }
    for (x = 2; x < NDRIVE; x++)
        if ((m >> x) & 1)
            vol_drop(x);
    for (k = 1; k < nblk; k++)          /* Luecken; load_driver fuellt sie */
        if (blk[k].drv == d && mi < 0) {
            bc_drop_dev(k);
            blk[k].drv = NDRV;
            blk[k].bsize = 0;
            blk[k].blocks = 0;
            blk[k].rem = 0;
            blk_nm[k] = blk_chg[k] = 0;
        }
    drv_drop(d);
    return 0;
}

/* Laufwerke m (Bitmaske) unbenutzt? 0 = ja, sonst FAPI_ERR_*; d >= 0:
   auch ganze Platten dieses Treibers (DosOpenDisk) */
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
        if (task[k].state != T_FREE && ((m >> task[k].drive) & 1))
            return FAPI_ERR_INUSE;
    for (x = 0; x < NDRIVE; x++)
        if ((subst_drv[x] >= 0 && ((m >> subst_drv[x]) & 1)) ||
            (join_drv[x] >= 0 && (((m >> join_drv[x]) & 1) || ((m >> x) & 1))))
            return FAPI_ERR_INUSE;
    return 0;
}

/* ufs.c (KTEXT2): Laufwerk in Benutzung, Kernelsegment freigeben */
unsigned __far kf_drv_busy(int d) { return drives_busy(1UL << d, -1); }

/* rb_vacate (rbox.c): ein Schritt Speicher schaffen wie mem_get, n > 0
   Einheiten am Stueck gesucht -> 1, wenn sich etwas getan hat */
unsigned __far kf_mem_shrink(unsigned n)
{
    return (n && seg_compact(n)) || code_drop() || seg_out();
}
unsigned __far kf_mem_free_kb(void) { return mem_free_kb(); }

void __far kf_kseg_free(unsigned sel)
{
    struct desc *g = &gdt[sel >> 3];
    unsigned long b = (unsigned long)g->base_lo | ((unsigned long)g->base_hi << 16);
    mem_free((unsigned)(b >> 8), (unsigned)(((unsigned long)g->limit + MEM_UNIT) >> 8));
    g->access = 0;
}

/* ---- Loop-Laufwerke (5.4, aus 6.1): Datei als Blockgeraet ------------ */
static char lp_buf[FAPI_PATHLEN], lp_canon[IFS_PATHLEN];

static unsigned long loop_mask(int dev)
{
    unsigned long m = 0;
    int x;
    for (x = 2; x < NDRIVE; x++)
        if ((vol[x].used || vol[x].present) && vol[x].blk == dev)
            m |= 1UL << x;
    return m;
}

static void kseg_drop(unsigned sel)     /* Kernelsegment wieder frei    */
{
    struct desc *g = &gdt[sel >> 3];
    unsigned long b = (unsigned long)g->base_lo | ((unsigned long)g->base_hi << 16);
    mem_free((unsigned)(b >> 8), (unsigned)(((unsigned long)g->limit + MEM_UNIT) >> 8));
    g->access = 0;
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
            kseg_drop(loop_fr[k]);
            loop_fr[k] = 0;
        }
}

/* Datei lp_buf als Loop-Laufwerk einhaengen; a3 = Laufwerk | LOOP_RO */
static unsigned loop_att(unsigned a3)
{
    unsigned long m;
    int d, k, dev, old;
    unsigned r;

    if (resolve(current, lp_buf, &d, lp_canon) || dev_name(lp_canon))
        return FAPI_ERROR;
    if (open_for_write(d, lp_canon))
        return FAPI_ERR_INUSE;
    if ((k = of_alloc()) < 0)
        return FAPI_ERR_FULL;
    files[k].owner = -1;                /* gehoert dem Kernel, nicht dem Task */
    if (ifs_open(d, lp_canon, &files[k].f)) {
        files[k].refs = 0;
        return FAPI_ERROR;
    }
    far_copy(FP_SEG(files), FP_OFF(files[k].path), KDATA, (unsigned)lp_canon, IFS_PATHLEN);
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

static unsigned loop_glue(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    struct fapi_loopinfo __far *li;
    unsigned long m;
    int k, dev;
    unsigned r;

    if (a1 == LOOP_BOOTLATE) {          /* nach AUTOCHECK (CMD /P): RUN= */
        r = boot_late ? 0 : FAPI_ERROR;
        boot_late = 0;
        return r;
    }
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
    if (a1 == LOOP_DETACH) {
        if (a2 >= NDRIVE || !vol_present(a2) || blk[dev = vol[a2].blk].drv != DRV_LOOP)
            return FAPI_ERROR;
        m = loop_mask(dev);
        if ((r = drives_busy(m, -1)) != 0)
            return r == FAPI_ERR_DENIED ? FAPI_ERR_INUSE : r;
        loop_undo(dev, m);
        return 0;
    }
    if (a1 != LOOP_ATTACH || user_str(usel, a2, lp_buf, FAPI_PATHLEN))
        return FAPI_ERROR;
    return loop_att(a3);
}

/* LOOP=[X:,]Datei[,/RO] aus CONFIG.SYS (LOOP1..LOOP4 in der System-
   umgebung) beim Start einhaengen */
static void loop_boot(void)
{
    static char nm[] = "LOOP1";
    char *p, *q;
    int i;
    unsigned a3, r;

    for (nm[4] = '1'; nm[4] <= '4'; nm[4]++) {
        if ((i = env_find(-1, nm, 5)) < 0)
            continue;
        fscopy((char __far *)lp_buf, MK_FP(env_sel, env_off(-1) + i + 6), FAPI_PATHLEN);
        p = lp_buf;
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
        for (q = lp_buf; (*q = *p) != 0; q++, p++)
            ;                           /* Pfad an den Anfang          */
        vio_kputs(boot_session, "\xFE LOOP ");
        vio_kputs(boot_session, lp_buf);
        r = loop_att(a3);
        if (r < FAPI_ERR_FIRST) {
            static char dl[] = " -> X:\n";
            dl[4] = (char)('A' + r);
            vio_kputs(boot_session, dl);
        } else
            vio_kputs(boot_session, ": geht nicht\n");
    }
}

unsigned __far part_rescan(int dev);    /* blkmnt.c                       */

static unsigned drv_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    static unsigned char busy;
    static char dl_buf[FAPI_ARGLEN];
    int d, k, old, n;
    unsigned i;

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
    if (a1 == DRVL_RESCAN) {            /* Partitionstabelle neu einlesen */
        if ((d = disk_blk(a2)) < 0)
            return FAPI_ERROR;
        if (busy)
            return FAPI_ERR_INUSE;
        for (k = 1; k < NFILE; k++)     /* noch gesperrt (DosOpenDisk)?  */
            if (files[k].refs && files[k].kind == OF_DASD && files[k].pipe &&
                files[k].f.attr == DASD_DISK && files[k].f.drive == d)
                return FAPI_ERR_INUSE;
        busy = 1;
        i = part_rescan(d);
        busy = 0;
        return i;
    }
    if (user_str(usel, a2, dl_buf, FAPI_ARGLEN))
        return FAPI_ERROR;
    if (busy)
        return FAPI_ERR_INUSE;
    if (a1 == DRVL_UNLOAD) {
        if ((d = drv_byname(dl_buf)) < 0)
            return FAPI_ERROR;
        busy = 1;
        i = drv_unload(d);
        busy = 0;
        return i;
    }
    if (a1 != DRVL_LOAD)
        return FAPI_ERROR;
    for (i = 0, k = 0; dl_buf[i] && dl_buf[i] != ' '; i++)   /* Dateiname */
        if (dl_buf[i] == '\\' || dl_buf[i] == ':')
            k = (int)i + 1;
    if (drv_byname(dl_buf + k) >= 0)
        return FAPI_ERR_EXIST;
    for (d = 0; d < NDRV && drv[d].used; d++)
        ;
    if (d == NDRV || ((a3 & DRVL_IFS) && nifsmod == NIFSMOD))
        return FAPI_ERR_FULL;
    busy = 1;
    old = boot_session;
    boot_session = task[current].session;
    next_drive = 2;                     /* Luecken von DEVLOAD /U zuerst */
    n = load_driver(dl_buf, a3 & DRVL_IFS);
    if (n > 0)
        aud_mixset();                   /* gemerkte Lautstaerken          */
    if (n > 0 && !(a3 & DRVL_IFS))
        for (k = 1; k < nblk; k++)
            if (ld_new & (1u << k))
                mount_disk(k);
    if (n > 0 && (a3 & DRVL_IFS))
        mount_mods();                   /* Partitionen fuer das Modul    */
    if (n > 0)
        cd_drives();
    boot_session = old;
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
/* NAME=Wert mehrfach (LOOP=, RUN=): als NAMEn=Wert (n = 1, 2, ...) in
   die Systemumgebung; v zeigt hinter das '=' in line, pl = Laenge von NAME */
#define NRUN 8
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

/* RUN= aus CONFIG.SYS (aus 6.3): Programme losgeloest starten wie bei
   OS/2 - ohne Tastatur, Ein- und Ausgabe NUL, kein Elternteil; Name ohne
   Pfad wird im Stamm, in \DOS\COMMAND, \DOS und \DOS\SYSTEM des
   Startlaufwerks gesucht */
static void run_boot(int s0)
{
    static char nm[] = "RUN1";
    static const char *const dirs[] = { "", "\\DOS\\COMMAND\\", "\\DOS\\", "\\DOS\\SYSTEM\\" };
    static char rb[14 + FAPI_ARGLEN];
    char *c;
    int i, t, k, j, n;

    for (nm[3] = '1'; nm[3] <= '0' + NRUN; nm[3]++) {
        if ((i = env_find(-1, nm, 4)) < 0)
            continue;
        t = -EXEC_ERR_NOTFOUND;         /* ohne Pfad: Stamm, \DOS\COMMAND */
        for (k = 0; k < 4 && t == -EXEC_ERR_NOTFOUND; k++) {
            scopy(rb, dirs[k], 14);
            for (n = 0; rb[n]; n++)
                ;
            c = rb + n;
            fscopy((char __far *)c, MK_FP(env_sel, env_off(-1) + i + 5), FAPI_ARGLEN);
            for (j = 0; c[j] && c[j] != ' ' && c[j] != '\\' && c[j] != ':'; j++)
                ;
            if (k && (c[j] == '\\' || c[j] == ':'))
                break;                  /* mit Pfad: nur so               */
            exec_nocon = 1;
            t = task_create(rb, s0, -1, -1);
        }
        exec_nocon = 0;
        if (t == -EXEC_ERR_NOTFOUND && (sys_drive < 2 || boot_hpfs == 4))
            continue;                   /* Setup-Medium: liegt auf einer  */
        vio_kputs(s0, "\xFE RUN=");     /* spaeteren Diskette             */
        vio_kputs(s0, c);
        if (t < 0) {
            vio_kputs(s0, " - ");
            vio_kputs(s0, exec_err(-t));
            vio_kputs(s0, "\n");
            continue;
        }
        vio_kputs(s0, "\n");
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

static char protshell[FAPI_ARGLEN] = "CMD.EXE /P";   /* PROTSHELL=   */

static int kw(const char *l, const char *k)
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

void k_hlt(void);
#pragma aux k_hlt = "sti" "hlt";

/* Zeile doppelt? Treibernummer + 1, 0 = nein (blkmnt.c, KTEXT3) */
int __far cfg_dup(const char __far *v, int disk);
void __far boot_disk(int ses);

/* fuer blkmnt.c (KTEXT3): cfg_drvpath, cfg_hpfs_mod */
int __far kf_boot_vol(void) { return find_boot_vol(); }
int __far kf_load_driver(const char *l, int ifs) { return load_driver(l, ifs); }
void __far kf_cd_drives(void) { cd_drives(); }

static void config_sys(void)
{
    static char line[FAPI_ARGLEN];
    static const char *const quiet[] = {
        "STACKS", "FCBS", "BREAK", "LASTDRIVE", "DOS", "SHELL", "COUNTRY",
        "INSTALL", "INSTALLHIGH", "NUMLOCK", "SWITCHES", "SET", "MENUITEM",
        "MENUDEFAULT", "MENUCOLOR", "SUBMENU", "INCLUDE", "DRIVPARM", 0
    };
    unsigned p, n;
    int size, dev0, i, pass, hp_auto = 0;
    char *v;

    cfg_wait(boot_session);             /* F5/F8 (k2misc.c)              */
    size = read_cfg("\\CONFIG.SYS");
    if (size < 0)
        return;
    if (cfg_hpfs_mod(boot_session, cfg_sel, size, line))  /* HPFS-Modul vor */
        hp_auto = cfg_dup(line, 0);                       /* den Treibern   */
    for (pass = 0; pass < 2; pass++)    /* erst BASEDEV=, dann der Rest  */
    for (p = 0; next_line(&p, (unsigned)size, line); ) {
        if (line[0] == ';' || cfg_skip(line, pass, boot_session))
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
            if (kw(line, "SET")) {
                while (*++nm == ' ' || *nm == '\t')
                    ;
                while (*nm && k2 < sizeof(ent) - 2)
                    ent[k2++] = *nm++;
                ent[k2++] = '=';
                scopy(ent + k2, v, sizeof(ent) - k2);
                if (env_set(-1, ent))
                    vio_kputs(boot_session, "\xFE CONFIG.SYS: Umgebung voll\n");
                continue;
            }
        }
        line[i] = 0;                    /* "DEVICEHIGH /L:1 " -> Wort   */
        if (kw(line, "DEVICE") || kw(line, "DEVICEHIGH") || !pass) {
            while (*v == '/' || (up(v[0]) == 'S' && up(v[1]) == 'I' && up(v[2]) == 'Z' &&
                                 up(v[3]) == 'E' && v[4] == '=')) {
                while (*v && *v != ' ')             /* /L:1,1234 SIZE=... */
                    v++;
                while (*v == ' ')
                    v++;
            }
            vio_kputs(boot_session, pass ? "\xFE DEVICE=" : "\xFE BASEDEV=");
            vio_kputs(boot_session, v);
            vio_kputs(boot_session, "\n");
            dev0 = nblk;
            if (cfg_dup(v, 1))          /* Plattentreiber doppelt        */
                vio_kputs(boot_session, "  schon geladen\n");
            else if (load_driver(cfg_drvpath(v), 0) > 0)
                for (i = dev0; i < nblk; i++)
                    mount_disk(i);
        } else if (kw(line, "IFS")) {
            i = cfg_dup(v, 0);
            if (i && i == hp_auto)      /* beim HPFS-Start schon selbst  */
                continue;               /* geladen: Zeile still (Nutzer) */
            vio_kputs(boot_session, "\xFE IFS=");
            vio_kputs(boot_session, v);
            vio_kputs(boot_session, "\n");
            if (i)
                vio_kputs(boot_session, "  schon geladen\n");
            else
                load_driver(cfg_drvpath(v), 1);
        } else if (kw(line, "FILES")) {
            n = num_arg(v);
            nfiles = n < 8 ? 8 : n > 219 ? 219 : n;   /* < 64 KB */
        } else if (kw(line, "AUTOCHECK")) {     /* wie OS/2 /AUTOCHECK:  */
            static char ac[40];
            scopy(ac, "AUTOCHECK=", sizeof(ac));
            scopy(ac + 10, *v ? v : "-", sizeof(ac) - 10);
            env_set(-1, ac);
        } else if (kw(line, "LOOP")) {         /* LOOP=[X:,]Datei[,/RO]   */
            static unsigned char loop_cn;      /* -> LOOP1..LOOP4 in der  */
            cfg_nth(line, v, 4, &loop_cn, 4);  /*    Systemumgebung       */
        } else if (kw(line, "RUN")) {          /* RUN=Programm [Arg.] wie */
            static unsigned char run_cn;       /* OS/2 -> RUN1..RUN8      */
            cfg_nth(line, v, 3, &run_cn, NRUN);
        } else if (kw(line, "SWAPPATH")) {     /* wie OS/2 (5.4)         */
            scopy(swappath, v, sizeof(swappath));
            if (!swappath[0])
                swappath[0] = ' ';
        } else if (kw(line, "MEMMAN")) {       /* wie OS/2: NOSWAP = Code bleibt */
            for (i = 0; v[i]; i++)
                if (up(v[i]) == 'N' && up(v[i + 1]) == 'O' && up(v[i + 2]) == 'S')
                    mem_noswap = 1;
        } else if (kw(line, "PROTSHELL")) {
            scopy(protshell, v, sizeof(protshell));
        } else if (kw(line, "BUFFERS")) {
            n = num_arg(v);
            nbuffers = n < 1 ? 1 : n > 99 ? 99 : n;
        } else if (kw(line, "CACHE")) {        /* CACHE=1024[,5]         */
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
        } else if (rb_cfg(line, v)) {          /* 5.1: RBSLICE=, RBRESET=, */
                                                /* PROTECTONLY= (rbox.c)    */
        } else if (kw(line, "COUNTRY")) {      /* nnn[,cp[,datei]]        */
            static char cv[12] = "COUNTRY=";
            unsigned n = 0;
            for (i = 0; v[i] >= '0' && v[i] <= '9' && i < 3; i++)
                n = n * 10 + (unsigned)(v[i] - '0');
            if (n) {                            /* fuer Programme (country.h) */
                cv[8] = (char)('0' + n / 100 % 10);
                cv[9] = (char)('0' + n / 10 % 10);
                cv[10] = (char)('0' + n % 10);
                env_set(-1, cv);
            }
        } else if (kw(line, "CODEPAGE")) {     /* 850,437 wie OS/2        */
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
        } else if (kw(line, "LONGNAMES")) {    /* AUTO, VFAT, EA          */
            lfn_cfg = (up(v[0]) == 'V') ? 1 : (up(v[0]) == 'E') ? 2 : 0;
        } else {
            for (i = 0; quiet[i] && !kw(line, quiet[i]); i++)
                ;
            if (!quiet[i]) {
                vio_kputs(boot_session, "\xFE CONFIG.SYS: unbekannt: ");
                vio_kputs(boot_session, line);
                vio_kputs(boot_session, "\n");
            }
        }
    }
    cfg_release();
    boot_disk(boot_session);            /* Startplatte an anderem Controller? */
    fat_lfncfg();                       /* LONGNAMES= gilt auch fuer BASEDEV= */
    mount_mods();                       /* Partitionen fuer IFS-Module   */
    cd_drives();
}

/* Laufwerke mit ihren endgueltigen Buchstaben anzeigen (nach vol_move) */
static int fd_ok;

/* Laufwerksliste: blkmnt.c (KTEXT3) */
const char __far * __far kf_drv_name(int d) { return drv[d].name; }
int __far kf_drv_used(int d) { return drv[d].used; }

void kmain(void)
{
    char line[FAPI_ARGLEN], num[6];
    unsigned k, pc;
    int s0, t, i;

    pic_pit_init();
    if (fpu_ok) {                       /* 287: Protected Mode, IRQ 13 frei */
        fpu_pm_init();
        pic_mask &= ~((1u << 13) | 4u);
        pic_update();
    }

    /* 286-Deskriptoren haben 24 Bit Basis: mehr als 16 MB gibt es fuer
       AT-DOS 5.0 nicht, auch wenn ein 486 mit 128 MB darunter steckt */
    if (mem_conv_kb > 640)
        mem_conv_kb = 640;
    if (mem_ext_kb > 15360 || !a20_ok)
        mem_ext_kb = a20_ok ? 15360 : 0;
    /* frei ab dem Ende der Kernel-Daten (Code und Daten liegen ab 10000h);
       liegt der Kernel ueber 1 MB, ab 10000h und dort der Kernelbereich
       belegt. Vorgeladene Treiber bei 80000h (preload.c) erst nach
       CONFIG.SYS freigeben: bis dahin endet der konventionelle Speicher
       dort */
    pc = (npre && pre_seg == 0x8000) ? 512 : mem_conv_kb;
    if (kmoved) {
        mem_init(0x10000UL / MEM_UNIT, pc, mem_ext_kb);
        mem_reserve(MEM_HIGH_START, (unsigned)(KMOVE_BASE / MEM_UNIT)); /* HMA */
        mem_reserve((unsigned)(KMOVE_BASE / MEM_UNIT),
                    (unsigned)((KDATA_LIN + kdata_size + MEM_UNIT - 1) / MEM_UNIT));
    } else
        mem_init((unsigned)((KDATA_LIN + kdata_size + MEM_UNIT - 1) / MEM_UNIT),
                 pc, mem_ext_kb);
    ldt_init();                         /* LDTs aller Tasks (5.6)     */
    for (i = 0; i < NDRIVE; i++)        /* vor dem ersten resolve()   */
        subst_drv[i] = -1;
    /* SUBST- und JOIN-Pfade teilen sich ein Kernelsegment */
    subst_sel = kseg_alloc((unsigned long)KLOG_OFF + KLOG_SIZE);  /* + Protokoll */
    pn_ksel = subst_sel;
    for (i = 0; i < NDRIVE; i++)
        join_drv[i] = -1;
    join_sel = subst_sel;
    for (i = 0; i < NTASK; i++)
        dcwd_clear(i);

    s0 = vio_open("SYSTEM");
    if (s0 < 0)
        panic("Kein Speicher fuer die erste Sitzung.");
    boot_session = s0;
    vio_focus(s0);
    outb(0x3D4, 0x0A); outb(0x3D5, 0x0D);       /* Cursor: Unterstrich   */
    outb(0x3D4, 0x0B); outb(0x3D5, 0x0E);

    vio_kputs(s0, "AT-DOS " ATDOS_VER " - 80286 Protected Mode\n");
    vio_kputs(s0, a20_ok ? "\xFE A20 frei, " : "\xFE A20 GESPERRT, nur unter 1 MB, ");
    udec(mem_free_kb(), num);
    vio_kputs(s0, num);
    vio_kputs(s0, " KB Arbeitsspeicher frei\n");

    enable_ints();                  /* Diskette und Tastatur per IRQ     */
    kbd_init();
    env_sel = kseg_alloc((NTASK + 1) * FAPI_ENVSIZE);  /* < 64 KB          */
    if (!env_sel)
        panic("Kein Speicher f\x81r die Umgebung.");
    /* Disketten: Typen aus dem CMOS (10h); A: ist Geraet 0, B: Geraet 1 */
    k = cmos(0x10);
    if (!(boot_drive & 0x80) && !(k & 0xF0))
        k |= 0x40;                          /* von A: gestartet: 1,44 MB */
    blk[BLK_FLOPPY].drv = -1;
    blk[BLK_FLOPPY].unit = 0;
    blk[BLK_FLOPPY].blocks = 2880;
    blk[BLK_FLOPPY].bsize = 512;
    nblk = 1;
    fd_ok = fd_init((unsigned)k) == 0;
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
    pci_init();                             /* PCI-Geraete fuer die Treiber */
    if (!(boot_drive & 0x80)) {
        /* Start von Diskette: A: ist Pflicht */
        if (!fd_ok)
            panic("Diskettencontroller antwortet nicht.");
        vol[0].present = 1;
        blk_media(BLK_FLOPPY);
        if (ifs_mount(0, BLK_FLOPPY, 0, &fat_driver))
            panic("Diskette A: hat kein lesbares FAT-Dateisystem.");
        vio_kputs(s0, "\xFE Laufwerk A: Diskette ");
        vio_kputs(s0, fd_name(fd_size(0)));
        vio_kputs(s0, vol[0].fat16 ? ", FAT16\n" : ", FAT12\n");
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
        vio_kputs(s0, "\xFE Start von Festplatte, ");
        udec(npre, num);
        vio_kputs(s0, num);
        vio_kputs(s0, " Datei(en) vorgeladen\n");
        if (pre_err)
            vio_kputs(s0, pre_err == PRE_ERR_FS ? "  Startpartition ist nicht FAT16\n" :
                          pre_err == PRE_ERR_FULL ? "  Vorladebereich voll\n" :
                                                    "  BIOS-Lesefehler beim Vorladen\n");
        ifs_mount(PRE_DRIVE, -1, 0, &pre_driver);
        pre_on = 1;
        sys_drive = PRE_DRIVE;
        config_sys();
        vol[PRE_DRIVE].used = pre_on = 0;       /* Z: frei (NET USE)    */
        if (npre && pre_seg == 0x8000 && mem_conv_kb > 512)
            mem_free(0x800, mem_conv_kb * 4 - 0x800);   /* 80000h frei */
        sys_drive = find_boot_vol();
        if (sys_drive < 0)
            panic("Startpartition nicht gefunden - Setup-CD starten und aktualisieren");
        vio_kputs(s0, boot_hpfs == 4 ? "\xFE Startlaufwerk: Setup-CD (ISO 9660)\n"
                                     : "\xFE Startlaufwerk C:\n");
        if (sys_drive != 2 && boot_hpfs != 4) { /* immer C:, Rest rueckt nach;
                                                   die Setup-CD bleibt hinter
                                                   den Platten (wie NT) */
            vol_move(sys_drive, 2);
            sys_drive = 2;
        }
    }

    list_drives(fd_ok, boot_session);
    if (cache_kb == 0xFFFF) {           /* ohne CACHE=: nach Speicher    */
        cache_kb = mem_ext_kb >= 4096 ? 1024 : mem_ext_kb >= 1536 ? 256 :
                   mem_ext_kb >= 512 ? 128 : 32;
        if (cache_kb < nbuffers / 2)
            cache_kb = nbuffers / 2;
    }
    blk_cache_init(cache_kb);           /* nach CONFIG.SYS: CACHE=       */

    /* Systemumgebung: COMSPEC wie bei MS-DOS */
    scopy(line, "COMSPEC=A:\\CMD.EXE", sizeof(line));
    line[8] = (char)('A' + sys_drive);
    env_set(-1, line);
    {                                           /* TEMP/TMP wie Windows:  */
        char td = (char)('A' + sys_drive);      /* Startlaufwerk, von     */
        if ((sys_drive < 2 || boot_hpfs == 4) && sys_drive != 2 &&
            vol_present(2) && vol[2].used)
            td = 'C';                           /* Diskette/CD lieber C:  */
        if (env_find(-1, "TEMP", 4) < 0) {
            scopy(line, "TEMP=A:\\TEMP", sizeof(line));
            line[5] = td;
            env_set(-1, line);
        }
        if (env_find(-1, "TMP", 3) < 0) {
            scopy(line, "TMP=A:\\TEMP", sizeof(line));
            line[4] = td;
            env_set(-1, line);
        }
    }
    if (env_find(-1, "PATH", 4) < 0) {          /* X:\DOS\COMMAND;X:\DOS;X:\ */
        scopy(line, "PATH=A:\\DOS\\COMMAND;A:\\DOS;A:\\", sizeof(line));
        line[5] = line[20] = line[27] = (char)('A' + sys_drive);
        env_set(-1, line);
    }

    /* Dateitabelle nach FILES=. Sie gilt fuer alle Programme zusammen:
       Word, PowerPoint und Access 2.0 zugleich brauchen mehr als 30 (Access
       meldete "WZBLDR.MDA nicht gefunden"). Wie 6.x ab 4 MB mindestens 64,
       ab 8 MB 120 Eintraege (je ~300 Byte) */
    i = mem_ext_kb >= 7168 - 384 ? 120 : mem_ext_kb >= 3072 - 384 ? 64 : 0;
    if (nfiles < (unsigned)i)
        nfiles = i;
    k = kseg_alloc(nfiles * sizeof(struct ofile));   /* < 64 KB, ohne __U4M */
    if (!k)
        panic("Kein Speicher f\x81r die Dateitabelle (FILES=).");
    files = MK_FP(k, 0);
    for (i = 0; i < (int)nfiles; i++)
        files[i].owner = -1;                    /* refs = 0: frei        */
    files[CONS].kind = OF_CON;                  /* Eintrag 0: Konsole    */
    files[CONS].refs = 255;
    pipe_sel = kseg_alloc(NPIPE * PIPESZ);
    if (!pipe_sel)
        panic("Kein Speicher f\x81r Pipes.");

    /* Befehlsinterpreter aus PROTSHELL= (Vorgabe CMD.EXE /P) in der
       ersten Sitzung; er fuehrt AUTOEXEC.CMD aus. SHELL= bleibt wie bei
       OS/2 dem Befehlsinterpreter der DOS-Box (ab 6.0) vorbehalten.
       Fehlt er (alte CONFIG.SYS mit COMMAND.EXE nach dem Umbenennen),
       wird CMD.EXE /P genommen. */
    aud_mixboot(sys_drive);                     /* MIXER.INI -> Regler   */
    if (!boot_f5)                               /* Absturzprotokoll      */
        pn_boot(sys_drive, vol[sys_drive].blk, s0);
    if (boot_f5)
        ;                                       /* Notstart: nichts davon */
    else if (chk_pending() || vol[sys_drive].was_dirty) {
        boot_late = 1;                          /* RUN= erst danach       */
        vio_kputs(s0, "\xFE Pr\x81" "fung beim Start - "
                  "diesmal ohne Auslagerungsdatei und LOOP=\n");
    } else {                                    /* nichts darf offen sein */
        if (!mem_noswap)
            swap_auto(swappath);                /* ohne Angabe, OFF      */
        if (swappath[0])                        /* SWAPPATH= (5.4)       */
            swap_boot(swappath);
        loop_boot();                            /* LOOP= aus CONFIG.SYS   */
    }
    cp_load(s0);                                /* CODEPAGE=: Zeichensaetze */
    cfg_step(protshell);
    t = task_create(protshell, s0, -1, -1);
    if (t < 0) {
        vio_kputs(s0, "\xFE PROTSHELL=");
        vio_kputs(s0, protshell);
        vio_kputs(s0, " - ");
        vio_kputs(s0, exec_err(-t));
        vio_kputs(s0, ", nehme CMD.EXE /P\n");
        scopy(protshell, "CMD.EXE /P", sizeof(protshell));
        cfg_step(protshell);
        t = task_create(protshell, s0, -1, -1);
        if (t < 0)
            panic("Kein Befehlsinterpreter.");
    }
    vio_title(s0, task[t].name);
    if (!boot_f5 && !boot_late)                 /* sonst nach der Pruefung */
        run_boot(s0);                           /* (CMD /P): RUN= aus CONFIG.SYS */
    fd_motor_off();
    vio_kputs(s0, "\n");
    vio_focus(s0);

    load_tr(TSS_K);
    schedule_next();                /* kehrt nie zurueck                 */
}

/* ---- 5.6: Hilfen fuer die IPC-Module aus 6.5 (KTEXT3) -------------------- */
unsigned __far kf_sig_waiting(void)
{
    return current >= 0 && (task[current].sig_pending & task[current].sig_mask) != 0;
}
unsigned __far kf_seg_alloc(int t, unsigned size) { return seg_alloc(t, size); }
/* NE-Lader (neload.c, KTEXT3) */
unsigned __far kf_mem_get(unsigned n) { return mem_get(n); }
/* ebenso, aber auch eigene Segmente des Aufrufers duerfen weichen; res:
   auch aus der Reserve der Auslagerungsdatei */
unsigned __far kf_mem_get_cur(unsigned n, int res)
{
    unsigned u;
    seg_cur = 1;
    sw_inres = (unsigned char)(res != 0);
    u = mem_get(n);
    seg_cur = 0;
    sw_inres = 0;
    return u;
}
void __far kf_klock_enter(void) { klock_enter(); }     /* kseg_tab        */
void __far kf_klock_leave(void) { klock_leave(); }
unsigned __far kf_mem_get_hi(unsigned n)    /* Code (neload.c)           */
{
    unsigned u = mem_alloc_hi(n);
    return u ? u : mem_get(n);
}
unsigned __far kf_seg_free(int t, unsigned sel) { return seg_free(t, sel); }
void __far kf_klog(unsigned sel, unsigned off, unsigned n) { klog(sel, off, n); }
int __far kf_user_str(unsigned sel, unsigned off, char *buf, int max) { return user_str(sel, off, buf, max); }
int __far kf_resolve(int t, const char *in, int *d, char *out) { return resolve(t, in, d, out); }
/* start.asm r3_try: Ausnahme aus Ring 3 -> Handler des Programms (neload.c) */
/* Ring-3-Ausnahme (start.asm r3_try): f[0] Vektor, f[1] Fehlercode,
   f[2] IP, f[3] CS, f[4] FLAGS. Direktzeichnen (VioDirect): IN/OUT der
   GUI ohne IOPL 3 = Sitzung hinten -> warten, bis sie wieder vorn ist,
   dann den Befehl wiederholen (r3_fix setzt IOPL beim IRET). */
unsigned gp_r3(unsigned *f)
{
    if (current < 0)
        return 0;
    if (f[0] == 13 && !f[1] && (f[4] & 0x3000) != 0x3000 &&
        f[2] < sel_limit(f[3]) + 1u) {
        unsigned char op = *(unsigned char __far *)MK_FP(f[3], f[2]);
        if ((op & 0xF4) == 0xE4 || (op & 0xFC) == 0x6C) {
            if (gdir_t1 == (unsigned char)(current + 1))
                return 1;                       /* vorn: IOPL kommt mit IRET */
            if (vio_gdir_bg(current) >= 0) {
                enable_ints();                  /* wie code_np: IRQs an */
                while (vio_gdir_bg(current) >= 0)
                    sleep_ticks(2);
                return 1;
            }
        }
    }
    return !ne_r3int(current, f);
}
void kf_ptr(unsigned *f) { ne_ptr(f); }          /* start.asm irq0 */
void __far kf_shr_memfree(unsigned u, unsigned units)
{
    mem_free(u, units);
    alloc_units -= units;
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
