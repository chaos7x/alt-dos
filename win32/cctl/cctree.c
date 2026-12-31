/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Baum "SysTreeView32" (win32/cctl/cc.h). Ein HTREEITEM zeigt
   auf struct tn; sichtbare Eintraege sind durchnummeriert (y) */
#include "cc.h"

#define TN_SIG 0x4E54
struct tn {
    UINT sig;
    struct tn *up, *kid, *last, *nx, *pv;
    char *t;
    int img, sel, kids, y, lev;         /* y -1: nicht aufgeklappt        */
    int w, wk;                          /* Breite des Texts, wofuer gemessen (textw) */
    UINT st;
    LPARAM lp;
};
struct tv {
    struct tn root, *cur, *drop, *first, *ei, *hold;    /* hold: Maus gedrueckt */
    int n, vis, dirty;
    HFONT font, bold;
    HIMAGELIST il[2];
    COLORREF bk, fg;
    int th, ih, ind, uh, fokus, quiet, wide, del, fgen;
    HWND ed, tip;
    HBRUSH dot;
    struct ccsb sb[2];
    struct ccfind find;
    int mode, btn, was;
    POINT m0;
    struct tn *mi;
    char buf[264];
};
#define ST(h) GetWindowLongA(h, GWL_STYLE)
#define HT(n) ((HTREEITEM)(n))

static int ok(struct tn *n) { return n && (DWORD)n < 0xFFFF0000UL && n->sig == TN_SIG; }
static void fillitem(TVITEMA *q, struct tn *n)
{
    cc_zero(q, sizeof(*q));
    if (!n)
        return;
    q->mask = TVIF_HANDLE | TVIF_PARAM | TVIF_STATE;
    q->hItem = HT(n);
    q->state = n->st;
    q->stateMask = ~0U;
    q->lParam = n->lp;
}
static LRESULT note(HWND h, struct tv *d, UINT code, UINT act, struct tn *old, struct tn *neu)
{
    NMTREEVIEWA q;
    q.action = act;
    fillitem(&q.itemOld, old);
    fillitem(&q.itemNew, neu);
    q.ptDrag = d->m0;
    return cc_notify(GetParent(h), h, code, &q.hdr);
}
static void ask(HWND h, struct tv *d, struct tn *n, NMTVDISPINFOA *q, UINT mask)
{
    fillitem(&q->item, n);
    q->item.mask = mask;
    d->buf[0] = 0;
    if (mask & TVIF_TEXT)
        q->item.pszText = d->buf, q->item.cchTextMax = 260;
    cc_notify(GetParent(h), h, TVN_GETDISPINFOA, &q->hdr);
}
static const char *text(HWND h, struct tv *d, struct tn *n)
{
    NMTVDISPINFOA q;
    if (n->t != CC_CALLBACK)
        return n->t ? n->t : "";
    ask(h, d, n, &q, TVIF_TEXT);
    if ((q.item.mask & TVIF_DI_SETITEM) && q.item.pszText)
        cc_set(&n->t, q.item.pszText);
    return q.item.pszText ? q.item.pszText : "";
}
static int image(HWND h, struct tv *d, struct tn *n, int sel)
{
    NMTVDISPINFOA q;
    int v = sel ? n->sel : n->img;
    if (v != I_IMAGECALLBACK)
        return v;
    ask(h, d, n, &q, sel ? TVIF_SELECTEDIMAGE : TVIF_IMAGE);
    v = sel ? q.item.iSelectedImage : q.item.iImage;
    if (q.item.mask & TVIF_DI_SETITEM)
        *(sel ? &n->sel : &n->img) = v;
    return v;
}
static int haskids(HWND h, struct tv *d, struct tn *n)
{
    NMTVDISPINFOA q;
    if (n->kids == -2)                  /* nicht gesagt: nachsehen        */
        return n->kid != 0;
    if (n->kids != I_CHILDRENCALLBACK)
        return n->kids != 0;
    ask(h, d, n, &q, TVIF_CHILDREN);
    if (q.item.mask & TVIF_DI_SETITEM)
        n->kids = q.item.cChildren;
    return q.item.cChildren != 0;
}
static struct tn *nxvis(struct tn *n)   /* naechster aufgeklappter        */
{
    if (n->kid && (n->st & TVIS_EXPANDED))
        return n->kid;
    while (n && !n->nx)
        n = n->up;
    return n ? n->nx : 0;
}
static struct tn *pvvis(struct tv *d, struct tn *n)
{
    if (!n->pv)
        return n->up == &d->root ? 0 : n->up;
    for (n = n->pv; n->last && (n->st & TVIS_EXPANDED); n = n->last)
        ;
    return n;
}
static int shown(struct tv *d, struct tn *n)
{
    for (n = n->up; n && n != &d->root; n = n->up)
        if (!(n->st & TVIS_EXPANDED))
            return 0;
    return 1;
}
static struct tn *at(struct tv *d, int y)
{
    struct tn *n = d->first && d->first->y >= 0 && d->first->y <= y ? d->first : d->root.kid;
    for (; n && n->y < y; n = nxvis(n))
        ;
    return n;
}

