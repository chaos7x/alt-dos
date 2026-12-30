/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.1 - Kompatibilitaetsbox (liegt in KCODE2)
 *
 * Eine DOS-Sitzung im echten Real Mode, wie bei OS/2 1.x. Der Kernel liegt
 * ueber 1 MB (kmove), 0-640 KB gehoert der Box. Oben im konventionellen
 * Speicher 8 KB fuer den Real-Mode-Teil (start.asm rbs_*), Zustand, den
 * gesicherten Bildschirmtext und die Kopie von IVT und BIOS-Datenbereich;
 * das BIOS meldet der Box entsprechend weniger (0413h). Solange die Box
 * vorn ist, steht AT-DOS.
 *
 * Zwei Arten: RB_LOAD ein .COM bei 1000:0100 ohne DOS (INT 20h beendet),
 * RB_BOOT/RB_IMG ein Diskettenabbild im erweiterten Speicher, gestartet
 * ueber seinen Bootsektor (FreeDOS). INT 13h fuer Laufwerk 0 liest das
 * Abbild selbst per INT 15h/87h - ohne Ausflug zu AT-DOS.
 */
#include "kern.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "task.h"
#include "vioint.h"                    /* ses[]: Sitzungspuffer umziehen */
#include "k2.h"

extern unsigned short rbs_code, rbs_len, rbs_entry_off, rbs_int9_off, rbs_int20_off,
                      rbs_inte0_off, rbs_int13_off, rbs_int15_off, rbs_int8_off;
extern unsigned short irq_hcs[16], rb_drvirq;
extern unsigned char rb_slice, cpu_386;
unsigned __far kf_rb_busy(void);
void __far kf_yield(void);
extern unsigned char  bios_pic1, bios_pic2;
extern unsigned short mem_conv_kb, fpu_ok;
extern unsigned short gdtr[3];
extern volatile unsigned long ticks;
extern void rb_reentry(void);
void __far kf_vio_rehw(void);
int __far kf_kbd_get(void);
void __far kf_kbd_flush(void);
unsigned __far kf_kbd_mods(unsigned set);
int __far kf_cur(void);                 /* kernel.c: laufender Task */
int __far kf_cur_ses(void);             /* ... und seine Sitzung    */
void __far kf_vio_focus(int s);         /* Sitzung nach vorn        */
#define current     kf_cur()

int rb_task = -1;
static unsigned char rb_perm;           /* PROTECTONLY=NO: Box beim Start */
static unsigned char rb_hold;           /* 640 KB bleiben der Box         */
static unsigned rb_kb = 640;            /* RMSIZE=: Speicher der Box (KB) */
extern unsigned char rb_fault;
int __far kf_user_ok(unsigned sel, unsigned off, unsigned len, int write);
static unsigned long rb_lin;
static unsigned rb_img_n;               /* Abbild: Groesse in Einheiten  */
static unsigned long rb_img_pos;        /* naechstes RB_IMG schreibt hier */
/* Abbild bei Bedarf (Anlass: auf dem 286 dauerte der Start, weil RBOX
   alle 360 KB vorab las, FreeDOS aber nur ~120 KB braucht): je 4 KB ein
   Bit, ob das Stueck im Speicher steht. Fehlt eins, gibt rb_run
   RB_FETCH zurueck, RBOX liest es aus der Datei (RB_NEED, RB_IMG). */
#define RB_CHUNKS   (2880 / 4)
static unsigned char rb_have[RB_CHUNKS / 8];
/* Speicher je Stueck (erste Einheit, 0 = keiner), erst beim ersten
   RB_IMG angelegt. Anlass (5.x, SCAT 4 MB): 1,44 MB am Stueck gab es
   neben der GUI nicht mehr, RBOX und das Symbol "DOS-Box" scheiterten
   mit "Zu wenig erweiterter Speicher"; 4 KB holt mem_alloc auch durch
   Auslagern, und FreeDOS liest nur einen Teil des Abbilds. */
#define RB_CU       16                  /* Einheiten je Stueck (4 KB)    */
static unsigned rb_cu[RB_CHUNKS];
static unsigned rb_need;                /* fehlendes Stueck              */
/* XMS der Box (RBHMA.SYS, INT E0h 20h-25h): Bloecke im erweiterten
   Speicher von AT-DOS, die Box kopiert nur ueber Funktion 0Bh (der 286
   kann sie nicht einblenden). Anlass: FreeCOM lagert sich per XMS aus. */
#define RB_NEMB     8
static unsigned emb_u[RB_NEMB], emb_n[RB_NEMB]; /* Einheit, Anzahl (256 B) */
static unsigned char emb_on[RB_NEMB];
static unsigned rb_xms_kb = 1024;       /* RBXMS= (KB, 0 = kein XMS)     */
#define XMS_RESERVE 256                 /* so viel bleibt AT-DOS frei    */
static unsigned char rb_dpend;          /* INT 13h wartet darauf         */
#define HAVE(c)     (rb_have[(c) >> 3] & (1 << ((c) & 7)))
static unsigned char rb_kind;           /* 1 .COM, 2 Abbild              */
static unsigned char rb_quiet;          /* letzter Ausflug war ein Dienst */
static unsigned long rb_pm_t;           /* Kerneltakt bei der Rueckkehr  */
static unsigned rb_ms;                  /* Rest fuer den BIOS-Takt (ms)  */
static unsigned rb_gfx_u;               /* Grafik der Box (257 KB)       */
static unsigned char rb_gfx;            /* ... ist gesichert             */
#define RB_GFX_UNITS ((0x40000UL + 1024) / MEM_UNIT)
int __far rb_gfx_save(unsigned long buf);       /* vgagfx.c */
static void rb_gfx_drop(void);
void __far rb_gfx_load(unsigned long buf);
void __far gfx_textdac(void);

#define RB_SIZE     0x2000UL
#define RB_LO       (0x10000UL / MEM_UNIT)
/* Aufteilung der 8 KB (start.asm): 0 Zustand, 80h Stummel, 600h Text */
#define RB_STUBMAX  0x580               /* Stummel hoechstens 80h-5FFh  */
#define RB_TEXT     0x600               /* Bildschirmtext 80x25          */
#define RB_SAVE     0x1600              /* IVT + BIOS-Daten (500h Byte)  */
#define RB_IVHI     0x1B00              /* IVT 300h-3FFh nach Resets     */
#define RB_GDT      0x1C00              /* GDT fuer INT 15h/87h         */
#define RBB(o)      (((unsigned char __far *)MK_FP(SCRATCH, 0))[o])
#define RBW(o)      (*(unsigned short __far *)MK_FP(SCRATCH, (o)))
#define RBS(o)      (*(unsigned short __far *)MK_FP(SCRATCH2, (o)))
#define RBSB(o)     (((unsigned char __far *)MK_FP(SCRATCH2, 0))[o])

/* Vektoren C0h-FFh (300h-3FFh) fuer den Stummel ablegen: rbs_entry holt
   sie nach jedem Reset zurueck - das AT-BIOS legt dann seinen Stapel nach
   0030:0100, mitten in die IVT (INT E0h!). SCRATCH = rb_lin, SCRATCH2 = 0. */
static void rb_ivt_hi(void)
{
    unsigned i;
    for (i = 0x300; i < 0x400; i += 2)
        RBW(RB_IVHI - 0x300 + i) = RBS(i);
}

/* memmap.c (MEM /D): Speicher der Box, i-tes Stueck -> erste Einheit und
   Groesse, 0 = nicht belegt, FFFFh = hinter dem letzten */
unsigned __far rb_at(unsigned i, unsigned *units)
{
    if (i == 0) {
        *units = (unsigned)((rb_lin + RB_SIZE) / MEM_UNIT) - RB_LO;
        return rb_task >= 0 ? RB_LO : 0;
    }
    if (i == 1) {
        *units = (unsigned)RB_GFX_UNITS;
        return rb_gfx_u;
    }
    if ((i -= 2) < RB_NEMB) {
        *units = emb_n[i];
        return emb_on[i] ? emb_u[i] : 0;
    }
    *units = RB_CU;
    return (i -= RB_NEMB) < RB_CHUNKS ? rb_cu[i] : 0xFFFFU;
}

