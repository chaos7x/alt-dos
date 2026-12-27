/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - PROCFS (PTEXT vorn im Start-Segment KCODEI: ist PROCFS=
 * nicht gesetzt - ab Werk -, gibt kinit_done den Code mit dem Startcode
 * frei, sonst bleibt KCODEI dafuer gueltig): Zustand des Kernels als Textdateien auf
 * einem eigenen Laufwerk, Vorbild /proc von Linux. Vorgabe P:, anderer
 * Buchstabe mit SET PROCFS=X: in der CONFIG.SYS, SET PROCFS=OFF schaltet
 * es ab. SET PROCFS=C:\PROC (6.6) haengt es ohne Buchstaben auf dem
 * verdeckten Platz VOL_HID als Verzeichnis ein (JOIN, kmain legt es an).
 *
 * Nur lesend. Aufbau und Namen nach Linux (23.12.2026, eigener Code): im
 * Stamm der Zustand des Systems, je Prozess ein Verzeichnis mit seiner
 * Nummer (wie PS), \\SELF fuer den Aufrufer, \\NET fuer das Netz. Eine
 * Datei wird erst beim Lesen erzeugt, und zwar immer nur das Fenster, das
 * gerade gelesen wird (KST_BUF, 3,5 KB): der Erzeuger laeuft ab Anfang und
 * verwirft, was davor liegt. So gibt es keine Laengengrenze (MAPS der GUI)
 * und keinen Speicherbedarf beim Oeffnen; kurze Dateien sind eine Moment-
 * aufnahme, lange koennen sich zwischen zwei Fenstern aendern (wie bei
 * Linux). DIR zeigt Groesse 0 (auch wie Linux): sonst muesste es jede
 * Datei erzeugen. Alles laeuft unter der Kernel- und Laufwerkssperre und
 * schlaeft nie, nur das Kopieren zum Programm darf (ausgelagerte Seite).
 *
 * Zaehler (kern.h struct kst): IRQs, Auftraege je Geraet, Rechenzeit-
 * Stichproben und Last stehen im selben Kernelsegment von einer Seite.
 * kst_sel = 0 ohne PROCFS= - dann zaehlt niemand.
 *
 * Die Texte stehen im Codesegment (__based PTEXT) - DGROUP ist fast voll.
 * Die Tabellen liest procfs.c direkt (Daten sind gemeinsam, DS); nur was
 * in v86.c steckt, liefert v86_pfs als Zahlen. Texte mit __segname("_CODE")
 * liest der Code ueber CS (KCODEI ist lesbar) - ein __segname mit dem
 * Namen des Segments ergaebe ein eigenes FAR_DATA-Segment hinter DGROUP.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "gpt.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "task.h"
#include "../build/version.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */
#include <stdarg.h>

#define KS      __based(__segname("_CODE"))
#define PF(s, ...) do { static const char KS f_[] = s; pf(f_, __VA_ARGS__); } while (0)
#define P0(s)   do { static const char KS f_[] = s; pf(f_); } while (0)
#define K       ((struct kst __far *)MK_FP(kst_sel, 0))

extern int current, klock;
extern unsigned klock_depth;
extern unsigned char bkl_hold, vk_owner[NVOL + 1];
extern unsigned char dl_owner[NDRV + 2 + NXG], dl_depth[NDRV + 2 + NXG];
extern signed char xg_drv[NXG];
extern unsigned char xg_grp[NXG], kseg_own[NKSEG];
extern unsigned env_sel, alloc_units;
unsigned __far kstk_unused(int t);     /* kernel.c: Fuellstand des Stapels */
extern unsigned long v86_pages, bc_hits, bc_miss;
extern unsigned bc_n, bc_ndirty, bc_nch, bc_present, bc_minch;
extern unsigned short irq_hcs[48];
extern unsigned char cpu_386;
extern unsigned kptext_size;            /* start.asm                      */
extern struct ifs_driver pfs_driver;
extern unsigned short fpu_ok;
extern struct ifsmodent ifsmod[];
extern int nifsmod;
extern signed char join_drv[NVOL], subst_drv[NDRIVE];
extern unsigned pt_sel;
extern unsigned long sa_clean, sa_pre, sa_runs;     /* segpg.c           */
extern unsigned sa_kept;
void __far swap_ops(unsigned long *outs, unsigned long *ins);  /* swap.c  */
void __far sa_pfs(unsigned long lp, unsigned n, unsigned *in, unsigned *out);
int __far ne_pfs(unsigned m, const char __far **path, unsigned *refs, unsigned *nseg);
int __far ne_pfseg(unsigned idx, const char __far **name, unsigned *seg);
void __far v86_pfs(int t, unsigned *v); /* v86.c: Zustand einer Box     */

unsigned kst_sel;                       /* struct kst, 0 = PROCFS aus     */
unsigned prof_sel, prof_i;              /* start.asm irq0: Stichproben    */
static unsigned prof_buf;               /* (SET PROFILE=, 6.6)            */
#define PROF_SZ 65520u                  /* 16380 x CS:IP, ~163 s          */
signed char pfs_drive = -1;             /* k2misc.c kinit_done            */

/* Knoten: Art << 8 | Nummer, im oberen Wort der Prozess (N_PID) */
#define N_ROOT  0x000                   /* Dateien im Stamm               */
#define N_PID   0x100                   /* Dateien eines Prozesses        */
#define N_NET   0x200
#define N_DIR   0x300                   /* Verzeichnisse: + 0 Stamm, 1
                                           Prozess, 2 NET                 */
#define NPF     27
#define PF_DMESG 12                     /* direkt aus dem Protokollring   */
#define PF_PROF 13                      /* PROFILE: Ring binaer, je 4 Byte
                                           CS, IP; Oeffnen friert ihn ein */
static const char KS pnames[NPF][12] = {
    "VERSION", "UPTIME", "MEMINFO", "CACHE", "TASKS", "LOCKS", "KSEG",
    "DRIVERS", "BLKDEV", "DRIVES", "FILES", "BOXES", "DMESG", "PROFILE",
    "CPUINFO", "LOADAVG", "STAT", "VMSTAT", "SWAPS", "FILESYSTEMS",
    "MOUNTS", "INTERRUPTS", "IOPORTS", "DMA", "IOMEM", "DISKSTATS", "MODULES"
};
#define NPID    6
static const char KS inames[NPID][12] = {
    "STATUS", "CMDLINE", "ENVIRON", "CWD", "FD", "MAPS"
};
#define NNET    4
static const char KS nnames[NNET][12] = { "DEV", "TCP", "UDP", "ARP" };

/* ---- Ausgabe ------------------------------------------------------------ */
static void ch(char c)
{
    struct kst __far *k = K;
    unsigned long o = k->pos++ - k->win;        /* vor dem Fenster: riesig */
    if (o < KST_BUF)
        k->buf[(unsigned)o] = c;
}

/* Fenster voll und die Gesamtlaenge egal: lange Schleifen hoeren auf */
static int full(void)
{
    return !K->count && K->pos - K->win >= KST_BUF && K->pos >= K->win;
}

/* v / dv, Rest nach *r - ohne __U4D (zweimal DIV 32/16) */
static unsigned long ddiv(unsigned long v, unsigned dv, unsigned *r)
{
    unsigned hi = (unsigned)(v >> 16), lo = (unsigned)v, qh, ql = 0, rm;
    qh = hi / dv;
    rm = hi % dv;
    _asm {
        mov dx, rm
        mov ax, lo
        mov cx, dv
        div cx
        mov ql, ax
        mov rm, dx
    }
    *r = rm;
    return ((unsigned long)qh << 16) | ql;
}
#define d10(v, r)   ddiv(v, 10, r)

