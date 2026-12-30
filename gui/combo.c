/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Kombinationsfeld COMBOBOX (Windows 3.1): CBS_SIMPLE (Feld mit
 * Liste darunter), CBS_DROPDOWN (Feld + Klappliste), CBS_DROPDOWNLIST (nur
 * Auswahl + Klappliste). Die Eintraege haelt immer ein LISTBOX-Fenster:
 * bei SIMPLE ein Kind, sonst ein verborgenes Popup, das beim Aufklappen
 * unter dem Feld erscheint; verfolgt wird es wie ein Menue (menu.c
 * track_on/track_off, Maus und Tasten kommen als MT_MOUSE/MT_KEY).
 * CB_-Nachrichten wie in Win16 (WM_USER + n), Meldungen CBN_* an den
 * Elternteil. Eigener Entwurf nach der Beschreibung im Windows-3.1-SDK.
 */
#include "gui.h"
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);

#define WM_CREATE       0x0001
#define WM_DESTROY      0x0002
#define WM_SIZE         0x0005
#define WM_SETFOCUS     0x0007
#define WM_KILLFOCUS    0x0008
#define WM_ENABLE       0x000A
#define WM_SETTEXT      0x000C
#define WM_GETTEXT      0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT        0x000F
#define WM_ERASEBKGND   0x0014
#define WM_GETDLGCODE   0x0087
#define WM_KEYDOWN      0x0100
#define WM_CHAR         0x0102
#define WM_SYSKEYDOWN   0x0104
#define WM_COMMAND      0x0111
#define WM_VSCROLL      0x0115
#define WM_LBUTTONDOWN  0x0201
#define WS_CHILD        0x40000000UL
#define WS_POPUP        0x80000000UL
#define WS_VISIBLE      0x10000000UL
#define WS_BORDER       0x00800000UL
#define WS_VSCROLL      0x00200000UL
#define ES_AUTOHSCROLL  0x0080
#define ES_COMBOBOX     0x0200                  /* Feld eines Kombifelds  */
#define ES_NOHIDESEL    0x0100
#define CBS_AUTOHSCROLL 0x0040
#define WM_LBUTTONUP    0x0202
#define LBS_NOTIFY      0x0001
#define LBS_SORT        0x0002
#define CBS_SORT        0x0100
#define CBS_OD          0x0030                  /* OWNERDRAWFIXED/VARIABLE */
#define CBS_HASSTRINGS  0x0200
#define LBS_HASSTRINGS  0x0040
#define DLGC_WANTARROWS 0x0001
#define DLGC_WANTCHARS  0x0080

#define CBN_SELCHANGE   1
#define CBN_DBLCLK      2
#define CBN_SETFOCUS    3
#define CBN_KILLFOCUS   4
#define CBN_EDITCHANGE  5
#define CBN_EDITUPDATE  6
#define CBN_DROPDOWN    7
#define CBN_CLOSEUP     8
#define CBN_SELENDOK    9
#define CBN_SELENDCANCEL 10

#define ID_ED   1001
#define ID_LB   1000
#define FLD_H   ((short)c->fldh)                /* Hoehe des Feldes       */
#define BTN_W   SBW

void API InvalidateRect(HWND h, const RECT FAR *r, BOOL e);
BOOL API ShowWindow(HWND h, short cmd);
BOOL API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep);
BOOL API SetWindowText(HWND h, LPCSTR s);
short API GetWindowText(HWND h, LPSTR s, short n);
DWORD API GetTickCount(void);
void API PostQuitMessage(short code);
struct paintst { HDC hdc; BOOL erase; RECT rc; BOOL res, inc; BYTE rgb[16]; };

#define NCB 48                          /* fern, wie die Listen in dlg.c  */
struct cb {
    HWND h, ed, lb;
    BYTE kind, drop;                            /* 1 SIMPLE 2 DROPDOWN 3 LIST */
    BYTE extui;                                 /* CB_SETEXTENDEDUI       */
    short droph;                                /* Hoehe der Klappliste   */
    BYTE fldh;                                  /* Feld: Schrift + 6      */
};
static struct cb __far cbt[NCB];

static struct cb FAR *cbp(HWND h)
{
    short i;
    for (i = 0; i < NCB; i++)
        if (cbt[i].h == h && h)
            return &cbt[i];
    return 0;
}

