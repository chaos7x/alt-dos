/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Dialoge (USER): Vorlagen aus Ressourcen (RT_DIALOG),
 * DialogBox/CreateDialog, IsDialogMessage (Tab, Enter, Esc, Alt+Buchstabe),
 * die eingebauten Klassen BUTTON (Druckknopf, Kontrollkaestchen, Options-
 * feld, Gruppenrahmen), STATIC und LISTBOX. Aussehen eigener Entwurf.
 *
 * Dialogeinheiten: Grundschrift 8 x 16 -> waagerecht und senkrecht je
 * Einheit 2 Bildpunkte. Ein Dialog ist ein Fenster der Klasse #32770 mit
 * einem Eintrag in dt[]: Prozedur des Programms (oder eine der GUI selbst,
 * z. B. COMMDLG), Ergebnis, beendet.
 */
#include "gui.h"
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);

#define WM_INITDIALOG   0x0110
#define WM_COMMAND      0x0111
#define WM_CLOSE        0x0010
#define WM_SETFOCUS     0x0007
#define WM_KILLFOCUS    0x0008
#define WM_PAINT        0x000F
#define WM_ERASEBKGND   0x0014
#define WM_SETTEXT      0x000C
#define WM_ENABLE       0x000A
#define WM_GETDLGCODE   0x0087
#define WM_KEYDOWN      0x0100
#define WM_KEYUP        0x0101
#define WM_CHAR         0x0102
#define WM_SYSCHAR      0x0106
#define WM_LBUTTONDOWN  0x0201
#define WM_LBUTTONUP    0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_MOUSEMOVE_   0x0200
#define WM_MOUSEMOVE    0x0200
#define WM_VSCROLL      0x0115
#define WM_DESTROY      0x0002

#define WS_CHILD        0x40000000UL
#define WS_POPUP        0x80000000UL
#define WS_VISIBLE      0x10000000UL
#define WS_DISABLED     0x08000000UL
#define WS_CAPTION      0x00C00000UL
#define WS_BORDER       0x00800000UL
#define WS_DLGFRAME     0x00400000UL
#define WS_SYSMENU      0x00080000UL
#define WS_VSCROLL      0x00200000UL
#define WS_GROUP        0x00020000UL
#define WS_TABSTOP      0x00010000UL
#define DS_SETFONT      0x0040
#define DS_MODALFRAME   0x0080
#define DS_NOIDLEMSG    0x0100
#define WM_ENTERIDLE    0x0121

#define DLGC_WANTARROWS 0x0001
#define DLGC_WANTTAB    0x0002
#define DLGC_WANTALLKEYS 0x0004
#define DLGC_WANTMESSAGE 0x0004
#define DLGC_HASSETSEL  0x0008
#define DLGC_DEFPUSH    0x0010
#define DLGC_UNDEFPUSH  0x0020
#define DLGC_RADIO      0x0040
#define DLGC_WANTCHARS  0x0080
#define DLGC_STATIC     0x0100
#define DLGC_BUTTON     0x2000

#define IDOK     1
#define IDCANCEL 2

struct paintst { HDC hdc; BOOL erase; RECT rc; BOOL res, inc; BYTE rgb[16]; };
HWND API SetCapture(HWND h);
void API ReleaseCapture(void);
DWORD API GetTickCount(void);
short API GetKeyState(short vk);
void API GetClientRect(HWND h, LPRECT r);
short API SetScrollPos(HWND h, short bar, short pos, BOOL redraw);
void sb_setrange(HWND h, short bar, short lo, short hi, BOOL redraw);
BOOL API ShowWindow(HWND h, short cmd);
BOOL API IsWindowEnabled(HWND h);
BOOL API IsWindowVisible(HWND h);
BOOL API TranslateMessage(const MSG FAR *m);
HWND API SetActiveWindow(HWND h);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);

/* ---- Dialogtabelle ---- */
#define NDLG 12
HFONT API CreateFont(short h, short w, short e, short o, short wt, BYTE it, BYTE ul,
                     BYTE so, BYTE cs, BYTE op, BYTE cp, BYTE q, BYTE pf, LPCSTR face);
BOOL API DeleteObject(HGDIOBJ o);
static struct dlg {
    HWND   h;
    DWORD  proc;                /* Programm: Fernzeiger; GUI: IDLGPROC */
    WORD   hinst;
    BYTE   internal, ended;     /* ended: 1 beendet, 80h modal laeuft */
    short  result;
    WORD   defid;               /* DM_GETDEFID/DM_SETDEFID          */
} dt[NDLG];
/* Steuerelement mit dem Fokus, waehrend ein anderes Fenster aktiv ist:
   kommt der Dialog zurueck, bekommt es ihn wieder (wie Windows) */
static HWND __far dlg_sf[NDLG];

static struct dlg *dptr_(HWND h)
{
    short i;
    for (i = 0; i < NDLG; i++)
        if (dt[i].h == h && h)
            return &dt[i];
    return 0;
}

static WORD dq[5];
static LONG call_dlgproc(struct dlg *d, WORD m, WORD wp, DWORD lp)
{
    if (!d->proc)
        return 0;
    if (d->internal)
        return ((IDLGPROC)d->proc)(d->h, m, wp, lp);
    dq[0] = d->h; dq[1] = m; dq[2] = wp; dq[3] = HIWORD(lp); dq[4] = LOWORD(lp);
    return (short)call16((void FAR *)d->proc, d->hinst, 5, dq);
}

/* Dialog h eines Win32-Programms, das nicht t ist? Seine Dialogprozedur
   laeuft nur auf dem Stapel der eigenen Task - send_msg geht dann den Weg
   ueber die Hauptschleife statt direkt durch DefDlgProc (WinImage: der
   Task-Manager beim Herunterfahren nahm dem Dialog den Fokus) */
int dlg_w32far(HWND h, int t)
{
    struct dlg *d = w32_on ? dptr_(h) : 0;
    struct wnd FAR *w;
    return d && !d->internal && (w = wptr(h)) != 0 && w->task != t && w->task >= 0 &&
           w32_task(w->task);
}

int dlg_is(HWND h) { return dptr_(h) != 0; }

/* DWL_DLGPROC (Versatz 4 der Fensterbytes, wie Windows): Dialogprozedur
   eines Programmdialogs lesen bzw. setzen. Der 3D-Code von PowerPoint 4
   gibt WM_CTLCOLOR darueber an die Dialogprozedur - vorher stand dort 0,
   CallWindowProc(0) lieferte Unsinn, und Knoepfe bekamen Zeiger als
   Farben. Rueckgabe 0: kein Programmdialog (dann gelten die Fensterbytes) */
int dlg_dwlproc(HWND h, int set, DWORD FAR *v)
{
    struct dlg *d = dptr_(h);
    DWORD o;
    if (!d || d->internal)
        return 0;
    o = d->proc;
    if (set)
        d->proc = *v;
    *v = o;
    return 1;
}

/* Steuerelemente eines Dialogs in Reihenfolge */
static HWND child_n(HWND d, short n)
{
    short i, k = 0;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & WS_CHILD) && ww[i].parent == d && k++ == n)
            return HW(i);
    return 0;
}
static short child_idx(HWND d, HWND c)
{
    short i, k = 0;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & WS_CHILD) && ww[i].parent == d) {
            if (HW(i) == c)
                return k;
            k++;
        }
    return -1;
}
static short child_cnt(HWND d)
{
    short i, k = 0;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & WS_CHILD) && ww[i].parent == d)
            k++;
    return k;
}

HWND API GetNextDlgTabItem(HWND d, HWND c, BOOL prev)
{
    short n = child_cnt(d), i = child_idx(d, c), k;
    if (n <= 0)
        return 0;
    if (i < 0)
        i = prev ? 0 : n - 1;
    for (k = 0; k < n; k++) {
        HWND x;
        struct wnd FAR *w;
        i = prev ? (i + n - 1) % n : (i + 1) % n;
        x = child_n(d, i);
        w = wptr(x);
        if (w && w->visible && w->enabled && (w->style & WS_TABSTOP))
            return x;
    }
    return c;
}

static void btn_space(HWND c)                   /* Knopf wie per Leertaste */
{                                               /* (Druecken + Loslassen)  */
    send_msg(c, WM_KEYDOWN, 0x20, 0);
    send_msg(c, WM_KEYUP, 0x20, 0xC0000001UL);
}

static HWND def_button(HWND d)
{
    short i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].parent == d &&
            (WORD)send_msg(HW(i), WM_GETDLGCODE, 0, 0) & DLGC_DEFPUSH)
            return HW(i);               /* wie Windows: DLGC_DEFPUSHBUTTON,
                                           auch eigene Klassen (ACME)    */
    return 0;
}

static void dlg_cmd(HWND d, WORD id, HWND c)
{
    post_msg(d, WM_COMMAND, id, MAKELONG(c, 0));
}

/* Grossbuchstabe (ANSI, auch Umlaute) fuer Buchstaben hinter '&' */
#define UPL(c) (BYTE)(((c) >= 'a' && (c) <= 'z') || ((c) >= 0xE0 && (c) != 0xF7 && (c) != 0xFF) ? (c) - 32 : (c))
static BYTE mnem_of(LPCSTR s)
{
    for (; *s; s++)
        if (*s == '&' && s[1] && s[1] != '&') {
            BYTE c = s[1];
            return UPL(c);
        } else if (*s == '&')
            s++;
    return 0;
}

/* Kind von d, in dem h steckt (Feld einer COMBOBOX -> die COMBOBOX) */
static HWND dlg_kid(HWND d, HWND h)
{
    struct wnd FAR *w = wptr(h);
    while (w && (w->style & WS_CHILD) && w->parent != d)
        w = wptr(w->parent);
    return w && (w->style & WS_CHILD) && w->parent == d ? HW(w - ww) : 0;
}

/* naechstes/voriges Element derselben Gruppe wie Windows 3.1 (R_DLG):
   vorwaerts das naechste Geschwister; traegt es WS_GROUP, zurueck zum
   Anfang der Gruppe - rueckwaerts im Kreis bis zum ersten mit WS_GROUP.
   Rueckwaerts: traegt das Element selbst WS_GROUP, zum letzten der
   Gruppe, sonst das vorige Geschwister (im Kreis). Nur sichtbare und
   bediente zaehlen */
static int has_grp(HWND d, short i) { struct wnd FAR *w = wptr(child_n(d, i)); return w && (w->style & WS_GROUP); }
HWND API GetNextDlgGroupItem(HWND d, HWND c, BOOL prev)
{
    short n = child_cnt(d), me = child_idx(d, c), i = me, k, j, q;
    if (me < 0 || n <= 0)
        return c;
    for (k = 0; k < n; k++) {
        struct wnd FAR *w;
        if (!prev) {
            j = (i + 1) % n;
            if (has_grp(d, j))                  /* Anfang der Gruppe    */
                for (j = i, q = 0; q < n && !has_grp(d, j); q++)
                    j = (j + n - 1) % n;
        } else if (has_grp(d, i)) {             /* Ende der Gruppe      */
            for (j = i, q = 0; q < n && !has_grp(d, (j + 1) % n); q++)
                j = (j + 1) % n;
        } else
            j = (i + n - 1) % n;
        if (j == me)
            return c;
        i = j;
        w = wptr(child_n(d, i));
        if (w && w->visible && w->enabled)
            return child_n(d, i);
    }
    return c;
}

/* Standardknopf nachfuehren wie Windows 3.1 (R_DLG): bekommt ein
   Druckknopf ueber den Dialog-Manager den Fokus, wird er Standardknopf
   (BS_DEFPUSHBUTTON), sonst der Knopf zu DM_GETDEFID; DM_GETDEFID selbst
   bleibt */
/* WM_PAINT eines Steuerelements: mit DC in wParam (Delphi: BeginPaint hat
   der Rahmen des Programms schon gerufen) dorthin zeichnen, sonst selbst.
   Vorher blieb das Zahlenfeld von FontChart leer */
short API GetClipBox(HDC h, LPRECT r);
HDC ctl_bp(HWND h, WORD wp, void FAR *pv)
{
    struct paintst FAR *ps = pv;
    if (wp && GetClipBox(wp, &ps->rc)) {
        ps->hdc = wp;
        ps->erase = 0;
        GetClientRect(h, &ps->rc);
        return wp;
    }
    return BeginPaint(h, pv);
}
void ctl_ep(HWND h, WORD wp, void FAR *pv)
{
    if (!wp || ((struct paintst FAR *)pv)->hdc != wp)
        EndPaint(h, pv);
}
static WORD dlgc(HWND c) { return c ? (WORD)send_msg(c, WM_GETDLGCODE, 0, 0) : 0; }
static void def_update(HWND d, HWND nf)
{
    struct dlg *dl = dptr_(d);
    HWND t = (dlgc(nf) & (DLGC_DEFPUSH | DLGC_UNDEFPUSH)) ? nf : dl ? GetDlgItem(d, dl->defid) : 0;
    short i, n = child_cnt(d);
    for (i = 0; i < n; i++) {
        HWND c = child_n(d, i);
        WORD k = dlgc(c);
        if ((k & DLGC_UNDEFPUSH) && c == t)
            send_msg(c, 0x0404, 1, 1);          /* BM_SETSTYLE DEFPUSH  */
        else if ((k & DLGC_DEFPUSH) && c != t)
            send_msg(c, 0x0404, 0, 1);          /* BM_SETSTYLE PUSH     */
    }
}
/* Fokus ueber den Dialog-Manager: Standardknopf, Eingabefeld markiert */
static void dlg_setfocus(HWND d, HWND n)
{
    if (!n || !wptr(n))
        return;
    def_update(d, n);
    SetFocus(n);
    if (wptr(n) && (dlgc(n) & DLGC_HASSETSEL))
        send_msg(n, 0x0401, 0, MAKELONG(0, 0x7FFF));
}

BOOL API IsDialogMessage(HWND d, MSG FAR *m)
{
    struct wnd FAR *dw = wptr(d), FAR *t = wptr(m->hwnd);
    if (!dw || !t || (m->hwnd != d && !dlg_kid(d, m->hwnd)))
        return 0;
    if (m->message == WM_KEYDOWN || m->message == WM_CHAR) {
        HWND f = GetFocus(), fk = dlg_kid(d, f);
        WORD code = f ? (WORD)send_msg(f, WM_GETDLGCODE, 0, (DWORD)m) : 0;   /* wie 3.1: MSG */
        BYTE k = (BYTE)m->wParam;
        if (k == 0x09 && !(code & (DLGC_WANTTAB | DLGC_WANTALLKEYS))) {
            if (m->message == WM_KEYDOWN) {
                HWND n = GetNextDlgTabItem(d, fk ? fk : f, GetKeyState(0x10) < 0);
                if (n)
                    dlg_setfocus(d, n);
            }
            return 1;
        }
        if (k == 0x0D && !(code & DLGC_WANTALLKEYS)) {
            if (m->message == WM_KEYDOWN) {
                /* wie Windows 3.1 (R_DLG): der Knopf mit dem Fokus nur,
                   wenn er Standardknopf ist, sonst DM_GETDEFID (auch ohne
                   Knopf dazu); gesperrter Standardknopf -> nichts. Aus
                   einem mehrzeiligen Feld geht der Fokus zum Knopf */
                struct wnd FAR *fw = wptr(f);
                struct dlg *dl = dptr_(d);
                if (fw && (code & DLGC_DEFPUSH))
                    dlg_cmd(d, fw->id, f);
                else {
                    WORD id = dl ? dl->defid : IDOK;
                    HWND b = GetDlgItem(d, id);
                    if (!b || IsWindowEnabled(b)) {
                        if (b && fw && fw->cls == 5 && (fw->style & 0x0004))
                            dlg_setfocus(d, b);
                        dlg_cmd(d, id, b);
                    }
                }
            }
            return 1;
        }
        if (k == 0x1B) {
            if (m->message == WM_KEYDOWN)
                dlg_cmd(d, IDCANCEL, GetDlgItem(d, IDCANCEL));
            return 1;
        }
        /* Pfeile: innerhalb der Gruppe weiter, Optionsfelder werden dabei
           gewaehlt (wie Windows) */
        if (m->message == WM_KEYDOWN && k >= 0x25 && k <= 0x28 && fk &&
            !(code & (DLGC_WANTARROWS | DLGC_WANTALLKEYS))) {
            HWND n = GetNextDlgGroupItem(d, fk, k == 0x25 || k == 0x26);
            if (n && n != fk) {
                dlg_setfocus(d, n);
                if ((WORD)send_msg(n, WM_GETDLGCODE, 0, 0) & DLGC_RADIO)
                    btn_space(n);
            }
            return 1;
        }
    }
    /* Alt+Buchstabe; ohne Alt wie Windows nur, wenn das Element mit dem
       Fokus keine Zeichen will (sonst gehoert der Buchstabe ihm) */
    if (m->message == WM_SYSCHAR || (m->message == WM_CHAR && (BYTE)m->wParam > ' ' &&
        !((WORD)send_msg(GetFocus(), WM_GETDLGCODE, 0, 0) & (DLGC_WANTCHARS | DLGC_WANTALLKEYS)))) {
        BYTE u = (BYTE)m->wParam;
        short i, n = child_cnt(d);
        u = UPL(u);
        for (i = 0; i < n; i++) {
            HWND c = child_n(d, i);
            struct wnd FAR *cw = wptr(c);
            if (cw && cw->visible && cw->enabled && mnem_of(w_text(cw)) == u) {
                if (cw->cls == 2)               /* STATIC: naechstes, */
                    dlg_setfocus(d, GetNextDlgTabItem(d, c, 0));    /* markiert */
                else if (dlgc(c) & (DLGC_DEFPUSH | DLGC_UNDEFPUSH))
                    btn_space(c);               /* Druckknopf: nur klicken (3.1) */
                else if (cw->cls == 1 && (cw->style & 0x0F) != 7) {
                    dlg_setfocus(d, c);
                    btn_space(c);
                } else
                    dlg_setfocus(d, c);
                return 1;
            }
        }
        /* Kind-Dialog ohne passendes Kuerzel: Menue des Hauptfensters
           (DDK PRNTTEST, R_DLG Kind.*); Windows 3.1 geht dabei an der
           Fensterprozedur des Hauptfensters vorbei */
        if (m->message == WM_SYSCHAR && dw && (dw->style & 0x40000000UL)) {
            HWND top = d;
            while (wptr(top) && (wptr(top)->style & 0x40000000UL) && GetParent(top))
                top = GetParent(top);
            if (top != d)
                DefWindowProc(top, 0x0112, 0xF100, (BYTE)m->wParam);
        }
        /* Hauptfenster mit eigenem Menue, das IsDialogMessage nutzt
           (PIFEDIT): Menueleiste, Alt+Leertaste Systemmenue */
        else if (m->message == WM_SYSCHAR && dw &&
                 (dw->menu || ((BYTE)m->wParam == ' ' && (dw->style & 0x00080000UL))))
            DefWindowProc(d, 0x0112, 0xF100, (BYTE)m->wParam);
        if (m->message == WM_SYSCHAR)
            return 1;
    }
    TranslateMessage(m);
    DispatchMessage(m);
    return 1;
}

