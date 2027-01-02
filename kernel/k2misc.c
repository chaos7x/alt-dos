/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.0 - Seltenes aus kernel.c im zweiten Codesegment (KTEXT2):
 * Echtzeituhr (CMOS) und die Suche nach dem BIOS-Namen fuer MSD.
 */
#include "../include/fapi_abi.h"
#include "k2.h"
#include "ifs.h"
#include "gpt.h"
#include "task.h"

void __far kf_vio_kputs(int s, const char *str);
const char * __far kf_drv_name(int d);
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);



/* Laufwerke mit ihren endgueltigen Buchstaben anzeigen (nach vol_move;
   aus kernel.c, dort war das erste Codesegment voll) */

extern unsigned short mem_conv_kb, mem_ext_kb;   /* start.asm, Real Mode  */
extern unsigned char cpu_386, cpu_486, bios_date[9], bios_model, vga_ok;
extern unsigned char sse_ok;
extern unsigned short fpu_ok, bios_equip, bios_ports[7];
extern unsigned char apm_none;          /* kernel.c: APM=OFF              */

/* EXEC_ENV (6.8): Umgebungsblock "NAME=WERT\0...\0\0" des Aufrufers in den
   Taskbereich dsel des neuen Programms. Namen gross wie bei env_set (nur so
   findet env_find sie). -> 0, 1 = unlesbar, zu gross oder ohne Ende */
int __far env_user(unsigned dsel, unsigned usel, unsigned off)
{
    char __far *d = (char __far *)MK_FP(dsel, TD_ENV);
    unsigned n = 0, nam = 1;
    char c, last = 0;

    for (;;) {
        if (n == FAPI_ENVSIZE || off + n < off || !kf_user_ok(usel, off + n, 1, 0))
            return 1;
        c = *(char __far *)MK_FP(usel, off + n);
        if (c == '=')
            nam = 0;
        if (nam && c >= 'a' && c <= 'z')
            c -= 32;
        d[n++] = c;
        if (!c) {
            if (!last)
                return 0;               /* leer oder Ende                 */
            nam = 1;
        }
        last = c;
    }
}

/* DosSysInfo ohne die Treiberliste (die steht in kernel.c) */
void __far sys_info2(struct fapi_sysinfo __far *si, unsigned irq_used, unsigned kurz)
{
    unsigned i;
    si->cpu = cpu_486 ? 4 : cpu_386 ? 3 : 2;
    si->fpu = (unsigned char)fpu_ok;
#ifdef CPU386
    if (si->fpu == 2 && sse_ok)
        si->fpu = 3;
#endif
    si->vga = vga_ok;
    si->model = bios_model;
    for (i = 0; i < 8; i++)
        si->bios_date[i] = bios_date[i];
    si->bios_date[8] = 0;
    si->fdtype[0] = (unsigned char)fd_type(0);
    si->fdtype[1] = (unsigned char)fd_type(1);
    si->rsv = (unsigned char)apm_ver();     /* APM-Version, Bit 7 APM=OFF */
    if (apm_none & 1)
        si->rsv |= 0x80;
    si->equip = bios_equip;
    for (i = 0; i < 4; i++)
        si->com[i] = bios_ports[i];
    for (i = 0; i < 3; i++)
        si->lpt[i] = bios_ports[4 + i];
    si->conv_kb = mem_conv_kb;
    si->ext_kb = mem_ext_kb;
    si->kernel_kb = (unsigned)((KDATA_LIN + kdata_size - KCODE_LIN + 1023) >> 10) - (kinit_pg << 2) + k3_kb;
    si->irq_used = irq_used;
    si->uptime_s = uptime_s;
    si->bios_name[0] = si->vbios_name[0] = 0;
    if (!kurz) {                            /* ROM absuchen dauert        */
        rom_str(0xF0000UL, 0xFFFF, si->bios_name, 64);
        rom_str(0xC0000UL, 0x0800, si->vbios_name, 64);
    }
    for (i = 0; i < 6; i++) {               /* Treiber (bis 6.5 kernel.c) */
        unsigned k;
        si->drivers[i][0] = 0;
        if (i < NDRV && drv[i].used)
            for (k = 0; k < 12 && drv[i].name[k]; k++)
                si->drivers[i][k] = drv[i].name[k], si->drivers[i][k + 1] = 0;
    }
}

