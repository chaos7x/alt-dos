/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - PROCFS (PTEXT, Selektor KPROCFS; seit 6.8 nicht mehr in
 * ATDOS.SYS, sondern in \\DOS\\SYSTEM\\PROCFS.BIN - cfgboot.c procfs_boot
 * laedt sie nur mit SET PROCFS=): Zustand des Kernels als Textdateien auf
 * einem eigenen Laufwerk, Vorbild /proc von Linux. Vorgabe P:, anderer
 * Buchstabe mit SET PROCFS=X: in der CONFIG.SYS, SET PROCFS=OFF schaltet
 * es ab. SET PROCFS=C:\PROC (6.6) haengt es ohne Buchstaben auf dem
 * verdeckten Platz VOL_HID als Verzeichnis ein (JOIN, kmain legt es an).
 *
 * Nur lesend bis auf die Stellwerte unter \\SYS mit einer Schreibfunktion
 * (ents[].w, seit 6.9: \\SYS\\VM\\SWAPPINESS). Aufbau und Namen nach Linux (23.12.2026, eigener Code): im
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
 * liest der Code ueber CS (KPROCFS ist lesbar) - ein __segname mit dem
 * Namen des Segments ergaebe ein eigenes FAR_DATA-Segment hinter DGROUP.
 */
#include "procfs.h"
#include "../build/version.h"
#include <stdarg.h>

extern unsigned klock_depth;
extern unsigned char bkl_hold, vk_owner[NVOL + 1];
extern unsigned char dl_owner[NDRV + 2 + NXG], dl_depth[NDRV + 2 + NXG];
extern signed char xg_drv[NXG];
extern unsigned char xg_grp[NXG], kseg_own[NKSEG];
unsigned __far kstk_unused(int t);      /* kernel.c: Fuellstand des Stapels */
extern unsigned long bc_hits, bc_miss;
extern unsigned bc_n, bc_ndirty, bc_nch, bc_present, bc_minch;
extern struct ifsmodent ifsmod[];
extern int nifsmod;
extern unsigned pt_sel;
extern unsigned long sa_clean, sa_pre, sa_runs;     /* segpg.c           */
extern unsigned sa_kept;
void __far swap_ops(unsigned long *outs, unsigned long *ins);  /* swap.c  */
void __far sa_pfs(unsigned long lp, unsigned n, unsigned *in, unsigned *out);
int __far ne_pfs(unsigned m, const char __far **path, unsigned *refs, unsigned *nseg);
int __far ne_pfseg(unsigned idx, const char __far **name, unsigned *seg);
void __far v86_pfs(int t, unsigned *v); /* v86.c: Zustand einer Box     */
unsigned long __far kf_mem_avail_kb(void);

unsigned kst_sel;                       /* struct kst, 0 = PROCFS aus     */
unsigned prof_sel, prof_i;              /* start.asm irq0: Stichproben    */
unsigned prof_buf;                      /* (SET PROFILE=, 6.6)            */
signed char pfs_drive = -1;             /* cfgboot.c procfs_boot          */

/* ---- Ausgabe ------------------------------------------------------------ */
void ch(char c)
{
    struct kst __far *k = K;
    unsigned long o = k->pos++ - k->win;        /* vor dem Fenster: riesig */
    if (o < KST_BUF)
        k->buf[(unsigned)o] = c;
}

/* Fenster voll und die Gesamtlaenge egal: lange Schleifen hoeren auf */
int full(void)
{
    return !K->count && K->pos - K->win >= KST_BUF && K->pos >= K->win;
}

/* v / dv, Rest nach *r - ohne __U4D (zweimal DIV 32/16) */
unsigned long ddiv(unsigned long v, unsigned dv, unsigned *r)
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

/* Mini-printf: %[-][0][Breite][l](u|d|x|X|c|s|S), %% (x klein wie Linux) */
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
        case 'd': case 'u': case 'x': case 'X':
            if (lng)
                v = va_arg(ap, unsigned long);
            else if (*f == 'd') {
                int i = va_arg(ap, int);
                if (i < 0) { neg = 1; i = -i; }
                v = (unsigned)i;
            } else
                v = va_arg(ap, unsigned);
            if (*f == 'x' || *f == 'X') {
                do { k = (unsigned)v & 15; b[n++] = (char)(k < 10 ? '0' + k : *f - 23 + k - 10); v >>= 4; } while (v);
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
    "DOS-Box", "NE", "FX", ":", "up", "down", "\\", "0", " "
};
#define W(i) ((const char __far *)MK_FP(KPROCFS, (unsigned)words[i]))

/* ---- Hilfen ------------------------------------------------------------- */
const char __far *tname(int t)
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

void sec(unsigned long tk)       /* Takte -> h:mm:ss                */
{
    unsigned long s;
    unsigned r, ss, mm;
    s = ddiv(tk, 100, &r);
    s = ddiv(s, 60, &ss);
    s = ddiv(s, 60, &mm);
    PF("%lu:%02u:%02u", s, mm, ss);
}

unsigned long dbase(int i)
{
    struct desc *d = &gdt[i];
    return (d->base_lo | ((unsigned long)d->base_hi << 16) |
            ((unsigned long)(d->rsv & 0xFF00) << 16)) - KALIAS;
}

/* ---- Dateien ------------------------------------------------------------ */
static void g_version(void)             /* erste Zeile wie Linux          */
{
    P0("AT-DOS version " ATDOS_VER " (" ATDOS_REV ") (Open Watcom C) #" ATDOS_BUILD " " ATDOS_DATE "\n");
    PF("FAPI %x, Tasks %u, Treiber %u, Kernelsegmente %u, Laufwerke %u\n",
       FAPI_VERSION, (unsigned)ntask, NDRV, NKSEG, NDRIVE);
}

