/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MDI wie Windows 3.x (Klasse MDICLIENT, DefFrameProc,
 * DefMDIChildProc). Eigener Code; Verhalten nach der Windows-Doku.
 *
 * Ein MDI-Client verwaltet seine Kindfenster: Anlegen ueber WM_MDICREATE
 * (Kind mit Titel, Rahmen, Systemfeld), Aktivieren (Titelfarbe, oben in
 * der Reihenfolge), Liste im "Fenster"-Menue (Kennungen ab idFirstChild),
 * Ueberlappend/Nebeneinander, Vollbild im Client.
 */
#include "gui.h"

struct paintst { HDC hdc; BOOL erase; RECT rc; BOOL res, inc; BYTE rgb[16]; };
BOOL API RemoveMenu(HMENU h, WORD pos, WORD fl);
BOOL API InsertMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s);
WORD API GetMenuState(HMENU h, WORD id, WORD fl);
HMENU API GetSystemMenu(HWND h, BOOL r);
BOOL API AppendMenu(HMENU h, WORD fl, WORD id, LPCSTR s);
WORD API ArrangeIconicWindows(HWND h);
BOOL API IsIconic(HWND h);
BOOL API IsZoomed(HWND h);
BOOL API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD f);
BOOL API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep);
void minmax(struct wnd FAR *w);         /* user.c: Ergebnis in mmc       */
extern POINT __far mmc[5];
void API OffsetRect(LPRECT r, short x, short y);
HMENU API GetMenu(HWND h);
BOOL API SetMenu(HWND h, HMENU m);
void API DrawMenuBar(HWND h);

#define WM_CREATE        0x0001
#define WM_SIZE          0x0005
#define WM_SETFOCUS      0x0007
#define WM_PAINT         0x000F
#define WM_CLOSE         0x0010
#define WM_ERASEBKGND    0x0014
#define WM_CHILDACTIVATE 0x0022
#define WM_COMMAND       0x0111
#define WM_SYSCOMMAND    0x0112
#define WM_MDICREATE     0x0220
#define WM_MDIDESTROY    0x0221
#define WM_MDIACTIVATE   0x0222
#define WM_MDIRESTORE    0x0223
#define WM_MDINEXT       0x0224
#define WM_MDIMAXIMIZE   0x0225
#define WM_MDITILE       0x0226
#define WM_MDICASCADE    0x0227
#define WM_MDIICONARRANGE 0x0228
#define WM_MDIGETACTIVE  0x0229
#define WM_MDISETMENU    0x0230
#define SC_CLOSE         0xF060
#define SC_NEXTWINDOW    0xF040

#define NMDI   4
#define NMDIC  24                       /* Kinder je Client              */
static struct mdi {
    HWND client, act;
    HMENU wmenu;
    WORD first;
    BYTE maxed, nlist;
    BYTE titled;                        /* Rahmentitel mit " - [Kind]"    */
    HMENU mbar;                         /* Leiste mit Systemfeld/Knopf    */
    BYTE sbok;                          /* Leisten erlaubt: WS_H/VSCROLL beim Anlegen (Bit 0/1) */
    RECT rest;                          /* vor dem Vollbild (Client-Koord.) */
    HWND kid[NMDIC];                    /* Reihenfolge des Anlegens       */
} md[NMDI];

static struct mdi *mdp(HWND client)
{
    short i;
    for (i = 0; i < NMDI; i++)
        if (md[i].client == client && client)
            return &md[i];
    return 0;
}
static struct mdi *mdp_kid(HWND kid)
{
    struct wnd FAR *w = wptr(kid);
    return w ? mdp(w->parent) : 0;
}

/* aktives MDI-Kind? (USER: Titelfarbe) */
int mdi_kid_active(HWND h)
{
    struct mdi *m = mdp_kid(h);
    return m && m->act == h;
}
int mdi_is_kid(HWND h)
{
    return mdp_kid(h) != 0;
}
/* maximiertes Kind nach neuer Clientgroesse: Rahmen und Titel bleiben
   aus dem Bild (WM_GETMINMAXINFO wie beim Maximieren) - WordPerfect 6.0
   zeigte sonst einen zweiten Titel */
static void mdi_fit(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return;
    minmax(w);
    MoveWindow(h, mmc[2].x, mmc[2].y, mmc[1].x, mmc[1].y, 1);
}

