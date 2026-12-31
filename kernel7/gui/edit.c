/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Eingabefeld mit mehreren Zeilen (ES_MULTILINE)
 *
 * ctl.c kennt diesen Teil nur schwach: build.sh holt ihn mit -u med_proc in die
 * Programme, die ihn brauchen. Der Text steht am Stueck, Zeilen enden mit CR LF; ln
 * nennt den Anfang jeder Zeile auf dem Bildschirm. Ohne ES_AUTOHSCROLL wird am Rand
 * umgebrochen. */
#include "gi.h"

struct med {
    char *s, *old;                      /* old: vor der letzten Aenderung */
    int n, limit, a, b;                 /* Auswahl, b = Schreibmarke */
    int *ln, nl, cap;
    int top, x, want;                   /* erste Zeile, Verschiebung, Spalte bei Auf/Ab */
    int focus, held, mod, bar, busy;    /* bar: WS_VSCROLL war gewuenscht */
};
#define EPAD    3
#define ETOP    1
static unsigned face(struct wnd *w) { return w->font ? font_df(w->font) : DF_UI; }
static int rows(struct wnd *w)
{
    int v = (w->c.y1 - w->c.y0 - ETOP) / font_h(face(w));
    return v < 1 ? 1 : v;
}
static void add(struct med *e, int at)
{
    if (e->nl == e->cap) {
        int c = e->cap ? e->cap * 2 : 32, *t = GuiAlloc((unsigned)c * sizeof *t);
        if (!t)
            return;
        memcpy(t, e->ln, (unsigned)e->nl * sizeof *t);
        GuiFree(e->ln);
        e->ln = t;
        e->cap = c;
    }
    e->ln[e->nl++] = at;
}
static void lines(struct wnd *w, struct med *e)
{
    unsigned f = face(w);
    int i = 0, x = 0, gap = 0, wid = w->style & ES_AUTOHSCROLL ? 0 : w->c.x1 - w->c.x0 - 2 * EPAD;
    e->nl = 0;
    add(e, 0);
    while (i < e->n && e->nl) {
        char c = e->s[i];
        if (c == '\n') {
            add(e, ++i);
            x = gap = 0;
        } else if (c == '\r')
            i++;
        else {
            x += text_w(&c, 1, f);
            if (wid > 0 && x > wid && c != ' ' && i > e->ln[e->nl - 1]) {
                i = gap ? gap : i;
                add(e, i);
                x = gap = 0;
                continue;
            }
            i++;
            if (c == ' ')
                gap = i;
        }
    }
}
static int stop(struct med *e, int i)   /* Ende der Zeile ohne CR LF */
{
    int z = i + 1 < e->nl ? e->ln[i + 1] : e->n;
    while (z > e->ln[i] && (e->s[z - 1] == '\n' || e->s[z - 1] == '\r'))
        z--;
    return z;
}
static int row(struct med *e, int at)
{
    int lo = 0, hi = e->nl - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (e->ln[m] <= at)
            lo = m;
        else
            hi = m - 1;
    }
    return lo;
}
static void dirty(struct wnd *w, struct med *e, int r0, int r1)
{
    int h = font_h(face(w));
    struct rc r = { 0, ETOP + (r0 - e->top) * h, w->c.x1 - w->c.x0, ETOP + (r1 + 1 - e->top) * h };
    if (r0 <= e->top)
        r.y0 = 0;
    if (r1 >= e->nl - 1)
        r.y1 = w->c.y1 - w->c.y0;
    if (r.y0 < r.y1)
        inval(w, &r, 0);
}
static void bar(struct wnd *w, struct med *e)
{
    if (!e->bar || e->busy)
        return;
    e->busy = 1;
    GuiSetScrollRange(w->h, SB_VERT, 0, e->nl > rows(w) ? e->nl - rows(w) : 0, 1);
    lines(w, e);                        /* der Balken nimmt Platz weg */
    GuiSetScrollRange(w->h, SB_VERT, 0, e->nl > rows(w) ? e->nl - rows(w) : 0, 1);
    e->busy = 0;
}
static void top_to(struct wnd *w, struct med *e, int t)
{
    int max = e->nl - rows(w);
    t = t > max ? max : t;
    t = t < 0 ? 0 : t;
    if (t != e->top)
        inval(w, 0, 0);
    e->top = t;
    if (e->bar)
        GuiSetScrollPos(w->h, SB_VERT, t, 1);
}
static void show(struct wnd *w, struct med *e)  /* die Schreibmarke ins Bild */
{
    int r = row(e, e->b), v = rows(w), x, cw = w->c.x1 - w->c.x0 - 2 * EPAD, was = e->x;
    top_to(w, e, r < e->top ? r : r >= e->top + v ? r - v + 1 : e->top);
    if (w->style & ES_AUTOHSCROLL) {
        x = text_w(e->s + e->ln[r], e->b - e->ln[r], face(w));
        if (x - e->x > cw - 1)
            e->x = x - cw + 1 + (cw > 60 ? 20 : 0);
        if (x < e->x)
            e->x = x > 20 ? x - 20 : 0;
        if (e->x != was)
            inval(w, 0, 0);
    }
}
static void redo(struct wnd *w, struct med *e)  /* Text, Schrift oder Groesse neu */
{
    lines(w, e);
    bar(w, e);
    e->a = e->a > e->n ? e->n : e->a;
    e->b = e->b > e->n ? e->n : e->b;
}
static void paint(struct wnd *w, struct med *e, struct dc *d, HDC dc)
{
    int cw = w->c.x1 - w->c.x0, ch = w->c.y1 - w->c.y0, i, k = 0, lo, hi, y, h;
    unsigned f = face(w);
    uint32_t bg = ctl_ground(w, dc, CTLCOLOR_EDIT), fg = w->style & WS_DISABLED ? look->gray : d->fg;
    struct rc all = { d->ox + EPAD, 0, d->ox + cw - EPAD, 32767 };
    struct rgn g = d->g;
    d_fill(d, 0, 0, cw, ch, bg);
    lo = e->a < e->b ? e->a : e->b;
    hi = e->a < e->b ? e->b : e->a;
    for (i = 0; i < d->g.n; i++)
        if (cut(&d->g.r[i], &all))
            d->g.r[k++] = d->g.r[i];
    d->g.n = k;
    h = font_h(f);
    for (i = e->top, y = ETOP; k && i < e->nl && y < ch; i++, y += h) {
        int from = e->ln[i], z = stop(e, i), x = EPAD - e->x, j, seen = 0;
        for (j = 0; j < d->g.n; j++)
            seen |= y + d->oy < d->g.r[j].y1 && y + d->oy + h > d->g.r[j].y0;
        if (!seen)
            continue;
        if (e->focus && lo < hi && lo <= z && hi > from) {
            int p = lo > from ? lo : from, q = hi < z ? hi : z;
            int x1 = x + text_w(e->s + from, p - from, f), x2 = x + text_w(e->s + from, q - from, f);
            d_fill(d, x1, y, x2 - x1 + (hi > z ? 4 : 0), h, look->pick);
            d_text(d, x, y, e->s + from, p - from, f, fg, DC_NONE);
            d_text(d, x1, y, e->s + p, q - p, f, look->pick_text, DC_NONE);
            d_text(d, x2, y, e->s + q, z - q, f, fg, DC_NONE);
        } else
            d_text(d, x, y, e->s + from, z - from, f, fg, DC_NONE);
        if (e->focus && row(e, e->b) == i)
            d_fill(d, x + text_w(e->s + from, e->b - from, f), y, 1, h, fg);
    }
    d->g = g;
}
static void went(struct wnd *w, struct med *e, int to, int keep)
{
    int r = row(e, e->b), q, p = row(e, e->a);
    e->b = to < 0 ? 0 : to > e->n ? e->n : to;
    if (e->b && e->b < e->n && e->s[e->b] == '\n' && e->s[e->b - 1] == '\r')
        e->b--;
    q = row(e, e->b);
    if (!keep) {                        /* die Auswahl verschwindet */
        r = p < r ? p : r;
        p = row(e, e->a) > row(e, e->b) ? row(e, e->a) : row(e, e->b);
        dirty(w, e, r < q ? r : q, p > r ? p : r);
        e->a = e->b;
    } else
        dirty(w, e, r < q ? r : q, r < q ? q : r);
    show(w, e);
}
static int put(struct wnd *w, struct med *e, const char *s, int n)      /* statt der Auswahl */
{
    int lo = e->a < e->b ? e->a : e->b, hi = e->a < e->b ? e->b : e->a, r = row(e, lo), was = e->nl;
    char *t;
    if (n && e->n - (hi - lo) + n > e->limit) {
        n = e->limit - e->n + (hi - lo);
        if (n <= 0)                     /* voll: die Auswahl bleibt stehen */
            return 0;
    }
    if (!n && lo == hi)
        return 0;
    t = GuiAlloc((unsigned)(e->n - (hi - lo) + n + 1));
    if (!t)
        return 0;
    memcpy(t, e->s, (unsigned)lo);
    memcpy(t + lo, s, (unsigned)n);
    memcpy(t + lo + n, e->s + hi, (unsigned)(e->n - hi));
    GuiFree(e->old);
    e->old = e->s;
    e->s = t;
    e->n += n - (hi - lo);
    e->a = e->b = lo + n;
    redo(w, e);
    /* der Umbruch kann bis zum Ende wandern, das erste Wort auch eine Zeile hoch */
    dirty(w, e, r ? r - 1 : 0, w->style & ES_AUTOHSCROLL && was == e->nl ? r : e->nl - 1);
    return 1;
}
static void changed(struct wnd *w, struct med *e)
{
    HWND h = w->h;
    e->mod = 1;
    e->want = -1;
    show(w, e);
    ctl_say(w, 0x400);                  /* EN_UPDATE */
    if (W(h) == w)
        ctl_say(w, EN_CHANGE);
}
static int hit(struct wnd *w, struct med *e, int r, int x)      /* Zeichen der Zeile r bei x */
{
    unsigned f = face(w);
    int i, z, at = -e->x;
    r = r < 0 ? 0 : r >= e->nl ? e->nl - 1 : r;
    z = stop(e, r);
    for (i = e->ln[r]; i < z; i++) {
        int k = text_w(e->s + i, 1, f);
        if (at + k / 2 >= x)
            break;
        at += k;
    }
    /* am Umbruch gehoert die Stelle hinter dem letzten Zeichen schon zur naechsten Zeile */
    if (i > e->ln[r] && r + 1 < e->nl && i == e->ln[r + 1])
        i--;
    return i;
}
static int mouse(struct wnd *w, struct med *e, DWORD lp)
{
    int y = GET_Y(lp) - ETOP, h = font_h(face(w));
    return hit(w, e, e->top + (y < 0 ? -1 : y / h), GET_X(lp) - EPAD);
}
static int step(struct med *e, int i, int d)
{
    if (d > 0)
        return i + (i + 1 < e->n && e->s[i] == '\r' && e->s[i + 1] == '\n' ? 2 : i < e->n);
    return i - (i > 1 && e->s[i - 1] == '\n' && e->s[i - 2] == '\r' ? 2 : i > 0);
}
#define GAP(c)  ((c) == ' ' || (c) == '\r' || (c) == '\n' || (c) == '\t')
static int word(struct med *e, int i, int d)
{
    if (d > 0) {
        while (i < e->n && !GAP(e->s[i])) i++;
        while (i < e->n && GAP(e->s[i])) i++;
    } else {
        while (i && GAP(e->s[i - 1])) i--;
        while (i && !GAP(e->s[i - 1])) i--;
    }
    return i;
}
static BOOL copy(struct med *e)          /* 0 = nichts in die Ablage gekommen */
{
    int lo = e->a < e->b ? e->a : e->b, hi = e->a < e->b ? e->b : e->a;
    return hi > lo && GuiSetClipboardData(CF_TEXT, e->s + lo, (unsigned)(hi - lo));
}
static void paste(struct wnd *w, struct med *e)
{
    unsigned n = GuiGetClipboardSize(CF_TEXT);
    char *t = n ? GuiAlloc(n + 1) : 0;
    if (!t)
        return;
    n = GuiGetClipboardData(CF_TEXT, 0, t, n);
    while (n && !t[n - 1])
        n--;
    if (put(w, e, t, (int)n))
        changed(w, e);
    GuiFree(t);
}
static void key(struct wnd *w, struct med *e, unsigned k)
{
    int shift = (m_keys & NKM_SHIFT) != 0, ctrl = (m_keys & NKM_CTRL) != 0, r = row(e, e->b), x;
    HWND h = w->h;
    switch (k) {
    case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT:
        x = e->want >= 0 ? e->want : text_w(e->s + e->ln[r], e->b - e->ln[r], face(w));
        r += k == VK_UP ? -1 : k == VK_DOWN ? 1 : k == VK_PRIOR ? 1 - rows(w) : rows(w) - 1;
        if (r >= 0 && r < e->nl)
            went(w, e, hit(w, e, r, x - e->x), shift);
        else if (k == VK_PRIOR || k == VK_NEXT)
            went(w, e, hit(w, e, r, x - e->x), shift);
        else if (!shift)
            went(w, e, e->b, 0);
        e->want = x;
        return;
    case VK_LEFT:   went(w, e, ctrl ? word(e, e->b, -1) : step(e, e->b, -1), shift); break;
    case VK_RIGHT:  went(w, e, ctrl ? word(e, e->b, 1) : step(e, e->b, 1), shift); break;
    case VK_HOME:   went(w, e, ctrl ? 0 : e->ln[r], shift); break;
    case VK_END:    went(w, e, ctrl ? e->n : hit(w, e, r, 0x7FFFFF), shift); break;
    case VK_INSERT:
        if (ctrl)
            send(h, WM_COPY, 0, 0);
        else if (shift)
            send(h, WM_PASTE, 0, 0);
        return;
    case VK_DELETE:
        if (shift && e->a != e->b) {
            send(h, WM_CUT, 0, 0);
            return;
        }
        if (w->style & ES_READONLY)
            return;
        if (e->a == e->b)
            e->b = step(e, e->a, 1);
        if (put(w, e, "", 0))
            changed(w, e);
        return;
    }
    e->want = -1;
}
long med_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct med *e = w->data;
    int ro = (w->style & ES_READONLY) != 0, v;
    char c;
    switch (m) {
    case WM_NCCREATE:
        e = w->data = GuiAlloc(sizeof *e);
        if (!e)
            return 0;
        e->limit = 30000;
        e->want = -1;
        e->bar = (w->style & WS_VSCROLL) != 0;
        e->s = dup(w->text);
        e->n = s_len(e->s);
        add(e, 0);
        return e->s != 0 && e->ln != 0;
    case WM_NCDESTROY:
        GuiFree(e->s);
        GuiFree(e->old);
        GuiFree(e->ln);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTCHARS | DLGC_HASSETSEL | DLGC_WANTARROWS;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        if (dc)
            paint(w, e, DCP(dc), dc);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_SETFONT:
        w->font = wp;
        /* fall through */
    case WM_SIZE:
        if (e->busy)
            return 0;
        redo(w, e);
        top_to(w, e, e->top);
        /* fall through */
    case WM_ENABLE:
        inval(w, 0, 0);
        return 0;
    case WM_SETTEXT:
        e->a = 0;
        e->b = e->n;
        put(w, e, lp ? GUI_PTR(lp) : "", lp ? s_len(GUI_PTR(lp)) : 0);
        e->a = e->b = e->x = e->mod = 0;
        e->want = -1;
        GuiFree(e->old);
        e->old = 0;
        top_to(w, e, 0);
        inval(w, 0, 0);
        return 1;
    case WM_GETTEXT:
        s_cpy(GUI_PTR(lp), e->s, (int)wp);
        return wp ? s_len(GUI_PTR(lp)) : 0;
    case WM_GETTEXTLENGTH:
        return e->n;
    case WM_USER + 2: {                 /* EM_GETRECT */
        RECT *r = GUI_PTR(lp);
        *r = (RECT){ EPAD, ETOP, w->c.x1 - w->c.x0 - EPAD, w->c.y1 - w->c.y0 };
        return 0;
    }
    case EM_GETSEL:
        return (long)MAKELONG(e->a < e->b ? e->a : e->b, e->a < e->b ? e->b : e->a);
    case EM_SETSEL: {
        int a = LOWORD(lp) == 0xFFFF ? -1 : (int)LOWORD(lp),
            b = HIWORD(lp) == 0xFFFF ? -1 : (int)HIWORD(lp);
        if (a < 0)
            e->a = e->b;
        else {
            e->a = a > e->n ? e->n : a;
            e->b = b < 0 || b > e->n ? e->n : b;
        }
        if (!wp)
            show(w, e);
        inval(w, 0, 0);
        return 1;
    }
    case EM_REPLACESEL:
        if (put(w, e, GUI_PTR(lp), s_len(GUI_PTR(lp))))
            changed(w, e);
        return 0;
    case EM_LIMITTEXT:  e->limit = wp ? (int)wp : 30000; return 0;
    case EM_GETMODIFY:  return e->mod;
    case EM_SETMODIFY:  e->mod = (int)wp; return 0;
    case EM_GETLINECOUNT: return e->nl;
    case EM_LINEINDEX:
        v = (int)wp < 0 || wp == 0xFFFF ? row(e, e->b) : (int)wp;
        return v < e->nl ? e->ln[v] : -1;
    case EM_LINEFROMCHAR: return row(e, (int)wp < 0 || wp == 0xFFFF ? e->b : (int)wp);
    case EM_LINELENGTH:
        v = row(e, (int)wp < 0 || wp == 0xFFFF ? e->b : (int)wp);
        return stop(e, v) - e->ln[v];
    case EM_CANUNDO:    return e->old != 0;
    case EM_EMPTYUNDOBUFFER:
        GuiFree(e->old);
        e->old = 0;
        return 0;
    case EM_SETREADONLY:
        w->style = wp ? w->style | ES_READONLY : w->style & ~ES_READONLY;
        inval(w, 0, 0);
        return 1;
    case WM_UNDO:
    case EM_UNDO:
        if (e->old && !ro) {
            char *t = e->s;
            int i;
            e->s = e->old;
            e->old = t;
            e->n = s_len(e->s);
            for (i = 0; e->s[i] && e->s[i] == t[i]; i++)
                ;
            e->a = e->b = i;
            redo(w, e);
            inval(w, 0, 0);
            changed(w, e);
        }
        return 1;
    case WM_COPY:
        copy(e);
        return 0;
    case WM_CUT:
        if (!copy(e))                   /* sonst waere der Text weg */
            return 0;
        /* fall through */
    case WM_CLEAR:
        if (!ro && put(w, e, "", 0))
            changed(w, e);
        return 0;
    case WM_PASTE:
        if (!ro)
            paste(w, e);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        e->focus = m == WM_SETFOCUS;
        dirty(w, e, row(e, e->a < e->b ? e->a : e->b), row(e, e->a < e->b ? e->b : e->a));
        ctl_say(w, m == WM_SETFOCUS ? EN_SETFOCUS : EN_KILLFOCUS);
        return 0;
    case WM_LBUTTONDOWN:
        GuiSetFocus(h);
        if (W(h) != w)
            return 0;
        e->want = -1;
        went(w, e, mouse(w, e, lp), (m_keys & NKM_SHIFT) != 0);
        e->held = 1;
        GuiSetCapture(h);
        return 0;
    case WM_LBUTTONDBLCLK:
        v = word(e, e->b, 1);
        while (v > e->b && GAP(e->s[v - 1]) && e->s[v - 1] != ' ')
            v--;
        went(w, e, e->b < e->n && !GAP(e->s[e->b]) && e->b && !GAP(e->s[e->b - 1]) ? word(e, e->b, -1) : e->b, 0);
        went(w, e, v, 1);
        return 0;
    case WM_MOUSEMOVE:
        if (e->held && h_capture == h && (v = mouse(w, e, lp)) != e->b)
            went(w, e, v, 1);
        return 0;
    case WM_LBUTTONUP:
        if (e->held)
            GuiReleaseCapture();
        e->held = 0;
        return 0;
    case WM_VSCROLL:
        v = rows(w);
        top_to(w, e, wp == SB_LINEUP ? e->top - 1 : wp == SB_LINEDOWN ? e->top + 1
               : wp == SB_PAGEUP ? e->top - v + 1 : wp == SB_PAGEDOWN ? e->top + v - 1
               : wp == SB_TOP ? 0 : wp == SB_BOTTOM ? e->nl
               : wp == SB_THUMBTRACK || wp == SB_THUMBPOSITION ? (int)LOWORD(lp) : e->top);
        return 0;
    case WM_KEYDOWN:
        key(w, e, wp);
        return 0;
    case WM_CHAR:
        if (wp == 3)  { send(h, WM_COPY, 0, 0); return 0; }
        if (wp == 1)  { went(w, e, 0, 0); went(w, e, e->n, 1); return 0; }
        if (ro)
            return 0;
        if (wp == 22) { send(h, WM_PASTE, 0, 0); return 0; }
        if (wp == 24) { send(h, WM_CUT, 0, 0); return 0; }
        if (wp == 26) { send(h, WM_UNDO, 0, 0); return 0; }
        if (wp == 13) {
            if (put(w, e, "\r\n", 2))
                changed(w, e);
            return 0;
        }
        if (wp == 8) {
            if (e->a == e->b)
                e->a = step(e, e->b, -1);
            if (put(w, e, "", 0))
                changed(w, e);
            return 0;
        }
        if ((wp < 32 && wp != 9) || wp == 127)
            return 0;
        c = wp == 9 ? ' ' : (char)wp;
        if (put(w, e, &c, 1))
            changed(w, e);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