/* aus activate() in user.c: h verliert die Aktivierung. Gleich hier merken,
   nicht erst bei WM_ACTIVATE - das kommt bei FX-Programmen spaeter an */
void dlg_keep(HWND h, HWND f)
{
    struct dlg *d = dptr_(h);
    if (d)
        dlg_sf[d - dt] = f && dlg_kid(h, f) ? f : 0;
}
/* SetFocus(f) holt den nicht aktiven Dialog h nach vorn: f gilt als sein
   gemerktes Feld, das Aktivieren laeuft dann nicht ueber das erste Feld
   (R_DLG "Verst.*"). 1 = h ist ein Dialog */
int dlg_want(HWND h, HWND f)
{
    struct dlg *d = dptr_(h);
    if (d && f != h)
        dlg_sf[d - dt] = f;
    return d != 0;
}
/* Dialog h als Kindfenster: merkt sich beim Verstecken und bei
   WM_ACTIVATE(0) sein Feld mit dem Fokus und gibt es ihm bei WM_ACTIVATE(1)
   einmal zurueck (R_MSG "Kweg.*", "Kakt.*"). Das Setup von Access 2.0
   schickt sie selbst; bei eigenstaendigen Dialogen macht es activate()
   ueber dlg_keep */
#pragma code_seg("acq_TEXT")            /* Segment von dlg_TEXT ist voll */
static void dlg_kidact(HWND h, WORD m, WORD wp, short i)
{
    HWND f = GetFocus();
    if (!wp) {
        if (f && dlg_kid(h, f))
            dlg_sf[i] = f;
    } else if (m == 0x0006 && (f = dlg_sf[i]) != 0) {
        dlg_sf[i] = 0;
        if (dlg_kid(h, f))
            SetFocus(f);
    }
}
#pragma code_seg("dlg_TEXT")
/* Fensterprozedur der Dialoge; auch DefDlgProc fuer Dialoge mit eigener
   Klasse (Vorlage nennt eine Klasse des Programms, deren Prozedur alles
   Uebrige an DefDlgProc gibt - so die Medienwiedergabe) */
static LONG dlg_core(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    struct dlg *d = dptr_(h);
    LONG r;
    if (!w)
        return 0;
    if (d && m != WM_DESTROY) {
        *(LONG FAR *)w->extra = 0;      /* DWL_MSGRESULT einer frueheren
           Nachricht gilt nicht weiter (News Xpress: Karteiseiten galten
           als abgelehnt, 26.12.2026)                                     */
        r = call_dlgproc(d, m, wp, lp);
        /* wie Windows: bei diesen Nachrichten gilt der Rueckgabewert der
           Dialogprozedur selbst, nicht DWL_MSGRESULT - WM_CTLCOLOR (Pinsel),
           WM_COMPAREITEM, WM_VKEYTOITEM, WM_CHARTOITEM, WM_QUERYDRAGICON
           (vorher kam bei WM_CTLCOLOR 0 zurueck: Dialoge, die ihren Grund
           grau faerben - Setup von Office -, blieben weiss) */
        if (r && (m == 0x0019 || m == 0x0039 || m == 0x002E || m == 0x002F || m == 0x0037))
            return r;
        if (r && m != WM_PAINT && m != WM_ERASEBKGND)
            return m == WM_INITDIALOG || m == WM_GETDLGCODE ? r : *(LONG FAR *)w->extra;
        if (r && m == WM_ERASEBKGND)
            return 1;
    }
    switch (m) {
    case WM_ERASEBKGND: {
        /* wie Windows: Pinsel ueber WM_CTLCOLOR (CTLCOLOR_DLG) erfragen -
           Programme mit eigener Dialogklasse faerben so ihren Grund */
        HBRUSH b = (HBRUSH)send_msg(h, 0x0019, wp, MAKELONG(h, 4));
        RECT r;
        if (!b) {
            dc_rawfill((HDC)wp, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom, 15);
            return 1;
        }
        GetClientRect(h, &r);
        FillRect((HDC)wp, &r, b);
        return 1;
    }
    case WM_GETFONT:
        /* wie Windows: Schrift des Dialogs (DS_SETFONT, sonst 0 fuer die
           Systemschrift). Vorher 0 ueber DefWindowProc - PowerPoint 4
           fragt sie beim Zeichnen des Tipps-Dialogs ab, merkte sich eine
           fehlende Schrift und meldete danach "Unzureichende
           Systemressourcen. Einige Elemente wurden nicht korrekt
           gezeichnet" */
        return w->font;
    case WM_CLOSE: {                            /* 3.1: nicht bei gesperrtem */
        HWND c = GetDlgItem(h, IDCANCEL);       /* Abbrechen (R_DLG)         */
        if (!c || IsWindowEnabled(c))
            post_msg(h, WM_COMMAND, IDCANCEL, MAKELONG(c, 0));
        return 0;
    }
    case 0x0028: {                              /* WM_NEXTDLGCTL         */
        HWND c = LOWORD(lp) ? (HWND)wp : GetNextDlgTabItem(h, dlg_kid(h, GetFocus()), wp != 0);
        dlg_setfocus(h, c);
        return 0;
    }
    case 0x0400:                                /* DM_GETDEFID           */
        return d ? MAKELONG(d->defid, 0x534B) : 0;
    case 0x0401:                                /* DM_SETDEFID           */
        if (d) {
            HWND nb = GetDlgItem(h, wp), ob = GetDlgItem(h, d->defid);
            if (nb) {                           /* 3.1: Stile nur, wenn */
                if (ob && ob != nb && (dlgc(ob) & DLGC_DEFPUSH))    /* es ihn gibt */
                    send_msg(ob, 0x0404, 0, 1);
                if (dlgc(nb) & DLGC_UNDEFPUSH)
                    send_msg(nb, 0x0404, 1, 1);
            }
            d->defid = wp;
        }
        return 1;
    case 0x0006:                                /* WM_ACTIVATE           */
    case 0x0018:                                /* WM_SHOWWINDOW         */
        if (d && (w->style & WS_CHILD)) {
            dlg_kidact(h, m, wp, d - dt);
            return 0;
        }
        break;
    case WM_SETFOCUS: {
        HWND c = d ? dlg_sf[d - dt] : 0;
        if (d && (w->style & WS_CHILD))
            dlg_sf[d - dt] = 0;
        /* der Dialog selbst darf noch unsichtbar sein */
        if (!c || !wptr(c) || !dlg_kid(h, c) || 
            !(w->visible ? IsWindowVisible(c) : wptr(c)->visible) || !IsWindowEnabled(c))
            c = GetNextDlgTabItem(h, 0, 0);
        if (c) SetFocus(c);
        return 0;
    }
    case 0x0082:                                /* WM_NCDESTROY: Platz frei */
        if (d)                                  /* (die Prozedur hatte sie  */
            d->h = 0;                           /* schon, wie unter 3.1)    */
        break;
    case WM_DESTROY:
        if (d)
            call_dlgproc(d, m, wp, lp);
        if (w->font && w->bux) {                /* Schrift der Vorlage   */
            DeleteObject(w->font);
            w->font = 0;
        }
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
LONG WPROC dlg_proc(HWND h, WORD m, WORD wp, DWORD lp) { return dlg_core(h, m, wp, lp); }

static struct dlg *dnew(HWND h, DWORD proc, WORD hinst, BYTE internal)
{
    short i;
    for (i = 0; i < NDLG && dt[i].h && wptr(dt[i].h); i++)
        ;                                       /* (ohne WM_NCDESTROY frei) */
    if (i == NDLG)
        return 0;
    dt[i].h = h; dt[i].proc = proc; dt[i].hinst = hinst;
    dt[i].internal = internal; dt[i].ended = 0; dt[i].result = 0;
    dt[i].defid = IDOK;
    return &dt[i];
}

static void place(HWND owner, short FAR *x, short FAR *y, short cx, short cy, int center)
{
    struct wnd FAR *o = wptr(owner);
    if (center || !o) {
        *x = (SCR_W - cx) / 2;
        *y = (SCR_H - cy) / 2;
    } else {
        *x += o->cr.left;
        *y += o->cr.top;
    }
    if (*x + cx > SCR_W) *x = SCR_W - cx;
    if (*y + cy > SCR_H) *y = SCR_H - cy;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
}

/* Lage eines Dialogs aus der Vorlage wie Windows 3.1 (R_DLG Lage.*):
   x/y ist der Arbeitsbereich relativ zum Arbeitsbereich des Besitzers,
   ohne Besitzer zum Schirm (nicht mittig - SDK-Beispiel LOWPASS); fx/fy
   = Abstand Fenster -> Arbeitsbereich. Das Fenster steht links auf 8
   Punkte gerundet (Dialogklasse CS_BYTEALIGNWINDOW), am Rand bleibt es
   4 Punkte vor rechts/unten (rechts dann abgerundet), nie unter 0 */
static void place_tpl(HWND owner, short FAR *x, short FAR *y, short cx, short cy,
                      short fx, short fy)
{
    struct wnd FAR *o = wptr(owner);
    short v;
    if (o) {
        *x += o->cr.left;
        *y += o->cr.top;
    }
    *x -= fx;
    *y -= fy;
    *x = (*x + 4) & ~7;
    if (*x + cx > SCR_W - 4) *x = (SCR_W - 4 - cx) & ~7;
    v = SCR_H - 4 - cy;
    if (*y > v) *y = v;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
}

/* Vorlage auswerten und anlegen */
static LPCSTR tstr(BYTE FAR * FAR *pp)
{
    BYTE FAR *p = *pp;
    LPCSTR s = (LPCSTR)p;
    if (*p == 0xFF) {                           /* Ordinalzahl           */
        *pp = p + 3;
        return MKFP(0, *(WORD FAR *)(p + 1));
    }
    while (*p) p++;
    *pp = p + 1;
    return s;
}

static const char *pcls[] = { "BUTTON", "EDIT", "STATIC", "LISTBOX", "SCROLLBAR", "COMBOBOX" };

/* Dialogeinheiten -> Punkte: x * bux / 4, y * buy / 8 */
#define DUX(v)  ((short)(v) * bux / 4)
#define DUY(v)  ((short)(v) * buy / 8)

static int is_w32(struct wnd FAR *w);
HBITMAP API LoadBitmap(WORD hinst, LPCSTR name);
BOOL API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD fl);
static HWND dlg_from(WORD hinst, BYTE FAR *p, HWND owner, DWORD proc, DWORD param, BYTE intl)
{
    DWORD st = *(DWORD FAR *)p;
    BYTE n = p[4], i;
    short bux = 8, buy = 16;
    HFONT hf = 0;
    short x = *(short FAR *)(p + 5), y = *(short FAR *)(p + 7);
    short cx = *(short FAR *)(p + 9), cy = *(short FAR *)(p + 11), wx, wy;
    LPCSTR title, mn, cls;
    HWND h, f;
    HMENU hm = 0;
    struct wnd FAR *w;
    struct dlg *d;
    DWORD vis = st & WS_VISIBLE;
    p += 13;
    mn = tstr(&p);                              /* Menue                 */
    cls = tstr(&p);                             /* Klasse                */
    title = tstr(&p);
    if (!(st & WS_CHILD) && (SELOF(mn) ? *mn != 0 : OFFOF(mn) != 0))
        hm = LoadMenu(hinst, mn);
    if (SELOF(cls) ? !*cls : !OFFOF(cls))
        cls = MKFP(0, 0x8002);                  /* wie Windows (R_DLG Haken): */
                                                /* daran erkennt CTL3D einen  */
                                                /* Dialog, sonst blieb er weiss */
    if (st & DS_SETFONT) {
        /* wie Windows 3.1: Schrift der Vorlage (Punkte bei 96 dpi, fett -
           erst Windows 95 nimmt mit DS_3DLOOK die normale), Einheiten aus
           ihrer mittleren Breite und Hoehe, alle Elemente bekommen sie per
           WM_SETFONT. Vorher: immer 8x16 und die eingebaute Schrift - in
           Office waren Dialoge zu gross und Texte zu breit fuer ihre Felder */
        short pt = *(short FAR *)p;
        LPCSTR face;
        p += 2;
        face = tstr(&p);
        if (pt > 0 && pt < 40 && SELOF(face) && *face)
            hf = CreateFont(-((pt * 4 + 1) / 3), 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0, face);
        if (hf) {
            DWORD bu = gfx_fbase(hf);
            if (!bu) {                          /* nicht verwirklicht    */
                /* vorher am Mass 8x16 erkannt - das hat auch MS Sans
                   Serif 10 fett: der Dialog verlor sie, das Setup von
                   Lotus 1-2-3 bekam auf WM_GETFONT 0 und brach ab */
                DeleteObject(hf);
                hf = 0;
            } else {
                bux = LOWORD(bu);
                buy = HIWORD(bu);
            }
        }
    }
    x = DUX(x); y = DUY(y); cx = DUX(cx); cy = DUY(cy);
    if (st & WS_CHILD) {
        /* Kind-Dialog (PowerPoint 4: Symbolleisten, Tipps): Stil und
           Lage wie in der Vorlage, im Arbeitsbereich des Elternfensters,
           Rahmen nur, wenn die Vorlage einen verlangt. Vorher wurde auch
           er ein Popup mit Dialograhmen - PowerPoint hielt Arbeitsbereich
           und Fenster fuer gleich gross und verkleinerte Leiste und
           Halter im Wechsel, bis der Stapel ueberlief */
        short b;
        if (st & DS_MODALFRAME)
            st |= WS_DLGFRAME;
        b = (st & 0x00040000UL) ? 4 : (st & WS_DLGFRAME) ? 3 : (st & WS_BORDER) ? 1 : 0;
        wx = cx + 2 * b;
        wy = cy + 2 * b + ((st & WS_CAPTION) == WS_CAPTION ? CAPH : 0);
        st &= ~WS_VISIBLE;                      /* die unteren 16 Bit bleiben: MFC */
                                                /* merkt dort CBRS_TOP (Leiste der */
                                                /* Seitenansicht, Visual C++ 1.5)  */
    } else {
        int cap = (st & WS_CAPTION) == WS_CAPTION;
        wx = cx + 6;
        wy = cy + 6 + (cap ? CAPH : 0) + (hm ? MENUH : 0);
        place_tpl(owner, &x, &y, wx, wy, 3, 3 + (cap ? CAPH : 0) + (hm ? MENUH : 0));
        /* WS_POPUP nur, wenn die Vorlage es hat: ohne ist der Dialog wie
           bei Windows ein ueberlappendes Fenster (GetParent 0, Stil wie
           in der Vorlage - MS-Setup-Meldungen) */
        st &= ~(WS_VISIBLE | WS_CHILD | WS_BORDER);    /* DS_* bleiben (3.1) */
        st |= WS_DLGFRAME | (cap ? WS_BORDER : 0) | 0x04000000UL;  /* CLIPSIBLINGS */
    }
    h = CreateWindowEx(0, cls, SELOF(title) ? title : "",
                       st, x, y, wx, wy, owner, hm, hinst, 0);
    w = wptr(h);
    if (!w) {
        if (hm)
            DestroyMenu(hm);
        return 0;
    }
    w->hinst = hinst;
    w->font = hf;
    w->bux = (BYTE)bux;
    w->buy = (BYTE)buy;
    d = dnew(h, proc, hinst, intl);
    if (!d) {
        DestroyWindow(h);
        return 0;
    }
    for (i = 0; i < n; i++) {
        short ix = DUX(*(short FAR *)p), iy = DUY(*(short FAR *)(p + 2));
        short icx = DUX(*(short FAR *)(p + 4)), icy = DUY(*(short FAR *)(p + 6));
        WORD id = *(WORD FAR *)(p + 8);
        DWORD ist = *(DWORD FAR *)(p + 10);
        LPCSTR cls, txt, tx;
        void FAR *dat;
        HWND c;
        p += 14;
        if (*p >= 0x80) {
            cls = (*p - 0x80) < 6 ? pcls[*p - 0x80] : "STATIC";
            p++;
        } else
            cls = tstr(&p);
        /* Nummer statt Text: Win16 bekommt wie unter Windows die Bytes der
           Vorlage (FFh, Nummer) als Text (R_DLG "Nummer") - daran erkennt
           das Bildfeld im Setup von Delphi 1.0 seine Bitmap */
        tx = (LPCSTR)p;
        txt = tstr(&p);
        if (!SELOF(txt) && is_w32(w))
            tx = "";
        dat = is_w32(w) ? 0 : p + 1;            /* lpCreateParams: hinter das */
        p += 1 + *p;                            /* Laengenbyte, auch bei 0    */
                                                /* (BorBtnII, R_DLG "Daten")  */
        c = CreateWindowEx(0x0004L,             /* WS_EX_NOPARENTNOTIFY: 3.1 */
                           cls, tx, ist | WS_CHILD,
                           ix, iy, icx, icy, h, id, hinst, dat);
        if (!c) {
            if (SELOF(cls))
                glogs("Dialog: Steuerelement nicht angelegt, Klasse ", cls);
            else
                glogn("Dialog: Steuerelement nicht angelegt, Klasse #", OFFOF(cls));
        }
        if (c && !SELOF(txt) && OFFOF(txt) && wptr(c)->cls == 2 && is_w32(wptr(c))) {
            WORD ss = (WORD)ist & 0x1F;         /* Bild mit Nummer (Win32) */
            if (ss == 3 || ss == 0x0E)
                send_msg(c, 0x0402, ss == 3, ss == 3 ? LoadIcon(hinst, txt) : LoadBitmap(hinst, txt));
        }
        if (c && !(ist & WS_VISIBLE))
            ShowWindow(c, 0);
        if (c)
            wptr(c)->task = w->task;
        if (c && hf)
            send_msg(c, WM_SETFONT, hf, 0);
    }
    if (hf)                                     /* wie Windows: auch der */
        call_dlgproc(d, WM_SETFONT, hf, 0);     /* Dialogprozedur        */
    {                                           /* Standardknopf der Vorlage */
        HWND b = def_button(h);
        if (b && wptr(b)) d->defid = wptr(b)->id;
    }
    f = GetNextDlgTabItem(h, 0, 0);
    /* wie Windows ueber die Fensterprozedur: ein Programm, das den Dialog
       schon beim Anlegen untergeklassiert hat, sieht die Nachricht dort -
       MFC setzt ihn erst danach in die Mitte (TechGraf) */
    if (send_msg(h, WM_INITDIALOG, f, param) && f) {
        SetFocus(f);                            /* wie Windows: Feld markiert */
        if (wptr(f) && (WORD)send_msg(f, WM_GETDLGCODE, 0, 0) & DLGC_HASSETSEL)
            send_msg(f, 0x0401, 0, MAKELONG(0, 0x7FFF));
    }
    if (vis && wptr(h) && !(d->ended & 1))  /* wie Windows: WS_VISIBLE   */
        ShowWindow(h, 1);               /* der Vorlage nach WM_INITDIALOG */
    return h;
}

WORD load_tpl(WORD hinst, LPCSTR name)
{
    int m = mod_of_inst(hinst);
    DWORD r;
    if (IS_HMOD(hinst))
        m = hinst - HM1;
    r = w16_res_find(m, MKFP(0, 5), name);
    return r ? w16_res_load(m, r) : 0;
}

/* interner Dialog aus einer Vorlage (COMMDLG): proc ist eine GUI-Funktion */
HWND dlg_tpl(const BYTE FAR *tpl, WORD hinst, HWND owner, IDLGPROC proc, DWORD param)
{
    return dlg_from(hinst, (BYTE FAR *)tpl, owner, (DWORD)proc, param, 1);
}

short dlg_run(HWND h, HWND owner)
{
    MSG msg;                            /* je Aufruf: mehrere Programme */
    struct dlg *d = dptr_(h);
    struct wnd FAR *ow = wptr(owner);
    short r;
    int idle = 0;
    if (!d)
        return -1;
    if (ow)
        EnableWindow(owner, 0);
    if (!(d->ended & 1))                        /* EndDialog schon in     */
        ShowWindow(h, 1);                       /* WM_INITDIALOG: nie zu  */
    if (d->ended & 1)                           /* sehen (R_US2 "Dlg*")   */
        ;
    else if (!GetFocus() || !wptr(GetFocus()) || wptr(GetFocus())->parent != h) {
        HWND f = GetNextDlgTabItem(h, 0, 0);
        if (f) SetFocus(f);
    }
    d->ended |= 0x80;
    while (!(d->ended & 1) && wptr(h)) {
        if (cur_task >= 0) {
            /* wie Windows: wird die Schlange leer, einmal WM_ENTERIDLE
               (MSGF_DIALOGBOX, lParam = Dialog) an den Besitzer, ausser
               mit DS_NOIDLEMSG - MAIN.CPL sucht darin die Schriftarten
               fuer "Schriftarten hinzufuegen" */
            if (!idle && ow && !(wptr(h)->style & DS_NOIDLEMSG)
                && !user_get_msg(&msg, 0, 0, 0, 0, 0)) {
                idle = 1;
                send_msg(owner, WM_ENTERIDLE, 0, MAKELONG(h, 0));
                continue;
            }
            if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
                PostQuitMessage(msg.wParam);
                break;
            }
            idle = 0;
            if (hook_msgf(&msg, 0))             /* MSGF_DIALOGBOX        */
                continue;
            if (!IsDialogMessage(h, &msg)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
        } else
            break;
    }
    r = d->result;
    if (ow)
        EnableWindow(owner, 1);
    DestroyWindow(h);
    if (ow)
        SetActiveWindow(owner);
    return r;
}

DWORD API GetTextColor(HDC h);
short API DialogBoxParam(WORD hinst, LPCSTR name, HWND owner, DWORD proc, DWORD param)
{
    WORD sel = load_tpl(hinst, name);
    HWND h;
    if (!sel) {
        glogs("Dialog fehlt: ", SELOF(name) ? name : "(Zahl)");
        glogn(" Nr ", OFFOF(name)); glogn(" hinst ", hinst); glogn(" mod ", (WORD)mod_of_inst(hinst)); glogn(" task ", (WORD)task_of_inst(hinst)); glogn(" find ", (WORD)w16_res_find(mod_of_inst(hinst), MKFP(0, 5), name));
        return -1;
    }
    if (owner)                                  /* schon in WM_INITDIALOG */
        EnableWindow(owner, 0);                 /* gesperrt (R_US2)       */
    h = dlg_from(hinst, MKFP(sel, 0), owner, proc, param, 0);
    seg_del(sel);
    if (h)
        return dlg_run(h, owner);
    if (owner)
        EnableWindow(owner, 1);
    return -1;
}
short API DialogBox(WORD hinst, LPCSTR name, HWND owner, DWORD proc)
{
    return DialogBoxParam(hinst, name, owner, proc, 0);
}
short API DialogBoxIndirectParam(WORD hinst, WORD tpl, HWND owner, DWORD proc, DWORD param)
{
    HWND h;
    if (!tpl)                                   /* 3.1 (R_DLG): 0 */
        return 0;
    if (owner)
        EnableWindow(owner, 0);
    h = dlg_from(hinst, MKFP(tpl, 0), owner, proc, param, 0);
    if (h)
        return dlg_run(h, owner);
    if (owner)
        EnableWindow(owner, 1);
    return -1;
}
short API DialogBoxIndirect(WORD hinst, WORD tpl, HWND owner, DWORD proc)
{
    return DialogBoxIndirectParam(hinst, tpl, owner, proc, 0);
}
HWND API CreateDialogParam(WORD hinst, LPCSTR name, HWND owner, DWORD proc, DWORD param)
{
    WORD sel = load_tpl(hinst, name);
    HWND h;
    if (!sel)
        return 0;
    h = dlg_from(hinst, MKFP(sel, 0), owner, proc, param, 0);
    seg_del(sel);
    if (h && (wptr(h)->style & WS_VISIBLE))
        ShowWindow(h, 1);
    return h;
}
HWND API CreateDialog(WORD hinst, LPCSTR name, HWND owner, DWORD proc)
{
    return CreateDialogParam(hinst, name, owner, proc, 0);
}
HWND API CreateDialogIndirect(WORD hinst, LPCSTR tpl, HWND owner, DWORD proc)
{
    return dlg_from(hinst, (BYTE FAR *)tpl, owner, proc, 0, 0);
}

HWND API CreateDialogIndirectParam(WORD hinst, LPCSTR tpl, HWND owner, DWORD proc,
                                   DWORD param)
{
    return dlg_from(hinst, (BYTE FAR *)tpl, owner, proc, param, 0);
}

BOOL API EndDialog(HWND h, short r)
{
    struct dlg *d = dptr_(h);
    if (!d)
        return 0;
    d->ended |= 1;
    d->result = r;
    /* ohne Modalschleife versteckt Windows 3.1 den Dialog (R_DLG
       "Destroy.vorher": unsichtbar, nicht aktiv, Fokus weg); die
       Schleife zerstoert ihn ohnehin gleich */
    if (!(d->ended & 0x80) && IsWindowVisible(h))
        ShowWindow(h, 0);
    return 1;
}
LONG API DefDlgProc(HWND h, WORD m, WORD wp, DWORD lp) { return dlg_core(h, m, wp, lp); }
void API MapDialogRect(HWND h, LPRECT r)
{
    struct wnd FAR *w = wptr(h);
    short bux = w && w->bux ? w->bux : 8, buy = w && w->buy ? w->buy : 16;
    r->left = DUX(r->left); r->right = DUX(r->right);
    r->top = DUY(r->top); r->bottom = DUY(r->bottom);
}
DWORD API GetDialogBaseUnits(void) { return MAKELONG(8, 16); }

/* interne Dialoge der GUI (COMMDLG) */
HWND dlg_new(HWND owner, LPCSTR title, short x, short y, short cx, short cy,
             IDLGPROC proc, WORD hinst)
{
    HWND h;
    struct dlg *d;
    short wx = cx + 6, wy = cy + 6 + CAPH;
    place(owner, &x, &y, wx, wy, x < 0);
    h = CreateWindowEx(0, MKFP(0, 0xC000 + 5), title,
                       WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME,
                       x, y, wx, wy, owner, 0, hinst, 0);
    if (!h)
        return 0;
    wptr(h)->hinst = hinst;
    d = dnew(h, (DWORD)proc, hinst, 1);
    if (!d) {
        DestroyWindow(h);
        return 0;
    }
    return h;
}
HWND dlg_item(HWND d, LPCSTR cls, LPCSTR text, DWORD style, short x, short y,
              short cx, short cy, WORD id)
{
    struct wnd FAR *w = wptr(d);
    HWND c = CreateWindowEx(0, cls, text, style | WS_CHILD | WS_VISIBLE, x, y, cx, cy,
                            d, id, w ? w->hinst : 0, 0);
    if (c && w)
        wptr(c)->task = w->task;
    return c;
}

/* ---- Hilfen fuer Steuerelemente im Dialog ---- */
BOOL API SetDlgItemText(HWND d, short id, LPCSTR s) { return SetWindowText(GetDlgItem(d, id), s); }
short API GetDlgItemText(HWND d, short id, LPSTR s, short n) { return GetWindowText(GetDlgItem(d, id), s, n); }
void API SetDlgItemInt(HWND d, short id, WORD v, BOOL sgn)
{
    static char b[8];
    short i = 7;
    BYTE neg = sgn && (short)v < 0;
    if (neg) v = (WORD)-(short)v;
    b[7] = 0;
    do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v && i > 1);
    if (neg) b[--i] = '-';
    SetDlgItemText(d, id, b + i);
}
WORD API GetDlgItemInt(HWND d, short id, BOOL FAR *ok, BOOL sgn)
{
    static char b[16];
    short i = 0;
    long v = 0;
    BYTE neg = 0, any = 0;
    GetDlgItemText(d, id, b, sizeof(b));
    while (b[i] == ' ') i++;
    if (sgn && b[i] == '-') { neg = 1; i++; }
    for (; b[i] >= '0' && b[i] <= '9'; i++) {
        if (v < 100000L) v = v * 10 + (b[i] - '0');
        any = 1;
    }
    if (v > (sgn ? (neg ? 32768L : 32767L) : 65535L)) {   /* 3.1: Ueberlauf */
        if (ok) *ok = 0;                                    /* liefert 0      */
        return 0;
    }
    if (ok) *ok = any && !b[i];                 /* 3.1: auch Leerzeichen dahinter */
    return (WORD)(neg ? -v : v);                /* ist ein Fehler (Wert bleibt)   */
}
BOOL API CheckDlgButton(HWND d, short id, WORD c) { send_msg(GetDlgItem(d, id), 0x0401, c, 0); return 1; }
WORD API IsDlgButtonChecked(HWND d, short id) { return (WORD)send_msg(GetDlgItem(d, id), 0x0400, 0, 0); }
void API CheckRadioButton(HWND d, short a, short b, short c)
{
    short i;
    for (i = a; i <= b; i++)
        send_msg(GetDlgItem(d, i), 0x0401, i == c, 0);
}
short API GetDlgCtrlID(HWND h) { struct wnd FAR *w = wptr(h); return w ? w->id : 0; }