/* vbe12.c: IVT von vor der Box (0 = keine Box, die IVT ist unberuehrt) */
unsigned long __far rb_ivt_lin(void)
{
    return rb_task >= 0 ? rb_lin + RB_SAVE : 0;
}

/* Unteren Speicher fuer die Box raeumen (5.x, SCAT 4 MB): lief schon die
   GUI, lagen Teile des Platten-Caches und Datensegmente der Programme
   zwischen 64 und 640 KB - die Box meldete "Speicher unter 640 KB ist
   belegt", das Symbol "DOS-Box" tat nichts. Wie seg_compact (kernel.c,
   dort ist das erste Codesegment voll): saubere Cache-Stuecke abgeben
   (mem_alloc mit unerfuellbarer Groesse ruft bc_reclaim, bis nichts mehr
   geht; der Cache waechst im Leerlauf ausserhalb wieder an), freie
   Einheiten im Bereich festhalten, damit nichts hineinzieht, dann
   verschiebbare Datensegmente (gleiche Regeln wie seg_movable) und
   geteilten Programmcode nach oben umziehen - nur die Basis im
   Deskriptor aendert sich, Taskwechsel laden ihn neu. Auch die von RBOX
   selbst (geladen, als oben schon alles voll war): es steht im FAPI-
   Aufruf, seine Register laedt erst der Ruecksprung, und rb_boot/
   rb_load halten keine lineare Adresse seiner Segmente. Auch Kernel-
   segmente aus kseg_alloc (D_KMOVE), die erst neben der GUI entstanden
   (Sicherung von vbe12.c, Pipes, Zwischenablage) - nicht die von
   Treibern (kseg_own) und nicht die fuer DMA. Reicht der Platz oben
   nicht (4 MB: unten lag mehr, als oben frei war, die Auslagerungsdatei
   blieb leer), macht kf_mem_shrink ihn wie mem_get: Code ruhender
   Programme verwerfen, Datensegmente auslagern (SWAPPATH=) - danach
   beginnt der Durchgang neu, denn dabei aendern sich auch die Segmente
   unten. Reicht es trotzdem nicht: FAPI_ERR_FULL; bleibt etwas anderes
   Festes: FAPI_ERR_INUSE wie bisher. */
unsigned __far kf_mem_shrink(unsigned n);
unsigned __far kf_mem_free_kb(void);
#define RV_FREE_KB  96                  /* danach fuers Abbild (rb_chunk) */
static unsigned rv_short;               /* groesster Block ohne Platz    */
extern unsigned char kseg_own[NKSEG];
extern unsigned cp_sel;                 /* kernel.c: Zeichensaetze    */
extern unsigned long cp_fontlin;        /* lineare Adresse darin      */
void __far kf_blk_flush(void);
unsigned __far shr_at(unsigned i, unsigned *units);   /* shrseg.c */
void __far shr_moved(unsigned i, unsigned pg);
unsigned __far ne_at(unsigned i, unsigned *units);    /* neload.c */
void __far ne_moved(unsigned i, unsigned pg);
#define NBYTES ((SLINES_MAX - 2) * SCOLS * 2)    /* wie vio.c */
static unsigned char rv_took[(640U * 4 - RB_LO + 7) / 8];
#define RV_BIT(u)   rv_took[((u) - RB_LO) >> 3]
#define RV_MASK(u)  (unsigned char)(1 << (((u) - RB_LO) & 7))

static void rv_take(unsigned hi)            /* freie Einheiten festhalten */
{
    unsigned u;
    for (u = RB_LO; u < hi; u++)
        if (!(RV_BIT(u) & RV_MASK(u)) && mem_is_free(u, u + 1)) {
            mem_reserve(u, u + 1);
            RV_BIT(u) |= RV_MASK(u);
        }
}

/* Block s mit k Einheiten umziehen, in Stuecken zu 32 KB: die Grafik-
   sicherung der GUI hat 259 (256 Farben) bzw. 603 Einheiten, k * MEM_UNIT
   lief ueber 64 KB - auf dem 286 #GP, in QEMU still falsch kopiert */
static unsigned rv_move(unsigned s, unsigned k, int code)
{
    unsigned nu = 0, o, n;
    if (code && k >= 128 && (n = mem_alloc(k + 15)) != 0) {
        nu = (n + 15) & ~15u;           /* 4-KB-Grenze wie mem_get_code  */
        if (nu > n)
            mem_free(n, nu - n);
        if (nu < n + 15)
            mem_free(nu + k, n + 15 - nu);
    }
    if (!nu)
        nu = mem_alloc(k);
    if (!nu) {
        if (k > rv_short)
            rv_short = k;
        return 0;
    }
    for (o = 0; o < k; o += n) {
        n = k - o > 128 ? 128 : k - o;
        scratch_map((unsigned long)(s + o) << 8, n * MEM_UNIT - 1);
        scratch2_map((unsigned long)(nu + o) << 8, n * MEM_UNIT - 1);
        far_copy(SCRATCH2, 0, SCRATCH, 0, n * MEM_UNIT);
    }
    return nu;
}

static void rv_base(struct desc __far *d, unsigned nu)
{
    d->base_lo = (unsigned short)((unsigned long)nu << 8);
    d->base_hi = (unsigned char)(nu >> 8);
}


/* Alias-Eintraege (D_ALIAS) aller Programme auf den Block s mitnehmen */
static void rv_alias(unsigned s, unsigned k, unsigned nu)
{
    unsigned b;
    int t, i;
    struct desc __far *d;

    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE)
            continue;
        for (i = LDT_FIRST_FREE; i < LDTN(t); i++) {
            d = LDT(t, i);
            b = (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
            if ((d->rsv & D_ALIAS) && b >= s && b < s + k) {
                b = b - s + nu;
                d->base_lo = (d->base_lo & 0xFF) | (b << 8);
                d->base_hi = (unsigned char)(b >> 8);
            }
        }
    }
}

/* Sitzungspuffer (Text, Vollbild-Sicherung, Grafik-Sicherung) umziehen:
   der Kernel rechnet ihre Adresse jedesmal aus ses[], nur die Alias-
   Deskriptoren (VioGetBuf, Grafik im Hintergrund) zeigen fest hinein -
   die werden mit umgelegt. IF aus, damit Maus/Uhr nicht dazwischen
   schreiben. */
static unsigned rv_buf(unsigned s, unsigned k, unsigned hi)
{
    unsigned nu, f;

    if (!s || s >= hi || s + k <= RB_LO)
        return s;
    f = irq_off();
    if ((nu = rv_move(s, k, 0)) != 0) {
        rv_alias(s, k, nu);
        mem_free(s, k);
        s = nu;
    }
    irq_restore(f);
    rv_take(hi);
    return s;
}

