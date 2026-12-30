/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Programmspeicher in Seiten (KTEXT5)
 *
 * Bis 6.5 lag jedes Programmsegment auf Seiten am Stueck, der Deskriptor
 * zeigte ueber den Kernel-Alias direkt auf den physischen Speicher, und
 * ausgelagert wurde je Segment (codeswap.c, wie OS/2 1.x). Auf dem 386
 * geht es wie bei OS/2 2.0: die Segmente der Programme liegen im
 * Programmbereich linear 40000000h-7FFFFFFFh (Seitenverzeichnis 256-511,
 * in allen Adressraeumen gleich - die Boxen uebernehmen die Eintraege ohne
 * U-Bit), jedes in einem Platz zu 64 KB, dahinter einzelne Seiten. Seiten
 * am Stueck braucht es nicht mehr, ausgelagert wird je Seite (Uhr ueber das
 * Zugriffsbit), zurueck holt der Seitenfehler (swap.c swap_pf -> sa_pf).
 * Neue Daten bekommen ihre Seite erst beim ersten Zugriff (PTE_LAZY,
 * genullt). Ein Segment waechst und schrumpft in seinem Platz, ohne
 * Kopieren (SEG_REALLOC).
 *
 * Der Kernel fasst Programmspeicher nur ueber Selektoren an (far_copy,
 * DMA ueber eigene Puffer) - ein Seitenfehler im Kernel holt die Seite wie
 * einer aus dem Programm. Beim Laden fuellt sa_fill Seite fuer Seite ueber
 * SCRATCH2 auf die physische Adresse (die Fenster bleiben so, wie der
 * Kontexttausch sie kennt).
 *
 * Die Segment-Auslagerung von 6.1-6.5 gibt es nur noch auf 5.x (286).
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "mem.h"
#include "bcache.h"
#include "k2.h"
#include "task.h"

#define PTE_P   1UL
#define PTE_W   2UL
#define PTE_U   4UL
#define PTE_A   0x20UL
#define PTE_D   0x40UL                  /* von der CPU beim Schreiben    */
#define SA_PDE  256u                    /* erster Verzeichniseintrag     */
#define SA_NPT  256u                    /* Tabellen (1 GB)               */
#define SA_SLOTS 16384u                 /* Plaetze zu 64 KB              */
#define SA_LP   0x40000UL               /* erste lineare Seite           */

extern pg_t pd_box[NBOX];               /* v86.c                         */
extern int current;
unsigned long __far paging_cr3(void);
void __far kf_klock_enter(void);
void __far kf_klock_leave(void);
pg_t __far kf_mem_get(unsigned n);
int __far swap_run_alloc(unsigned k);   /* swap.c                        */
void __far swap_run_free(unsigned s, unsigned k);
int __far swap_page_io(unsigned s, pg_t pg, int wr);
int __far swap_run_io(unsigned s, pg_t *pg, unsigned n, int wr);
#define SW_RUN 4                        /* swap.c: Seiten je Auftrag (A2) */
#define SA_RA_MIN 3072UL                /* KB RAM, ab denen sa_in vorausliest */
extern unsigned sw_sel;
unsigned long __far kf_mem_avail_kb(void);
extern pg_t kstk_pg[];                 /* kernel.c: Stapelseite je Platz */

/* Zusage: n weitere Seiten erst beim ersten Zugriff - passen sie noch in
   freien Speicher und freie Plaetze der Auslagerungsdatei (abzueglich
   schon zugesagter, auch der DPMI-Seiten der Boxen)? Sonst schlaegt das
   Anlegen fehl statt spaeter der Zugriff (wie die Zusagegrenze von
   Windows) */
static unsigned long sa_dlz;           /* Seiten "beim ersten Zugriff"
                                           in verwerfbaren Plaetzen      */
static int sa_room(unsigned n)
{
    unsigned long tk, uk, av;
    swap_info(&tk, &uk);
    av = (kf_mem_avail_kb() >> 2) + (tk > uk ? (tk - uk) >> 2 : 0);
    return sa_lazy - sa_dlz + lazy_pg + n + 16 <= av;
}

static void sa_tlb(void);
#pragma aux sa_tlb = "mov eax,cr3" "mov cr3,eax" __modify [__ax];

/* n Seiten ab der linearen Seite lp aus dem TLB: ab 486 je Seite INVLPG,
   sonst CR3 neu (6.6). Eine Seite, die nicht da war (P = 0), braucht es
   nicht: solche Eintraege haelt keine x86-CPU im TLB. */
static void sa_inv(unsigned long lp, unsigned n)
{
    if (cpu_486)
        while (n--)
            INVLPG((lp + n) << 12);
    else
        sa_tlb();
}

/* Kernelsegment: Belegung der Plaetze (2 KB), Seitentabellen (256 x 4),
   verwerfbare Plaetze (2 KB, SEG_DISCARD) */
static unsigned sa_sel;
#define SA_BM(s)  (((unsigned char __far *)MK_FP(sa_sel, 0))[(s) >> 3])
#define SA_PT(i)  (((pg_t __far *)MK_FP(sa_sel, 2048))[i])
#define SA_DB(s)  (((unsigned char __far *)MK_FP(sa_sel, 3072))[(s) >> 3])
#define SA_WOFF   (3072U + 2048 + 64)     /* hinter struct sa_vst          */
#define SA_WB(s)  (((unsigned char __far *)MK_FP(sa_sel, SA_WOFF))[(s) >> 3])
                                        /* Platz eines Win32-Fensters     */
#define SA_SIZE   (SA_WOFF + 2048UL)
/* Auslagern auf Vorrat (6.7, sa_idle). Hier statt in DGROUP, die ist voll */
struct sa_vst {
    unsigned long next, lap;            /* fruehestens wieder, Rundenbeginn */
    unsigned      hand, hpg, left;      /* Zeiger: Platz, Seite; Rest der
                                           Runde in Plaetzen             */
    unsigned      cold;                 /* kalte Seiten dieser Runde     */
    unsigned      age;                  /* so viele noch altern lassen   */
    unsigned long out, runs;            /* vorab geschrieben, Auftraege  */
};
#define SV  ((struct sa_vst __far *)MK_FP(sa_sel, 5120))
static unsigned sa_hint, sa_hand;
static unsigned char sa_hpg;
unsigned sa_used;                       /* Plaetze                       */
unsigned long sa_res, sa_lazy, sa_swp, sa_outs, sa_ins, sa_drops;  /* MEM, PROCFS     */

/* Platz in der Auslagerungsdatei behalten (6.6, docs/OPTIMIERUNG.md A1,
   wie Windows 3.1 und OS/2): sa_in gibt den Platz einer zurueckgeholten
   Seite nicht frei, sondern merkt ihn je Rahmen (ps_sel, 2 Byte je
   physischer Seite: Platz + 1). Wird die Seite wieder kalt und hat die
   CPU sie seither nicht beschrieben (Dirty-Bit der PTE aus), steht ihr
   Inhalt noch in der Datei - sa_out schreibt nichts. Beschrieben: sie
   geht in denselben Platz. Behaltene Plaetze zaehlen nicht als belegt
   (swap_info zieht sa_kept ab); braucht jemand einen Platz und findet
   keinen, gibt sa_unkeep alle frei. Rahmen ueber ps_n (viel RAM, dann
   lagert ohnehin kaum etwas aus) bekommen keinen. Der Kernel beschreibt
   Programmseiten nur ueber ihre Selektoren (setzt das Dirty-Bit) - die
   einzige Ausnahme, sa_fill ueber SCRATCH2, gibt den Platz frei. */
