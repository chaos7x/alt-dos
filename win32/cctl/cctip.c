/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Kurzhinweise "tooltips_class32" (win32/cctl/cc.h) */
#include "cc.h"

struct tool { UINT fl; HWND h; UINT id; RECT r; HINSTANCE inst; char *t; LPARAM lp; };
struct tip {
    struct tool *a;
    int n, cap, cur, shown;             /* cur: unter dem Zeiger, -1      */
    int off;                            /* TTM_ACTIVATE FALSE             */
    int init, pop, re, wid;             /* Fristen in ms, groesste Breite */
    int trk, tx, ty;                    /* TTM_TRACKACTIVATE              */
    HFONT font;
    COLORREF bk, fg;
    DWORD gone;                         /* wann er zuletzt verschwand     */
    char t[400];
};
#define T_WAIT 1
#define T_POP 2
#define T_LOOK 3
#define TI_V1 40                        /* TOOLINFO ohne lParam           */
static const char sub_name[] = "CCTipProc", sub_tip[] = "CCTipWnd";

static int find(struct tip *d, HWND h, UINT id)
{
    int i;
    for (i = 0; i < d->n; i++)
        if (d->a[i].h == h && d->a[i].id == id)
            return i;
    return -1;
}
/* Werkzeug unter p (Client-Koordinaten von h) */
static int hit(struct tip *d, HWND h, POINT p)
{
    int i;
    for (i = 0; i < d->n; i++)
        if (d->a[i].fl & TTF_IDISHWND ? (HWND)d->a[i].id == h : d->a[i].h == h && PtInRect(&d->a[i].r, p))
            return i;
    return -1;
}
static void hide(HWND h, struct tip *d)
{
    KillTimer(h, T_WAIT);
    KillTimer(h, T_POP);
    if (!d->shown)
        return;
    KillTimer(h, T_LOOK);
    d->shown = 0;
    d->gone = GetTickCount();
    ShowWindow(h, SW_HIDE);
    if (d->cur >= 0 && d->cur < d->n)
        cc_notify(d->a[d->cur].h, h, TTN_POP, 0);
}
static void text(HWND h, struct tip *d, int i)
{
    struct tool *t = &d->a[i];
    d->t[0] = 0;
    if (t->t == LPSTR_TEXTCALLBACKA) {
        NMTTDISPINFOA n;
        cc_zero(&n, sizeof(n));
        n.lpszText = n.szText;
        n.uFlags = t->fl;
        n.lParam = t->lp;
        n.hdr.hwndFrom = h;
        n.hdr.idFrom = t->id;
        n.hdr.code = TTN_NEEDTEXTA;
        SendMessageA(t->h, WM_NOTIFY, t->id, (LPARAM)&n);
        if (n.lpszText && CC_CONST(n.lpszText))
            LoadStringA(n.hinst, (DWORD)n.lpszText, d->t, sizeof(d->t));
        else if (n.lpszText)
            lstrcpynA(d->t, n.lpszText, sizeof(d->t));
    } else if (t->t && CC_CONST(t->t))
        LoadStringA(t->inst, (DWORD)t->t, d->t, sizeof(d->t));
    else if (t->t)
        lstrcpynA(d->t, t->t, sizeof(d->t));
}
static void show(HWND h, struct tip *d, int i)
{
    HDC dc;
    HGDIOBJ o;
    RECT r, k;
    POINT p;
    int x, y, sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    text(h, d, i);
    if (!d->t[0] || d->off)
        return;
    d->cur = i;
    dc = GetDC(h);
    o = SelectObject(dc, d->font);
    SetRect(&r, 0, 0, d->wid > 0 ? d->wid : 0, 0);
    DrawTextA(dc, d->t, -1, &r, DT_CALCRECT | DT_NOPREFIX | (d->wid > 0 ? DT_WORDBREAK : DT_SINGLELINE));
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    r.right += 6;
    r.bottom += 4;
    GetCursorPos(&p);
    x = p.x;
    y = p.y + 20;
    if (d->trk)
        x = d->tx, y = d->ty;
    else if (d->a[i].fl & TTF_CENTERTIP) {
        if (d->a[i].fl & TTF_IDISHWND)
            GetWindowRect((HWND)d->a[i].id, &k);
        else {
            k = d->a[i].r;
            MapWindowPoints(d->a[i].h, 0, (POINT *)&k, 2);
        }
        x = (k.left + k.right - r.right) / 2;
        y = k.bottom + 2;
    }
    if (x + r.right > sx)
        x = sx - r.right;
    if (y + r.bottom > sy)
        y = (d->trk ? sy : p.y - 2) - r.bottom;
    d->shown = 1;
    cc_notify(d->a[i].h, h, TTN_SHOW, 0);
    SetWindowPos(h, HWND_TOPMOST, x < 0 ? 0 : x, y < 0 ? 0 : y, r.right, r.bottom,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(h, 0, TRUE);
    UpdateWindow(h);
    if (!d->trk) {
        SetTimer(h, T_POP, d->pop, 0);
        SetTimer(h, T_LOOK, 200, 0);
    }
}
static void relay(HWND h, struct tip *d, const MSG *m)
{
    int i;
    POINT p;
    switch (m->message) {
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        hide(h, d);                     /* bis der Zeiger woanders ist    */
        break;
    case WM_MOUSEMOVE:
        if (d->trk)
            break;
        p.x = (short)LOWORD(m->lParam);
        p.y = (short)HIWORD(m->lParam);
        i = hit(d, m->hwnd, p);
        if (i == d->cur)
            break;
        hide(h, d);
        d->cur = i;
        if (i < 0 || d->off)
            break;
        SetTimer(h, T_WAIT, GetTickCount() - d->gone < 500 ? d->re : d->init, 0);
        break;
    }
}
void cc_relay(HWND tip, HWND h, UINT m, WPARAM w, LPARAM l)
{
    MSG g;
    if (!tip || m < WM_MOUSEFIRST || m > WM_MOUSELAST)
        return;
    cc_zero(&g, sizeof(g));
    g.hwnd = h;
    g.message = m;
    g.wParam = w;
    g.lParam = l;
    SendMessageA(tip, TTM_RELAYEVENT, 0, (LPARAM)&g);
}
/* TTF_SUBCLASS: das Fenster selbst mithoeren */
static LRESULT CALLBACK SubProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC old = (WNDPROC)GetPropA(h, sub_name);
    HWND tip = (HWND)GetPropA(h, sub_tip);
    if (IsWindow(tip))
        cc_relay(tip, h, m, w, l);
    if (m == WM_NCDESTROY) {
        RemovePropA(h, sub_name);
        RemovePropA(h, sub_tip);
        SetWindowLongA(h, GWL_WNDPROC, (LONG)old);
    }
    return CallWindowProcA(old, h, m, w, l);
}
static void set(struct tool *t, const TOOLINFOA *i, int all)
{
    if (all) {
        t->fl = i->uFlags;
        t->h = i->hwnd;
        t->id = i->uId;
        t->r = i->rect;
        if (i->cbSize > TI_V1)
            t->lp = i->lParam;
    }
    if (t->t != LPSTR_TEXTCALLBACKA && !CC_CONST(t->t))
        cc_free(t->t);
    t->inst = i->hinst;
    t->t = i->lpszText == LPSTR_TEXTCALLBACKA || CC_CONST(i->lpszText) ? i->lpszText : cc_dup(i->lpszText);
}
static BOOL get(struct tip *d, int n, TOOLINFOA *i)
{
    struct tool *t = &d->a[n];
    if (n < 0 || n >= d->n)
        return FALSE;
    if (i) {
        i->uFlags = t->fl;
        i->hwnd = t->h;
        i->uId = t->id;
        i->rect = t->r;
        i->hinst = t->inst;
        if (i->cbSize > TI_V1)
            i->lParam = t->lp;
        if (t->t == LPSTR_TEXTCALLBACKA || CC_CONST(t->t))
            i->lpszText = t->t;
        else if (i->lpszText)
            lstrcpynA(i->lpszText, t->t, 80);
    }
    return TRUE;
}

