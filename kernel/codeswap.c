/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.1 - Auslagerung Teil 2, Schritt 1: Codesegmente verwerfen
 * (KTEXT2), wie OS/2 1.x "discardable" Segmente.
 *
 * Der Code eines FX-Programms (Version 2: eigenes Codesegment, LDT-Eintrag
 * 0, unter Instanzen geteilt) steht unveraendert in seiner EXE. Wird der
 * Speicher knapp (mem_get, nach Cache und geparkten Boxen), gibt
 * code_drop den Code eines Programms frei, das gerade nicht laeuft und
 * dessen Codesegment seit der letzten Runde nicht benutzt wurde (Accessed-
 * Bit im Deskriptor, Uhr-Verfahren). Der Deskriptor wird "nicht
 * vorhanden"; laedt die CPU den Selektor wieder (meist beim IRET/RETF
 * zurueck ins Programm: Takt, FAPI-Ruecksprung, oder beim Taskwechsel),
 * kommt #NP (Vektor 11, Fehlercode = Selektor) - code_np laedt den Code
 * aus der EXE neu (keine Schreibzugriffe) und der Befehl laeuft noch
 * einmal. Beim Laden gemerkte Pruefsumme schuetzt vor einer inzwischen
 * ueberschriebenen EXE: passt sie nicht, endet das Programm mit Meldung.
 * Pfade fuer das Nachladen in einem Kernelsegment (cs_sel), angelegt beim
 * ersten Programm. Code von Wechselmedien (Diskette, CD, ZIP, Loop) wird
 * nie verworfen - das Medium kann inzwischen ein anderes sein (SETUP
 * wechselt die Disketten).
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "../include/fx.h"
#include "k2.h"
#include "task.h"

void __far kf_klock_enter(void);            /* kernel.c                   */
void __far kf_klock_leave(void);
void __far kf_vio_kputs(int s, const char *str);
void __far kf_abort_current(void);          /* Programm beenden (kernel.c) */
void __far kf_seg_acct(int img, int pages); /* MEM-Zaehler                 */
int __far swap_run_alloc(unsigned k);       /* swap.c                      */
void __far swap_run_free(unsigned s, unsigned k);
int __far swap_page_io(unsigned s, pg_t pg, int wr);
static int seg_np(int t, unsigned idx, unsigned frm);
extern int current;
extern unsigned np_frm;                 /* start.asm kx_call: Rahmen     */
/* laufender Prozess (Threads: der erste, 6.5 Stufe 6) */
#define CURP    (current < 0 ? -1 : (int)PR(current))
/* Kein Platz zum Zurueckholen: oft haelt ein anderer Prozess den Speicher
   und steht gerade mitten in einer Operation (Plattenwarten) - dann darf
   von ihm nichts weg (kf_in_op). Statt das Programm sofort abzubrechen
   einen Takt schlafen (ohne Sperren) und es erneut versuchen, hoechstens
   NP_WAIT Takte (Office-Setup mit 4 MB: der Speicher-Thread von REGSRV
   wachte auf, waehrend die GUI eine Datei schrieb, 06.12.2026) */
#define NP_WAIT 3000u                   /* 30 s                          */
unsigned __far kf_ufs_block(unsigned long id, unsigned t);  /* kernel.c */
static int np_nap(unsigned *n)
{
    if (current < 0 || ++*n > NP_WAIT)
        return 0;
    k2_irq_off();
    kf_ufs_block(0x534E0000UL, 1);      /* "SN", ein Takt                */
    return 1;
}

#define CS_ENT  (IFS_PATHLEN + 3)       /* Laufwerk, Pruefsumme, Pfad      */
static unsigned cs_sel;                 /* 1 = code_note lief einmal     */
#define CSE(t)  ((unsigned char __far *)MK_FP(TD_SEL(PR(t)), TD_CS))   /* Taskbereich */
typedef char cs_chk[CS_ENT <= TD_NE - TD_CS ? 1 : -1];

/* Summe der Worte (Code ist ein Vielfaches von 16 Byte) */
unsigned __far code_sum(unsigned sel, unsigned n)
{
    const unsigned __far *p = MK_FP(sel, 0);
    unsigned s = 0;
    for (n >>= 1; n; n--)
        s += *p++;
    return s;
}

