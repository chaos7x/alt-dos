/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Menues und Beschleuniger
 *
 * Die Leiste zeichnet das Programm, das Klappmenue ist ein Fenster des Dienstes
 * ohne Rahmen. Es ist immer nur eins offen; ein Untermenue tritt an die Stelle
 * dessen, aus dem es kommt. */
#include "gi.h"

/* --- Verwaltung ------------------------------------------------------------------- */

#define NMENU   256
#define MBASE   0x1000
static struct menu *mm[NMENU];
struct menu *M(HMENU h) { return h >= MBASE && h < MBASE + NMENU ? mm[h - MBASE] : 0; }

HMENU GuiCreateMenu(void)
{
    unsigned i;
    for (i = 0; i < NMENU; i++)
        if (!mm[i]) {
            mm[i] = GuiAlloc(sizeof(struct menu));
            return mm[i] ? MBASE + i : 0;
        }
    return 0;
}
HMENU GuiCreatePopupMenu(void) { return GuiCreateMenu(); }
static void bar_changed(HMENU h)        /* Leiste eines Fensters? */
{
    struct wnd *w;
    for (w = desk->child; w; w = w->next)
        if (w->id == h && !(w->style & WS_CHILD))
            w->nc = 1;
}
/* Eintrag pos suchen: Nummer darin, *in = sein Menue; -1 = keiner */
static int find(HMENU h, unsigned pos, unsigned fl, HMENU *in)
{
    struct menu *m = M(h);
    int i, k;
    *in = h;
    if (!m)
        return -1;
    if (fl & MF_BYPOSITION)
        return pos < (unsigned)m->n ? (int)pos : -1;
    for (i = 0; i < m->n; i++)
        if (!m->it[i].sub && !(m->it[i].fl & MF_SEPARATOR) && m->it[i].id == pos)
            return i;
    for (i = 0; i < m->n; i++)
        if (m->it[i].sub && (k = find(m->it[i].sub, pos, fl, in)) >= 0)
            return k;
    *in = h;
    return -1;
}
static void set_item(struct mitem *t, unsigned fl, unsigned id, const char *s)
{
    t->fl = fl & (MF_GRAYED | MF_DISABLED | MF_CHECKED | MF_POPUP | MF_SEPARATOR | MF_HELP);
    t->id = id;
    t->sub = fl & MF_POPUP ? id : 0;
    t->text = fl & MF_SEPARATOR || !s ? 0 : dup(s);
}
static void insert(HMENU h, int at, unsigned fl, unsigned id, const char *s)
{
    struct menu *m = M(h);
    int i;
    if (!m)
        return;
    if (m->n == m->max) {
        struct mitem *t = GuiRealloc(m->it, (unsigned)(m->max + 12) * sizeof *t);
        if (!t)
            return;
        m->it = t;
        m->max += 12;
    }
    if (at < 0 || at > m->n)
        at = m->n;
    for (i = m->n++; i > at; i--)
        m->it[i] = m->it[i - 1];
    set_item(&m->it[at], fl, id, s);
    bar_changed(h);
}
void GuiAppendMenu(HMENU m, WORD fl, WORD id, const char *s) { insert(m, -1, fl, id, s); }
void GuiInsertMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s)
{
    HMENU in;
    int i = find(m, pos, fl, &in);
    insert(in, i, fl, id, s);
}
void GuiModifyMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s)
{
    HMENU in;
    int i = find(m, pos, fl, &in);
    char *old;
    HMENU sub;
    if (i < 0)
        return;
    old = M(in)->it[i].text;
    sub = old ? M(in)->it[i].sub : 0;   /* ohne Text: geliehen */
    set_item(&M(in)->it[i], fl, id, s);
    if (sub && sub != M(in)->it[i].sub)
        GuiDestroyMenu(sub);
    GuiFree(old);
    bar_changed(in);
}
void GuiDeleteMenu(HMENU m, WORD pos, WORD fl)
{
    HMENU in, sub;
    int i = find(m, pos, fl, &in);
    struct menu *k = M(in);
    if (i < 0)
        return;
    sub = k->it[i].text ? k->it[i].sub : 0;     /* ohne Text: geliehen, mdi.c */
    GuiFree(k->it[i].text);
    for (k->n--; i < k->n; i++)
        k->it[i] = k->it[i + 1];
    if (sub)
        GuiDestroyMenu(sub);
    bar_changed(in);
}
void GuiDestroyMenu(HMENU h)
{
    struct menu *m = M(h);
    if (!m)
        return;
    while (m->n)
        GuiDeleteMenu(h, (WORD)(m->n - 1), MF_BYPOSITION);
    mm[h - MBASE] = 0;
    GuiFree(m->it);
    GuiFree(m);
}
HMENU GuiGetSubMenu(HMENU m, int pos)
{
    struct menu *k = M(m);
    return k && pos >= 0 && pos < k->n ? k->it[pos].sub : 0;
}
int GuiGetMenuItemCount(HMENU m) { return M(m) ? M(m)->n : -1; }
static void change(HMENU m, unsigned id, unsigned fl, unsigned mask)
{
    HMENU in;
    int i = find(m, id, fl, &in);
    if (i < 0)
        return;
    M(in)->it[i].fl = (M(in)->it[i].fl & ~mask) | (fl & mask);
    bar_changed(in);
}
void GuiCheckMenuItem(HMENU m, WORD id, WORD fl) { change(m, id, fl, MF_CHECKED); }
void GuiEnableMenuItem(HMENU m, WORD id, WORD fl) { change(m, id, fl, MF_GRAYED | MF_DISABLED); }
WORD GuiGetMenuState(HMENU m, WORD pos, WORD fl)
{
    HMENU in;
    int i = find(m, pos, fl, &in);
    return i < 0 ? (WORD)-1 : (WORD)M(in)->it[i].fl;
}
WORD GuiGetMenuItemID(HMENU m, int pos)
{
    struct menu *k = M(m);
    return !k || pos < 0 || pos >= k->n || k->it[pos].sub ? (WORD)-1 : k->it[pos].id;
}
int GuiGetMenuString(HMENU m, WORD pos, char *buf, int n, WORD fl)
{
    HMENU in;
    int i = find(m, pos, fl, &in);
    s_cpy(buf, i < 0 ? "" : M(in)->it[i].text, n);
    return s_len(buf);
}
void GuiSetMenu(HWND h, HMENU m)
{
    struct wnd *w = W(h);
    if (!w)
        return;
    w->id = m;
    frame_calc(w);
    inval_all(w);
    send(h, WM_SIZE, SIZE_RESTORED, MAKELONG(w->c.x1 - w->c.x0, w->c.y1 - w->c.y0));
}
HMENU GuiGetMenu(HWND h) { return W(h) && !(W(h)->style & WS_CHILD) ? W(h)->id : 0; }
void GuiDrawMenuBar(HWND h) { if (W(h)) W(h)->nc = 1; }

