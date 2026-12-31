/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TASKMGR - grafischer Task-Manager der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild des Task-Managers von Windows NT:
 * drei Registerkarten
 *   Anwendungen  Programme der Oberflaeche mit Hauptfenster, Status
 *                "Laeuft"/"Keine Rueckmeldung" (GuiTaskInfo), Task
 *                beenden (erst WM_CLOSE, haengt es: sofort), Wechseln zu,
 *                Neuer Task
 *   Prozesse     alle Prozesse des Kernels (DosProc PROC_INFO3) mit PID,
 *                Art, Sitzung, CPU-Anteil, Speicher, Prioritaet; Prozess
 *                beenden (mit Rueckfrage), Prioritaet ueber das Kontext-
 *                menue (rechte Maustaste)
 *   Leistung     CPU-Auslastung und Speicher mit Verlauf, Zahlen darunter
 * und unten eine Statuszeile (Prozesse, CPU, Speicher). Strg+Umschalt+Esc
 * in der Oberflaeche startet ihn; haengt die Oberflaeche, nimmt der Kernel
 * den Text-Task-Manager TASKMAN. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "../include/guiproto.h"
#include "polcli.h"

#define NP      96                      /* Plaetze im Kernel (NTASK)      */
#define NA      24                      /* Tasks der Oberflaeche          */
#define NHIST   256                     /* Verlauf (Ring, Index BYTE)     */
#define HSTEP   8                       /* Bildpunkte je Messung          */
#define HGRID   (2 * HSTEP)             /* Gitterabstand = Rollschritt    */
#define NCOL    7
#define CW      20                      /* Zeichen je Spalte (erste: 48)  */
#define RH      16                      /* Zeilenhoehe                    */

#define ID_LIST     100
#define ID_END      101                 /* Task/Prozess beenden           */
#define ID_SWITCH   102
#define ID_NEW      103
#define ID_EXIT     110
#define ID_REFRESH  111
#define ID_SPD0     120                 /* 120..123 Geschwindigkeit       */
#define ID_INFO     130
#define ID_PRTY     140                 /* 141..143 Klasse                */

#ifdef FAPI32
#define PID(t)  DosProcId(t)            /* dort nicht der Platz           */
#else
#define PID(t)  (t)
#endif

static HWND hmain, hlist, hbtn[3];
static short tab;                       /* 0 Anwendungen, 1 Prozesse, 2 Leistung */
static short cw_, ch_;                  /* Client                         */
static HMENU mspeed;
static short speed = 1;                 /* 0 hoch, 1 normal, 2 niedrig, 3 angehalten */
static const WORD spd_ms[] = { 500, 1000, 4000, 0 };

/* ---- Zeilen der Liste ------------------------------------------------- */
struct row {
    char  c0[48];                       /* erste Spalte (Fenstertitel)    */
    char  c[NCOL][CW];                  /* c[0] unbenutzt                 */
    WORD  key;                          /* PID bzw. Platz der Oberflaeche */
    BYTE  prot;                         /* nicht beendbar                 */
};
static struct row rw[NP], ro[NP];       /* neu, vorher                    */
static short nrow, norow, sel = -1, top;
static WORD selkey = 0xFFFF;
static short sb_max = -1, sb_pos = -1;  /* Bildlaufleiste zuletzt     */

/* Spalten je Karte: Ueberschrift, Lage (Punkte), rechtsbuendig */
struct col { const char *h; short x, w; BYTE right; };
static const struct col cola[] = {
    { "Task", 4, 246, 0 }, { "Status", 254, 150, 0 }, { 0, 0, 0, 0 } };
static const struct col colp[] = {
#ifdef FAPI32                           /* Nummern bis 32 Bit, keine Prioritaet */
    { "Name", 4, 110, 0 }, { "PID", 118, 44, 1 }, { "Art\0", 172, 48, 0 },
    { "Sitz.", 224, 40, 1 }, { "CPU", 270, 40, 1 }, { "Speicher", 316, 76, 1 },
    { 0, 0, 0, 0 } };
#else
    { "Name", 4, 97, 0 }, { "PID", 104, 28, 1 }, { "Art\0", 140, 60, 0 },
    { "Sitz.", 204, 42, 1 }, { "CPU", 250, 36, 1 }, { "Speicher", 290, 72, 1 },
    { "Priorit\xE4t", 370, 74, 0 }, { 0, 0, 0, 0 } };
#endif

/* ---- Messwerte -------------------------------------------------------- */
static struct fapi_proc3 p3;
static struct fapi_meminfo mi;
static struct fapi_cacheinfo ci;        /* Platten-Cache (wie MEM)        */
static struct gtask gt[NA];
static DWORD lcpu[NP];                  /* Rechenzeit beim letzten Mal    */
static DWORD lage[NP];                  /* Alter (neuer Prozess am Platz?) */
static DWORD lnow;
static BYTE  pct[NP];                   /* CPU-Anteil je Platz            */
static BYTE  cpu_all, mem_pct;
static BYTE  hcpu[NHIST], hmem[NHIST];
static BYTE  hpos;                      /* neueste Messung im Ring        */
static short nproc, nthr;
static DWORD up_ticks;

static void num(char *d, DWORD v)       /* mit Punkten, ohne 32-Bit-Division */
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                d[k++] = '.';
            d[k++] = c;
            any = 1;
        }
    }
    d[k] = 0;
}
static void catnum(char *d, DWORD v) { num(d + slen(d), v); }

/* a * 100 / b fuer a <= b, b beliebig (ohne __U4D): schieben, bis b in
   16 Bit passt */
static BYTE percent(DWORD a, DWORD b)
{
    WORD r;
    while (b > 600) { a >>= 1; b >>= 1; }
    if (!b)
        return 0;
    if (a > b)
        a = b;
    r = (WORD)a * 100u / (WORD)b;
    return (BYTE)r;
}

