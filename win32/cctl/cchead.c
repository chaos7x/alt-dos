/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Spaltenkopf "SysHeader32" (win32/cctl/cc.h) */
#include "cc.h"

struct hi { int cx, fmt, img; char *t; HBITMAP bm; LPARAM lp; };
struct hd {
    int n, cap;
    struct hi *i;
    int *ord;                           /* Stelle -> Nummer               */
    HFONT font;
    HIMAGELIST il;
    int hit, mode, x0, x, down, off;    /* mode 1 Knopf, 2 Breite; off: Maus neben dem Strich */
};
#define FULL(h) (GetWindowLongA(h, GWL_STYLE) & HDS_FULLDRAG)

static int hd_left(struct hd *d, int i)
{
    int k, x = 0;
    for (k = 0; k < d->n && d->ord[k] != i; k++)
        x += d->i[d->ord[k]].cx;
    return x;
}
static int hd_rect(HWND h, struct hd *d, int i, RECT *r)
{
    if (i < 0 || i >= d->n)
        return 0;
    GetClientRect(h, r);
    r->left = hd_left(d, i);
    r->right = r->left + d->i[i].cx;
    return 1;
}
static int hd_height(HWND h, struct hd *d)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    TEXTMETRICA m;
    GetTextMetricsA(dc, &m);
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    return m.tmHeight + 4;
}
static int hd_hit(HWND h, struct hd *d, POINT p, UINT *fl)
{
    RECT r;
    int k, x = 0, last = -1;
    GetClientRect(h, &r);
    *fl = 0;
    if (!PtInRect(&r, p)) {
        *fl = (p.x < 0 ? HHT_TOLEFT : p.x >= r.right ? HHT_TORIGHT : 0) |
              (p.y < 0 ? HHT_ABOVE : p.y >= r.bottom ? HHT_BELOW : 0);
        return -1;
    }
    for (k = 0; k < d->n; k++) {
        int i = d->ord[k], w = d->i[i].cx, m = w > 20 ? 10 : w / 4;
        if (!w) {                       /* zugeschoben                    */
            if (p.x >= x && p.x < x + 6) {
                *fl = HHT_ONDIVOPEN;
                last = i;
            }
            continue;
        }
        if (p.x < x + w) {
            if (last >= 0 && *fl)
                return last;
            if (k && p.x < x + m) {
                *fl = HHT_ONDIVIDER;
                return d->ord[k - 1];
            }
            *fl = p.x >= x + w - m ? HHT_ONDIVIDER : HHT_ONHEADER;
            return i;
        }
        x += w;
        *fl = 0;
        last = -1;
    }
    if (last >= 0 && *fl)
        return last;
    if (k && p.x < x + 10) {
        *fl = HHT_ONDIVIDER;
        return d->ord[k - 1];
    }
    *fl = HHT_NOWHERE;
    return -1;
}
static void hd_item(HWND h, struct hd *d, HDC dc, int i)
{
    struct hi *p = &d->i[i];
    RECT r;
    int dn = d->mode == 1 && d->hit == i && d->down;
    COLORREF bk = GetSysColor(COLOR_BTNFACE);
    if (!p->cx || !hd_rect(h, d, i, &r) || !RectVisible(dc, &r))
        return;
    if (p->fmt & HDF_OWNERDRAW) {
        DRAWITEMSTRUCT s;
        DrawEdge(dc, &r, dn ? BDR_SUNKENOUTER : EDGE_RAISED, BF_RECT);
        cc_zero(&s, sizeof(s));
        s.CtlType = ODT_HEADER;
        s.CtlID = GetWindowLongA(h, GWL_ID);
        s.itemID = i;
        s.itemAction = ODA_DRAWENTIRE;
        s.itemState = dn ? ODS_SELECTED : 0;
        s.hwndItem = h;
        s.hDC = dc;
        s.rcItem = r;
        s.itemData = p->lp;
        SendMessageA(GetParent(h), WM_DRAWITEM, s.CtlID, (LPARAM)&s);
        return;
    }
    if (p->bm && (p->fmt & HDF_BITMAP)) {
        HDC m = CreateCompatibleDC(dc);
        HGDIOBJ o = SelectObject(m, p->bm);
        BITMAP b;
        GetObjectA(p->bm, sizeof(b), &b);
        FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
        BitBlt(dc, r.left + 6 + dn, r.top + (r.bottom - b.bmHeight) / 2 + dn,
               b.bmWidth < p->cx - 8 ? b.bmWidth : p->cx - 8, b.bmHeight, m, 0, 0, SRCCOPY);
        SelectObject(m, o);
        DeleteDC(m);
    } else {
        int x = 0, y = 0;
        RECT q = r;
        if ((p->fmt & HDF_IMAGE) && d->il && ImageList_GetIconSize(d->il, &x, &y) && x + 8 < p->cx) {
            q.right = q.left + x + 8;
            FillRect(dc, &q, GetSysColorBrush(COLOR_BTNFACE));
            ImageList_Draw(d->il, p->img, dc, q.left + 5 + dn, (q.bottom - y) / 2 + dn, ILD_TRANSPARENT);
            q.left = q.right;
            q.right = r.right;
        }
        if (dn)
            q.top++, q.left++;
        cc_text(dc, &q, p->t && (p->fmt & HDF_STRING) ? p->t : "", p->fmt, 6, GetSysColor(COLOR_BTNTEXT), bk);
    }
    DrawEdge(dc, &r, dn ? BDR_SUNKENOUTER : EDGE_RAISED, BF_RECT);
}
static void hd_paint(HWND h, struct hd *d, HDC dc)
{
    HGDIOBJ o = SelectObject(dc, d->font);
    RECT r;
    int k;
    for (k = 0; k < d->n; k++)
        hd_item(h, d, dc, d->ord[k]);
    GetClientRect(h, &r);
    r.left = hd_left(d, -1);
    if (r.left < r.right) {             /* Rest als leerer Knopf          */
        FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
        r.right += 2;
        DrawEdge(dc, &r, EDGE_RAISED, BF_TOP | BF_LEFT | BF_BOTTOM);
    }
    SelectObject(dc, o);
}
static void hd_draw(HWND h, struct hd *d, int i)
{
    RECT r;
    if (hd_rect(h, d, i, &r)) {
        InvalidateRect(h, &r, FALSE);
        UpdateWindow(h);
    }
}
static LRESULT hd_note(HWND h, UINT code, int i, int btn, HDITEMA *p)
{
    NMHEADERA n;
    n.iItem = i;
    n.iButton = btn;
    n.pitem = p;
    return cc_notify(GetParent(h), h, code, &n.hdr);
}
static void hd_put(struct hi *p, const HDITEMA *q)
{
    if (q->mask & HDI_WIDTH)
        p->cx = q->cxy < 0 ? 0 : q->cxy;
    if (q->mask & HDI_FORMAT)
        p->fmt = q->fmt;
    if (q->mask & HDI_LPARAM)
        p->lp = q->lParam;
    if (q->mask & HDI_TEXT) {
        cc_set(&p->t, q->pszText == CC_CALLBACK ? "" : q->pszText);
        p->fmt |= HDF_STRING;
    }
    if (q->mask & HDI_BITMAP) {
        p->bm = q->hbm;
        p->fmt |= HDF_BITMAP;
    }
    if (q->mask & HDI_IMAGE)
        p->img = q->iImage;
}
static BOOL hd_change(HWND h, struct hd *d, int i, HDITEMA *q)
{
    int cx;
    if (i < 0 || i >= d->n || !q)
        return FALSE;
    if (hd_note(h, HDN_ITEMCHANGINGA, i, 0, q))
        return FALSE;
    cx = d->i[i].cx;
    hd_put(&d->i[i], q);
    if ((q->mask & HDI_ORDER) && q->iOrder >= 0 && q->iOrder < d->n) {
        int k;
        for (k = 0; d->ord[k] != i; k++)
            ;
        for (; k + 1 < d->n; k++)
            d->ord[k] = d->ord[k + 1];
        for (k = d->n - 1; k > q->iOrder; k--)
            d->ord[k] = d->ord[k - 1];
        d->ord[k] = i;
        InvalidateRect(h, 0, FALSE);
    } else {
        RECT r;
        hd_rect(h, d, i, &r);
        if (cx != d->i[i].cx)           /* alles rechts davon             */
            r.right = 32000;
        InvalidateRect(h, &r, FALSE);
    }
    hd_note(h, HDN_ITEMCHANGEDA, i, 0, q);
    return TRUE;
}
/* Linie beim Ziehen, ueber das Elternfenster (die Liste) */
static void hd_line(HWND h, int x)
{
    HWND p = GetParent(h);
    HDC dc = GetDC(p);
    RECT r;
    POINT q;
    q.x = x;
    q.y = 0;
    MapWindowPoints(h, p, &q, 1);
    GetClientRect(p, &r);
    PatBlt(dc, q.x, 0, 1, r.bottom, DSTINVERT);
    ReleaseDC(p, dc);
}
static void hd_stop(HWND h, struct hd *d, int ok)
{
    HDITEMA q;
    int m = d->mode, i = d->hit;
    if (!m)
        return;
    d->mode = 0;
    if (GetCapture() == h)
        ReleaseCapture();
    if (m == 1) {
        int dn = d->down;
        d->down = 0;
        hd_draw(h, d, i);
        if (ok && dn)
            hd_note(h, HDN_ITEMCLICKA, i, 0, 0);
        return;
    }
    if (!FULL(h))
        hd_line(h, d->x);
    q.mask = HDI_WIDTH;
    q.cxy = ok ? d->x - d->x0 : d->down;
    if (q.cxy < 0)
        q.cxy = 0;
    if (!hd_note(h, HDN_ENDTRACKA, i, 0, &q) || FULL(h))
        hd_change(h, d, i, &q);
}
LRESULT CALLBACK HeadProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct hd *d = DATA(h);
    int i, k;
    UINT f;
    POINT p;
    RECT *r = (RECT *)l;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    p.x = (short)LOWORD(l);
    p.y = (short)HIWORD(l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->font = cc_font();
        break;
    case WM_NCDESTROY:
        for (i = 0; i < d->n; i++)
            cc_unset(d->i[i].t);
        cc_free(d->i);
        cc_free(d->ord);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_PAINT: {
        PAINTSTRUCT s;
        if (w) {
            hd_paint(h, d, (HDC)w);
            return 0;
        }
        hd_paint(h, d, BeginPaint(h, &s));
        EndPaint(h, &s);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_GETDLGCODE:
        return DLGC_WANTTAB | DLGC_WANTARROWS;
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;
    case WM_SIZE:
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT || (HWND)w != h)
            break;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        hd_hit(h, d, p, &f);
        SetCursor(LoadCursorA(0, f & (HHT_ONDIVIDER | HHT_ONDIVOPEN) ? IDC_SIZEWE : IDC_ARROW));
        return TRUE;
    case WM_LBUTTONDBLCLK:
        i = hd_hit(h, d, p, &f);
        if (i >= 0 && f == HHT_ONHEADER && (GetWindowLongA(h, GWL_STYLE) & HDS_BUTTONS))
            hd_note(h, HDN_ITEMDBLCLICKA, i, 0, 0);
        else if (i >= 0 && f != HHT_ONHEADER)
            hd_note(h, HDN_DIVIDERDBLCLICKA, i, 0, 0);
        return 0;
    case WM_LBUTTONDOWN:
        i = hd_hit(h, d, p, &f);
        if (i < 0 || d->mode)
            return 0;
        if (f == HHT_ONHEADER) {
            if (!(GetWindowLongA(h, GWL_STYLE) & HDS_BUTTONS))
                return 0;
            d->mode = d->down = 1;
            d->hit = i;
            SetCapture(h);
            hd_draw(h, d, i);
        } else {
            HDITEMA q;
            q.mask = HDI_WIDTH;
            q.cxy = d->i[i].cx;
            if (hd_note(h, HDN_BEGINTRACKA, i, 0, &q))
                return 0;
            d->mode = 2;
            d->hit = i;
            d->down = q.cxy;            /* alte Breite                    */
            d->x0 = hd_left(d, i);
            d->x = d->x0 + q.cxy;
            d->off = d->x - p.x;
            SetCapture(h);
            if (!FULL(h))
                hd_line(h, d->x);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (d->mode == 1) {
            k = hd_hit(h, d, p, &f) == d->hit;
            if (k != d->down) {
                d->down = k;
                hd_draw(h, d, d->hit);
            }
        } else if (d->mode == 2) {
            HDITEMA q;
            k = p.x + d->off < d->x0 ? d->x0 : p.x + d->off;
            if (k == d->x)
                return 0;
            q.mask = HDI_WIDTH;
            q.cxy = k - d->x0;
            if (FULL(h)) {
                d->x = k;
                hd_change(h, d, d->hit, &q);
                return 0;
            }
            if (hd_note(h, HDN_TRACKA, d->hit, 0, &q)) {
                hd_stop(h, d, 1);
                return 0;
            }
            hd_line(h, d->x);
            d->x = k;
            hd_line(h, k);
        }
        return 0;
    case WM_LBUTTONUP:
        hd_stop(h, d, 1);
        return 0;
    case WM_CAPTURECHANGED: case WM_CANCELMODE:
        hd_stop(h, d, 0);
        return 0;
    case WM_RBUTTONUP:
        cc_notify(GetParent(h), h, NM_RCLICK, 0);
        return 0;
    case HDM_GETITEMCOUNT:
        return d->n;
    case HDM_INSERTITEMA: {
        HDITEMA *q = (HDITEMA *)l;
        if (!q || !q->mask || (int)w < 0)
            return -1;
        i = (int)w > d->n ? d->n : w;
        if (d->n >= d->cap) {
            struct hi *a = cc_grow(d->i, (d->cap + 8) * sizeof(*a));
            int *b = a ? (d->i = a, cc_grow(d->ord, (d->cap + 8) * sizeof(int))) : 0;
            if (!b)
                return -1;
            d->ord = b;
            d->cap += 8;
        }
        for (k = d->n; k > i; k--)
            d->i[k] = d->i[k - 1];
        for (k = 0; k < d->n; k++)
            if (d->ord[k] >= i)
                d->ord[k]++;
        cc_zero(&d->i[i], sizeof(d->i[i]));
        hd_put(&d->i[i], q);
        w = (q->mask & HDI_ORDER) && q->iOrder >= 0 && q->iOrder <= d->n ? q->iOrder : i;
        for (k = d->n; k > (int)w; k--)
            d->ord[k] = d->ord[k - 1];
        d->ord[k] = i;
        d->n++;
        InvalidateRect(h, 0, FALSE);
        return i;
    }
    case HDM_DELETEITEM:
        i = w;
        if (i < 0 || i >= d->n)
            return FALSE;
        cc_unset(d->i[i].t);
        d->n--;
        for (k = i; k < d->n; k++)
            d->i[k] = d->i[k + 1];
        for (k = 0; d->ord[k] != i; k++)
            ;
        for (; k < d->n; k++)
            d->ord[k] = d->ord[k + 1];
        for (k = 0; k < d->n; k++)
            if (d->ord[k] > i)
                d->ord[k]--;
        InvalidateRect(h, 0, FALSE);
        return TRUE;
    case HDM_GETITEMA: {
        HDITEMA *q = (HDITEMA *)l;
        struct hi *z;
        if (!q || (int)w < 0 || (int)w >= d->n)
            return FALSE;
        z = &d->i[w];
        if (q->mask & HDI_WIDTH)  q->cxy = z->cx;
        if (q->mask & HDI_FORMAT) q->fmt = z->fmt;
        if (q->mask & HDI_LPARAM) q->lParam = z->lp;
        if (q->mask & HDI_BITMAP) q->hbm = z->bm;
        if (q->mask & HDI_IMAGE)  q->iImage = z->img;
        if (q->mask & HDI_ORDER) {
            for (k = 0; d->ord[k] != (int)w; k++)
                ;
            q->iOrder = k;
        }
        if ((q->mask & HDI_TEXT) && q->pszText)
            lstrcpynA(q->pszText, z->t ? z->t : "", q->cchTextMax);
        return TRUE;
    }
    case HDM_SETITEMA:
        return hd_change(h, d, w, (HDITEMA *)l);
    case HDM_LAYOUT: {
        HDLAYOUT *q = (HDLAYOUT *)l;
        WINDOWPOS *o = q->pwpos;
        o->hwnd = h;
        o->hwndInsertAfter = 0;
        o->x = q->prc->left;
        o->y = q->prc->top;
        o->cx = q->prc->right - q->prc->left;
        o->cy = GetWindowLongA(h, GWL_STYLE) & HDS_HIDDEN ? 0 : hd_height(h, d);
        o->flags = SWP_NOZORDER;
        q->prc->top += o->cy;
        return TRUE;
    }
    case HDM_HITTEST: {
        HDHITTESTINFO *q = (HDHITTESTINFO *)l;
        return q->iItem = hd_hit(h, d, q->pt, &q->flags);
    }
    case HDM_GETITEMRECT:
        return hd_rect(h, d, w, r);
    case HDM_SETIMAGELIST: {
        HIMAGELIST o = d->il;
        d->il = (HIMAGELIST)l;
        InvalidateRect(h, 0, FALSE);
        return (LRESULT)o;
    }
    case HDM_GETIMAGELIST:
        return (LRESULT)d->il;
    case HDM_ORDERTOINDEX:
        return (int)w >= 0 && (int)w < d->n ? d->ord[w] : (LRESULT)w;
    case HDM_GETORDERARRAY:
        for (i = 0; i < (int)w && i < d->n; i++)
            ((int *)l)[i] = d->ord[i];
        return TRUE;
    case HDM_SETORDERARRAY:
        if ((int)w != d->n)
            return FALSE;
        for (i = 0; i < d->n; i++) {    /* jede Nummer genau einmal       */
            for (k = 0; k < d->n && ((int *)l)[k] != i; k++)
                ;
            if (k == d->n)
                return FALSE;
        }
        for (i = 0; i < d->n; i++)
            d->ord[i] = ((int *)l)[i];
        InvalidateRect(h, 0, FALSE);
        return TRUE;
    }
    return DefWindowProcA(h, m, w, l);
}