/* Maximiertes Kind wie Windows 3.1 (R_MSG MDI3): Systemmenue des Kindes
   als erster Eintrag (MF_POPUP|MF_BITMAP) und SC_RESTORE als letzter
   (MF_BITMAP|MF_HELP, rechtsbuendig) in der Menueleiste des Rahmens;
   menu.c zeichnet beide als Systemfeld bzw. Knopf */
static void mdi_bar(struct mdi *m, HWND f)
{
    struct wnd FAR *k = wptr(m->act);
    HMENU mb = GetMenu(f), sm;
    if (m->mbar) {                              /* alten Stand weg        */
        if (GetMenuState(m->mbar, 0, 0x0400) != 0xFFFF &&
            (GetMenuState(m->mbar, 0, 0x0400) & 0x14) == 0x14)
            RemoveMenu(m->mbar, 0, 0x0400);     /* MF_BYPOSITION          */
        RemoveMenu(m->mbar, 0xF120, 0);         /* SC_RESTORE             */
        if (m->mbar == mb && !m->maxed)
            DrawMenuBar(f);
        m->mbar = 0;
    }
    if (m->maxed && mb && k && k->visible && (k->style & 0x00080000UL) &&
        (sm = GetSystemMenu(m->act, 0)) != 0) {
        InsertMenu(mb, 0, 0x0400 | 0x0010 | 0x0004, sm, (LPCSTR)1L);
        AppendMenu(mb, 0x4000 | 0x0004, 0xF120, (LPCSTR)2L);
        m->mbar = mb;
        DrawMenuBar(f);
    }
}

/* Rahmentitel wie Windows 3.1 (R_MSG MDI2.max.Rahmentitel, MULTIPAD):
   bei maximiertem aktivem Kind "Rahmen - [Kind]", sonst nur "Rahmen" */
static char __far mt[84];
static BYTE mt_on;                      /* der eigene SetWindowText laeuft */
static HWND mdi_text(struct mdi *m)     /* -> Rahmen                      */
{
    struct wnd FAR *c = wptr(m->client), FAR *f, FAR *k = wptr(m->act);
    short n, i;
    if (!c || (f = wptr(c->parent)) == 0 || !(c->style & 0x40000000UL))
        return 0;
    fstrncpy(mt, w_text(f), 44);
    n = fstrlen(mt);
    if (m->titled)                              /* eigenen Zusatz weg     */
        for (i = n - 1; i >= 0; i--)
            if (mt[i] == ' ' && mt[i + 1] == '-' && mt[i + 2] == ' ' && mt[i + 3] == '[') {
                mt[i] = 0;
                n = i;
                break;
            }
    m->titled = 0;
    if (m->maxed && k && k->visible) {
        mt[n] = ' '; mt[n + 1] = '-'; mt[n + 2] = ' '; mt[n + 3] = '[';
        fstrncpy(mt + n + 4, w_text(k), 36);
        n = fstrlen(mt);
        mt[n] = ']'; mt[n + 1] = 0;
        m->titled = 1;
    }
    if (fstrcmp(mt, w_text(f))) {
        mt_on = 1;
        SetWindowText(c->parent, mt);
        mt_on = 0;
    }
    return c->parent;
}
static void mdi_title(struct mdi *m)
{
    HWND f = mdi_text(m);
    if (f)
        mdi_bar(m, f);
}

/* Liste der Kinder im Fenster-Menue: Trennstrich + "&1 Titel" ... */
static void mdi_menu(struct mdi *m)
{
    short i, k = 0;
    static char t[72];
    mdi_title(m);
    if (!m->wmenu)
        return;
    for (i = 0; i < m->nlist + 1; i++)          /* alte Eintraege weg     */
        RemoveMenu(m->wmenu, m->first + i, 0);
    if (m->nlist)
        RemoveMenu(m->wmenu, m->first - 1, 0);  /* Trennstrich            */
    m->nlist = 0;
    for (i = 0; i < NMDIC; i++)
        if (m->kid[i] && wptr(m->kid[i]))
            k++;
    if (!k)
        return;
    AppendMenu(m->wmenu, 0x0800, m->first - 1, 0);       /* MF_SEPARATOR */
    k = 0;
    for (i = 0; i < NMDIC && k < 9; i++) {
        struct wnd FAR *w = wptr(m->kid[i]);
        if (!w)
            continue;
        t[0] = '&'; t[1] = (char)('1' + k); t[2] = ' ';
        fstrncpy(t + 3, w_text(w), sizeof(t) - 3);
        AppendMenu(m->wmenu, m->act == m->kid[i] ? 0x0008 : 0, m->first + k, t);
        k++;
    }
    m->nlist = (BYTE)k;
}

