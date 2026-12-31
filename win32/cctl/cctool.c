/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Werkzeugleiste "ToolbarWindow32" (win32/cctl/cc.h) */
#include "cc.h"

struct bmp { HBITMAP h; int first, n, own; };
struct tb {
    TBBUTTON *b;
    RECT *r;
    int n, cap;
    struct bmp *m;
    int nm, nbm;
    HIMAGELIST il, ild;
    char **s;
    int ns;
    int bw, bh, mw, mh;                 /* Knopf, Bild                    */
    int fix, rows, indent, wmin, wmax;  /* fix: TB_SETBUTTONSIZE          */
    int down, in, hot, ssize;           /* gedrueckter Knopf, Zeiger darin */
    HWND par, tip;
    HFONT font;
};
#define SEP(p) ((p)->fsStyle & TBSTYLE_SEP)

static const char *str(struct tb *d, const TBBUTTON *b)
{
    if (SEP(b) || b->iString == -1)
        return 0;
    if (!CC_CONST(b->iString))
        return (const char *)b->iString;
    return b->iString < d->ns ? d->s[b->iString] : 0;
}
static void strfree(TBBUTTON *b)        /* eigener Text (insert)          */
{
    if (!SEP(b) && b->iString != -1 && !CC_CONST(b->iString))
        cc_free((void *)b->iString);
}
static int index(struct tb *d, int id)
{
    int i;
    for (i = 0; i < d->n; i++)
        if (d->b[i].idCommand == id && !SEP(&d->b[i]))
            return i;
    for (i = 0; i < d->n; i++)
        if (d->b[i].idCommand == id)
            return i;
    return -1;
}
static int at(struct tb *d, int x, int y)
{
    int i;
    POINT p;
    p.x = x;
    p.y = y;
    for (i = 0; i < d->n; i++)
        if (!(d->b[i].fsState & TBSTATE_HIDDEN) && PtInRect(&d->r[i], p))
            return SEP(&d->b[i]) ? -1 : i;
    return -1;
}
static int top(HWND h) { return GetWindowLongA(h, GWL_STYLE) & CCS_NODIVIDER ? 0 : 2; }

/* Groesse der Knoepfe aus Bild und Texten */
static void measure(HWND h, struct tb *d)
{
    HDC dc;
    HGDIOBJ o;
    SIZE z;
    TEXTMETRICA m;
    const char *s;
    int i, w = 0, any = 0;
    if (d->fix)
        return;
    dc = GetDC(h);
    o = SelectObject(dc, d->font);
    GetTextMetricsA(dc, &m);
    for (i = 0; i < d->n; i++)
        if ((s = str(d, &d->b[i])) != 0 && *s) {
            any = 1;
            GetTextExtentPoint32A(dc, s, lstrlenA(s), &z);
            if (z.cx > w)
                w = z.cx;
        }
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    if (GetWindowLongA(h, GWL_STYLE) & TBSTYLE_LIST)
        d->bw = d->mw + 7 + (any ? w + 4 : 0), d->bh = (any && m.tmHeight > d->mh ? m.tmHeight : d->mh) + 7;
    else {
        d->bw = (w > d->mw ? w : d->mw) + 7;
        d->bh = d->mh + 7 + (any ? m.tmHeight : 0);
    }
    if (d->wmin && d->bw < d->wmin)
        d->bw = d->wmin;
    if (d->wmax && d->bw > d->wmax)
        d->bw = d->wmax;
}
static void layout(HWND h, struct tb *d)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    RECT c;
    int i, x = d->indent, y = top(h), w, k, row = 0, wrap = 0;
    measure(h, d);
    GetClientRect(h, &c);
    for (i = 0; i < d->n; i++) {
        TBBUTTON *b = &d->b[i];
        if (b->fsState & TBSTATE_HIDDEN) {
            SetRectEmpty(&d->r[i]);
            continue;
        }
        w = SEP(b) ? (b->iBitmap > 0 ? b->iBitmap : 8) : d->bw;
        if ((st & TBSTYLE_WRAPABLE) && x > d->indent && x + w > c.right && !SEP(b)) {
            /* am letzten Trenner der Zeile umbrechen, sonst hier */
            for (k = i - 1; k > row && !SEP(&d->b[k]); k--)
                ;
            if (k > row)
                for (i = k + 1; d->b[i].fsState & TBSTATE_HIDDEN; i++)
                    SetRectEmpty(&d->r[i]);     /* der sichtbare kommt spaetestens bei i */
            row = i;
            wrap++;
            x = d->indent;
            y += d->bh + (k > row ? 8 : 0);
            w = d->bw;
            b = &d->b[i];
        }
        SetRect(&d->r[i], x, y, x + w, y + d->bh);
        x += w;
        if ((b->fsState & TBSTATE_WRAP) && !(st & TBSTYLE_WRAPABLE)) {
            wrap++;
            row = i + 1;
            x = d->indent;
            y += d->bh;
        }
    }
    d->rows = wrap + 1;
    if (d->tip)
        for (i = 0; i < d->n; i++) {
            TOOLINFOA t;
            cc_zero(&t, sizeof(t));
            t.cbSize = sizeof(t);
            t.hwnd = h;
            t.uId = d->b[i].idCommand;
            t.rect = d->r[i];
            if (!SEP(&d->b[i]))
                SendMessageA(d->tip, TTM_NEWTOOLRECTA, 0, (LPARAM)&t);
        }
}
static void tips(HWND h, struct tb *d, int i, UINT m)
{
    TOOLINFOA t;
    if (!d->tip || SEP(&d->b[i]))
        return;
    cc_zero(&t, sizeof(t));
    t.cbSize = sizeof(t);
    t.hwnd = h;
    t.uId = d->b[i].idCommand;
    t.rect = d->r[i];
    t.lpszText = LPSTR_TEXTCALLBACKA;
    SendMessageA(d->tip, m, 0, (LPARAM)&t);
}

