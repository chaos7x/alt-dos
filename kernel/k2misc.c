/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Seltenes aus kernel.c im zweiten Codesegment (KTEXT2): Text im ROM
   fuer MSD (aus kernel.c verschoben, erstes Codesegment war voll). */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "mem.h"
#include "vioint.h"
#include "k2.h"                         /* KTEXT2, k2.h zuletzt           */

/* ---- MEM (5.6, wie main): woraus der belegte Speicher besteht -------
   Gezaehlt beim Aufruf aus den Tabellen des Kernels (256-Byte-Einheiten);
   was keiner Gruppe zuzuordnen ist, zeigt MEM als Rest. */
extern unsigned char kseg_own[NKSEG];
extern int current;
extern unsigned short mem_conv_kb, mem_ext_kb;   /* vom BIOS */
unsigned __far kf_mem_free_kb(void);
unsigned long __far ne_pages(void);              /* neload.c */
unsigned long __far shr_pages(void);             /* shrseg.c */
#define U2K(u)  (((unsigned long)(u) + 3) >> 2)  /* Einheiten -> KB    */
#define DUNITS(d) ((unsigned)(((unsigned long)(d)->limit + 256) >> 8))
#define NBYTES  ((SLINES_MAX - 2) * SCOLS * 2)    /* wie vio.c          */

void __far mem_detail(struct fapi_meminfo __far *p)
{
    unsigned long dp = 0, kp = 0, sp = 0;
    unsigned i, n, u;
    p->total_kb32 = p->total_kb;
    p->free_kb32 = p->free_kb;
    p->box_kb = 0;
    for (i = 0; i < NDRV; i++)                  /* Treiber, IFS: Abbild  */
        if (gdt[DRVC_IDX(i) + 1].access) {
            const struct desc __far *c = &gdt[DRVC_IDX(i)];
            dp += DUNITS(c + 1);
            if (c->base_lo != c[1].base_lo || c->base_hi != c[1].base_hi)
                dp += DUNITS(c);                /* FX 2: Code getrennt   */
        }
    for (i = 0; i < NKSEG; i++) {               /* Kernelsegmente        */
        const struct desc __far *d = &gdt[KSEG_IDX(i)];
        if (!d->access || i == 0 || (kseg_own[i] & 0x80))
            continue;           /* frei, Bitmap, eingeblendet (PHYSMAP) */
        n = DUNITS(d);
        if (kseg_own[i])
            dp += n;
        else
            kp += n;
    }
    for (i = 0; i < NTASK; i++) {               /* Sitzungen             */
        if (!ses[i].used)
            continue;
        sp += (SBYTES + MEM_UNIT - 1) / MEM_UNIT;
        if (ses[i].save)
            sp += (NBYTES + MEM_UNIT - 1) / MEM_UNIT;
        if (ses[i].gfx_save)
            sp += GFX_UNITS(ses[i].gfx);
    }
    p->drv_kb = U2K(dp);
    p->ktab_kb = U2K(kp);
    for (u = LDT_UN(NTASK * nldt), i = 0; i < NTASK; i++)
        if (ldt_u[i])                           /* gewachsene LDTs       */
            u += LDT_UN(LDTN(i));
    p->task_kb = U2K(u);
    p->ses_kb = U2K(sp);
    p->pgt_kb = 0;                              /* 286: kein Paging      */
    p->dll_kb = U2K(ne_pages());
    p->shr_kb = U2K(shr_pages());
    for (u = 0, n = 0; u < 2560 / 8; u++) {     /* unter 640 KB frei (KB) */
        i = ((const unsigned char __far *)MK_FP(MEMMAP_SEL, 0))[u];
        if (!(i & 0x0F))                        /* vier Einheiten = 1 KB */
            n++;
        if (!(i & 0xF0))
            n++;
    }
    p->conv_kb = 640;
    p->conv_free_kb = n;
}