/* Vorlage wie MENUTEMPLATE: zwei Worte Kopf, je Eintrag Schalter (80h = letzter),
 * bei Klappmenues ohne, sonst mit Nummer, Text mit 0 */
static const uint8_t *load(HMENU m, const uint8_t *p)
{
    unsigned fl, id;
    do {
        fl = p[0] | p[1] << 8;
        p += 2;
        if (fl & MF_POPUP) {
            const char *s = (const char *)p;
            HMENU k = GuiCreatePopupMenu();
            p = load(k, p + s_len(s) + 1);
            GuiAppendMenu(m, (WORD)(fl & ~0x80U), k, s);
        } else {
            id = p[0] | p[1] << 8;
            p += 2;
            if (!id && !*p)
                fl |= MF_SEPARATOR;
            GuiAppendMenu(m, (WORD)(fl & ~0x80U), (WORD)id, (const char *)p);
            p += s_len((const char *)p) + 1;
        }
    } while (!(fl & 0x80));
    return p;
}
HMENU GuiLoadMenu(const void *tpl)
{
    HMENU m = GuiCreateMenu();
    if (m)
        load(m, (const uint8_t *)tpl + 4);
    return m;
}
HMENU GuiGetSystemMenu(HWND h)
{
    struct wnd *w = W(h);
    HMENU m;
    if (!w)
        return 0;
    if (!w->sysm) {
        m = w->sysm = GuiCreatePopupMenu();
        GuiAppendMenu(m, 0, SC_RESTORE, "&Wiederherstellen");
        GuiAppendMenu(m, 0, SC_MINIMIZE, "S&ymbol");
        GuiAppendMenu(m, 0, SC_MAXIMIZE, "Vo&llbild");
        GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
        GuiAppendMenu(m, 0, SC_CLOSE, own("&Schließen\tStrg+F4"));
        GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
        GuiAppendMenu(m, 0, SC_NEXTWINDOW, own("&Nächstes\tStrg+F6"));
    }
    return w->sysm;
}