/* ---- BUTTON ---- */
#define BS_TYPE(w)  ((w)->style & 0x0F)
static void edge(HDC dc, short l, short t, short r, short b, BYTE c1, BYTE c2)
{
    dc_rawfill(dc, l, t, r - 1, t + 1, c1);
    dc_rawfill(dc, l, t, l + 1, b - 1, c1);
    dc_rawfill(dc, l, b - 1, r, b, c2);
    dc_rawfill(dc, r - 1, t, r, b, c2);
}
/* vertiefter Rand, 2 breit (Steuerelemente auf grauem Grund, look3) */
void ui_sunk(HDC dc, short l, short t, short r, short b)
{
    edge(dc, l, t, r, b, 8, 15);
    edge(dc, l + 1, t + 1, r - 1, b - 1, 0, 7);
}
/* graue Fenster der FX-Programme (Klassenpinsel LTGRAY_BRUSH, Dialog mit
   DS_3DLOOK): Felder, Kaestchen und Rahmen darauf vertieft wie im Task-
   Manager (das Kombinationsfeld gibt es weiter). Win16-Programme sehen aus
   wie unter Windows 3.1 */
HGDIOBJ API GetStockObject(short i);
HBRUSH API GetSysColorBrush(WORD i);
void look3_init(struct wnd FAR *w, struct wnd FAR *p, HBRUSH bg, WORD hinst)
{
    if (!px_is_inst(hinst))
        return;
    if (!w->internal)
        w->look3 = bg == (HBRUSH)GetStockObject(1) || bg == GetSysColorBrush(15);
    else if (w->cls == 6)                       /* oder farbiger Grund    */
        w->look3 = (w->style & 4) != 0 || face_br();
    if ((w->style & WS_CHILD) && p && p->look3) {
        w->b3 = 1;
        if (w->cls == 9)
            w->look3 = 1;
    }
}
static void frame(HDC dc, short l, short t, short r, short b, BYTE c)
{
    dc_rawfill(dc, l, t, r, t + 1, c);
    dc_rawfill(dc, l, b - 1, r, b, c);
    dc_rawfill(dc, l, t, l + 1, b, c);
    dc_rawfill(dc, r - 1, t, r, b, c);
}
static void mtxt(HDC dc, HGDIOBJ f, short x, short y, LPCSTR s, BYTE fg)
{
    static char __far b[256];           /* wie lb in static_proc       */
    short n = 0, ul = -1;
    for (; *s && n < 255; s++) {
        if (*s == '&' && s[1] && s[1] != '&') { ul = n; continue; }
        if (*s == '&') s++;
        b[n++] = *s;
    }
    dc_ftext(dc, f, x, y, b, n, fg);
    if (ul >= 0) {
        short ux = x + gfx_ftextw(f, b, ul), fh = gfx_fh(f);
        dc_rawfill(dc, ux, y + fh - 2, ux + gfx_ftextw(f, b + ul, 1) - 1, y + fh - 1, fg);
    }
}
/* Breite in Punkten ohne die &-Zeichen (proportional wie mtxt) */
static short mwid(HGDIOBJ f, LPCSTR s)
{
    static char __far b[256];
    short n = 0;
    for (; *s && n < 255; s++) {
        if (*s == '&' && s[1] && s[1] != '&') continue;
        if (*s == '&') s++;
        b[n++] = *s;
    }
    return gfx_ftextw(f, b, n);
}

/* WM_SETFONT/WM_GETFONT der Steuerelemente (wie Windows: der Dialog gibt
   seine Schrift aus der Vorlage allen Elementen, Programme setzen eigene).
   -> 1 = erledigt, Ergebnis in *r */
int ctl_font(HWND h, WORD m, WORD wp, DWORD lp, LONG FAR *r)
{
    struct wnd FAR *w = wptr(h);
    if (!w || (m != WM_SETFONT && m != WM_GETFONT))
        return 0;
    if (m == WM_GETFONT)
        *r = w->font;
    else {
        w->font = wp;
        *r = 0;
        if (LOWORD(lp))
            InvalidateRect(h, 0, 1);
    }
    return 1;
}

static void radio_group(HWND h)                 /* andere Optionsfelder   */
{
    struct wnd FAR *w = wptr(h);
    short i, me, a, b;
    HWND d = w->parent;
    short n = child_cnt(d);
    me = child_idx(d, h);
    for (a = me; a > 0; a--) {
        struct wnd FAR *c = wptr(child_n(d, a));
        if (c && (c->style & WS_GROUP)) break;
    }
    for (b = me + 1; b < n; b++) {
        struct wnd FAR *c = wptr(child_n(d, b));
        if (c && (c->style & WS_GROUP)) break;
    }
    for (i = a; i < b; i++) {
        HWND c = child_n(d, i);
        struct wnd FAR *cw = wptr(c);
        if (c != h && cw && cw->cls == 1 && (BS_TYPE(cw) == 4 || BS_TYPE(cw) == 9) && cw->extra[1]) {
            cw->extra[1] = 0;
            InvalidateRect(c, 0, 0);
        }
    }
}