static void rv_pass(unsigned hi)            /* ein Durchgang             */
{
    unsigned i, k, s, nu;
    int t, j, code;
    struct desc __far *d;

    for (j = 0; j < 32; j++)                /* gemeinsame Segmente (D_ALIAS) */
        if ((s = shr_at(j, &k)) != 0 && (nu = rv_buf(s, k, hi)) != s)
            shr_moved(j, nu);
    for (j = 0; (s = ne_at(j, &k)) != 0xFFFFU; j++)     /* DLLs, Stummel */
        if (s && (nu = rv_buf(s, k, hi)) != s)
            ne_moved(j, nu);
    for (j = 0; j < NTASK; j++) {
        if (!ses[j].used)
            continue;
        i = irq_off();                      /* bis der Selektor stimmt   */
        ses[j].unit = rv_buf(ses[j].unit, (SBYTES + MEM_UNIT - 1) / MEM_UNIT, hi);
        rv_base(&gdt[SCR_IDX(j)], ses[j].unit);     /* BUF() in vio.c    */
        irq_restore(i);
        ses[j].save = rv_buf(ses[j].save, (NBYTES + MEM_UNIT - 1) / MEM_UNIT, hi);
        if (ses[j].gfx_save)
            ses[j].gfx_save = rv_buf(ses[j].gfx_save, GFX_UNITS(ses[j].gfx), hi);
    }
    for (j = 0; j < NTASK; j++)             /* gewachsene LDTs           */
        if (ldt_u[j]) {
            i = irq_off();
            if ((nu = rv_buf(ldt_u[j], LDT_UN(LDTN(j)), hi)) != ldt_u[j]) {
                ldt_u[j] = nu;
                rv_base(&gdt[LDTW_IDX(j)], nu);
                rv_base(&gdt[LDT_IDX(j)], nu);
                if (j == current)
                    ldt_load(LDT_SEL(j));
            }
            irq_restore(i);
        }
    for (j = 1; j < NKSEG; j++) {           /* Kernelsegmente            */
        d = &gdt[KSEG_IDX(j)];
        if (!d->access || !(d->rsv & D_KMOVE) || kseg_own[j])
            continue;
        s = (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
        i = irq_off();
        if ((nu = rv_buf(s, (d->limit >> 8) + 1, hi)) != s) {
            rv_base(d, nu);
            if (KSEG_IDX(j) * 8 == cp_sel && cp_fontlin)    /* CHCP      */
                cp_fontlin += ((unsigned long)nu << 8) - ((unsigned long)s << 8);
        }
        irq_restore(i);
    }
    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE)       /* auch RBOX selbst: lag es  */
            continue;                       /* unten, laedt der Ruecksprung */
        s = task[t].code_unit;              /* Code (auch geteilt)       */
        if (s && s < hi && s + task[t].code_cnt > RB_LO &&
            (nu = rv_move(s, task[t].code_cnt, 1)) != 0) {
            for (j = 0; j < NTASK; j++)
                if (task[j].state != T_FREE && task[j].code_unit == s) {
                    task[j].code_unit = nu;
                    rv_base(LDT(j, 0), nu);
                }
            mem_free(s, task[t].code_cnt);
            rv_take(hi);
        }
        for (i = 1; i < LDTN(t); i++) {
            d = LDT(t, i);
            /* Code von NE-Programmen (GUI.EXE, Win16) zieht ebenso um:
               CS laedt der Ruecksprung neu. Mit P = 0 (SEG_ABSENT) behaelt
               er seinen Speicher, ausgelagerte Daten haben keinen */
            code = (d->access & 0x18) == 0x18;
            if ((!(d->access & 0x80) && !code) || !(d->access & 0x10) ||
                (code && i == 1) ||
                (d->rsv & D_ALIAS) || (!task[t].img_unit && i == 1 && !code))
                continue;
            if (i == 1 && !task[t].code_unit && !task[t].code_gone &&
                (LDT(t, 0)->access & 0x80))
                continue;                   /* Version 1: Code im Block  */
            s = (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
            k = i == 1 ? task[t].img_cnt : (d->limit >> 8) + 1;
            if (s >= hi || s + k <= RB_LO || !(nu = rv_move(s, k, code)))
                continue;
            rv_base(d, nu);
            rv_alias(s, k, nu);             /* Win16: Alias-Selektoren   */
            if (i == 1)
                task[t].img_unit = nu;
            mem_free(s, k);
            rv_take(hi);
        }
    }
}

static void rb_vacate(unsigned hi)
{
    unsigned u, i, n;

    for (i = 0; i < sizeof(rv_took); i++)
        rv_took[i] = 0;
    kf_blk_flush();                         /* Verzoegertes schreiben    */
    mem_alloc(0xFFF0u);                     /* dann Cache-Stuecke ab     */
    rv_take(hi);
    for (n = 0; n < 400; n++) {
        rv_short = 0;
        rv_pass(hi);
        if (!(i = rv_short))
            break;
        while (!(u = mem_alloc(i)) && kf_mem_shrink(i))
            rv_take(hi);                    /* unten Freigewordenes      */
        if (!u)
            break;
        mem_free(u, i);
    }
    while (!rv_short && kf_mem_free_kb() < RV_FREE_KB && kf_mem_shrink(0))
        rv_take(hi);
    for (u = RB_LO; u < hi; u++)            /* Festgehaltenes zurueck    */
        if (RV_BIT(u) & RV_MASK(u))
            mem_free(u, 1);
}

/* Was unten liegen blieb, ins Protokoll (DMESG): erste Einheit, Anzahl,
   dann der Deskriptor darueber - G = GDT-Eintrag, Lnn = LDT des Tasks */
static void rv_hex(char *p, unsigned v)
{
    int i;
    for (i = 3; i >= 0; i--, v >>= 4)
        p[i] = "0123456789ABCDEF"[v & 15];
}

