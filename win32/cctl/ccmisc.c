/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Drehfeld, Fortschritt, Schieber (win32/cctl/cc.h) */
#include "cc.h"

/* ---- "msctls_updown32" -------------------------------------------------------------------------- */
struct ud { HWND bud; int lo, hi, pos, base, down, cnt, na; UDACCEL a[8]; };
static const char ud_old[] = "CCUpDownProc", ud_wnd[] = "CCUpDownWnd";

static void ud_text(HWND h, struct ud *d)
{
    char b[24], t[32], c[40];
    int i, k, n;
    LONG st = GetWindowLongA(h, GWL_STYLE);
    if (!(st & UDS_SETBUDDYINT) || !IsWindow(d->bud))
        return;
    GetClassNameA(d->bud, c, sizeof(c));
    if (!lstrcmpiA(c, "ListBox")) {
        SendMessageA(d->bud, LB_SETCURSEL, d->pos, 0);
        return;
    }
    wsprintfA(b, d->base == 16 ? "0x%04X" : "%d", d->pos);
    if (d->base != 16 && !(st & UDS_NOTHOUSANDS)) {
        char s[8];
        GetProfileStringA("intl", "sThousand", ",", s, sizeof(s));
        n = lstrlenA(b);
        for (i = k = 0; i < n; i++) {
            t[k++] = b[i];
            if (n - 1 - i && (n - 1 - i) % 3 == 0 && b[i] != '-')
                t[k++] = s[0];
        }
        t[k] = 0;
    } else
        lstrcpyA(t, b);
    GetWindowTextA(d->bud, c, sizeof(c));
    if (lstrcmpA(c, t))
        SetWindowTextA(d->bud, t);
}
static void ud_read(HWND h, struct ud *d)
{
    char b[32];
    int i, v = 0, neg = 0, any = 0;
    if (!(GetWindowLongA(h, GWL_STYLE) & UDS_SETBUDDYINT) || !IsWindow(d->bud))
        return;
    GetClassNameA(d->bud, b, sizeof(b));
    if (!lstrcmpiA(b, "ListBox")) {
        d->pos = SendMessageA(d->bud, LB_GETCURSEL, 0, 0);
        return;
    }
    GetWindowTextA(d->bud, b, sizeof(b));
    for (i = 0; b[i]; i++) {
        int c = b[i];
        if (c == '-')
            neg = 1;
        else if (c >= '0' && c <= '9')
            v = v * d->base + c - '0', any = 1;
        else if (d->base == 16 && (c | 32) >= 'a' && (c | 32) <= 'f')
            v = v * 16 + (c | 32) - 'a' + 10, any = 1;
    }
    if (any)
        d->pos = neg ? -v : v;
}
static int ud_clip(struct ud *d, int v, int wrap)
{
    int lo = d->lo < d->hi ? d->lo : d->hi, hi = d->lo < d->hi ? d->hi : d->lo;
    if (v < lo)
        return wrap ? hi : lo;
    return v > hi ? wrap ? lo : hi : v;
}
static void ud_step(HWND h, struct ud *d, int up, int n)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    NMUPDOWN u;
    ud_read(h, d);
    if (d->hi < d->lo)
        up = !up;
    cc_zero(&u, sizeof(u));
    u.iPos = d->pos;
    u.iDelta = up ? n : -n;
    if (cc_notify(GetParent(h), h, UDN_DELTAPOS, &u.hdr))
        return;
    d->pos = ud_clip(d, d->pos + u.iDelta, st & UDS_WRAP);
    ud_text(h, d);
    SendMessageA(GetParent(h), st & UDS_HORZ ? WM_HSCROLL : WM_VSCROLL, MAKELONG(SB_THUMBPOSITION, d->pos), (LPARAM)h);
}
static LRESULT CALLBACK BuddyProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC old = (WNDPROC)GetPropA(h, ud_old);
    HWND u = (HWND)GetPropA(h, ud_wnd);
    if (m == WM_KEYDOWN && (w == VK_UP || w == VK_DOWN) && IsWindow(u)) {
        ud_step(u, DATA(u), w == VK_UP, 1);
        return 0;
    }
    if (m == WM_NCDESTROY) {
        RemovePropA(h, ud_old);
        RemovePropA(h, ud_wnd);
        SetWindowLongA(h, GWL_WNDPROC, (LONG)old);
    }
    return CallWindowProcA(old, h, m, w, l);
}
static HWND ud_buddy(HWND h, struct ud *d, HWND b)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    HWND o = d->bud;
    RECT r;
    int w = GetSystemMetrics(SM_CXVSCROLL);
    d->bud = b;
    if (!b)
        return o;
    if ((st & UDS_ARROWKEYS) && !GetPropA(b, ud_old)) {
        SetPropA(b, ud_wnd, (HANDLE)h);
        SetPropA(b, ud_old, (HANDLE)GetWindowLongA(b, GWL_WNDPROC));
        SetWindowLongA(b, GWL_WNDPROC, (LONG)BuddyProc);
    }
    if (st & (UDS_ALIGNLEFT | UDS_ALIGNRIGHT)) {
        GetWindowRect(b, &r);
        MapWindowPoints(0, GetParent(b), (POINT *)&r, 2);
        if (st & UDS_ALIGNLEFT) {
            SetWindowPos(b, 0, r.left + w, r.top, r.right - r.left - w, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(h, b, r.left, r.top, w, r.bottom - r.top, SWP_NOACTIVATE);
        } else {
            SetWindowPos(b, 0, 0, 0, r.right - r.left - w, r.bottom - r.top, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
            SetWindowPos(h, b, r.right - w, r.top, w, r.bottom - r.top, SWP_NOACTIVATE);
        }
    }
    return o;
}
static void ud_half(HWND h, RECT *r, int up)
{
    GetClientRect(h, r);
    if (GetWindowLongA(h, GWL_STYLE) & UDS_HORZ) {
        if (up) r->left = r->right / 2; else r->right /= 2;
    } else if (up)
        r->bottom /= 2;
    else
        r->top = r->bottom / 2;
}
LRESULT CALLBACK UpDownProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct ud *d = DATA(h);
    RECT r;
    POINT p;
    int i, o;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->lo = 100;
        d->base = 10;
        d->na = 1;
        d->a[0].nInc = 1;
        break;
    case WM_CREATE:
        if (GetWindowLongA(h, GWL_STYLE) & UDS_AUTOBUDDY)
            ud_buddy(h, d, GetWindow(h, GW_HWNDPREV));
        return 0;
    case WM_NCDESTROY:
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_ENABLE:
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT s;
        HDC dc = w ? (HDC)w : BeginPaint(h, &s);
        LONG st = GetWindowLongA(h, GWL_STYLE);
        for (i = 0; i < 2; i++) {
            ud_half(h, &r, i);
            DrawFrameControl(dc, &r, DFC_SCROLL,
                             (st & UDS_HORZ ? i ? DFCS_SCROLLRIGHT : DFCS_SCROLLLEFT : i ? DFCS_SCROLLUP : DFCS_SCROLLDOWN) |
                             (d->down == i + 1 ? DFCS_PUSHED : 0) | (st & WS_DISABLED ? DFCS_INACTIVE : 0));
        }
        if (!w)
            EndPaint(h, &s);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        p.x = (short)LOWORD(l);
        p.y = (short)HIWORD(l);
        ud_half(h, &r, 1);
        d->down = PtInRect(&r, p) ? 2 : 1;
        d->cnt = 0;
        SetCapture(h);
        if (IsWindow(d->bud) && (GetWindowLongA(h, GWL_STYLE) & UDS_ARROWKEYS))
            SetFocus(d->bud);
        InvalidateRect(h, 0, FALSE);
        UpdateWindow(h);
        ud_step(h, d, d->down == 2, d->a[0].nInc);
        SetTimer(h, 1, 400, 0);
        return 0;
    case WM_TIMER:
        if (d->down) {
            if (!d->cnt++)
                SetTimer(h, 1, 60, 0);
            for (i = d->na - 1; i > 0 && d->cnt < (int)d->a[i].nSec * 16; i--)
                ;
            ud_step(h, d, d->down == 2, d->a[i].nInc);
        }
        return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED:
        if (!d->down)
            return 0;
        d->down = 0;
        KillTimer(h, 1);
        if (m == WM_LBUTTONUP) {
            ReleaseCapture();
            SendMessageA(GetParent(h), GetWindowLongA(h, GWL_STYLE) & UDS_HORZ ? WM_HSCROLL : WM_VSCROLL,
                         MAKELONG(SB_ENDSCROLL, d->pos), (LPARAM)h);
        }
        InvalidateRect(h, 0, FALSE);
        return 0;

    case UDM_SETRANGE:
        d->hi = (short)LOWORD(l);
        d->lo = (short)HIWORD(l);
        return 0;
    case UDM_GETRANGE:
        return MAKELONG(d->hi, d->lo);
    case UDM_SETRANGE32:
        d->lo = w;
        d->hi = l;
        return 0;
    case UDM_GETRANGE32:
        if (w) *(int *)w = d->lo;
        if (l) *(int *)l = d->hi;
        return 0;
    case UDM_SETPOS: case UDM_SETPOS32:
        o = d->pos;
        d->pos = ud_clip(d, m == UDM_SETPOS ? (short)LOWORD(l) : l, 0);
        ud_text(h, d);
        return o;
    case UDM_GETPOS:
        ud_read(h, d);
        return MAKELONG(d->pos, d->pos != ud_clip(d, d->pos, 0));
    case UDM_GETPOS32:
        ud_read(h, d);
        if (l) *(BOOL *)l = FALSE;
        return d->pos;
    case UDM_SETBUDDY:
        return (LRESULT)ud_buddy(h, d, (HWND)w);
    case UDM_GETBUDDY:
        return (LRESULT)d->bud;
    case UDM_SETACCEL:
        d->na = w > 8 ? 8 : w ? w : 1;
        cc_copy(d->a, (void *)l, d->na * sizeof(UDACCEL));
        return TRUE;
    case UDM_GETACCEL:
        cc_copy((void *)l, d->a, ((int)w < d->na ? w : d->na) * sizeof(UDACCEL));
        return d->na;
    case UDM_SETBASE:
        o = d->base;
        if (w != 10 && w != 16)
            return 0;
        d->base = w;
        ud_text(h, d);
        return o;
    case UDM_GETBASE:
        return d->base;
    }
    return DefWindowProcA(h, m, w, l);
}
CC_(16) CC HWND WINAPI CreateUpDownControl(DWORD st, int x, int y, int cx, int cy, HWND p, int id,
                                           HINSTANCE inst, HWND bud, int hi, int lo, int pos)
{
    HWND h = CreateWindowExA(0, UPDOWN_CLASSA, 0, st, x, y, cx, cy, p, (HMENU)id, inst, 0);
    if (h) {
        SendMessageA(h, UDM_SETBUDDY, (WPARAM)bud, 0);
        SendMessageA(h, UDM_SETRANGE32, lo, hi);
        SendMessageA(h, UDM_SETPOS32, 0, pos);
    }
    return h;
}