HWND API GetActiveWindow(void);
/* Kind, das WM_MDIDESTROY gerade zerstoert: Nachrichten beim Verstecken
   (WM_CHILDACTIVATE) machten es sonst wieder zum aktiven, und das Programm
   bekam danach ueber WM_MDIGETACTIVE ein Fenster, das es nicht mehr gibt
   (MFC 4: Absturz beim Schliessen des letzten Fensters) */
static HWND __far mdi_dead;
/* Tastatur zum aktiven Kind h. Ein Symbol nimmt keinen Fokus an (foc_off):
   dann bekommt ihn der Client, der die Tasten weitergibt - sonst blieb er
   beim vorigen Kind, und die Eingabetaste startete im Programm-Manager ein
   Programm der vorher aktiven Gruppe (31.12.2026) */
static void mdi_foc(struct mdi *m, HWND h)
{
    SetFocus(IsIconic(h) ? m->client : h);
}
static void mdi_act(struct mdi *m, HWND h)
{
    HWND o = m->act;
    struct wnd FAR *w = wptr(h), FAR *ow = wptr(o);
    if (!w || h == mdi_dead)                    /* wird gerade zerstoert  */
        return;
    if (o != h) {
        m->act = h;
        if (ow) {
            ow->need_ncpaint = 1, ow->ncsub = 0, pend_any = 1;
            send_msg(o, WM_MDIACTIVATE, 0, MAKELONG(h, o));
        }
        /* war das alte Kind maximiert, wird es das neue (auch ein noch
           unsichtbares) und das alte normal, vor WM_MDIACTIVATE(1) - so
           gemessen in Windows 3.11 mit StarOffice 4.0 */
        if (m->maxed && ow && IsZoomed(o)) {
            ShowWindow(h, 3);
            ShowWindow(o, 4);
            if ((w = wptr(h)) == 0 || m->act != h)
                return;
        }
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
        send_msg(h, WM_MDIACTIVATE, 1, MAKELONG(h, o));
        mdi_menu(m);
    }
    SetWindowPos(h, 0, 0, 0, 0, 0, 0x13);       /* USER: Geschwister-Rang */
    /* Fokus nur, solange nicht ein anderes Programm vorn ist (Windows: nur
       bei aktivem Rahmen): sonst holte ein neues MDI-Kind das Hauptfenster
       nach vorn. Programme legte die Gruppe des Office-Setups an und
       verdeckte dessen letzten Dialog ("Windows neu starten") */
    ow = wptr(GetActiveWindow());
    w = wptr(h);
    if (!ow || !w || ow->task == w->task)
        mdi_foc(m, h);
}

/* Klick auf ein Kind (user.c): wie Windows ohne WM_MDIACTIVATE an den
   Client - der kann unterklasst sein. Ist das Kind schon aktiv und hat
   der Fokus darin, bleibt alles, wie es ist (Windows 3.1 aktiviert dann
   nichts und setzt keinen Fokus). Access 2.0 hielt das SetFocus auf das
   Formular fuer ein Verlassen des Feldes und warf den Klick weg: keine
   Aufklappliste, kein Feldwechsel mit der Maus. */
void mdi_click_act(HWND kid)
{
    struct mdi *m = mdp_kid(kid);
    HWND f = GetFocus();
    if (!m || !wptr(kid))
        return;
    if (m->act == kid && f && (f == kid || IsChild(kid, f)))
        return;
    mdi_act(m, kid);
}

/* Fenster-Menue-Eintrag Nr. n -> Kind */
static HWND mdi_nth(struct mdi *m, WORD n)
{
    short i, k = 0;
    for (i = 0; i < NMDIC; i++)
        if (m->kid[i] && wptr(m->kid[i])) {
            if (k == n)
                return m->kid[i];
            k++;
        }
    return 0;
}