static void g_uptime(void)              /* Laufzeit und Leerlauf in s     */
{
    unsigned r, q;
    unsigned long a = ddiv(get_ticks(), 100, &r), b = ddiv(K->cpu[2], 100, &q);
    PF("%lu.%02u %lu.%02u\n", a, r, b, q);
}

static void mi(const char __far *n, unsigned long kb)
{
    PF("%-15S %8lu kB\n", n, kb);
}
#define MI(n, v) do { static const char KS f_[] = n; mi(CSP(f_), v); } while (0)

static unsigned ntasks(void)
{
    unsigned i, n = 0;
    for (i = 0; i < NTASK; i++)
        if (task[i].state != T_FREE)
            n++;
    return n;
}

static void g_meminfo(void)             /* Namen wie Linux, Eigenes hinten */
{
    unsigned long tk, uk;
    swap_info(&tk, &uk);
    MI("MemTotal:", mem_total_kb());
    MI("MemFree:", mem_free_kb());
    MI("MemAvailable:", kf_mem_avail_kb());
    MI("Cached:", (unsigned long)bc_present << 2);
    MI("SwapCached:", (unsigned long)sa_kept << 2);
    MI("SwapTotal:", tk);
    MI("SwapFree:", tk - uk);
    MI("Dirty:", (unsigned long)bc_ndirty << 1);
    MI("AnonPages:", (unsigned long)alloc_units << 2);
    MI("KernelStack:", (unsigned long)ntasks() << 2);
    MI("Installed:", mem_ram_kb());
    MI("Programs:", (unsigned long)image_units << 2);
    MI("DosBoxes:", box_pages() << 2);
    MI("LazyPages:", sa_lazy << 2);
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
           (const char __far *)MK_FP(KPROCFS, (unsigned)kinds[f->kind < 11 ? f->kind : 4]), f->pos, f->kind == OF_FILE ? f->f.size : 0UL);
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
int cpuid(unsigned long *q)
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
    static const char KS fl[32][8] = {
        "fpu", "vme", "de", "pse", "tsc", "msr", "pae", "mce",
        "cx8", "apic", "", "sep", "mtrr", "pge", "mca", "cmov",
        "pat", "pse36", "pn", "clflush", "", "dts", "acpi", "mmx",
        "fxsr", "sse", "sse2", "ss", "ht", "tm", "ia64", "pbe" };
    static const struct { char b, n[11]; } KS fx[9] = {
        { 0, "pni" }, { 1, "pclmulqdq" }, { 9, "ssse3" }, { 19, "sse4_1" },
        { 20, "sse4_2" }, { 23, "popcnt" }, { 25, "aes" }, { 28, "avx" },
        { 31, "hypervisor" } };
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
                PF(" %S", (const char __far *)MK_FP(KPROCFS, (unsigned)fl[i]));
        for (i = 0; i < 9; i++)         /* ECX, Namen wie Linux           */
            if (q[2] & 1UL << fx[i].b)
                PF(" %S", (const char __far *)MK_FP(KPROCFS, (unsigned)fx[i].n));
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

/* v * m ohne __U4M */
static unsigned long lmul(unsigned long v, unsigned m)
{
    unsigned long r = 0;
    for (; m; m >>= 1, v <<= 1)
        if (m & 1)
            r += v;
    return r;
}

/* Datum << 16 | Zeit im FAT-Format -> Sekunden seit 1.1.1970 (Ortszeit) */
unsigned long epoch(unsigned long st)
{
    static const unsigned KS cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    unsigned d = (unsigned)(st >> 16), t = (unsigned)st;
    unsigned y = d >> 9, m = (d >> 5) & 15, n;  /* y ab 1980 (Schaltjahr) */
    n = 3652 + y * 365 + ((y + 3) >> 2) + cum[m - 1] + (d & 31) - 1;
    if (!(y & 3) && m > 2)
        n++;
    return lmul(86400UL, n) + lmul(3600UL, t >> 11) + ((t >> 5) & 63) * 60 + ((t & 31) << 1);
}

static unsigned long btime(void)        /* einmal bestimmt, bleibt gleich */
{
    unsigned r;
    if (!K->btime)
        K->btime = epoch(rtc_stamp()) - ddiv(get_ticks(), 100, &r);
    return K->btime;
}

static void g_stat(void)
{
    unsigned i, r, b;
    unsigned long s = get_ticks();
    /* user nice system idle iowait irq softirq steal guest (user enthaelt
       guest = DOS-Boxen, wie bei Linux) */
    for (i = 0; i < 2; i++)             /* cpu = Summe, cpu0 = die eine    */
        PF("cpu%S %lu 0 %lu %lu 0 0 0 0 %lu 0\n", i ? W(31) : W(32), K->cpu[0] + K->cpu[3],
           K->cpu[1], K->cpu[2], K->cpu[3]);
    for (i = 1; i < 16; i++)
        s += K->irq[i];
    PF("intr %lu %lu", s, get_ticks());
    for (i = 1; i < 16; i++)
        PF(" %lu", K->irq[i]);
    nproc(&r, &b);
    PF("\nctxt %lu\nbtime %lu\nprocesses %lu\n", K->ctxt, btime(), K->forks);
    PF("procs_running %u\nprocs_blocked %u\n", r, b);
}