static unsigned ps_sel, ps_n;
unsigned sa_kept;                       /* swap.c: swap_info, Engpass    */
unsigned long sa_clean;                 /* sa_out ohne Schreiben         */
unsigned long sa_pre, sa_runs;          /* vorausgelesen, Laeufe (A2)    */
#define PS(f) (((unsigned __far *)MK_FP(ps_sel, 0))[(unsigned)(f)])

/* behaltenen Platz des Rahmens f abholen (0 = keiner), Eintrag leer */
static unsigned ps_take(pg_t f)
{
    unsigned k;
    if (!ps_sel || f >= ps_n || !(k = PS(f)))
        return 0;
    PS(f) = 0;
    sa_kept--;
    return k;
}

/* Rahmen f wird frei bzw. beschrieben: behaltenen Platz freigeben */
static void ps_drop(pg_t f)
{
    unsigned k = ps_take(f);
    if (k)
        swap_run_free(k - 1, 1);
}

/* alle behaltenen Plaetze frei (swap.c, wenn ein Platz fehlt) -> Anzahl */
unsigned __far sa_unkeep(void)
{
    unsigned f, n = 0;
    if (!ps_sel || !sa_kept)
        return 0;
    for (f = 0; f < ps_n && sa_kept; f++)
        if (PS(f)) {
            ps_drop(f);
            n++;
        }
    return n;
}
/* davon in verwerfbaren Plaetzen (Code): zaehlt nicht als Zusage - die
   Seiten lassen sich jederzeit wieder verwerfen. Ohne diese Trennung
   wuchs die Zusage mit jedem verworfenen Codesegment (Excel 5 auf 4 MB:
   6,7 MB "zugesagt", PRINT bekam daneben kein Datensegment mehr) -
   sa_dlz steht vor sa_room */

/* Platz von lp verwerfbar? */
static int sa_isdb(unsigned long lp)
{
    unsigned s = (unsigned)((lp - SA_LP) >> 4);
    return (SA_DB(s) & (1 << (s & 7))) != 0;
}

/* Seite von lp kommt zu den Seiten "beim ersten Zugriff" (d = 1) bzw.
   geht weg (d = -1) */
static void sa_lz(unsigned long lp, int d)
{
    sa_lazy += d;
    if (sa_isdb(lp))
        sa_dlz += d;
}

static unsigned long rd32(unsigned sel, unsigned i)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    return p[0] | ((unsigned long)p[1] << 16);
}

static void wr32(unsigned sel, unsigned i, unsigned long v)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    p[0] = (unsigned)v;
    p[1] = (unsigned)(v >> 16);
}

/* einmal: Kernelsegment, 1:1-Abbildung oberhalb 1 GB (nur bei mehr RAM;
   nach dem Alias braucht sie niemand) aus dem Verzeichnis nehmen */
static int sa_init(void)
{
    unsigned i;
    unsigned long cr3 = paging_cr3();
    if (sa_sel)
        return 0;
    if (!cr3 || !(sa_sel = kseg_alloc(SA_SIZE)))
        return -1;
    zero_seg(sa_sel, (unsigned)(SA_SIZE / 2));
    if (sw_sel) {                       /* nur mit Auslagerungsdatei     */
        pg_t t = mem_top_pg();
        ps_n = t > 32000UL ? 32000u : (unsigned)t;
        if ((ps_sel = kseg_alloc((unsigned long)ps_n * 2)) != 0)
            zero_seg(ps_sel, ps_n);
        else
            ps_n = 0;
    }
    scratch2_map(cr3, 4095);
    for (i = 0; i < SA_NPT; i++)
        wr32(SCRATCH2, SA_PDE + i, 0);
    sa_tlb();
    return 0;
}

/* Tabelle des Kernels fuer einen FAPI-Aufruf beim ersten Bedarf anlegen
   (genullt), Selektor nach *slot -> Selektor, 0 = nichts frei. kseg_alloc
   allein lagert nicht aus: bei vollem Speicher bekam das erste Programm
   mit gemeinsamem Segment keine Tabelle und endete ohne Fenster und ohne
   Meldung (NOTEPAD, 23.12.2026). Kann schlafen: nur aus Aufrufen, und was
   der Aufrufer vorher in statischen Puffern oder Tabellen gefunden hat,
   gilt danach nicht mehr */
unsigned __far kseg_tab(unsigned *slot, unsigned long bytes)
{
    pg_t p;
    unsigned n = PAGES(bytes);
    if (*slot || (*slot = kseg_alloc(bytes)) != 0)
        return *slot;
    kf_klock_enter();
    if ((p = kf_mem_get(n)) != 0) {
        mem_free(p, n);
        if (!*slot)                     /* derweil von einem anderen?    */
            *slot = kseg_alloc(bytes);
    }
    kf_klock_leave();
    return *slot;
}

/* Seitentabelle fuer Tabelle i (physisch), bei Bedarf anlegen */
static pg_t sa_ptab(unsigned i, int make)
{
    pg_t p = SA_PT(i);
    unsigned b;
    if (p || !make)
        return p;
    /* unter dem Alias (MEM_LOW_PG); ist nichts frei, wie jede andere
       Anforderung erst auslagern - mem_alloc allein liess Excel bei
       vollem Speicher zufaellig scheitern ("Nicht genuegend Arbeits-
       speicher": DosAllocSeg fuer ein Menue, wenn gerade die naechste
       4-MB-Tabelle faellig war) */
    if (!(p = kf_mem_get(1)))
        return 0;
    if (SA_PT(i)) {                     /* derweil von einem anderen      */
        mem_free(p, 1);
        return SA_PT(i);
    }
    scratch2_map(PG_LIN(p), 4095);
    zero_seg(SCRATCH2, 2048);
    SA_PT(i) = p;
    scratch2_map(paging_cr3(), 4095);
    wr32(SCRATCH2, SA_PDE + i, PG_LIN(p) | PTE_P | PTE_W | PTE_U);
    for (b = 0; b < NBOX; b++)          /* Boxen: nur fuer den Kernel     */
        if (pd_box[b]) {
            scratch2_map(PG_LIN(pd_box[b]), 4095);
            wr32(SCRATCH2, SA_PDE + i, PG_LIN(p) | PTE_P | PTE_W);
        }
    sa_tlb();
    return p;
}

/* neue Box (v86.c): Eintraege des Programmbereichs ohne U uebernehmen */
void __far sa_box_pd(unsigned sel)
{
    unsigned i;
    if (!sa_sel)
        return;
    for (i = 0; i < SA_NPT; i++)
        wr32(sel, SA_PDE + i, SA_PT(i) ? PG_LIN(SA_PT(i)) | PTE_P | PTE_W : 0);
}