/* Nebeneinander/Ueberlappend: nur offene Fenster, verkleinerte bleiben
   Symbole am unteren Rand (wie Windows 3.1; vorher bekamen auch sie die
   Fenstergroesse, im Programm-Manager gefunden, 25.12.2026) */
static void mdi_arrange(struct mdi *m, int tile)
{
    struct wnd FAR *c = wptr(m->client);
    short i, ic = 0, n = 0, k = 0, cw, ch, rows, cols, x = 0, y = 0;
    if (!c)
        return;
    cw = c->cr.right - c->cr.left;
    ch = c->cr.bottom - c->cr.top;
    for (i = 0; i < NMDIC; i++)
        if (m->kid[i] && wptr(m->kid[i])) {
            if (IsIconic(m->kid[i]))
                ic = 1;
            else
                n++;
        }
    if (ic) {                           /* Platz fuer die Symbole unten  */
        ArrangeIconicWindows(m->client);
        for (i = 0; i < NMDIC; i++) {   /* bis an das oberste Symbol     */
            struct wnd FAR *q = m->kid[i] ? wptr(m->kid[i]) : 0;
            if (q && IsIconic(m->kid[i]) && q->wr.top - c->cr.top > 100 &&
                q->wr.top - c->cr.top < ch)
                ch = q->wr.top - c->cr.top;
        }
    }
    if (!n)
        return;
    m->maxed = 0;
    mdi_title(m);
    if (tile) {
        for (cols = 1; cols * cols < n; cols++)
            ;
        rows = (n + cols - 1) / cols;
        for (i = 0; i < NMDIC; i++) {
            if (!m->kid[i] || !wptr(m->kid[i]) || IsIconic(m->kid[i]))
                continue;
            x = (k % cols) * (cw / cols);
            y = (k / cols) * (ch / rows);
            MoveWindow(m->kid[i], x, y, cw / cols, ch / rows, 1);
            k++;
        }
    } else {
        for (i = 0; i < NMDIC; i++) {
            if (!m->kid[i] || !wptr(m->kid[i]) || IsIconic(m->kid[i]))
                continue;
            MoveWindow(m->kid[i], x, y, cw * 2 / 3, ch * 2 / 3, 1);
            x += CAPH + 4; y += CAPH + 4;
            if (x > cw / 3 || y > ch / 3)
                x = y = 0;
        }
        if (m->act)
            mdi_act(m, m->act);
    }
}


/* Bildlaufleisten des Clients nur, wenn ein Kind ueber den Rand ragt
   (wie CalcChildScroll unter Windows); Stelle immer 0 = jetzige Sicht,
   Bereich = Vereinigung aus Kindern und Client */