/* Mini-printf: %[-][0][Breite][l](u|d|x|c|s|S), %% */
void __far pf(const char __far *f, ...)
{
    va_list ap;
    char b[12], pad;
    const char *s;
    const char __far *fs;
    unsigned w, n, k, r, left, lng;
    unsigned long v;
    int neg;

    va_start(ap, f);
    for (; *f; f++) {
        if (*f != '%') {
            if (*f == '\n')
                ch('\r');
            ch(*f);
            continue;
        }
        f++;
        left = lng = 0;
        pad = ' ';
        if (*f == '-') { left = 1; f++; }
        if (*f == '0') { pad = '0'; f++; }
        for (w = 0; *f >= '0' && *f <= '9'; f++)
            w = w * 10 + (unsigned)(*f - '0');
        if (*f == 'l') { lng = 1; f++; }
        n = 0;
        s = 0;
        fs = 0;
        neg = 0;
        switch (*f) {
        case 'c':
            b[n++] = (char)va_arg(ap, int);
            break;
        case 's':
            s = va_arg(ap, const char *);
            break;
        case 'S':
            fs = va_arg(ap, const char __far *);
            break;
        case 'd': case 'u': case 'x':
            if (lng)
                v = va_arg(ap, unsigned long);
            else if (*f == 'd') {
                int i = va_arg(ap, int);
                if (i < 0) { neg = 1; i = -i; }
                v = (unsigned)i;
            } else
                v = va_arg(ap, unsigned);
            if (*f == 'x') {
                do { k = (unsigned)v & 15; b[n++] = (char)(k < 10 ? '0' + k : 'A' + k - 10); v >>= 4; } while (v);
            } else {
                do { v = d10(v, &r); b[n++] = (char)('0' + r); } while (v);
            }
            if (neg)
                b[n++] = '-';
            break;
        default:
            ch(*f);
            if (!*f)
                f--;
            continue;
        }
        if (s || fs) {                  /* Zeichenkette: Laenge zaehlen    */
            for (k = 0; s ? s[k] : fs[k]; k++)
                ;
            if (!left) for (; k < w; w--) ch(' ');
            for (r = 0; s ? s[r] : fs[r]; r++)
                ch(s ? s[r] : fs[r]);
            if (left) for (; k < w; w--) ch(' ');
            continue;
        }
        if (!left) for (k = n; k < w; k++) ch(pad);
        if (*f == 'c')
            ch(b[0]);
        else
            while (n) ch(b[--n]);
        if (left) for (k = (*f == 'c') ? 1 : 0; k < w; k++) ch(' ');
    }
    va_end(ap);
}

/* kurze Texte fuer %S (Auswahl zur Laufzeit) - auch sie nicht in DGROUP */
static const char KS words[][12] = {
    "", "-", "K", "will", " (gehalten)", " (MMIO)", "Gruppe", "Wechsel ",
    "RAW", "ATDOSCM", "Abbild", "yes", "no", " (CD)", "FAT12", "FAT16",
    "FAT32", ",dirty", ",locked", "rw", "ro", "Kernel", " (Platz ", ", ",
    "DOS-Box", "NE", "FX", ":", "up", "down", "\\"
};
#define W(i) ((const char __far *)MK_FP(KCODEI, (unsigned)words[i]))

/* ---- Hilfen ------------------------------------------------------------- */
static const char __far *tname(int t)
{
    return (t >= 0 && t < NTASK && task[t].state != T_FREE) ? (const char __far *)task[t].name : W(1);
}

static void owner(unsigned char o)      /* Task + 1, 0 = frei              */
{
    if (!o)
        P0("frei");
    else if (o == 0xFF)
        P0("Kernel");
    else
        PF("%u %S", o - 1, tname(o - 1));
}

static void sec(unsigned long tk)       /* Takte -> h:mm:ss                */
{
    unsigned long s;
    unsigned r, ss, mm;
    s = ddiv(tk, 100, &r);
    s = ddiv(s, 60, &ss);
    s = ddiv(s, 60, &mm);
    PF("%lu:%02u:%02u", s, mm, ss);
}

static unsigned long dbase(int i)
{
    struct desc *d = &gdt[i];
    return (d->base_lo | ((unsigned long)d->base_hi << 16) |
            ((unsigned long)(d->rsv & 0xFF00) << 16)) - KALIAS;
}

/* ---- Dateien ------------------------------------------------------------ */
static void g_version(void)
{
    P0("AT-DOS " ATDOS_VER "\nBuild " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE ")\n");
    PF("FAPI %x\nTasks %u, Treiber %u, Kernelsegmente %u, Laufwerke %u\n",
       FAPI_VERSION, (unsigned)ntask, NDRV, NKSEG, NDRIVE);
}

static void g_uptime(void)
{
    unsigned long tk = get_ticks();
    P0("Laufzeit ");
    sec(tk);
    PF("\nTakte %lu\nMinuten %u\n", tk, uptime_m);
}

static void g_meminfo(void)
{
    unsigned long so, si, vo, vr;
    PF("RAM:         %8lu KB\n", mem_ram_kb());
    PF("Gesamt:      %8lu KB\n", mem_total_kb());
    PF("Frei:        %8lu KB\n", mem_free_kb());
    PF("Programme:   %8lu KB\n", (unsigned long)image_units << 2);
    PF("AllocSeg:    %8lu KB\n", (unsigned long)alloc_units << 2);
    PF("Cache:       %8lu KB\n", (unsigned long)bc_present << 2);
    PF("DOS-Boxen:   %8lu KB\n", v86_pages << 2);
    swap_ops(&so, &si);                 /* Auslagerung: Seiten/Auftraege */
    PF("Ausgelagert: %8lu Seiten, %lu ohne Schreiben, %lu Auftraege, %lu Laeufe\n",
       sa_outs, sa_clean, so, sa_runs);
    sa_vinfo(&vo, &vr);
    PF("Auf Vorrat:  %8lu Seiten, %lu Auftraege\n", vo, vr);
    PF("Zurueck:     %8lu Seiten, %lu vorausgelesen, %lu Auftraege\n",
       sa_ins, sa_pre, si);
    PF("Verworfen:   %8lu Codesegmente\n", sa_drops);
}

static void g_cache(void)
{
    unsigned long a = bc_hits + bc_miss;
    PF("Bloecke %u zu 2 KB, Seiten %u von %u da (mindestens %u)\n",
       bc_n, bc_present, bc_nch, bc_minch);
    PF("Groesse %lu KB, verzoegert %u Bloecke\n", (unsigned long)bc_present << 2,
       bc_ndirty);
    PF("Treffer %lu, Fehltreffer %lu", bc_hits, bc_miss);
    if (a) {
        unsigned long q = bc_hits;
        while (a > 655) { a >>= 1; q >>= 1; }
        PF(" (%u %%)", (unsigned)q * 100 / (unsigned)a);
    }
    P0("\n");
}

static void g_tasks(void)
{
    static const char KS st[] = "-RWB";
    int t;
    unsigned w, fr;
    P0("Nr S Sitz Elt Box Sperre LW EA Warten Tiefe Kill Stapel CPU      Name\n");
    for (t = 0; t < NTASK; t++) {
        struct task *p = &task[t];
        if (p->state == T_FREE)
            continue;
        fr = kstk_unused(t);
        PF("%2u %c %4d %3d %3u ", t, st[p->state & 3], p->session, p->parent, p->v86);
        PF("%-6S ", klock == t ? W(2) : p->want_lock ? W(3) : W(1));
        if (p->vkey) PF("%c:", 'A' + p->vkey - 1); else P0("- ");
        PF(" %2u ", p->eakey);
        w = p->wait_k;
        if (!w) P0("-     ");
        else if (w & 0x80) PF("T%-4u ", w & 0x7F);
        else PF("%c:    ", 'A' + w - 1);
        PF(" %5u %4u %6u ", p->lock_depth, p->kill_req, fr * 2);
        sec(p->cpu);
        PF(" %s %S\n", p->name, (const char __far *)TARGS(t));
    }
    P0("\nS: R bereit, W wartet auf Kind, B im Treiber; Stapel: nie benutzte Bytes\n");
}