/* beim Laden: Laufwerk, Pfad und Pruefsumme des Codes von Task t */
void __far code_note(int t, int drive, const char *path, unsigned sum)
{
    unsigned char __far *e;
    unsigned i;
    cs_sel = 1;                         /* es gibt Pfade (Merker)        */
    e = CSE(t);
    e[0] = (unsigned char)drive;
    e[1] = (unsigned char)sum;
    e[2] = (unsigned char)(sum >> 8);
    for (i = 0; i < IFS_PATHLEN - 1 && path[i]; i++)
        e[3 + i] = path[i];
    e[3 + i] = 0;
}

static int removable(unsigned d)        /* Laufwerk auf Wechselmedium? */
{
    int b;
    if (d >= NDRIVE)
        return 1;
    b = vol[d].blk;
    return b < 0 || b >= nblk || blk[b].drv < 0 || blk[b].rem || blk[b].bsize == 2048;
}

static int sharer(int k, int t)         /* teilt k den Code von t?       */
{
    return task[k].state != T_FREE && (task[k].code_unit ? task[k].code_unit == task[t].code_unit
                                                         : 0);
}

/* einen Code verwerfen -> 1 */
int __far code_drop(void)
{
    int t, k, pass, busy;
    pg_t u;

    if (!cs_sel)
        return 0;
    for (pass = 0; pass < 2; pass++)
        for (t = 0; t < NTASK; t++) {
            if (task[t].state == T_FREE || !task[t].code_unit || task[t].v86 ||
                CSE(t)[3] == 0 || removable(CSE(t)[0]))
                continue;
            busy = 0;
            for (k = 0; k < NTASK; k++)
                if (sharer(k, t) && (k == CURP || CSE(k)[3] == 0 ||
                                     (LDT(k, 0)->access & 1)))
                    busy = 1;
            if (busy) {                 /* zweite Chance: A-Bits weg     */
                for (k = 0; k < NTASK; k++)
                    if (sharer(k, t) && k != CURP)
                        LDT(k, 0)->access &= (unsigned char)~1;
                continue;
            }
            u = task[t].code_unit;
            for (k = 0; k < NTASK; k++)
                if (k != t && sharer(k, t)) {
                    task[k].code_unit = 0;
                    task[k].code_gone = 1;
                    LDT(k, 0)->access &= (unsigned char)~0x80;
                }
            task[t].code_unit = 0;
            task[t].code_gone = 1;
            LDT(t, 0)->access &= (unsigned char)~0x80;
            mem_free(u, task[t].code_cnt);
            image_units -= task[t].code_cnt;
            return 1;
        }
    return 0;
}

static void desc_base_set(struct desc __far *d, unsigned long b)
{
    if (k_alias)
        b += 0x80000000UL;
    d->base_lo = (unsigned short)b;
    d->base_hi = (unsigned char)(b >> 16);
    d->rsv = (unsigned short)((d->rsv & 0x00FF) | ((unsigned)(b >> 24) << 8));
    d->access |= 0x80;
}

