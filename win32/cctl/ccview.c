/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - gemeinsam fuer Spaltenkopf, Registerkarten, Liste und
   Baum: Text mit "...", Rollbalken, Sortieren, Eingabefeld (cc.h) */
#include "cc.h"

/* ---- Text ------------------------------------------------------------------------------------- */
int cc_width(HDC dc, const char *t)
{
    SIZE z;
    int n = lstrlenA(t);
    if (!n)
        return 0;
    GetTextExtentPoint32A(dc, t, n > 260 ? 260 : n, &z);
    return z.cx;
}
/* Text in r auf Grund bk, mit "..." gekuerzt; fmt: 0 links, 1 rechts, 2
   Mitte (LVCFMT_*, HDF_*). Ein Aufruf fuer Grund und Schrift, damit es
   nicht flackert */
void cc_text(HDC dc, const RECT *r, const char *t, int fmt, int pad, COLORREF fg, COLORREF bk)
{
    char b[268];
    SIZE z;
    int n, k, i, x, w = r->right - r->left - 2 * pad;
    for (n = 0; n < 260 && t[n]; n++)
        b[n] = t[n];
    GetTextExtentPoint32A(dc, n ? b : "X", n ? n : 1, &z);
    if (n && z.cx > w) {
        k = w > 0 && z.cx ? n * w / z.cx : 0;
        for (;; k--) {
            if (k < 1)
                k = 1;
            for (i = 0; i < 3; i++)
                b[k + i] = '.';
            n = k + 3;
            GetTextExtentPoint32A(dc, b, n, &z);
            if (z.cx <= w || k == 1)
                break;
        }
    }
    SetTextColor(dc, fg);
    SetBkColor(dc, bk);
    x = r->left + pad;
    if (z.cx < w && n)
        x = (fmt & 3) == 1 ? r->right - pad - z.cx : (fmt & 3) == 2 ? x + (w - z.cx) / 2 : x;
    ExtTextOutA(dc, x, r->top + (r->bottom - r->top - z.cy) / 2, ETO_OPAQUE | ETO_CLIPPED, r, b, n, 0);
}
int cc_prefix(const char *s, const char *t)
{
    char a[64], b[64];
    int n = lstrlenA(s);
    if (n > 63)
        n = 63;
    lstrcpynA(a, s, n + 1);
    lstrcpynA(b, t, n + 1);
    return !lstrcmpiA(a, b);
}
void cc_unset(char *t)
{
    if (t != CC_CALLBACK)
        cc_free(t);
}
BOOL cc_set(char **p, const char *t)
{
    char *n = t == CC_CALLBACK || !t ? (char *)t : cc_dup(t);
    if (t && !n)
        return FALSE;
    cc_unset(*p);
    *p = n;
    return TRUE;
}

