/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Fenster im Fenster (MDI) */
#include "gi.h"

static long mdi_proc(HWND h, WORD m, WORD wp, DWORD lp);
int mdi_child(const struct wnd *w)
{
    return w->parent && w->parent->cls && w->parent->cls->proc == mdi_proc;
}
static struct wnd *client_of(struct wnd *frame)
{
    struct wnd *k;
    for (k = frame->child; k; k = k->next)
        if (k->cls->proc == mdi_proc)
            return k;
    return 0;
}
void mdi_look(struct wnd *f)
{
    struct wnd *c = f ? client_of(f) : 0, *k = c ? W(c->mdi_active) : 0;
    if (k)
        k->nc = 1;
}
struct wnd *mdi_max(struct wnd *frame)
{
    struct wnd *c = client_of(frame), *k = c ? W(c->mdi_active) : 0;
    return k && k->style & WS_MAXIMIZE ? k : 0;
}
/* Titel des Rahmens: mit dem Namen des Kinds, wenn es ihn ganz fuellt */
void mdi_retitle(struct wnd *f)
{
    struct wnd *k = mdi_max(f);
    char t[300];
    int n;
    if (!f->wid)
        return;
    s_cpy(t, f->text, 100);
    if (k) {
        n = s_len(t);
        s_cpy(t + n, " - [", 8);
        n += 4;
        s_cpy(t + n, k->text, 180);
        n += s_len(t + n);
        s_cpy(t + n, "]", 2);
    }
    dsp_title(f->wid, plain(t));
}
/* Systemmenue des Kinds in der Leiste des Rahmens: ein Eintrag ohne Text */
static void bar_fix(struct wnd *c)
{
    struct wnd *f = c->parent, *k = mdi_max(f);
    struct menu *m = M(f->id);
    HMENU want = k ? GuiGetSystemMenu(k->h) : 0;
    if (m) {
        int has = m->n && !m->it[0].text && m->it[0].sub;
        if (has && m->it[0].sub != want)
            GuiDeleteMenu(f->id, 0, MF_BYPOSITION), has = 0;
        if (want && !has)
            GuiInsertMenu(f->id, 0, MF_BYPOSITION | MF_POPUP, want, 0);
    }
    f->nc = 1;
    mdi_retitle(f);
}
static void slot(struct wnd *c, int i, int *x, int *y)  /* Platz fuer Symbole */
{
    int n = (c->c.x1 - c->c.x0) / ICONW;
    n = n < 1 ? 1 : n;
    *x = i % n * ICONW;
    *y = c->c.y1 - c->c.y0 - (i / n + 1) * ICONH;
}
static void arrange(struct wnd *c)
{
    struct wnd *k;
    int i = 0, x, y;
    unsigned id;
    for (id = c->mdi_first; id < c->mdi_first + 64; id++)
        for (k = c->child; k; k = k->next)
            if (k->id == id && k->mini) {
                slot(c, i++, &x, &y);
                if (k->x != x || k->y != y)
                    place(k, x, y, ICONW, ICONH);
                break;
            }
}
/* 0 normal, 1 Symbol, 2 Vollbild */
static int state(const struct wnd *k) { return k->mini ? 1 : k->style & WS_MAXIMIZE ? 2 : 0; }
static void to_state(struct wnd *k, int to)
{
    struct wnd *c = k->parent, *o;
    int was = state(k), i = 0, x, y;
    HWND h = k->h;
    if (was == to)
        return;
    if (!was)
        k->rest = (struct rc){ k->x, k->y, k->w, k->h_ };
    inval_all(k);
    k->mini = to == 1;
    k->style &= ~(WS_MAXIMIZE | WS_MINIMIZE);
    k->style |= to == 1 ? WS_MINIMIZE : to == 2 ? WS_MAXIMIZE : 0;
    if (to == 1) {
        for (o = c->child; o; o = o->next)
            i += o != k && o->mini;
        slot(c, i, &x, &y);
        place(k, x, y, ICONW, ICONH);
    } else if (to == 2)
        place(k, 0, 0, c->c.x1 - c->c.x0, c->c.y1 - c->c.y0);
    else
        place(k, k->rest.x0, k->rest.y0, k->rest.x1, k->rest.y1);
    if (W(h) != k)
        return;
    inval_all(k);
    bar_fix(c);
}
static void focus_in(struct wnd *k)     /* der Fokus gehoert dem vorderen Kind */
{
    struct wnd *f;
    if (!top_of(k)->active || k->mini)
        return;
    for (f = W(h_focus); f && f != k; f = f->parent)
        ;
    if (!f)
        set_focus(k);
}
void mdi_activate(struct wnd *c, struct wnd *k)
{
    struct wnd *o = W(c->mdi_active);
    HWND ch = c->h, kh = k ? k->h : 0, oh = o ? o->h : 0;
    int big = o && state(o) == 2;
    if (o == k)
        return;
    if (o) {
        o->active = 0;
        o->nc = 1;
        send(oh, WM_MDIACTIVATE, 0, MAKELONG(kh, oh));
        if (big && W(oh) == o && k)
            to_state(o, 0);
    }
    if (W(ch) != c || (k && W(kh) != k))
        return;
    c->mdi_active = kh;
    if (!k) {
        bar_fix(c);
        return;
    }
    raise_child(k);
    k->active = 1;
    k->nc = 1;
    if (big && state(k) == 0)
        to_state(k, 2);
    send(kh, WM_MDIACTIVATE, 1, MAKELONG(kh, oh));
    if (W(kh) == k)
        focus_in(k);
    if (W(ch) == c)
        bar_fix(c);
}
static struct wnd *next_of(struct wnd *c, struct wnd *k, int back)
{
    struct wnd *o, *best = 0;
    for (o = c->child; o; o = o->next)
        if (o != k && o->style & WS_VISIBLE) {
            best = o;
            if (!back)
                break;                  /* das zuletzt benutzte */
        }
    return best;
}
void mdi_gone(struct wnd *k)
{
    struct wnd *c = k->parent, *n;
    int big = state(k) == 2;
    if (c->dead || c->mdi_active != k->h)
        return;
    n = next_of(c, k, 0);
    k->style &= ~(WS_MAXIMIZE | WS_MINIMIZE);
    k->active = 0;
    c->mdi_active = 0;
    if (n && n->mini) {                 /* lieber ein offenes */
        struct wnd *o;
        for (o = n; o; o = o->next)
            if (o != k && o->style & WS_VISIBLE && !o->mini) {
                n = o;
                break;
            }
    }
    mdi_activate(c, n);
    if (n && big && W(c->mdi_active) == n && state(n) == 0)
        to_state(n, 2);
}
int mdi_sys(struct wnd *k, unsigned cmd)
{
    struct wnd *c = k->parent, *t = top_of(k);
    HWND h = k->h;
    HMENU m;
    int x, y, s = state(k);
    unsigned id;
    switch (cmd) {
    case SC_CLOSE:
        send(h, WM_CLOSE, 0, 0);
        break;
    case SC_MINIMIZE:
        to_state(k, 1);
        break;
    case SC_MAXIMIZE:                   /* der Knopf schaltet um */
        mdi_activate(c, k);
        if (W(h) == k)
            to_state(k, s == 2 ? 0 : 2);
        if (W(h) == k)
            focus_in(k);
        break;
    case SC_RESTORE:
        to_state(k, 0);
        if (W(h) == k)
            focus_in(k);
        break;
    case SC_NEXTWINDOW:
        k = next_of(c, k, 1);
        if (k)
            mdi_activate(c, k);
        break;
    case SC_KEYMENU:
        if (s == 2) {
            menubar_key(t, 0);
            break;
        }
        m = GuiGetSystemMenu(h);
        GuiEnableMenuItem(m, SC_RESTORE, s ? 0 : MF_GRAYED);
        GuiEnableMenuItem(m, SC_MINIMIZE, s == 1 ? MF_GRAYED : 0);
        GuiEnableMenuItem(m, SC_MAXIMIZE, s == 2 ? MF_GRAYED : 0);
        origin(k, &x, &y);
        id = menu_popup(t, m, x + (s ? 0 : FRW), y + (s ? 34 : FRW + CAPH - 1), 0);
        if (id && W(h))
            GuiPostMessage(h, WM_SYSCOMMAND, (WORD)id, 0);
        break;
    default:
        return 0;
    }
    return 0;
}
/* Fensterliste am Ende des Menues "Fenster" */
void mdi_menu_fix(HMENU m)
{
    struct wnd *t, *c = 0, *k;
    struct menu *mm = M(m);
    unsigned id, n = 0;
    for (t = desk->child; t && !c; t = t->next)
        if ((c = client_of(t)) != 0 && c->mdi_menu != m)
            c = 0;
    if (!c || !mm)
        return;
    while (mm->n && mm->it[mm->n - 1].id >= c->mdi_first && mm->it[mm->n - 1].id < c->mdi_first + 64)
        GuiDeleteMenu(m, (WORD)(mm->n - 1), MF_BYPOSITION);
    if (mm->n && mm->it[mm->n - 1].fl & MF_SEPARATOR)
        GuiDeleteMenu(m, (WORD)(mm->n - 1), MF_BYPOSITION);
    for (id = c->mdi_first; id < c->mdi_first + 64; id++)
        for (k = c->child; k; k = k->next)
            if (k->id == id && k->style & WS_VISIBLE) {
                char b[200] = "&1 ";
                if (!n)
                    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
                b[1] = (char)('1' + n);
                s_cpy(n < 9 ? b + 3 : b, k->text, 190);
                GuiAppendMenu(m, k->h == c->mdi_active ? MF_CHECKED : 0, (WORD)id, b);
                n++;
                break;
            }
}
static void tile(struct wnd *c, int how)        /* 0 neben-, 1 untereinander, 2 versetzt */
{
    struct wnd *k, *v[64];
    int n = 0, i, w = c->c.x1 - c->c.x0, h = c->c.y1 - c->c.y0, mini = 0, step = CAPH + FRW, cols, row;
    for (k = c->child; k && n < 64; k = k->next) {
        if (!(k->style & WS_VISIBLE))
            continue;
        if (state(k) == 2)
            to_state(k, 0);
        if (k->mini)
            mini = 1;
        else
            v[n++] = k;
    }
    if (!n)
        return;
    if (mini)
        h -= ICONH;
    if (how == 2) {
        for (i = 0; i < n; i++) {       /* das vordere zuletzt */
            int s = i % 6 * step;
            place(v[n - 1 - i], s, s, w * 3 / 4, h * 3 / 4);
        }
        return;
    }
    for (cols = 1; cols * cols < n; cols++)
        ;
    if (n <= 3)
        cols = how ? 1 : n;
    row = (n + cols - 1) / cols;
    if (how && n > 3) {
        i = row;
        row = cols;
        cols = i;
    }
    for (i = 0; i < n; i++) {
        int x = i % cols, y = i / cols, last = y == row - 1 ? n - y * cols : cols;
        place(v[i], x * w / last, y * h / row, (x + 1) * w / last - x * w / last,
              (y + 1) * h / row - y * h / row);
    }
}
/* Symbol eines Kinds, h ab dessen Ecke */
static void symbol(struct wnd *k, HDC h)
{
    struct dc *d = DCP(h);
    char b[64];
    const char *s = k->text ? k->text : "";
    int on = k->active, n, w, y = 36, line;
    d_fill(d, 0, 0, k->w, k->h_, look->work);
    if (k->cls->icon)
        GuiDrawIcon(h, (ICONW - 32) / 2, 0, k->cls->icon);
    else {
        d_edge(d, (ICONW - 32) / 2, 2, 32, 28, look->frame);
        d_fill(d, (ICONW - 32) / 2 + 1, 3, 30, 5, look->on);
        d_fill(d, (ICONW - 32) / 2 + 1, 8, 30, 21, look->window);
    }
    for (line = 0; line < 2 && *s; line++, y += 15) {
        for (n = 0; s[n] && n < 60 && text_w(s, n + 1, DF_UI) <= ICONW - 4; n++)
            ;
        n = n ? n : 1;
        s_cpy(b, s, n + 1);
        s += n;
        w = text_w(b, -1, DF_UI);
        if (on)
            d_fill(d, (ICONW - w) / 2 - 2, y, w + 4, 15, look->on);
        d_text(d, (ICONW - w) / 2, y, b, -1, DF_UI, on ? look->on_text : look->text, DC_NONE);
    }
}
static long mdi_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h), *k = W(wp);
    switch (m) {
    case WM_USER + 1:
        symbol(k, (HDC)lp);
        return 0;
    case WM_ERASEBKGND:
        d_fill(DCP(wp), 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0, look->work);
        return 1;
    case WM_SETFOCUS:
        k = W(w->mdi_active);
        if (k && !k->mini)
            set_focus(k);
        return 0;
    case WM_SIZE:
        k = W(w->mdi_active);
        if (k && state(k) == 2)
            place(k, 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0);
        arrange(w);
        return 0;
    case WM_MDIACTIVATE:
        if (k && k->parent == w) {
            mdi_activate(w, k);
            if (W(wp) == k && k->mini && lp)
                mdi_sys(k, SC_RESTORE);
        }
        return 0;
    case WM_MDIDESTROY:
        if (k && k->parent == w)
            GuiDestroyWindow(wp);
        return 0;
    case WM_MDIGETACTIVE:
        k = W(w->mdi_active);
        return k ? (long)MAKELONG(k->h, state(k) == 2) : 0;
    case WM_MDIMAXIMIZE:
    case WM_MDIRESTORE:
        if (k && k->parent == w)
            to_state(k, m == WM_MDIMAXIMIZE ? 2 : 0);
        return 0;
    case WM_MDINEXT:
        k = next_of(w, k ? k : W(w->mdi_active), !lp);
        if (k)
            mdi_activate(w, k);
        return 0;
    case WM_MDITILE:
        tile(w, wp == MDITILE_HORIZONTAL);
        return 0;
    case WM_MDICASCADE:
        tile(w, 2);
        return 0;
    case WM_MDIICONARRANGE:
        arrange(w);
        return 0;
    case WM_MDISETMENU:
        w->mdi_menu = HIWORD(lp);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
HWND GuiCreateMDIClient(HWND frame, HMENU menu, WORD first, WORD id)
{
    HWND h = GuiCreateWindow(0, "MDICLIENT", 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
                             frame, id, 0);
    if (h) {
        W(h)->mdi_menu = menu;
        W(h)->mdi_first = first;
    }
    return h;
}
HWND GuiMDICreate(HWND client, const char *cls, const char *title, int x, int y, int cx, int cy,
                  DWORD style, DWORD lparam)
{
    struct wnd *c = W(client), *k;
    unsigned id, big;
    int cw, ch, n;
    HWND h;
    if (!c)
        return 0;
    cw = c->c.x1 - c->c.x0;
    ch = c->c.y1 - c->c.y0;
    for (id = c->mdi_first; ; id++) {
        for (k = c->child; k && k->id != id; k = k->next)
            ;
        if (!k)
            break;
    }
    n = (int)(id - c->mdi_first) % 6 * (CAPH + FRW);
    if (x == CW_USEDEFAULT)
        x = y = n;
    if (cx == CW_USEDEFAULT) {
        cx = cw * 3 / 4;
        cy = ch * 3 / 4;
    }
    big = (style & WS_MAXIMIZE) != 0;
    h = GuiCreateWindow(0, cls, title, (style & (WS_VSCROLL | WS_HSCROLL | WS_CLIPCHILDREN)) | WS_CHILD |
                        WS_CLIPSIBLINGS | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
                        WS_MAXIMIZEBOX, x, y, cx, cy, client, (WORD)id, lparam);
    k = W(h);
    if (!k)
        return 0;
    GuiShowWindow(h, SW_SHOW);
    if (style & WS_MINIMIZE)
        to_state(k, 1);
    else
        mdi_activate(c, k);
    if (big && W(h) == k)
        to_state(k, 2);
    return W(h) ? h : 0;
}
long GuiDefFrameProc(HWND h, HWND client, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h), *c = W(client), *k;
    if (!w || !c)
        return GuiDefWindowProc(h, m, wp, lp);
    switch (m) {
    case WM_COMMAND:
        for (k = c->child; k; k = k->next)
            if (k->id == wp && wp >= c->mdi_first) {
                mdi_activate(c, k);
                if (k->mini)
                    mdi_sys(k, SC_RESTORE);
                break;
            }
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED)
            GuiMoveWindow(client, 0, 0, GET_X(lp), GET_Y(lp), 1);
        return 0;
    case WM_SETFOCUS:
        GuiSetFocus(client);
        return 0;
    case WM_SETTEXT:
        GuiDefWindowProc(h, m, wp, lp);
        mdi_retitle(w);
        return 1;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
long GuiDefMDIChildProc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    if (!w)
        return 0;
    switch (m) {
    case WM_CLOSE:
        send(w->parent->h, WM_MDIDESTROY, h, 0);
        return 0;
    case WM_SETTEXT:
        GuiDefWindowProc(h, m, wp, lp);
        w->nc = 1;
        if (state(w) == 2)
            mdi_retitle(top_of(w));
        return 1;
    case WM_SYSCHAR:
        if (wp == '-')
            return mdi_sys(w, SC_KEYMENU);
        break;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
BOOL GuiTranslateMDISysAccel(HWND client, const MSG *m)
{
    struct wnd *c = W(client), *k = c ? W(c->mdi_active) : 0;
    unsigned cmd;
    if (!k || m->message != WM_KEYDOWN || !(m_keys & NKM_CTRL) || top_of(c)->h != h_active)
        return 0;
    cmd = m->wParam == VK_F4 ? SC_CLOSE : m->wParam == VK_F6 || m->wParam == VK_TAB ? SC_NEXTWINDOW : 0;
    if (!cmd)
        return 0;
    me->ch = 0;
    GuiPostMessage(k->h, WM_SYSCOMMAND, (WORD)cmd, 0);
    return 1;
}
void mdi_init(void) { GuiRegisterClass("MDICLIENT", mdi_proc, 0, 0, 0, 0); }