/* Eintrag fuer lineare Seite lp; *pt = Tabelle (0 = keine) */
static unsigned long sa_pte(unsigned long lp, pg_t *pt)
{
    unsigned long r = lp - SA_LP;
    *pt = lp < SA_LP || r >= (unsigned long)SA_NPT << 10 ? 0 : SA_PT((unsigned)(r >> 10));
    if (!*pt)
        return 0;
    scratch2_map(PG_LIN(*pt), 4095);
    return rd32(SCRATCH2, (unsigned)(lp & 0x3FF));
}

/* physische Adresse zu einer linearen im Programmbereich, 0 = die Seite ist
   gerade nicht da (vgagfx.c: Merker eines anderen Programms, ohne einen
   Seitenfehler auszuloesen). Gilt bis zum naechsten Auslagern */
unsigned long __far sa_phys(unsigned long lin)
{
    unsigned short w[8];
    unsigned long e;
    pg_t pt;
    win_save(w);
    e = sa_pte(lin >> 12, &pt);
    win_restore(w);
    return e & PTE_P ? (e & ~0xFFFUL) | (lin & 0xFFF) : 0;
}

static void sa_put(pg_t pt, unsigned long lp, unsigned long e)
{
    scratch2_map(PG_LIN(pt), 4095);
    wr32(SCRATCH2, (unsigned)(lp & 0x3FF), e);
}

int __far sa_is(const struct desc __far *d)
{
    unsigned b = (d->rsv >> 8) & 0xFF;      /* Basis Bits 24-31            */
    return d->access && b >= 0x40 && b < 0x80;
}

/* PROCFS: wie viele der n Seiten ab lp im Speicher (*in) bzw. in der
   Auslagerungsdatei (*out) stehen; der Rest kommt beim ersten Zugriff */
void __far sa_pfs(unsigned long lp, unsigned n, unsigned *in, unsigned *out)
{
    unsigned short w[8];
    unsigned long e;
    pg_t pt;
    *in = *out = 0;
    if (!sa_sel)
        return;
    win_save(w);
    while (n--) {
        e = sa_pte(lp++, &pt);
        if (e & PTE_P)
            ++*in;
        else if (e & PTE_SWP)
            ++*out;
    }
    win_restore(w);
}

/* lineare Seite des Platzes aus einem Deskriptor des Programmbereichs */
unsigned long __far sa_lp(const struct desc __far *d)
{
    return ((unsigned long)d->base_hi | ((unsigned long)(d->rsv & 0xFF00))) << 4 |
           (d->base_lo >> 12);
}

/* Deskriptor auf den Platz lp (roh, ohne Kernel-Alias) */
void __far sa_desc(struct desc __far *d, unsigned long lp, unsigned limit,
                   unsigned char acc, unsigned rsvbits)
{
    unsigned long b = lp << 12;
    d->limit = limit;
    d->base_lo = (unsigned short)b;
    d->base_hi = (unsigned char)(b >> 16);
    d->access = acc;
    d->rsv = (unsigned short)(((b >> 16) & 0xFF00) | rsvbits);
}

static void sa_drop(unsigned long e, unsigned long lp);

/* ---- SWAPPINESS= (6.9, wie vm.swappiness von Linux; auch P:\\SYS\\VM) ----
   Fehlt Speicher, gibt sonst zuerst der Platten-Cache alles bis auf seinen
   Boden ab (kernel.c bc_reclaim), erst dann wird ausgelagert - das ist der
   Wert 0. Mit 1 bis 100 stehen dem Cache so viel Prozent seiner Hoechst-
   groesse (CACHE=) zu: ist er nicht groesser, gehen vor ihm kalte Seiten
   der Programme und Boxen hinaus (sa_soft), und im Leerlauf holt er sich
   seinen Anteil von ihnen zurueck, solange er Fehlgriffe hat (sa_grow).
   Kalt heisst: seit der letzten Runde der Uhr nicht angefasst. Findet sich
   nichts Kaltes, gibt der Cache ab wie bisher - so verdraengt er nie, womit
   gerade gearbeitet wird, und keine Anforderung scheitert daran. */
unsigned char swappiness;
extern unsigned bc_nmax, bc_present, bc_nch;    /* kernel.c: Bloecke (2 je
                                                   Seite); Seiten        */
extern unsigned long bc_miss;
int __far bc_chunk_get(unsigned c);
static unsigned long gr_next, gr_miss;
#define SA_GROW   64u                   /* Seiten je Schritt             */

static struct bce __far *bc_e(unsigned i)
{
    return (struct bce __far *)MK_FP(bc_esel[i >> 12], (i & (BC_PER - 1)) * sizeof(struct bce));
}

static unsigned sa_share(void)          /* Anteil in Seiten (<= 8192)    */
{
    return (bc_nmax >> 1) / 25 * swappiness / 4;
}

/* zu wenig frei fuer n Seiten, und der Cache soll nichts mehr hergeben? */
static int sa_tight(unsigned n)
{
    return swappiness && (mem_free_kb() >> 2) < n && bc_present <= sa_share();
}

static unsigned sa_outr(unsigned n, unsigned rounds);

/* vor einer Anforderung von n Seiten; kann schlafen */
void __far sa_soft(unsigned n)
{
    if (sa_tight(n) && !sa_outr(n + 8, 1))
        swap_outr(n + 8, 1);
}

/* im Leerlauf (sa_idle): der Cache ist unter seinem Anteil und las seit
   dem letzten Mal von der Platte - kalte Seiten hinaus, ihm geben */
static void sa_grow(void)
{
    unsigned c, n = sa_share(), miss = (unsigned)(bc_miss - gr_miss);
    gr_next = get_ticks() + 100;             /* 1 s                  */
    if (bc_present >= n || miss < 8)
        return;
    gr_miss = bc_miss;
    n -= bc_present;
    if (n > SA_GROW)
        n = SA_GROW;
    if ((mem_free_kb() >> 2) < n + 8 && !sa_outr(n, 1))
        swap_outr(n, 1);
    for (c = 0; c < bc_nch && n && (mem_free_kb() >> 2) > 8; c++)
        if (!BCE(c << 1)->pg) {
            if (bc_chunk_get(c))
                break;
            n--;
        }
}

/* eine freie Seite (fuer den Programmbereich: auch ueber 2 GB) */
static pg_t sa_page(void)
{
    pg_t p;
    sa_soft(1);
    p = mem_alloc_hi(1);
    if (!p)
        p = kf_mem_get(1);
    return p;
}

/* Platz mit n Seiten (n <= 16); lazy: erst beim ersten Zugriff ->
   lineare Seite, 0 = nichts frei */