void sb_setrange(HWND h, short bar, short lo, short hi, BOOL redraw);
short API SetScrollPos(HWND h, short bar, short pos, BOOL redraw);
void API ScrollWindow(HWND h, short dx, short dy, const RECT FAR *r, const RECT FAR *clip);
void mdi_calcscroll(HWND client)
{
    static BYTE busy;
    struct wnd FAR *c = wptr(client);
    struct mdi *m = mdp(client);
    short i, k, l, t, r, b, cw, ch;
    int any, nh, nv, mx;
    if (busy || !c || !m)
        return;
    busy = 1;
    for (k = 0; k < 2; k++) {                   /* eine Leiste verkleinert den Client */
        cw = c->cr.right - c->cr.left;
        ch = c->cr.bottom - c->cr.top;
        l = t = 0; r = cw; b = ch; any = 0; mx = m->maxed;
        for (i = 0; i < ww_top; i++) {
            struct wnd FAR *o = &ww[i];
            if (!o->used || !o->visible || o->parent != client || !(o->style & 0x40000000UL))
                continue;
            any = 1;
            if (o->style & 0x01000000UL)        /* WS_MAXIMIZE: auch ohne */
                mx = 1;                         /* WM_MDIMAXIMIZE (1-2-3) */
            if (o->wr.left - c->cr.left < l) l = o->wr.left - c->cr.left;
            if (o->wr.top - c->cr.top < t) t = o->wr.top - c->cr.top;
            if (o->wr.right - c->cr.left > r) r = o->wr.right - c->cr.left;
            if (o->wr.bottom - c->cr.top > b) b = o->wr.bottom - c->cr.top;
        }
        nh = any && !mx && (m->sbok & 1) && (l < 0 || r > cw);
        nv = any && !mx && (m->sbok & 2) && (t < 0 || b > ch);
        if (nh) {
            sb_setrange(client, 0, l, r - cw, 0);
            SetScrollPos(client, 0, 0, 1);
        }
        if (nv) {
            sb_setrange(client, 1, t, b - ch, 0);
            SetScrollPos(client, 1, 0, 1);
        }
        sb_show(client, 0, nh);
        sb_show(client, 1, nv);
    }
    busy = 0;
}
void API CalcChildScroll(HWND h, WORD sb)
{
    (void)sb;
    mdi_calcscroll(h);
}
static void mdi_scroll(HWND h, int v, WORD code, short pos)
{
    struct wnd FAR *w = wptr(h);
    short lo = w ? w->sb[v][0] : 0, hi = w ? w->sb[v][1] : 0, d = 0;
    short pg = w ? (v ? w->cr.bottom - w->cr.top : w->cr.right - w->cr.left) : 0;
    switch (code) {
    case 0: d = -16; break;                     /* SB_LINEUP             */
    case 1: d = 16; break;
    case 2: d = -pg; break;                     /* SB_PAGEUP             */
    case 3: d = pg; break;
    case 4: case 5: d = pos; break;             /* SB_THUMBPOSITION/TRACK */
    case 6: d = lo; break;                      /* SB_TOP                */
    case 7: d = hi; break;
    default: return;
    }
    if (d < lo) d = lo;
    if (d > hi) d = hi;
    if (!d)
        return;
    ScrollWindow(h, v ? 0 : -d, v ? -d : 0, 0, 0);
    mdi_calcscroll(h);
}