LRESULT CALLBACK TipProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct tip *d = DATA(h);
    TOOLINFOA *t = (TOOLINFOA *)l;
    int i;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        SetWindowLongA(h, GWL_STYLE, (GetWindowLongA(h, GWL_STYLE) & ~(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP);
        d->cur = -1;
        d->font = cc_font();
        d->init = GetDoubleClickTime();
        d->pop = d->init * 10;
        d->re = d->init / 5;
        d->bk = RGB(255, 255, 225);
        d->wid = -1;
        d->gone = GetTickCount() - 1000;
        return TRUE;
    case WM_NCDESTROY:
        for (i = 0; i < d->n; i++)
            if (d->a[i].t != LPSTR_TEXTCALLBACKA && !CC_CONST(d->a[i].t))
                cc_free(d->a[i].t);
        cc_free(d->a);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT s;
        RECT r;
        HDC dc = BeginPaint(h, &s);
        HGDIOBJ o = SelectObject(dc, d->font);
        HBRUSH b = CreateSolidBrush(d->bk);
        GetClientRect(h, &r);
        FillRect(dc, &r, b);
        DeleteObject(b);
        FrameRect(dc, &r, GetStockObject(BLACK_BRUSH));
        r.left += 3;
        r.top += 2;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, d->fg);
        DrawTextA(dc, d->t, -1, &r, DT_NOPREFIX | (d->wid > 0 ? DT_WORDBREAK : DT_SINGLELINE));
        SelectObject(dc, o);
        EndPaint(h, &s);
        return 0;
    }
    case WM_TIMER:
        if (w == T_WAIT) {
            KillTimer(h, T_WAIT);
            if (d->cur >= 0 && d->cur < d->n)
                show(h, d, d->cur);
        } else if (w == T_POP)
            hide(h, d);
        else if (w == T_LOOK && d->shown && d->cur >= 0) {      /* Zeiger weg? */
            POINT p;
            HWND u;
            GetCursorPos(&p);
            u = WindowFromPoint(p);
            ScreenToClient(u, &p);
            if (hit(d, u, p) != d->cur) {
                hide(h, d);
                d->cur = -1;
            }
        }
        return 0;
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;

    case TTM_ACTIVATE:
        d->off = !w;
        if (!w)
            hide(h, d);
        return 0;
    case TTM_SETDELAYTIME:
        i = (short)LOWORD(l);
        if (w == TTDT_AUTOMATIC) {
            if (i < 0)
                i = GetDoubleClickTime();
            d->init = i; d->pop = i * 10; d->re = i / 5;
        } else if (w == TTDT_RESHOW)
            d->re = i < 0 ? GetDoubleClickTime() / 5 : i;
        else if (w == TTDT_AUTOPOP)
            d->pop = i < 0 ? GetDoubleClickTime() * 10 : i;
        else if (w == TTDT_INITIAL)
            d->init = i < 0 ? GetDoubleClickTime() : i;
        return 0;
    case TTM_GETDELAYTIME:
        return w == TTDT_RESHOW ? d->re : w == TTDT_AUTOPOP ? d->pop : d->init;
    case TTM_ADDTOOLA:
        if (!t || t->cbSize < TI_V1)
            return FALSE;
        if (d->n == d->cap) {
            struct tool *a = cc_grow(d->a, (d->cap + 16) * sizeof(*a));
            if (!a)
                return FALSE;
            d->a = a;
            d->cap += 16;
        }
        cc_zero(&d->a[d->n], sizeof(d->a[0]));
        set(&d->a[d->n++], t, 1);
        if (t->uFlags & TTF_SUBCLASS) {
            HWND u = t->uFlags & TTF_IDISHWND ? (HWND)t->uId : t->hwnd;
            if (!GetPropA(u, sub_name)) {
                SetPropA(u, sub_tip, (HANDLE)h);
                SetPropA(u, sub_name, (HANDLE)GetWindowLongA(u, GWL_WNDPROC));
                SetWindowLongA(u, GWL_WNDPROC, (LONG)SubProc);
            }
        }
        return TRUE;
    case TTM_DELTOOLA:
        if ((i = find(d, t->hwnd, t->uId)) < 0)
            return 0;
        hide(h, d);
        d->cur = -1;
        if (d->a[i].t != LPSTR_TEXTCALLBACKA && !CC_CONST(d->a[i].t))
            cc_free(d->a[i].t);
        for (d->n--; i < d->n; i++)
            d->a[i] = d->a[i + 1];
        return 0;
    case TTM_NEWTOOLRECTA:
        if ((i = find(d, t->hwnd, t->uId)) >= 0)
            d->a[i].r = t->rect;
        return 0;
    case TTM_RELAYEVENT:
        relay(h, d, (MSG *)l);
        return 0;
    case TTM_GETTOOLINFOA:
        return get(d, find(d, t->hwnd, t->uId), t);
    case TTM_SETTOOLINFOA:
        if ((i = find(d, t->hwnd, t->uId)) >= 0)
            set(&d->a[i], t, 1);
        return 0;
    case TTM_UPDATETIPTEXTA:
        if ((i = find(d, t->hwnd, t->uId)) >= 0) {
            set(&d->a[i], t, 0);
            if (d->shown && d->cur == i)
                show(h, d, i);
        }
        return 0;
    case TTM_HITTESTA: {
        TTHITTESTINFOA *q = (TTHITTESTINFOA *)l;
        return get(d, hit(d, q->hwnd, q->pt), &q->ti);
    }
    case TTM_GETTEXTA:
        if ((i = find(d, t->hwnd, t->uId)) >= 0 && t->lpszText) {
            text(h, d, i);
            lstrcpynA(t->lpszText, d->t, 80);
        }
        return 0;
    case TTM_GETTOOLCOUNT:
        return d->n;
    case TTM_ENUMTOOLSA:
        return get(d, w, t);
    case TTM_GETCURRENTTOOLA:
        return d->shown && get(d, d->cur, t);
    case TTM_WINDOWFROMPOINT:
        return (LRESULT)WindowFromPoint(*(POINT *)l);
    case TTM_TRACKACTIVATE:
        if (w && t) {
            d->trk = 1;
            if ((i = find(d, t->hwnd, t->uId)) >= 0)
                show(h, d, i);
        } else {
            hide(h, d);
            d->trk = 0;
            d->cur = -1;
        }
        return 0;
    case TTM_TRACKPOSITION:
        d->tx = (short)LOWORD(l);
        d->ty = (short)HIWORD(l);
        if (d->trk && d->shown)
            SetWindowPos(h, 0, d->tx, d->ty, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    case TTM_SETTIPBKCOLOR:   d->bk = w; return 0;
    case TTM_GETTIPBKCOLOR:   return d->bk;
    case TTM_SETTIPTEXTCOLOR: d->fg = w; return 0;
    case TTM_GETTIPTEXTCOLOR: return d->fg;
    case TTM_SETMAXTIPWIDTH:  i = d->wid; d->wid = l; return i;
    case TTM_GETMAXTIPWIDTH:  return d->wid;
    case TTM_POP:
        hide(h, d);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