static void btn_click(HWND h, struct wnd FAR *w)
{
    switch (BS_TYPE(w)) {
    case 3: w->extra[1] = !w->extra[1]; break;              /* AUTOCHECKBOX */
    case 6: w->extra[1] = (w->extra[1] + 1) % 3; break;     /* AUTO3STATE   */
    case 9: w->extra[1] = 1; radio_group(h); break;         /* AUTORADIO    */
    }
    InvalidateRect(h, 0, 0);
    send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(h, 0));    /* wie 3.1: gesendet */
}

/* wie Windows 3.1 (R_CTL USER.Ctl.Farbe): Farben beim Elternteil
   erfragen (WM_CTLCOLOR, Art type), rc (Client) mit dem Pinsel fuellen;
   *fg wird die Textfarbe des DC, wenn ein Pinsel kam und das Feld an
   ist. Ohne Pinsel (0) zeichnet der Aufrufer wie bisher. */
HBRUSH ctl_color(HWND h, HDC dc, WORD type, const RECT FAR *rc, BYTE FAR *fg)
{
    struct wnd FAR *w = wptr(h);
    HWND p;
    HBRUSH br;
    if (!w)
        return 0;
    p = w->parent ? w->parent : w->owner;
    if (!p)
        return 0;
    br = (HBRUSH)send_msg(p, 0x0019, (WORD)dc, MAKELONG(h, type));
    if (!br)
        return 0;
    if (rc)
        FillRect(dc, rc, br);
    if (fg && w->enabled)
        *fg = rgb2c(GetTextColor(dc));
    return br;
}

/* Bild eines Steuerelements von Windows 95 (nur Win32-Programme): Symbol
   oder Bitmap, in der Mitte von r (oben links mit mid = 0) */
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
BOOL  API BitBlt(HDC d, short x, short y, short w, short h, HDC s, short sx, short sy, DWORD rop);
short API DrawText(HDC h, LPCSTR s, short n, RECT FAR *r, WORD fmt);
DWORD API SetTextColor(HDC h, DWORD c);
#define BS_IMG      0x00C0              /* BS_ICON 40h, BS_BITMAP 80h     */
#define BS_PUSHLIKE 0x1000
#define BS_MULTI    0x2000
static int is_w32(struct wnd FAR *w) { return w->task >= 0 && w32_task(w->task); }
static int img_size(WORD img, int bmp, short FAR *cx, short FAR *cy)
{
    short b[7];
    if (!img)
        return 0;
    *cx = *cy = 32;
    if (bmp) {
        if (GetObject(img, 14, b) < 14)
            return 0;
        *cx = b[1]; *cy = b[2];
    }
    return 1;
}
static void img_draw(HDC dc, const RECT FAR *r, WORD img, int bmp, int mid, short ofs)
{
    short cx, cy, x = r->left, y = r->top;
    HGDIOBJ o;
    HDC m;
    if (!img_size(img, bmp, &cx, &cy))
        return;
    if (mid) {
        x += (r->right - r->left - cx) / 2 + ofs;
        y += (r->bottom - r->top - cy) / 2 + ofs;
    }
    if (!bmp) {
        DrawIcon(dc, x, y, img);
        return;
    }
    if ((m = CreateCompatibleDC(dc)) != 0) {
        o = SelectObject(m, img);
        BitBlt(dc, x, y, cx, cy, m, 0, 0, 0x00CC0020UL);
        SelectObject(m, o);
        DeleteDC(m);
    }
}
#define IMGW(w) (*(WORD FAR *)((w)->extra + 4))     /* Bild von STM_/BM_SETIMAGE */

/* vertiefter Kreis: 8 Schatten, 0 schwarz, w weiss, 7 hellgrau, . Grund */
static void radio3(HDC dc, short x, short y)
{
    static const char __far k3[] =
        "....8888...." "..88000088.." ".800wwww007." ".80wwwwww7w."
        "80wwwwwwww7w" "80wwwwwwww7w" "80wwwwwwww7w" "80wwwwwwww7w"
        ".80wwwwww7w." ".877wwww77w." "..ww7777ww.." "....wwww....";
    short i, j, n;
    const char __far *p = k3;
    for (j = 0; j < 12; j++, p += 12)
        for (i = 0; i < 12; i = n) {
            for (n = i + 1; n < 12 && p[n] == p[i]; n++)
                ;
            if (p[i] != '.')
                dc_rawfill(dc, x + i, y + j, x + n, y + j + 1,
                           (BYTE)(p[i] == 'w' ? 15 : p[i] - '0'));
        }
}

LONG WPROC button_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    LONG fr;
    if (!w)
        return 0;
    if (ctl_font(h, m, wp, lp, &fr))
        return fr;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        HDC dc = ctl_bp(h, wp, (void FAR *)&ps);
        short l = w->cr.left, t = w->cr.top, r = w->cr.right, b = w->cr.bottom;
        HGDIOBJ f = w->font;
        short fh = gfx_fh(f), ty = (t + b - fh) / 2, tw = mwid(f, w_text(w));
        short ky = (t + b - 16) / 2;            /* Kaestchen/Kreis: 16 hoch */
        BYTE fg = w->enabled ? 0 : 8;
        int foc = GetFocus() == h, dn = w->extra[0] & 1, ck = w->extra[1];
        RECT rc;
        HBRUSH cb = 0;
        BYTE b3 = w->b3;
        short bl = l, tl = l + 18;              /* Kaestchen, Text           */
        GetClientRect(h, &rc);
        if (w->style & 0x0020) {                /* BS_LEFTTEXT: Text links,  */
            bl = r - 12;                        /* Kaestchen/Kreis rechts    */
            tl = l + 2;                         /* (DTA aus dem DDK)         */
        }
        if (BS_TYPE(w) != 0x0B)                 /* 3.1: Knopf, Kaestchen, Rahmen */
            cb = ctl_color(h, dc, 3, 0, &fg);   /* fragen CTLCOLOR_BTN    */
        if (cb && cb == face_br())              /* farbiger Dialoggrund:  */
            b3 = 1;                             /* Felder weiss, vertieft */
        switch (is_w32(w) && (w->style & BS_PUSHLIKE) && BS_TYPE(w) < 7 ? 0 : BS_TYPE(w)) {
        case 2: case 3: case 5: case 6:                     /* Kaestchen     */
            if (cb) FillRect(dc, &rc, cb); else
            dc_rawfill(dc, l, t, r, b, 15);
            if (b3) {
                dc_rawfill(dc, bl, ky + 2, bl + 12, ky + 14, 15);
                ui_sunk(dc, bl, ky + 2, bl + 12, ky + 14);
            } else
                frame(dc, bl, ky + 2, bl + 12, ky + 14, 0);
            if (ck == 1) {
                short k;
                for (k = 0; k < 8; k++) {
                    dc_rawfill(dc, bl + 2 + k, ky + 4 + k, bl + 3 + k, ky + 5 + k, 0);
                    dc_rawfill(dc, bl + 9 - k, ky + 4 + k, bl + 10 - k, ky + 5 + k, 0);
                }
            } else if (ck == 2)
                dc_rawfill(dc, bl + 2, ky + 4, bl + 10, ky + 12, 7);
            mtxt(dc, f, tl, ty, w_text(w), fg);
            if (foc) frame(dc, tl - 2, ty, tl + 2 + tw, ty + fh, 7);
            break;
        case 4: case 9: {                                   /* Optionsfeld   */
            static const BYTE rr[12][2] = { {4,8},{2,10},{1,11},{1,11},{0,12},{0,12},
                                            {0,12},{0,12},{1,11},{1,11},{2,10},{4,8} };
            short k;
            if (cb) FillRect(dc, &rc, cb); else
            dc_rawfill(dc, l, t, r, b, 15);
            if (b3)
                radio3(dc, bl, ky + 2);
            else {
            for (k = 0; k < 12; k++) {
                dc_rawfill(dc, bl + rr[k][0], ky + 2 + k, bl + rr[k][0] + 1, ky + 3 + k, 0);
                dc_rawfill(dc, bl + rr[k][1] - 1, ky + 2 + k, bl + rr[k][1], ky + 3 + k, 0);
            }
            dc_rawfill(dc, bl + 4, ky + 2, bl + 8, ky + 3, 0);
            dc_rawfill(dc, bl + 4, ky + 13, bl + 8, ky + 14, 0);
            }
            if (ck)
                dc_rawfill(dc, bl + 4, ky + 6, bl + 8, ky + 10, 0);
            mtxt(dc, f, tl, ty, w_text(w), fg);
            if (foc) frame(dc, tl - 2, ty, tl + 2 + tw, ty + fh, 7);
            break;
        }
        case 7:                                             /* Gruppenrahmen */
            if (b3) {                        /* Rille                  */
                frame(dc, l + 1, t + fh / 2 + 1, r, b, 15);
                frame(dc, l, t + fh / 2, r - 1, b - 1, 8);
            } else
                frame(dc, l, t + fh / 2, r, b, 0);
            if (*w_text(w)) {                   /* Titel auf dem Pinsel   */
                rc.left = 6; rc.right = 10 + tw; rc.bottom = fh;
                if (cb) FillRect(dc, &rc, cb); else
                dc_rawfill(dc, l + 6, t, l + 10 + tw, t + fh, 15);
                mtxt(dc, f, l + 8, t, w_text(w), fg);
            }
            break;
        case 0x0B: {                                        /* BS_OWNERDRAW: */
            WORD di[13];                    /* das Elternfenster zeichnet   */
            di[0] = 4; di[1] = w->id; di[2] = 0; di[3] = 1;     /* ODT_BUTTON, ODA_DRAWENTIRE */
            di[4] = (dn ? 1 : 0) | (foc ? 0x10 : 0) | (w->enabled ? 0 : 4);
            di[5] = h; di[6] = dc;
            di[7] = 0; di[8] = 0; di[9] = r - l; di[10] = b - t;
            di[11] = di[12] = 0;
            send_msg(GetParent(h), 0x002B, w->id, (DWORD)(void FAR *)di);
            break;
        }
        default:                                            /* Druckknopf    */
            if (BS_TYPE(w) > 1 && ck)
                dn = 1;                         /* BS_PUSHLIKE: gewaehlt  */
            if (BS_TYPE(w) == 1 || foc) {       /* Vorgabe: schwarzer Rand wie */
                frame(dc, l, t, r, b, 0);       /* Windows; er lag ausserhalb  */
                ui_bevel(dc, l + 1, t + 1, r - 1, b - 1, dn);   /* des Fensters */
            } else                              /* und war nie zu sehen        */
                ui_bevel(dc, l, t, r, b, dn);
            if ((w->style & (BS_IMG | BS_MULTI)) && is_w32(w)) {
                if (w->style & BS_IMG) {
                    img_draw(dc, &rc, IMGW(w), (w->style & 0x80) != 0, 1, dn);
                } else {                        /* BS_MULTILINE           */
                    RECT q;
                    HGDIOBJ of = f ? SelectObject(dc, f) : 0;
                    q = rc; q.left += 3; q.right -= 3; q.bottom = 0;
                    DrawText(dc, w_text(w), -1, &q, 0x0411);    /* CENTER, WORDBREAK, CALCRECT */
                    ty = (rc.bottom - q.bottom) / 2;
                    if (ty < 0)
                        ty = 0;
                    q.left = 3 + dn; q.right = rc.right - 3 + dn;
                    q.top = ty + dn; q.bottom += ty + dn;
                    SetTextColor(dc, w->enabled ? GetSysColor(18) : 0x808080UL);
                    SetBkMode(dc, 1);
                    DrawText(dc, w_text(w), -1, &q, 0x0011);
                    if (of)
                        SelectObject(dc, of);
                }
                if (foc)
                    frame(dc, l + 4, t + 4, r - 4, b - 4, 8);
                break;
            }
            if (w->enabled && fg == sysc(8))
                fg = sysc(18);                  /* COLOR_BTNTEXT          */
            mtxt(dc, f, (l + r - tw) / 2 + dn, ty + dn, w_text(w), fg);
            if (foc)
                frame(dc, (l + r - tw) / 2 - 3, ty, (l + r + tw) / 2 + 3, ty + fh, 8);
            break;
        }
        ctl_ep(h, wp, (void FAR *)&ps);
        return 0;
    }
    case WM_KILLFOCUS: {                        /* gedrueckt und Fokus weg: */
        BYTE o = w->extra[0];                   /* losgelassen; mit der     */
        if (o & 6) {                            /* Leertaste zaehlt es als  */
            w->extra[0] = 0;                    /* Klick (R_US2 "Knopf")    */
            ReleaseCapture();
            if ((o & 5) == 5)
                btn_click(h, w);
        }
        InvalidateRect(h, 0, 0);
        return 0;
    }
    case WM_SETFOCUS:                           /* 3.1 (R_DLG): Optionsfeld */
        if ((BS_TYPE(w) == 4 || BS_TYPE(w) == 9) && !(w->extra[0] & 2) &&    /* meldet */
            !w->extra[1])                       /* ungewaehlt BN_CLICKED */
            send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(h, 0));
    case WM_ENABLE:
        InvalidateRect(h, 0, 0);
        return 0;
    case WM_GETDLGCODE:
        if (BS_TYPE(w) == 7) return DLGC_STATIC;
        if (BS_TYPE(w) == 4 || BS_TYPE(w) == 9) return DLGC_BUTTON | DLGC_RADIO;
        return DLGC_BUTTON | (BS_TYPE(w) == 1 ? DLGC_DEFPUSH : BS_TYPE(w) == 0 ? DLGC_UNDEFPUSH : 0);
    case WM_LBUTTONDBLCLK:                      /* Optionsfeld, Eigenzeichner: */
        if ((BS_TYPE(w) == 4 || BS_TYPE(w) == 8 || BS_TYPE(w) == 0x0B) && !px_is(w->task)) {
            if (GetFocus() != h) SetFocus(h);   /* BN_DOUBLECLICKED statt   */
            send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(h, 5)); /* Klick */
            return 0;
        }
    case WM_LBUTTONDOWN:                        /* extra[0]: Bit 0 gedrueckt, */
                                                /* Bit 1 Maus verfolgt (3.1: 60h), */
                                                /* Bit 2 Leertaste (20h)  */
        w->extra[0] = 3;                        /* auch der Gruppenrahmen (R_CTL) */
        SetCapture(h);
        if (GetFocus() != h) SetFocus(h);
        InvalidateRect(h, 0, 0);
        return 0;
    case WM_MOUSEMOVE_:                         /* hinausgezogen: nicht    */
        if (w->extra[0] & 2) {                  /* mehr gedrueckt; was beim */
            short x = LOWORD(lp), y = HIWORD(lp);   /* Loslassen zaehlt    */
            BYTE in = x >= 0 && y >= 0 && x < w->cr.right - w->cr.left && y < w->cr.bottom - w->cr.top;
            if ((w->extra[0] & 1) != in) {
                w->extra[0] ^= 1;
                InvalidateRect(h, 0, 0);
            }
        }
        return 0;
    case WM_LBUTTONUP: {
        BYTE o = w->extra[0];
        ReleaseCapture();
        if (o) {
            w->extra[0] = 0;
            InvalidateRect(h, 0, 0);
            if ((o & 3) == 3)
                btn_click(h, w);
        }
        return 0;
    }
    case WM_KEYDOWN:                            /* Leertaste: druecken ... */
        if (wp == 0x20 && BS_TYPE(w) != 7 && !(w->extra[0] & 3)) {
            w->extra[0] |= 5;
            SetCapture(h);
            InvalidateRect(h, 0, 0);
        }
        return 0;
    case WM_KEYUP:                              /* ... und beim Loslassen klicken */
        if (wp == 0x20 && (w->extra[0] & 5) == 5) {
            w->extra[0] = 0;
            ReleaseCapture();
            InvalidateRect(h, 0, 0);
            btn_click(h, w);
        }
        return 0;
    case 0x0400: return w->extra[1];                        /* BM_GETCHECK   */
    case 0x0401: {                                          /* BM_SETCHECK   */
        BYTE t = BS_TYPE(w), v;                 /* 3.1: Knopf, Rahmen, Eigen- */
        if (t == 0 || t == 1 || t == 7 || t == 8 || t == 0x0B)  /* zeichner: nichts */
            return 0;
        v = (t == 5 || t == 6) ? (BYTE)wp : (wp ? 1 : 0);  /* nur 3STATE kennt 2 */
        if (w->extra[1] != v) {
            w->extra[1] = v;
            InvalidateRect(h, 0, 0);
        }
        return 0;
    }
    case 0x0402:                                            /* BM_GETSTATE   */
        return w->extra[1] | (w->extra[0] & 1 ? 4 : 0) | (GetFocus() == h ? 8 : 0)
               | (w->extra[0] & 2 ? 0x60 : w->extra[0] & 4 ? 0x20 : 0);
    case 0x0403:                                            /* BM_SETSTATE   */
        w->extra[0] = (w->extra[0] & 6) | (wp ? 1 : 0);
        InvalidateRect(h, 0, 0);
        return 0;
    case 0x0404:                                            /* BM_SETSTYLE   */
        w->style = (w->style & ~0x0FUL) | (wp & 0x0F);
        cw_gen++;                       /* Gruppenrahmen verdecken nichts */
        InvalidateRect(h, 0, 0);
        return 0;
    case 0x0405:                                /* BM_CLICK (Windows 95)  */
        if (is_w32(w) && w->enabled) {
            send_msg(h, WM_LBUTTONDOWN, 0, 0);
            send_msg(h, WM_LBUTTONUP, 0, 0);
        }
        return 0;
    case 0x0406:                                /* BM_GETIMAGE, _SETIMAGE */
    case 0x0407:
        if (is_w32(w)) {
            WORD o = IMGW(w);
            if (m == 0x0407) {
                IMGW(w) = LOWORD(lp);
                InvalidateRect(h, 0, 0);
            }
            return o;
        }
        break;
    case WM_SETTEXT:
        DefWindowProc(h, m, wp, lp);
        InvalidateRect(h, 0, 0);
        return 1;
    }
    return DefWindowProc(h, m, wp, lp);
}