/* Platz s (frei, schon im Bitmap belegt) mit n Seiten anlegen -> lp, 0 */
static unsigned long sa_mk(unsigned s, unsigned n, int lazy)
{
    unsigned i;
    unsigned long lp, e;
    unsigned short w[8];
    pg_t pt, p;

    sa_used++;
    win_save(w);
    if (!sa_ptab(s >> 6, 1)) {
        SA_BM(s) &= (unsigned char)~(1 << (s & 7));
        sa_used--;
        win_restore(w);
        return 0;
    }
    lp = SA_LP + ((unsigned long)s << 4);
    if (lazy) {                         /* Fenster nur einmal (6.9, B31):  */
        unsigned o = (unsigned)(lp & 0x3FF);    /* der Platz liegt in     */
        pt = SA_PT(s >> 6);             /* einer Seitentabelle            */
        scratch2_map(PG_LIN(pt), 4095);
        for (i = 0; i < n; i++, o++) {
            e = rd32(SCRATCH2, o);
            wr32(SCRATCH2, o, PTE_LAZY | PTE_W | PTE_U);
            sa_lazy++;
            if (e) {                    /* Rest eines alten Zugriffs      */
                sa_drop(e, lp + i);
                if (e & PTE_P)          /* sonst zeigt der TLB noch dahin */
                    sa_inv(lp + i, 1);
                scratch2_map(PG_LIN(pt), 4095);
            }
        }
        win_restore(w);
        return lp;
    }
    for (i = 0; i < n; i++) {
        if (!(p = sa_page())) {
            win_restore(w);
            sa_free(lp);
            return 0;
        }
        scratch2_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH2, 2048);
        sa_res++;
        e = sa_pte(lp + i, &pt);        /* Rest eines alten Zugriffs      */
        sa_drop(e, lp + i);
        sa_put(pt, lp + i, PG_LIN(p) | PTE_P | PTE_W | PTE_U);
        if (e & PTE_P)
            sa_inv(lp + i, 1);
    }
    win_restore(w);
    return lp;
}

unsigned long __far sa_new(unsigned n, int lazy)
{
    unsigned s, i, neu;

    if (n > 16 || sa_init() || (lazy && !sa_room(n)))
        return 0;
    /* erst in den 4-MB-Strecken, die schon eine Seitentabelle haben, sonst
       waechst mit jedem Start der GUI eine dazu (4 KB, nie wieder frei) */
    for (neu = 0; neu < 2; neu++)
        for (i = 0; i < SA_SLOTS; i++) {
            s = (sa_hint + i) & (SA_SLOTS - 1);
            if (!neu && !SA_PT(s >> 6))
                i += 63 - (s & 63);     /* Strecke ohne Tabelle          */
            else if (!(s & 7) && SA_BM(s) == 0xFF)
                i += 7;
            else if (!(SA_BM(s) & (1 << (s & 7))))
                goto frei;
        }
    return 0;
frei:
    SA_BM(s) |= (unsigned char)(1 << (s & 7));   /* vor sa_ptab: das kann
                                                   schlafen (auslagern) */
    sa_hint = s + 1;
    return sa_mk(s, n, lazy);
}

/* k Plaetze am Stueck (grosse Bloecke von Win16, GlobalAlloc ueber 64 KB:
   Kacheln im Abstand __AHINCR, linear lueckenlos), alle Seiten beim
   ersten Zugriff; der letzte Platz bekommt nl Seiten. -> lp des ersten */
unsigned long __far sa_new_run(unsigned k, unsigned nl)
{
    unsigned s, i, j;
    unsigned long lp;

    if (!k || nl > 16 || !nl || sa_init() || !sa_room((k - 1) * 16 + nl))
        return 0;
    for (s = 0; s + k <= SA_SLOTS; s++) {
        for (j = 0; j < k && !(SA_BM(s + j) & (1 << ((s + j) & 7))); j++)
            ;
        if (j == k)
            break;
        s += j;                         /* hinter den belegten weiter    */
    }
    if (s + k > SA_SLOTS)
        return 0;
    for (j = 0; j < k; j++)
        SA_BM(s + j) |= (unsigned char)(1 << ((s + j) & 7));
    for (j = 0; j < k; j++)
        if (!sa_mk(s + j, j + 1 < k ? 16 : nl, 1)) {
            for (i = 0; i < j; i++)
                sa_free(SA_LP + ((unsigned long)(s + i) << 4));
            for (i = j + 1; i < k; i++)
                SA_BM(s + i) &= (unsigned char)~(1 << ((s + i) & 7));
            return 0;
        }
    lp = SA_LP + ((unsigned long)s << 4);
    return lp;
}

/* Eintrag e frei machen (Seite, Platz in der Datei, Reservierung) */
static void sa_drop(unsigned long e, unsigned long lp)
{
    if (e & PTE_P) {
        ps_drop((pg_t)(e >> 12));
        mem_free((pg_t)(e >> 12), 1);
        sa_res--;
    } else if (e & PTE_SWP) {
        swap_slot_free(e);
        sa_swp--;
    }
    else if (e & PTE_LAZY)
        sa_lz(lp, -1);
}

/* Seiten ab k des Platzes lp frei (k = 0: alles, Platz frei) */
static void sa_trim(unsigned long lp, unsigned k)
{
    unsigned i, o, inv = 0, s = (unsigned)((lp - SA_LP) >> 4);
    unsigned long e;
    unsigned short w[8];
    pg_t pt;
    if (!sa_sel || lp < SA_LP || s >= SA_SLOTS)
        return;
    /* ein Platz liegt ganz in einer Seitentabelle: Fenster nur einmal
       setzen (sa_drop darf es verstellen); aus dem TLB muessen nur Seiten,
       die da waren - ein Win16-Programm gibt beim Ende Hunderte Plaetze
       frei, die meisten Eintraege sind leer */
    if ((pt = SA_PT(s >> 6)) != 0) {
        win_save(w);
        scratch2_map(PG_LIN(pt), 4095);
        for (i = k, o = (unsigned)(lp & 0x3FF) + k; i < 16; i++, o++) {
            e = rd32(SCRATCH2, o);
            if (!e)
                continue;
            wr32(SCRATCH2, o, 0);
            if (e & PTE_P) {
                if (cpu_486)
                    INVLPG((lp + i) << 12);
                else
                    inv = 1;
            }
            sa_drop(e, lp + i);
            scratch2_map(PG_LIN(pt), 4095);
        }
        if (inv)
            sa_tlb();
        win_restore(w);
    }
    if (!k && (SA_BM(s) & (1 << (s & 7)))) {
        SA_BM(s) &= (unsigned char)~(1 << (s & 7));
        SA_DB(s) &= (unsigned char)~(1 << (s & 7));
        sa_used--;
    }
}

void __far sa_free(unsigned long lp)
{
    sa_trim(lp, 0);
}

/* auf n Seiten bringen (SEG_REALLOC): mehr -> reserviert, weniger -> frei */
int __far sa_resize(unsigned long lp, unsigned n)
{
    unsigned i, k = 0;
    unsigned long e;
    unsigned short w[8];
    pg_t pt;
    if (n > 16)
        n = 16;
    win_save(w);
    for (i = 0; i < n; i++)             /* nur neue brauchen eine Zusage: */
        if (!sa_pte(lp + i, &pt))       /* bei vollem Speicher gab ein    */
            k++;                        /* Verkleinern sonst nichts frei  */
    if (k && !sa_room(k)) {
        win_restore(w);
        return -1;
    }
    for (i = 0; i < n; i++) {
        e = sa_pte(lp + i, &pt);
        if (pt && !e) {
            sa_put(pt, lp + i, PTE_LAZY | PTE_W | PTE_U);
            sa_lz(lp + i, 1);
        }
    }
    win_restore(w);
    sa_trim(lp, n);
    return 0;
}

