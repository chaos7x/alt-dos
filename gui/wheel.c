/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Mausrad, rechte und mittlere Taste (6.8/5.8,
 * docs/GUI-NATIV.md "Mausrad und rechte Maustaste").
 *
 * Rad: es rollt, was unter dem Zeiger liegt. Win16-Programme kennen kein
 * Rad, deshalb bekommen sie das, was ein Klick auf die Pfeile der
 * Bildlaufleiste schickt (WM_VSCROLL SB_LINEUP/DOWN, danach SB_ENDSCROLL).
 * Eigene Programme ebenso; hat keins der Fenster unter dem Zeiger eine
 * Leiste, geht WM_MOUSEWHEEL hin. Win32-Programme bekommen immer
 * WM_MOUSEWHEEL, DefWindowProc rollt dann.
 *   WIN.INI [windows] WheelScrollLines   Zeilen je Raste (3, 0 = aus)
 *
 * Rechte Taste: Doppelklick wie Windows (CS_DBLCLKS), mittlere Taste
 * ebenso; eigene und Win32-Programme bekommen beim Loslassen
 * WM_CONTEXTMENU (wParam = Fenster, lParam = Bildschirmpunkt), das wie
 * bei Windows 95 zu den Eltern weiterwandert. Win16-Programme sehen
 * davon nichts, Windows 3.1 kennt es nicht.
 *
 * Eigener Code nach dem dokumentierten Verhalten von Windows. Modell
 * large mit -zc -zt0 wie desk.c: nichts in DGROUP.
 */
#include "gui.h"