static void g_vmstat(void)
{
    unsigned long so, si, vo, vr;
    swap_ops(&so, &si);
    sa_vinfo(&vo, &vr);
    PF("nr_free_pages %lu\nnr_file_pages %u\nnr_dirty_blocks %u\n",
       mem_free_kb() >> 2, bc_present, bc_ndirty);
    PF("nr_anon_pages %lu\nnr_lazy_pages %lu\nnr_box_pages %lu\n",
       (unsigned long)alloc_units, sa_lazy, box_pages());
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
        PF("%-32S ", (const char __far *)MK_FP(KPROCFS, (unsigned)nm));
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
    char unc[80];
    int d;
    for (d = 0; d < NVOL; d++) {
        struct volume *v = &vol[d];
        if (!v->present && !v->used)
            continue;
        if (v->drv == &pfs_driver) P0("proc     ");
        else if (v->part) PF("blk%up%-3u ", v->blk,
                             IS_GPTPART(v->part) ? v->part - GPT_PART + 1 : v->part);
        else if (!ufs_unc(d, unc, sizeof(unc))) PF("%s ", unc);
        else PF("blk%-5u ", v->blk);
        if (join_drv[d] >= 0 && pt_sel) /* JOIN, MOUNT=, PROCFS=C:\PROC   */
            PF("%c:%S", 'A' + join_drv[d],
               (const char __far *)MK_FP(pt_sel, (NDRIVE + d) * IFS_PATHLEN));
        else if (d < NDRIVE) PF("%c:\\", 'A' + d);
        else P0("-");
        PF(" %S %S%S%S 0 0\n", fsname(v), v->used && v->drv && v->drv->write &&
           blk[v->blk].bsize != 2048 ? W(19) : W(20), v->locked ? W(18) : W(0),
           v->was_dirty ? W(17) : W(0));
    }
    for (d = 0; d < NDRIVE; d++)
        if (subst_drv[d] >= 0 && pt_sel)
            PF("%c:%S %c:\\ SUBST bind 0 0\n", 'A' + subst_drv[d],
               (const char __far *)MK_FP(pt_sel, d * IFS_PATHLEN), 'A' + d);
}

static void g_interrupts(void)          /* wie Linux mit einem XT-PIC     */
{
    unsigned i, k, n;
    P0("           CPU0\n");
    for (i = 0; i < 16; i++) {
        for (k = i, n = 0; k < 48; k += 16)     /* drei Plaetze (geteilt)  */
            if (irq_hcs[k])
                n++;
        if (!n && i > 2 && i != 6 && !K->irq[i])
            continue;
        PF("%3u: %10lu    XT-PIC  ", i, i ? K->irq[i] : get_ticks());
        if (i == 0) P0("timer");
        else if (i == 1) P0("keyboard");
        else if (i == 2) P0("cascade");
        else if (i == 6) P0("floppy");
        else for (k = i, n = 0; k < 48; k += 16)
            if (irq_hcs[k])
                PF("%S%s", n++ ? W(23) : W(0), drv[(irq_hcs[k] - DRVC_SEL(0)) >> 4].name);
        P0("\n");
    }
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
        k->rdtk += get_ticks() - t0;
    } else {
        k->wr++;
        k->wrsec += n;
        k->wrtk += get_ticks() - t0;
    }
    if (current >= 0) {
        struct kpio __far *q = &K->io[current];
        if (r->cmd == DRV_READ) q->rdsec += blk[b].bsize == 2048 ? n << 2 : n;
        else q->wrsec += n;
    }
}

/* ---- Zaehler je Task (kernel.c ruft nur mit kst_sel) -------------------- */
void __far pf_ctxt(void)                /* current gibt ab                */
{
    struct kst __far *k = K;
    struct task *p = &task[current];
    k->ctxt++;
    if (current < 0 || p->state == T_FREE)
        return;
    if (p->state == T_READY && p->wake <= get_ticks())
        k->io[current].invol++;         /* Zeitscheibe um oder Vorrang    */
    else
        k->io[current].vol++;
}

void __far pf_born(int t)
{
    unsigned i;
    unsigned char __far *p = (unsigned char __far *)&K->io[t];
    K->forks++;
    for (i = 0; i < sizeof(struct kpio); i++)
        p[i] = 0;
}

void __far pf_io(int wr, unsigned r)    /* r: Byte oder FAPI_ERR*         */
{
    struct kpio __far *q = &K->io[current];
    if (r > 0x7FFF)
        r = 0;
    if (wr) q->syscw++, q->wchar += r;
    else q->syscr++, q->rchar += r;
}

/* major minor Name, dann gelesen (Auftraege, zusammengefasst, Sektoren,
   ms), geschrieben (ebenso), laufend, ms beschaeftigt, ms gewichtet.
   major = Nummer des Blockgeraets, minor 0 = das ganze Geraet */
static void g_diskstats(void)
{
    int b;
    for (b = 0; b < nblk; b++) {
        struct kdisk __far *k = &K->disk[b];
        unsigned long r = lmul(k->rdtk, 10), w = lmul(k->wrtk, 10);
        if (blk[b].drv < 0)             /* Diskette, Loop, Netz: kein Treiber */
            continue;
        PF("%4u %7u blk%u %lu 0 %lu %lu ", b, 0, b, k->rd, k->rdsec, r);
        PF("%lu 0 %lu %lu 0 %lu %lu\n", k->wr, k->wrsec, w, r + w, r + w);
    }
}

/* Treiber und IFS-Module wie die Module von Linux: Name, Groesse (Code
   und Daten), Benutzer (Blockgeraete), Adresse */