extern int current;

/* ---- Echtzeituhr (CMOS) ------------------------------------------------ */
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
   (ein Zehntel der Rechenzeit): je Task 50 ms gemerkt (B23) */
void __far rtc_user(unsigned long __far *p)
{
    unsigned long __far *c = TRTC(current);
    unsigned long now = get_ticks(), st;
    if (!c[0] || now - c[1] >= 5) {
        st = rtc_stamp();
        c[0] = (st >> 16) | (st << 16);         /* Datum zuerst          */
        c[1] = now;
    }
    *p = c[0];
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

    TRTC(current)[0] = 0;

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
    irq_restore(f);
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





/* FAPI_PROC PROC_INFO/PROC_INFO2: Platz t beschreiben (aus kernel.c, das
   erste Codesegment war voll). hdr = Art | Merker << 8, run = Rechenzeit
   der laufenden Scheibe (nur beim aufrufenden Task) */
/* Rahmen des laufenden FAPI-Aufrufs (start.asm fapi_entry_) fuer Signale
   sichern (save 1) oder zurueckholen: oben 14 Worte, darunter 18 Worte
   PUSHAD/FS/GS (6.6 - obere Registerhaelften der 386-Programme). Liegt
   hier, weil das erste Codesegment voll ist. */
extern unsigned kstk_off;
void __far sig_frame(int t, int save)
{
    unsigned short *fr = (unsigned short *)(kstk_off + (KSTACK - 14 - 18) * 2);
    unsigned short __far *a = TSIGSAVEX(t), __far *b = TSIGSAVE(t);
    unsigned i;
    for (i = 0; i < 32; i++) {
        unsigned short __far *s = i < 18 ? a + i : b + (i - 18);
        if (save)
            *s = fr[i];
        else
            fr[i] = *s;
    }
}

void __far proc_fill(int t, struct fapi_proc __far *pi, int info2,
                     unsigned hdr, unsigned long now, unsigned long run)
{
    int k;
    pi->state = task[t].state;
    pi->kind = (unsigned char)hdr;
    pi->session = (unsigned char)task[t].session;
    pi->parent = (unsigned char)task[t].parent;
    pi->flags = (unsigned char)(hdr >> 8);
    pi->rsv = task[t].proc;                     /* Thread: sein Prozess */
    pi->kb = (task[t].img_cnt + task[t].code_cnt) << 2;
    if (task[t].v86)                            /* DOS-Box: ihre Seiten */
        pi->kb = v86_pg[t] > 0x3FFF ? 0xFFFF : (unsigned)v86_pg[t] << 2;
    for (k = 0; k < 12 && task[t].name[k]; k++)
        pi->name[k] = task[t].name[k];
    pi->name[k] = 0;
    for (k = 0; k < 40 && TARGS(t)[k]; k++)
        pi->args[k] = TARGS(t)[k];
    pi->args[k] = 0;
    if (info2) {
        struct fapi_proc2 __far *p2 = (struct fapi_proc2 __far *)pi;
        p2->now = now;
        p2->cpu = task[t].cpu + run;
        p2->age = task[t].state == T_FREE ? 0 : now - TBORN(t);
    }
}

/* ---- MEM (6.5): woraus der belegte Speicher besteht ---------------
   Gezaehlt wird beim Aufruf aus den Tabellen des Kernels, nicht bei jeder
   Vergabe - was keiner Gruppe zuzuordnen ist, zeigt MEM als Rest. */
#include "mem.h"
extern unsigned char kseg_own[NKSEG], td_np, dmab_np[NTASK], k_alias;
extern pg_t kstk_pg[NTASK], dmab_pg[NTASK], mem_bm_pg;
extern unsigned mem_bm_np;
unsigned __far pg_tables(void);                  /* paging.c */
unsigned long __far vio_mem_pg(void);            /* vio.c    */
unsigned long __far ne_pages(void);              /* neload.c */
unsigned long __far shr_pages(void);             /* shrseg.c */

static unsigned long dsc_base(const struct desc __far *d)
{
    unsigned long b = d->base_lo | ((unsigned long)d->base_hi << 16) |
                      ((unsigned long)(d->rsv & 0xFF00) << 16);
    return k_alias ? b - KALIAS : b;
}

void __far mem_detail(struct fapi_meminfo __far *p)
{
    unsigned long dp = 0, kp = 0, tp = 0;
    pg_t b;
    unsigned i, n;
    int t;
    for (i = 0; i < NDRV; i++)                  /* Treiber, IFS: Abbild  */
        if (drv[i].used) {                      /* (Datensegment = alles, */
            dp += PAGES((unsigned long)gdt[DRVC_IDX(i) + 1].limit + 1); /* gekuerzt) */
            if (dsc_base(&gdt[DRVC_IDX(i)]) != dsc_base(&gdt[DRVC_IDX(i) + 1]))
                dp += PAGES((unsigned long)gdt[DRVC_IDX(i)].limit + 1); /* FX 2 */
        }
    for (i = 0; i < NKSEG; i++) {               /* Kernelsegmente        */
        const struct desc __far *d = &gdt[KSEG_IDX(i)];
        if (!d->access || (kseg_own[i] & 0x80)) /* frei, Register (MMIO) */
            continue;
        b = dsc_base(d) >> 12;
        if (b < 0x10 || (mem_bm_np && b >= mem_bm_pg && b < mem_bm_pg + mem_bm_np))
            continue;                           /* Bitmap (9000h oder hoch) */
        n = PAGES((unsigned long)d->limit + 1);
        if (kseg_own[i])
            dp += n;                            /* holte ein Treiber     */
        else
            kp += n;
    }
    for (t = 0; t < NTASK; t++) {               /* je Taskplatz          */
        if (kstk_pg[t])
            tp++;
        if (td_pg[t])
            tp += (unsigned)(((unsigned long)gdt[TD_IDX(t)].limit + 1) >> 12);    /* LDT waechst */
        if (dmab_pg[t])
            tp += dmab_np[t];
    }
    p->drv_kb = dp << 2;
    p->ktab_kb = kp << 2;
    p->task_kb = tp << 2;
    p->ses_kb = vio_mem_pg() << 2;
    p->pgt_kb = ((unsigned long)pg_tables() + mem_bm_np) << 2;
    p->dll_kb = ne_pages() << 2;
    p->shr_kb = shr_pages() << 2;
    for (b = 0, n = 0; b < 160; b++)            /* unter 640 KB frei     */
        if (!mem_used(b))
            n++;
    p->conv_kb = 640;
    p->conv_free_kb = n << 2;
}

/* Seiten aller DOS-Boxen (MEM, PROCFS) */
unsigned long __far box_pages(void)
{
    unsigned long n = 0;
    int t;
    for (t = 0; t < NBOX; t++)
        n += v86_pg[t];
    return n;
}

/* task_end beginnt, t abzubauen (1 = tut es schon). Wird ein anderer beendet,
   darf er ab hier nicht mehr laufen: seine Segmente gehen zuerst, und das
   Schliessen seiner Dateien wartet auf Platte oder Netz. Er kam sonst aus
   einem DosSleep o. ae. in ein freies Codesegment zurueck - #GP im RETF des
   Kernels, Panik (THUMB.EXE, 02.01.2027; tests/durchsicht/kern/abbau.sh) */
int __far kf_dying(int t)
{
    int i;
    if (task[t].kill_req & 2)
        return 1;
    task[t].kill_req = 2;
    if (t != current)
        for (i = 0; i < NTASK; i++)
            if (i != current && task[i].state != T_FREE && PR(i) == t)
                task[i].state = T_SUSP;
    return 0;
}

/* MEM /C: Speicher eines Programms aus seiner LDT, einer DOS-Box aus ihren
   Seiten - Tabellen, XMS, EMS und DPMI dabei, Ausgelagertes nicht
   (PROC_INFO3) */
void __far proc_mem(int t, struct fapi_proc3 __far *q)
{
    unsigned long c = 0, d = 0, a = 0, sz;
    unsigned i, ns = 0, sh = 0;
    int k, pt = PR(t);
    const struct desc __far *e;
    if (task[t].state != T_FREE && task[t].v86)
        a = v86_pg[t] << 12;
    if (task[t].state == T_FREE || task[t].v86 || ISTHR(t))
        goto out;
    for (i = 0; i < LDTN(pt); i++) {
        e = LDT(pt, i);
        if (!(e->access & 0x80) || (e->rsv & D_ALIAS) || NE_SH(i))
            continue;                           /* fehlt, Alias, DLL     */
        sz = (unsigned long)e->limit + 1;
        ns++;
        if (i == 0 || (e->access & 0x08)) c += sz;     /* Code           */
        else if (i == 1 || (task[pt].nemods & 0x8000u)) d += sz;
        else a += sz;                           /* DosAllocSeg           */
    }
    if (task[pt].code_unit)
        for (k = 0; k < NTASK; k++)
            if (k != pt && task[k].state != T_FREE && !ISTHR(k) &&
                task[k].code_unit == task[pt].code_unit)
                sh++;
out:
    q->code_kb = (c + 1023) >> 10;
    q->data_kb = (d + 1023) >> 10;
    q->alloc_kb = (a + 1023) >> 10;
    q->nseg = ns;
    q->shared = (unsigned char)sh;
    q->rsv = 0;
}

/* Startcode (ITEXT, docs/INIT-SEGMENT.md) weg - das letzte, was kmain vor
   dem Scheduler ruft: Deskriptor ungueltig (ein vergessener Aufruf endet
   mit #NP statt in fremdem Code), die ganzen Seiten zurueck an die
   Speicherverwaltung. Liegt selbst in ITEXT: bis der Scheduler die
   Seiten vergibt, ist der Ruecksprung nach KCODE laengst geschehen. */
unsigned kinit_pg;                      /* Seiten von ITEXT, frei      */
/* Strg+C als gewoehnliche Taste? Ja, wenn ein Task der Sitzung s
   es ignoriert (FAPI_SETSIGHANDLER ohne Weiche mit SIG_IGNORE,
   so die GUI und ihre Programme: dort heisst Strg+C Kopieren). Aus dem
   Tastatur-Interrupt (kbd.c), nur lesen. */
int __far ctrlc_key(int s)
{
    int t;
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

#pragma code_seg("ITEXT", "CODE")
static const char __based(__segname("IDATA")) km_3[] = "360 KB";
static const char __based(__segname("IDATA")) km_4[] = "720 KB";
static const char __based(__segname("IDATA")) km_5[] = "1,2 MB";
static const char __based(__segname("IDATA")) km_6[] = "2,88 MB";
static const char __based(__segname("IDATA")) km_7[] = "1,44 MB";
static const char __based(__segname("IDATA")) km_8[] = "\xFE Laufwerk B: Diskette ";
static const char __based(__segname("IDATA")) km_9[] = "\xFE Laufwerk A: Diskette ";
static const char __based(__segname("IDATA")) km_10[] = ": ";
static const char __based(__segname("IDATA")) km_11[] = "CD-ROM";
static const char __based(__segname("IDATA")) km_12[] = "Wechselplatte, ";
static const char __based(__segname("IDATA")) km_13[] = "Wechselplatte, kein Medium";
static const char __based(__segname("IDATA")) km_14[] = " MB";
static const char __based(__segname("IDATA")) km_15[] = "logisch ";
static const char __based(__segname("IDATA")) km_16[] = "Partition ";
static const char __based(__segname("IDATA")) km_17[] = ", nicht formatiert, ";
static const char __based(__segname("IDATA")) km_18[] = ", FAT32, ";
static const char __based(__segname("IDATA")) km_19[] = ", FAT16, ";
static const char __based(__segname("IDATA")) km_20[] = ", FAT12, ";
static const char __based(__segname("IDATA")) km_21[] = " MB";
static const char __based(__segname("IDATA")) km_21g[] = " GB";
static const char __based(__segname("IDATA")) km_22[] = "  (";
static const char __based(__segname("IDATA")) km_23[] = ", Einheit ";
/* Texte des Startcodes liegen in IDATA (nach dem Start frei): in
   kleinen Stuecken ueber den Stapel ausgeben (Startstapel knapp) */
static const char __based(__segname("IDATA")) km_1[] = "\n";
static const char __based(__segname("IDATA")) km_2[] = "\xFE Laufwerk ";
static void km_i(int s, const char __far *t)
{
    char b[33];
    unsigned i;
    while (*t) {
        for (i = 0; i < 32 && t[i]; i++)
            b[i] = t[i];
        b[i] = 0;
        kf_vio_kputs(s, b);
        t += i;
    }
}

void kd_cli(void);
#pragma aux kd_cli = "cli";
void __far kinit_done(void)
{
    unsigned long a = (KCODEI_LIN + 4095) >> 12,
                  e = (KIDATA_LIN + kidata_size) >> 12;   /* ITEXT + IDATA */
    if (e > a) {
        mem_free((pg_t)a, (unsigned)(e - a));
        kinit_pg = (unsigned)(e - a);   /* MEM: nicht mehr Kernel        */
    }
    gdt[KIDATA_IDX].access = 0;
    kd_cli();                           /* bis kt_boot_end: ein Takt, der noch
                                       hier unterbricht, kaeme mit IRET nicht
                                       mehr in dieses Segment zurueck (#GP,
                                       Fehlercode KCODEI)                   */
    gdt[KCODEI_IDX].access = 0;         /* zuletzt: das RETF von mem_free kam
                                       noch hierher zurueck (Selektor 0728h
                                       neu geladen), der CS-Cache haelt das
                                       eigene RETF nach KCODE aus          */
}
#pragma code_seg("KTEXT2", "CODE")

/* ---- Startcode (ITEXT, docs/INIT-SEGMENT.md): nach dem Start frei.
   Hilfen dieser Datei, die auch zur Laufzeit laufen, ueber ferne Thunks
   kt_* (Segment KTEXT2; Datei mit -oe=0, sonst eingesetzt) ---- */
#pragma code_seg("ITEXT", "CODE")

static void udec(unsigned v, char *b)          /* ohne fuehrende Nullen */
{
    char t[6];
    int i = 0, j = 0;
    do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i)
        b[j++] = t[--i];
    b[j] = 0;
}

static void scopy(char *d, const char __far *s, int max)
{
    int i;
    for (i = 0; i < max - 1 && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static const char __far *fd_name(unsigned blocks)
{
    return blocks == 720 ? (const char __far *)km_3 : blocks == 1440 ? (const char __far *)km_4 : blocks == 2400 ? (const char __far *)km_5 :
           blocks == 5760 ? (const char __far *)km_6 : (const char __far *)km_7;
}

/* Ende der CONFIG.SYS: Partitionen, die erst ein spaeter geladenes IFS-
   Modul (EXT.IFS, EXFAT.IFS, HPFS.IFS nach den Plattentreibern) erkannt
   hat, haengen hinter allen anderen Laufwerken. An ihren Platz in der
   Reihenfolge der Platten und Partitionen ruecken, als waere es FAT -
   sonst wechselt der Buchstabe mit dem Dateisystem (vom Nutzer gemeldet,
   29.12.2026: D: wurde nach dem Formatieren mit ext E:, hinter der
   Wechselplatte). Ohne solche Partitionen aendert sich nichts. */
void __far vol_order(void)
{
    int d, t;

    for (d = 3; d < NDRIVE; d++) {
        if (!vol[d].used || vol[d].drv != &mod_driver || !vol[d].part || IS_PRE(d))
            continue;
        for (t = 2; t < d; t++)
            if ((vol[t].used || vol[t].present) &&
                (vol[t].blk > vol[d].blk ||
                 (vol[t].blk == vol[d].blk && vol[t].part > vol[d].part)))
                break;
        if (t < d)
            vol_move(d, t);
    }
}

void __far list_drives(int fd_ok, int boot_session)
{
    static char msg[80];
    static const unsigned tsize[6] = { 0, 720, 2400, 1440, 2880, 5760 };
    int d, n;
    unsigned g;
    struct blkdev *b;

    for (d = (boot_drive & 0x80) ? 0 : 1; d < 2; d++)
        if (fd_ok && fd_type(d)) {          /* Diskettenlaufwerke         */
            km_i(boot_session, d ? (const char __far *)km_8 : (const char __far *)km_9);
            km_i(boot_session, fd_name(tsize[fd_type(d)]));
            km_i(boot_session, km_1);
        }

    for (d = 2; d < NDRIVE; d++) {
        if (!(vol[d].used || vol[d].present) || IS_PRE(d))
            continue;
        b = &blk[vol[d].blk];
        msg[0] = (char)('A' + d);
        scopy(msg + 1, (const char __far *)km_10, sizeof(msg) - 1);
        n = 3;
        if (vol[d].drv == &mod_driver && !vol[d].start) {
            scopy(msg + n, (const char __far *)km_11, sizeof(msg) - n);
        } else if (b->rem && !vol[d].used) {    /* eingehaengt bei Bedarf */
            scopy(msg + n, b->blocks ? (const char __far *)km_12 : (const char __far *)km_13,
                  sizeof(msg) - n);
            if (b->blocks) {
                while (msg[n])
                    n++;
                g = (unsigned)(b->blocks >> 27);        /* ab 64 GB in GB */
                udec((unsigned)(b->blocks >> (g ? 21 : 11)), msg + n);
                while (msg[n])
                    n++;
                scopy(msg + n, g ? (const char __far *)km_21g : (const char __far *)km_14, sizeof(msg) - n);
            }
        } else {
            if (vol[d].part >= 5 && !IS_GPTPART(vol[d].part)) {     /* in der erweiterten Partition */
                scopy(msg + n, (const char __far *)km_15, sizeof(msg) - n);
                n += 8;
                udec(vol[d].part - 4, msg + n);
                while (msg[n])
                    n++;
            } else {
                scopy(msg + n, (const char __far *)km_16, sizeof(msg) - n);
                n += 10;
                udec(IS_GPTPART(vol[d].part) ? vol[d].part - GPT_PART + 1 : vol[d].part, msg + n);
                while (msg[n])
                    n++;
            }
            if (vol[d].drv == &mod_driver) {  /* 6.6: Partition eines IFS-Moduls */
                const char __far *nm = kf_drv_name(vol[d].mod);
                msg[n++] = ',';
                msg[n++] = ' ';
                while (*nm && *nm != '.' && n < 60)
                    msg[n++] = *nm++;
                msg[n++] = ',';
                msg[n++] = ' ';
                msg[n] = 0;
            } else
            scopy(msg + n, !vol[d].used ? (const char __far *)km_17 :
                           vol[d].fat16 == 2 ? (const char __far *)km_18 : vol[d].fat16 ? (const char __far *)km_19 : (const char __far *)km_20, sizeof(msg) - n);
            while (msg[n])
                n++;
            g = (unsigned)(vol[d].psize >> 27);         /* ab 64 GB in GB */
            udec((unsigned)(vol[d].psize >> (g ? 21 : 11)), msg + n);
            while (msg[n])
                n++;
            scopy(msg + n, g ? (const char __far *)km_21g : (const char __far *)km_21, sizeof(msg) - n);
        }
        while (msg[n])
            n++;
        if (b->drv >= 0) {
            scopy(msg + n, (const char __far *)km_22, sizeof(msg) - n);
            n += 3;
            scopy(msg + n, kf_drv_name(b->drv), sizeof(msg) - n);
            while (msg[n])
                n++;
            scopy(msg + n, (const char __far *)km_23, sizeof(msg) - n);
            while (msg[n])
                n++;
            msg[n++] = (char)('0' + b->unit);
            msg[n++] = ')';
        }
        msg[n++] = '\n';
        msg[n] = 0;
        km_i(boot_session, km_2);
        kf_vio_kputs(boot_session, msg);
    }
}
