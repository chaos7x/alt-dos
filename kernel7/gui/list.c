/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Listen und Aufklapplisten
 *
 * Ein Eintrag kostet 12 Byte und seinen Text. Gezeichnet wird nur, was sich
 * aendert; verschoben wird mit GuiScrollWindow. */
#include "gi.h"

struct li { char *text; DWORD data; int sel; };
struct lb {
    struct li *it;
    int n, max, top, cur, anchor;       /* cur: Schreibmarke bzw. Auswahl */
    int hext, xoff, colw, itemh, focus, held, on, dirty, ntab;
    int from;                           /* Ziehen: letzter Eintrag */
    HWND combo;                         /* gehoert zu dieser Aufklappliste */
    int tab[8];
};
#define MULTI(w) ((w)->style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL))
#define OWN(w)  ((w)->style & (LBS_OWNERDRAWFIXED | 0x20))
#define STR(w)  (!OWN(w) || (w)->style & LBS_HASSTRINGS)
#define COLS(w) ((w)->style & LBS_MULTICOLUMN)

static HWND lb_parent(struct wnd *w)
{
    struct lb *l = w->data;
    return GuiGetParent(l->combo ? l->combo : w->h);
}
static unsigned lb_id(struct wnd *w)
{
    struct lb *l = w->data;
    return l->combo && W(l->combo) ? W(l->combo)->id : w->id;
}
static int cw(struct wnd *w) { return w->c.x1 - w->c.x0; }
static int rows(struct wnd *w)          /* ganz sichtbare Zeilen, mindestens eine */
{
    struct lb *l = w->data;
    int r = (w->c.y1 - w->c.y0) / l->itemh;
    return r < 1 ? 1 : r;
}
static int page(struct wnd *w)
{
    struct lb *l = w->data;
    int c = COLS(w) ? cw(w) / l->colw : 1;
    return rows(w) * (c < 1 ? 1 : c);
}
static int max_top(struct wnd *w)
{
    struct lb *l = w->data;
    int r = rows(w), m;
    if (!COLS(w))
        return l->n > r ? l->n - r : 0;
    m = (l->n + r - 1) / r - page(w) / r;
    return m > 0 ? m * r : 0;
}
static int item_rc(struct wnd *w, int i, RECT *r)       /* 0 = nicht im Bild */
{
    struct lb *l = w->data;
    int k = i - l->top, n = rows(w), h = w->c.y1 - w->c.y0;
    if (COLS(w)) {
        int c = k >= 0 ? k / n : -((-k + n - 1) / n);
        r->left = c * l->colw;
        r->right = r->left + l->colw;
        r->top = (k - c * n) * l->itemh;
    } else {
        r->left = -l->xoff;
        r->right = l->hext > cw(w) ? l->hext - l->xoff : cw(w);
        if (r->right < cw(w))
            r->right = cw(w);
        r->top = k * l->itemh;
    }
    r->bottom = r->top + l->itemh;
    return k >= 0 && r->top < h && r->left < cw(w);
}
static void item_draw(struct wnd *w, HDC h, int i, int action)
{
    struct lb *l = w->data;
    struct dc *d = DCP(h);
    struct li *t = &l->it[i];
    int sel = MULTI(w) ? t->sel : i == l->cur, foc = l->focus && i == l->cur;
    unsigned f = w->font ? font_df(w->font) : DF_UI;
    RECT r;
    const char *s = t->text;
    if (!item_rc(w, i, &r))
        return;
    if (OWN(w)) {
        DRAWITEMSTRUCT di = { l->combo ? ODT_COMBOBOX : ODT_LISTBOX, (WORD)lb_id(w), (WORD)i,
            (WORD)action, (WORD)((sel ? ODS_SELECTED : 0) | (foc ? ODS_FOCUS : 0)),
            l->combo ? l->combo : w->h, h, r, STR(w) ? t->data : t->data };
        d->font = w->font ? w->font : d->font;
        send(lb_parent(w), WM_DRAWITEM, (WORD)lb_id(w), (DWORD)(uintptr_t)&di);
        return;
    }
    d_fill(d, r.left, r.top, r.right - r.left, l->itemh, sel ? look->pick : d->bg);
    if (s) {
        int x = r.left + 4, k = 0, y = r.top + (l->itemh - font_h(f)) / 2;
        uint32_t c = w->style & WS_DISABLED ? look->gray : sel ? look->pick_text : d->fg;
        for (;;) {
            int n = 0;
            while (s[n] && s[n] != '\t')
                n++;
            d_text(d, x, y, s, n, f, c, DC_NONE);
            if (!s[n])
                break;
            x += text_w(s, n, f);
            while (k < l->ntab && r.left + 4 + l->tab[k] <= x)
                k++;
            x = k < l->ntab ? r.left + 4 + l->tab[k] : x + 32;
            s += n + 1;
        }
    }
    if (foc) {
        d->fg = sel ? look->pick_text : look->text;
        GuiDrawFocusRect(h, &r);
        d->fg = look->text;
    }
}
/* i neu zeichnen, sofort wenn es geht */
static void item_now(struct wnd *w, int i, int action)
{
    struct lb *l = w->data;
    HDC h;
    RECT r;
    if (i < 0 || i >= l->n || !shown(w) || !item_rc(w, i, &r))
        return;
    if (w->noredraw || !EMPTY(w->upd)) {
        GuiInvalidateRect(w->h, &r, 0);
        return;
    }
    h = GuiGetDC(w->h);
    if (h) {
        uint32_t bg = ctl_ground(w, h, CTLCOLOR_LISTBOX);
        if (OWN(w) && action == ODA_FOCUS) {
            /* Programme schalten den Fokusrahmen per XOR um; der Dienst kann
             * nur malen, also bekommen sie den Eintrag ganz */
            d_fill(DCP(h), r.left, r.top, r.right - r.left, r.bottom - r.top, bg);
            action = ODA_DRAWENTIRE;
        }
        item_draw(w, h, i, action);
    }
    GuiReleaseDC(w->h, h);
}
static void bar(struct wnd *w, int which, int hi, int pos)
{
    DWORD bit = which == SB_HORZ ? WS_HSCROLL : WS_VSCROLL;
    struct sb *s = &w->sb[which];
    int show = hi > 0 || w->style & LBS_DISABLENOSCROLL;
    if (!s->on)                         /* beim Anlegen nicht gewollt */
        return;
    if (s->lo || s->hi != hi || s->pos != pos)
        w->nc = 1;
    s->lo = 0;
    s->hi = hi;
    s->pos = pos;
    if (show != ((w->style & bit) != 0)) {
        w->style ^= bit;
        frame_calc(w);
        inval_all(w);
    }
}
static void bars(struct wnd *w)
{
    struct lb *l = w->data;
    int m = max_top(w), top;
    if (w->noredraw) {
        l->dirty = 1;
        return;
    }
    l->dirty = 0;
    top = l->top > m ? m : l->top;
    if (COLS(w))
        top -= top % rows(w);
    if (top != l->top) {
        l->top = top;
        inval(w, 0, 1);
    }
    if (COLS(w))
        bar(w, SB_HORZ, m / rows(w), l->top / rows(w));
    else {
        int x = l->hext - cw(w);
        bar(w, SB_VERT, m, l->top);
        x = x < 0 ? 0 : x;
        if (l->xoff > x) {
            l->xoff = x;
            inval(w, 0, 1);
        }
        bar(w, SB_HORZ, x, l->xoff);
    }
}
static void to_top(struct wnd *w, int t)
{
    struct lb *l = w->data;
    int m, r, d;
    if (l->dirty && !w->noredraw)
        bars(w);
    m = max_top(w);
    r = rows(w);
    t = t > m ? m : t < 0 ? 0 : t;
    if (COLS(w))
        t -= t % r;
    d = t - l->top;
    if (!d)
        return;
    l->top = t;
    if (w->noredraw) {
        l->dirty = 1;
        return;
    }
    if (COLS(w))
        GuiScrollWindow(w->h, -d / r * l->colw, 0, 0, 0);
    else
        GuiScrollWindow(w->h, 0, d > 4096 || d < -4096 ? 0x7FFF : -d * l->itemh, 0, 0);
    bars(w);
}
static void sideways(struct wnd *w, int x)
{
    struct lb *l = w->data;
    int m = l->hext - cw(w), d;
    x = x > m ? m : x;
    x = x < 0 ? 0 : x;
    d = x - l->xoff;
    if (!d)
        return;
    l->xoff = x;
    GuiScrollWindow(w->h, -d, 0, 0, 0);
    bars(w);
}
static void see(struct wnd *w, int i)
{
    struct lb *l = w->data;
    int p;
    if (l->dirty && !w->noredraw)
        bars(w);
    p = page(w);
    if (i < 0)
        return;
    if (i < l->top)
        to_top(w, i);
    else if (i >= l->top + p)
        to_top(w, COLS(w) ? i - p + rows(w) : i - p + 1);
}
static int hit(struct wnd *w, int x, int y)     /* -1 = keiner */
{
    struct lb *l = w->data;
    int i;
    if (x < 0 || y < 0)
        return -1;
    i = y / l->itemh;
    if (COLS(w)) {
        if (i >= rows(w))
            return -1;
        i += x / l->colw * rows(w);
    }
    i += l->top;
    return i < l->n ? i : -1;
}
static void lb_say(struct wnd *w, int code)
{
    struct lb *l = w->data;
    if (l->combo)
        send(l->combo, WM_COMMAND, 1, MAKELONG(w->h, code));
    else if (w->style & LBS_NOTIFY)
        ctl_say(w, code);
}
/* Auswahl: nur a..b (EXTENDEDSEL); zeichnet, was sich aendert */
static void only(struct wnd *w, int a, int b)
{
    struct lb *l = w->data;
    int i, t;
    if (a > b) {
        t = a;
        a = b;
        b = t;
    }
    for (i = 0; i < l->n; i++) {
        int s = i >= a && i <= b;
        if (l->it[i].sel != s) {
            l->it[i].sel = s;
            item_now(w, i, ODA_SELECT);
        }
    }
}
static void caret(struct wnd *w, int i)
{
    struct lb *l = w->data;
    int was = l->cur;
    if (i == was)
        return;
    l->cur = i;
    item_now(w, was, MULTI(w) ? ODA_FOCUS : ODA_SELECT);
    see(w, i);
    item_now(w, i, MULTI(w) ? ODA_FOCUS : ODA_SELECT);
}
static void go(struct wnd *w, int i, int shift, int ctrl)       /* Taste */
{
    struct lb *l = w->data;
    if (!l->n)
        return;
    i = i < 0 ? 0 : i >= l->n ? l->n - 1 : i;
    if (w->style & LBS_EXTENDEDSEL) {
        if (!ctrl) {
            if (!shift || l->anchor < 0)
                l->anchor = i;
            only(w, l->anchor, i);
        }
        caret(w, i);
        if (ctrl)
            return;
    } else if (i == l->cur && !MULTI(w))
        return;
    else
        caret(w, i);
    if (!(w->style & LBS_MULTIPLESEL))
        lb_say(w, LBN_SELCHANGE);
}
static int cmp(struct wnd *w, const char *a, DWORD da, const char *b, DWORD db, int i)
{
    if (STR(w))
        return s_icmp(a ? a : "", b ? b : "");
    {
        struct { WORD type, id; HWND h; WORD i1; DWORD d1; WORD i2; DWORD d2; } c =
            { ODT_LISTBOX, (WORD)lb_id(w), w->h, (WORD)-1, da, (WORD)i, db };
        return (int)send(lb_parent(w), WM_COMPAREITEM, (WORD)lb_id(w), (DWORD)(uintptr_t)&c);
    }
}
static int insert(struct wnd *w, int at, DWORD lp, int sort)
{
    struct lb *l = w->data;
    char *s = 0;
    int i;
    if (l->n == l->max) {
        int m = l->max + (l->max < 64 ? 32 : l->max / 2);
        struct li *t = GuiRealloc(l->it, (unsigned)m * sizeof *t);
        if (!t)
            return LB_ERRSPACE;
        l->it = t;
        l->max = m;
    }
    if (STR(w) && !(s = dup(GUI_PTR(lp))))
        return LB_ERRSPACE;
    if (sort) {
        int lo = 0, hi = l->n;
        while (lo < hi) {
            i = (lo + hi) / 2;
            if (cmp(w, s, lp, l->it[i].text, l->it[i].data, i) < 0)
                hi = i;
            else
                lo = i + 1;
        }
        at = lo;
    }
    if (at < 0 || at > l->n)
        at = l->n;
    for (i = l->n++; i > at; i--)
        l->it[i] = l->it[i - 1];
    l->it[at] = (struct li){ s, STR(w) ? 0 : lp, 0 };
    if (l->cur >= at)
        l->cur++;
    if (l->anchor >= at)
        l->anchor++;
    if (!w->noredraw) {
        RECT r;
        if (item_rc(w, at, &r)) {
            if (!COLS(w))
                r.bottom = w->c.y1 - w->c.y0;
            else
                r = (RECT){ 0, 0, cw(w), w->c.y1 - w->c.y0 };
            GuiInvalidateRect(w->h, &r, 1);
        }
    }
    bars(w);
    return at;
}
static void drop(struct wnd *w, int at)
{
    struct lb *l = w->data;
    int i;
    GuiFree(l->it[at].text);
    for (i = at + 1; i < l->n; i++)
        l->it[i - 1] = l->it[i];
    l->n--;
    if (l->cur > at || l->cur == l->n)
        l->cur--;
    else if (l->cur == at && !MULTI(w))
        l->cur = -1;
    if (l->anchor > at || l->anchor == l->n)
        l->anchor--;
    inval(w, 0, 1);
    bars(w);
}
static int search(struct wnd *w, int from, const char *s, int whole)
{
    struct lb *l = w->data;
    int i, k, n = s_len(s);
    for (k = 1; k <= l->n; k++) {
        const char *t;
        int j;
        i = (from + k) % l->n;
        i = i < 0 ? 0 : i;
        if (!STR(w)) {
            if (l->it[i].data == (DWORD)(uintptr_t)s)
                return i;
            continue;
        }
        t = l->it[i].text;
        for (j = 0; j < n && t[j] && upc(t[j]) == upc(s[j]); j++)
            ;
        if (j == n && (!whole || !t[n]))
            return i;
    }
    return LB_ERR;
}
static void measure(struct wnd *w)
{
    struct lb *l = w->data;
    MEASUREITEMSTRUCT mi = { l->combo ? ODT_COMBOBOX : ODT_LISTBOX, (WORD)lb_id(w), 0, 0,
                             (WORD)font_h(w->font ? font_df(w->font) : DF_UI), 0 };
    l->itemh = 16;
    if (OWN(w)) {
        send(lb_parent(w), WM_MEASUREITEM, (WORD)lb_id(w), (DWORD)(uintptr_t)&mi);
        l->itemh = mi.itemHeight ? (int)mi.itemHeight : 16;
    }
}
static void press(struct wnd *w, int i, int first)      /* Maus auf Eintrag i */
{
    struct lb *l = w->data;
    int shift = (m_keys & NKM_SHIFT) != 0, ctrl = (m_keys & NKM_CTRL) != 0;
    if (i < 0)
        return;
    if (w->style & LBS_EXTENDEDSEL) {
        if (first) {
            if (!shift || l->anchor < 0)
                l->anchor = i;
            l->on = ctrl && !shift ? !l->it[i].sel : 1;
        }
        if (ctrl && !shift) {
            int a = l->from, b = i, k;
            if (first)
                a = b;
            for (k = a < b ? a : b; k <= (a < b ? b : a); k++)
                if (l->it[k].sel != l->on) {
                    l->it[k].sel = l->on;
                    item_now(w, k, ODA_SELECT);
                }
        } else
            only(w, l->anchor, i);
    } else if (w->style & LBS_MULTIPLESEL && first) {
        l->it[i].sel ^= 1;
        item_now(w, i, ODA_SELECT);
    }
    l->from = i;
    caret(w, i);
}
static long lb_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct lb *l = w->data;
    int i, r, shift = (m_keys & NKM_SHIFT) != 0, ctrl = (m_keys & NKM_CTRL) != 0;
    switch (m) {
    case WM_NCCREATE:
        l = w->data = GuiAlloc(sizeof *l);
        if (!l)
            return 0;
        l->cur = l->anchor = -1;
        l->colw = 100;
        if (w->cls->name[0] == 'C') {   /* gehoert zu einer Aufklappliste */
            w->notify = l->combo = (HWND)((CREATESTRUCT *)GUI_PTR(lp))->lpCreateParams;
            w->popup = 1;
        }
        measure(w);
        if (!COLS(w) && !(w->style & (LBS_NOINTEGRALHEIGHT | WS_POPUP)) && w->style & WS_CHILD) {
            r = (w->c.y1 - w->c.y0) % l->itemh;
            if (w->h_ - r > l->itemh)
                w->h_ -= r;
        }
        if (!(w->style & LBS_DISABLENOSCROLL))
            w->style &= ~(WS_VSCROLL | WS_HSCROLL);
        w->sb[0].hi = w->sb[1].hi = 0;
        frame_calc(w);
        return 1;
    case WM_NCDESTROY:
        for (i = 0; i < l->n; i++)
            GuiFree(l->it[i].text);
        GuiFree(l->it);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_ERASEBKGND:
        return 0;                       /* WM_PAINT fuellt selbst, siehe fErase */
    case WM_SETREDRAW:
        w->noredraw = !wp;
        if (wp) {
            if (l->dirty)
                bars(w);
            inval(w, 0, 1);
        }
        return 0;
    case WM_SIZE:
        bars(w);
        if (COLS(w))
            inval(w, 0, 1);
        return 0;
    case WM_ENABLE:
        inval(w, 0, 0);
        return 0;
    case WM_SETFONT:
        w->font = wp;
        inval(w, 0, 1);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        struct dc *d = DCP(dc);
        uint32_t bg;
        int bottom = 0, hh = w->c.y1 - w->c.y0;
        if (!d)
            return 0;
        bg = ctl_ground(w, dc, CTLCOLOR_LISTBOX);
        r = rows(w);
        for (i = l->top; i < l->n; i++) {
            RECT q;
            if (!item_rc(w, i, &q))
                break;
            if (COLS(w) && (i - l->top) % r == r - 1)   /* Rest unter der Spalte */
                d_fill(d, q.left, q.bottom, l->colw, hh - q.bottom, bg);
            if (q.bottom > ps.rcPaint.top && q.top < ps.rcPaint.bottom &&
                q.right > ps.rcPaint.left && q.left < ps.rcPaint.right) {
                if (OWN(w) && ps.fErase)        /* das Programm malt evtl. nur den Text */
                    d_fill(d, q.left, q.top, q.right - q.left, q.bottom - q.top, bg);
                item_draw(w, dc, i, ODA_DRAWENTIRE);
            }
            bottom = q.bottom;
        }
        if (COLS(w)) {
            int k = i - l->top, c = k / r * l->colw;
            if (k % r) {
                d_fill(d, c, bottom, l->colw, hh - bottom, bg);
                c += l->colw;
            }
            d_fill(d, c, 0, cw(w) - c, hh, bg);
        } else
            d_fill(d, 0, bottom, cw(w), hh - bottom, bg);
        if (!l->n && l->focus && !l->combo && !OWN(w)) {
            RECT q = { 0, 0, cw(w), l->itemh };
            GuiDrawFocusRect(dc, &q);
        }
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        l->focus = m == WM_SETFOCUS;
        if (l->focus && l->cur < 0 && l->n && MULTI(w))
            l->cur = l->top;
        item_now(w, l->cur, ODA_FOCUS);
        if (!l->n)
            inval(w, 0, 0);
        lb_say(w, l->focus ? LBN_SETFOCUS : LBN_KILLFOCUS);
        return 0;

    /* --- Maus --- */
    case WM_LBUTTONDOWN:
        if (!l->combo) {
            GuiSetFocus(h);
            if (W(h) != w)
                return 0;
        }
        i = hit(w, GET_X(lp), GET_Y(lp));
        if (i < 0)
            return 0;
        if (OWN(w) && !l->combo && w->style & LBS_NOTIFY) {
            /* wie Windows: das Elternfenster darf daraus ein Ziehen machen */
            long k = send(lb_parent(w), 0x0131, (WORD)i, MAKELONG(GET_X(lp), GET_Y(lp)));
            if (W(h) != w || k)
                return 0;
        }
        l->held = 1;
        GuiSetCapture(h);
        GuiSetTimer(h, 0xFFF0, 60);
        press(w, i, 1);
        return 0;
    case WM_MOUSEMOVE:
        if (l->combo && !l->held) {     /* aufgeklappt folgt die Auswahl */
            i = hit(w, GET_X(lp), GET_Y(lp));
            if (i >= 0 && i != l->cur && GET_X(lp) < cw(w) && i < l->top + rows(w))
                caret(w, i);
            return 0;
        }
        if (l->held && h_capture == h) {
            i = hit(w, GET_X(lp), GET_Y(lp));
            if (i >= 0 && i != l->from && GET_Y(lp) < rows(w) * l->itemh && GET_X(lp) < cw(w))
                press(w, i, 0);
        }
        return 0;
    case WM_TIMER:                      /* ueber den Rand hinaus gezogen */
        if (wp == 0xFFF0 && h_capture != h) {   /* ein Dialog nahm die Maus weg */
            l->held = 0;
            GuiKillTimer(h, 0xFFF0);
        } else if (wp == 0xFFF0 && l->held) {
            POINT p = { m_x, m_y };
            GuiScreenToClient(h, &p);
            if (p.y < 0 && l->from > 0)
                press(w, l->from - 1, 0);
            else if (p.y >= w->c.y1 - w->c.y0 && l->from < l->n - 1)
                press(w, l->from + 1, 0);
        }
        return 0;
    case WM_LBUTTONUP:
        if (l->held) {
            l->held = 0;
            GuiKillTimer(h, 0xFFF0);
            GuiReleaseCapture();
            i = hit(w, GET_X(lp), GET_Y(lp));
            if (l->combo && (i < 0 || GET_X(lp) >= cw(w)))
                return 0;
            lb_say(w, LBN_SELCHANGE);
        } else if (l->combo && hit(w, GET_X(lp), GET_Y(lp)) >= 0)
            lb_say(w, LBN_SELCHANGE);   /* vom Knopf heruntergezogen */
        return 0;
    case WM_LBUTTONDBLCLK:
        i = hit(w, GET_X(lp), GET_Y(lp));
        if (i >= 0) {
            if (OWN(w) && !l->combo && w->style & LBS_NOTIFY &&
                send(lb_parent(w), 0x0131, (WORD)i, MAKELONG(GET_X(lp), GET_Y(lp))) == 2)
                return 0;
            if (W(h) == w)
                lb_say(w, LBN_DBLCLK);
        }
        return 0;
    case WM_MOUSEWHEEL: {
        int d = -(int)(int16_t)wp / 40;
        if (COLS(w))
            to_top(w, l->top + (d < 0 ? -rows(w) : rows(w)));
        else
            to_top(w, l->top + d);
        return 0;
    }
    case WM_VSCROLL:
    case WM_HSCROLL: {
        int s = COLS(w) ? rows(w) : 1, p = COLS(w) ? page(w) : page(w) - 1, t = l->top;
        if (m == WM_HSCROLL && !COLS(w)) {
            int x = l->xoff;
            x = wp == SB_LINEUP ? x - 16 : wp == SB_LINEDOWN ? x + 16 : wp == SB_PAGEUP ? x - cw(w) + 16
                : wp == SB_PAGEDOWN ? x + cw(w) - 16 : wp == SB_THUMBTRACK || wp == SB_THUMBPOSITION
                ? (int)LOWORD(lp) : wp == SB_TOP ? 0 : wp == SB_BOTTOM ? l->hext : x;
            sideways(w, x);
            return 0;
        }
        p = p < s ? s : p;
        t = wp == SB_LINEUP ? t - s : wp == SB_LINEDOWN ? t + s : wp == SB_PAGEUP ? t - p
            : wp == SB_PAGEDOWN ? t + p : wp == SB_THUMBTRACK || wp == SB_THUMBPOSITION
            ? (int)LOWORD(lp) * s : wp == SB_TOP ? 0 : wp == SB_BOTTOM ? l->n : t;
        to_top(w, t);
        return 0;
    }

    /* --- Tasten --- */
    case WM_KEYDOWN:
        i = l->cur;
        if (w->style & LBS_WANTKEYBOARDINPUT) {
            long k = send(lb_parent(w), WM_VKEYTOITEM, wp, MAKELONG(h, l->cur));
            if (k == -2 || W(h) != w)
                return 0;
            if (k >= 0) {
                go(w, (int)k, 0, 0);
                return 0;
            }
        }
        r = COLS(w) ? rows(w) : 0;
        switch (wp) {
        case VK_UP:    go(w, i - 1, shift, ctrl); break;
        case VK_DOWN:  go(w, i + 1, shift, ctrl); break;
        case VK_LEFT:
            if (r)
                go(w, i >= r ? i - r : i, shift, ctrl);
            else if (l->hext > cw(w))
                sideways(w, l->xoff - 16);
            else
                go(w, i - 1, shift, ctrl);
            break;
        case VK_RIGHT:
            if (r)
                go(w, i + r < l->n ? i + r : (i / r < (l->n - 1) / r ? l->n - 1 : i), shift, ctrl);
            else if (l->hext > cw(w))
                sideways(w, l->xoff + 16);
            else
                go(w, i + 1, shift, ctrl);
            break;
        case VK_PRIOR: go(w, i - (page(w) > 1 ? page(w) - 1 : 1), shift, ctrl); break;
        case VK_NEXT:  go(w, i + (page(w) > 1 ? page(w) - 1 : 1), shift, ctrl); break;
        case VK_HOME:  go(w, 0, shift, ctrl); break;
        case VK_END:   go(w, l->n - 1, shift, ctrl); break;
        case VK_SPACE:
            if (MULTI(w) && i >= 0) {
                if (w->style & LBS_EXTENDEDSEL && !ctrl) {
                    l->anchor = i;
                    only(w, i, i);
                } else {
                    l->it[i].sel ^= 1;
                    item_now(w, i, ODA_SELECT);
                }
                lb_say(w, LBN_SELCHANGE);
            }
            break;
        }
        return 0;
    case WM_CHAR:
        if (wp <= 32)
            return 0;
        if (w->style & LBS_WANTKEYBOARDINPUT) {
            long k = send(lb_parent(w), WM_CHARTOITEM, wp, MAKELONG(h, l->cur));
            if (k == -2 || W(h) != w)
                return 0;
            if (k >= 0) {
                go(w, (int)k, 0, 0);
                return 0;
            }
        }
        if (STR(w)) {
            char s[2] = { (char)wp, 0 };
            i = search(w, l->cur, s, 0);
            if (i >= 0)
                go(w, i, 0, 0);
        }
        return 0;

    /* --- Auftraege --- */
    case LB_ADDSTRING:
        return insert(w, -1, lp, (w->style & LBS_SORT) != 0);
    case LB_INSERTSTRING:
        return insert(w, (int)wp, lp, 0);
    case LB_DELETESTRING:
        if (wp >= (unsigned)l->n)
            return LB_ERR;
        drop(w, (int)wp);
        return l->n;
    case LB_RESETCONTENT:
        for (i = 0; i < l->n; i++)
            GuiFree(l->it[i].text);
        GuiFree(l->it);
        l->it = 0;
        l->n = l->max = l->top = l->xoff = 0;
        l->cur = l->anchor = -1;
        inval(w, 0, 1);
        bars(w);
        return 0;
    case LB_GETCOUNT:   return l->n;
    case LB_GETTOPINDEX: return l->top;
    case LB_SETTOPINDEX:
        to_top(w, (int)wp);
        return 0;
    case LB_GETCURSEL:
        return l->cur;
    case LB_SETCURSEL:
        if (MULTI(w))
            return LB_ERR;
        i = (int)(int16_t)wp == -1 ? -1 : (int)wp;
        if (i >= l->n)
            return LB_ERR;
        caret(w, i);
        see(w, i);
        return i;
    case LB_GETCARETINDEX:
        return l->cur < 0 ? 0 : l->cur;
    case LB_SETCARETINDEX:
        if (wp >= (unsigned)l->n)
            return LB_ERR;
        caret(w, (int)wp);
        return 0;
    case LB_GETANCHORINDEX: return l->anchor;
    case LB_SETANCHORINDEX: l->anchor = (int)wp; return 0;
    case LB_GETSEL:
        return wp >= (unsigned)l->n ? LB_ERR : MULTI(w) ? l->it[wp].sel : (int)wp == l->cur;
    case LB_SETSEL:
        if (!MULTI(w))
            return LB_ERR;
        if (LOWORD(lp) == 0xFFFF) {
            for (i = 0; i < l->n; i++)
                if (l->it[i].sel != (wp != 0)) {
                    l->it[i].sel = wp != 0;
                    item_now(w, i, ODA_SELECT);
                }
            return 0;
        }
        if (lp >= (unsigned)l->n)
            return LB_ERR;
        l->anchor = (int)lp;
        if (l->it[lp].sel != (wp != 0)) {
            l->it[lp].sel = wp != 0;
            item_now(w, (int)lp, ODA_SELECT);
        }
        if (wp) {
            caret(w, (int)lp);
            see(w, (int)lp);
        }
        return 0;
    case LB_SELITEMRANGE: {
        int b = HIWORD(lp);
        for (i = LOWORD(lp); i <= b && i < l->n; i++)
            if (l->it[i].sel != (wp != 0)) {
                l->it[i].sel = wp != 0;
                item_now(w, i, ODA_SELECT);
            }
        return 0;
    }
    case LB_GETSELCOUNT:
    case LB_GETSELITEMS: {
        int *out = GUI_PTR(lp), k = 0;
        if (!MULTI(w))
            return LB_ERR;
        for (i = 0; i < l->n; i++)
            if (l->it[i].sel) {
                if (m == LB_GETSELITEMS) {
                    if (k == (int)wp)
                        break;
                    out[k] = i;
                }
                k++;
            }
        return k;
    }
    case LB_GETTEXT:
        if (wp >= (unsigned)l->n)
            return LB_ERR;
        if (!STR(w)) {
            *(DWORD *)GUI_PTR(lp) = l->it[wp].data;
            return 4;
        }
        s_cpy(GUI_PTR(lp), l->it[wp].text, 0x7FFFFFFF);
        return s_len(l->it[wp].text);
    case LB_GETTEXTLEN:
        return wp >= (unsigned)l->n ? LB_ERR : STR(w) ? s_len(l->it[wp].text) : 4;
    case LB_GETITEMDATA:
        return wp >= (unsigned)l->n ? LB_ERR : (long)l->it[wp].data;
    case LB_SETITEMDATA:
        if (wp >= (unsigned)l->n)
            return LB_ERR;
        l->it[wp].data = lp;
        return 0;
    case LB_FINDSTRING:
        return search(w, (int)(int16_t)wp, GUI_PTR(lp), 0);
    case LB_FINDSTRINGEXACT:
        return search(w, (int)(int16_t)wp, GUI_PTR(lp), 1);
    case LB_SELECTSTRING:
        i = search(w, (int)(int16_t)wp, GUI_PTR(lp), 0);
        if (i >= 0)
            send(h, LB_SETCURSEL, (WORD)i, 0);
        return i;
    case LB_GETITEMRECT:
        return item_rc(w, (int)wp, GUI_PTR(lp));
    case LB_SETCOLUMNWIDTH:
        l->colw = (int)wp < 8 ? 8 : (int)wp;
        inval(w, 0, 1);
        bars(w);
        return 0;
    case LB_SETHORIZONTALEXTENT:
        if (l->hext != (int)wp) {
            l->hext = (int)wp;
            bars(w);
        }
        return 0;
    case LB_GETHORIZONTALEXTENT: return l->hext;
    case LB_GETITEMHEIGHT: return l->itemh;
    case LB_SETITEMHEIGHT:
        l->itemh = LOWORD(lp) ? LOWORD(lp) : 1;
        inval(w, 0, 1);
        bars(w);
        return 0;
    case LB_SETTABSTOPS: {
        const int *t = GUI_PTR(lp);
        l->ntab = wp > 8 ? 8 : (int)wp;
        for (i = 0; i < l->ntab; i++)   /* in Viertelbreiten */
            l->tab[i] = t[i] * dlg_unit() / 4;
        inval(w, 0, 1);
        return 1;
    }
    case WM_SYSCOMMAND:
        if (l->combo) {                 /* Klick anderswo */
            send(l->combo, CB_SHOWDROPDOWN, 0, 0);
            return 0;
        }
        break;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* --- Aufklappliste ---------------------------------------------------------------------------- */

struct cb { HWND edit, list; int itemh, dropped, height, busy, focus, was; };
HWND drop_open;                         /* offene Aufklappliste */
#define ARROWW  17
#define CB_EDIT(w) (((w)->style & 3) != CBS_DROPDOWNLIST)

static void cb_paint(struct wnd *w, HDC h)
{
    struct cb *c = w->data;
    struct dc *d = DCP(h);
    int x = w->w - ARROWW, y = w->h_, sel = (int)send(c->list, LB_GETCURSEL, 0, 0);
    static const uint8_t down[4] = { 0xFE, 0x7C, 0x38, 0x10 };
    uint32_t bg = ctl_ground(w, h, CTLCOLOR_LISTBOX);
    d_edge(d, 0, 0, w->w, y, look->frame);
    d_edge(d, x, 0, ARROWW, y, look->frame);
    d_fill(d, x + 1, 1, ARROWW - 2, y - 2, look->face);
    d_box(d, x + 1, 1, ARROWW - 2, y - 2, c->dropped);
    d_mono(d, x + 5, (y - 4) / 2, 8, 4, down, 1, w->style & WS_DISABLED ? look->gray : look->face_text);
    d_fill(d, 1, 1, x - 1, y - 2, bg);
    if (CB_EDIT(w) || sel < 0)
        return;
    if (w->style & CBS_OWNERDRAWFIXED) {
        int on = c->focus && !c->dropped;
        DRAWITEMSTRUCT di = { ODT_COMBOBOX, (WORD)w->id, (WORD)sel, ODA_DRAWENTIRE,
            (WORD)(on ? ODS_SELECTED | ODS_FOCUS : 0), w->h, h, { 2, 2, x - 1, y - 2 },
            (DWORD)send(c->list, LB_GETITEMDATA, (WORD)sel, 0) };
        d->font = w->font ? w->font : d->font;
        send(GuiGetParent(w->h), WM_DRAWITEM, (WORD)w->id, (DWORD)(uintptr_t)&di);
    } else {
        int on = c->focus && !c->dropped, n = (int)send(c->list, LB_GETTEXTLEN, (WORD)sel, 0);
        unsigned f = w->font ? font_df(w->font) : DF_UI;
        char *s = GuiAlloc((unsigned)n + 1);
        if (!s)
            return;
        send(c->list, LB_GETTEXT, (WORD)sel, (DWORD)(uintptr_t)s);
        if (on)
            d_fill(d, 2, 2, x - 3, y - 4, look->pick);
        while (n && text_w(s, n, f) > x - 8)
            n--;
        d_text(d, 5, (y - font_h(f)) / 2, s, n, f, w->style & WS_DISABLED ? look->gray : on ? look->pick_text
                                                                          : look->text, DC_NONE);
        GuiFree(s);
    }
}
static void cb_layout(struct wnd *w)    /* die Hoehe gilt mit Liste */
{
    struct cb *c = w->data;
    int fix = c->itemh + 6;
    if (w->h_ != fix) {
        c->height = w->h_ < fix + 3 * 16 ? fix + 8 * 16 : w->h_;
        c->busy = 1;
        place(w, w->x, w->y, w->w, fix);
        c->busy = 0;
    }
    if (c->edit)
        GuiMoveWindow(c->edit, 1, 1, w->w - ARROWW - 1, fix - 2, 1);
}
static void cb_text(struct wnd *w)      /* Eingabefeld zeigt die Auswahl */
{
    struct cb *c = w->data;
    int i = (int)send(c->list, LB_GETCURSEL, 0, 0);
    char *s;
    if (!c->edit) {
        inval(w, 0, 0);
        return;
    }
    s = i < 0 ? 0 : GuiAlloc((unsigned)send(c->list, LB_GETTEXTLEN, (WORD)i, 0) + 1);
    if (s)
        send(c->list, LB_GETTEXT, (WORD)i, (DWORD)(uintptr_t)s);
    c->busy = 1;
    send(c->edit, WM_SETTEXT, 0, (DWORD)(uintptr_t)(s ? s : ""));
    send(c->edit, EM_SETSEL, 0, MAKELONG(0, -1));
    c->busy = 0;
    GuiFree(s);
}
static void cb_drop(struct wnd *w, int on)
{
    struct cb *c = w->data;
    struct wnd *l = W(c->list);
    HWND h = w->h;
    if (c->dropped == on || !l)
        return;
    if (on) {
        POINT p = { 0, w->h_ - 1 };
        int n = (int)send(c->list, LB_GETCOUNT, 0, 0), ih = (int)send(c->list, LB_GETITEMHEIGHT, 0, 0);
        int room = (c->height - w->h_) / ih;
        ctl_say(w, CBN_DROPDOWN);       /* darf sie noch fuellen */
        if (W(h) != w)
            return;
        n = (int)send(c->list, LB_GETCOUNT, 0, 0);
        room = room < 3 ? 3 : room;
        n = n < 1 ? 1 : n > room ? room : n;
        GuiClientToScreen(h, &p);
        l->owner = top_of(w);
        place(l, p.x, p.y, w->w, n * ih + 2);
        c->was = (int)send(c->list, LB_GETCURSEL, 0, 0);
        c->dropped = 1;
        drop_open = h;
        GuiShowWindow(c->list, SW_SHOW);
        inval(w, 0, 0);
    } else {
        c->dropped = 0;
        drop_open = 0;
        if (h_capture == c->list)
            GuiReleaseCapture();
        GuiShowWindow(c->list, SW_HIDE);
        inval(w, 0, 0);
        ctl_say(w, CBN_CLOSEUP);
    }
}
static int cb_key(struct wnd *w, unsigned vk)   /* 1 = verbraucht */
{
    struct cb *c = w->data;
    HWND h = w->h;
    int i, n, was;
    if (vk == VK_F4 || (m_keys & NKM_ALT && (vk == VK_DOWN || vk == VK_UP))) {
        cb_drop(w, !c->dropped);
        return 1;
    }
    if (c->dropped && (vk == VK_RETURN || vk == VK_ESCAPE)) {
        if (vk == VK_ESCAPE)
            send(c->list, LB_SETCURSEL, (WORD)c->was, 0);
        cb_text(w);
        cb_drop(w, 0);
        return 1;
    }
    if (vk != VK_UP && vk != VK_DOWN && vk != VK_PRIOR && vk != VK_NEXT &&
        (c->edit || (vk != VK_HOME && vk != VK_END)))
        return 0;
    n = (int)send(c->list, LB_GETCOUNT, 0, 0);
    was = i = (int)send(c->list, LB_GETCURSEL, 0, 0);
    i = vk == VK_UP ? i - 1 : vk == VK_DOWN ? i + 1 : vk == VK_PRIOR ? i - 7 : vk == VK_NEXT ? i + 7
        : vk == VK_HOME ? 0 : n - 1;
    i = i >= n ? n - 1 : i < 0 ? 0 : i;
    if (n && i != was) {
        send(c->list, LB_SETCURSEL, (WORD)i, 0);
        cb_text(w);
        if (W(h) == w)
            ctl_say(w, CBN_SELCHANGE);
    }
    return 1;
}
static long cbedit_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h), *p = w->parent;
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && cb_key(p, wp))
        return 0;
    if (m == WM_CHAR && (wp == 13 || wp == 27))
        return 0;
    if (m == WM_GETDLGCODE && ((struct cb *)p->data)->dropped)
        return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
    return w->cls->proc(h, m, wp, lp);
}
static long cb_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct cb *c = w->data;
    long r;
    switch (m) {
    case WM_NCCREATE:
        c = w->data = GuiAlloc(sizeof *c);
        if (!c)
            return 0;
        w->style &= ~(WS_VSCROLL | WS_HSCROLL | WS_BORDER);
        w->sb[1].on = 0;
        frame_calc(w);
        c->list = GuiCreateWindow(0, "ComboLBox", 0, WS_POPUP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY |
                                  LBS_NOINTEGRALHEIGHT | (w->style & CBS_SORT ? LBS_SORT : 0) |
                                  (w->style & CBS_OWNERDRAWFIXED ? LBS_OWNERDRAWFIXED : 0) |
                                  (w->style & CBS_HASSTRINGS ? LBS_HASSTRINGS : 0), 0, 0, w->w, 50,
                                  h, 1, h);
        if (!c->list)
            return 0;
        c->itemh = 16;
        if (w->style & CBS_OWNERDRAWFIXED) {
            c->itemh = (int)send(c->list, LB_GETITEMHEIGHT, 0, 0);
            c->itemh = c->itemh < 15 ? 15 : c->itemh;
        }
        if (CB_EDIT(w)) {
            c->edit = GuiCreateWindow(0, "EDIT", w->text, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 1, 1,
                                      20, 16, h, 1001, 0);
            if (W(c->edit))
                W(c->edit)->proc = cbedit_proc;
        }
        return 1;
    case WM_SIZE:
        if (!c->busy)
            cb_layout(w);
        return 0;
    case WM_DESTROY:
        if (drop_open == h)
            drop_open = 0;
        c->dropped = 0;
        GuiDestroyWindow(c->list);
        return 0;
    case WM_GETDLGCODE:
        return c->dropped ? DLGC_WANTALLKEYS | DLGC_WANTCHARS : DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        if (dc)
            cb_paint(w, dc);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_ENABLE:
        if (c->edit)
            GuiEnableWindow(c->edit, (BOOL)wp);
        inval(w, 0, 0);
        return 0;
    case WM_SETFONT:
        w->font = wp;
        send(c->list, m, wp, lp);
        if (c->edit)
            send(c->edit, m, wp, lp);
        inval(w, 0, 0);
        return 0;
    case WM_SETREDRAW:
        send(c->list, m, wp, lp);
        break;
    case WM_SETFOCUS:
        if (c->edit) {
            GuiSetFocus(c->edit);
            send(c->edit, EM_SETSEL, 0, MAKELONG(0, -1));
            return 0;
        }
        c->focus = 1;
        inval(w, 0, 0);
        ctl_say(w, CBN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        if (c->edit)
            return 0;
        c->focus = 0;
        inval(w, 0, 0);
        if (c->dropped)
            cb_drop(w, 0);
        ctl_say(w, CBN_KILLFOCUS);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (h_focus != h && !(c->edit && h_focus == c->edit))
            GuiSetFocus(h);
        if (W(h) == w && (!c->edit || GET_X(lp) >= w->w - ARROWW))
            cb_drop(w, !c->dropped);
        return 0;
    case WM_MOUSEWHEEL:
        cb_key(w, (int16_t)wp > 0 ? VK_UP : VK_DOWN);
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (!cb_key(w, wp))
            break;
        return 0;
    case WM_CHAR:
        if (wp > 32) {                  /* zum naechsten mit diesem Anfang */
            char s[2] = { (char)wp, 0 };
            r = send(c->list, LB_FINDSTRING, (WORD)send(c->list, LB_GETCURSEL, 0, 0),
                     (DWORD)(uintptr_t)s);
            if (w->style & CBS_OWNERDRAWFIXED && !(w->style & CBS_HASSTRINGS))
                r = -1;
            if (r >= 0) {
                send(c->list, LB_SETCURSEL, (WORD)r, 0);
                cb_text(w);
                ctl_say(w, CBN_SELCHANGE);
            }
        }
        return 0;
    case WM_COMMAND: {
        int code = HIWORD(lp);
        if (LOWORD(lp) == c->list) {
            if (code == LBN_SELCHANGE) {
                cb_text(w);
                cb_drop(w, 0);
                if (W(h) == w)
                    ctl_say(w, CBN_SELCHANGE);
            }
        } else if (LOWORD(lp) == c->edit && !c->busy) {
            if (code == EN_SETFOCUS)
                ctl_say(w, CBN_SETFOCUS);
            else if (code == EN_KILLFOCUS) {
                if (c->dropped)
                    cb_drop(w, 0);
                ctl_say(w, CBN_KILLFOCUS);
            } else if (code == EN_CHANGE)
                ctl_say(w, CBN_EDITCHANGE);
            else if (code == 0x400)
                ctl_say(w, CBN_EDITUPDATE);
        }
        return 0;
    }
    case WM_SETTEXT:
    case WM_GETTEXT:
    case WM_GETTEXTLENGTH:
        if (c->edit)
            return send(c->edit, m, wp, lp);
        r = send(c->list, LB_GETCURSEL, 0, 0);
        if (m == WM_SETTEXT || r < 0)
            break;
        if (m == WM_GETTEXT) {
            char *s = GuiAlloc((unsigned)send(c->list, LB_GETTEXTLEN, (WORD)r, 0) + 1);
            if (!s)
                return 0;
            send(c->list, LB_GETTEXT, (WORD)r, (DWORD)(uintptr_t)s);
            s_cpy(GUI_PTR(lp), s, (int)wp);
            GuiFree(s);
            return s_len(GUI_PTR(lp));
        }
        return send(c->list, LB_GETTEXTLEN, (WORD)r, 0);
    case WM_CUT: case WM_COPY: case WM_PASTE: case WM_CLEAR:
        return c->edit ? send(c->edit, m, wp, lp) : 0;
    case CB_GETEDITSEL: return c->edit ? send(c->edit, EM_GETSEL, 0, 0) : CB_ERR;
    case CB_SETEDITSEL: return c->edit ? send(c->edit, EM_SETSEL, 0, lp) : CB_ERR;
    case CB_LIMITTEXT:  return c->edit ? send(c->edit, EM_LIMITTEXT, wp, 0) : 0;
    case CB_ADDSTRING:  return send(c->list, LB_ADDSTRING, 0, lp);
    case CB_INSERTSTRING: return send(c->list, LB_INSERTSTRING, wp, lp);
    case CB_DELETESTRING: return send(c->list, LB_DELETESTRING, wp, lp);
    case CB_GETCOUNT:   return send(c->list, LB_GETCOUNT, 0, 0);
    case CB_GETCURSEL:  return send(c->list, LB_GETCURSEL, 0, 0);
    case CB_GETLBTEXT:  return send(c->list, LB_GETTEXT, wp, lp);
    case CB_GETLBTEXTLEN: return send(c->list, LB_GETTEXTLEN, wp, lp);
    case CB_GETITEMDATA: return send(c->list, LB_GETITEMDATA, wp, lp);
    case CB_SETITEMDATA: return send(c->list, LB_SETITEMDATA, wp, lp);
    case CB_FINDSTRING: return send(c->list, LB_FINDSTRING, wp, lp);
    case CB_FINDSTRINGEXACT: return send(c->list, LB_FINDSTRINGEXACT, wp, lp);
    case CB_GETDROPPEDSTATE: return c->dropped;
    case CB_SHOWDROPDOWN:
        cb_drop(w, wp != 0);
        return 1;
    case CB_RESETCONTENT:
        send(c->list, LB_RESETCONTENT, 0, 0);
        cb_text(w);
        return 0;
    case CB_SELECTSTRING:
        r = send(c->list, LB_FINDSTRING, wp, lp);
        if (r < 0)
            return CB_ERR;
        wp = (WORD)r;
        /* fall through */
    case CB_SETCURSEL:
        r = send(c->list, LB_SETCURSEL, wp, 0);
        cb_text(w);
        return r;
    case CB_SETITEMHEIGHT:
        if ((int16_t)wp == -1)
            c->itemh = (int)LOWORD(lp);
        else
            send(c->list, LB_SETITEMHEIGHT, 0, lp);
        cb_layout(w);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
void list_init(void)
{
    GuiRegisterClass("LISTBOX", lb_proc, CS_DBLCLKS, 0, 0, 0);
    GuiRegisterClass("ComboLBox", lb_proc, 0, 0, 0, 0);
    GuiRegisterClass("COMBOBOX", cb_proc, CS_DBLCLKS, 0, 0, 0);
}