static void g_locks(void)
{
    int i, n = 0;
    P0("Kernelsperre: ");
    if (klock < 0) P0("frei"); else PF("%d %S, Tiefe %u", klock, tname(klock), klock_depth);
    PF("%S\nlaufend: %d %S\n\nLaufwerkssperren:\n", bkl_hold ? W(4) : W(0),
       current, tname(current));
    for (i = 0; i <= NVOL; i++)
        if (vk_owner[i]) {
            if (i == NVOL) P0("  EA-Cache  ");
            else if (i >= NDRIVE) P0("  verdeckt  ");
            else PF("  %c:        ", 'A' + i);
            owner(vk_owner[i]);
            P0("\n");
            n++;
        }
    if (!n) P0("  keine\n");
    P0("\nTreibersperren:\n");
    for (i = 0, n = 0; i < NDRV + 1 + NXG; i++) {
        if (!dl_owner[i])
            continue;
        if (i < NDRV) PF("  %-12s ", drv[i].name);
        else if (i == NDRV) P0("  IFS-Module   ");
        else PF("  %-8s Gr.%u ", drv[xg_drv[i - NDRV - 1]].name, xg_grp[i - NDRV - 1]);
        owner(dl_owner[i]);
        PF(", Tiefe %u\n", dl_depth[i]);
        n++;
    }
    if (!n) P0("  keine\n");
    P0("\nWartende:\n");
    for (i = 0, n = 0; i < NTASK; i++)
        if (task[i].state != T_FREE && (task[i].wait_k || task[i].want_lock)) {
            PF("  %d %s: ", i, task[i].name);
            if (task[i].want_lock) P0("Kernelsperre ");
            if (task[i].wait_k & 0x80) PF("Treiber %u", task[i].wait_k & 0x7F);
            else if (task[i].wait_k) PF("Laufwerk %c:", 'A' + task[i].wait_k - 1);
            P0("\n");
            n++;
        }
    if (!n) P0("  keine\n");
}

static void g_kseg(void)
{
    int i, n = 0;
    P0("Nr  Sel   Basis     Groesse  Besitzer\n");
    for (i = 0; i < NKSEG; i++) {
        struct desc *d = &gdt[KSEG_IDX(i)];
        if (!d->access) {
            n++;
            continue;
        }
        PF("%2u %04x %08lx %8lu  ", i, KSEG_IDX(i) * 8, dbase(KSEG_IDX(i)),
           (unsigned long)d->limit + 1);
        if (kseg_own[i] & 0x7F)
            PF("%s%S", drv[(kseg_own[i] & 0x7F) - 1].name, kseg_own[i] & 0x80 ? W(5) : W(0));
        else
            P0("Kernel");
        P0("\n");
    }
    PF("\n%u von %u frei\n", n, NKSEG);
}

static void g_drivers(void)
{
    int d, i;
    P0("Nr Name         Einh. IRQ\n");
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        PF("%2u %-12s %5u ", d, drv[d].name, drv[d].cnt);
        for (i = 0; i < 48; i++)        /* drei Plaetze je IRQ (geteilt) */
            if (irq_hcs[i] == DRVC_SEL(d))
                PF(" %u", i & 15);
        P0("\n");
    }
}

static void g_blkdev(void)
{
    int b;
    P0("Nr Treiber      Einh. Bloecke    Groesse  Art\n");
    for (b = 0; b < nblk; b++) {
        if (!blk[b].bsize)
            continue;
        PF("%2u ", b);
        if (blk[b].drv >= 0) PF("%-12s", drv[blk[b].drv].name);
        else if (blk[b].drv == -1) P0("Diskette    ");
        else if (blk[b].drv == DRV_LOOP) P0("Loop        ");
        else P0("UFS/PROC    ");
        PF(" %5u %10lu %6u   %S%S\n", blk[b].unit, blk[b].blocks, blk[b].bsize & 0xFFF,
           blk[b].rem ? W(7) : W(0), blk[b].grp ? W(6) : W(0));
    }
}

static void g_drives(void)
{
    int d;
    P0("LW Dateisystem Geraet Start      Sektoren   Zustand\n");
    for (d = 0; d < NVOL; d++) {
        struct volume *v = &vol[d];
        if (!v->present && !v->used)
            continue;
        PF("%c: %-11S %6d %10lu %10lu ", d < NDRIVE ? 'A' + d : '-',
           v->used && v->drv ? (const char __far *)v->drv->name : W(8),
           v->blk, v->start, v->psize ? v->psize : v->sectors);
        if (v->locked) P0(" gesperrt");
        if (v->in_use) P0(" beschrieben");
        if (v->was_dirty) P0(" unsauber");
        P0("\n");
    }
}

static const char KS kinds[11][5] = {
    "DAT", "PIPR", "PIPW", "CON", "?", "DASD", "LPT", "NUL", "COM", "SOCK", "NPIP" };
static void g_files(void)
{
    unsigned i;
    int n = 0;
    P0("Nr Besitzer Ref Art  Stelle     Groesse    Pfad\n");
    for (i = 0; i < nfiles && !full(); i++) {
        struct ofile __far *f = &files[i];
        if (!f->refs)
            continue;
        n++;
        PF("%2u %8d %3u %-4S %10lu %10lu ", i, f->owner, f->refs,
           (const char __far *)MK_FP(KCODEI, (unsigned)kinds[f->kind < 11 ? f->kind : 4]), f->pos, f->f.size);
        if (f->kind == OF_FILE)
            PF("%c:%S", 'A' + f->f.drive, (const char __far *)f->path);
        P0("\n");
    }
    PF("\n%d von %u belegt\n", n, nfiles);
}

static void g_boxes(void)
{
    int t, n = 0;
    for (t = 0; t < NTASK; t++)
        if (task[t].state != T_FREE && task[t].v86) {
            unsigned v[20];             /* SS = DS im Kernel             */
            v86_pfs(t, v);
            PF("Box %d %s\n  Sitzung %d, vorn %u, Kern %S, VME %u\n", t, task[t].name,
               (int)v[0], v[1], v[2] ? W(9) : W(10), v[3]);
            PF("  IF %u, PIC Maske %02x ISR %02x IRR %02x, Takte offen %u, PIT-Teiler %u\n",
               v[4], v[5], v[6], v[7], v[8], v[9]);
            PF("  DPMI %u (%u Bit), Speicher %u KB, XMS %u KB, A20 %u, Hilfen aus %02x\n",
               v[10], v[11], v[12], v[13], v[14], v[15]);
            PF("  INT 2Fh %u, Grafik roh %u, Lautsprecher %u, Joystick %u\n",
               v[16], v[17], v[18], v[19]);
            P0("\n");
            n++;
        }
    if (!n)
        P0("keine DOS-Box\n");
}

/* ---- wie Linux: System -------------------------------------------------- */
#ifdef CPU386
/* CPUID, Blatt q[0] -> q[0..3] = EAX, EBX, ECX, EDX; 0 = gibt es nicht
   (ID-Bit 21 in EFLAGS laesst sich nicht umschalten) */
static int cpuid(unsigned long *q)
{
    unsigned ok = 0;
    _asm {
        pushad
        mov     si, q
        pushfd
        pop     eax
        mov     ecx, eax
        xor     eax, 200000h
        push    eax
        popfd
        pushfd
        pop     eax
        push    ecx
        popfd
        xor     eax, ecx
        test    eax, 200000h
        jz      kein
        mov     eax, [si]
        db      0Fh, 0A2h
        mov     [si], eax
        mov     [si+4], ebx
        mov     [si+8], ecx
        mov     [si+12], edx
        mov     ok, 1
    kein:
        popad
    }
    return ok;
}
#endif