LONG WPROC mdi_client_proc(HWND h, WORD msg, WORD wp, DWORD lp)
{
    struct mdi *m = mdp(h);
    struct wnd FAR *w = wptr(h);
    short i;
    switch (msg) {
    case WM_CREATE: {
        /* CREATESTRUCT: lpCreateParams -> CLIENTCREATESTRUCT {hWindowMenu, idFirstChild} */
        WORD FAR *ccs = *(WORD FAR * FAR *)lp;
        for (i = 0; i < NMDI && md[i].client; i++)
            ;
        if (i == NMDI)
            return -1;
        m = &md[i];
        fmemset((void FAR *)m, 0, sizeof(*m));
        m->client = h;
        if (ccs) {
            m->wmenu = ccs[0];
            m->first = ccs[1];
        }
        if (!m->first)
            m->first = 0x7F00;
        if (w)                                  /* wie Windows 3.1 (R_MSG */
            m->sbok = (BYTE)((w->style & 0x00100000UL ? 1 : 0) |   /* "MDI2.*"): */
                             (w->style & 0x00200000UL ? 2 : 0));   /* nur mit Stil */
        sb_show(h, 3, 0);                       /* Leisten erst bei Bedarf */
        return 0;
    }
    case 0x0114:                                /* WM_HSCROLL            */
    case 0x0115:                                /* WM_VSCROLL            */
        mdi_scroll(h, msg == 0x0115, wp, LOWORD(lp));
        return 0;
    case 0x0002:                                /* WM_DESTROY            */
        if (m)
            m->client = 0;
        return 0;
    /* Grund wie Windows beim Loeschen, nicht erst in WM_PAINT: OWL
       (Borland C++ 4.52) behandelt WM_PAINT selbst und reicht nur
       WM_ERASEBKGND weiter - Dialoge blieben dort stehen              */
    case WM_ERASEBKGND:
        if (w)
            dc_rawfill((HDC)wp, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom,
                       rgb2c(GetSysColor_c(12)));      /* APPWORKSPACE */
        return 1;
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        BeginPaint(h, (void FAR *)&ps);
        EndPaint(h, (void FAR *)&ps);
        return 0;
    }
    case WM_SIZE:
        if (m && m->maxed && m->act)
            mdi_fit(m->act);
        mdi_calcscroll(h);
        return 0;
    case WM_MDICREATE: {
        /* MDICREATESTRUCT: szClass, szTitle, hOwner, x, y, cx, cy, style, lParam */
        const BYTE FAR *c = (const BYTE FAR *)lp;
        LPCSTR cls = *(LPCSTR FAR *)c, tit = *(LPCSTR FAR *)(c + 4);
        WORD own = *(WORD FAR *)(c + 8);
        short x = *(short FAR *)(c + 10), y = *(short FAR *)(c + 12);
        short cx = *(short FAR *)(c + 14), cy = *(short FAR *)(c + 16);
        DWORD st = *(DWORD FAR *)(c + 18);
        HWND k;
        short n = 0;
        if (!m)
            return 0;
        for (i = 0; i < NMDIC; i++)
            if (m->kid[i] && wptr(m->kid[i]))
                n++;
        /* Breite und Hoehe je fuer sich, auch 0 = Vorgabe (wie Windows; die
           Visual Workbench von Visual C++ 1.5 gibt nur cy = 8000h) */
        if (x == (short)0x8000 || cx == (short)0x8000 || cy == (short)0x8000 ||
            !cx || !cy) {
            struct wnd FAR *cw = w;
            short W = cw ? cw->cr.right - cw->cr.left : 400;
            short H = cw ? cw->cr.bottom - cw->cr.top : 300;
            if (x == (short)0x8000) { x = (n % 6) * (CAPH + 4); y = x; }
            if (cx == (short)0x8000 || !cx) cx = W * 2 / 3;
            if (cy == (short)0x8000 || !cy) cy = H * 2 / 3;
        }
        for (i = 0; i < NMDIC && m->kid[i] && wptr(m->kid[i]); i++)
            ;
        if (i == NMDIC)
            return 0;
        /* MDIS_ALLCHILDSTYLES (Bit 0 des Clients): der Stil gilt, wie er ist,
           und ohne WS_VISIBLE wird das Kind weder gezeigt noch aktiviert -
           das macht das Programm selbst (StarOffice 4.0; vorher bekam sein
           halb angelegtes Fensterobjekt WM_MDIACTIVATE und stuerzte ab) */
        k = CreateWindowEx(0, cls, tit,
                           w && (w->style & 1) ? st | 0x44000000UL :
                           st | 0x40000000UL | 0x00C00000UL | 0x00080000UL |
                           0x00040000UL | 0x00020000UL | 0x00010000UL,
                           x, y, cx, cy, h, m->first + i, own, (LPVOID)lp);
        if (!k)
            return 0;
        m->kid[i] = k;
        if (w && (w->style & 1) && !(st & 0x10000000UL)) {
            mdi_menu(m);
            return k;
        }
        if (st & 0x01000000UL)                  /* WS_MAXIMIZE: gilt als */
            m->maxed = 1;                       /* maximiert (Windows)   */
        else if (m->maxed) {                    /* ohne: das alte Kind    */
            m->maxed = 0;                       /* geht zurueck wie in    */
            if (m->act && IsZoomed(m->act))     /* Windows (R_MSG MDI3)   */
                ShowWindow(m->act, 4);
        }
        ShowWindow(k, m->maxed ? 3 : 1);
        mdi_act(m, k);
        mdi_menu(m);
        mdi_calcscroll(h);
        return k;
    }
    case WM_MDIDESTROY: {
        HWND k = wp;
        if (!m)
            return 0;
        for (i = 0; i < NMDIC; i++)
            if (m->kid[i] == k)
                m->kid[i] = 0;
        /* das aktive Kind geht: erst wird das naechste aktiv (WM_MDIACTIVATE
           an beide, Fokus), ohne ein naechstes nimmt der Client den Fokus.
           Sonst bekam das Fenster WM_SETFOCUS erst nach seinem WM_DESTROY,
           wenn die Kinder gehen (News Xpress: Absturz, 26.12.2026; Folge
           wie Wine)                                                      */
        for (i = NMDIC - 1; m->act == k && i >= 0; i--)
            if (m->kid[i] && (w = wptr(m->kid[i])) != 0 && w->visible)
                mdi_act(m, m->kid[i]);
        if (m->act == k && GetFocus() && IsChild(k, GetFocus()))
            SetFocus(h);
        if (m->act == k) {
            m->act = 0;
            m->maxed = 0;
        }
        {
            HWND od = mdi_dead;
            mdi_dead = k;
            DestroyWindow(k);
            mdi_dead = od;
        }
        mdi_calcscroll(h);
        for (i = NMDIC - 1; i >= 0; i--)        /* oberstes noch da       */
            if (m->kid[i] && wptr(m->kid[i])) {
                mdi_act(m, m->kid[i]);
                break;
            }
        mdi_menu(m);
        return 0;
    }
    case 0x0100:                                /* WM_KEYDOWN: das aktive */
    case 0x0104:                                /* Kind ist ein Symbol    */
        if (m && m->act && IsIconic(m->act)) {
            if (msg == 0x0100 && wp == 0x0D) {  /* Eingabe oeffnet es     */
                send_msg(m->act, WM_SYSCOMMAND, 0xF120, 0);
                return 0;
            }
            if ((msg == 0x0100 || wp == 0x0D) && px_is(wptr(m->act)->task))
                return send_msg(m->act, msg, wp, lp);   /* Strg+F6, Entf  */
        }
        break;
    case WM_MDIACTIVATE:
        if (m && wptr(wp))
            mdi_act(m, wp);
        return 0;
    case WM_MDIGETACTIVE:
        return m ? MAKELONG(m->act, m->maxed) : 0;
    case WM_MDINEXT: {
        short cur = -1, j;
        if (!m)
            return 0;
        for (i = 0; i < NMDIC; i++)
            if (m->kid[i] == (wp ? wp : m->act))
                cur = i;
        for (j = 1; j <= NMDIC; j++) {
            short k = (short)((cur + (lp ? NMDIC - j : j) + NMDIC) % NMDIC);
            if (m->kid[k] && wptr(m->kid[k]) && k != cur) {
                mdi_act(m, m->kid[k]);
                break;
            }
        }
        return 0;
    }
    case WM_MDIMAXIMIZE: {
        struct wnd FAR *k = wptr(wp);
        if (!m || !k || !w)
            return 0;
        mdi_act(m, wp);
        m->maxed = 1;
        ShowWindow(wp, 3);                      /* WS_MAXIMIZE, Lage in norm */
        mdi_title(m);
        return 0;
    }
    case WM_MDIRESTORE:
        if (m && wptr(wp)) {
            m->maxed = 0;
            ShowWindow(wp, 9);
            mdi_title(m);
        }
        return 0;
    case WM_MDITILE:
        if (m) mdi_arrange(m, 1);
        return 0;
    case WM_MDICASCADE:
        if (m) mdi_arrange(m, 0);
        return 0;
    case WM_MDIICONARRANGE:
        ArrangeIconicWindows(h);
        return 0;
    case WM_MDISETMENU: {
        HWND fr = w ? w->parent : 0;
        HMENU old = fr ? GetMenu(fr) : 0;
        if (LOWORD(lp) && fr) {                 /* Systemfeld/Knopf eines */
            BYTE mx = m ? m->maxed : 0;         /* maximierten Kindes     */
            if (m) {                            /* wandern mit (Windows)  */
                m->maxed = 0;
                mdi_bar(m, fr);
                m->maxed = mx;
            }
            SetMenu(fr, LOWORD(lp));
            if (m)
                mdi_bar(m, fr);
        }
        if (m && HIWORD(lp)) {
            m->wmenu = HIWORD(lp);
            m->nlist = 0;
            mdi_menu(m);
        }
        if (fr)
            DrawMenuBar(fr);
        return old;
    }
    }
    return DefWindowProc(h, msg, wp, lp);
}