/* ---- STATIC ---- */
/* WM_WINDOWPOSCHANGING (m 46h) bzw. -CHANGED (47h) mit den Flags f, Lage
   wie jetzt (Kinder relativ zum Elternteil); wie Windows 3.1 (R_MSG) nur
   synchron an Fenster des laufenden Tasks - die Struktur liegt auf dem
   Stapel, gepostet waere sie schon ueberschrieben. SetWindowPos/MoveWindow
   (wpos_geo) melden mit 46h die neue Lage und nehmen an, was das Programm
   daran aendert */
void wpos_msg(HWND h, WORD m, WORD f)
{
    struct wnd FAR *w = wptr(h), FAR *p;
    WORD wpos[7];                       /* hwnd, after, x, y, cx, cy, flags */
    if (!w || cur_task < 0 || (!w->internal && w->task != cur_task))
        return;
    p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    wpos[0] = h; wpos[1] = 0;
    wpos[2] = w->wr.left - (p ? p->cr.left : 0);
    wpos[3] = w->wr.top - (p ? p->cr.top : 0);
    wpos[4] = w->wr.right - w->wr.left;
    wpos[5] = w->wr.bottom - w->wr.top;
    wpos[6] = f;
    send_msg(h, m, 0, (DWORD)(void FAR *)wpos);
}
/* WM_WINDOWPOSCHANGING mit der neuen Lage q[2..6] (x, y, cx, cy, Flags) vor
   SetWindowPos/MoveWindow; was das Programm aendert, gilt */
void wpos_ask(HWND h, short FAR *q)
{
    struct wnd FAR *w = wptr(h), FAR *p;
    WORD f = q[6];
    if (cur_task < 0 || (!w->internal && w->task != cur_task))
        return;
    p = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    q[0] = h; q[1] = 0;
    if (f & 2) {                                /* bleibt: wie jetzt     */
        q[2] = w->wr.left - (p ? p->cr.left : 0);
        q[3] = w->wr.top - (p ? p->cr.top : 0);
    }
    if (f & 1) {
        q[4] = w->wr.right - w->wr.left;
        q[5] = w->wr.bottom - w->wr.top;
    }
    send_msg(h, 0x0046, 0, (DWORD)(void FAR *)q);
    q[6] = (f & ~3) | (q[6] & 3);
}

/* Abstand der Tabulatoren: 8 mittlere Zeichenbreiten; 0: Text ohne */
BOOL API GetTextMetrics(HDC h, void FAR *tm);
static short tab_w(HDC dc, HGDIOBJ f, LPCSTR s)
{
    static short tm[16];
    HGDIOBJ o;
    while (*s && *s != '\t')
        s++;
    if (!*s)
        return 0;
    o = f ? SelectObject(dc, f) : 0;
    GetTextMetrics(dc, (void FAR *)tm);
    if (o)
        SelectObject(dc, o);
    return tm[5] > 0 ? 8 * tm[5] : 64;
}

static void stxt(HDC dc, HGDIOBJ f, short x, short y, LPCSTR s, BYTE fg, WORD nopre)
{
    if (nopre)                                  /* SS_NOPREFIX           */
        dc_ftext(dc, f, x, y, s, fstrlen(s), fg);
    else
        mtxt(dc, f, x, y, s, fg);
}

/* STATIC von Windows 95: SS_BITMAP, STM_SETIMAGE/GETIMAGE (402h/403h),
   SS_NOTIFY. Rueckgabe 1: erledigt, Ergebnis in *res */
static int st95(HWND h, struct wnd FAR *w, WORD m, WORD wp, DWORD lp, LONG FAR *res)
{
    WORD ss = (WORD)w->style & 0x1F, FAR *im = (WORD FAR *)w->extra;
    short cx, cy;
    (void)wp;
    *res = 0;
    switch (m) {
    case 0x0402: case 0x0403:
        if (ss != 3 && ss != 0x0E)
            return 1;
        *res = *im;
        if (m == 0x0402) {
            *im = LOWORD(lp);
            /* wie Windows: das Feld nimmt die Groesse des Bildes an, ausser
               mit SS_CENTERIMAGE oder SS_REALSIZEIMAGE */
            if (ss == 0x0E && !(w->style & 0x0A00) && img_size(*im, 1, &cx, &cy))
                SetWindowPos(h, 0, 0, 0, cx + (w->wr.right - w->wr.left) - (w->cr.right - w->cr.left),
                             cy + (w->wr.bottom - w->wr.top) - (w->cr.bottom - w->cr.top), 0x16);
            InvalidateRect(h, 0, 1);
        }
        return 1;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:     /* STN_CLICKED, _DBLCLK */
        if (!(w->style & 0x0100) || !w->parent)
            return 0;
        send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(h, m == WM_LBUTTONDOWN ? 0 : 1));
        return 1;
    case 0x0001:                                /* WM_CREATE: Name des Bildes */
        if (ss == 0x0E) {
            LPCSTR nm = *(LPCSTR FAR *)((BYTE FAR *)lp + 22);
            WORD hi = *(WORD FAR *)((BYTE FAR *)lp + 4);
            if (nm && SELOF(nm) && *nm)
                st95(h, w, 0x0402, 0, LoadBitmap(hi, nm), res);
            *res = 0;
            return 1;
        }
    }
    return 0;
}
/* Ein Symbol-Feld ist unter Windows immer so gross wie das Symbol, was auch
   verlangt war (R_DLG "Symbol.*"): Excel 5 legt es mit 0 x 0 an */