static void g_cpuinfo(void)
{
    static const char KS fl[32][6] = {
        "fpu", "vme", "de", "pse", "tsc", "msr", "pae", "mce",
        "cx8", "apic", "", "sep", "mtrr", "pge", "mca", "cmov",
        "pat", "pse36", "pn", "clfl", "", "dts", "acpi", "mmx",
        "fxsr", "sse", "sse2", "ss", "ht", "tm", "ia64", "pbe" };
    unsigned long q[4];
    unsigned fam = cpu_486 ? 4 : cpu_386 ? 3 : 2, i, a;
    P0("processor       : 0\n");
#ifdef CPU386
    q[0] = 0;
    if (cpu_486 && cpuid(q)) {
        P0("vendor_id       : ");
        for (i = 0; i < 12; i++)        /* EBX, EDX, ECX                  */
            ch(((char *)q)[(i < 4 ? 4 : i < 8 ? 8 : 0) + i]);
        q[0] = 1;
        cpuid(q);
        a = (unsigned)q[0];
        fam = (a >> 8) & 15;
        i = (a >> 4) & 15;
        if (fam == 6 || fam == 15)
            i |= ((unsigned)(q[0] >> 16) & 15) << 4;
        if (fam == 15)
            fam += (unsigned)(q[0] >> 20) & 0xFF;
        PF("\ncpu family      : %u\nmodel           : %u\nstepping        : %u\nflags           :",
           fam, i, a & 15);
        for (i = 0; i < 32; i++)
            if (fl[i][0] && (((unsigned *)&q[3])[i >> 4] & (1 << (i & 15))))
                PF(" %S", (const char __far *)MK_FP(KCODEI, (unsigned)fl[i]));
        P0("\n");
    } else
#endif
        PF("cpu family      : %u\n", fam);
    PF("fpu             : %S\n", fpu_ok ? W(11) : W(12));
}

/* irq0 (start.asm stat_tick), alle 5 s: Last wie Linux gleitend ueber 1, 5
   und 15 Minuten, 11 Bit hinter dem Komma. Es zaehlt, wer rechnen will
   (bereit) oder auf eine Platte wartet (im Treiber, haelt ein Laufwerk).
   Faktoren 164, 34, 11 von 2048 = 1 - e^(-5s/60s) usw. - als Summen von
   Schiebungen, ohne 32-Bit-Multiplikation. Laeuft im Interrupt. */
void __far pf_load(void)
{
    static const char KS f[3] = { 164, 34, 11 };
    unsigned i, k, b, n = 0;
    unsigned long now = get_ticks(), l, s;
    for (i = 0; i < NTASK; i++) {
        struct task *p = &task[i];
        if ((p->state == T_READY && p->wake <= now) ||
            (p->state == T_BLOCK && (p->vkey || p->eakey)))
            n++;
    }
    for (i = 0; i < 3; i++) {
        k = (unsigned char)f[i];
        l = K->load[i];
        for (s = 0, b = 0; b < 8; b++)
            if (k & (1 << b))
                s += l << b;
        K->load[i] = l - (s >> 11) + n * k;
    }
}

static unsigned nproc(unsigned *run, unsigned *blk)
{
    unsigned i, n = 0;
    unsigned long now = get_ticks();
    *run = *blk = 0;
    for (i = 0; i < NTASK; i++) {
        struct task *p = &task[i];
        if (p->state == T_FREE)
            continue;
        n++;
        if (p->state == T_READY && p->wake <= now)
            ++*run;
        if (p->state == T_BLOCK && (p->vkey || p->eakey))
            ++*blk;
    }
    return n;
}

static void g_loadavg(void)
{
    unsigned i, n, r, b;
    for (i = 0; i < 3; i++) {
        unsigned long l = K->load[i] + 10;          /* runden             */
        PF("%lu.%02u ", l >> 11, (((unsigned)l & 2047) * 25u) >> 9);
    }
    n = nproc(&r, &b);
    PF("%u/%u %d\n", r, n, PR(current));
}

static void g_stat(void)
{
    unsigned i, r, b;
    unsigned long s = get_ticks();
    /* user nice system idle iowait irq softirq steal guest (user enthaelt
       guest = DOS-Boxen, wie bei Linux) */
    PF("cpu  %lu 0 %lu %lu 0 0 0 0 %lu\n", K->cpu[0] + K->cpu[3], K->cpu[1],
       K->cpu[2], K->cpu[3]);
    for (i = 1; i < 16; i++)
        s += K->irq[i];
    PF("intr %lu %lu", s, get_ticks());
    for (i = 1; i < 16; i++)
        PF(" %lu", K->irq[i]);
    nproc(&r, &b);
    PF("\nctxt %lu\nprocs_running %u\nprocs_blocked %u\n", K->ctxt, r, b);
}

static void g_vmstat(void)
{
    unsigned long so, si, vo, vr;
    swap_ops(&so, &si);
    sa_vinfo(&vo, &vr);
    PF("nr_free_pages %lu\nnr_file_pages %u\nnr_dirty_blocks %u\n",
       mem_free_kb() >> 2, bc_present, bc_ndirty);
    PF("nr_anon_pages %lu\nnr_lazy_pages %lu\nnr_box_pages %lu\n",
       (unsigned long)alloc_units, sa_lazy, v86_pages);
    PF("nr_swapped_pages %lu\nnr_swapcached %u\n", sa_swp, sa_kept);
    PF("pswpin %lu\npswpin_readahead %lu\npswpout %lu\npswpout_clean %lu\n",
       sa_ins, sa_pre, sa_outs, sa_clean);
    PF("swap_reads %lu\nswap_writes %lu\nswap_runs %lu\npgdiscard_code %lu\n",
       si, so, sa_runs, sa_drops);
    PF("pswpout_ahead %lu\nswap_writes_ahead %lu\n", vo, vr);
    PF("cache_hit %lu\ncache_miss %lu\n", bc_hits, bc_miss);
}

static void g_swaps(void)
{
    static const char KS nm[] = "SWAPPER.DAT";
    unsigned long tk, uk;
    unsigned i, n, k;
    P0("Filename                         Type        Size      Used  Priority\n");
    swap_info(&tk, &uk);
    if (!tk)
        return;
    for (i = 0; i < nfiles; i++) {      /* offen, gehoert dem Kernel      */
        struct ofile __far *f = &files[i];
        if (!f->refs || f->kind != OF_FILE)
            continue;
        for (n = 0; f->path[n]; n++)
            ;
        for (k = 0; k < 11 && n > 11 && f->path[n - 11 + k] == nm[k]; k++)
            ;
        if (k == 11) {
            PF("%c:%-30S ", 'A' + f->f.drive, (const char __far *)f->path);
            break;
        }
    }
    if (i == nfiles)
        PF("%-32S ", (const char __far *)MK_FP(KCODEI, (unsigned)nm));
    PF("file  %10lu %9lu  -1\n", tk, uk);
}

static void g_filesystems(void)
{
    int i;
    P0("nodev   PROCFS\nnodev   NET\n        FAT\n");
    for (i = 0; i < nifsmod; i++)
        PF("        %s%S\n", drv[ifsmod[i].drv].name,
           ifsmod[i].classes & IFS_CLASS_CD ? W(13) : W(0));
}

static const char __far *fsname(struct volume *v)
{
    if (!v->used || !v->drv)
        return W(8);
    if (v->mod >= 0 && v->drv == &mod_driver)
        return drv[v->mod].name;
    if (v->drv == &fat_driver)
        return W(14 + v->fat16);
    return v->drv->name;
}