/* ---- gepunktete Linien ------------------------------------------------------------------------- */
HBRUSH cc_dotbrush(void)
{
    static const WORD ras[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
    HBITMAP bm = CreateBitmap(8, 8, 1, 1, ras);
    HBRUSH b = CreatePatternBrush(bm);
    DeleteObject(bm);
    return b;
}
void cc_dots(HDC dc, HBRUSH b, int x, int y, int w, int h, COLORREF fg, COLORREF bk)
{
    HGDIOBJ o = SelectObject(dc, b);
    SetTextColor(dc, fg);
    SetBkColor(dc, bk);
    PatBlt(dc, x, y, w, h, PATCOPY);
    SelectObject(dc, o);
}

/* ---- Rollbalken: aussen 16 Bit, daher groessere Bereiche verkleinert ----------------------------- */
BOOL cc_sbset(HWND h, int bar, struct ccsb *b, int max, int page)
{
    SCROLLINFO s;
    int old = b->pos;
    b->max = max;
    b->page = page;
    for (b->sh = 0; (max >> b->sh) > 0x7000; b->sh++)
        ;
    if (b->pos > max - page)
        b->pos = max - page;
    if (b->pos < 0)
        b->pos = 0;
    s.cbSize = sizeof(s);
    s.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    s.nMin = 0;
    s.nMax = max > 0 ? (max - 1) >> b->sh : 0;
    s.nPage = page > 0 ? page >> b->sh : 0;
    s.nPos = b->pos >> b->sh;
    if (max <= page)
        s.nMax = 0, s.nPage = 1;
    SetScrollInfo(h, bar, &s, TRUE);
    return old != b->pos;
}
void cc_sbpos(HWND h, int bar, struct ccsb *b, int pos)
{
    if (pos > b->max - b->page)
        pos = b->max - b->page;
    if (pos < 0)
        pos = 0;
    if (pos == b->pos)
        return;
    b->pos = pos;
    SetScrollPos(h, bar, pos >> b->sh, TRUE);
}
int cc_sbmove(HWND h, int bar, struct ccsb *b, WPARAM w, int line)
{
    int p = b->pos, pg = b->page > line ? b->page - line : line;
    switch (LOWORD(w)) {
    case SB_LINEUP:   p -= line; break;
    case SB_LINEDOWN: p += line; break;
    case SB_PAGEUP:   p -= pg; break;
    case SB_PAGEDOWN: p += pg; break;
    case SB_TOP:      p = 0; break;
    case SB_BOTTOM:   p = b->max; break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION:
        p = (short)HIWORD(w) << b->sh;
        break;
    default:
        return p;
    }
    cc_sbpos(h, bar, b, p);
    return b->pos;
}

/* ---- Sortieren: durch Mischen, gleiche bleiben in ihrer Reihenfolge ------------------------------- */
void cc_sort(void **a, int n, int (*cmp)(void *, void *, void *), void *ctx)
{
    void **b, **s = a, **d, **t;
    int w, i, l, r, le, re;
    if (n < 2 || (b = cc_alloc(n * sizeof(*b))) == 0)
        return;
    d = b;
    for (w = 1; w < n; w *= 2) {
        for (i = 0; i < n; i = re) {
            int k = i;
            l = i;
            le = r = i + w < n ? i + w : n;
            re = r + w < n ? r + w : n;
            while (l < le || r < re)
                if (r >= re || (l < le && cmp(s[l], s[r], ctx) <= 0))
                    d[k++] = s[l++];
                else
                    d[k++] = s[r++];
        }
        t = s;
        s = d;
        d = t;
    }
    if (s != a)
        cc_copy(a, s, n * sizeof(*a));
    cc_free(b);
}

/* ---- Suche ueber die Tastatur --------------------------------------------------------------------- */
int cc_typed(struct ccfind *f, int c)
{
    DWORD t = GetTickCount();
    int neu = !f->n || t - f->t > 1000 || f->n >= 62;
    f->t = t;
    if (neu)
        f->n = 0;
    else if (f->n == 1 && f->s[0] == (char)c)
        return 3;
    f->s[f->n++] = c;
    f->s[f->n] = 0;
    return neu ? 1 : 2;
}

/* ---- Eingabefeld fuer Beschriftungen ---------------------------------------------------------------- */
static const char ed_old[] = "CCEditProc";
static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC old = (WNDPROC)GetPropA(h, ed_old);
    HWND p = GetParent(h);
    switch (m) {
    case WM_GETDLGCODE:
        return CallWindowProcA(old, h, m, w, l) | DLGC_WANTALLKEYS;
    case WM_KEYDOWN:
        if (w == VK_RETURN || w == VK_ESCAPE) {
            SendMessageA(p, CCE_END, w == VK_RETURN, (LPARAM)h);
            return 0;
        }
        break;
    case WM_CHAR:
        if (w == '\r' || w == 27)
            return 0;
        break;
    case WM_KILLFOCUS: {
        LRESULT r = CallWindowProcA(old, h, m, w, l);
        SendMessageA(p, CCE_END, 1, (LPARAM)h);
        return r;
    }
    case WM_NCDESTROY:
        RemovePropA(h, ed_old);
        SetWindowLongA(h, GWL_WNDPROC, (LONG)old);
        break;
    }
    return CallWindowProcA(old, h, m, w, l);
}
HWND cc_edit(HWND own, const RECT *r, const char *t, HFONT f)
{
    RECT c;
    int x = r->left - 3, w = r->right - r->left + 30, y = r->top - 1, hh = r->bottom - r->top + 2;
    HWND e;
    GetClientRect(own, &c);
    if (x < 0)
        x = 0;
    if (w < 40)
        w = 40;
    if (x + w > c.right && c.right > x + 20)
        w = c.right - x;
    e = CreateWindowExA(0, "EDIT", t, WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, x, y, w, hh, own, (HMENU)1, cc_inst, 0);
    if (!e)
        return 0;
    SendMessageA(e, WM_SETFONT, (WPARAM)f, 0);
    SetPropA(e, ed_old, (HANDLE)GetWindowLongA(e, GWL_WNDPROC));
    SetWindowLongA(e, GWL_WNDPROC, (LONG)EditProc);
    return e;
}