/* Meldungen wie Windows sofort (SendMessage): Word fuellt die Liste erst
   bei CBN_DROPDOWN und erwartet sie danach gefuellt */
static void notify(struct wnd FAR *w, WORD code)
{
    send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(HW(w - ww), code));
}

static char cbuf[260];                          /* Text, nur kurz benutzt  */

static short cursel(struct cb FAR *c) { return (short)send_msg(c->lb, 0x0409, 0, 0); }

/* Text der Auswahl ins Feld (DROPDOWN/SIMPLE) bzw. neu zeichnen */
static void sel_to_field(struct cb FAR *c, int all)
{
    short s = cursel(c);
    char *t = cbuf;
    if (c->ed) {
        t[0] = 0;
        if (s >= 0)
            send_msg(c->lb, 0x040A, s, (DWORD)(void FAR *)t);
        SetWindowText(c->ed, t);
        if (all || GetFocus() == c->ed)         /* CB_SETCURSEL: nur mit Fokus */
            send_msg(c->ed, 0x0401, 0, MAKELONG(0, 0x7FFF));  /* EM_SETSEL */
    }
    InvalidateRect(c->h, 0, 0);
}

/* wie Windows (R_MSG "USER.Vb.Combo"): die Liste meldet LBN_SELCHANGE an
   das Kombinationsfeld, dieses gibt es weiter. Visual Basic 4.0 merkt sich
   daraus das Fenster der Liste und drehte sich sonst endlos */
static void sel_note(struct cb FAR *c)
{
    send_msg(c->h, WM_COMMAND, ID_LB, MAKELONG(c->lb, 1));
}
static void set_sel(struct cb FAR *c, short s)
{
    if (s == cursel(c))
        return;
    send_msg(c->lb, 0x0407, s, 0);              /* LB_SETCURSEL           */
    sel_note(c);
}

/* Text des Feldes in der Liste suchen (wie Windows 3.1 beim Aufklappen:
   erst genau, dann als Anfang; R_MSG "ShowDropDown.1") */
static void field_to_sel(struct cb FAR *c)
{
    char *t = cbuf;
    short k;
    if (!c->ed)
        return;
    send_msg(c->ed, WM_GETTEXTLENGTH, 0, 0);
    send_msg(c->ed, WM_GETTEXT, sizeof(cbuf), (DWORD)(void FAR *)t);
    k = (short)send_msg(c->lb, 0x0423, (WORD)-1, (DWORD)(void FAR *)t);
    if (k < 0) {
        send_msg(c->ed, WM_GETTEXTLENGTH, 0, 0);
        send_msg(c->ed, WM_GETTEXT, sizeof(cbuf), (DWORD)(void FAR *)t);
        k = t[0] ? (short)send_msg(c->lb, 0x0410, (WORD)-1, (DWORD)(void FAR *)t) : -1;
    }
    if (k >= 0)
        send_msg(c->lb, 0x0407, k, 0);
}

/* Klappliste zeigen (c->drop = 1); 0, wenn es sie nicht mehr gibt */
static int show_drop(struct cb FAR *c, struct wnd FAR *w)
{
    struct wnd FAR *lw = wptr(c->lb);
    short x, y, cx, cy, n, ih;
    if (!lw || c->drop)
        return 0;
    notify(w, CBN_DROPDOWN);                    /* fuellt evtl. die Liste */
    if (!wptr(c->h) || !(lw = wptr(c->lb)))
        return 0;
    field_to_sel(c);
    x = w->wr.left; y = w->wr.bottom; cx = w->wr.right - w->wr.left;
    cy = c->droph; n = (short)send_msg(c->lb, 0x040C, 0, 0);
    ih = (short)send_msg(c->lb, 0x0422, 0, 0);
    if (ih < 1) ih = FONT_H;
    if (n * ih + 4 < cy)                        /* nicht laenger als noetig */
        cy = (n ? n : 1) * ih + 4;
    if (y + cy > SCR_H)
        y = w->wr.top - cy;
    MoveWindow(c->lb, x, y, cx, cy, 0);
    wnd_raise(c->lb);
    ShowWindow(c->lb, 4);
    c->drop = 1;
    InvalidateRect(c->h, 0, 0);
    return 1;
}