static void g_modules(void)
{
    int d;
    for (d = 0; d < NDRV; d++)
        if (drv[d].used) {
            struct desc *c = &gdt[DRVC_IDX(d)];
            unsigned long sz = (unsigned long)c->limit + 1;
            if (dbase(DRVC_IDX(d) + 1) != dbase(DRVC_IDX(d)))
                sz += (unsigned long)c[1].limit + 1;
            PF("%s %lu %u - Live 0x%08lx\n", drv[d].name, sz, drv[d].cnt, dbase(DRVC_IDX(d)));
        }
}

static void g_dlls(void)                /* DLLs (NE)                      */
{
    unsigned m, r, n;
    int x;
    const char __far *p;
    P0("Nr Ref Segmente  Pfad\n");
    for (m = 0; (x = ne_pfs(m, &p, &r, &n)) >= 0; m++)
        if (x)
            PF("%2u %3u %8u  %S\n", m, r, n, p);
}

/* Zustand als Buchstabe wie bei Linux: R rechnet, D wartet auf eine Platte,
   S schlaeft (auch: wartet auf Kind, Taste, Karte), T angehalten */
char statech(int t)
{
    struct task *p = &task[t];
    if (p->state == T_SUSP)
        return 'T';
    if (p->state == T_READY && (t == current || p->wake <= get_ticks()))
        return 'R';
    return p->state == T_BLOCK && (p->vkey || p->eakey) ? 'D' : 'S';
}

/* ---- wie Linux: je Prozess ---------------------------------------------- */
/* Seiten eines Segments: Adresse und Groesse aus dem Deskriptor */
static unsigned long dlimit(struct desc __far *d)
{
    unsigned long l = d->limit | ((unsigned long)(d->rsv & 15) << 16);
    return d->rsv & 0x80 ? (l << 12) | 0xFFF : l;
}

/* Speicher eines Prozesses in Seiten: ueber die LDT */
void pmem(int t, struct pmem *m)
{
    unsigned i, a, b;
    m->sz = m->in = m->out = m->shr = 0;
    m->n = 0;
    if (task[t].v86) {                  /* DOS-Box: ihre Seiten im Speicher */
        m->sz = m->in = v86_pg[t];
        return;
    }
    for (i = 0; i < LDTN(t); i++) {
        struct desc __far *d = LDT(t, i);
        if (!d->access || (d->rsv & D_ALIAS))
            continue;
        m->n++;
        a = (unsigned)(dlimit(d) >> 12) + 1;
        if (NE_SH(i)) {
            m->shr += a;
            continue;
        }
        m->sz += a;
        if (sa_is(d)) {
            sa_pfs(sa_lp(d), a, &a, &b);
            m->in += a;
            m->out += b;
        } else
            m->in += a;
    }
}