/* --- Zeichnen ------------------------------------------------------------------------ */

int amp_letter(const char *s)
{
    for (; s && *s; s++)
        if (*s == '&') {
            if (s[1] != '&')
                return upc(s[1]);
            s++;
        }
    return 0;
}
#define ROW     18
#define LINE    8
#define BOXW    20                      /* Systemmenue eines Kinds als Vollbild */
static struct {
    struct wnd *w;                      /* Hauptfenster */
    HMENU m;
    int bar;                            /* Platz in der Leiste, -1 = frei */
    int x, y, wd, h, keys, sel, done, press, held, to, key;
    int px, py, first;                  /* Aufrufpunkt; Taste seit dem Aufruf unten */
    unsigned id;
} r;
uint8_t pop_wid;

static int slot_w(const struct mitem *t) { return t->text ? amp_w(t->text, UF) + 16 : BOXW; }
static int slot_x(const struct menu *m, int k)
{
    int i, x = m->n && !m->it[0].text ? 0 : 4;
    for (i = 0; i < k; i++)
        x += slot_w(&m->it[i]);
    return x;
}
static void slot(struct dc *d, const struct menu *m, int k, int on)
{
    const struct mitem *t = &m->it[k];
    int x = slot_x(m, k), w = slot_w(t);
    if (!t->text) {
        d_fill(d, x, 0, w - 1, BARH - 1, on ? look->shadow : look->face);
        d_edge(d, x + 4, 7, 11, 4, look->frame);
        d_fill(d, x + 5, 8, 9, 2, look->light);
        d_fill(d, x + w - 1, 0, 1, BARH - 1, look->frame);
        return;
    }
    d_fill(d, x, 0, w, BARH - 1, on ? look->pick : look->menu);
    d_amp(d, x + 8, 2, t->text, UF, on ? look->pick_text : t->fl & MF_GRAYED ? look->gray : look->menu_text);
}
void menubar_paint(struct wnd *w, struct dc *d)
{
    static const uint8_t p[][8] = LOOK_PICS;
    struct menu *m = M(w->id);
    int i;
    d_fill(d, 0, 0, w->w, BARH - 1, look->menu);
    d_fill(d, 0, BARH - 1, w->w, 1, look->frame);
    for (i = 0; m && i < m->n; i++)
        slot(d, m, i, pop_wid && r.w == w && r.bar == i);
    if (m && m->n && !m->it[0].text) {  /* wiederherstellen */
        i = w->w - 18;
        d_fill(d, i, 0, 18, BARH - 1, look->face);
        d_box(d, i, 0, 18, BARH - 1, 0);
        d_fill(d, i - 1, 0, 1, BARH - 1, look->frame);
        d_mono(d, i + 5, 5, 8, 8, p[look->nt ? LP_BACK : LP_ZOOM], 1, look->face_text);
    }
}
static void bar_slot(int on)
{
    HDC h;
    if (r.bar < 0)
        return;
    h = dc_new(r.w, 0, 0);
    if (h && M(r.w->id) && r.bar < M(r.w->id)->n)
        slot(DCP(h), M(r.w->id), r.bar, on);
    dc_free(h);
}
static int bar_hit(int x, int y)
{
    struct menu *m = M(r.w->id);
    int i;
    if (y >= 0 && y < BARH)
        for (i = 0; m && i < m->n; i++)
            if (x >= slot_x(m, i) && x < slot_x(m, i + 1))
                return i;
    return -1;
}
static int item_y(int n)
{
    const struct menu *m = M(r.m);
    int i, y = 2;
    for (i = 0; m && i < n; i++)
        y += m->it[i].fl & MF_SEPARATOR ? LINE : ROW;
    return y;
}
static const char *split(const char *s, char *a, int max)
{
    int n = 0;
    for (; s && s[n] && s[n] != '\t' && n < max - 1; n++)
        a[n] = s[n];
    a[n] = 0;
    return s && s[n] == '\t' ? s + n + 1 : "";
}
static void item_paint(int i, int on)
{
    static const uint8_t tick[8] = { 0x01, 0x03, 0x06, 0x8C, 0xD8, 0x70, 0x20, 0 };
    static const uint8_t more[8] = { 0x40, 0x60, 0x70, 0x78, 0x70, 0x60, 0x40, 0 };
    const struct mitem *t = &M(r.m)->it[i];
    int y = item_y(i);
    uint32_t c = t->fl & MF_GRAYED ? look->gray : on ? look->pick_text : look->menu_text;
    const char *b;
    char a[256];
    struct dc *d;
    struct wnd me_w;                    /* geliehen: ein Fenster ohne Eintrag */
    HDC h;
    memset(&me_w, 0, sizeof me_w);
    me_w.wid = pop_wid;
    me_w.style = WS_VISIBLE;
    me_w.parent = desk;
    me_w.w = r.wd;
    me_w.h_ = r.h;
    h = dc_new(&me_w, 0, 0);
    d = DCP(h);
    if (!d)
        return;
    if (t->fl & MF_SEPARATOR)
        d_fill(d, 1, y + LINE / 2, r.wd - 2, 1, look->menu_text);
    else {
        d_fill(d, 1, y, r.wd - 2, ROW, on ? look->pick : look->menu);
        b = split(t->text, a, sizeof a);
        d_amp(d, 22, y + 2, a, UF, c);
        if (*b)
            d_text(d, r.keys, y + 2, b, -1, UF, c, DC_NONE);
        if (t->fl & MF_CHECKED)
            d_mono(d, 8, y + 5, 8, 8, tick, 1, c);
        if (t->sub)
            d_mono(d, r.wd - 12, y + 5, 8, 8, more, 1, c);
    }
    dc_free(h);
}
static int item_hit(int x, int y)
{
    const struct menu *m = M(r.m);
    int i;
    if (x < 1 || x >= r.wd - 1)
        return -1;
    for (i = 0; m && i < m->n; i++)
        if (!(m->it[i].fl & MF_SEPARATOR) && y >= item_y(i) && y < item_y(i) + ROW)
            return i;
    return -1;
}