/* PROC_INFO .. PROC_INFO3 (MEM /C, PS, TASKMAN) */
extern unsigned pn_ksel;                /* = subst_sel (kernel.c)         */
void __far proc_fill5(int t, struct fapi_proc __far *pi, unsigned lvl,
                      unsigned flags, unsigned long run)
{
    int k;
    pi->state = task[t].state;
    pi->kind = 0;                               /* 5.x: keine DOS-Boxen  */
    pi->session = (unsigned char)task[t].session;
    pi->parent = (unsigned char)task[t].parent;
    pi->flags = (unsigned char)flags;
    pi->rsv = 0;
    pi->kb = (task[t].img_cnt + task[t].code_cnt) >> 2;  /* 256-Byte-Einheiten */
    for (k = 0; k < 12 && task[t].name[k]; k++)
        pi->name[k] = task[t].name[k];
    pi->name[k] = 0;
    {
        const char __far *a = MK_FP(pn_ksel, TX(t, TX_ARGS));
        for (k = 0; k < 40 && a[k]; k++)
            pi->args[k] = a[k];
    }
    pi->args[k] = 0;
    if (lvl >= PROC_INFO2) {                    /* Rechenzeit (aus 6.3)  */
        struct fapi_proc2 __far *p2 = (struct fapi_proc2 __far *)pi;
        p2->now = kf_get_ticks();
        p2->cpu = task[t].cpu + run;
        p2->age = task[t].state == T_FREE ? 0 : p2->now - task[t].born;
    }
    if (lvl == PROC_INFO3) {                    /* Speicher aus der LDT  */
        struct fapi_proc3 __far *q = (struct fapi_proc3 __far *)pi;
        unsigned long c = 0, d = 0, a = 0, sz;
        unsigned i, ns = 0, sh = 0;
        const struct desc __far *e;
        if (task[t].state != T_FREE)
            for (i = 0; i < LDTN(t); i++) {
                e = LDT(t, i);
                if (!(e->access & 0x80) || (e->rsv & D_ALIAS) || NE_SH(i))
                    continue;                   /* fehlt, Alias, DLL     */
                sz = (unsigned long)e->limit + 1;
                ns++;
                if (i == 0 || (e->access & 0x08)) c += sz;
                else if (i == 1 || (task[t].nemods & 0x8000u)) d += sz;
                else a += sz;
            }
        if (task[t].code_unit)
            for (k = 0; k < NTASK; k++)
                if (k != t && task[k].state != T_FREE &&
                    task[k].code_unit == task[t].code_unit)
                    sh++;
        q->code_kb = (c + 1023) >> 10;
        q->data_kb = (d + 1023) >> 10;
        q->alloc_kb = (a + 1023) >> 10;
        q->nseg = ns;
        q->shared = (unsigned char)sh;
        q->rsv = 0;
    }
}

/* Strg+C als gewoehnliche Taste? Ja, wenn ein Task der Vordergrund-
   Sitzung es ignoriert (FAPI_SETSIGHANDLER ohne Weiche mit SIG_IGNORE,
   so die GUI und ihre Programme: dort heisst Strg+C Kopieren). Aus dem
   Tastatur-Interrupt (kbd.c), nur lesen. (5.6 aus 6.5) */
int __far ctrlc_key(void)
{
    int s = vio_fg(), t;
    const char *p;
    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE || task[t].session != s)
            continue;
        if ((task[t].sig_mask & SIG_BREAK) && !task[t].sig_tramp)
            return 1;
        p = task[t].name;               /* GUI.EXE hat eine Weiche (fuer  */
        if ((p[0] | 32) == 'g' && (p[1] | 32) == 'u' && (p[2] | 32) == 'i' && p[3] == '.')
            return 1;                   /* SIG_SHUTDOWN), Strg+C ist dort */
    }                                   /* trotzdem Kopieren              */
    return 0;
}

/* Text im ROM fuer MSD: der laengste mit "BIOS", "(C)" oder "Copyright",
   sonst der laengste ueberwiegend aus Buchstaben/Ziffern (ohne '%') */
void __far rom_str(unsigned long lin, unsigned len, char __far *out, unsigned max)
{
    unsigned char __far *p = MK_FP(SCRATCH, 0);
    unsigned i, s = 0, n = 0, al = 0, best = 0, bs = 0, c, kw = 0, pc = 0, bkw = 0, sp = 0, ks = 0;
    scratch_map(lin, len - 1);
    for (i = 0; i <= len - 1; i++) {
        c = i < len - 1 ? p[i] : 0;
        if (c >= 0x20 && c < 0x7F) {
            if (!n)
                s = i, al = 0, kw = 0, pc = 0, sp = 0;
            n++;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                al++;
            if (c == '%')
                pc = 1;
            if (c == ' ')
                sp = 1, al++;
            if (n >= 4 && p[i - 3] == 'B' && p[i - 2] == 'I' && p[i - 1] == 'O' && c == 'S' &&
                kw < 1)
                kw = 1;                     /* "BIOS" zaehlt weniger als  */
            if (n >= 4 && ((p[i - 2] == '(' && (p[i - 1] | 0x20) == 'c' && c == ')') ||
                           (p[i - 3] == 'r' && p[i - 2] == 'i' && p[i - 1] == 'g' && c == 'h'))) {
                if (kw < 2)                 /* ab hier zeigen: davor steht */
                    ks = c == ')' ? i - 2 : (i - 7 >= s ? i - 7 : s);  /* oft Muell */
                kw = 2;                     /* "(C)" / "Copyright"        */
            }
            continue;
        }
        /* Zeichensalat aussortieren: mindestens 8 Zeichen, ein Leerzeichen,
           zu drei Vierteln Buchstaben/Ziffern/Leerzeichen */
        if (n >= 8 && sp && al * 4 >= n * 3 && !pc && (kw > bkw || (kw == bkw && n > best))) {
            best = n, bs = s, bkw = kw;
            if (kw == 2 && ks > s) {        /* "(C)"/"Copyright" voran   */
                best -= ks - s;
                bs = ks;
            }
        }
        n = 0;
    }
    if (best >= max)
        best = max - 1;
    for (i = 0; i < best; i++)
        out[i] = p[bs + i];
    out[i] = 0;
}