/* ---- Masse ------------------------------------------------------------------------------------- */
static HFONT fontof(struct tv *d, struct tn *n)
{
    LOGFONTA f;
    if (!(n->st & TVIS_BOLD))
        return d->font;
    if (!d->bold && GetObjectA(d->font, sizeof(f), &f)) {
        f.lfWeight = FW_BOLD;
        d->bold = CreateFontIndirectA(&f);
    }
    return d->bold ? d->bold : d->font;
}
static int textw(HWND h, struct tv *d, struct tn *n)
{
    HDC dc;
    HGDIOBJ o;
    int w, k = d->fgen * 2 + 2 + ((n->st & TVIS_BOLD) != 0);
    if (n->wk == k && n->t != CC_CALLBACK)
        return n->w;
    dc = GetDC(h);
    o = SelectObject(dc, fontof(d, n));
    w = cc_width(dc, text(h, d, n));
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    n->w = w;
    n->wk = k;
    return w;
}
static void metrics(HWND h, struct tv *d)
{
    HDC dc = GetDC(h);
    HGDIOBJ o = SelectObject(dc, d->font);
    TEXTMETRICA m;
    int x, y = 0;
    GetTextMetricsA(dc, &m);
    SelectObject(dc, o);
    ReleaseDC(h, dc);
    d->th = m.tmHeight;
    d->ih = d->uh;
    if (!d->ih) {
        d->ih = m.tmHeight + 3;
        if (d->il[0]) {
            ImageList_GetIconSize(d->il[0], &x, &y);
            if (y > d->ih)
                d->ih = y;
        }
        d->ih = (d->ih + 1) & ~1;       /* gerade: gepunktete Linien passen zusammen */
    }
}
static int root(HWND h) { return (ST(h) & (TVS_LINESATROOT)) && (ST(h) & (TVS_HASLINES | TVS_HASBUTTONS)) ? 1 : 0; }
struct pos { int line, state, icon, text, end; };       /* x-Lagen */
static void where(HWND h, struct tv *d, struct tn *n, struct pos *p)
{
    int x, y;
    p->line = (n->lev + root(h) - 1) * d->ind - d->sb[0].pos;
    p->state = p->line + d->ind;
    p->icon = p->state;
    if (d->il[1] && (n->st & TVIS_STATEIMAGEMASK)) {
        ImageList_GetIconSize(d->il[1], &x, &y);
        p->icon += x;
    }
    p->text = p->icon;
    if (d->il[0]) {
        ImageList_GetIconSize(d->il[0], &x, &y);
        p->text += x + 3;
    }
    p->end = p->text + textw(h, d, n) + 4;
}
static void number(HWND h, struct tv *d)
{
    struct tn *n;
    struct pos p;
    int y = 0;
    if (!d->dirty)
        return;
    d->dirty = 0;
    d->wide = 0;
    for (n = d->root.kid; n; n = nxvis(n)) {
        n->y = y++;
        if (!(ST(h) & TVS_NOHSCROLL) && d->n < 2000) {
            where(h, d, n, &p);
            if (p.end + d->sb[0].pos > d->wide)
                d->wide = p.end + d->sb[0].pos;
        }
    }
    d->vis = y;
}
static int page(HWND h, struct tv *d)
{
    RECT r;
    GetClientRect(h, &r);
    return r.bottom / d->ih;
}
static void bars(HWND h, struct tv *d)
{
    RECT r;
    int k, x = 0, y = 0;
    if (d->quiet || (ST(h) & TVS_NOSCROLL))
        return;
    number(h, d);
    if (d->first)
        d->sb[1].pos = d->first->y;
    for (k = 0; k < 2; k++) {
        y |= cc_sbset(h, SB_VERT, &d->sb[1], d->vis, page(h, d) ? page(h, d) : 1);
        GetClientRect(h, &r);
        x |= cc_sbset(h, SB_HORZ, &d->sb[0], ST(h) & TVS_NOHSCROLL ? 0 : d->wide, r.right);
    }
    d->first = 0;
    d->first = at(d, d->sb[1].pos);
    if (x || y)
        InvalidateRect(h, 0, FALSE);
}
static void change(HWND h, struct tv *d)        /* Aufbau geaendert */
{
    d->dirty = 1;
    if (d->quiet)
        return;
    bars(h, d);
    InvalidateRect(h, 0, FALSE);
}
static BOOL rect(HWND h, struct tv *d, struct tn *n, int txt, RECT *r)
{
    struct pos p;
    number(h, d);
    if (!shown(d, n))
        return FALSE;
    GetClientRect(h, r);
    r->top = (n->y - d->sb[1].pos) * d->ih;
    r->bottom = r->top + d->ih;
    if (txt) {
        where(h, d, n, &p);
        r->left = p.text;
        r->right = p.end;
    }
    return TRUE;
}
static void inval(HWND h, struct tv *d, struct tn *n)
{
    RECT r;
    if (n && !d->quiet && !d->dirty && rect(h, d, n, 0, &r))
        InvalidateRect(h, &r, FALSE);
}
static void scroll(HWND h, struct tv *d, int bar, int pos)
{
    int o = d->sb[bar].pos;
    cc_sbpos(h, bar ? SB_VERT : SB_HORZ, &d->sb[bar], pos);
    if (o == d->sb[bar].pos)
        return;
    o -= d->sb[bar].pos;
    if (bar) {
        d->first = 0;
        d->first = at(d, d->sb[1].pos);
    }
    o *= bar ? d->ih : 1;
    if (o < -4000 || o > 4000)          /* ScrollWindow rechnet mit 16 Bit */
        InvalidateRect(h, 0, TRUE);
    else
        ScrollWindow(h, bar ? 0 : o, bar ? o : 0, 0, 0);
    UpdateWindow(h);
}