/* --- Ablauf ------------------------------------------------------------------------------ */

static void tell(int i)                 /* fuer Statuszeilen */
{
    const struct mitem *t = i >= 0 && M(r.m) ? &M(r.m)->it[i] : 0;
    if (t)
        send(r.w->h, WM_MENUSELECT, t->sub ? t->sub : t->id, MAKELONG(t->fl, r.m));
    else
        send(r.w->h, WM_MENUSELECT, r.m, MAKELONG(MF_POPUP, r.w->id));
}
static int step(int i, int d)
{
    const struct menu *m = M(r.m);
    int k;
    for (k = 0; m && k < m->n; k++) {
        i += d;
        i = i < 0 ? m->n - 1 : i >= m->n ? 0 : i;
        if (!(m->it[i].fl & MF_SEPARATOR))
            return i;
    }
    return -1;
}
static int is_sys(void)                 /* Systemmenue eines Kinds */
{
    const struct menu *b = M(r.w->id);
    return r.bar >= 0 && b && !b->it[r.bar].text;
}
static void show(HMENU m, int x, int y)
{
    struct menu *k;
    int i, a = 0, b = 0;
    r.m = m;
    send(r.w->h, WM_INITMENUPOPUP, m, MAKELONG(r.bar < 0 ? 0 : r.bar, is_sys()));
    mdi_menu_fix(m);
    k = M(m);
    for (i = 0; k && i < k->n; i++) {
        char l[256];
        const char *s = split(k->it[i].text, l, sizeof l);
        int w = amp_w(l, UF);
        a = w > a ? w : a;
        w = text_w(s, -1, UF);
        b = w > b ? w : b;
    }
    r.keys = 22 + a + 16;
    r.wd = b ? r.keys + b + 12 : r.keys;
    r.h = item_y(k ? k->n : 0) + 2;
    r.x = x;
    r.y = y;
    pop_wid = new_wid();
    dsp_open_at(pop_wid, (unsigned)r.wd, (unsigned)r.h, DC_ROLE + COLOR_MENU, DW_POPUP, "", x, y, r.w->wid);
    r.sel = r.key ? step(-1, 1) : -1;
    tell(r.sel);
}
static void hide(void)
{
    dsp_close(pop_wid);
    wid_free(pop_wid);
}
static void choose(int k)
{
    const struct mitem *t = &M(r.m)->it[k];
    if (t->fl & (MF_GRAYED | MF_DISABLED))
        return;
    if (t->sub) {                       /* tritt an seine Stelle */
        int x = r.x + 16, y = r.y + item_y(k);
        hide();
        show(t->sub, x, y);
        return;
    }
    r.id = t->id;
    r.done = 1;
}
void menu_event(const struct de *e)
{
    const struct menu *m = M(r.m);
    int was = r.sel, k, i, in;
    if (e->win == pop_wid) {
        if (e->type == DE_EXPOSE) {
            struct wnd f;
            HDC h;
            memset(&f, 0, sizeof f);
            f.wid = pop_wid;
            f.style = WS_VISIBLE;
            f.parent = desk;
            f.w = r.wd;
            f.h_ = r.h;
            h = dc_new(&f, 0, 0);
            if (h)
                d_edge(DCP(h), 0, 0, r.wd, r.h, look->frame);
            dc_free(h);
            for (i = 0; m && i < m->n; i++)
                if (item_y(i) < e->y + e->h && item_y(i + 1) > e->y)
                    item_paint(i, i == r.sel);
            return;
        }
        if (e->type == DE_PLACE) {
            r.x = e->x;
            r.y = e->y;
            return;
        }
        if (e->type == DE_CLOSE) {
            r.done = 1;
            return;
        }
    } else if (e->win != r.w->wid)
        return;
    if ((e->type == DE_FOCUS && !e->w && e->win == r.w->wid) || e->type == DE_CLOSE) {
        r.done = 1;
        return;
    }
    r.to = -1;
    if (e->type == DE_MOUSE) {
        int held = r.held;
        in = e->win == pop_wid;
        r.held = m_buttons = e->buttons;
        k = item_hit(in ? e->x : e->x - r.x, in ? e->y : e->y - r.y);
        if (r.first) {                  /* unten am Bildschirm liegt das Menue unter dem Zeiger: */
            int dx = (in ? e->x + r.x : e->x) - r.px, dy = (in ? e->y + r.y : e->y) - r.py;
            if (dx < -2 || dx > 2 || dy < -2 || dy > 2)
                r.first = 0;            /* gezogen */
            else if (!r.held) {         /* das erste Loslassen dort waehlt nichts */
                r.first = 0;
                return;
            }
        }
        i = in || r.bar < 0 ? -1 : bar_hit(e->x, e->y);
        if (r.held && !held) {
            if (k < 0 && (i < 0 || i == r.bar)) {
                if (!in)
                    r.done = 1;
                i = -1;
            }
            r.press = 1;
        } else if (!r.held && held && k < 0 && i < 0 && r.press && !in)
            r.done = 1;
        if (r.held || k >= 0 || in)
            r.sel = k;
        if (r.held)
            r.to = i;
        if (!r.held && held && k >= 0) {
            r.key = 0;
            choose(k);
            if (M(r.m) != m)
                return;
        }
    } else if (e->type == DE_KEY) {
        int code = e->h & 0x7F, c;
        if (e->w == NKK_ALT) {
            r.done = 1;
            return;
        }
        if (e->h & 0x100)
            return;
        r.key = 1;
        if (code == 0x01 || code == 0x44)
            r.done = 1;
        else if (code == 0x4B || code == 0x4D) {
            int n = M(r.w->id) ? M(r.w->id)->n : 0;
            if (r.bar >= 0 && n)
                r.to = (r.bar + (code == 0x4B ? n - 1 : 1)) % n;
        } else if (code == 0x48 || code == 0x50)
            r.sel = step(r.sel, code == 0x48 ? -1 : 1);
        else if (code == 0x1C) {
            if (r.sel >= 0)
                choose(r.sel);
        } else {
            c = e->w && e->w < 0x100 ? upc(CHAR_IN(e->w)) : 0;
            for (i = 0; c && m && i < m->n; i++)
                if (amp_letter(m->it[i].text) == c) {
                    choose(i);
                    break;
                }
        }
        if (M(r.m) != m)
            return;
    } else
        return;
    if (r.sel != was && !r.done) {
        if (was >= 0)
            item_paint(was, 0);
        if (r.sel >= 0)
            item_paint(r.sel, 1);
        tell(r.sel);
    }
}
static HMENU bar_menu(int k) { return M(r.w->id)->it[k].sub; }
static void others(void)                /* die Fenster dahinter bleiben lebendig */
{
    MSG m;
    while (GuiPeekMessage(&m, 0, WM_PAINT, WM_PAINT, PM_REMOVE))
        GuiDispatchMessage(&m);
    while (GuiPeekMessage(&m, 0, WM_TIMER, WM_TIMER, PM_REMOVE))
        GuiDispatchMessage(&m);
}
static unsigned run(void)
{
    HWND h = r.w->h;
    r.done = 0;
    r.id = 0;
    r.to = -1;
    r.press = !r.key;
    r.held = (int)m_buttons;
    r.first = r.bar < 0 && r.held;
    while (!r.done && W(h)) {
        others();
        if (r.done || !W(h))
            break;
        pump(NK_FOREVER);
        if (r.to >= 0 && r.to != r.bar && !r.done) {
            hide();
            bar_slot(0);
            r.bar = r.to;
            r.to = -1;
            bar_slot(1);
            show(bar_menu(r.bar), slot_x(M(r.w->id), r.bar), BARH - 1);
        }
    }
    hide();
    pop_wid = 0;
    if (W(h)) {
        bar_slot(0);
        send(h, WM_MENUSELECT, 0, MAKELONG(0xFFFF, 0));
    }
    return r.id;
}
unsigned menu_popup(struct wnd *w, HMENU m, int x, int y, int key)
{
    if (pop_wid || !w->wid || !M(m))
        return 0;
    r.w = w;
    r.bar = -1;
    r.key = key;
    r.px = x;
    r.py = y;
    show(m, x, y);
    return run();
}
static void bar_run(struct wnd *w, int k, int key)
{
    HWND h = w->h;
    unsigned id;
    int sys;
    if (pop_wid || !M(w->id) || !M(w->id)->n)
        return;
    r.w = w;
    r.bar = k;
    r.key = key;
    send(h, WM_INITMENU, w->id, 0);
    if (!M(w->id)->it[k].sub) {         /* Eintrag ohne Klappmenue */
        if (!(M(w->id)->it[k].fl & MF_GRAYED))
            GuiPostMessage(h, WM_COMMAND, M(w->id)->it[k].id, 0);
        return;
    }
    bar_slot(1);
    show(bar_menu(k), slot_x(M(w->id), k), BARH - 1);
    id = run();
    if (!id || !W(h))
        return;
    sys = is_sys() && mdi_max(w);       /* es kann ein anderes geworden sein */
    GuiPostMessage(sys ? mdi_max(w)->h : h, sys ? WM_SYSCOMMAND : WM_COMMAND, (WORD)id, 0);
}
int menubar_mouse(struct wnd *w, int x, int y)
{
    int k;
    r.w = w;
    if (mdi_max(w) && x >= w->w - 18) {
        mdi_sys(mdi_max(w), SC_RESTORE);
        return 1;
    }
    k = bar_hit(x, y);
    if (k >= 0)
        bar_run(w, k, 0);
    return 1;
}
int menubar_key(struct wnd *w, int letter)
{
    struct menu *m = M(w->id);
    int i;
    if (!m || !m->n || !w->wid)
        return 0;
    for (i = 0; i < m->n; i++)
        if (letter ? amp_letter(m->it[i].text) == letter : m->it[i].text != 0) {
            bar_run(w, i, 1);
            return 1;
        }
    return 0;
}
static int track(struct wnd *w, HMENU m, int sx, int sy)
{
    POINT p = { sx, sy };
    struct wnd *t = top_of(w);
    HWND h = w->h;
    unsigned id;
    GuiScreenToClient(t->h, &p);
    id = menu_popup(t, m, p.x + t->c.x0, p.y + t->c.y0, 0);
    if (id && W(h))
        GuiPostMessage(h, WM_COMMAND, (WORD)id, 0);
    return id != 0;
}
BOOL GuiTrackPopupMenu(HMENU m, WORD fl, int x, int y, HWND h)
{
    (void)fl;
    return W(h) ? track(W(h), m, x, y) : 0;
}
BOOL GuiContextMenu(HWND h, int pos, DWORD lp)
{
    return W(h) ? track(W(h), GuiGetSubMenu(GuiGetMenu(h), pos), GET_X(lp), GET_Y(lp)) : 0;
}

