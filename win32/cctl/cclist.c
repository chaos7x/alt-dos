/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Liste "SysListView32" (win32/cctl/cc.h): Symbole, kleine
   Symbole, Liste und Tabelle; Mehrfachauswahl, Umbenennen, Sortieren,
   LVS_OWNERDATA, eigene Farben ueber NM_CUSTOMDRAW */
#include "cc.h"

struct sub { char *t; int img; };
struct li { char *t; int img, ind, ns, x, y; UINT st; LPARAM lp; struct sub *s; };
struct col { int fmt, cx, x, sub, img; };
struct lv {
    int n, cap, nc, ccap, nsel, foc, mark;
    struct li **i;
    u8 *od;                             /* LVS_OWNERDATA: Zustand je Zeile */
    struct col *c;
    HWND head, ed;
    HFONT font;
    HIMAGELIST il[3];
    COLORREF bk, fg, tbk;
    UINT cbm, ex, st;                   /* Rueckrufmaske, LVS_EX_*, Stil   */
    int th, rh, cw, sx, sy;             /* Schrift, Zeile, Listenspalte, Raster */
    int hh;                             /* Hoehe des Spaltenkopfs          */
    int quiet, redraw, fokus, edit, hset;
    int mode, mi, wasfoc;               /* Maus: 1 gedrueckt, 2 Rahmen     */
    POINT m0, m1;
    UINT mk;
    struct ccsb sb[2];
    struct ccfind find;
    char buf[264];
};
#define ST(h)   GetWindowLongA(h, GWL_STYLE)
#define TYP(d)  ((d)->st & LVS_TYPEMASK)
#define OWN(d)  ((d)->st & LVS_OWNERDATA)
#define TEXTFG(d) ((d)->fg == CLR_DEFAULT ? GetSysColor(COLOR_WINDOWTEXT) : (d)->fg)
#define KEEP    (LVIS_FOCUSED | LVIS_SELECTED)
#define MINSB(a, b) ((a) < (b) ? (a) : (b))
#define MAXSB(a, b) ((a) > (b) ? (a) : (b))

/* ---- Daten ------------------------------------------------------------------------------------ */
static LRESULT note(HWND h, UINT code, int i, int sub, UINT neu, UINT old, UINT ch, LPARAM lp)
{
    NMITEMACTIVATE n;
    struct lv *d = DATA(h);
    cc_zero(&n, sizeof(n));
    n.iItem = i;
    n.iSubItem = sub;
    n.uNewState = neu;
    n.uOldState = old;
    n.uChanged = ch;
    n.ptAction = d->m0;
    n.lParam = lp;
    return cc_notify(GetParent(h), h, code, &n.hdr);
}
static LPARAM param(struct lv *d, int i) { return OWN(d) || i < 0 || i >= d->n ? 0 : d->i[i]->lp; }
static void ask(HWND h, struct lv *d, NMLVDISPINFOA *q, int i, int sub, UINT mask)
{
    cc_zero(q, sizeof(*q));
    d->buf[0] = 0;
    q->item.mask = mask;
    q->item.iItem = i;
    q->item.iSubItem = sub;
    q->item.pszText = mask & LVIF_TEXT ? d->buf : 0;
    q->item.cchTextMax = mask & LVIF_TEXT ? 260 : 0;
    q->item.lParam = param(d, i);
    cc_notify(GetParent(h), h, LVN_GETDISPINFOA, &q->hdr);
}
static struct sub *subof(struct lv *d, int i, int sub)
{
    return !OWN(d) && sub > 0 && sub <= d->i[i]->ns ? &d->i[i]->s[sub - 1] : 0;
}
/* Text; gilt bis zum naechsten Aufruf */
static const char *text(HWND h, struct lv *d, int i, int sub)
{
    NMLVDISPINFOA q;
    const char *t = CC_CALLBACK;
    if (!OWN(d)) {
        struct sub *s = subof(d, i, sub);
        t = sub ? s ? s->t : 0 : d->i[i]->t;
    }
    if (t != CC_CALLBACK)
        return t ? t : "";
    ask(h, d, &q, i, sub, LVIF_TEXT);
    if (!q.item.pszText)
        return "";
    if ((q.item.mask & LVIF_DI_SETITEM) && !OWN(d)) {
        struct sub *s = subof(d, i, sub);
        if (s)
            cc_set(&s->t, q.item.pszText);
        else if (!sub)
            cc_set(&d->i[i]->t, q.item.pszText);
    }
    return q.item.pszText;
}
static int image(HWND h, struct lv *d, int i)
{
    NMLVDISPINFOA q;
    int v = OWN(d) ? I_IMAGECALLBACK : d->i[i]->img;
    if (v != I_IMAGECALLBACK)
        return v;
    ask(h, d, &q, i, 0, LVIF_IMAGE);
    if ((q.item.mask & LVIF_DI_SETITEM) && !OWN(d))
        d->i[i]->img = q.item.iImage;
    return q.item.iImage;
}
static UINT state(HWND h, struct lv *d, int i, UINT mask)
{
    UINT s = OWN(d) ? d->od[i] : d->i[i]->st;
    if (i == d->foc)
        s |= LVIS_FOCUSED;
    if (d->cbm & mask) {
        NMLVDISPINFOA q;
        ask(h, d, &q, i, 0, LVIF_STATE);
        s = (s & ~d->cbm) | (q.item.state & d->cbm);
    }
    return s & mask;
}
#define SEL(q, e) ((OWN(q) ? (q)->od[e] : (q)->i[e]->st) & LVIS_SELECTED)

/* ---- Masse ------------------------------------------------------------------------------------ */
static void metrics(HWND h, struct lv *d)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    TEXTMETRICA m;
    int x, y = 0, z = 0;
    GetTextMetricsA(dc, &m);
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    d->th = m.tmHeight;
    if (d->il[LVSIL_SMALL])
        ImageList_GetIconSize(d->il[LVSIL_SMALL], &x, &y);
    if (d->il[LVSIL_STATE])
        ImageList_GetIconSize(d->il[LVSIL_STATE], &x, &z);
    y = MAXSB(y, z);
    d->rh = MAXSB(d->th + 1, y) + 1;
}
static void iconsize(struct lv *d, int *x, int *y)
{
    HIMAGELIST l = d->il[TYP(d) == LVS_ICON ? LVSIL_NORMAL : LVSIL_SMALL];
    *x = *y = 0;
    if (l)
        ImageList_GetIconSize(l, x, y);
    else if (TYP(d) == LVS_ICON)
        *x = *y = 32;
}
static int statew(struct lv *d)
{
    int x = 0, y;
    if (d->il[LVSIL_STATE])
        ImageList_GetIconSize(d->il[LVSIL_STATE], &x, &y);
    return x;
}
static int textw(HWND h, struct lv *d, const char *t)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    int w = cc_width(dc, t);
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    return w;
}
static void view(HWND h, struct lv *d, RECT *r)
{
    GetClientRect(h, r);
    if (TYP(d) == LVS_REPORT)
        r->top += d->hh;
}
static int perpage(HWND h, struct lv *d)
{
    RECT r;
    int n;
    view(h, d, &r);
    if (TYP(d) == LVS_ICON || TYP(d) == LVS_SMALLICON)
        return d->n;
    n = (r.bottom - r.top) / d->rh;
    if (n < 1)
        n = 1;
    if (TYP(d) == LVS_LIST) {
        int c = r.right / d->cw;
        n *= c < 1 ? 1 : c;
    }
    return n;
}
static int rows(HWND h, struct lv *d)
{
    RECT r;
    int n;
    view(h, d, &r);
    n = r.bottom / d->rh;
    return n < 1 ? 1 : n;
}
static int colsum(struct lv *d)
{
    int i, w = 0;
    for (i = 0; i < d->nc; i++)
        w += d->c[i].cx;
    return w;
}
/* Breiten und Lagen der Spalten vom Kopf */
static void cols(struct lv *d)
{
    HDITEMA q;
    RECT r;
    int i;
    if (d->head)
        for (i = 0; i < d->nc; i++) {
            q.mask = HDI_WIDTH;
            if (!SendMessageA(d->head, HDM_GETITEMA, i, (LPARAM)&q))
                continue;
            d->c[i].cx = q.cxy;
            SendMessageA(d->head, HDM_GETITEMRECT, i, (LPARAM)&r);
            d->c[i].x = r.left;
        }
}
/* Zweizeilige Beschriftung: Breite und Hoehe */
static void label(HWND h, struct lv *d, int i, const char *t, SIZE *z)
{
    int w = textw(h, d, t);
    (void)i;
    z->cy = d->th;
    if (w > d->sx - 8 && !(d->st & LVS_NOLABELWRAP)) {
        HDC dc = GetDC(h);
        HGDIOBJ o = SelectObject(dc, d->font);
        RECT r;
        SetRect(&r, 0, 0, d->sx - 8, 1000);
        DrawTextA(dc, t, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_CENTER | DT_NOPREFIX);
        SelectObject(dc, o);
        ReleaseDC(h, dc);
        w = r.right;
        z->cy = r.bottom > 2 * d->th && i != d->foc ? 2 * d->th : r.bottom;
        if (w > d->sx - 8)
            w = d->sx - 8;
    }
    z->cx = w;
}
static int rect(HWND h, struct lv *d, int i, int code, RECT *r)
{
    int x, y, ix, iy, sw = statew(d), t = TYP(d), w, ind;
    RECT v, ic, la;
    SIZE z;
    if (i < 0 || i >= d->n)
        return 0;
    view(h, d, &v);
    iconsize(d, &ix, &iy);
    if (t == LVS_ICON) {
        x = OWN(d) ? 0 : d->i[i]->x - d->sb[0].pos;
        y = OWN(d) ? 0 : d->i[i]->y - d->sb[1].pos;
        SetRect(&ic, x, y, x + ix, y + iy);
        InflateRect(&ic, 0, 2);
        label(h, d, i, text(h, d, i, 0), &z);
        w = z.cx + 4;
        SetRect(&la, x + ix / 2 - w / 2, y + iy + 2, x + ix / 2 - w / 2 + w, y + iy + 2 + z.cy + 2);
    } else {
        if (t == LVS_REPORT) {
            x = -d->sb[0].pos + (d->nc ? d->c[0].x : 0);
            y = v.top + (i - d->sb[1].pos) * d->rh;
        } else if (t == LVS_LIST) {
            w = rows(h, d);
            x = (i / w - d->sb[0].pos) * d->cw;
            y = i % w * d->rh;
        } else {
            x = OWN(d) ? 0 : d->i[i]->x - d->sb[0].pos;
            y = OWN(d) ? 0 : d->i[i]->y - d->sb[1].pos;
        }
        ind = t == LVS_REPORT && !OWN(d) ? d->i[i]->ind * ix : 0;
        SetRect(&ic, x + sw + ind + (t == LVS_REPORT && ix ? 2 : 0), y, 0, y + d->rh);
        ic.right = ic.left + ix;
        SetRect(&la, ic.right, y, 0, y + d->rh);
        if (t == LVS_REPORT)
            la.right = x + (d->nc ? d->c[0].cx : 0);
        else {
            la.right = la.left + textw(h, d, text(h, d, i, 0)) + 4 + (ix ? 2 : 0);
            if (t == LVS_LIST && la.right > x + d->cw)
                la.right = x + d->cw;
        }
        if (la.right < la.left)
            la.right = la.left;
    }
    if (code == LVIR_ICON)
        *r = ic;
    else if (code == LVIR_LABEL)
        *r = la;
    else {
        UnionRect(r, &ic, &la);
        if (IsRectEmpty(&ic) && t != LVS_ICON)
            *r = la;
        if (code == LVIR_BOUNDS && t == LVS_REPORT) {
            r->left = -d->sb[0].pos;
            r->right = r->left + colsum(d);
        } else if (code == LVIR_BOUNDS && sw)
            r->left -= sw;
        if (t == LVS_REPORT && code == LVIR_SELECTBOUNDS && (d->ex & LVS_EX_FULLROWSELECT))
            r->right = colsum(d) - d->sb[0].pos;
    }
    return 1;
}
static void inval(HWND h, struct lv *d, int i)
{
    RECT r, v;
    if (d->quiet || !rect(h, d, i, LVIR_BOUNDS, &r))
        return;
    if (TYP(d) == LVS_ICON)
        InflateRect(&r, 1, d->th * 2);
    view(h, d, &v);
    if (IntersectRect(&r, &r, &v))
        InvalidateRect(h, &r, TYP(d) != LVS_REPORT);
}