static void rv_report(unsigned hi)
{
    static char l[] = "RBOX: fest 0000 0000 L00 0000 Zugriff 00\n";
    unsigned u, n, i, b, lines = 0;
    int t;
    struct desc __far *d;

    for (u = RB_LO; u < hi && lines < 24; u += n) {
        n = 1;
        if (mem_is_free(u, u + 1))
            continue;
        while (u + n < hi && !mem_is_free(u + n, u + n + 1))
            n++;
        rv_hex(l + 11, u);
        rv_hex(l + 16, n);
        for (t = -1; t < NTASK; t++) {
            if (t >= 0 && task[t].state == T_FREE)
                continue;
            for (i = t < 0 ? 1 : 0; i < (t < 0 ? NGDT : LDTN(t)); i++) {
                d = t < 0 ? (struct desc __far *)&gdt[i] : LDT(t, i);
                b = (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
                if (!(d->access & 0x80) || b < u || b >= u + n || lines >= 24)
                    continue;
                l[21] = t < 0 ? 'G' : 'L';
                l[22] = (char)('0' + (t < 0 ? 0 : t / 10));
                l[23] = (char)('0' + (t < 0 ? 0 : t % 10));
                rv_hex(l + 25, i);
                l[38] = "0123456789ABCDEF"[d->access >> 4];
                l[39] = "0123456789ABCDEF"[d->access & 15];
                kf_klog(KDATA, (unsigned)l, sizeof(l) - 1);
                lines++;
            }
        }
        l[21] = '-';
        kf_klog(KDATA, (unsigned)l, sizeof(l) - 1);
        lines++;
    }
}

/* gemeinsamer Teil: Speicher belegen, Stummel und Zustandsblock, IVT und
   BIOS-Daten sichern */
static unsigned rb_common(void)
{
    unsigned i, hi;
    unsigned char __far *cod = MK_FP(KCODE2, rbs_code);
    unsigned seg;

    if (!kmoved || rb_task >= 0 || rbs_len > RB_STUBMAX)
        return FAPI_ERROR;
    rb_lin = ((unsigned long)(rb_kb < mem_conv_kb ? rb_kb : mem_conv_kb)
              << 10) - RB_SIZE;
    hi = (unsigned)((rb_lin + RB_SIZE) / MEM_UNIT);
    if (!rb_hold) {                         /* PROTECTONLY=NO: schon da  */
        if (!mem_is_free(RB_LO, hi))
            rb_vacate(hi);
        if (!mem_is_free(RB_LO, hi)) {
            rv_report(hi);
            return rv_short ? FAPI_ERR_FULL : FAPI_ERR_INUSE;
        }
        mem_reserve(RB_LO, hi);
        rb_hold = rb_perm;                  /* wie OS/2 1.x: bleibt fest */
    }
    rb_task = current;
    seg = (unsigned)(rb_lin >> 4);
    scratch_map(rb_lin, 0xFFFF);            /* Real-Mode-Teil        */
    scratch2_map(0, 0xFFFF);                /* IVT und BIOS-Daten    */
    for (i = 0; i < 0x80; i++)              /* Zustandsblock         */
        RBB(i) = 0;
    for (i = 0; i < rbs_len; i++)           /* Stummel ab 80h        */
        RBB(0x80 + i) = cod[i];
    for (i = 0; i < 2000; i++)
        RBW(RB_TEXT + 2 * i) = 0x0720;
    for (i = 0; i < 0x500; i += 2)          /* zurueck in rb_free    */
        RBW(RB_SAVE + i) = RBS(i);
    for (i = 0; i < 48; i++)
        RBB(RB_GDT + i) = 0;
    RBW(RB_GDT + 16) = RBW(RB_GDT + 24) = 0xFFFF;
    RBB(RB_GDT + 21) = RBB(RB_GDT + 29) = 0x93;
    RBB(76) = fpu_ok ? 1 : 0;               /* Stummel sichert den 287 */
    gfx_textdac();                          /* AT-DOS zeigt noch Text    */
    RBB(28) = bios_pic1;
    RBB(29) = bios_pic2;
    RBW(32) = gdtr[0];
    RBW(34) = gdtr[1];
    RBW(36) = gdtr[2];
    RBW(38) = (unsigned)rb_reentry;
    RBW(40) = KCODE;
    RBW(42) = RBS(9 * 4);
    RBW(44) = RBS(9 * 4 + 2);
    RBW(50) = seg;
    RBW(26) = 0x0202;
    RBS(9 * 4) = rbs_int9_off;
    RBS(9 * 4 + 2) = seg;
    RBS(0xE0 * 4) = rbs_inte0_off;
    RBS(0xE0 * 4 + 2) = seg;
    RBW(82) = RBS(8 * 4);                   /* INT 8: Takt-Ausfluege */
    RBW(84) = RBS(8 * 4 + 2);
    RBS(8 * 4) = rbs_int8_off;
    RBS(8 * 4 + 2) = seg;
    RBW(66) = RBS(0x15 * 4);                /* INT 15h: Tasten (4Fh), */
    RBW(68) = RBS(0x15 * 4 + 2);            /* kein erweiterter Speicher */
    RBS(0x15 * 4) = rbs_int15_off;
    RBS(0x15 * 4 + 2) = seg;
    RBS(0x413) = (unsigned)(rb_lin >> 10);
    rb_ivt_hi();
    return 0;
}

unsigned __far rb_load(unsigned sel, unsigned len)
{
    unsigned i, r;
    unsigned char __far *src = MK_FP(sel, 0);

    if (len > 0xFE00)
        return FAPI_ERROR;
    if ((r = rb_common()) != 0)
        return r;
    rb_kind = 1;
    RBS(0x20 * 4) = rbs_int20_off;
    RBS(0x20 * 4 + 2) = (unsigned)(rb_lin >> 4);
    RBW(14) = RBW(16) = RBW(20) = RBW(24) = 0x1000;
    RBW(18) = 0xFFFE;
    RBW(22) = 0x100;
    scratch_map(0x10000UL, 0xFFFF);         /* PSP und Programm      */
    for (i = 0; i < 0x100; i++)
        RBB(i) = 0;
    RBB(0) = 0xCD;                          /* INT 20h               */
    RBB(1) = 0x20;
    RBW(2) = (unsigned)(rb_lin >> 4);
    for (i = 0; i < len; i++)
        RBB(0x100 + i) = src[i];
    RBW(0xFFFE) = 0;                        /* RET -> PSP:0          */
    return 0;
}

/* Diskettenabbild: kb KB im erweiterten Speicher (unter 16 MB, das
   BIOS kopiert mit 24-Bit-Adressen), stueckweise je 4 KB (rb_cu) */
unsigned __far rb_boot(unsigned kb)
{
    unsigned r, n;

    if (kb < 160 || kb > 2880)
        return FAPI_ERROR;
    n = kb << 2;                            /* Einheiten zu 256 Byte */
    if ((r = rb_common()) != 0)
        return r;
    for (r = 0; r < RB_CHUNKS; r++)
        rb_cu[r] = 0;
    rb_img_n = n;
    rb_img_pos = 0;
    rb_dpend = 0;
    for (r = 0; r < sizeof(rb_have); r++)
        rb_have[r] = 0;
    rb_kind = 2;
    scratch_map(rb_lin, 0xFFFF);
    RBW(56) = RBW(58) = 0;                  /* Abbild liegt verstreut */
    RBW(60) = kb << 1;                      /* Sektoren              */
    RBB(70) = kb <= 360 ? 1 : kb <= 720 ? 3 : kb <= 1200 ? 2 : kb <= 1440 ? 4 : 6;
    RBW(62) = RBS(0x13 * 4);
    RBW(64) = RBS(0x13 * 4 + 2);
    RBS(0x13 * 4) = rbs_int13_off;
    RBS(0x13 * 4 + 2) = (unsigned)(rb_lin >> 4);
    RBS(0x410) = (RBS(0x410) & ~0xC0u) | 1; /* ein Diskettenlaufwerk  */
    RBSB(0x475) = 0;                        /* keine Platten          */
    RBW(0) = RBW(2) = RBW(4) = RBW(6) = 0;  /* DL = 0: Laufwerk A:    */
    RBW(14) = RBW(16) = RBW(20) = RBW(24) = 0;
    RBW(18) = 0x7C00;
    RBW(22) = 0x7C00;
    return 0;
}

/* Speichermangel (bc_reclaim, nach dem Platten-Cache): Stuecke des
   Abbilds abgeben. Sie sind saubere Kopien der Datei - die Box schreibt
   nicht hinein (INT 13h/03h meldet schreibgeschuetzt) -, fehlt eins,
   holt RBOX es wie beim ersten Lesen (RB_FETCH, ctry_patch erneut).
   Nie Stueck 0: Bootsektor, FAT und Stamm braucht FreeDOS staendig, und
   RB_IMG an Position 0 legte den Bootsektor wieder nach 7C00h. Nur ganz
   geladene (HAVE); von hinten, dort liegt Seltenes. */
static unsigned char rb_any;            /* Stuecke ab Nr. 1 vergeben?     */
unsigned __far rb_reclaim(unsigned units)
{
    unsigned c, freed = 0, any = 0;
    if (!rb_any)                        /* ohne Box: kommt bei vollem     */
        return 0;                       /* Speicher tausendfach           */
    for (c = RB_CHUNKS; --c > 0 && freed < units; ) {
        any |= rb_cu[c];
        if (rb_cu[c] && HAVE(c)) {
            mem_free(rb_cu[c], RB_CU);
            rb_cu[c] = 0;
            rb_have[c >> 3] &= (unsigned char)~(1 << (c & 7));
            freed += RB_CU;
        }
    }
    if (!any)
        rb_any = 0;
    return freed;
}

/* linear Stueck c des Abbilds, Speicher beim ersten Mal; 0 = keiner */
static unsigned long rb_chunk(unsigned c)
{
    unsigned u = rb_cu[c];
    unsigned long lin;

    if (!u) {
        if (!(u = mem_alloc(RB_CU)))
            return 0;
        lin = (unsigned long)u * MEM_UNIT;
        if (lin < 0x100000UL || lin + 4096 > 0x1000000UL) {
            mem_free(u, RB_CU);
            return 0;
        }
        rb_cu[c] = u;
        rb_any = 1;
    }
    return (unsigned long)u * MEM_UNIT;
}

/* Stueck des Abbilds anhaengen; das erste enthaelt den Bootsektor */
unsigned __far rb_img(unsigned sel, unsigned off, unsigned len)
{
    unsigned i, k, o, done;
    unsigned char __far *src = MK_FP(sel, off);
    unsigned long lin, pos;

    if (rb_task != current || rb_kind != 2 || (len & 511) ||
        rb_img_pos + len > ((unsigned long)rb_img_n * MEM_UNIT))
        return FAPI_ERROR;
    for (done = 0; done < len; done += k) { /* je Stueck zu 4 KB      */
        pos = rb_img_pos + done;
        o = (unsigned)pos & 4095;
        k = 4096 - o;
        if (k > len - done)
            k = len - done;
        if (!(lin = rb_chunk((unsigned)(pos >> 12))))
            return FAPI_ERR_FULL;
        scratch_map(lin + o, k - 1);
        for (i = 0; i < k; i++)
            RBB(i) = src[done + i];
    }
    if (rb_img_pos == 0) {
        scratch_map(rb_lin, 0xFFFF);
        RBW(52) = src[0x18] | (src[0x19] << 8);     /* Sektoren je Spur */
        RBW(54) = src[0x1A] | (src[0x1B] << 8);     /* Koepfe          */
        if (RBW(52) == 0 || RBW(52) > 63 || RBW(54) == 0 || RBW(54) > 2)
            return FAPI_ERROR;
        scratch_map(0x7C00, 511);
        for (i = 0; i < 512; i++)
            RBB(i) = src[i];
    }
    {                                       /* Stuecke als da merken  */
        unsigned long end = rb_img_pos + len, size = (unsigned long)rb_img_n * MEM_UNIT;
        unsigned c = (unsigned)(rb_img_pos >> 12);
        while (((unsigned long)c << 12) < end && c < RB_CHUNKS) {
            if (((unsigned long)(c + 1) << 12) <= end || end >= size)
                rb_have[c >> 3] |= (unsigned char)(1 << (c & 7));
            c++;
        }
    }
    rb_img_pos += len;
    return 0;
}

void __far rb_free(void)
{
    unsigned i;

    if (rb_task < 0)
        return;
    if (!rb_hold)
        mem_free(RB_LO, (unsigned)((rb_lin + RB_SIZE) / MEM_UNIT) - RB_LO);
    for (i = 0; i < RB_CHUNKS; i++)         /* Abbild                   */
        if (rb_cu[i]) {
            mem_free(rb_cu[i], RB_CU);
            rb_cu[i] = 0;
        }
    rb_gfx_drop();
    for (i = 0; i < RB_NEMB; i++)           /* XMS-Bloecke der Box      */
        if (emb_on[i]) {
            if (emb_n[i])
                mem_free(emb_u[i], emb_n[i]);
            emb_on[i] = 0;
        }
    rb_gfx = 0;
    scratch_map(rb_lin, 0xFFFF);            /* IVT und BIOS-Daten wie */
    scratch2_map(0, 0xFFFF);                /* vor der Box            */
    for (i = 0; i < 0x46C; i += 2)
        RBS(i) = RBW(RB_SAVE + i);
    for (i = 0x470; i < 0x500; i += 2)      /* ohne den BIOS-Takt     */
        RBS(i) = RBW(RB_SAVE + i);
    rb_task = -1;
    rb_kind = 0;
    rb_quiet = 0;
    rb_pm_t = 0;
    rb_ms = 0;
    if (vio_frozen) {                       /* RBOX mitten im Dienst beendet */
        vio_frozen = 0;
        kf_vio_rehw();
    }
}

/* Bild der Box sichern, wenn sie nach einem Dienst (Stummel sichert dann
   nicht) weggeschaltet wird: Grafik wie bei Alt+Esc, Text nach rb_lin +
   600h wie der Stummel */
/* Karte im Grafikbetrieb (GC 6 Bit 0)? Nur dann braucht es den Puffer */
static int rb_is_gfx(void)
{
    outb(0x3CE, 0x06);
    return inb(0x3CF) & 1;
}

/* Puffer nach dem Zurueckladen wieder frei (257 KB - auf 2-4-MB-Rechnern
   zu viel, um ihn fuer eine Textbox zu halten) */
static void rb_gfx_drop(void)
{
    if (rb_gfx_u) {
        mem_free(rb_gfx_u, (unsigned)RB_GFX_UNITS);
        rb_gfx_u = 0;
    }
}

static void rb_save_screen(void)
{
    if (!rb_gfx_u && rb_is_gfx())
        rb_gfx_u = mem_alloc((unsigned)RB_GFX_UNITS);
    if (rb_gfx_u && rb_gfx_save((unsigned long)rb_gfx_u * MEM_UNIT)) {
        rb_gfx = 1;
        return;
    }
    scratch_map(rb_lin + RB_TEXT, 3999);
    scratch2_map(0xB8000UL, 3999);
    far_copy(SCRATCH, 0, SCRATCH2, 0, 4000);
}

/* Umschalttasten zwischen AT-DOS (kbd.c) und dem BIOS der Box abgleichen:
   wird eine Taste gedrueckt oder losgelassen, waehrend die andere Seite
   laeuft, saehe die eine sonst Alt/Umschalt ewig gedrueckt bzw. nie (Alt
   in der Box, Esc waehrend eines Ausflugs: kein Alt+Esc). 417h Bit 0/1
   Umschalt, 2 Strg, 3 Alt; 418h Bit 0 Strg links, 1 Alt links; 496h Bit 3
   AltGr (rechte Alt-Taste, RBSHELL fuehrt es auch). SCRATCH2 = 0. Ruft
   kf_rb_hw mit gesperrten Interrupts direkt vor dem Eintritt bzw. nach der
   Rueckkehr - sonst ging eine Alt-Taste dazwischen verloren (Alt+Esc bei
   RBTIME). */
void __far rb_mods_to_box(void)
{
    unsigned m = kf_kbd_mods(0);
    unsigned char a, b, c;
    scratch2_map(0, 0xFFFF);
    a = RBSB(0x417) & 0xF0;
    b = RBSB(0x418) & 0xFC;
    c = RBSB(0x496) & 0xF3;
    if (m & 1) a |= 0x02;
    if (m & 2) { a |= 0x04; b |= 0x01; }
    if (m & 4) { a |= 0x08; b |= 0x02; }
    if (m & 8) { a |= 0x08; c |= 0x08; }
    RBSB(0x417) = a;
    RBSB(0x418) = b;
    RBSB(0x496) = c;
}

void __far rb_mods_from_box(void)
{
    unsigned char a, c;
    unsigned m = 0x8000;
    scratch2_map(0, 0xFFFF);                /* 386-Weg: war Codefenster */
    a = RBSB(0x417);
    c = RBSB(0x496);
    if (a & 3) m |= 1;
    if (a & 4) m |= 2;
    if (c & 8) m |= 8;
    else if (a & 8) m |= 4;
    kf_kbd_mods(m);
}

/* Tasten, die AT-DOS waehrend eines Dienstes bekam, in den Tastaturpuffer
   des BIOS der Box (gleiches Format: Zeichen | Scancode << 8) */
static void rb_keys(void)
{
    int k;
    unsigned t, n;
    unsigned lo, hi;
    scratch2_map(0, 0xFFFF);
    lo = RBS(0x480);                        /* nur bei stimmigen Zeigern - */
    hi = RBS(0x482);                        /* sonst schriebe RBS(400h+t)  */
    if (lo < 0x1E || hi > 0x100 || lo + 2 >= hi)    /* irgendwohin    */
        lo = 0x1E, hi = 0x3E;
    while ((k = kf_kbd_get()) != -1) {
        t = RBS(0x41C);
        if (t < lo || t >= hi || (t & 1))
            break;
        n = t + 2;
        if (n >= hi)
            n = lo;
        if (n == RBS(0x41A))
            break;                          /* Puffer voll            */
        RBS(0x400 + t) = (unsigned)k;
        RBS(0x41C) = n;
    }
}

/* Sekunden des Tages aus der Echtzeituhr: Obergrenze fuer die Zeit in der
   Box - der BIOS-Takt 46Ch taugt allein nicht, FreeDOS stellt ihn beim
   Start selbst (sonst sprang die Uptime um die Zeit seit dem Start von
   AT-DOS). Ohne 32-Bit-Multiplikation. */
static unsigned char cmos_rd(unsigned r)
{
    outb(0x70, 0x80 | r);                   /* NMI bleibt aus (rb_run) */
    return (unsigned char)inb(0x71);
}

static unsigned long rtc_secs(void)
{
    unsigned n = 0, h, m, sec, i;
    unsigned long t = 0;
    unsigned char bin;
    while ((cmos_rd(0x0A) & 0x80) && --n)   /* Uhr wird gerade gestellt */
        ;
    bin = cmos_rd(0x0B) & 4;
    sec = cmos_rd(0x00);
    m = cmos_rd(0x02);
    h = cmos_rd(0x04) & 0x3F;
    if (!bin) {
        sec = (sec >> 4) * 10 + (sec & 15);
        m = (m >> 4) * 10 + (m & 15);
        h = (h >> 4) * 10 + (h & 15);
    }
    for (i = 0; i < h && i < 24; i++)
        t += 3600;
    return t + m * 60 + sec;
}

/* vor jedem Eintritt: (1) Zeit, die AT-DOS seit der letzten Rueckkehr
   lief, auf den BIOS-Takt der Box (sonst ginge ihre Uhr nach; 10 ms je
   Kerneltakt, 54,9 ms je BIOS-Takt); (2) IRQs der AT-DOS-Treiber im PIC
   der Box maskieren - kamen sie dort an, liest kf_rb_hw sie aus dem IRR
   und holt sie nach; (3) Takte je Ausflug fuer den Stummel. */
static void rb_entry_prep(void)
{
    unsigned long dt = rb_pm_t ? get_ticks() - rb_pm_t : 0;
    unsigned n, m = 0;
    unsigned long __far *bt;

    scratch_map(0, 0xFFFF);
    bt = (unsigned long __far *)MK_FP(SCRATCH, 0x46C);
    while (dt) {                            /* in Stuecken: 16 Bit     */
        unsigned k = dt > 6000 ? 6000 : (unsigned)dt;
        dt -= k;
        rb_ms += k * 10;
        while (rb_ms >= 55) {
            rb_ms -= 55;
            if (++*bt >= 0x1800B0UL) {      /* Mitternacht            */
                *bt = 0;
                RBB(0x470) = 1;
            }
        }
    }
    for (n = 3; n < 16; n++)
        if (irq_hcs[n])
            m |= 1 << n;
    m &= ~((1u << 3) | (1u << 4) | (1u << 12));  /* Maus (seriell, PS/2): */
    rb_drvirq = m;                          /* gehoert vorn der Box, ihr  */
                                            /* CuteMouse bedient sie     */
    scratch_map(rb_lin, 0xFFFF);
    RBB(28) |= (unsigned char)m;
    RBB(29) |= (unsigned char)(m >> 8);
    n = rb_slice == 0xFF ? (cpu_386 ? 2 : 4) : rb_slice;
    if (!kf_rb_busy())                      /* nichts im Hintergrund: die */
        n = 0;                              /* Box bekommt alle Zeit      */
    RBB(80) = (unsigned char)n;             /* Zaehler bei jedem Eintritt */
    RBB(81) = (unsigned char)(n + 1);       /* neu: der erste Takt kommt  */
                                            /* sofort (IRQ 0 wartet)      */
    {                                       /* Laufwerke fuer RBSHELL    */
        unsigned d, lo = 0, hi = 0;         /* (cds_sync nur bei Aende-  */
        for (d = 0; d < NDRIVE; d++)        /* rung: jeder Ausflug kostet */
            if (vol[d].used || vol[d].present) { /* auf dem 286 einen    */
                if (d < 16)                 /* CPU-Reset und den Takt    */
                    lo |= 1u << d;          /* eines Spiels)             */
                else
                    hi |= 1u << (d - 16);
            }
        RBW(90) = lo;
        RBW(92) = hi;
        RBB(94) = 0xA5;
    }
}

static unsigned char rb_way;
#define RB_DISK     5                   /* nur im Kernel: INT 13h lesen  */

/* INT 13h 02h der Box (Grund 5): Sektoren aus dem Abbild nach ES:BX.
   Register aus dem Zustandsblock, Ergebnis dorthin (AX, CF im FLAGS-Wort,
   das der Stummel beim IRET nimmt). Ohne 32-Bit-Multiplikation: CHS einer
   Diskette passt in 16 Bit. */
static int rb_disk(void)
{
    unsigned ax, cx, dx, cyl, sec, lba, cnt, len;
    unsigned long src, dst;

    scratch_map(rb_lin, 0xFFFF);
    ax = RBW(0);
    cx = RBW(4);
    dx = RBW(6);
    cnt = ax & 0xFF;
    cyl = (cx >> 8) | ((cx & 0xC0) << 2);
    sec = cx & 0x3F;
    lba = (cyl * RBW(54) + (dx >> 8)) * RBW(52) + sec - 1;
    dst = ((unsigned long)RBW(16) << 4) + RBW(2);
    if (!cnt || !sec || cnt > 128 || lba + cnt > RBW(60) ||
        dst + ((unsigned long)cnt << 9) > rb_lin) {
        RBW(0) = 0x0400;                    /* Sektor nicht gefunden  */
        RBW(26) |= 1;
        return 0;
    }
    for (len = lba >> 3; len <= (lba + cnt - 1) >> 3; len++)
        if (!HAVE(len)) {                   /* Stueck fehlt: RBOX holt */
            rb_need = len;                  /* es aus der Datei        */
            return 1;
        }
    while (cnt) {                           /* je Stueck zu 4 KB      */
        len = 8 - (lba & 7);                /* Sektoren bis Stueckende */
        if (len > cnt)
            len = cnt;
        src = ((unsigned long)rb_cu[lba >> 3] << 8) + ((lba & 7) << 9);
        scratch_map(dst, (len << 9) - 1);
        scratch2_map(src, (len << 9) - 1);
        far_copy(SCRATCH, 0, SCRATCH2, 0, len << 9);
        dst += len << 9;
        lba += len;
        cnt -= len;
    }
    cnt = ax & 0xFF;
    scratch_map(rb_lin, 0xFFFF);
    RBW(0) = cnt;                           /* AH = 0: gut            */
    RBW(26) &= ~1u;
    return 0;
}

/* XMS fuer RBHMA.SYS: INT E0h AH = 20h frei (AX = groesster, DX =
   gesamt in KB), 21h anlegen (DX = KB -> DX = Handle), 22h freigeben
   (DX), 23h kopieren (DS:SI = XMS-Kopierauftrag), 24h Angaben (DX ->
   DX = KB, BL = freie Handles), 25h sperren (DX -> DX:BX = Adresse).
   Ergebnis AX = 1, sonst AX = 0 und BL = XMS-Fehlercode. */
static unsigned xms_avail(void)
{
    unsigned i, used = 0, fr = kf_mem_avail_kb();
    for (i = 0; i < RB_NEMB; i++)
        if (emb_on[i])
            used += emb_n[i] >> 2;
    fr = fr > XMS_RESERVE ? fr - XMS_RESERVE : 0;
    used = used < rb_xms_kb ? rb_xms_kb - used : 0;
    return fr < used ? fr : used;
}

static int xms_side(unsigned h, unsigned long off, unsigned long len, unsigned long *lin)
{
    if (h == 0) {                           /* Speicher der Box: seg:off */
        *lin = ((off >> 16) << 4) + (unsigned)off;
        return *lin + len <= rb_lin;
    }
    h--;
    if (h >= RB_NEMB || !emb_on[h] || off + len > ((unsigned long)emb_n[h] << 8))
        return 0;
    *lin = ((unsigned long)emb_u[h] << 8) + off;
    return 1;
}

static void rb_xms(void)
{
    unsigned fn, i, kb, n, err = 0;
    unsigned long len, so, dof, sl, dl;
    unsigned sh, dh;

    scratch_map(rb_lin, 0xFFFF);
    fn = RBW(0) >> 8;
    kb = RBW(6);
    i = kb - 1;                             /* Handle -> Platz           */
    switch (fn) {
    case 0x20:
        RBW(0) = RBW(6) = xms_avail();
        RBW(2) = RBW(0) ? 0 : 0xA0;
        return;
    case 0x21:
        for (i = 0; i < RB_NEMB && emb_on[i]; i++)
            ;
        if (i == RB_NEMB) {
            err = 0xA1;                     /* keine Handles mehr        */
            break;
        }
        if (kb > xms_avail() || kb > 16383) {
            err = 0xA0;
            break;
        }
        n = kb << 2;
        emb_u[i] = n ? mem_alloc(n) : 0;
        if (n && !emb_u[i]) {
            err = 0xA0;
            break;
        }
        emb_n[i] = n;
        emb_on[i] = 1;
        RBW(6) = i + 1;
        break;
    case 0x22:
        if (i >= RB_NEMB || !emb_on[i]) {
            err = 0xA2;
            break;
        }
        if (emb_n[i])
            mem_free(emb_u[i], emb_n[i]);
        emb_on[i] = 0;
        break;
    case 0x23: {
        unsigned long m = ((unsigned long)RBW(14) << 4) + RBW(8);
        if (m + 16 > rb_lin) {
            err = 0xA7;
            break;
        }
        scratch2_map(m, 15);
        len = RBS(0) | ((unsigned long)RBS(2) << 16);
        sh = RBS(4);
        so = RBS(6) | ((unsigned long)RBS(8) << 16);
        dh = RBS(10);
        dof = RBS(12) | ((unsigned long)RBS(14) << 16);
        if (len & 1) {
            err = 0xA7;
            break;
        }
        if (!xms_side(sh, so, len, &sl)) {
            err = sh ? 0xA4 : 0xA3;
            break;
        }
        if (!xms_side(dh, dof, len, &dl)) {
            err = dh ? 0xA6 : 0xA5;
            break;
        }
        while (len) {
            n = len > 0x8000UL ? 0x8000U : (unsigned)len;
            scratch_map(dl, n - 1);
            scratch2_map(sl, n - 1);
            far_copy(SCRATCH, 0, SCRATCH2, 0, n);
            dl += n;
            sl += n;
            len -= n;
        }
        scratch_map(rb_lin, 0xFFFF);
        break;
    }
    case 0x24:
        if (i >= RB_NEMB || !emb_on[i]) {
            err = 0xA2;
            break;
        }
        for (n = 0, kb = 0; kb < RB_NEMB; kb++)
            if (!emb_on[kb])
                n++;
        RBW(2) = n;                         /* BH = 0: nicht gesperrt    */
        RBW(6) = emb_n[i] >> 2;
        break;
    case 0x25:
        if (i >= RB_NEMB || !emb_on[i]) {
            err = 0xA2;
            break;
        }
        so = (unsigned long)emb_u[i] << 8;
        RBW(2) = (unsigned)so;
        RBW(6) = (unsigned)(so >> 16);
        break;
    }
    if (err) {
        RBW(0) = 0;
        RBW(2) = (RBW(2) & 0xFF00) | err;
    } else
        RBW(0) = 1;
}

unsigned __far rb_run(void)
{
    unsigned r, t0, d = 0;
    unsigned long s0, s1;
    unsigned char rb_kind_was = rb_kind;

    if (rb_task != current)
        return FAPI_ERROR;
    if (rb_kind == 2 && !HAVE(0))
        return FAPI_ERROR;
    for (;;) {
        if (rb_dpend) {                     /* INT 13h nach RB_FETCH  */
            if (rb_disk())
                return RB_FETCH;            /* noch ein Stueck        */
            rb_dpend = 0;
            rb_quiet = 1;
        }
        while (vio_front() != kf_cur_ses()) {
            if (vio_fg() == kf_cur_ses()) { /* CMD im Fenster der GUI (5.7): */
                vio_winfull();              /* die Box braucht den ganzen */
                continue;                   /* Bildschirm                 */
            }
            if (vio_frozen) {               /* waehrend eines Dienstes   */
                rb_save_screen();           /* weggeschaltet: Bild der   */
                vio_frozen = 0;             /* Box sichern (der Stummel  */
                rb_quiet = 0;               /* tat es nicht)            */
                kf_vio_rehw();
            }
            sleep_ticks(5);
        }
        vio_frozen = 1;
        if (rb_gfx) {                       /* Grafik der Box zurueck    */
            rb_gfx_load((unsigned long)rb_gfx_u * MEM_UNIT);
            rb_gfx = 0;
            rb_gfx_drop();
            rb_quiet = 1;                   /* Stummel: Modus nicht neu  */
        }
        scratch_map(rb_lin, 0xFFFF);
        RBB(74) = rb_quiet;                 /* Stummel: Bild steht noch */
        if (rb_quiet)
            rb_keys();
        rb_entry_prep();
        scratch_map(0, 0xFFFF);
        t0 = RBW(0x46C);                    /* BIOS-Takt: steht, solange
                                               AT-DOS laeuft          */
        s0 = rtc_secs();
        RBW(0x467) = rbs_entry_off;         /* Einsprung nach Reset  */
        RBW(0x469) = (unsigned)(rb_lin >> 4);
        outb(0x70, 0x8F);                   /* Shutdown-Code 0Ah: BIOS */
        outb(0x71, 0x0A);                   /* springt nach 40:67    */
        kf_rb_hw(rb_lin);
        outb(0x70, 0x8F);
        outb(0x71, 0x00);
        outb(0x70, 0x0D);                   /* NMI wieder an          */
        scratch_map(0, 0xFFFF);
        d = RBW(0x46C) - t0;                /* Zeit in der Box nachholen: */
        s1 = rtc_secs();
        s1 = s1 >= s0 ? s1 - s0 : s1 + 86400UL - s0;
        if (s1 < 3600 && d > (unsigned)s1 * 19 + 38)
            d = (unsigned)s1 * 18 + (unsigned)s1 / 5;   /* 18,2 je s   */
        ticks += (((unsigned long)d << 3) + ((unsigned long)d << 1) + d) >> 1;
        {                                   /* Laufzeit, Minuten mit  */
            static unsigned char rest;      /* angefangene Sekunde: mit */
            unsigned sec;                   /* RBSLICE und beim Lesen  */
            d += rest;                      /* vom Abbild dauert jeder */
            sec = d / 18;                   /* Besuch nur 1 bis 4 Takte */
            rest = (unsigned char)(d % 18);
            uptime_s += sec;
            sec += up60;
            uptime_m += sec / 60;
            up60 = (unsigned char)(sec % 60);
        }
        scratch_map(rb_lin, 0xFFFF);
        r = RBW(30);
        rb_way = r >> 8;                    /* Fehlersuche: wer setzte r */
        r &= 0xFF;
        rb_pm_t = get_ticks();              /* ab hier laeuft AT-DOS   */
        if (r == RB_DISK) {                 /* INT 13h: Sektoren holen, */
            rb_quiet = 1;                   /* gleich weiter in die Box */
            if (rb_disk()) {                /* fehlt ein Stueck: RBOX  */
                rb_dpend = 1;               /* liest es, Bild bleibt   */
                return RB_FETCH;            /* der Box (wie RB_CALL)   */
            }
            continue;
        }
        if (r == RB_TICK) {                 /* Takt: andere Programme  */
            rb_quiet = 1;                   /* laufen lassen, Bild bleibt */
            kf_yield();
            continue;
        }
        if (r == RB_CALL && (RBW(0) >> 8) >= 0x20 && (RBW(0) >> 8) <= 0x25) {
            rb_xms();                       /* XMS (RBHMA): gleich weiter */
            rb_quiet = 1;
            continue;
        }
        if (r == RB_CALL && (RBW(0) >> 8) == 0x17) /* INT E0h 17h: */
            r = RB_SWITCH;                  /* bereit (RBREADY) -> zurueck */
        if (r == RB_CALL && (RBW(0) >> 8) == 1) {   /* INT E0h 01h:  */
            r = RB_EXIT;                    /* Box beenden, AL = Wert */
            d = RBW(0) & 0xFF;
        } else if (r == RB_EXIT)
            d = 0xE0 | rb_way;              /* Strg+Alt+Entf (Stummel), */
                                            /* Weg: 1 INT 9, 2 INT 15h, */
                                            /* 3 INT 20h, +4 vertagt    */
        break;
    }
    rb_quiet = r == RB_CALL;                /* Dienst: Bild bleibt der Box */
    if (r == RB_SWITCH) {                   /* Grafik sichern, bevor AT-DOS */
        if (!rb_gfx_u && rb_is_gfx())       /* die Karte auf Text stellt  */
            rb_gfx_u = mem_alloc((unsigned)RB_GFX_UNITS);
        if (rb_gfx_u)
            rb_gfx = (unsigned char)rb_gfx_save((unsigned long)rb_gfx_u * MEM_UNIT);
    }
    if (!rb_quiet) {
        vio_frozen = 0;
        kf_vio_rehw();
        kf_kbd_flush();
    }
    if (r == RB_SWITCH) {
        kbd_switch_req = 1;
        kwin = -1;                          /* sonst holte sie sich den   */
    } else if (r == RB_EXIT) {              /* Bildschirm gleich zurueck  */
        if (vio_winkey())                   /* Sitzung aus einem Fenster: */
            kbd_switch_req = 2;             /* dorthin zurueck            */
        rb_free();
        if (rb_kind_was == 2)
            r |= d << 8;                    /* Rueckgabewert in AH   */
    }
    return r;
}

/* Register der Box bei RB_CALL (INT E0h) holen/setzen: AX..ES frei, von
   FLAGS nur die Rechenbits (IF/TF/IOPL bleiben) */
unsigned __far rb_regs(unsigned sel, unsigned off, unsigned set)
{
    unsigned short __far *u = MK_FP(sel, off);
    unsigned i;

    if (rb_task != current)
        return FAPI_ERROR;
    scratch_map(rb_lin, 0xFFFF);
    if (set) {
        for (i = 0; i < 9; i++)
            RBW(2 * i) = u[i];
        RBW(26) = (RBW(26) & ~0x0CD5u) | (u[13] & 0x0CD5u);
    } else
        for (i = 0; i < 14; i++)
            u[i] = RBW(2 * i);
    return 0;
}

/* Speicher der Box lesen oder schreiben: 0 .. rb_lin und A0000h bis zum
   Ende der HMA (10FFF0h). Oben liegen EMS-Seitenrahmen, UMBs und Bild-
   speicher der Box - Lotus Works 3.0 liest seine Overlays per DOS direkt
   in den Seitenrahmen von LTEMM (vorher verlangte RB_MEM < rb_lin, der
   Redirector meldete Erfolg, die Daten kamen nie an: "Invalid Opcode"
   im Rahmen). Die Box laeuft im echten Real Mode, linear = physisch. */
#define RB_HI0  0xA0000UL
#define RB_HI1  0x10FFF0UL
unsigned __far rb_mem(unsigned sel, unsigned long lin, unsigned buf,
                      unsigned len, unsigned wr)
{
    unsigned char __far *u = MK_FP(sel, buf);
    unsigned i;

    if (rb_task != current || !len)
        return FAPI_ERROR;
    if (lin < rb_lin ? len > rb_lin - lin
                     : lin < RB_HI0 || lin >= RB_HI1 || len > RB_HI1 - lin)
        return FAPI_ERROR;
    scratch_map(lin, len - 1);
    if (wr)
        for (i = 0; i < len; i++)
            RBB(i) = u[i];
    else
        for (i = 0; i < len; i++)
            u[i] = RBB(i);
    return 0;
}

/* FAPI_RBOX (aus fapi_inner, damit das erste Codesegment Platz behaelt) */
unsigned __far rb_fapi(unsigned a1, unsigned a2, unsigned a3, unsigned usel)
{
    unsigned k;

    if (a1 == RB_LOAD)
        return kf_user_ok(a2 | 3, 0, a3, 0) ? rb_load(a2 | 3, a3) : FAPI_ERROR;
    if (a1 == RB_BOOT)
        return rb_boot(a2);
    if (a1 == RB_IMG)
        return kf_user_ok(usel, a2, a3, 0) ? rb_img(usel, a2, a3) : FAPI_ERROR;
    if (a1 == RB_RUN) {                     /* CX = Register (RB_CALL),  */
        if (a2) {                           /* DX = 1: vorher setzen     */
            if (!kf_user_ok(usel, a2, sizeof(struct fapi_rbregs), 1))
                return FAPI_ERROR;
            if (a3)
                rb_regs(usel, a2, 1);
        }
        k = rb_run();
        if (a2 && (k & 0xFF) == RB_CALL)
            rb_regs(usel, a2, 0);
        return k;
    }
    if (a1 == RB_REGS)
        return kf_user_ok(usel, a2, sizeof(struct fapi_rbregs), !a3) ?
               rb_regs(usel, a2, a3) : FAPI_ERROR;
    if (a1 == RB_MEM) {
        struct fapi_rbmem __far *m = MK_FP(usel, a2);
        if (!kf_user_ok(usel, a2, sizeof(*m), 0) || !m->len ||
            !kf_user_ok(usel, m->buf, m->len, !m->write))
            return FAPI_ERROR;
        return rb_mem(usel, m->lin, m->buf, m->len, m->write);
    }
    if (a1 == RB_SHOW) {                    /* Symbol "DOS-Box": zur Box */
        if (rb_task < 0)
            return FAPI_ERROR;
        kf_vio_focus(task[rb_task].session);
        return 0;
    }
    if (a1 == RB_FREE && rb_task == current) {
        rb_free();
        return 0;
    }
    if (a1 == RB_NEED && rb_task == current && rb_kind == 2) {
        rb_img_pos = (unsigned long)rb_need << 12;  /* RB_IMG schreibt dort */
        return rb_need;
    }
    if (a1 == RB_PERM)                      /* CMD /P: Box beim Start?   */
        return rb_perm && kmoved && rb_task < 0;
    return FAPI_ERROR;
}

static int rb_kw(const char *l, const char *k)
{
    while (*k && *l == *k)
        l++, k++;
    return *k == 0 && *l == 0;
}

static unsigned char rb_up(char c)
{
    return (unsigned char)(c >= 'a' && c <= 'z' ? c - 32 : c);
}

/* CONFIG.SYS-Zeilen der Box: k = Schluesselwort (gross), v = Wert */
int __far rb_cfg(const char *k, const char *v)
{
    unsigned n = 0;

    if (rb_kw(k, "RBSLICE")) {              /* AT-DOS je n Takte der Box */
        while (*v >= '0' && *v <= '9')      /* 0 = aus                   */
            n = n * 10 + (unsigned)(*v++ - '0');
        rb_slice = (unsigned char)n;
    } else if (rb_kw(k, "RBRESET"))         /* KBC oder FAULT            */
        rb_fault = rb_up(v[0]) == 'F';
    else if (rb_kw(k, "RBXMS")) {           /* XMS der Box in KB         */
        while (*v >= '0' && *v <= '9')
            n = n * 10 + (unsigned)(*v++ - '0');
        rb_xms_kb = n > 16383 ? 16383 : n;
    } else if (rb_kw(k, "RMSIZE")) {        /* wie OS/2 1.x und main: was */
        while (*v >= '0' && *v <= '9')      /* darueber liegt, behaelt    */
            n = n * 10 + (unsigned)(*v++ - '0');            /* AT-DOS    */
        rb_kb = n < 256 ? 256 : n;
    } else if (rb_kw(k, "PROTECTONLY"))       /* NO: Box beim Start laden  */
        rb_perm = rb_up(v[0]) == 'N';       /* (wie OS/2 1.x)            */
    else
        return 0;
    return 1;
}