/* --- Beschleuniger --------------------------------------------------------------------------- */

BOOL GuiTranslateAccelerator(HWND h, const struct gui_accel *t, const MSG *m)
{
    int sys = m->message == WM_SYSKEYDOWN || m->message == WM_SYSCHAR;
    int key = m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN;
    unsigned want;
    if (!key && m->message != WM_CHAR && m->message != WM_SYSCHAR)
        return 0;
    want = (m_keys & NKM_SHIFT ? GA_SHIFT : 0U) | (m_keys & NKM_CTRL ? GA_CTRL : 0U) |
           (sys ? GA_ALT : 0U);
    for (;; t++) {
        int hit = t->fl & GA_VIRTKEY
                  ? key && t->key == m->wParam && (t->fl & 28U) == (sys && m->wParam == VK_F10
                                                                    ? want & ~(unsigned)GA_ALT : want)
                  : !key && t->key == m->wParam && !(t->fl & GA_ALT) == !sys;
        if (hit) {
            HMENU bar = GuiGetMenu(h), in;
            int i;
            if (bar && (i = find(bar, t->cmd, 0, &in)) >= 0) {
                send(h, WM_INITMENU, bar, 0);
                for (i = 0; i < M(bar)->n; i++)
                    if (M(bar)->it[i].sub == in)
                        send(h, WM_INITMENUPOPUP, in, MAKELONG(i, 0));
                i = find(bar, t->cmd, 0, &in);
                if (i >= 0 && M(in)->it[i].fl & (MF_GRAYED | MF_DISABLED))
                    return 1;
            }
            me->ch = 0;
            send(h, WM_COMMAND, t->cmd, MAKELONG(0, 1));
            return 1;
        }
        if (t->fl & 0x80)
            return 0;
    }
}