/* ---- "msctls_progress32" ------------------------------------------------------------------------ */
struct pb { int lo, hi, pos, step; COLORREF bar, bk; HFONT f; };
#define PB_GAP 2
/* Kaestchen bis zur Stelle; -> Pixel */
static int pb_x(HWND h, struct pb *d, RECT *r, int *led)
{
    GetClientRect(h, r);
    InflateRect(r, -1, -1);
    *led = GetWindowLongA(h, GWL_STYLE) & PBS_SMOOTH ? 0 : (r->bottom - r->top) * 2 / 3;
    return d->hi == d->lo ? 0 : MulDiv(d->pos - d->lo, r->right - r->left, d->hi - d->lo);
}
static void pb_set(HWND h, struct pb *d, int v)
{
    RECT r;
    int led, a = pb_x(h, d, &r, &led), b;
    if (v < d->lo) v = d->lo;
    if (v > d->hi) v = d->hi;
    d->pos = v;
    b = pb_x(h, d, &r, &led);
    if (a != b) {
        InvalidateRect(h, 0, b < a);
        UpdateWindow(h);
    }
}
LRESULT CALLBACK ProgProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct pb *d = DATA(h);
    int o, led, x;
    RECT r;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        SetWindowLongA(h, GWL_STYLE, GetWindowLongA(h, GWL_STYLE) & ~WS_BORDER);
        d->hi = 100;
        d->step = 10;
        d->bar = d->bk = CLR_DEFAULT;
        break;
    case WM_NCDESTROY:
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_ERASEBKGND:
        if (d->bk != CLR_DEFAULT) {
            HBRUSH b = CreateSolidBrush(d->bk);
            GetClientRect(h, &r);
            FillRect((HDC)w, &r, b);
            DeleteObject(b);
            return 1;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT s;
        HDC dc = w ? (HDC)w : BeginPaint(h, &s);
        HBRUSH b = CreateSolidBrush(d->bar == CLR_DEFAULT ? GetSysColor(COLOR_HIGHLIGHT) : d->bar);
        x = pb_x(h, d, &r, &led);
        if (GetWindowLongA(h, GWL_STYLE) & PBS_VERTICAL) {
            r.top = r.bottom - (d->hi == d->lo ? 0 : MulDiv(d->pos - d->lo, r.bottom - r.top, d->hi - d->lo));
            FillRect(dc, &r, b);
        } else if (!led) {
            r.right = r.left + x;
            FillRect(dc, &r, b);
        } else
            for (o = r.left, x += o; o < x; o += led + PB_GAP) {
                RECT q = r;
                q.left = o;
                q.right = o + led < r.right ? o + led : r.right;
                FillRect(dc, &q, b);
            }
        DeleteObject(b);
        GetClientRect(h, &r);
        DrawEdge(dc, &r, BDR_SUNKENOUTER, BF_RECT);
        if (!w)
            EndPaint(h, &s);
        return 0;
    }
    case WM_SETFONT: d->f = (HFONT)w; return 0;
    case WM_GETFONT: return (LRESULT)d->f;
    case PBM_SETRANGE: case PBM_SETRANGE32:
        o = MAKELONG(d->lo, d->hi);
        d->lo = m == PBM_SETRANGE ? LOWORD(l) : (int)w;
        d->hi = m == PBM_SETRANGE ? HIWORD(l) : (int)l;
        if (d->pos < d->lo) d->pos = d->lo;
        if (d->pos > d->hi) d->pos = d->hi;
        InvalidateRect(h, 0, TRUE);
        return o;
    case PBM_GETRANGE:
        if (l) {
            ((PBRANGE *)l)->iLow = d->lo;
            ((PBRANGE *)l)->iHigh = d->hi;
        }
        return w ? d->lo : d->hi;
    case PBM_GETPOS:
        return d->pos;
    case PBM_SETPOS:
        o = d->pos;
        pb_set(h, d, w);
        return o;
    case PBM_DELTAPOS:
        o = d->pos;
        pb_set(h, d, d->pos + (int)w);
        return o;
    case PBM_SETSTEP:
        o = d->step;
        d->step = w;
        return o;
    case PBM_STEPIT:                    /* ueber das Ende: von vorn       */
        o = d->pos;
        pb_set(h, d, d->pos + d->step > d->hi ? d->lo + d->pos + d->step - d->hi - 1 : d->pos + d->step);
        return o;
    case PBM_SETBARCOLOR:
        o = d->bar;
        d->bar = l;
        InvalidateRect(h, 0, TRUE);
        return o;
    case PBM_SETBKCOLOR:
        o = d->bk;
        d->bk = l;
        InvalidateRect(h, 0, TRUE);
        return o;
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---- "msctls_trackbar32" ------------------------------------------------------------------------ */
struct tr { int lo, hi, pos, line, page, s0, s1, freq, nt, len, down, off; int *t; };
#define PAGE(d) ((d)->page != -1 ? (d)->page : (d)->hi - (d)->lo < 5 ? 1 : ((d)->hi - (d)->lo) / 5)
#define TW 11                           /* Breite des Schiebers           */
static void tk_geo(HWND h, struct tr *d, RECT *c, RECT *t)      /* Bahn, Schieber */
{
    RECT r;
    LONG st = GetWindowLongA(h, GWL_STYLE);
    int a, b, len, p, z;
    GetClientRect(h, &r);
    if (st & TBS_VERT)
        SetRect(&r, r.top, r.left, r.bottom, r.right);
    len = d->len;
    z = r.top + (st & TBS_NOTICKS ? 2 : (st & TBS_TOP) || (st & TBS_BOTH) ? 8 : 2);
    a = r.left + 8 + TW / 2;
    b = r.right - 8 - TW / 2;
    p = a + (d->hi > d->lo && b > a ? MulDiv(d->pos - d->lo, b - a, d->hi - d->lo) : 0);
    SetRect(c, a - TW / 2, z + len / 2 - 2, b + TW / 2 + 1, z + len / 2 + 2);
    SetRect(t, p - TW / 2, z, p + TW / 2 + 1, z + len);
    if (st & TBS_VERT) {
        SetRect(c, c->top, c->left, c->bottom, c->right);
        SetRect(t, t->top, t->left, t->bottom, t->right);
    }
}
static int tk_at(HWND h, struct tr *d, int v)
{
    int o = d->pos, x;
    RECT c, t;
    d->pos = v;
    tk_geo(h, d, &c, &t);
    d->pos = o;
    x = GetWindowLongA(h, GWL_STYLE) & TBS_VERT ? t.top : t.left;
    return x + TW / 2;
}
static void tk_tick(HWND h, struct tr *d, HDC dc, int v, int n)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    RECT c, t;
    int x = tk_at(h, d, v);
    tk_geo(h, d, &c, &t);
    if (st & TBS_VERT) {
        if (!(st & TBS_TOP) || (st & TBS_BOTH))
            PatBlt(dc, t.right + 1, x, n, 1, BLACKNESS);
        if (st & (TBS_TOP | TBS_BOTH))
            PatBlt(dc, t.left - 1 - n, x, n, 1, BLACKNESS);
    } else {
        if (!(st & TBS_TOP) || (st & TBS_BOTH))
            PatBlt(dc, x, t.bottom + 1, 1, n, BLACKNESS);
        if (st & (TBS_TOP | TBS_BOTH))
            PatBlt(dc, x, t.top - 1 - n, 1, n, BLACKNESS);
    }
}
static void tk_paint(HWND h, struct tr *d, HDC dc)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    RECT c, t, r;
    HBRUSH b = (HBRUSH)SendMessageA(GetParent(h), WM_CTLCOLORSTATIC, (WPARAM)dc, (LPARAM)h);
    int i;
    GetClientRect(h, &r);
    /* ohne eigene Antwort des Programms (Weiss wie Windows 3.1) grau       */
    FillRect(dc, &r, b && b != GetSysColorBrush(COLOR_WINDOW) && b != GetStockObject(WHITE_BRUSH) ?
                     b : GetSysColorBrush(COLOR_BTNFACE));
    tk_geo(h, d, &c, &t);
    DrawEdge(dc, &c, EDGE_SUNKEN, BF_RECT);
    if ((st & TBS_ENABLESELRANGE) && d->s1 > d->s0) {
        int x = tk_at(h, d, d->s0), y = tk_at(h, d, d->s1);
        if (st & TBS_VERT)
            SetRect(&r, c.left + 1, x, c.right - 1, y);
        else
            SetRect(&r, x, c.top + 1, y, c.bottom - 1);
        FillRect(dc, &r, GetSysColorBrush(COLOR_HIGHLIGHT));
    }
    if (!(st & TBS_NOTICKS)) {
        tk_tick(h, d, dc, d->lo, 4);
        tk_tick(h, d, dc, d->hi, 4);
        if ((st & TBS_AUTOTICKS) && d->freq > 0)
            for (i = d->lo + d->freq; i < d->hi; i += d->freq)
                tk_tick(h, d, dc, i, 3);
        for (i = 0; i < d->nt; i++)
            tk_tick(h, d, dc, d->t[i], 3);
    }
    if (!(st & TBS_NOTHUMB)) {
        FillRect(dc, &t, GetSysColorBrush(COLOR_BTNFACE));
        DrawEdge(dc, &t, EDGE_RAISED, BF_RECT | BF_SOFT);
    }
    if (GetFocus() == h) {
        GetClientRect(h, &r);
        DrawFocusRect(dc, &r);
    }
}
static void tk_tell(HWND h, struct tr *d, int code, int v)
{
    SendMessageA(GetParent(h), GetWindowLongA(h, GWL_STYLE) & TBS_VERT ? WM_VSCROLL : WM_HSCROLL,
                 MAKELONG(code, code == TB_THUMBTRACK || code == TB_THUMBPOSITION ? v : 0), (LPARAM)h);
    (void)d;
}
static int tk_set(HWND h, struct tr *d, int v, int draw)
{
    if (v > d->hi) v = d->hi;
    if (v < d->lo) v = d->lo;
    if (v == d->pos)
        return 0;
    d->pos = v;
    if (draw)
        InvalidateRect(h, 0, FALSE);
    return 1;
}
LRESULT CALLBACK TrackProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct tr *d = DATA(h);
    RECT c, t;
    POINT p;
    int i, k, v;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->hi = 100;
        d->line = 1;
        d->page = -1;              /* ein Fuenftel des Bereichs      */
        d->freq = 1;
        d->len = 21;
        break;
    case WM_NCDESTROY:
        cc_free(d->t);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT s;
        tk_paint(h, d, w ? (HDC)w : BeginPaint(h, &s));
        if (!w)
            EndPaint(h, &s);
        return 0;
    }
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE:
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        SetFocus(h);
        p.x = (short)LOWORD(l);
        p.y = (short)HIWORD(l);
        tk_geo(h, d, &c, &t);
        k = GetWindowLongA(h, GWL_STYLE) & TBS_VERT;
        SetCapture(h);
        if (PtInRect(&t, p)) {
            d->down = 1;
            d->off = k ? p.y - t.top : p.x - t.left;
        } else {
            d->down = 2;
            i = k ? p.y < t.top : p.x < t.left;
            tk_set(h, d, d->pos + (i ? -PAGE(d) : PAGE(d)), 1);
            tk_tell(h, d, i ? TB_PAGEUP : TB_PAGEDOWN, 0);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (d->down != 1)
            return 0;
        tk_geo(h, d, &c, &t);
        if (GetWindowLongA(h, GWL_STYLE) & TBS_VERT)
            k = (short)HIWORD(l) - d->off - c.top, i = c.bottom - c.top - TW;
        else
            k = (short)LOWORD(l) - d->off - c.left, i = c.right - c.left - TW;
        if (k < 0) k = 0;
        if (tk_set(h, d, i > 0 ? d->lo + MulDiv(k, d->hi - d->lo, i) : d->lo, 1)) {
            UpdateWindow(h);
            tk_tell(h, d, TB_THUMBTRACK, d->pos);
        }
        return 0;
    case WM_LBUTTONUP:
        if (!d->down)
            return 0;
        k = d->down;
        d->down = 0;
        ReleaseCapture();
        if (k == 1)
            tk_tell(h, d, TB_THUMBPOSITION, d->pos);
        tk_tell(h, d, TB_ENDTRACK, 0);
        return 0;
    case WM_CAPTURECHANGED:
        d->down = 0;
        return 0;
    case WM_KEYDOWN:
        switch (w) {
        case VK_LEFT: case VK_UP:    v = d->pos - d->line; k = TB_LINEUP; break;
        case VK_RIGHT: case VK_DOWN: v = d->pos + d->line; k = TB_LINEDOWN; break;
        case VK_PRIOR: v = d->pos - PAGE(d); k = TB_PAGEUP; break;
        case VK_NEXT:  v = d->pos + PAGE(d); k = TB_PAGEDOWN; break;
        case VK_HOME:  v = d->lo; k = TB_TOP; break;
        case VK_END:   v = d->hi; k = TB_BOTTOM; break;
        default: return 0;
        }
        if (tk_set(h, d, v, 1))
            tk_tell(h, d, k, 0);
        return 0;
    case WM_KEYUP:
        if (w >= VK_PRIOR && w <= VK_DOWN)
            tk_tell(h, d, TB_ENDTRACK, 0);
        return 0;

    case TBM_GETPOS:      return d->pos;
    case TBM_GETRANGEMIN: return d->lo;
    case TBM_GETRANGEMAX: return d->hi;
    case TBM_SETPOS:
        tk_set(h, d, l, w);
        return 0;
    case TBM_SETRANGE:
        d->lo = (short)LOWORD(l);
        d->hi = (short)HIWORD(l);
        tk_set(h, d, d->pos, 0);
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_SETRANGEMIN: case TBM_SETRANGEMAX:
        if (m == TBM_SETRANGEMIN) d->lo = l; else d->hi = l;
        tk_set(h, d, d->pos, 0);
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_SETTIC: {
        int *q;
        if (l < d->lo || l > d->hi || (q = cc_grow(d->t, (d->nt + 1) * sizeof(int))) == 0)
            return FALSE;
        d->t = q;
        q[d->nt++] = l;
        InvalidateRect(h, 0, FALSE);
        return TRUE;
    }
    case TBM_GETTIC:
        return (int)w < d->nt ? d->t[w] : -1;
    case TBM_CLEARTICS:
        d->nt = 0;
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_GETPTICS:
        return (LRESULT)d->t;
    case TBM_GETTICPOS:
        return (int)w < d->nt ? tk_at(h, d, d->t[w]) : -1;
    case TBM_GETNUMTICS:
        if (GetWindowLongA(h, GWL_STYLE) & TBS_NOTICKS)
            return 0;
        i = d->nt + 2;
        if ((GetWindowLongA(h, GWL_STYLE) & TBS_AUTOTICKS) && d->freq > 0 && d->hi > d->lo)
            i += (d->hi - d->lo - 1) / d->freq;
        return i;
    case TBM_SETTICFREQ:
        d->freq = w;
        InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_SETSEL:
        d->s0 = (short)LOWORD(l);
        d->s1 = (short)HIWORD(l);
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_SETSELSTART: case TBM_SETSELEND:
        if (m == TBM_SETSELSTART) d->s0 = l; else d->s1 = l;
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_GETSELSTART: return d->s0;
    case TBM_GETSELEND:   return d->s1;
    case TBM_CLEARSEL:
        d->s0 = d->s1 = 0;
        if (w)
            InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_SETPAGESIZE: i = PAGE(d); d->page = l; return i;
    case TBM_GETPAGESIZE: return PAGE(d);
    case TBM_SETLINESIZE: i = d->line; d->line = l; return i;
    case TBM_GETLINESIZE: return d->line;
    case TBM_GETTHUMBRECT: tk_geo(h, d, &c, (RECT *)l); return 0;
    case TBM_GETCHANNELRECT: tk_geo(h, d, (RECT *)l, &t); return 0;
    case TBM_SETTHUMBLENGTH:
        if (GetWindowLongA(h, GWL_STYLE) & TBS_FIXEDLENGTH)
            d->len = w;
        InvalidateRect(h, 0, FALSE);
        return 0;
    case TBM_GETTHUMBLENGTH: return d->len;
    }
    return DefWindowProcA(h, m, w, l);
}
