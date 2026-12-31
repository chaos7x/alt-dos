/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Registerkarten "SysTabControl32" (win32/cctl/cc.h): Reiter
   oder Knoepfe, ein- und mehrzeilig, feste Breite, Bilder. Nicht: Reiter
   unten oder senkrecht (TCS_BOTTOM, TCS_VERTICAL) */
#include "cc.h"

struct ti { char *t; int img; LPARAM lp; UINT st; RECT r; int row; };
struct tb {
    int n, cap, sel, foc, rows, th, minw;
    int fw, fh, px, py, scr;            /* TCM_SETITEMSIZE, Rand; erster sichtbarer */
    int wide, down, fixh;
    struct ti *i;
    HFONT font;
    HIMAGELIST il;
    HWND tip, ud;
};
#define ST(h) GetWindowLongA(h, GWL_STYLE)
#define OFF 2                           /* so viel ragt der gewaehlte vor */

static int tb_text(HDC dc, struct tb *d, struct ti *p, int *hh)
{
    TEXTMETRICA m;
    int w, x = 0, y = 0;
    GetTextMetricsA(dc, &m);
    w = p && p->t ? cc_width(dc, p->t) : 0;
    if (d->il)
        ImageList_GetIconSize(d->il, &x, &y);
    if (p && p->img >= 0 && x)
        w += x + d->px;
    *hh = (m.tmHeight > y ? m.tmHeight : y) + 2 * d->py + 1;
    return w + 2 * d->px;
}
static void tb_layout(HWND h, struct tb *d)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    LONG st = ST(h);
    int but = (st & TCS_BUTTONS) != 0, gap = but ? 8 : 0, x0 = but ? 0 : OFF;
    int i, k, x, y, w, hh = 0, row = 0;
    RECT c;
    GetClientRect(h, &c);
    tb_text(dc, d, 0, &hh);
    if (d->fh && d->fixh)
        hh = d->fh;
    d->th = hh;
    x = x0;
    for (i = 0; i < d->n; i++) {
        struct ti *p = &d->i[i];
        w = tb_text(dc, d, p, &k);
        if (st & TCS_FIXEDWIDTH)
            w = d->fw;
        else if (w < d->minw)
            w = d->minw;
        if ((st & TCS_MULTILINE) && x > x0 && x + w > c.right - x0) {
            row++;
            x = x0;
        }
        SetRect(&p->r, x, 0, x + w, hh);
        p->row = row;
        x += w + gap;
    }
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    d->wide = x - gap;
    d->rows = d->n ? row + 1 : 0;
    if (row) {                          /* gleich viele je Zeile, wenn es passt */
        int per = (d->n + row) / (row + 1), max = 0;
        for (i = 0; i < d->n; i += per) {
            for (w = 0, k = i; k < d->n && k < i + per; k++)
                w += d->i[k].r.right - d->i[k].r.left + (k > i ? gap : 0);
            if (w > max)
                max = w;
        }
        if (max <= c.right - 2 * x0)
            for (i = 0, x = x0; i < d->n; i++) {
                if (i % per == 0)
                    x = x0;
                w = d->i[i].r.right - d->i[i].r.left;
                SetRect(&d->i[i].r, x, 0, x + w, hh);
                d->i[i].row = i / per;
                x += w + gap;
            }
    }
    /* mehrere Zeilen: gleichmaessig bis zum Rand */
    if (row && !(st & TCS_RAGGEDRIGHT))
        for (k = 0; k <= row; k++) {
            int a = -1, z = 0, add, rest;
            for (i = 0; i < d->n; i++)
                if (d->i[i].row == k)
                    a = a < 0 ? i : a, z = i;
            if ((rest = c.right - x0 - d->i[z].r.right) <= 0)
                continue;
            add = rest / (z - a + 1);
            for (i = a; i <= z; i++) {
                OffsetRect(&d->i[i].r, (i - a) * add, 0);
                d->i[i].r.right += i == z ? rest - (z - a) * add : add;
            }
        }
    /* Zeile des gewaehlten Reiters nach unten */
    k = !but && d->sel >= 0 && d->sel < d->n ? d->i[d->sel].row : row;
    for (i = 0; i < d->n; i++) {
        y = (d->i[i].row + row - k) % (row + 1);
        y = x0 + y * (but ? hh + 3 : hh - 0);
        OffsetRect(&d->i[i].r, 0, y);
    }
    /* eine Zeile, zu breit: Drehfeld */
    if (!(st & TCS_MULTILINE) && d->wide > c.right && d->n > 1) {
        if (!d->ud)
            d->ud = CreateWindowExA(0, UPDOWN_CLASSA, "", WS_CHILD | UDS_HORZ, 0, 0, 0, 0, h, (HMENU)1, cc_inst, 0);
        SetWindowPos(d->ud, HWND_TOP, c.right - 2 * 16, OFF, 2 * 16, hh - 2, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        SendMessageA(d->ud, UDM_SETRANGE, 0, MAKELONG(d->n - 1, 0));
        if (d->scr >= d->n)
            d->scr = d->n - 1;
    } else {
        if (d->ud)
            ShowWindow(d->ud, SW_HIDE);
        d->scr = 0;
    }
    if (d->scr) {
        k = d->i[d->scr].r.left - x0;
        for (i = 0; i < d->n; i++)
            OffsetRect(&d->i[i].r, -k, 0);
    }
    if (d->tip)
        for (i = 0; i < d->n; i++) {
            TOOLINFOA t;
            cc_zero(&t, sizeof(t));
            t.cbSize = 40;
            t.hwnd = h;
            t.uId = i;
            t.rect = d->i[i].r;
            SendMessageA(d->tip, TTM_NEWTOOLRECTA, 0, (LPARAM)&t);
        }
}
/* Oberkante der Seite */
static int tb_top(HWND h, struct tb *d)
{
    if (ST(h) & TCS_BUTTONS)
        return d->rows * (d->th + 3);
    return OFF + d->rows * d->th;
}
static void line(HDC dc, int col, int x, int y, int w, int h)
{
    RECT r;
    SetRect(&r, x, y, x + w, y + h);
    FillRect(dc, &r, GetSysColorBrush(col));
}
static void tb_item(HWND h, struct tb *d, HDC dc, int i)
{
    struct ti *p = &d->i[i];
    RECT r = p->r, q;
    LONG st = ST(h);
    int sel = i == d->sel, x, y, w, bk = SetBkMode(dc, TRANSPARENT);
    if (r.right <= 0 || i < d->scr)
        return;
    if (st & TCS_BUTTONS) {
        FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
        q = r;
        DrawEdge(dc, &q, sel ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        if (sel)
            OffsetRect(&r, 1, 1);
    } else {
        if (sel)
            InflateRect(&r, OFF, 0), r.top -= OFF;
        q = r;
        q.bottom += sel;
        FillRect(dc, &q, GetSysColorBrush(COLOR_BTNFACE));
        line(dc, COLOR_BTNHIGHLIGHT, r.left, r.top + 2, 1, r.bottom - r.top - 2 + sel);
        line(dc, COLOR_BTNHIGHLIGHT, r.left + 1, r.top + 1, 1, 1);
        line(dc, COLOR_BTNHIGHLIGHT, r.left + 2, r.top, r.right - r.left - 4, 1);
        line(dc, COLOR_BTNSHADOW, r.right - 2, r.top + 2, 1, r.bottom - r.top - 2);
        line(dc, COLOR_WINDOWFRAME, r.right - 1, r.top + 2, 1, r.bottom - r.top - 2);
        line(dc, COLOR_WINDOWFRAME, r.right - 2, r.top + 1, 1, 1);
    }
    if (st & TCS_OWNERDRAWFIXED) {
        DRAWITEMSTRUCT s;
        cc_zero(&s, sizeof(s));
        s.CtlType = ODT_TAB;
        s.CtlID = GetWindowLongA(h, GWL_ID);
        s.itemID = i;
        s.itemAction = ODA_DRAWENTIRE;
        s.itemState = sel ? ODS_SELECTED : 0;
        s.hwndItem = h;
        s.hDC = dc;
        s.rcItem = r;
        InflateRect(&s.rcItem, -2, -2);
        s.itemData = p->lp;
        SendMessageA(GetParent(h), WM_DRAWITEM, s.CtlID, (LPARAM)&s);
        SetBkMode(dc, bk);
        return;
    }
    w = p->t ? cc_width(dc, p->t) : 0;
    x = y = 0;
    if (d->il && p->img >= 0 && ImageList_GetIconSize(d->il, &x, &y))
        w += x + d->px;
    q = r;
    if ((st & TCS_FIXEDWIDTH) && (st & (TCS_FORCEICONLEFT | TCS_FORCELABELLEFT))) {
        q.left += d->px;
        if (x) {
            ImageList_Draw(d->il, p->img, dc, q.left, r.top + (r.bottom - r.top - y) / 2, ILD_TRANSPARENT);
            q.left += x + d->px;
        }
    } else {
        q.left += (r.right - r.left - w) / 2;
        if (q.left < r.left + 2)
            q.left = r.left + 2;
        if (x) {
            ImageList_Draw(d->il, p->img, dc, q.left, r.top + (r.bottom - r.top - y) / 2, ILD_TRANSPARENT);
            q.left += x + d->px;
        }
    }
    q.right -= 2;
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    if (p->t)
        DrawTextA(dc, p->t, -1, &q, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    SetBkMode(dc, bk);
    if (GetFocus() == h && i == d->foc) {
        q = r;
        InflateRect(&q, -3, -3);
        SetTextColor(dc, 0);
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &q);
    }
}
static void tb_paint(HWND h, struct tb *d, HDC dc)
{
    HGDIOBJ o = SelectObject(dc, d->font);
    RECT r;
    int i;
    if (!(ST(h) & TCS_BUTTONS)) {
        GetClientRect(h, &r);
        r.top = tb_top(h, d);
        if (r.top < r.bottom)
            DrawEdge(dc, &r, EDGE_RAISED, BF_RECT);
    }
    for (i = 0; i < d->n; i++)
        if (i != d->sel)
            tb_item(h, d, dc, i);
    if (d->sel >= 0 && d->sel < d->n)
        tb_item(h, d, dc, d->sel);
    SelectObject(dc, o);
}
static void tb_redraw(HWND h, struct tb *d)
{
    RECT r;
    int u = tb_top(h, d) + 3;
    tb_layout(h, d);
    GetClientRect(h, &r);
    if (tb_top(h, d) + 3 == u)          /* Seite bleibt, wie sie ist      */
        r.bottom = u;
    InvalidateRect(h, &r, TRUE);
}
static int tb_hit(struct tb *d, POINT p, UINT *fl)
{
    int i;
    *fl = TCHT_NOWHERE;
    for (i = d->scr; i < d->n; i++)
        if (PtInRect(&d->i[i].r, p)) {
            int x = 0, y;
            *fl = d->il ? TCHT_ONITEMLABEL : TCHT_ONITEM;
            if (d->il && d->i[i].img >= 0 && ImageList_GetIconSize(d->il, &x, &y) && p.x < d->i[i].r.left + d->px + x)
                *fl = TCHT_ONITEMICON;
            return i;
        }
    return -1;
}
static void tb_show(HWND h, struct tb *d)       /* gewaehlten sichtbar machen */
{
    RECT c;
    if (!d->ud || !(GetWindowLongA(d->ud, GWL_STYLE) & WS_VISIBLE) || d->sel < 0)
        return;
    if (d->sel < d->scr)
        d->scr = d->sel;
    else {
        GetClientRect(h, &c);
        while (d->scr < d->sel && d->i[d->sel].r.right - d->i[d->scr].r.left > c.right - 34)
            d->scr++;
    }
    SendMessageA(d->ud, UDM_SETPOS, 0, d->scr);
}
static void tb_select(HWND h, struct tb *d, int i)      /* durch den Benutzer */
{
    if (i < 0 || i >= d->n || i == d->sel || cc_notify(GetParent(h), h, TCN_SELCHANGING, 0))
        return;
    d->sel = d->foc = i;
    tb_show(h, d);
    tb_redraw(h, d);
    cc_notify(GetParent(h), h, TCN_SELCHANGE, 0);
}
static BOOL tb_put(struct ti *p, const TCITEMA *q)
{
    if (q->mask & TCIF_TEXT)
        cc_set(&p->t, q->pszText == CC_CALLBACK ? "" : q->pszText);
    if (q->mask & TCIF_IMAGE)
        p->img = q->iImage;
    if (q->mask & TCIF_PARAM)
        p->lp = q->lParam;
    if (q->mask & TCIF_STATE)
        p->st = (p->st & ~q->dwStateMask) | (q->dwState & q->dwStateMask);
    return TRUE;
}
static void tb_tip(HWND h, struct tb *d, int add)
{
    TOOLINFOA t;
    if (!d->tip)
        return;
    cc_zero(&t, sizeof(t));
    t.cbSize = 40;
    t.hwnd = h;
    t.uId = add ? d->n - 1 : d->n;
    t.lpszText = LPSTR_TEXTCALLBACKA;
    SendMessageA(d->tip, add ? TTM_ADDTOOLA : TTM_DELTOOLA, 0, (LPARAM)&t);
}
LRESULT CALLBACK TabProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct tb *d = DATA(h);
    int i, k;
    UINT f;
    POINT p;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    if (d && d->tip && m >= WM_MOUSEFIRST && m <= WM_MOUSELAST)
        cc_relay(d->tip, h, m, w, l);
    p.x = (short)LOWORD(l);
    p.y = (short)HIWORD(l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->font = cc_font();
        d->sel = d->foc = -1;
        d->px = 6;
        d->py = 3;
        d->fw = 96;
        d->minw = 42;
        SetWindowLongA(h, GWL_STYLE, ST(h) | WS_CLIPSIBLINGS);
        break;
    case WM_CREATE:
        if (ST(h) & TCS_TOOLTIPS)
            d->tip = CreateWindowExA(0, TOOLTIPS_CLASSA, 0, WS_POPUP, 0, 0, 0, 0, h, 0, cc_inst, 0);
        tb_layout(h, d);
        return 0;
    case WM_NCDESTROY:
        for (i = 0; i < d->n; i++)
            cc_unset(d->i[i].t);
        cc_free(d->i);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_DESTROY:
        if (d->tip)
            DestroyWindow(d->tip);
        d->tip = 0;
        break;
    case WM_SIZE:
        tb_layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_STYLECHANGED:
        tb_layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT s;
        if (w) {
            tb_paint(h, d, (HDC)w);
            return 0;
        }
        tb_paint(h, d, BeginPaint(h, &s));
        EndPaint(h, &s);
        return 0;
    }
    case WM_NCHITTEST: {                /* Seite: Fenster dahinter        */
        POINT q = p;
        ScreenToClient(h, &q);
        return tb_hit(d, q, &f) >= 0 || (ST(h) & TCS_BUTTONS) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        tb_layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        if (d->foc < 0)
            d->foc = d->sel;
        if (d->foc >= 0 && d->foc < d->n)
            InvalidateRect(h, &d->i[d->foc].r, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        i = tb_hit(d, p, &f);
        if (i < 0)
            return 0;
        k = d->sel;
        tb_select(h, d, i);
        if (d->sel != i)
            return 0;
        /* Fokus nur beim zweiten Klick oder auf Wunsch */
        if (!(ST(h) & TCS_FOCUSNEVER) && (k == i || (ST(h) & TCS_FOCUSONBUTTONDOWN)))
            SetFocus(h);
        return 0;
    case WM_LBUTTONUP:
        cc_notify(GetParent(h), h, NM_CLICK, 0);
        return 0;
    case WM_RBUTTONUP:
        cc_notify(GetParent(h), h, NM_RCLICK, 0);
        return 0;
    case WM_KEYDOWN: {
        NMTCKEYDOWN n;
        n.wVKey = w;
        n.flags = l;
        cc_notify(GetParent(h), h, TCN_KEYDOWN, &n.hdr);
        i = d->sel;
        if (w == VK_LEFT)       i--;
        else if (w == VK_RIGHT) i++;
        else if (w == VK_HOME)  i = 0;
        else if (w == VK_END)   i = d->n - 1;
        else break;
        tb_select(h, d, i);
        return 0;
    }
    case WM_HSCROLL:                    /* vom Drehfeld                   */
        if ((HWND)l == d->ud && LOWORD(w) != SB_ENDSCROLL) {
            d->scr = HIWORD(w) < d->n ? HIWORD(w) : 0;
            tb_redraw(h, d);
        }
        return 0;
    case WM_NOTIFY:                     /* Texte der Kurzhinweise         */
        if (d->tip && ((NMHDR *)l)->hwndFrom == d->tip)
            return SendMessageA(GetParent(h), m, w, l);
        break;
    case TCM_GETIMAGELIST:
        return (LRESULT)d->il;
    case TCM_SETIMAGELIST: {
        HIMAGELIST o = d->il;
        d->il = (HIMAGELIST)l;
        tb_redraw(h, d);
        return (LRESULT)o;
    }
    case TCM_GETITEMCOUNT:
        return d->n;
    case TCM_GETITEMA: {
        TCITEMA *q = (TCITEMA *)l;
        struct ti *z;
        if (!q || (int)w < 0 || (int)w >= d->n)
            return FALSE;
        z = &d->i[w];
        if ((q->mask & TCIF_TEXT) && q->pszText && q->cchTextMax > 0)
            lstrcpynA(q->pszText, z->t ? z->t : "", q->cchTextMax);
        if (q->mask & TCIF_IMAGE)
            q->iImage = z->img;
        if (q->mask & TCIF_PARAM)
            q->lParam = z->lp;
        if (q->mask & TCIF_STATE)
            q->dwState = (z->st | ((int)w == d->sel ? TCIS_BUTTONPRESSED : 0)) & q->dwStateMask;
        return TRUE;
    }
    case TCM_SETITEMA:
        if (!l || (int)w < 0 || (int)w >= d->n)
            return FALSE;
        tb_put(&d->i[w], (TCITEMA *)l);
        tb_redraw(h, d);
        return TRUE;
    case TCM_INSERTITEMA:
        if (!l || (int)w < 0)
            return -1;
        i = (int)w > d->n ? d->n : w;
        if (d->n >= d->cap) {
            struct ti *a = cc_grow(d->i, (d->cap + 8) * sizeof(*a));
            if (!a)
                return -1;
            d->i = a;
            d->cap += 8;
        }
        for (k = d->n; k > i; k--)
            d->i[k] = d->i[k - 1];
        cc_zero(&d->i[i], sizeof(d->i[i]));
        d->i[i].img = -1;
        d->n++;
        tb_put(&d->i[i], (TCITEMA *)l);
        if (d->n == 1)
            d->sel = 0;
        else {
            if (i <= d->sel)
                d->sel++;
            if (i <= d->foc)
                d->foc++;
        }
        tb_tip(h, d, 1);
        tb_redraw(h, d);
        return i;
    case TCM_DELETEITEM:
        i = w;
        if (i < 0 || i >= d->n)
            return FALSE;
        InvalidateRect(h, 0, TRUE);
        cc_unset(d->i[i].t);
        d->n--;
        for (k = i; k < d->n; k++)
            d->i[k] = d->i[k + 1];
        if (d->sel == i)
            d->sel = -1;
        else if (d->sel > i)
            d->sel--;
        d->foc = d->sel;
        tb_tip(h, d, 0);
        tb_layout(h, d);
        return TRUE;
    case TCM_DELETEALLITEMS:
        while (d->n) {
            cc_unset(d->i[--d->n].t);
            tb_tip(h, d, 0);
        }
        d->sel = d->foc = -1;
        tb_layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case TCM_GETITEMRECT:
        if ((int)w < 0 || (int)w >= d->n || !l)
            return FALSE;
        *(RECT *)l = d->i[w].r;
        return TRUE;
    case TCM_GETCURSEL:
        return d->sel;
    case TCM_SETCURSEL:
        i = w;
        if (i < -1 || i >= d->n)
            return -1;
        k = d->sel;
        d->sel = d->foc = i;
        if (k != i) {
            tb_show(h, d);
            tb_redraw(h, d);
        }
        return k;
    case TCM_HITTEST:
        return tb_hit(d, ((TCHITTESTINFO *)l)->pt, &((TCHITTESTINFO *)l)->flags);
    case TCM_SETITEMEXTRA:
        return d->n == 0;
    case TCM_ADJUSTRECT: {
        RECT *r = (RECT *)l;
        int t = tb_top(h, d) + (ST(h) & TCS_BUTTONS ? 0 : 2), s = w ? -1 : 1;
        if (!r)
            return -1;
        r->left += s * 4;
        r->right -= s * 4;
        r->top += s * t;
        r->bottom -= s * 4;
        return 0;
    }
    case TCM_SETITEMSIZE:
        k = MAKELONG(d->fw, d->fixh ? d->fh : d->th);
        d->fw = LOWORD(l);
        d->fh = HIWORD(l);
        d->fixh = d->fh > 0;
        tb_redraw(h, d);
        return k;
    case TCM_REMOVEIMAGE:
        if (d->il && ImageList_Remove(d->il, w)) {
            for (i = 0; i < d->n; i++)
                if (d->i[i].img == (int)w)
                    d->i[i].img = -1;
                else if (d->i[i].img > (int)w)
                    d->i[i].img--;
            tb_redraw(h, d);
        }
        return 0;
    case TCM_SETPADDING:
        d->px = LOWORD(l);
        d->py = HIWORD(l);
        tb_redraw(h, d);
        return 0;
    case TCM_GETROWCOUNT:
        return d->rows;
    case TCM_GETTOOLTIPS:
        return (LRESULT)d->tip;
    case TCM_SETTOOLTIPS:
        d->tip = (HWND)w;
        return 0;
    case TCM_GETCURFOCUS:
        return d->foc < 0 ? d->sel : d->foc;
    case TCM_SETCURFOCUS:
        if (ST(h) & TCS_BUTTONS) {
            d->foc = (int)w < d->n ? w : d->foc;
            InvalidateRect(h, 0, TRUE);
        } else
            tb_select(h, d, w);
        return 0;
    case TCM_SETMINTABWIDTH:
        k = d->minw;
        d->minw = (int)l < 0 ? 42 : l;
        tb_redraw(h, d);
        return k;
    }
    return DefWindowProcA(h, m, w, l);
}