static void ic_size(HWND h, struct wnd FAR *w)
{
    WORD ic = *(WORD FAR *)w->extra, cx = 32, cy = 32;  /* fehlt es: 32  */
    if (is_w32(w) && (w->style & 0x0200))       /* SS_CENTERIMAGE        */
        return;
    if (icon_is(ic)) {                          /* Info-Fenster: 64 x 64 */
        cx = ((WORD FAR *)MKFP(ic, 0))[2];
        cy = ((WORD FAR *)MKFP(ic, 0))[3];
    }
    SetWindowPos(h, 0, 0, 0, cx, cy, 0x0016);
}
LONG WPROC static_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    LONG fr;
    if (!w)
        return 0;
    if (is_w32(w) && st95(h, w, m, wp, lp, &fr))
        return fr;
    if (ctl_font(h, m, wp, lp, &fr))
        return fr;
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_GETDLGCODE)
        return DLGC_STATIC;
    if ((w->style & 0x1F) == 3) {               /* SS_ICON: Symbol im Wort 0 */
        WORD FAR *ic = (WORD FAR *)w->extra;
        if (m == 0x0001) {                      /* WM_CREATE: Text = Name */
            LPCSTR nm = *(LPCSTR FAR *)((BYTE FAR *)lp + 22);
            /* Instanz aus CREATESTRUCT: w->hinst eingebauter Klassen
               ist die GUI (PRNTTEST: Symbol "MAINICON" fehlte) */
            WORD hi = *(WORD FAR *)((BYTE FAR *)lp + 4);
            if (SELOF(nm) && (BYTE)*nm == 0xFF) /* Nummer aus der Vorlage */
                nm = MKFP(0, *(WORD FAR *)(nm + 1));
            if (nm && (SELOF(nm) ? *nm : OFFOF(nm))) {
                *ic = LoadIcon(hi || !SELOF(nm) ? hi : w->hinst, nm);
                if (!*ic && !SELOF(nm))         /* Systemsymbol (IDI_*)  */
                    *ic = LoadIcon(0, nm);
                ic_size(h, w);
            } else
                *ic = 0;
            return 0;
        }
        if (m == 0x0400 || m == 0x0401) {       /* STM_SETICON/GETICON   */
            WORD o = *ic;
            if (m == 0x0400) {
                *ic = wp;
                if (wp)
                    ic_size(h, w);
                InvalidateRect(h, 0, 1);
            }
            return o;
        }
        if (m == WM_SETTEXT)
            return 1;
    }
    if (m == WM_SETTEXT) {
        DefWindowProc(h, m, wp, lp);
        InvalidateRect(h, 0, 1);
        return 1;
    }
    if (m == WM_PAINT) {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        HDC dc = ctl_bp(h, wp, (void FAR *)&ps);
        short l = w->cr.left, t = w->cr.top, r = w->cr.right, b = w->cr.bottom;
        WORD ss = (WORD)(w->style & 0x1F);
        BYTE fg = w->enabled ? 0 : 8;
        HBRUSH cb = 0;
        if (w->parent && ss != 0x0A && (ss < 4 || (ss > 9 && ss < 0x10))) {
            /* wie Windows: Farben beim Elternfenster erfragen
               (WM_CTLCOLOR, CTLCOLOR_STATIC); DefWindowProc gibt Weiss
               und Schwarz wie bisher */
            cb = (HBRUSH)send_msg(w->parent, 0x0019, (WORD)dc, MAKELONG(h, 6));
            if (cb && w->enabled)
                fg = rgb2c(GetTextColor(dc));
        }
        if (ss == 3 || (ss == 0x0E && is_w32(w))) { /* SS_ICON, SS_BITMAP */
            RECT rc;
            GetClientRect(h, &rc);
            img_draw(dc, &rc, *(WORD FAR *)w->extra, ss != 3, (w->style & 0x0200) && is_w32(w), 0);
        } else if (ss >= 0x10 && ss <= 0x12) {  /* SS_ETCHEDHORZ, VERT, FRAME */
            if (ss == 0x10) b = t + 2;
            if (ss == 0x11) r = l + 2;
            frame(dc, l, t, r - 1, b - 1, 8);
            frame(dc, l + 1, t + 1, r, b, 15);
            frame(dc, l, t, r - 1, b - 1, 8);
        } else if (ss == 0x0A) {                /* SS_USERITEM: zeichnet */
            ;                                   /* das Elternfenster     */
        } else if (ss >= 4 && ss <= 9) {        /* Rechtecke/Rahmen      */
            BYTE c = (ss == 4 || ss == 7) ? 0 : (ss == 5 || ss == 8) ? 8 : 15;
            if (ss <= 6) dc_rawfill(dc, l, t, r, b, c);
            else frame(dc, l, t, r, b, c);
        } else if (ss != 3) {                   /* Text, mit Umbruch     */
            LPCSTR s = w_text(w);
            HGDIOBJ f = w->font;
            short y = t, maxw = r - l, fh = gfx_fh(f);
            short tw = 0;                       /* Tabulatoren wie Windows: */
            BYTE one = (b - t) < 2 * fh;        /* eine Zeile: nicht umbrechen */
            if (ss != 0xB)                      /* DT_EXPANDTABS         */
                tw = tab_w(dc, f, s);
            if (cb) {
                RECT rc;
                GetClientRect(h, &rc);
                FillRect(dc, &rc, cb);
            } else
                dc_rawfill(dc, l, t, r, b, 15);
            {                                   /* erstes Wort (bei einer Zeile: */
                static char __far wb[256];             /* die Zeile) passt nicht: eng  */
                short k;
                for (k = 0; s[k] && (one || s[k] != ' ') && s[k] != '\n' && k < 255; k++)
                    wb[k] = s[k];
                wb[k] = 0;
                gfx_ptight(mwid(f, wb) > maxw);
            }
            while (*s && y < b) {
                short n = 0, br = 0, k, len, px = 0;
                LPCSTR q = s;
                while (q[n] && q[n] != '\n' && q[n] != '\r') {
                    if (q[n] == ' ') br = n;
                    if (tw && q[n] == '\t')
                        px += tw - px % tw;
                    else if (q[n] != '&' || (w->style & 0x80))
                        px += gfx_ftextw(f, q + n, 1);
                    if (px > maxw && n && ss != 0xC && ss != 0xB && !one) {
                        if (br) n = br;
                        break;
                    }
                    n++;
                }
                {
                    static char __far lb[256];
                    for (k = 0; k < n && k < 255; k++) lb[k] = q[k];
                    lb[k] = 0;
                    if (tw && ss != 1 && ss != 2) {     /* vor dem letzten */
                        short i, a = 0, x = 0;          /* Tabulator       */
                        for (i = 0; i < k; i++)
                            if (lb[i] == '\t') {
                                lb[i] = 0;
                                if (i > a) {
                                    stxt(dc, f, l + x, y, lb + a, fg, w->style & 0x80);
                                    x += (w->style & 0x80) ? gfx_ftextw(f, lb + a, i - a) : mwid(f, lb + a);
                                }
                                x += tw - x % tw;
                                a = i + 1;
                            }
                        stxt(dc, f, l + x, y, lb + a, fg, w->style & 0x80);
                        s = q + n;
                        if (*s == ' ') s++;
                        if (*s == '\r') s++;
                        if (*s == '\n') s++;
                        y += fh;
                        continue;
                    }
                    while ((len = (w->style & 0x80) ? gfx_ftextw(f, lb, k) : mwid(f, lb)) > maxw &&
                           k && lb[k - 1] == ' ')
                        lb[--k] = 0;            /* Leerzeichen am Ende zaehlen */
                    k = ss == 1 ? (l + r - len) / 2 : ss == 2 ? r - len : l;
                    stxt(dc, f, k, y, lb, fg, w->style & 0x80);
                }
                s = q + n;
                if (*s == ' ') s++;
                if (*s == '\r') s++;
                if (*s == '\n') s++;
                y += fh;
            }
        }
        gfx_ptight(0);
        ctl_ep(h, wp, (void FAR *)&ps);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

/* ---- LISTBOX: Eintraege in einem eigenen Segment ----
   Segment: Kopf (LBPS ... LBHS), ab LB_REC je Eintrag ein struct lbr nach
   oben, die Texte vom Ende (LB_END) nach unten bis l->lo. Geloeschte Texte
   (l->dead) raeumt lb_pack weg, wenn der Platz ausgeht: vorher war eine
   Liste, der laufend Zeilen vorn genommen und hinten angehaengt wurden,
   irgendwann voll, und bei 500 Eintraegen war Schluss (R_US2 "Liste").
   Owner-Draw (LBS_OWNERDRAWFIXED/VARIABLE): das Elternfenster zeichnet
   (WM_DRAWITEM), ohne LBS_HASSTRINGS ist lParam von LB_ADDSTRING nur ein
   Datenwert, sortiert wird dann ueber WM_COMPAREITEM. Mehrfachauswahl
   (LBS_MULTIPLESEL/EXTENDEDSEL) und mehrere Spalten (LBS_MULTICOLUMN). */
#define NLB     64              /* fuer alle Programme zusammen: Optionen > Umgebung
                                   in Delphi 1.0 kam mit 16 nicht aus */
#define LB_REC  48
#define LB_END  0xFF00u
#define LB_LEER 46                              /* Stelle eines leeren Textes */
struct lbr { WORD off; BYTE ih, sel; DWORD data; };
#ifndef WS_HSCROLL
#define WS_HSCROLL 0x00100000UL
#endif
#ifndef WM_HSCROLL
#define WM_HSCROLL 0x0114
#endif
#define LBS_SORT_       0x0002
#define LBS_MULTISEL_   0x0008
#define LBS_ODFIXED     0x0010
#define LBS_ODVAR       0x0020
#define LBS_HASSTR      0x0040
#define LBS_MULTICOL    0x0200
#define LBS_EXTSEL      0x0800
struct lb {
    HWND h;
    WORD seg, n, lo, dead, cur, top, anchor;
    WORD car;                                   /* Schreibmarke ohne Auswahl  */
    BYTE trk;                                   /* Maus: 1 gedrueckt, 2 doppelt,
                                                   4 Uhr zum Rollen laeuft    */
    WORD ih, colw;                              /* Zeilenhoehe, Spaltenbreite */
    WORD hext, xoff;                            /* waagerecht: Breite, Versatz */
    HWND par;                                   /* Elternteil beim Anlegen */
};
static struct lb __far lbt[NLB];
#define LBR(l)  ((struct lbr FAR *)MKFP((l)->seg, LB_REC))
#define LBS(l, i) ((char FAR *)MKFP((l)->seg, LBR(l)[i].off))
#define LBD(l, i) (LBR(l)[i].data)                  /* LB_SETITEMDATA      */
#define LBPS(l) ((WORD FAR *)MKFP((l)->seg, 0))     /* letztes Bild: oben, */
                                                /* Caret, gueltig         */
#define LBTAB(l) ((WORD FAR *)MKFP((l)->seg, 8))  /* Tabstopps: Zahl, bis */
                                                /* 16 Stellen in Pixeln   */
#define LBVS(l) ((BYTE FAR *)MKFP((l)->seg, 44))  /* WS_VSCROLL bestellt */
#define LBHS(l) ((BYTE FAR *)MKFP((l)->seg, 45))  /* WS_HSCROLL bestellt */
#define LBIH(l, i) (LBR(l)[i].ih)               /* Hoehe je Eintrag       */
                                                /* (OWNERDRAWVARIABLE)    */
#define LBS_USETABS     0x0080
#define LB_OD(w)   ((w)->style & (LBS_ODFIXED | LBS_ODVAR))
#define LB_VAR(w)  (((w)->style & (LBS_ODVAR | LBS_ODFIXED | LBS_MULTICOL)) == LBS_ODVAR)
#define LB_NOSTR(w) (LB_OD(w) && !((w)->style & LBS_HASSTR))
#define LB_MSEL(w) ((w)->style & (LBS_MULTISEL_ | LBS_EXTSEL))

static struct lb FAR *lbp(HWND h)
{
    short i;
    for (i = 0; i < NLB; i++)
        if (lbt[i].h == h && h)
            return &lbt[i];
    return 0;
}
static short lb_rows(struct lb FAR *l, struct wnd FAR *w)
{
    short r = (w->cr.bottom - w->cr.top) / l->ih;
    return r < 1 ? 1 : r;
}
static short lb_cols(struct lb FAR *l, struct wnd FAR *w)
{
    short c;
    if (!(w->style & LBS_MULTICOL))
        return 1;
    c = (w->cr.right - w->cr.left) / l->colw;
    return c < 1 ? 1 : c;
}
/* LBS_OWNERDRAWVARIABLE: ganz sichtbare Eintraege ab `oben` (mindestens
   einer), teil = 1: auch der angeschnittene */
static WORD lb_vpage(struct lb FAR *l, struct wnd FAR *w, WORD oben, BYTE teil)
{
    short y = 0, h = w->cr.bottom - w->cr.top;
    WORD i;
    for (i = oben; i < l->n && y < h; i++) {
        if (LBIH(l, i) > (WORD)(h - y)) {
            i += teil;
            break;
        }
        y += LBIH(l, i);
    }
    return i > oben ? i - oben : 1;
}
static WORD lb_page(struct lb FAR *l, struct wnd FAR *w)
{
    return LB_VAR(w) ? lb_vpage(l, w, l->top, 0) : lb_rows(l, w) * lb_cols(l, w);
}
/* so viele zeichnet und trifft die Liste */
static WORD lb_seen(struct lb FAR *l, struct wnd FAR *w)
{
    return LB_VAR(w) ? lb_vpage(l, w, l->top, 1) : lb_page(l, w);
}
/* groesster erster Eintrag, bei dem die letzte Seite voll ist (einspaltig) */
static WORD lb_maxtop(struct lb FAR *l, struct wnd FAR *w)
{
    short h = w->cr.bottom - w->cr.top;
    WORD i = l->n;
    if (!LB_VAR(w))
        return i > (WORD)lb_rows(l, w) ? i - lb_rows(l, w) : 0;
    while (i && (short)LBIH(l, i - 1) <= h)
        h -= LBIH(l, --i);
    return i < l->n ? i : i ? i - 1 : 0;
}
/* Abstand der Oberkante von Eintrag i zur oberen Kante der Liste */
static short lb_vtop(struct lb FAR *l, WORD i)
{
    short y = 0;
    WORD k;
    for (k = l->top; k < i; k++) y += LBIH(l, k);
    for (k = i; k < l->top; k++) y -= LBIH(l, k);
    return y;
}
/* WM_MEASUREITEM: eine Hoehe fuer alle (i = FFFFh) oder je Eintrag */
static HWND lb_own(struct lb FAR *l, struct wnd FAR *w);
static void lb_meas(struct lb FAR *l, struct wnd FAR *w, WORD i)
{
    WORD mi[7];
    HWND h = l->h;
    mi[0] = 2; mi[1] = w->id; mi[2] = i == 0xFFFF ? 0 : i; mi[3] = 0; mi[4] = l->ih;
    *(DWORD FAR *)&mi[5] = i == 0xFFFF ? 0 : LBD(l, i);
    send_msg(lb_own(l, w), 0x002C, w->id, (DWORD)(void FAR *)mi);
    if (l->h != h || !mi[4] || mi[4] > 255)
        return;
    if (i == 0xFFFF) l->ih = mi[4];
    else if (i < l->n) LBIH(l, i) = (BYTE)mi[4];
}
#define LB_UP(c) (BYTE)(((c) >= 'a' && (c) <= 'z') || ((c) >= 0xE0 && (c) != 0xF7 && (c) != 0xFF) ? (c) - 32 : (c))
#define lb_issel(l, i) (LBR(l)[i].sel)
#define lb_setsel(l, i, on) (LBR(l)[i].sel = (on) ? 1 : 0)
static void lb_sb(struct lb FAR *l, struct wnd FAR *w)
{
    short r = lb_rows(l, w), mx;
    if (w->style & LBS_MULTICOL) {
        mx = l->n ? (short)((l->n - 1) / r) - lb_cols(l, w) + 1 : 0;
        if (mx < 0) mx = 0;
        if (w->style & WS_HSCROLL) {
            sb_setrange(l->h, 0, 0, mx, 0);
            SetScrollPos(l->h, 0, l->top / r, 1);
        }
        return;
    }
    if ((w->style & WS_HSCROLL) || *LBHS(l)) {  /* LB_SETHORIZONTALEXTENT */
        short wd = w->cr.right - w->cr.left;
        short mh = (short)l->hext > wd ? ((short)l->hext - wd + 7) / 8 : 0;
        if (l->xoff > (WORD)mh * 8) l->xoff = mh * 8;
        sb_setrange(l->h, 0, 0, mh, 0);
        if (*LBHS(l))                           /* wie senkrecht: nur, wenn */
            sb_show(l->h, 0, mh > 0 || (w->style & 0x1000));    /* noetig  */
        SetScrollPos(l->h, 0, l->xoff / 8, 1);
    }
    mx = lb_maxtop(l, w);
    if (*LBVS(l)) {                             /* 3.1: Leiste nur, wenn  */
        sb_setrange(l->h, 1, 0, mx, 0);         /* noetig, ausser mit     */
        sb_show(l->h, 1, mx > 0 || (w->style & 0x1000));  /* LBS_DISABLE- */
        SetScrollPos(l->h, 1, l->top, 1);       /* NOSCROLL (R_CTL Leiste, */
    }                                           /* SDK-Beispiel DRAGDROP) */
}
/* Eintrag mit Tabulatoren (LBS_USETABSTOPS): Stuecke an die Tabstopps,
   0 = kein Tabulator im Text (normal zeichnen) */
static int lb_tabs(struct lb FAR *l, struct wnd FAR *w, HDC dc, short x0, short y, LPCSTR s, BYTE fg)
{
    WORD FAR *tb = LBTAB(l);
    short x = x0, k = 0, n, mx;
    LPCSTR e;
    for (e = s; *e && *e != '\t'; e++)
        ;
    if (!*e)
        return 0;
    for (;;) {
        for (e = s; *e && *e != '\t'; e++)
            ;
        n = (short)(e - s);
        mx = (w->cr.right - x - 2) / FONT_W;
        if (!w->font && n > mx)
            n = mx > 0 ? mx : 0;
        if (n > 0 && x < w->cr.right) {
            if (w->font)
                dc_ftext(dc, w->font, x, y, s, n, fg);
            else
                dc_rawtext(dc, x, y, s, n, fg);
        }
        if (!*e)
            break;
        s = e + 1;
        {   /* naechster Tabstopp hinter dem Text */
            short end = x + n * FONT_W, step, t;
            if (tb[0] & 0x8000u || !tb[0]) {
                step = tb[0] ? (short)(tb[0] & 0x7FFF) : 64;
                t = ((end - x0) / step + 1) * step;
            } else {
                while (k < (short)tb[0] && (short)tb[1 + k] <= end - x0)
                    k++;
                t = k < (short)tb[0] ? (short)tb[1 + k++] : ((end - x0) / 64 + 1) * 64;
            }
            x = x0 + t;
        }
    }
    return 1;
}
static int lb_rect(struct lb FAR *l, struct wnd FAR *w, WORD i, RECT FAR *rc);
/* Nach Rollen bzw. Bewegen des Carets: nur was sich geaendert hat neu -
   Bits verschieben (win_scroll), dazu altes und neues Caret. Nur
   einspaltig, Einzelauswahl, nach einem gueltigen Bild ohne Ausstehendes;
   sonst alles neu. Stand des letzten Bildes in LBPS (DGROUP ist voll). */
static void lb_upd(struct lb FAR *l, struct wnd FAR *w)
{
    static RECT rc;                     /* -zu: nicht auf dem Stapel     */
    WORD FAR *ps = LBPS(l);
    short r = lb_rows(l, w), dt = (short)(l->top - ps[0]);
    if (!ps[2] || w->need_paint || LB_MSEL(w) || (w->style & LBS_MULTICOL) || (dt && LB_VAR(w)) ||
        dt >= r || -dt >= r) {
        InvalidateRect(l->h, 0, 0);
        return;
    }
    if (dt) {
        rc.left = 0; rc.top = 0;
        rc.right = w->cr.right - w->cr.left; rc.bottom = r * l->ih;
        if (!win_scroll(l->h, 0, -dt * (short)l->ih, (const RECT FAR *)&rc, 0, 0)) {
            InvalidateRect(l->h, 0, 0);
            return;
        }
    }
    if (ps[1] != l->cur && ps[1] < l->n && lb_rect(l, w, ps[1], (RECT FAR *)&rc))
        InvalidateRect(l->h, (const RECT FAR *)&rc, 0);
    if (l->cur < l->n && lb_rect(l, w, l->cur, (RECT FAR *)&rc))
        InvalidateRect(l->h, (const RECT FAR *)&rc, 0);
}
static void lb_show(struct lb FAR *l, struct wnd FAR *w)
{
    WORD r = lb_rows(l, w), p = lb_page(l, w), st = (w->style & LBS_MULTICOL) ? r : 1;
    if (l->cur != 0xFFFF) {
        if (l->cur < l->top) l->top = l->cur - l->cur % st;
        if (LB_VAR(w))
            while (l->top < l->cur && l->cur >= l->top + lb_page(l, w)) l->top++;
        else if (l->cur >= l->top + p) l->top = (l->cur - p + st) - (l->cur - p + st) % st;
    }
    if (LB_VAR(w)) {
        WORD t = lb_maxtop(l, w);
        if (l->top > t) l->top = t;
    } else
    if (l->top + p > l->n) {
        WORD t = l->n > p ? l->n - p : 0;
        t = (t + st - 1) - (t + st - 1) % st;
        if (t < l->top) l->top = t;
    }
    lb_sb(l, w);
    lb_upd(l, w);
}
/* Rechteck eines Eintrags (Client-Koordinaten), 0 = nicht sichtbar */
static int lb_rect(struct lb FAR *l, struct wnd FAR *w, WORD i, RECT FAR *rc)
{
    WORD r = lb_rows(l, w), k;
    if (i < l->top || i >= l->top + lb_seen(l, w))
        return 0;
    k = i - l->top;
    if (w->style & LBS_MULTICOL) {
        rc->left = (k / r) * l->colw;
        rc->right = rc->left + l->colw;
    } else {                                    /* waagerecht verschoben */
        short wd = w->cr.right - w->cr.left;
        rc->left = -(short)l->xoff;
        rc->right = ((short)l->hext > wd ? (short)l->hext : wd) - (short)l->xoff;
    }
    rc->top = LB_VAR(w) ? lb_vtop(l, i) : (k % r) * l->ih;
    rc->bottom = rc->top + (LB_VAR(w) ? LBIH(l, i) : l->ih);
    return 1;
}
static WORD lb_hit(struct lb FAR *l, struct wnd FAR *w, short x, short y)
{
    WORD r = lb_rows(l, w), c = 0;
    if (y < 0) y = 0;
    if (LB_VAR(w)) {
        for (c = l->top; c < l->n && y >= (short)LBIH(l, c); c++)
            y -= LBIH(l, c);
        return c;
    }
    if ((w->style & LBS_MULTICOL) && x > 0)
        c = x / l->colw;
    return l->top + c * r + y / l->ih;
}
/* Empfaenger der Owner-Draw-Nachrichten: Elternteil, bei der Klappliste
   eines Kombinationsfelds (Popup ohne Elternteil) der Besitzer = das Feld,
   das sie mit CtlType 3 an seinen Elternteil weiterreicht (combo.c).
   Ohne beides wie Windows 3.1 der Elternteil beim Anlegen: Excel 5 baut
   die Klappfelder seiner Symbolleisten aus Edit + ListBox, legt die Liste
   als Kind an und loest sie mit SetParent(NULL) heraus - WM_DRAWITEM ging
   sonst ins Leere, die Schriftliste blieb weiss */
static HWND lb_own(struct lb FAR *l, struct wnd FAR *w)
{
    return w->parent ? w->parent : w->owner ? w->owner : l->par;
}
short API lstrcmpi(LPCSTR a, LPCSTR b);      /* user2.c */
static short lb_cmp(struct lb FAR *l, struct wnd FAR *w, WORD i, LPCSTR s)
{
    if (LB_NOSTR(w)) {                          /* WM_COMPAREITEM        */
        static WORD ci[9];
        ci[0] = 2; ci[1] = w->id; ci[2] = l->h;
        ci[3] = i; *(DWORD *)&ci[4] = LBD(l, i);
        ci[6] = 0xFFFF; *(DWORD *)&ci[7] = (DWORD)s;
        return (short)send_msg(lb_own(l, w), 0x0039, w->id, (DWORD)(void FAR *)ci);
    }
    return lstrcmpi(LBS(l, i), s);              /* 3.1: nach Sprache (R_CTL) */
}
/* WM_DELETEITEM wie Windows: selbst gezeichnete Listen melden jeden
   Eintrag, der verschwindet (loeschen, leeren, Fenster weg) - Programme
   geben damit frei, was hinter dem Datenwert steht. von bis bis-1, der
   letzte zuerst -> 0: Liste gibt es nicht mehr */
static short lb_gone(struct lb FAR *l, HWND h, WORD von, WORD bis)
{
    struct wnd FAR *w;
    while (bis-- > von) {
        WORD di[6];
        if (l->h != h || !(w = wptr(h)))
            return 0;
        if (!LB_OD(w) || bis >= l->n)
            continue;
        di[0] = 2; di[1] = w->id; di[2] = bis; di[3] = h;
        *(DWORD FAR *)&di[4] = LBD(l, bis);
        send_msg(lb_own(l, w), 0x002D, w->id, (DWORD)(void FAR *)di);
    }
    return l->h == h;
}
/* Texte dicht an das Ende: neues Segment, damit die Reihenfolge egal ist */
static int lb_pack(struct lb FAR *l)
{
    WORD s = seg_new(LB_END), i, n, lo = LB_END;
    struct lbr FAR *q;
    if (!s)
        return 0;
    fmemcpy(MKFP(s, 0), MKFP(l->seg, 0), LB_REC + l->n * sizeof(struct lbr));
    q = MKFP(s, LB_REC);
    for (i = 0; i < l->n; i++, q++)
        if (q->off != LB_LEER) {
            n = fstrlen(MKFP(l->seg, q->off)) + 1;
            lo -= n;
            fmemcpy(MKFP(s, lo), MKFP(l->seg, q->off), n);
            q->off = lo;
        }
    seg_del(l->seg);
    l->seg = s;
    l->lo = lo;
    l->dead = 0;
    return 1;
}
static void lb_empty(struct lb FAR *l)
{
    l->n = 0; l->lo = LB_END; l->dead = 0; l->cur = 0xFFFF; l->car = 0;
    l->top = 0; l->anchor = 0xFFFF; l->xoff = 0;
    LBPS(l)[2] = 0;
}
static short lb_insert(struct lb FAR *l, struct wnd FAR *w, short at, LPCSTR s)
{
    BYTE nostr = LB_NOSTR(w) ? 1 : 0;
    WORD n = nostr || !*s ? 0 : fstrlen(s) + 1, i;
    DWORD need = (DWORD)LB_REC + (l->n + 1) * sizeof(struct lbr) + n;
    if (need > l->lo && (need > (DWORD)l->lo + l->dead || !lb_pack(l)))
        return -2;                              /* LB_ERRSPACE           */
    if (at > (short)l->n)                       /* 3.1: hinter dem Ende   */
        return -1;                              /* LB_ERR                 */
    if (at < 0) {
        at = l->n;
        if (!(w->style & LBS_SORT_))
            ;                                   /* Gleiche: davor (3.1)   */
        else if (nostr)                         /* WM_COMPAREITEM         */
            for (at = 0; at < (short)l->n && lb_cmp(l, w, at, s) < 0; at++)
                ;
        else                                    /* Texte: halbieren       */
            for (at = 0, i = l->n; (WORD)at < i;) {
                WORD k = ((WORD)at + i) >> 1;
                if (lb_cmp(l, w, k, s) < 0) at = k + 1;
                else i = k;
            }
    }
    for (i = l->n; i > (WORD)at; i--)
        LBR(l)[i] = LBR(l)[i - 1];
    lb_setsel(l, at, 0);
    LBD(l, at) = nostr ? (DWORD)s : 0;
    LBR(l)[at].off = LB_LEER;
    if (n) {
        l->lo -= n;
        LBR(l)[at].off = l->lo;
        fmemcpy(MKFP(l->seg, l->lo), s, n);
    }
    l->n++;
    LBIH(l, at) = (BYTE)l->ih;
    if (LB_VAR(w)) {
        lb_meas(l, w, at);
        if (!l->h)
            return -1;
    }
    LBPS(l)[2] = 0;                             /* alles neu: nach dem ersten */
    lb_show(l, w);                              /* Bild fehlte der Eintrag */
    return at;
}
static void lb_delete(struct lb FAR *l, struct wnd FAR *w, WORD at)
{
    WORD i;
    if (at >= l->n)
        return;
    if (LBR(l)[at].off != LB_LEER) {
        i = fstrlen(LBS(l, at)) + 1;
        if (LBR(l)[at].off == l->lo) l->lo += i;
        else l->dead += i;
    }
    for (i = at; i + 1 < l->n; i++)
        LBR(l)[i] = LBR(l)[i + 1];
    if (!--l->n)
        l->lo = LB_END, l->dead = 0;
    if (LB_MSEL(w) || px_is(w->task)) {         /* eigene Programme: der   */
        if (l->cur != 0xFFFF && l->cur >= l->n) /* naechste ist gewaehlt   */
            l->cur = l->n ? l->n - 1 : 0xFFFF;
        return;
    }
    /* Windows (R_US2 "Liste.Loe"): die Nummer bleibt, der gewaehlte
       Eintrag selbst laesst keine Auswahl zurueck */
    if (l->cur != 0xFFFF)
        l->car = l->cur;
    if (l->car == at && at)
        l->car--;
    if (l->car >= l->n)
        l->car = l->n ? l->n - 1 : 0;
    if (l->cur == at || l->cur >= l->n)
        l->cur = 0xFFFF;
}
static void lb_selnone(struct lb FAR *l)
{
    WORD i;
    for (i = 0; i < l->n; i++)
        lb_setsel(l, i, 0);
}
/* Text i, hoechstens n - 1 Zeichen (LB_GETTEXT kopiert alles) */
void lb_text(HWND h, short i, LPSTR d, WORD n)
{
    struct lb FAR *l = lbp(h);
    struct wnd FAR *w = wptr(h);
    d[0] = 0;
    if (l && w && !LB_NOSTR(w) && (WORD)i < l->n && fstrlen(LBS(l, i)) >= n)
        fstrncpy(d, LBS(l, i), n);
    else
        send_msg(h, 0x040A, i, (DWORD)d);
}
static void lb_notify(struct wnd FAR *w, struct lb FAR *l, WORD code)
{
    if (w->style & 1)                           /* LBS_NOTIFY: wie Windows */
        send_msg(w->parent ? w->parent : l->par, WM_COMMAND, w->id, MAKELONG(l->h, code));
}
/* Owner-Draw: WM_DRAWITEM fuer Eintrag i. act 1 = ganz, 2 = Auswahl, 4 =
   Fokus gewechselt; st = ODS_SELECTED (1) | ODS_FOCUS (10h) */
static void lb_draw(struct lb FAR *l, struct wnd FAR *w, HDC dc, WORD i, WORD act, WORD st)
{
    WORD di[13];
    static RECT rc;                             /* -zu: nicht am Stapel   */
    if (!lb_rect(l, w, i, (RECT FAR *)&rc))
        return;
    di[0] = 2; di[1] = w->id; di[2] = i; di[3] = act; di[4] = st;
    di[5] = l->h; di[6] = dc;
    di[7] = rc.left; di[8] = rc.top; di[9] = rc.right; di[10] = rc.bottom;
    *(DWORD FAR *)&di[11] = LBD(l, i);
    send_msg(lb_own(l, w), 0x002B, w->id, (DWORD)(void FAR *)di);
}
static WORD lb_st(struct lb FAR *l, struct wnd FAR *w, WORD i)
{
    return LB_MSEL(w) ? lb_issel(l, i) : i == l->cur;
}
/* Windows meldet jeden Wechsel von Auswahl oder Fokus sofort, ohne neu zu
   zeichnen (R_CTL "USER.Ctl.Owner"): das Office-4.2c-Setup fuehrt Balken
   und Beschreibung seiner Optionsliste nur an ODA_FOCUS nach */
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND w, HDC h);
static void lb_item(struct lb FAR *l, struct wnd FAR *w, WORD i, WORD act, WORD st)
{
    HDC dc;
    if (!LB_OD(w) || i >= l->n || !IsWindowVisible(l->h) || !(dc = GetDC(l->h)))
        return;
    if (w->font)
        SelectObject(dc, w->font);
    lb_draw(l, w, dc, i, act, st);
    ReleaseDC(l->h, dc);
}
/* Fokusrahmen weg (0) bzw. hin (10h), nur solange die Liste den Fokus hat */
static void lb_foc(struct lb FAR *l, struct wnd FAR *w, WORD on)
{
    if (GetFocus() == l->h && l->cur < l->n)
        lb_item(l, w, l->cur, 4, lb_st(l, w, l->cur) | on);
}
/* LB_SETCURSEL (c = FFFFh: keine Auswahl) bei Owner-Draw */
static void lb_odcur(struct lb FAR *l, struct wnd FAR *w, WORD c)
{
    lb_foc(l, w, 0);
    lb_item(l, w, l->cur, 2, 0);
    l->cur = c;
    if (c < l->n && (c < l->top || c >= l->top + lb_page(l, w)))
        lb_show(l, w);                          /* rollen                */
    LBPS(l)[1] = c;
    lb_item(l, w, c, 2, 1);
    lb_foc(l, w, 0x10);
}
/* lb_move bei Owner-Draw: Reihenfolge der Meldungen wie Windows 3.1 */
static void lb_odmove(struct lb FAR *l, struct wnd FAR *w, WORD c, WORD keys)
{
    WORD i, a = c, b = c;
    if (!(keys & 0x8000) && GetFocus() == l->h) {   /* Taste: erst der Rahmen */
        i = LB_MSEL(w) ? lb_issel(l, c) : c == l->cur;
        lb_foc(l, w, 0);
        lb_item(l, w, c, 4, i | 0x10);
        if (LB_MSEL(w)) l->cur = c;
        else lb_item(l, w, c, 4, i);
    }
    if (!LB_MSEL(w)) {
        if (keys & 0x8000) lb_odcur(l, w, c);
        else {
            lb_item(l, w, l->cur, 2, 0);
            l->cur = 0xFFFF;
            lb_odcur(l, w, c);
        }
        return;
    }
    lb_foc(l, w, 0);
    l->cur = c;
    if (c < l->top || c >= l->top + lb_page(l, w))
        lb_show(l, w);
    LBPS(l)[1] = c;
    if (w->style & LBS_EXTSEL) {
        if (keys & 4) {                         /* Umschalt: Bereich     */
            if (l->anchor == 0xFFFF || l->anchor >= l->n) l->anchor = c;
            if (l->anchor < c) a = l->anchor;
            else b = l->anchor;
        } else
            l->anchor = c;
        if (!(keys & 8))
            for (i = 0; i < l->n; i++)
                if ((i < a || i > b) && lb_issel(l, i)) {
                    lb_setsel(l, i, 0);
                    lb_item(l, w, i, 2, 0);
                }
        for (i = a; i <= b && i < l->n; i++) {
            if ((keys & 12) == 8) lb_setsel(l, i, !lb_issel(l, i));
            else lb_setsel(l, i, 1);
            lb_item(l, w, i, 2, lb_issel(l, i));
        }
    } else if (keys & 0x8000) {
        lb_setsel(l, c, !lb_issel(l, c));
        lb_item(l, w, c, 2, lb_issel(l, c));
    }
    lb_foc(l, w, 0x10);
}
/* Caret auf c setzen, Auswahl je nach Art nachfuehren */
static void lb_move(struct lb FAR *l, struct wnd FAR *w, WORD c, WORD keys)
{
    WORD i, a, b;
    if (c >= l->n)
        return;
    if (LB_OD(w)) {
        lb_odmove(l, w, c, keys);
        return;
    }
    if (w->style & LBS_EXTSEL) {
        if (keys & 4) {                         /* Umschalt: Bereich     */
            if (l->anchor == 0xFFFF || l->anchor >= l->n) l->anchor = c;
            a = l->anchor < c ? l->anchor : c;
            b = l->anchor < c ? c : l->anchor;
            if (!(keys & 8)) lb_selnone(l);
            for (i = a; i <= b; i++) lb_setsel(l, i, 1);
        } else if (keys & 8) {                  /* Strg: umschalten      */
            lb_setsel(l, c, !lb_issel(l, c));
            l->anchor = c;
        } else {
            lb_selnone(l);
            lb_setsel(l, c, 1);
            l->anchor = c;
        }
    } else if (w->style & LBS_MULTISEL_) {
        if (keys & 0x8000) lb_setsel(l, c, !lb_issel(l, c));
    }
    l->cur = c;
    lb_show(l, w);
}