/* Code von t aus der EXE neu laden; 0 = ok */
static int code_load(int t)
{
    struct ifs_file f;                  /* Stapel: DGROUP ist voll       */
    struct fx_header h;
    char p[IFS_PATHLEN];
    unsigned char __far *e = CSE(t);
    unsigned i, n = task[t].code_cnt, fx, sum, op = 0;
    unsigned short w[8];
    pg_t u;
    int k, r = -1;

    for (k = 0; k < NTASK; k++)         /* anderer Task hat ihn schon    */
        if (k != t && task[k].state != T_FREE && task[k].code_unit &&
            TCKEY(k) == TCKEY(t) && TCFSIZE(k) == TCFSIZE(t)) {
            u = task[k].code_unit;
            goto share;
        }
    for (i = 0; i < IFS_PATHLEN - 1 && e[3 + i]; i++)
        p[i] = (char)e[3 + i];
    p[i] = 0;
    while (!(u = mem_alloc(n)) && (seg_compact(n, 0) || code_drop() ||
                                    seg_out(n) || swap_out(n + 16)))
        ;
    if (!u)
        return -1;
    win_save(w);
    if (ifs_open(e[0], p, &f) || (op = 1, f.size != TCFSIZE(t)) ||
        ifs_read(&f, 0x3C, KDATA, (unsigned)&fx, 2) != 2 ||
        ifs_read(&f, fx, KDATA, (unsigned)&h, sizeof(h)) != (int)sizeof(h))
        goto out;
    scratch_map(PG_LIN(u), n * MEM_PAGE - 1);
    if (h.code_size == 0 || PAGES(h.code_size) != n ||
        ifs_read(&f, h.image_off, SCRATCH, 0, h.code_size) != (int)h.code_size)
        goto out;
    sum = code_sum(SCRATCH, h.code_size);
    if (sum != (e[1] | ((unsigned)e[2] << 8)))
        goto out;
    r = 0;
out:
    if (op)
        ifs_close(&f);
    win_restore(w);
    if (r) {
        mem_free(u, n);
        return r;
    }
    image_units += n;
share:
    for (k = 0; k < NTASK; k++)
        if (task[k].state != T_FREE && task[k].code_gone &&
            TCKEY(k) == TCKEY(t) && TCFSIZE(k) == TCFSIZE(t)) {
            task[k].code_unit = u;
            task[k].code_gone = 0;
            desc_base_set(LDT(k, 0), PG_LIN(u));
        }
    return 0;
}

/* #NP (Vektor 11) mit Fehlercode err: verworfener Code des laufenden
   Tasks? -> 1 nachgeladen (Befehl wiederholen), 0 nicht zustaendig */
int __far code_np(unsigned err)
{
    int t = CURP, r;
    unsigned f = np_frm, w = 0;                /* nur fuer diesen Fehler gueltig */
    np_frm = 0;
    if (t >= 0 && (err & 4) && (err & 0xFFF8) && seg_np(t, err >> 3, f))
        return 1;                       /* ausgelagertes Datensegment    */
    if (t < 0 || !task[t].code_gone || (err & 0xFFFC) != 4 || !cs_sel)
        return 0;
    for (;;) {
        kf_klock_enter();
        r = task[t].code_gone ? code_load(t) : 0;   /* vielleicht schon da */
        kf_klock_leave();
        if (!r || !np_nap(&w))
            break;
    }
    if (r) {
        kf_vio_kputs(task[t].session, "\n\xFE Programmcode nicht nachladbar "
                                      "(EXE ge\x84ndert oder fehlt, kein Speicher)\n");
        kf_abort_current();             /* nur das Programm, kehrt nicht zurueck */
    }
    return 1;
}

/* ---- Schritt 2: Datensegmente verschieben (wie MEMMAN=MOVE) -------------
   mem_get findet keine n Seiten am Stueck, obwohl genug frei ist (Segmente
   brauchen ihren Speicher am Stueck). Gesucht wird ein Fenster aus n
   Seiten, in dem jede Seite frei ist oder zu einem verschiebbaren
   Datensegment gehoert; diese Segmente ziehen woandershin um, nur die
   Basis im Deskriptor aendert sich (der Kernel fasst Programmsegmente
   ueber Selektoren an, beim naechsten Laden des Selektors gilt die neue
   Basis). Verschiebbar: LDT-Eintrag 1 (Daten, Stapel) und DosAllocSeg-
   Segmente von FX-Programmen, nicht Aliase (VioGetBuf), nicht DOS-Boxen,
   nicht Tasks mitten in einer Operation (sie koennten eine lineare
   Adresse halten, waehrend sie schlafen), den laufenden Task nur, wenn
   der Aufrufer es erlaubt (DosAllocSeg - der Kernel haelt dabei keinen
   Zeiger in seine Segmente). Code wird verworfen statt verschoben. */
int __far kf_in_op(int t);                  /* kernel.c                   */
#define SC_TOP  32768UL                 /* gesucht wird in den ersten 128 MB */

static unsigned long seg_base(struct desc __far *d)
{
    unsigned long b = d->base_lo | ((unsigned long)d->base_hi << 16) |
                      ((unsigned long)(d->rsv >> 8) << 24);
    return k_alias ? b - 0x80000000UL : b;
}