/* ---- Lage und Rollen --------------------------------------------------------------------------- */
static void bars(HWND h, struct lv *d)
{
    RECT r, c;
    int k, ph = 0, pv = 0, i, x = 0, y = 0;
    if (d->quiet)
        return;
    if (d->st & LVS_NOSCROLL)
        return;
    for (k = 0; k < 3; k++) {           /* der eine Balken kann den anderen noetig machen */
        view(h, d, &r);
        if (TYP(d) == LVS_REPORT) {
            x = cc_sbset(h, SB_HORZ, &d->sb[0], colsum(d), r.right);
            view(h, d, &r);
            y = cc_sbset(h, SB_VERT, &d->sb[1], d->n, MAXSB((r.bottom - r.top) / d->rh, 1));
        } else if (TYP(d) == LVS_LIST) {
            i = rows(h, d);
            x = cc_sbset(h, SB_HORZ, &d->sb[0], (d->n + i - 1) / i, MAXSB(r.right / d->cw, 1));
            y = cc_sbset(h, SB_VERT, &d->sb[1], 0, 1);
        } else {
            for (i = 0; !OWN(d) && !k && i < d->n; i++) {
                int w = d->i[i]->x + (TYP(d) == LVS_ICON ? d->sx * 3 / 4 : d->cw);
                int z = d->i[i]->y + (TYP(d) == LVS_ICON ? d->sy - 4 : d->rh);
                if (w > ph) ph = w;
                if (z > pv) pv = z;
            }
            x = cc_sbset(h, SB_HORZ, &d->sb[0], ph, r.right);
            view(h, d, &r);
            y = cc_sbset(h, SB_VERT, &d->sb[1], pv, r.bottom);
        }
        view(h, d, &c);
        if (EqualRect(&r, &c))
            break;
    }
    if (x || y)
        InvalidateRect(h, 0, TRUE);
}
static void headpos(HWND h, struct lv *d)
{
    HDLAYOUT q;
    WINDOWPOS w;
    RECT r;
    d->hh = 0;
    if (!d->head)
        return;
    if (TYP(d) != LVS_REPORT || (d->st & LVS_NOCOLUMNHEADER)) {
        ShowWindow(d->head, SW_HIDE);
        return;
    }
    GetClientRect(h, &r);
    q.prc = &r;
    q.pwpos = &w;
    SendMessageA(d->head, HDM_LAYOUT, 0, (LPARAM)&q);
    SetWindowPos(d->head, HWND_TOP, -d->sb[0].pos, 0, w.cx + d->sb[0].pos, w.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    d->hh = w.cy;
}
static void grid(HWND h, struct lv *d, int k, int *x, int *y)
{
    RECT r;
    int cx = TYP(d) == LVS_ICON ? d->sx : d->cw, cy = TYP(d) == LVS_ICON ? d->sy : d->rh, n, ix, iy;
    GetClientRect(h, &r);
    iconsize(d, &ix, &iy);
    if (d->st & LVS_ALIGNLEFT) {
        n = MAXSB(r.bottom / cy, 1);
        *x = k / n * cx, *y = k % n * cy;
    } else {
        n = MAXSB(r.right / cx, 1);
        *x = k % n * cx, *y = k / n * cy;
    }
    if (TYP(d) == LVS_ICON)
        *x += (cx - ix) / 2, *y += 2;
}
static void arrange(HWND h, struct lv *d)
{
    int i;
    if (OWN(d) || TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST)
        return;
    d->sb[0].pos = d->sb[1].pos = 0;
    for (i = 0; i < d->n; i++)
        grid(h, d, i, &d->i[i]->x, &d->i[i]->y);
}
/* Spaltenbreite der Listenansicht waechst mit dem laengsten Text */
static void widen(HWND h, struct lv *d, int i)
{
    int w, x, y;
    if (TYP(d) != LVS_LIST && TYP(d) != LVS_SMALLICON)
        return;
    iconsize(d, &x, &y);
    w = textw(h, d, text(h, d, i, 0)) + x + statew(d) + 10;
    if (w > d->cw)
        d->cw = w;
}
static void relayout(HWND h, struct lv *d)
{
    int i;
    d->cw = 16;
    if (!OWN(d))
        for (i = 0; i < d->n; i++)
            widen(h, d, i);
    if (d->cw == 16)
        d->cw = 96;
    metrics(h, d);
    arrange(h, d);
    headpos(h, d);
    bars(h, d);
    InvalidateRect(h, 0, TRUE);
}
static void scroll(HWND h, struct lv *d, int bar, int pos)
{
    RECT r;
    int o = d->sb[bar].pos, dx = 0, dy = 0;
    cc_sbpos(h, bar ? SB_VERT : SB_HORZ, &d->sb[bar], pos);
    o -= d->sb[bar].pos;
    if (!o)
        return;
    if (bar)
        dy = TYP(d) == LVS_REPORT ? o * d->rh : o;
    else
        dx = TYP(d) == LVS_LIST ? o * d->cw : o;
    view(h, d, &r);
    if (dx && d->hh) {
        headpos(h, d);
        UpdateWindow(d->head);
    }
    if (dx <= -r.right || dx >= r.right || dy <= -r.bottom || dy >= r.bottom)
        InvalidateRect(h, &r, TRUE);    /* ScrollWindow rechnet mit 16 Bit */
    else
        ScrollWindow(h, dx, dy, &r, &r);
    UpdateWindow(h);
}
static void ensure(HWND h, struct lv *d, int i, int part)
{
    RECT r, v;
    int p, n;
    if (i < 0 || i >= d->n)
        return;
    if (TYP(d) == LVS_REPORT) {
        n = d->sb[1].page;
        p = d->sb[1].pos;
        if (i < p)
            scroll(h, d, 1, i);
        else if (i >= p + n)
            scroll(h, d, 1, i - n + 1);
        return;
    }
    if (TYP(d) == LVS_LIST) {
        n = i / rows(h, d);
        p = d->sb[0].pos;
        if (n < p)
            scroll(h, d, 0, n);
        else if (n >= p + d->sb[0].page)
            scroll(h, d, 0, n - d->sb[0].page + 1);
        return;
    }
    rect(h, d, i, LVIR_BOUNDS, &r);
    view(h, d, &v);
    if (part && r.bottom > 0 && r.top < v.bottom && r.right > 0 && r.left < v.right)
        return;
    if (r.top < 0)
        scroll(h, d, 1, d->sb[1].pos + r.top - 2);
    else if (r.bottom > v.bottom)
        scroll(h, d, 1, d->sb[1].pos + r.bottom - v.bottom);
    if (r.left < 0)
        scroll(h, d, 0, d->sb[0].pos + r.left - 2);
    else if (r.right > v.right)
        scroll(h, d, 0, d->sb[0].pos + r.right - v.right);
}

/* ---- Zustand ----------------------------------------------------------------------------------- */
static BOOL set1(HWND h, struct lv *d, int i, UINT neu, UINT mask)
{
    UINT o = state(h, d, i, ~0U & ~d->cbm), n = (o & ~mask) | (neu & mask);
    int f;
    if (o == n)
        return TRUE;
    if (note(h, LVN_ITEMCHANGING, i, 0, n, o, LVIF_STATE, param(d, i)))
        return FALSE;
    if ((n & ~o & LVIS_FOCUSED) && (f = d->foc) >= 0 && f != i) {
        UINT z = state(h, d, f, ~0U & ~d->cbm);
        note(h, LVN_ITEMCHANGING, f, 0, z & ~LVIS_FOCUSED, z, LVIF_STATE, param(d, f));
        d->foc = -1;
        note(h, LVN_ITEMCHANGED, f, 0, z & ~LVIS_FOCUSED, z, LVIF_STATE, param(d, f));
        inval(h, d, f);
    }
    if (n & LVIS_FOCUSED)
        d->foc = i;
    else if (o & LVIS_FOCUSED)
        d->foc = -1;
    d->nsel += ((n & LVIS_SELECTED) != 0) - ((o & LVIS_SELECTED) != 0);
    if (OWN(d))
        d->od[i] = (u8)(n & ~LVIS_FOCUSED);
    else
        d->i[i]->st = n & ~LVIS_FOCUSED;
    inval(h, d, i);
    note(h, LVN_ITEMCHANGED, i, 0, n, o, LVIF_STATE, param(d, i));
    return TRUE;
}
/* alle ausser keep abwaehlen */
static void clear(HWND h, struct lv *d, int keep)
{
    int i;
    for (i = 0; d->nsel > (keep >= 0 && keep < d->n && SEL(d, keep) ? 1 : 0) && i < d->n; i++)
        if (i != keep && SEL(d, i))
            set1(h, d, i, 0, LVIS_SELECTED);
}
/* vom Programm: LVN_ITEMCHANGING auch, wenn alles bleibt, wie es ist */
static BOOL set2(HWND h, struct lv *d, int i, UINT neu, UINT mask)
{
    UINT o = state(h, d, i, ~0U & ~d->cbm);
    if (((o ^ neu) & mask) == 0) {
        note(h, LVN_ITEMCHANGING, i, 0, o, o, LVIF_STATE, param(d, i));
        return TRUE;
    }
    return set1(h, d, i, neu, mask);
}
static BOOL setstate(HWND h, struct lv *d, int i, UINT neu, UINT mask)
{
    BOOL r = TRUE;
    if (i == -1) {
        mask &= ~((d->st & LVS_SINGLESEL) && (neu & LVIS_SELECTED) ? LVIS_SELECTED : 0);
        for (i = 0; i < d->n; i++)
            r &= set2(h, d, i, neu, mask & ~(neu & LVIS_FOCUSED));
        return r;
    }
    if (i < 0 || i >= d->n)
        return FALSE;
    if ((d->st & LVS_SINGLESEL) && (neu & mask & LVIS_SELECTED))
        clear(h, d, i);
    return set2(h, d, i, neu, mask);
}
static void range(HWND h, struct lv *d, int a, int b, int keep)
{
    int i;
    if (a < 0)
        a = b;
    if (a > b)
        i = a, a = b, b = i;
    for (i = 0; i < d->n; i++)
        if (i >= a && i <= b)
            set1(h, d, i, LVIS_SELECTED, LVIS_SELECTED);
        else if (!keep && SEL(d, i))
            set1(h, d, i, 0, LVIS_SELECTED);
}
/* i bekommt den Fokus, durch Taste oder Maus */
static void go(HWND h, struct lv *d, int i, int sh, int ct)
{
    if (i < 0 || i >= d->n)
        return;
    if (d->st & LVS_SINGLESEL)
        sh = 0;
    if (sh) {
        range(h, d, d->mark >= 0 ? d->mark : d->foc, i, ct);
        set1(h, d, i, LVIS_FOCUSED, LVIS_FOCUSED);
    } else if (ct && !(d->st & LVS_SINGLESEL))
        set1(h, d, i, LVIS_FOCUSED, LVIS_FOCUSED);
    else {
        clear(h, d, i);
        set1(h, d, i, KEEP, KEEP);
        d->mark = i;
    }
    ensure(h, d, i, 0);
}
static int nextitem(HWND h, struct lv *d, int i, UINT fl)
{
    UINT s = (fl & LVNI_FOCUSED ? LVIS_FOCUSED : 0) | (fl & LVNI_SELECTED ? LVIS_SELECTED : 0) |
             (fl & LVNI_CUT ? LVIS_CUT : 0) | (fl & LVNI_DROPHILITED ? LVIS_DROPHILITED : 0);
    int step = 1, r, t = TYP(d);
    if (i < -1 || i >= d->n)
        return -1;
    if (fl & (LVNI_ABOVE | LVNI_BELOW | LVNI_TOLEFT | LVNI_TORIGHT)) {
        if (t == LVS_REPORT)
            step = fl & LVNI_ABOVE ? -1 : fl & LVNI_BELOW ? 1 : 0;
        else if (t == LVS_LIST) {
            r = rows(h, d);
            step = fl & LVNI_ABOVE ? -1 : fl & LVNI_BELOW ? 1 : fl & LVNI_TOLEFT ? -r : r;
        } else {                        /* naechstes in dieser Richtung   */
            int k, best = -1, bd = 0;
            if (i < 0 || OWN(d))
                return -1;
            for (k = 0; k < d->n; k++) {
                int dx = d->i[k]->x - d->i[i]->x, dy = d->i[k]->y - d->i[i]->y, a, b, v;
                if (fl & (LVNI_ABOVE | LVNI_BELOW))
                    a = fl & LVNI_ABOVE ? -dy : dy, b = dx < 0 ? -dx : dx, r = d->sx;
                else
                    a = fl & LVNI_TOLEFT ? -dx : dx, b = dy < 0 ? -dy : dy, r = t == LVS_ICON ? d->sy : d->rh;
                if (k == i || a <= 0 || b >= r || (s && state(h, d, k, s) != s))
                    continue;
                v = a * 4 + b;
                if (best < 0 || v < bd)
                    best = k, bd = v;
            }
            return best;
        }
        if (!step)
            return -1;
    }
    if (s == LVIS_FOCUSED && step == 1)
        return d->foc > i ? d->foc : -1;
    for (i += step; i >= 0 && i < d->n; i += step)
        if (!s || state(h, d, i, s) == s)
            return i;
    return -1;
}

/* ---- Eintraege --------------------------------------------------------------------------------- */
static BOOL put(HWND h, struct lv *d, struct li *p, const LVITEMA *q, int neu)
{
    (void)h;
    if (q->iSubItem) {
        struct sub *s;
        if (q->iSubItem < 0 || (d->nc && q->iSubItem >= d->nc))
            return FALSE;
        if (q->iSubItem > p->ns) {
            if ((s = cc_grow(p->s, q->iSubItem * sizeof(*s))) == 0)
                return FALSE;
            p->s = s;
            p->ns = q->iSubItem;
        }
        s = &p->s[q->iSubItem - 1];
        if (q->mask & LVIF_TEXT)
            cc_set(&s->t, q->pszText);
        if (q->mask & LVIF_IMAGE)
            s->img = q->iImage;
        return TRUE;
    }
    if (q->mask & LVIF_TEXT)
        cc_set(&p->t, q->pszText);
    if (q->mask & LVIF_IMAGE)
        p->img = q->iImage;
    else if (neu)
        p->img = -2;
    if (q->mask & LVIF_PARAM)
        p->lp = q->lParam;
    if (q->mask & LVIF_INDENT)
        p->ind = q->iIndent;
    return TRUE;
}
static void drop(struct li *p)
{
    int k;
    for (k = 0; k < p->ns; k++)
        cc_unset(p->s[k].t);
    cc_free(p->s);
    cc_unset(p->t);
    cc_free(p);
}
static int insert(HWND h, struct lv *d, const LVITEMA *q)
{
    struct li *p, **a;
    int i, k;
    if (!q || q->iSubItem || q->iItem < 0 || OWN(d) || (p = cc_alloc(sizeof(*p))) == 0)
        return -1;
    if (d->n >= d->cap) {
        k = d->cap + 16 + d->cap / 2;
        if ((a = cc_grow(d->i, k * sizeof(*a))) == 0) {
            cc_free(p);
            return -1;
        }
        d->i = a;
        d->cap = k;
    }
    put(h, d, p, q, 1);
    i = q->iItem > d->n ? d->n : q->iItem;
    if ((d->st & (LVS_SORTASCENDING | LVS_SORTDESCENDING)) && (q->mask & LVIF_TEXT) && q->pszText &&
        q->pszText != CC_CALLBACK) {
        int lo = 0, hi = d->n, s = d->st & LVS_SORTASCENDING ? 1 : -1;
        while (lo < hi) {
            i = (lo + hi) / 2;
            if (lstrcmpiA(text(h, d, i, 0), q->pszText) * s <= 0)
                lo = i + 1;
            else
                hi = i;
        }
        i = lo;
    }
    for (k = d->n; k > i; k--)
        d->i[k] = d->i[k - 1];
    d->i[i] = p;
    d->n++;
    if (d->foc >= i) d->foc++;
    if (d->mark >= i) d->mark++;
    if (TYP(d) == LVS_LIST || TYP(d) == LVS_SMALLICON) {
        k = d->cw;
        widen(h, d, i);
        if (k != d->cw)
            InvalidateRect(h, 0, TRUE);
        if (k != d->cw && TYP(d) == LVS_SMALLICON)
            arrange(h, d);
    }
    if (TYP(d) == LVS_ICON || TYP(d) == LVS_SMALLICON) {
        if ((d->st & LVS_AUTOARRANGE) && i < d->n - 1)
            arrange(h, d);
        else
            grid(h, d, d->n - 1, &p->x, &p->y);
    }
    note(h, LVN_INSERTITEM, i, 0, 0, 0, 0, p->lp);
    if (q->mask & LVIF_STATE)
        setstate(h, d, i, q->state, q->stateMask);
    if ((d->ex & LVS_EX_CHECKBOXES) && !(p->st & LVIS_STATEIMAGEMASK))
        set1(h, d, i, INDEXTOSTATEIMAGEMASK(1), LVIS_STATEIMAGEMASK);
    bars(h, d);
    if (TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST) {
        RECT r, v;                      /* ab hier alles eins weiter      */
        view(h, d, &v);
        if (TYP(d) == LVS_REPORT && rect(h, d, i, LVIR_BOUNDS, &r) && r.top > v.top)
            v.top = r.top;
        if (v.top < v.bottom && !d->quiet)
            InvalidateRect(h, &v, FALSE);
    } else if ((d->st & LVS_AUTOARRANGE) && i < d->n - 1)
        InvalidateRect(h, 0, TRUE);
    else
        inval(h, d, i);
    return i;
}
static void endedit(HWND h, struct lv *d, int ok);
static BOOL delitem(HWND h, struct lv *d, int i)
{
    struct li *p;
    int k, f = i == d->foc;
    if (i < 0 || i >= d->n)
        return FALSE;
    endedit(h, d, 0);
    set2(h, d, i, 0, KEEP);
    note(h, LVN_DELETEITEM, i, 0, 0, 0, 0, param(d, i));
    inval(h, d, i);
    p = OWN(d) ? 0 : d->i[i];
    d->n--;
    for (k = i; k < d->n; k++)
        if (p)
            d->i[k] = d->i[k + 1];
        else
            d->od[k] = d->od[k + 1];
    if (p)
        drop(p);
    if (d->foc > i) d->foc--;
    if (d->mark > i) d->mark--;
    else if (d->mark == i) d->mark = -1;
    if (f && d->n)
        set1(h, d, i < d->n ? i : d->n - 1, LVIS_FOCUSED, LVIS_FOCUSED);
    if (TYP(d) == LVS_ICON || TYP(d) == LVS_SMALLICON) {
        if (d->st & LVS_AUTOARRANGE)
            arrange(h, d);
    }
    bars(h, d);
    if (!d->quiet)
        InvalidateRect(h, 0, TYP(d) != LVS_REPORT);
    return TRUE;
}
static BOOL delall(HWND h, struct lv *d)
{
    int k, still;
    endedit(h, d, 0);
    still = note(h, LVN_DELETEALLITEMS, -1, 0, 0, 0, 0, 0) != 0;
    d->foc = d->mark = -1;
    d->nsel = 0;
    if (OWN(d))                         /* virtuell: keine Meldung je Zeile */
        d->n = 0;
    while (d->n) {
        k = d->n - 1;
        if (!still)
            note(h, LVN_DELETEITEM, k, 0, 0, 0, 0, param(d, k));
        d->n = k;
        drop(d->i[k]);
    }
    d->sb[0].pos = TYP(d) == LVS_REPORT ? d->sb[0].pos : 0;
    d->sb[1].pos = 0;
    bars(h, d);
    InvalidateRect(h, 0, TRUE);
    return TRUE;
}
static BOOL setitem(HWND h, struct lv *d, const LVITEMA *q)
{
    struct li *p;
    UINT ch = 0;
    if (!q || q->iItem < 0 || q->iItem >= d->n)
        return FALSE;
    if (OWN(d))
        return FALSE;
    p = d->i[q->iItem];
    if (q->iSubItem) {
        if (q->mask & (LVIF_TEXT | LVIF_IMAGE)) {
            struct sub *s = subof(d, q->iItem, q->iSubItem);
            if ((q->mask & LVIF_TEXT) && !(s && s->t && s->t != CC_CALLBACK && q->pszText && q->pszText != CC_CALLBACK &&
                                           !lstrcmpA(s->t, q->pszText)))
                ch |= LVIF_TEXT;
            if ((q->mask & LVIF_IMAGE) && !(s && s->img == q->iImage))
                ch |= LVIF_IMAGE;
        }
    } else {
        if ((q->mask & LVIF_TEXT) && !(p->t && p->t != CC_CALLBACK && q->pszText && q->pszText != CC_CALLBACK &&
                                       !lstrcmpA(p->t, q->pszText)))
            ch |= LVIF_TEXT;
        if ((q->mask & LVIF_IMAGE) && p->img != q->iImage)
            ch |= LVIF_IMAGE;
        if ((q->mask & LVIF_PARAM) && p->lp != q->lParam)
            ch |= LVIF_PARAM;
        if ((q->mask & LVIF_INDENT) && p->ind != q->iIndent)
            ch |= LVIF_INDENT;
        if (q->mask & LVIF_STATE)
            setstate(h, d, q->iItem, q->state, q->stateMask);
    }
    if (!ch)
        return TRUE;
    if (q->iSubItem) {                  /* Zellen ohne Meldung            */
        if (!put(h, d, p, q, 0))
            return FALSE;
        inval(h, d, q->iItem);
        return TRUE;
    }
    if (note(h, LVN_ITEMCHANGING, q->iItem, q->iSubItem, 0, 0, ch, p->lp))
        return FALSE;
    inval(h, d, q->iItem);
    if (!put(h, d, p, q, 0))
        return FALSE;
    if (!q->iSubItem && (ch & LVIF_TEXT)) {
        int o = d->cw;
        widen(h, d, q->iItem);
        if (o != d->cw) {
            arrange(h, d);
            bars(h, d);
            InvalidateRect(h, 0, TRUE);
        }
    }
    inval(h, d, q->iItem);
    note(h, LVN_ITEMCHANGED, q->iItem, q->iSubItem, 0, 0, ch, p->lp);
    return TRUE;
}
static BOOL getitem(HWND h, struct lv *d, LVITEMA *q)
{
    int i = q ? q->iItem : -1;
    struct li *p;
    if (i < 0 || i >= d->n || q->iSubItem < 0)
        return FALSE;
    p = OWN(d) ? 0 : d->i[i];
    if (q->mask & LVIF_TEXT) {
        if (q->pszText && q->pszText != CC_CALLBACK && q->cchTextMax > 0)
            lstrcpynA(q->pszText, text(h, d, i, q->iSubItem), q->cchTextMax);
    }
    if (q->mask & LVIF_IMAGE) {
        struct sub *s = subof(d, i, q->iSubItem);
        q->iImage = q->iSubItem ? s ? s->img : 0 : image(h, d, i);
        if (q->iImage == -2)
            q->iImage = 0;
    }
    if (q->mask & LVIF_PARAM)
        q->lParam = param(d, i);
    if (q->mask & LVIF_STATE)
        q->state = q->iSubItem ? 0 : state(h, d, i, q->stateMask);
    if (q->mask & LVIF_INDENT)
        q->iIndent = p ? p->ind : 0;
    return TRUE;
}
static int find(HWND h, struct lv *d, int i, const LVFINDINFOA *f)
{
    int k, n = d->n, wrap = (f->flags & LVFI_WRAP) != 0;
    if (OWN(d)) {
        NMLVFINDITEMA q;
        cc_zero(&q, sizeof(q));
        q.iStart = i + 1;
        q.lvfi = *f;
        return cc_notify(GetParent(h), h, LVN_ODFINDITEMA, &q.hdr);
    }
    if (f->flags & LVFI_NEARESTXY) {
        int best = -1, bd = 0, dx, dy;
        for (k = 0; k < n; k++) {
            dx = d->i[k]->x - f->pt.x;
            dy = d->i[k]->y - f->pt.y;
            if (f->vkDirection == VK_LEFT ? dx >= 0 : f->vkDirection == VK_RIGHT ? dx <= 0 :
                f->vkDirection == VK_UP ? dy >= 0 : dy <= 0)
                continue;
            dx = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (best < 0 || dx < bd)
                best = k, bd = dx;
        }
        return best;
    }
    if (i < -1)
        i = -1;
    for (k = i + 1; ; k++) {
        if (k >= n) {
            if (!wrap)
                return -1;
            wrap = 0;
            n = i + 1 < n ? i + 1 : n;
            k = 0;
            if (!n)
                return -1;
        }
        if (f->flags & LVFI_PARAM) {
            if (d->i[k]->lp == f->lParam)
                return k;
        } else if ((f->flags & (LVFI_STRING | LVFI_PARTIAL)) && f->psz &&
                   (f->flags & LVFI_PARTIAL ? cc_prefix(f->psz, text(h, d, k, 0)) :
                                              !lstrcmpiA(f->psz, text(h, d, k, 0))))
            return k;
    }
}
struct srt { PFNLVCOMPARE f; LPARAM l; };
static int scmp(void *a, void *b, void *c)
{
    struct srt *s = c;
    return s->f(((struct li *)a)->lp, ((struct li *)b)->lp, s->l);
}
/* LVM_SORTITEMSEX nennt Nummern: Zeiger in ein Feld der alten Reihenfolge */
struct pair { int i; struct li *p; };
static int pcmp(void *a, void *b, void *c)
{
    struct srt *s = c;
    return s->f(((struct pair *)a)->i, ((struct pair *)b)->i, s->l);
}
static BOOL sort(HWND h, struct lv *d, PFNLVCOMPARE f, LPARAM l, int ex)
{
    struct srt s;
    struct li *fo = d->foc >= 0 && !OWN(d) ? d->i[d->foc] : 0;
    int k;
    if (OWN(d) || !f)
        return FALSE;
    endedit(h, d, 0);
    s.f = f, s.l = l;
    if (ex) {
        struct pair *p = cc_alloc(d->n * sizeof(*p) + 4), **a = cc_alloc(d->n * sizeof(*a) + 4);
        if (p && a) {
            for (k = 0; k < d->n; k++)
                p[k].i = k, p[k].p = d->i[k], a[k] = &p[k];
            cc_sort((void **)a, d->n, pcmp, &s);
            for (k = 0; k < d->n; k++)
                d->i[k] = a[k]->p;
        }
        cc_free(p);
        cc_free(a);
    } else
        cc_sort((void **)d->i, d->n, scmp, &s);
    if (fo)
        for (k = 0; k < d->n; k++)
            if (d->i[k] == fo)
                d->foc = k;
    d->mark = d->foc;
    arrange(h, d);
    bars(h, d);
    InvalidateRect(h, 0, TRUE);
    return TRUE;
}

/* ---- Spalten ----------------------------------------------------------------------------------- */
static void mkhead(HWND h, struct lv *d)
{
    if (d->head)
        return;
    d->head = CreateWindowExA(0, WC_HEADERA, "", WS_CHILD | HDS_HORZ | (d->st & LVS_NOSORTHEADER ? 0 : HDS_BUTTONS),
                              0, 0, 0, 0, h, 0, cc_inst, 0);
    SendMessageA(d->head, WM_SETFONT, (WPARAM)d->font, 0);
    if (d->il[LVSIL_SMALL])
        SendMessageA(d->head, HDM_SETIMAGELIST, 0, (LPARAM)d->il[LVSIL_SMALL]);
}
static void hdi(const LVCOLUMNA *q, HDITEMA *p, int i)
{
    p->mask = 0;
    if (q->mask & LVCF_FMT) {
        p->mask |= HDI_FORMAT;
        p->fmt = (i ? q->fmt & 3 : 0) | HDF_STRING | (q->fmt & LVCFMT_IMAGE ? HDF_IMAGE : 0) |
                 (q->fmt & LVCFMT_BITMAP_ON_RIGHT ? HDF_BITMAP_ON_RIGHT : 0);
    }
    if (q->mask & LVCF_WIDTH) {
        p->mask |= HDI_WIDTH;
        p->cxy = q->cx;
    }
    if (q->mask & LVCF_TEXT) {
        p->mask |= HDI_TEXT;
        p->pszText = q->pszText;
        p->cchTextMax = q->cchTextMax;
    }
    if (q->mask & LVCF_IMAGE) {
        p->mask |= HDI_IMAGE;
        p->iImage = q->iImage;
    }
    if (q->mask & LVCF_ORDER) {
        p->mask |= HDI_ORDER;
        p->iOrder = q->iOrder;
    }
}
static int inscol(HWND h, struct lv *d, int i, const LVCOLUMNA *q)
{
    HDITEMA p;
    int k, z;
    if (!q || i < 0)
        return -1;
    if (i > d->nc)
        i = d->nc;
    if (d->nc >= d->ccap) {
        struct col *c = cc_grow(d->c, (d->ccap + 8) * sizeof(*c));
        if (!c)
            return -1;
        d->c = c;
        d->ccap += 8;
    }
    mkhead(h, d);
    hdi(q, &p, i);
    if (!(p.mask & HDI_FORMAT))
        p.mask |= HDI_FORMAT, p.fmt = HDF_STRING;
    if (!(p.mask & HDI_WIDTH))
        p.mask |= HDI_WIDTH, p.cxy = 10;
    if (SendMessageA(d->head, HDM_INSERTITEMA, i, (LPARAM)&p) < 0)
        return -1;
    for (k = d->nc; k > i; k--)
        d->c[k] = d->c[k - 1];
    d->nc++;
    cc_zero(&d->c[i], sizeof(*d->c));
    d->c[i].fmt = q->mask & LVCF_FMT ? q->fmt : 0;
    if (!i)
        d->c[i].fmt &= ~3;
    d->c[i].sub = q->mask & LVCF_SUBITEM ? q->iSubItem : i;
    if (d->nc > 1 && !OWN(d))           /* Texte rechts davon mitnehmen   */
        for (k = 0; k < d->n; k++) {
            struct li *e = d->i[k];
            struct sub *s;
            if (i > e->ns || (!i && !e->t) || (s = cc_grow(e->s, (e->ns + 1) * sizeof(*s))) == 0)
                continue;
            e->s = s;
            for (z = e->ns++; z >= i && z > 0; z--)
                s[z] = s[z - 1];
            if (i) {
                s[i - 1].t = 0;
                s[i - 1].img = 0;
            } else {
                s[0].t = e->t;
                s[0].img = 0;
                e->t = 0;
            }
        }
    cols(d);
    headpos(h, d);
    bars(h, d);
    InvalidateRect(h, 0, FALSE);
    return i;
}
static BOOL delcol(HWND h, struct lv *d, int i)
{
    int k, z;
    if (i < 0 || i >= d->nc)
        return FALSE;
    SendMessageA(d->head, HDM_DELETEITEM, i, 0);
    d->nc--;
    for (k = i; k < d->nc; k++)
        d->c[k] = d->c[k + 1];
    for (k = 0; !OWN(d) && k < d->n; k++) {
        struct li *e = d->i[k];
        if (!i && e->ns) {              /* erste Spalte: die zweite rueckt nach */
            cc_unset(e->t);
            e->t = e->s[0].t;
            e->s[0].t = 0;
        }
        z = i ? i - 1 : 0;
        if (z >= e->ns)
            continue;
        cc_unset(e->s[z].t);
        for (e->ns--; z < e->ns; z++)
            e->s[z] = e->s[z + 1];
    }
    cols(d);
    bars(h, d);
    InvalidateRect(h, 0, TRUE);
    return TRUE;
}
/* vom Programm: HDN_ITEMCHANGING/ED nicht an das Programm weiter */
static BOOL headset(struct lv *d, int i, HDITEMA *q)
{
    BOOL r;
    d->hset = 1;
    r = SendMessageA(d->head, HDM_SETITEMA, i, (LPARAM)q);
    d->hset = 0;
    return r;
}
static BOOL colw(HWND h, struct lv *d, int i, int w)
{
    HDITEMA q;
    int k, z, x, y;
    if (TYP(d) == LVS_LIST || TYP(d) == LVS_SMALLICON) {
        if (w <= 0)
            return FALSE;
        d->cw = w;
        arrange(h, d);
        bars(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    }
    if (i < 0 || i >= d->nc)
        return FALSE;
    if (w == LVSCW_AUTOSIZE || w == LVSCW_AUTOSIZE_USEHEADER) {
        iconsize(d, &x, &y);
        for (z = k = 0; k < d->n; k++) {
            x = textw(h, d, text(h, d, k, i));
            z = MAXSB(x, z);
        }
        iconsize(d, &x, &y);
        z += 12 + (i ? 0 : x + statew(d));
        if (w == LVSCW_AUTOSIZE_USEHEADER) {
            char b[260];
            q.mask = HDI_TEXT;
            q.pszText = b;
            q.cchTextMax = sizeof(b);
            SendMessageA(d->head, HDM_GETITEMA, i, (LPARAM)&q);
            x = textw(h, d, b) + 14;
            z = MAXSB(x, z);
            if (i == d->nc - 1) {       /* die letzte fuellt den Rest     */
                RECT r;
                view(h, d, &r);
                x = r.right - (colsum(d) - d->c[i].cx);
                z = MAXSB(x, z);
            }
        }
        w = z;
    }
    if (w < 0)
        return FALSE;
    q.mask = HDI_WIDTH;
    q.cxy = w;
    return headset(d, i, &q);
}
static BOOL subrect(HWND h, struct lv *d, int i, int sub, int code, RECT *r)
{
    RECT q;
    if (TYP(d) != LVS_REPORT || sub < 0 || sub >= d->nc || !rect(h, d, i, sub ? LVIR_BOUNDS : code, &q))
        return FALSE;
    if (sub) {
        q.left = d->c[sub].x - d->sb[0].pos;
        q.right = q.left + d->c[sub].cx;
        if (code == LVIR_ICON)
            q.right = q.left;
    }
    *r = q;
    return TRUE;
}

/* ---- Treffer ------------------------------------------------------------------------------------ */
static int hit(HWND h, struct lv *d, POINT p, UINT *fl, int *sub)
{
    RECT v, r;
    int i, a, b, k, t = TYP(d);
    view(h, d, &v);
    *fl = 0;
    if (sub)
        *sub = 0;
    if (p.x < 0) *fl |= LVHT_TOLEFT;
    if (p.x >= v.right) *fl |= LVHT_TORIGHT;
    if (p.y < v.top) *fl |= LVHT_ABOVE;
    if (p.y >= v.bottom) *fl |= LVHT_BELOW;
    if (*fl)
        return -1;
    *fl = LVHT_NOWHERE;
    a = 0;
    b = d->n;
    if (t == LVS_REPORT)
        a = (p.y - v.top) / d->rh + d->sb[1].pos, b = a + 1;
    else if (t == LVS_LIST) {
        k = p.y / d->rh;
        if (k >= rows(h, d))
            return -1;
        a = (p.x / d->cw + d->sb[0].pos) * rows(h, d) + k, b = a + 1;
    }
    for (i = b - 1; i >= a; i--) {      /* oberstes zuletzt gezeichnet    */
        if (i >= d->n || !rect(h, d, i, LVIR_BOUNDS, &r) || (!PtInRect(&r, p)))
            continue;
        if (sub && t == LVS_REPORT)
            for (k = 0; k < d->nc; k++)
                if (p.x >= d->c[k].x - d->sb[0].pos && p.x < d->c[k].x - d->sb[0].pos + d->c[k].cx) {
                    *sub = k;
                    if (k) {
                        *fl = LVHT_ONITEMLABEL;
                        return i;
                    }
                }
        rect(h, d, i, LVIR_ICON, &r);
        if (PtInRect(&r, p)) {
            *fl = LVHT_ONITEMICON;
            return i;
        }
        if (statew(d) && p.x < r.left && p.x >= r.left - statew(d) && t != LVS_ICON) {
            *fl = LVHT_ONITEMSTATEICON;
            return i;
        }
        rect(h, d, i, LVIR_LABEL, &r);
        if (t == LVS_REPORT && !(d->ex & LVS_EX_FULLROWSELECT)) {
            k = r.left + textw(h, d, text(h, d, i, 0)) + 8;
            if (k < r.right)
                r.right = k;
        }
        if (PtInRect(&r, p) || (t == LVS_REPORT && (d->ex & LVS_EX_FULLROWSELECT))) {
            *fl = LVHT_ONITEMLABEL;
            return i;
        }
    }
    return -1;
}

/* ---- Zeichnen ----------------------------------------------------------------------------------- */
struct look { COLORREF fg, bk; int sel; };
static void look(HWND h, struct lv *d, int i, struct look *k)
{
    UINT s = state(h, d, i, LVIS_SELECTED | LVIS_DROPHILITED);
    k->sel = 0;
    k->fg = TEXTFG(d);
    k->bk = d->tbk == CLR_NONE ? d->bk : d->tbk;
    if (k->bk == CLR_NONE)
        k->bk = GetSysColor(COLOR_WINDOW);
    if (!IsWindowEnabled(h))
        k->bk = GetSysColor(COLOR_BTNFACE);
    if ((s & LVIS_DROPHILITED) || ((s & LVIS_SELECTED) && d->fokus))
        k->fg = GetSysColor(COLOR_HIGHLIGHTTEXT), k->bk = GetSysColor(COLOR_HIGHLIGHT), k->sel = 1;
    else if ((s & LVIS_SELECTED) && (d->st & LVS_SHOWSELALWAYS))
        k->fg = GetSysColor(COLOR_BTNTEXT), k->bk = GetSysColor(COLOR_BTNFACE), k->sel = 2;
}
static COLORREF ground(HWND h, struct lv *d)
{
    return !IsWindowEnabled(h) ? GetSysColor(COLOR_BTNFACE) : d->bk == CLR_NONE ? GetSysColor(COLOR_WINDOW) : d->bk;
}
static void fill(HDC dc, const RECT *r, COLORREF c)
{
    SetBkColor(dc, c);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, r, "", 0, 0);
}
static void pics(HWND h, struct lv *d, HDC dc, int i, const RECT *ic, int sel)
{
    UINT s = state(h, d, i, LVIS_STATEIMAGEMASK | LVIS_OVERLAYMASK | LVIS_CUT);
    HIMAGELIST l = d->il[TYP(d) == LVS_ICON ? LVSIL_NORMAL : LVSIL_SMALL];
    int k = s >> 12, x, y, img;
    if (k && d->il[LVSIL_STATE]) {
        ImageList_GetIconSize(d->il[LVSIL_STATE], &x, &y);
        ImageList_Draw(d->il[LVSIL_STATE], k - 1, dc, ic->left - x, ic->top + (ic->bottom - ic->top - y) / 2,
                       ILD_TRANSPARENT);
    }
    if (!l || (img = image(h, d, i)) == -2)
        return;
    ImageList_GetIconSize(l, &x, &y);
    ImageList_Draw(l, img, dc, ic->left, ic->top + (ic->bottom - ic->top - y) / 2,
                   (s & LVIS_OVERLAYMASK) | (sel == 1 || (s & LVIS_CUT) ? ILD_SELECTED : ILD_NORMAL) | ILD_TRANSPARENT);
}
static void ownerdraw(HWND h, struct lv *d, HDC dc, int i, const RECT *r)
{
    DRAWITEMSTRUCT s;
    cc_zero(&s, sizeof(s));
    s.CtlType = ODT_LISTVIEW;
    s.CtlID = GetWindowLongA(h, GWL_ID);
    s.itemID = i;
    s.itemAction = ODA_DRAWENTIRE;
    s.itemState = (SEL(d, i) ? ODS_SELECTED : 0) | (i == d->foc && d->fokus ? ODS_FOCUS : 0);
    s.hwndItem = h;
    s.hDC = dc;
    s.rcItem = *r;
    s.itemData = param(d, i);
    SendMessageA(GetParent(h), WM_DRAWITEM, s.CtlID, (LPARAM)&s);
}
static LRESULT custom(HWND h, struct lv *d, HDC dc, DWORD stage, int i, int sub, RECT *r, struct look *k)
{
    NMLVCUSTOMDRAW q;
    LRESULT v;
    cc_zero(&q, sizeof(q));
    q.nmcd.dwDrawStage = stage;
    q.nmcd.hdc = dc;
    q.nmcd.rc = *r;
    q.nmcd.dwItemSpec = i;
    q.nmcd.lItemlParam = param(d, i);
    if (i >= 0)
        q.nmcd.uItemState = (SEL(d, i) ? CDIS_SELECTED : 0) | (i == d->foc ? CDIS_FOCUS : 0);
    q.clrText = k->fg;
    q.clrTextBk = k->bk;
    q.iSubItem = sub;
    v = cc_notify(GetParent(h), h, NM_CUSTOMDRAW, &q.nmcd.hdr);
    if (!k->sel && i >= 0) {
        if (q.clrText != CLR_DEFAULT) k->fg = q.clrText;
        if (q.clrTextBk != CLR_DEFAULT && q.clrTextBk != CLR_NONE) k->bk = q.clrTextBk;
    }
    return v;
}
static void row(HWND h, struct lv *d, HDC dc, int i, LRESULT cd)
{
    RECT b, ic, la, q;
    struct look k, z;
    int c, full = d->ex & LVS_EX_FULLROWSELECT;
    COLORREF g = ground(h, d);
    LRESULT v = 0;
    rect(h, d, i, LVIR_BOUNDS, &b);
    if (d->st & LVS_OWNERDRAWFIXED) {
        fill(dc, &b, g);
        ownerdraw(h, d, dc, i, &b);
        return;
    }
    look(h, d, i, &k);
    if (cd & CDRF_NOTIFYITEMDRAW) {
        v = custom(h, d, dc, CDDS_ITEMPREPAINT, i, 0, &b, &k);
        if (v & CDRF_SKIPDEFAULT)
            return;
    }
    rect(h, d, i, LVIR_ICON, &ic);
    rect(h, d, i, LVIR_LABEL, &la);
    for (c = 0; c < d->nc; c++) {
        z = k;
        q = b;
        q.left = d->c[c].x - d->sb[0].pos;
        q.right = q.left + d->c[c].cx;
        if (q.left >= q.right || !RectVisible(dc, &q))
            continue;
        if (c && !full && k.sel) {
            z.sel = 0;
            z.fg = TEXTFG(d);
            z.bk = d->tbk == CLR_NONE ? g : d->tbk;
        }
        if (v & CDRF_NOTIFYSUBITEMDRAW)
            if (custom(h, d, dc, CDDS_ITEMPREPAINT | CDDS_SUBITEM, i, c, &q, &z) & CDRF_SKIPDEFAULT)
                continue;
        if (!c) {
            const char *t = text(h, d, i, 0);
            if (la.left > q.right)
                la.left = q.right;
            q.right = la.left;
            fill(dc, &q, z.sel && !full ? g : z.sel ? g : z.bk);
            pics(h, d, dc, i, &ic, k.sel);
            q = la;
            if (!full && z.sel) {       /* Balken nur so breit wie der Text */
                int w = cc_width(dc, t) + 8;
                if (la.left + w < la.right) {
                    q.left = la.left + w;
                    fill(dc, &q, g);
                    q = la;
                    q.right = la.left + w;
                }
            }
            cc_text(dc, &q, t, 0, 4, z.fg, z.bk);
        } else
            cc_text(dc, &q, text(h, d, i, c), d->c[c].fmt, 6, z.fg, z.bk);
        if (d->ex & LVS_EX_GRIDLINES) {
            q.left = q.right - 1;
            fill(dc, &q, GetSysColor(COLOR_BTNFACE));
        }
    }
    if (d->ex & LVS_EX_GRIDLINES) {
        q = b;
        q.top = q.bottom - 1;
        fill(dc, &q, GetSysColor(COLOR_BTNFACE));
    }
    if (i == d->foc && d->fokus) {
        if (full)
            la.right = b.right;
        else {
            c = la.left + cc_width(dc, text(h, d, i, 0)) + 8;
            if (c < la.right)
                la.right = c;
        }
        SetTextColor(dc, 0);
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &la);
    }
    if (v & CDRF_NOTIFYPOSTPAINT)
        custom(h, d, dc, CDDS_ITEMPOSTPAINT, i, 0, &b, &k);
}
static void icon(HWND h, struct lv *d, HDC dc, int i, LRESULT cd)
{
    RECT b, ic, la, q;
    struct look k;
    const char *t;
    rect(h, d, i, LVIR_BOUNDS, &b);
    if (!RectVisible(dc, &b))
        return;
    look(h, d, i, &k);
    if ((cd & CDRF_NOTIFYITEMDRAW) && (custom(h, d, dc, CDDS_ITEMPREPAINT, i, 0, &b, &k) & CDRF_SKIPDEFAULT))
        return;
    rect(h, d, i, LVIR_ICON, &ic);
    rect(h, d, i, LVIR_LABEL, &la);
    pics(h, d, dc, i, &ic, k.sel);
    t = text(h, d, i, 0);
    if (TYP(d) == LVS_ICON) {
        fill(dc, &la, k.bk);
        SetTextColor(dc, k.fg);
        q = la;
        InflateRect(&q, -2, -1);
        DrawTextA(dc, t, -1, &q, DT_CENTER | DT_NOPREFIX | (d->st & LVS_NOLABELWRAP ? DT_SINGLELINE : DT_WORDBREAK));
    } else
        cc_text(dc, &la, t, 0, 2, k.fg, k.bk);
    if (i == d->foc && d->fokus) {
        SetTextColor(dc, 0);
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &la);
    }
}
static void marquee(HWND h, struct lv *d)
{
    HDC dc = GetDC(h);
    RECT r;
    SetRect(&r, MINSB(d->m0.x, d->m1.x), MINSB(d->m0.y, d->m1.y), MAXSB(d->m0.x, d->m1.x), MAXSB(d->m0.y, d->m1.y));
    SetTextColor(dc, 0);
    SetBkColor(dc, RGB(255, 255, 255));
    DrawFocusRect(dc, &r);
    ReleaseDC(h, dc);
}
static void paint(HWND h, struct lv *d, HDC dc, const RECT *up)
{
    HGDIOBJ o = SelectObject(dc, d->font);
    RECT v, r;
    struct look k;
    int i, a = 0, b = d->n;
    LRESULT cd;
    view(h, d, &v);
    if (!IntersectRect(&r, &v, up)) {
        SelectObject(dc, o);
        return;
    }
    if (d->mode == 2)
        marquee(h, d);
    k.fg = TEXTFG(d), k.bk = d->tbk, k.sel = 0;
    cd = custom(h, d, dc, CDDS_PREPAINT, -1, 0, &v, &k);
    if (cd & CDRF_SKIPDEFAULT) {
        SelectObject(dc, o);
        return;
    }
    if (TYP(d) == LVS_REPORT) {
        a = d->sb[1].pos + (r.top - v.top) / d->rh;
        b = MINSB(d->n, d->sb[1].pos + (r.bottom - v.top + d->rh - 1) / d->rh);
        if (!d->nc)
            b = a;
    } else if (TYP(d) == LVS_LIST) {
        a = d->sb[0].pos * rows(h, d);
        b = MINSB(d->n, a + (v.right / d->cw + 1) * rows(h, d));
    }
    if (OWN(d) && b > a) {
        NMLVCACHEHINT q;
        q.iFrom = a;
        q.iTo = b - 1;
        cc_notify(GetParent(h), h, LVN_ODCACHEHINT, &q.hdr);
    }
    for (i = a; i < b && i < d->n; i++)
        if (TYP(d) == LVS_REPORT)
            row(h, d, dc, i, cd);
        else
            icon(h, d, dc, i, cd);
    if (TYP(d) == LVS_REPORT) {         /* rechts und unten der Rest      */
        COLORREF g = ground(h, d);
        r = v;
        r.left = d->nc ? colsum(d) - d->sb[0].pos : 0;
        r.bottom = v.top + (MAXSB(b, a) - d->sb[1].pos) * d->rh;
        if (r.left < r.right)
            fill(dc, &r, g);
        r.left = 0;
        r.top = r.bottom;
        r.bottom = v.bottom;
        if (b >= d->n && r.top < r.bottom)
            fill(dc, &r, g);
    }
    if (cd & CDRF_NOTIFYPOSTPAINT)
        custom(h, d, dc, CDDS_POSTPAINT, -1, 0, &v, &k);
    SelectObject(dc, o);
    if (d->mode == 2)
        marquee(h, d);
}