static void sample(void)
{
    WORD t;
    DWORD now = 0, sum = 0, dn;
    BYTE seen[NP];
    static DWORD used[NP];              /* seit dem letzten Mal, mit Threads */
    nproc = nthr = 0;
    for (t = 0; t < NP; t++)
        used[t] = 0;
    for (t = 0; t < NP; t++) {
        seen[t] = 0;
        if (FAPI_FAILED(DosProc(PROC_INFO3, t, &p3)))
            break;
        if (!p3.p2.p.state)
            continue;
        seen[t] = 1;
        now = p3.p2.now;
        if (p3.p2.age < lage[t] || !lage[t])    /* neuer Prozess am Platz */
            lcpu[t] = p3.p2.cpu;
        lage[t] = p3.p2.age ? p3.p2.age : 1;
        sum += p3.p2.cpu - lcpu[t];
        if (p3.p2.p.kind == 3) {        /* Thread: zaehlt bei seinem Prozess */
            if (p3.p2.p.rsv < NP)
                used[p3.p2.p.rsv] += p3.p2.cpu - lcpu[t];
            nthr++;
        } else {
            used[t] += p3.p2.cpu - lcpu[t];
            nproc++;
        }
        lcpu[t] = p3.p2.cpu;
    }
    for (; t < NP; t++)
        seen[t] = 0;
    for (t = 0; t < NP; t++)
        if (!seen[t])
            lage[t] = 0;
    dn = lnow && now > lnow ? now - lnow : 0;
    cpu_all = dn ? percent(sum, dn) : 0;
    for (t = 0; t < NP; t++)
        pct[t] = dn ? percent(used[t], dn) : 0;
    lnow = now;
    up_ticks = now;
    DosMemInfo(&mi);
    if (FAPI_FAILED(DosCacheInfo(&ci)))
        ci.kb = ci.min_kb = ci.max_kb = 0;
    /* Auslastung ohne Platten-Cache (Wunsch des Nutzers, 22.12.2026):
       der Cache waechst in freien Speicher und gibt ihn bei Bedarf ab -
       wie MEM, das ihn als eigene Gruppe zeigt */
    {
        DWORD u = mi.total_kb32 - mi.free_kb32;
        u = u > ci.kb ? u - ci.kb : 0;
        mem_pct = mi.total_kb32 ? percent(u, mi.total_kb32) : 0;
    }
    hpos++;
    hcpu[hpos] = cpu_all;
    hmem[hpos] = mem_pct;
}

/* gleicher Text? (same() aus util.c vergleicht nur ein Wort - Texte mit
   Leerzeichen galten damit jeden Takt als neu) */
