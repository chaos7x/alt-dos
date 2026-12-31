/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - USER fuer Win16-Programme: Fenster, Nachrichten, Eingabe,
 * Rahmen (CUA-Stil, eigener Entwurf), Knoepfe, MessageBox.
 *
 * Nachrichten: je Task eine Schlange (krnl.c struct wtask). WM_PAINT und
 * WM_TIMER entstehen beim Abholen wie unter Windows. Eine Fensterprozedur
 * laeuft immer im Task, dem das Fenster gehoert (auf dessen Stapel - Win16-
 * Programme setzen SS = DS voraus); SendMessage an einen anderen Task geht
 * ueber die Hauptschleife (Task wechselt hin und zurueck).
 *
 * Bedienung wie CUA: Ziehen an der Titelleiste verschiebt (Umriss), Klick
 * holt nach vorn, Doppelklick auf das Systemfeld und Alt+F4 schliessen.
 */
#include "gui.h"
#include "journal.h"
/* Merker, die WIN16.DLL setzt und die Oberflaeche bei jeder Nachricht
   liest (Haken u16x.c, OLE oleip.c/olerpc.c) */
WORD __far hk_cwp;                      /* WH_CALLWNDPROC-Haken angemeldet */
WORD __far hk_jr;                       /* WH_JOURNALPLAYBACK angemeldet */
BYTE __far hk_cwp_skip;                 /* DispatchMessage: kein Haken   */
WORD __far nip;                         /* In-Place-Rahmen (oleip.c)     */
BYTE __far ole_xpend[NWT];              /* offene Querrufe je Task (olerpc.c) */

struct wnd FAR *ww;
WORD ww_n, ww_top;
WORD ltx_sel, wx_sel;
/* Desktop-Fenster wie Windows 3.1 (in WfW 3.11 gemessen: IsWindow,
   sichtbar, GetParent 0, Klasse "#32769", GCW_ATOM 8001h, GWL_WNDPROC
   ungleich 0): eigener Griff hinter den Plaetzen von ww[], wptr() gibt
   dafuer 0 - ueberall, wo 0 "Bildschirm" heisst, gilt er so weiter;
   die Abfragen unten kennen ihn einzeln (WNeko laeuft auf dem Desktop) */
HWND desktop = (HWND)(0x4000u + (NWMAX << 2));
BOOL API UnionRect(LPRECT d, const RECT FAR *a, const RECT FAR *b);
static WNDPROC desk_proc;               /* GWL_WNDPROC (0: DefWindowProc) */
static DWORD desk_style = 0x96000000UL; /* WS_POPUP|VISIBLE|CLIPSIBLINGS|CLIPCHILDREN */
static WORD zmax;
/* need_paint/need_ncpaint irgendwo: 1 = Suche noetig, 2 = seit der letzten
   Suche nichts Neues, nur Programme haben ihr WM_PAINT noch nicht geholt */
BYTE pend_any = 1;
static short pw_i = -1;                 /* paint_win: letzter Treffer (nur bei 2) */
static WORD pend_gen;                   /* win_gen bei der letzten Zaehlung (pend_pt)  */
static WORD pend_pt = 0xFFFF;           /* Tasks mit need_paint (Bit t, 15 = GUI); */
                                        /* Obermenge, jede Runde neu gezaehlt   */
static HWND active, focus, capture;

/* ---- Klassen ------------------------------------------------------- */
#define NCLS 96                 /* Klassen am Anfang; die Tabelle waechst
                                   (cl_grow in user2.c). Fest 96 fuer alle
                                   Programme reichte nicht fuer Word 6,
                                   Excel 5 und PowerPoint 4 zusammen     */
#define CXN  16                 /* gespeicherte Klassenbytes je Klasse  */
struct wcls {
    BYTE used, internal;
    char name[48];              /* Word 6: "bosa_sdm_Microsoft Word 6.0" */
    WNDPROC proc;
    WORD style, hinst, cbwnd;
    HBRUSH bg;
    LPCSTR menu;                /* Menuename aus WNDCLASS           */
    WORD icon;                  /* hIcon aus WNDCLASS               */
    WORD cursor;                /* hCursor aus WNDCLASS (cursor.c)  */
    WORD cbcls;                 /* cbClsExtra                       */
    BYTE cx[CXN];               /* Klassenbytes (Get/SetClassWord >= 0) */
    char mname[32];             /* Menuename als Text (cls_menu)         */
};
static struct wcls FAR *cl;     /* cl_n Plaetze in eigenem Segment (DGROUP voll) */
static short cl_n = NCLS;

static DWORD syscol[21] = {
    0xC0C0C0UL, 0xA56E3AUL, 0x800000UL, 0xFFFFFFUL,   /* Desktop 58 110 165 */ 0xFFFFFFUL, 0xFFFFFFUL,
    0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
    0xC0C0C0UL, 0x800000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
    0x000000UL, 0x000000UL, 0xFFFFFFUL
};
#define C_DESK   1
#define C_ACAP   2
#define C_ICAP   3
#define C_FRAME  6
#define C_CAPTXT 9
#define C_BTN    15
#define C_SHADOW 16
#define C_BTNTXT 18
#define C_HILITE 20
DWORD GetSysColor_c(WORD i) { return i < 21 ? syscol[i] : 0; }
static BYTE sc(WORD i) { return rgb2c(GetSysColor_c(i)); }
BYTE desk_chg(BYTE neu);                /* user2.c                       */

#define WS_CHILD        0x40000000UL
#define WS_CLIPCHILDREN 0x02000000UL
#define WS_CLIPSIBLINGS 0x04000000UL
#define WS_POPUP        0x80000000UL
#define WS_VISIBLE      0x10000000UL
#define WS_DISABLED     0x08000000UL
#define WS_CAPTION      0x00C00000UL
#define WS_BORDER       0x00800000UL
#define WS_DLGFRAME     0x00400000UL
#define WS_SYSMENU      0x00080000UL
#define WS_THICKFRAME   0x00040000UL
#define WS_MINIMIZEBOX  0x00020000UL
#define WS_MAXIMIZEBOX  0x00010000UL
#define WS_MINIMIZE     0x20000000UL
#define WS_MAXIMIZE     0x01000000UL
#define WS_VSCROLL      0x00200000UL
#define WS_HSCROLL      0x00100000UL

#define WM_CREATE       0x0001
#define WM_DESTROY      0x0002
#define WM_MOVE         0x0003
#define WM_SIZE         0x0005
#define WM_ACTIVATE     0x0006
#define WM_SETFOCUS     0x0007
#define WM_KILLFOCUS    0x0008
#define WM_SETTEXT      0x000C
#define WM_GETTEXT      0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT        0x000F
#define WM_CLOSE        0x0010
#define WM_QUIT         0x0012
#define WM_ERASEBKGND   0x0014
#define WM_SHOWWINDOW   0x0018
#define WM_NCCREATE     0x0081
#define WM_NCDESTROY    0x0082
#define WM_KEYDOWN      0x0100
#define WM_KEYUP        0x0101
#define WM_CHAR         0x0102
#define WM_SYSKEYDOWN   0x0104
#define WM_COMMAND      0x0111
#define WM_SYSCOMMAND   0x0112
#define WM_TIMER        0x0113
#define WM_MOUSEMOVE    0x0200
#define WM_LBUTTONDOWN  0x0201
#define WM_LBUTTONUP    0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN  0x0204
#define WM_RBUTTONUP    0x0205
#define WM_SYSCHAR      0x0106
#define WM_HSCROLL      0x0114
#define WM_VSCROLL      0x0115
#define SC_CLOSE        0xF060
#define SC_SIZE         0xF000
#define SC_MOVE         0xF010
#define SC_MINIMIZE     0xF020
#define SC_MAXIMIZE     0xF030
#define SC_NEXTWINDOW   0xF040
#define SC_TASKLIST     0xF130
#define SC_RESTORE      0xF120
#define SC_MOUSEMENU    0xF090
#define SC_KEYMENU      0xF100

struct wnd FAR *wptr(HWND h)
{
    WORD i = WI(h);
    if (h < 0x4000u || i >= ww_top || !ww[i].used || HW(i) != h)
        return 0;
    return &ww[i];
}

static void rset(RECT FAR *r, short l, short t, short rr, short b)
{
    r->left = l; r->top = t; r->right = rr; r->bottom = b;
}
static int rhit(const RECT FAR *r, short x, short y)
{
    return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}
static int rover(const RECT FAR *a, const RECT FAR *b)
{
    return a->left < b->right && b->left < a->right &&
           a->top < b->bottom && b->top < a->bottom;
}

short wnd_border(struct wnd FAR *w)
{
    if (w->style & WS_THICKFRAME) return dsk_bw;
    if (w->style & WS_DLGFRAME) return 3;
    if (w->style & WS_BORDER) return w->b3 ? 2 : 1;
    return 0;
}

/* Arbeitsbereich aus dem Fensterrechteck nach dem Stil (auch fuer
   WM_NCCALCSIZE: PROGMAN rechnet so die Bildlaufleisten seiner Gruppen) */
static void nc_calc(struct wnd FAR *w, RECT FAR *r)
{
    short b = wnd_border(w);
    if (w->style & WS_MINIMIZE) {               /* Symbol: kein Client   */
        r->right = r->left;
        r->bottom = r->top;
        return;
    }
    r->left += b; r->right -= b;
    r->top += b; r->bottom -= b;
    if ((w->style & WS_CAPTION) == WS_CAPTION)
        r->top += CAPH;
    if (w->menu && !(w->style & WS_CHILD))
        r->top += MENUH;
    /* zu klein fuer den Rahmen (R_MSG USER.Klein): Windows laesst die
       Breite negativ werden, nur die Hoehe nicht. Delphi 1.0 legt die Liste
       im Objektinspektor mit 0 x 0 an und teilt danach die Spalten */
    if ((w->style & WS_VSCROLL) && r->right > r->left)
        r->right -= SBW;
    if ((w->style & WS_HSCROLL) && r->bottom - r->top > SBW)
        r->bottom -= SBW;
    if (r->right < r->left && ((w->style & WS_THICKFRAME) ||
        gui_code(SELOF((void FAR *)w->proc))))
        r->right = r->left;                     /* eigene Fenster: wie bisher */
    if (r->bottom < r->top) r->bottom = r->top;
}
/* Arbeitsbereich neu: Fenster mit eigener Prozedur des Programms fragen
   wie Windows per WM_NCCALCSIZE (Rechteck in Koordinaten des Eltern-
   fensters), DefWindowProc rechnet nach dem Stil. PowerPoint 4 nimmt den
   Rahmen seiner angedockten Symbolleisten so weg - ohne die Frage
   schrumpften Leiste und Halter gegenseitig, bis der Stapel ueberlief */
static BYTE cc_scr;                     /* beim Anlegen: Bildkoordinaten */
static void calc_client(struct wnd FAR *w)
{
    HWND h = HW(w - ww);
    struct wnd FAR *p;
    BYTE scr = cc_scr;
    short ox, oy;
    RECT ncq;                           /* auf dem Stapel wie Windows    */
    win_gen++;
    cc_scr = 0;
    /* eigene Prozedur der GUI, oder aus der Hauptschleife (Ziehen mit der
       Maus, cur_task < 0): dort stellte send_msg die Frage nur in die
       Warteschlange und lieferte 0 - der Arbeitsbereich blieb das ganze
       Fenster (Rahmen und Menue uebermalt, Titel nicht mehr greifbar).
       Dann nach dem Stil rechnen */
    if (gui_code(SELOF((void FAR *)w->proc)) ||
        (!w->internal && w->task != cur_task && (cur_task < 0 || w->task < 0))) {
        w->cr = w->wr;
        nc_calc(w, &w->cr);
        return;
    }
    p = (w->style & WS_CHILD) && !scr ? wptr(w->parent) : 0;
    ox = p ? p->cr.left : 0;
    oy = p ? p->cr.top : 0;
    ncq = w->wr;
    ncq.left -= ox; ncq.right -= ox; ncq.top -= oy; ncq.bottom -= oy;
    send_msg(h, 0x0083, 0, (DWORD)(RECT FAR *)&ncq);
    if ((w = wptr(h)) == 0)
        return;
    w->cr = ncq;
    w->cr.left += ox; w->cr.right += ox; w->cr.top += oy; w->cr.bottom += oy;
}

static struct wnd FAR *top_of(struct wnd FAR *w)
{
    while (w && (w->style & WS_CHILD) && w->parent)
        w = wptr(w->parent);
    return w;
}

/* Clipping: Bereich ohne die Fenster darueber */
void clip_sub(struct clip FAR *c, const RECT FAR *s)
{
    static struct clip __far o;         /* fern: spart Stapel (NCLIP 48) */
    short i, n = c->n;
    for (i = 0; i < n && !rover(&c->r[i], s); i++)
        ;                               /* meist deckt s gar nichts ab   */
    if (i == n)
        return;
    o.n = n;
    fmemcpy(&o.r[i], &c->r[i], (n - i) * sizeof(RECT));
    c->n = i;
    for (; i < o.n; i++) {
        RECT r = o.r[i], p;
        if (!rover(&r, s)) {
            if (c->n < NCLIP) c->r[c->n++] = r;
            continue;
        }
        if (s->top > r.top) {
            rset(&p, r.left, r.top, r.right, s->top);
            if (c->n < NCLIP) c->r[c->n++] = p;
        }
        if (s->bottom < r.bottom) {
            rset(&p, r.left, s->bottom, r.right, r.bottom);
            if (c->n < NCLIP) c->r[c->n++] = p;
        }
        {
            short t = s->top > r.top ? s->top : r.top;
            short b = s->bottom < r.bottom ? s->bottom : r.bottom;
            if (s->left > r.left) {
                rset(&p, r.left, t, s->left, b);
                if (c->n < NCLIP) c->r[c->n++] = p;
            }
            if (s->right < r.right) {
                rset(&p, s->right, t, r.right, b);
                if (c->n < NCLIP) c->r[c->n++] = p;
            }
        }
    }
}

void clip_and(struct clip FAR *c, const RECT FAR *r);
static HWND cc_over;            /* WS_CLIPCHILDREN, aber zu viele Kinder: der
                                   Grund lief ueber ihre Raender (BeginPaint
                                   zeichnet sie neu; PIFEDIT) */

/* Suchen in der Fenstertabelle (286: Schleife in C kostete je Platz das
   Fuenffache): wkid = naechstes Kind von me ab Platz i, wup = naechstes
   sichtbares Fenster mit Rang ueber z; ww_top, wenn keins mehr da ist.
   Versatz von used 0, visible 1, parent 6, z 82, Groesse 122 fest im Code */
#define OFS(m) ((WORD)&((struct wnd *)0)->m)
typedef char wnd_ofs_ok[sizeof(struct wnd) == 122 && OFS(used) == 0 && OFS(visible) == 1 &&
                        OFS(parent) == 6 && OFS(z) == 82 ? 1 : -1];
WORD wscan_up(struct wnd FAR *w, WORD z, WORD n);
#pragma aux wscan_up = "jcxz e" \
    "l: cmp es:[bx+82],ax" "jbe x" "cmp byte ptr es:[bx],0" "je x" \
    "cmp byte ptr es:[bx+1],0" "jne e" \
    "x: add bx,122" "loop l" "e:" \
    parm [es bx] [ax] [cx] value [cx] modify exact [bx cx];
static short wkid(HWND me, short i)
{
    return ww_top - wscan_kid(&ww[i], me, ww_top - i);
}

/* Liegt Geschwister o ueber p? Sonst entscheidet der Rang (wer spaeter
   angelegt ist, zeichnet zuletzt). WS_CLIPSIBLINGS schneidet dagegen wie
   unter Windows alles heraus, was in der Liste davor steht: MFC 4 legt den
   Anfasser-Rahmen (COleResizeBar) als letztes Kind ueber die ganze Flaeche
   eines In-Place-Rahmens - er verdeckte die Ansicht des Servers */
static int sib_over(struct wnd FAR *o, struct wnd FAR *p, WORD pz)
{
    if (o->z > pz)
        return !(o->style & WS_CLIPSIBLINGS) || o->zl < p->zl;
    return (p->style & WS_CLIPSIBLINGS) && o->zl < p->zl;
}

struct ulim __far ulim;                 /* gui.h                          */
void clip_window(HWND h, int client, struct clip FAR *c)
{
    struct wnd FAR *w = wptr(h), FAR *t, FAR *p;
    short i, top = ww_top;
    c->n = 1;
    rset(&c->r[0], 0, 0, SCR_W, SCR_H);
    if (!w)                                     /* Bildschirm (Desktop) */
        return;
    if (!w->visible) {
        c->n = 0;
        return;
    }
    if (ulim.lk && (h == ulim.lk || IsChild(ulim.lk, h))) {     /* LockWindowUpdate */
        ulim.lk_used = 1;
        c->n = 0;
        return;
    }
    c->r[0] = client ? w->cr : w->wr;
    /* nur der Bildschirm: was ueber den Rand ragt, landete sonst auf der
       anderen Seite (Notepad nach rechts hinausgezogen - seine
       Bildlaufleiste erschien links) */
    if (c->r[0].left < 0) c->r[0].left = 0;
    if (c->r[0].top < 0) c->r[0].top = 0;
    if (c->r[0].right > SCR_W) c->r[0].right = SCR_W;
    if (c->r[0].bottom > SCR_H) c->r[0].bottom = SCR_H;
    if (c->r[0].left >= c->r[0].right || c->r[0].top >= c->r[0].bottom) {
        c->n = 0;
        return;
    }
    for (p = w; (p->style & WS_CHILD) && p->parent; ) {
        struct wnd FAR *q = wptr(p->parent);
        HWND pp = p->parent;            /* fest je Ebene: nicht je Fenster */
        WORD pz = p->z;                 /* ueber den fernen Zeiger lesen   */
        RECT pr;
        if (!q)
            break;
        pr = p->wr;
        /* Geschwister mit hoeherem Rang liegen darueber - ausser
           Rahmen-Statics (SS_BLACKFRAME..SS_WHITEFRAME): sie zeichnen nur
           ihren Rand (PowerPoint 4 legt einen ueber die AutoLayout-Auswahl
           in "Neue Folie" und unterklasst ihn - die Auswahl blieb sonst
           ganz weggeschnitten) und Gruppenrahmen (BS_GROUPBOX): das
           Office-4.2c-Setup legt "Verzeichnis aendern..." vor den Rahmen
           "Verzeichnis:", der Knopf blieb unsichtbar */
        for (i = 0; (i = wkid(pp, i)) < top; i++) {
            struct wnd FAR *o = &ww[i];
            if (o->visible &&
                (o->style & WS_CHILD) && o != p && rover(&o->wr, &pr) &&
                sib_over(o, p, pz) &&
                !(o->cls == 2 && (WORD)(o->style & 0x1F) >= 7 &&
                  (WORD)(o->style & 0x1F) <= 9) &&
                !(o->cls == 1 && (o->style & 0x0F) == 7))
                clip_sub(c, &o->wr);
        }
        p = q;
        /* Kinder eines Fensters als Symbol sind nicht zu sehen (wie
           Windows); sie liegen noch, um die Lage des Symbols verschoben,
           unter ihm (22.12.2026) */
        if (!p->visible || (p->style & WS_MINIMIZE)) {
            c->n = 0;
            return;
        }
        clip_and(c, &p->cr);
    }
    t = top_of(w);
    {
    WORD tz = t->z;
    for (i = 0; (i = top - wscan_up(&ww[i], tz, top - i)) < top; i++) {
        struct wnd FAR *o = &ww[i];
        if ((o->style & WS_CHILD) || o == t)
            continue;
        clip_sub(c, &o->wr);
    }
    }
    /* WS_CLIPCHILDREN: nicht unter die eigenen Kinder zeichnen - die
       zeichnen sich selbst (vorher fuellte z. B. die Shell den Hinter-
       grund von Rahmen, MDI-Client und Gruppe uebereinander). Wird die
       Liste zu lang, bleibt es beim alten Bereich (lieber doppelt als
       Loecher - clip_sub laesst sonst Stuecke fallen). Nicht als Symbol:
       die Kinder sind dann unsichtbar, liegen aber noch unter dem Symbol
       (Access 2.0: Leistenhalter schnitt die Beschriftung weg, dort blieb
       die alte Statuszeile stehen; 86Box, 22.12.2026) */
    if ((w->style & WS_CLIPCHILDREN) && c->n && !(w->style & WS_MINIMIZE)) {
        static struct clip __far k;
        short j;
        HWND me = HW(w - ww);
        fmemcpy(&k, c, 2 + c->n * sizeof(RECT));
        for (i = 0; (i = wkid(me, i)) < top; i++) {
            struct wnd FAR *o = &ww[i];
            RECT q;
            if (!o->visible || !(o->style & WS_CHILD))
                continue;
            /* ein Kind deckt nur, was im Arbeitsbereich liegt (wie
               Windows) - Access legt Leistenhalter und Leiste eine Zeile
               ueber den Arbeitsbereich: Trennlinie der Menueleiste und
               Rand des Halters blieben sonst ungezeichnet (22.12.2026) */
            q = o->wr;
            if (q.left < w->cr.left) q.left = w->cr.left;
            if (q.top < w->cr.top) q.top = w->cr.top;
            if (q.right > w->cr.right) q.right = w->cr.right;
            if (q.bottom > w->cr.bottom) q.bottom = w->cr.bottom;
            for (j = 0; j < k.n && !rover(&k.r[j], &q); j++)
                ;
            if (j == k.n)
                continue;
            clip_sub((struct clip FAR *)&k, &q);
            if (k.n >= NCLIP) {
                cc_over = me;           /* zeichnet ueber die Kinder     */
                return;
            }
        }
        fmemcpy(c, &k, 2 + k.n * sizeof(RECT));
        if (cc_over == me)
            cc_over = 0;
    }
}

WORD win_gen = 1;                       /* Stand der Fensterlagen (DC-Clip) */
/* ---- Zeichnen des Rahmens ------------------------------------------- */
void dc_rawfill(HDC h, short x0, short y0, short x1, short y1, BYTE c);
void dc_rawtext(HDC h, short x, short y, LPCSTR s, WORD n, BYTE fg);
void dc_fillrect(HDC h, const RECT FAR *r, HBRUSH b);
void dc_invert(HDC h, const RECT FAR *r);

void ui_bevel(HDC dc, short l, short t, short r, short b, int down)
{
    BYTE hi = sc(C_HILITE), sh = sc(C_SHADOW), bk = 0;
    dc_rawfill(dc, l, t, r, b, sc(C_BTN));
    dc_rawfill(dc, l, t, r, t + 1, down ? sh : hi);
    dc_rawfill(dc, l, t, l + 1, b, down ? sh : hi);
    dc_rawfill(dc, l, b - 1, r, b, down ? hi : bk);
    dc_rawfill(dc, r - 1, t, r, b, down ? hi : bk);
    if (!down) {
        dc_rawfill(dc, l + 1, b - 2, r - 1, b - 1, sh);
        dc_rawfill(dc, r - 2, t + 1, r - 1, b - 1, sh);
    }
}

/* Bildlaufleiste: Klick, Wiederholen beim Halten, Schieber ziehen; pos =
   gezogene Lage. sb[v][2] bleibt dabei die alte, bis das Programm
   SetScrollPos ruft; GetScrollPos meldet waehrenddessen die gezogene
   (sbz_*, Windows 3.1, R_US2 "Bildlauf.Zug*") */
static struct { HWND h; BYTE v, code, drag, ctl; short off, pos; DWORD next; } sbm;
static HWND sbz_h;
static short __far sbz_pos;
static BYTE __far sbz_v;
/* Bildlaufleisten im Rahmen: Lage des Schiebers */
static short sb_thumb(struct wnd FAR *w, int v, short len)
{
    short FAR *s = w->sb[v];
    long r = (long)s[1] - s[0];
    if (len <= 0 || r <= 0)
        return 0;
    if (sbm.drag && sbm.v == v && sbm.h == HW(w - ww))
        return (short)(((long)sbm.pos - s[0]) * len / r);
    return (short)(((long)s[2] - s[0]) * len / r);
}
static void arrow(HDC dc, short x, short y, int dir, BYTE c)   /* 0 hoch 1 runter 2 links 3 rechts */
{
    short k;
    for (k = 0; k < 4; k++)
        switch (dir) {
        case 0: dc_rawfill(dc, x + 7 - k, y + 6 + k, x + 8 + k + 1, y + 7 + k, c); break;
        case 1: dc_rawfill(dc, x + 4 + k, y + 6 + k, x + 12 - k, y + 7 + k, c); break;
        case 2: dc_rawfill(dc, x + 6 + k, y + 7 - k, x + 7 + k, y + 9 + k, c); break;
        default: dc_rawfill(dc, x + 6 + k, y + 4 + k, x + 7 + k, y + 12 - k, c); break;
        }
}
/* Systembitmaps der Pfeile (OBM_UPARROW usw., auch gedrueckt D und
   gesperrt I) aus der Zeichnung der Bildlaufleisten */
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
HDC API CreateCompatibleDC(HDC h);
BOOL API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
/* weitere Systembitmaps (Word 6, Excel 5): Titelknoepfe wie in der
   eigenen Titelleiste, Systemfeld, Pfeile, Haekchen, Kontrollkaestchen.
   Masse nach der eigenen Oberflaeche, nicht nach Windows */
#define OBM_CLOSE       32754
#define OBM_CHECK       32760
#define OBM_CHECKBOXES  32759
#define OBM_MNARROW     32739
#define OBM_COMBO       32738
static void cbox(HDC dc, short x, short y, int kind, int st)
{                                       /* kind 0 Kaestchen 1 rund 2 dreifach */
    short k;
    BYTE in = (st & 2) ? sc(C_BTN) : 15;
    if (kind == 1) {                    /* rund: Kreis aus Zeilen       */
        static const BYTE rw[13] = { 4, 2, 1, 1, 0, 0, 0, 0, 0, 1, 1, 2, 4 };
        for (k = 0; k < 13; k++) {
            dc_rawfill(dc, x + rw[k], y + k, x + 13 - rw[k], y + k + 1, 0);
            if (k && k < 12)
                dc_rawfill(dc, x + rw[k] + 1, y + k, x + 12 - rw[k], y + k + 1, in);
        }
        if (st & 1)
            dc_rawfill(dc, x + 4, y + 4, x + 9, y + 9, 0);
        return;
    }
    dc_rawfill(dc, x, y, x + 13, y + 13, 0);
    dc_rawfill(dc, x + 1, y + 1, x + 12, y + 12, in);
    if (st & 1)                         /* Kreuz wie Windows 3.1        */
        for (k = 0; k < 9; k++) {
            BYTE c = kind == 2 ? sc(C_SHADOW) : 0;
            dc_rawfill(dc, x + 2 + k, y + 2 + k, x + 3 + k, y + 3 + k, c);
            dc_rawfill(dc, x + 10 - k, y + 2 + k, x + 11 - k, y + 3 + k, c);
        }
}
static HBITMAP sys_bitmap2(WORD id)
{
    HDC dc;
    HBITMAP b, o;
    short w, h, k, x, y;
    int cap = id >= 32744 && id <= 32749;   /* REDUCE..RESTORED      */
    if (cap) w = CAPH, h = CAPH - 1;    /* links ein schwarzer Strich   */
    else if (id == OBM_CLOSE) w = 2 * (CAPH - 1), h = CAPH - 1;
    else if (id == OBM_CHECK) w = h = 13;
    else if (id == OBM_CHECKBOXES) w = 4 * 13, h = 3 * 13;
    else if (id == OBM_MNARROW) w = 7, h = 11;
    else if (id == OBM_COMBO) w = 9, h = 6;
    else if (id == 32758) w = h = 5;            /* OBM_BTNCORNERS        */
    else if (id == 32761 || id == 32766) w = h = SBW;   /* OBM_BTSIZE/SIZE */
    else return 0;
    b = CreateBitmap(w, h, 1, 4, 0);
    dc = CreateCompatibleDC(0);
    if (!b || !dc) {
        if (dc) DeleteDC(dc);
        return b;
    }
    o = SelectObject(dc, b);
    dc_rawfill(dc, 0, 0, w, h, id == OBM_CHECKBOXES || id == OBM_CHECK || id == 32758 ? 15 : sc(C_BTN));
    if (cap) {
        int dn = id <= 32746, t = (id - 32744) % 3;     /* 0 RESTORE 1 ZOOM 2 REDUCE */
        short d = dn ? 1 : 0;
        dc_rawfill(dc, 0, 0, 1, h, 0);
        ui_bevel(dc, 1, 0, w, h, dn);
        for (k = 0; k < 4; k++)
            if (t == 2)                 /* Pfeil runter                 */
                dc_rawfill(dc, 7 + k + d, 7 + k + d, 14 - k + d, 8 + k + d, 0);
            else if (t == 1)            /* Pfeil hoch                   */
                dc_rawfill(dc, 10 - k + d, 7 + k + d, 11 + k + d, 8 + k + d, 0);
        if (!t)
            ui_updown(dc, 1 + d, d);
    } else if (id == OBM_CLOSE) {       /* Systemfeld: Fenster, MDI-Kind */
        ui_sysbar(dc, 0, 0, 0);         /* flach, das Kind kurz         */
        ui_sysbar(dc, CAPH - 1, 0, 1);
    } else if (id == OBM_CHECK) {
        for (k = 0; k < 4; k++)
            dc_rawfill(dc, 2 + k, 6 + k, 3 + k, 8 + k, 0);
        for (k = 0; k < 6; k++)
            dc_rawfill(dc, 6 + k, 8 - k, 7 + k, 10 - k, 0);
    } else if (id == OBM_CHECKBOXES) {
        for (y = 0; y < 3; y++)
            for (x = 0; x < 4; x++)
                cbox(dc, x * 13, y * 13, y, (x & 1) | ((x & 2) ? 2 : 0));
    } else if (id == 32758) {           /* Ecken: schwarz = ausserhalb  */
        dc_rawfill(dc, 0, 0, 2, 1, 0); dc_rawfill(dc, 0, 1, 1, 2, 0);
        dc_rawfill(dc, 3, 0, 5, 1, 0); dc_rawfill(dc, 4, 1, 5, 2, 0);
        dc_rawfill(dc, 0, 4, 2, 5, 0); dc_rawfill(dc, 0, 3, 1, 4, 0);
        dc_rawfill(dc, 3, 4, 5, 5, 0); dc_rawfill(dc, 4, 3, 5, 4, 0);
    } else if (id == 32761 || id == 32766) {    /* Groessenfeld: Schraegen */
        for (k = 3; k < SBW; k += 4)
            for (x = k; x < SBW; x++) {
                dc_rawfill(dc, x, SBW - 1 - (x - k), x + 1, SBW - (x - k), sc(C_SHADOW));
                if (x + 1 < SBW)
                    dc_rawfill(dc, x + 1, SBW - 1 - (x - k), x + 2, SBW - (x - k), 15);
            }
    } else if (id == OBM_MNARROW) {
        for (k = 0; k < 4; k++)
            dc_rawfill(dc, 2 + k, 2 + k, 3 + k, 9 - k, 0);
    } else {                            /* OBM_COMBO                    */
        for (k = 0; k < 4; k++)
            dc_rawfill(dc, 1 + k, 1 + k, 8 - k, 2 + k, 0);
    }
    SelectObject(dc, o);
    DeleteDC(dc);
    return b;
}
HBITMAP sys_bitmap(WORD id)
{
    static const BYTE dirs[4] = { 2, 3, 1, 0 };     /* LF RG DN UP      */
    HDC dc;
    HBITMAP b, o;
    int down = 0, dir;
    /* alte Namen (Windows 2.x/3.0): OBM_OLD_* wie die neuen */
    if (id == 32767) id = OBM_CLOSE;
    else if (id >= 32762 && id <= 32765) id -= 12;      /* Pfeile        */
    else if (id >= 32755 && id <= 32757) id -= 8;       /* REDUCE..      */
    if (id >= 32750 && id <= 32753) dir = dirs[id - 32750];
    else if (id >= 32740 && id <= 32743) dir = dirs[id - 32740], down = 1;
    else if (id >= 32734 && id <= 32737) dir = dirs[id - 32734];
    else return sys_bitmap2(id);
    b = CreateBitmap(SBW, SBW, 1, 4, 0);
    dc = CreateCompatibleDC(0);
    if (!b || !dc) {
        if (dc) DeleteDC(dc);
        return b;
    }
    o = SelectObject(dc, b);
    ui_bevel(dc, 0, 0, SBW, SBW, down);
    arrow(dc, down, down, dir, 0);
    SelectObject(dc, o);
    DeleteDC(dc);
    return b;
}
#define SBC(w, v, k) ((BYTE)(SBDIS(w, v) & (k) ? 8 : 0))        /* Pfeilfarbe */
static void sb_paint(HDC dc, struct wnd FAR *w)
{
    short l = w->cr.left, t = w->cr.top, r = w->cr.right, b = w->cr.bottom, p;
    if (w->style & WS_VSCROLL) {
        ui_bevel(dc, r, t, r + SBW, t + SBW, 0); arrow(dc, r, t, 0, SBC(w, 1, 1));
        ui_bevel(dc, r, b - SBW, r + SBW, b, 0); arrow(dc, r, b - SBW, 1, SBC(w, 1, 2));
        dc_rawfill(dc, r, t + SBW, r + SBW, b - SBW, 7);
        if (b - t > 3 * SBW && w->sb[1][1] > w->sb[1][0] && SBDIS(w, 1) != 3) {
            p = t + SBW + sb_thumb(w, 1, b - t - 3 * SBW);
            ui_bevel(dc, r, p, r + SBW, p + SBW, 0);
        }
    }
    if (w->style & WS_HSCROLL) {
        ui_bevel(dc, l, b, l + SBW, b + SBW, 0); arrow(dc, l, b, 2, SBC(w, 0, 1));
        ui_bevel(dc, r - SBW, b, r, b + SBW, 0); arrow(dc, r - SBW, b, 3, SBC(w, 0, 2));
        dc_rawfill(dc, l + SBW, b, r - SBW, b + SBW, 7);
        if (r - l > 3 * SBW && w->sb[0][1] > w->sb[0][0] && SBDIS(w, 0) != 3) {
            p = l + SBW + sb_thumb(w, 0, r - l - 3 * SBW);
            ui_bevel(dc, p, b, p + SBW, b + SBW, 0);
        }
    }
    if ((w->style & WS_VSCROLL) && (w->style & WS_HSCROLL))
        dc_rawfill(dc, r, b, r + SBW, b + SBW, sc(C_BTN));
}

static const RECT FAR *nc_clip;            /* user_paint_pending: Teilrahmen */
/* Hintergrund unter dem Aufklappmenue (wie CS_SAVEBITS): beim ersten
   Zeichnen des Menues gesichert, beim Schliessen zurueckkopiert. Zeichnet
   oder aendert sich darunter etwas, gilt die Sicherung nicht mehr. */
static HWND sb_h;
static WORD sb_sel;
static RECT sb_r;
WORD gdi_save(const RECT FAR *r, int back, WORD sel);
void gdi_unsave(WORD sel);
extern BYTE gdi_sbon;                   /* gdi.c: Ausgabe sammeln       */
extern HDC gdi_sbdc;
extern RECT gdi_sbr;
static void sb_drop(void)
{
    if (sb_h && sb_sel)
        gdi_unsave(sb_sel);
    sb_h = 0;
    sb_sel = 0;
    gdi_sbon = 0;
    gdi_sbdc = 0;
}
/* vor dem ersten Zeichnen des Menues w (Rahmen oder Inhalt, was zuerst
   kommt): Hintergrund sichern, wenn darunter nichts mehr aussteht */
static void sb_take(struct wnd FAR *w)
{
    short i;
    if (sb_h == HW(w - ww) || w->sbdone)
        return;
    w->sbdone = 1;
    sb_drop();
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *o = &ww[i];
        RECT u;
        if (!o->used || !o->visible || o == w || top_of(o) == w || !rover(&o->wr, &w->wr))
            continue;                           /* eigene Kinder: zeichnen gleich */
        if (o->need_ncpaint && !(w->wr.left >= o->cr.left && w->wr.right <= o->cr.right &&
                                 w->wr.top >= o->cr.top && w->wr.bottom <= o->cr.bottom))
            break;                              /* Rahmen darunter offen  */
        if (o->need_paint) {
            u = o->upd;
            u.left += o->cr.left; u.right += o->cr.left;
            u.top += o->cr.top; u.bottom += o->cr.top;
            if (rover(&u, &w->wr))
                break;                          /* Inhalt darunter offen  */
        }
    }
    if (i == ww_top && (sb_sel = gdi_save(&w->wr, 0, 0)) != 0) {
        sb_h = HW(w - ww);
        sb_r = w->wr;
        gdi_sbon = 1;
        gdi_sbdc = 0;
    }
}
/* Fenster, deren Hintergrund gesichert wird: das Aufklappmenue und wie
   Windows 3.1 oberste Fenster einer Klasse mit CS_SAVEBITS (0800h) -
   Access 2.0: Liste ODCombo, sie loescht den Formulargrund nicht selbst */
static int rsame(const RECT FAR *a, const RECT FAR *b)
{
    return a->left == b->left && a->top == b->top && a->right == b->right &&
           a->bottom == b->bottom;
}
static int sb_cls(struct wnd FAR *w)
{
    return w->cls == 4 || !(w->style & WS_CHILD) && w->cls && !cl[w->cls - 1].internal &&
           (cl[w->cls - 1].style & 0x0800);
}
HWND API WindowFromDC(HDC h);
/* gdi.c: DC dc hat seit der Sicherung im Rechteck r gezeichnet (Grenzen
   vor dem Ausschneiden wie Windows: GetDC unter die Liste verwirft,
   daneben nicht - R_MSG Expose.sb.getdc*) */
void sb_chk(HDC dc, const RECT FAR *r)
{
    HWND h = WindowFromDC(dc);
    struct wnd FAR *w = wptr(h);
    if (!sb_h || w && (h == sb_h || HW(top_of(w) - ww) == sb_h))
        return;
    if (rover(r, &sb_r))
        sb_drop();
}
static void sb_flush(void)              /* gesammelte Ausgabe pruefen    */
{
    HDC d = gdi_sbdc;
    gdi_sbdc = 0;
    if (d)
        sb_chk(d, &gdi_sbr);
}
static void sb_touch(struct wnd FAR *w, const RECT FAR *r)   /* r: Bildschirm */
{
    if (sb_h && HW(w - ww) != sb_h && HW(top_of(w) - ww) != sb_h   /* Kinder zeichnen */
        && r->left < sb_r.right && sb_r.left < r->right &&
        r->top < sb_r.bottom && sb_r.top < r->bottom)
        sb_drop();
}

/* WM_NCPAINT ans Programm (sized Bit 1: liegt schon in der Schlange) */
static void nc_post(struct wnd FAR *w)
{
    if (!(w->sized & 2) && w->task >= 0 && !gui_code(SELOF((void FAR *)w->proc))) {
        w->sized |= 2;
        post_msg(HW(w - ww), 0x0085, 1, 0);
    }
}
/* Rand, den nur das Programm kennt (WM_NCCALCSIZE liess mehr oder weniger
   uebrig als der Stil): StarOffice 4.0 zeichnet so Rahmen und kleinen Titel
   seiner schwebenden Fenster */
static int nc_own(struct wnd FAR *w)
{
    RECT r;
    if (w->style & WS_MINIMIZE)
        return 0;
    r = w->wr;
    nc_calc(w, &r);
    return r.top != w->cr.top || r.left != w->cr.left ||
           r.right != w->cr.right || r.bottom != w->cr.bottom;
}

short API ExcludeClipRect(HDC h, short l, short t, short r, short b);
static void nc_paint(struct wnd FAR *w)
{
    HDC dc;
    short b = wnd_border(w), l = w->wr.left, t = w->wr.top, r = w->wr.right, bt = w->wr.bottom;
    int act = top_of(w) && HW(top_of(w) - ww) == active;
    /* wie Windows 3.1 (R_USER KindTitel): Kinder ausser MDI sind inaktiv,
       bis WM_NCACTIVATE sie faerbt (Tabelle von Graph 5); oberste Fenster
       folgen dem aktiven, solange WM_NCACTIVATE nichts anderes sagt */
    if ((w->style & WS_CHILD) && mdi_is_kid(HW(w - ww)))
        act = act && mdi_kid_active(HW(w - ww));
    else if ((w->style & WS_CHILD) || (w->sized & NCA))
        act = (w->sized & NCA_ON) != 0;
    if (!w->visible || !b && (w->style & WS_CAPTION) != WS_CAPTION &&
        !(w->style & (WS_VSCROLL | WS_HSCROLL))) {
        /* ohne Rand, aber mit Titel: Windows schickt WM_NCPAINT immer -
           die Grafikleiste von WordStar fuer Windows zeichnet dann Rahmen
           und Titel in den Arbeitsbereich (27.12.2026) */
        if (w->visible && (w_text(w)[0] || nc_own(w)))
            nc_post(w);
        return;
    }
    dc = dc_get(HW(w - ww), 0, 0);
    if (!dc)
        return;
    if (nc_clip)                                /* nur der aufgedeckte Teil */
        dc_clip_update(dc, nc_clip);
    /* eigener Rand: unserer darf nicht in den Arbeitsbereich ragen (niedrige
       Titelleiste der Werkzeugleiste von App Studio, Visual C++ 1.5) */
    if (nc_own(w))
        ExcludeClipRect(dc, w->cr.left - l, w->cr.top - t, w->cr.right - l, w->cr.bottom - t);
    if (sb_cls(w))
        sb_take(w);
    if (w->style & WS_MINIMIZE) {               /* als Symbol            */
        icon_paint(dc, w, act);                 /* user2.c               */
        dc_release(dc);
        return;
    }
    if (b == 2 && w->b3)
        ui_sunk(dc, l, t, r, bt);
    else if (b) {
        dc_rawfill(dc, l, t, r, t + 1, sc(C_FRAME));
        dc_rawfill(dc, l, bt - 1, r, bt, sc(C_FRAME));
        dc_rawfill(dc, l, t, l + 1, bt, sc(C_FRAME));
        dc_rawfill(dc, r - 1, t, r, bt, sc(C_FRAME));
        if (b > 1) {
            BYTE c = act ? sc(10) : sc(11);
            dc_rawfill(dc, l + 1, t + 1, r - 1, t + b, c);
            dc_rawfill(dc, l + 1, bt - b, r - 1, bt - 1, c);
            dc_rawfill(dc, l + 1, t + 1, l + b, bt - 1, c);
            dc_rawfill(dc, r - b, t + 1, r - 1, bt - 1, c);
            if (w->style & WS_THICKFRAME) {    /* Eckmarken            */
                BYTE f = sc(C_FRAME);
                /* innere Linie wie Windows 3.1: schwarz, 2 grau, schwarz -
                   man sieht, wo der Ziehrand endet */
                dc_rawfill(dc, l + b - 1, t + b - 1, r - b + 1, t + b, f);
                dc_rawfill(dc, l + b - 1, bt - b, r - b + 1, bt - b + 1, f);
                dc_rawfill(dc, l + b - 1, t + b - 1, l + b, bt - b + 1, f);
                dc_rawfill(dc, r - b, t + b - 1, r - b + 1, bt - b + 1, f);
                dc_rawfill(dc, l, t + CAPH + b - 1, l + b, t + CAPH + b, f);
                dc_rawfill(dc, r - b, t + CAPH + b - 1, r, t + CAPH + b, f);
                dc_rawfill(dc, l, bt - CAPH - b, l + b, bt - CAPH - b + 1, f);
                dc_rawfill(dc, r - b, bt - CAPH - b, r, bt - CAPH - b + 1, f);
                dc_rawfill(dc, l + CAPH + b - 1, t, l + CAPH + b, t + b, f);
                dc_rawfill(dc, l + CAPH + b - 1, bt - b, l + CAPH + b, bt, f);
                dc_rawfill(dc, r - CAPH - b, t, r - CAPH - b + 1, t + b, f);
                dc_rawfill(dc, r - CAPH - b, bt - b, r - CAPH - b + 1, bt, f);
            }
        }
    }
    if ((w->style & WS_CAPTION) == WS_CAPTION) {
        short cl = l + b, ct = t + b, cr = r - b, cb = t + b + CAPH, n, tw;
        BYTE bg = act ? sc(C_ACAP) : sc(C_ICAP), fg = act ? sc(C_CAPTXT) : sc(19);
        dc_rawfill(dc, cl, ct, cr, cb - 1, bg);
        dc_rawfill(dc, cl, cb - 1, cr, cb, sc(C_FRAME));
        if (w->style & WS_SYSMENU) {           /* Systemfeld: Balken   */
            /* wie Windows 3.1: flach, Balken schwarz umrandet mit Schatten */
            dc_rawfill(dc, cl, ct, cl + CAPH - 1, cb - 1, sc(C_BTN));
            ui_sysbar(dc, cl, ct, (w->style & WS_CHILD) != 0);
            dc_rawfill(dc, cl + CAPH - 1, ct, cl + CAPH, cb - 1, sc(C_FRAME));
            cl += CAPH;
        }
        if (w->style & WS_MAXIMIZEBOX) {        /* Pfeil nach oben      */
            short x = cr - CAPH + 1, k;
            ui_bevel(dc, x, ct, cr, cb - 1, 0);
            if (w->style & WS_MAXIMIZE)         /* Wiederherstellen: beide */
                ui_updown(dc, x, ct);
            else
            for (k = 0; k < 4; k++)
                dc_rawfill(dc, x + 9 - k, ct + 7 + k, x + 10 + k, ct + 8 + k, 0);
            dc_rawfill(dc, x - 1, ct, x, cb - 1, sc(C_FRAME));
            cr = x - 1;
        }
        if (w->style & WS_MINIMIZEBOX) {        /* Pfeil nach unten     */
            short x = cr - CAPH + 1, k;
            ui_bevel(dc, x, ct, cr, cb - 1, 0);
            for (k = 0; k < 4; k++)
                dc_rawfill(dc, x + 6 + k, ct + 7 + k, x + 13 - k, ct + 8 + k, 0);
            dc_rawfill(dc, x - 1, ct, x, cb - 1, sc(C_FRAME));
            cr = x - 1;
        }
        n = fstrlen(w_text(w));
        tw = n * FONT_W;
        if (tw > cr - cl - 4) {
            n = (cr - cl - 4) / FONT_W;
            tw = n * FONT_W;
        }
        if (n > 0)
            dc_rawtext(dc, cl + (cr - cl - tw) / 2, ct + 2, w_text(w), n, fg);
    }
    if (w->menu && !(w->style & WS_CHILD))
        menu_bar_paint(dc, w);
    sb_paint(dc, w);
    dc_release(dc);
    /* Kindfenster mit Titelleiste und eigener Prozedur: danach wie Windows
       WM_NCPAINT ans Programm - Access zeichnet so die kleinen Titel
       seiner Feldlisten */
    if ((w->style & (WS_CHILD | WS_CAPTION)) == (WS_CHILD | WS_CAPTION) || nc_own(w))
        nc_post(w);
}

/* ---- Fensterverwaltung --------------------------------------------- */
static int task_win(struct wnd FAR *w) { return w->task; }
short API GetClipBox(HDC h, LPRECT r);
/* Eingebaute Fenster, die Code des Programms rufen (Dialog -> Dialog-
   prozedur, DDEML -> Rueckruf): aus einer anderen Task nur mit Task-
   wechsel, der Code des Programms nimmt DS = SS (StarOffice 4.0 stuerzte
   ab, WPWPRINT von WordPerfect 6.0 druckte nie) */
static int own_only(struct wnd FAR *w)
{
    return (w->cls == 6 || w->cls == 13) && w->task >= 0 && w->task != cur_task;
}

static void inval_kids(struct wnd FAR *w, const RECT FAR *s);
/* Rahmen nur im Bildschirmbereich s neu (wartet schon ein ganzer: der) */
static void nc_part(struct wnd FAR *w, const RECT FAR *s)
{
    sb_touch(w, s);
    pend_any = 1;
    if (!w->need_ncpaint) {
        w->need_ncpaint = 1;
        w->ncsub = 1;
        w->ncr = *s;
    } else if (w->ncsub) {
        if (s->left < w->ncr.left) w->ncr.left = s->left;
        if (s->top < w->ncr.top) w->ncr.top = s->top;
        if (s->right > w->ncr.right) w->ncr.right = s->right;
        if (s->bottom > w->ncr.bottom) w->ncr.bottom = s->bottom;
    }
}
static void invalidate(struct wnd FAR *w, const RECT FAR *r, int erase)
{
    RECT c;
    if (!w->visible)
        return;
    rset(&c, 0, 0, w->cr.right - w->cr.left, w->cr.bottom - w->cr.top);
    if (r) {
        if (r->left > c.left) c.left = r->left;
        if (r->top > c.top) c.top = r->top;
        if (r->right < c.right) c.right = r->right;
        if (r->bottom < c.bottom) c.bottom = r->bottom;
    }
    if (c.left >= c.right || c.top >= c.bottom)
        return;
    if (sb_h) {
        RECT q = c;
        q.left += w->cr.left; q.right += w->cr.left;
        q.top += w->cr.top; q.bottom += w->cr.top;
        sb_touch(w, &q);
    }
    if (!w->need_paint)
        w->upd = c;
    else {
        if (c.left < w->upd.left) w->upd.left = c.left;
        if (c.top < w->upd.top) w->upd.top = c.top;
        if (c.right > w->upd.right) w->upd.right = c.right;
        if (c.bottom > w->upd.bottom) w->upd.bottom = c.bottom;
    }
    w->need_paint = 1;
    pend_any = 1;
    pend_pt |= w->task >= 0 && w->task < 15 ? 1u << w->task : 0x8000u;
    if (erase) {
        w->erase = 1;
        /* der Hintergrund loescht auch die Kinder: neu zeichnen - nur
           soweit sie im neuen Bereich liegen (vorher ganz: ein Menue ueber
           einer Gruppe zog alle Symbole und Fenster darunter mit) */
        c.left += w->cr.left; c.right += w->cr.left;
        c.top += w->cr.top; c.bottom += w->cr.top;
        inval_kids(w, &c);
    }
}

/* Kinder von w, die den Bildschirmbereich s schneiden: dort neu */
static void inval_kids(struct wnd FAR *w, const RECT FAR *s)
{
    short i;
    HWND me = HW(w - ww);               /* einmal: w - ww ist eine Division */
    short top = ww_top;
    for (i = 0; (i = wkid(me, i)) < top; i++) {
        struct wnd FAR *k = &ww[i];
        RECT r;
        if (!k->visible || !(k->style & WS_CHILD) ||
            !rover(&k->wr, s))
            continue;
        if (s->left < k->cr.left || s->top < k->cr.top ||
            s->right > k->cr.right || s->bottom > k->cr.bottom)
            nc_part(k, s);              /* Rahmen liegt im Bereich        */
        r = *s;
        r.left -= k->cr.left; r.right -= k->cr.left;
        r.top -= k->cr.top; r.bottom -= k->cr.top;
        invalidate(k, &r, 1);
    }
}

/* Bildschirmbereich neu: Desktop und alle Fenster darin */
static RECT desk_upd;
static BYTE desk_need;
static int vis_all(struct wnd FAR *w);
static void expose(const RECT FAR *s)
{
    short i;
    if (!desk_need) {
        desk_upd = *s;
        desk_need = 1;
    } else {
        if (s->left < desk_upd.left) desk_upd.left = s->left;
        if (s->top < desk_upd.top) desk_upd.top = s->top;
        if (s->right > desk_upd.right) desk_upd.right = s->right;
        if (s->bottom > desk_upd.bottom) desk_upd.bottom = s->bottom;
    }
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *w = &ww[i];
        RECT r;
        if (!w->used || !w->visible || !rover(&w->wr, s) || !vis_all(w))
            continue;                   /* Kinder versteckter Fenster nicht: */
        nc_part(w, s);                  /* sie zeichneten an alter Stelle   */
        r = *s;
        r.left -= w->cr.left; r.right -= w->cr.left;
        r.top -= w->cr.top; r.bottom -= w->cr.top;
        invalidate(w, &r, 1);
    }
}

/* Bereich s, den das Kindfenster w freigibt (verstecken, verschieben):
   wie Windows 3.1 nur im Elternfenster und seinen Kindern neu, nicht in
   Vorfahren und anderen Fenstern darunter - die deckt das Elternfenster.
   Vorher lief expose() ueber alle Fenster: 1-2-3 R5 versteckt im
   WM_PAINT seiner Tabelle das Zellfenster, gibt die Stelle per
   ValidateRect wieder frei und zeigt es erneut; die Vorfahren (MDI-Kind,
   MDI-Client) blieben ungueltig, loeschten beim Zeichnen ihren Grund und
   machten die Tabelle wieder ungueltig - ohne Ende, das Gitter fehlte */
static void expose_kid(struct wnd FAR *w, const RECT FAR *s)
{
    struct wnd FAR *p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    RECT r;
    if (!p) {
        expose(s);
        return;
    }
    if (!vis_all(p))            /* Eltern versteckt: war nicht zu sehen,  */
        return;                 /* nichts wird frei. Access 2.0 zeigt und */
                                /* aendert die Liste in noch versteckter  */
                                /* ODCombo - das Formular darunter wurde  */
                                /* ungueltig, der Grund der Liste nicht   */
                                /* gesichert (R_MSG Expose.sb.kind)       */
    r = *s;
    r.left -= p->cr.left; r.right -= p->cr.left;
    r.top -= p->cr.top; r.bottom -= p->cr.top;
    invalidate(p, &r, 1);
}

/* ganzen Bildschirm neu (Direktzeichnen: Sitzung wechselte mitten in
   einer Zeichenoperation, gdi.c) */
void user_repaint_all(void)
{
    RECT r;
    r.left = 0; r.top = 0; r.right = SCR_W; r.bottom = SCR_H;
    expose(&r);
}

/* Fenster liegt neu oben bzw. an neuer Stelle: nur es selbst neu
   zeichnen (Rahmen, Client, Kinder) */
static void self_new(struct wnd FAR *w)
{
    w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    invalidate(w, 0, 1);
}

static void children_move(struct wnd FAR *p, short dx, short dy)
{
    short i;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *c = &ww[i];
        if (!c->used || !(c->style & WS_CHILD) || c->parent != HW(p - ww))
            continue;
        c->wr.left += dx; c->wr.right += dx; c->wr.top += dy; c->wr.bottom += dy;
        c->cr.left += dx; c->cr.right += dx; c->cr.top += dy; c->cr.bottom += dy;
        children_move(c, dx, dy);
    }
}

/* 6.6 Stufe 2: Fenster nur verschoben (gleiche Groesse) - wie SetWindowPos
   unter Windows die Bits im Bildspeicher mitnehmen (gdi_move) statt das
   Fenster neu zu zeichnen; neu nur, was an der alten Stelle frei wird.
   Nur fuer oberste Fenster, ueber denen an alter und neuer Stelle nichts
   liegt, ohne Ausstehendes in ihm oder seinen Kindern, ohne gesicherten
   Menuehintergrund; sonst 0 und alles wie bisher. */
int gdi_move(short x0, short y0, short x1, short y1, short dx, short dy);
static int pend_tree(struct wnd FAR *w)
{
    short i;
    if (w->need_paint || w->need_ncpaint)
        return 1;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & WS_CHILD) && ww[i].parent == HW(w - ww) &&
            ww[i].visible && pend_tree(&ww[i]))
            return 1;
    return 0;
}
static int rin(const RECT FAR *a, const RECT FAR *b)    /* a ganz in b */
{
    return a->left >= b->left && a->top >= b->top && a->right <= b->right &&
           a->bottom <= b->bottom;
}
static int move_bits(struct wnd FAR *w, const RECT FAR *o)
{
    const RECT FAR *n = &w->wr;
    RECT r;
    short i, y0, y1;
    if ((w->style & WS_CHILD) || sb_h || pend_tree(w))
        return 0;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *a = &ww[i];
        if (a->used && a->visible && !(a->style & WS_CHILD) && a != w && a->z > w->z &&
            (rover(&a->wr, o) || rover(&a->wr, n)))
            return 0;
    }
    if (!gdi_move(o->left, o->top, o->right, o->bottom, n->left - o->left, n->top - o->top))
        return 0;
    r = *o;                                     /* alt minus neu         */
    if (n->top > o->top) {
        r.bottom = n->top < o->bottom ? n->top : o->bottom;
        expose(&r);
    }
    if (n->bottom < o->bottom) {
        r.top = n->bottom > o->top ? n->bottom : o->top;
        r.bottom = o->bottom;
        expose(&r);
    }
    y0 = n->top > o->top ? n->top : o->top;
    y1 = n->bottom < o->bottom ? n->bottom : o->bottom;
    if (y0 < y1) {
        r.top = y0; r.bottom = y1;
        if (n->left > o->left) {
            r.left = o->left;
            r.right = n->left < o->right ? n->left : o->right;
            expose(&r);
        }
        if (n->right < o->right) {
            r.left = n->right > o->left ? n->right : o->left;
            r.right = o->right;
            expose(&r);
        }
    }
    return 1;
}

void API OffsetRect(LPRECT r, short x, short y);
static WORD size_kind;                  /* wParam von WM_SIZE        */
static BYTE wm_quiet, wm_force;         /* win_move fuer SetWindowPos:   */
                                        /* ohne WM_MOVE/WM_SIZE; immer   */
                                        /* WM_NCCALCSIZE                 */
static HWND wm_still;                   /* Kind, dessen Bits win_scroll  */
                                        /* schon verschoben hat          */
static void win_move(struct wnd FAR *w, short x, short y, short cx, short cy)
{
    RECT old = w->wr;
    short dx, dy, sz, cl0, ct0;
    HWND h = HW(w - ww);
    struct wnd FAR *p;
    win_gen++;                                  /* Lage/Sichtbarkeit: DCs neu */
    if ((w->style & WS_CHILD) && (p = wptr(w->parent)) != 0) {
        x += p->cr.left;
        y += p->cr.top;
    }
    dx = x - w->wr.left;
    dy = y - w->wr.top;
    /* wie SetWindowPos von Windows: gleiche Lage -> kein WM_MOVE, gleiche
       Groesse -> kein WM_SIZE, beides gleich -> gar nichts. PowerPoint 4
       ruft in WM_SIZE seiner Symbolleisten MoveWindow mit derselben Lage -
       mit Meldungen wurde daraus eine Rekursion, bis der Stapel des
       Programms in seine Daten lief */
    if (!dx && !dy && cx == w->wr.right - w->wr.left && cy == w->wr.bottom - w->wr.top &&
        !size_kind && !wm_force)
        return;
    sz = cx != w->wr.right - w->wr.left || cy != w->wr.bottom - w->wr.top || size_kind;
    cl0 = w->cr.left, ct0 = w->cr.top;
    rset(&w->wr, x, y, x + cx, y + cy);
    if (sz || wm_force)                 /* wm_force: nur neu fragen, das */
        calc_client(w);                 /* Bild darf geschoben werden     */
    else {                              /* nur verschoben: Abzug bleibt  */
        w->cr.left += dx; w->cr.right += dx; w->cr.top += dy; w->cr.bottom += dy;
        win_gen++;
    }
    /* Kinder haengen an der Arbeitsflaeche: rueckt ein Menue oder Rahmen
       sie, gehen sie mit (SetMenu nach dem Anlegen der Kinder: Formulare
       von Visual Basic 4.0, R_MSG "USER.Vb.SetMenu") */
    children_move(w, w->cr.left - cl0, w->cr.top - ct0);
    if (h == wm_still)
        wm_still = 0;
    else if (w->visible && (sz || !move_bits(w, &old))) {
        expose_kid(w, &old);
        self_new(w);
    }
    if (wm_quiet)                       /* SetWindowPos meldet selbst    */
        return;
    if (dx || dy) {                     /* Kinder: Lage im Elternfenster */
        p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
        send_msg(HW(w - ww), WM_MOVE, 0, MAKELONG(w->cr.left - (p ? p->cr.left : 0),
                                                  w->cr.top - (p ? p->cr.top : 0)));
    }
    if (sz && (w = wptr(h)) != 0)
        send_msg(h, WM_SIZE, size_kind,
                 MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
}

/* Minimieren (st 1), Maximieren (2), Wiederherstellen (0). Oberste
   Fenster auf dem Bildschirm, Kinder (MDI) im Client des Elternfensters;
   Symbole unten in Reihen zu ICW x ICH. */
void minmax(struct wnd FAR *w);
POINT __far mmc[5];              /* Ergebnis von minmax (mm_h)    */
static void focus_to(HWND h);
static void activate(HWND h);
static void activate_next(void);
static void act_msg(HWND h, WORD m, WORD wp, DWORD lp);
static int no_act(struct wnd FAR *w);
static void erase_now(void);
static BYTE sw_nored;                   /* SetWindowPos mit SWP_NOREDRAW: */
                                        /* ShowWindow macht nichts       */
                                        /* ungueltig (Access 2.0)        */
static BYTE ws_cmd;                     /* ShowWindow(cmd) eines sicht-   */
                                        /* baren Fensters: Folge wie 3.1 */
static void wnd_state(struct wnd FAR *w, int st)
{
    int cur = (w->style & WS_MINIMIZE) ? 1 : (w->style & WS_MAXIMIZE) ? 2 : 0;
    struct wnd FAR *p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    short ox = p ? p->cr.left : 0, oy = p ? p->cr.top : 0;
    short pw = p ? p->cr.right - p->cr.left : SCR_W;
    short ph = p ? p->cr.bottom - p->cr.top : SCR_H;
    HWND h = HW(w - ww);
    BYTE cmd = ws_cmd, top = !(w->style & WS_CHILD);
    RECT r;
    ws_cmd = 0;
    if (st == cur)
        return;
    /* wie Windows 3.1 (R_MSG "ShowWindow.P.*"): Minimieren nimmt den
       Fokus aus dem Fenster, Wiederherstellen eines Symbols fragt erst
       WM_QUERYOPEN; gibt die Prozedur 0 zurueck, bleibt es minimiert
       (in WfW 3.11 gemessen, 14.12.2026) */
    if (cmd && st == 1 && top && focus && wptr(focus) && top_of(wptr(focus)) == w) {
        focus_to(0);
        if ((w = wptr(h)) == 0)
            return;
    }
    if (cmd && cur == 1) {
        if (!(WORD)send_msg(h, 0x0013, 0, 0))   /* WM_QUERYOPEN          */
            return;
        if ((w = wptr(h)) == 0 || !(w->style & WS_MINIMIZE))
            return;
    }
    if (cur == 0) {
        w->norm = w->wr;
        OffsetRect(&w->norm, -ox, -oy);
    }
    /* Vollbild minimiert: das Symbol wird wieder Vollbild (in Windows 3.11
       geprueft, dort WPF_RESTORETOMAXIMIZED) */
    if (st == 1) {
        w->sized &= ~RMAX;
        if (cur == 2 && top)
            w->sized |= RMAX;
    } else if (st == 0 && cur == 1 && (w->sized & RMAX))
        st = 2;
    w->style &= ~(WS_MINIMIZE | WS_MAXIMIZE);
    cw_gen++;
    if (st == 1) {
        short k, i, x = 4, y = ph - ICH - 4;
        for (k = 0; k < 40; k++) {              /* freien Platz suchen   */
            x = 4 + (k % 8) * dsk_ic;
            y = ph - (k / 8 + 1) * (ICH + 4);
            for (i = 0; i < ww_top; i++) {
                struct wnd FAR *o = &ww[i];
                if (!o->used || o == w || !(o->style & WS_MINIMIZE) || !o->visible ||
                    o->parent != w->parent || ((o->style ^ w->style) & WS_CHILD))
                    continue;
                if (o->wr.left - ox == x && o->wr.top - oy == y)
                    break;
            }
            if (i == ww_top && x + ICW <= pw)
                break;
        }
        w->style |= WS_MINIMIZE;
        rset(&r, x, y, x + ICW, y + ICH);
    } else if (st == 2) {                     /* oben: Rahmen sichtbar */
        minmax(w);                              /* WM_GETMINMAXINFO      */
        w->style |= WS_MAXIMIZE;
        rset(&r, mmc[2].x, mmc[2].y, mmc[2].x + mmc[1].x, mmc[2].y + mmc[1].y);
        (void)pw; (void)ph;
    } else
        r = w->norm;
    if (cmd) {
        /* Folge wie Windows 3.1: WM_WINDOWPOSCHANGING, WM_GETMINMAXINFO,
           WM_NCCALCSIZE, (Symbol wiederhergestellt: Aktivieren),
           WM_WINDOWPOSCHANGED, WM_MOVE, WM_SIZE(Art). Flags: Minimieren
           170h/130h, aus dem Symbol 120h, sonst 20h/24h */
        WORD sk = st == 1 ? 1 : st == 2 ? 2 : 0;
        wpos_msg(h, 0x0046, st == 1 ? 0x0170 : cur == 1 ? 0x0120 : 0x0020);
        if ((w = wptr(h)) == 0)
            return;
        minmax(w);
        if ((w = wptr(h)) == 0)
            return;
        wm_quiet = wm_force = 1;
        size_kind = sk;
        win_move(w, r.left, r.top, r.right - r.left, r.bottom - r.top);
        size_kind = 0;
        wm_quiet = wm_force = 0;
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        invalidate(w, 0, 1);
        /* SW_SHOWMAXIMIZED aktiviert auch (R_IPC "Cbt.Maximize") */
        if (((cur == 1 && cmd != 4) || (st == 2 && cmd == 3)) && top && !no_act(w))
            activate(h);
        wpos_msg(h, 0x0047, st == 1 ? 0x0130 : cur == 1 ? 0x0120 : 0x0024);
        if ((w = wptr(h)) == 0)
            return;
        p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
        send_msg(h, WM_MOVE, 0, MAKELONG(w->cr.left - (p ? p->cr.left : 0),
                                         w->cr.top - (p ? p->cr.top : 0)));
        if ((w = wptr(h)) == 0)
            return;
        send_msg(h, WM_SIZE, sk, MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
        if ((w = wptr(h)) == 0)
            return;
        if (cur == 1 && top && active == h)     /* Windows: noch einmal  */
            act_msg(h, WM_ACTIVATE, 1, 0);
        /* SW_MINIMIZE: das naechste Fenster wird aktiv, das Symbol geht
           nach hinten (nur WM_WINDOWPOSCHANGING, keine Aenderung) */
        if (st == 1 && cmd == 6 && top && active == h) {
            activate_next();
            if (wptr(h))
                wpos_msg(h, 0x0046, 0x0013);
        }
        return;
    }
    size_kind = st == 1 ? 1 : st == 2 ? 2 : 0;
    win_move(w, r.left, r.top, r.right - r.left, r.bottom - r.top);
    size_kind = 0;
    w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    invalidate(w, 0, 1);
}

/* Kinder mit Titelleiste unter dem obersten Fenster t: Rahmen neu */
static void nc_kids(struct wnd FAR *t)
{
    short i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].visible && (ww[i].style & WS_CHILD) &&
            (ww[i].style & WS_CAPTION) == WS_CAPTION && top_of(&ww[i]) == t)
            ww[i].need_ncpaint = 1, ww[i].ncsub = 0, pend_any = 1;
}

/* Kind des Desktops (sized Bit 7, gesetzt in SetParent): nie aktivieren.
   Unter Windows bleibt ein Kindfenster nach SetParent(NULL) ein Kind des
   Desktops (WS_CHILD bleibt) und wird nie aktiv. Excel 5 baut die
   Klappfelder seiner Symbolleisten so (Liste als Kind angelegt, dann
   herausgeloest); das Aktivieren beim Anzeigen/Anklicken nahm dem
   Hauptfenster die Aktivierung und setzte den Fokus an Excel vorbei */
#define DESK_KID 0x80
static int no_act(struct wnd FAR *w)
{
    return (w->sized & DESK_KID) != 0;
}

/* Nachricht beim Aktivieren: wie Windows synchron (Folge in R_MSG gleich
   der von Windows 3.1); aus der Hauptschleife der GUI und an Fenster
   anderer Tasks gepostet, wie bisher */
static void act_msg(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return;
    if ((w->internal && !own_only(w)) || (cur_task >= 0 && task_win(w) == cur_task))
        send_msg(h, m, wp, lp);
    else
        post_msg(h, m, wp, lp);
}

/* WM_NCCALCSIZE neu (Kombinationsfeld beim Schliessen, combo.c) */
void user_nccalc(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (w)
        calc_client(w);
}

/* Fokus wechseln: WM_KILLFOCUS an den alten, WM_SETFOCUS an den neuen
   (je mit dem anderen Fenster in wParam); synchron wie act_msg */
static void focus_to(HWND h)
{
    HWND o = focus;
    if (h != o && hook_cbt(9, h, o))            /* HCBT_SETFOCUS         */
        return;
    if (o && wptr(o))
        act_msg(o, WM_KILLFOCUS, h, 0);
    focus = h;
    if (h)
        act_msg(h, WM_SETFOCUS, o, 0);
}

#define scr_palette gdi_paldev

/* Fenster, die einem obersten Fenster gehoeren (Besitzer, kein Kind),
   liegen wie in Windows immer darueber: kommt der Besitzer nach vorn,
   kommen sie mit, in ihrer bisherigen Reihenfolge (Anlass: WordArt 2
   zeigt In-Place sein Eingabefenster mit Words Dokumentfenster (ein
   Kind) als Besitzer, danach holt Word sich nach vorn und das Fenster lag
   darunter). Besitzer ist wie in Windows das oberste Fenster ueber dem
   angegebenen; owner selbst bleibt (Klapplisten finden so ihr Feld). */
static void owned_up(HWND h)
{
    short i, n;
    WORD lo = 0, best, z0 = zmax;       /* z0: der Besitzer ist schon oben */
    for (n = 0; n < ww_top; n++) {
        short f = -1;
        best = 0xFFFFu;
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *t = &ww[i];
            struct wnd FAR *ow;
            if (!t->used || (t->style & WS_CHILD) || HW(i) == h || !t->owner)
                continue;
            ow = top_of(wptr(t->owner));
            if (ow && HW(ow - ww) == h && t->z >= lo && t->z < z0 && t->z < best)
                best = t->z, f = i;
        }
        if (f < 0)
            break;
        lo = best + 1;
        ww[f].z = ++zmax; win_gen++;
        if (ww[f].visible)
            self_new(&ww[f]);
    }
}
#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
/* oberster Besitzer in der Kette (Besitzer kann ein Kind sein) */
static struct wnd FAR *root_of(struct wnd FAR *w)
{
    short n;
    struct wnd FAR *o;
    for (n = 0; n < 16 && w->owner && (o = wptr(w->owner)) != 0 &&
         (o = top_of(o)) != 0 && o != w; n++)
        w = o;
    return w;
}
/* Raenge neu vergeben, bevor der Zaehler ueberlaeuft (er waechst mit jedem
   angelegten und aktivierten Fenster): Reihenfolge bleibt */
static void z_pack(void)
{
    WORD last = 0, n = 0, best;
    short i;
    for (;;) {
        best = 0;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].z > last && (!best || ww[i].z < best))
                best = ww[i].z;
        if (!best)
            break;
        last = best;
        n++;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].z == best)
                ww[i].z = n;
    }
    zmax = n;
}
/* Fenster samt Besitzer und deren Popups bleiben beisammen (Windows 3.1,
   R_US2 "Mehr.Bes.*"): die ganze Gruppe nach vorn, Reihenfolge darin wie
   vorher; alle = auch dann, wenn nichts Fremdes darueber liegt */
static short grp_up(struct wnd FAR *w, int alle)
{
    struct wnd FAR *r = root_of(w);
    short i, f, n = 0;
    WORD z0 = zmax, lo = 0, best;
    if (!alle) {
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].visible && !(ww[i].style & WS_CHILD) &&
                ww[i].z > r->z && root_of(&ww[i]) != r)
                break;
        if (i == ww_top)
            return 0;
    }
    for (;;) {
        best = 0xFFFFu; f = -1;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].z > lo &&
                ww[i].z <= z0 && ww[i].z < best && root_of(&ww[i]) == r)
                best = ww[i].z, f = i;
        if (f < 0)
            break;
        lo = best;
        ww[f].z = ++zmax; n++;
        if (ww[f].visible && !alle)
            self_new(&ww[f]);
    }
    win_gen++;
    return n;
}
/* SetWindowPos fuer oberste Fenster: after 0 vorn, 1 hinten, sonst hinter a */
static void z_put(struct wnd FAR *w, struct wnd FAR *a)
{
    struct wnd FAR *r = root_of(w), FAR *o;
    short i, n;
    WORD t = 0xFFFFu, z;
    win_gen++;
    if (a && root_of(a) == r) {         /* in der eigenen Gruppe: nur w,  */
        t = a->z;                       /* nie unter den Besitzer         */
        if (w->owner && (o = wptr(w->owner)) != 0 && (o = top_of(o)) != 0 && o->z >= t)
            t = o->z + 1;
        n = 1;
        w->z = 0;
    } else {
        z = zmax;
        n = grp_up(w, 1);               /* Gruppe steht jetzt auf z+1..   */
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].z <= z &&
                (a ? &ww[i] == a : ww[i].z < t))
                t = ww[i].z;
        if (t == 0xFFFFu)
            return;                     /* sonst kein Fenster da          */
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].z > z)
                ww[i].z -= z + 1;       /* 0..n-1                         */
            else if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].z >= t)
                ww[i].z += n;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD) && root_of(&ww[i]) == r) {
                ww[i].z += t;
                if (ww[i].visible)
                    expose(&ww[i].wr);
            }
        return;
    }
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].z >= t)
            ww[i].z++;
    zmax++;
    w->z = t;
    if (w->visible)
        expose(&w->wr);
}
#pragma code_seg("user_TEXT")
/* liegt ueber z ein Fenster, das nicht h gehoert? (die eigenen liegen nach
   owned_up immer darueber - h gilt dann trotzdem als oben) */
static int above_foreign(HWND h, WORD z)
{
    short i;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *t = &ww[i], FAR *ow;
        if (!t->used || (t->style & WS_CHILD) || t->z <= z)
            continue;
        ow = t->owner ? top_of(wptr(t->owner)) : 0;
        if (!ow || HW(ow - ww) != h)
            return 1;
    }
    return 0;
}
/* user2.c: h samt zuletzt aktivem Dialog nach vorn -> der Dialog, sonst h */
HWND pop_up(HWND h);
HWND pop_click(HWND h);
void pop_note(HWND h);
int foc_off(struct wnd FAR *w);
int icon_open(HWND h);
/* WM_ACTIVATEAPP geht wie unter Windows 3.1 nur hinaus, wenn das zuletzt so
   gemeldete Programm wechselt (app_act = Task + 1), und nicht, solange der
   Rufer selbst eines bearbeitet (app_in): die Kurzuebersicht von PowerPoint 4
   (Director) legt darin ein Fenster an, zeigt es und nimmt beim Aktivieren
   das alte weg. Mit neuen Meldungen lief das im Kreis, bis der Stapel des
   Programms voll war (Schutzverletzung, sobald ein anderes Programm nach
   vorn kam; unter Windows 3.11 mitgelesen, 31.12.2026) */
static BYTE __far app_act;
static BYTE __far app_in[NWT];
void act_apps(int t);                   /* user2.c                       */
static void activate(HWND h)
{
    struct wnd FAR *w, FAR *o;
    HWND oh;
    int ot, nt;
    BYTE up = 0;
    short i;
    if (cur_task >= 0)                  /* Abmelden von vorhin zuerst    */
        act_apps(cur_task);
    w = wptr(h);
    if (w)
        w = top_of(w);
    if (!w || no_act(w))
        return;
    h = HW(w - ww);
    if (zmax > 0xF000u)
        z_pack();
    if (h == active) {
        /* schon aktiv: nur nach vorn holen, kein neues WM_ACTIVATE (R_MSG
           "Oben.*"). Excel 5 schloss sonst beim Klick auf den Pfeil die
           offene Schriftliste (ohne Besitzer, liegt ueber dem Haupt-
           fenster) und klappte sie mit demselben Klick wieder auf */
        if (w->z != zmax && above_foreign(h, w->z)) {
            if (w->owner)
                grp_up(w, 0);           /* der Besitzer kommt mit         */
            w->z = ++zmax; win_gen++;
            self_new(w);
            owned_up(h);
            wpos_msg(h, 0x0046, 0x0003);        /* SWP_NOSIZE|SWP_NOMOVE */
            wpos_msg(h, 0x0047, 0x1803);
        }
        return;
    }
    {                                           /* HCBT_ACTIVATE         */
        static struct { WORD mouse; HWND act; } __far ca;
        ca.mouse = 0;
        ca.act = active;
        if (hook_cbt(5, h, (DWORD)(void FAR *)&ca) || (w = wptr(h)) == 0)
            return;
    }
    oh = active;
    o = wptr(oh);
    /* liegt ein sichtbares Hauptfenster darueber, holt Windows 3.1 es mit
       SetWindowPos nach vorn (R_MSG: WM_WINDOWPOSCHANGING(3) nach dem
       Abmelden des alten Fensters); wird es nur durch Verstecken des
       oberen aktiv, nicht */
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].visible && !(ww[i].style & WS_CHILD) &&
            &ww[i] != w && ww[i].z > w->z)
            up = 1;
    active = h;
    menu_abort(h);
    pop_note(h);
    if (o)                              /* Titel der Kinder (MDI): aktiv/  */
        nc_kids(o);                     /* inaktiv wechselt mit            */
    nc_kids(w);
    if (w->owner && w->z != zmax)
        grp_up(w, 0);                   /* der Besitzer kommt mit         */
    if (w->z != zmax) {
        w->z = ++zmax; win_gen++;
        self_new(w);                    /* nur es selbst: was darunter liegt,
                                           ist jetzt ohnehin verdeckt     */
    } else
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    owned_up(h);
    ot = o ? o->task : -1;
    nt = w->task;
    /* Reihenfolge wie Windows 3.1 (R_MSG): das alte Fenster bekommt
       WM_NCACTIVATE(0)/WM_ACTIVATE(0), wechselt das Programm, alle
       obersten Fenster des alten WM_ACTIVATEAPP(0), die des neuen
       WM_ACTIVATEAPP(1) (Excel haelt sich ohne WM_NCACTIVATE fuer
       inaktiv), dann das neue WM_NCACTIVATE(1)/WM_ACTIVATE(1) */
    if (o && oh != h) {
        dlg_keep(oh, focus);
        o->need_ncpaint = 1, o->ncsub = 0, pend_any = 1;
        o->sized &= ~NCA;
        /* WM_NCACTIVATE: lParam = das andere Fenster, oben dessen Task,
           wenn es eine fremde ist (R_MSG "USER.NcAct") */
        act_msg(oh, 0x0086, 0, MAKELONG(h, ot != nt ? nt + 1 : 0));
        act_msg(oh, WM_ACTIVATE, 0, MAKELONG(h, 0));
    }
    if (app_act != (BYTE)(nt + 1) && !(cur_task >= 0 && app_in[cur_task])) {
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *t = &ww[i];
            if (!t->used || (t->style & WS_CHILD))
                continue;
            if (app_act && t->task == (int)app_act - 1)
                act_msg(HW(i), 0x001C, 0, 0);
        }
        app_act = (BYTE)(nt + 1);
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *t = &ww[i];
            if (t->used && !(t->style & WS_CHILD) && t->task == nt)
                act_msg(HW(i), 0x001C, 1, 0);
        }
    }
    if (!wptr(h) || active != h)
        return;
    if (up) {
        wpos_msg(h, 0x0046, 0x0003);            /* SWP_NOSIZE|SWP_NOMOVE */
        wpos_msg(h, 0x0047, 0x1803);
        if (!wptr(h) || active != h)
            return;
    }
    if (!w->visible && w->owner) {      /* unsichtbar mit Besitzer: nur  */
        o = top_of(wptr(w->owner));     /* angekuendigt (R_MSG "Verst.*")*/
        wpos_msg(h, 0x0046, 0x0003);
        if (o)
            wpos_msg(HW(o - ww), 0x0046, 0x0013);
        if (!wptr(h) || active != h)
            return;
    }
    if ((w = wptr(h)) != 0)
        w->sized &= ~NCA;
    act_msg(h, 0x0086, 1, MAKELONG(oh, oh && ot != nt ? ot + 1 : 0));
    act_msg(h, WM_ACTIVATE, 1, MAKELONG(oh, 0));
    if (scr_palette())                  /* nur auf Palettengeraeten, wie */
        act_msg(h, 0x030F, 0, 0);       /* Windows (WM_QUERYNEWPALETTE)  */
    /* wie DefWindowProc(WM_ACTIVATE) unter Windows: liegt der Fokus nicht
       im neuen Fenster, bekommt es ihn selbst */
    if ((w = wptr(h)) != 0 && active == h &&
        (!focus || !wptr(focus) || top_of(wptr(focus)) != w))
        focus_to(h);
}

/* aktives Fenster verschwindet (zerstoert, versteckt): das oberste
   sichtbare Fenster ohne WS_CHILD wird aktiv (Word 6 versteckt nach dem
   Tipp-Dialog ein Fenster - danach ging jede Taste ins Leere) */
static void activate_next(void)
{
    struct wnd FAR *b = 0;
    short i;
    HWND oh = active;
    struct wnd FAR *o = wptr(oh);
    /* ein Dialog (WS_POPUP mit Besitzer) gibt an seinen Besitzer zurueck,
       nicht an das naechste Fenster: Excel 5 zeigt beim Start sein
       Startbild ueber dem Hauptfenster - es wurde nach "Dateireservierung"
       aktiv, und sein Abbau mitten im Laden meldete Excel eine
       Aktivierung, die es dort nicht vertraegt */
    if (o && (o->style & WS_POPUP) && (b = wptr(o->owner)) != 0 &&
        (!b->visible || (b->style & (WS_CHILD | WS_MINIMIZE)) || no_act(b)))
        b = 0;
    if (!b)
      for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].visible && !(ww[i].style & WS_CHILD) &&
            &ww[i] != o && !no_act(&ww[i]) && (!b || ww[i].z > b->z))
            b = &ww[i];
    if (b) {
        activate(HW(b - ww));
        return;
    }
    /* keins mehr: wie Windows abmelden (WM_NCACTIVATE(0), WM_ACTIVATE(0),
       WM_ACTIVATEAPP(0)), der Fokus geht verloren */
    active = 0;
    if (o) {
        int ot = o->task;
        o->need_ncpaint = 1, o->ncsub = 0, pend_any = 1;    /* Symbol bleibt */
        o->sized &= ~NCA;
        act_msg(oh, 0x0086, 0, 0);
        act_msg(oh, WM_ACTIVATE, 0, 0);
        app_act = 0;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].task == ot)
                act_msg(HW(i), 0x001C, 0, 0);
    }
    if (focus)
        focus_to(0);
}

void user_task_end(int t)
{
    short i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].task == t) {
            HWND h = HW(i);
            if (ww[i].visible)
                expose(&ww[i].wr);
            mdi_gone(h);                /* ohne WM_DESTROY: was sonst die */
            dlg_gone(h);                /* Fensterprozedur freigibt       */
            cb_gone(h);
            ed_gone(h);
            w_settext(&ww[i], 0);
            prop_drop(h);
            ww[i].used = 0, cw_gen++;
            dc_own_drop(h);
        }
    for (i = 0; i < cl_n; i++)
        if (cl[i].used && !cl[i].internal && task_of_inst(cl[i].hinst) == t)
            cl[i].used = 0, dc_cls_drop(i + 1);
    menu_task_end(t);
    if (ulim.clip_on && ulim.clip_t == t)
        ulim.clip_on = 0;
    if (!wptr(ulim.sysm)) ulim.sysm = 0;
    if (!wptr(ulim.lk)) ulim.lk = 0;
    if (sb_h && !wptr(sb_h))            /* sein Menue war noch offen      */
        sb_drop();
    hook_task_end(t);                   /* u16x.c: Haken der Task        */
    app_in[t] = 0;
    if (app_act == (BYTE)(t + 1))
        app_act = 0;
    if (!wptr(focus)) focus = 0;
    if (!wptr(capture)) capture = 0;
    if (active && !wptr(active)) {      /* hart beendet (Task-Manager,    */
        active = 0;                     /* KILL, Absturz): sonst nimmt    */
        activate_next();                /* kein Fenster mehr Tasten an    */
    }
}

/* ---- Nachrichten ------------------------------------------------------ */
static WORD pq_words[5];
/* eigene Prozedur (Code der GUI) direkt, sonst ueber call16 - nach dem
   Selektor, nicht nach der Fensterart: Excel ersetzt die Prozedur
   eingebauter Steuerelemente (SetWindowLong GWL_WNDPROC) und legt Klassen
   mit unserer Prozedur an (GetClassInfo, "superclassing") */
static long call_proc(struct wnd FAR *w, WNDPROC p, HWND h, WORD m, WORD wp, DWORD lp)
{
    if (gui_code(SELOF((void FAR *)p)))
        return p(h, m, wp, lp);
    pq_words[0] = h; pq_words[1] = m; pq_words[2] = wp;
    pq_words[3] = HIWORD(lp); pq_words[4] = LOWORD(lp);
    return call16((void FAR *)p, w->hinst, 5, pq_words);
}

static void process_sent(int t);
static void proc_sent(int t);
void user_sent(int t) { process_sent(t); }
/* Antworten auf Gesendetes: je Task ein Stapel, weil sich zwei Tasks
   verschachtelt Nachrichten schicken koennen */
#define NSO 16
static struct { DWORD res; BYTE done; } __far s_ans[NWT][NSO];
void sent_reply(int t, WORD d, DWORD r)
{
    s_ans[t][d].res = r;
    s_ans[t][d].done = 1;
}
/* Antwort fuer t liegt da, t lief seitdem noch nicht (WinExec) */
int user_sent_done(int t)
{
    return wt[t].s_out && s_ans[t][(wt[t].s_out - 1) & (NSO - 1)].done;
}

int user_task_hung(int t);
/* WM_ACTIVATEAPP im eigenen Task: holt sich das Programm beim Abmelden den
   Vordergrund, aktiviert Windows danach trotzdem das neue Fenster */
#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
static long app_call(struct wnd FAR *w, HWND h, WORD wp, DWORD lp)
{
    int t = cur_task;
    HWND a = active;
    BYTE o = app_in[t];
    long r;
    app_in[t] = 1;
    r = call_proc(w, w->proc, h, 0x001C, wp, lp);
    app_in[t] = o;
    if (!wp && !o && a != active && wptr(active) && wptr(active)->task == t &&
        (w = wptr(a)) != 0 && w->visible && w->task != t)
        activate(a);
    return r;
}
#pragma code_seg("user_TEXT")
long send_msg(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w;
    int t = cur_task, o;
    WORD d;
    BYTE wr, xp;
    if (hk_cwp_skip || hk_cwp || nip)   /* laeuft bei jeder Nachricht    */
        hook_cwp((HWND FAR *)&h, (WORD FAR *)&m, (WORD FAR *)&wp, (DWORD FAR *)&lp);
    if ((w = wptr(h)) == 0)
        return 0;
    /* eingebaute Fenster direkt - ausser ein Programm hat die Prozedur
       ersetzt (PowerPoint unterklasst den MDI-Client): die laeuft nur im
       Task des Programms */
    o = task_win(w);
    if ((w->internal && gui_code(SELOF((void FAR *)w->proc)) &&
         (t < 0 || !own_only(w)) && !dlg_w32far(h, t)) || o == t)
        return m == 0x001C && t >= 0 ? app_call(w, h, wp, lp) :
               call_proc(w, w->proc, h, m, wp, lp);
    if (t < 0 || o < 0 || !wt[o].used) {
        post_msg(h, m, wp, lp);
        return 0;
    }
    if (wt[o].state == WT_DEAD)         /* Task beendet (ExitWindows,     */
        return 0;                       /* Abbau seiner Fenster): niemand */
                                        /* bearbeitet das mehr            */
    /* anderer Task: ueber die Hauptschleife. Wer wartet, bearbeitet wie
       unter Windows derweil an ihn gesendete Nachrichten - sonst haengen
       zwei Tasks, die sich gegenseitig etwas senden (Write und der
       Vertreter eines FX-Programms). Ein OLE-Querruf, der schon vorher
       wartete, bleibt liegen: LRPC stellt ihn nur ueber die Nachrichten-
       schleife zu. Excel schickt beim Start mit /Embedding WM_ERASEBKGND an
       Word, und Words CreateInstance lief mitten in seinem Start
       (Schutzverletzung, 25.12.2026) */
    xp = ole_xpend[t];
    d = wt[t].s_out & (NSO - 1);
    while (wt[o].sent) {
        if (!wt[o].used || wt[o].state == WT_DEAD)
            return 0;
        if (wt[t].sent == 1)
            proc_sent(t);
        else
            task_yield_to_main();
    }
    s_ans[t][d].done = 0;
    wt[o].sent = 1;
    wt[o].s_hwnd = h; wt[o].s_msg = m; wt[o].s_wp = wp; wt[o].s_lp = lp;
    wt[o].s_from = t;
    wt[o].s_dep = (BYTE)d;
    wt[t].s_out++;
    wr = wt[t].wait_reply;
    wt[t].wait_reply = 1;
    while (!s_ans[t][d].done && wt[o].used && wt[o].state != WT_DEAD) {
        if (ole_xpend[t] > xp)          /* Rueckruf des Empfaengers      */
            process_sent(t);
        else if (wt[t].sent == 1)
            proc_sent(t);
        else if (m == 0x0011 && xw_task == o + 1 && wt[o].sent == 1 && user_task_hung(o)) {
            wt[o].sent = 0;             /* WM_QUERYENDSESSION, rechnet im  */
            break;                      /* eigenen Prozess und antwortet   */
        } else                          /* nicht: gilt als Nein            */
            task_yield_to_main();
    }
    wt[t].wait_reply = wr;
    wt[t].s_out--;
    return s_ans[t][d].done ? (long)s_ans[t][d].res : 0;
}

void act_flush(int t);                  /* user2.c                       */
/* warten (OLE-Querruf, olerpc.c): gesendete Nachrichten bearbeiten oder
   abgeben */
void user_sent_wait(int t)
{
    act_flush(t);
    if (wt[t].sent == 1)
        process_sent(t);
    else
        task_yield_to_main();
}

static void process_sent(int t)
{
    if (ole_xpend[t])                   /* OLE: Methodenaufrufe anderer Tasks */
        ole_xserve(t);
    proc_sent(t);
}
static void proc_sent(int t)
{
    struct wtask *k = &wt[t];
    struct wnd FAR *w;
    WORD h, m, wp;
    DWORD lp;
    long r;
    BYTE os, od, wr;
    if (k->sent != 1)
        return;
    /* Platz gleich wieder frei: sendet die Prozedur selbst etwas und der
       Empfaenger schickt darauf noch etwas hierher, bearbeitet sie das,
       waehrend sie wartet (Word 6 und Excel 5 beim erneuten Bearbeiten
       einer eingebetteten Tabelle: hin, zurueck, wieder hin) */
    h = k->s_hwnd; m = k->s_msg; wp = k->s_wp; lp = k->s_lp;
    os = k->in_s; od = k->in_d; wr = k->wait_reply;
    k->in_s = (BYTE)(k->s_from + 1);
    k->in_d = k->s_dep;
    k->wait_reply = 0;
    k->sent = 0;
    w = wptr(h);
    r = w ? call_proc(w, w->proc, h, m, wp, lp) : 0;
    if (k->in_s)                        /* sonst hat ReplyMessage schon geantwortet */
        sent_reply(k->in_s - 1, k->in_d, (DWORD)r);
    k->in_s = os; k->in_d = od; k->wait_reply = wr;
}

#define ticks()     mm_ticks()          /* 100 Hz, mmsystem.c             */
DWORD mm_ticks(void);
DWORD mm_tick0(void);                   /* Stand des letzten Aufrufs     */

static POINT mpos;
static DWORD key_tlast;                 /* Zeit der letzten Tastennachricht */
/* Zeitpunkt des Mausereignisses, das mouse_event gerade verarbeitet (in
   Takten wie ticks()): wann es beim Kernel eintraf, nicht wann die GUI es
   abholte. Vom Nutzer in 86Box gemeldet (386, Access/Word): war die GUI
   beschaeftigt, holte sie Loslassen und erneutes Druecken auf der
   Titelleiste im selben Durchgang ab - das galt als Doppelklick, das
   Fenster sprang beim Verschieben auf Vollbild. 0 = keins (jetzt) */
static DWORD mev_t;
BOOL post_msg(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    int t;
    struct wtask *k;
    if (!w)
        return 0;
    t = task_win(w);
    if (t < 0 || !wt[t].used) {
        if (w->internal)                /* Fenster der GUI selbst        */
            call_proc(w, w->proc, h, m, wp, lp);
        return 1;
    }
    k = &wt[t];
    if (m == WM_MOUSEMOVE && k->qt != k->qh) {  /* wie Windows: steht hinten */
        WORD l = (k->qt + NQ - 1) % NQ;     /* schon eine Bewegung, zaehlt  */
        MSG FAR *q = &TQ(k)[l];             /* nur die neue Stelle - sonst  */
        if (q->hwnd == h && q->message == m && q->wParam == wp) {
            q->lParam = lp;                 /* fuellt Ziehen die Schlange   */
            q->time = (mev_t ? mev_t : ticks()) * 10;   /* und das Loslassen */
            q->pt = mpos;                   /* geht verloren                */
            if (k->rt == k->qt)
                k->rt = l;                  /* Ziel neu bestimmen           */
            return 1;
        }
    }
    if ((WORD)(k->qt + 1) % NQ == k->qh)
        return 0;                       /* voll                          */
    TQ(k)[k->qt].hwnd = h;
    TQ(k)[k->qt].message = m;
    TQ(k)[k->qt].wParam = wp;
    TQ(k)[k->qt].lParam = lp;
    TQ(k)[k->qt].time = (mev_t && m >= 0x0200 && m <= 0x0209 ? mev_t : ticks()) * 10;
    if (m >= 0x0100 && m <= 0x0108) {   /* Tasten: jede eigene Zeit (die */
        if ((long)(TQ(k)[k->qt].time - key_tlast) <= 0) /* WM_CHAR haengt */
            TQ(k)[k->qt].time = key_tlast + 1;          /* daran, key_char) */
        key_tlast = TQ(k)[k->qt].time;
    }
    TQ(k)[k->qt].pt = mpos;
    k->qt = (k->qt + 1) % NQ;
    return 1;
}

/* Zeitgeber */
struct utimer __far utm[NTIM];          /* Set-/KillTimer in user2.c      */
short tm_hi;                            /* hoechster belegter Platz + 1    */

static int msg_ok(HWND filt, WORD lo, WORD hi, HWND h, WORD msg);
/* nur ansehen (PM_NOREMOVE) laesst den Zeitgeber faellig: SPlot sieht erst
   nach und holt dann mit GetMessage - so ging jeder Kurzhinweis verloren */
static int timer_due(int t, HWND filt, int remove, MSG FAR *out)
{
    short i, k = -1;
    DWORD now;
    if (!tm_hi)
        return 0;
    now = ticks();
    /* wer am laengsten faellig ist: sonst verdraengt ein schneller
       Zeitgeber die hinter ihm */
    for (i = 0; i < tm_hi; i++)
        if (utm[i].ms && utm[i].task == t && (long)(now - utm[i].due) >= 0 &&
            (k < 0 || (long)(utm[k].due - utm[i].due) > 0) &&
            msg_ok(filt, 0, 0, utm[i].h, 0))
            k = i;
    if (k < 0)
        return 0;
    if (remove)
        utm[k].due = now + TM_STEP(utm[k].ms);
    out->hwnd = utm[k].h; out->message = WM_TIMER;
    out->wParam = utm[k].id; out->lParam = utm[k].proc;
    out->time = now * 10; out->pt = mpos;
    return 1;
}

static struct wnd FAR *paint_win(int t)
{
    short i;
    if (pend_gen == win_gen &&
        (!pend_any || !(pend_pt & (t < 15 ? 1u << t : 0x8000u))))
        return 0;
    /* Access fragt je Taste hunderte Male, waehrend sein WM_PAINT wartet:
       ohne Neues bleibt der erste Treffer der erste (B23) */
    i = pend_any == 2 && pend_gen == win_gen && pw_i >= 0 && ww[pw_i].task == t ? pw_i : 0;
    for (; i < ww_top; i++)
        if (ww[i].used && ww[i].task == t && ww[i].need_paint && ww[i].visible &&
            vis_all(&ww[i])) {                  /* nicht unter verstecktem */
            pw_i = i;                           /* Elternteil (Access-Liste) */
            return &ww[i];
        }
    if (pend_any)
        pend_any = 1;                           /* gezeichnet: neu zaehlen */
    return 0;
}

static int cur_wants(int t);
int user_slp(int t);                    /* user2.c                       */
int user_task_has_work(int t)
{
    struct wtask *k = &wt[t];
    int n = user_slp(t);                        /* w32thr.c: Sleep, ...   */
    if (n < 2)
        return n;
    if (n == 3)
        goto msg;
    if (px_waiting(t))                          /* Vertreter eines Kunden */
        return px_ready(t);
    if (!k->waiting)
        return 1;
    if (k->wait_reply)
        return k->sent == 1 || ole_xpend[t];
msg:
    return k->qh != k->qt || k->quit || k->sent == 1 || ole_xpend[t] || paint_win(t) || timer_due_peek(t) ||
           mm_has_work(t) || cur_wants(t) || (hk_jr && hook_jr_due(t));
}

DWORD API GetTickCount(void);
/* Task-Manager: "Keine Rueckmeldung" wie IsHungAppWindow - es liegt
   etwas fuer die Task an, und sie hat seit 5 s keine Nachrichten mehr
   abgefragt (wartet sie in GetMessage, laeuft sie gleich) */
int px_unresp(int t);
int user_task_hung(int t)
{
    struct wtask *k = &wt[t];
    if (px_unresp(t))                   /* FX-Programm: 5 s ohne Aufruf */
        return 1;
    if (!k->used || (k->waiting && !px_waiting(t)))
        return 0;
    if (!(k->qh != k->qt || k->sent == 1 || paint_win(t)))
        return 0;
    return k->poll != 0xFFFFFFFFUL && GetTickCount() - k->poll > 5000UL;
}

int timer_due_peek(int t)
{
    short i;
    DWORD now = 0;
    BYTE got = 0;
    for (i = 0; i < tm_hi; i++)
        if (utm[i].ms && utm[i].task == t) {
            if (!got) {                 /* Stand vom Anfang der Runde     */
                now = mm_tick0();
                got = 1;
            }
            if ((long)(now - utm[i].due) >= 0)
                return 1;
        }
    return 0;
}

static DWORD kmsg_lp;                   /* Umschalttasten der letzten Taste */
BYTE ks_own;                            /* SetKeyboardState: Task + 1     */
short ks_get(short vk);                 /* user2.c                        */
BOOL API IsChild(HWND p, HWND h);
void API ReleaseCapture(void);
/* Filter von GetMessage/PeekMessage wie Windows: Fenster (samt Kindern)
   und Nummernbereich (0, 0 = alle). Word 6 holt sich nach einem Klick auf
   seine Werkzeugleiste die Mausnachrichten so gezielt aus der Schlange -
   ohne Filter bekam es Zeichnen/Zeitgeber und brach die Verfolgung ab */
static int msg_ok(HWND filt, WORD lo, WORD hi, HWND h, WORD msg)
{
    if (filt && h != filt && !IsChild(filt, h))
        return 0;
    if ((lo || hi) && lo <= hi && (msg < lo || msg > hi))
        return 0;
    return 1;
}
/* ---- Zeigerform und Groessengrenzen ----------------------------------
   Die Hauptschleife kann einem Programm nichts synchron senden: sie merkt
   WM_SETCURSOR (und WM_GETMINMAXINFO beim Ziehen am Rahmen) vor, der Task
   des Fensters schickt es sich beim naechsten Nachrichtenabruf selbst -
   wie unter Windows behaelt ein beschaeftigtes Programm so seinen Zeiger
   (Sanduhr). */
#define WM_SETCURSOR     0x0020
#define WM_GETMINMAXINFO 0x0024
#define HTCLIENT_ 1                     /* wie HTCLIENT/HTSIZE unten     */
#define HTSIZE_   0x100
static BYTE mkey;                       /* Maustasten der zuletzt abgeholten */
                                        /* Mausnachricht (GetKeyState)    */
static HWND sc_h;                       /* WM_SETCURSOR vorgemerkt       */
static WORD sc_ht, sc_msg;
static HWND mc_h;                       /* Klick vorgemerkt: beim Abholen */
static WORD mc_m;                       /* WM_PARENTNOTIFY und            */
static DWORD mc_lp;                     /* WM_MOUSEACTIVATE senden        */
static BYTE mc_act;                     /* danach erst aktivieren         */
static BYTE mc_ht = 1;                  /* Trefferzone: 1 HTCLIENT, 6/7   */
                                        /* Bildlaufleiste (WM_xSCROLL)    */
static HWND mm_req, mm_h;               /* MINMAXINFO angefragt / gilt   */

/* interne Trefferstelle (HTSIZE | Kanten) -> HT* von Windows */
static WORD ht_win(short ht)
{
    static const BYTE __far ed[16] = {
        0, 10, 11, 0, 12, 13, 14, 0, 15, 16, 17, 0, 0, 0, 0, 0 };
    if (ht & HTSIZE_)
        return ed[ht & 15];
    return (WORD)ht;
}
/* Vorgaben wie Windows, dann WM_GETMINMAXINFO an das Fenster (nur im
   eigenen Task); Ergebnis in mmc */
void minmax(struct wnd FAR *w)
{
    struct wnd FAR *p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    short b = p ? wnd_border(w) : 0;
    short pw = p ? p->cr.right - p->cr.left : SCR_W;
    short ph = p ? p->cr.bottom - p->cr.top : SCR_H;
    POINT mmi[5];                       /* MINMAXINFO (Stapel, Windows)  */
    mmi[0].x = mmi[0].y = 0;
    mmi[1].x = pw + 2 * b; mmi[1].y = ph + 2 * b;       /* MaxSize       */
    mmi[2].x = mmi[2].y = -b;                           /* MaxPosition   */
    if (p && (w->style & WS_CAPTION) == WS_CAPTION && mdi_is_kid(HW(w - ww))) {
        mmi[1].y += CAPH;                       /* MDI-Kind wie Windows 3.1 */
        mmi[2].y -= CAPH;                       /* (R_MSG MDI3): Titel aus  */
    }                                           /* dem Bild                 */
    mmi[3].x = 3 * CAPH + 2 * wnd_border(w) + 8;        /* MinTrackSize  */
    mmi[3].y = CAPH + 2 * wnd_border(w) + 8;
    mmi[4].x = SCR_W + 2 * wnd_border(w);               /* MaxTrackSize  */
    mmi[4].y = SCR_H + 2 * wnd_border(w);
    if (cur_task >= 0 && task_win(w) == cur_task)
        send_msg(HW(w - ww), WM_GETMINMAXINFO, 0, (DWORD)(void FAR *)mmi);
    fmemcpy(mmc, mmi, sizeof(mmi));
    mm_h = HW(w - ww);
}
/* Ende des Ziehens mit der Maus fuer den Task (Lage, Breite/Hoehe in
   right/bottom) */
static HWND mv_req;
static RECT __far mv_r;
static BYTE mv_sz;
static void wpos_geo(HWND h, short x, short y, short cx, short cy, WORD f, BYTE zchg);
/* liegt fuer Task t etwas vor (weckt ihn) */
static int cur_wants(int t)
{
    struct wnd FAR *w;
    return (sc_h && (w = wptr(sc_h)) != 0 && task_win(w) == t) ||
           (mv_req && (w = wptr(mv_req)) != 0 && task_win(w) == t) ||
           (mm_req && (w = wptr(mm_req)) != 0 && task_win(w) == t);
}
static HWND ht_route(HWND h, short x, short y);
static void q_route(int t);
static short hittest(struct wnd FAR *w, short x, short y);
static LONG def_cursor(HWND hw, short ht);
/* Vorgemerktes fuer Task t erledigen */
static void cur_pending(int t)
{
    struct wnd FAR *w;
    if (mm_req && (w = wptr(mm_req)) != 0 && task_win(w) == t) {
        mm_req = 0;
        minmax(w);
    }
    if (mv_req && (w = wptr(mv_req)) != 0 && task_win(w) == t) {
        HWND h = mv_req;                /* wie kbd_track: Klammer 0231h/  */
        mv_req = 0;                     /* 0232h um SetWindowPos          */
        send_msg(h, 0x0231, 0, 0);
        wpos_geo(h, mv_r.left, mv_r.top, mv_r.right, mv_r.bottom, mv_sz ? 0 : 1, 0);
        if (wptr(h))
            send_msg(h, 0x0232, 0, 0);
    } else if (mv_req && !wptr(mv_req))
        mv_req = 0;
    if (sc_h && (w = wptr(sc_h)) != 0 && task_win(w) == t) {
        HWND h = sc_h, o = sc_h;
        sc_h = 0;
        if (px_is_inst(w->hinst)) {             /* FX-Programm: ohne seine */
            def_cursor(h, (short)sc_ht);        /* Fensterprozedur         */
            return;
        }
        if (!capture && (h = ht_route(o, mpos.x, mpos.y)) != o) {
            struct wnd FAR *u = wptr(h);        /* HTTRANSPARENT: darunter */
            if (!u)
                return;
            sc_ht = ht_win(hittest(u, mpos.x, mpos.y));
        }
        send_msg(h, WM_SETCURSOR, h, MAKELONG(sc_ht, sc_msg));
    } else if (sc_h && !wptr(sc_h))
        sc_h = 0;
}
/* DefWindowProc: Zeiger nach der Trefferstelle; im Arbeitsbereich der
   Klassenzeiger des Fensters unter der Maus (hw) */
static LONG def_cursor(HWND hw, short ht)
{
    struct wnd FAR *u = wptr(hw);
    int i = 0;
    switch (ht) {
    case HTCLIENT_: {
        WORD c = u && u->cls ? cl[u->cls - 1].cursor : 0;
        if (!c)
            return 0;
        SetCursor(c);
        return 1;
    }
    case 10: case 11: i = 9; break;             /* links/rechts: W-O     */
    case 12: case 15: i = 10; break;            /* oben/unten: N-S       */
    case 13: case 17: i = 7; break;             /* NW-SO                 */
    case 14: case 16: i = 8; break;             /* NO-SW                 */
    }
    SetCursor(cursor_sys(i));
    return 1;
}
/* aus der Hauptschleife: Maus ueber h (Trefferstelle ht, Nachricht msg) */
static void cur_req(HWND h, struct wnd FAR *w, short ht, WORD msg)
{
    struct wnd FAR *tw = top_of(w);
    if (tw && (tw->style & WS_DISABLED)) {      /* modal gesperrt        */
        SetCursor(cursor_sys(0));
        return;
    }
    if (task_win(w) < 0) {                      /* ohne Task             */
        def_cursor(h, (short)ht_win(ht));
        return;
    }
    sc_h = h;
    sc_ht = ht_win(ht);
    sc_msg = msg;
}

/* Mausklick beim Abholen wie Windows 3.1 (SPY in WfW 3.11): erst
   WM_PARENTNOTIFY die Elternkette hinauf (Punkt je Elternteil im eigenen
   Arbeitsbereich), dann WM_MOUSEACTIVATE an das Fenster, wenn es nicht
   selbst das aktive ist - auch an Kinder des aktiven Fensters. Word 6
   beendet daran In-Place, wenn man neben das Objekt klickt. Aktiviert
   hat die Hauptschleife schon; 1 = Nachricht verwerfen (...ANDEAT) */
static int click_notify(MSG FAR *m)
{
    HWND h = m->hwnd;
    struct wnd FAR *w = wptr(h), FAR *t;
    short x, y;
    LONG r;
    if (!w)
        return 0;
    x = LOWORD(m->lParam) + w->cr.left;         /* Bildschirm            */
    y = HIWORD(m->lParam) + w->cr.top;
    while (mc_ht == 1 && (w->style & WS_CHILD) && !(w->exstyle & 0x0004L)) {  /* NOPARENTNOTIFY */
        HWND p = w->parent;
        struct wnd FAR *pw = wptr(p);
        if (!pw)
            break;
        send_msg(p, 0x0210, m->message, MAKELONG(x - pw->cr.left, y - pw->cr.top));
        if ((w = wptr(p)) == 0)
            break;
    }
    if (h == active || (w = wptr(h)) == 0 || (t = top_of(w)) == 0) {
        mc_act = 0;
        mc_ht = 1;
        return 0;
    }
    /* Bildlaufleiste: Trefferzone HTVSCROLL/HTHSCROLL, Nachricht
       WM_LBUTTONDOWN (WfW gemessen, R_MSG "USER.Durch.Bild.*") */
    r = send_msg(h, 0x0021, HW(t - ww), MAKELONG(mc_ht, mc_ht == 1 ? m->message : WM_LBUTTONDOWN));
    mc_ht = 1;
    /* MA_ACTIVATE(ANDEAT): jetzt aktivieren (Hauptschleife hat es fuer
       Klicks in den Arbeitsbereich aufgeschoben), MA_NOACTIVATE(ANDEAT)
       nicht - Access 2.0, Aufklappliste (R_MSG "USER.Durch.*") */
    if (mc_act && r != 3 && r != 4 && (w = wptr(h)) != 0 && (t = top_of(w)) != 0 &&
        HW(t - ww) != active)
        activate(HW(t - ww));
    mc_act = 0;
    return r == 2 || r == 4;                    /* MA_(NO)ACTIVATEANDEAT */
}

extern BYTE __far dy_next;              /* krnl.c DirectedYield           */
/* Stelle und Zeit der zuletzt geholten Nachricht (GetMessagePos/-Time) */
static struct { DWORD pos, zeit; } __far lmsg[NWT];
static void lm_set(int t, MSG FAR *m)
{
    lmsg[t].pos = MAKELONG(m->pt.x, m->pt.y);
    lmsg[t].zeit = m->time;
    if (sbz_h && m->wParam == 8 && (m->message == WM_VSCROLL || m->message == WM_HSCROLL) &&
        (sbz_h == m->hwnd || sbz_h == HIWORD(m->lParam)))
        sbz_h = 0;                      /* SB_ENDSCROLL: wieder die echte */
}
BOOL user_get_msg(MSG FAR *m, HWND filt, WORD lo, WORD hi, int remove, int wait)
{
    int t = cur_task;
    struct wtask *k;
    struct wnd FAR *w;
    MSG tmsg;
    int any = !filt && !lo && !hi;
    if (t < 0)
        return 0;
    k = &wt[t];
    k->poll = 0xFFFFFFFFUL;             /* Task-Manager: lebt noch - die Zeit
                                   traegt die Hauptschleife ein (FAPI-Aufruf) */
    /* bekommt ein Task immer sofort Nachrichten, kaeme die Hauptschleife
       nie dran (Server der FX-Programme, Eingabe, andere Tasks - PROGMAN
       hungerte so Programme aus): nach 16 Nachrichten ohne Abgabe einmal
       abgeben */
    if (++k->burst >= 16) {
        k->burst = 0;
        if (remove & 2)                 /* PM_NOYIELD: s. PeekMessage    */
            dy_next = (BYTE)(t + 1);
        task_yield_to_main();
    }
    remove &= 1;
    for (;;) {
        mm_task(t);
        /* PeekMessage mit Filter (Maus-/Tastenabfrage waehrend der Arbeit):
           wie unter Windows ohne OLE-Querrufe (dort WM_USER) */
        if (!wait && (filt || (hi && (lo > 0x0400 || hi < 0x0400))))
            proc_sent(t);
        else
            process_sent(t);
        if ((lo || hi) && k->qh != k->qt)
            act_flush(t);
        if (sc_h || mm_req || mv_req)           /* Ziehen fertig: ohne */
            cur_pending(t);                     /* weitere Mausbewegung */
        if (k->rt != k->qt || (capture && k->qh != k->qt))
            q_route(t);
        if (k->qh != k->qt) {
            MSG FAR *q = &TQ(k)[k->qh];
            /* veraltet: Windows schickt WM_ACTIVATE/WM_SETFOCUS sofort, hier
               liegen sie in der Schlange - ist die Lage inzwischen eine
               andere (zweiter Dialog direkt nach dem ersten, PROGMAN), setzte
               die alte Nachricht den Fokus falsch */
            /* Fenster schon zerstoert: Windows nimmt seine Nachrichten mit
               aus der Schlange (Access 2.0 beim Beenden: WM_DMLREG an das
               Horchfenster der DDEML nach DdeUninitialize -> Schutzverletzung) */
            if ((q->message == WM_ACTIVATE && (q->wParam ? q->hwnd != active : q->hwnd == active)) ||
                (q->message == WM_SETFOCUS && q->hwnd != focus) ||
                (q->hwnd && !wptr(q->hwnd))) {
                k->qh = (k->qh + 1) % NQ;
                continue;
            }
            if (!any) {                         /* erste passende suchen  */
                WORD i = k->qh, j;
                while (i != k->qt && !msg_ok(filt, lo, hi, TQ(k)[i].hwnd, TQ(k)[i].message))
                    i = (i + 1) % NQ;
                if (i == k->qt)
                    goto no_q;
                q = &TQ(k)[i];
                *m = *q;
                if (remove) {                   /* herausnehmen, Rest ruecken */
                    for (j = i; j != k->qh; j = (j + NQ - 1) % NQ)
                        TQ(k)[j] = TQ(k)[(j + NQ - 1) % NQ];
                    k->qh = (k->qh + 1) % NQ;
                }
            } else {
                *m = *q;
                if (remove)
                    k->qh = (k->qh + 1) % NQ;
            }
            if (remove && mc_h && mc_ht != 1 && m->hwnd == mc_h && m->message == mc_m) {
                mc_h = 0;                       /* Klick in Bildlaufleiste */
                if (click_notify(m))
                    continue;
            }
            if (m->message >= 0x0100 && m->message <= 0x0209)
                ks_own = 0;                     /* wieder die echten Tasten */
            if (m->message >= 0x0100 && m->message <= 0x0108)
                kmsg_lp = m->lParam;
            else if (m->message >= 0x0200 && m->message <= 0x0209) {
                /* Maus: Umschalttasten jetzt (Ziehen mit Strg/Umschalt) */
                WORD sh = kb_shift(0);
                kmsg_lp = (sh & KBDSHIFT_SHIFT ? 0x02000000UL : 0) |
                          (sh & KBDSHIFT_CTRL ? 0x04000000UL : 0) |
                          (sh & KBDSHIFT_ALT ? 0x20000000UL : 0);
                if (remove)                     /* GetKeyState: Stand dieser */
                    mkey = (BYTE)(m->wParam & 3);   /* Nachricht (Windows)   */
                if (remove && mc_h && m->hwnd == mc_h && m->message == mc_m &&
                    m->lParam == mc_lp) {
                    mc_h = 0;
                    if (click_notify(m))
                        continue;               /* ...ANDEAT: verworfen   */
                }
            }
            if (remove)
                lm_set(t, m);
            return m->message != WM_QUIT;
        }
    no_q:
        if (hk_jr && hook_journal())            /* Lernprogramm speist ein */
            continue;
        if (k->quit) {
            m->hwnd = 0; m->message = WM_QUIT; m->wParam = k->quitcode; m->lParam = 0;
            if (remove)
                k->quit = 0;
            return 0;
        }
        if ((w = paint_win(t)) != 0 && msg_ok(filt, lo, hi, HW(w - ww), WM_PAINT)) {
            m->hwnd = HW(w - ww); m->message = WM_PAINT; m->wParam = 0; m->lParam = 0;
            m->time = ticks() * 10; m->pt = mpos;
            if (remove)
                lm_set(t, m);
            return 1;
        }
        if (msg_ok(0, lo, hi, 0, WM_TIMER) && timer_due(t, filt, remove, &tmsg)) {
            *m = tmsg;
            if (remove)
                lm_set(t, m);
            return 1;
        }
        if (!wait)
            return 0;
        k->waiting = 1;
        k->burst = 0;
        task_yield_to_main();
        k->waiting = 0;
    }
}

/* ---- Eingabe (Hauptschleife) ---------------------------------------- */
BYTE mbtn;                              /* gedrueckte Tasten (auch menu.c) */
static BYTE mpress;                     /* gedrueckt seit GetAsyncKeyState */
static HWND drag;                       /* Verschieben am Titel          */
static short dgx, dgy;
static RECT dgr;
static BYTE dg_shown;
static BYTE dg_edge;                    /* Groesse: 1 links, 2 rechts,   */
                                        /* 4 oben, 8 unten; 0 = schieben */
static DWORD last_click;                /* Zeit des Klicks (Eintreffen)  */
static HWND last_click_h;
static POINT last_click_pt;
static DWORD ldown_t;                   /* Zeit des letzten Druecks links */
BYTE ldbl;                              /* er kam als Doppelklick (menu.c) */
static WORD dbl_t = 50;                 /* Doppelklick in Takten (10 ms) */
BYTE mswap;                             /* SwapMouseButton               */
static BYTE keystate[256];

/* Statics und Gruppenrahmen sind wie unter Windows durchlaessig
   (HTTRANSPARENT). Unterklasste (CTL3D im Office-4.2c-Setup, der Rahmen
   ueber der AutoLayout-Auswahl in PowerPoint 4) koennten WM_NCHITTEST
   selbst beantworten - die Hauptschleife kann es ihnen nicht synchron
   schicken. Sie bekommen den Klick deshalb nur, wenn an der Stelle kein
   anderes Steuerelement liegt ("Verzeichnis aendern..." im Rahmen
   "Verzeichnis:" war sonst nur ueber die Tastatur erreichbar). */
/* Klick fuer click_notify vormerken (nur Fenster von Win16-Tasks) */
void click_mark(HWND h, WORD m, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w || task_win(w) < 0 || px_is_inst(w->hinst))
        return;
    mc_h = h;
    mc_m = m;
    mc_lp = lp;
    mc_ht = 1;
}

static HWND child_at(HWND h, short x, short y)
{
    short i, tr;
    struct wnd FAR *b = 0, FAR *t = 0;
    /* Symbol: die Kinder liegen unsichtbar darunter (clip_win), der Klick
       gilt dem Symbol. Sonst traf er in Word 6 die Symbolleiste: Menue der
       rechten Taste, "Oeffnen", und der Doppelklick stellte nicht wieder
       her (28.12.2026) */
    if (wptr(h)->style & WS_MINIMIZE)
        return h;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *c = &ww[i];
        /* gesperrte Kinder uebergeht Windows, den Klick bekommt, was
           darunter liegt (R_MSG "USER.Durch.LeisteAus.*") */
        if (!c->used || !c->visible || !(c->style & WS_CHILD) || c->parent != h ||
            (c->style & WS_DISABLED) || !rhit(&c->wr, x, y))
            continue;
        tr = 0;
        if (c->cls == 2)                            /* STATIC                */
            tr = c->proc == static_proc ? 2 : 1;
        else if (c->cls == 1 && (c->style & 0x0F) == 7)     /* Gruppenrahmen */
            tr = c->proc == button_proc ? 2 : 1;
        if (tr == 2)
            continue;
        if (tr) {
            if (!t || c->z > t->z)
                t = c;
        } else if (!b || sib_over(c, b, b->z))      /* wie beim Zeichnen  */
            b = c;
    }
    if (!b)
        b = t;
    return b ? child_at(HW(b - ww), x, y) : h;
}

static HWND win_at(short x, short y)
{
    short i;
    struct wnd FAR *b = 0;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *w = &ww[i];
        if (!w->used || !w->visible || (w->style & WS_CHILD) || !rhit(&w->wr, x, y))
            continue;
        if (!b || w->z > b->z)
            b = w;
    }
    return b ? child_at(HW(b - ww), x, y) : 0;
}

/* Fenster unter x/y wie Windows 3.1: WM_NCHITTEST an das Fenster, das die
   Hauptschleife gefunden hat (nur Kinder eines Win16-Tasks, im Task -
   synchron geht es nur dort). Antwortet es HTTRANSPARENT, bekommt die
   Maus das naechste Geschwister darunter, sonst der Elternteil (SPY in
   WfW 3.11: Access 2.0 laesst so Klicks auf seine Formularbereiche ans
   Formular durch, das die Felder und Aufklapplisten selbst fuehrt). */
static HWND ht_route(HWND h, short x, short y)
{
    short n, i;
    for (n = 0; n < 8; n++) {
        struct wnd FAR *w = wptr(h), FAR *b = 0;
        if (!w || !(w->style & WS_CHILD) || task_win(w) != cur_task ||
            px_is_inst(w->hinst))
            return h;
        if ((short)send_msg(h, 0x0084, 0, MAKELONG(x, y)) != -1)
            return h;
        if ((w = wptr(h)) == 0)
            return h;
        for (i = 0; i < ww_top; i++) {            /* Geschwister darunter  */
            struct wnd FAR *c = &ww[i];
            if (c == w || !c->used || !c->visible || !(c->style & WS_CHILD) ||
                c->parent != w->parent || c->z >= w->z || !rhit(&c->wr, x, y) ||
                (c->style & WS_DISABLED))
                continue;
            if (!b || c->z > b->z)
                b = c;
        }
        h = b ? child_at(HW(b - ww), x, y) : w->parent;
    }
    return h;
}

/* Mausnachrichten in der Schlange von Task t beim Abholen ihrem Fenster
   zuordnen wie die Systemschlange von Windows 3.1: hat ein Fenster des
   Tasks inzwischen die Maus eingefangen (SetCapture), bekommt es auch,
   was vorher schon anstand (SPY in WfW 3.11: Access 2.0 faengt beim Klick
   auf den Pfeil die Maus mit seiner Aufklappliste ein, das Loslassen
   kommt dort an - bei uns ging es an das Formular, Access sah die Taste
   oben und klappte die Liste nicht auf); sonst WM_NCHITTEST (ht_route).
   k->rt merkt, bis wohin geprueft ist - doppelt geprueft schadet nicht */
static void q_route(int t)
{
    struct wtask *k = &wt[t];
    WORD qh = k->qh, n = (k->qt + NQ - qh) % NQ, d = (k->rt + NQ - qh) % NQ, i;
    struct wnd FAR *cw = capture ? wptr(capture) : 0;
    if (cw && (task_win(cw) != t || px_is_inst(cw->hinst)))
        cw = 0;
    if (d > n)
        d = 0;
    for (i = cw ? 0 : d; i < n; i++) {
        MSG FAR *q = &TQ(k)[(qh + i) % NQ];
        HWND o = q->hwnd, h;
        struct wnd FAR *w;
        if (q->message < 0x0200 || q->message > 0x0209 || !o || o == capture)
            continue;
        if (cw) {                               /* eingefangen            */
            q->hwnd = capture;
            q->lParam = MAKELONG(q->pt.x - cw->cr.left, q->pt.y - cw->cr.top);
            continue;
        }
        h = ht_route(o, q->pt.x, q->pt.y);
        if (k->qh != qh)                        /* Schlange veraendert    */
            return;
        if (h == o || (w = wptr(h)) == 0)
            continue;
        q = &TQ(k)[(qh + i) % NQ];
        if ((q->message == 0x0203 || q->message == 0x0206 || q->message == 0x0209) &&
            !(w->cls && (cl[w->cls - 1].style & 0x0008)))
            q->message--;                       /* ohne CS_DBLCLKS: ...DOWN */
        q->hwnd = h;
        q->lParam = MAKELONG(q->pt.x - w->cr.left, q->pt.y - w->cr.top);
        if (mc_h == o && (mc_m == q->message || mc_m == q->message + 1)) {
            mc_h = h;                           /* Klick vorgemerkt       */
            mc_m = q->message;
            mc_lp = q->lParam;
        }
    }
    k->rt = (qh + n) % NQ;
}

#define HTCLIENT 1
#define HTCAPTION 2
#define HTSYSMENU 3
#define HTMENU 5
#define HTHSCROLL 6
#define HTVSCROLL 7
#define HTMIN 8
#define HTMAX 9
#define HTSIZE 0x100                    /* | Kanten wie dg_edge          */
#define SZ_CORNER 16                    /* Eckbereich am Rahmen          */
static short hittest(struct wnd FAR *w, short x, short y)
{
    short b = wnd_border(w);
    if (w->style & WS_MINIMIZE)
        return rhit(&w->wr, x, y) ? HTCAPTION : 0;
    if (rhit(&w->cr, x, y))
        return HTCLIENT;
    if ((w->style & WS_THICKFRAME) && !(w->style & WS_MAXIMIZE) && rhit(&w->wr, x, y) &&
        (x < w->wr.left + b || x >= w->wr.right - b ||
         y < w->wr.top + b || y >= w->wr.bottom - b)) {
        short e = 0;                    /* Rahmen: Groesse aendern       */
        if (x < w->wr.left + SZ_CORNER) e |= 1;
        else if (x >= w->wr.right - SZ_CORNER) e |= 2;
        if (y < w->wr.top + SZ_CORNER) e |= 4;
        else if (y >= w->wr.bottom - SZ_CORNER) e |= 8;
        if (x >= w->wr.left + b && x < w->wr.right - b)
            e &= 12;                    /* oben/unten: nur dort Ecken    */
        if (y >= w->wr.top + b && y < w->wr.bottom - b)
            e &= 3;                     /* links/rechts ebenso           */
        if (e)
            return HTSIZE | e;
    }
    if ((w->style & WS_VSCROLL) && x >= w->cr.right && x < w->cr.right + SBW &&
        y >= w->cr.top && y < w->cr.bottom)
        return HTVSCROLL;
    if ((w->style & WS_HSCROLL) && y >= w->cr.bottom && y < w->cr.bottom + SBW &&
        x >= w->cr.left && x < w->cr.right)
        return HTHSCROLL;
    if (w->menu && !(w->style & WS_CHILD) && menu_bar_hit(w, x, y) != -1)
        return HTMENU;
    if ((w->style & WS_CAPTION) == WS_CAPTION && y >= w->wr.top + b && y < w->wr.top + b + CAPH) {
        short xr = w->wr.right - b;
        if ((w->style & WS_SYSMENU) && x < w->wr.left + b + CAPH)
            return HTSYSMENU;
        if (w->style & WS_MAXIMIZEBOX) {
            if (x >= xr - CAPH)
                return HTMAX;
            xr -= CAPH;
        }
        if ((w->style & WS_MINIMIZEBOX) && x >= xr - CAPH)
            return HTMIN;
        return HTCAPTION;
    }
    return 0;
}

/* Groesse dgr an die Grenzen (WM_GETMINMAXINFO, sonst Vorgaben) halten;
   e = gezogene Kanten wie dg_edge */
static void size_clamp(struct wnd FAR *w, BYTE e)
{
    short mw, mh, xw, xh;
    if (mm_h != HW(w - ww))
        minmax(w);                              /* nur Vorgaben (Hauptschl.) */
    mw = mmc[3].x; mh = mmc[3].y; xw = mmc[4].x; xh = mmc[4].y;
    if (dgr.right - dgr.left < mw) {
        if (e & 1) dgr.left = dgr.right - mw; else dgr.right = dgr.left + mw;
    }
    if (dgr.right - dgr.left > xw) {
        if (e & 1) dgr.left = dgr.right - xw; else dgr.right = dgr.left + xw;
    }
    if (dgr.bottom - dgr.top < mh) {
        if (e & 4) dgr.top = dgr.bottom - mh; else dgr.bottom = dgr.top + mh;
    }
    if (dgr.bottom - dgr.top > xh) {
        if (e & 4) dgr.top = dgr.bottom - xh; else dgr.bottom = dgr.top + xh;
    }
}

static void drag_xor(void)
{
    HDC dc = dc_get(0, 0, 0);
    RECT r;
    if (!dc)
        return;
    SetROP2(dc, 6);                     /* R2_NOT                        */
    rset(&r, dgr.left, dgr.top, dgr.right, dgr.top + 2); dc_invert(dc, &r);
    rset(&r, dgr.left, dgr.bottom - 2, dgr.right, dgr.bottom); dc_invert(dc, &r);
    rset(&r, dgr.left, dgr.top + 2, dgr.left + 2, dgr.bottom - 2); dc_invert(dc, &r);
    rset(&r, dgr.right - 2, dgr.top + 2, dgr.right, dgr.bottom - 2); dc_invert(dc, &r);
    dc_release(dc);
}

static void sb_post(void)
{
    struct wnd FAR *w = wptr(sbm.h);
    WORD pos;
    if (!w)
        return;
    pos = sbm.code == 4 || sbm.code == 5 ? sbm.pos : 0;
    if (sbm.ctl)                /* Steuerelement: an das Elternfenster */
        post_msg(w->parent, sbm.v ? WM_VSCROLL : WM_HSCROLL, sbm.code,
                 MAKELONG(pos, sbm.h));
    else
        post_msg(sbm.h, sbm.v ? WM_VSCROLL : WM_HSCROLL, sbm.code, MAKELONG(pos, 0));
}
/* Stelle x, y der Leiste: 0/1 Pfeile, 2/3 Schaft, 5 Schieber, -1 nichts */
static short sb_part(struct wnd FAR *w, int v, short x, short y)
{
    short a = v ? y - w->cr.top : x - w->cr.left;
    short len = v ? w->cr.bottom - w->cr.top : w->cr.right - w->cr.left;
    short th;
    if ((SBDIS(w, v) & 1) && a < SBW || (SBDIS(w, v) & 2) && a >= len - SBW ||
        SBDIS(w, v) == 3)                               /* gesperrt      */
        return -1;
    if (a < SBW) return 0;                              /* SB_LINEUP     */
    if (a >= len - SBW) return 1;                       /* SB_LINEDOWN   */
    if (w->sb[v][1] <= w->sb[v][0]) return -1;
    th = SBW + sb_thumb(w, v, len - 3 * SBW);
    if (a < th) return 2;                               /* SB_PAGEUP     */
    if (a >= th + SBW) return 3;                        /* SB_PAGEDOWN   */
    sbm.off = a - th;
    return 5;
}
static void sb_down(struct wnd FAR *w, int v, short x, short y, int ctl)
{
    short c;
    sbm.drag = 0;
    sbm.h = 0;
    if ((c = sb_part(w, v, x, y)) < 0)
        return;
    sbm.h = HW(w - ww);
    sbm.v = (BYTE)v;
    sbm.ctl = (BYTE)ctl;
    sbm.code = (BYTE)c;
    if (c == 5) {
        sbm.pos = w->sb[v][2];
        sbm.drag = 1;
        return;
    }
    sb_post();
    sbm.next = 0;
}
static void sb_neu(struct wnd FAR *w)           /* Leiste neu zeichnen   */
{
    if (sbm.ctl)
        invalidate(w, 0, 0);
    else
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
}
static int sb_mouse(short x, short y, BYTE btn, int moved)
{
    struct wnd FAR *w = wptr(sbm.h);
    if (!sbm.h)
        return 0;
    if (!w) {
        sbm.h = 0;
        return 0;
    }
    (void)moved;                        /* immer rechnen: SetCursorPos und
                                           schnelles Loslassen bringen die
                                           neue Stelle erst mit dem Knopf    */
    if (sbm.drag) {
        short v = sbm.v, len = (v ? w->cr.bottom - w->cr.top : w->cr.right - w->cr.left) - 3 * SBW;
        short a = (v ? y - w->cr.top : x - w->cr.left) - SBW - sbm.off;
        short FAR *s = w->sb[v];
        if (a < 0) a = 0;
        if (a > len) a = len;
        if (len > 0) {
            short np = s[0] + (short)((long)a * ((long)s[1] - s[0]) / len);
            if (np != sbm.pos) {
                sbm.pos = np;
                if (w->task < 0 || px_is(w->task))
                    s[2] = np;                  /* eigene Programme       */
                else {
                    sbz_h = sbm.h; sbz_v = sbm.v; sbz_pos = np;
                }
                sb_neu(w);
                sbm.code = 5;
                sb_post();
            }
        }
    }
    if (!(btn & 1)) {
        if (sbm.drag) {
            sbm.code = 4;                               /* THUMBPOSITION */
            sb_post();
            if (sbm.pos != w->sb[sbm.v][2])             /* zurueck, falls das */
                sb_neu(w);                              /* Programm nichts tut */
        }
        sbm.code = 8;                                   /* SB_ENDSCROLL  */
        sb_post();
        sbm.h = 0;
        sbm.drag = 0;
    }
    return 1;
}
/* steht die vorige Meldung der Leiste noch in der Schlange? Dann keine
   weitere: ein langsames Programm rollte sonst nach dem Loslassen weiter */
static int sb_wartet(struct wnd FAR *w)
{
    HWND h = sbm.ctl ? w->parent : sbm.h;
    WORD i, m = sbm.v ? WM_VSCROLL : WM_HSCROLL;
    struct wtask *k;
    if ((w = wptr(h)) == 0 || w->task < 0)
        return 0;
    k = &wt[w->task];
    for (i = k->qh; i != k->qt; i = (i + 1) % NQ)
        if (TQ(k)[i].hwnd == h && TQ(k)[i].message == m)
            return 1;
    return 0;
}
static void sb_repeat(void)
{
    DWORD now = ticks();
    struct wnd FAR *w;
    if (!sbm.h || sbm.drag || !(mbtn & 1))
        return;
    if (!sbm.next) {
        sbm.next = now + 35;
        return;
    }
    if ((long)(now - sbm.next) >= 0) {
        sbm.next = now + 6;
        /* nur solange die Maus noch auf demselben Teil steht: der Schieber
           haelt beim Blaettern unter ihr an (wie Windows) */
        if ((w = wptr(sbm.h)) != 0 && rhit(&w->wr, mpos.x, mpos.y) &&
            (sbm.ctl || !rhit(&w->cr, mpos.x, mpos.y)) &&
            sb_part(w, sbm.v, mpos.x, mpos.y) == sbm.code && !sb_wartet(w))
            sb_post();
    }
}

/* Steuerelement SCROLLBAR (Klasse wie Windows): Werte in w->sb[v],
   v = SBS_VERT; Meldungen WM_xSCROLL gehen ans Elternfenster mit dem
   eigenen Griff in HIWORD(lParam) */
#define SBS_VERT    0x0001
#define SBS_SIZEBOX 0x0008
static int is_sbctl(struct wnd FAR *w)
{
    return w->cls && w->internal && !fstricmp(cl[w->cls - 1].name, "SCROLLBAR");
}
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
static void sbctl_paint(struct wnd FAR *w)
{
    HDC dc = dc_get(HW(w - ww), 1, 0);
    short l = w->cr.left, t = w->cr.top, r = w->cr.right, b = w->cr.bottom, p, k;
    HBRUSH br;
    RECT rc;
    if (!dc)
        return;
    /* wie Windows 3.1 (R_CTL USER.Ctl.Farbe): Schaft mit dem Pinsel aus
       WM_CTLCOLOR (CTLCOLOR_SCROLLBAR, DefWindowProc: hellgrau) */
    br = (w->style & SBS_SIZEBOX) ? 0 : ctl_color(HW(w - ww), dc, 5, 0, 0);
    if (w->style & SBS_SIZEBOX)
        dc_rawfill(dc, l, t, r, b, sc(C_BTN));
    else if (w->style & SBS_VERT) {
        k = r - l;
        ui_bevel(dc, l, t, r, t + k, 0); arrow(dc, l + (k - SBW) / 2, t, 0, SBC(w, 1, 1));
        ui_bevel(dc, l, b - k, r, b, 0); arrow(dc, l + (k - SBW) / 2, b - k, 1, SBC(w, 1, 2));
        rc.left = 0; rc.top = k; rc.right = r - l; rc.bottom = b - t - k;
        if (br) FillRect(dc, &rc, br); else
        dc_rawfill(dc, l, t + k, r, b - k, 7);
        if (b - t > 3 * k && w->sb[1][1] > w->sb[1][0] && w->enabled && SBDIS(w, 1) != 3) {
            p = t + k + sb_thumb(w, 1, b - t - 3 * k);
            ui_bevel(dc, l, p, r, p + k, 0);
        }
    } else {
        k = b - t;
        ui_bevel(dc, l, t, l + k, b, 0); arrow(dc, l, t + (k - SBW) / 2, 2, SBC(w, 0, 1));
        ui_bevel(dc, r - k, t, r, b, 0); arrow(dc, r - k, t + (k - SBW) / 2, 3, SBC(w, 0, 2));
        rc.left = k; rc.top = 0; rc.right = r - l - k; rc.bottom = b - t;
        if (br) FillRect(dc, &rc, br); else
        dc_rawfill(dc, l + k, t, r - k, b, 7);
        if (r - l > 3 * k && w->sb[0][1] > w->sb[0][0] && w->enabled && SBDIS(w, 0) != 3) {
            p = l + k + sb_thumb(w, 0, r - l - 3 * k);
            ui_bevel(dc, p, t, p + k, b, 0);
        }
    }
    dc_release(dc);
}
LONG WPROC sbctl_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    BYTE ps[32];
    if (!w)
        return 0;
    switch (m) {
    case WM_PAINT:
        BeginPaint(h, (void FAR *)ps);
        sbctl_paint(w);
        EndPaint(h, (void FAR *)ps);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        if (w->style & SBS_SIZEBOX)
            return 0;
        sb_down(w, (w->style & SBS_VERT) != 0,
                (short)LOWORD(lp) + w->cr.left, (short)HIWORD(lp) + w->cr.top, 1);
        /* Fokus nur mit WS_TABSTOP (R_MSG "USER.Durch.Leiste*"). Word 6
           legt so eine Leiste in seine Aufklapplisten; mit dem Fokus wurde
           die Liste aktiv und Word klappte sie zu (30.12.2026) */
        if (w->style & 0x00010000UL)
            SetFocus(h);
        return 0;
    case 0x0087:                        /* WM_GETDLGCODE: Pfeile selbst  */
        return 1;                       /* DLGC_WANTARROWS               */
    case WM_KEYDOWN: {                  /* Tastatur wie Windows: Pfeile,  */
        WORD c = 0xFFFF;                /* Bild, Pos1/Ende -> WM_xSCROLL */
        if (wp == 0x25 || wp == 0x26) c = 0;            /* SB_LINEUP     */
        else if (wp == 0x27 || wp == 0x28) c = 1;       /* SB_LINEDOWN   */
        else if (wp == 0x21) c = 2;                     /* SB_PAGEUP     */
        else if (wp == 0x22) c = 3;                     /* SB_PAGEDOWN   */
        else if (wp == 0x24) c = 6;                     /* SB_TOP        */
        else if (wp == 0x23) c = 7;                     /* SB_BOTTOM     */
        if (c != 0xFFFF && !(w->style & SBS_SIZEBOX)) {
            send_msg(w->parent, (w->style & SBS_VERT) ? WM_VSCROLL : WM_HSCROLL, c,
                     MAKELONG(0, h));
            send_msg(w->parent, (w->style & SBS_VERT) ? WM_VSCROLL : WM_HSCROLL, 8,
                     MAKELONG(0, h));           /* SB_ENDSCROLL          */
        }
        return 0;
    }
    }
    return DefWindowProc(h, m, wp, lp);
}

static BYTE moddn;
static void mod_sync(HWND h, WORD sh);
/* ReleaseCapture: wie Windows 3.1 eine Mausbewegung ohne Bewegung
   nachschieben (WM_SETCURSOR, WM_MOUSEMOVE ans Fenster unter dem Zeiger).
   Excel 5 holt sich so in der Leerlaufschleife (SetCapture,
   ReleaseCapture) eine Mausnachricht, in der Windows-Spur kommen sie an
   derselben Stelle; ohne sie blieb nach dem Schriftfeld die Sanduhr */
BYTE mm_fake;
/* zweiter Klick ein Doppelklick? Wie Windows 3.1: innerhalb der
   Doppelklickzeit (Eintreffen, mev_t) und im Rechteck SM_CXDOUBLECLK x
   SM_CYDOUBLECLK (4 x 4) um den ersten */
static int dbl_near(DWORD now, short x, short y)
{
    short dx = x - last_click_pt.x, dy = y - last_click_pt.y;
    return now - last_click < dbl_t && dx >= -2 && dx <= 2 && dy >= -2 && dy <= 2;
}
/* Takt des Kernels (untere 16 Bit) -> Zeit wie ticks(); ticks() laeuft
   in den unteren 16 Bit gleich mit DosQTicks */
static DWORD ev_ticks(WORD t)
{
    DWORD now = ticks();
    return now - (WORD)((WORD)now - t);
}
/* gezogenes Fenster an seinen Platz dgr */
static void drag_go(struct wnd FAR *w)
{
    struct wnd FAR *pp = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    short ox = pp ? pp->cr.left : 0, oy = pp ? pp->cr.top : 0;
    /* Win16-Fenster: wie Windows 3.1 im Task ueber SetWindowPos
       (WM_WINDOWPOS*, cur_pending); FX-Programme direkt */
    if (task_win(w) >= 0 && !px_is_inst(w->hinst)) {
        mv_req = drag;
        rset(&mv_r, dgr.left - ox, dgr.top - oy, dgr.right - dgr.left,
             dgr.bottom - dgr.top);
        mv_sz = dg_edge != 0;
    } else
        win_move(w, dgr.left - ox, dgr.top - oy, dgr.right - dgr.left,
                 dgr.bottom - dgr.top);
}
static RECT __far dg0;                  /* Lage beim Anfassen            */
static BYTE __far dg_neu;               /* ausgefuellt: Schritt steht an */
void mouse_event(short x, short y, BYTE btn)
{
    HWND h;
    struct wnd FAR *w;
    BYTE down, up;
    short ht;
    int moved;
    mou_clip(&x, &y);
    moved = x != mpos.x || y != mpos.y || mm_fake;
    mm_fake = 0;
    if (mswap)
        btn = (btn & ~3) | ((btn & 1) << 1) | ((btn & 2) >> 1);
    down = btn & ~mbtn; up = mbtn & ~btn;
    mpress |= down;
    if (down & 1) {                             /* Systemfeld: Doppelklick */
        DWORD now = mev_t ? mev_t : ticks();    /* (sys_menu, menu_track) */
        ldbl = now - ldown_t < dbl_t;
        ldown_t = now;
    }
    if (down && moddn)                          /* Umschalt/Strg los?    */
        mod_sync(focus ? focus : active, kb_shift(0));
    mpos.x = x; mpos.y = y;
    if (moved)
        gdi_cursor(x, y);
    if (menu_input_mouse(x, y, btn)) {
        mbtn = btn;
        return;
    }
    if (sb_mouse(x, y, btn, moved)) {
        mbtn = btn;
        return;
    }
    mbtn = btn;
    if (drag) {
        w = wptr(drag);
        if (moved && w) {
            if (!dg_shown) dg0 = w->wr;
            else if (!dsk_full) drag_xor();
            dgr = dg0;
            if (!dg_edge) {
                dgr.left += x - dgx; dgr.right += x - dgx;
                dgr.top += y - dgy; dgr.bottom += y - dgy;
            } else {                    /* Groesse: Kanten mitziehen     */
                if (dg_edge & 1) dgr.left += x - dgx;
                if (dg_edge & 2) dgr.right += x - dgx;
                if (dg_edge & 4) dgr.top += y - dgy;
                if (dg_edge & 8) dgr.bottom += y - dgy;
            }
            dsk_snap(&dgr, dg_edge);
            if (dg_edge) size_clamp(w, dg_edge);
            if (dsk_full) dg_neu = 1;           /* user_input verschiebt */
            else drag_xor();
            dg_shown = 1;
        }
        if (up & 1) {
            if (dg_shown && !dsk_full) drag_xor();
            if (w && dg_shown && (dg_neu || !dsk_full))
                drag_go(w);
            dg_shown = dg_neu = 0;
            drag = 0;
        }
        return;
    }
    h = capture ? capture : win_at(x, y);
    w = wptr(h);
    if (!w) {
        if (moved && !capture)                  /* Hintergrund: Pfeil    */
            SetCursor(cursor_sys(0));
        return;
    }
    if (ulim.sysm && !capture && !sysm_ok(w)) {     /* systemmodal      */
        if (down)
            MessageBeep_c();
        return;
    }
    ht = hittest(w, x, y);
    if (capture)
        ht = HTCLIENT;
    else if (moved || down)
        cur_req(h, w, ht, (down & 1) ? WM_LBUTTONDOWN : (down & 2) ? WM_RBUTTONDOWN : WM_MOUSEMOVE);
    if (down) {
        struct wnd FAR *tw = top_of(w);
        /* modale Sperre: deaktivierte Fenster bekommen nichts */
        if (tw && (tw->style & WS_DISABLED)) {
            h = pop_click(HW(tw - ww));         /* Dialog davor nach vorn */
            w = wptr(h);                        /* nie das gesperrte      */
            if (w && !(w->style & WS_DISABLED)) /* selbst (Delphi: der    */
                activate(h);                    /* Dialog gehoert dem     */
            return;                             /* Programmfenster)       */
        }
        /* Klick in den Arbeitsbereich eines Win16-Fensters: wie Windows
           3.1 erst beim Abholen nach WM_MOUSEACTIVATE aktivieren
           (click_notify) - Access 2.0 antwortet in seiner Aufklappliste
           MA_NOACTIVATE; wurde sie hier aktiv, schloss Access sie schon
           bei WM_NCACTIVATE(0) des Hauptfensters und zeichnete alles neu */
        if (!capture && (ht == HTCLIENT ||
                         ((ht == HTVSCROLL || ht == HTHSCROLL) && (down & 1))) &&
            !(w->style & WS_DISABLED) &&
            task_win(w) >= 0 && !px_is_inst(w->hinst) && tw && HW(tw - ww) != active)
            mc_act = 1;
        /* Klick ins schon aktive Win16-Fenster: Windows 3.1 laesst auch die
           Reihenfolge, wie sie ist (R_MSG "Oben.Klick.*") */
        else if (!tw || HW(tw - ww) != active || task_win(w) < 0 || px_is_inst(w->hinst))
            activate(h);
        {                                       /* MDI-Kind darunter aktivieren */
            struct wnd FAR *q = w;
            while (q && (q->style & WS_CHILD)) {
                if (mdi_is_kid(HW(q - ww))) {
                    /* wie Windows 3.1 direkt, ohne WM_MDIACTIVATE an den
                       Client (PowerPoint unterklasst ihn; dessen Prozedur
                       lief hier in der Hauptschleife - Ausnahme 13 beim
                       Klick in die Folie) */
                    mdi_click_act(HW(q - ww));
                    break;
                }
                q = wptr(q->parent);
            }
        }
        /* Win16-Programme: kein Fokus beim Klick (wie Windows - die
           Steuerelemente holen ihn selbst in WM_LBUTTONDOWN, Listen,
           Knoepfe, Felder auch bei uns). Excel 5 fuehrt den Fokus seiner
           Symbolleisten-Felder selbst; die hier geposteten WM_KILLFOCUS/
           WM_SETFOCUS kamen erst nach seinem eigenen SetFocus an und
           brachten die Reihenfolge durcheinander */
        if (w->style & WS_CHILD && w->enabled && focus != h &&
            (w->task < 0 || px_is(w->task))) {
            if (focus)
                post_msg(focus, WM_KILLFOCUS, h, 0);
            post_msg(h, WM_SETFOCUS, focus, 0);
            focus = h;
        }
    }
    if ((ht == HTMIN || ht == HTMAX) && (down & 1)) {
        post_msg(h, WM_SYSCOMMAND, ht == HTMIN ? SC_MINIMIZE :
                 (w->style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE, 0);
        return;
    }
    if (ht == HTCAPTION && (down & 1)) {
        DWORD now = mev_t ? mev_t : ticks();
        if (last_click_h == h && dbl_near(now, x, y)) {
            last_click_h = 0;                   /* Doppelklick           */
            if (w->style & WS_MINIMIZE)
                post_msg(h, WM_SYSCOMMAND, SC_RESTORE, 0);
            else if (w->style & WS_MAXIMIZEBOX)
                post_msg(h, WM_SYSCOMMAND, (w->style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE, 0);
            return;
        }
        last_click = now;
        last_click_h = h;
        last_click_pt.x = x; last_click_pt.y = y;
        if (w->style & WS_MAXIMIZE)
            return;                             /* nicht verschieben     */
        drag = (w->style & WS_CHILD) ? h : HW(top_of(w) - ww);
        dgx = x; dgy = y;
        dg_shown = 0;
        dg_edge = 0;
        return;
    }
    if ((ht & HTSIZE) && (down & 1)) {         /* am Rahmen ziehen      */
        drag = h;
        dgx = x; dgy = y;
        dg_shown = 0;
        dg_edge = (BYTE)ht;
        def_cursor(h, (short)ht_win(ht));      /* Groessenzeiger halten */
        mm_h = 0;                               /* Grenzen beim Task     */
        mm_req = task_win(w) >= 0 && !px_is_inst(w->hinst) ? h : 0;  /* anfragen */
        return;
    }
    if (ht == HTMENU && (down & 1)) {
        post_msg(HW(top_of(w) - ww), WM_SYSCOMMAND, SC_MOUSEMENU, MAKELONG(x, y));
        return;
    }
    if ((ht == HTVSCROLL || ht == HTHSCROLL) && (down & 1)) {
        sb_down(w, ht == HTVSCROLL, x, y, 0);
        if (mc_act) {                   /* Aktivieren nach WM_MOUSEACTIVATE */
            if (sbm.h) {                /* beim Abholen der ersten       */
                mc_h = h;               /* WM_xSCROLL (Access 2.0: Liste */
                mc_m = ht == HTVSCROLL ? WM_VSCROLL : WM_HSCROLL;   /* bleibt offen) */
                mc_ht = (BYTE)ht;
            } else {                    /* nichts zu rollen: gleich       */
                mc_act = 0;
                activate(h);
            }
        }
        return;
    }
    if ((ht == HTSYSMENU || ht == HTCAPTION) && (down & 3)) {   /* rechts:    */
        last_click = mev_t ? mev_t : ticks();
        last_click_h = h;
        last_click_pt.x = x; last_click_pt.y = y;
        post_msg(h, WM_SYSCOMMAND, SC_MOUSEMENU, MAKELONG(x, y));
        return;
    }
    if (ht != HTCLIENT || (w->style & WS_DISABLED))
        return;
    {
        DWORD lp = MAKELONG(x - w->cr.left, y - w->cr.top);
        WORD kf = (btn & 1) | ((btn & 2) ? 2 : 0);
        if (moved)
            post_msg(h, WM_MOUSEMOVE, kf, lp);
        if (down & 1) {
            /* Doppelklick nur fuer Klassen mit CS_DBLCLKS (wie Windows) */
            DWORD now = mev_t ? mev_t : ticks();
            if (w->cls && (cl[w->cls - 1].style & 0x0008) && last_click_h == h
                && dbl_near(now, x, y)) {
                last_click_h = 0;
                post_msg(h, WM_LBUTTONDBLCLK, kf, lp);
                click_mark(h, WM_LBUTTONDBLCLK, lp);
            } else {
                last_click = now;
                last_click_h = h;
                last_click_pt.x = x; last_click_pt.y = y;
                post_msg(h, WM_LBUTTONDOWN, kf, lp);
                click_mark(h, WM_LBUTTONDOWN, lp);
            }
        }
        if (up & 1)
            post_msg(h, WM_LBUTTONUP, kf, lp);
        if ((down | up) & 6)                    /* rechts, Mitte: wheel.c */
            btn_event(h, down, up, kf, lp, x, y, mev_t ? mev_t : ticks(),
                      w->cls && (cl[w->cls - 1].style & 0x0008));
    }
}

/* Umschalt/Strg als eigene Tasten wie Windows (VK_SHIFT 10h, VK_CONTROL
   11h): Word 6 merkt sich den Zustand daraus - ohne sie markierte
   Umschalt+Pfeil erst ab der zweiten Taste. Der Kernel meldet sie nicht
   einzeln: gedrueckt vor der naechsten Taste, losgelassen beim naechsten
   Tasten- oder Mausereignis ohne sie */
static void mod_sync(HWND h, WORD sh)
{
    static const BYTE mvk[2] = { 0x10, 0x11 }, msc[2] = { 0x2A, 0x1D };
    BYTE now = (BYTE)((sh & KBDSHIFT_SHIFT ? 1 : 0) | (sh & KBDSHIFT_CTRL ? 2 : 0));
    WORD i;
    DWORD st = (now & 1 ? 0x02000000UL : 0) | (now & 2 ? 0x04000000UL : 0);
    if (now == moddn || !h)
        return;
    for (i = 0; i < 2; i++) {               /* lParam mit dem Zustand danach: */
        BYTE b = (BYTE)(1 << i);            /* GetKeyState liest ihn daraus   */
        if ((now & b) && !(moddn & b)) {
            keystate[mvk[i]] = 0x80;
            post_msg(h, WM_KEYDOWN, mvk[i], st | 1 | ((DWORD)msc[i] << 16));
        } else if (!(now & b) && (moddn & b)) {
            keystate[mvk[i]] = 0;
            post_msg(h, WM_KEYUP, mvk[i], st | 0xC0000001UL | ((DWORD)msc[i] << 16));
        }
    }
    moddn = now;
}

/* WM_CHAR wie Windows erst in TranslateMessage: Win16-Programme rufen es
   nur fuer Tasten, die sie nicht selbst als Kuerzel behandeln - vorher
   kam z. B. nach Strg+Umschalt+F in Word das Zeichen 06h zusaetzlich an
   und ersetzte die Markierung. Zeichen je Tastendruck gemerkt (Fenster,
   Scancode); FX-Programme und Fenster der GUI bekommen es wie bisher
   sofort.
   Jede Tastennachricht hat eine eigene Zeit (key_tlast, post_msg); das
   Zeichen haengt an der Zeit seiner WM_KEYDOWN, TranslateMessage sucht
   genau diese. Vorher 8 Plaetze und "gleiche Taste verfaellt": tippte
   man schneller, als PowerPoint auf dem 386/4 MB uebersetzte, gingen
   Zeichen verloren (aus " ppt hallo welt" wurde " t lowe", Fund des
   Nutzers in 86Box; R_USER "KEYBOARD.Vorlauf"). 32 Plaetze, der
   aelteste weicht - ungenutzt bleiben nur Tasten, die das Programm nie
   uebersetzt hat (Kuerzel); key_room laesst hoechstens 14 in die
   Schlange. */
#define NPCH 32
static struct { HWND h; BYTE scn, ch; WORD m; DWORD time; BYTE neu; } __far pch[NPCH];
static BYTE pch_n;
static void key_char(HWND h, WORD m, BYTE ch, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    int t = w ? task_win(w) : -1;
    if (t < 0 || px_is(t)) {
        post_msg(h, m, ch, lp);
        return;
    }
    pch[pch_n].h = h;
    pch[pch_n].scn = (BYTE)(lp >> 16);
    pch[pch_n].ch = ch;
    pch[pch_n].m = m;
    pch[pch_n].neu = 1;
    pch[pch_n].time = key_tlast;        /* Zeit der WM_KEYDOWN davor     */
    pch_n = (BYTE)((pch_n + 1) % NPCH);
}

short API GetClassName(HWND h, LPSTR s, short n);
BOOL API BringWindowToTop(HWND h);
BOOL API ShowWindow(HWND h, short cmd);
WORD API WinExec(LPCSTR cmd, WORD show);
void taskmgr_key(void);                 /* user2.c */

/* Alt+Tab wie Windows 3.1 ("CoolSwitch"): solange Alt gehalten wird,
   zeigt ein Kasten in der Bildmitte Symbol und Titel des Ziels, jedes
   weitere Tab geht eins weiter (Umschalt+Tab zurueck); laesst man Alt
   los, wird das Ziel aktiv (ein Symbol wird wiederhergestellt). Ziele
   sind die sichtbaren obersten Fenster ohne Besitzer, nach Rang. Der
   Kernel meldet das Loslassen nicht als Taste - user_input fragt den
   Umschaltzustand ab (cs_poll). Alt+Esc bleibt der Sitzungswechsel des
   Kernels (vom Nutzer gemeldet: Alt+Tab ging nicht, 17.12.2026) */
#define NCS 24
BYTE cs_on;
static BYTE cs_n, cs_i;
static BYTE cs_lst[NCS];
static DWORD cs_t;
static RECT cs_r;
static int cs_ok(struct wnd FAR *w)
{
    return w->used && w->visible && !(w->style & WS_CHILD) && !w->owner &&
           HW(w - ww) != desktop &&
           ((w->style & WS_CAPTION) == WS_CAPTION || (w->style & WS_MINIMIZE));
}
static void cs_draw(int neu)
{
    if (cs_i < cs_n && dsk_cool)
        cs_paint(&ww[cs_lst[cs_i]], &cs_r, neu);
    else if (cs_i < cs_n && neu)        /* CoolSwitch=0: gleich nach vorn */
        activate(HW(cs_lst[cs_i]));
    cs_t = ticks();
}
static void cs_step(int back)
{
    short i, j, k;
    if (!cs_on) {                       /* Ziele nach Rang, oberstes zuerst */
        cs_n = 0;
        for (i = 0; i < ww_top; i++)
            if (cs_ok(&ww[i]) && cs_n < NCS) {
                for (j = cs_n; j > 0 && ww[cs_lst[j - 1]].z < ww[i].z; j--)
                    cs_lst[j] = cs_lst[j - 1];
                cs_lst[j] = (BYTE)i;
                cs_n++;
            }
        if (cs_n < 2)                   /* nichts zum Wechseln            */
            return;
        k = SCR_W / 2 < 360 ? 360 : SCR_W / 2;
        if (k > SCR_W - 8)
            k = SCR_W - 8;
        cs_r.left = (SCR_W - k) / 2; cs_r.right = cs_r.left + k;
        cs_r.top = (SCR_H - 72) / 2; cs_r.bottom = cs_r.top + 72;
        cs_on = 1;
        cs_i = 0;
    }
    cs_i = (BYTE)(back ? (cs_i + cs_n - 1) % cs_n : (cs_i + 1) % cs_n);
    cs_draw(1);
}
static void cs_poll(void)
{
    HWND h;
    struct wnd FAR *w;
    if (kb_shift(0) & KBDSHIFT_ALT) {
        if (ticks() - cs_t >= 20)       /* von Programmen uebermalt?     */
            cs_draw(0);
        return;
    }
    cs_on = 0;
    if (dsk_cool) {
        cs_paint(0, 0, 0);
        expose(&cs_r);                  /* Kasten weg                    */
    }
    if (cs_i >= cs_n)
        return;
    w = &ww[cs_lst[cs_i]];
    h = HW(cs_lst[cs_i]);
    if (!cs_ok(w))                      /* inzwischen geschlossen        */
        return;
    if (icon_open(h))
        return;
    h = pop_up(h);
    activate(h);
    BringWindowToTop(h);
}

/* Tastenkombinationen der Programmgruppen (Programm-Manager von Windows
   3.1: Strg+Alt+Taste startet bzw. holt ein Programm von ueberall).
   Schluessel wie im .GRP-Format (Kennung 8102h): unten VK, oben
   1 Umschalt, 2 Strg, 4 Alt. Treffer -> WM_HOTKEY (0312h, wp = Nummer)
   an das Fenster, das sie angemeldet hat (PROGMAN.EXE, 21.12.2026) */
#define NHOTKEY 64
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
static struct { HWND h; WORD id, key; } __far hotk[NHOTKEY];

/* key = 0 meldet ab; id 0xFFFF mit key 0: alle Kombinationen von h */
WORD API GnSetHotKey(HWND h, WORD id, WORD key)
{
    WORD i, fr = NHOTKEY;
    for (i = 0; i < NHOTKEY; i++) {
        if (hotk[i].h == h && (hotk[i].id == id || (id == 0xFFFF && !key)))
            hotk[i].h = 0;
        if (!hotk[i].h && fr == NHOTKEY)
            fr = i;
    }
    if (!key)
        return 1;
    if (fr == NHOTKEY || !h)
        return 0;
    hotk[fr].h = h;
    hotk[fr].id = id;
    hotk[fr].key = key;
    return 1;
}

static int hotkey_hit(BYTE vk, WORD sh)
{
    WORD i, m = 0;
    if (!vk)
        return 0;
    if (sh & KBDSHIFT_SHIFT) m |= 0x100;
    if (sh & KBDSHIFT_CTRL) m |= 0x200;
    if (sh & KBDSHIFT_ALT) m |= 0x400;
    if (!(m & 0x600))                   /* nur mit Strg oder Alt         */
        return 0;
    for (i = 0; i < NHOTKEY; i++)
        if (hotk[i].h && hotk[i].key == (m | vk)) {
            if (!wptr(hotk[i].h)) {     /* Fenster weg: abmelden         */
                hotk[i].h = 0;
                continue;
            }
            PostMessage(hotk[i].h, 0x0312, hotk[i].id, 0);
            return 1;
        }
    return 0;
}

void key_event(WORD k)
{
    BYTE ch = (BYTE)k, scn = k >> 8, vk;
    DWORD lp;
    WORD sh = kb_shift(1);   /* beim Druecken */
    HWND h = focus ? focus : active;
    int ext = KEY_EXT(ch, scn);
    if (ch == 0xFF && sys_key(k))       /* Strg+Umschalt+Esc, Strg+Alt+  */
        return;                         /* Entf, Druck (clipbd.c)        */
    if (scn == 0x0F && (sh & KBDSHIFT_ALT) && !(sh & KBDSHIFT_CTRL)) {
        if (ulim.sysm && wptr(ulim.sysm))
            return;
        cs_step((sh & KBDSHIFT_SHIFT) != 0);    /* Alt+Tab, Alt+Umschalt+Tab */
        return;
    }
    if (scn == 0x01 && (sh & KBDSHIFT_CTRL) && ulim.sysm && wptr(ulim.sysm))
        return;                         /* systemmodal: kein Wechsel     */
    if (cs_on)                          /* andere Taste bei gehaltenem Alt */
        return;
    if (scn == 0x01 && (sh & KBDSHIFT_CTRL) && !(sh & (KBDSHIFT_ALT | KBDSHIFT_SHIFT))) {
        taskmgr_key();                  /* Strg+Esc: Taskliste (wie Windows
                                           "Wechseln zu", hier TASKMGR)  */
        return;
    }
    vk = k == KEY_ALT ? 0x12 : key_vk(k, sh);
    if (hotkey_hit(vk, sh))
        return;
    if (w16_trace && scn == 0x58) {             /* F12: Spur ins GUI.LOG */
        tr_dump("Aufrufspur (F12):");
        tr_tasks();
        return;
    }
    if (w16_trace && scn == 0x57) {             /* F11: Vollspur an/aus  */
        w16_trace ^= 3;                         /* 1 <-> 2               */
        glogn("F11: GUITRACE ", w16_trace);
        return;
    }
    if (w16_trace && scn == 0x44) {             /* F10: Fensterliste     */
        short i;
        static char ln[96];
        glogs("F10:", "");
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *x = &ww[i];
            if (!x->used)
                continue;
            glogn("Fenster ", HW(i));
            glogs(" K ", x->cls ? cl[x->cls - 1].name : (LPCSTR)"?");
            glogn(" E ", x->parent);
            glogn(" S ", (WORD)(x->style >> 16));
            glogn(" s ", (WORD)x->style);
            glogn(" v ", x->visible);
            glogn(" l ", x->wr.left);
            glogn(" o ", x->wr.top);
            glogn(" r ", x->wr.right);
            glogn(" u ", x->wr.bottom);
            { static const char __far zt[] = " z "; glogfn(zt, x->z); }
            { static const char __far wt[] = " w "; glogfn(wt, x->owner); }
        }
        (void)ln;
        return;
    }
    if (w16_trace == 2) {                       /* Vollspur: Ziel der Taste */
        glogn("Taste an Fenster ", h);
        glogn("  Fokus ", focus);
        glogn("  aktiv ", active);
        glogn("  Task ", wptr(h) ? task_win(wptr(h)) : 0xFFFF);
    }
    if (!h)
        return;
    if (menu_input_key(k))
        return;
    if ((sh & KBDSHIFT_ALT) && scn == 0x3E) {   /* Alt+F4               */
        post_msg(active, WM_SYSCOMMAND, SC_CLOSE, 0);
        return;
    }
    mod_sync(h, sh);
    lp = 1 | ((DWORD)scn << 16);
    if (sh & KBDSHIFT_SHIFT) lp |= 0x02000000UL;    /* eigene Bits 25/26 */
    if (sh & KBDSHIFT_CTRL) lp |= 0x04000000UL;
    if (sh & KBDSHIFT_ALT) lp |= 0x20000000UL;      /* wie Windows       */
    if (ext) lp |= 0x01000000UL;
    keystate[vk] = 0x80;
    if (vk == 0x12)
        sh |= KBDSHIFT_ALT;             /* Alt allein: Menue             */
    post_msg(h, (sh & KBDSHIFT_ALT) || vk == 0x79 ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, lp);
    if ((sh & KBDSHIFT_ALT) && ch <= ' ' && scn >= 0x10 && scn <= 0x32)
        ch = scn == 0x1A ? 0xFC : scn == 0x27 ? 0xF6 : scn == 0x28 ? 0xE4  /* ue oe ae */
           : altkey[scn - 0x10];                /* Alt+Buchstabe: nur Scancode */
    if ((sh & KBDSHIFT_ALT) && scn == 0x39)
        ch = ' ';                               /* Alt+Leertaste         */
    if (!ch && scn == 0x12 && (sh & (KBDSHIFT_ALTGR | KBDSHIFT_ALT)) == KBDSHIFT_ALTGR)
        key_char(h, WM_CHAR, 0x80, lp);         /* AltGr+E: Euro (kennt   */
                                                /* die Codepage nicht)    */
    if ((sh & KBDSHIFT_ALT) && ch >= ' ')      /* auch Alt+Leertaste   */
        key_char(h, WM_SYSCHAR, ch, lp);
    if (!ext && ch && !(sh & KBDSHIFT_ALT)) {
        BYTE a = ch;
        /* OEM-Eingabe -> ANSI fuer Win16 (ganze Tabelle, nicht nur
           Umlaute: Umschalt+^ = Grad); Paragraph und Absatzzeichen
           liefert der Kernel wie DOS als 15h/14h */
        if ((a == 0x15 || a == 0x14) && !(sh & KBDSHIFT_CTRL))
            a = a == 0x15 ? 0xA7 : 0xB6;
        else if (a >= 0x80) a = oem2ansi(a);
        key_char(h, WM_CHAR, a, lp);
    }
    post_msg(h, (sh & KBDSHIFT_ALT) || vk == 0x79 ? 0x0105 : WM_KEYUP, vk, lp | 0xC0000000UL);
    keystate[vk] = 0;
}

/* Platz fuer eine Taste (KEYDOWN, CHAR, KEYUP + Reserve) in der
   Schlange der Task, deren Fenster den Fokus hat - sonst warten, statt
   Tasten zu verwerfen (auf dem 386 tippt man schneller, als Notepad
   zeichnet) */
static int key_room(void)
{
    struct wnd FAR *w = wptr(focus ? focus : active);
    struct wtask *k;
    int t;
    if (!w)
        return 1;
    t = task_win(w);
    if (t < 0 || !wt[t].used)
        return 1;
    k = &wt[t];
    return (WORD)((k->qt + NQ - k->qh) % NQ) < NQ - 5;
}

/* ---- keybd_event/mouse_event (USER.289/299, Register-Schnittstelle,
   Einsprung gcrt.asm): Eingabe wie von Tastatur und Maus. Rahmen bei
   rg_ss:rg_sp: DS ES DI SI BP SP BX DX CX AX ---- */
extern WORD rg_ss, rg_sp;
WORD API MapVirtualKey(WORD code, WORD type);
#define RG(i)   (((WORD FAR *)MKFP(rg_ss, rg_sp))[i])

/* AL = virtuelle Taste, AH Bit 7 = losgelassen, BL = Scancode,
   BH Bit 0 = erweiterte Taste (wie Wine keybd_event16) */
void rg_keybd(void)
{
    BYTE vk = (BYTE)RG(9), scn = (BYTE)RG(6), up = (RG(9) & 0x8000) != 0;
    HWND h = focus ? focus : active;
    WORD m;
    DWORD lp;
    BYTE ch = 0;
    if (!scn)
        scn = (BYTE)MapVirtualKey(vk, 0);
    lp = 1 | ((DWORD)scn << 16);
    if (RG(6) & 0x100)
        lp |= 0x01000000UL;
    if (up) {
        lp |= 0xC0000000UL;
        keystate[vk] = 0;
    } else
        keystate[vk] = 0x80;
    if (!h)
        return;
    if (vk >= 'A' && vk <= 'Z')
        ch = keystate[0x10] & 0x80 ? vk : vk + 32;
    else if ((vk >= '0' && vk <= '9') || vk == ' ' || vk == 8 || vk == 9 ||
             vk == 13 || vk == 27)
        ch = vk;
    if (!up && vk != 0x10 && vk != 0x11 && vk != 0x12 &&
        menu_input_key(ch | (WORD)scn << 8))
        return;                         /* Menue offen (R_MSG MenuBuchstabe) */
    if ((keystate[0x12] & 0x80) && vk != 0x12)
        lp |= 0x20000000UL;             /* Alt gedrueckt                 */
    m = keystate[0x12] & 0x80 ? (up ? 0x0105 : WM_SYSKEYDOWN)
                              : (up ? WM_KEYUP : WM_KEYDOWN);
    post_msg(h, m, vk, lp);
    if (!up && vk != 0x12 && (keystate[0x12] & 0x80) &&
        ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == ' ')) {
        /* Alt+Taste -> WM_SYSCHAR wie TranslateMessage (R_DLG
           Kind.echt.*) */
        ch = (BYTE)(vk >= 'A' && vk <= 'Z' && !(keystate[0x10] & 0x80) ? vk + 32 : vk);
        key_char(h, WM_SYSCHAR, ch, lp);
        return;
    }
    if (up || (keystate[0x12] & 0x80))
        return;
    if (keystate[0x11] & 0x80) {
        if (vk >= 'A' && vk <= 'Z')
            ch = vk - 'A' + 1;          /* Strg+Buchstabe                */
        else if (ch != 8 && ch != 9 && ch != 13 && ch != 27)
            ch = 0;
    } else if (!ch || (vk <= '9' && vk >= '0' && (keystate[0x10] & 0x80)))
        ch = vk_oem(vk, keystate[0x10] & 0x80, 0);
    if (ch)
        key_char(h, WM_CHAR, ch, lp);
}

/* AX = MOUSEEVENTF_* (1 Bewegung, 2/4 links, 8/10h rechts, 20h/40h
   Mitte, 8000h absolut 0..65535), BX/CX = dx/dy */
void rg_mouse(void)
{
    WORD f = RG(9);
    short x = mpos.x, y = mpos.y;
    BYTE b = mbtn;
    if (mswap)                          /* mouse_event tauscht zurueck   */
        b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
    if (f & 1) {
        if (f & 0x8000) {
            x = (short)(((DWORD)RG(6) * SCR_W) >> 16);
            y = (short)(((DWORD)RG(8) * SCR_H) >> 16);
        } else {
            x += (short)RG(6);
            y += (short)RG(8);
        }
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= SCR_W) x = SCR_W - 1;
        if (y >= SCR_H) y = SCR_H - 1;
    }
    if (f & 0x02) b |= 1;
    if (f & 0x04) b &= ~1;
    if (f & 0x08) b |= 2;
    if (f & 0x10) b &= ~2;
    if (f & 0x20) b |= 4;
    if (f & 0x40) b &= ~4;
    if (mswap)
        b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
    mouse_event(x, y, b);
}

/* K327 = HandleParamError (Parameterpruefung von Windows 3.1): BX =
   Fehler, CX:AX = Wert - vermerkt, kehrt zurueck wie bei einer Warnung */
void rg_paramerr(void)
{
    glogn("HandleParamError ", RG(6));
    glogn("  Wert ", RG(9));
}

static struct fapi_mouevtime ev;
/* Stand der Maus jetzt: das neueste Ereignis, das user_input noch nicht
   geholt hat (es bleibt in der Schlange) - sonst der bekannte. Word 6
   wartet nach dem Druecken in einer Schleife aus GetAsyncKeyState und
   GetCursorPos; das Loslassen sah es so nie und begann ein Ziehen, der
   Klick hob die Auswahl des Objekts auf (24.12.2026) */
static BYTE mou_now(POINT FAR *p)
{
    BYTE b = mbtn;
    short x = mpos.x, y = mpos.y;
    if (!(jnl_on & J_PLAY) && !MouReadEvent(&ev, MOU_XY | MOU_TIME | MOU_PEEK)) {
        b = ev.e.buttons;
        if (mswap)
            b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
        x = ev.e.x; y = ev.e.y;
    }
    if (p) { p->x = x; p->y = y; }
    return b;
}

void user_input(void)
{
    WORD k;
    short n = 0;
    if (cs_on)
        cs_poll();
    if (jnl_on & J_PLAY)                /* Makrorecorder spielt ab       */
        jnl_play();
    while (n++ < 32 && MouReadEvent(&ev, MOU_XY | MOU_TIME) == 0) {
        dsk_in = 1;                             /* Bildschirmschoner     */
        mev_t = ev_ticks(ev.time);              /* Zeit des Eintreffens  */
        if (jnl_on)
            jnl_mouse(ev.e.x, ev.e.y, ev.e.buttons);
        mouse_event(ev.e.x, ev.e.y, ev.e.buttons);
        if (ev.e.wheel)
            wheel_event(ev.e.x, ev.e.y, ev.e.wheel);
        mev_t = 0;
    }
    if (whl_on)
        wheel_pump();
    if (dg_neu) {                       /* ausgefuellt ziehen: je Runde   */
        struct wnd FAR *w = wptr(drag); /* ein Schritt                    */
        dg_neu = 0;
        if (w)
            drag_go(w);
    }
    if (mm_fake) {                      /* nach ReleaseCapture            */
        BYTE b = mbtn;
        if (mswap)                      /* mouse_event tauscht zurueck    */
            b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
        mouse_event(mpos.x, mpos.y, b);
    }
    sb_repeat();
    for (n = 0; n < 16; n++) {
        if (!key_room())                /* Taste bleibt im Kernelpuffer   */
            break;
        k = KbdPeek();
        if (!k)
            break;
        k = KbdCharIn();
        dsk_in = 1;
        if (!jnl_on || !jnl_key(k))
            key_event(k);
    }
}

#pragma code_seg("acq_TEXT")
/* Desktop in *r neu zeichnen; own: Farbnummer waehlen, sonst col */
static void desk_draw(const RECT FAR *r, BYTE col, BYTE own)
{
    HDC dc = dc_get(0, 0, 0);
    short k;
    struct clip c;
    if (!dc)
        return;
    c.n = 1;
    c.r[0] = *r;
    for (k = 0; k < ww_top; k++)
        if (ww[k].used && ww[k].visible && !(ww[k].style & WS_CHILD))
            clip_sub(&c, &ww[k].wr);
    desk_paint(dc, &c, own ? desk_chg(1) : col);    /* Farbe, Muster, Bild */
    dc_release(dc);
}
/* pal.c, vor dem Laden des DAC: ganzer Desktop mit der Nummer col */
extern BYTE __far flush_now;            /* gdi.c                         */
void desk_move(BYTE col)
{
    RECT r;
    rset(&r, 0, 0, SCR_W, SCR_H);
    desk_draw(&r, col, 0);
    flush_now = 1;                      /* Schattenbild -> Karte         */
    gdi_flush();
    flush_now = 0;
}
#pragma code_seg("user_TEXT")
void user_paint_pending(void)
{
    short i;
    /* nichts ungueltig: keine Suche (lief bei jedem Fernaufruf). Fenster
       ohne Sicht zaehlen nicht mit (paint_win zeichnet sie nicht) - Excel 5
       haelt mehrere versteckte ungueltige, damit suchte jede Runde alle
       Plaetze ab. Werden sie sichtbar, aendert sich win_gen. */
    if (pend_any != 1 && !desk_need && pend_gen == win_gen)
        return;
    pw_i = -1;
    pend_gen = win_gen;
    pend_any = 0;
    if (desk_need) {
        desk_draw(&desk_upd, 0, 1);
        desk_need = 0;
    }
    /* Rahmen von unten nach oben: je Durchgang das unterste wartende
       Fenster (zmax waechst mit jedem Anlegen/Aktivieren - eine Schleife
       ueber alle Raenge kostete im Leerlauf zigtausend Pruefungen je Runde);
       alle wartenden einmal gesammelt und nach Rang sortiert (vorher eine
       Suche ueber alle Plaetze je Fenster - beim Rechner 30 Knoepfe).
       Derselbe Durchgang zaehlt, wer noch WM_PAINT braucht (pend_pt) - so
       reicht meist eine Suche statt drei (lief, solange ein Programm noch
       nicht gezeichnet hatte, in jeder Runde der Hauptschleife). */
    for (;;) {
        BYTE lst[96];           /* mehr: im naechsten Durchgang     */
        short n = 0, j;
        WORD m = 0;
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *w = &ww[i];
            if (!w->used)
                continue;
            if (w->need_ncpaint && n < sizeof(lst)) {   /* nach Rang einsortieren          */
                for (j = n++; j > 0 && ww[lst[j - 1]].z > w->z; j--)
                    lst[j] = lst[j - 1];
                lst[j] = (BYTE)i;
            }
            if (w->need_paint && vis_all(w))
                m |= w->task >= 0 && w->task < 15 ? 1u << w->task : 0x8000u;
        }
        if (!n) {
            pend_pt = m;
            break;
        }
        for (j = 0; j < n; j++) {       /* nc_paint kann Neues anstossen: */
            struct wnd FAR *w = &ww[lst[j]];/* das kommt im naechsten Durchgang */
            if (!w->used || !w->need_ncpaint)
                continue;
            w->need_ncpaint = 0;
            nc_clip = w->ncsub ? &w->ncr : 0;
            w->ncsub = 0;
            nc_paint(w);
            nc_clip = 0;
        }
    }
    if (pend_pt & 0x8000u) {            /* Kinder der GUI selbst sofort   */
        WORD m = 0;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].need_paint && ww[i].task < 0)
                send_msg(HW(i), WM_PAINT, 0, 0);
        for (i = 0; i < ww_top; i++) {    /* WM_PAINT kann Neues anstossen  */
            struct wnd FAR *w = &ww[i];
            if (!w->used)
                continue;
            if (w->need_ncpaint)
                m |= 0x8000u;
            if (w->need_paint && vis_all(w))
                m |= w->task >= 0 && w->task < 15 ? 1u << w->task : 0x8000u;
        }
        pend_pt = m;
    }
    /* wartet nur noch WM_PAINT von Programmen, sucht erst die naechste
       Aenderung wieder (vorher jede Runde alle Fenster, B23) */
    pend_any = pend_pt & 0x8000u ? 1 : pend_pt ? 2 : 0;
}

/* ---- Exporte USER ----------------------------------------------------- */
#define NULLH 0

WORD API InitApp(WORD hinst) { (void)hinst; return 1; }

static int same_mod(WORD a, WORD b)
{
    int ma, mb;
    if (a == b)
        return 1;
    ma = mod_of_inst(a);
    mb = mod_of_inst(b);
    return ma >= 0 && ma == mb;
}

static char __far ia_name[8];           /* MAKEINTATOM(n) -> "#n"         */
static LPCSTR ia_str(LPCSTR nm)
{
    WORD v = OFFOF(nm), k = 7;
    if (SELOF(nm) || v >= 0xC000u)
        return nm;
    ia_name[7] = 0;
    do { ia_name[--k] = (char)('0' + v % 10); v /= 10; } while (v && k > 1);
    ia_name[--k] = '#';
    return (LPCSTR)(ia_name + k);
}
WORD API RegisterClass(void FAR *wcp)
{
    BYTE FAR *p = wcp;
    LPCSTR nm = ia_str(*(LPCSTR FAR *)(p + 22));
    short i;
    /* gleicher Name nur einmal - ausser bei Programmen der Oberflaeche
       (Vertreter, gsrv.c): deren Klassen gehoeren ihrer Instanz wie die
       lokalen Klassen von Windows */
    for (i = 0; i < cl_n; i++)
        if (cl[i].used && !cl[i].internal && !fstricmp(cl[i].name, nm) &&
            cl[i].hinst > HM1 + NMOD && mod_of_inst(cl[i].hinst) < 0 && !px_is_inst(cl[i].hinst))
            cl[i].used = 0;                     /* Besitzer ist weg       */
    for (i = 0; i < cl_n; i++)          /* wie Windows 3.1: lokale Klassen
                                           je Modul, gleicher Name nur mit
                                           CS_GLOBALCLASS (4000h) auf beiden
                                           Seiten ein Fehler - Office-Setup:
                                           EXCEL_BB.DLL meldet eine Klasse an,
                                           die ACMSETUP schon hat */
        if (cl[i].used && !fstricmp(cl[i].name, nm) &&
            (same_mod(cl[i].hinst, *(WORD FAR *)(p + 10)) ||
             (!cl[i].internal && (cl[i].style & *(WORD FAR *)p & 0x4000))))
            return 0;
    for (i = 0; i < cl_n && cl[i].used; i++)
        ;
    if (i == cl_n) {
        if (!(cl_n = cl_grow(SELOF(cl), i, sizeof(struct wcls)))) {
            cl_n = i;
            glogs("Klassentabelle voll: ", nm);
            return 0;
        }
    }
    dc_cls_drop(i + 1);
    cl[i].used = 1;
    cl[i].internal = 0;
    cl[i].style = *(WORD FAR *)p;
    cl[i].proc = *(WNDPROC FAR *)(p + 2);
    cl[i].cbwnd = *(WORD FAR *)(p + 8);
    cl[i].hinst = *(WORD FAR *)(p + 10);
    cl[i].bg = *(WORD FAR *)(p + 16);
    cl[i].icon = *(WORD FAR *)(p + 12);
    cl[i].cursor = *(WORD FAR *)(p + 14);
    /* FX-Programme geben keinen Zeiger an (GuiRegisterClass): Pfeil, sonst
       blieb im Arbeitsbereich der Groessenpfeil vom Rand stehen */
    if (!cl[i].cursor && px_is_inst(cl[i].hinst))
        cl[i].cursor = cursor_sys(0);
    cl[i].menu = cls_menu(*(LPCSTR FAR *)(p + 18), cl[i].mname, sizeof(cl[i].mname));
    cl[i].cbcls = *(WORD FAR *)(p + 6);
    fmemset(cl[i].cx, 0, CXN);
    fstrncpy(cl[i].name, nm, sizeof(cl[i].name));
    return 0xC000 + i;
}
/* Modul wird entladen (w16_free): wie Windows seine Klassen abmelden -
   Setup von Office 4.3/Excel 5 laedt EXCEL_BB.DLL zweimal, beim zweiten
   Mal scheiterte RegisterClass in LibEntry ("Ungueltiger DLL-Datenwert") */
void user_mod_free(WORD hinst)
{
    short i;
    for (i = 0; i < cl_n; i++)
        if (cl[i].used && !cl[i].internal && cl[i].hinst == hinst)
            cl[i].used = 0;
}

/* Klasse i fuer ClassFirst/ClassNext (thelp.c): 0 frei, -1 Ende */
int cls_info(short i, LPSTR nm, WORD FAR *hinst)
{
    if (i >= cl_n)
        return -1;
    if (!cl[i].used)
        return 0;
    fstrncpy(nm, cl[i].name, 32);
    *hinst = cl[i].internal ? 0 : cl[i].hinst;
    return 1;
}
/* belegte Klassen (Systemressourcen, about.c) */
WORD cls_used(void)
{
    WORD n = 0;
    short i;
    for (i = 0; i < cl_n; i++)
        if (cl[i].used)
            n++;
    return n;
}
static short find_class(LPCSTR nm, WORD hinst);
/* wie Windows: nur eine Klasse des eigenen Moduls (bei Programmen der
   Oberflaeche: der eigenen Instanz) und nur, wenn es kein Fenster davon
   mehr gibt - vorher verlor auch ein anderes Programm mit gleichnamiger
   Klasse die seine */
BOOL API UnregisterClass(LPCSTR nm, WORD hinst)
{
    short i, k;
    if (cur_task >= 0 && (!hinst || mod_of_inst(hinst) < 0 && !px_is_inst(hinst)))
        hinst = wt[cur_task].hinst;
    i = find_class(nm, hinst);
    if (i < 0 || cl[i].internal || cl[i].hinst != hinst &&
        (px_is_inst(hinst) || !same_mod(cl[i].hinst, hinst)))
        return 0;
    for (k = 0; k < ww_top; k++)
        if (ww[k].used && ww[k].cls == i + 1)
            return 0;
    cl[i].used = 0;
    return 1;
}

static short find_class(LPCSTR nm, WORD hinst)
{
    short i, f = -1, o = -1;
    if (SELOF(nm) == 0) {
        /* Atome der Systemklassen wie Windows 3.1 (R_USER): 8000h
           Aufklappmenue (#32768), 8002h Dialog (#32770) -
           Graph AutoConvert aus Office 4.2c holt die Dialogklasse mit
           GetClassInfo(0, MAKEINTATOM(32770)); ohne Treffer bekam seine
           Klasse eine zufaellige Fensterprozedur. Desktop (8001h),
           Umschalter (8003h) und Symboltitel (8004h) gibt es hier nicht */
        if (OFFOF(nm) == 0x8000)
            return 3;
        if (OFFOF(nm) == 0x8002)
            return 5;
        if (OFFOF(nm) < 0x8000u)                /* MAKEINTATOM(n): "#n"  */
            nm = ia_str(nm);
        else {
            i = OFFOF(nm) - 0xC000;
            return (i >= 0 && i < cl_n && cl[i].used) ? i : -1;
        }
    }
    /* wie GetExePtr: ein unbekanntes hInstance ist ein Speicherblock der
       Task - Delphi gibt mehrzeiligen Eingabefeldern (TMemo) einen eigenen
       GlobalAlloc-Block als Datensegment und reicht ihn CreateWindowEx als
       hInstance; die Klasse TMemo hat es mit HInstance angelegt (Setup von
       PM16). Steckt TMemo in einer DLL (Formular in der Entwicklungs-
       umgebung), gehoert der Block ihr und damit auch die Klasse */
    if (hinst && cur_task >= 0 && mod_of_inst(hinst) < 0 && !px_is_inst(hinst)) {
        WORD o = own_mod(hinst);
        hinst = o ? o : wt[cur_task].hinst;
    }
    /* wie Windows 3.1 (R_USER "Class2", zweites Modul R_CLS2): erst die
       lokalen Klassen des eigenen Moduls, dann globale (CS_GLOBALCLASS)
       und die Systemklassen. Lokale Klassen anderer Module findet man
       nicht - vorher fiel die Suche auf sie zurueck: ISINST30 (Setup von
       Eudora Light) bekam die gleichnamige Klasse von SETUP.EXE und rief
       nach dessen Ende eine tote Fensterprozedur */
    for (i = 0; i < cl_n; i++)
        if (cl[i].used && !fstricmp(cl[i].name, nm)) {
            if (!cl[i].internal && hinst && cl[i].hinst == hinst)
                return i;                       /* eigene Instanz zuerst */
            /* andere Instanz desselben Moduls; nicht bei Programmen der
               Oberflaeche (Vertreter): deren Klassen gehoeren der Instanz */
            if (o < 0 && !cl[i].internal && hinst && !px_is_inst(hinst) &&
                same_mod(cl[i].hinst, hinst))
                o = i;
            if (f < 0 && (cl[i].internal ||
                          ((cl[i].style & 0x4000) && !px_is_inst(cl[i].hinst))))
                f = i;
        }
    return o >= 0 ? o : f;
}
/* Fensterbytes (GetWindowWord/Long): 0..15 in w->extra, 16..63 fern
   daneben (DGROUP voll). Windows gibt Dialogen 30 Bytes (DLGWINDOWEXTRA);
   Programme, die "#32770" erweitern, legen ihre Daten dahinter - mit 0
   gemeldeten Bytes ueberschrieb PowerPoint 4 DWL_DLGPROC und DWL_USER */
static BYTE FAR *wxb(struct wnd FAR *w, short k)
{
    return k < 16 ? (BYTE FAR *)(w->extra + k) :
        (BYTE FAR *)MKFP(wx_sel, (WORD)(w - ww) * (WXN - 16) + k - 16);
}
static DWORD wx_get(struct wnd FAR *w, short i, short n)
{
    DWORD v = 0;
    while (n--)
        v = (v << 8) | *wxb(w, i + n);
    return v;
}
static void wx_set(struct wnd FAR *w, short i, short n, DWORD v)
{
    short k;
    for (k = 0; k < n; k++, v >>= 8)
        *wxb(w, i + k) = (BYTE)v;
}

/* CREATESTRUCT liegt wie in Windows auf dem Stapel des Aufrufers: ein
   Programm kann waehrend WM_NCCREATE/WM_CREATE weitere Fenster anlegen, und
   andere Tasks laufen dabei an (WordPerfect 6.0: WPWIN60 sah lpCreateParams
   von MFWIN20). Die Visual Workbench von Visual C++ 1.5 nimmt sogar nur den
   Offset aus lParam und liest ueber DS (= SS). Dasselbe gilt fuer die
   Strukturen der anderen Nachrichten (WM_NCCALCSIZE, WM_GETMINMAXINFO,
   WM_WINDOWPOS*, WM_DRAWITEM ...) */
struct crs { DWORD param; WORD hinst, hmenu, parent; short cy, cx, y, x; DWORD style;
             LPCSTR name, cls; DWORD exstyle; };
static short cascade;
short API GetSystemMetrics(short i);

static HWND cw_body(struct crs FAR *cs, DWORD ex, LPCSTR cname, LPCSTR title,
                    DWORD style, short x, short y, short cx, short cy,
                    HWND parent, HMENU menu, WORD hinst, LPVOID param);
HWND API CreateWindowEx(DWORD ex, LPCSTR cname, LPCSTR title, DWORD style,
                        short x, short y, short cx, short cy, HWND parent,
                        HMENU menu, WORD hinst, LPVOID param)
{
    struct crs cs;
    return cw_body((struct crs FAR *)&cs, ex, cname, title, style, x, y, cx, cy,
                   parent, menu, hinst, param);
}
void zl_pack(void);                     /* user2.c                       */
static void dw_destroy(HWND h);
static void dw_free(HWND h);
/* CreateWindowEx gescheitert: wie Windows 3.1 aufraeumen (R_US2
   "Fenster.Create.-1", "NCCreate.0"): how 0 nur freigeben, 1 mit
   WM_NCDESTROY, 2 vorher WM_DESTROY. Vorher blieben Menue, Text, Kinder und
   Nachrichten des Fensters stehen */
#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
static HWND cw_fail(HWND h, int how, HMENU menu)
{
    struct wnd FAR *w = wptr(h);
    short i;
    if (!w)
        return 0;
    if (how == 2) {
        for (i = 0; i < ww_top; i++)            /* eigene Popups zuerst  */
            if (ww[i].used && ww[i].owner == h && !(ww[i].style & WS_CHILD))
                DestroyWindow(HW(i));
        dw_destroy(h);
        if ((w = wptr(h)) == 0)
            return 0;
    }
    if (how == 0) {
        w->proc = (WNDPROC)DefWindowProc;
        if (menu && !(w->style & WS_CHILD))
            w->menu = 0;                        /* gehoert dem Programm  */
    }
    dw_free(h);
    return 0;
}
#pragma code_seg("user_TEXT")
static HWND cw_body(struct crs FAR *cs, DWORD ex, LPCSTR cname, LPCSTR title,
                    DWORD style, short x, short y, short cx, short cy,
                    HWND parent, HMENU menu, WORD hinst, LPVOID param)
{
    short c = find_class(cname, hinst), i;
    struct wnd FAR *w, FAR *p;
    HWND h;
    if (parent == desktop)                      /* wie 0 (oberstes)     */
        parent = 0;
    if (c < 0) {
        glogs("Klasse fehlt: ", SELOF(cname) ? cname : "(Atom)");
        if (!SELOF(cname))
            glogn("  Atom ", OFFOF(cname));
        return 0;
    }
    /* wie Windows: ohne gueltiges Elternfenster keins. Das neue Fenster
       bekam sonst womoeglich den Platz des zerstoerten und war sein eigenes
       Elternfenster - children_move lief endlos (Setup von Lotus 1-2-3) */
    if (parent && !wptr(parent))
        return 0;
    if (zmax > 0xF000u)
        z_pack();
    zl_pack();
    for (i = 0; i < ww_top && ww[i].used; i++)
        ;
    if (i >= ww_n && !w_grow())
        return 0;
    w = &ww[i];
    fmemset((void FAR *)w, 0, sizeof(*w));
    fmemset(MKFP(wx_sel, i * (WXN - 16)), 0, WXN - 16);
    h = HW(i);
    w->used = 1;
    if (i >= ww_top)
        ww_top = i + 1;
    w->cls = c + 1;
    w->style = style & ~(WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZE);   /* erst nach */
    if (!(style & WS_CHILD))                    /* wie Windows (R_USER      */
        w->style |= 0x04000000UL;               /* Ueberlappt): WS_CLIPSIB- */
    if (!(style & (WS_CHILD | 0x80000000UL)))  /* LINGS, ueberlappte immer */
        w->style |= WS_CAPTION;                 /* mit Titel (EXPENSE)      */
    w->exstyle = ex;                            /* WM_CREATE (wnd_state) */
    w->internal = cl[c].internal;
    w->proc = cl[c].proc;
    w->hinst = cl[c].internal ? gui_ds : hinst;
    w->uhinst = hinst;
    w->task = cur_task;
    w->enabled = !(style & WS_DISABLED);
    w->id = menu;
    if (!(style & WS_CHILD)) {
        w->id = 0;
        w->menu = menu;
        if (!menu && cl[c].menu && !cl[c].internal)
            w->menu = LoadMenu(hinst, cl[c].menu);
    }
    w->sb[0][1] = (style & WS_HSCROLL) ? 100 : 0;  /* 3.1 (R_CTL): 0..100 nur */
    w->sb[1][1] = (style & WS_VSCROLL) ? 100 : 0;  /* mit Leiste, sonst 0..0  */
    w_settext(w, title && SELOF(title) ? title : "");
    p = parent ? wptr(parent) : 0;
    look3_init(w, p, cl[c].bg, hinst);
    cs->x = x; cs->y = y;                         /* wie uebergeben (Kinder: */
    if (style & WS_CHILD) {                     /* relativ zum Elternteil) */
        w->parent = parent;
        w->z = ++zmax; win_gen++;                          /* Rang unter Geschwistern */
        zl_back(w);                             /* Liste: hinten (Windows) */
        if (p) {
            x += p->cr.left;
            y += p->cr.top;
        }
    } else {
        w->owner = parent;
        /* CW_USEDEFAULT wie Windows 3.1 (R_USER USER.CWDef, gemessen
           15.12.2026): Lage treppt in 8 Stufen um Titel + 2 von 0,0 aus
           (gemeinsamer Zaehler, nur ohne WS_POPUP), die Groesse reicht bis
           rechts Bildbreite - Rahmen, unten bis ueber die Symbolzeile
           (72 Punkte); Popups bekommen 0,0 und keine Groesse */
        if (x == (short)0x8000) {
            if (style & WS_POPUP)
                x = y = 0;
            else {
                x = y = cascade * (GetSystemMetrics(4) + 2);  /* SM_CYCAPTION */
                cascade = (cascade + 1) % 8;
            }
        }
        if (cx == (short)0x8000) {
            if (style & WS_POPUP)
                cx = cy = 0;
            else {
                cx = GetSystemMetrics(0) - GetSystemMetrics(32) - x;  /* SCREEN, FRAME */
                cy = GetSystemMetrics(1) - 72 - y;
            }
        }
        w->z = ++zmax; win_gen++;
    }
    if (p && !(style & WS_CHILD) && p->task >= 0 && w->task < 0)
        w->task = p->task;
    rset(&w->wr, x, y, x + cx, y + cy);
    w->cr = w->wr;                      /* WM_NCCALCSIZE erst nach      */
    nc_calc(w, &w->cr);                 /* WM_NCCREATE (wie Windows)    */
    cs->param = (DWORD)param; cs->hinst = hinst; cs->parent = parent;
    cs->hmenu = (style & WS_CHILD) ? menu : w->menu;   /* wie Windows: das geladene Klassenmenue */
    cs->cy = cy; cs->cx = cx; cs->style = style;
    if (!(style & WS_CHILD)) { cs->x = x; cs->y = y; }
    cs->name = title; cs->cls = cname; cs->exstyle = ex;
    if (hook_cbt_create(h, (void FAR *)cs))    /* WH_CBT: abgelehnt     */
        return cw_fail(h, 0, menu);
    if ((w = wptr(h)) == 0)
        return 0;
    /* wie Windows 3.1 (R_MSG): Hauptfenster (nicht Popup ohne Rahmen
       zum Ziehen) fragen zuerst WM_GETMINMAXINFO */
    if (!(style & WS_CHILD) && (!(style & WS_POPUP) || (style & WS_THICKFRAME)) &&
        !w->internal) {
        minmax(w);
        if ((w = wptr(h)) == 0)
            return 0;
    }
    if (!send_msg(h, WM_NCCREATE, 0, (DWORD)(void FAR *)cs) &&
        (w = wptr(h)) != 0 && !w->internal && !px_is_inst(w->hinst)) {
        glogs("WM_NCCREATE lehnt ab: ", cl[w->cls - 1].name);
        return cw_fail(h, 1, menu);             /* DefWindowProc: 1      */
    }
    if ((w = wptr(h)) == 0)
        return 0;
    cc_scr = 1;                                 /* gemessen: USER.Klein   */
    calc_client(w);
    if ((w = wptr(h)) == 0)
        return 0;
    if (send_msg(h, WM_CREATE, 0, (DWORD)(void FAR *)cs) == -1) {
        glogs("WM_CREATE meldet Fehler: ", w_text(w));
        glogs("  Klasse ", cl[w->cls - 1].name);
        return cw_fail(h, 2, menu);
    }
    /* wie Windows (Wine: WIN_NEED_SIZE): Kind- und Popup-Fenster bekommen
       WM_SIZE/WM_MOVE gleich nach WM_CREATE, Hauptfenster erst beim
       ersten ShowWindow - Write legt seine Kindfenster erst nach
       CreateWindow an, sein WM_SIZE davor bewegte Fenster 0 */
    if (style & (WS_CHILD | WS_POPUP)) {
        w->sized |= 1;
        send_msg(h, WM_SIZE, 0, MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
        w = wptr(h);
        if (!w)
            return 0;
        {
            struct wnd FAR *pw = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
            send_msg(h, WM_MOVE, 0, MAKELONG(w->cr.left - (pw ? pw->cr.left : 0),
                                             w->cr.top - (pw ? pw->cr.top : 0)));
        }
    }
    /* wie Windows: WS_MAXIMIZE/WS_MINIMIZE beim Anlegen (Access 2.0 legt
       sein Hauptfenster so maximiert an, MSACC20.INI Maximized=1) */
    if ((style & (WS_MAXIMIZE | WS_MINIMIZE)) && (w = wptr(h)) != 0)
        wnd_state(w, (style & WS_MAXIMIZE) ? 2 : 1);
    /* wie Windows: Kind meldet sich bei den Eltern (WM_PARENTNOTIFY),
       bevor es sichtbar wird */
    if ((style & WS_CHILD) && (w = wptr(h)) != 0)
        parent_notify(w, WM_CREATE);
    if ((style & WS_VISIBLE) && wptr(h))
        ShowWindow(h, 1);
    return wptr(h) ? h : 0;
}
HWND API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                      short cx, short cy, HWND parent, HMENU menu, WORD hinst, LPVOID param)
{
    return CreateWindowEx(0, cname, title, style, x, y, cx, cy, parent, menu, hinst, param);
}

BOOL API ShowWindow(HWND h, short cmd)
{
    struct wnd FAR *w = wptr(h);
    BYTE was, nr = sw_nored;                    /* nur dieser Aufruf     */
    BYTE rst;                                   /* Wiederherstellen      */
    sw_nored = 0;
    if (w16_trace == 2) {                       /* Vollspur: Fenster, Art */
        static const char __far t1[] = "SW ", t2[] = " c ";
        glogfn(t1, h); glogfn(t2, cmd);
    }
    win_gen++;                                  /* Lage/Sichtbarkeit: DCs neu */
    if (!w)
        return 0;
    was = w->visible;
    /* wie nCmdShow: das erste Hauptfenster eines per WinExec gestarteten
       FX-Programms zeigt sich so, wie der Aufrufer es wollte (Setup von
       Office 4.3/Excel 5 startet den Programm-Manager minimiert und ohne
       ihn zu aktivieren - sonst verdeckte die Shell seinen Dialog) */
    if (!(w->style & WS_CHILD) && w->task >= 0 && w->task < NWT && wt[w->task].show0) {
        short s0 = wt[w->task].show0 - 1;
        wt[w->task].show0 = 0;
        fx_wait = 0;                            /* WinExec darf zurueck */
        if (w16_trace) { glogn("Startanzeige ", s0); glogn(" statt ", cmd); }
        if (cmd != 0 && (cmd == 1 || cmd == 5 || cmd == 10 || s0 == 2 || s0 == 4 || s0 == 6
                         || s0 == 7 || s0 == 8))
            cmd = s0 == 10 ? 1 : s0;
    }
    /* SW_SHOWNORMAL und SW_SHOWNOACTIVATE stellen wie in Windows auch ein
       Symbol oder maximiertes Fenster wieder her (R_MSG MDI3.vornmax) */
    rst = cmd == 9 || ((cmd == 1 || cmd == 4) &&
                       (w->style & (WS_MINIMIZE | WS_MAXIMIZE)) && was);
    if ((cmd == 2 || cmd == 6 || cmd == 7 || cmd == 3 || rst) &&
        hook_cbt(1, h, (DWORD)cmd))             /* HCBT_MINMAX           */
        return was;
    if ((w = wptr(h)) == 0)
        return was;
    if (cmd == 1)                               /* SW_SHOWNORMAL: Normalgroesse */
        w->sized &= ~RMAX;
    ws_cmd = was ? (BYTE)cmd : 0;               /* Folge wie Windows    */
    if (cmd == 2 || cmd == 6 || cmd == 7)       /* SW_*MINIMIZE*        */
        wnd_state(w, 1);
    else if (cmd == 3)                          /* SW_MAXIMIZE          */
        wnd_state(w, 2);
    else if (rst)
        wnd_state(w, 0);                        /* SW_RESTORE           */
    ws_cmd = 0;
    if ((w = wptr(h)) == 0)
        return was;
    if (cmd == 0) {                             /* SW_HIDE              */
        if (was) {                              /* wie Windows zuerst   */
            if (!(nr & 2))
                send_msg(h, WM_SHOWWINDOW, 0, 0);
            wpos_msg(h, 0x0046, 0x0097);        /* HIDE|NOACTIVATE|NOZ.. */
            if ((w = wptr(h)) == 0)
                return was;
        }
        w->style &= ~WS_VISIBLE;                /* wie Windows          */
        if (was) {
            w->visible = 0; win_gen++;
            mm_fake = 1;                        /* Zeiger neu (R_MSG UnterMaus) */
            sb_flush();
            if (!(nr & 1) && sb_h == h && sb_sel && rsame(&sb_r, &w->wr) &&
                gdi_save(&sb_r, 1, sb_sel)) {   /* CS_SAVEBITS: Bild zurueck */
                sb_sel = 0;                     /* (R_MSG Expose.sb)     */
                sb_h = 0;
            } else if (!(nr & 1)) {             /* SWP_NOREDRAW: Bild bleibt */
                expose_kid(w, &w->wr);          /* (R_MSG Expose.nr)     */
                erase_now();                    /* Grund gleich loeschen */
                if ((w = wptr(h)) == 0)
                    return was;
            }
            if (sb_h == h)                      /* Sicherung gilt nicht mehr */
                sb_drop();
            wpos_msg(h, 0x0047, 0x1897);
            if ((w = wptr(h)) == 0)
                return was;
            if (nr & 2)
                return was;
            if (focus && wptr(focus) && top_of(wptr(focus)) == w)
                focus = 0;
            if (active == h)            /* wie Windows: das naechste      */
                activate_next();        /* sichtbare Fenster wird aktiv   */
        }
        return was;
    }
    if (!was) {
        /* wie Windows 3.1 (R_MSG): WM_SHOWWINDOW, WM_WINDOWPOSCHANGING,
           Aktivieren, WM_WINDOWPOSCHANGED, beim ersten Mal WM_SIZE/MOVE */
        WORD sf = (w->style & WS_CHILD) || cmd == 4 || cmd == 7 || cmd == 8
                  ? 0x0057 : 0x0043;            /* SHOWWINDOW|NOSIZE|NOMOVE */
        w->sbdone = 0;                          /* CS_SAVEBITS: wie Windows */
        if (sb_cls(w))                          /* vor dem ersten Zeichnen */
            sb_take(w);                         /* (Kinder zeichnen evtl. */
        if (!(nr & 2))
            send_msg(h, WM_SHOWWINDOW, 1, 0);   /* vor dem Fenster selbst) */
        wpos_msg(h, 0x0046, sf);
        if ((w = wptr(h)) == 0)
            return 0;
        w->visible = 1; win_gen++;
        w->style |= WS_VISIBLE;
        mm_fake = 1;                            /* 3.1: Mausnachricht ohne
                                                   Bewegung ans Fenster unter
                                                   dem Zeiger (R_MSG UnterMaus,
                                                   SDK-Beispiel INPUT) */
        if (!(nr & 1)) {                /* SWP_NOREDRAW: nichts ungueltig */
            w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
            invalidate(w, 0, 1);
        }
        {                               /* Windows 3.1 (R_MSG "Expose.show"): */
            struct wnd FAR *p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
            if (p && p->visible && !(nr & 1)) { /* auch Elternfenster darunter */
                RECT r = w->wr;
                r.left -= p->cr.left; r.right -= p->cr.left;
                r.top -= p->cr.top; r.bottom -= p->cr.top;
                invalidate(p, &r, 1);
            }
        }
        if (!(w->style & WS_CHILD) && cmd != 4 && cmd != 7 && cmd != 8)
            activate(h);
        wpos_msg(h, 0x0047, sf | 0x1804);
        if (!(w = wptr(h)))
            return 0;
        if (!(w->sized & 1)) {
            w = wptr(h);
            if (!w)
                return 0;
            w->sized |= 1;
            /* Art wie Windows: SIZE_MINIMIZED/SIZE_MAXIMIZED - Delphi
               nimmt daraus WindowState (Calmira: sonst ShowWindow(1)) */
            send_msg(h, WM_SIZE, (w->style & WS_MINIMIZE) ? 1 : (w->style & WS_MAXIMIZE) ? 2 : 0,
                     MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
            {
                struct wnd FAR *pw = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
                send_msg(h, WM_MOVE, 0, MAKELONG(w->cr.left - (pw ? pw->cr.left : 0),
                                                 w->cr.top - (pw ? pw->cr.top : 0)));
            }
        }
    }
    return was;
}

void API UpdateWindow(HWND h)
{
    struct wnd FAR *w = wptr(h);
    user_paint_pending();
    if (w && w->need_paint && w->visible && (w->task == cur_task || w->internal))
        send_msg(h, WM_PAINT, 0, 0);
}

static BYTE dw_sub;                     /* > 0: Kinder eines Fensters, das */
                                        /* selbst gleich verschwindet      */
/* naechstes Kind von h in der Geschwisterliste (zl aufsteigend, wie
   GW_CHILD/GW_HWNDNEXT; Windows 3.1 zerstoert in dieser Reihenfolge,
   R_MSG "DestroyWindow.P") hinter (z, ip); Anfang z = 0, ip = -1.
   -1: keins mehr (SS != DS: keine Zeiger auf lokale Werte) */
static short dw_next(HWND h, WORD z, short ip)
{
    short i, b = -1;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].parent == h && (ww[i].style & WS_CHILD) &&
            (ww[i].zl > z || (ww[i].zl == z && i > ip)) &&
            (b < 0 || ww[i].zl < ww[b].zl))
            b = i;
    return b;
}

/* hat h als Kind den Fokus, geht er an sein Elternfenster */
static void dw_focus(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (w && focus == h && (w->style & WS_CHILD) && wptr(w->parent))
        SetFocus(w->parent);
}

/* WM_DESTROY an h, dann an alle Kinder (zuerst h, wie Windows 3.1). Den
   Fokus gibt jedes Fenster vor WM_DESTROY und nach seinen Kindern selbst
   an sein Elternfenster ab (R_MSG "Kweg.*"): ein Dialog reicht ihn dabei
   gleich wieder an ein Kind, am Ende hat ihn niemand. Das Setup von
   Access 2.0 fragt GetFocus ab und gibt ihn nur dann dem ersten Dialog
   zurueck; lag er auf dem Hauptfenster, nahm der Dialog keine Tasten an */
static void dw_destroy(HWND h)
{
    short i, ip = -1;
    WORD z = 0;
    if (!wptr(h))
        return;
    clip_wdestroy(h);                           /* WM_RENDERALLFORMATS   */
    if (!wptr(h))
        return;
    dw_focus(h);
    send_msg(h, WM_DESTROY, 0, 0);
    while ((i = dw_next(h, z, ip)) >= 0) {
        z = ww[i].zl; ip = i;
        dw_destroy(HW(i));
    }
    dw_focus(h);
}

/* Kinder zuerst freigeben, dann h (WM_NCDESTROY von unten nach oben) */
static void dw_free(HWND h)
{
    struct wnd FAR *w = wptr(h);
    short i;
    if (!w)
        return;
    {
        short ip = -1;
        WORD z = 0;
        dw_sub++;
        while ((i = dw_next(h, z, ip)) >= 0) {
            z = ww[i].zl; ip = i;
            dw_free(HW(i));
        }
        dw_sub--;
    }
    send_msg(h, WM_NCDESTROY, 0, 0);
    if ((w = wptr(h)) == 0)
        return;
    if (w->menu && !(w->style & WS_CHILD))
        menu_free(w->menu);
    w->menu = 0;
    if (w->sysm)
        menu_free(w->sysm);
    w->sysm = 0;
    if (w->visible) {
        if (sb_h == h && sb_sel) {              /* Hintergrund zurueck     */
            if (!gdi_save(&sb_r, 1, sb_sel))   /* Bildspeicher weg  */
                expose(&w->wr);
            sb_sel = 0;
            sb_h = 0;
        } else if (!dw_sub || !(w->style & WS_CHILD))
            expose(&w->wr);             /* Kinder deckt das Elternfenster */
    }                                   /* mit auf (je Kind war es ein    */
    if (sb_h == h)                      /* Lauf ueber alle Fenster)       */
        sb_drop();
    q_purge(h);
    w_settext(w, 0);                    /* langer Text: eigenes Segment  */
    w->used = 0, cw_gen++;
    dc_own_drop(h);
    prop_drop(h);
    if (capture == h) capture = 0;
    if (focus == h) focus = 0;
    if (ulim.sysm == h) ulim.sysm = 0;
    if (ulim.lk == h) ulim.lk = 0;
    if (active == h)
        activate_next();
}

/* WM_PARENTNOTIFY(m) mit (Kind, ID) an alle Eltern hinauf, bis ein
   oberstes Fenster oder eins mit WS_EX_NOPARENTNOTIFY erreicht ist */
void parent_notify(struct wnd FAR *w, WORD m)
{
    HWND c = HW(w - ww), p;                     /* 3.1 (R_CTL): nur an den */
    if ((w->style & WS_CHILD) && !(w->exstyle & 0x0004L) &&  /* Elternteil, */
        (p = w->parent) != 0 && wptr(p))        /* nicht die Kette hinauf   */
        send_msg(p, 0x0210, m, MAKELONG(c, w->id));
}

/* Ablauf wie Windows 3.1 (R_MSG "DestroyWindow.*"): WM_PARENTNOTIFY an die
   Eltern, verstecken (Kind mit WM_SHOWWINDOW(0)), Fokus an den Elternteil
   bzw. Aktivierung an das naechste Fenster, eigene Popups zerstoeren,
   dann WM_DESTROY von oben nach unten und WM_NCDESTROY von unten nach oben */
BOOL API DestroyWindow(HWND h)
{
    struct wnd FAR *w = wptr(h);
    short i;
    HWND p;
    win_gen++;                                  /* Lage/Sichtbarkeit: DCs neu */
    if (!w)
        return 0;
    if (hook_cbt(4, h, 0) || (w = wptr(h)) == 0)    /* HCBT_DESTROYWND */
        return 0;
    p = (w->style & WS_CHILD) ? w->parent : 0;
    if (p && !(w->exstyle & 0x0004L))           /* WS_EX_NOPARENTNOTIFY  */
        parent_notify(w, WM_DESTROY);
    if ((w = wptr(h)) == 0)
        return 1;
    if (w->visible) {
        if (p)
            ShowWindow(h, 0);
        else {                                  /* Windows 3.1: SetWindowPos */
            wpos_msg(h, 0x0046, 0x0097);        /* ohne WM_SHOWWINDOW       */
            if ((w = wptr(h)) == 0)
                return 1;
            w->style &= ~WS_VISIBLE;
            w->visible = 0, cw_gen++;
            mm_fake = 1;
            expose(&w->wr);
            wpos_msg(h, 0x0047, 0x1897);
        }
        if ((w = wptr(h)) == 0)
            return 1;
    }
    if (!p && active != h && focus && (focus == h || IsChild(h, focus)))
        focus_to(0);                    /* Kinder: dw_focus in dw_destroy */
    if (active == h)
        activate_next();
    for (i = 0; i < ww_top; i++)                  /* eigene Popups zuerst  */
        if (ww[i].used && (ww[i].owner == h || ww[i].parent == h) &&
            !(ww[i].style & WS_CHILD))
            DestroyWindow(HW(i));
    dw_destroy(h);
    dw_free(h);
    return 1;
}

/* Lage/Groesse wie SetWindowPos von Windows 3.1 (R_MSG "MoveWindow.*",
   "SetWindowPos.*"): WM_WINDOWPOSCHANGING mit den Flags, bei Hauptfenstern
   mit Groesse WM_GETMINMAXINFO, WM_NCCALCSIZE ohne SWP_NOSIZE oder mit
   SWP_FRAMECHANGED (auch wenn sich nichts aendert), bei Kindern ohne
   SWP_NOACTIVATE WM_CHILDACTIVATE, dann - nur wenn sich etwas geaendert
   hat - WM_WINDOWPOSCHANGED mit dazugerechneten NOSIZE/NOMOVE (1/2),
   NOCLIENTSIZE (800h) und NOCLIENTMOVE (1000h), danach WM_MOVE/WM_SIZE
   fuer den Arbeitsbereich. zchg: Rang wurde geaendert */
static void wpos_geo(HWND h, short x, short y, short cx, short cy, WORD f, BYTE zchg)
{
    struct wnd FAR *w = wptr(h), FAR *p;
    RECT ow, oc;
    short ox, oy, q[7];
    WORD cf;
    if (!w)
        return;
    q[2] = x; q[3] = y; q[4] = cx; q[5] = cy; q[6] = f;
    wpos_ask(h, q);
    x = q[2]; y = q[3]; cx = q[4]; cy = q[5]; f = q[6];
    if ((w = wptr(h)) == 0)
        return;
    if (!(w->style & WS_CHILD) && !(f & 1)) {
        minmax(w);
        if ((w = wptr(h)) == 0)
            return;
    }
    p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    ox = p ? p->cr.left : 0;
    oy = p ? p->cr.top : 0;
    if (f & 2) {                                /* SWP_NOMOVE           */
        x = w->wr.left - ox;
        y = w->wr.top - oy;
    }
    if (f & 1) {                                /* SWP_NOSIZE           */
        cx = w->wr.right - w->wr.left;
        cy = w->wr.bottom - w->wr.top;
    }
    ow = w->wr;
    oc = w->cr;
    if (x + ox == ow.left && y + oy == ow.top && cx == ow.right - ow.left &&
        cy == ow.bottom - ow.top && !(f & 0x20) && !zchg) {
        if (!(f & 1))
            calc_client(w);                     /* Windows fragt trotzdem */
        return;
    }
    wm_quiet = 1;
    wm_force = !(f & 1) || (f & 0x20);
    win_move(w, x, y, cx, cy);
    wm_quiet = wm_force = 0;
    if ((w = wptr(h)) == 0)
        return;
    if (f & 0x20) {                             /* SWP_FRAMECHANGED: Stil */
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;   /* (Leisten per */
        invalidate(w, 0, 1);                    /* SetWindowLong, PROGMAN) */
    }
    if ((w->style & WS_CHILD) && !(f & 0x10)) {
        send_msg(h, 0x0022, 0, 0);              /* WM_CHILDACTIVATE      */
        if ((w = wptr(h)) == 0)
            return;
    }
    cf = f;
    if (!(f & 4) && !zchg)                      /* nach oben, lag schon */
        cf |= 4;                                /* oben (Ziehen, 3.1)   */
    if (ow.left == w->wr.left && ow.top == w->wr.top)
        cf |= 2;
    if (ow.right - ow.left == w->wr.right - w->wr.left &&
        ow.bottom - ow.top == w->wr.bottom - w->wr.top)
        cf |= 1;
    if (oc.left == w->cr.left && oc.top == w->cr.top)
        cf |= 0x1000;
    if (oc.right - oc.left == w->cr.right - w->cr.left &&
        oc.bottom - oc.top == w->cr.bottom - w->cr.top)
        cf |= 0x0800;
    wpos_msg(h, 0x0047, cf);
    if (!(cf & 0x1000) && (w = wptr(h)) != 0) {
        p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
        send_msg(h, WM_MOVE, 0, MAKELONG(w->cr.left - (p ? p->cr.left : 0),
                                         w->cr.top - (p ? p->cr.top : 0)));
    }
    if (!(cf & 0x0800) && (w = wptr(h)) != 0 && (w->sized & 1))
        send_msg(h, WM_SIZE, 0, MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
}

BOOL API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep)
{
    struct wnd FAR *w = wptr(h);
    if (!w) return 0;
    wpos_geo(h, x, y, cx, cy, rep ? 0x0014 : 0x001C, 0);   /* NOZORDER|NOACTIVATE */
    return 1;
}
BOOL API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD f)
{
    struct wnd FAR *w = wptr(h), FAR *p;
    if (w16_trace == 2) {                       /* Vollspur: Fenster, Flags */
        static const char __far t1[] = "SWP ", t2[] = " f ";
        glogfn(t1, h); glogfn(t2, f);
    }
    if (!w) return 0;
    p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    /* Rang unter Geschwistern (Kindfenster; oberste ordnet activate):
       ohne SWP_NOZORDER nach vorn (HWND_TOP/HWND_TOPMOST), ganz nach
       hinten (HWND_BOTTOM) oder direkt hinter ein Geschwister. Vorher
       blieb der Rang wie beim Anlegen - Excel legt sein Eingabefenster
       ueber die Zelle mit HWND_TOP, es lag aber unter dem Tabellenfenster
       und blieb unsichtbar (Zellinhalte erschienen nie) */
    if (!(f & 4) && p) {
        struct wnd FAR *a = after > 1 && after < 0xFFFEu ? wptr(after) : 0;
        WORD i;
        if (after == 0 || after == 0xFFFFu)
            zl_front(w);
        else if (after == 1)
            zl_back(w);
        else if (a && a->parent == w->parent && a != w)
            zl_after(w, a);
        if (after == 0 || after == 0xFFFFu) {
            if (w->z != zmax) {
                w->z = ++zmax; win_gen++;
                if (w->visible)
                    self_new(w);
            }
        } else if (after == 1 || (a && a->parent == w->parent && a != w)) {
            /* Rang t (ganz hinten bzw. der von a), alle ab t ruecken auf */
            WORD t = a ? a->z : 0xFFFFu;
            if (!a)
                for (i = 0; i < ww_top; i++)
                    if (ww[i].used && &ww[i] != w && ww[i].parent == w->parent &&
                        (ww[i].style & WS_CHILD) && ww[i].z < t)
                        t = ww[i].z;
            if (t != 0xFFFFu) {
                for (i = 0; i < ww_top; i++)
                    if (ww[i].used && &ww[i] != w && ww[i].parent == w->parent &&
                        (ww[i].style & WS_CHILD) && ww[i].z >= t &&
                        ++ww[i].z > zmax)
                        zmax = ww[i].z;
                w->z = t;
                win_gen++;
            }
        }
    }
    /* Fenster ohne Eltern (Popups) mit HWND_TOP/HWND_TOPMOST ebenso nach
       vorn, ohne es zu aktivieren: Excel 5 klappt die Schriftliste seiner
       Symbolleiste selbst auf (MoveWindow, SetWindowPos, ShowWindow ohne
       Aktivieren, SetCapture) - die Liste lag unter dem Hauptfenster */
    else if (!(f & 4) && (after == 0 || after == 0xFFFFu) && w->z != zmax) {
        grp_up(w, 0);                   /* Besitzer und deren Popups mit  */
        if (w->z != zmax && (w->owner || above_foreign(h, w->z))) {
            w->z = ++zmax; win_gen++;
            if (w->visible)
                self_new(w);
            owned_up(h);
        }
    } else if (!(f & 4) && !p && after == 1)
        z_put(w, 0);
    else if (!(f & 4) && !p && after > 1 && after < 0xFFFEu && wptr(after) &&
             !(wptr(after)->style & WS_CHILD) && wptr(after) != w)
        z_put(w, wptr(after));
    /* nur Zeigen/Verstecken: das meldet ShowWindow selbst */
    if (!((f & 0xC0) && (f & 0x27) == 7))
        wpos_geo(h, x, y, cx, cy, f, !(f & 4));
    /* SWP_SHOWWINDOW, mit SWP_NOACTIVATE ohne Aktivieren (SW_SHOWNA):
       Access 2.0 zeigt seine Aufklappliste so und schliesst sie wieder,
       sobald sie aktiv wird (CBT-Haken) */
    /* SWP_NOREDRAW (8) beim Zeigen/Verstecken: wie Windows 3.1 wird nichts
       ungueltig, das alte Bild bleibt stehen (R_MSG "Expose.nr.*"). Access
       2.0 versteckt sein Eingabefeld (OKttbx) nach der Auswahl aus einer
       Aufklappliste so und zeichnet den Feldinhalt nicht neu - vorher
       machten wir die Stelle im Formular ungueltig, das Feld blieb leer */
    /* Bit 1: ueber SetWindowPos meldet Windows 3.1 kein WM_SHOWWINDOW, und
       beim Verstecken bleiben aktives Fenster und Fokus (R_MSG "Expose.SwpHide.*").
       Access 2.0 versteckt so beim Laden sein Hauptfenster - vorher war
       danach kein Fenster mehr aktiv */
    sw_nored = (f & 8) ? 3 : 2;
    if (f & 0x40) ShowWindow(h, (f & 0x10) ? 8 : 5);
    if (f & 0x80) ShowWindow(h, 0);
    sw_nored = 0;
    /* Windows 3.1 aktiviert ein sichtbares Hauptfenster bei jedem Aufruf
       ohne SWP_NOACTIVATE, auch mit SWP_NOZORDER oder HWND_BOTTOM (R_US2
       "Mehr.Bes.nurakt", "unten.akt2", "Lage.akt") */
    if (!(f & 0xD0) && !p && h != active && (w = wptr(h)) != 0 && w->visible &&
        w->enabled && !(w->style & WS_CHILD) && w->task >= 0 && !px_is_inst(w->hinst))
        activate(h);
    return 1;
}

void API GetClientRect(HWND h, LPRECT r)
{
    struct wnd FAR *w = wptr(h);
    if (!w) {
        r->left = r->top = 0; r->right = SCR_W; r->bottom = SCR_H;
        return;
    }
    r->left = r->top = 0;
    r->right = w->cr.right - w->cr.left;
    r->bottom = w->cr.bottom - w->cr.top;
}
void API GetWindowRect(HWND h, LPRECT r)
{
    struct wnd FAR *w = wptr(h);
    if (!w) {
        r->left = r->top = 0; r->right = SCR_W; r->bottom = SCR_H;
        return;
    }
    *r = w->wr;
}
void API ClientToScreen(HWND h, POINT FAR *p)
{
    struct wnd FAR *w = wptr(h);
    if (w) { p->x += w->cr.left; p->y += w->cr.top; }
}
void API ScreenToClient(HWND h, POINT FAR *p)
{
    struct wnd FAR *w = wptr(h);
    if (w) { p->x -= w->cr.left; p->y -= w->cr.top; }
}

void API InvalidateRect(HWND h, const RECT FAR *r, BOOL erase)
{
    struct wnd FAR *w = wptr(h);
    RECT q, s;
    short i;
    if (h && h == desktop) {                    /* nur der Hintergrund  */
        if (r) { q = *r; } else rset(&q, 0, 0, SCR_W, SCR_H);
        if (!desk_need) {
            desk_upd = q;
            desk_need = 1;
        } else
            UnionRect(&desk_upd, &desk_upd, &q);
        return;
    }
    if (!w) {                                   /* alle                 */
        for (i = 0; i < ww_top; i++)
            if (ww[i].used)
                invalidate(&ww[i], 0, erase);
        return;
    }
    if (r) {
        q = *r;
        invalidate(w, &q, erase);
    } else
        invalidate(w, 0, erase);
    /* Kinder im Bereich wie Windows (Eltern ohne WS_CLIPCHILDREN): nur
       die, die das Rechteck schneiden, und nur der geschnittene Teil;
       Rahmen nur, wenn das Rechteck ueber den Client hinausreicht.
       Vorher wurden bei jedem Rechteck alle Kinder ganz neu gezeichnet -
       die Statuszeile des Task-Managers zeichnete so jede Sekunde Liste,
       Bildlaufleiste und Knoepfe neu (27 % CPU auf dem 386DX) */
    if (r) {
        s.left = r->left + w->cr.left; s.right = r->right + w->cr.left;
        s.top = r->top + w->cr.top; s.bottom = r->bottom + w->cr.top;
    }
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & WS_CHILD) && ww[i].parent == h) {
            struct wnd FAR *c = &ww[i];
            if (!r) {
                c->need_ncpaint = 1, c->ncsub = 0, pend_any = 1;
                invalidate(c, 0, 1);
                continue;
            }
            if (s.left >= c->wr.right || s.right <= c->wr.left ||
                s.top >= c->wr.bottom || s.bottom <= c->wr.top)
                continue;                       /* nicht im Bereich     */
            if (s.left < c->cr.left || s.right > c->cr.right ||
                s.top < c->cr.top || s.bottom > c->cr.bottom)
                c->need_ncpaint = 1, c->ncsub = 0, pend_any = 1;
            q.left = s.left - c->cr.left; q.right = s.right - c->cr.left;
            q.top = s.top - c->cr.top; q.bottom = s.bottom - c->cr.top;
            invalidate(c, &q, 1);
        }
}
struct paintst { HDC hdc; BOOL erase; RECT rc; BOOL res, inc; BYTE rgb[16]; };
static short paint_open;                /* offene BeginPaint (user_busy) */

/* Zeichnen steht noch aus: ein sichtbares Fenster wartet auf WM_PAINT bzw.
   den Rahmen, oder ein Programm zeichnet gerade - gdi_flush wartet dann
   (hoechstens eine halbe Sekunde), damit das fertige Bild auf einmal
   erscheint statt Schritt fuer Schritt (Gruppen flackerten auf dem 386) */
int user_busy(void)
{
    short i;
    if (paint_open > 0)
        return 1;
    if (!pend_any)
        return 0;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].visible && (ww[i].need_paint || ww[i].need_ncpaint) &&
            vis_all(&ww[i]))
            return 1;
    return 0;
}

/* Klasse mit CS_OWNDC (20h) oder CS_CLASSDC (40h: Klasse + 1 dazu) */
static WORD cc_of(struct wnd FAR *w)
{
    return cl[w->cls - 1].style & 0x20 ? 0 : w->cls;
}
static int own_dc(struct wnd FAR *w)
{
    return w->cls && (cl[w->cls - 1].style & 0x60);
}
/* Grund freigelegter Fenster gleich loeschen (WM_ERASEBKGND), wie
   SetWindowPos/ShowWindow unter Windows 3.1 beim Verstecken (R_MSG
   "Expose.popup.valid.Bild": nach ValidateRect ist die Stelle geloescht).
   Access 2.0 zeichnet nach der Auswahl in "Gesuchter Artikel" das
   Formular selbst und gibt es per ValidateRect frei - das Bild der Liste
   blieb sonst stehen. Nur Fenster des laufenden Tasks (synchron). */
static void erase_now(void)
{
    void dc_clip_update(HDC h, const RECT FAR *r);
    short i;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *w = &ww[i];
        HWND h = HW(i);
        HDC dc;
        RECT s;
        if (!w->used || !w->visible || !w->erase || !w->need_paint || !vis_all(w) ||
            !(w->internal || (cur_task >= 0 && task_win(w) == cur_task)))
            continue;
        dc = own_dc(w) ? dc_own(h, 1, cc_of(w)) : dc_get(h, 1, 1);
        if (!dc)
            continue;
        s = w->upd;
        s.left += w->cr.left; s.right += w->cr.left;
        s.top += w->cr.top; s.bottom += w->cr.top;
        dc_clip_update(dc, &s);
        w->erase = 0;
        if (!send_msg(h, WM_ERASEBKGND, dc, 0) && (w = wptr(h)) != 0)
            w->erase = 1;                       /* Programm loescht selbst */
        dc_release(dc);
    }
}

BOOL API DPtoLP(HDC h, POINT FAR *p, short n);
HDC API BeginPaint(HWND h, void FAR *pv)
{
    struct paintst FAR *ps = pv;
    struct wnd FAR *w = wptr(h);
    HDC dc;
    RECT u;
    void dc_clip_update(HDC h, const RECT FAR *r);
    if (!w)
        return 0;
    if (sb_cls(w))
        sb_take(w);
    if (h == ct_h)                      /* Schreibmarke weg wie Windows   */
        caret_paint(0);
    dc = own_dc(w) ? dc_own(h, 1, cc_of(w)) : dc_get(h, 1, 1);
    if (dc)
        paint_open++;
    u = w->upd;
    if (!w->need_paint)
        rset(&u, 0, 0, 0, 0);
    w->need_paint = 0;
    {
        RECT s = u;
        s.left += w->cr.left; s.right += w->cr.left;
        s.top += w->cr.top; s.bottom += w->cr.top;
        dc_clip_update(dc, &s);
    }
    ps->hdc = dc;
    ps->rc = u;
    ps->erase = 0;
    if (w->erase) {
        w->erase = 0;
        if (!send_msg(h, WM_ERASEBKGND, dc, 0))
            ps->erase = 1;
    }
    /* das Elternfenster zeichnet ueber seine Kinder (kein Ausschneiden
       wie ohne WS_CLIPCHILDREN): betroffene Kinder danach neu */
    if (u.left < u.right && (!(w->style & WS_CLIPCHILDREN) || h == cc_over)) {
        RECT s = u;                     /* (mit WS_CLIPCHILDREN nicht)    */
        s.left += w->cr.left; s.right += w->cr.left;
        s.top += w->cr.top; s.bottom += w->cr.top;
        inval_kids(w, &s);
    }
    if (own_dc(w))                      /* logisch wie GetClipBox (SPlot  */
        DPtoLP(dc, (POINT FAR *)&ps->rc, 2);    /* mit SetWindowOrgEx)    */
    return dc;
}
BOOL API EndPaint(HWND h, void FAR *pv)
{
    struct paintst FAR *ps = pv;
    if (ps->hdc && paint_open > 0)
        paint_open--;
    dc_release(ps->hdc);
    if (h == ct_h)
        caret_paint(1);
    return 1;
}
HDC API GetDC(HWND h)
{
    struct wnd FAR *w = wptr(h);
    return w && own_dc(w) ? dc_own(h, 0, cc_of(w)) : dc_get(h, 1, 0);
}
HDC API GetWindowDC(HWND h)
{
    return dc_get(h, 0, 0);
}
short API ReleaseDC(HWND h, HDC dc) { (void)h; dc_release(dc); return 1; }

short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b)
{
    dc_fillrect(dc, r, b);
    return 1;
}
void API InvertRect(HDC dc, const RECT FAR *r) { dc_invert(dc, r); }
short API FrameRect(HDC dc, const RECT FAR *r, HBRUSH b)
{
    RECT q;
    if (r->right <= r->left || r->bottom <= r->top)     /* leer oder verkehrt: */
        return 0;                       /* nichts (R_GD2 Hoch.FrameRect) */
    q = *r; q.bottom = q.top + 1; dc_fillrect(dc, &q, b);
    q = *r; q.top = q.bottom - 1; dc_fillrect(dc, &q, b);
    q = *r; q.right = q.left + 1; dc_fillrect(dc, &q, b);
    q = *r; q.left = q.right - 1; dc_fillrect(dc, &q, b);
    return 1;
}
/* DrawText wie Windows 3.1: mit der Schrift des DC gemessen, mehrere
   Zeilen (CR/LF), DT_WORDBREAK bricht an Leerzeichen um, DT_CALCRECT
   liefert Breite und Hoehe aller Zeilen (Word baut seine Meldungen damit
   - vorher immer eine Zeile, die Meldung ragte ueber den Bildschirm),
   '&' unterstreicht den naechsten Buchstaben (ausser DT_NOPREFIX),
   Tabulatoren (DT_EXPANDTABS) auf 8 Zeichen */
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
DWORD API MoveTo(HDC h, short x, short y);
BOOL  API LineTo(HDC h, short x, short y);
#define DTL_MAX 1024                    /* laengste Zeile (vorher 160)   */
DWORD API GetTabbedTextExtent(HDC dc, LPCSTR s, short n, short nt, short FAR *tabs);
static short dt_line(LPCSTR s, short n, WORD fmt, char FAR *o, short FAR *ul)
{
    short i, k = 0;
    *ul = -1;
    for (i = 0; i < n && k < DTL_MAX - 8; i++) {
        char c = s[i];
        if (c == '&' && !(fmt & 0x800)) {
            if (i + 1 < n && s[i + 1] == '&') { o[k++] = '&'; i++; }
            else *ul = k;
            continue;
        }
        o[k++] = c;
    }
    return k;
}
/* Breite einer Zeile; tw > 0: Tabulatoren alle tw Punkte */
static short dt_ext(HDC dc, LPCSTR s, short n, short tw)
{
    return LOWORD(tw ? GetTabbedTextExtent(dc, s, n, 1, (short FAR *)&tw) : GetTextExtent(dc, s, n));
}
/* Zeile ausgeben, Stuecke zwischen Tabulatoren je einzeln (beschnitten) */
static void dt_out(HDC dc, short x, short y, LPCSTR s, short n, short tw, WORD opt, LPRECT r)
{
    short a = 0, i;
    for (i = 0; i <= n; i++)
        if (i == n || (tw && s[i] == '\t')) {
            if (i > a)
                ExtTextOut(dc, x + dt_ext(dc, s, a, tw), y, opt, r, s + a, i - a, 0);
            a = i + 1;
        }
}
/* DrawText wie Windows 3.1 (R_TXT): DT_EXPANDTABS alle 8 (DT_TABSTOP:
   Hochbyte) mittlere Zeichenbreiten. DT_WORDBREAK: passt das Leerzeichen
   am Umbruch noch in die Zeile, gehoert es zu ihr, sonst beginnt die
   naechste Zeile damit (DT_CALCRECT zaehlt es dann trotzdem zur Breite);
   ein zu langes Wort wird nicht geteilt. Zentriert wird abgerundet. */
short API DrawText(HDC dc, LPCSTR s, short n, LPRECT r, WORD fmt)
{
    static char __far lb[DTL_MAX];
    short tm[16], lh, y, wmax = 0, maxw = r->right - r->left, total = 0, tw = 0;
    BYTE single, wrap;
    if (fmt & 0x80) {                           /* DT_TABSTOP: Hochbyte  */
        tw = fmt >> 8;                          /* = Zeichen je Stopp     */
        fmt &= 0xFF;
    }
    single = (fmt & 0x20) != 0;
    wrap = (fmt & 0x10) && !single;
    if (n < 0)
        n = fstrlen(s);
    GetTextMetrics(dc, (void FAR *)tm);
    if (fmt & 0x40)                             /* DT_EXPANDTABS         */
        tw = (tw ? tw : 8) * tm[5];
    else
        tw = 0;
    lh = tm[0] + ((fmt & 0x200) ? tm[4] : 0);  /* DT_EXTERNALLEADING */
    y = r->top;
    if (single) {                               /* senkrecht nur so      */
        if (fmt & 4) y = (r->top + r->bottom - lh) / 2;
        else if (fmt & 8) y = r->bottom - lh;
    }
    do {
        short len = 0, br = -1, k, ul, w, x, spc = 0, amp = 0;
        BYTE esc = 0;
        if (single)
            len = n;
        else {
            while (len < n && s[len] != '\r' && s[len] != '\n') {
                /* '&' vor einem Buchstaben ist nicht zu sehen und zaehlt
                   nicht mit (R_TXT "calc.und*") */
                if (wrap && s[len] == '&' && !(fmt & 0x800) && !esc) {
                    amp += LOWORD(GetTextExtent(dc, "&", 1));
                    esc = 1;
                } else
                    esc = 0;
                if (wrap && len && dt_ext(dc, s, len + 1, tw) - amp > maxw) {
                    if (s[len] == ' ') {        /* passt nicht: naechste */
                        spc = LOWORD(GetTextExtent(dc, " ", 1));
                        break;                  /* Zeile beginnt damit   */
                    }
                    if (br > 0) {
                        len = br + 1;           /* mit dem Leerzeichen   */
                        break;
                    }
                }
                if (s[len] == ' ')
                    br = len;
                len++;
            }
        }
        k = dt_line(s, len, fmt, (char FAR *)lb, (short FAR *)&ul);
        w = dt_ext(dc, (LPCSTR)lb, k, tw);
        if (w + spc > wmax)
            wmax = w + spc;
        if (!(fmt & 0x400)) {
            x = (fmt & 1) ? (r->left + r->right - w) >> 1 : (fmt & 2) ? r->right - w : r->left;
            dt_out(dc, x, y, (LPCSTR)lb, k, tw, (fmt & 0x100) ? 0 : 4, r);
            if (ul >= 0 && ul < k) {
                short u0 = x + dt_ext(dc, (LPCSTR)lb, ul, tw);
                short u1 = x + dt_ext(dc, (LPCSTR)lb, ul + 1, tw);
                MoveTo(dc, u0, y + tm[1] + 1);
                LineTo(dc, u1, y + tm[1] + 1);
            }
        }
        y += lh;
        total += lh;
        s += len; n -= len;
        if (n && *s == '\r') { s++; n--; }
        if (n && *s == '\n') { s++; n--; }
    } while (n > 0 && !single);
    if (fmt & 0x400) {                          /* DT_CALCRECT           */
        r->right = r->left + wmax;              /* breiteste Zeile       */
        r->bottom = r->top + total;
    }
    return total;
}

DWORD API GetSysColor(short i) { return GetSysColor_c(i); }

/* Systempalette geaendert (pal.c): WM_PALETTECHANGED (0311h) an die
   obersten Fenster, wParam = Verursacher; 0 = feste Palette zurueck, dann
   alles neu zeichnen */
void user_palchg(HWND h)
{
    short i;
    RECT all;
    if (desk_chg(0)) {
        rset(&desk_upd, 0, 0, SCR_W, SCR_H);
        desk_need = 1;
    }
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && !(ww[i].style & WS_CHILD))
            post_msg(HW(i), 0x0311, h, 0);
    if (!h) {
        rset(&all, 0, 0, SCR_W, SCR_H);
        expose(&all);
    }
}

/* Systemsteuerung (Farben, Maus): Farben setzen, alles neu zeichnen und
   WM_SYSCOLORCHANGE an die obersten Fenster */
void API SetSysColors(short n, const short FAR *idx, const DWORD FAR *val)
{
    short i;
    RECT all;
    rset(&all, 0, 0, SCR_W, SCR_H);
    for (i = 0; i < n; i++)
        if ((WORD)idx[i] < 21)
            syscol[idx[i]] = val[i];
    sysbr_upd();
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && !(ww[i].style & WS_CHILD))
            post_msg(HW(i), 0x0015, 0, 0);       /* WM_SYSCOLORCHANGE    */
    expose(&all);
}
/* Systemsteuerung "Anzeige": Aufloesung/Farben zur Laufzeit (wie
   ChangeDisplaySettings bei Windows 95, ohne Neustart); bits = Bit je
   Punkt: 4 (16 Farben), 8 (256), 16 (High Color). Maximierte Fenster
   fuellen danach den neuen Bildschirm, Fenster und Symbole ausserhalb
   ruecken herein, alle bekommen WM_DISPLAYCHANGE (007Eh) und werden neu
   gezeichnet. 0 = eingestellt, 1 = ging nicht (alter Modus), -1 = Fehler */
short API ChangeDisplay(WORD bits, WORD cx, WORD cy)
{
    short i, oh = SCR_H, r;
    RECT all;
    r = (short)gdi_mode(bits, cx, cy);
    mpos.x = SCR_W / 2; mpos.y = SCR_H / 2;     /* dort steht der Zeiger, auch */
    fapi_call(NKD_MOUSHOWPTR, MOU_SETXY, mpos.x, mpos.y);       /* im Kernel  */
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *w = &ww[i];
        if (!w->used || (w->style & WS_CHILD))
            continue;
        if (w->style & WS_MAXIMIZE) {
            minmax(w);
            size_kind = 2;
            win_move(w, mmc[2].x, mmc[2].y, mmc[1].x, mmc[1].y);
            size_kind = 0;
        } else if (w->style & WS_MINIMIZE) {    /* Symbole: Abstand unten */
            short y = w->wr.top + (SCR_H - oh);
            if (y < 0) y = 0;
            win_move(w, w->wr.left < SCR_W - ICW ? w->wr.left : SCR_W - ICW, y,
                     w->wr.right - w->wr.left, w->wr.bottom - w->wr.top);
        } else if (w->wr.left > SCR_W - 32 || w->wr.top > SCR_H - 16) {
            short x = w->wr.left, y = w->wr.top;
            if (x > SCR_W - 32) x = SCR_W - (w->wr.right - w->wr.left);
            if (y > SCR_H - 16) y = SCR_H - (w->wr.bottom - w->wr.top);
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            win_move(w, x, y, w->wr.right - w->wr.left, w->wr.bottom - w->wr.top);
        }
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        post_msg(HW(i), 0x007E, GetDeviceCaps(0, 12) * GetDeviceCaps(0, 14),
                 ((DWORD)(WORD)SCR_H << 16) | (WORD)SCR_W);
    }
    win_gen++;
    rset(&all, 0, 0, SCR_W, SCR_H);
    expose(&all);
    return r;
}
void API SetDoubleClickTime(WORD ms) { dbl_t = ms ? TM_STEP(ms) : 50; }
WORD API GetDoubleClickTime(void) { return dbl_t * 10; }
BOOL API SwapMouseButton(BOOL on) { BOOL o = mswap; mswap = on != 0; return o; }
/* GetSystemMetrics: desk.c */

/* Punkte des Systemmenues; upd = nur Grau-Stand der vorhandenen setzen */
BOOL API EnableMenuItem(HMENU h, WORD id, WORD fl);
#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
static void sys_fill(struct wnd FAR *w, HMENU m, int upd)
{
    /* MDI-Menue (Strg+F4, Naechstes) nur fuer Kinder eines MDICLIENT; andere
       Kindfenster haben wie bei Windows das volle Systemmenue mit "Wechseln
       zu" - Word 6 benennt es in seinem Dokumentfenster um und haelt das
       Fehlen fuer Speichermangel */
    struct wnd FAR *pw = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    short mdi = pw && pw->cls == 8;             /* cl[7] = MDICLIENT    */
    WORD r = (w->style & (WS_MINIMIZE | WS_MAXIMIZE)) ? 0 : 1;
    WORD n = (w->style & WS_MINIMIZEBOX) && !(w->style & WS_MINIMIZE) ? 0 : 1;
    WORD x = (w->style & WS_MAXIMIZEBOX) && !(w->style & WS_MAXIMIZE) ? 0 : 1;
    WORD mv = (w->style & WS_MAXIMIZE) || (w->style & WS_MINIMIZE) ? 1 : 0;  /* Symbol:  */
    WORD sz = mv || !(w->style & WS_THICKFRAME) ? 1 : 0;   /* noch nicht   */
    if (upd) {
        EnableMenuItem(m, SC_RESTORE, r);
        EnableMenuItem(m, SC_MOVE, mv);
        EnableMenuItem(m, SC_SIZE, sz);
        EnableMenuItem(m, SC_MINIMIZE, n);
        EnableMenuItem(m, SC_MAXIMIZE, x);
        return;
    }
    AppendMenu(m, r, SC_RESTORE, "&Wiederherstellen");
    AppendMenu(m, mv, SC_MOVE, "&Verschieben");
    AppendMenu(m, sz, SC_SIZE, "&Gr\xF6\xDF" "e \xE4" "ndern");
    AppendMenu(m, n, SC_MINIMIZE, "Mi&nimieren");
    AppendMenu(m, x, SC_MAXIMIZE, "Ma&ximieren");
    AppendMenu(m, 0x800, 0, 0);
    AppendMenu(m, 0, SC_CLOSE, mdi ? "S&chlie\xDF" "en\tStrg+F4" : "S&chlie\xDF" "en\tAlt+F4");
    AppendMenu(m, 0x800, 0, 0);
    if (mdi)
        AppendMenu(m, 0, SC_NEXTWINDOW, "&N\xE4" "chstes\tStrg+F6");
    else                                        /* wie Windows 3.1; Word 6 */
        AppendMenu(m, 0, SC_TASKLIST, "&Wechseln zu...\tStrg+Esc");  /* benennt es um */
}

/* Systemmenue (Klick aufs Systemfeld, Alt+Leertaste): wie Windows 3.1
   (Verschieben/Groesse aendern: kbd_track) */
static void sys_menu(HWND h, int mouse)
{
    struct wnd FAR *w = wptr(h);
    HMENU m;
    WORD c;
    short b, x, y, mdi;
    RECT box;
    if (!w || !(w->style & WS_SYSMENU))
        return;
    b = wnd_border(w);
    mdi = (w->style & WS_CHILD) != 0;
    if (w->sysm) {                              /* vom Programm geholt    */
        m = w->sysm;                            /* (GetSystemMenu): Stand */
        sys_fill(w, m, 1);                      /* der Punkte nachziehen  */
    } else {
        m = CreatePopupMenu();
        if (!m)
            return;
        sys_fill(w, m, 0);
    }
    if (w->style & WS_MINIMIZE) {               /* ueber dem Symbol       */
        box = w->wr;
        x = w->wr.left;
        y = w->wr.top - 8 * (FONT_H + 2) - 16;
    } else if (mouse & 0x4000) {                /* rechte Taste im Titel  */
        x = mpos.x;                             /* (menu.c MP_TRACK)      */
        y = mpos.y;
    } else {
        rset(&box, w->wr.left + b, w->wr.top + b, w->wr.left + b + CAPH, w->wr.top + b + CAPH);
        x = box.left;
        y = box.bottom;
    }
    c = menu_popup(h, m, x, y, mouse == 1 ? &box : 0, mouse);
    if (m != w->sysm)
        DestroyMenu(m);
    if (c == 0xFFFF)                            /* zweiter Klick aufs Feld */
        c = (ldbl && !(w->style & WS_MINIMIZE)) ? SC_CLOSE : 0;
    if (c && wptr(h))
        send_msg(h, WM_SYSCOMMAND, c, 0);
}

/* Verschieben/Groesse aendern aus dem Systemmenue wie Windows 3.1: Umriss
   mit den Pfeiltasten (8 Punkte) oder der Maus, Eingabe oder Klick
   uebernimmt, Esc bricht ab. Beim Groessenaendern waehlt der erste Pfeil
   die Kante (dann die zweite Richtung dazu fuer eine Ecke). */
BOOL API TranslateMessage(const MSG FAR *m);
static void kbd_track(HWND h, int sz)
{
    struct wnd FAR *w = wptr(h);
    static MSG msg;
    BYTE e = 0, ok = 0, lb = 0;
    short lx = mpos.x, ly = mpos.y, dx, dy;
    RECT r0;
    if (!w || (w->style & (WS_MAXIMIZE | WS_MINIMIZE)) ||
        (sz && !(w->style & WS_THICKFRAME)) || !track_on(h))
        return;
    minmax(w);
    if (!wptr(h))
        return;
    send_msg(h, 0x0231, 0, 0);          /* WM_ENTERSIZEMOVE (3.1 intern) */
    if ((w = wptr(h)) == 0)
        return;
    /* erst fertig zeichnen (unter dem eben geschlossenen Systemmenue - bei
       FX-Programmen kommt das ueber den Server spaeter), dann nur noch
       Maus und Tasten wie Windows: sonst uebermalt ein spaetes WM_PAINT
       den Umriss */
    while (user_get_msg(&msg, 0, 0x000F, 0x000F, 1, 0))
        DispatchMessage(&msg);
    dgr = w->wr;
    r0 = dgr;
    drag_xor();
    SetCursor(cursor_sys(5));             /* vier Richtungen       */
    while (track_busy() && wptr(h)) {
        /* gepostete WM_KEYDOWN (Programm oder Testreihe R_MSG) wie Tasten:
           Windows liest im Verschiebe-Kreis die ganze Schlange */
        if (user_get_msg(&msg, h, WM_KEYDOWN, WM_KEYDOWN, 1, 0)) {
            WORD vk = msg.wParam;
            msg.message = MT_KEY;
            msg.wParam = vk == 0x25 ? 0x4B00 : vk == 0x27 ? 0x4D00 : vk == 0x26 ? 0x4800 :
                         vk == 0x28 ? 0x5000 : vk == 0x0D ? 0x1C0D : vk == 0x1B ? 0x011B : 0;
        } else if (!user_get_msg(&msg, 0, MT_MOUSE, MT_KEY, 1, 1)) {
            if (msg.message == WM_QUIT) {       /* Programm endet        */
                PostQuitMessage(msg.wParam);
                break;
            }
            continue;
        }
        dx = dy = 0;
        if (msg.hwnd == h && msg.message == MT_KEY) {
            BYTE sc = (BYTE)(msg.wParam >> 8), ch = (BYTE)msg.wParam;
            if (sc == 0x01)
                break;                          /* Esc                   */
            if (ch == 0x0D) {
                ok = 1;
                break;
            }
            if (sc == 0x4B) dx = -8;
            else if (sc == 0x4D) dx = 8;
            else if (sc == 0x48) dy = -8;
            else if (sc == 0x50) dy = 8;
            else
                continue;
            if (sz && ((dx && !(e & 3)) || (dy && !(e & 12)))) {
                e |= dx < 0 ? 1 : dx > 0 ? 2 : dy < 0 ? 4 : 8;
                def_cursor(h, (short)ht_win(HTSIZE_ | e));
                continue;                       /* Kante gewaehlt        */
            }
        } else if (msg.hwnd == h && msg.message == MT_MOUSE) {
            short x = LOWORD(msg.lParam), y = HIWORD(msg.lParam);
            BYTE btn = (BYTE)msg.wParam, dn = btn & ~lb;
            lb = btn;
            if (dn) {
                ok = 1;
                break;
            }
            dx = x - lx; dy = y - ly;
            lx = x; ly = y;
            if (sz && !e) {                     /* Maus ohne Kante:      */
                e = (BYTE)((dx < 0 ? 1 : dx > 0 ? 2 : 0) | (dy < 0 ? 4 : dy > 0 ? 8 : 0));
                if (e)
                    def_cursor(h, (short)ht_win(HTSIZE_ | e));
                continue;
            }
        } else {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            continue;
        }
        if (!dx && !dy)
            continue;
        drag_xor();
        if (!sz) {
            OffsetRect(&dgr, dx, dy);
        } else {
            if (e & 1) dgr.left += dx;
            if (e & 2) dgr.right += dx;
            if (e & 4) dgr.top += dy;
            if (e & 8) dgr.bottom += dy;
            size_clamp(w, e);
        }
        drag_xor();
    }
    drag_xor();
    track_off();
    SetCursor(cursor_sys(0));
    dsk_snap(&dgr, sz ? e : 0);
    if (ok && wptr(h) && (dgr.left != r0.left || dgr.top != r0.top ||
                          dgr.right != r0.right || dgr.bottom != r0.bottom)) {
        struct wnd FAR *pp = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
        short ox = pp ? pp->cr.left : 0, oy = pp ? pp->cr.top : 0;
        /* wie Windows 3.1 (R_MSG "SysCommand.P.move/size"): Ende ueber
           SetWindowPos nach oben, Verschieben mit SWP_NOSIZE */
        wpos_geo(h, dgr.left - ox, dgr.top - oy, dgr.right - dgr.left, dgr.bottom - dgr.top,
                 sz ? 0 : 1, 0);
    }
    if (wptr(h))
        send_msg(h, 0x0232, 0, 0);      /* WM_EXITSIZEMOVE               */
}
#pragma code_seg("user_TEXT")

DWORD API SetBkColor(HDC h, DWORD c);
DWORD API SetTextColor(HDC h, DWORD c);
WORD API WinExec(LPCSTR cmd, WORD show);
static void vis_sync(struct wnd FAR *w);
HGDIOBJ API GetStockObject(short i);
void def_key(HWND h, WORD m, WORD wp, DWORD lp);        /* user2.c      */
LONG API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return 0;
    switch (m) {
    case WM_NCCREATE:
        return 1;
    case 0x0086:                                /* WM_NCACTIVATE: Titel  */
        if (!(w->sized & (wp ? NCA_ON : NCA_OFF))) {
            w->sized = w->sized & ~NCA | (wp ? NCA_ON : NCA_OFF);
            if (w->style & WS_VISIBLE)
                w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        }
        return 1;
    case 0x000B:                                /* WM_SETREDRAW wie Windows: */
        if (wp) {                               /* nur das Bit WS_VISIBLE -  */
            w->style |= WS_VISIBLE;             /* Access 2.0 macht so Rahmen */
            vis_sync(w);                        /* und Datenbankfenster nach  */
        } else {                                /* dem Laden wieder sichtbar  */
            w->style &= ~WS_VISIBLE;            /* (Bild bleibt stehen)       */
            if (w->visible) { w->visible = 0; win_gen++; }
        }
        return 0;
    case 0x0011:                                /* WM_QUERYENDSESSION: wie Windows ja */
    case 0x0013:                                /* WM_QUERYOPEN: ebenso  */
        return 1;
    case 0x0019:                                /* WM_CTLCOLOR: Farben + Pinsel */
        if (HIWORD(lp) == 5) {                  /* CTLCOLOR_SCROLLBAR    */
            SetBkColor(wp, 0xFFFFFFUL);
            SetTextColor(wp, 0);
            return GetStockObject(1);           /* LTGRAY_BRUSH          */
        }
        return ctl_def(h, wp, HIWORD(lp));      /* desk.c                */
    case 0x0084:                                /* WM_NCHITTEST: Trefferstelle */
        return (LONG)(short)ht_win(hittest(w, LOWORD(lp), HIWORD(lp)));
    case 0x0083:                                /* WM_NCCALCSIZE: Fenster- -> Arbeitsbereich */
        if (lp) {
            RECT FAR *q = (RECT FAR *)lp;
            nc_calc(w, q);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case 0x0021:                                /* WM_MOUSEACTIVATE: Kind */
        if (w->style & WS_CHILD && w->parent) {  /* fragt erst die Eltern */
            LONG r = send_msg(w->parent, 0x0021, wp, lp);
            if (r)
                return r;
        }
        return LOWORD(lp) == 2 ? 3 : 1;         /* Titel: MA_NOACTIVATE  */
    case WM_SETCURSOR:                          /* erst das Elternfenster */
        if ((w->style & WS_CHILD) && w->parent && send_msg(w->parent, WM_SETCURSOR, wp, lp))
            return 1;
        return def_cursor(wp, (short)LOWORD(lp));
    case 0x00A3:                                /* WM_NCLBUTTONDBLCLK    */
        if (wp == HTMENU)
            menu_ncdbl(h, lp);
        return 0;
    case WM_SYSCOMMAND:
        if (w->style & WS_DISABLED)             /* gesperrt: nichts tun  */
            return 0;                           /* (win16test window.c)  */
        if (hook_cbt(8, wp, lp))                /* HCBT_SYSCOMMAND       */
            return 0;
        if ((wp & 0xFFF0) == SC_KEYMENU && (w = top_of(w)) != 0)
            h = HW(w - ww);             /* Kind: Menue des Hauptfensters */
        if ((wp & 0xFFF0) == SC_MOVE || (wp & 0xFFF0) == SC_SIZE)
            kbd_track(h, (wp & 0xFFF0) == SC_SIZE);
        else if ((wp & 0xFFF0) == SC_CLOSE)
            send_msg(h, WM_CLOSE, 0, 0);
        else if ((wp & 0xFFF0) == SC_MINIMIZE)
            ShowWindow(h, 6);
        else if ((wp & 0xFFF0) == SC_MAXIMIZE)
            ShowWindow(h, 3);
        else if ((wp & 0xFFF0) == SC_RESTORE)
            ShowWindow(h, 9);
        else if ((wp & 0xFFF0) == SC_TASKLIST)  /* "Wechseln zu": wie Strg+Esc */
            taskmgr_key();                      /* (TASKMAN ist Textmodus)  */
        else if ((wp & 0xFFF0) == 0xF140)       /* SC_SCREENSAVE            */
            desk_saver();
        else if ((wp & 0xFFF0) == SC_MOUSEMENU) {
            short ht = hittest(w, LOWORD(lp), HIWORD(lp));
            if (track_busy())           /* zweiter Klick kam vor dem Menue */
                menu_again(h, ht == HTSYSMENU ? -1 : ht != HTMENU ? -2 :
                           menu_bar_hit(w, LOWORD(lp), HIWORD(lp)));
            else if (ht == HTSYSMENU || ht == HTCAPTION)     /* Titel: rechte Taste */
                sys_menu(h, ht == HTSYSMENU ? 1 : 0x4002);
            else
                menu_track(h, menu_bar_hit(w, LOWORD(lp), HIWORD(lp)), 0);
        } else if ((wp & 0xFFF0) == SC_KEYMENU && LOWORD(lp) == ' ')
            sys_menu(h, 0);
        else if ((wp & 0xFFF0) == SC_KEYMENU) {
            short k = LOWORD(lp) ? menu_mnemonic(w->menu, (BYTE)lp) : -1;
            if (LOWORD(lp) && k < 0 && w->menu) {
                /* wie Windows 3.1 (R_DLG Kind.echt.Alt.q): Menue-Modus
                   mit WM_INITMENU, WM_MENUCHAR fragt das Programm */
                LONG r;
                send_msg(h, 0x0116, w->menu, 0);
                r = send_msg(h, 0x0120, (BYTE)lp, MAKELONG(0, w->menu));
                if (HIWORD(r) == 2 && wptr(h))
                    menu_track(h, LOWORD(r), 1);
                else
                    MessageBeep_c();
            } else if (LOWORD(lp) && k < 0)
                MessageBeep_c();
            else
                menu_track(h, k, 1);
        }
        return 0;
    case WM_SYSCHAR: case WM_KEYDOWN: case WM_KEYUP: case 0x0105:
    case WM_SYSKEYDOWN:                 /* Menue per Tastatur (user2.c)  */
        def_key(h, m, wp, lp);
        return 0;
    case WM_ERASEBKGND: {
        struct wcls FAR *c = w->cls ? &cl[w->cls - 1] : 0;
        RECT r;
        if (!c || !c->bg)
            return 0;
        /* wie Windows das Schnittrechteck des DC, nicht den Client-Bereich:
           MFC fuellt so mit einem Fenster-DC den Rand seiner Leisten */
        GetClipBox((HDC)wp, &r);
        dc_fillrect((HDC)wp, &r, c->bg);
        return 1;
    }
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        return 0;
    }
    case 0x0085:                            /* WM_NCPAINT: Rahmen steht schon */
        return 0;
    case WM_SETTEXT:
        w_settext(w, (LPCSTR)lp);
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        return 1;
    case WM_GETTEXT:
        fstrncpy((LPSTR)lp, w_text(w), wp);
        return fstrlen((LPSTR)lp);
    case WM_GETTEXTLENGTH:
        return fstrlen(w_text(w));
    case 0x001F:                            /* WM_CANCELMODE */
        if (menu_owner() == h)
            menu_abort(0);
        if (capture == h)
            capture = 0;
        return 0;
    case 0x022A:                            /* WM_DROPOBJECT: DRAG_FILE  */
        return 0x454C4946UL;                /* (R_GAP SHELL.Drop.*)      */
    case 0x022B:                            /* WM_QUERYDROPOBJECT        */
        return (w->exstyle & 0x0010) != 0;  /* WS_EX_ACCEPTFILES         */
    case WM_RBUTTONUP: case 0x007B: case 0x020A:    /* Menue, Rad: wheel.c  */
        return mouse_def(h, m, wp, lp);
    }
    return 0;
}

LONG API CallWindowProc(WNDPROC p, HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return 0;
    if (w16_trace == 2) { glogn("CWP ", h); glogn(" m ", m); }
    return call_proc(w, p, h, m, wp, lp);
}

/* FX-Programme (Vertreter): WM_PAINT fuer Fenster mit einer Prozedur der
   Oberflaeche (Knoepfe, Listen ... des Programms) gleich hier zeichnen -
   sonst kostete jedes zwei Umlaeufe GetMessage/DispatchMessage ueber die
   Warteschlangen (Rechner: 30 Knoepfe, beim Start ~150 ms auf dem 386).
   Unterklassen des Programms (Prozedur beim Programm) gehen den normalen
   Weg; Win16-Programme sehen weiter jedes WM_PAINT. */
#define GN_PROCSEL_ 0x0002u             /* = GN_PROCSEL (guiproto.h)     */
BOOL API GetMessage(MSG FAR *m, HWND h, WORD lo, WORD hi)
{
    gdi_dsflush();                      /* DIB-Abschnitte abgleichen     */
    for (;;) {
        BOOL r = user_get_msg(m, h, lo, hi, 1, 1);
        struct wnd FAR *w;
        if (r && hook_kbd(m, 1))
            continue;                   /* WH_KEYBOARD: verworfen        */
        if (r || m->message == WM_QUIT)
            hook_getmsg(m, 1);          /* WH_GETMESSAGE                 */
        if (r && m->message == WM_PAINT && cur_task >= 0 && px_is(cur_task) &&
            (w = wptr(m->hwnd)) != 0 && SELOF((void FAR *)w->proc) != GN_PROCSEL_) {
            DispatchMessage(m);
            continue;
        }
        return r;
    }
}
BOOL API PeekMessage(MSG FAR *m, HWND h, WORD lo, WORD hi, WORD rem)
{
    BOOL r;
    gdi_dsflush();
    m->message = 0;             /* sonst galt ein altes WM_QUIT im Puffer des
                                   Programms bei jedem leeren Aufruf erneut
                                   (Access druckte dann nie weiter) */
    for (;;) {
        r = user_get_msg(m, h, lo, hi, rem & 3, 0);
        if (!r || !hook_kbd(m, rem & 1))
            break;                      /* WH_KEYBOARD: verworfen, weiter */
    }
    if (r)
        hook_getmsg(m, rem & 1);        /* WH_GETMESSAGE                 */
    if (!r && w16_trace && tr_pos && (tr_ring[(tr_pos - 1) & 127] & 0x7FFF) == TR_ID(2, 0x6D))
        tr_pos--;               /* Spur: Leerlauf ohne Nachricht weglassen */
    if (!r && cur_task >= 0 && m->message != WM_QUIT) {
        wt[cur_task].waiting = 0;               /* andere Tasks laufen */
        if (rem & 2)                    /* PM_NOYIELD: nur die Hauptschleife */
            dy_next = (BYTE)(cur_task + 1);     /* (Eingabe), gleich zurueck:*/
        task_yield_to_main();           /* der Debugger in Delphi haelt so   */
    }                                   /* das Programm am Haltepunkt an     */
    return r || m->message == WM_QUIT;
}
BOOL API TranslateMessage(const MSG FAR *m)
{
    WORD i, j, k;
    struct wtask *q;
    if (!m || (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN) || cur_task < 0)
        return 0;
    /* genau diese Taste - auch ein zweites Mal: Windows legt bei jedem
       Aufruf ein Zeichen an (die Oberflaeche von Borland C++ 4.52 ruft
       zweimal, vorher blieb Alt+Buchstabe ohne Menue)                   */
    for (i = 0; i < NPCH; i++) {
        k = (pch_n + i) % NPCH;
        if (pch[k].h && pch[k].h == m->hwnd && pch[k].time == m->time &&
            pch[k].scn == (BYTE)(m->lParam >> 16))
            break;
    }
    if (i == NPCH)                      /* selbst gebaute MSG: die aelteste */
        for (i = 0; i < NPCH; i++) {    /* gleiche Taste                    */
            k = (pch_n + i) % NPCH;
            if (pch[k].neu && pch[k].h == m->hwnd && pch[k].scn == (BYTE)(m->lParam >> 16))
                break;
        }
    if (i == NPCH)
        return 0;
    pch[k].neu = 0;
    q = &wt[cur_task];
    if ((WORD)(q->qt + 1) % NQ == q->qh)
        return 0;
    /* wie Windows: das Zeichen kommt vor die naechste Eingabe (Tasten,
       Maus), hinter schon uebersetzte Zeichen - Windows stellt es in die
       Schlange des Programms, die vor der Eingabe gelesen wird (R_USER
       "Vorlauf.spaet": zwei TranslateMessage hintereinander, Zeichen in
       dieser Reihenfolge; vorher vorn eingereiht, also umgekehrt) */
    for (j = q->qh; j != q->qt; j = (j + 1) % NQ) {
        WORD mm = TQ(q)[j].message;
        if ((mm >= 0x0100 && mm <= 0x0108 && mm != WM_CHAR && mm != WM_SYSCHAR) ||
            (mm >= 0x0200 && mm <= 0x0209))
            break;
    }
    q->qh = (q->qh + NQ - 1) % NQ;              /* davor alles eins vor   */
    for (i = q->qh; (WORD)((i + 1) % NQ) != j; i = (i + 1) % NQ)
        TQ(q)[i] = TQ(q)[(i + 1) % NQ];
    TQ(q)[i].hwnd = m->hwnd;
    TQ(q)[i].message = pch[k].m;
    TQ(q)[i].wParam = pch[k].ch;
    TQ(q)[i].lParam = m->lParam;
    TQ(q)[i].time = m->time;
    TQ(q)[i].pt = m->pt;
    return 1;
}
LONG API DispatchMessage(const MSG FAR *m)
{
    struct wnd FAR *w;
    if (m->message == WM_TIMER && m->lParam) {
        pq_words[0] = m->hwnd; pq_words[1] = m->message; pq_words[2] = m->wParam;
        {   /* TimerProc(HWND, UINT, UINT, DWORD Zeit): 5 Worte (Pascal) */
            DWORD ms = ticks() * 10;
            pq_words[3] = HIWORD(ms); pq_words[4] = LOWORD(ms);
        }
        w = wptr(m->hwnd);
        return call16((void FAR *)m->lParam, w ? w->hinst : wt[cur_task].hinst, 5, pq_words);
    }
    if (m->message == 0x0085 && (w = wptr(m->hwnd)) != 0)
        w->sized &= ~2;                     /* WM_NCPAINT ausgeliefert   */
    if (w16_trace == 2) { glogn("DM ", m->hwnd); glogn(" m ", m->message); }
    w = wptr(m->hwnd);
    if (!w)
        return 0;
    if (m->message == WM_PAINT) {
        LONG r;
        if (!w->need_paint)
            return 0;
        hk_cwp_skip = w16_on;           /* wie Windows: kein WH_CALLWNDPROC */
        /* 2 = WM_PAINT laeuft, noch nicht gezeichnet (zaehlt weiter als
           ungueltig); BeginPaint/ValidateRect setzen 0, ein neues
           InvalidateRect 1 */
        w->need_paint = 2;
        r = send_msg(m->hwnd, m->message, m->wParam, m->lParam);
        /* wie Windows: hat die Prozedur weder BeginPaint noch ValidateRect
           gerufen, gilt das Fenster danach als gezeichnet (PROGMAN-Rahmen;
           sonst kaeme WM_PAINT ohne Ende). Was waehrenddessen neu ungueltig
           wurde, bleibt (FX-Programme zeichnen ueber Fernaufrufe, dazwischen
           laufen andere Tasks: schloss sich derweil ein Fenster darueber,
           ging dessen Flaeche verloren - Reste von Dateimanager und Menue
           in der Hauptgruppe, vom Nutzer gemeldet) */
        if ((w = wptr(m->hwnd)) != 0 && w->need_paint == 2)
            w->need_paint = 0;
        return r;
    }
    hk_cwp_skip = w16_on;
    if (m->message == 0x0037 && w->dicon == 1) {    /* Antwort auf wic_draw */
        WORD ic = (WORD)send_msg(m->hwnd, 0x0037, 0, 0);
        if (ic > 1 && (w = wptr(m->hwnd)) != 0) {
            w->dicon = ic;
            if (cs_on)
                cs_draw(1);
            if (w->style & WS_MINIMIZE)
                w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        }
        return ic;
    }
    return send_msg(m->hwnd, m->message, m->wParam, m->lParam);
}
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (w16_trace == 2 && (m >= 0x0400 || m < 0x0100)) {  /* GUITRACE=2 */
        glogn("PM m ", m); glogn("PM w ", wp); glogn("PM l ", LOWORD(lp));
    }
    if (h == 0xFFFF) {
        short i;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && !(ww[i].style & WS_CHILD))
                post_msg(HW(i), m, wp, lp);
        return 1;
    }
    if (m >= 0x0100 && m <= 0x0108) {       /* gepostete Taste: ohne */
        BOOL r = post_msg(h, m, wp, lp);    /* WH_KEYBOARD           */
        if (r)
            hook_kbd_posted(key_tlast);
        return r;
    }
    return post_msg(h, m, wp, lp);
}
LONG API SendMessage(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (w16_trace == 2 && m >= 0x0400 && m < 0x0600) { glogn("SM m ", m); glogn("SM w ", wp); glogn("SM l ", LOWORD(lp)); }
    if (h == 0xFFFF) {                          /* HWND_BROADCAST: alle   */
        short i;                                /* obersten Fenster (wie  */
        if (cur_task >= 0)
            wt[cur_task].s_bc = 1;              /* WinExec wartet darauf  */
        for (i = 0; i < ww_top; i++)              /* PostMessage) - DDE     */
            if (ww[i].used && !(ww[i].style & WS_CHILD) && !ww[i].internal &&
                (m != 0x03E0 || HW(i) != wp))    /* auch eigene Task (R_IPC) */
                send_msg(HW(i), m, wp, lp);
        if (cur_task >= 0)
            wt[cur_task].s_bc = 0;
        if (m == 0x03E0)                        /* WM_DDE_INITIATE: der   */
            ddeprog_initiate(wp, lp);           /* Programm-Manager       */
        if (m == 0x03E0)
            ddeml_initiate(wp, lp);             /* DDEML-Server (ddeml.c) */
        return 0;
    }
    return send_msg(h, m, wp, lp);
}


/* Klasse nach Name (GetClassInfo, Excel/Word fragen ihre eigenen und die
   eingebauten ab) -> WNDCLASS (26 Byte) */
BOOL API GetClassInfo(WORD hinst, LPCSTR nm, void FAR *wcp)
{
    BYTE FAR *p = wcp;
    short i = find_class(nm, hinst);
    if (i < 0)
        return 0;
    fmemset(p, 0, 26);
    *(WORD FAR *)p = cl[i].style;
    *(WNDPROC FAR *)(p + 2) = cl[i].proc;
    *(WORD FAR *)(p + 6) = cl[i].cbcls;
    *(WORD FAR *)(p + 8) = cl[i].cbwnd;
    *(WORD FAR *)(p + 10) = cl[i].hinst;
    *(WORD FAR *)(p + 12) = cl[i].icon;
    *(WORD FAR *)(p + 14) = cl[i].cursor;
    *(WORD FAR *)(p + 16) = cl[i].bg;
    *(LPCSTR FAR *)(p + 18) = cl[i].menu;
    *(LPCSTR FAR *)(p + 22) = SELOF(nm) ? nm : (LPCSTR)cl[i].name;
    return 1;
}
/* PostQuitMessage, WaitMessage, GetQueueStatus: user2.c (Platz) */
void MessageBeep_c(void) { fapi_call(NKD_BEEP, 880, 80, 0); }
void API MessageBeep(WORD t) { mm_beep(t); }

BOOL API SetWindowText(HWND h, LPCSTR s) { return (BOOL)send_msg(h, WM_SETTEXT, 0, (DWORD)s); }
short API GetWindowText(HWND h, LPSTR s, short n) { return (short)send_msg(h, WM_GETTEXT, n, (DWORD)s); }
short API GetWindowTextLength(HWND h) { return (short)send_msg(h, WM_GETTEXTLENGTH, 0, 0); }

/* wie Windows 3.1 (R_MSG): gehoert h zu einem nicht aktiven obersten
   Fenster, wird das erst aktiv (das setzt den Fokus schon auf das oberste
   Fenster), danach wechselt der Fokus von dort auf h - auch wenn das
   oberste Fenster selbst gemeint ist */
HWND API SetFocus(HWND h)
{
    HWND o = focus;
    struct wnd FAR *w = wptr(h), FAR *t;
    if (h && !w)
        return 0;
    if (h == o)
        return o;
    if (hook_cbt(9, h, o))                      /* HCBT_SETFOCUS         */
        return 0;
    if (h && ((w = wptr(h)) == 0 || foc_off(w)))
        return 0;
    if (w && (t = top_of(w)) != 0 && HW(t - ww) != active && !no_act(t) &&
        !(t->style & WS_CHILD)) {
        /* auch ein unsichtbares (R_MSG "Verst.*.fokus"): Excel 5 und Word 6
           geben einem Feld ihres Dialogs den Fokus, bevor sie ihn mit
           SWP_NOACTIVATE zeigen - sonst blieb der Dialog inaktiv, und
           nach dem Schliessen ging jede Taste ins Leere */
        int dl = dlg_want(HW(t - ww), h);
        activate(HW(t - ww));
        /* gab das Aktivieren einem Kind den Fokus schon, bleibt es dabei
           (R_DLG); beim Hauptfenster selbst setzt Windows 3.1 ihn noch
           einmal (R_MSG: KILLFOCUS(Q) SETFOCUS(Q)), ein Dialog hat ihn
           dann schon an sein Feld gegeben (R_DLG "Verst.Dialog") */
        if (!wptr(h) || (t != w ? focus == h : dl && focus != h))
            return o;
    }
    /* wie Windows 3.1 (R_MSG "SetFocus.B.*InKill"): der neue Fokus gilt
       schon waehrend WM_KILLFOCUS (GetFocus liefert ihn, ein erneutes
       SetFocus darauf kehrt gleich zurueck - WinVN rief es dort und lief
       sonst bis zum Stapelueberlauf); setzt das Programm den Fokus dabei
       woandershin, bekommt h kein WM_SETFOCUS mehr */
    {
        HWND c = focus;
        focus = h;
        if (c && wptr(c))
            send_msg(c, WM_KILLFOCUS, h, 0);
        if (h && focus == h && wptr(h))
            send_msg(h, WM_SETFOCUS, c, 0);
    }
    return o;
}
HWND API GetFocus(void) { return focus; }
HWND API GetActiveWindow(void) { return active; }
/* ruft die GUI oder ein eigenes Programm fuer das Fenster eines anderen? */
static int ff_call(struct wnd FAR *w)
{
    return w->task != cur_task && (cur_task < 0 || px_is(cur_task));
}
HWND API SetActiveWindow(HWND h)
{
    HWND o = active;
    struct wnd FAR *w = wptr(h);
    if (w && ff_call(w))                        /* PROGMAN, TASKMGR holen */
        h = pop_up(h);                          /* ein anderes Programm   */
    if (h != o)                                 /* sonst nichts (R_MSG   */
        activate(h);                            /* "Oben.SetActiveWindow") */
    return o;
}
BOOL API IsWindow(HWND h) { return wptr(h) != 0 || (h && h == desktop); }
/* wie Windows: sichtbar nur mit allen Eltern (WS_VISIBLE die ganze Kette
   hinauf) - PowerPoint fragt die Kinder des eben angelegten, noch
   versteckten Folienfensters ab */
static int vis_all(struct wnd FAR *w);
BOOL API IsWindowVisible(HWND h) { return (h && h == desktop) || vis_all(wptr(h)); }
BOOL API IsWindowEnabled(HWND h) { struct wnd FAR *w = wptr(h); return (h && h == desktop) || (w && w->enabled); }
BOOL API EnableWindow(HWND h, BOOL on)
{
    struct wnd FAR *w = wptr(h);
    BYTE o;
    if (!w) return 0;
    o = w->enabled;
    /* wie Windows 3.1 (R_MSG): beim Sperren WM_CANCELMODE, eigener Fokus
       weg (der eines Kindes bleibt, "Verst.S.sperren"), Capture frei;
       WM_ENABLE bei jedem Wechsel */
    if (!on && o) {
        send_msg(h, 0x001F, 0, 0);              /* WM_CANCELMODE        */
        if ((w = wptr(h)) == 0)
            return 0;
        w->enabled = 0;
        w->style |= WS_DISABLED;
        if (focus == h)
            SetFocus(0);
        if (capture == h)
            ReleaseCapture();
        send_msg(h, 0x000A, 0, 0);              /* WM_ENABLE            */
    } else if (on && !o) {
        w->enabled = 1;
        w->style &= ~WS_DISABLED;
        send_msg(h, 0x000A, 1, 0);
    }
    if ((w = wptr(h)) == 0)
        return !o;
    w->enabled = on ? 1 : 0;
    if (on) w->style &= ~WS_DISABLED; else w->style |= WS_DISABLED;
    if (o != w->enabled && (w->style & WS_CHILD)) {
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;      /* Steuerelement: grau  */
        invalidate(w, 0, 1);
    }                                   /* Hauptfenster: nichts neu (wie
                                           Windows; ein modaler Dialog
                                           zeichnete so sein ganzes Elternfenster
                                           zweimal neu) */
    return !o;
}
/* wie Windows: Kind -> Elternfenster, Popup -> Besitzer, ueberlappendes
   Fenster -> 0 (auch mit Besitzer). MS-Setup rechnet die Lage seiner
   Meldungsdialoge (ohne WS_POPUP) mit ScreenToClient(GetParent(dlg)) um -
   mit dem Besitzer rutschte der Dialog um dessen Titelleiste nach oben */
HWND API GetParent(HWND h)
{
    struct wnd FAR *w = wptr(h);
    return w ? ((w->style & WS_CHILD) ? w->parent :
                (w->style & WS_POPUP) ? w->owner : 0) : 0;
}
BOOL API IsChild(HWND p, HWND h)
{
    struct wnd FAR *w = wptr(h);
    while (w && (w->style & WS_CHILD)) {
        if (w->parent == p) return 1;
        w = wptr(w->parent);
    }
    return 0;
}
HWND API GetDesktopWindow(void) { return desktop; }
HWND API WindowFromPoint(POINT p) { return win_at(p.x, p.y); }

/* Mausfang direkt setzen (DragObject in user2.c), alter Wert zurueck */
HWND cap_set(HWND h)
{
    HWND o = capture;
    capture = h;
    return o;
}
/* nach oben ohne zu aktivieren (Klappliste) */
void wnd_raise(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (w && w->z != zmax)
        w->z = ++zmax; win_gen++;
}

BOOL API BringWindowToTop(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (w && (w->style & WS_CHILD))             /* nur unter Geschwistern, */
        /* mit WM_WINDOWPOSCHANGING und WM_CHILDACTIVATE: so aktiviert
           StarOffice 4.0 ein neues Dokumentfenster (MDI-Kind) */
        return SetWindowPos(h, 0, 0, 0, 0, 0, 3);
    activate(w && ff_call(w) ? pop_up(h) : h);
    return 1;
}
BOOL API IsIconic(HWND h) { struct wnd FAR *w = wptr(h); return w && (w->style & WS_MINIMIZE) != 0; }
BOOL API IsZoomed(HWND h) { struct wnd FAR *w = wptr(h); return w && (w->style & WS_MAXIMIZE) != 0; }
HMENU API GetMenu(HWND h) { struct wnd FAR *w = wptr(h); return w ? w->menu : 0; }
BOOL API SetMenu(HWND h, HMENU m)
{
    struct wnd FAR *w = wptr(h);
    if (!w || (w->style & WS_CHILD))
        return 0;
    w->menu = m;
    wpos_geo(h, 0, 0, 0, 0, 0x37, 0);           /* SWP_FRAMECHANGED, wie  */
    return 1;                                   /* Windows samt WM_SIZE   */
}
void API DrawMenuBar(HWND h) { struct wnd FAR *w = wptr(h); if (w) w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1; }

/* Bildlaufleisten */
static short FAR *sbp(HWND h, short bar)
{
    struct wnd FAR *w = wptr(h);
    if (!w || bar < 0 || bar > 2)
        return 0;
    if (bar == 2)                               /* SB_CTL                */
        return is_sbctl(w) ? w->sb[(w->style & SBS_VERT) != 0] : 0;
    return w->sb[bar];
}
static void sb_redraw(HWND h, short bar)
{
    struct wnd FAR *w = wptr(h);
    RECT r;
    if (!w)
        return;
    if (bar == 2)
        invalidate(w, 0, 0);
    else {                              /* nur der Streifen der Leiste    */
        if (bar == 0)
            rset(&r, w->wr.left, w->cr.bottom, w->wr.right, w->wr.bottom);
        else
            rset(&r, w->cr.right, w->wr.top, w->wr.right, w->wr.bottom);
        nc_part(w, &r);
    }
}
short API SetScrollPos(HWND h, short bar, short pos, BOOL redraw)
{
    short FAR *s = sbp(h, bar), o;
    if (!s) return 0;
    if (sbz_h == h && s == wptr(h)->sb[sbz_v])
        sbz_h = 0;
    o = s[2];
    if (pos < s[0]) pos = s[0];
    if (pos > s[1]) pos = s[1];
    s[2] = pos;
    if (redraw && o != pos) sb_redraw(h, bar);
    return o;
}
/* beim Ziehen die gezogene Lage, bis das Programm SetScrollPos ruft oder
   SB_ENDSCROLL holt */
short API GetScrollPos(HWND h, short bar)
{
    short FAR *s = sbp(h, bar);
    if (sbz_h && sbz_h == h && s && s == wptr(h)->sb[sbz_v])
        return sbz_pos;
    return s ? s[2] : 0;
}
/* intern (EDIT, LISTBOX): nur die Werte, Leiste bleibt wie sie ist */
void sb_setrange(HWND h, short bar, short lo, short hi, BOOL redraw)
{
    short FAR *s = sbp(h, bar);
    if (!s) return;
    if (s[0] != lo || s[1] != hi)       /* Schieber aendert sich: neu     */
        redraw = 1;                     /* (wie Windows; sonst stand er erst
                                           beim naechsten ganzen Neuzeichnen) */
    s[0] = lo; s[1] = hi;
    if (s[2] < lo) s[2] = lo;
    if (s[2] > hi) s[2] = hi;
    if (redraw) sb_redraw(h, bar);
}
/* Leiste eines Fensters ein-/ausblenden (bar 0 waagerecht, 1 senkrecht,
   3 beide): wie Windows ueber WS_HSCROLL/WS_VSCROLL, der Arbeitsbereich
   aendert sich, das Fenster bekommt WM_SIZE */
void sb_show(HWND h, WORD bar, int on)
{
    struct wnd FAR *w = wptr(h);
    DWORD st;
    if (!w || is_sbctl(w))
        return;
    st = w->style;
    if (bar == 0 || bar == 3)
        st = on ? st | WS_HSCROLL : st & ~WS_HSCROLL;
    if (bar == 1 || bar == 3)
        st = on ? st | WS_VSCROLL : st & ~WS_VSCROLL;
    if (st == w->style)
        return;
    if (on && (bar == 0 || bar == 3) && !w->sb[0][0] && !w->sb[0][1])
        w->sb[0][1] = 100;                      /* neue Leiste: 0..100    */
    if (on && (bar == 1 || bar == 3) && !w->sb[1][0] && !w->sb[1][1])
        w->sb[1][1] = 100;
    w->style = st;
    calc_client(w);
    w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    invalidate(w, 0, 1);
    if (w->sized & 1)
        send_msg(h, WM_SIZE, 0, MAKELONG(w->cr.right - w->cr.left, w->cr.bottom - w->cr.top));
}
/* wie Windows: Bereich leer (lo = hi) blendet die Leiste aus, sonst ein */
void API SetScrollRange(HWND h, short bar, short lo, short hi, BOOL redraw)
{
    if (lo > hi)                                /* 3.1 (R_CTL): ungueltig, */
        return;                                 /* bleibt wie es war       */
    sb_setrange(h, bar, lo, hi, redraw);
    if (bar == 0 || bar == 1)
        sb_show(h, bar, lo != hi);
}
void API GetScrollRange(HWND h, short bar, short FAR *lo, short FAR *hi)
{
    short FAR *s = sbp(h, bar);
    *lo = s ? s[0] : 0;
    *hi = s ? s[1] : 0;
}
void API ShowScrollBar(HWND h, WORD bar, BOOL show)
{
    if (bar == 2)                               /* SB_CTL: das Fenster   */
        ShowWindow(h, show ? 5 : 0);
    else
        sb_show(h, bar, show);
}
/* GetSystemMenu: eigenes Systemmenue je Fenster, beim ersten Aufruf mit
   den Standardpunkten angelegt (Word 6 haengt Punkte an und haelt 0 fuer
   Speichermangel); r = TRUE verwirft es */
HMENU API GetSystemMenu(HWND h, BOOL r)
{
    struct wnd FAR *w = wptr(h);
    if (!w || !(w->style & WS_SYSMENU))
        return 0;
    if (r) {
        if (w->sysm)
            DestroyMenu(w->sysm);
        w->sysm = 0;
        return 0;
    }
    if (!w->sysm && (w->sysm = CreatePopupMenu()) != 0)
        sys_fill(w, w->sysm, 0);
    return w->sysm;
}
HWND API GetDlgItem(HWND p, short id)
{
    short i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].parent == p && ww[i].id == (WORD)id)
            return HW(i);
    return 0;
}
LONG API SendDlgItemMessage(HWND p, short id, WORD m, WORD wp, DWORD lp)
{
    return send_msg(GetDlgItem(p, id), m, wp, lp);
}
HWND API SetCapture(HWND h) { HWND o = capture; capture = h; return o; }
void API ReleaseCapture(void) { if (capture) mm_fake = 1; capture = 0; }
HWND API GetCapture(void) { return capture; }
/* Maustasten fuer GetKeyState wie Windows 3.1: der Stand der zuletzt
   abgeholten Mausnachricht, solange noch welche anstehen - sonst der
   jetzige. Access 2.0 haelt den Pfeil seiner Aufklappliste gedrueckt,
   bis GetKeyState die Taste oben meldet, und liest dazwischen die
   Schlange; bei uns war der Klick laengst vorbei (Taste oben), bevor
   Access das Loslassen abgeholt hatte - die Liste klappte nie auf */
static BYTE mkey_sync(void)
{
    struct wtask *k;
    WORD i;
    if (cur_task < 0)
        return mbtn;
    k = &wt[cur_task];
    for (i = k->qh; i != k->qt; i = (i + 1) % NQ)
        if (TQ(k)[i].message >= 0x0200 && TQ(k)[i].message <= 0x0209)
            return mkey;
    return mbtn;
}
/* Menue gewaehlt: Umschalttasten fuer GetKeyState auf jetzt setzen. Die
   Tasten der Menueschleife kommen als MT_KEY/MT_MOUSE, kmsg_lp sah sie
   nie - Umschalt+Datei/Beenden im Programm-Manager (Einstellungen nur
   sichern) wirkte nicht (vom Nutzer erwartet, 18.12.2026) */
void kmsg_sync(void)
{
    WORD sh = kb_shift(0);
    kmsg_lp = (sh & KBDSHIFT_SHIFT ? 0x02000000UL : 0) |
              (sh & KBDSHIFT_CTRL ? 0x04000000UL : 0) |
              (sh & KBDSHIFT_ALT ? 0x20000000UL : 0);
}
short API GetKeyState(short vk)
{
    if (ks_own && ks_own == cur_task + 1)
        return ks_get(vk);
    if (vk == 0x10) return (kmsg_lp & 0x02000000UL) ? 0x8000 : 0;
    if (vk == 0x11) return (kmsg_lp & 0x04000000UL) ? 0x8000 : 0;
    if (vk == 0x12) return (kmsg_lp & 0x20000000UL) ? 0x8000 : 0;
    if (vk == 0x14) return (kb_shift(0) & KBDSHIFT_CAPS) ? 1 : 0;
    if (vk == 1 || vk == 2)
        return (mkey_sync() & vk) ? 0x8000 : 0;
    return (vk >= 0 && vk < 256 && keystate[vk]) ? 0x8000 : 0;
}
/* wie Windows: Bit 15 gedrueckt, Bit 0 seit der letzten Frage gedrueckt
   (Excel 5 fragt die Maustaste so waehrend langer Arbeiten ab) */
short API GetAsyncKeyState(short vk)
{
    if (vk == 1 || vk == 2) {
        BYTE b = (BYTE)vk;
        short r = (mou_now(0) & b) ? (short)0x8000 : 0;
        if (mpress & b)
            r |= 1;
        mpress &= ~b;
        return r;
    }
    return GetKeyState(vk);
}

DWORD API GetTickCount(void) { return ticks() * 10; }
DWORD API GetCurrentTime(void) { return ticks() * 10; }

#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
WORD API GetWindowWord(HWND h, short i)
{
    struct wnd FAR *w = wptr(h);
    if (!w) return 0;
    if (i == -6)                                /* GWW_HINSTANCE: wie   */
        return w->hinst == gui_ds ? w->uhinst : w->hinst; /* uebergeben */
    if (i == -8)                                /* GWW_HWNDPARENT: auch */
        return (w->style & WS_CHILD) ? w->parent : w->owner;  /* Besitzer */
    if (i == -12) return w->id;                 /* GWW_ID               */
    if (i == -16 || i == -14)                   /* Haelften von GWL_STYLE */
        return i == -16 ? LOWORD(w->style) : HIWORD(w->style);
    if (i == -20 || i == -18)                   /* ... GWL_EXSTYLE      */
        return i == -20 ? LOWORD(w->exstyle) : HIWORD(w->exstyle);
    if (i >= 0 && i <= WXN - 2) return (WORD)wx_get(w, i, 2);
    return 0;
}
/* WS_VISIBLE per SetWindowLong/SetWindowWord (Stil) wie Windows: nur
   das Bit, ohne Nachrichten - Access 2.0 versteckt Rahmen und
   Datenbankfenster mit SWP_HIDEWINDOW|SWP_NOREDRAW und macht sie so
   wieder sichtbar; vorher blieben sie unsichtbar */
static void vis_sync(struct wnd FAR *w)
{
    BYTE v = (w->style & WS_VISIBLE) != 0;
    if (v == w->visible)
        return;
    w->visible = v; win_gen++;
    if (v) {
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        invalidate(w, 0, 1);
    } else
        expose(&w->wr);
}
WORD API SetWindowWord(HWND h, short i, WORD v)
{
    struct wnd FAR *w = wptr(h);
    WORD o;
    if (w && i == -6) {                         /* GWW_HINSTANCE: Word 6  */
        o = GetWindowWord(h, -6);               /* legt so die Halde des  */
        w->hinst = v;                           /* Eingabefelds in ein    */
        return o;                               /* eigenes Segment        */
    }
    if (w && i == -12) { o = w->id; w->id = v; return o; }
    if (w && i == -8) {                         /* GWW_HWNDPARENT: neuer  */
        if (w->style & WS_CHILD)                /* Besitzer eines Popups  */
            return w->parent;                   /* (R_US2 "GWW.Eltern.*") */
        o = w->owner;
        w->owner = v != h ? v : 0;
        return o;
    }
    /* Haelften von GWL_STYLE/GWL_EXSTYLE: Programme fuer Windows 3.0
       setzen oft nur das hohe Wort (GWL_STYLE + 2) */
    if (w && (i == -16 || i == -14)) {
        o = i == -16 ? LOWORD(w->style) : HIWORD(w->style);
        cw_gen++;
        w->style = i == -16 ? MAKELONG(v, HIWORD(w->style)) : MAKELONG(LOWORD(w->style), v);
        vis_sync(w);
        return o;
    }
    if (w && (i == -20 || i == -18)) {
        o = i == -20 ? LOWORD(w->exstyle) : HIWORD(w->exstyle);
        w->exstyle = i == -20 ? MAKELONG(v, HIWORD(w->exstyle)) : MAKELONG(LOWORD(w->exstyle), v);
        return o;
    }
    if (!w || i < 0 || i > WXN - 2) return 0;
    o = (WORD)wx_get(w, i, 2);
    wx_set(w, i, 2, v);
    return o;
}
LONG API GetWindowLong(HWND h, short i)
{
    struct wnd FAR *w = wptr(h);
    if (h && h == desktop)
        return i == -4 ? (desk_proc ? (LONG)desk_proc : (LONG)(void __far *)DefWindowProc)
             : i == -16 ? (LONG)desk_style : 0;
    if (!w) return 0;
    if (i == -4) return px_pout((DWORD)w->proc);          /* GWL_WNDPROC          */
    if (i == -16) return w->style;
    if (i == -20) return w->exstyle;
    if (i == -8) return GetWindowWord(h, i);    /* auch als Long gefragt */
    if (i == 4) {                               /* DWL_DLGPROC          */
        DWORD v;
        if (dlg_dwlproc(h, 0, &v))
            return (LONG)v;
    }
    if (i >= 0 && i <= WXN - 4) return (LONG)wx_get(w, i, 4);
    return 0;
}
LONG API SetWindowLong(HWND h, short i, LONG v)
{
    struct wnd FAR *w = wptr(h);
    LONG o;
    if (h && h == desktop) {                    /* merken, wie Windows  */
        o = GetWindowLong(h, i);
        if (i == -4) desk_proc = (WNDPROC)v;
        if (i == -16) desk_style = v;
        return o;
    }
    if (!w) return 0;
    if (i == -4) { o = px_pout((DWORD)w->proc); w->proc = (WNDPROC)px_pin(v); return o; }
    if (i == -16) { o = w->style; w->style = v; cw_gen++; vis_sync(w); return o; }
    if (i == -20) { o = w->exstyle; w->exstyle = v; return o; }
    if (i == -8) return SetWindowWord(h, i, LOWORD(v));
    if (i == 4) {                               /* DWL_DLGPROC          */
        DWORD q = (DWORD)v;
        if (dlg_dwlproc(h, 1, &q))
            return (LONG)q;
    }
    if (i >= 0 && i <= WXN - 4) { o = (LONG)wx_get(w, i, 4); wx_set(w, i, 4, (DWORD)v); return o; }
    return 0;
}
WORD API GetClassWord(HWND h, short i)
{
    struct wnd FAR *w = wptr(h);
    if (h && h == desktop)
        return i == -32 ? 0x8001 : 0;           /* GCW_ATOM: #32769     */
    if (!w || !w->cls) return 0;
    if (i == -32)                               /* GCW_ATOM: wie die     */
        return w->cls == 6 ? 0x8002u : 0xC000u + (w->cls - 1);  /* Griffe von */
    if (i == -10) return cl[w->cls - 1].bg;     /* RegisterClass         */
    if (i == -12) return cl[w->cls - 1].cursor;
    if (i == -14) return cl[w->cls - 1].icon;
    if (i == -16) return cl[w->cls - 1].hinst;
    if (i == -26) return cl[w->cls - 1].style;
    /* windows.h: GCW_CBWNDEXTRA -18, GCW_CBCLSEXTRA -20 (vorher -8/-18;
       PageMaker 5.0 prueft so beim Zeichnen seine Fenster) */
    if (i == -18) return cl[w->cls - 1].cbwnd;  /* GCW_CBWNDEXTRA       */
    if (i == -20) return cl[w->cls - 1].cbcls;  /* GCW_CBCLSEXTRA       */
    if (i >= 0 && i + 2 <= CXN && i + 2 <= cl[w->cls - 1].cbcls)
        return *(WORD FAR *)(cl[w->cls - 1].cx + i);
    return 0;
}
WORD API SetClassWord(HWND h, short i, WORD v)
{
    struct wnd FAR *w = wptr(h);
    WORD o = 0;
    if (!w || !w->cls) return 0;
    if (i == -10) { o = cl[w->cls - 1].bg; cl[w->cls - 1].bg = v; }
    if (i == -12) { o = cl[w->cls - 1].cursor; cl[w->cls - 1].cursor = v; }
    if (i == -14) { o = cl[w->cls - 1].icon; cl[w->cls - 1].icon = v; }
    if (i == -26) { o = cl[w->cls - 1].style; cl[w->cls - 1].style = v; }
    if (i >= 0 && i + 2 <= CXN && i + 2 <= cl[w->cls - 1].cbcls) {
        WORD FAR *q = (WORD FAR *)(cl[w->cls - 1].cx + i);
        o = *q; *q = v;
    }
    return o;
}
LONG API SetClassLong(HWND h, short i, LONG v)
{
    struct wnd FAR *w = wptr(h);
    LONG o;
    if (!w || !w->cls) return 0;
    if (i == -24) {                     /* GCL_WNDPROC                    */
        o = px_pout((DWORD)cl[w->cls - 1].proc);
        cl[w->cls - 1].proc = (WNDPROC)px_pin(v);
        return o;
    }
    if (i >= 0 && i + 4 <= CXN && i + 4 <= cl[w->cls - 1].cbcls) {
        DWORD FAR *q = (DWORD FAR *)(cl[w->cls - 1].cx + i);
        o = *q; *q = v;
        return o;
    }
    return (LONG)SetClassWord(h, i, LOWORD(v));
}
LONG API GetClassLong(HWND h, short i)
{
    struct wnd FAR *w = wptr(h);
    if (!w || !w->cls) return 0;
    if (i == -24) return px_pout((DWORD)cl[w->cls - 1].proc);
    if (i == -8) return (LONG)cl[w->cls - 1].menu;      /* GCL_MENUNAME  */
    if (i >= 0 && i + 4 <= CXN && i + 4 <= cl[w->cls - 1].cbcls)
        return *(LONG FAR *)(cl[w->cls - 1].cx + i);
    return 0;
}
#pragma code_seg("user_TEXT")
short API GetClassName(HWND h, LPSTR s, short n)
{
    struct wnd FAR *w = wptr(h);
    if (h && h == desktop && n > 0) {
        static const char __far dn[] = "#32769";
        fstrncpy(s, dn, n);
        return fstrlen(s);
    }
    if (!w || !w->cls) return 0;
    fstrncpy(s, cl[w->cls - 1].name, n);
    return fstrlen(s);
}

/* SetRect ... IntersectRect, AnsiNext, AnsiPrev: user2.c (Platz) */
/* UnionRect: user2.c (Platz in user_TEXT) */

/* Zeichenketten */
/* lstrcmp/lstrcmpi, AnsiUpper/AnsiLower: user2.c (nach Sprache) */
LPSTR API AnsiNext(LPCSTR s) { return (LPSTR)(*s ? s + 1 : s); }
LPSTR API AnsiPrev(LPCSTR a, LPCSTR s) { return (LPSTR)(s > a ? s - 1 : a); }

/* ---- MessageBox ----------------------------------------------------- */
#pragma code_seg("acq_TEXT")            /* user_TEXT ist voll           */
/* extra[]: 0-3 Text, 5 Nummer fuer Esc/Schliessen (0: keine), 6-7 Symbol,
   8 Ergebnis, 9 Nummer des Knopfs, den die Eingabetaste nimmt - je Fenster,
   damit zwei Programme zugleich fragen koennen */
#define MBE(w)  ((w)->extra[5])
#define MBR(w)  ((w)->extra[8])
#define MBC(w)  ((w)->extra[9])
LPSTR API AnsiUpper(LPSTR s);
HWND API GetNextDlgTabItem(HWND d, HWND c, BOOL prev);
static char mb_up(char c) { return (char)OFFOF(AnsiUpper((LPSTR)MKFP(0, (BYTE)c))); }
/* Knopf d Plaetze weiter (d = 0: Knopf mit Nummer id) wird der aktuelle */
static void mb_cur(HWND h, short d, WORD id)
{
    struct wnd FAR *w = wptr(h);
    HWND o = GetDlgItem(h, MBC(w)), n = d ? GetNextDlgTabItem(h, o, d < 0) : GetDlgItem(h, id);
    if (!n || n == o || !wptr(n))
        return;
    MBC(w) = (BYTE)wptr(n)->id;
    send_msg(o, 0x0404, 0, 1);                  /* BM_SETSTYLE: PUSH     */
    send_msg(n, 0x0404, 1, 1);                  /* DEFPUSH               */
}
static LONG WPROC mb_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return 0;
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        dc_rawfill((HDC)wp, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom, sysc(4));
        return 1;
    }
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        HDC dc = BeginPaint(h, &ps);
        LPCSTR s = *(LPCSTR FAR *)w->extra;
        WORD ic = *(WORD FAR *)(w->extra + 6);
        short y = w->cr.top + 14, n, tx = w->cr.left + (ic ? 64 : 16);
        if (ic)
            DrawIcon(dc, 16, 12, ic);
        while (*s) {
            for (n = 0; s[n] && s[n] != '\n' && s[n] != '\r'; n++)
                ;
            dc_rawtext(dc, tx, y, s, n, sysc(8));
            y += FONT_H;
            s += n;
            if (*s == '\r') s++;
            if (*s == '\n') s++;
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_COMMAND:
        MBR(w) = (BYTE)wp;
        return 0;
    case WM_KEYDOWN:                    /* wie ein Dialog (R_US2 "Meldung.*") */
        if (wp == 0x0D) MBR(w) = MBC(w);
        if (wp == 0x1B) MBR(w) = MBE(w);
        if (wp == 0x09) mb_cur(h, GetKeyState(0x10) < 0 ? -1 : 1, 0);
        if (wp == 0x25 || wp == 0x26) mb_cur(h, -1, 0);
        if (wp == 0x27 || wp == 0x28) mb_cur(h, 1, 0);
        /* Leertaste: drueckt den Knopf */
    case WM_KEYUP:
        if (wp == 0x20)
            send_msg(GetDlgItem(h, MBC(w)), m, wp, lp);
        return 0;
    case WM_CHAR:                       /* Buchstabe hinter dem & des Knopfs */
    case WM_SYSCHAR: {
        WORD i;
        LPCSTR t;
        HWND b;
        char c = mb_up((char)wp);
        for (i = 1; i < 8; i++)
            if ((b = GetDlgItem(h, i)) != 0 && wptr(b))
                for (t = w_text(wptr(b)); *t; t++)
                    if (*t == '&' && mb_up(t[1]) == c)
                        MBR(w) = (BYTE)i;
        return 0;
    }
    case WM_CLOSE:
        MBR(w) = MBE(w);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

static const char *mbt[] = { "OK", "Abbrechen", "Abbruch", "&Wiederholen", "&Ignorieren", "&Ja\0", "&Nein" };

/* Zeilen wie Windows an Wortgrenzen umbrechen, damit das Fenster auf
   den Bildschirm passt (Write meldet einen Satz ueber 90 Zeichen) */
#define MB_TXTN 2048
static WORD mb_sel;                     /* Puffer des letzten Aufrufs, eigenes
                                           Segment; der Aufrufer gibt es frei */
static LPCSTR mb_wrap(LPCSTR t, WORD icon)    /* icon: Platz fuers Symbol */
{
    WORD i = 0, col = 0, sp = 0xFFFF, lim = (SCR_W - 60 - icon) / FONT_W;
    char FAR *o;
    mb_sel = 0;
    if (!t)
        return "";
    if ((mb_sel = seg_new(MB_TXTN)) == 0)
        return t;                       /* ohne Umbruch                  */
    o = (char FAR *)MKFP(mb_sel, 0);
    for (; *t && i < MB_TXTN - 1; t++) {
        char c = *t;
        if (c == '\t') {               /* wie Windows: bis Spalte 8n  */
            do {
                o[i++] = ' ';
                col++;
            } while ((col & 7) && i < MB_TXTN - 1);
            sp = i - 1;
            continue;
        }
        o[i] = c;
        if (c == '\n') {
            col = 0;
            sp = 0xFFFF;
        } else if (c != '\r') {
            if (c == ' ')
                sp = i;
            if (++col > lim && sp != 0xFFFF) {
                o[sp] = '\n';
                col = i - sp;
                sp = 0xFFFF;
            }
        }
        i++;
    }
    o[i] = 0;
    return o;
}
short API MessageBox(HWND owner, LPCSTR text, LPCSTR cap, WORD type)
{
    static const BYTE __far mbi[6][4] = {       /* Knoepfe, Nummer fuer Esc */
        { 1, 0, 0, 1 }, { 1, 2, 0, 2 }, { 3, 4, 5, 0 },
        { 6, 7, 2, 2 }, { 6, 7, 0, 0 }, { 4, 2, 0, 2 } };
    short lines = 1, wmax = 0, n = 0, bw, cx, cy, x, y, i, nb, def, res = 0;
    const BYTE FAR *ids = mbi[(type & 15) < 6 ? type & 15 : 0];
    WORD ts;
    BYTE war = 0;                               /* Besitzer war gesperrt  */
    LPCSTR p;
    HWND h, b;
    struct wnd FAR *w, FAR *ow = wptr(owner);
    MSG msg;
    tr_dump("Aufrufspur vor MessageBox:");
    if (w16_trace && text) {
        static const char __far mbt[] = "MessageBox: ";
        glogfs(mbt, text);
    }
    nb = ids[2] ? 3 : ids[1] ? 2 : 1;
    def = (type >> 8) & 3;                      /* MB_DEFBUTTON2/3        */
    if (def >= nb)
        def = 0;
    text = mb_wrap(text, type & 0x70 ? 48 : 0);
    ts = mb_sel;
    for (p = text; ; p++) {
        if (!*p || *p == '\n') {
            if (n > wmax) wmax = n;
            n = 0;
            if (!*p) break;
            lines++;
        } else if (*p != '\r')
            n++;
    }
    bw = 88;
    cx = wmax * FONT_W + 40;
    if (cx < nb * (bw + 12) + 24) cx = nb * (bw + 12) + 24;
    if (cap && fstrlen(cap) * FONT_W + 60 > cx) cx = fstrlen(cap) * FONT_W + 60;
    if (type & 0x70)                            /* MB_ICON...: Platz links */
        cx += 48;
    if (cx > SCR_W - 20) cx = SCR_W - 20;
    cy = lines * FONT_H + 28 + 40 + CAPH + 6;
    if ((type & 0x70) && lines * FONT_H < 36)
        cy += 36 - lines * FONT_H;
    if (cy > SCR_H)                             /* Knoepfe bleiben zu sehen */
        cy = SCR_H;
    x = (SCR_W - cx) / 2;
    y = (SCR_H - cy) / 2;
    h = CreateWindowEx(0, MKFP(0, 0xC000 + 2), cap ? cap : "Fehler",
                       WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME, x, y, cx, cy,
                       owner, 0, 0, 0);
    w = wptr(h);
    if (!w) {
        if (ts)
            seg_del(ts);
        return 0;
    }
    if (w->task < 0)
        w->task = cur_task;
    *(LPCSTR FAR *)w->extra = text;
    *(WORD FAR *)(w->extra + 6) = (type & 0x70) && (type & 0x70) <= 0x40 ?
        LoadIcon(0, MKFP(0, 32512 + ((type >> 4) & 7))) : 0;  /* IDI_HAND.. */
    MBC(w) = ids[def];
    MBE(w) = ids[3];
    MBR(w) = 0;
    for (i = 0; i < nb; i++) {
        short bx = (cx - 6 - nb * bw - (nb - 1) * 12) / 2 + i * (bw + 12);
        b = CreateWindowEx(0, MKFP(0, 0xC000 + 0), mbt[ids[i] - 1],
                           WS_CHILD | WS_VISIBLE | 0x00010000UL | (i == def ? 1 : 0),
                           bx, w->cr.bottom - w->cr.top - 34, bw, 24, h, ids[i], 0, 0);
        if (wptr(b)) wptr(b)->task = w->task;
    }
    if (ow)
        war = EnableWindow(owner, 0) != 0;
    ShowWindow(h, 1);
    focus = h;
    if (cur_task < 0)                           /* Meldung der GUI selbst: */
        fapi_call(NKD_VIOWIN, VW_FOCUS, 0x7FFF, 0); /* CONHOST laeuft solange
                                                   nicht und gaebe die Tasten
                                                   seines Fensters nicht ab */
    mm_beep(type & 0x70);                       /* wie Windows: Klang zum */
    while ((w = wptr(h)) != 0) {                /* Symbol (WIN.INI [sounds]) */
        if ((res = MBR(w)) != 0)
            break;
        if (focus && focus != h && !capture && wptr(focus) && wptr(focus)->parent == h) {
            mb_cur(h, 0, wptr(focus)->id);      /* Knopf angeklickt und wieder */
            SetFocus(h);                        /* losgelassen: Tasten hierher */
        }
        if (cur_task >= 0) {
            if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
                PostQuitMessage(msg.wParam);
                break;
            }
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        } else {
            user_input();
            user_paint_pending();
            gdi_flush();
            DosSleep(10);
        }
    }
    if (ow && !war)                             /* gesperrt bleibt gesperrt */
        EnableWindow(owner, 1);
    DestroyWindow(h);
    if (ts)
        seg_del(ts);
    if (ow && !war)
        activate(owner);
    return res;
}
#pragma code_seg("user_TEXT")

/* Einstellungen der Systemsteuerung aus WIN.INI wie Windows 3.1: [colors]
   (Namen in der Reihenfolge der COLOR_-Nummern, Wert "R G B"), [windows]
   DoubleClickSpeed, SwapMouseButtons - geschrieben von CONTROL.EXE (eigene
   Systemsteuerung) oder MAIN.CPL. Namen im fernen Segment (DGROUP voll). */
static const char __far colname[] =
    "Scrollbar\0Background\0ActiveTitle\0InactiveTitle\0Menu\0Window\0"
    "WindowFrame\0MenuText\0WindowText\0TitleText\0ActiveBorder\0"
    "InactiveBorder\0AppWorkspace\0Hilight\0HilightText\0ButtonFace\0"
    "ButtonShadow\0GrayText\0ButtonText\0InactiveTitleText\0ButtonHilight\0";
static const char __far k_dbl[] = "DoubleClickSpeed";
static const char __far k_swp[] = "SwapMouseButtons";
static const char __far k_ksp[] = "KeyboardSpeed";
static const char __far k_kdl[] = "KeyboardDelay";
static const char __far k_win[] = "windows";
static const char __far k_col[] = "colors";
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
static void win_ini(void)
{
    static char v[24];
    char *p;
    const char __far *n = colname;
    WORD i, k, c[3];
    for (i = 0; i < 21; i++, n += fstrlen(n) + 1) {
        if (GetProfileString(k_col, n, "", v, sizeof(v)) <= 0)
            continue;
        for (p = v, k = 0; k < 3; k++) {
            while (*p == ' ')
                p++;
            if (*p < '0' || *p > '9')
                break;
            for (c[k] = 0; *p >= '0' && *p <= '9'; p++)
                c[k] = c[k] * 10 + (*p - '0');
        }
        if (k == 3 && c[0] < 256 && c[1] < 256 && c[2] < 256)
            syscol[i] = (DWORD)c[0] | ((DWORD)c[1] << 8) | ((DWORD)c[2] << 16);
    }
    k = GetProfileInt(k_win, k_dbl, 0);
    if (k >= 100 && k <= 2000)
        SetDoubleClickTime(k);
    SwapMouseButton(GetProfileInt(k_win, k_swp, 0) != 0);
    k = GetProfileInt(k_win, k_ksp, 99);        /* Tastatur: 31 = schnell */
    if (k <= 31)
        fapi_call(NKD_KBDRATE, ((GetProfileInt(k_win, k_kdl, 1) & 3) << 5) | (31 - k), 0, 0);
}
static const char __far k_aviwnd[] = "AVIWnd";  /* MCI avivideo */

void user_init(void)
{
    RECT r;
    short i;
    {
        WORD cs_ = seg_new(NCLS * sizeof(struct wcls));
        if (!cs_)
            return;
        cl = MKFP(cs_, 0);
        fmemset((void FAR *)cl, 0, NCLS * sizeof(struct wcls));
    }
    /* Namen in der Schreibweise von Windows (GetClassName): Word 6
       vergleicht sie selbst mit Gross/klein */
    cl[0].used = 1; cl[0].internal = 1; fstrncpy(cl[0].name, "Button", 24);
    cl[0].proc = button_proc; cl[0].bg = 0;
    /* Stil und Fensterbytes wie Windows 3.1 (GetClassInfo, Programme
       bauen Standardklassen nach; Win16-Vergleichstest R_USER) */
    cl[0].style = 0x8B; cl[0].cbwnd = 3;
    cl[1].used = 1; cl[1].internal = 1; fstrncpy(cl[1].name, "Static", 24);
    cl[1].proc = static_proc;
    cl[2].used = 1; cl[2].internal = 1; fstrncpy(cl[2].name, "#MSGBOX", 24);
    cl[2].proc = mb_proc;
    cl[3].used = 1; cl[3].internal = 1; fstrncpy(cl[3].name, "#32768", 24);
    cl[3].proc = menu_pop_proc;
    cl[4].used = 1; cl[4].internal = 1; fstrncpy(cl[4].name, "Edit", 24);
    cl[4].proc = edit_proc; cl[4].style = 0x88;
    cl[5].used = 1; cl[5].internal = 1; fstrncpy(cl[5].name, "#32770", 24);
    cl[5].proc = dlg_proc; cl[5].cbwnd = 30;    /* DLGWINDOWEXTRA        */
    cl[5].style = 0x2808;               /* wie 3.1: SAVEBITS|DBLCLKS|2000h */
    cl[6].used = 1; cl[6].internal = 1; fstrncpy(cl[6].name, "ListBox", 24);
    cl[6].proc = listbox_proc; cl[6].style = 0x88; cl[6].cbwnd = 2;
    cl[7].used = 1; cl[7].internal = 1; fstrncpy(cl[7].name, "MDIClient", 24);
    cl[7].proc = mdi_client_proc;
    cl[8].used = 1; cl[8].internal = 1; fstrncpy(cl[8].name, "ComboBox", 24);
    cl[8].proc = combo_proc;
    cl[9].used = 1; cl[9].internal = 1; fstrncpy(cl[9].name, "ScrollBar", 24);
    cl[9].proc = sbctl_proc;
    /* Klappliste eines Kombifelds: Excel 5 legt sie selbst an (Werkzeug-
       leisten); hier eine gewoehnliche Liste */
    cl[10].used = 1; cl[10].internal = 1; fstrncpy(cl[10].name, "ComboLBox", 24);
    cl[10].proc = listbox_proc;
    /* DDE-Server "PROGMAN" fuer Setup-Programme (ddeprog.c), unsichtbar */
    cl[11].used = 1; cl[11].internal = 1; fstrncpy(cl[11].name, "#DDEPROG", 24);
    cl[11].proc = ddeprog_proc;
    /* Fenster der DDEML-Unterhaltungen (ddeml.c), unsichtbar */
    cl[12].used = 1; cl[12].internal = 1; fstrncpy(cl[12].name, "#DDEML", 24);
    cl[12].proc = ddeml_proc;
    /* Besitzer der Ablage fuer OleSetClipboard (oleclip.c), unsichtbar */
    cl[13].used = 1; cl[13].internal = 1; fstrncpy(cl[13].name, "#OLECLIP", 24);
    cl[13].proc = ole_clip_proc;
    /* eigenes Fenster von MCI avivideo (avi.c), Name wie bei MCIAVI */
    cl[14].used = 1; cl[14].internal = 1; fstrncpy(cl[14].name, k_aviwnd, 24);
    cl[14].proc = avi_wnd_proc; cl[14].style = 3;          /* H/VREDRAW */
    cursor_init();
    for (i = 0; i < 15; i++)                    /* eingebaute: Pfeil,    */
        cl[i].cursor = cursor_sys(i == 4 ? 1 : 0);  /* Edit: I-Balken    */
    win_ini();
    desk_init();
    rset(&r, 0, 0, SCR_W, SCR_H);
    expose(&r);
    user_paint_pending();
    gdi_flush();
}

/* ---- Stufe 1 fuer die osFree-Programme (25.11.2026) ---- */

void API SwitchToThisWindow(HWND h, BOOL restore)
{
    (void)restore;
    if (wptr(h)) {
        ShowWindow(h, 5);                       /* SW_SHOW */
        activate(pop_up(h));
    }
}
/* Symbolgroesse gibt es noch nicht: Schliessen = Verkleinern bleibt aus */
/* minimiert (Windows 3.1, wie Wine CloseWindow): nur oberste Fenster */
void API CloseWindow(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (w && !(w->style & WS_CHILD))
        ShowWindow(h, 6);                       /* SW_MINIMIZE           */
}
BOOL API OpenIcon(HWND h) { return ShowWindow(h, 9); }      /* SW_RESTORE */
/* Symbole (minimierte Kinder von h, oben: Desktop) unten links in
   Reihen anordnen wie wnd_state sie vergibt; Ergebnis Hoehe einer Reihe.
   Die Reihenfolge folgt der Lage auf dem Schirm (unterste Reihe zuerst,
   von links nach rechts) - bis 31.12.2026 dem Platz in der Fenstertabelle,
   eine von Hand gelegte Anordnung ging dabei verloren */
#define NARR 64
WORD API ArrangeIconicWindows(HWND h)
{
    struct wnd FAR *p = h && h != desktop ? wptr(h) : 0;
    short ox = p ? p->cr.left : 0, oy = p ? p->cr.top : 0;
    short pw = p ? p->cr.right - p->cr.left : SCR_W;
    short ph = p ? p->cr.bottom - p->cr.top : SCR_H;
    short i, j, k, n = 0, nx = (pw - 4) / dsk_ic;
    short ord[NARR], ax[NARR], ay[NARR];
    int any = 0;
    if (nx < 1)
        nx = 1;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *o = &ww[i];
        short x, y;
        if (!o->used || !o->visible || !(o->style & WS_MINIMIZE))
            continue;
        if (p ? (!(o->style & WS_CHILD) || o->parent != h)
              : ((o->style & WS_CHILD) || o->internal))
            continue;
        if (n == NARR)
            break;
        x = o->wr.left;                         /* Reihe nach der Mitte  */
        y = (ph - 1 - (o->wr.top - oy + ICH / 2)) / (ICH + 4);
        for (j = n++; j > 0 && (ay[j - 1] > y || (ay[j - 1] == y && ax[j - 1] > x)); j--) {
            ord[j] = ord[j - 1]; ax[j] = ax[j - 1]; ay[j] = ay[j - 1];
        }
        ord[j] = i; ax[j] = x; ay[j] = y;
    }
    for (k = 0; k < n; k++) {
        struct wnd FAR *o = &ww[ord[k]];
        short x = 4 + (k % nx) * dsk_ic;
        short y = ph - (k / nx + 1) * (ICH + 4);
        if (!o->used || !(o->style & WS_MINIMIZE))
            continue;                           /* in WM_MOVE geschlossen */
        if (o->wr.left - ox != x || o->wr.top - oy != y) {
            win_move(o, x, y, ICW, ICH);
            o->need_ncpaint = 1, o->ncsub = 0, pend_any = 1;
            any = 1;
        }
    }
    if (any && p)
        invalidate(p, 0, 1);
    return n ? ICH + 4 : 0;
}

/* Mausstelle und Zeit der zuletzt geholten Nachricht (R_US2 "Pos.gleich") */
DWORD API GetMessagePos(void)
{
    if (cur_task >= 0 && lmsg[cur_task].zeit)
        return lmsg[cur_task].pos;
    return MAKELONG(mpos.x, mpos.y);
}
DWORD API GetMessageTime(void)
{
    if (cur_task >= 0 && lmsg[cur_task].zeit)
        return lmsg[cur_task].zeit;
    return ticks() * 10;
}
void API GetCursorPos(POINT FAR *p)
{
    if (p) mou_now(p);
}
/* auch der Kernel (MOU_SETXY, 6.8): vorher sprang der Zeiger bei der
   naechsten Bewegung an die alte Stelle zurueck */
void API SetCursorPos(short x, short y)
{
    if (x < 0) x = 0;
    if (x >= SCR_W) x = SCR_W - 1;
    if (y < 0) y = 0;
    if (y >= SCR_H) y = SCR_H - 1;
    mou_clip(&x, &y);
    mpos.x = x; mpos.y = y;
    fapi_call(NKD_MOUSHOWPTR, MOU_SETXY, x, y);
    gdi_cursor(x, y);
}

void API AdjustWindowRect(RECT FAR *r, DWORD style, BOOL menu)
{
    static struct wnd t;
    short b;
    t.style = style;
    b = wnd_border(&t);
    r->left -= b; r->right += b;
    r->top -= b; r->bottom += b;
    if ((style & WS_CAPTION) == WS_CAPTION)
        r->top -= CAPH;
    if (menu)
        r->top -= MENUH;
}

/* ---- fuer Write & Co. ---- */
/* SystemParametersInfo, GetCaretBlinkTime: desk.c */
/* Ein Fenster, das selbst oder ueber einen Elternteil unsichtbar ist, hat
   wie unter Windows keinen ungueltigen Bereich (er gilt nur im sichtbaren
   Teil; Vergleich mit Wine bei PowerPoint 4: dort NULLREGION). */
static int vis_all(struct wnd FAR *w)
{
    while (w) {
        if (!w->visible)
            return 0;
        if (!(w->style & WS_CHILD) || !w->parent)
            return 1;
        w = wptr(w->parent);
    }
    return 0;
}
BOOL API GetUpdateRect(HWND h, LPRECT r, BOOL erase)
{
    struct wnd FAR *w = wptr(h);
    if (!w || !w->need_paint || !vis_all(w)) {
        if (r)
            rset(r, 0, 0, 0, 0);
        return 0;
    }
    if (r)
        *r = w->upd;
    if (erase && w->erase) {
        HDC dc = GetDC(h);
        w->erase = 0;
        send_msg(h, WM_ERASEBKGND, dc, 0);
        ReleaseDC(h, dc);
    }
    return 1;
}
/* Client-Bereich (r in Client-Koordinaten, 0 = ganz) um dx/dy Punkte
   verschieben und nur die frei gewordenen Streifen ungueltig machen -> 1.
   Nur wenn der Bereich ganz sichtbar ist, nichts aussteht (sonst muesste
   der ungueltige Bereich mitwandern) und keine Kinder darin liegen; sonst
   0 - der Aufrufer zeichnet alles neu. kids: ScrollWindow ohne Rechteck,
   die Kinder wandern mit. Liegt eines vorher und nachher ganz im Bereich,
   ist sein Bild schon verschoben und es wird nur umgesetzt (B23: das
   Eingabefeld in der Tabelle von Access). Ein Byte-Vielfaches oder nur
   senkrecht geht ueber gdi_scroll, alles andere ueber gdi_move (6.6
   Stufe 2). ws_upd = Huelle der frei gewordenen Streifen (Client). */
int gdi_scroll(short x0, short y0, short x1, short y1, short dx, short dy);
int gdi_move(short x0, short y0, short x1, short y1, short dx, short dy);
RECT __far ws_upd;
int win_scroll(HWND h, short dx, short dy, const RECT FAR *r, int erase, int kids)
{
    struct wnd FAR *w = wptr(h);
    struct clip c;
    RECT s, st;
    short i;
    DWORD cc = 0;
    if (!w || !w->visible || w->need_paint || (!dx && !dy))
        return 0;
    if (r) {
        rset(&s, w->cr.left + r->left, w->cr.top + r->top,
             w->cr.left + r->right, w->cr.top + r->bottom);
        if (s.left < w->cr.left) s.left = w->cr.left;
        if (s.top < w->cr.top) s.top = w->cr.top;
        if (s.right > w->cr.right) s.right = w->cr.right;
        if (s.bottom > w->cr.bottom) s.bottom = w->cr.bottom;
    } else
        s = w->cr;
    if (s.left >= s.right || s.top >= s.bottom ||
        (dx < 0 ? -dx : dx) >= s.right - s.left || (dy < 0 ? -dy : dy) >= s.bottom - s.top)
        return 0;
    if (kids)                           /* Kinder wandern mit: ihr Platz */
        w->style ^= cc = w->style & WS_CLIPCHILDREN;    /* zaehlt mit     */
    clip_window(h, 1, (struct clip FAR *)&c);
    w->style |= cc;
    if (c.n != 1 || c.r[0].left > s.left || c.r[0].top > s.top ||
        c.r[0].right < s.right || c.r[0].bottom < s.bottom)
        return 0;
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *k = &ww[i];
        if (k->used && k->visible && (k->style & WS_CHILD) && k->parent == h) {
            st = k->wr;
            if (kids)
                OffsetRect(&st, dx, dy);
            if ((rover(&k->wr, &s) || rover(&st, &s)) &&
                (!kids || !rin(&k->wr, &s) || !rin(&st, &s) || pend_tree(k)))
                return 0;
        }
    }
    if (!gdi_scroll(s.left, s.top, s.right, s.bottom, dx, dy) &&
        !gdi_move(dx < 0 ? s.left - dx : s.left, dy < 0 ? s.top - dy : s.top,
                  dx > 0 ? s.right - dx : s.right, dy > 0 ? s.bottom - dy : s.bottom, dx, dy))
        return 0;
    OffsetRect(&s, -w->cr.left, -w->cr.top);
    for (i = 0; kids && i < ww_top; i++) {
        struct wnd FAR *k = &ww[i];
        if (!k->used || !(k->style & WS_CHILD) || k->parent != h || (w = wptr(h)) == 0)
            continue;
        st = s;
        OffsetRect(&st, w->cr.left, w->cr.top);
        wm_still = rover(&k->wr, &st) ? HW(i) : 0;
        wpos_geo(HW(i), k->wr.left - w->cr.left + dx, k->wr.top - w->cr.top + dy,
                 0, 0, 0x0015, 0);              /* NOSIZE|NOZORDER|NOACTIVATE */
        wm_still = 0;
    }
    for (i = 0; i < 2; i++) {           /* senkrechter, waagerechter Streifen */
        st = s;
        if (!i) {
            if (!dy) continue;
            if (dy < 0) st.top = s.bottom + dy; else st.bottom = s.top + dy;
        } else {
            if (!dx) continue;
            if (dx < 0) st.left = s.right + dx; else st.right = s.left + dx;
        }
        if (!i || !dy)
            ws_upd = st;
        else
            UnionRect(&ws_upd, &ws_upd, &st);
        InvalidateRect(h, &st, erase);
    }
    return 1;
}

short API GetClipBox(HDC h, LPRECT r);
void  API SetRectRgn(WORD h, short l, short t, short r, short b);
int gdi_dcscroll(HDC h, short dx, short dy, const RECT FAR *s, RECT FAR *a);
int gdi_memscroll(HDC h, short dx, short dy, const RECT FAR *s, const RECT FAR *c);
/* ScrollDC: verschiebt die Bits (gdi_dcscroll, 6.6 Stufe 2) und meldet in
   rgn und upd, was neu zu zeichnen ist - die frei gewordenen Streifen.
   Geht das nicht (verdeckt, Abbildungsmodus, Speicher-DC), bleiben die
   Bits stehen und der ganze Bereich (scr und clip geschnitten) gilt als
   neu. Excel blaettert damit und zeichnet nur, was dort steht (vorher
   blieb rgn leer: die Tabelle blieb nach jedem Blaettern leer) */
BOOL API ScrollDC(HDC dc, short dx, short dy, const RECT FAR *scr,
                  const RECT FAR *clip, WORD rgn, LPRECT upd)
{
    RECT a, s, b;
    if (scr)
        a = *scr;
    else if (!GetClipBox(dc, &a))
        return 0;
    s = a;
    if (clip) {
        if (clip->left > a.left) a.left = clip->left;
        if (clip->top > a.top) a.top = clip->top;
        if (clip->right < a.right) a.right = clip->right;
        if (clip->bottom < a.bottom) a.bottom = clip->bottom;
    }
    if (!clip)                                  /* ohne Clip: ganzer DC */
        rset(&b, -32000, -32000, 32000, 32000);
    if (!gdi_memscroll(dc, dx, dy, &s, clip ? clip : &b))
        gdi_dcscroll(dc, dx, dy, &s, &a);
    if (rgn)
        SetRectRgn(rgn, a.left, a.top, a.right, a.bottom);
    if (upd)
        *upd = a;
    return 1;
}

/* ---- fuer Excel/Word (Office 4.x) ---------------------------------- */
HWND API FindWindow(LPCSTR cls, LPCSTR title)
{
    short i, b = -1;                            /* das vorderste (Windows) */
    for (i = 0; i < ww_top; i++) {
        struct wnd FAR *w = &ww[i];
        if (!w->used || (w->style & WS_CHILD) || (b >= 0 && w->z < ww[b].z))
            continue;
        if (cls && (SELOF(cls) ? (!w->cls || fstricmp(cl[w->cls - 1].name, cls))
                               : w->cls != OFFOF(cls) - 0xC000 + 1))
            continue;
        if (title && SELOF(title) && fstricmp(w_text(w), title))
            continue;
        b = i;
    }
    return b >= 0 ? HW(b) : 0;
}
/* neues Elternfenster: Lage bleibt auf dem Bildschirm gleich */
HWND API SetParent(HWND h, HWND np)
{
    struct wnd FAR *w = wptr(h), FAR *p = wptr(np), FAR *o;
    HWND old;
    short x, y;
    if (!w)
        return 0;
    /* Antwort: altes Elternfenster, bei obersten der Desktop (wie
       Windows, win16test window.c) */
    old = (w->style & WS_CHILD) && w->parent ? w->parent : desktop;
    x = w->wr.left;
    y = w->wr.top;
    w->parent = np;
    /* wie Windows: mit Elternfenster ist es ein Kind (Lage und Beschneidung
       im Elternfenster), auch wenn der Stil noch WS_POPUP sagt; ohne wird
       es ein oberstes. PowerPoint legt seine Symbolleisten als Popup-
       Dialoge an und haengt sie so ein - sie lagen sonst oben links auf
       dem Bildschirm ueber der Titelleiste */
    if (p && np != desktop) {
        w->style = (w->style & ~0x80000000UL) | WS_CHILD;
        w->sized &= ~DESK_KID;
    } else if (!np || np == desktop) {
        if (w->style & WS_CHILD)        /* Kind des Desktops (no_act)     */
            w->sized |= DESK_KID;
        w->style &= ~WS_CHILD;
    }
    win_gen++;
    if (p && (w->style & WS_CHILD)) {
        x -= p->cr.left;
        y -= p->cr.top;
    }
    o = wptr(h);
    {
        RECT was = w->wr;
        win_move(o, x, y, w->wr.right - w->wr.left, w->wr.bottom - w->wr.top);
        /* alte Flaeche neu zeichnen: Excel 5 haengt nach In-Place seine
           Leisten aus dem Word-Rahmen zurueck an das unsichtbare
           Hauptfenster; die Stelle blieb grau (Lage gleich, also zeichnete
           win_move nichts) */
        if (w->visible && old != np)
            expose(&was);
    }
    return old;
}
HWND API GetTopWindow(HWND h)
{
    HWND API GetWindow(HWND h, WORD cmd);
    return h ? GetWindow(h, 5) : GetWindow(GetDesktopWindow(), 5);
}