static int seg_movable(int t, unsigned i, int cur)
{
    struct desc __far *d = LDT(t, i);
    if (!(d->access & 0x80) || !(d->access & 0x10) || (d->rsv & D_ALIAS) ||
        NE_SH(i))
        return 0;                       /* nicht da, kein Code/Daten,
                                           Alias, DLL in allen LDTs;
                                           Code (Win16) zieht mit um: CS
                                           wird bei jedem Ruecksprung neu
                                           geladen                       */
    if (t == CURP)                      /* andere Threads: s. kf_in_op */
        return cur && !kf_in_op(t);
    return !kf_in_op(t);
}

/* Seiten eines Datensegments (Eintrag 1: das ganze Abbild, img_cnt) */
static unsigned seg_pages(int t, unsigned i)
{
    if (i == 1 && task[t].img_unit)
        return task[t].img_cnt;
    return PAGES((unsigned long)LDT(t, i)->limit + 1);
}

static int task_ok(int t)
{
    return task[t].state != T_FREE && !task[t].v86 && !ISTHR(t);  /* Threads: beim Prozess */
}

unsigned __far seg_compact(unsigned n, int cur)
{
    unsigned short w[8];
    unsigned char __far *bm;
    pg_t top, p, q, first, np, oldp[16], newp;
    unsigned oldn[16], nm = 0, i, k, t, best = 0, took = 0;
    unsigned long b;
    int r = 0;

    top = mem_top_pg();
    if (top > MEM_LOW_PG)
        top = MEM_LOW_PG;
    if (top > SC_TOP)
        top = SC_TOP;
    if (n > 16 || (first = mem_alloc(1)) == 0)
        return 0;
    win_save(w);
    scratch2_map(PG_LIN(first), MEM_PAGE - 1);
    bm = MK_FP(SCRATCH2, 0);
    for (i = 0; i < MEM_PAGE / 2; i++)
        ((unsigned __far *)bm)[i] = 0;
    /* Bitmap: Seite gehoert einem verschiebbaren Segment */
    for (t = 0; t < NTASK; t++) {
        if (!task_ok(t))
            continue;
        for (i = 1; i < LDTN(t); i++) {
            if (!seg_movable(t, i, cur))
                continue;
            b = seg_base(LDT(t, i)) >> 12;
            k = seg_pages(t, i);
            if ((i == 1 && !task[t].code_unit && LDT(t, 0)->access & 0x80) || k >= n)
                continue;               /* Version 1: Code im selben Block;
                                           ein Segment so gross wie die
                                           Anforderung zu verschieben,
                                           bringt nichts               */
            for (; k && b < top; k--, b++)
                bm[(unsigned)(b >> 3)] |= (unsigned char)(1 << ((unsigned)b & 7));
        }
    }
    /* erstes Fenster, in dem alles frei oder verschiebbar ist */
    for (p = 1; p + n <= top; p++) {
        for (q = p, k = 0; q < p + n; q++) {
            if (!mem_used(q))
                continue;
            if (!(bm[(unsigned)(q >> 3)] & (1 << ((unsigned)q & 7))))
                break;
            k++;
        }
        if (q == p + n && k) {
            best = 1;
            break;
        }
        if (q < p + n)
            p = q;                      /* hinter die feste Seite        */
    }
    mem_free(first, 1);
    if (!best)
        goto out;
    /* freie Seiten des Fensters festhalten, damit kein Umzug dort landet */
    for (q = p; q < p + n; q++)
        if (!mem_used(q)) {
            mem_take(q);
            took |= 1u << (unsigned)(q - p);
        }
    for (t = 0; t < NTASK && r >= 0; t++) {
        if (!task_ok(t))
            continue;
        for (i = 1; i < LDTN(t); i++) {
            struct desc __far *d = LDT(t, i);
            if (!seg_movable(t, i, cur))
                continue;
            if (i == 1 && !task[t].code_unit && LDT(t, 0)->access & 0x80)
                continue;
            b = seg_base(d) >> 12;
            k = seg_pages(t, i);
            if (k >= n || b + k <= p || b >= p + n)
                continue;               /* nicht im Fenster              */
            if (nm == 16 || (newp = mem_alloc(k)) == 0) {
                r = -1;
                break;
            }
            scratch_map(PG_LIN(b), k * MEM_PAGE - 1);
            scratch2_map(PG_LIN(newp), k * MEM_PAGE - 1);
            for (np = 0; np < k; np++)  /* seitenweise (k bis 16)        */
                far_copy(SCRATCH2, (unsigned)np * MEM_PAGE, SCRATCH, (unsigned)np * MEM_PAGE, MEM_PAGE);
            desc_base_set(d, PG_LIN(newp));
            if (i == 1 && task[t].img_unit == b)
                task[t].img_unit = newp;
            oldp[nm] = b;
            oldn[nm++] = k;
        }
    }
    for (q = p; q < p + n; q++)         /* festgehaltene Seiten frei     */
        if (took & (1u << (unsigned)(q - p)))
            mem_free(q, 1);
    for (i = 0; i < nm; i++)
        mem_free(oldp[i], oldn[i]);
    /* Erfolg nur, wenn das Fenster jetzt ganz frei ist - sonst koennte
       mem_get Segmente endlos hin und her schieben */
    for (q = p; q < p + n && !mem_used(q); q++)
        ;
    r = q == p + n;
out:
    win_restore(w);
    return (unsigned)r;
}