/* Seite lp sicher da (Fehler: 0). Unter der Kernelsperre. */
static int sa_in(unsigned long lp)
{
    unsigned long e;
    pg_t pt, p;
    unsigned s;

nochmal:
    e = sa_pte(lp, &pt);
    s = (unsigned)((lp - SA_LP) >> 4);
    if (pt && (SA_WB(s) & (1 << (s & 7)))) {    /* Win32-Fenster          */
        if (!e)
            return 0;                   /* nicht belegt                   */
        if ((e & PTE_P) && (e & (PTE_W | PTE_U)) != (PTE_W | PTE_U))
            return 0;                   /* da, aber geschuetzt (sa_wset)  */
    }
    if (!pt || (e & PTE_P))
        return pt && (e & PTE_P);
    if (!(e & (PTE_LAZY | PTE_SWP))) {  /* nie belegt: Zugriff ueber einen
                                           alten Deskriptor im Segment-
                                           register (frei/verkleinert) -
                                           bis 6.5 las er die freigegebenen
                                           Seiten weiter; jetzt eine
                                           genullte */
        sa_put(pt, lp, e = PTE_LAZY | PTE_W | PTE_U);
        sa_lz(lp, 1);
    }
    if (!(p = sa_page()))
        return 0;
    e = sa_pte(lp, &pt);                /* sa_page kann auslagern/schlafen */
    if (e & PTE_P) {
        mem_free(p, 1);
        return 1;
    }
    if (e & PTE_SWP) {
        pg_t f[SW_RUN];
        unsigned m, i;
        s = (unsigned)(e >> 12);
        f[0] = p;
        /* Vorauslesen (A2): folgende Seiten desselben Platzes, die in den
           folgenden Plaetzen der Datei stehen (zusammen ausgelagert), mit
           demselben Auftrag holen - nur mit freiem Speicher, ohne dafuer
           auszulagern. Sie kommen ohne Zugriffsbit: braucht sie keiner,
           nimmt die Uhr sie als Erste wieder (behaltener Platz, also ohne
           Schreiben). Erst ab SA_RA_MIN RAM: die vorausgelesenen Seiten
           nehmen die letzten freien, und der Kernel (kseg_alloc) lagert
           fuer sich nicht aus - mit 2 MB fehlte der GUI sonst beim Start
           der Platz fuer ihre Warteschlange (16.12.2026). */
        for (m = 1; m < SW_RUN && ((lp + m) & 15) &&
                    mem_ram_kb() >= SA_RA_MIN; m++) {
            unsigned long e2 = sa_pte(lp + m, &pt);
            if (!(e2 & PTE_SWP) || (e2 & PTE_P) || (unsigned)(e2 >> 12) != s + m ||
                sa_tight(1) || !(f[m] = mem_alloc_hi(1)))
                break;
        }
        if (swap_run_io(s, f, m, 0)) {
            for (i = 0; i < m; i++)
                mem_free(f[i], 1);
            return 0;
        }
        for (i = m; i-- > 1; ) {        /* Vorausgelesene eintragen      */
            unsigned long e2 = sa_pte(lp + i, &pt);
            if (!(e2 & PTE_SWP) || (e2 & PTE_P) || (unsigned)(e2 >> 12) != s + i) {
                mem_free(f[i], 1);
                continue;
            }
            if (ps_sel && f[i] < ps_n) {
                PS(f[i]) = s + i + 1;
                sa_kept++;
            } else
                swap_run_free(s + i, 1);
            sa_put(pt, lp + i, PG_LIN(f[i]) | PTE_P | (e2 & (PTE_W | PTE_U)));
            sa_swp--;
            sa_ins++;
            sa_res++;
            sa_pre++;
        }
        e = sa_pte(lp, &pt);            /* derweil geaendert?            */
        if (!(e & PTE_SWP) || (unsigned)(e >> 12) != s) {
            mem_free(p, 1);
            if (e & PTE_P)
                return 1;
            goto nochmal;               /* schon wieder draussen         */
        }
        if (ps_sel && p < ps_n) {       /* Platz behalten (A1)           */
            PS(p) = s + 1;
            sa_kept++;
        } else
            swap_run_free(s, 1);
        sa_swp--;
        sa_ins++;
    } else if (e & PTE_LAZY) {
        scratch2_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH2, 2048);
        sa_lz(lp, -1);
    } else {
        mem_free(p, 1);
        return 0;
    }
    sa_put(pt, lp, PG_LIN(p) | PTE_P | PTE_A | (e & (PTE_W | PTE_U)));
    sa_res++;                           /* war nicht da: kein TLB-Eintrag */
    return 1;
}

/* Seitenfehler an a (linear) -> 1 erledigt, 0 nicht zustaendig/Fehler */
int __far sa_pf(unsigned long a)
{
    unsigned short w[8];
    int r;
    if (!sa_sel || a < (SA_LP << 12) || a >= ((SA_LP + ((unsigned long)SA_NPT << 10)) << 12))
        return 0;
    kf_klock_enter();
    win_save(w);
    r = sa_in(a >> 12);
    win_restore(w);
    kf_klock_leave();
    return r;
}

/* n Bytes ab off in Platz lp aus (ssel:soff) fuellen (Laden) */
int __far sa_fill(unsigned long lp, unsigned off, unsigned ssel, unsigned soff, unsigned n)
{
    unsigned short w[8];
    unsigned k;
    unsigned long e;
    pg_t pt;
    int r = 0;
    kf_klock_enter();
    win_save(w);
    while (n) {
        k = 4096 - (off & 4095);
        if (k > n)
            k = n;
        if (!sa_in(lp + (off >> 12))) {
            r = -1;
            break;
        }
        e = sa_pte(lp + (off >> 12), &pt);
        ps_drop((pg_t)(e >> 12));       /* ohne Dirty-Bit beschrieben    */
        scratch2_map(e & ~0xFFFUL, 4095);
        far_copy(SCRATCH2, off & 4095, ssel, soff, k);
        off += k;
        soff += k;
        n -= k;
    }
    win_restore(w);
    kf_klock_leave();
    return r;
}

/* Inhalt der ersten n Seiten verwerfen (SEG_FRESH): Seite bzw. Platz in
   der Datei frei, dafuer eine genullte beim naechsten Zugriff - die Zusage
   bleibt gleich gross, sa_room muss nicht gefragt werden */
void __far sa_fresh(unsigned long lp, unsigned n)
{
    unsigned i, inv = 0;
    unsigned long e;
    unsigned short w[8];
    pg_t pt;
    if (n > 16)
        n = 16;
    win_save(w);
    for (i = 0; i < n; i++) {
        e = sa_pte(lp + i, &pt);
        if (!pt || !(e & (PTE_P | PTE_SWP)))
            continue;
        if (e & PTE_P)
            inv = 1;
        sa_put(pt, lp + i, PTE_LAZY | PTE_W | PTE_U);
        sa_drop(e, lp + i);
        sa_lz(lp + i, 1);
    }
    win_restore(w);
    if (inv)
        sa_inv(lp, n);
}