/* Rahmenfenster: Fenster-Menue, Groesse des Clients, Fokus */
LONG API DefFrameProc(HWND h, HWND client, WORD msg, WORD wp, DWORD lp)
{
    struct mdi *m = mdp(client);
    switch (msg) {
    case WM_COMMAND:
        if (m && wp >= m->first && wp < m->first + 9) {
            HWND k = mdi_nth(m, wp - m->first);
            if (k)
                mdi_act(m, k);
            return 0;
        }
        if (m && wp >= 0xF000 && m->act) {     /* Systemmenue des Kindes */
            send_msg(m->act, WM_SYSCOMMAND, wp, lp);    /* in der Leiste */
            return 0;
        }
        break;
    case WM_SIZE:
        if (client && wptr(client))
            MoveWindow(client, 0, 0, LOWORD(lp), HIWORD(lp), 1);
        return 0;
    case WM_SETFOCUS:
        if (m && m->act)
            mdi_foc(m, m->act);
        else if (client)
            SetFocus(client);
        return 0;
    case WM_SYSCOMMAND:
        if (m && wp == SC_NEXTWINDOW) {
            send_msg(client, WM_MDINEXT, 0, 0);
            return 0;
        }
        break;
    case 0x000C:                                /* WM_SETTEXT: Zusatz fuer */
        if (m && !mt_on) {                      /* das maximierte Kind     */
            LONG r = DefWindowProc(h, msg, wp, lp);     /* wieder anhaengen */
            m->titled = 0;
            mdi_text(m);
            return r;
        }
        break;
    }
    return DefWindowProc(h, msg, wp, lp);
}