/* ---- Umbenennen --------------------------------------------------------------------------------- */
static HWND beginedit(HWND h, struct lv *d, int i)
{
    NMLVDISPINFOA q;
    char b[260];
    RECT r;
    if (!(d->st & LVS_EDITLABELS) || i < 0 || i >= d->n)
        return 0;
    endedit(h, d, 1);
    SetFocus(h);
    ensure(h, d, i, 0);
    lstrcpynA(b, text(h, d, i, 0), sizeof(b));
    rect(h, d, i, LVIR_LABEL, &r);
    if (TYP(d) == LVS_REPORT)
        r.left += 4, r.right = r.left + textw(h, d, b);
    if ((d->ed = cc_edit(h, &r, b, d->font)) == 0)
        return 0;
    d->edit = i;
    cc_zero(&q, sizeof(q));
    q.item.mask = LVIF_TEXT | LVIF_PARAM;
    q.item.iItem = i;
    q.item.pszText = b;
    q.item.cchTextMax = sizeof(b);
    q.item.lParam = param(d, i);
    if (cc_notify(GetParent(h), h, LVN_BEGINLABELEDITA, &q.hdr)) {
        HWND e = d->ed;
        d->ed = 0;
        DestroyWindow(e);
        return 0;
    }
    ShowWindow(d->ed, SW_SHOW);
    SetFocus(d->ed);
    SendMessageA(d->ed, EM_SETSEL, 0, -1);
    return d->ed;
}
static void endedit(HWND h, struct lv *d, int ok)
{
    NMLVDISPINFOA q;
    char b[260];
    HWND e = d->ed;
    if (!e)
        return;
    d->ed = 0;
    GetWindowTextA(e, b, sizeof(b));
    cc_zero(&q, sizeof(q));
    q.item.mask = ok ? LVIF_TEXT : 0;
    q.item.iItem = d->edit;
    q.item.pszText = ok ? b : 0;
    q.item.cchTextMax = sizeof(b);
    q.item.lParam = param(d, d->edit);
    if (cc_notify(GetParent(h), h, LVN_ENDLABELEDITA, &q.hdr) && ok && !OWN(d)) {
        LVITEMA z;
        z.mask = LVIF_TEXT;
        z.iItem = d->edit;
        z.iSubItem = 0;
        z.pszText = b;
        setitem(h, d, &z);
    }
    if (GetFocus() == e)
        SetFocus(h);
    DestroyWindow(e);
    inval(h, d, d->edit);
}