static void g_mounts(void)
{
    int d;
    for (d = 0; d < NVOL; d++) {
        struct volume *v = &vol[d];
        if (!v->present && !v->used)
            continue;
        if (v->drv == &pfs_driver) P0("proc     ");
        else if (v->part) PF("blk%up%-3u ", v->blk,
                             IS_GPTPART(v->part) ? v->part - GPT_PART + 1 : v->part);
        else PF("blk%-5u ", v->blk);
        if (join_drv[d] >= 0 && pt_sel) /* JOIN, MOUNT=, PROCFS=C:\PROC   */
            PF("%c:%S", 'A' + join_drv[d],
               (const char __far *)MK_FP(pt_sel, (NDRIVE + d) * IFS_PATHLEN));
        else if (d < NDRIVE) PF("%c:\\", 'A' + d);
        else P0("-");
        PF(" %S %S%S%S\n", fsname(v), v->used && v->drv && v->drv->write &&
           blk[v->blk].bsize != 2048 ? W(19) : W(20), v->locked ? W(18) : W(0),
           v->was_dirty ? W(17) : W(0));
    }
    for (d = 0; d < NDRIVE; d++)
        if (subst_drv[d] >= 0 && pt_sel)
            PF("%c:%S %c:\\ SUBST bind\n", 'A' + subst_drv[d],
               (const char __far *)MK_FP(pt_sel, d * IFS_PATHLEN), 'A' + d);
}

static void g_interrupts(void)
{
    unsigned i, k;
    for (i = 0; i < 16; i++) {
        PF("%2u: %10lu ", i, i ? K->irq[i] : get_ticks());
        if (i == 0) P0(" Takt");
        else if (i == 1) P0(" Tastatur");
        else if (i == 2) P0(" Kaskade");
        else if (i == 6) P0(" Diskette");
        else for (k = i; k < 48; k += 16)
            if (irq_hcs[k])
                PF(" %s", drv[(irq_hcs[k] - DRVC_SEL(0)) >> 4].name);
        P0("\n");
    }
}

static void g_res(unsigned want)        /* RES_IO, RES_DMA                */
{
    unsigned i, ty, st, ln;
    int d;
    for (i = 0; (d = res_get(i, &ty, &st, &ln)) >= 0; i++)
        if (ty == want) {
            if (ty == RES_IO)
                PF("%04x-%04x : ", st, st + ln - 1);
            else
                PF("%2u: ", st);
            PF("%S\n", d < NDRV ? (const char __far *)drv[d].name : W(21));
        }
}

static void iorng(const char __far *n, unsigned long a, unsigned long sz)
{
    if (sz)
        PF("  %08lx-%08lx : %S\n", a, a + sz - 1, n);
}
#define IOR(n, a, s) do { static const char KS f_[] = n; \
    iorng((const char __far *)MK_FP(KCODEI, (unsigned)f_), a, s); } while (0)
static void g_iomem(void)
{
    unsigned i, ty, st, ln;
    int d;
    for (i = 0; i < e820_n && i < E820_MAX; i++) {
        struct e820 *e = &e820_map[i];
        unsigned long lo = e->base_lo + e->len_lo - 1;
        unsigned long hi = e->base_hi + e->len_hi + (lo < e->base_lo);
        if (!e->len_lo && !e->len_hi)
            continue;
        if (!e->len_lo)
            hi--;
        if (e->base_hi || hi)
            PF("%lx:%08lx-%lx:%08lx : ", e->base_hi, e->base_lo, hi, lo);
        else
            PF("%08lx-%08lx : ", e->base_lo, lo);
        if (e->type == 1) P0("System RAM\n");
        else if (e->type == 3) P0("ACPI Tables\n");
        else if (e->type == 4) P0("ACPI Non-volatile Storage\n");
        else P0("Reserved\n");
    }
    if (!e820_n)                        /* Rechner ohne E820h             */
        PF("00000000-%08lx : System RAM\n00100000-... : System RAM, %lu KB insgesamt\n",
           ((unsigned long)mem_conv_kb << 10) - 1, mem_ram_kb());
    P0("Kernel:\n");
    IOR("DMA-Puffer, FAT-Cache", DMABUF_LIN, 4096);
    IOR("Code 1", KCODE_LIN, kcode_size);
    IOR("Code 2", KCODE2_LIN, kcode2_size);
    if (k3_on) {                        /* nur mit Box (boxcode.c)        */
        IOR("Code 3 (DOS-Box)", k3_pg << 12, kcode3_size);
        IOR("Code 6 (DOS-Box)", k6_pg << 12, kcode6_size);
    }
    IOR("Code 4", KCODE4_LIN, kcode4_size);
    IOR("Code 5", KCODE5_LIN, kcode5_size);
    IOR("PROCFS", KCODEI_LIN, kptext_size);
    IOR("Daten", KDATA_LIN, kdata_size);
    P0("Treiber (Code, Daten):\n");
    for (d = 0; d < NDRV; d++)
        if (drv[d].used) {
            struct desc *c = &gdt[DRVC_IDX(d)];
            iorng(drv[d].name, dbase(DRVC_IDX(d)), (unsigned long)c->limit + 1);
            if (dbase(DRVC_IDX(d) + 1) != dbase(DRVC_IDX(d)))
                iorng(drv[d].name, dbase(DRVC_IDX(d) + 1), (unsigned long)c[1].limit + 1);
        }
    for (i = 0; (d = res_get(i, &ty, &st, &ln)) >= 0; i++)
        if (ty == RES_MEM && d < NDRV)  /* Speicherfenster von Karten    */
            iorng(drv[d].name, (unsigned long)st << 4, (unsigned long)ln << 4);
}

/* kernel.c: ein Auftrag an Treiber d ist fertig (nur mit PROCFS=) */
void __far pf_disk(int d, struct drv_req *r, unsigned long t0)
{
    int b;
    struct kdisk __far *k;
    unsigned n = r->count ? r->count : 1;
    if (r->cmd != DRV_READ && r->cmd != DRV_WRITE)
        return;
    for (b = 0; b < nblk && (blk[b].drv != d || blk[b].unit != r->unit); b++)
        ;
    if (b == nblk)
        return;
    k = &K->disk[b];
    if (r->cmd == DRV_READ) {
        k->rd++;
        k->rdsec += blk[b].bsize == 2048 ? n << 2 : n;
    } else {
        k->wr++;
        k->wrsec += n;
    }
    k->ticks += get_ticks() - t0;
}

static void g_diskstats(void)
{
    int b;
    P0("Nr Treiber      Einh.    Lesen  Sektoren Schreiben Sektoren  Zeit (1/100 s)\n");
    for (b = 0; b < nblk; b++) {
        struct kdisk __far *k = &K->disk[b];
        if (blk[b].drv < 0)             /* Diskette, Loop, Netz: kein Treiber */
            continue;
        PF("%2u %-12s %5u %8lu %9lu", b, drv[blk[b].drv].name, blk[b].unit, k->rd, k->rdsec);
        PF(" %9lu %8lu %9lu\n", k->wr, k->wrsec, k->ticks);
    }
}

static void g_modules(void)             /* DLLs (NE)                      */
{
    unsigned m, r, n;
    int x;
    const char __far *p;
    P0("Nr Ref Segmente  Pfad\n");
    for (m = 0; (x = ne_pfs(m, &p, &r, &n)) >= 0; m++)
        if (x)
            PF("%2u %3u %8u  %S\n", m, r, n, p);
}

/* ---- wie Linux: je Prozess ---------------------------------------------- */
/* Seiten eines Segments: Adresse und Groesse aus dem Deskriptor */
static unsigned long dlimit(struct desc __far *d)
{
    unsigned long l = d->limit | ((unsigned long)(d->rsv & 15) << 16);
    return d->rsv & 0x80 ? (l << 12) | 0xFFF : l;
}