/* ---- Auswahl, Aufklappen ------------------------------------------------------------------------- */
static BOOL expand(HWND h, struct tv *d, struct tn *n, UINT code, int user);
static BOOL ensure(HWND h, struct tv *d, struct tn *n)
{
    struct tn *p;
    int y, g, o = d->sb[1].pos, c = 0;
    for (p = n->up; p && p != &d->root; p = p->up)
        if (!(p->st & TVIS_EXPANDED)) {
            expand(h, d, p, TVE_EXPAND, 0);
            c = 1;
        }
    bars(h, d);
    y = n->y;
    g = page(h, d);
    if (g < 1)
        g = 1;
    if (y < d->sb[1].pos)
        scroll(h, d, 1, y);
    else if (y >= d->sb[1].pos + g)
        scroll(h, d, 1, y - g + 1);
    if (!(ST(h) & TVS_NOHSCROLL)) {
        RECT r, v;
        rect(h, d, n, 1, &r);
        GetClientRect(h, &v);
        if (r.left < 0)
            scroll(h, d, 0, d->sb[0].pos + r.left - d->ind);
        else if (r.left > v.right - 16)
            scroll(h, d, 0, d->sb[0].pos + r.left - v.right / 2);
    }
    return c || o != d->sb[1].pos;
}
static BOOL choose(HWND h, struct tv *d, struct tn *n, UINT act)
{
    struct tn *o = d->cur;
    if (n == o)
        return TRUE;
    if (note(h, d, TVN_SELCHANGINGA, act, o, n))
        return FALSE;
    if (o)
        o->st &= ~TVIS_SELECTED;
    if (n)
        n->st |= TVIS_SELECTED;
    d->cur = n;
    if (n)
        ensure(h, d, n);
    inval(h, d, o);
    inval(h, d, n);
    note(h, d, TVN_SELCHANGEDA, act, o, n);
    if (n && ok(n) && (ST(h) & TVS_SINGLEEXPAND) && act == TVC_BYMOUSE) {
        if (o && ok(o) && o->up == n->up)
            expand(h, d, o, TVE_COLLAPSE, 1);
        expand(h, d, n, TVE_EXPAND, 1);
    }
    return TRUE;
}
static void kill(HWND h, struct tv *d, struct tn *n);
/* user 0: TVM_EXPAND - Meldungen nur beim ersten Aufklappen */
static BOOL expand(HWND h, struct tv *d, struct tn *n, UINT code, int user)
{
    UINT c = code & 3;
    struct tn *p;
    int was = (n->st & TVIS_EXPANDED) != 0;
    if (c == TVE_TOGGLE)
        c = was ? TVE_COLLAPSE : TVE_EXPAND;
    if (!haskids(h, d, n))
        return FALSE;
    if (c == TVE_COLLAPSE) {
        if (!was)
            return FALSE;
        if (user && note(h, d, TVN_ITEMEXPANDINGA, TVE_COLLAPSE, 0, n))
            return FALSE;
        n->st &= ~(TVIS_EXPANDED | TVIS_EXPANDPARTIAL);
        if (d->first && !shown(d, d->first))
            d->first = n;
        change(h, d);
        if (user)
            note(h, d, TVN_ITEMEXPANDEDA, TVE_COLLAPSE, 0, n);
        for (p = d->cur; p; p = p->up)  /* Auswahl verschwindet: Elternteil, ohne Meldung */
            if (p == n && d->cur != n) {
                d->cur->st &= ~TVIS_SELECTED;
                n->st |= TVIS_SELECTED;
                d->cur = n;
                break;
            }
        if (code & TVE_COLLAPSERESET) {
            while (n->kid)
                kill(h, d, n->kid);
            n->st &= ~TVIS_EXPANDEDONCE;
            change(h, d);
        }
        return TRUE;
    }
    if (was)
        return FALSE;
    user |= !(n->st & TVIS_EXPANDEDONCE);
    if (user && note(h, d, TVN_ITEMEXPANDINGA, TVE_EXPAND, 0, n))
        return FALSE;
    if (!ok(n))
        return FALSE;
    if (!n->kid)
        return FALSE;
    n->st |= TVIS_EXPANDED | TVIS_EXPANDEDONCE;
    change(h, d);
    if (user)
        note(h, d, TVN_ITEMEXPANDEDA, TVE_EXPAND, 0, n);
    return TRUE;
}

/* ---- Eintraege ----------------------------------------------------------------------------------- */
static void put(struct tn *n, const TVITEMA *q)
{
    if (q->mask & TVIF_TEXT)          cc_set(&n->t, q->pszText), n->wk = 0;
    if (q->mask & TVIF_IMAGE)         n->img = q->iImage;
    if (q->mask & TVIF_SELECTEDIMAGE) n->sel = q->iSelectedImage;
    if (q->mask & TVIF_CHILDREN)      n->kids = q->cChildren;
    if (q->mask & TVIF_PARAM)         n->lp = q->lParam;
    if (q->mask & TVIF_STATE)         n->st = (n->st & ~q->stateMask) | (q->state & q->stateMask);
}
static void link(struct tn *n, struct tn *up, struct tn *pv)    /* pv 0: vorn */
{
    n->up = up;
    n->pv = pv;
    n->nx = pv ? pv->nx : up->kid;
    if (pv) pv->nx = n; else up->kid = n;
    if (n->nx) n->nx->pv = n; else up->last = n;
}
static HTREEITEM insert(HWND h, struct tv *d, const TVINSERTSTRUCTA *q)
{
    struct tn *n, *up = (struct tn *)q->hParent, *a = 0;
    HTREEITEM w = q->hInsertAfter;
    if (!q->hParent || q->hParent == TVI_ROOT)
        up = &d->root;
    else if (!ok(up))
        return 0;
    if ((n = cc_alloc(sizeof(*n))) == 0)
        return 0;
    n->sig = TN_SIG;
    n->kids = -2;
    n->lev = up == &d->root ? 0 : up->lev + 1;
    n->y = -1;
    put(n, &q->item);
    if (w == TVI_FIRST)
        a = 0;
    else if (w == TVI_SORT) {
        for (a = up->last; a && lstrcmpiA(text(h, d, a), n->t && n->t != CC_CALLBACK ? n->t : "") > 0; a = a->pv)
            ;
    } else if (w == TVI_LAST || !w || w == TVI_ROOT || !ok((struct tn *)w) || ((struct tn *)w)->up != up)
        a = up->last;
    else
        a = (struct tn *)w;
    link(n, up, a);
    d->n++;
    if (shown(d, n)) {
        if (!d->first)
            d->first = n;
        else if (n->nx == d->first)     /* vor dem obersten eingefuegt    */
            d->first = n;
        change(h, d);
    } else if (up->kid == n && !n->nx)
        inval(h, d, up);                /* erster: Knopf erscheint        */
    return HT(n);
}
static void kill(HWND h, struct tv *d, struct tn *n)
{
    struct tn *f = 0;
    while (n->kid)
        kill(h, d, n->kid);
    note(h, d, TVN_DELETEITEMA, 0, n, 0);
    if (d->first == n) {
        f = n->nx ? n->nx : pvvis(d, n);
        d->first = f;
    }
    if (d->drop == n)
        d->drop = 0;
    if (n->pv) n->pv->nx = n->nx; else n->up->kid = n->nx;
    if (n->nx) n->nx->pv = n->pv; else n->up->last = n->pv;
    n->sig = 0;
    cc_unset(n->t);
    cc_free(n);
    d->n--;
}
static void endedit(HWND h, struct tv *d, int ok_);
static BOOL delitem(HWND h, struct tv *d, struct tn *n)
{
    struct tn *p, *neu = 0;
    int all = !n || HT(n) == TVI_ROOT, in = 0;
    endedit(h, d, 0);
    if (!all && !ok(n))
        return FALSE;
    d->mode = 0;
    d->hold = d->mi = 0;
    if (all) {
        if (d->cur) {
            d->cur->st &= ~TVIS_SELECTED;
            d->cur = 0;
        }
        while (d->root.kid)
            kill(h, d, d->root.kid);
        d->first = d->drop = 0;
        d->sb[0].pos = d->sb[1].pos = 0;
    } else {
        for (p = d->cur; p; p = p->up)
            if (p == n)
                in = 1;
        if (in) {                       /* Auswahl auf den Nachbarn       */
            neu = n->nx ? n->nx : n->pv ? n->pv : n->up != &d->root ? n->up : 0;
            d->cur->st &= ~TVIS_SELECTED;
            d->cur = 0;
        }
        p = n->up;
        kill(h, d, n);
        if (!p->kid && p != &d->root)
            p->st &= ~TVIS_EXPANDED;
        d->dirty = 1;
        if (in && ok(neu))
            choose(h, d, neu, TVC_UNKNOWN);
    }
    d->dirty = 1;
    change(h, d);
    return TRUE;
}
static BOOL getitem(HWND h, struct tv *d, TVITEMA *q)
{
    struct tn *n = q ? (struct tn *)q->hItem : 0;
    if (!ok(n))
        return FALSE;
    if ((q->mask & TVIF_TEXT) && q->pszText && q->pszText != CC_CALLBACK && q->cchTextMax > 0)
        lstrcpynA(q->pszText, text(h, d, n), q->cchTextMax);
    if (q->mask & TVIF_IMAGE)         q->iImage = image(h, d, n, 0);
    if (q->mask & TVIF_SELECTEDIMAGE) q->iSelectedImage = image(h, d, n, 1);
    if (q->mask & TVIF_CHILDREN)      q->cChildren = haskids(h, d, n);
    q->lParam = n->lp;                  /* beides auch ohne TVIF_PARAM und */
    q->state = n->st;                   /* TVIF_STATE (WinZip 6.3)        */
    return TRUE;
}
static BOOL setitem(HWND h, struct tv *d, const TVITEMA *q)
{
    struct tn *n = q ? (struct tn *)q->hItem : 0;
    UINT o;
    if (!ok(n))
        return FALSE;
    o = n->st;
    put(n, q);
    if ((q->mask & (TVIF_TEXT | TVIF_IMAGE)) || (o ^ n->st) & (TVIS_EXPANDED | TVIS_BOLD | TVIS_STATEIMAGEMASK)) {
        if (shown(d, n)) {
            if ((o ^ n->st) & TVIS_EXPANDED)
                change(h, d);
            else {
                d->dirty = 1;
                bars(h, d);
            }
        }
    }
    inval(h, d, n);
    return TRUE;
}
static int bytext(void *a, void *b, void *c) { (void)c; return lstrcmpiA(((struct tn *)a)->t, ((struct tn *)b)->t); }
static int byfunc(void *a, void *b, void *c)
{
    TVSORTCB *s = c;
    return s->lpfnCompare(((struct tn *)a)->lp, ((struct tn *)b)->lp, s->lParam);
}
static BOOL sort(HWND h, struct tv *d, struct tn *up, TVSORTCB *cb, int deep)
{
    struct tn **a, *n;
    int k = 0, i;
    if (!up || HT(up) == TVI_ROOT)
        up = &d->root;
    else if (!ok(up))
        return FALSE;
    for (n = up->kid; n; n = n->nx) {
        k++;
        if (!cb)
            cc_set(&n->t, text(h, d, n)), n->wk = 0;
    }
    if (k > 1 && (a = cc_alloc(k * sizeof(*a))) != 0) {
        for (k = 0, n = up->kid; n; n = n->nx)
            a[k++] = n;
        cc_sort((void **)a, k, cb ? byfunc : bytext, cb);
        up->kid = up->last = 0;
        for (i = 0; i < k; i++)
            link(a[i], up, up->last);
        cc_free(a);
        d->dirty = 1;
        number(h, d);
        d->first = 0;
        d->first = at(d, d->sb[1].pos);
        change(h, d);
    }
    if (deep)
        for (n = up->kid; n; n = n->nx)
            if (n->kid)
                sort(h, d, n, cb, 1);
    return TRUE;
}