/* ---- Schritt 3: Datensegmente auslagern (wie OS/2 1.x MEMMAN=SWAP) -----
   Ein ausgelagertes Datensegment hat im Deskriptor P = 0, Typ und Grenze
   bleiben; base_lo = erster Platz in SWAPPER.DAT (k Plaetze am Stueck),
   base_hi = SW_MARK. Laedt jemand den Selektor (das Programm selbst,
   oder der Kernel beim Ruecksprung ins Programm bzw. beim Zugriff auf
   seine Puffer), kommt #NP (Vektor 11, DS/ES) bzw. #SS (12, Stapel) mit
   dem Selektor als Fehlercode; seg_np holt das Segment zurueck und der
   Befehl laeuft noch einmal. Hinaus geht nur, was ein anderer, gerade
   nicht in einer Operation steckender FX-Task hat und seit der letzten
   Runde nicht benutzt wurde (Accessed-Bit, Uhr wie bei code_drop). */
#define SW_MARK 0xA5

int __far seg_swapped(struct desc __far *d)
{
    return d->access && !(d->access & 0x80) && (d->access & 0x10) &&
           d->base_hi == SW_MARK;
}

static unsigned char so_t;              /* Uhr: Task, Eintrag            */
static unsigned so_i = 1;
/* Zurueckholen (seg_np) aus Ring 3: Segmente des eigenen Prozesses duerfen
   mit raus, ausser dem geholten und denen in seinen Segmentregistern
   (ein Zugriff darauf gaebe sofort wieder #NP). Ohne das scheiterte die
   GUI mit 4 MB: fast allein, ihr ausgelagertes Segment fand keinen Platz
   (Office-Setup, 06.12.2026). Neue Anforderungen (mem_get) nehmen den
   eigenen Prozess weiter nicht - sonst liefe die Datei voll und nichts
   liesse sich mehr zurueckholen. */
unsigned seg_pin;                       /* neload.c: bleibt beim Auslagern */
static int so_self = -1;                /* Prozess, -1 = keiner          */
static unsigned so_keep[7];             /* LDT-Eintraege, die bleiben    */

static int so_kept(unsigned i)
{
    unsigned j;
    for (j = 0; j < 7; j++)
        if (so_keep[j] == i)
            return 1;
    return 0;
}