static int eqs(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

#ifdef FAPI32                           /* heisst das Programm wie dieses? */
static int s_same(const char *n) { return eqs(n, "TASKMGR"); }
#endif

static char *cs(struct row *r, short j) { return j ? r->c[j] : r->c0; }
static void set(struct row *r, short c, const char *s) { scopy(cs(r, c), s, c ? CW : 48); }

#ifndef FAPI32
static const char *prty_name(WORD p)
{
    switch (p >> 8) {
    case PRTYC_IDLE:         return "Leerlauf";
    case PRTYC_TIMECRITICAL: return "Echtzeit";
    }
    return "Normal";
}
#endif

static void build_proc(void)
{
    WORD t;
    char b[16];
    nrow = 0;
    for (t = 0; t < NP; t++) {
        struct row *r;
#ifndef FAPI32
        struct fapi_prty pp;
        WORD k;
#endif
        if (FAPI_FAILED(DosProc(PROC_INFO3, t, &p3)))
            break;
        if (!p3.p2.p.state || p3.p2.p.kind == 3)
            continue;                   /* Threads zaehlen zum Prozess    */
        r = &rw[nrow++];
        r->key = t;
        r->prot = (p3.p2.p.flags & PROC_PROT) != 0;
        set(r, 0, p3.p2.p.name);
        b[0] = 0; catnum(b, PID(t)); set(r, 1, b);
        set(r, 2, p3.p2.p.kind == 1 ? "DOS-Box" : p3.p2.p.kind == 2 ? "geparkt" : "FAPI");
        b[0] = 0; catnum(b, (BYTE)(p3.p2.p.session + 1)); set(r, 3, b[0] == '0' ? "-" : b);
        b[0] = 0; catnum(b, pct[t]); scat(b, " %", sizeof(b)); set(r, 4, b);
        b[0] = 0;
        catnum(b, p3.code_kb + p3.data_kb + p3.alloc_kb);
        scat(b, " KB", sizeof(b));
        set(r, 5, b);
#ifndef FAPI32
        pp.scope = PRTYS_PROCESS; pp.cls = 0; pp.delta = 0; pp.rsv = 0; pp.id = t;
        k = (WORD)DosGetPrty(&pp);
        set(r, 6, p3.p2.p.kind ? "Normal" : FAPI_FAILED(k) ? "-" : prty_name(k));
#endif
    }
}

static void build_apps(void)
{
    WORD i;
    nrow = 0;
    for (i = 0; i < NA; i++) {
        struct row *r;
        if (!GuiTaskInfo(i, &gt[i]))
            break;
        if (!gt[i].used || !gt[i].main)
            continue;
        r = &rw[nrow++];
        r->key = i;
        r->prot = 0;
        set(r, 0, gt[i].title[0] ? gt[i].title : gt[i].name);
        set(r, 1, gt[i].hung ? "Keine R\xFC" "ckmeldung" : "L\xE4uft\0\0");
    }
    for (; i < NA; i++)
        gt[i].used = 0;
}

static const struct col *cols(void) { return tab == 1 ? colp : cola; }
static short vis_rows(void)
{
    RECT r;
    GuiGetClientRect(hlist, &r);
    return (r.bottom - RH - 2) / RH;
}

/* Liste neu: geaenderte Zeilen ungueltig machen (ganze Liste blinkte) */
static void list_update(int all)
{
    short i, k, n = vis_rows();
    RECT r;
    if (tab == 2)
        return;
    sel = -1;
    for (i = 0; i < nrow; i++)
        if (rw[i].key == selkey)
            sel = i;
    if (top > nrow - n)
        top = nrow - n;
    if (top < 0)
        top = 0;
    /* Bildlaufleiste nur bei Aenderung (jeder Aufruf zeichnet sie neu) */
    if (all || sb_max != (nrow > n ? nrow - n : 0) || sb_pos != top) {
        sb_max = nrow > n ? nrow - n : 0;
        sb_pos = top;
        GuiSetScrollRange(hlist, SB_VERT, 0, sb_max, 0);
        GuiSetScrollPos(hlist, SB_VERT, top, 1);
    }
    GuiGetClientRect(hlist, &r);
    if (all) {
        GuiInvalidateRect(hlist, 0, 1);
    } else {
        const struct col *c = cols();
        short cr = r.right;
        for (i = top; (i < nrow || i < norow) && i < top + n; i++) {
            short row_ = !(i < nrow && i < norow) || rw[i].key != ro[i].key;
            r.top = RH + 2 + (i - top) * RH;
            r.bottom = r.top + RH;
            if (row_) {                 /* Zeile neu, weg oder anderer Prozess */
                r.left = 0; r.right = cr;
                GuiInvalidateRect(hlist, &r, 1);
                continue;
            }
            for (k = 0; c[k].h; k++)    /* sonst nur geaenderte Zellen    */
                if (!eqs(cs(&rw[i], k), cs(&ro[i], k))) {
                    r.left = c[k].x; r.right = c[k].x + c[k].w;
                    GuiInvalidateRect(hlist, &r, 1);
                }
        }
    }
    for (i = 0; i < nrow; i++) {        /* ohne Struct-Zuweisung          */
        BYTE *d = (BYTE *)&ro[i], *s = (BYTE *)&rw[i];
        for (k = 0; k < (short)sizeof(struct row); k++)
            d[k] = s[k];
    }
    norow = nrow;
}

/* Leistung: die Kurven jeden Takt (ohne Loeschen, graph fuellt selbst),
   die Textzeilen darunter nur, wenn sich ein Wert geaendert hat */
static short perf_gh(void)
{
    short gh = (ch_ - 30 - 22 - 114) / 2;
    return gh < 50 ? 50 : gh;
}
static WORD uptime_min(void)          /* ohne 32-Bit-Division           */
{
    DWORD sec = up_ticks;
    WORD min = 0;
    while (sec >= 6000UL) { sec -= 6000UL; min++; }
    return min;
}
static void draw_status(HDC dc, int all);
static void perf_tick(HDC dc);
static void perf_roll(void);

/* Werte des Takts anzeigen. Nur Geaendertes und direkt, nicht ueber
   ungueltige Bereiche: die GUI vereinigt sie zu einer Huelle, und das
   Loeschen eines Statusfeldes loeschte die ganze Karte "Leistung" mit -
   auf dem 386 stand sie dann jede Sekunde kurz leer da */
static void values_update(int all)
{
    HDC dc;
    if (all) {
        GuiInvalidateRect(hmain, 0, 1);
        return;
    }
    if (GuiIsIconic(hmain) || (dc = GuiGetDC(hmain)) == 0)
        return;
    draw_status(dc, 0);
    if (tab == 2)
        perf_tick(dc);
    GuiReleaseDC(hmain, dc);
    if (tab == 2)
        perf_roll();
}

static void refresh(int all)
{
    sample();
    if (tab == 0)
        build_apps();
    else if (tab == 1)
        build_proc();
    list_update(all);
    values_update(all);
}

static void timer_set(void)
{
    GuiKillTimer(hmain, 1);
    if (spd_ms[speed])
        GuiSetTimer(hmain, 1, spd_ms[speed]);
}

/* ---- Zeichnen --------------------------------------------------------- */
/* Stifte und Pinsel einmal beim Start: jedes Anlegen/Auswaehlen mit
   Rueckgabe wartet auf den Server (vorher rund 60 Wartestellen je Takt) */
static HPEN   pn_dk, pn_grid, pn_line, pn_white, pn_black;
static HBRUSH br_bar, br_ltgray, br_black;
static void gdi_init(void)
{
    pn_dk = GuiCreatePen(PS_SOLID, 1, RGB(128, 128, 128));
    pn_grid = GuiCreatePen(PS_SOLID, 1, RGB(0, 128, 0));
    pn_line = GuiCreatePen(PS_SOLID, 1, RGB(0, 255, 0));
    pn_white = GuiGetStockObject(WHITE_PEN);
    pn_black = GuiGetStockObject(BLACK_PEN);
    br_bar = GuiCreateSolidBrush(RGB(0, 255, 0));
    br_ltgray = (HBRUSH)GuiGetStockObject(LTGRAY_BRUSH);
    br_black = (HBRUSH)GuiGetStockObject(BLACK_BRUSH);
}

static void sunken(HDC dc, short l, short t, short r, short b)
{
    GuiSelectObjectB(dc, pn_dk);
    GuiMoveTo(dc, l, b - 1); GuiLineTo(dc, l, t); GuiLineTo(dc, r - 1, t);
    GuiSelectObjectB(dc, pn_white);
    GuiMoveTo(dc, r - 1, t + 1); GuiLineTo(dc, r - 1, b - 1); GuiLineTo(dc, l, b - 1);
    GuiSelectObjectB(dc, pn_black);     /* Vorgabe der DC                 */
}

static const char *tabname[3] = { "Anwendungen\0", "Prozesse\0", "Leistung\0\0\0" };
static short tabx[4];

static void tabs_layout(HDC dc)
{
    short i, x = 6;
    if (tabx[3])
        return;                         /* Breiten aendern sich nicht     */
    for (i = 0; i < 3; i++) {
        tabx[i] = x;
        x += (short)GuiGetTextExtent(dc, tabname[i], slen(tabname[i])) + 16;
    }
    tabx[3] = x;
}

static void draw_tabs(HDC dc)
{
    short i;
    tabs_layout(dc);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSelectObjectB(dc, pn_white);
    GuiMoveTo(dc, 4, 26); GuiLineTo(dc, cw_ - 4, 26);       /* Kante der Karte */
    for (i = 0; i < 3; i++) {
        short l = tabx[i], r = tabx[i + 1] - 2, t = i == tab ? 4 : 7;
        if (i == tab) {
            RECT k;
            k.left = l; k.right = r + 1; k.top = 26; k.bottom = 27;
            GuiFillRect(dc, &k, br_ltgray);
            l -= 2; r += 2;
        }
        GuiSelectObjectB(dc, pn_white);
        GuiMoveTo(dc, l, 26); GuiLineTo(dc, l, t + 2); GuiLineTo(dc, l + 2, t);
        GuiLineTo(dc, r - 1, t);
        GuiSelectObjectB(dc, pn_dk);
        GuiMoveTo(dc, r - 1, t + 1); GuiLineTo(dc, r - 1, 26);
        GuiSelectObjectB(dc, pn_black);
        GuiMoveTo(dc, r, t + 2); GuiLineTo(dc, r, i == tab ? 27 : 26);
        GuiTextOut(dc, tabx[i] + 8, t + 3, tabname[i], -1);
    }
}

/* Textzeile auf grauem Grund, nur wenn sie anders ist als angezeigt; der
   Text bringt seinen Grund mit, Leerzeichen decken den alten Rest */
#define LW      72
static void put_line(HDC dc, short x, short y, char *old, const char *s, int all)
{
    char b[LW + 24];
    short n = slen(s), pad = (slen(old) - n) * 2;
    if (!all && eqs(old, s))
        return;
    scopy(old, s, LW);
    scopy(b, s, LW);
    n = slen(b);
    while (pad-- > 0 && n < (short)sizeof(b) - 1)
        b[n++] = ' ';
    b[n] = 0;
    GuiTextOut(dc, x, y, b, -1);
}
static DWORD c_face = RGB(192, 192, 192);        /* COLOR_BTNFACE        */
static void grey_text(HDC dc)
{
    GuiSetBkMode(dc, OPAQUE);
    GuiSetBkColor(dc, c_face);
    GuiSetTextColor(dc, RGB(0, 0, 0));
}

static char st_s[3][LW], in_s[5][LW];   /* angezeigter Text               */

static void draw_status(HDC dc, int all)
{
    char s[LW];
    short w = (cw_ - 8) / 3, i;
    if (all)
        for (i = 0; i < 3; i++)
            sunken(dc, 4 + i * w, ch_ - 20, 4 + (i + 1) * w - 4, ch_ - 2);
    grey_text(dc);
    scopy(s, "Prozesse: ", sizeof(s)); catnum(s, nproc);
    put_line(dc, 8, ch_ - 19, st_s[0], s, all);
    scopy(s, "CPU: ", sizeof(s)); catnum(s, cpu_all); scat(s, " %", sizeof(s));
    put_line(dc, 8 + w, ch_ - 19, st_s[1], s, all);
    scopy(s, "Speicher: ", sizeof(s)); catnum(s, mem_pct); scat(s, " %", sizeof(s));
    put_line(dc, 8 + 2 * w, ch_ - 19, st_s[2], s, all);
}

/* Karte "Leistung": zwei Felder mit Saeule und Verlauf (schwarz, gruen).
   Der Verlauf rollt alle zwei Messungen um HGRID Punkte. Weil das genau
   der Gitterabstand ist, bleibt das Gitter dabei gleich, und es muss nur
   das Band zwischen niedrigstem und hoechstem Punkt der Kurve wandern -
   bei ruhiger Last wenige Zeilen statt des ganzen Feldes ueber den Bus */
struct gbox { short l, r, t, b, gl; };  /* Feld ohne Ueberschrift; gl = Verlauf */
static BYTE bar_v[2];                   /* angezeigter Wert der Saeulen   */

static void perf_box(short i, struct gbox *g)
{
    short gh = perf_gh();
    g->l = 14;
    g->r = cw_ - 14;
    g->t = 34 + i * (gh + 6) + 18;
    g->b = g->t - 18 + gh;
    g->gl = g->r - ((g->r - (g->l + 80)) & ~(HGRID - 1));
}

/* Oberkante der Saeule: 100 % endet 4 Punkte unter dem Feldrand */
static short bar_top(const struct gbox *g, BYTE v)
{
    WORD h = (WORD)(g->b - 20 - (g->t + 4));
    return g->b - 20 - (short)((WORD)v * h / 100u);
}

static void bar_val(HDC dc, const struct gbox *g, BYTE v)
{
    char s[8];
    RECT k;
    s[0] = 0; catnum(s, v); scat(s, " %", sizeof(s));
    k.left = g->l; k.right = g->l + 70; k.top = g->b - 18; k.bottom = g->b;
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, RGB(0, 255, 0));
    GuiDrawTextB(dc, s, -1, &k, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
    GuiSetTextColor(dc, RGB(0, 0, 0));
}

/* Punkt der Kurve vor k Messungen; gerade hpos = gerade gerollt, rechts
   ist noch Platz fuer eine Messung */
static short hist_x(const struct gbox *g, short k)
{
    return g->r - (hpos & 1 ? k : k + 1) * HSTEP;
}
static short hist_y(const struct gbox *g, const BYTE *h, short k)
{
    return g->b - 2 - (short)((WORD)h[(BYTE)(hpos - k)] * (WORD)(g->b - g->t - 4) / 100u);
}
static short hist_n(const struct gbox *g)       /* aelteste sichtbare     */
{
    short n = (g->r - g->gl) / HSTEP;
    return n > NHIST - 4 ? NHIST - 4 : n;
}
/* Strecke von Messung k + 1 nach k. Steile Strecken setzen auch Punkte am
   Endpunkt; liegt der auf dem Feldrand, den Rand wiederherstellen */
static void hist_seg(HDC dc, const struct gbox *g, const BYTE *h, short k)
{
    RECT e;
    GuiMoveTo(dc, hist_x(g, k + 1), hist_y(g, h, k + 1));
    GuiLineTo(dc, hist_x(g, k), hist_y(g, h, k));
    if (hist_x(g, k) >= g->r) {
        e.left = g->r; e.right = g->r + 1; e.top = g->t; e.bottom = g->b;
        GuiFillRect(dc, &e, br_ltgray);
    }
}

/* Verlauf zwischen x0 und x1: Grund, Gitter, Kurve */
static void curve(HDC dc, const struct gbox *g, const BYTE *h, short x0, short x1)
{
    RECT k;
    short k0, n = hist_n(g), y;
    if (x0 < g->gl) x0 = g->gl;
    if (x1 > g->r) x1 = g->r;
    if (x0 >= x1)
        return;
    k.left = x0; k.right = x1; k.top = g->t; k.bottom = g->b;
    GuiFillRect(dc, &k, br_black);
    GuiSelectObjectB(dc, pn_grid);
    for (y = g->t + 2; y < g->b; y += (g->b - g->t) / 5) {
        GuiMoveTo(dc, x0, y); GuiLineTo(dc, x1, y);
    }
    for (y = g->gl; y < x1; y += HGRID)
        if (y >= x0) {
            GuiMoveTo(dc, y, g->t); GuiLineTo(dc, y, g->b);
        }
    GuiSelectObjectB(dc, pn_line);
    while (n > 0 && hist_x(g, n) < g->gl)
        n--;
    while (n > 1 && hist_x(g, n - 1) <= x0)     /* nur, was in x0..x1 liegt */
        n--;
    for (k0 = 0; k0 + 1 < n && hist_x(g, k0 + 1) >= x1; k0++)
        ;
    GuiMoveTo(dc, hist_x(g, n), hist_y(g, h, n));
    while (--n > k0)
        GuiLineTo(dc, hist_x(g, n), hist_y(g, h, n));
    hist_seg(dc, g, h, k0);
    GuiSelectObjectB(dc, pn_black);
}

static void graph(HDC dc, short i, const RECT *p)
{
    struct gbox g;
    RECT k;
    BYTE v = i ? mem_pct : cpu_all;
    perf_box(i, &g);
    if (p->bottom <= g.t - 18 || p->top >= g.b)
        return;
    if (p->left < g.gl) {               /* nicht nur der gerollte Streifen */
        GuiSetBkMode(dc, TRANSPARENT);
        GuiTextOut(dc, g.l, g.t - 18, i ? "Speicherauslastung" : "CPU-Auslastung", -1);
        k.left = g.l; k.top = g.t; k.right = g.l + 70; k.bottom = g.b;
        GuiFillRect(dc, &k, br_black);
        k.left = g.l + 20; k.right = g.l + 50; k.bottom = g.b - 20;
        k.top = bar_top(&g, v);
        if (k.top < k.bottom)
            GuiFillRect(dc, &k, br_bar);
        bar_val(dc, &g, v);
        bar_v[i] = v;
    }
    curve(dc, &g, i ? hmem : hcpu, p->left, p->right);
}

static void draw_info(HDC dc, int all)
{
    char s[LW];
    short l = 14, y = 48 + 2 * perf_gh();
    WORD min;
    grey_text(dc);
    scopy(s, "Physischer Speicher (KB): gesamt ", sizeof(s)); catnum(s, mi.total_kb32);
    scat(s, ", frei ", sizeof(s)); catnum(s, mi.free_kb32);
    put_line(dc, l, y, in_s[0], s, all);
    if (ci.kb) {
        scopy(s, "Platten-Cache (KB): ", sizeof(s)); catnum(s, ci.kb);
        if (ci.max_kb > ci.min_kb && ci.kb > ci.min_kb) {
            scat(s, ", bei Bedarf frei ", sizeof(s)); catnum(s, ci.kb - ci.min_kb);
        }
    } else
        scopy(s, "Platten-Cache: keiner", sizeof(s));
    put_line(dc, l, y + 18, in_s[1], s, all);
    if (mi.swap_kb) {
        scopy(s, "Auslagerungsdatei (KB): ", sizeof(s)); catnum(s, mi.swap_kb);
        scat(s, ", belegt ", sizeof(s)); catnum(s, mi.swapped_kb);
    } else
        scopy(s, "Auslagerungsdatei: keine", sizeof(s));
    put_line(dc, l, y + 36, in_s[2], s, all);
    scopy(s, "Prozesse: ", sizeof(s)); catnum(s, nproc);
    scat(s, "   Threads: ", sizeof(s)); catnum(s, nthr);
    if (mi.box_kb) {
        scat(s, "   DOS-Boxen: ", sizeof(s)); catnum(s, mi.box_kb); scat(s, " KB", sizeof(s));
    }
    put_line(dc, l, y + 54, in_s[3], s, all);
    min = uptime_min();
    scopy(s, "Laufzeit: ", sizeof(s));
    catnum(s, min / 60);
    scat(s, " Std. ", sizeof(s));
    catnum(s, min % 60);
    scat(s, " Min.", sizeof(s));
    put_line(dc, l, y + 72, in_s[4], s, all);
}

static void draw_perf(HDC dc, const RECT *p)
{
    graph(dc, 0, p);
    graph(dc, 1, p);
    if (p->bottom > 48 + 2 * perf_gh())
        draw_info(dc, 1);
}

/* je Takt: Saeulen nur um den Unterschied, Zahl und Texte nur wenn neu */
static void perf_tick(HDC dc)
{
    struct gbox g;
    RECT k;
    short i, a, b;
    for (i = 0; i < 2; i++) {
        BYTE v = i ? mem_pct : cpu_all;
        if (v == bar_v[i])
            continue;
        perf_box(i, &g);
        a = bar_top(&g, bar_v[i]);
        b = bar_top(&g, v);
        k.left = g.l + 20; k.right = g.l + 50;
        k.top = a < b ? a : b;
        k.bottom = a < b ? b : a;
        if (a != b)
            GuiFillRect(dc, &k, b < a ? br_bar : br_black);
        k.left = g.l; k.right = g.l + 70; k.top = g.b - 18; k.bottom = g.b;
        GuiFillRect(dc, &k, br_black);
        bar_val(dc, &g, v);
        bar_v[i] = v;
    }
    draw_info(dc, 0);
}

/* Neue Messung in den Verlauf. Den Streifen, der beim Rollen frei wird,
   zeichnet WM_PAINT; ist das Fenster verdeckt, macht ScrollWindow das
   ganze Band ungueltig */
static void perf_roll(void)
{
    struct gbox g;
    RECT k;
    HDC dc;
    short i, j, n, y;
    if (!(hpos & 1))
        for (i = 0; i < 2; i++) {
            const BYTE *h = i ? hmem : hcpu;
            perf_box(i, &g);
            k.left = g.gl; k.right = g.r;
            k.top = k.bottom = hist_y(&g, h, 0);
            n = hist_n(&g) + 2;         /* auch, was gerade hinausrollt   */
            for (j = 1; j <= n; j++) {
                y = hist_y(&g, h, j);
                if (y < k.top) k.top = y;
                if (y > k.bottom) k.bottom = y;
            }
            k.bottom++;
            GuiScrollWindow(hmain, -HGRID, 0, &k, 0);
            GuiUpdateWindow(hmain);     /* sonst rollt das zweite nicht   */
        }
    if ((dc = GuiGetDC(hmain)) == 0)
        return;
    GuiSelectObjectB(dc, pn_line);
    for (i = 0; i < 2; i++) {
        /* nach dem Rollen die vorige Strecke noch einmal: ihr Ende lag am
           Rand und war abgeschnitten; sonst die neue */
        perf_box(i, &g);
        hist_seg(dc, &g, i ? hmem : hcpu, hpos & 1 ? 0 : 1);
    }
    GuiSelectObjectB(dc, pn_black);
    GuiReleaseDC(hmain, dc);
}

/* ---- Liste (eigenes Kindfenster mit Bildlaufleiste) ------------------- */
static void list_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    const struct col *c = cols();
    RECT r, k;
    short i, j, n;
    GuiGetClientRect(h, &r);
    n = vis_rows();
    k = r;
    k.bottom = RH + 2;
    GuiFillRect(dc, &k, br_ltgray);
    GuiSetBkMode(dc, TRANSPARENT);
    for (j = 0; c[j].h && ps.rcPaint.top < RH + 2; j++) {
        k.left = c[j].x; k.right = c[j].x + c[j].w; k.top = 1; k.bottom = RH + 1;
        GuiDrawTextB(dc, c[j].h, -1, &k, (c[j].right ? DT_RIGHT : DT_LEFT) | DT_SINGLELINE | DT_NOPREFIX);
        if (j)
            sunken(dc, c[j].x - 3, 0, c[j].x - 1, RH + 2);
    }
    for (i = top; i < nrow && i < top + n; i++) {
        short y = RH + 2 + (i - top) * RH;
        if (y + RH <= ps.rcPaint.top || y >= ps.rcPaint.bottom)
            continue;                   /* Zeile nicht ungueltig          */
        k.left = 0; k.right = r.right; k.top = y; k.bottom = y + RH;
        if (i == sel) {
            HBRUSH hb = GuiCreateSolidBrush(GuiGetSysColor(COLOR_HIGHLIGHT));
            GuiFillRect(dc, &k, hb);
            GuiDeleteObject(hb);
            GuiSetTextColor(dc, RGB(255, 255, 255));
        } else
            GuiSetTextColor(dc, RGB(0, 0, 0));
        for (j = 0; c[j].h; j++) {
            k.left = c[j].x; k.right = c[j].x + c[j].w;
            if (k.right <= ps.rcPaint.left || k.left >= ps.rcPaint.right)
                continue;
            GuiDrawTextB(dc, cs(&rw[i], j), -1, &k,
                        (c[j].right ? DT_RIGHT : DT_LEFT) | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
    GuiSetTextColor(dc, RGB(0, 0, 0));
    GuiEndPaint(h, &ps);
}

static void select_row(short i)
{
    short n = vis_rows();
    if (i < 0 || i >= nrow)
        return;
    sel = i;
    selkey = rw[i].key;
    if (sel < top)
        top = sel;
    if (sel >= top + n)
        top = sel - n + 1;
    GuiSetScrollPos(hlist, SB_VERT, top, 1);
    GuiInvalidateRect(hlist, 0, 1);
}

static void do_cmd(WORD id);
static void show_tab(short t);

/* Alt+Buchstabe der Knoepfe (kein Dialog: IsDialogMessage fehlt) */
static int sys_char(WORD c)
{
    c |= 0x20;
    if (c == 'b' && tab < 2) { do_cmd(ID_END); return 1; }
    if (c == 'w' && tab == 0) { do_cmd(ID_SWITCH); return 1; }
    if (c == 'n' && tab == 0) { do_cmd(ID_NEW); return 1; }
    return 0;
}

/* Tasten fuer das ganze Fenster: Strg+Tab Karte, F5 aktualisieren */
static int main_key(WORD wp)
{
    if (wp == VK_TAB && (GuiGetKeyState(VK_CONTROL) & 0x8000)) {
        show_tab((tab + ((GuiGetKeyState(VK_SHIFT) & 0x8000) ? 2 : 1)) % 3);
        return 1;
    }
    if (wp == VK_F5) {
        refresh(1);
        return 1;
    }
    return 0;
}

static long listproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short n;
    switch (m) {
    case WM_PAINT:
        list_paint(h);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        short y = (short)(lp >> 16);
        GuiSetFocus(h);
        if (y >= RH + 2)
            select_row(top + (y - RH - 2) / RH);
        if (m == WM_LBUTTONDBLCLK && tab == 0)
            do_cmd(ID_SWITCH);
        if (m == WM_RBUTTONDOWN && tab == 1 && sel >= 0) {
            HMENU pm = GuiCreatePopupMenu();
            POINT p;
#ifndef FAPI32
            GuiAppendMenu(pm, MF_STRING, ID_PRTY + PRTYC_IDLE, "Priorit\xE4t &Leerlauf");
            GuiAppendMenu(pm, MF_STRING, ID_PRTY + PRTYC_REGULAR, "Priorit\xE4t &Normal");
            GuiAppendMenu(pm, MF_STRING, ID_PRTY + PRTYC_TIMECRITICAL, "Priorit\xE4t &Echtzeit");
            GuiAppendMenu(pm, MF_SEPARATOR, 0, 0);
#endif
            GuiAppendMenu(pm, MF_STRING, ID_END, "Prozess &beenden");
            p.x = (short)lp; p.y = y;
            GuiClientToScreen(h, &p);
            GuiTrackPopupMenu(pm, 0, p.x, p.y, hmain);
            GuiDestroyMenu(pm);
        }
        return 0;
    }
    case WM_SYSCHAR:
        if (sys_char(wp))
            return 0;
        break;
    case WM_KEYDOWN:
        if (main_key(wp))
            return 0;
        n = vis_rows();
        switch (wp) {
        case VK_UP:    select_row(sel > 0 ? sel - 1 : 0); return 0;
        case VK_DOWN:  select_row(sel + 1); return 0;
        case VK_PRIOR: select_row(sel - n > 0 ? sel - n : 0); return 0;
        case VK_NEXT:  select_row(sel + n < nrow ? sel + n : nrow - 1); return 0;
        case VK_HOME:  select_row(0); return 0;
        case VK_END:   select_row(nrow - 1); return 0;
        case VK_DELETE: do_cmd(ID_END); return 0;
        case VK_RETURN: if (tab == 0) do_cmd(ID_SWITCH); return 0;
        }
        break;
    case WM_VSCROLL:
        n = vis_rows();
        switch (wp) {
        case SB_LINEUP:   top--; break;
        case SB_LINEDOWN: top++; break;
        case SB_PAGEUP:   top -= n; break;
        case SB_PAGEDOWN: top += n; break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: top = (short)lp; break;
        }
        if (top > nrow - n) top = nrow - n;
        if (top < 0) top = 0;
        GuiSetScrollPos(h, SB_VERT, top, 1);
        GuiInvalidateRect(h, 0, 1);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* ---- Befehle ---------------------------------------------------------- */
/* waehrend einer Rueckfrage laeuft die Liste weiter: gilt Platz k noch fuer
   dieselbe Zeile (Name s)? Sonst traf es ein Programm, das erst danach dort
   angefangen hat, oder - Zeile weg - irgendeines (31.12.2026) */
static short still(WORD k, const char *s)
{
    short i;
    refresh(0);
    for (i = 0; i < nrow; i++)
        if (rw[i].key == k)
            return eqs(rw[i].c0, s);
    return 0;
}
static void kill_tree(WORD t)
{
    struct fapi_proc q;
    WORD c;
    for (c = 0; c < NP; c++) {
        if (FAPI_FAILED(DosProc(PROC_INFO, c, &q)))
            break;
        if (q.state && q.parent == t && c != t && q.kind != 3)
            kill_tree(c);
    }
    DosProc(PROC_KILL, t, &q);
}

static void do_cmd(WORD id)
{
    char s[160];
    static char nm[sizeof(rw[0].c0)];           /* Zeile vor der Rueckfrage */
    WORD key;
    if (id == ID_EXIT) {
        GuiDestroyWindow(hmain);
        return;
    }
    if (id == ID_REFRESH) {
        refresh(1);
        return;
    }
    if (id >= ID_SPD0 && id <= ID_SPD0 + 3) {
        GuiCheckMenuItem(mspeed, ID_SPD0 + speed, MF_BYCOMMAND | MF_UNCHECKED);
        speed = id - ID_SPD0;
        GuiCheckMenuItem(mspeed, id, MF_BYCOMMAND | MF_CHECKED);
        timer_set();
        return;
    }
    if (id == ID_INFO) {
        GuiMessageBox(hmain, "AT-DOS Task-Manager\n\nStrg+Umschalt+Esc \xF6" "ffnet ihn in der "
                      "Oberfl\xE4" "che. H\xE4ngt die Oberfl\xE4" "che selbst, erscheint "
                      "der Text-Task-Manager.", "Info", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (id == ID_NEW) {
        s[0] = 0;
        if (GuiInputBox(hmain, "Neuer Task", "Programm \xF6" "ffnen:", s, sizeof(s)) && s[0]
            && GuiWinExec(s, SW_SHOWNORMAL) <= 31)
            GuiMessageBox(hmain, "Das Programm lie\xDF sich nicht starten.", "Neuer Task",
                          MB_OK | MB_ICONEXCLAMATION);
        refresh(1);
        return;
    }
#ifndef FAPI32
    if (id > ID_PRTY && id <= ID_PRTY + 3 && tab == 1 && sel >= 0) {
        struct fapi_prty pp;
        pp.scope = PRTYS_PROCESS; pp.cls = (BYTE)(id - ID_PRTY); pp.delta = 0;
        pp.rsv = 0; pp.id = rw[sel].key;
        if (FAPI_FAILED(DosSetPrty(&pp)))
            GuiMessageBox(hmain, "Die Priorit\xE4t l\xE4\xDFt sich nicht \xE4ndern.",
                          "Task-Manager", MB_OK | MB_ICONEXCLAMATION);
        refresh(0);
        return;
    }
#endif
    if (sel < 0 || sel >= nrow)
        return;
    key = rw[sel].key;
    scopy(nm, rw[sel].c0, sizeof(nm));
    if (tab == 0) {
        struct gtask *g = &gt[rw[sel].key];
        if (!g->used)
            return;
        if (id == ID_SWITCH) {
#ifdef FAPI32
            GuiTaskSwitch(rw[sel].key);
            if (!s_same(g->name))       /* nicht er selbst                */
#else
            if (GuiIsIconic(g->main))
                GuiOpenIcon(g->main);
            GuiSetActiveWindow(g->main);
            GuiBringWindowToTop(g->main);
            if (g->main != hmain)       /* wie "Bei Verwendung minimieren" */
#endif
                GuiShowWindow(hmain, SW_MINIMIZE);
            return;
        }
        if (id == ID_END) {
            if (g->hung) {
                scopy(s, "\"", sizeof(s));
                scat(s, rw[sel].c0, sizeof(s));
                scat(s, "\" reagiert nicht.\n\nSofort beenden? Nicht gespeicherte "
                        "Daten gehen verloren.", sizeof(s));
                if (GuiMessageBox(hmain, s, "Task beenden", MB_YESNO | MB_ICONEXCLAMATION) == IDYES
                    && tab == 0 && still(key, nm))
                    GuiEndTask(key, 1);
            } else
                GuiEndTask(key, 0);
            refresh(0);
        }
        return;
    }
    if (tab == 1 && id == ID_END) {
        if (rw[sel].prot) {
            GuiMessageBox(hmain, "Dieser Prozess geh\xF6rt zum System und l\xE4\xDFt sich "
                          "nicht beenden.", "Prozess beenden", MB_OK | MB_ICONHAND);
            return;
        }
        scopy(s, "Prozess ", sizeof(s));
        scat(s, rw[sel].c0, sizeof(s));
        scat(s, " beenden?\n\nNicht gespeicherte Daten gehen verloren; "
                "Programme, die er gestartet hat, enden mit.", sizeof(s));
        if (GuiMessageBox(hmain, s, "Prozess beenden", MB_YESNO | MB_ICONEXCLAMATION) == IDYES
            && tab == 1 && still(key, nm))
            kill_tree(key);
        refresh(0);
    }
}

static void layout(void)
{
    short bw = 120, bh = 24, by = ch_ - 22 - bh - 6, i;
    GuiMoveWindow(hlist, 12, 34, cw_ - 24, (tab ? ch_ - 22 - 8 : by - 6) - 34, 1);
    for (i = 0; i < 3; i++)
        GuiMoveWindow(hbtn[i], cw_ - 12 - (3 - i) * (bw + 6) + 6, by, bw, bh, 1);
    if (tab == 1)
        GuiMoveWindow(hbtn[0], cw_ - 12 - 140, ch_ - 22 - bh - 6, 140, bh, 1);
}

static void show_tab(short t)
{
    short i;
    RECT r;
    if (t != tab) {                     /* nur die Groesse geaendert:     */
        top = 0;                        /* Auswahl bleibt                 */
        selkey = 0xFFFF;
    }
    tab = t;
    norow = 0;
    GuiShowWindow(hlist, t == 2 ? SW_HIDE : SW_SHOW);
    GuiSetWindowText(hbtn[0], t == 1 ? "Prozess &beenden" : "Task &beenden");
    for (i = 0; i < 3; i++)
        GuiShowWindow(hbtn[i], (t == 0 || (t == 1 && i == 0)) ? SW_SHOW : SW_HIDE);
    if (t == 1) {                       /* Prozesse: mehr Platz fuer die Liste */
        short bh = 24;
        GuiMoveWindow(hlist, 12, 34, cw_ - 24, ch_ - 22 - bh - 12 - 34, 1);
        GuiMoveWindow(hbtn[0], cw_ - 12 - 140, ch_ - 22 - bh - 6, 140, bh, 1);
    } else
        layout();
    refresh(1);
    GuiGetClientRect(hmain, &r);
    GuiInvalidateRect(hmain, &r, 1);
    if (t != 2)
        GuiSetFocus(hlist);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    if (m == WM_CREATE || m == WM_SYSCOLORCHANGE)
        c_face = GuiGetSysColor(COLOR_BTNFACE);
    switch (m) {
    case WM_CREATE:
        return 0;
    case WM_SIZE:
        cw_ = (short)lp;
        ch_ = (short)(lp >> 16);
        if (hlist)
            show_tab(tab);
        return 0;
    case WM_SETFOCUS:                   /* nach einer Meldung: Tasten    */
        if (hlist && tab != 2)          /* wieder an die Liste           */
            GuiSetFocus(hlist);
        return 0;
    case WM_TIMER:
        refresh(0);
        return 0;
    case WM_COMMAND:
        do_cmd(wp);
        return 0;
    case WM_LBUTTONDOWN: {
        short x = (short)lp, y = (short)(lp >> 16), i;
        if (y < 27)
            for (i = 0; i < 3; i++)
                if (x >= tabx[i] && x < tabx[i + 1] && i != tab)
                    show_tab(i);
        return 0;
    }
    case WM_KEYDOWN:
        if (main_key(wp))
            return 0;
        break;
    case WM_SYSCHAR:
        if (sys_char(wp))
            return 0;
        break;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        if (ps.rcPaint.top < 30)        /* nur, was ungueltig ist         */
            draw_tabs(dc);
        if (tab == 2 && ps.rcPaint.top < ch_ - 22 && ps.rcPaint.bottom > 30)
            draw_perf(dc, &ps.rcPaint);
        if (ps.rcPaint.bottom > ch_ - 22)
            draw_status(dc, 1);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static HMENU make_menu(void)
{
    HMENU bar = GuiCreateMenu(), m;
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_NEW, "&Neuer Task...");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_EXIT, "Task-Manager &beenden");
    GuiAppendMenu(bar, MF_POPUP, m, "&Datei");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_REFRESH, "&Aktualisieren\tF5");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_SPD0 + 0, "&Hoch (0,5 s)");
    GuiAppendMenu(m, MF_STRING | MF_CHECKED, ID_SPD0 + 1, "&Normal (1 s)");
    GuiAppendMenu(m, MF_STRING, ID_SPD0 + 2, "Nie&drig (4 s)");
    GuiAppendMenu(m, MF_STRING, ID_SPD0 + 3, "An&gehalten");
    mspeed = m;
    GuiAppendMenu(bar, MF_POPUP, m, "&Ansicht");
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_TASKMGR, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(bar, MF_POPUP, m, "&Hilfe");
    return bar;
}

#ifndef FAPI32
static HWND find_cls(const char *c)
{
    HWND w;
    char cn[16];
    for (w = GuiGetWindow(GuiGetWindow(GuiGetDesktopWindow(), GW_CHILD), GW_HWNDFIRST);
         w; w = GuiGetWindow(w, GW_HWNDNEXT))
        if (GuiGetClassName(w, cn, sizeof(cn)) && same(cn, c))
            return w;
    return 0;
}

/* ---- Strg+Alt+Entf (TASKMGR /C): wie die Sicherheitsabfrage von NT ---- */
#define ID_CTM      301
#define ID_CBOOT    302
#define ID_COFF     303
#define ID_CCANCEL  304
static HWND hsec;
static unsigned char tm_off;            /* Richtlinie DisableTaskMgr      */

/* alle fragen (Word: speichern?), dann Neustart/Ausschalten; lehnt ein
   Programm ab, bleibt alles, wie es ist */
static void sec_cmd(WORD id)
{
    if (id == ID_CTM) {
        if (tm_off)                     /* Knopf ist grau                */
            return;
        GuiDestroyWindow(hsec);
        GuiWinExec("TASKMGR.EXE", SW_SHOWNORMAL);
        return;
    }
    if (id == ID_CBOOT || id == ID_COFF) {
        GuiShowWindow(hsec, SW_HIDE);
        if (GuiExitWindowsRc(id == ID_CBOOT ? EW_REBOOTSYSTEM : EW_ATDOS_POWEROFF))
            return;                     /* GUI endet, Kernel faehrt herunter */
        GuiMessageBox(0, "Ein Programm hat das Beenden abgelehnt.", "AT-DOS",
                      MB_OK | MB_ICONINFORMATION);
    }
    GuiDestroyWindow(hsec);
}

static long secproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    RECT r;
    switch (m) {
    case WM_COMMAND:
        sec_cmd(wp);
        return 0;
    case WM_SYSCHAR:
        wp |= 0x20;
        if (wp == 't') sec_cmd(ID_CTM);
        else if (wp == 'n') sec_cmd(ID_CBOOT);
        else if (wp == 'h') sec_cmd(ID_COFF);
        else break;
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            sec_cmd(ID_CCANCEL);
            return 0;
        }
        break;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        r.top = 16; r.bottom = 56;
        GuiSetBkMode(dc, TRANSPARENT);
        GuiDrawTextB(dc, "Strg+Alt+Entf: Was m\xF6" "chten Sie tun?\n"
                     "(Nochmals Strg+Alt+Entf: sofort neu starten)", -1, &r,
                     DT_CENTER | DT_NOPREFIX);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void sec_main(void)
{
    static const char *bt[4] = { "&Task-Manager", "&Neu starten", "&Herunterfahren", "Abbrechen" };
    short i, w = 4 * 124 + 3 * 8 + 34, x = (GuiGetSystemMetrics(SM_CXSCREEN) - w) / 2;
    HWND b = 0;
    GuiRegisterClass("TmSec", secproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hsec = GuiCreateWindow(WS_EX_TOPMOST, "TmSec", "AT-DOS-Sicherheit",
                           WS_POPUP | WS_CAPTION | WS_DLGFRAME,
                           x, (GuiGetSystemMetrics(SM_CYSCREEN) - 140) / 2, w, 140, 0, 0, 0);
    for (i = 0; i < 4; i++)
        b = GuiCreateWindow(0, "BUTTON", bt[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            14 + i * 132, 70, 124, 26, hsec, (HMENU)(ID_CTM + i), 0);
    if (tm_off)
        GuiEnableWindow(GuiGetDlgItem(hsec, ID_CTM), 0);
    GuiShowWindow(hsec, SW_SHOWNORMAL);
    GuiUpdateWindow(hsec);
    GuiSetFocus(hsec);
    (void)b;
    GuiRun();
}

/* TASKMGR /Q: der Kernel faehrt herunter (SHUTDOWN, Strg+Alt+Entf mit
   haengender Oberflaeche ...), GUI.EXE hat ihn angehalten und laesst hier
   alle Programme fragen; lehnt eines ab, entscheidet der Benutzer */
static void quit_main(void)
{
    while (!GuiExitWindowsRc(0))
        if (GuiMessageBox(0, "Ein Programm m\xF6" "chte nicht beendet werden, das System "
                          "f\xE4hrt aber herunter.\n\nErneut fragen (Ja) oder ohne "
                          "Speichern beenden (Nein)?", "AT-DOS",
                          MB_YESNO | MB_ICONQUESTION) != IDYES) {
            GuiExitWindowsRc(EW_ATDOS_FORCE);
            break;
        }
}

#endif

void main(void)
{
    short i;
    static const char *bt[3] = { "Task &beenden", "&Wechseln zu", "&Neuer Task..." };
    static const WORD bid[3] = { ID_END, ID_SWITCH, ID_NEW };
#ifndef FAPI32
    static char arg[FAPI_ARGLEN];
    short mode = 0;
#endif
#ifdef FAPI32
    static struct gtask g;
#else
    HWND old = 0;
#endif
    if (!GuiInit("TASKMGR")) {
        puts("TASKMGR l\x84uft nur in der Oberfl\x84" "che (GUI), sonst TASKMAN.\r\n");
        DosExit(1);
    }
#ifdef FAPI32
    for (i = 0; GuiTaskInfo(i, &g); i++)        /* schon offen: nach vorn */
        if (g.used && s_same(g.name)) {
            GuiTaskSwitch(i);
            GuiTerm();
            DosExit(0);
        }
#else
    DosGetArgs(arg);
    for (i = 0; arg[i]; i++)
        if (arg[i] == '/' && (arg[i + 1] | 0x20) == 'c')
            mode = 1;
        else if (arg[i] == '/' && (arg[i + 1] | 0x20) == 'q')
            mode = 2;
    if (mode == 2)
        quit_main();
    /* Gruppenrichtlinie wie NT: Task-Manager gesperrt, Sicherheitsdialog
       (/C) und Herunterfahren (/Q) bleiben */
    tm_off = pol_dword("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion"
                       "\\Policies\\System", "DisableTaskMgr", 0) != 0;
    if (tm_off && !mode) {
        GuiMessageBox(0, "Der Task-Manager wurde vom Administrator deaktiviert.",
                      "Task-Manager", MB_OK | MB_ICONHAND);
        GuiTerm();
        DosExit(1);
    }
    if (mode) {
        if (mode == 1 && !(old = find_cls("TmSec")))
            sec_main();
        else if (old) {
            GuiSetActiveWindow(old);
            GuiBringWindowToTop(old);
        }
        GuiTerm();
        DosExit(0);
    }
    /* schon offen: nach vorn holen (Strg+Umschalt+Esc zweimal) */
    if ((old = find_cls("TaskMgr")) != 0) {
        if (GuiIsIconic(old))
            GuiOpenIcon(old);
        GuiSetActiveWindow(old);
        GuiBringWindowToTop(old);
        GuiTerm();
        DosExit(0);
    }
#endif
    sample();
    gdi_init();
    GuiRegisterClass("TaskMgr", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("TmList", listproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    hmain = GuiCreateWindow(WS_EX_TOPMOST, "TaskMgr", "Task-Manager", WS_OVERLAPPEDWINDOW,
                            90, 40, 482, 420, 0, make_menu(), 0);
    hlist = GuiCreateWindow(0, "TmList", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL,
                            12, 34, 400, 200, hmain, (HMENU)ID_LIST, 0);
    for (i = 0; i < 3; i++)
        hbtn[i] = GuiCreateWindow(0, "BUTTON", bt[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  0, 0, 100, 24, hmain, (HMENU)bid[i], 0);
    show_tab(0);
    timer_set();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