/* ---- Treffer ------------------------------------------------------------------------------------- */
static struct tn *hit(HWND h, struct tv *d, POINT p, UINT *fl)
{
    RECT r;
    struct tn *n;
    struct pos x;
    GetClientRect(h, &r);
    *fl = (p.x < 0 ? TVHT_TOLEFT : p.x >= r.right ? TVHT_TORIGHT : 0) |
          (p.y < 0 ? TVHT_ABOVE : p.y >= r.bottom ? TVHT_BELOW : 0);
    if (*fl)
        return 0;
    number(h, d);
    if ((n = at(d, p.y / d->ih + d->sb[1].pos)) == 0) {
        *fl = TVHT_NOWHERE;
        return 0;
    }
    where(h, d, n, &x);
    if (p.x >= x.end)        *fl = TVHT_ONITEMRIGHT;
    else if (p.x >= x.text)  *fl = TVHT_ONITEMLABEL;
    else if (p.x >= x.icon)  *fl = TVHT_ONITEMICON;
    else if (p.x >= x.state) *fl = TVHT_ONITEMSTATEICON;
    else if (p.x >= x.line && (ST(h) & TVS_HASBUTTONS) && (n->lev || root(h)) && haskids(h, d, n))
        *fl = TVHT_ONITEMBUTTON;
    else                     *fl = TVHT_ONITEMINDENT;
    return n;
}