/* Codesegment im Platz lp verwerfbar (FAPI_SEGCTL SEG_DISCARD) */
void __far sa_discard(unsigned long lp)
{
    unsigned s = (unsigned)((lp - SA_LP) >> 4);
    unsigned i;
    unsigned long e;
    unsigned short w[8];
    pg_t pt;
    if (!sa_sel || lp < SA_LP || s >= SA_SLOTS || sa_isdb(lp))
        return;
    SA_DB(s) |= (unsigned char)(1 << (s & 7));
    if (!(pt = SA_PT(s >> 6)))
        return;
    win_save(w);
    scratch2_map(PG_LIN(pt), 4095);
    for (i = 0; i < 16; i++) {          /* schon "beim ersten Zugriff":  */
        e = rd32(SCRATCH2, (unsigned)(lp & 0x3FF) + i);     /* zaehlen    */
        if ((e & (PTE_P | PTE_SWP | PTE_LAZY)) == PTE_LAZY)
            sa_dlz++;
    }
    win_restore(w);
}

/* Verwerfen wie Windows (DISCARDABLE): statt eine Seite eines verwerf-
   baren Codesegments auszulagern, das ganze Segment frei geben - P = 0,
   Seiten wieder "beim ersten Zugriff"; der naechste Zugriff gibt #NP,
   der Lader des Prozesses (SEG_NPHND, GUI np_load) liest es neu aus der
   EXE. Nur Prozesse mit #NP-Handler, nur Code mit P = 1, und nicht, wenn
   der Selektor oben auf einem Kernelstapel eines Threads liegt (Ruecksprung
   nach Ring 3, gesicherte Segmentregister: dort gaebe es #NP im Ring 0).
   -> frei gewordene Seiten, 0 = nicht verworfen */
extern signed char x_g, x_w;            /* w16proc.c                      */
void __far x_touch(int t, unsigned i);
static unsigned sa_disc(unsigned long lp0)
{
    unsigned i, q, n = 0;
    int p;
    struct desc __far *d = 0;
    unsigned long e;
    pg_t pt;
    for (p = 0; p < NTASK && !d; p++) {
        if (task[p].state == T_FREE || PR(p) != p || !ne_nphnd[p])
            continue;
        for (i = 2; i < LDTN(p); i++) {
            struct desc __far *x = LDT(p, i);
            if (((x->access & 0x98) == 0x98 || (x->access & 0x9A) == 0x90) &&
                !(x->rsv & D_ALIAS) &&
                sa_is(x) && sa_lp(x) == lp0) {
                d = x;
                break;
            }
        }
    }
    if (!d)
        return 0;
    p--;
    for (q = 0; q < NTASK; q++) {               /* Threads des Prozesses */
        unsigned __far *w;
        if (task[q].state == T_FREE || !kstk_pg[q] ||
            (PR(q) != p && !(p == x_g && q == x_w)))
            continue;
        scratch_map(PG_LIN(kstk_pg[q]), 4095);
        w = MK_FP(SCRATCH, 4096 - 512);
        for (n = 0; n < 256; n++)
            if ((w[n] & 0xFFFC) == ((i << 3) | 4))
                return 0;
    }
    d->access &= 0x7F;
    x_touch(p, i);
    n = 0;
    for (q = 0; q < 16; q++) {
        e = sa_pte(lp0 + q, &pt);
        if (!pt)
            break;
        if (!(e & (PTE_P | PTE_SWP)))
            continue;
        if (e & PTE_P)
            n++;
        sa_drop(e, lp0 + q);
        sa_put(pt, lp0 + q, PTE_LAZY | (e & (PTE_W | PTE_U)));
        sa_lz(lp0 + q, 1);
    }
    sa_inv(lp0, 16);
    sa_drops++;
    return n;
}

/* ---- Auslagern auf Vorrat (6.7, Vorbild: Modified Page Writer von NT) ----
   Bis 6.6 schrieb erst sa_out, wenn schon keine Seite mehr frei war - wer
   Speicher brauchte, wartete auf bis zu 17 Seiten. sa_idle schreibt im
   Leerlauf kalte, geaenderte Seiten vorab in ihren Platz der Datei und
   loescht ihr Dirty-Bit; die Seite selbst bleibt da (eine Warteliste wie
   bei NT braucht es so nicht). Sie laeuft dem Zeiger von sa_out voraus:
   der findet die naechsten SA_VMAX Seiten in seiner gewohnten Reihenfolge
   schon geschrieben (ein Versuch, sa_out unveraenderte Seiten vorziehen
   zu lassen, brachte mit der Oberflaeche nichts). Zugriffsbits loescht sie nur, wenn weniger als
   SA_VMAX kalte Seiten da sind - das taete sonst sa_out selbst.
   Nur wenn wenig Speicher verfuegbar ist (sa_want), je Aufruf hoechstens
   ein Auftrag (SW_RUN Seiten). */
#define SA_VMAX   64u                   /* Vorrat in Seiten (256 KB)     */
#define SA_VLOOK  48u                   /* Seiten je Aufruf ansehen      */
#define SA_VTICK  4                     /* Takte zwischen zwei Aufrufen  */
#define SA_VLONG  91                    /* Ruhe, wenn genug bereit liegt */
#define SA_VLAP   36                    /* so lange dauert eine Runde min-
                                           destens: was in dieser Zeit nie-
                                           mand anfasst, gilt als kalt   */
/* 16 freie Plaetze am Stueck ab s (durch 16 teilbar)? */
#define SA_NONE(s) (!((s) & 15) && !*(unsigned __far *)MK_FP(sa_sel, (s) >> 3))

/* billige Vorpruefung fuer den Leerlauf (kernel.c idle_write) */
int __far sa_due(void)
{
    return sa_sel && ps_sel && sa_res &&
           ((long)(get_ticks() - SV->next) >= 0 ||
            (swappiness && (long)(get_ticks() - gr_next) >= 0));
}

/* weniger als 1/8 des Speichers (512 KB bis 4 MB) verfuegbar? */
static int sa_want(void)
{
    unsigned long r = mem_ram_kb() >> 3;
    return kf_mem_avail_kb() < (r < 512 ? 512UL : r > 4096 ? 4096UL : r);
}

/* n Plaetze weiter */
static void sa_vstep(struct sa_vst __far *v, unsigned n)
{
    v->hand = (v->hand + n) & (SA_SLOTS - 1);
    v->hpg = 0;
    v->left = v->left > n ? v->left - n : 0;
}