#define LB_TIMER 0x7FF1
WORD API SetTimer(HWND h, WORD id, WORD ms, DWORD proc);
BOOL API KillTimer(HWND h, WORD id);
void API GetCursorPos(POINT FAR *p);
/* Maus gedrueckt ueber x, y: Auswahl zieht mit, darueber und darunter
   rollt die Liste (auch bei stehendem Zeiger: Uhr) */
static void lb_drag(struct lb FAR *l, struct wnd FAR *w, short x, short y, WORD keys)
{
    WORD i, pg = lb_page(l, w);
    BYTE aus = !(w->style & LBS_MULTICOL) && (y < 0 || y >= w->cr.bottom - w->cr.top);
    if (!l->n)
        return;
    i = lb_hit(l, w, x, y);
    if (aus) {
        if (y < 0) i = l->top ? l->top - 1 : 0;
        else i = l->top + pg;
    }
    if (i >= l->n)
        i = l->n - 1;
    if (aus && !(l->trk & 4)) {
        l->trk |= 4;
        SetTimer(l->h, LB_TIMER, 100, 0);
    } else if (!aus && (l->trk & 4)) {
        l->trk &= ~4;
        KillTimer(l->h, LB_TIMER);
    }
    if (i == l->cur)
        return;
    lb_move(l, w, i, w->style & LBS_EXTSEL ? 0x8004 | (keys & 8) :
                     w->style & LBS_MULTISEL_ ? 0 : 0x8000);
}
static void lb_up(struct lb FAR *l, struct wnd FAR *w)
{
    BYTE t = l->trk;
    HWND h = l->h;
    if (t & 4)
        KillTimer(h, LB_TIMER);
    l->trk = 0;
    ReleaseCapture();
    if (lbp(h) == l)
        lb_notify(w, l, 1);                     /* LBN_SELCHANGE          */
    if ((t & 2) && lbp(h) == l)
        lb_notify(w, l, 2);                     /* LBN_DBLCLK             */
}
/* LBS_WANTKEYBOARDINPUT: Elternteil fragen; 1 = erledigt */
static int lb_ask(struct lb FAR *l, struct wnd FAR *w, WORD m, WORD wp)
{
    HWND h = l->h;
    short r = (short)send_msg(lb_own(l, w), m, wp,
                              MAKELONG(h, l->cur != 0xFFFF ? l->cur : l->car));
    if (lbp(h) != l || r == -2)
        return 1;
    if (r < 0)
        return 0;
    if (r < (short)l->n) {
        lb_move(l, w, r, 0);
        lb_notify(w, l, 1);
    }
    return 1;
}