HWND  API WindowFromPoint(POINT p);
HWND  API GetCapture(void);
short API GetClassName(HWND h, LPSTR s, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
DWORD API GetTickCount(void);
WORD  API GetDoubleClickTime(void);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL  API EnableMenuItem(HMENU h, WORD id, WORD fl);
BOOL  API IsClipboardFormatAvailable(WORD f);

#define WM_COMMAND_     0x0111
#define WM_HSCROLL      0x0114
#define WM_VSCROLL      0x0115
#define WM_RBUTTONDOWN  0x0204
#define WM_RBUTTONUP    0x0205
#define WM_MOUSEWHEEL   0x020A
#define WM_CONTEXTMENU  0x007B
#define WS_CHILD        0x40000000UL
#define WS_MINIMIZE     0x20000000UL
#define WS_DISABLED     0x08000000UL
#define WS_VSCROLL      0x00200000UL
#define WS_HSCROLL      0x00100000UL
#define SB_ENDSCROLL    8
#define NOTCH           120             /* wParam je Raste, > 0 = hoch    */
#define WMAX            8               /* so viele Rasten warten hoechstens */

BYTE FAR whl_on = 0;                    /* wh_n != 0 (user_input)         */
BYTE FAR whl_ln = 3;                    /* Zeilen je Raste                */
static short wh_n;                      /* offene Rasten, > 0 = runter    */
static HWND wh_h;                       /* Fenster unter dem Zeiger       */
static POINT wh_p;

/* ---- Dateien auf ein Fenster ziehen (WM_DROPFILES, docs/GUI-NATIV.md
   "Dateien auf Programme ziehen"): Win16-Programme melden sich mit
   DragAcceptFiles (u16y.c), eigene mit GnDropAccept */
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
BOOL  API GlobalUnlock(WORD h);
void  API GetCursorPos(POINT FAR *p);
void  API ScreenToClient(HWND h, POINT FAR *p);
void  API GetClientRect(HWND h, RECT FAR *r);
#define WM_DROPFILES 0x0233
#define WS_EX_ACCEPTFILES 0x10

static struct wnd FAR *top_wnd(struct wnd FAR *w);
void API GnDropAccept(HWND h, BOOL on)
{
    struct wnd FAR *w = wptr(h);
    if (w)
        w->exstyle = on ? w->exstyle | WS_EX_ACCEPTFILES : w->exstyle & ~(DWORD)WS_EX_ACCEPTFILES;
}
/* Dateien (Codepage, je mit 0, zusammen n Byte) auf das Fenster unter dem
   Zeiger legen -> 1; n = 0 fragt nur, ob dort eines welche nimmt */
WORD API GnDropFiles(const char FAR *s, WORD n)
{
    static POINT p;
    static RECT r;
    struct wnd FAR *w;
    WORD FAR *q;
    char FAR *d;
    HWND h;
    WORD g, i;
    GetCursorPos(&p);
    h = WindowFromPoint(p);
    if (!(w = wptr(h)) || (top_wnd(w)->style & WS_DISABLED))
        return 0;
    while (!(w->exstyle & WS_EX_ACCEPTFILES)) { /* sonst nimmt es ein Elternfenster */
        if (!(w->style & WS_CHILD) || !(h = GetParent(h)) || !(w = wptr(h)))
            return 0;
    }
    if (!n)
        return 1;
    if (!(g = GlobalAlloc(0x2042, (DWORD)n + 9)))   /* DDESHARE|MOVEABLE|ZEROINIT */
        return 0;
    q = (WORD FAR *)GlobalLock(g);
    ScreenToClient(h, &p);
    GetClientRect(h, &r);
    q[0] = 8;                                   /* DROPFILES von Win 3.1 */
    q[1] = p.x;
    q[2] = p.y;
    q[3] = p.x < 0 || p.y < 0 || p.x >= r.right || p.y >= r.bottom;
    d = (char FAR *)(q + 4);
    for (i = 0; i < n; i++)
        d[i] = oem2ansi(s[i]);
    GlobalUnlock(g);
    if (!PostMessage(h, WM_DROPFILES, g, 0)) {
        GlobalFree(g);
        return 0;
    }
    return 1;
}
/* eigenes Programm holt die Namen zu WM_DROPFILES (wParam = g): Codepage,
   je mit 0, am Ende eine 0 -> Zahl der ganzen Namen in buf; g ist danach frei */
WORD API GnDropGet(WORD g, BYTE FAR *buf, WORD n)
{
    WORD FAR *q = (WORD FAR *)GlobalLock(g);
    char FAR *s;
    WORD k = 0, o = 0, l, i;
    if (!q || n < 2)
        return 0;
    for (s = (char FAR *)q + q[0]; (l = fstrlen(s)) != 0 && l + 2 <= n - o; s += l + 1, k++) {
        for (i = 0; i <= l; i++)
            buf[o + i] = ansi2oem(s[i]);
        o += l + 1;
    }
    buf[o] = 0;
    GlobalUnlock(g);
    GlobalFree(g);
    return k;
}

void wheel_init(void)
{
    WORD n = GetProfileInt("windows", "WheelScrollLines", 3);
    whl_ln = n > 20 ? 20 : (BYTE)n;
}

static int cls_is(HWND h, LPCSTR s)
{
    char c[16];
    return GetClassName(h, c, sizeof(c)) && !fstricmp(c, s);
}
static int has_range(struct wnd FAR *w, WORD v) { return w->sb[v][1] > w->sb[v][0]; }

/* Leiste am Fenster h (oder als Steuerelement darin auf Hoehe des
   Zeigers): -> Empfaenger, *ctl = Steuerelement, *v = senkrecht */
static HWND bar_at(HWND h, POINT p, HWND FAR *ctl, WORD FAR *v)
{
    struct wnd FAR *w = wptr(h);
    short i;
    *ctl = 0;
    *v = 1;
    if (w->internal && cls_is(h, "SCROLLBAR")) {        /* Zeiger darauf  */
        *v = (WORD)w->style & 1;                        /* SBS_VERT       */
        if (((WORD)w->style & 8) || !has_range(w, *v) || !w->enabled)
            return 0;
        *ctl = h;
        return w->parent;
    }
    if ((w->style & WS_HSCROLL) && has_range(w, 0) &&
        (p.y >= w->cr.bottom ||                         /* Leiste unten   */
         (!(w->style & WS_VSCROLL) && w->internal && cls_is(h, "LISTBOX")))) {
        *v = 0;                                         /* mehrspaltig    */
        return h;
    }
    if (w->style & WS_VSCROLL)
        return has_range(w, 1) ? h : 0;
    for (i = 0; i < (short)ww_top; i++) {               /* eigene Leiste  */
        struct wnd FAR *c = &ww[i];
        if (c->used && (c->style & WS_CHILD) && c->parent == h && c->visible &&
            c->enabled && c->internal && ((WORD)c->style & 9) == 1 &&
            p.y >= c->wr.top && p.y < c->wr.bottom && has_range(c, 1) &&
            cls_is(HW(i), "SCROLLBAR")) {
            *ctl = HW(i);
            return h;
        }
    }
    return 0;
}

static void scroll(HWND h, HWND ctl, WORD v, short n)
{
    WORD m = v ? WM_VSCROLL : WM_HSCROLL, k = whl_ln, f = 0;
    struct wnd FAR *w = wptr(h);
    if (!ctl && w && w->internal && cls_is(h, "EDIT"))
        f = 1;                          /* edit.c: haelt am Textende      */
    while (k--)
        post_msg(h, m, n > 0 ? 1 : 0, MAKELONG(f, ctl));    /* SB_LINE*   */
    post_msg(h, m, SB_ENDSCROLL, MAKELONG(0, ctl));
}

/* Platz in der Schlange fuer eine Raste? Das Rad wartet sonst, damit es
   keine Tasten und Klicks verdraengt */
static int room(int t)
{
    struct wtask *k;
    if (t < 0 || !wt[t].used)
        return 1;
    k = &wt[t];
    return (WORD)((k->qt + NQ - k->qh) % NQ) < (WORD)(NQ / 2 - whl_ln);
}

/* offene Rasten zustellen, eine je Runde der Hauptschleife */
void wheel_pump(void)
{
    struct wnd FAR *w = wptr(wh_h), FAR *q;
    HWND h, ctl, to;
    WORD v;
    short n = wh_n > 0 ? 1 : -1;
    if (!wh_n)
        return;
    if (!w) {
        wh_n = whl_on = 0;
        return;
    }
    if (!room(w->task))
        return;
    wh_n -= n;
    whl_on = wh_n != 0;
    if (w->task >= 0 && w32_task(w->task)) {
        post_msg(wh_h, WM_MOUSEWHEEL, (WORD)(-n * NOTCH), MAKELONG(wh_p.x, wh_p.y));
        return;
    }
    for (h = wh_h; (q = wptr(h)) != 0; h = q->parent) {
        if ((to = bar_at(h, wh_p, &ctl, &v)) != 0) {
            scroll(to, ctl, v, n);
            return;
        }
        if (!(q->style & WS_CHILD))
            break;
    }
    if (w->task >= 0 && px_is(w->task))
        post_msg(wh_h, WM_MOUSEWHEEL, (WORD)(-n * NOTCH), MAKELONG(wh_p.x, wh_p.y));
}

static struct wnd FAR *top_wnd(struct wnd FAR *w)
{
    struct wnd FAR *p;
    while ((w->style & WS_CHILD) && (p = wptr(w->parent)) != 0)
        w = p;
    return w;
}

/* user_input: n Rasten bei x/y, > 0 = runter */
void wheel_event(short x, short y, short n)
{
    struct wnd FAR *w, FAR *t;
    POINT p;
    HWND h;
    p.x = x;
    p.y = y;
    h = WindowFromPoint(p);
    w = wptr(h);
    if (!w || !whl_ln || GetCapture())
        return;
    if (track_busy() && (w->style & WS_CHILD))  /* offenes Menue; die Liste
                                                   eines Klappfelds rollt */
        return;
    t = top_wnd(w);
    if ((t->style & (WS_DISABLED | WS_MINIMIZE)) || (w->style & WS_MINIMIZE))
        return;                                 /* modaler Dialog davor   */
    if (h != wh_h || (wh_n > 0) != (n > 0))
        wh_n = 0;                               /* andere Richtung: gleich */
    wh_h = h;
    wh_p = p;
    n += wh_n;
    wh_n = n > WMAX ? WMAX : n < -WMAX ? -WMAX : n;
    whl_on = 1;
}

/* rechte und mittlere Taste im Arbeitsbereich (mouse_event) */
static HWND bl_h[3];
static DWORD bl_t[3];
static POINT bl_p[3];
void btn_event(HWND h, BYTE down, BYTE up, WORD kf, DWORD lp, short x, short y, DWORD now, int dbl)
{
    BYTE i;
    if ((down | up) & 4)
        kf |= down & 4 ? 0x10 : 0;              /* MK_MBUTTON             */
    for (i = 1; i < 3; i++) {
        WORD m = WM_RBUTTONDOWN - 3 + 3 * i;
        if (down & (1 << i)) {
            short dx = x - bl_p[i].x, dy = y - bl_p[i].y;
            if (dbl && bl_h[i] == h && now - bl_t[i] < GetDoubleClickTime() &&
                dx >= -2 && dx <= 2 && dy >= -2 && dy <= 2) {
                bl_h[i] = 0;
                m += 2;                         /* WM_xBUTTONDBLCLK       */
            } else {
                bl_h[i] = h;
                bl_t[i] = now;
                bl_p[i].x = x;
                bl_p[i].y = y;
            }
            post_msg(h, m, kf, lp);
            click_mark(h, m, lp);
        } else if (up & (1 << i))
            post_msg(h, m + 1, kf, lp);
    }
}

/* DefWindowProc: WM_RBUTTONUP, WM_CONTEXTMENU, WM_MOUSEWHEEL */
LONG mouse_def(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    if (!w || w->task < 0 || !(px_is(w->task) || w32_task(w->task)))
        return 0;
    if (m == WM_RBUTTONUP) {
        struct wnd FAR *t = top_wnd(w);
        if (t->style & WS_DISABLED)     /* Dialog davor: das Loslassen kam */
            return 0;                   /* trotzdem an                    */
        return send_msg(h, WM_CONTEXTMENU, h, MAKELONG((WORD)lp + w->cr.left, HIWORD(lp) + w->cr.top));
    }
    if (m == WM_MOUSEWHEEL) {
        HWND ctl, to;
        WORD v;
        POINT p;
        p.x = LOWORD(lp);
        p.y = HIWORD(lp);
        if ((to = bar_at(h, p, &ctl, &v)) != 0) {
            scroll(to, ctl, v, (short)wp > 0 ? -1 : 1);
            return 0;
        }
    }
    return (w->style & WS_CHILD) && w->parent ? send_msg(w->parent, m, wp, lp) : 0;
}

/* Eingabefeld eigener und von Win32-Programmen: Menue wie Windows 95 */
#define E_N 6
static const char __far *const __far e_txt[E_N] = {
    "&R\374ckg\344ngig", "&Ausschneiden", "&Kopieren", "&Einf\374gen", "&L\366schen", "Alles &markieren"
};
int edit_menu(HWND h, DWORD lp, int ro)
{
    struct wnd FAR *w = wptr(h);
    HMENU m;
    DWORD s;
    WORD c, i, len, sel, pw;
    short x = LOWORD(lp), y = HIWORD(lp);
    if (!w || w->task < 0 || !(px_is(w->task) || w32_task(w->task)))
        return 0;                       /* Windows 3.1 hat keins          */
    if ((m = CreatePopupMenu()) == 0)
        return 0;
    SetFocus(h);
    s = send_msg(h, 0x0400, 0, 0);      /* EM_GETSEL                      */
    sel = LOWORD(s) != HIWORD(s);
    len = (WORD)send_msg(h, 0x000E, 0, 0);
    pw = ((WORD)w->style & 0x0020) != 0;
    for (i = 0; i < E_N; i++) {
        WORD on = i == 0 ? !ro && send_msg(h, 0x0416, 0, 0) :
                  i == 1 ? sel && !ro && !pw : i == 2 ? sel && !pw :
                  i == 3 ? !ro && IsClipboardFormatAvailable(1) :
                  i == 4 ? sel && !ro : len != 0;
        if (i == 1 || i == 5)
            AppendMenu(m, 0x0800, 0, 0);        /* MF_SEPARATOR           */
        AppendMenu(m, on ? 0 : 1, i + 1, e_txt[i]);     /* MF_GRAYED      */
    }
    c = menu_popup(h, m, x, y, 0, 0x4002);      /* wie TrackPopupMenu     */
    DestroyMenu(m);
    if (!c || c == 0xFFFF || !wptr(h))
        return 1;
    if (c == 6)
        send_msg(h, 0x0401, 0, MAKELONG(0, 0xFFFF));    /* EM_SETSEL      */
    else
        send_msg(h, c == 1 ? 0x0304 : c == 2 ? 0x0300 : c == 3 ? 0x0301 :
                    c == 4 ? 0x0302 : 0x0303, 0, 0);
    return 1;
}

/* ---- Einschraenkungen aus u16y.c (hier, weil das Segment von user.c voll
   ist) ---- */
/* Zeiger in den Grenzen von ClipCursor halten; der Kernel bekommt die
   neue Stelle, sonst haette der Zeiger am Rand einen toten Weg */
void mou_clip(short FAR *x, short FAR *y)
{
    short a = *x, b = *y;
    if (!ulim.clip_on)
        return;
    if (a >= ulim.clip.right) a = ulim.clip.right - 1;
    if (a < ulim.clip.left) a = ulim.clip.left;
    if (b >= ulim.clip.bottom) b = ulim.clip.bottom - 1;
    if (b < ulim.clip.top) b = ulim.clip.top;
    if (a != *x || b != *y) {
        *x = a; *y = b;
        fapi_call(NKD_MOUSHOWPTR, MOU_SETXY, a, b);
    }
}
/* Darf Fenster w Eingaben bekommen, solange ulim.sysm systemmodal ist?
   Alle Fenster seines Programms (Meldungen, die es selbst zeigt) */
int sysm_ok(struct wnd FAR *w)
{
    struct wnd FAR *s = wptr(ulim.sysm);
    if (!s)
        ulim.sysm = 0;
    return !s || w->task == s->task;
}