/* ---- Zeichnen ------------------------------------------------------------------------------------ */
static void solid(HDC dc, int x, int y, int w, int hh, COLORREF c)
{
    RECT r;
    SetRect(&r, x, y, x + w, y + hh);
    SetBkColor(dc, c);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &r, "", 0, 0);
}
static void item(HWND h, struct tv *d, HDC dc, struct tn *n, int y, int cx, LRESULT cd)
{
    struct pos p;
    struct tn *q;
    LONG st = ST(h);
    COLORREF bk = d->bk, fg = d->fg, line = GetSysColor(COLOR_GRAYTEXT);
    int m = y + d->ih / 2 & ~1, x, c, hot = 0, w, z, img;
    RECT r;
    HGDIOBJ o;
    where(h, d, n, &p);
    if ((n->st & TVIS_DROPHILITED) || n == d->hold)
        hot = 1;
    else if ((n->st & TVIS_SELECTED) && !d->drop && !d->hold)
        hot = d->fokus ? 1 : (st & TVS_SHOWSELALWAYS) ? 2 : 0;
    if (hot == 1)
        fg = GetSysColor(COLOR_HIGHLIGHTTEXT), bk = GetSysColor(COLOR_HIGHLIGHT);
    else if (hot)
        fg = GetSysColor(COLOR_BTNTEXT), bk = GetSysColor(COLOR_BTNFACE);
    if (cd & CDRF_NOTIFYITEMDRAW) {
        NMTVCUSTOMDRAW s;
        cc_zero(&s, sizeof(s));
        s.nmcd.dwDrawStage = CDDS_ITEMPREPAINT;
        s.nmcd.hdc = dc;
        SetRect(&s.nmcd.rc, 0, y, cx, y + d->ih);
        s.nmcd.dwItemSpec = (DWORD)n;
        s.nmcd.lItemlParam = n->lp;
        s.nmcd.uItemState = n->st & TVIS_SELECTED ? CDIS_SELECTED | (d->fokus ? CDIS_FOCUS : 0) : 0;
        s.clrText = fg;
        s.clrTextBk = bk;
        s.iLevel = n->lev;
        if (cc_notify(GetParent(h), h, NM_CUSTOMDRAW, &s.nmcd.hdr) & CDRF_SKIPDEFAULT)
            return;
        fg = s.clrText;
        bk = s.clrTextBk;
    }
    solid(dc, 0, y, p.text, d->ih, d->bk);
    x = p.line + d->ind / 2 & ~1;
    if (st & TVS_HASLINES) {
        c = x;
        if (n->lev || root(h)) {
            int a = n->pv || n->lev ? y : m, b = n->nx ? y + d->ih : m;
            if (b > a)
                cc_dots(dc, d->dot, c, a, 1, b - a, line, d->bk);
            cc_dots(dc, d->dot, c, m, p.state - c, 1, line, d->bk);
        }
        for (q = n->up; q && q != &d->root; q = q->up) {
            c -= d->ind;
            if (q->nx && (q->lev || root(h)))
                cc_dots(dc, d->dot, c, y, 1, d->ih, line, d->bk);
        }
    }
    if ((st & TVS_HASBUTTONS) && (n->lev || root(h)) && haskids(h, d, n)) {
        solid(dc, x - 4, m - 4, 9, 9, line);
        solid(dc, x - 3, m - 3, 7, 7, d->bk);
        solid(dc, x - 2, m, 5, 1, d->fg);
        if (!(n->st & TVIS_EXPANDED))
            solid(dc, x, m - 2, 1, 5, d->fg);
    }
    if (p.icon > p.state) {
        ImageList_GetIconSize(d->il[1], &w, &z);
        ImageList_Draw(d->il[1], n->st >> 12 & 15, dc, p.state, y + (d->ih - z) / 2, ILD_TRANSPARENT);
    }
    if (d->il[0]) {
        ImageList_GetIconSize(d->il[0], &w, &z);
        img = image(h, d, n, (n->st & TVIS_SELECTED) != 0);
        ImageList_Draw(d->il[0], img, dc, p.icon, y + (d->ih - z) / 2,
                       ILD_TRANSPARENT | (n->st & TVIS_OVERLAYMASK) | (n->st & TVIS_CUT ? ILD_SELECTED : 0));
    }
    o = SelectObject(dc, fontof(d, n));
    SetRect(&r, p.text, y, p.end, y + d->ih);
    if ((st & TVS_FULLROWSELECT) && !(st & TVS_HASLINES))
        r.right = cx > p.end ? cx : p.end;
    if (r.bottom - r.top > d->th + 2 && !(st & TVS_FULLROWSELECT)) {   /* Balken nur um den Text */
        c = (d->ih - d->th - 2) / 2;
        solid(dc, r.left, y, r.right - r.left, c, d->bk);
        solid(dc, r.left, y + c + d->th + 2, r.right - r.left, d->ih - c - d->th - 2, d->bk);
        r.top += c;
        r.bottom = r.top + d->th + 2;
    }
    cc_text(dc, &r, text(h, d, n), 0, 2, fg, bk);
    SelectObject(dc, o);
    if (hot == 1 && d->fokus && d->cur == n) {
        SetTextColor(dc, 0);
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &r);
    }
    if (r.right < cx)
        solid(dc, r.right, y, cx - r.right, d->ih, d->bk);
}
static void paint(HWND h, struct tv *d, HDC dc, const RECT *up)
{
    struct tn *n;
    RECT c;
    int y, fuss = 0;
    LRESULT cd;
    NMTVCUSTOMDRAW s;
    bars(h, d);
    GetClientRect(h, &c);
    cc_zero(&s, sizeof(s));
    s.nmcd.dwDrawStage = CDDS_PREPAINT;
    s.nmcd.hdc = dc;
    s.nmcd.rc = c;
    cd = cc_notify(GetParent(h), h, NM_CUSTOMDRAW, &s.nmcd.hdr);
    if (cd & CDRF_SKIPDEFAULT)
        return;
    if (!d->dot)
        d->dot = cc_dotbrush();
    for (n = d->first, y = 0; n && y < up->bottom; n = nxvis(n), y += d->ih) {
        if (y + d->ih > up->top)
            item(h, d, dc, n, y, c.right, cd);
        fuss = y + d->ih;
    }
    if (fuss < c.bottom)
        solid(dc, 0, fuss, c.right, c.bottom - fuss, d->bk);
}