static void p_status(int t)
{
    static const char KS st[5][28] = {
        "", "", "W (wartet auf Kind)", "B (im Treiber)", "T (angehalten)" };
    struct task *p = &task[t];
    unsigned i, n = 0, a, b;
    unsigned long sz = 0, in = 0, out = 0, shr = 0;
    PF("Name:     %s\nState:    ", p->name);
    if (p->state == T_READY) {
        if (t == current || p->wake <= get_ticks()) P0("R (bereit)");
        else P0("S (schlaeft)");
    } else
        PF("%S", (const char __far *)MK_FP(KCODEI, (unsigned)st[p->state < 5 ? p->state : 0]));
    if (p->state == T_BLOCK) {
        i = (unsigned)(p->block_id >> 16);
        PF(" %S, Ereignis %04x", i < NDRV && drv[i].used ? (const char __far *)drv[i].name : W(21),
           (unsigned)p->block_id);
    }
    for (i = 0; i < NTASK; i++)
        if (task[i].state != T_FREE && PR(i) == t)
            n++;
    PF("\nPid:      %d\nPPid:     %d\nSession:  %d\nThreads:  %u", t, p->parent, p->session, n);
    if (n > 1)
        for (i = 0; i < NTASK; i++)
            if (task[i].state != T_FREE && PR(i) == t)
                PF("%S%u", i == (unsigned)t ? W(22) : W(23), i);
    if (n > 1) P0(")");
    PF("\nType:     %S\nPriority: %u/%u\n", p->v86 ? W(24) : p->nemods & 0x8000u ? W(25) : W(26),
       p->prty >> 5, p->prty & 31);
    P0("Age:      ");
    sec(get_ticks() - TBORN(t));
    P0("\nCpuTime:  ");
    sec(p->cpu);
    if (!p->v86) {                      /* Speicher: ueber die LDT        */
        for (i = n = 0; i < LDTN(t); i++) {
            struct desc __far *d = LDT(t, i);
            if (!d->access || (d->rsv & D_ALIAS))
                continue;
            n++;
            a = (unsigned)(dlimit(d) >> 12) + 1;
            if (NE_SH(i)) {
                shr += a;
                continue;
            }
            sz += a;
            if (sa_is(d)) {
                sa_pfs(sa_lp(d), a, &a, &b);
                in += a;
                out += b;
            } else
                in += a;
        }
        PF("\nVmSize:   %8lu kB\nVmRSS:    %8lu kB\nVmSwap:   %8lu kB\nVmShared: %8lu kB\nSegments: %u von %u",
           sz << 2, in << 2, out << 2, shr << 2, n, LDTN(t));
    }
    PF("\nStack:    %u Byte Kernelstapel nie benutzt\nSigPnd:   %02x\nSigCgt:   %04x\nLocks:   ",
       kstk_unused(t) * 2, p->sig_pending, p->sig_mask);
    if (klock == t) P0(" Kernel");
    if (p->vkey) PF(" Laufwerk %c:", 'A' + p->vkey - 1);
    if (p->eakey) P0(" EA-Cache");
    if (p->want_lock) P0(" (will Kernel)");
    if (p->wait_k & 0x80) PF(" (wartet auf Treiber %u)", p->wait_k & 0x7F);
    else if (p->wait_k) PF(" (wartet auf Laufwerk %c:)", 'A' + p->wait_k - 1);
    P0("\n");
}

static void p_environ(int t)            /* je Zeile eine Variable         */
{
    const char __far *e = MK_FP(TD_SEL(t), TD_ENV);
    unsigned i = 0;
    while (i < FAPI_ENVSIZE && e[i]) {
        for (; i < FAPI_ENVSIZE && e[i]; i++)
            ch(e[i]);
        i++;
        P0("\n");
    }
}

static void fdline(unsigned h, unsigned i)
{
    struct ofile __far *f = &files[i];
    PF("%3u  %-4S %3u %10lu %10lu ", h,
       (const char __far *)MK_FP(KCODEI, (unsigned)kinds[f->kind < 11 ? f->kind : 4]),
       f->refs, f->pos, f->kind == OF_FILE ? f->f.size : 0UL);
    if (f->kind == OF_FILE)
        PF("%c:%S", f->f.drive < NDRIVE ? 'A' + f->f.drive : '-', (const char __far *)f->path);
    P0("\n");
}

static void p_fd(int t)
{
    unsigned i;
    P0("Nr.  Art  Ref     Stelle    Groesse Pfad\n");
    for (i = 0; i < HBASE; i++)
        fdline(i, task[t].std[i]);
    for (i = 1; i < nfiles; i++)
        if (files[i].refs && files[i].owner == t)
            fdline(i + HBASE, i);
}

/* LDT: welcher Selektor zeigt wohin? "Mod" ist bei DLLs Name:Segment wie
   in der MAP-Datei - so findet man die Stelle einer Schutzverletzung */
static void p_maps(int t)
{
    unsigned i, n, in, out, seg;
    const char __far *nm;
    P0("Sel  Basis     Groesse Art  RAM  Swap  Herkunft\n");
    for (i = 0; i < LDTN(t) && !full(); i++) {
        struct desc __far *d = LDT(t, i);
        unsigned long l;
        if (!d->access)
            continue;
        l = dlimit(d);
        PF("%04x %08lx %8lu %c%c%c%c ", (i << 3) | 7,
           d->base_lo | ((unsigned long)d->base_hi << 16) | ((unsigned long)(d->rsv & 0xFF00) << 16),
           l + 1, d->access & 8 ? 'c' : 'd',
           !(d->access & 8) || (d->access & 2) ? 'r' : '-',
           !(d->access & 8) && (d->access & 2) ? 'w' : '-',
           d->access & 8 ? 'x' : '-');
        n = (unsigned)(l >> 12) + 1;
        if (sa_is(d)) {
            sa_pfs(sa_lp(d), n, &in, &out);
            PF("%4u %5u  ", in, out);
        } else
            PF("%4u     -  ", n);
        if (ne_pfseg(i, &nm, &seg)) PF("%S:%u", nm, seg);   /* DLL-Code: D_ALIAS */
        else if (d->rsv & D_ALIAS) P0("Alias");
        else if (i == 0) P0("Programm, Code");
        else if (i == 1) P0("Programm, Daten");
        else P0("-");
        P0("\n");
    }
}

/* ---- wie Linux: Netz ---------------------------------------------------- */
/* net_fapi will Selektor und Offset: die Strukturen liegen auf dem Kernel-
   stapel (SS = DS = KDATA wie bei NET_SELECT in net.c) */
static void ipaddr(const unsigned char *a)
{
    unsigned i;
    for (i = 0; i < 10 && !a[i]; i++)
        ;
    if (i == 10 && a[10] == 0xFF && a[11] == 0xFF) {
        PF("%u.%u.%u.%u", a[12], a[13], a[14], a[15]);
        return;
    }
    for (i = 0; i < 16; i += 2)
        PF("%S%x", i ? W(27) : W(0), ((unsigned)a[i] << 8) | a[i + 1]);
}

static void macaddr(const unsigned char *m)
{
    unsigned i;
    for (i = 0; i < 6; i++)
        PF("%S%02x", i ? W(27) : W(0), m[i]);
}

static void n_dev(void)
{
    struct fapi_netif n;
    unsigned i, k;
    for (i = 0; ; i++) {
        n.ifc = i;
        if (net_fapi(KDATA, NET_IFINFO, (unsigned)&n, sizeof(n)))
            break;
        PF("%u: %s  ", i, n.name);
        macaddr(n.mac);
        PF("  mtu %u  irq %u  io %x  %S\n", n.mtu, n.irq, n.io, n.link & 1 ? W(28) : W(29));
        PF("   RX ok %lu err %lu drop %lu\n   TX ok %lu err %lu\n",
           n.rx_ok, n.rx_err, n.rx_drop, n.tx_ok, n.tx_err);
        for (k = 0; k < n.naddr && k < NET_MAXADDR; k++) {
            P0("   inet ");
            ipaddr(n.addr[k].a);
            P0("\n");
        }
    }
}