/* ---- Tastatur und Maus ---------------------------------------------------------------------------- */
static int step(HWND h, struct lv *d, UINT key)
{
    int f = d->foc, pg = perpage(h, d), k;
    if (f < 0)
        return d->n ? 0 : -1;
    switch (key) {
    case VK_HOME:  return 0;
    case VK_END:   return d->n - 1;
    case VK_UP:    return nextitem(h, d, f, LVNI_ABOVE);
    case VK_DOWN:  return nextitem(h, d, f, LVNI_BELOW);
    case VK_LEFT: case VK_RIGHT:
        if (TYP(d) == LVS_REPORT) {
            scroll(h, d, 0, d->sb[0].pos + (key == VK_LEFT ? -16 : 16));
            return -1;
        }
        return nextitem(h, d, f, key == VK_LEFT ? LVNI_TOLEFT : LVNI_TORIGHT);
    case VK_PRIOR: case VK_NEXT:
        if (TYP(d) == LVS_ICON || TYP(d) == LVS_SMALLICON) {
            RECT r;
            GetClientRect(h, &r);
            pg = MAXSB(r.right / (TYP(d) == LVS_ICON ? d->sx : d->cw), 1) *
                 MAXSB(r.bottom / (TYP(d) == LVS_ICON ? d->sy : d->rh), 1);
        } else if (TYP(d) == LVS_REPORT) {      /* erst an den Rand, dann blaettern */
            k = d->sb[1].pos;
            if (key == VK_NEXT && f < k + pg - 1)
                pg = k + pg - 1 - f;
            else if (key == VK_PRIOR && f > k)
                pg = f - k;
            else if (pg > 1)
                pg--;
        }
        k = key == VK_PRIOR ? f - pg : f + pg;
        return k < 0 ? 0 : k >= d->n ? d->n - 1 : k;
    }
    return -1;
}
static void check(HWND h, struct lv *d, int i)
{
    UINT s = state(h, d, i, LVIS_STATEIMAGEMASK) >> 12;
    set1(h, d, i, INDEXTOSTATEIMAGEMASK(s == 2 ? 1 : 2), LVIS_STATEIMAGEMASK);
}
static void framesel(HWND h, struct lv *d)
{
    RECT r, q, z;
    int i;
    SetRect(&r, MINSB(d->m0.x, d->m1.x), MINSB(d->m0.y, d->m1.y), MAXSB(d->m0.x, d->m1.x) + 1, MAXSB(d->m0.y, d->m1.y) + 1);
    for (i = 0; i < d->n; i++) {
        int in;
        rect(h, d, i, LVIR_SELECTBOUNDS, &q);
        in = IntersectRect(&z, &r, &q);
        if (in != (SEL(d, i) != 0) && (in || !(d->mk & (MK_CONTROL | MK_SHIFT))))
            set1(h, d, i, in ? LVIS_SELECTED : 0, LVIS_SELECTED);
    }
}
#define T_EDIT 0xE1
#define EDITMS 600
static void button(HWND h, struct lv *d, UINT m, UINT keys)
{
    UINT f;
    int i;
    endedit(h, d, 1);
    KillTimer(h, T_EDIT);
    if (GetFocus() != h) {
        SetFocus(h);
        d->wasfoc = -1;
    } else
        d->wasfoc = d->foc;
    i = hit(h, d, d->m0, &f, 0);
    if (i < 0) {
        if (!(keys & (MK_CONTROL | MK_SHIFT)))
            clear(h, d, -1);
        d->mark = -1;
        d->wasfoc = -1;
    } else if (f == LVHT_ONITEMSTATEICON && (d->ex & LVS_EX_CHECKBOXES) && m == WM_LBUTTONDOWN) {
        check(h, d, i);
        d->wasfoc = -1;
    } else if (keys & MK_SHIFT)
        go(h, d, i, 1, keys & MK_CONTROL);
    else if ((keys & MK_CONTROL) && !(d->st & LVS_SINGLESEL)) {
        set1(h, d, i, LVIS_FOCUSED | (SEL(d, i) ? 0 : LVIS_SELECTED), KEEP);
        d->mark = i;
        ensure(h, d, i, 1);
    } else if (SEL(d, i)) {             /* evtl. Ziehen: Auswahl bleibt   */
        set1(h, d, i, LVIS_FOCUSED, LVIS_FOCUSED);
        d->mark = i;
    } else {
        clear(h, d, i);
        set1(h, d, i, KEEP, KEEP);
        d->mark = i;
        ensure(h, d, i, 1);
        d->wasfoc = -1;
    }
    d->mi = i;
    d->mode = 1;
    SetCapture(h);
}
static void click(HWND h, struct lv *d, UINT code)
{
    UINT f;
    int sub, i = hit(h, d, d->m0, &f, &sub);
    note(h, code, i, sub, 0, 0, 0, param(d, i));
}
static void mkchecks(HWND h, struct lv *d)
{
    HDC s = GetDC(h), dc = CreateCompatibleDC(s);
    HBITMAP b = CreateCompatibleBitmap(s, 32, 16);
    HGDIOBJ o = SelectObject(dc, b);
    RECT r;
    int k;
    HIMAGELIST l = ImageList_Create(16, 16, ILC_COLOR | ILC_MASK, 2, 1);
    ReleaseDC(h, s);
    SetRect(&r, 0, 0, 32, 16);
    FillRect(dc, &r, GetSysColorBrush(COLOR_WINDOW));
    for (k = 0; k < 2; k++) {
        SetRect(&r, 16 * k + 2, 2, 16 * k + 15, 15);
        DrawFrameControl(dc, &r, DFC_BUTTON, DFCS_BUTTONCHECK | (k ? DFCS_CHECKED : 0));
    }
    SelectObject(dc, o);
    DeleteDC(dc);
    ImageList_Add(l, b, 0);
    DeleteObject(b);
    d->il[LVSIL_STATE] = l;
}
static LRESULT mouse(HWND h, struct lv *d, UINT m, WPARAM w, LPARAM l)
{
    POINT p;
    int i;
    p.x = (short)LOWORD(l);
    p.y = (short)HIWORD(l);
    switch (m) {
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        d->m0 = p;
        d->mk = w;
        button(h, d, m, w);
        break;
    case WM_MOUSEMOVE:
        if (!d->mode)
            break;
        if (d->mode == 1) {
            if (p.x - d->m0.x < 4 && d->m0.x - p.x < 4 && p.y - d->m0.y < 4 && d->m0.y - p.y < 4)
                break;
            d->wasfoc = -1;
            if (d->mi >= 0) {
                d->mode = 0;
                ReleaseCapture();
                note(h, w & MK_RBUTTON ? LVN_BEGINRDRAG : LVN_BEGINDRAG, d->mi, 0, 0, 0, 0, param(d, d->mi));
                break;
            }
            if (d->st & LVS_SINGLESEL)
                break;
            d->m1 = d->m0;
            d->mode = 2;
            marquee(h, d);
        }
        marquee(h, d);
        d->mode = 1;                    /* paint soll nicht mitzeichnen   */
        d->m1 = p;
        framesel(h, d);
        UpdateWindow(h);
        d->mode = 2;
        marquee(h, d);
        break;
    case WM_LBUTTONUP: case WM_RBUTTONUP:
        i = d->mode;
        d->mode = 0;
        if (i == 2) {
            d->mode = 2;
            marquee(h, d);
            d->mode = 0;
        }
        if (GetCapture() == h)
            ReleaseCapture();
        if (!i)
            break;
        if (i == 1 && m == WM_LBUTTONUP && d->mi >= 0 && d->mi < d->n && !(d->mk & (MK_CONTROL | MK_SHIFT)) && SEL(d, d->mi))
            clear(h, d, d->mi);
        if (i == 1) {
            click(h, d, m == WM_LBUTTONUP ? NM_CLICK : NM_RCLICK);
            if (m == WM_LBUTTONUP && d->wasfoc >= 0 && d->wasfoc == d->mi && (d->st & LVS_EDITLABELS)) {
                UINT f;
                if (hit(h, d, d->m0, &f, 0) == d->mi && f == LVHT_ONITEMLABEL)
                    SetTimer(h, T_EDIT, EDITMS, 0);
            }
        }
        break;
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        KillTimer(h, T_EDIT);
        d->m0 = p;
        d->mk = w;
        button(h, d, 0, w);
        d->mode = 0;
        ReleaseCapture();
        click(h, d, m == WM_LBUTTONDBLCLK ? NM_DBLCLK : NM_RDBLCLK);
        if (m == WM_LBUTTONDBLCLK && d->mi >= 0)
            note(h, LVN_ITEMACTIVATE, d->mi, 0, 0, 0, 0, 0);
        break;
    }
    return 0;
}
static HIMAGELIST dragimage(HWND h, struct lv *d, int i, POINT *p)
{
    RECT ic, la, r, q;
    HDC s, dc;
    HBITMAP b;
    HGDIOBJ o, f;
    HIMAGELIST l;
    if (!rect(h, d, i, LVIR_ICON, &ic))
        return 0;
    rect(h, d, i, LVIR_LABEL, &la);
    if (TYP(d) == LVS_REPORT && la.left + textw(h, d, text(h, d, i, 0)) + 8 < la.right)
        la.right = la.left + textw(h, d, text(h, d, i, 0)) + 8;
    UnionRect(&r, &ic, &la);
    if (IsRectEmpty(&ic))
        r = la;
    if (p)
        p->x = r.left, p->y = r.top;
    s = GetDC(h);
    dc = CreateCompatibleDC(s);
    b = CreateCompatibleBitmap(s, r.right - r.left, r.bottom - r.top);
    ReleaseDC(h, s);
    o = SelectObject(dc, b);
    f = SelectObject(dc, d->font);
    SetRect(&q, 0, 0, r.right - r.left, r.bottom - r.top);
    fill(dc, &q, RGB(255, 255, 255));
    OffsetRect(&ic, -r.left, -r.top);
    OffsetRect(&la, -r.left, -r.top);
    pics(h, d, dc, i, &ic, 0);
    SetTextColor(dc, 0);
    SetBkMode(dc, TRANSPARENT);
    DrawTextA(dc, text(h, d, i, 0), -1, &la, DT_CENTER | DT_NOPREFIX | (TYP(d) == LVS_ICON ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER));
    SelectObject(dc, f);
    SelectObject(dc, o);
    DeleteDC(dc);
    if ((l = ImageList_Create(q.right, q.bottom, ILC_COLOR | ILC_MASK, 1, 1)) != 0)
        ImageList_AddMasked(l, b, RGB(255, 255, 255));
    DeleteObject(b);
    return l;
}

