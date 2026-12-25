/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Statuszeile "msctls_statusbar32" (win32/cctl/cc.h) */
#include "cc.h"

#define BORDER 2                        /* oben; zwischen den Feldern     */
struct part { int x; UINT st; DWORD data; char *t; };   /* data: Owner-Draw */
struct sb {
    int n, simple, minh;
    HFONT font;
    struct part p[256], s;              /* s: Feld 255, einfache Anzeige  */
};

static int sb_height(HWND h, struct sb *d)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    TEXTMETRICA m;
    int y;
    GetTextMetricsA(dc, &m);
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    y = m.tmHeight + 4;
    return (y > d->minh ? y : d->minh) + BORDER + 1;
}
static int sb_rect(HWND h, struct sb *d, int i, RECT *r)
{
    GetClientRect(h, r);
    r->top += BORDER;
    if (d->simple || i == 255)
        return 1;
    if (i < 0 || i >= d->n)
        return 0;
    if (i)
        r->left = d->p[i - 1].x + BORDER;
    if (d->p[i].x >= 0 && d->p[i].x < r->right)
        r->right = d->p[i].x;
    return r->right > r->left;
}
/* Text mit Tabulatoren: links, Mitte, rechts */
static void sb_text(HDC dc, const RECT *q, const char *t)
{
    static const UINT how[3] = { DT_LEFT, DT_CENTER, DT_RIGHT };
    RECT r = *q;
    int i, n;
    InflateRect(&r, -3, -1);
    for (i = 0; t && i < 3; i++) {
        for (n = 0; t[n] && t[n] != '\t'; n++)
            ;
        if (n)
            DrawTextA(dc, t, n, &r, how[i] | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        t = t[n] ? t + n + 1 : 0;
    }
}
CC_(5) CC void WINAPI DrawStatusTextA(HDC dc, LPCRECT r, LPCSTR t, UINT st)
{
    COLORREF c = SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    int b = SetBkMode(dc, TRANSPARENT);
    if (!(st & SBT_NOBORDERS))
        DrawEdge(dc, (RECT *)r, st & SBT_POPOUT ? BDR_RAISEDINNER : BDR_SUNKENOUTER, BF_RECT);
    sb_text(dc, r, t);
    SetTextColor(dc, c);
    SetBkMode(dc, b);
}
static void sb_part(HWND h, struct sb *d, HDC dc, int i)
{
    struct part *p = d->simple ? &d->s : &d->p[i];
    RECT r;
    if (!sb_rect(h, d, i, &r))
        return;
    if (p->st & SBT_OWNERDRAW) {
        DRAWITEMSTRUCT s;
        cc_zero(&s, sizeof(s));
        if (!(p->st & SBT_NOBORDERS))
            DrawEdge(dc, &r, p->st & SBT_POPOUT ? BDR_RAISEDINNER : BDR_SUNKENOUTER, BF_RECT);
        InflateRect(&r, -1, -1);
        s.CtlID = GetWindowLongA(h, GWL_ID);
        s.itemID = i;
        s.hwndItem = h;
        s.hDC = dc;
        s.rcItem = r;
        s.itemData = p->data;
        SendMessageA(GetParent(h), WM_DRAWITEM, s.CtlID, (LPARAM)&s);
    } else
        DrawStatusTextA(dc, &r, p->t, p->st);
}
static int sb_grip(HWND h)
{
    return (GetWindowLongA(h, GWL_STYLE) & SBARS_SIZEGRIP) && !IsZoomed(GetParent(h));
}
static void sb_paint(HWND h, struct sb *d, HDC dc)
{
    HGDIOBJ o = SelectObject(dc, d->font);
    RECT r;
    int i;
    for (i = 0; i < (d->simple ? 1 : d->n); i++)
        sb_part(h, d, dc, i);
    if (sb_grip(h)) {
        GetClientRect(h, &r);
        r.left = r.right - 13;
        r.top = r.bottom - 13;
        DrawFrameControl(dc, &r, DFC_SCROLL, DFCS_SCROLLSIZEGRIP);
    }
    SelectObject(dc, o);
}
static void sb_redraw(HWND h, struct sb *d, int i)
{
    RECT r;
    if (sb_rect(h, d, i, &r))
        InvalidateRect(h, &r, TRUE);
}
static void sb_set(struct part *p, UINT st, LPARAM l)
{
    cc_free(p->t);
    p->t = 0;
    p->st = st;
    p->data = l;
    if (!(st & SBT_OWNERDRAW) && l)
        p->t = cc_dup((char *)l);
}

LRESULT CALLBACK StatusProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct sb *d = DATA(h);
    struct part *p;
    RECT *r = (RECT *)l;
    int i, *q = (int *)l;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        if (!(GetWindowLongA(h, GWL_STYLE) & 3))        /* Vorgabe: unten */
            SetWindowLongA(h, GWL_STYLE, GetWindowLongA(h, GWL_STYLE) | CCS_BOTTOM);
        d->n = 1;
        d->p[0].x = -1;
        d->font = cc_font();
        break;
    case WM_CREATE:
        sb_set(&d->p[0], 0, (LPARAM)((CREATESTRUCTA *)l)->lpszName);
        cc_align(h, sb_height(h, d));
        return 0;
    case WM_NCDESTROY:
        for (i = 0; i < 256; i++)
            cc_free(d->p[i].t);
        cc_free(d->s.t);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_SIZE:
        cc_align(h, sb_height(h, d));
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT s;
        if (w) {
            sb_paint(h, d, (HDC)w);
            return 0;
        }
        sb_paint(h, d, BeginPaint(h, &s));
        EndPaint(h, &s);
        return 0;
    }
    case WM_NCHITTEST: {
        RECT c;
        LRESULT t = DefWindowProcA(h, m, w, l);
        if (t == HTCLIENT && sb_grip(h)) {
            GetWindowRect(h, &c);
            if ((short)LOWORD(l) >= c.right - 13 && (short)HIWORD(l) >= c.bottom - 13)
                return HTBOTTOMRIGHT;
        }
        return t;
    }
    case WM_NCLBUTTONDOWN:              /* Groesse des Elternfensters     */
        if (w == HTBOTTOMRIGHT && sb_grip(h)) {
            PostMessageA(GetParent(h), m, w, l);
            return 0;
        }
        break;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        cc_notify(GetParent(h), h, m == WM_LBUTTONUP ? NM_CLICK : m == WM_RBUTTONUP ? NM_RCLICK :
                                   m == WM_LBUTTONDBLCLK ? NM_DBLCLK : NM_RDBLCLK, 0);
        return 0;
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        cc_align(h, sb_height(h, d));
        if (LOWORD(l))
            InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;
    case WM_SETTEXT:
        w = 0;
    case SB_SETTEXTA:
        i = m == WM_SETTEXT ? 0 : w & 0xFF;
        if (i != 255 && i >= d->n)
            return FALSE;
        p = i == 255 ? &d->s : &d->p[i];
        if (!(w & SBT_OWNERDRAW) && p->t && l && p->st == (w & 0xFF00) && !lstrcmpA(p->t, (char *)l))
            return TRUE;
        sb_set(p, w & 0xFF00, l);
        if (!d->simple == (i != 255))
            sb_redraw(h, d, i);
        return TRUE;
    case WM_GETTEXT: case WM_GETTEXTLENGTH:
        p = d->simple ? &d->s : &d->p[0];
        i = p->t ? lstrlenA(p->t) : 0;
        if (m == WM_GETTEXTLENGTH || !w)
            return i;
        lstrcpynA((char *)l, p->t ? p->t : "", w);
        return i < (int)w ? i : w - 1;
    case SB_GETTEXTA: case SB_GETTEXTLENGTHA:
        i = w & 0xFF;
        if (i != 255 && i >= d->n)
            return 0;
        p = i == 255 ? &d->s : &d->p[i];
        if (p->st & SBT_OWNERDRAW)
            return p->data;
        if (m == SB_GETTEXTA)
            lstrcpyA((char *)l, p->t ? p->t : "");
        return MAKELONG(p->t ? lstrlenA(p->t) : 0, p->st);
    case SB_SETPARTS:
        if (!w || w > 255)
            return FALSE;
        for (i = w; i < d->n; i++)
            sb_set(&d->p[i], 0, 0);
        d->n = w;
        for (i = 0; i < d->n; i++)
            d->p[i].x = q[i];
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case SB_GETPARTS:
        for (i = 0; q && i < (int)w && i < d->n; i++)
            q[i] = d->p[i].x;
        return d->n;
    case SB_GETBORDERS:
        q[0] = 0;
        q[1] = BORDER;
        q[2] = BORDER;
        return TRUE;
    case SB_SETMINHEIGHT:
        d->minh = w;
        return 0;
    case SB_SIMPLE:
        if (!d->simple != !w) {
            d->simple = w != 0;
            cc_notify(GetParent(h), h, SBN_SIMPLEMODECHANGE, 0);
            InvalidateRect(h, 0, TRUE);
        }
        return TRUE;
    case SB_ISSIMPLE:
        return d->simple;
    case SB_GETRECT: {
        int o = d->simple;
        d->simple = 0;
        i = w != 255 && sb_rect(h, d, w, r);
        d->simple = o;
        return i;
    }
    }
    return DefWindowProcA(h, m, w, l);
}
CC_(6) CC HWND WINAPI CreateStatusWindowA(LONG st, LPCSTR t, HWND p, UINT id)
{
    return CreateWindowExA(0, STATUSCLASSNAMEA, t, st, 0, 0, 0, 0, p, (HMENU)id, cc_inst, 0);
}