static unsigned seg_out_i(unsigned n)
{
    unsigned long look, lim = 2UL * NTASK;
    unsigned i, k, j, bl, bh, rv;
    struct desc __far *d;
    pg_t b;
    int t, sl;

    (void)n;
    for (i = NLDT_MAX; i > 1; i >>= 1)      /* 2^n, ohne __U4M        */
        lim <<= 1;
    for (look = 0; look < lim; look++) {
        t = so_t;
        i = so_i;
        if (++so_i >= NLDT_MAX || so_i >= LDTN(t)) {
            so_i = 1;
            so_t = (unsigned char)((so_t + 1) % NTASK);
        }
        if (!task_ok(t) || i >= LDTN(t) || NE_SH(i))
            continue;                   /* NE_SH: in allen LDTs gleich   */
        d = LDT(t, i);
        if (!(d->access & 0x80) || !(d->access & 0x10) || (d->rsv & D_ALIAS))
            continue;                   /* nicht da, kein Code/Daten     */
        if (d->access & 8) {            /* Code (Win16-Segmente): der
                                           Kernel haelt nie Zeiger hinein,
                                           auch der laufende Prozess darf
                                           ihn abgeben - wie Windows seinen
                                           DISCARDABLE-Code; ein Sprung
                                           hinein gibt #NP, seg_np holt ihn */
            if (t == CURP ? so_self == t && so_kept(i) : kf_in_op(t))
                continue;
        } else if (kf_in_op(t) || (t == CURP && (t != so_self || so_kept(i))))
            continue;
        if (i == 1 && !task[t].code_unit)
            continue;                   /* Version 1: Code im selben Block */
        if (d->access & 1) {            /* benutzt: zweite Chance        */
            d->access &= (unsigned char)~1;
            continue;
        }
        b = seg_base(d) >> 12;
        k = seg_pages(t, i);
        if ((sl = swap_run_alloc(k)) < 0)
            continue;                  /* kein Lauf frei: kleinere versuchen
                                           (vorher Abbruch beim ersten -
                                           eine zerstueckelte Datei nahm
                                           dann gar nichts mehr) */
        bl = d->base_lo;                /* erst weg, dann schreiben: waehrend
                                           der Plattenauftrag wartet, laufen
                                           andere Tasks - auch dieser; ein
                                           Zugriff gibt #NP und wartet in
                                           seg_np am Riegel (sonst ging
                                           Geschriebenes verloren) */
        bh = d->base_hi;
        rv = d->rsv;
        d->access &= (unsigned char)~0x80;
        d->base_lo = (unsigned short)sl;
        d->base_hi = SW_MARK;
        d->rsv &= 0x00FF;
        for (j = 0; j < k; j++)
            if (swap_page_io((unsigned)sl + j, b + j, 1)) {
                swap_run_free((unsigned)sl, k);
                d->base_lo = bl;        /* Lesefehler: bleibt, wo es war */
                d->base_hi = bh;
                d->rsv = rv;
                d->access |= 0x80;
                return 0;
            }
        if (i == 1)
            task[t].img_unit = 0;
        mem_free(b, k);
        kf_seg_acct(i == 1, -(int)k);
        return 1;
    }
    return 0;
}

/* Riegel (swap.c swap_excl) ueber Auswahl, Markieren und Schreiben */
unsigned __far seg_out(unsigned n)
{
    unsigned r;
    if (swap_excl(1))
        return 0;                       /* Laufwerk der Datei gehoert uns */
    if (so_self < 0 && CURP >= 0) {     /* neue Anforderung: eigene Segmente
                                           nur, solange ein Viertel der Datei
                                           frei bleibt - sonst fuellte ein
                                           Programm sie (FRAGTEST) und nichts
                                           liesse sich mehr zurueckholen; ohne
                                           das lud Word mit 4 MB nicht (die
                                           GUI hielt allen Speicher) */
        unsigned long tk, uk;
        swap_info(&tk, &uk);
        if (tk > uk && tk - uk > (tk >> 2) + ((unsigned long)n << 2)) {
            for (r = 1; r < 7; r++)
                so_keep[r] = 0;
            so_keep[0] = seg_pin;       /* SEG_REALLOC: das Segment selbst */
            so_self = CURP;
        }
    }
    r = seg_out_i(n);
    so_self = -1;
    swap_excl(0);
    return r;
}

/* Wort im Rahmen von kx_call (Kernelstapel, im Segment von DS) */
#define FRM(f, o)   (*(unsigned *)((f) + (o)))