/* wie Windows 3.1 (R_MSG "ShowDropDown.0"): beim Zuklappen setzt das
   Kombinationsfeld seine Lage neu (WM_WINDOWPOSCHANGING(36h),
   WM_NCCALCSIZE, -CHANGED(1837h)) und liest das Feld (WM_GETTEXTLENGTH,
   WM_GETTEXT), bevor es CBN_CLOSEUP meldet */
static void close_pos(struct cb FAR *c)
{
    static char t[2];
    wpos_msg(c->h, 0x0046, 0x0036);
    user_nccalc(c->h);
    wpos_msg(c->h, 0x0047, 0x1837);
    if (c->ed && wptr(c->ed)) {
        send_msg(c->ed, 0x000E, 0, 0);
        send_msg(c->ed, 0x000D, sizeof(t), (DWORD)(char FAR *)t);
    }
}

/* Klappliste schliessen: offen ohne Verfolgung (CB_SHOWDROPDOWN) gleich,
   sonst endet die Schleife in drop() und meldet selbst */
static void close_drop(struct cb FAR *c, struct wnd FAR *w)
{
    if (c->drop == 2) {
        track_off();
        return;
    }
    c->drop = 0;
    if (wptr(c->lb))
        ShowWindow(c->lb, 0);
    InvalidateRect(c->h, 0, 0);
    close_pos(c);
    notify(w, CBN_CLOSEUP);
}

/* Klappliste verfolgen; mouse: Taste ist beim Aufklappen gedrueckt */
static void drop(struct cb FAR *c, struct wnd FAR *w, int mouse)
{
    static MSG msg;
    struct wnd FAR *lw;
    short old, n, ih;
    BYTE lbtn = mouse ? 1 : 0, moved = 0, ok = 0;
    if (c->drop == 1)                           /* offen ohne Verfolgung  */
        close_drop(c, w);
    old = cursel(c);
    if (c->drop || !show_drop(c, w))
        return;
    if (!track_on(c->h)) {
        close_drop(c, w);
        return;
    }
    c->drop = 2;
    n = (short)send_msg(c->lb, 0x040C, 0, 0);
    ih = (short)send_msg(c->lb, 0x0422, 0, 0);
    if (ih < 1) ih = FONT_H;
    while (track_busy() && wptr(c->h)) {
        if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
            PostQuitMessage(msg.wParam);
            break;
        }
        if (msg.hwnd == c->h && msg.message == MT_MOUSE) {
            short mx = LOWORD(msg.lParam), my = HIWORD(msg.lParam);
            BYTE btn = (BYTE)msg.wParam, dn = btn & ~lbtn, up = lbtn & ~btn;
            lbtn = btn;
            lw = wptr(c->lb);
            if (mx >= lw->wr.left && mx < lw->wr.right && my >= lw->wr.top && my < lw->wr.bottom) {
                if (mx >= lw->cr.right) {       /* Bildlaufleiste         */
                    if (dn) {
                        WORD sb = my < lw->cr.top + SBW ? 0 : my >= lw->cr.bottom - SBW ? 1 :
                                  my < (lw->cr.top + lw->cr.bottom) / 2 ? 2 : 3;
                        send_msg(c->lb, WM_VSCROLL, sb, 0);
                    }
                    continue;
                }
                if (my >= lw->cr.top && my < lw->cr.bottom && (btn || moved || mouse)) {
                    short k = (short)send_msg(c->lb, 0x040F, 0, 0) + (my - lw->cr.top) / ih;
                    if (k < n && k != cursel(c))
                        send_msg(c->lb, 0x0407, k, 0);
                    moved = 1;
                }
                if (up && cursel(c) >= 0) {
                    ok = 1;
                    break;
                }
                continue;
            }
            if (mx >= w->wr.left && mx < w->wr.right && my >= w->wr.top && my < w->wr.bottom) {
                if (dn)                         /* Klick aufs Feld: zu    */
                    break;
                continue;
            }
            if (dn)
                break;
            continue;
        }
        if (msg.hwnd == c->h && msg.message == MT_KEY) {
            BYTE ch = (BYTE)msg.wParam, sc = msg.wParam >> 8;
            static const BYTE scv[][2] = { {0x48, 0x26}, {0x50, 0x28}, {0x49, 0x21},
                                           {0x51, 0x22}, {0x47, 0x24}, {0x4F, 0x23} };
            short i;
            if (sc == 0x01)
                break;
            if (ch == 0x0D || sc == 0x3E) {     /* Enter, F4              */
                ok = 1;
                break;
            }
            for (i = 0; i < 6; i++)
                if (scv[i][0] == sc) {
                    send_msg(c->lb, WM_KEYDOWN, scv[i][1], 0);
                    break;
                }
            if (i == 6 && ch >= ' ')
                send_msg(c->lb, WM_CHAR, ch, 0);
            continue;
        }
        DispatchMessage(&msg);
    }
    track_off();
    c->drop = 0;
    if (wptr(c->lb))
        ShowWindow(c->lb, 0);
    if (!wptr(c->h))
        return;
    /* Das Loslassen hat die Schleife oben verbraucht; unter Windows bekommt
       es das Kombinationsfeld. Delphi faengt beim Druecken die Maus ein und
       gibt sie erst dabei frei: in Video Launch Pad traf der naechste Klick
       auf die Verzeichnisliste wieder das Laufwerksfeld (26.12.2026) */
    if (mouse && !(lbtn & 1))
        post_msg(c->h, WM_LBUTTONUP, 0, MAKELONG(w->wr.right - w->cr.left - 4, 4));
    if (!ok)
        send_msg(c->lb, 0x0407, old, 0);
    close_pos(c);
    notify(w, CBN_CLOSEUP);
    if (ok && cursel(c) != old) {
        sel_to_field(c, 1);
        notify(w, CBN_SELCHANGE);
    }
    notify(w, ok ? CBN_SELENDOK : CBN_SELENDCANCEL);
    InvalidateRect(c->h, 0, 0);
}