/* ein Schritt im Leerlauf, unter der Kernelsperre */
void __far sa_idle(void)
{
    struct sa_vst __far *v;
    unsigned short w[8];
    unsigned s, look, m, i, k, step;
    unsigned long lp, e, e2, tk, uk, now;
    pg_t pt, f[SW_RUN];
    int sl, aged = 0;

    if (!sa_due() || current < 0)
        return;
    if (swappiness && (long)(get_ticks() - gr_next) >= 0) {
        sa_grow();
        return;                         /* Vorrat beim naechsten Mal     */
    }
    v = SV;
    if (!sa_want()) {
        v->next = get_ticks() + SA_VLONG;
        v->left = 0;
        return;
    }
    v->next = get_ticks() + SA_VTICK;
    if (swap_excl(1))
        return;
    win_save(w);
    for (look = 0; look < SA_VLOOK; ) {
        if (!v->left) {                 /* neue Runde ab dem Zeiger      */
            now = get_ticks();
            v->age = v->cold < SA_VMAX ? SA_VMAX - v->cold : 0;
            v->next = !v->age ? now + SA_VLONG :
                      now - v->lap < SA_VLAP ? v->lap + SA_VLAP : now + SA_VTICK;
            v->lap = v->next;
            v->cold = 0;
            v->hand = sa_hand;
            v->hpg = sa_hpg;
            v->left = SA_SLOTS;
            break;
        }
        s = v->hand;
        step = SA_NONE(s) ? 16 :
               !(SA_BM(s) & (1 << (s & 7))) || (SA_DB(s) & (1 << (s & 7)));
        if (step) {                     /* frei oder verwerfbar          */
            sa_vstep(v, step);
            continue;
        }
        lp = SA_LP + ((unsigned long)s << 4) + v->hpg;
        if (++v->hpg >= 16)
            sa_vstep(v, 1);
        look++;
        e = sa_pte(lp, &pt);
        if (!pt || !(e & PTE_P))
            continue;
        if (e & PTE_A) {
            if (v->age) {               /* zu wenig kalte: altern        */
                v->age--;
                sa_put(pt, lp, e & ~PTE_A);
                aged = 1;
            }
            continue;
        }
        if ((pg_t)(e >> 12) >= ps_n || v->cold >= SA_VMAX)
            continue;
        k = PS((pg_t)(e >> 12));
        if (k && !(e & PTE_D)) {        /* steht schon in der Datei      */
            v->cold++;
            continue;
        }
        /* Lauf: Folgeseiten, ebenso kalt und geaendert; mit Platz nur,
           wenn auch die Plaetze aufeinander folgen */
        f[0] = (pg_t)(e >> 12);
        for (m = 1; m < SW_RUN && ((lp + m) & 15); m++) {
            e2 = sa_pte(lp + m, &pt);
            f[m] = (pg_t)(e2 >> 12);
            if ((e2 & (PTE_P | PTE_A)) != PTE_P || f[m] >= ps_n)
                break;
            i = PS(f[m]);
            if (k ? (i != k + m || !(e2 & PTE_D)) : i != 0)
                break;
        }
        if (k)
            sl = (int)(k - 1);
        else {
            /* ein Achtel der Datei bleibt fuer echten Bedarf; behaltene
               Plaetze dafuer nicht aufgeben (sa_unkeep) */
            swap_info(&tk, &uk);
            tk >>= 2;
            uk = (uk >> 2) + sa_kept + m;
            if (uk + (tk >> 3) > tk || (sl = swap_run_alloc(m)) < 0) {
                v->next = get_ticks() + SA_VLONG;
                break;
            }
            for (i = 0; i < m; i++) {
                PS(f[i]) = (unsigned)sl + i + 1;
                sa_kept++;
            }
        }
        /* erst Dirty-Bit weg (auch aus dem TLB), dann kopieren und
           schreiben: wer die Seite waehrend des Schreibens aendert, setzt
           es neu, und sie gilt wieder als geaendert */
        for (i = 0; i < m; i++) {
            e2 = sa_pte(lp + i, &pt);
            sa_put(pt, lp + i, e2 & ~PTE_D);
        }
        sa_inv(lp, m);
        if (swap_run_io((unsigned)sl, f, m, 1)) {
            /* Schreibfehler: Platz weg, dann gilt die Seite als nie
               geschrieben. Gehoert der Rahmen inzwischen jemand anderem,
               ist sein Eintrag ein anderer */
            for (i = 0; i < m; i++)
                if (PS(f[i]) == (unsigned)sl + i + 1)
                    ps_drop(f[i]);
            v->next = get_ticks() + SA_VLONG;
            break;
        }
        v->cold += m;
        v->out += m;
        v->runs++;
        if (v->hand == s && (v->hpg += m - 1) >= 16)    /* hinter dem    */
            sa_vstep(v, 1);                             /* Lauf weiter   */
        break;                          /* ein Auftrag je Aufruf         */
    }
    if (aged)
        sa_tlb();
    win_restore(w);
    swap_excl(0);
}

/* fuer P:\MEMINFO */
void __far sa_vinfo(unsigned long *out, unsigned long *runs)
{
    *out = sa_sel ? SV->out : 0;
    *runs = sa_sel ? SV->runs : 0;
}

/* n Seiten des Programmbereichs auslagern (Uhr ueber das Zugriffsbit);
   -> ausgelagert. rounds = 1: nur, was seit der letzten Runde kalt blieb */
static unsigned sa_outr(unsigned n, unsigned rounds)
{
    unsigned done = 0, s;
    unsigned long lp, e, look;
    unsigned short w[8];
    pg_t pt;
    int sl;
    unsigned k, m, i;
    unsigned long ev[SW_RUN];
    pg_t f[SW_RUN];

    if (!sa_sel || !sw_sel || current < 0 || !sa_res)
        return 0;
    kf_klock_enter();
    /* Riegel vor dem ersten geaenderten Eintrag: wartete erst swap_run_io
       darauf, bekam ihn mitunter zuerst, wer die Seite braucht - und las
       ihren Platz, bevor er geschrieben war (#GP im naechsten Programm) */
    if (swap_excl(1)) {
        kf_klock_leave();
        return 0;
    }
    win_save(w);
    for (look = 0; look < rounds * (16UL * SA_SLOTS) && done < n; look++) {
        s = sa_hand;
        if (!(SA_BM(s) & (1 << (s & 7)))) {         /* freier Platz: weiter */
            sa_hand = (s + 1) & (SA_SLOTS - 1);
            sa_hpg = 0;
            look += 15;
            continue;
        }
        lp = SA_LP + ((unsigned long)s << 4) + sa_hpg;
        if (++sa_hpg >= 16) {
            sa_hpg = 0;
            sa_hand = (s + 1) & (SA_SLOTS - 1);
        }
        e = sa_pte(lp, &pt);
        if (!pt || !(e & PTE_P))
            continue;
        if (e & PTE_A) {                            /* zweite Chance        */
            sa_put(pt, lp, e & ~PTE_A);
            continue;
        }
        if ((SA_DB(s) & (1 << (s & 7))) &&
            (k = sa_disc(lp - (lp & 15))) != 0) {   /* Code: verwerfen  */
            done += k;
            continue;
        }
        if ((k = ps_take((pg_t)(e >> 12))) != 0) {  /* Platz behalten (A1) */
            sl = (int)(k - 1);
            if (!(e & PTE_D)) {                     /* unveraendert: steht
                                                       noch in der Datei  */
                sa_put(pt, lp, ((unsigned long)sl << 12) | PTE_SWP | (e & (PTE_W | PTE_U)));
                sa_inv(lp, 1);
                mem_free((pg_t)(e >> 12), 1);
                sa_res--;
                sa_swp++;
                sa_outs++;
                sa_clean++;
                done++;
                continue;
            }
            m = 1;                                  /* beschrieben: in
                                                       denselben Platz    */
        } else {
            /* Lauf (A2): folgende Seiten desselben Platzes, die die Uhr
               gleich danach auch naehme (da, Zugriffsbit aus, ohne
               behaltenen Platz), in Plaetze dahinter - ein Auftrag, und
               beim Zurueckholen liest sa_in sie zusammen */
            ev[0] = e;
            for (m = 1; m < SW_RUN && ((lp + m) & 15); m++) {
                unsigned long e2 = sa_pte(lp + m, &pt);
                if ((e2 & (PTE_P | PTE_A)) != PTE_P ||
                    (ps_sel && (pg_t)(e2 >> 12) < ps_n && PS((pg_t)(e2 >> 12))))
                    break;
                ev[m] = e2;
            }
            while ((sl = swap_run_alloc(m)) < 0 && m > 1)
                m = m > 2 ? 2 : 1;
        }
        if (sl < 0)
            break;                                  /* Datei voll           */
        ev[0] = e;
        for (i = 0; i < m; i++) {
            f[i] = (pg_t)(ev[i] >> 12);
            sa_pte(lp + i, &pt);
            sa_put(pt, lp + i, ((unsigned long)(sl + i) << 12) | PTE_SWP | (ev[i] & (PTE_W | PTE_U)));
        }
        sa_inv(lp, m);                              /* erst weg, dann
                                                       schreiben: wer sie
                                                       derweil braucht,
                                                       wartet am Riegel   */
        if (swap_run_io((unsigned)sl, f, m, 1)) {
            for (i = 0; i < m; i++) {
                unsigned long e2 = sa_pte(lp + i, &pt);
                if ((e2 & PTE_SWP) && (unsigned)(e2 >> 12) == (unsigned)sl + i) {
                    sa_put(pt, lp + i, ev[i]);      /* bleibt da (war
                                                       nicht da: kein TLB) */
                    swap_run_free((unsigned)sl + i, 1);
                } else {                            /* derweil freigegeben,
                                                       samt Platz (sa_drop) */
                    mem_free(f[i], 1);
                    sa_res--;
                    sa_swp++;
                }
            }
            break;
        }
        for (i = 0; i < m; i++)
            mem_free(f[i], 1);
        sa_res -= m;
        sa_swp += m;
        sa_outs += m;
        done += m;
        if (m > 1)
            sa_runs++;
    }
    if (ps_sel)                                     /* Vorrat angebrochen   */
        SV->next = get_ticks() + SA_VTICK;
    win_restore(w);
    swap_excl(0);
    kf_klock_leave();
    return done;
}
unsigned __far sa_out(unsigned n) { return sa_outr(n, 2); }