/* Segment idx von t zurueckholen -> 1 */
static int seg_np(int t, unsigned idx, unsigned frm)
{
    struct desc __far *d;
    unsigned k, j, sl;
    pg_t u = 0;
    int r = 0, r3;
    unsigned w = 0;

    if (idx >= LDTN(t))
        return 0;
    d = LDT(t, idx);
    if (!seg_swapped(d))
        return 0;
again:
    kf_klock_enter();
    if (swap_excl(1)) {                 /* Laufwerk der Datei gehoert uns */
        kf_klock_leave();
        goto fail;
    }
    if (!seg_swapped(d)) {              /* inzwischen geholt (Riegel: ein
                                           anderer Thread war schneller) */
        swap_excl(0);
        kf_klock_leave();
        return 1;
    }
    sl = d->base_lo;
    k = idx == 1 ? task[t].img_cnt : PAGES((unsigned long)d->limit + 1);
    r3 = frm && (FRM(frm, 50) & 3);     /* aus Ring 3: alle Segment-
                                           register laden beim Ruecksprung
                                           neu - eigene Segmente duerfen
                                           umziehen und, ausser den
                                           benutzten, mit hinaus; die Uhr
                                           sieht Code und Daten zusammen
                                           (kalte Daten vor heissem Code) */
    if (r3) {
        so_keep[0] = idx;
        so_keep[1] = FRM(frm, 50) >> 3;     /* CS                        */
        so_keep[2] = FRM(frm, 62) >> 3;     /* SS                        */
        so_keep[3] = FRM(frm, 6) >> 3;      /* DS                        */
        so_keep[4] = FRM(frm, 4) >> 3;      /* ES                        */
        so_keep[5] = FRM(frm, 2) >> 3;      /* FS                        */
        so_keep[6] = FRM(frm, 0) >> 3;      /* GS                        */
        so_self = t;
    } else if (frm && t == CURP) {      /* aus Ring 0: der Kernel fasst
                                           Programmsegmente nur ueber
                                           Selektoren an (far_copy, DMA
                                           ueber eigene Puffer) - bleiben
                                           muessen das geholte und die in
                                           seinen Segmentregistern; ohne
                                           das scheiterte Word mit 4 MB:
                                           die GUI hielt allen Speicher,
                                           ein Dateiaufruf traf ein
                                           ausgelagertes Segment */
        so_keep[0] = idx;
        so_keep[1] = so_keep[2] = 0;
        so_keep[3] = FRM(frm, 6) >> 3;      /* DS                        */
        so_keep[4] = FRM(frm, 4) >> 3;      /* ES                        */
        so_keep[5] = FRM(frm, 2) >> 3;      /* FS                        */
        so_keep[6] = FRM(frm, 0) >> 3;      /* GS                        */
        so_self = t;
    }
    while (!(u = mem_alloc(k)) && (seg_compact(k, r3) || code_drop() ||
                                    seg_out_i(k) || swap_out(k + 16)))
        ;
    so_self = -1;
    if (u) {
        for (j = 0; j < k; j++)
            if (swap_page_io(sl + j, u + j, 0))
                break;
        if (j == k) {
            swap_run_free(sl, k);
            d->base_hi = 0;
            desc_base_set(d, PG_LIN(u));    /* setzt P                   */
            if (idx == 1)
                task[t].img_unit = u;
            kf_seg_acct(idx == 1, (int)k);
            r = 1;
        } else
            mem_free(u, k);
    }
    swap_excl(0);
    kf_klock_leave();
    if (!u && np_nap(&w))
        goto again;                     /* kein Platz: ein Takt, nochmal */
fail:
    if (!r) {
        kf_vio_kputs(task[t].session, u ? "\n\xFE Ausgelagertes Datensegment nicht "
                                          "zur\x81" "ckzuholen (Lesefehler)\n"
                                        : "\n\xFE Ausgelagertes Datensegment nicht "
                                          "zur\x81" "ckzuholen (kein Speicher)\n");
        kf_abort_current();
    }
    return r;
}

/* ausgelagertes Segment idx von t sofort zurueckholen (neload.c
   ne_segctl: SEG_TOCODE/REALLOC auf ein Segment, das gerade weg ist) */
int __far seg_in(int t, unsigned idx)
{
    return seg_np(t, idx, 0);
}

/* Programmende/DosFreeSeg: ausgelagertes Segment -> Plaetze frei, 1 */
int __far seg_drop_sw(int t, unsigned idx)
{
    struct desc __far *d = LDT(t, idx);
    if (!seg_swapped(d))
        return 0;
    swap_run_free(d->base_lo, idx == 1 ? task[t].img_cnt
                                       : PAGES((unsigned long)d->limit + 1));
    d->access = 0;
    d->rsv = 0;
    d->base_hi = 0;
    return 1;
}