/* Kindfenster: Schliessen ueber den Client, Aktivieren beim Klick */
LONG API DefMDIChildProc(HWND h, WORD msg, WORD wp, DWORD lp)
{
    struct mdi *m = mdp_kid(h);
    switch (msg) {
    case 0x0003:                                /* WM_MOVE               */
    case WM_SIZE:
        if (m)
            mdi_calcscroll(m->client);
        /* kein Symbol mehr: der Client gibt den Fokus zurueck */
        if (m && msg == WM_SIZE && wp != 1 && m->act == h && GetFocus() == m->client)
            SetFocus(h);
        break;
    case WM_CLOSE:
        if (m) {
            send_msg(m->client, WM_MDIDESTROY, h, 0);
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_CLOSE) {
            send_msg(h, WM_CLOSE, 0, 0);
            return 0;
        }
        if (m && (wp & 0xFFF0) == 0xF030) {     /* SC_MAXIMIZE           */
            send_msg(m->client, WM_MDIMAXIMIZE, h, 0);
            return 0;
        }
        if (m && (wp & 0xFFF0) == 0xF120) {     /* SC_RESTORE            */
            send_msg(m->client, WM_MDIRESTORE, h, 0);
            return 0;
        }
        if (m && (wp & 0xFFF0) == 0xF020 && m->maxed && m->act == h)
            m->maxed = 0, mdi_title(m);         /* SC_MINIMIZE           */
        if (m && (wp & 0xFFF0) == SC_NEXTWINDOW) {
            send_msg(m->client, WM_MDINEXT, h, 0);
            return 0;
        }
        break;
    case WM_CHILDACTIVATE:
    case WM_SETFOCUS:
        if (m && m->act != h)
            mdi_act(m, h);
        break;
    case 0x000C:                                /* WM_SETTEXT            */
        {
            LONG r = DefWindowProc(h, msg, wp, lp);
            if (m)
                mdi_menu(m);
            return r;
        }
    }
    return DefWindowProc(h, msg, wp, lp);
}

/* wie Windows: Strg+F4 schliesst das aktive Kind, Strg+F6/Strg+Tab
   wechselt (Access 2.0 schliesst Formulare so) */
short API GetKeyState(short vk);
LONG API TranslateMDISysAccel(HWND client, const MSG FAR *msg)
{
    HWND a;
    if (!msg || (msg->message != 0x0100 && msg->message != 0x0104) ||
        GetKeyState(0x11) >= 0 || GetKeyState(0x12) < 0)
        return 0;                               /* nur Strg, ohne Alt    */
    if (msg->wParam != 0x73 && msg->wParam != 0x75 && msg->wParam != 0x09)
        return 0;                               /* F4, F6, Tab           */
    a = (HWND)send_msg(client, WM_MDIGETACTIVE, 0, 0);
    if (!a)
        return 0;
    if (msg->wParam == 0x73)
        send_msg(a, WM_SYSCOMMAND, SC_CLOSE, 0);
    else
        send_msg(client, WM_MDINEXT, a, GetKeyState(0x10) < 0);
    return 1;
}
/* Programm hart beendet: sonst hielte der Platz den Client, und dessen
   Griff wird wieder vergeben - WM_MDIGETACTIVE des naechsten Programms
   meldete ein fremdes Kind (Debugger von Visual C++ 1.5, Stop Debugging) */
void mdi_gone(HWND h)
{
    struct mdi *m = mdp(h);
    if (m)
        m->client = 0;
}