/* CONFIG.SYS beim Start (aus kernel.c, erstes Codesegment voll):
   F5 wie MS-DOS 6 (docs/NOTSTART.md) = Notstart, nur BASEDEV=-Zeilen,
   CMD.EXE /P ohne AUTOEXEC.CMD, NOTSTART=1 in der Systemumgebung; F8 =
   jede Zeile bestaetigen (boot_f8: 0 aus, 1 fragen, 2 fragen vorbei),
   CMD bekommt /STEP. BASEDEV= wie OS/2: Treiber fuer das Startlaufwerk,
   in einem ersten Durchgang vor allen anderen Zeilen. */
int __far kf_kbd_get(void);
int __far kf_env_set(const char *e);
void __far kf_vio_kputs(int s, const char *t);

static void k2_hlt(void);
#pragma aux k2_hlt = "sti" "hlt";

static char upc(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Eine Sekunde Zeit fuer F5/F8 (wie "MS-DOS wird gestartet ..."); vor
   dem Kernel getippt hat start.asm schon gemerkt */
void __far cfg_wait(int s)
{
    unsigned long t = get_ticks() + 100;
    int k;
    kf_vio_kputs(s, "\xFE F5: Notstart, F8: Startdateien schrittweise");
    while (!boot_f5 && !boot_f8 && get_ticks() < t)
        if ((k = kf_kbd_get()) == 0x4200)
            boot_f8 = 1;
        else if (k == 0x3F00)
            boot_f5 = 1;
        else
            k2_hlt();
    kf_vio_kputs(s, boot_f5 ? "\n\xFE F5: Notstart - ohne CONFIG.SYS und "
                 "AUTOEXEC.CMD (nur BASEDEV=)\n" : boot_f8 ? " - F8\n" : "\n");
    if (boot_f5)
        kf_env_set("NOTSTART=1");
}

static int cfg_ask(const char *l, int s)
{
    int k;
    kf_vio_kputs(s, l);
    kf_vio_kputs(s, " [J,N]? ");
    do {
        while ((k = kf_kbd_get()) < 0)
            k2_hlt();
        k &= 0xFF;
    } while (k != 'j' && k != 'J' && k != 'y' && k != 'Y' && k != 'n' &&
             k != 'N' && k != '\r' && k != 27);
    if (k == 27)
        boot_f8 = 2;
    k = k == 'n' || k == 'N';
    kf_vio_kputs(s, k ? "N\n" : "J\n");
    return !k;
}

/* Zeile in diesem Durchgang uebergehen? Durchgang 0 = nur BASEDEV=,
   1 = alles andere (im Notstart gar nicht); F8 fragt hier */
int __far cfg_skip(const char *l, int pass, int s)
{
    static const char bd[] = "BASEDEV";
    unsigned i;
    int b;
    for (i = 0; i < 7 && upc(l[i]) == bd[i]; i++)
        ;
    while (i == 7 && (l[i] == ' ' || l[i] == '\t'))
        i++;
    b = i >= 7 && l[i] == '=';
    if (b != !pass || (pass && boot_f5))
        return 1;
    return boot_f8 == 1 && !cfg_ask(l, s);
}

/* F8 noch an: CMD fragt auch AUTOEXEC.CMD zeilenweise (nur CMD kennt
   /STEP - eine andere PROTSHELL= bekommt es nicht) */
void __far cfg_step(char *p)
{
    static const char st[] = " /STEP";
    unsigned i = 0, k;
    while (p[i] && p[i] != ' ')
        i++;
    if (i >= 4 && upc(p[i - 1]) == 'E' && p[i - 4] == '.')
        i -= 4;
    if (boot_f8 != 1 || i < 3 || upc(p[i - 3]) != 'C' ||
        upc(p[i - 2]) != 'M' || upc(p[i - 1]) != 'D' ||
        (i > 3 && p[i - 4] != '\\' && p[i - 4] != ':'))
        return;
    while (p[i])
        i++;
    if (i + 7 < FAPI_ARGLEN)
        for (k = 0; k < sizeof(st); k++)
            p[i + k] = st[k];
}

/* ---- Echtzeituhr (CMOS), aus kernel.c (27.11.2026, Platz im ersten
   Codesegment) ------------------------------------------------------------ */
static unsigned cmos(unsigned r)
{
    outb(0x70, (unsigned char)r);
    return inb(0x71);
}

static unsigned from_bcd(unsigned v, unsigned bin)
{
    return bin ? v : (v >> 4) * 10 + (v & 15);
}

/* jetzt, als FAT-Datum << 16 | FAT-Uhrzeit */
unsigned long __far rtc_stamp(void)
{
    unsigned s, m, h, dd, mm, yy, cc, bin, n;

    for (n = 0; n < 2000 && (cmos(0x0A) & 0x80); n++)
        ;                                       /* Uhr zaehlt gerade     */
    bin = cmos(0x0B) & 4;
    s  = from_bcd(cmos(0x00), bin);
    m  = from_bcd(cmos(0x02), bin);
    h  = from_bcd(cmos(0x04) & 0x7F, bin);
    dd = from_bcd(cmos(0x07), bin);
    mm = from_bcd(cmos(0x08), bin);
    yy = from_bcd(cmos(0x09), bin);
    cc = from_bcd(cmos(0x32), bin);
    /* 32h ist nur RAM: MR BIOS (286) laesst dort 19 stehen; vor 1980 gibt
       es hier nicht, also 20xx */
    if (cc != 20)
        cc = yy < 80 ? 20 : 19;
    yy += cc == 20 ? 100 : 0;                   /* Jahre seit 1900       */
    yy = yy < 80 ? 0 : yy - 80;                 /* FAT zaehlt ab 1980    */
    if (mm < 1 || mm > 12 || dd < 1 || dd > 31 || h > 23 || m > 59 || s > 59)
        return (1UL << 5 | 1) << 16;            /* Uhr kaputt: 1.1.1980  */
    return ((unsigned long)((yy << 9) | (mm << 5) | dd) << 16) |
           ((h << 11) | (m << 5) | (s >> 1));
}

/* FAPI_GETDATETIME. Die Uhr zaehlt hier in 2 s; neun CMOS-Register kosten
   je Zugriff rund 1 us, und Word fragt in seiner Leerlaufschleife staendig
   (ein Zehntel der Rechenzeit): 50 ms gemerkt (B23) */
static unsigned long rtc_c[2];                  /* Datum/Zeit, Takt       */
void __far rtc_user(unsigned long __far *p)
{
    unsigned long now = get_ticks(), st;
    if (!rtc_c[0] || now - rtc_c[1] >= 5) {
        st = rtc_stamp();
        rtc_c[0] = (st >> 16) | (st << 16);     /* Datum zuerst          */
        rtc_c[1] = now;
    }
    *p = rtc_c[0];
}

static unsigned to_bcd(unsigned v, unsigned bin)
{
    return bin ? v : ((v / 10) << 4) | (v % 10);
}

/* Echtzeituhr stellen (FAT-Format); 0 = ok */
int __far rtc_set(unsigned date, unsigned time)
{
    unsigned y = 1980 + (date >> 9), mo = (date >> 5) & 15, dd = date & 31;
    unsigned h = time >> 11, mi = (time >> 5) & 63, sc = (time & 31) << 1;
    unsigned bin = cmos(0x0B) & 4, b = cmos(0x0B), f;

    if (mo < 1 || mo > 12 || dd < 1 || h > 23 || mi > 59 || sc > 59 ||
        dd > (mo == 2 ? (y & 3 || y == 2100 ? 28 : 29) :
              mo == 4 || mo == 6 || mo == 9 || mo == 11 ? 30 : 31))
        return -1;                      /* auch der 31.2. nicht           */
    f = irq_off();
    outb(0x70, 0x0B); outb(0x71, b | 0x80);     /* Uhr anhalten          */
    outb(0x70, 0x00); outb(0x71, to_bcd(sc, bin));
    outb(0x70, 0x02); outb(0x71, to_bcd(mi, bin));
    outb(0x70, 0x04); outb(0x71, to_bcd(h, bin));    /* 24-Stunden-Modus */
    outb(0x70, 0x07); outb(0x71, to_bcd(dd, bin));
    outb(0x70, 0x08); outb(0x71, to_bcd(mo, bin));
    outb(0x70, 0x09); outb(0x71, to_bcd(y % 100, bin));
    outb(0x70, 0x32); outb(0x71, to_bcd(y / 100, bin));
    outb(0x70, 0x0B); outb(0x71, b & 0x7F);     /* weiterlaufen          */
    rtc_c[0] = 0;
    irq_restore(f);
    return 0;
}


/* DH_PAGES, BX = 2: Speicher in KB - ganzer, freier, mit dem Cache */
unsigned __far mem_kb3(unsigned long __far *p)
{
    p[0] = (unsigned long)mem_conv_kb + mem_ext_kb;
    p[1] = kf_mem_free_kb();
    p[2] = kf_mem_avail_kb();
    return 0;
}