static const char KS stn[4][13] = { "running", "sleeping", "disk sleep", "stopped" };
static void p_status(int t)             /* Zeilen wie Linux, Eigenes hinten */
{
    struct task *p = &task[t];
    struct pmem m;
    unsigned i, n = 0;
    char c = statech(t);
    PF("Name:\t%s\nState:\t%c (%S)\n", p->name, c,
       CSP(stn[c == 'R' ? 0 : c == 'S' ? 1 : c == 'D' ? 2 : 3]));
    for (i = 0; i < NTASK; i++)
        if (task[i].state != T_FREE && PR(i) == PR(t))
            n++;
    PF("Tgid:\t%u\nPid:\t%d\nPPid:\t%d\nFDSize:\t%u\n", PR(t), t, p->parent, nfiles);
    pmem(PR(t), &m);
    if (p->v86)
        PF("VmRSS:\t%8lu kB\n", m.in << 2);
    else
        PF("VmSize:\t%8lu kB\nVmRSS:\t%8lu kB\nRssShmem:\t%8lu kB\nVmSwap:\t%8lu kB\n",
           m.sz << 2, m.in << 2, m.shr << 2, m.out << 2);
    PF("Threads:\t%u\nSigPnd:\t%016x\nSigCgt:\t%016x\n", n, p->sig_pending, p->sig_mask);
    PF("Session:\t%d\nType:\t%S\nPriority:\t%u/%u\n", p->session,
       p->v86 ? W(24) : p->nemods & 0x8000u ? W(25) : W(26), p->prty >> 5, p->prty & 31);
    P0("Age:\t");
    sec(get_ticks() - TBORN(t));
    P0("\nCpuTime:\t");
    sec(p->cpu);
    if (!p->v86)
        PF("\nSegments:\t%u/%u", m.n, LDTN(t));
    PF("\nvoluntary_ctxt_switches:\t%lu\nnonvoluntary_ctxt_switches:\t%lu",
       K->io[t].vol, K->io[t].invol);
    PF("\nKernelStack:\t%u Byte nie benutzt\nLocks:\t", kstk_unused(t) * 2);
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

/* dieselbe Abfrage wie LSOF (oflist.c); Art und Nummer wie die Links in
   /proc/<pid>/fd: pipe:[n], socket:[n] */
static void p_fd(int t)
{
    struct fapi_ofile r;
    r.next = 0;
    P0("Nr.  Art  Ref     Stelle    Groesse Pfad\n");
    while (!full() && !of_list(t, (struct fapi_ofile __far *)&r)) {
        if (r.kind == OFK_DIR)
            continue;
        PF("%3u  %-4S %3u %10lu %10lu ", r.fd,
           (const char __far *)MK_FP(KPROCFS, (unsigned)kinds[r.kind < 11 ? r.kind : 4]),
           r.refs, r.pos, r.size);
        if (r.kind == OFK_FILE && !r.path[0]) P0("-");       /* wird geoeffnet */
        else if (r.kind == OFK_FILE) PF("%c:%s", r.drive < NDRIVE ? 'A' + r.drive : '-', r.path);
        else if (r.kind == OFK_PIPER || r.kind == OFK_PIPEW) PF("pipe:[%u]", r.id);
        else if (r.kind == OFK_SOCK) PF("socket:[%u]", r.id);
        else if (r.kind == OFK_NPIPE) PF("%s", r.path);
        else if (r.kind == OFK_LPT) PF("LPT%u", r.drive + 1);
        else if (r.kind == OFK_COM) PF("COM%u", r.drive + 1);
        else if (r.kind == OFK_DRIVE && !(r.flags & OFF_DISK) && r.drive < NDRIVE)
            PF("%c:", 'A' + r.drive);
        if (r.kind == OFK_FILE && r.id)
            PF(" (Stelle + %u * 4 GB, Groesse ab %u * 4 GB)", r.rsv, r.id);
        if (r.flags & OFF_INHERIT) P0(" (geerbt)");
        P0("\n");
    }
}

/* LDT: welcher Selektor zeigt wohin? "Mod" ist bei DLLs Name:Segment wie
   in der MAP-Datei - so findet man die Stelle einer Schutzverletzung */
void p_maps(int t)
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
void ipaddr(const unsigned char *a)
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

void macaddr(const unsigned char *m)
{
    unsigned i;
    for (i = 0; i < 6; i++)
        PF("%S%02x", i ? W(27) : W(0), m[i]);
}

/* ---- Erzeugen ----------------------------------------------------------- */
#define NPID_OF(n)  ((int)((n) >> 16))
int alive(int t)
{
    return t >= 0 && t < NTASK && task[t].state != T_FREE && PR(t) == t;
}

/* ---- Verzeichnisbaum ---------------------------------------------------- */
static void p_cmdline(int t)
{
    PF("%s %S\n", task[t].name, (const char __far *)TARGS(t));
}
static void p_cwd(int t)
{
    struct fapi_ofile r;                /* erste Zeile: aktuelles Laufwerk */
    r.next = 0;
    while (!of_list(PR(t), (struct fapi_ofile __far *)&r) && r.kind == OFK_DIR)
        PF("%c:%s\n", r.drive < NDRIVE ? 'A' + r.drive : '-', r.path);
}
static void f_ring(void) { }            /* DMESG, PROFILE: p_read direkt  */

static void f_kmsg(void)                /* wie DMESG -r: <Stufe>[Zeit] Text */
{
    const char __far *r = MK_FP(subst_sel, 0);
    unsigned n = subst_sel ? klog_len : 0, i = klog_head - n;
    char c, bol = 2;                    /* 2: angeschnittene erste Zeile  */
    for (; n && !full(); n--, i++) {
        c = r[i & (klog_sz - 1)];
        if (bol && (c == '[' || KL_ISLVL(c))) {
            ch('<');
            ch((char)(c == '[' ? '6' : '0' + (c & 7)));
            ch('>');
            c = '[';
            bol = 0;
        }
        if (bol < 2)
            ch(c);
        if (c == '\n')
            bol = 1;
    }
}

/* Namen wie Linux (Gross: wie DIR sie zeigt); was Linux nicht hat, steht
   darunter. Reihenfolge = Reihenfolge in DIR, Verzeichnisse hinten */
static const struct pent KS ents[] = {
    { "APM",         D_ROOT, 0, g_apm },
    { "BUDDYINFO",   D_ROOT, 0, g_buddy },
    { "CMDLINE",     D_ROOT, 0, g_cmdline },
    { "CONSOLES",     D_ROOT, 0, g_consoles },
    { "CPUINFO",     D_ROOT, 0, g_cpuinfo },
    { "DEVICES",     D_ROOT, 0, g_devices },
    { "DISKSTATS",   D_ROOT, 0, g_diskstats },
    { "DMA",         D_ROOT, 0, g_dma },
    { "FB",          D_ROOT, 0, g_fb },
    { "FILESYSTEMS", D_ROOT, 0, g_filesystems },
    { "INTERRUPTS",  D_ROOT, 0, g_interrupts },
    { "IOMEM",       D_ROOT, 0, g_iomem },
    { "IOPORTS",     D_ROOT, 0, g_ioports },
    { "LOADAVG",     D_ROOT, 0, g_loadavg },
    { "LOCKS",       D_ROOT, 0, g_locks },
    { "MEMINFO",     D_ROOT, 0, g_meminfo },
    { "MODULES",     D_ROOT, 0, g_modules },
    { "MOUNTS",      D_ROOT, 0, g_mounts },
    { "MTRR",        D_ROOT, 0, g_mtrr },
    { "PARTITIONS",  D_ROOT, 0, g_partitions },
    { "PCI",         D_ROOT, 0, g_pci },
    { "STAT",        D_ROOT, 0, g_stat },
    { "SWAPS",       D_ROOT, 0, g_swaps },
    { "UPTIME",      D_ROOT, 0, g_uptime },
    { "VERSION",     D_ROOT, 0, g_version },
    { "VMSTAT",      D_ROOT, 0, g_vmstat },
    /* nur AT-DOS */
    { "BLKDEV",      D_ROOT, 0, g_blkdev },
    { "BOXES",       D_ROOT, 0, g_boxes },
    { "CACHE",       D_ROOT, 0, g_cache },
    { "DLLS",        D_ROOT, 0, g_dlls },
    { "DMESG",       D_ROOT, 0, f_ring },
    { "KMSG",        D_ROOT, 0, f_kmsg },
    { "DRIVERS",     D_ROOT, 0, g_drivers },
    { "DRIVES",      D_ROOT, 0, g_drives },
    { "FILES",       D_ROOT, 0, g_files },
    { "KSEG",        D_ROOT, 0, g_kseg },
    { "PIPES",       D_ROOT, 0, g_pipes },
    { "PROFILE",     D_ROOT, 0, f_ring },
    { "TASKS",       D_ROOT, 0, g_tasks },
    { "ASOUND",      D_ROOT, D_ASOUND, 0 },
    { "BUS",         D_ROOT, D_BUS, 0 },
    { "DRIVER",      D_ROOT, D_DRIVER, 0 },
    { "FS",          D_ROOT, D_FS, 0 },
    { "NET",         D_ROOT, D_NET, 0 },
    { "SYS",         D_ROOT, D_SYS, 0 },
    { "SYSVIPC",     D_ROOT, D_IPC, 0 },
    { "TTY",         D_ROOT, D_TTY, 0 },
    { "CARDS",       D_ASOUND, 0, g_cards },
    { "INPUT",       D_BUS, D_BINP, 0 },
    { "PCI",         D_BUS, D_BPCI, 0 },
    { "USB",         D_BUS, D_BUSB, 0 },
    { "DEVICES",     D_BINP, 0, g_binp },
    { "DEVICES",     D_BPCI, 0, g_bpci },
    { "DEVICES",     D_BUSB, 0, g_busb },
    { "RTC",         D_DRIVER, 0, g_rtc },
    { "ARP",         D_NET, 0, n_arp },
    { "DEV",         D_NET, 0, n_dev },
    { "IF_INET6",    D_NET, 0, n_inet6 },
    { "IPV6_ROUTE",   D_NET, 0, n_route6 },
    { "NETSTAT",     D_NET, 0, n_netstat },
    { "PNP",         D_NET, 0, n_pnp },
    { "ROUTE",       D_NET, 0, n_route },
    { "SNMP",        D_NET, 0, n_snmp },
    { "SNMP6",       D_NET, 0, n_snmp6 },
    { "SOCKSTAT",    D_NET, 0, n_sockstat },
    { "SOCKSTAT6",    D_NET, 0, n_sockst6 },
    { "TCP",         D_NET, 0, n_tcp },
    { "TCP6",        D_NET, 0, n_tcp6 },
    { "UDP",         D_NET, 0, n_udp },
    { "UDP6",        D_NET, 0, n_udp6 },
    { "ADDR",        D_NET, 0, n_inet },        /* nur AT-DOS: lesbar     */
    { "FIREWALL",     D_NET, 0, n_fw },
    { "NDISC",       D_NET, 0, n_ndisc },
    { "SOCKETS",     D_NET, 0, n_sockets },
    { "TCPINFO",     D_NET, 0, n_tcpinfo },
    { "CIFS",        D_FS, D_CIFS, 0 },
    { "DEBUGDATA",   D_CIFS, 0, g_cifs },
    { "STATS",       D_CIFS, 0, g_cifsst },
    { "DEV",          D_SYS, D_SDEV, 0 },
    { "FS",          D_SYS, D_SFS, 0 },
    { "KERNEL",      D_SYS, D_SKERN, 0 },
    { "NET",          D_SYS, D_SNET, 0 },
    { "VM",          D_SYS, D_SVM, 0 },
    { "CDROM",        D_SDEV, D_SCD, 0 },
    { "INFO",         D_SCD, 0, g_cdinfo },
    { "IPV4",         D_SNET, D_SIP4, 0 },
    { "IP_DEFAULT_TTL",D_SIP4, 0, g_ttl },
    { "IP_FORWARD",   D_SIP4, 0, g_zero },
    { "IP_LOCAL_PORT_RANGE",D_SIP4, 0, g_ports },
    { "SWAPPINESS",  D_SVM, 0, g_swappy, w_swappy },
    { "FILE-MAX",    D_SFS, 0, g_filemax },
    { "FILE-NR",     D_SFS, 0, g_filenr },
    { "DOMAINNAME",  D_SKERN, 0, g_domain },
    { "HOSTNAME",    D_SKERN, 0, g_host },
    { "MSGMNI",      D_SKERN, 0, g_msgmni },
    { "OSRELEASE",   D_SKERN, 0, g_osrel },
    { "OSTYPE",      D_SKERN, 0, g_ostype },
    { "PID_MAX",     D_SKERN, 0, g_pidmax },
    { "RANDOM",       D_SKERN, D_SRND, 0 },
    { "BOOT_ID",      D_SRND, 0, g_bootid },
    { "UUID",         D_SRND, 0, g_uuid },
    { "SHMMAX",      D_SKERN, 0, g_shmmax },
    { "SHMMNI",      D_SKERN, 0, g_shmmni },
    { "THREADS-MAX", D_SKERN, 0, g_pidmax },
    { "VERSION",     D_SKERN, 0, g_osver },
    { "MSG",         D_IPC, 0, g_msg },
    { "SEM",         D_IPC, 0, g_sem },
    { "SHM",         D_IPC, 0, g_shm },
    { "DRIVER",      D_TTY, D_TTYDRV, 0 },
    { "DRIVERS",      D_TTY, 0, g_ttydrv },
    { "SERIAL",      D_TTYDRV, 0, g_serial },
    { "CMDLINE",     D_PID, 0, p_cmdline },
    { "COMM",        D_PID, 0, p_comm },
    { "CWD",         D_PID, 0, p_cwd },
    { "ENVIRON",     D_PID, 0, p_environ },
    { "EXE",          D_PID, 0, p_exe },
    { "FD",          D_PID, 0, p_fd },
    { "IO",           D_PID, 0, p_io },
    { "LIMITS",      D_PID, 0, p_limits },
    { "MAPS",        D_PID, 0, p_maps },
    { "MOUNTS",      D_PID, 0, g_mounts },
    { "ROOT",        D_PID, 0, p_root },
    { "SCHEDSTAT",    D_PID, 0, p_sched },
    { "SMAPS_ROLLUP", D_PID, 0, p_smaps },
    { "STAT",        D_PID, 0, p_stat },
    { "STATM",       D_PID, 0, p_statm },
    { "STATUS",      D_PID, 0, p_status },
    { "WCHAN",       D_PID, 0, p_wchan },
    { "TASK",        D_PID, D_TASK, 0 },
    { "COMM",        D_TID, 0, p_comm },
    { "CHILDREN",     D_TID, 0, p_childr },
    { "IO",           D_TID, 0, p_tio },
    { "SCHEDSTAT",    D_TID, 0, p_sched },
    { "STAT",        D_TID, 0, p_stat },
    { "STATUS",      D_TID, 0, p_status },
    { "WCHAN",       D_TID, 0, p_wchan },
};
#define NENT    (sizeof(ents) / sizeof(ents[0]))
#define ENT(i)  ((const struct pent __far *)MK_FP(KPROCFS, (unsigned)ents + (i) * sizeof(struct pent)))

/* Knoten: unten Eintrag in ents[] oder 8000h | Verzeichnis, oben Prozess
   bzw. Thread (FFFFh = keiner) */
#define NODE(t, n)  (((unsigned long)(unsigned)(t) << 16) | (unsigned)(n))
#define ISDIR(n)    ((unsigned)(n) & 0x8000u)
#define NONODE      0xFFFFFFFFUL
static int isring(unsigned long node, char c)   /* 'D'MESG, 'P'ROFILE      */
{
    const struct pent __far *e = ENT((unsigned)node);
    return !ISDIR(node) && e->f == (void (*)())f_ring && e->n[0] == c;
}

static int talive(int t)                /* Prozess oder Thread            */
{
    return t >= 0 && t < NTASK && task[t].state != T_FREE;
}

/* Datei node ab Byte win ins Fenster; count: bis zum Ende (Laenge) */
static int gen(unsigned long node, unsigned long win, unsigned count)
{
    int t = NPID_OF(node);
    void (*f)(int) = (void (*)(int))ENT((unsigned)node)->f;
    K->win = win;
    K->pos = 0;
    K->count = count;
    if (t != -1 && !talive(t))
        return -1;
    f(t);
    return 0;
}

/* ---- IFS ---------------------------------------------------------------- */
/* Beginnt p mit dem Teil s (danach '\\' oder Ende, "NAME." wie "NAME")?
   -> Laenge bis hinter den Trenner, 0 = nein */
static unsigned part(const char *p, const char __far *s)
{
    unsigned k;
    for (k = 0; s[k] && p[k] == s[k]; k++)
        ;
    if (s[k])
        return 0;
    if (p[k] == '.' && !p[k + 1])
        k++;
    return !p[k] ? k : p[k] == '\\' ? k + 1 : 0;
}

static unsigned pnum(const char *p, int *t)     /* Teil ist eine Nummer   */
{
    unsigned k;
    for (k = 0, *t = 0; k < 3 && p[k] >= '0' && p[k] <= '9'; k++)
        *t = *t * 10 + p[k] - '0';
    return !k || (p[k] && p[k] != '\\') ? 0 : p[k] ? k + 1 : k;
}

/* Pfad (kanonisch) -> Knoten, NONODE = gibt es nicht */
static const char KS self[] = "SELF";
static const char KS thself[] = "THREAD-SELF";
static unsigned long find(const char *p)
{
    unsigned dir = D_ROOT, i, k;
    int t = -1, x;
    if (*p == '\\')
        p++;
    while (*p) {
        if (dir == D_ROOT) {
            if ((k = pnum(p, &x)) != 0 && alive(x))
                dir = D_PID;
            else if (current >= 0 && (k = part(p, CSP(self))) != 0)
                x = PR(current), dir = D_PID;
            else if (current >= 0 && (k = part(p, CSP(thself))) != 0)
                x = current, dir = D_TID;
            else
                k = 0;
            if (k) {
                t = x;
                p += k;
                continue;
            }
        } else if (dir == D_TASK) {
            if (!(k = pnum(p, &x)) || !talive(x) || PR(x) != t)
                return NONODE;
            t = x;
            p += k;
            dir = D_TID;
            continue;
        }
        for (i = 0, k = 0; i < NENT; i++)
            if (ENT(i)->dir == dir && (k = part(p, ENT(i)->n)) != 0)
                break;
        if (i == NENT)
            return NONODE;
        p += k;
        if (!ENT(i)->sub)
            return *p || (isring(i, 'P') && !prof_buf) ? NONODE : NODE(t, i);
        dir = ENT(i)->sub;
    }
    return NODE(t, 0x8000u | dir);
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
    if (n == NONODE || ISDIR(n))
        return IFS_ERR;
    if (isring(n, 'P')) {
        prof_sel = 0;                   /* einfrieren                      */
        size = PROF_SZ;
    } else if (isring(n, 'D')) {         /* Stand beim Oeffnen: ab hier     */
        size = subst_sel ? klog_len : 0;
        f->cache_pos = (klog_head - (unsigned)size) & (klog_sz - 1);
    } else {
        if (gen(n, 0, 1))
            return IFS_ERR;
        size = K->pos;
        K->own = ++K->ser;
    }
    if (NPID_OF(n) != -1)               /* Nummer spaeter neu vergeben?    */
        f->dir_clus = TBORN(NPID_OF(n));
    f->drive = (unsigned char)d;
    f->first = n;
    f->size = size;
    f->attr = ENT((unsigned)n)->w ? 0 : ATTR_RO;
    f->fsdata = K->ser;
    return 0;
}

/* Stellwert zum Schreiben oeffnen ("ECHO 30 > P:\\SYS\\VM\\SWAPPINESS");
   neue Dateien gibt es nicht */
static int __far p_create(int d, const char *path, struct ifs_file __far *f)
{
    unsigned long n = find(path);
    if (n == NONODE || ISDIR(n) || !ENT((unsigned)n)->w)
        return IFS_WP;
    if (p_open(d, path, f))
        return IFS_ERR;
    f->size = 0;
    f->flags |= IFS_F_WRITE;
    return 0;
}

/* Eine Zahl je Schreibvorgang, wie bei Linux; danach nur noch Leerraum
   (ECHO schreibt das Zeilenende womoeglich einzeln) */
static int __far p_write(struct ifs_file __far *f, unsigned long pos,
                         unsigned sel, unsigned off, unsigned len)
{
    int (*w)(unsigned) = ENT((unsigned)f->first)->w;
    const char __far *q = MK_FP(sel, off);
    unsigned i = 0, k;
    unsigned v = 0;
    int r;
    (void)pos;
    if (!w)
        return IFS_WP;
    while (i < len && (q[i] == ' ' || q[i] == '\t'))
        i++;
    for (k = i; i < len && q[i] >= '0' && q[i] <= '9' && i - k < 4; i++)
        v = v * 10 + (unsigned)(q[i] - '0');
    k = i - k;                          /* Ziffern                        */
    while (i < len && (q[i] == ' ' || q[i] == '\t' || q[i] == '\r' || q[i] == '\n' ||
                       q[i] == 0x1A))
        i++;
    if (i < len)
        return IFS_DENIED;              /* keine Zahl                     */
    if (k && (r = w(v)) != 0)
        return r;
    return (int)len;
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
    if (isring(node, 'P')) {              /* aelteste Stichprobe zuerst      */
        s = (unsigned)pos + prof_i;
        if (s >= PROF_SZ || s < prof_i)
            s -= PROF_SZ;
        ring(sel, off, prof_buf, s, PROF_SZ, len);
        return (int)len;
    }
    if (isring(node, 'D')) {
        char __far *q = MK_FP(sel, off);
        ring(sel, off, subst_sel, ((unsigned)f->cache_pos + (unsigned)pos) & (klog_sz - 1),
             klog_sz, len);
        for (n = 0; n < len; n++)       /* Stufe nur in KMSG              */
            if (KL_ISLVL(q[n]))
                q[n] = '[';
        return (int)len;
    }
    while (done < len) {
        if (K->own != own || pos < K->win || pos - K->win >= KST_BUF) {
            if (NPID_OF(node) != -1 &&
                (!talive(NPID_OF(node)) || TBORN(NPID_OF(node)) != born))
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

static void dnum(struct ifs_dirent *e, unsigned i)      /* Verzeichnis Nr. i */
{
    unsigned n = 0;
    e->attr = ATTR_DIR;
    if (i >= 10)
        e->name[n++] = (char)('0' + i / 10);
    e->name[n++] = (char)('0' + i % 10);
    e->name[n] = 0;
}

static int __far p_readdir(int d, const char *dir, unsigned n, struct ifs_dirent *e)
{
    unsigned long st, node = find(dir);
    unsigned i, dn = (unsigned)node & 0x7FFF;
    int t = NPID_OF(node);
    (void)d;
    if (node == NONODE || !ISDIR(node))
        return -1;
    e->attr = ATTR_RO;                  /* Stellwerte unten: ohne          */
    for (i = 0; i < NENT; i++) {
        if (ENT(i)->dir != dn || (isring(i, 'P') && !prof_buf))
            continue;                   /* PROFILE nur mit SET PROFILE=   */
        if (!n--)
            break;
    }
    if (i < NENT) {
        fname(e, ENT(i)->n);
        if (ENT(i)->sub)
            e->attr = ATTR_DIR;
        else if (ENT(i)->w)
            e->attr = 0;
    } else if (dn == D_ROOT) {
        e->attr = ATTR_DIR;
        if (n < 2)
            fname(e, n ? CSP(thself) : CSP(self));
        else {
            n -= 2;                     /* n-ter Prozess                   */
            for (i = 0; i < NTASK && (!alive(i) || n--); i++)
                ;
            if (i == NTASK)
                return -1;
            dnum(e, i);
        }
    } else if (dn == D_TASK) {          /* n-ter Thread                    */
        for (i = 0; i < NTASK && (!talive(i) || PR(i) != t || n--); i++)
            ;
        if (i == NTASK)
            return -1;
        dnum(e, i);
    } else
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
    return n != NONODE && ISDIR(n);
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
    "PROCFS", p_mount, p_open, p_read, p_readdir, p_isdir, p_create, p_write, 0, 0, 0, 0,
    0, p_space, 0, p_label, p_namepath, 0
};