static void n_sock(unsigned type)
{
    struct fapi_sockinfo s;
    unsigned i;
    P0("Nr St RxQ   TxQ   Task Programm      Lokal -> Fern\n");
    for (i = 0; ; i++) {
        s.idx = i;
        if (net_fapi(KDATA, NET_SOCKLIST, (unsigned)&s, sizeof(s)))
            break;
        if (s.type != type)
            continue;
        PF("%2u %2u %-5u %-5u %4u %-13s ", i, s.state, s.rq, s.sq, s.task, s.prog);
        ipaddr(s.laddr);
        PF(":%u -> ", s.lport);
        ipaddr(s.raddr);
        PF(":%u\n", s.rport);
    }
}

static void n_arp(void)
{
    struct fapi_neigh a;
    unsigned i;
    P0("Karte Stand Alter  MAC                IP\n");
    for (i = 0; ; i++) {
        a.idx = i;
        if (net_fapi(KDATA, NET_NEIGH, (unsigned)&a, sizeof(a)))
            break;
        if (!a.state)
            continue;
        PF("%5u %5u %5u  ", a.ifc, a.state, a.age);
        macaddr(a.mac);
        P0("  ");
        ipaddr(a.ip);
        P0("\n");
    }
}

/* ---- Erzeugen ----------------------------------------------------------- */
#define NPID_OF(n)  ((int)((n) >> 16))
static int alive(int t)
{
    return t >= 0 && t < NTASK && task[t].state != T_FREE && PR(t) == t;
}

/* Datei node ab Byte win ins Fenster; count: bis zum Ende (Laenge) */
static int gen(unsigned long node, unsigned long win, unsigned count)
{
    unsigned i = (unsigned)node & 0xFF;
    int t = NPID_OF(node);
    K->win = win;
    K->pos = 0;
    K->count = count;
    switch ((unsigned)node & 0xF00) {
    case N_PID:
        if (!alive(t))
            return -1;
        switch (i) {
        case 0: p_status(t); break;
        case 1:
            PF("%s %S\n", task[t].name, (const char __far *)TARGS(t));
            break;
        case 2: p_environ(t); break;
        case 3:
            PF("%c:%S%S\n", 'A' + task[t].drive, TCWD(t)[0] == '\\' ? W(0) : W(30),
               (const char __far *)TCWD(t));
            break;
        case 4: p_fd(t); break;
        case 5: p_maps(t); break;
        }
        return 0;
    case N_NET:
        switch (i) {
        case 0: n_dev(); break;
        case 1: n_sock(SOCK_STREAM); break;
        case 2: n_sock(SOCK_DGRAM); break;
        case 3: n_arp(); break;
        }
        return 0;
    }
    switch (i) {
    case 0: g_version(); break;
    case 1: g_uptime(); break;
    case 2: g_meminfo(); break;
    case 3: g_cache(); break;
    case 4: g_tasks(); break;
    case 5: g_locks(); break;
    case 6: g_kseg(); break;
    case 7: g_drivers(); break;
    case 8: g_blkdev(); break;
    case 9: g_drives(); break;
    case 10: g_files(); break;
    case 11: g_boxes(); break;
    case 14: g_cpuinfo(); break;
    case 15: g_loadavg(); break;
    case 16: g_stat(); break;
    case 17: g_vmstat(); break;
    case 18: g_swaps(); break;
    case 19: g_filesystems(); break;
    case 20: g_mounts(); break;
    case 21: g_interrupts(); break;
    case 22: g_res(RES_IO); break;
    case 23: g_res(RES_DMA); break;
    case 24: g_iomem(); break;
    case 25: g_diskstats(); break;
    case 26: g_modules(); break;
    }
    return 0;
}

/* ---- IFS ---------------------------------------------------------------- */
/* Fernzeiger auf einen Text im Codesegment: ueber einen __based-Zeiger
   (Parameter, ?:) laese Watcom aus DS */
#define CSP(a)  ((const char __far *)MK_FP(KCODEI, (unsigned)(a)))

/* Name p (bis zum Ende, "NAME." wie "NAME") in der Tabelle -> Nummer */
static int look(const char *p, const char __far *tab, unsigned n)
{
    unsigned i, k;
    for (i = 0; i < n; i++, tab += 12) {
        for (k = 0; tab[k] && p[k] == tab[k]; k++)
            ;
        if (!tab[k] && (!p[k] || (p[k] == '.' && !p[k + 1])))
            return (int)i;
    }
    return -1;
}

/* Pfad (kanonisch) -> Knoten, NONODE = gibt es nicht */
#define NONODE  0xFFFFFFFFUL
static unsigned long find(const char *p)
{
    int t = -1, i;
    unsigned k;
    if (*p == '\\')
        p++;
    if (!*p)
        return N_DIR;
    if ((i = look(p, CSP(pnames), NPF)) >= 0)
        return i == PF_PROF && !prof_buf ? NONODE : N_ROOT + i;
    if (*p >= '0' && *p <= '9') {
        for (t = 0, k = 0; k < 2 && *p >= '0' && *p <= '9'; k++)
            t = t * 10 + *p++ - '0';
    } else if (p[0] == 'S' && p[1] == 'E' && p[2] == 'L' && p[3] == 'F') {
        t = current < 0 ? -1 : PR(current);
        p += 4;
    } else if (p[0] == 'N' && p[1] == 'E' && p[2] == 'T') {
        p += 3;
        if (!*p)
            return N_DIR + 2;
        return *p != '\\' || (i = look(p + 1, CSP(nnames), NNET)) < 0 ? NONODE : N_NET + i;
    }
    if (!alive(t))
        return NONODE;
    if (!*p)
        return ((unsigned long)t << 16) | (N_DIR + 1);
    if (*p != '\\' || (i = look(p + 1, CSP(inames), NPID)) < 0)
        return NONODE;
    return ((unsigned long)t << 16) | (N_PID + i);
}

static int __far p_mount(int d)
{
    (void)d;
    return 0;
}

static int __far p_open(int d, const char *path, struct ifs_file __far *f)
{
    unsigned long n = find(path), size;
    f->cache_clus = f->cache_pos = f->dir_clus = 0;
    if (n == NONODE || (n & 0xF00) == N_DIR)
        return IFS_ERR;
    if (n == PF_PROF) {
        prof_sel = 0;                   /* einfrieren                      */
        size = PROF_SZ;
    } else if (n == PF_DMESG) {         /* Stand beim Oeffnen: ab hier     */
        size = subst_sel ? klog_len : 0;
        f->cache_pos = (klog_head - (unsigned)size) & (KLOG_SIZE - 1);
    } else {
        if (gen(n, 0, 1))
            return IFS_ERR;
        size = K->pos;
        K->own = ++K->ser;
    }
    if ((n & 0xF00) == N_PID)           /* Nummer spaeter neu vergeben?    */
        f->dir_clus = TBORN(NPID_OF(n));
    f->drive = (unsigned char)d;
    f->first = n;
    f->size = size;
    f->attr = ATTR_RO;
    f->fsdata = K->ser;
    return 0;
}

/* aus einem Ring sel (sz Byte) ab st */
static void ring(unsigned dsel, unsigned doff, unsigned sel, unsigned st,
                 unsigned sz, unsigned len)
{
    unsigned k = sz - st < len ? sz - st : len;
    far_copy(dsel, doff, sel, st, k);
    if (k < len)
        far_copy(dsel, doff + k, sel, 0, len - k);
}