static void tri(HDC dc, short x, short y, BYTE c)   /* Pfeil nach unten   */
{
    short k;
    for (k = 0; k < 4; k++)
        dc_rawfill(dc, x + 4 + k, y + 6 + k, x + 12 - k, y + 7 + k, c);
}

LONG WPROC combo_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    struct cb FAR *c = cbp(h);
    if (!w)
        return 0;
    if (m == WM_CREATE) {
        short i, cx = w->wr.right - w->wr.left, cy = w->wr.bottom - w->wr.top;
        DWORD ls = LBS_NOTIFY | 0x0100 | WS_VSCROLL | WS_BORDER | ((w->style & CBS_SORT) ? LBS_SORT : 0) |
                   ((w->style & CBS_OD) ? 0x0010 : 0) | ((w->style & CBS_HASSTRINGS) ? LBS_HASSTRINGS : 0);
        for (i = 0; i < NCB && cbt[i].h; i++)
            ;
        if (i == NCB)
            return -1;
        c = &cbt[i];
        c->h = h;
        c->kind = (BYTE)(w->style & 3);
        if (!c->kind)
            c->kind = 1;
        c->drop = 0;
        c->extui = 0;
        c->fldh = FONT_H + 6;
        c->droph = cy - FLD_H > 2 * FONT_H ? cy - FLD_H : 6 * FONT_H + 4;
        w->style &= ~(WS_BORDER | WS_VSCROLL);
        w->cr = w->wr;                          /* Rand/Leiste haben die Kinder */
        if (c->kind != 3) {
            c->ed = CreateWindowEx(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_COMBOBOX | ES_NOHIDESEL |
                                   ((w->style & CBS_AUTOHSCROLL) ? ES_AUTOHSCROLL : 0),
                                   0, 0, cx - (c->kind == 1 ? 0 : BTN_W), FLD_H, h, ID_ED, w->hinst, 0);
            if (c->ed) wptr(c->ed)->task = w->task;
        } else
            c->ed = 0;
        if (c->kind == 1)
            c->lb = CreateWindowEx(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | ls,
                                   0, FLD_H + 2, cx, cy - FLD_H - 2, h, ID_LB, w->hinst, 0);
        else
            c->lb = CreateWindowEx(0, "LISTBOX", "", WS_POPUP | ls,
                                   0, 0, cx, c->droph, h, 0, w->hinst, 0);  /* 0: kein Menue */
        if (!c->lb) {
            c->h = 0;
            return -1;
        }
        wptr(c->lb)->task = w->task;
        wptr(c->lb)->id = ID_LB;                /* auch die Klappliste    */
        if (c->kind != 1) {                     /* Feld so hoch wie Text  */
            w->wr.bottom = w->wr.top + FLD_H;
            w->cr.bottom = w->cr.top + FLD_H;
        }
        return 0;
    }
    if (!c)
        return DefWindowProc(h, m, wp, lp);
    switch (m) {
    case WM_SIZE:                               /* MoveWindow mit voller Hoehe: */
        if (c->kind != 1 && HIWORD(lp) > FLD_H) {   /* wie Windows = Hoehe der  */
            short cy = (short)HIWORD(lp);           /* Klappliste, das Fenster  */
            c->droph = cy - FLD_H > 2 * FONT_H ? cy - FLD_H : 6 * FONT_H + 4;
            w->wr.bottom = w->wr.top + FLD_H;       /* bleibt das Feld           */
            w->cr.bottom = w->cr.top + FLD_H;
        }
        {                                       /* Kinder ziehen mit: Star- */
            short cx = w->wr.right - w->wr.left;    /* Office legt die      */
            short cy = w->wr.bottom - w->wr.top;    /* Felder klein an und  */
            struct wnd FAR *e = c->ed ? wptr(c->ed) : 0;    /* streckt sie  */
            short ex = cx - (c->kind == 1 ? 0 : BTN_W);
            if (e && e->wr.right - e->wr.left != ex)
                MoveWindow(c->ed, 0, 0, ex, FLD_H, 0);
            if (c->kind == 1)
                MoveWindow(c->lb, 0, FLD_H + 2, cx, cy - FLD_H - 2, 0);
        }
        return 0;
    case WM_SETFONT: {                          /* wie Windows: Feld so  */
        short cx = w->wr.right - w->wr.left;    /* hoch wie die Schrift, */
        short cy = c->kind == 1 ? w->wr.bottom - w->wr.top : 0; /* Kinder mit */
        w->font = wp;
        c->fldh = (BYTE)(gfx_fh(wp) + 6);
        if (c->ed) {
            send_msg(c->ed, WM_SETFONT, wp, 0);
            MoveWindow(c->ed, 0, 0, cx - (c->kind == 1 ? 0 : BTN_W), FLD_H, 0);
        }
        send_msg(c->lb, WM_SETFONT, wp, 0);
        if (c->kind == 1)
            MoveWindow(c->lb, 0, FLD_H + 2, cx, cy - FLD_H - 2, 0);
        else {
            w->wr.bottom = w->wr.top + FLD_H;
            w->cr.bottom = w->cr.top + FLD_H;
        }
        if (LOWORD(lp))
            InvalidateRect(h, 0, 1);
        return 0;
    }
    case WM_GETFONT:
        return w->font;
    case WM_DESTROY:
        if (c->kind != 1 && wptr(c->lb))
            DestroyWindow(c->lb);               /* Popup gehoert uns      */
        c->h = 0;
        return 0;
    case WM_ERASEBKGND:
        if (c->kind == 3) {                     /* 3.1: Feld mit dem Pinsel */
            RECT rc;                            /* des Elternteils (R_CTL,  */
            rc.left = 0; rc.top = 0;            /* CTLCOLOR_LISTBOX)        */
            rc.right = w->cr.right - w->cr.left - BTN_W; rc.bottom = FLD_H;
            ctl_color(h, (HDC)wp, 2, &rc, 0);
        }
        return 1;
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        static char t[260];                 /* eigener Puffer: Zeichnen kann abgeben */
        HDC dc = ctl_bp(h, wp, (void FAR *)&ps);
        short l = w->cr.left, tp = w->cr.top, r = w->cr.right, b = tp + FLD_H;
        BYTE fg = w->enabled ? 0 : 8;
        RECT rc;
        if (c->kind == 1) {
            ctl_ep(h, wp, (void FAR *)&ps);
            return 0;
        }
        if (c->kind == 3) {
            short s = cursel(c), n = 0, mx = (r - BTN_W - l - 6) / FONT_W;
            int foc = GetFocus() == h && !c->drop;
            rc.left = 0; rc.top = 0; rc.right = r - BTN_W - l; rc.bottom = FLD_H;
            if (!ctl_color(h, dc, 2, &rc, &fg))
                dc_rawfill(dc, l, tp, r - BTN_W, b, 15);
            if (w->look3)
                ui_sunk(dc, l, tp, r - BTN_W, b);
            else {
                dc_rawfill(dc, l, tp, r - BTN_W, tp + 1, 0);
                dc_rawfill(dc, l, b - 1, r - BTN_W, b, 0);
                dc_rawfill(dc, l, tp, l + 1, b, 0);
            }
            t[0] = 0;
            if (w->style & CBS_OD) {            /* Feld zeichnet der Elternteil */
                WORD di[13];
                if (foc)
                    dc_rawfill(dc, l + 2, tp + 2, r - BTN_W - 1, b - 2, sysc(13));
                di[0] = 3; di[1] = w->id; di[2] = s; di[3] = 1;
                di[4] = 0x1000 | (foc ? 0x11 : 0) | (w->enabled ? 0 : 4);
                di[5] = h; di[6] = dc;
                if (w->font)                    /* wie die Liste (dlg.c) */
                    SelectObject(dc, w->font);
                di[7] = 2; di[8] = 2; di[9] = r - BTN_W - l - 1; di[10] = FLD_H - 2;
                *(DWORD FAR *)&di[11] = s >= 0 ? send_msg(c->lb, 0x041A, s, 0) : 0;
                /* Knopf zuerst: der Elternteil darf den DC mit eigenem
                   Ausschnitt zurueckgeben (StarOffice 4.0) */
                ui_bevel(dc, r - BTN_W, tp, r, b, c->drop);
                tri(dc, r - BTN_W, tp + 3, (BYTE)(w->enabled ? 0 : 8));
                send_msg(w->parent, 0x002B, w->id, (DWORD)(void FAR *)di);
                ctl_ep(h, wp, (void FAR *)&ps);
                return 0;
            }
            if (s >= 0)
                send_msg(c->lb, 0x040A, s, (DWORD)(void FAR *)t);
            n = (short)fstrlen(t);
            if (n > mx && !w->font) n = mx;
            if (foc)
                dc_rawfill(dc, l + 2, tp + 2, r - BTN_W - 1, b - 2, sysc(13));
            if (w->font)
                dc_ftext(dc, w->font, l + 3, tp + 3, t, n, foc ? sysc(14) : fg);
            else
                dc_rawtext(dc, l + 3, tp + 3, t, n, foc ? sysc(14) : fg);
        }
        ui_bevel(dc, r - BTN_W, tp, r, b, c->drop);
        tri(dc, r - BTN_W, tp + 3, (BYTE)(w->enabled ? 0 : 8));  /* gesperrt: grau */
        ctl_ep(h, wp, (void FAR *)&ps);
        return 0;
    }
    /* Fokus wie Windows 3.1 (R_MSG): mit Feld gibt das Kombinationsfeld
       den Fokus nur weiter; CBN_SETFOCUS folgt auf EN_SETFOCUS des Feldes
       (mit EM_SETSEL alles), CBN_KILLFOCUS auf die interne 041Bh, die das
       Feld statt EN_KILLFOCUS schickt */
    case WM_SETFOCUS:
        if (c->ed) {
            SetFocus(c->ed);
            return 0;
        }
        InvalidateRect(h, 0, 0);
        notify(w, CBN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        if (c->ed)
            return 0;
        InvalidateRect(h, 0, 0);
        notify(w, CBN_KILLFOCUS);
        return 0;
    case 0x041B:                                /* Feld hat den Fokus verloren */
        send_msg(h, WM_LBUTTONUP, 0, MAKELONG(-1, -1));
        if (c->drop)
            close_drop(c, w);
        if (c->ed)
            send_msg(c->ed, 0x0401, 0, 0);      /* EM_SETSEL: keine Auswahl */
        notify(w, CBN_KILLFOCUS);
        return 0;
    case WM_ENABLE:
        if (c->ed) EnableWindow(c->ed, wp);
        EnableWindow(c->lb, wp);
        InvalidateRect(h, 0, 0);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_LBUTTONDOWN:
        if (GetFocus() != h && (!c->ed || GetFocus() != c->ed))
            SetFocus(h);
        if (c->kind == 3 || (c->kind == 2 && (short)LOWORD(lp) >= w->cr.right - w->cr.left - BTN_W))
            drop(c, w, 1);
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == 0x28 || wp == 0x26) {         /* Alt+Pfeil              */
            if (c->kind != 1) drop(c, w, 0);
            return 0;
        }
        return DefWindowProc(h, m, wp, lp);
    case WM_KEYDOWN: {
        short s = cursel(c), n = (short)send_msg(c->lb, 0x040C, 0, 0);
        if (wp == 0x73 && c->kind != 1) {       /* F4                     */
            drop(c, w, 0);
            return 0;
        }
        if (c->ed && (wp == 0x25 || wp == 0x27 || wp == 0x24 || wp == 0x23))
            return 0;                           /* gehoert dem Feld (R_MSG Vb) */
        switch (wp) {
        case 0x26: case 0x25: s = s > 0 ? s - 1 : 0; break;
        case 0x28: case 0x27: s = s + 1 < n ? s + 1 : n - 1; break;
        case 0x21: s = s > 7 ? s - 7 : 0; break;
        case 0x22: s = s + 7 < n ? s + 7 : n - 1; break;
        case 0x24: s = 0; break;
        case 0x23: s = n - 1; break;
        default: return 0;
        }
        if (n)
            set_sel(c, s);
        return 0;
    }
    case WM_CHAR:
        if (c->kind == 3 && (BYTE)wp >= ' ') {
            send_msg(c->lb, WM_CHAR, wp, 0);    /* Anfangsbuchstabe       */
            cbuf[0] = (char)wp, cbuf[1] = 0;    /* gemeldet, sobald einer */
            if ((short)send_msg(c->lb, 0x0410, (WORD)-1, (DWORD)(void FAR *)cbuf) >= 0)
                sel_note(c);                    /* passt, auch derselbe   */
        }
        return 0;
    case 0x002B:                                /* WM_DRAWITEM der Liste  */
    case 0x002C:                                /* WM_MEASUREITEM         */
    case 0x002D:                                /* WM_DELETEITEM          */
    case 0x0039: {                              /* WM_COMPAREITEM         */
        WORD FAR *d = (WORD FAR *)lp;           /* wie Windows: Art 3,    */
        d[0] = 3;                               /* Nummer und Fenster des */
        d[1] = w->id;                           /* Kombinationsfelds      */
        if (m == 0x002B) d[5] = h;
        if (m == 0x0039) d[2] = h;
        if (m == 0x002D) d[3] = h;
        return send_msg(w->parent, m, w->id, lp);
    }
    case WM_COMMAND:                            /* vom Feld oder der Liste */
        if (c->ed && (HWND)LOWORD(lp) == c->ed) {
            if (HIWORD(lp) == 0x0300) notify(w, CBN_EDITCHANGE);
            if (HIWORD(lp) == 0x0400) notify(w, CBN_EDITUPDATE);
            if (HIWORD(lp) == 0x0100) {         /* EN_SETFOCUS            */
                send_msg(c->ed, 0x0401, 0, MAKELONG(0, -1));
                notify(w, CBN_SETFOCUS);
            }
        } else if (c->drop == 1 && (HWND)LOWORD(lp) == c->lb) {
            if (HIWORD(lp) == 1) {              /* offene Liste ohne Schleife: */
                sel_to_field(c, 1);                /* Klick waehlt und schliesst */
                notify(w, CBN_SELCHANGE);
                close_drop(c, w);
            }
        } else if (!c->drop && (HWND)LOWORD(lp) == c->lb) {
            if (HIWORD(lp) == 1) { sel_to_field(c, 1); notify(w, CBN_SELCHANGE); }
            if (HIWORD(lp) == 2) notify(w, CBN_DBLCLK);
        }
        return 0;
    case WM_SETTEXT:
        if (c->ed)
            return SetWindowText(c->ed, (LPCSTR)lp);
        return 0;                               /* LIST: 3.1 tut nichts (R_CTL) */
    case WM_GETTEXT:
        if (c->ed)
            return GetWindowText(c->ed, (LPSTR)lp, wp);
        if (cursel(c) < 0 || !wp) {
            if (wp) *(LPSTR)lp = 0;
            return 0;
        }
        {
            char *t = cbuf;
            send_msg(c->lb, 0x040A, cursel(c), (DWORD)(void FAR *)t);
            fstrncpy((LPSTR)lp, t, wp);
            ((LPSTR)lp)[wp - 1] = 0;
            return fstrlen((LPSTR)lp);
        }
    case WM_GETTEXTLENGTH:
        if (c->ed)
            return send_msg(c->ed, m, 0, 0);
        return -1;                              /* LIST: 3.1 liefert CB_ERR */

    /* ---- CB_* (Win16: WM_USER + n) ---- */
    case 0x0400: return c->ed ? send_msg(c->ed, 0x0400, 0, 0) : -1;     /* GETEDITSEL   */
    case 0x0401: return c->ed ? send_msg(c->ed, 0x0415, wp, 0), 1 : -1; /* LIMITTEXT    */
    case 0x0402: return c->ed ? send_msg(c->ed, 0x0401, 0, lp), 1 : -1; /* SETEDITSEL   */
    case 0x0403:                                                         /* ADDSTRING    */
        if (!(w->style & CBS_SORT))             /* ans Ende, nicht sortiert */
            return send_msg(c->lb, 0x0402, (WORD)send_msg(c->lb, 0x040C, 0, 0), lp);
        return send_msg(c->lb, 0x0401, 0, lp);
    case 0x0404: return send_msg(c->lb, 0x0403, wp, 0);                  /* DELETESTRING */
    case 0x0405: return dir_fill(h, wp, (LPCSTR)lp, 1);                  /* DIR          */
    case 0x0406: return send_msg(c->lb, 0x040C, 0, 0);                   /* GETCOUNT     */
    case 0x0407: return cursel(c);                                       /* GETCURSEL    */
    case 0x0408: return send_msg(c->lb, 0x040A, wp, lp);                 /* GETLBTEXT    */
    case 0x0409: return send_msg(c->lb, 0x040B, wp, 0);                  /* GETLBTEXTLEN */
    case 0x040A: return send_msg(c->lb, 0x0402, wp, lp);                 /* INSERTSTRING */
    case 0x040B:                                                         /* RESETCONTENT */
        send_msg(c->lb, 0x0405, 0, 0);
        if (c->ed) SetWindowText(c->ed, "");
        InvalidateRect(h, 0, 0);
        return 0;
    case 0x040C: return send_msg(c->lb, 0x0410, wp, lp);                 /* FINDSTRING   */
    case 0x0418: return send_msg(c->lb, 0x0423, wp, lp);                 /* FINDSTRINGEXACT */
    case 0x040D: {                                                       /* SELECTSTRING */
        short k = (short)send_msg(c->lb, 0x0410, wp, lp);
        if (k >= 0) {
            send_msg(c->lb, 0x0407, k, 0);
            sel_to_field(c, 1);
        }
        return k;
    }
    case 0x040E:                                                         /* SETCURSEL    */
        if (wp != 0xFFFF && wp >= (WORD)send_msg(c->lb, 0x040C, 0, 0))
            return -1;                          /* 3.1: Auswahl bleibt     */
        send_msg(c->lb, 0x0407, wp, 0);
        sel_to_field(c, 0);
        return cursel(c) == (short)wp ? (LONG)(short)wp : -1L;
    case 0x040F:                                                         /* SHOWDROPDOWN */
        if (c->kind == 1)                       /* wie Windows: ohne Schleife, */
            return 1;                           /* die Liste bleibt offen  */
        if (wp && !c->drop)
            show_drop(c, w);
        else if (!wp && c->drop)
            close_drop(c, w);
        return 1;
    case 0x0410: return send_msg(c->lb, 0x041A, wp, 0);                  /* GETITEMDATA  */
    case 0x0411: return send_msg(c->lb, 0x041B, wp, lp);                 /* SETITEMDATA  */
    case 0x0412: {                                                       /* GETDROPPEDCONTROLRECT */
        RECT FAR *r = (RECT FAR *)lp;
        r->left = w->wr.left; r->right = w->wr.right;
        r->top = w->wr.top; r->bottom = w->wr.bottom + (c->kind == 1 ? 0 : c->droph);
        return 1;
    }
    case 0x0413:                                                         /* SETITEMHEIGHT */
        if ((short)wp >= 0) send_msg(c->lb, 0x0421, 0, lp);
        return 0;
    case 0x0414:                                                         /* GETITEMHEIGHT */
        return (short)wp == -1 ? FLD_H - 6 : send_msg(c->lb, 0x0422, 0, 0);
    case 0x0415: c->extui = wp ? 1 : 0; return 0;                        /* SETEXTENDEDUI */
    case 0x0416: return c->extui;                                        /* GETEXTENDEDUI */
    case 0x0417: return c->drop != 0;                                         /* GETDROPPEDSTATE */
    }
    return DefWindowProc(h, m, wp, lp);
}
/* Programm hart beendet */
void cb_gone(HWND h)
{
    struct cb FAR *c = cbp(h);
    if (c)
        c->h = 0;
}