/* ---- Umbenennen ---------------------------------------------------------------------------------- */
static HWND beginedit(HWND h, struct tv *d, struct tn *n)
{
    NMTVDISPINFOA q;
    char b[260];
    RECT r;
    if (!ok(n) || !(ST(h) & TVS_EDITLABELS))
        return 0;
    endedit(h, d, 1);
    SetFocus(h);
    ensure(h, d, n);
    lstrcpynA(b, text(h, d, n), sizeof(b));
    rect(h, d, n, 1, &r);
    r.left += 2;
    if ((d->ed = cc_edit(h, &r, b, d->font)) == 0)
        return 0;
    d->ei = n;
    fillitem(&q.item, n);
    q.item.mask |= TVIF_TEXT;
    q.item.pszText = b;
    q.item.cchTextMax = sizeof(b);
    if (cc_notify(GetParent(h), h, TVN_BEGINLABELEDITA, &q.hdr)) {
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
static void endedit(HWND h, struct tv *d, int ja)
{
    NMTVDISPINFOA q;
    char b[260];
    HWND e = d->ed;
    if (!e)
        return;
    d->ed = 0;
    GetWindowTextA(e, b, sizeof(b));
    fillitem(&q.item, d->ei);
    q.item.mask = TVIF_HANDLE | (ja ? TVIF_TEXT : 0);
    q.item.pszText = ja ? b : 0;
    q.item.cchTextMax = ja ? lstrlenA(b) : 0;
    if (cc_notify(GetParent(h), h, TVN_ENDLABELEDITA, &q.hdr) && ja && ok(d->ei)) {
        TVITEMA z;
        z.mask = TVIF_TEXT;
        z.hItem = HT(d->ei);
        z.pszText = b;
        setitem(h, d, &z);
    }
    if (GetFocus() == e)
        SetFocus(h);
    DestroyWindow(e);
}

/* ---- Tastatur, Maus ------------------------------------------------------------------------------- */
#define T_EDIT 0xE2
static void key(HWND h, struct tv *d, UINT w)
{
    struct tn *n = d->cur, *k;
    int g = page(h, d), i;
    if (GetKeyState(VK_CONTROL) < 0) {  /* nur rollen                     */
        i = d->sb[1].pos;
        switch (w) {
        case VK_UP:    i--; break;
        case VK_DOWN:  i++; break;
        case VK_PRIOR: i -= g; break;
        case VK_NEXT:  i += g; break;
        case VK_HOME:  i = 0; break;
        case VK_END:   i = d->vis; break;
        case VK_LEFT:  scroll(h, d, 0, d->sb[0].pos - 16); return;
        case VK_RIGHT: scroll(h, d, 0, d->sb[0].pos + 16); return;
        }
        scroll(h, d, 1, i);
        return;
    }
    if (!n) {
        if (w >= VK_PRIOR && w <= VK_DOWN && d->root.kid)
            choose(h, d, d->root.kid, TVC_BYKEYBOARD);
        return;
    }
    k = 0;
    if (g < 2)
        g = 2;
    switch (w) {
    case VK_UP:    k = pvvis(d, n); break;
    case VK_DOWN:  k = nxvis(n); break;
    case VK_HOME:  k = d->root.kid; break;
    case VK_END:   number(h, d); k = at(d, d->vis - 1); break;
    case VK_PRIOR: number(h, d); i = n->y - g + 1; d->first = d->root.kid; k = at(d, i < 0 ? 0 : i); d->first = 0; d->first = at(d, d->sb[1].pos); break;
    case VK_NEXT:  number(h, d); i = n->y + g - 1; k = at(d, i >= d->vis ? d->vis - 1 : i); break;
    case VK_BACK:  k = n->up != &d->root ? n->up : 0; break;
    case VK_LEFT:
        if (!(n->st & TVIS_EXPANDED))
            k = n->up != &d->root ? n->up : 0;
        else
            expand(h, d, n, TVE_COLLAPSE, 1);
        break;
    case VK_SUBTRACT: expand(h, d, n, TVE_COLLAPSE, 1); break;
    case VK_ADD:      expand(h, d, n, TVE_EXPAND, 1); break;
    case VK_RIGHT:
        if (n->st & TVIS_EXPANDED)
            k = n->kid;
        else
            expand(h, d, n, TVE_EXPAND, 1);
        break;
    case VK_MULTIPLY: {                 /* alles darunter                 */
        struct tn *e = n;
        while (e && !e->nx)
            e = e->up;
        e = e ? e->nx : 0;
        for (k = n; k && k != e; k = nxvis(k))
            expand(h, d, k, TVE_EXPAND, 1);
        k = 0;
        break;
    }
    case VK_F2: beginedit(h, d, n); break;
    }
    if (k)
        choose(h, d, k, TVC_BYKEYBOARD);
}
static void typed(HWND h, struct tv *d, int c)
{
    struct tn *n, *s;
    int k;
    if (!d->cur || c < ' ' || (c == ' ' && !d->find.n) || GetKeyState(VK_CONTROL) < 0)
        return;
    k = cc_typed(&d->find, c);
    n = s = d->cur;
    if (k != 2)
        n = nxvis(n) ? nxvis(n) : d->root.kid;
    for (;;) {
        if (cc_prefix(d->find.s, text(h, d, n))) {
            choose(h, d, n, TVC_BYKEYBOARD);
            return;
        }
        n = nxvis(n) ? nxvis(n) : d->root.kid;
        if (n == s && (k == 2 || !cc_prefix(d->find.s, text(h, d, n))))
            return;
        if (n == s)
            return;
    }
}
static void press(HWND h, struct tv *d, struct tn *n)
{
    struct tn *o = d->hold;
    if (o == n)
        return;
    d->hold = n;
    if (ok(o))
        inval(h, d, o);
    inval(h, d, n);
    inval(h, d, d->cur);
}
static LRESULT mouse(HWND h, struct tv *d, UINT m, WPARAM w, LPARAM l)
{
    POINT p;
    UINT f;
    struct tn *n;
    p.x = (short)LOWORD(l);
    p.y = (short)HIWORD(l);
    switch (m) {
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
        endedit(h, d, 1);
        KillTimer(h, T_EDIT);
        d->was = GetFocus() == h;
        SetFocus(h);
        d->m0 = p;
        n = hit(h, d, p, &f);
        d->btn = m == WM_RBUTTONDOWN;
        if (!d->btn && n && f == TVHT_ONITEMBUTTON) {
            if (!cc_notify(GetParent(h), h, NM_CLICK, 0) && ok(n))
                expand(h, d, n, TVE_TOGGLE, 1);
            d->mode = 0;
            return 0;
        }
        d->mi = f & TVHT_ONITEM ? n : 0;
        d->was = d->was && n && n == d->cur && f == TVHT_ONITEMLABEL;
        d->mode = 1;
        SetCapture(h);
        if (n && (ST(h) & TVS_FULLROWSELECT))
            d->mi = n;
        press(h, d, d->mi);             /* gewaehlt wird beim Loslassen   */
        break;
    case WM_MOUSEMOVE:
        if (d->mode != 1 || (p.x - d->m0.x < 4 && d->m0.x - p.x < 4 && p.y - d->m0.y < 4 && d->m0.y - p.y < 4))
            break;
        d->mode = 0;
        press(h, d, 0);
        ReleaseCapture();
        if (ok(d->mi) && !(ST(h) & TVS_DISABLEDRAGDROP))
            note(h, d, d->btn ? TVN_BEGINRDRAGA : TVN_BEGINDRAGA, 0, 0, d->mi);
        break;
    case WM_LBUTTONUP: case WM_RBUTTONUP:
        if (!d->mode)
            break;
        d->mode = 0;
        if (GetCapture() == h)
            ReleaseCapture();
        press(h, d, 0);
        if (!cc_notify(GetParent(h), h, m == WM_LBUTTONUP ? NM_CLICK : NM_RCLICK, 0) && m == WM_LBUTTONUP && ok(d->mi))
            choose(h, d, d->mi, TVC_BYMOUSE);
        if (m == WM_LBUTTONUP && d->was && (ST(h) & TVS_EDITLABELS))
            SetTimer(h, T_EDIT, 600, 0);
        break;
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        KillTimer(h, T_EDIT);
        d->m0 = p;
        n = hit(h, d, p, &f);
        if (cc_notify(GetParent(h), h, m == WM_LBUTTONDBLCLK ? NM_DBLCLK : NM_RDBLCLK, 0) || m == WM_RBUTTONDBLCLK)
            break;
        if (ok(n) && (f & (TVHT_ONITEM | TVHT_ONITEMBUTTON)))
            expand(h, d, n, TVE_TOGGLE, 1);
        break;
    }
    (void)w;
    return 0;
}
static HIMAGELIST dragimage(HWND h, struct tv *d, struct tn *n)
{
    int x = 0, y = 0, w, hh;
    HDC s, dc;
    HBITMAP b;
    HGDIOBJ o, f;
    HIMAGELIST l;
    RECT r;
    if (!ok(n) || !d->il[0])
        return 0;
    ImageList_GetIconSize(d->il[0], &x, &y);
    w = x + 3 + textw(h, d, n) + 4;
    hh = d->ih;
    s = GetDC(h);
    dc = CreateCompatibleDC(s);
    b = CreateCompatibleBitmap(s, w, hh);
    ReleaseDC(h, s);
    o = SelectObject(dc, b);
    f = SelectObject(dc, fontof(d, n));
    solid(dc, 0, 0, w, hh, RGB(255, 255, 255));
    ImageList_Draw(d->il[0], image(h, d, n, 0), dc, 0, (hh - y) / 2, ILD_TRANSPARENT);
    SetRect(&r, x + 3, 0, w, hh);
    cc_text(dc, &r, text(h, d, n), 0, 2, 0, RGB(255, 255, 255));
    SelectObject(dc, f);
    SelectObject(dc, o);
    DeleteDC(dc);
    if ((l = ImageList_Create(w, hh, ILC_COLOR | ILC_MASK, 1, 1)) != 0)
        ImageList_AddMasked(l, b, RGB(255, 255, 255));
    DeleteObject(b);
    return l;
}
static struct tn *next(HWND h, struct tv *d, UINT code, struct tn *n)
{
    switch (code) {
    case TVGN_ROOT:         return d->root.kid;
    case TVGN_CARET:        return d->cur;
    case TVGN_DROPHILITE:   return d->drop;
    case TVGN_FIRSTVISIBLE: bars(h, d); return d->first;
    case TVGN_LASTVISIBLE:  number(h, d); return d->vis ? at(d, d->vis - 1) : 0;
    }
    if (code == TVGN_CHILD && (!n || HT(n) == TVI_ROOT))
        return d->root.kid;
    if (!ok(n))
        return 0;
    switch (code) {
    case TVGN_NEXT:            return n->nx;
    case TVGN_PREVIOUS:        return n->pv;
    case TVGN_PARENT:          return n->up == &d->root ? 0 : n->up;
    case TVGN_CHILD:           return n->kid;
    case TVGN_NEXTVISIBLE:     return shown(d, n) ? nxvis(n) : 0;
    case TVGN_PREVIOUSVISIBLE: return shown(d, n) ? pvvis(d, n) : 0;
    }
    return 0;
}
LRESULT CALLBACK TreeProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct tv *d = DATA(h);
    struct tn *n = (struct tn *)l;
    int k;
    if (!d && m != WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    switch (m) {
    case WM_NCCREATE:
        if ((d = cc_alloc(sizeof(*d))) == 0)
            return 0;
        SetWindowLongA(h, 0, (LONG)d);
        d->font = cc_font();
        d->bk = GetSysColor(COLOR_WINDOW);
        d->fg = GetSysColor(COLOR_WINDOWTEXT);
        d->ind = 19;
        d->root.st = TVIS_EXPANDED;
        d->root.lev = -1;
        break;
    case WM_CREATE:
        metrics(h, d);
        bars(h, d);
        return 0;
    case WM_DESTROY:
        d->del = d->quiet = 1;
        delitem(h, d, 0);
        break;
    case WM_NCDESTROY:
        if (d->bold)
            DeleteObject(d->bold);
        if (d->dot)
            DeleteObject(d->dot);
        cc_free(d);
        SetWindowLongA(h, 0, 0);
        break;
    case WM_SIZE:
        bars(h, d);
        return 0;
    case WM_STYLECHANGED:
        change(h, d);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT s;
        HGDIOBJ o;
        if (w) {
            GetClientRect(h, &s.rcPaint);
            o = SelectObject((HDC)w, d->font);
            paint(h, d, (HDC)w, &s.rcPaint);
            SelectObject((HDC)w, o);
            return 0;
        }
        BeginPaint(h, &s);
        o = SelectObject(s.hdc, d->font);
        if (!d->quiet)
            paint(h, d, s.hdc, &s.rcPaint);
        SelectObject(s.hdc, o);
        EndPaint(h, &s);
        return 0;
    }
    case WM_SETREDRAW:
        d->quiet = !w;
        if (w)
            change(h, d);
        return 0;
    case WM_SETFONT:
        d->fgen++;
        d->font = w ? (HFONT)w : cc_font();
        if (d->bold)
            DeleteObject(d->bold);
        d->bold = 0;
        metrics(h, d);
        change(h, d);
        return 0;
    case WM_GETFONT:
        return (LRESULT)d->font;
    case WM_SYSCOLORCHANGE: case WM_ENABLE:
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        d->fokus = m == WM_SETFOCUS;
        if (d->fokus && !d->cur && d->root.kid && !d->mode)
            choose(h, d, d->first ? d->first : d->root.kid, TVC_UNKNOWN);
        inval(h, d, d->cur);
        cc_notify(GetParent(h), h, m == WM_SETFOCUS ? NM_SETFOCUS : NM_KILLFOCUS, 0);
        return 0;
    case WM_KEYDOWN: {
        NMTVKEYDOWN q;
        q.wVKey = w;
        q.flags = 0;
        cc_notify(GetParent(h), h, TVN_KEYDOWN, &q.hdr);
        if (w == VK_RETURN)
            cc_notify(GetParent(h), h, NM_RETURN, 0);
        else
            key(h, d, w);
        return 0;
    }
    case WM_CHAR:
        typed(h, d, w);
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MOUSEMOVE: case WM_LBUTTONUP: case WM_RBUTTONUP:
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        return mouse(h, d, m, w, l);
    case WM_CANCELMODE: case WM_CAPTURECHANGED:
        d->mode = 0;
        press(h, d, 0);
        return 0;
    case WM_TIMER:
        if (w == T_EDIT) {
            KillTimer(h, T_EDIT);
            if (GetFocus() == h)
                beginedit(h, d, d->cur);
            return 0;
        }
        break;
    case WM_HSCROLL: case WM_VSCROLL: {
        struct ccsb z;
        int b = m == WM_VSCROLL;
        endedit(h, d, 1);
        z = d->sb[b];
        k = cc_sbmove(h, b ? SB_VERT : SB_HORZ, &z, w, b ? 1 : 16);
        scroll(h, d, b, k);
        return 0;
    }
    case CCE_END:
        endedit(h, d, w);
        return 0;

    case TVM_INSERTITEMA:   return l ? (LRESULT)insert(h, d, (TVINSERTSTRUCTA *)l) : 0;
    case TVM_DELETEITEM:    return delitem(h, d, n);
    case TVM_EXPAND:        return ok(n) ? expand(h, d, n, w, 0) : FALSE;
    case TVM_GETITEMRECT:
        n = l ? *(struct tn **)l : 0;
        return ok(n) ? rect(h, d, n, w, (RECT *)l) : FALSE;
    case TVM_GETCOUNT:      return d->n;
    case TVM_GETINDENT:     return d->ind;
    case TVM_SETINDENT:
        d->ind = (int)w < 5 ? 5 : w;
        change(h, d);
        return 0;
    case TVM_GETIMAGELIST:  return w == TVSIL_NORMAL ? (LRESULT)d->il[0] : w == TVSIL_STATE ? (LRESULT)d->il[1] : 0;
    case TVM_SETIMAGELIST: {
        HIMAGELIST o;
        if (w != TVSIL_NORMAL && w != TVSIL_STATE)
            return 0;
        w = w == TVSIL_STATE;
        o = d->il[w];
        d->il[w] = (HIMAGELIST)l;
        metrics(h, d);
        change(h, d);
        return (LRESULT)o;
    }
    case TVM_GETNEXTITEM:   return (LRESULT)next(h, d, w, n);
    case TVM_SELECTITEM:
        if (n && !ok(n))
            return FALSE;
        switch (w & 15) {
        case TVGN_CARET:
            return choose(h, d, n, TVC_UNKNOWN);
        case TVGN_DROPHILITE: {
            struct tn *o = d->drop;
            if (o)
                o->st &= ~TVIS_DROPHILITED;
            if ((d->drop = n) != 0)
                n->st |= TVIS_DROPHILITED;
            inval(h, d, o);
            inval(h, d, n);
            inval(h, d, d->cur);
            return TRUE;
        }
        case TVGN_FIRSTVISIBLE:
            if (!n)
                return FALSE;
            ensure(h, d, n);
            scroll(h, d, 1, n->y);
            return TRUE;
        }
        return FALSE;
    case TVM_GETITEMA:      return getitem(h, d, (TVITEMA *)l);
    case TVM_SETITEMA:      return setitem(h, d, (TVITEMA *)l);
    case TVM_EDITLABELA:    return (LRESULT)beginedit(h, d, n);
    case TVM_ENDEDITLABELNOW:
        k = d->ed != 0;
        endedit(h, d, !w);
        return k;
    case TVM_GETEDITCONTROL: return (LRESULT)d->ed;
    case TVM_GETVISIBLECOUNT: return page(h, d);
    case TVM_HITTEST: {
        TVHITTESTINFO *q = (TVHITTESTINFO *)l;
        return (LRESULT)(q->hItem = HT(hit(h, d, q->pt, &q->flags)));
    }
    case TVM_CREATEDRAGIMAGE: return (LRESULT)dragimage(h, d, n);
    case TVM_SORTCHILDREN:  return sort(h, d, n, 0, w);
    case TVM_SORTCHILDRENCB: return l ? sort(h, d, (struct tn *)((TVSORTCB *)l)->hParent, (TVSORTCB *)l, w) : FALSE;
    case TVM_ENSUREVISIBLE: return ok(n) ? ensure(h, d, n) : FALSE;
    case TVM_GETISEARCHSTRINGA:
        if (!d->find.n || GetTickCount() - d->find.t > 1000)
            return 0;
        if (l)
            lstrcpyA((char *)l, d->find.s);
        return d->find.n;
    case TVM_GETITEMHEIGHT: return d->ih;
    case TVM_SETITEMHEIGHT:
        k = d->ih;
        d->uh = (int)w < 1 ? 0 : w > 1 ? w & ~1 : 1;
        metrics(h, d);
        change(h, d);
        return k;
    case TVM_GETBKCOLOR:    return d->bk;
    case TVM_SETBKCOLOR:
        k = d->bk;
        d->bk = l == -1 ? GetSysColor(COLOR_WINDOW) : l;
        InvalidateRect(h, 0, FALSE);
        return k;
    case TVM_GETTEXTCOLOR:  return d->fg;
    case TVM_SETTEXTCOLOR:
        k = d->fg;
        d->fg = l == -1 ? GetSysColor(COLOR_WINDOWTEXT) : l;
        InvalidateRect(h, 0, FALSE);
        return k;
    case TVM_GETITEMSTATE:  return ok((struct tn *)w) ? ((struct tn *)w)->st & l : 0;
    case TVM_GETTOOLTIPS:   return (LRESULT)d->tip;
    case TVM_SETTOOLTIPS:   k = (LONG)d->tip; d->tip = (HWND)w; return k;
    }
    return DefWindowProcA(h, m, w, l);
}