static int __far p_read(struct ifs_file __far *f, unsigned long pos,
                        unsigned sel, unsigned off, unsigned len)
{
    unsigned done = 0, n, s;
    unsigned long node = f->first, own = f->fsdata, born = f->dir_clus, win;

    if (pos >= f->size)
        return 0;
    if (len > f->size - pos)
        len = (unsigned)(f->size - pos);
    if (node == PF_PROF) {              /* aelteste Stichprobe zuerst      */
        s = (unsigned)pos + prof_i;
        if (s >= PROF_SZ || s < prof_i)
            s -= PROF_SZ;
        ring(sel, off, prof_buf, s, PROF_SZ, len);
        return (int)len;
    }
    if (node == PF_DMESG) {
        ring(sel, off, subst_sel, ((unsigned)f->cache_pos + (unsigned)pos) & (KLOG_SIZE - 1),
             KLOG_SIZE, len);
        return (int)len;
    }
    while (done < len) {
        if (K->own != own || pos < K->win || pos - K->win >= KST_BUF) {
            if ((node & 0xF00) == N_PID &&
                (!alive(NPID_OF(node)) || TBORN(NPID_OF(node)) != born))
                break;                  /* Prozess beendet                 */
            K->own = 0;
            if (gen(node, pos, 0))
                break;
            K->own = own;
        }
        if (pos >= K->pos)
            break;                      /* inzwischen kuerzer              */
        s = (unsigned)(pos - K->win);
        n = KST_BUF - s;
        if (n > K->pos - pos)
            n = (unsigned)(K->pos - pos);
        if (n > len - done)
            n = len - done;
        win = K->win;
        far_copy(sel, off + done, kst_sel, FP_OFF(K->buf) + s, n);
        if (K->own != own || K->win != win)
            continue;                   /* Seite des Programms war ausge-
                                           lagert, derweil las ein anderer */
        done += n;
        pos += n;
    }
    return (int)done;
}

static void fname(struct ifs_dirent *e, const char __far *s)
{
    unsigned k;
    for (k = 0; (e->name[k] = s[k]) != 0; k++)
        ;
}

static int __far p_readdir(int d, const char *dir, unsigned n, struct ifs_dirent *e)
{
    static const char KS self[] = "SELF";
    static const char KS net[] = "NET";
    unsigned long st, node = find(dir);
    unsigned i;
    (void)d;
    e->attr = ATTR_RO;
    if (node == N_DIR) {
        if (n >= PF_PROF && !prof_buf)
            n++;                        /* PROFILE nur mit SET PROFILE=    */
        if (n < NPF)
            fname(e, CSP(pnames[n]));
        else {
            e->attr = ATTR_DIR;
            n -= NPF;
            if (n < 2)
                fname(e, n ? CSP(net) : CSP(self));
            else {
                n -= 2;                 /* n-ter Prozess                   */
                for (i = 0; i < NTASK && (!alive(i) || n--); i++)
                    ;
                if (i == NTASK)
                    return -1;
                n = 0;
                if (i >= 10)
                    e->name[n++] = (char)('0' + i / 10);
                e->name[n++] = (char)('0' + i % 10);
                e->name[n] = 0;
            }
        }
    } else if (node == N_DIR + 2 && n < NNET)
        fname(e, CSP(nnames[n]));
    else if ((node & 0xFFFF) == N_DIR + 1 && n < NPID)
        fname(e, CSP(inames[n]));
    else
        return -1;
    e->sname[0] = 0;
    e->size = 0;                        /* unbekannt, wie bei Linux        */
    st = rtc_stamp();
    e->date = (unsigned short)(st >> 16);
    e->time = (unsigned short)st;
    return 0;
}

static int __far p_isdir(int d, const char *path)
{
    unsigned long n = find(path);
    (void)d;
    return n != NONODE && (n & 0xF00) == N_DIR;
}

static int __far p_label(int d, char *lbl, unsigned long *serial, const char *nl)
{
    (void)d;
    if (nl)
        return IFS_WP;
    lbl[0] = 'P'; lbl[1] = 'R'; lbl[2] = 'O'; lbl[3] = 'C'; lbl[4] = 0;
    if (serial)
        *serial = 0;
    return 0;
}

static int __far p_space(int d, unsigned long *r)
{
    (void)d;
    r[0] = r[1] = 0;
    return 0;
}

static int __far p_namepath(int d, const char *path, char *out, int shortn)
{
    unsigned k;
    (void)d; (void)shortn;
    for (k = 0; path[k] && k < IFS_PATHLEN - 1; k++)
        out[k] = path[k];
    out[k] = 0;
    return 0;
}

struct ifs_driver pfs_driver = {
    "PROCFS", p_mount, p_open, p_read, p_readdir, p_isdir, 0, 0, 0, 0, 0, 0,
    0, p_space, 0, p_label, p_namepath, 0
};

/* Beim Start (kmain): Laufwerk anlegen. SET PROCFS=X: oder OFF in der
   Systemumgebung (CONFIG.SYS). SET PROCFS=Y:\PFAD: ohne Buchstaben auf
   dem verdeckten Platz VOL_HID; dann -> Laufwerk Y und in path der
   kanonische Pfad ("\\PROC", gross, hoechstens max - 1 Zeichen) - das
   Einhaengen (JOIN) macht kmain. Sonst -1. */
#pragma code_seg("ITEXT", "CODE")   /* nur beim Start (INIT-SEGMENT.md) */
int __far procfs_boot(char *path, unsigned max)
{
    const char __far *e = MK_FP(env_sel, 0);    /* Systemumgebung */
    unsigned i = 0, n;
    int d = -1, b, h = -1;              /* ab Werk aus                     */
    static const char KS key[] = "PROCFS=";

    static const char KS pkey[] = "PROFILE=";

    if (env_sel)                        /* SET PROFILE=ON: Stichproben     */
        for (i = 0; e[i]; ) {
            unsigned k;
            for (k = 0; pkey[k] && e[i + k] == pkey[k]; k++)
                ;
            if (!pkey[k] && e[i + k] && (prof_buf = kseg_alloc(PROF_SZ)) != 0) {
                unsigned char __far *q = MK_FP(prof_buf, 0);
                for (k = 0; k < PROF_SZ; k++)
                    q[k] = 0;
                prof_sel = prof_buf;
                break;
            }
            while (e[i++])
                ;
        }
    i = 0;
    if (env_sel)
        while (e[i]) {
            unsigned k;
            for (k = 0; key[k] && e[i + k] == key[k]; k++)
                ;
            if (!key[k]) {
                char c = e[i + k];
                if (c >= 'a' && c <= 'z')
                    c -= 32;
                if (c >= 'C' && c <= 'Z')
                    d = c - 'A';
                break;
            }
            while (e[i++])
                ;
        }
    if (d < 0 || (e[i + 7 + 1] && e[i + 7 + 1] != ':'))
        return -1;
    e += i + 7 + 2;                     /* hinter "X:"                     */
    if (e[-1] && *e == '\\') {           /* Pfad: Verzeichnis auf X:        */
        for (n = 0; e[n] && e[n] != ' ' && n + 1 < max; n++) {
            char c = e[n];
            if (c >= 'a' && c <= 'z')
                c -= 32;
            path[n] = c == '/' ? '\\' : c;
        }
        if (e[n] && e[n] != ' ')
            return -1;                  /* zu lang                         */
        while (n > 1 && path[n - 1] == '\\')
            n--;
        path[n] = 0;
        if (n < 2 || !vol[d].used)
            return -1;                  /* Stamm, kein Laufwerk            */
        h = d;
        d = VOL_HID;
    } else if (e[-1] && *e && *e != ' ')
        return -1;
    if (vol[d].used || vol[d].present)
        return -1;
    for (b = 2; b < nblk && blk[b].bsize; b++)
        ;
    if (b >= NBLK)
        return -1;
    if (!(kst_sel = kseg_alloc(sizeof(struct kst))))
        return -1;
    K->lcnt = 500;
    if (b == nblk)
        nblk++;
    blk[b].drv = DRV_UFS;
    blk[b].bsize = 512;
    blk[b].blocks = 0;
    blk[b].rem = blk[b].grp = 0;
    vol[d].blk = b;
    vol[d].start = 0;
    vol[d].drv = &pfs_driver;
    vol[d].mod = -1;
    vol[d].locked = 0;
    vol[d].present = 1;
    vol[d].used = 1;
    pfs_drive = (signed char)d;
    return h;
}
#pragma code_seg("PTEXT", "CODE")