LONG WPROC listbox_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    struct lb FAR *l = lbp(h);
    if (!w)
        return 0;
    if (m == 0x000B)                            /* WM_SETREDRAW wie Windows */
        return 0;                               /* (Wine LISTBOX_SetRedraw):
                                                   nie WS_VISIBLE setzen -
                                                   Excel 5 schickt es seiner
                                                   versteckten ComboLBox */
    if (m == WM_SETFONT && l && !LB_OD(w))      /* Eintraege so hoch wie */
        l->ih = gfx_fh(wp);                     /* die Schrift           */
    if (m == WM_SETFONT || m == WM_GETFONT) {
        LONG fr;
        ctl_font(h, m, wp, lp, &fr);
        return fr;
    }
    if (m == 0x0001) {                          /* WM_CREATE             */
        short i;
        for (i = 0; i < NLB && lbt[i].h; i++)
            ;
        if (i == NLB)
            return -1;
        l = &lbt[i];
        l->seg = seg_new(0xFF00u);
        if (!l->seg)
            return -1;
        l->h = h;
        l->par = w->parent;
        fmemset(MKFP(l->seg, 0), 0, LB_REC);
        lb_empty(l);
        l->trk = 0;
        l->ih = FONT_H; l->colw = 15 * FONT_W; l->hext = 0;
        if (LB_OD(w) && !LB_VAR(w))             /* sonst je Eintrag      */
            lb_meas(l, w, 0xFFFF);
        *LBVS(l) = (w->style & WS_VSCROLL) != 0;
        *LBHS(l) = (w->style & WS_HSCROLL) != 0 && !(w->style & LBS_MULTICOL);
        /* wie Windows 3.1 (R_CTL USER.Ctl.ListRand): die Liste waechst beim
           Anlegen ringsum um einen Punkt, behaelt ihren Stil und bekommt mit
           WS_HSCROLL auch die senkrechte Leiste. Delphi 1.0 teilt danach die
           Spalten im Objektinspektor. Eigene Programme: Rand wie bisher */
        if (w->task < 0 || px_is(w->task))
            w->style |= WS_BORDER;
        else if ((w->style & WS_CHILD) && !cls_is(w->parent, "COMBOBOX")) {
            struct wnd FAR *p = wptr(w->parent);
            if (*LBHS(l)) *LBVS(l) = 1;
            SetWindowPos(h, 0, w->wr.left - (p ? p->cr.left : 0) - 1, w->wr.top - (p ? p->cr.top : 0) - 1,
                         w->wr.right - w->wr.left + 2, w->wr.bottom - w->wr.top + 2, 0x1C);
        }
        lb_sb(l, w);
        return 0;
    }
    if (!l)
        return DefWindowProc(h, m, wp, lp);
    switch (m) {
    case WM_DESTROY:
        if (!lb_gone(l, h, 0, l->n))
            return 0;
        seg_del(l->seg);
        l->h = 0;
        return 0;
    case 0x0005: {                              /* WM_SIZE: nur ganze Zeilen */
        short k = w->cr.bottom - w->cr.top;     /* (ohne LBS_NOINTEGRAL-     */
        if (!(w->style & 0x0100) && !LB_VAR(w) && k > (short)l->ih &&  /* HEIGHT) wie Windows */
            (k %= (short)l->ih) != 0)           /* - der Klassenassistent von */
            SetWindowPos(h, 0, 0, 0, w->wr.right - w->wr.left,  /* Visual C++ 1.5 */
                         w->wr.bottom - w->wr.top - k, 0x16);   /* legt Text darunter */
        return 0;
    }
    case WM_ERASEBKGND: {                       /* 3.1: Grund mit dem Pinsel */
        RECT rc;                                /* des Elternteils (R_CTL)  */
        GetClientRect(h, &rc);
        ctl_color(h, (HDC)wp, 2, &rc, 0);
        return 1;
    }
    case WM_PAINT: {
        struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
        HDC dc = ctl_bp(h, wp, (void FAR *)&ps);
        WORD i, p = lb_seen(l, w);
        int foc = GetFocus() == h;
        RECT rc;
        BYTE fg;
        /* wie Windows: die Schrift der Liste (WM_SETFONT) steht im DC,
           bevor WM_DRAWITEM kommt - ACDSee misst die Spalten mit ihr und
           zeichnet ohne eigenes SelectObject (sonst Systemschrift) */
        if (LB_OD(w) && w->font)
            SelectObject(dc, w->font);
        GetClientRect(h, &rc);
        fg = 0;
        if (!ctl_color(h, dc, 2, &rc, &fg))     /* 3.1: CTLCOLOR_LISTBOX */
            dc_rawfill(dc, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom, 15);
        foc = foc && l->cur < l->n;
        if (LB_OD(w) && foc)                    /* Rahmen weg, am Ende hin */
            lb_draw(l, w, dc, l->cur, 4, lb_st(l, w, l->cur));
        for (i = l->top; i < l->n && i < l->top + p; i++) {
            BYTE sel = LB_MSEL(w) ? lb_issel(l, i) : i == l->cur;
            lb_rect(l, w, i, &rc);
            if (rc.bottom <= ps.rc.top || rc.top >= ps.rc.bottom)
                continue;                       /* nicht im neuen Bereich */
            if (LB_OD(w)) {                     /* WM_DRAWITEM           */
                lb_draw(l, w, dc, i, 1, sel);
                continue;
            }
            {
                short sk = (w->style & LBS_MULTICOL) || w->font ? 0 : l->xoff / FONT_W;
                short x = w->cr.left + rc.left + sk * FONT_W, y = w->cr.top + rc.top;
                short n = fstrlen(LBS(l, i)), mx = (w->cr.right - x - 4) / FONT_W;
                if (rc.right > rc.left && x < w->cr.left) x = w->cr.left;
                if (sk >= n) n = 0, sk = 0; else n -= sk;
                if (n > mx) n = mx;
                if (sel)
                    dc_rawfill(dc, w->cr.left + (rc.left > 0 ? rc.left : 0), y,
                               w->cr.left + rc.right, y + l->ih, foc ? sysc(13) : sysc(15));
                if ((w->style & LBS_USETABS) && lb_tabs(l, w, dc, w->cr.left + rc.left + 2 + sk * FONT_W, y,
                                                         LBS(l, i), sel && foc ? sysc(14) : fg))
                    ;                           /* mit Tabstopps (OLE2UI: Klasse versteckt) */
                else if (w->font)               /* Schrift (WM_SETFONT)  */
                    dc_ftext(dc, w->font, w->cr.left + rc.left + 2, y, LBS(l, i), fstrlen(LBS(l, i)),
                             sel && foc ? sysc(14) : fg);
                else if (n > 0)
                    dc_rawtext(dc, x + 2, y, LBS(l, i) + sk, n, sel && foc ? sysc(14) : fg);
            }
        }
        if (LB_OD(w) && foc && l->cur < l->n)
            lb_draw(l, w, dc, l->cur, 4, lb_st(l, w, l->cur) | 0x10);
        LBPS(l)[0] = l->top;
        LBPS(l)[1] = l->cur;
        LBPS(l)[2] = 1;
        ctl_ep(h, wp, (void FAR *)&ps);
        return 0;
    }
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        if (!LB_OD(w)) InvalidateRect(h, 0, 0);
        else if (l->cur < l->n)
            lb_item(l, w, l->cur, 4, lb_st(l, w, l->cur) | (m == WM_SETFOCUS ? 0x10 : 0));
        if (m != WM_SETFOCUS && l->trk) {       /* noch gedrueckt: gilt    */
            lb_up(l, w);
            if (lbp(h) != l)
                return 0;
        }
        lb_notify(w, l, m == WM_SETFOCUS ? 4 : 5);  /* LBN_SET/KILLFOCUS */
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case 0x0204: {                              /* WM_RBUTTONDOWN: eigene */
        WORD i = lb_hit(l, w, (short)LOWORD(lp), (short)HIWORD(lp));
        if (w->task < 0 || !px_is(w->task))     /* Programme waehlen fuer */
            return 0;                           /* das Kontextmenue       */
        if (GetFocus() != h) SetFocus(h);
        if (i < l->n && !(LB_MSEL(w) ? lb_issel(l, i) : i == l->cur)) {
            lb_move(l, w, i, 0x8000);
            lb_notify(w, l, 1);                 /* LBN_SELCHANGE          */
        }
        return 0;
    }
    /* wie Windows 3.1 (R_US2 "Liste.Zieh"): beim Druecken nur markieren,
       gezogen wandert die Auswahl mit, LBN_SELCHANGE und nach einem
       Doppelklick LBN_DBLCLK kommen beim Loslassen */
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        WORD i;
        if (GetFocus() != h) SetFocus(h);
        if (lbp(h) != l)
            return 0;
        i = lb_hit(l, w, (short)LOWORD(lp), (short)HIWORD(lp));
        if (i >= l->n)
            return 0;
        l->trk = m == WM_LBUTTONDBLCLK ? 3 : 1;
        SetCapture(h);
        if (i != l->cur || LB_MSEL(w))
            lb_move(l, w, i, wp | 0x8000);
        return 0;
    }
    case WM_MOUSEMOVE_:
        if (l->trk)
            lb_drag(l, w, (short)LOWORD(lp), (short)HIWORD(lp), wp);
        return 0;
    case 0x0113:                                /* WM_TIMER: Zeiger steht  */
        if ((l->trk & 4) && wp == LB_TIMER) {   /* ausserhalb, weiterrollen */
            static POINT pt;
            GetCursorPos((POINT FAR *)&pt);
            lb_drag(l, w, pt.x - w->cr.left, pt.y - w->cr.top, 1);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (l->trk)
            lb_up(l, w);
        return 0;
    case WM_KEYDOWN: {
        BYTE ohne = l->cur == 0xFFFF;
        long c = ohne ? l->car : l->cur;
        short r = lb_rows(l, w), pg = lb_page(l, w);
        WORD keys = (GetKeyState(0x10) < 0 ? 4 : 0) | (GetKeyState(0x11) < 0 ? 8 : 0);
        if ((w->style & 0x0400) && lb_ask(l, w, 0x002E, wp))    /* WM_VKEYTOITEM */
            return 0;
        switch (wp) {
        case 0x26: c -= ohne ? 0 : 1; break;    /* ohne Auswahl: der, auf */
        case 0x28: c += ohne ? 0 : 1; break;    /* dem die Marke steht    */
        case 0x25: c -= ohne ? 0 : (w->style & LBS_MULTICOL) ? r : 1; break;
        case 0x27: c += ohne ? 0 : (w->style & LBS_MULTICOL) ? r : 1; break;
        case 0x21: c -= pg > 1 ? pg - 1 : 1; break;
        case 0x22: c += pg > 1 ? pg - 1 : 1; break;
        case 0x24: c = 0; break;
        case 0x23: c = (long)l->n - 1; break;
        case 0x20:                              /* Leertaste: umschalten */
            if ((w->style & LBS_EXTSEL) && l->cur < l->n) {
                lb_move(l, w, l->cur, keys);    /* 3.1: nur diesen waehlen */
                lb_notify(w, l, 1);
            } else if (LB_MSEL(w) && l->cur < l->n) {
                if (LB_OD(w)) {
                    lb_foc(l, w, 0);
                    lb_setsel(l, l->cur, !lb_issel(l, l->cur));
                    lb_item(l, w, l->cur, 2, lb_issel(l, l->cur));
                    lb_foc(l, w, 0x10);
                } else {
                    lb_setsel(l, l->cur, !lb_issel(l, l->cur));
                    InvalidateRect(h, 0, 0);
                }
                lb_notify(w, l, 1);
            }
            return 0;
        default: return 0;
        }
        if (c >= (long)l->n) c = (long)l->n - 1;
        if (c < 0) c = 0;
        if (l->n && (WORD)c != l->cur) {
            lb_move(l, w, (WORD)c, keys);
            lb_notify(w, l, 1);
        }
        return 0;
    }
    case WM_CHAR: {                             /* Anfangsbuchstabe      */
        WORD i, k;
        BYTE u = LB_UP((BYTE)wp);
        if (LB_NOSTR(w)) {
            if (w->style & 0x0400)              /* WM_CHARTOITEM          */
                lb_ask(l, w, 0x002F, wp);
            return 0;
        }
        if (!l->n)
            return 0;
        for (k = 1; k <= l->n; k++) {
            BYTE c;
            i = (l->cur == 0xFFFF ? k - 1 : l->cur + k) % l->n;
            c = LBS(l, i)[0];
            if (c == '[' ) c = LBS(l, i)[1];
            if (LB_UP(c) == u) {
                lb_move(l, w, i, 0);
                lb_notify(w, l, 1);
                break;
            }
        }
        return 0;
    }
    case WM_HSCROLL:
        if (!(w->style & LBS_MULTICOL)) {       /* waagerecht in Punkten */
            short wd = w->cr.right - w->cr.left;
            long x = l->xoff, mh = (short)l->hext > wd ? (short)l->hext - wd : 0;
            switch (wp) {
            case 0: x -= 8; break;
            case 1: x += 8; break;
            case 2: x -= wd; break;
            case 3: x += wd; break;
            case 4: case 5: x = (long)(short)LOWORD(lp) * 8; break;
            case 6: x = 0; break;
            case 7: x = mh; break;
            default: return 0;
            }
            if (x > mh) x = mh;
            if (x < 0) x = 0;
            if ((WORD)x != l->xoff) {
                l->xoff = (WORD)x;
                InvalidateRect(h, 0, 0);
            }
            lb_sb(l, w);
            return 0;
        }
        /* mehrspaltig: weiter wie senkrecht */
    case WM_VSCROLL: {
        long t = l->top;
        short r = lb_rows(l, w), st = (w->style & LBS_MULTICOL) ? r : 1;
        short pg = (w->style & LBS_MULTICOL) ? lb_page(l, w) : LB_VAR(w) ? lb_page(l, w) - 1 : r - 1;
        switch (wp) {
        case 0: t -= st; break;
        case 1: t += st; break;
        case 2: t -= pg; break;
        case 3: t += pg; break;
        case 4: case 5: t = (long)(short)LOWORD(lp) * st; break;
        default: return 0;
        }
        if (LB_VAR(w)) {
            if (t > (long)lb_maxtop(l, w)) t = lb_maxtop(l, w);
        } else if (t > (long)l->n - lb_page(l, w)) t = (long)l->n - lb_page(l, w) + st - 1;
        if (t < 0) t = 0;
        t -= t % st;
        l->top = (WORD)t;
        lb_sb(l, w);
        lb_upd(l, w);
        return 0;
    }
    case 0x0401: case 0x0402:                   /* LB_ADDSTRING/INSERT   */
        return lb_insert(l, w, m == 0x0401 ? -1 : (short)wp, (LPCSTR)lp);
    case 0x0403:                                /* LB_DELETESTRING       */
        if (wp >= l->n)                         /* wie Windows: LB_ERR   */
            return -1;
        if (!lb_gone(l, h, wp, wp + 1) || wp >= l->n)
            return l->n;
        lb_delete(l, w, wp);
        LBPS(l)[2] = 0;
        lb_show(l, w);
        return l->n;
    case 0x0405:                                /* LB_RESETCONTENT       */
        if (!lb_gone(l, h, 0, l->n))
            return 0;
        lb_empty(l);
        lb_show(l, w);
        return 0;
    case 0x0406:                                /* LB_SETSEL             */
        if (!LB_MSEL(w)) return -1;
        lb_foc(l, w, 0);
        if ((short)LOWORD(lp) == -1) {
            WORD i;
            for (i = 0; i < l->n; i++) lb_setsel(l, i, (BYTE)(wp != 0));
        } else if (LOWORD(lp) < l->n) {
            lb_setsel(l, LOWORD(lp), (BYTE)(wp != 0));
            if (wp) l->cur = LOWORD(lp);        /* 3.1: Schreibmarke dorthin */
        } else {
            lb_foc(l, w, 0x10);
            return -1;
        }
        InvalidateRect(h, 0, 0);
        lb_foc(l, w, 0x10);
        return 0;
    case 0x0407:                                /* LB_SETCURSEL          */
        if (LB_MSEL(w)) return -1;
        if (wp != 0xFFFF && wp >= l->n)         /* 3.1: Auswahl bleibt    */
            return -1;
        if (l->cur != 0xFFFF)
            l->car = l->cur;
        if (LB_OD(w)) lb_odcur(l, w, wp);
        else {
            l->cur = wp;
            lb_show(l, w);
        }
        return wp < l->n ? (LONG)wp : -1L;
    case 0x0408:                                /* LB_GETSEL             */
        if (wp >= l->n) return -1;
        return LB_MSEL(w) ? lb_issel(l, wp) : wp == l->cur;
    case 0x0409:                                /* LB_GETCURSEL          */
        return l->cur == 0xFFFF ? -1L : (LONG)l->cur;
    case 0x040A:                                /* LB_GETTEXT            */
        if (wp >= l->n) return -1;
        if (LB_NOSTR(w)) {
            *(DWORD FAR *)lp = LBD(l, wp);
            return 4;
        }
        if (px_is(w->task))                     /* Austauschbereich        */
            fstrncpy((LPSTR)lp, LBS(l, wp), 260);
        else                                    /* Windows: der ganze Text */
            fmemcpy((LPSTR)lp, LBS(l, wp), fstrlen(LBS(l, wp)) + 1);
        return fstrlen((LPSTR)lp);
    case 0x040B:                                /* LB_GETTEXTLEN         */
        if (wp >= l->n) return -1;
        return LB_NOSTR(w) ? 4 : (LONG)fstrlen(LBS(l, wp));
    case 0x040C:                                /* LB_GETCOUNT           */
        return l->n;
    case 0x0410: case 0x040D: {                 /* LB_FINDSTRING/SELECT  */
        WORD i, n, k;
        if (LB_NOSTR(w)) {                      /* Daten vergleichen -   */
                                                /* lp ist kein Zeiger!   */
            for (k = 0; k < l->n; k++) {
                i = (WORD)((short)wp + 1 + k) % l->n;
                if (LBD(l, i) == lp) {
                    if (m == 0x040D) lb_move(l, w, i, 0);
                    return i;
                }
            }
            return -1;
        }
        n = fstrlen((LPCSTR)lp);
        if (!n)                                 /* 3.1: leerer Text: LB_ERR */
            return -1;
        for (k = 0; k < l->n; k++) {
            i = (WORD)((short)wp + 1 + k) % l->n;
            {
                LPCSTR a = LBS(l, i), b = (LPCSTR)lp;
                WORD j;
                for (j = 0; j < n; j++) {
                    BYTE x = a[j], y = b[j];
                    if (LB_UP(x) != LB_UP(y)) break;
                }
                if (j == n) {
                    if (m == 0x040D) lb_move(l, w, i, 0);
                    return i;
                }
            }
        }
        return -1;
    }
    case 0x0411: {                              /* LB_GETSELCOUNT        */
        WORD i, c = 0;
        if (!LB_MSEL(w)) return -1;
        for (i = 0; i < l->n; i++) c += lb_issel(l, i);
        return c;
    }
    case 0x0412: {                              /* LB_GETSELITEMS        */
        WORD i, c = 0;
        short FAR *a = (short FAR *)lp;
        if (!LB_MSEL(w)) return -1;
        for (i = 0; i < l->n && c < wp; i++)
            if (lb_issel(l, i)) a[c++] = i;
        return c;
    }
    case 0x0413: {                              /* LB_SETTABSTOPS        */
        /* Dialogeinheiten -> Pixel (Systemschrift 8 breit: x * 8 / 4);
           0 = alle 32, 1 = alle n, sonst die Liste */
        WORD FAR *tb = LBTAB(l), k;
        const short FAR *a = (const short FAR *)lp;
        if (!wp || !a)
            tb[0] = 0;
        else if (wp == 1) {
            tb[0] = 0x8000u | (WORD)(a[0] > 0 ? a[0] * 2 : 64);
        } else {
            for (k = 0; k < wp && k < 16; k++)
                tb[1 + k] = a[k] > 0 ? a[k] * 2 : 0;
            tb[0] = k;
        }
        return 1;
    }
    case 0x040E:                                /* LB_DIR                */
        return dir_fill(h, wp, (LPCSTR)lp, 0);
    case 0x0417:                                /* LB_ADDFILE            */
        return dir_fill(h, 0x27, (LPCSTR)lp, 0);
    case 0x0415:                                /* LB_SETHORIZONTALEXTENT */
        l->hext = wp;
        lb_sb(l, w);
        InvalidateRect(h, 0, 0);
        return 0;
    case 0x0414:                                /* LB_GETHORIZONTALEXTENT */
        return l->hext;
    case 0x0416:                                /* LB_SETCOLUMNWIDTH     */
        if (wp > 0) l->colw = wp;
        lb_show(l, w);
        return 0;
    case 0x0419: {                              /* LB_GETITEMRECT        */
        RECT FAR *rc = (RECT FAR *)lp;
        static RECT t;
        if (wp && wp >= l->n) return -1;        /* 0 auch leer (WordPerfect 6.0 teilt durch die Hoehe) */
        if (!lb_rect(l, w, wp, &t)) {
            t.left = 0; t.right = w->cr.right - w->cr.left;
            t.top = LB_VAR(w) ? lb_vtop(l, wp) : ((short)wp - (short)l->top) * (short)l->ih;
            t.bottom = t.top + (LB_VAR(w) && wp < l->n ? LBIH(l, wp) : l->ih);
        }
        *rc = t;
        return 1;
    }
    case 0x041A:                                /* LB_GETITEMDATA        */
        return wp < l->n ? (LONG)LBD(l, wp) : -1L;
    case 0x041B:                                /* LB_SETITEMDATA        */
        if (wp >= l->n) return -1;
        LBD(l, wp) = lp;
        return 0;
    case 0x041C: {                              /* LB_SELITEMRANGE       */
        WORD i, a = LOWORD(lp), b = HIWORD(lp);
        if (!LB_MSEL(w)) return -1;
        if (a > b) { i = a; a = b; b = i; }     /* 3.1 nimmt beide Richtungen */
        for (i = a; i <= b && i < l->n; i++) lb_setsel(l, i, wp != 0);
        InvalidateRect(h, 0, 0);
        return 1;
    }
    case 0x041F:                                /* LB_SETCARETINDEX      */
        if (wp >= l->n) return -1;
        if (LB_OD(w)) {                         /* 3.1: nur Mehrfachauswahl */
            if (!LB_MSEL(w)) return -1;
            lb_foc(l, w, 0);
            l->cur = wp;
            if (wp < l->top || wp >= l->top + lb_page(l, w)) lb_show(l, w);
            LBPS(l)[1] = wp;
            lb_foc(l, w, 0x10);
            return 0;
        }
        l->cur = wp;
        lb_show(l, w);
        return 0;
    case 0x0420:                                /* LB_GETCARETINDEX      */
        return l->cur == 0xFFFF ? l->car : l->cur;
    case 0x0421:                                /* LB_SETITEMHEIGHT      */
        if (LB_VAR(w)) {                        /* 3.1: nur dieser Eintrag */
            if (wp >= l->n) return -1;
            if (LOWORD(lp) < 256) LBIH(l, wp) = (BYTE)lp;
            LBPS(l)[2] = 0;
        } else if (LOWORD(lp) > 0 && LOWORD(lp) < 256) l->ih = LOWORD(lp);
        lb_show(l, w);
        return 0;
    case 0x0422:                                /* LB_GETITEMHEIGHT      */
        return LB_VAR(w) && wp < l->n ? LBIH(l, wp) : l->ih;
    case 0x0423: {                              /* LB_FINDSTRINGEXACT    */
        WORD i, k;
        if (!l->n) return -1;
        for (k = 0; k < l->n; k++) {
            i = (WORD)((short)wp + 1 + k) % l->n;
            if (LB_NOSTR(w) ? LBD(l, i) == lp : !fstricmp(LBS(l, i), (LPCSTR)lp))
                return i;
        }
        return -1;
    }
    case 0x040F: return l->top;                 /* LB_GETTOPINDEX        */
    case 0x0418:                                /* LB_SETTOPINDEX        */
        if (wp >= l->n) return -1;
        {                                       /* 3.1: nicht weiter, als */
            WORD pg = lb_page(l, w);            /* die letzte Seite zeigt */
            WORD mx = (w->style & LBS_MULTICOL) ? l->n : LB_VAR(w) ? lb_maxtop(l, w) : l->n > pg ? l->n - pg : 0;
            l->top = wp < mx ? wp : mx;
        }
        lb_show(l, w);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
/* Programm hart beendet: Platz als Dialog bzw. Liste frei */
void dlg_gone(HWND h)
{
    struct dlg *d = dptr_(h);
    struct lb FAR *l = lbp(h);
    if (d)
        dlg_sf[d - dt] = 0, d->h = 0;
    if (l) {
        if (l->seg)
            seg_del(l->seg);
        l->seg = 0, l->h = 0;
    }
}