/* ---- Zeichnen --------------------------------------------------------------------------------- */
#define ROP_MASK 0x00E20746UL           /* DSPDxax: Pinsel, wo die Maske 1 ist */
static void stamp(HDC dc, HDC mono, int x, int y, int w, int h, int col)
{
    HGDIOBJ b = SelectObject(dc, GetSysColorBrush(col));
    COLORREF t = SetTextColor(dc, RGB(255, 255, 255)), k = SetBkColor(dc, 0);
    BitBlt(dc, x, y, w, h, mono, 0, 0, ROP_MASK);
    SetTextColor(dc, t);
    SetBkColor(dc, k);
    SelectObject(dc, b);
}
static void picture(struct tb *d, HDC dc, const TBBUTTON *b, int x, int y)
{
    int i, k = b->iBitmap, grau = !(b->fsState & TBSTATE_ENABLED);
    HDC src, mono;
    HBITMAP mb;
    HGDIOBJ o, om;
    if (d->il) {
        if (grau && d->ild)
            ImageList_Draw(d->ild, k, dc, x, y, ILD_NORMAL);
        else
            ImageList_Draw(d->il, k, dc, x, y, grau ? ILD_BLEND50 : ILD_NORMAL);
        return;
    }
    for (i = 0; i < d->nm && !(k >= d->m[i].first && k < d->m[i].first + d->m[i].n); i++)
        ;
    if (i == d->nm || !d->m[i].h)
        return;
    k -= d->m[i].first;
    src = CreateCompatibleDC(dc);
    o = SelectObject(src, d->m[i].h);
    if (!grau)
        BitBlt(dc, x, y, d->mw, d->mh, src, k * d->mw, 0, SRCCOPY);
    else {                              /* gepraegt: Hintergrund (Grau)   */
        mono = CreateCompatibleDC(dc);  /* und Weiss fallen weg           */
        mb = CreateBitmap(d->mw, d->mh, 1, 1, 0);
        om = SelectObject(mono, mb);
        SetBkColor(src, RGB(192, 192, 192));
        BitBlt(mono, 0, 0, d->mw, d->mh, src, k * d->mw, 0, SRCCOPY);
        SetBkColor(src, RGB(255, 255, 255));
        BitBlt(mono, 0, 0, d->mw, d->mh, src, k * d->mw, 0, SRCPAINT);
        stamp(dc, mono, x + 1, y + 1, d->mw, d->mh, COLOR_BTNHIGHLIGHT);
        stamp(dc, mono, x, y, d->mw, d->mh, COLOR_BTNSHADOW);
        SelectObject(mono, om);
        DeleteObject(mb);
        DeleteDC(mono);
    }
    SelectObject(src, o);
    DeleteDC(src);
}
static void button(HWND h, struct tb *d, HDC dc, int i)
{
    TBBUTTON *b = &d->b[i];
    LONG st = GetWindowLongA(h, GWL_STYLE);
    RECT r = d->r[i];
    const char *s = str(d, b);
    int in = d->down == i ? d->in : 0, push, x, y;
    TEXTMETRICA m;
    if (b->fsState & TBSTATE_HIDDEN)
        return;
    if (SEP(b)) {
        if ((st & TBSTYLE_FLAT) && r.right - r.left <= 12) {
            r.left += (r.right - r.left) / 2 - 1;
            r.right = r.left + 2;
            InflateRect(&r, 0, -2);
            DrawEdge(dc, &r, EDGE_ETCHED, BF_LEFT);
        }
        return;
    }
    push = in || (b->fsState & (TBSTATE_CHECKED | TBSTATE_PRESSED));
    if (!(st & TBSTYLE_FLAT) || push || d->hot == i) {
        if (st & TBSTYLE_FLAT)
            DrawEdge(dc, &r, push ? BDR_SUNKENOUTER : BDR_RAISEDINNER, BF_RECT);
        else
            DrawEdge(dc, &r, push ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_SOFT);
    }
    if ((b->fsState & (TBSTATE_CHECKED | TBSTATE_INDETERMINATE)) && !in) {
        static const WORD ras[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
        HBITMAP bm = CreateBitmap(8, 8, 1, 1, ras);
        HBRUSH p = CreatePatternBrush(bm);
        RECT q = r;
        COLORREF t = SetTextColor(dc, GetSysColor(COLOR_BTNFACE)), k = SetBkColor(dc, GetSysColor(COLOR_BTNHIGHLIGHT));
        InflateRect(&q, -2, -2);
        FillRect(dc, &q, p);
        SetTextColor(dc, t);
        SetBkColor(dc, k);
        DeleteObject(p);
        DeleteObject(bm);
    }
    GetTextMetricsA(dc, &m);
    push = push != 0;
    if (st & TBSTYLE_LIST) {
        x = r.left + 4;
        y = r.top + (r.bottom - r.top - d->mh) / 2;
    } else {
        x = r.left + (r.right - r.left - d->mw) / 2;
        y = r.top + (r.bottom - r.top - d->mh - (s && *s ? m.tmHeight : 0)) / 2;
    }
    if (b->iBitmap >= 0)
        picture(d, dc, b, x + push, y + push);
    if (s && *s) {
        UINT f = DT_SINGLELINE | (st & TBSTYLE_LIST ? DT_LEFT | DT_VCENTER : DT_CENTER | DT_TOP);
        if (st & TBSTYLE_LIST)
            r.left = x + d->mw + 4;
        else
            r.top = y + d->mh + 1;
        OffsetRect(&r, push, push);
        SetBkMode(dc, TRANSPARENT);
        if (!(b->fsState & TBSTATE_ENABLED)) {
            OffsetRect(&r, 1, 1);
            SetTextColor(dc, GetSysColor(COLOR_BTNHIGHLIGHT));
            DrawTextA(dc, s, -1, &r, f);
            OffsetRect(&r, -1, -1);
            SetTextColor(dc, GetSysColor(COLOR_BTNSHADOW));
        } else
            SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        DrawTextA(dc, s, -1, &r, f);
    }
}
static void redraw(HWND h, struct tb *d, int i)
{
    if (i >= 0 && i < d->n)
        InvalidateRect(h, &d->r[i], TRUE);
}
static void state(HWND h, struct tb *d, int i, int st)
{
    int o = d->b[i].fsState;
    if (o == st)
        return;
    d->b[i].fsState = (BYTE)st;
    if ((o ^ st) & (TBSTATE_HIDDEN | TBSTATE_WRAP)) {
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
    } else
        redraw(h, d, i);
}
/* Knopf einer Gruppe einrasten: die Nachbarn springen heraus */
static void check(HWND h, struct tb *d, int i, int an)
{
    int k;
    if (an && (d->b[i].fsStyle & TBSTYLE_GROUP)) {
        for (k = i - 1; k >= 0 && (d->b[k].fsStyle & (TBSTYLE_GROUP | TBSTYLE_SEP)) == TBSTYLE_GROUP; k--)
            state(h, d, k, d->b[k].fsState & ~TBSTATE_CHECKED);
        for (k = i + 1; k < d->n && (d->b[k].fsStyle & (TBSTYLE_GROUP | TBSTYLE_SEP)) == TBSTYLE_GROUP; k++)
            state(h, d, k, d->b[k].fsState & ~TBSTATE_CHECKED);
    }
    state(h, d, i, an ? d->b[i].fsState | TBSTATE_CHECKED : d->b[i].fsState & ~TBSTATE_CHECKED);
}

/* ---- Knoepfe und Bilder ------------------------------------------------------------------------ */
static BOOL insert(HWND h, struct tb *d, int at, const TBBUTTON *b, int n)
{
    int i;
    if (at < 0 || at > d->n)
        at = d->n;
    if (d->n + n > d->cap) {
        int c = d->n + n + 8;
        TBBUTTON *q = cc_grow(d->b, c * sizeof(*q));
        RECT *r;
        if (!q)
            return FALSE;
        d->b = q;
        if ((r = cc_grow(d->r, c * sizeof(*r))) == 0)
            return FALSE;
        d->r = r;
        d->cap = c;
    }
    for (i = d->n - 1; i >= at; i--)
        d->b[i + n] = d->b[i];
    for (i = 0; i < n; i++) {
        d->b[at + i] = b[i];
        if (!SEP(&b[i]) && b[i].iString != -1 && !CC_CONST(b[i].iString))       /* eigene Kopie */
            d->b[at + i].iString = (int)cc_dup((const char *)b[i].iString);
    }
    d->n += n;
    layout(h, d);
    for (i = 0; i < n; i++)
        tips(h, d, at + i, TTM_ADDTOOLA);
    InvalidateRect(h, 0, TRUE);
    return TRUE;
}
extern HBITMAP cc_stdbmp(int id, int *n);
static int addbmp(struct tb *d, int n, const TBADDBITMAP *a)
{
    struct bmp *m = cc_grow(d->m, (d->nm + 1) * sizeof(*m));
    if (!m)
        return -1;
    d->m = m;
    m += d->nm;
    m->first = d->nbm;
    m->own = 1;
    if (a->hInst == HINST_COMMCTRL)
        m->h = cc_stdbmp(a->nID, &n);
    else if (a->hInst)
        m->h = LoadBitmapA(a->hInst, (LPCSTR)a->nID);
    else
        m->h = (HBITMAP)a->nID, m->own = 0;
    if (!m->h)
        return -1;
    m->n = n;
    d->nm++;
    d->nbm += n;
    return m->first;
}
static int addstr(struct tb *d, const char *s)
{
    char **q = cc_grow(d->s, (d->ns + 1) * sizeof(*q));
    if (!q)
        return -1;
    d->s = q;
    q[d->ns] = cc_dup(s);
    return d->ns++;
}
static void autosize(HWND h, struct tb *d)
{
    int k = GetWindowLongA(h, GWL_STYLE), y;
    layout(h, d);
    y = d->rows * d->bh + (k & CCS_NODIVIDER ? 4 : 6);
    if (!(k & CCS_NORESIZE)) {
        cc_align(h, y);
        layout(h, d);
        k = d->rows * d->bh + (k & CCS_NODIVIDER ? 4 : 6);
        if (k != y)
            cc_align(h, k);
    }
}
static void click(HWND h, struct tb *d, int i)
{
    if (d->b[i].fsStyle & TBSTYLE_CHECK) {
        if (d->b[i].fsStyle & TBSTYLE_GROUP) {
            if (d->b[i].fsState & TBSTATE_CHECKED)
                return;
            check(h, d, i, 1);
        } else
            check(h, d, i, !(d->b[i].fsState & TBSTATE_CHECKED));
    }
    SendMessageA(d->par, WM_COMMAND, d->b[i].idCommand, (LPARAM)h);
}

LRESULT CALLBACK ToolProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct tb *d = DATA(h);
    int i, k;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    if (d && d->tip)
        cc_relay(d->tip, h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        if (!(GetWindowLongA(h, GWL_STYLE) & 3))
            SetWindowLongA(h, GWL_STYLE, GetWindowLongA(h, GWL_STYLE) | CCS_TOP);
        d->mw = 16;
        d->mh = 15;
        d->bw = 23;
        d->bh = 22;
        d->down = d->hot = -1;
        d->font = cc_font();
        break;
    case WM_CREATE:
        d->par = GetParent(h);
        if (GetWindowLongA(h, GWL_STYLE) & TBSTYLE_TOOLTIPS)
            d->tip = CreateWindowExA(0, TOOLTIPS_CLASSA, 0, WS_POPUP, 0, 0, 0, 0, h, 0, cc_inst, 0);
        return 0;
    case WM_NCDESTROY:
        if (d->tip && IsWindow(d->tip))
            DestroyWindow(d->tip);
        for (i = 0; i < d->nm; i++)
            if (d->m[i].own)
                DeleteObject(d->m[i].h);
        for (i = 0; i < d->ns; i++)
            cc_free(d->s[i]);
        for (i = 0; i < d->n; i++)
            strfree(&d->b[i]);
        cc_free(d->m);
        cc_free(d->s);
        cc_free(d->b);
        cc_free(d->r);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_SIZE:
        autosize(h, d);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT s;
        HDC dc = w ? (HDC)w : BeginPaint(h, &s);
        HGDIOBJ o = SelectObject(dc, d->font);
        RECT r, x;
        if (top(h)) {
            GetClientRect(h, &r);
            r.bottom = 2;
            DrawEdge(dc, &r, EDGE_ETCHED, BF_TOP);
        }
        for (i = 0; i < d->n; i++)
            if (w || IntersectRect(&x, &d->r[i], &s.rcPaint))
                button(h, d, dc, i);
        SelectObject(dc, o);
        if (!w)
            EndPaint(h, &s);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        i = at(d, (short)LOWORD(l), (short)HIWORD(l));
        if (i >= 0 && (d->b[i].fsState & TBSTATE_ENABLED)) {
            if (d->b[i].fsStyle & TBSTYLE_DROPDOWN) {
                NMTOOLBARA n;
                cc_zero(&n, sizeof(n));
                n.iItem = d->b[i].idCommand;
                d->down = i;
                d->in = 1;
                redraw(h, d, i);
                UpdateWindow(h);
                cc_notify(d->par, h, TBN_DROPDOWN, &n.hdr);
                d->down = -1;
                redraw(h, d, i);
                return 0;
            }
            d->down = i;
            d->in = 1;
            SetCapture(h);
            redraw(h, d, i);
            UpdateWindow(h);
        } else if (i < 0 && m == WM_LBUTTONDBLCLK && (GetWindowLongA(h, GWL_STYLE) & CCS_ADJUSTABLE))
            SendMessageA(h, TB_CUSTOMIZE, 0, 0);
        return 0;
    case WM_MOUSEMOVE:
        i = at(d, (short)LOWORD(l), (short)HIWORD(l));
        if (d->down >= 0) {
            k = i == d->down;
            if (k != d->in) {
                d->in = k;
                redraw(h, d, d->down);
                UpdateWindow(h);
            }
        } else if (GetWindowLongA(h, GWL_STYLE) & TBSTYLE_FLAT) {
            if (i >= 0 && !(d->b[i].fsState & TBSTATE_ENABLED))
                i = -1;
            if (i != d->hot) {
                redraw(h, d, d->hot);
                redraw(h, d, d->hot = i);
                if (i >= 0)
                    SetTimer(h, 1, 100, 0);
                else
                    KillTimer(h, 1);
            }
        }
        return 0;
    case WM_TIMER: {
        POINT p;
        GetCursorPos(&p);
        if (WindowFromPoint(p) != h && d->hot >= 0) {
            KillTimer(h, 1);
            redraw(h, d, d->hot);
            d->hot = -1;
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if ((i = d->down) < 0)
            return 0;
        k = d->in;
        d->down = -1;
        ReleaseCapture();
        redraw(h, d, i);
        UpdateWindow(h);
        if (k)
            click(h, d, i);
        return 0;
    case WM_CAPTURECHANGED:
        if (d->down >= 0) {
            redraw(h, d, d->down);
            d->down = -1;
        }
        return 0;
    case WM_NOTIFY: case WM_COMMAND: case WM_DRAWITEM: case WM_MEASUREITEM: case WM_VKEYTOITEM:
        return SendMessageA(d->par, m, w, l);
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;

    case TB_ENABLEBUTTON: case TB_CHECKBUTTON: case TB_PRESSBUTTON: case TB_HIDEBUTTON: case TB_INDETERMINATE: {
        static const u8 bit[5] = { TBSTATE_ENABLED, TBSTATE_CHECKED, TBSTATE_PRESSED, TBSTATE_HIDDEN, TBSTATE_INDETERMINATE };
        k = bit[m - TB_ENABLEBUTTON];
        if ((i = index(d, w)) < 0)
            return FALSE;
        if (k == TBSTATE_CHECKED)
            check(h, d, i, LOWORD(l));
        else
            state(h, d, i, LOWORD(l) ? d->b[i].fsState | k : d->b[i].fsState & ~k);
        return TRUE;
    }
    case TB_ISBUTTONENABLED: case TB_ISBUTTONCHECKED: case TB_ISBUTTONPRESSED: case TB_ISBUTTONHIDDEN:
    case TB_ISBUTTONINDETERMINATE: {
        static const u8 bit[5] = { TBSTATE_ENABLED, TBSTATE_CHECKED, TBSTATE_PRESSED, TBSTATE_HIDDEN, TBSTATE_INDETERMINATE };
        return (i = index(d, w)) < 0 ? -1 : (d->b[i].fsState & bit[m - TB_ISBUTTONENABLED]) != 0;
    }
    case TB_SETSTATE:
        if ((i = index(d, w)) < 0)
            return FALSE;
        state(h, d, i, LOWORD(l) & 0xFF);
        return TRUE;
    case TB_GETSTATE:
        return (i = index(d, w)) < 0 ? -1 : d->b[i].fsState;
    case TB_ADDBITMAP:
        return l ? addbmp(d, w, (TBADDBITMAP *)l) : -1;
    case TB_REPLACEBITMAP: {
        TBREPLACEBITMAP *q = (TBREPLACEBITMAP *)l;
        for (i = 0; i < d->nm; i++)
            if (d->m[i].h == (HBITMAP)q->nIDOld || d->m[i].first == 0 && !i) {
                HBITMAP n = q->hInstNew ? LoadBitmapA(q->hInstNew, (LPCSTR)q->nIDNew) : (HBITMAP)q->nIDNew;
                if (!n)
                    return FALSE;
                if (d->m[i].own)
                    DeleteObject(d->m[i].h);
                d->m[i].h = n;
                d->m[i].n = q->nButtons;
                d->m[i].own = q->hInstNew != 0;
                InvalidateRect(h, 0, TRUE);
                return TRUE;
            }
        return FALSE;
    }
    case TB_ADDBUTTONSA:
        return insert(h, d, d->n, (TBBUTTON *)l, w);
    case TB_INSERTBUTTONA:
        return insert(h, d, w, (TBBUTTON *)l, 1);
    case TB_DELETEBUTTON:
        if ((int)w < 0 || (int)w >= d->n)
            return FALSE;
        tips(h, d, w, TTM_DELTOOLA);
        strfree(&d->b[w]);
        for (d->n--, i = w; i < d->n; i++)
            d->b[i] = d->b[i + 1];
        d->down = d->hot = -1;
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case TB_GETBUTTON:
        if ((int)w < 0 || (int)w >= d->n || !l)
            return FALSE;
        *(TBBUTTON *)l = d->b[w];
        return TRUE;
    case TB_BUTTONCOUNT:
        return d->n;
    case TB_COMMANDTOINDEX:
        return index(d, w);
    case TB_SETCMDID:
        if ((int)w < 0 || (int)w >= d->n)
            return FALSE;
        tips(h, d, w, TTM_DELTOOLA);
        d->b[w].idCommand = l;
        tips(h, d, w, TTM_ADDTOOLA);
        return TRUE;
    case TB_CHANGEBITMAP: case TB_GETBITMAP:
        if ((i = index(d, w)) < 0)
            return 0;
        if (m == TB_GETBITMAP)
            return d->b[i].iBitmap;
        d->b[i].iBitmap = LOWORD(l);
        redraw(h, d, i);
        return TRUE;
    case TB_ADDSTRINGA:
        if (w) {
            char b[512], *a, *e;
            if (!LoadStringA((HINSTANCE)w, LOWORD(l), b, sizeof(b)))
                return -1;
            /* erstes Zeichen = Trenner, wenn die Zeichenkette damit endet */
            i = lstrlenA(b);
            k = d->ns;
            if (i > 1 && b[0] == b[i - 1]) {
                for (a = b + 1; *a; a = e + 1) {
                    for (e = a; *e != b[0]; e++)
                        ;
                    *e = 0;
                    addstr(d, a);
                }
            } else
                addstr(d, b);
        } else {
            const char *a = (const char *)l;
            for (k = d->ns; *a; a += lstrlenA(a) + 1)
                addstr(d, a);
        }
        layout(h, d);
        return k;
    case TB_GETBUTTONTEXTA: {
        const char *s;
        if ((i = index(d, w)) < 0 || (s = str(d, &d->b[i])) == 0)
            return -1;
        if (l)
            lstrcpyA((char *)l, s);
        return lstrlenA(s);
    }
    case TB_GETITEMRECT:
        if ((int)w < 0 || (int)w >= d->n || (d->b[w].fsState & TBSTATE_HIDDEN))
            return FALSE;
        *(RECT *)l = d->r[w];
        return TRUE;
    case TB_GETRECT:
        if ((i = index(d, w)) < 0)
            return FALSE;
        *(RECT *)l = d->r[i];
        return TRUE;
    case TB_BUTTONSTRUCTSIZE:
        d->ssize = w;
        return 0;
    case TB_SETBUTTONSIZE:
        d->fix = l != 0;
        if (l)
            d->bw = LOWORD(l), d->bh = HIWORD(l);
        if (d->bh < d->mh)
            d->bh = d->mh + 7;
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case TB_GETBUTTONSIZE:
        return MAKELONG(d->bw, d->bh);
    case TB_SETBUTTONWIDTH:
        d->wmin = LOWORD(l);
        d->wmax = HIWORD(l);
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case TB_SETBITMAPSIZE:
        if (LOWORD(l))
            d->mw = LOWORD(l);
        if (HIWORD(l))
            d->mh = HIWORD(l);
        if (d->fix) {
            if (d->bw < d->mw + 6)
                d->bw = d->mw + 6;
            if (d->bh < d->mh + 6)
                d->bh = d->mh + 6;
        }
        layout(h, d);
        return TRUE;
    case TB_AUTOSIZE:
        autosize(h, d);
        return 0;
    case TB_GETTOOLTIPS:
        return (LRESULT)d->tip;
    case TB_SETTOOLTIPS:
        d->tip = (HWND)w;
        for (i = 0; i < d->n; i++)
            tips(h, d, i, TTM_ADDTOOLA);
        return 0;
    case TB_SETPARENT: {
        HWND o = d->par;
        d->par = (HWND)w;
        return (LRESULT)o;
    }
    case TB_SETROWS:
        if (l)
            GetClientRect(h, (RECT *)l);
        return 0;
    case TB_GETROWS:
        return d->rows ? d->rows : 1;
    case TB_GETBITMAPFLAGS:
        return 0;
    case TB_SETINDENT:
        d->indent = w;
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case TB_SETIMAGELIST: {
        HIMAGELIST o = d->il;
        d->il = (HIMAGELIST)l;
        if (l)
            ImageList_GetIconSize(d->il, &d->mw, &d->mh);
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return (LRESULT)o;
    }
    case TB_GETIMAGELIST:
        return (LRESULT)d->il;
    case TB_SETDISABLEDIMAGELIST: {
        HIMAGELIST o = d->ild;
        d->ild = (HIMAGELIST)l;
        return (LRESULT)o;
    }
    case TB_GETDISABLEDIMAGELIST:
        return (LRESULT)d->ild;
    case TB_SETSTYLE:
        SetWindowLongA(h, GWL_STYLE, l);
        layout(h, d);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case TB_GETSTYLE:
        return GetWindowLongA(h, GWL_STYLE);
    }
    return DefWindowProcA(h, m, w, l);
}
CC HWND WINAPI CreateToolbarEx(HWND p, DWORD st, UINT id, int nbmp, HINSTANCE inst, UINT_PTR bm,
                               LPCTBBUTTON b, int nb, int bw, int bh, int mw, int mh, UINT sz)
{
    HWND h = CreateWindowExA(0, TOOLBARCLASSNAMEA, 0, st | WS_CHILD, 0, 0, 100, 30, p, (HMENU)id, cc_inst, 0);
    TBADDBITMAP a;
    if (!h)
        return 0;
    SendMessageA(h, TB_BUTTONSTRUCTSIZE, sz, 0);
    if (mw && mh)
        SendMessageA(h, TB_SETBITMAPSIZE, 0, MAKELONG(mw, mh));
    if (bw && bh)
        SendMessageA(h, TB_SETBUTTONSIZE, 0, MAKELONG(bw, bh));
    a.hInst = inst;
    a.nID = bm;
    if (nbmp || inst == HINST_COMMCTRL)
        SendMessageA(h, TB_ADDBITMAP, nbmp, (LPARAM)&a);
    if (nb)
        SendMessageA(h, TB_ADDBUTTONSA, nb, (LPARAM)b);
    return h;
}
CC_(7) CC HWND WINAPI CreateToolbar(HWND p, DWORD st, UINT id, int nbmp, HINSTANCE inst, UINT bm,
                                    LPCTBBUTTON b, int nb)
{
    return CreateToolbarEx(p, st | CCS_NODIVIDER, id, nbmp, inst, bm, b, nb, 0, 0, 0, 0, sizeof(TBBUTTON));
}
CC_(8) CC HBITMAP WINAPI CreateMappedBitmap(HINSTANCE inst, INT_PTR id, UINT fl, LPCOLORMAP mp, int n)
{
    static const COLORREF von[4] = { RGB(0, 0, 0), RGB(128, 128, 128), RGB(192, 192, 192), RGB(255, 255, 255) };
    static const u8 nach[4] = { COLOR_BTNTEXT, COLOR_BTNSHADOW, COLOR_BTNFACE, COLOR_BTNHIGHLIGHT };
    HRSRC r = FindResourceA(inst, (LPCSTR)id, RT_BITMAP);
    const BITMAPINFOHEADER *q = r ? LockResource(LoadResource(inst, r)) : 0;
    BITMAPINFO *b;
    HBITMAP h;
    HDC dc;
    int i, k, nc;
    (void)fl;
    if (!q || q->biSize < 40 || q->biBitCount > 8)
        return LoadBitmapA(inst, (LPCSTR)id);
    nc = q->biClrUsed ? q->biClrUsed : 1 << q->biBitCount;
    if ((b = cc_alloc(q->biSize + nc * 4)) == 0)
        return 0;
    cc_copy(b, q, q->biSize + nc * 4);
    for (i = 0; i < nc; i++) {
        RGBQUAD *c = (RGBQUAD *)((u8 *)b + q->biSize) + i;
        COLORREF x = RGB(c->rgbRed, c->rgbGreen, c->rgbBlue);
        for (k = 0; k < (mp ? n : 4); k++)
            if (x == (mp ? mp[k].from : von[k])) {
                x = mp ? mp[k].to : GetSysColor(nach[k]);
                c->rgbRed = GetRValue(x);
                c->rgbGreen = GetGValue(x);
                c->rgbBlue = GetBValue(x);
                break;
            }
    }
    dc = GetDC(0);
    h = CreateDIBitmap(dc, &b->bmiHeader, CBM_INIT, (const u8 *)q + q->biSize + nc * 4, b, DIB_RGB_COLORS);
    ReleaseDC(0, dc);
    cc_free(b);
    return h;
}