/* ---- Fensterprozedur ------------------------------------------------------------------------------ */
static LRESULT headnote(HWND h, struct lv *d, NMHEADERA *n)
{
    NMHEADERA q;
    switch (n->hdr.code) {
    case HDN_ITEMCHANGEDA:
        if (d->quiet)                   /* Lage der Spalten gilt auch so  */
            cols(d);
        else if (n->pitem && (n->pitem->mask & (HDI_WIDTH | HDI_ORDER))) {
            RECT r;
            cols(d);
            bars(h, d);
            headpos(h, d);
            view(h, d, &r);
            if (!(n->pitem->mask & HDI_ORDER) && n->iItem < d->nc) {
                r.left = d->c[n->iItem].x - d->sb[0].pos;
                if (r.left < 0)
                    r.left = 0;
            }
            InvalidateRect(h, &r, FALSE);
        }
        break;
    case HDN_ITEMCLICKA:
        note(h, LVN_COLUMNCLICK, -1, n->iItem, 0, 0, 0, 0);
        SetFocus(h);
        break;
    case HDN_DIVIDERDBLCLICKA:
        colw(h, d, n->iItem, LVSCW_AUTOSIZE);
        break;
    }
    if (d->hset && (n->hdr.code == HDN_ITEMCHANGINGA || n->hdr.code == HDN_ITEMCHANGEDA))
        return 0;
    if (n->hdr.code <= HDN_FIRST && n->hdr.code >= HDN_LAST) {      /* weiter an das Programm */
        q = *n;
        return SendMessageA(GetParent(h), WM_NOTIFY, n->hdr.idFrom, (LPARAM)&q);
    }
    return 0;
}
LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct lv *d = DATA(h);
    LVITEMA *q = (LVITEMA *)l;
    RECT *r = (RECT *)l;
    int i = w, k;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->st = ST(h);
        d->font = cc_font();
        d->foc = d->mark = -1;
        d->bk = d->tbk = CLR_NONE;
        d->bk = GetSysColor(COLOR_WINDOW);
        d->tbk = d->bk;
        d->fg = CLR_DEFAULT;
        d->cw = 96;
        d->sx = GetSystemMetrics(SM_CXICONSPACING);
        d->sy = GetSystemMetrics(SM_CYICONSPACING);
        d->redraw = 1;
        SetWindowLongA(h, GWL_STYLE, ST(h) | WS_CLIPCHILDREN);
        break;
    case WM_CREATE:
        metrics(h, d);
        if (TYP(d) == LVS_REPORT) {
            mkhead(h, d);
            headpos(h, d);
        }
        if (d->st & (WS_VSCROLL | WS_HSCROLL))
            ShowScrollBar(h, SB_BOTH, FALSE);
        bars(h, d);
        return 0;
    case WM_DESTROY:
        endedit(h, d, 0);
        d->quiet = 1;
        if (!OWN(d))                    /* virtuell: nichts zu melden     */
            delall(h, d);
        break;
    case WM_NCDESTROY:
        for (k = 0; k < 3; k++)
            if (d->il[k] && !(d->st & LVS_SHAREIMAGELISTS) && (!k || d->il[k] != d->il[k - 1]) && (k != 2 || d->il[2] != d->il[0]))
                ImageList_Destroy(d->il[k]);
        cc_free(d->i);
        cc_free(d->od);
        cc_free(d->c);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_STYLECHANGED:
        if (w != (WPARAM)GWL_STYLE)
            break;
        k = d->st;
        d->st = ST(h);
        if ((k ^ d->st) & (LVS_TYPEMASK | LVS_NOCOLUMNHEADER | LVS_ALIGNMASK | LVS_NOSCROLL)) {
            endedit(h, d, 0);
            d->sb[0].pos = d->sb[1].pos = 0;
            if (TYP(d) == LVS_REPORT)
                mkhead(h, d);
            relayout(h, d);
            if (d->foc >= 0)
                ensure(h, d, d->foc, 1);
        }
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_SIZE:
        if (d->st & LVS_AUTOARRANGE)
            arrange(h, d);
        headpos(h, d);
        bars(h, d);
        if (TYP(d) == LVS_LIST || (d->st & LVS_AUTOARRANGE))
            InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_ERASEBKGND:
        if (TYP(d) != LVS_REPORT) {
            RECT z;
            GetClientRect(h, &z);
            fill((HDC)w, &z, ground(h, d));
        }
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT s;
        if (w) {
            GetClientRect(h, &s.rcPaint);
            paint(h, d, (HDC)w, &s.rcPaint);
            return 0;
        }
        BeginPaint(h, &s);
        if (d->redraw)
            paint(h, d, s.hdc, &s.rcPaint);
        EndPaint(h, &s);
        return 0;
    }
    case WM_SETREDRAW:
        d->redraw = w != 0;
        d->quiet = !w;
        if (w) {
            bars(h, d);
            headpos(h, d);
            InvalidateRect(h, 0, TRUE);
        }
        return 0;
    case WM_ENABLE: case WM_SYSCOLORCHANGE:
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_SETFONT:
        d->font = w ? (HFONT)w : cc_font();
        if (d->head)
            SendMessageA(d->head, WM_SETFONT, (WPARAM)d->font, 0);
        relayout(h, d);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;
    case WM_GETDLGCODE:
        return DLGC_WANTCHARS | DLGC_WANTARROWS;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        d->fokus = m == WM_SETFOCUS;
        if (d->foc < 0 && d->fokus && d->n && !d->mode)
            set1(h, d, 0, LVIS_FOCUSED, LVIS_FOCUSED);
        if (d->nsel > 1)
            InvalidateRect(h, 0, FALSE);
        else {
            inval(h, d, d->foc);
            for (k = 0; d->nsel && k < d->n; k++)
                if (SEL(d, k)) {
                    inval(h, d, k);
                    break;
                }
        }
        cc_notify(GetParent(h), h, m == WM_SETFOCUS ? NM_SETFOCUS : NM_KILLFOCUS, 0);
        return 0;
    case WM_KEYDOWN: {
        NMLVKEYDOWN n;
        int sh = GetKeyState(VK_SHIFT) < 0, ct = GetKeyState(VK_CONTROL) < 0;
        n.wVKey = w;
        n.flags = 0;
        cc_notify(GetParent(h), h, LVN_KEYDOWN, &n.hdr);
        if (w == VK_RETURN) {
            cc_notify(GetParent(h), h, NM_RETURN, 0);
            if (d->nsel)
                note(h, LVN_ITEMACTIVATE, d->foc, 0, 0, 0, 0, 0);
        } else if (w == VK_SPACE) {
            if (d->foc < 0)
                ;
            else if (ct && !(d->st & LVS_SINGLESEL))
                set1(h, d, d->foc, SEL(d, d->foc) ? 0 : LVIS_SELECTED, LVIS_SELECTED);
            else if (d->ex & LVS_EX_CHECKBOXES)
                check(h, d, d->foc);
            else if (!d->find.n || GetTickCount() - d->find.t > 1000)
                go(h, d, d->foc, sh, 0);
        } else if (w >= VK_PRIOR && w <= VK_DOWN)
            go(h, d, step(h, d, w), sh, ct);
        else if (w == VK_F2 && (d->st & LVS_EDITLABELS))
            beginedit(h, d, d->foc);
        return 0;
    }
    case WM_CHAR: {
        LVFINDINFOA z;
        if (w < ' ' || GetKeyState(VK_CONTROL) < 0 || !d->n)
            return 0;
        if (w == ' ' && (!d->find.n || GetTickCount() - d->find.t > 1000))
            return 0;
        k = cc_typed(&d->find, w);
        z.flags = LVFI_STRING | LVFI_PARTIAL | LVFI_WRAP;
        z.psz = d->find.s;
        z.lParam = 0;
        i = find(h, d, k == 2 ? d->foc - 1 : d->foc, &z);
        if (i >= 0)
            go(h, d, i, 0, 0);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MOUSEMOVE: case WM_LBUTTONUP: case WM_RBUTTONUP:
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        return mouse(h, d, m, w, l);
    case WM_CANCELMODE: case WM_CAPTURECHANGED:
        if (d->mode == 2)
            InvalidateRect(h, 0, TRUE);
        d->mode = 0;
        return 0;
    case WM_TIMER:
        if (w == T_EDIT) {
            KillTimer(h, T_EDIT);
            if (GetFocus() == h)
                beginedit(h, d, d->foc);
            return 0;
        }
        break;
    case WM_HSCROLL: case WM_VSCROLL: {
        struct ccsb z;
        int b = m == WM_VSCROLL;
        endedit(h, d, 1);
        z = d->sb[b];
        k = cc_sbmove(h, b ? SB_VERT : SB_HORZ, &z, w, TYP(d) == LVS_REPORT ? b ? 1 : 16 : TYP(d) == LVS_LIST ? 1 : 32);
        scroll(h, d, b, k);
        return 0;
    }
    case WM_NOTIFY:
        if (((NMHDR *)l)->hwndFrom == d->head && d->head)
            return headnote(h, d, (NMHEADERA *)l);
        break;
    case CCE_END:
        endedit(h, d, w);
        return 0;

    case LVM_GETBKCOLOR:     return d->bk;
    case LVM_SETBKCOLOR:     d->bk = l; InvalidateRect(h, 0, TRUE); return TRUE;
    case LVM_GETTEXTCOLOR:   return d->fg;
    case LVM_SETTEXTCOLOR:   d->fg = l; InvalidateRect(h, 0, TRUE); return TRUE;
    case LVM_GETTEXTBKCOLOR: return d->tbk;
    case LVM_SETTEXTBKCOLOR: d->tbk = l; InvalidateRect(h, 0, TRUE); return TRUE;
    case LVM_GETIMAGELIST:   return w < 3 ? (LRESULT)d->il[w] : 0;
    case LVM_SETIMAGELIST: {
        HIMAGELIST o;
        if (w > 2)
            return 0;
        o = d->il[w];
        d->il[w] = (HIMAGELIST)l;
        if (w == LVSIL_NORMAL && l) {   /* Raster waechst mit dem Bild    */
            int x, y;
            ImageList_GetIconSize(d->il[0], &x, &y);
            d->sx = GetSystemMetrics(SM_CXICONSPACING) - 32 + x;
            d->sy = GetSystemMetrics(SM_CYICONSPACING) - 32 + y;
        }
        if (w == LVSIL_SMALL && d->head)
            SendMessageA(d->head, HDM_SETIMAGELIST, 0, l);
        relayout(h, d);
        return (LRESULT)o;
    }
    case LVM_GETITEMCOUNT:   return d->n;
    case LVM_GETITEMA:       return getitem(h, d, q);
    case LVM_SETITEMA:       return setitem(h, d, q);
    case LVM_INSERTITEMA:    return insert(h, d, q);
    case LVM_DELETEITEM:     return delitem(h, d, i);
    case LVM_DELETEALLITEMS: return delall(h, d);
    case LVM_GETCALLBACKMASK: return d->cbm;
    case LVM_SETCALLBACKMASK: d->cbm = w; return TRUE;
    case LVM_GETNEXTITEM:    return nextitem(h, d, i, LOWORD(l));
    case LVM_FINDITEMA:      return l ? find(h, d, i, (LVFINDINFOA *)l) : -1;
    case LVM_GETITEMRECT:    return r ? rect(h, d, i, r->left, r) : FALSE;
    case LVM_GETSUBITEMRECT: return r ? subrect(h, d, i, r->top, r->left, r) : FALSE;
    case LVM_SETITEMPOSITION: case LVM_SETITEMPOSITION32:
        if (i < 0 || i >= d->n || OWN(d) || TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST)
            return FALSE;
        inval(h, d, i);
        d->i[i]->x = m == LVM_SETITEMPOSITION ? (short)LOWORD(l) : ((POINT *)l)->x;
        d->i[i]->y = m == LVM_SETITEMPOSITION ? (short)HIWORD(l) : ((POINT *)l)->y;
        if (d->st & LVS_AUTOARRANGE) {
            arrange(h, d);
            InvalidateRect(h, 0, TRUE);
        }
        bars(h, d);
        inval(h, d, i);
        return TRUE;
    case LVM_GETITEMPOSITION: {
        POINT *p = (POINT *)l;
        RECT z;
        if (!p || !rect(h, d, i, LVIR_ICON, &z))
            return FALSE;
        if (TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST || OWN(d))
            p->x = z.left, p->y = z.top;
        else
            p->x = d->i[i]->x - d->sb[0].pos, p->y = d->i[i]->y - d->sb[1].pos;
        return TRUE;
    }
    case LVM_GETSTRINGWIDTHA: return l ? textw(h, d, (char *)l) : 0;
    case LVM_HITTEST: {
        LVHITTESTINFO *p = (LVHITTESTINFO *)l;
        if (!p)
            return -1;
        return p->iItem = hit(h, d, p->pt, &p->flags, 0);
    }
    case LVM_SUBITEMHITTEST: {
        LVHITTESTINFO *p = (LVHITTESTINFO *)l;
        if (!p)
            return -1;
        return p->iItem = hit(h, d, p->pt, &p->flags, &p->iSubItem);
    }
    case LVM_ENSUREVISIBLE:
        ensure(h, d, i, l);
        return i >= 0 && i < d->n;
    case LVM_SCROLL:
        if (TYP(d) == LVS_REPORT)
            l = (l + (l > 0 ? d->rh / 2 : -d->rh / 2)) / d->rh;
        scroll(h, d, 0, d->sb[0].pos + i);
        scroll(h, d, 1, d->sb[1].pos + (int)l);
        return TRUE;
    case LVM_REDRAWITEMS:
        for (; i <= (int)l && i < d->n; i++)
            inval(h, d, i);
        return TRUE;
    case LVM_UPDATE:
        if (i < 0 || i >= d->n)
            return FALSE;
        if (d->st & LVS_AUTOARRANGE)
            arrange(h, d);
        inval(h, d, i);
        return TRUE;
    case LVM_ARRANGE:
        if (TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST)
            return FALSE;
        if (w == LVA_SNAPTOGRID && !OWN(d)) {
            for (i = 0; i < d->n; i++) {
                int x, y, cx = TYP(d) == LVS_ICON ? d->sx : d->cw, cy = TYP(d) == LVS_ICON ? d->sy : d->rh;
                grid(h, d, 0, &x, &y);
                d->i[i]->x = (d->i[i]->x - x + cx / 2) / cx * cx + x;
                d->i[i]->y = (d->i[i]->y - y + cy / 2) / cy * cy + y;
            }
        } else
            arrange(h, d);
        bars(h, d);
        InvalidateRect(h, 0, TRUE);
        return TRUE;
    case LVM_EDITLABELA:
        if (i == -1) {
            endedit(h, d, 0);
            return 0;
        }
        return (LRESULT)beginedit(h, d, i);
    case LVM_GETEDITCONTROL: return (LRESULT)d->ed;
    case LVM_GETCOLUMNA: {
        LVCOLUMNA *p = (LVCOLUMNA *)l;
        HDITEMA z;
        if (!p || i < 0 || i >= d->nc)
            return FALSE;
        hdi(p, &z, i);
        z.mask &= ~HDI_FORMAT;
        SendMessageA(d->head, HDM_GETITEMA, i, (LPARAM)&z);
        if (p->mask & LVCF_FMT)     p->fmt = d->c[i].fmt;
        if (p->mask & LVCF_WIDTH)   p->cx = z.cxy;
        if (p->mask & LVCF_SUBITEM) p->iSubItem = d->c[i].sub;
        if (p->mask & LVCF_IMAGE)   p->iImage = z.iImage;
        if (p->mask & LVCF_ORDER)   p->iOrder = z.iOrder;
        return TRUE;
    }
    case LVM_SETCOLUMNA: {
        LVCOLUMNA *p = (LVCOLUMNA *)l;
        HDITEMA z;
        if (!p || i < 0 || i >= d->nc)
            return FALSE;
        hdi(p, &z, i);
        if (p->mask & LVCF_FMT)     d->c[i].fmt = i ? p->fmt : p->fmt & ~3;
        if (p->mask & LVCF_SUBITEM) d->c[i].sub = p->iSubItem;
        k = z.mask ? headset(d, i, &z) : TRUE;
        if (p->mask & LVCF_FMT)
            InvalidateRect(h, 0, FALSE);
        return k;
    }
    case LVM_INSERTCOLUMNA:  return inscol(h, d, i, (LVCOLUMNA *)l);
    case LVM_DELETECOLUMN:   return delcol(h, d, i);
    case LVM_GETCOLUMNWIDTH:
        if (TYP(d) == LVS_LIST)
            return d->cw;
        return i >= 0 && i < d->nc ? d->c[i].cx : 0;
    case LVM_SETCOLUMNWIDTH: return colw(h, d, i, (short)LOWORD(l));
    case LVM_GETHEADER:      return (LRESULT)d->head;
    case LVM_CREATEDRAGIMAGE: return (LRESULT)dragimage(h, d, i, (POINT *)l);
    case LVM_GETVIEWRECT:
        if (!r)
            return FALSE;
        SetRect(r, 0, 0, d->sb[0].max, d->sb[1].max);
        OffsetRect(r, -d->sb[0].pos, -d->sb[1].pos);
        return TRUE;
    case LVM_GETTOPINDEX:
        return TYP(d) == LVS_REPORT ? d->sb[1].pos : TYP(d) == LVS_LIST ? d->sb[0].pos * rows(h, d) : 0;
    case LVM_GETCOUNTPERPAGE: return perpage(h, d);
    case LVM_GETORIGIN:
        if (!l || TYP(d) == LVS_REPORT || TYP(d) == LVS_LIST)
            return FALSE;
        ((POINT *)l)->x = d->sb[0].pos;
        ((POINT *)l)->y = d->sb[1].pos;
        return TRUE;
    case LVM_SETITEMSTATE:   return q ? setstate(h, d, i, q->state, q->stateMask) : FALSE;
    case LVM_GETITEMSTATE:   return i >= 0 && i < d->n ? state(h, d, i, l) : 0;
    case LVM_GETITEMTEXTA: {
        const char *t;
        if (!q || i < 0 || i >= d->n || !q->pszText || q->cchTextMax <= 0)
            return 0;
        t = text(h, d, i, q->iSubItem);
        lstrcpynA(q->pszText, t, q->cchTextMax);
        return lstrlenA(q->pszText);
    }
    case LVM_SETITEMTEXTA: {
        LVITEMA z;
        if (!q)
            return FALSE;
        z.mask = LVIF_TEXT;
        z.iItem = i;
        z.iSubItem = q->iSubItem;
        z.pszText = q->pszText;
        return setitem(h, d, &z);
    }
    case LVM_SETITEMCOUNT:
        if (!OWN(d)) {
            struct li **a;
            if (i > d->cap && (a = cc_grow(d->i, i * sizeof(*a))) != 0)
                d->i = a, d->cap = i;
            return TRUE;
        } else {
            u8 *a;
            if (i < 0 || (a = cc_grow(d->od, i + 1)) == 0)
                return FALSE;
            d->od = a;
            for (k = i; k < d->n; k++)
                d->nsel -= (a[k] & LVIS_SELECTED) != 0;
            for (k = d->n; k < i; k++)
                a[k] = 0;
            d->n = i;
            if (d->foc >= i) d->foc = -1;
            if (d->mark >= i) d->mark = -1;
            bars(h, d);
            InvalidateRect(h, 0, TRUE);
            return TRUE;
        }
    case LVM_SORTITEMS:      return sort(h, d, (PFNLVCOMPARE)l, w, 0);
    case LVM_SORTITEMSEX:    return sort(h, d, (PFNLVCOMPARE)l, w, 1);
    case LVM_GETSELECTEDCOUNT: return d->nsel;
    case LVM_GETITEMSPACING: return w ? MAKELONG(d->cw, d->rh) : MAKELONG(d->sx, d->sy);
    case LVM_SETICONSPACING:
        k = MAKELONG(d->sx, d->sy);
        if (LOWORD(l) != 0xFFFF && LOWORD(l)) d->sx = LOWORD(l);
        if (HIWORD(l) != 0xFFFF && HIWORD(l)) d->sy = HIWORD(l);
        if (l == -1 || l == 0)
            d->sx = GetSystemMetrics(SM_CXICONSPACING), d->sy = GetSystemMetrics(SM_CYICONSPACING);
        return k;
    case LVM_GETISEARCHSTRINGA:
        if (!d->find.n || GetTickCount() - d->find.t > 1000)
            return 0;
        if (l)
            lstrcpyA((char *)l, d->find.s);
        return d->find.n;
    case LVM_SETEXTENDEDLISTVIEWSTYLE:
        k = d->ex;
        d->ex = w ? (d->ex & ~w) | (l & w) : (UINT)l;
        if ((d->ex & ~k) & LVS_EX_CHECKBOXES) {
            if (!d->il[LVSIL_STATE])
                mkchecks(h, d);
            if (!OWN(d))
                for (i = 0; i < d->n; i++)
                    set1(h, d, i, INDEXTOSTATEIMAGEMASK(1), LVIS_STATEIMAGEMASK);
        } else if ((k & ~d->ex) & LVS_EX_CHECKBOXES) {
            if (d->il[LVSIL_STATE])
                ImageList_Destroy(d->il[LVSIL_STATE]);
            d->il[LVSIL_STATE] = 0;
        }
        if ((k ^ d->ex) & LVS_EX_CHECKBOXES)
            relayout(h, d);
        InvalidateRect(h, 0, TRUE);
        return k;
    case LVM_GETEXTENDEDLISTVIEWSTYLE: return d->ex;
    case LVM_SETCOLUMNORDERARRAY:
        k = d->head ? SendMessageA(d->head, HDM_SETORDERARRAY, w, l) : FALSE;
        cols(d);
        InvalidateRect(h, 0, TRUE);
        return k;
    case LVM_GETCOLUMNORDERARRAY: return d->head ? SendMessageA(d->head, HDM_GETORDERARRAY, w, l) : FALSE;
    case LVM_GETSELECTIONMARK: return d->mark;
    case LVM_SETSELECTIONMARK: k = d->mark; d->mark = l; return k;
    case LVM_APPROXIMATEVIEWRECT:
        if (i < 0)
            i = d->n;
        k = TYP(d) == LVS_REPORT ? colsum(d) : (int)LOWORD(l);
        return MAKELONG(k, TYP(d) == LVS_REPORT ? d->hh + i * d->rh : HIWORD(l));
    }
    return DefWindowProcA(h, m, w, l);
}