/* ---- Fenster fuer Win32-Programme (Win32s, Probe W0) ---------------------
   k Plaetze am Stueck, nur vorgemerkt: keine Seite, keine Zusage, keine
   Seitentabelle. sa_wmem belegt einzelne Seiten (beim ersten Zugriff
   genullt), ein Zugriff auf alles andere ist eine Ausnahme. */
unsigned long __far sa_wnew(unsigned k)
{
    unsigned s, j;
    if (!k || k > SA_SLOTS || sa_init())
        return 0;
    for (s = 0; s <= SA_SLOTS - k; s++) {
        for (j = 0; j < k && !(SA_BM(s + j) & (1 << ((s + j) & 7))); j++)
            ;
        if (j == k)
            break;
        s += j;
    }
    if (s > SA_SLOTS - k)
        return 0;
    for (j = 0; j < k; j++) {
        /* Reste alter Zugriffe auf freie Plaetze weg (sonst wie sa_mk) */
        sa_trim(SA_LP + ((unsigned long)(s + j) << 4), 0);
        SA_BM(s + j) |= (unsigned char)(1 << ((s + j) & 7));
        SA_WB(s + j) |= (unsigned char)(1 << ((s + j) & 7));
    }
    sa_used += k;
    return SA_LP + ((unsigned long)s << 4);
}

/* n Seiten ab lp belegen (schon belegte bleiben) -> neue, 0xFFFF = kein
   Speicher */
unsigned __far sa_wmem(unsigned long lp, unsigned n)
{
    unsigned i, r = 0;
    unsigned short w[8];
    pg_t pt;
    if (!sa_room(n))
        return 0xFFFF;
    win_save(w);
    for (i = (unsigned)((lp - SA_LP) >> 10); i <= (unsigned)((lp + n - 1 - SA_LP) >> 10); i++)
        if (!sa_ptab(i, 1)) {           /* erst alle Tabellen: danach
                                           scheitert nichts mehr          */
            win_restore(w);
            return 0xFFFF;
        }
    for (i = 0; i < n; i++, lp++) {
        if (!sa_pte(lp, &pt)) {
            sa_put(pt, lp, PTE_LAZY | PTE_W | PTE_U);
            sa_lz(lp, 1);
            r++;
        }
    }
    win_restore(w);
    return r;
}

/* n Seiten ab lp: op = W32M_FREE frei -> so viele waren belegt; W32M_RW/
   RO/NONE Zugriff der belegten; W32M_TEST -> 0, wenn alle beschreibbar.
   Der Schutz gilt fuer Ring 3 und bleibt beim Auslagern erhalten */
unsigned __far sa_wset(unsigned long lp, unsigned n, unsigned op)
{
    unsigned r = 0;
    unsigned long e, neu;
    unsigned short w[8];
    pg_t pt;
    win_save(w);
    for (; n--; lp++) {
        e = sa_pte(lp, &pt);
        if (!e) {
            r += op == W32M_TEST;
            continue;
        }
        if (op == W32M_TEST) {
            r += (e & (PTE_W | PTE_U)) != (PTE_W | PTE_U);
            continue;
        }
        neu = op == W32M_FREE ? 0 : (e & ~(PTE_W | PTE_U)) |
              (op == W32M_RW ? PTE_W | PTE_U : op == W32M_RO ? PTE_U : 0);
        if (neu == e)
            continue;
        sa_put(pt, lp, neu);
        if (e & PTE_P)
            sa_inv(lp, 1);
        if (!neu) {
            sa_drop(e, lp);
            r++;
        }
    }
    win_restore(w);
    return r;
}

/* Seite lp da und fuer Ring 3 beschreibbar? (Takt: kein Seitenfehler) */
int __far sa_wlive(unsigned long lp)
{
    unsigned short w[8];
    unsigned long e;
    pg_t pt;
    win_save(w);
    e = sa_pte(lp, &pt);
    win_restore(w);
    return (e & (PTE_P | PTE_W | PTE_U)) == (PTE_P | PTE_W | PTE_U);
}

/* Fenster von k Plaetzen frei -> so viele Seiten waren belegt */
unsigned __far sa_wfree(unsigned long lp, unsigned k)
{
    unsigned i, s, r = 0;
    unsigned short w[8];
    pg_t pt;
    for (; k--; lp += 16) {
        s = (unsigned)((lp - SA_LP) >> 4);
        win_save(w);
        for (i = 0; i < 16; i++)
            if (sa_pte(lp + i, &pt))
                r++;
        win_restore(w);
        sa_free(lp);
        SA_WB(s) &= (unsigned char)~(1 << (s & 7));
    }
    return r;
}

/* seg_free: ist d das Fenster eines Win32-Programms (SEG_W32WIN), es samt
   Seiten freigeben -> 1 */
int __far sa_wend(struct desc __far *d)
{
    extern unsigned alloc_units;
    if (!D_W32(d) || !sa_is(d))
        return 0;
    alloc_units -= sa_wfree(sa_lp(d), ((d->limit | ((d->rsv & 15UL) << 16)) + 1) >> 4);
    d->access = 0;
    d->rsv = 0;
    return 1;
}
