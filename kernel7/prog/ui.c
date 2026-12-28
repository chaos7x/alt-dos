/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Menues, Dialoge und Bedienelemente fuer native Fenster */
#include "ui.h"

static struct ui_win *wins;
static uint8_t held;                    /* gedrueckte Maustasten */
static uint8_t depth = 200;             /* Nummern fuer Dialoge und Menues */

/* --- Hilfen --------------------------------------------------------------- */

unsigned ui_len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}
void ui_copy(char *d, const char *s, unsigned max)
{
    while (--max && *s)
        *d++ = *s++;
    *d = 0;
}
void ui_add(char *d, const char *s, unsigned max)
{
    unsigned n = ui_len(d);
    ui_copy(d + n, s, max - n);
}
#define UF      (look->bold ? DF_BOLD : DF_UI)  /* Menues, Beschriftungen */

static int up(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c == 0x84 ? 0x8E : c == 0x94 ? 0x99
           : c == 0x81 ? 0x9A : c;
}
/* Buchstabe zu einer Taste mit Alt, da kommt kein Zeichen */
static int letter(const struct de *e)
{
    static const char t[] = "QWERTZUIOP\x9A" "+\0\0ASDFGHJKL\x99\x8E\0\0\0YXCVBNM";
    unsigned c = UI_CODE(e);
    return UI_CHAR(e) > 32 ? up(UI_CHAR(e))
           : c >= 0x10 && c < 0x10 + sizeof t - 1 ? (uint8_t)t[c - 0x10] : 0;
}
static int amp(const char *s)           /* der Buchstabe hinter & */
{
    for (; s && *s; s++)
        if (*s == '&')
            return up((uint8_t)s[1]);
    return -1;
}

void ui_edge(uint8_t win, int x, int y, int w, int h, uint32_t c)
{
    dsp_fill(win, x, y, (unsigned)w, 1, c);
    dsp_fill(win, x, y + h - 1, (unsigned)w, 1, c);
    dsp_fill(win, x, y, 1, (unsigned)h, c);
    dsp_fill(win, x + w - 1, y, 1, (unsigned)h, c);
}
void ui_box(uint8_t win, int x, int y, int w, int h, int sunk)
{
    uint32_t a = sunk ? look->shadow : look->light, b = sunk ? look->light : look->shadow;
    dsp_fill(win, x, y, (unsigned)w, 1, a);
    dsp_fill(win, x, y, 1, (unsigned)h, a);
    dsp_fill(win, x, y + h - 1, (unsigned)w, 1, b);
    dsp_fill(win, x + w - 1, y, 1, (unsigned)h, b);
    if (sunk)
        ui_edge(win, x + 1, y + 1, w - 2, h - 2, look->frame);
}
static int amp_width(const char *s)
{
    char b[128];
    unsigned n = 0;
    for (; *s && n < sizeof b - 1; s++)
        if (*s != '&')
            b[n++] = *s;
    b[n] = 0;
    return dsp_width(b, UF);
}
void ui_amp(uint8_t win, int x, int y, const char *s, uint32_t fg)
{
    char b[128];
    unsigned n = 0;
    int at = -1, w = 0;
    for (; *s && n < sizeof b - 1; s++) {
        if (*s == '&' && at < 0) {
            b[n] = 0;
            at = dsp_width(b, UF);
            w = ui_width[UF - 1][(uint8_t)s[1]];
            continue;
        }
        b[n++] = *s;
    }
    b[n] = 0;
    dsp_label(win, x, y, b, fg, DC_NONE, UF);
    if (at >= 0)
        dsp_fill(win, x + at, y + 13, (unsigned)w - 1, 1, fg);
}
void ui_fit(char *d, const char *s, int w, unsigned font)
{
    unsigned n;
    ui_copy(d, s, 128);
    if (dsp_width(d, font) <= w)
        return;
    for (n = ui_len(d); n; n--) {
        ui_copy(d + n, "...", 4);
        if (dsp_width(d, font) <= w)
            return;
    }
    *d = 0;
}

/* --- Fenster und Ereignisse ------------------------------------------------ */

void ui_open(struct ui_win *u, uint32_t ground, uint32_t flags, const char *title,
             int x, int y, struct ui_win *owner)
{
    u->next = wins;
    wins = u;
    dsp_open_at(u->id, (unsigned)u->w, (unsigned)u->h, ground, flags, title, x, y,
                owner ? owner->id : 0);
}
void ui_close(struct ui_win *u)
{
    struct ui_win **p = &wins;
    while (*p && *p != u)
        p = &(*p)->next;
    if (*p)
        *p = u->next;
    dsp_close(u->id);
}

int ui_next(struct de *e, uint32_t ms) { return dsp_event(e, ms); }

int ui_double(const struct de *e)
{
    static uint64_t last;
    static int lx, ly;
    uint64_t t;
    int d;
    nk1(NK_CLOCK, &t);
    d = t - last < dsp_click * 1000U && e->x - lx < 4 && lx - e->x < 4 && e->y - ly < 4 &&
        ly - e->y < 4;
    last = d ? 0 : t;
    lx = e->x;
    ly = e->y;
    return d;
}

static int bar_x(const struct ui_win *u, unsigned m)
{
    int x = 4;
    unsigned i;
    for (i = 0; i < m; i++)
        x += amp_width(u->menu[i].text) + 16;
    return x;
}
static const struct ui_win *bar_u;      /* offenes Menue: dieses Fenster, ... */
static unsigned bar_m;                  /* ... dieser Titel */
static void bar_one(const struct ui_win *u, unsigned m, int on)
{
    int x = bar_x(u, m), w = amp_width(u->menu[m].text) + 16;
    dsp_fill(u->id, x, 0, (unsigned)w, UI_BAR - 1, on ? look->pick : look->menu);
    ui_amp(u->id, x + 8, 2, u->menu[m].text, on ? look->pick_text : look->menu_text);
}
static void bar_open(const struct ui_win *u, unsigned m, int on)
{
    if (m >= u->nmenu)
        return;
    bar_u = on ? u : 0;
    bar_m = m;
    bar_one(u, m, on);
}
static int bar_hit(const struct ui_win *u, int x, int y)
{
    unsigned i;
    if (y >= 0 && y < UI_BAR)
        for (i = 0; i < u->nmenu; i++)
            if (x >= bar_x(u, i) && x < bar_x(u, i + 1))
                return (int)i;
    return -1;
}

#define ROW     18
#define LINE    8
struct popup {
    const struct ui_menu *m;
    int w, h, x, y, keys;               /* keys: Spalte der Tasten */
    uint8_t id;
};
static int item_y(const struct popup *p, unsigned n)
{
    int y = 2;
    unsigned i;
    for (i = 0; i < n; i++)
        y += p->m->item[i].text ? ROW : LINE;
    return y;
}
static void split(const char *s, char *a, const char **b)
{
    unsigned n = 0;
    for (; s[n] && s[n] != '\t' && n < 79; n++)
        a[n] = s[n];
    a[n] = 0;
    *b = s[n] ? s + n + 1 : "";
}
static void item_paint(const struct popup *p, int i, int on)
{
    const struct ui_item *t = &p->m->item[i];
    int y = item_y(p, (unsigned)i);
    uint32_t c = t->flags & UI_GRAY ? look->gray : on ? look->pick_text : look->menu_text;
    char a[80];
    const char *b;
    static const uint8_t tick[8] = { 0x01, 0x03, 0x06, 0x8C, 0xD8, 0x70, 0x20, 0 };
    if (!t->text) {
        dsp_fill(p->id, 1, y + LINE / 2, (unsigned)p->w - 2, 1, look->menu_text);
        return;
    }
    dsp_fill(p->id, 1, y, (unsigned)p->w - 2, ROW, on ? look->pick : look->menu);
    split(t->text, a, &b);
    ui_amp(p->id, 22, y + 2, a, c);
    dsp_label(p->id, p->keys, y + 2, b, c, DC_NONE, UF);
    if (t->flags & UI_CHECK)
        dsp_mono(p->id, 8, y + 5, 8, 8, tick, 1, c, DC_NONE);
}
static int item_hit(const struct popup *p, int x, int y)
{
    unsigned i;
    if (x < 1 || x >= p->w - 1)
        return -1;
    for (i = 0; i < p->m->n; i++)
        if (p->m->item[i].text && y >= item_y(p, i) && y < item_y(p, i) + ROW)
            return (int)i;
    return -1;
}
static const struct ui_menu *own;       /* ui_menu_at statt der Leiste */
static int own_x, own_y;
static void popup_open(struct popup *p, const struct ui_win *u, int m)
{
    unsigned i;
    int a = 0, b = 0;
    p->m = m < 0 ? own : &u->menu[m];
    for (i = 0; i < p->m->n; i++) {
        char l[80];
        const char *k;
        int w;
        if (!p->m->item[i].text)
            continue;
        split(p->m->item[i].text, l, &k);
        w = amp_width(l);
        a = w > a ? w : a;
        w = dsp_width(k, UF);
        b = w > b ? w : b;
    }
    p->keys = 22 + a + 16;
    p->w = b ? p->keys + b + 12 : 22 + a + 16;
    p->h = item_y(p, p->m->n) + 2;
    p->x = m < 0 ? own_x : bar_x(u, (unsigned)m);
    p->y = m < 0 ? own_y : UI_BAR - 1;
    p->id = p->id == 254 ? 255 : 254;   /* spaete Ereignisse gehoeren dem alten */
    dsp_open_at(p->id, (unsigned)p->w, (unsigned)p->h, DC_ROLE + 4, DW_POPUP, "", p->x,
                p->y, u->id);
}

static int step(const struct popup *p, int i, int d)
{
    unsigned k;
    for (k = 0; k < p->m->n; k++) {
        i += d;
        i = i < 0 ? (int)p->m->n - 1 : i >= (int)p->m->n ? 0 : i;
        if (p->m->item[i].text)
            return i;
    }
    return -1;
}

/* Klappmenue m offen, bis etwas gewaehlt ist oder nicht. 0 = nichts */
static unsigned menu_run(struct ui_win *u, int m, int key)
{
    static struct popup p;
    struct de e;
    int sel, k, on, done = 0, press = !key, to;
    unsigned id = 0;

    bar_open(u, (unsigned)m, 1);
    popup_open(&p, u, m);
    sel = key ? step(&p, -1, 1) : -1;
    while (!done) {
        to = -1;
        ui_next(&e, NK_FOREVER);
        on = sel;
        if (e.win == p.id && e.type == DE_EXPOSE) {
            unsigned i;
            ui_edge(p.id, 0, 0, p.w, p.h, look->frame);
            for (i = 0; i < p.m->n; i++)
                if (item_y(&p, i) < e.y + e.h && item_y(&p, i + 1) > e.y)
                    item_paint(&p, (int)i, (int)i == sel);
            continue;
        }
        if (e.win == p.id && e.type == DE_PLACE) {
            p.x = e.x;
            p.y = e.y;
            continue;
        }
        if (e.win == p.id && e.type == DE_CLOSE)
            break;
        if (e.type == DE_MOUSE && (e.win == p.id || e.win == u->id)) {
            int inside = e.win == p.id, was = held;
            held = e.buttons;
            k = item_hit(&p, inside ? e.x : e.x - p.x, inside ? e.y : e.y - p.y);
            to = inside || m < 0 ? -1 : bar_hit(u, e.x, e.y);
            if (held && !was) {
                if (k < 0 && (to < 0 || to == m)) {
                    if (!inside)
                        done = 1;
                    to = -1;
                }
                press = 1;
            } else if (!held && was && k < 0 && to < 0 && press && !inside)
                done = 1;
            if (held || k >= 0 || inside)
                sel = k;
            if (!held)
                to = -1;
            if (!held && was && k >= 0) {
                if (!(p.m->item[k].flags & UI_GRAY)) {
                    id = p.m->item[k].id;
                    done = 1;
                }
            }
        } else if (e.type == DE_KEY && e.win == u->id) {
            if (e.w == NKK_ALT)
                break;
            if (!UI_DOWN(&e))
                continue;
            k = UI_CODE(&e);
            if (k == UK_ESC || k == UK_F(10))
                break;
            if (m < 0 && (k == UK_LEFT || k == UK_RIGHT))
                ;
            else if (k == UK_LEFT)
                to = m ? m - 1 : (int)u->nmenu - 1;
            else if (k == UK_RIGHT)
                to = m + 1 < (int)u->nmenu ? m + 1 : 0;
            else if (k == UK_UP || k == UK_DOWN)
                sel = step(&p, sel, k == UK_UP ? -1 : 1);
            else {
                int hit = k == UK_ENTER ? sel : -1;
                unsigned i;
                for (i = 0; i < p.m->n && hit < 0; i++)
                    if (amp(p.m->item[i].text) == letter(&e))
                        hit = (int)i;
                if (hit >= 0 && !(p.m->item[hit].flags & UI_GRAY)) {
                    id = p.m->item[hit].id;
                    done = 1;
                }
            }
        } else {
            ui_dispatch(&e);
            if (e.win == u->id && ((e.type == DE_FOCUS && !e.w) || e.type == DE_CLOSE))
                break;
            continue;
        }
        if (sel != on && !done) {
            if (on >= 0)
                item_paint(&p, on, 0);
            if (sel >= 0)
                item_paint(&p, sel, 1);
        }
        if (to >= 0 && to != m && !done) {
            bar_open(u, (unsigned)m, 0);
            dsp_close(p.id);
            m = to;
            bar_open(u, (unsigned)m, 1);
            popup_open(&p, u, m);
            sel = e.type == DE_KEY ? step(&p, -1, 1) : -1;
        }
    }
    bar_open(u, (unsigned)m, 0);
    dsp_close(p.id);
    return id;
}
unsigned ui_menu_at(struct ui_win *u, int x, int y, const struct ui_menu *m, int key)
{
    own = m;
    own_x = x;
    own_y = y;
    return menu_run(u, -1, key);
}
static void menu(struct ui_win *u, int m, int key)
{
    unsigned id = menu_run(u, m, key);
    if (id)
        u->command(u, id);
}

void ui_dispatch(struct de *e)
{
    struct ui_win *u;
    unsigned i;
    for (u = wins; u && u->id != e->win; u = u->next)
        ;
    if (!u)
        return;
    switch (e->type) {
    case DE_SIZE:
        u->w = e->w;
        u->h = e->h;
        dsp_sized(u->id);
        break;
    case DE_PLACE:
        u->x = e->x;
        u->y = e->y;
        u->state = e->w;
        break;
    case DE_EXPOSE:
        if (u->nmenu && e->y < UI_BAR) {
            dsp_fill(u->id, 0, 0, (unsigned)u->w, UI_BAR - 1, look->menu);
            dsp_fill(u->id, 0, UI_BAR - 1, (unsigned)u->w, 1, look->frame);
            for (i = 0; i < u->nmenu; i++)
                bar_one(u, i, u == bar_u && i == bar_m);
        }
        if (u->paint)
            u->paint(u, e->x, e->y, e->w, e->h);
        return;
    case DE_MOUSE:
        if (e->buttons && !held && u->nmenu && e->y >= 0 && e->y < UI_BAR) {
            int m = bar_hit(u, e->x, e->y);
            held = e->buttons;
            if (m >= 0)
                menu(u, m, 0);
            return;
        }
        i = held;
        held = e->buttons;
        if (u->event) {                 /* h: welche gerade gedrueckt wurden */
            e->h = (uint16_t)(e->buttons & ~i);
            u->event(u, e);
        }
        return;
    case DE_KEY:
        if (u->nmenu && (UI_DOWN(e) || e->w == NKK_ALT)) {
            if (UI_CODE(e) == UK_F(10) || e->w == NKK_ALT) {
                menu(u, 0, 1);
                return;
            }
            if (e->mods & NKM_ALT)
                for (i = 0; i < u->nmenu; i++)
                    if (amp(u->menu[i].text) == letter(e)) {
                        menu(u, (int)i, 1);
                        return;
                    }
        }
    }
    if (u->event)
        u->event(u, e);
}

int ui_track(struct ui_win *u, struct de *e)
{
    while (held) {
        ui_next(e, NK_FOREVER);
        if (e->type == DE_MOUSE && e->win == u->id) {
            held = e->buttons;
            return held;
        }
        ui_dispatch(e);
        if (e->type == DE_FOCUS && !e->w)
            held = 0;
    }
    return 0;
}

/* --- Bildlaufleiste --------------------------------------------------------- */

/* Rechteck der Leiste: laengs ab at, quer ab from */
static void sfill(uint8_t win, const struct ui_scroll *s, int at, int from, int len, int thick,
                  uint32_t c)
{
    if (s->across)
        dsp_fill(win, s->x + at, s->y + from, (unsigned)len, (unsigned)thick, c);
    else
        dsp_fill(win, s->x + from, s->y + at, (unsigned)thick, (unsigned)len, c);
}
static int thumb(const struct ui_scroll *s, int *len)   /* ab Anfang der Leiste */
{
    int way = s->h - 2 * UI_SB, l;
    if (way < 8 || s->max <= 0) {
        *len = 0;
        return UI_SB;
    }
    l = way * s->page / (s->page + s->max);
    *len = l = l < 16 ? (way < 16 ? way : 16) : l;
    return UI_SB + (int)((int64_t)(way - l) * s->pos / s->max);
}
static void arrow(uint8_t win, const struct ui_scroll *s, int at, int down)
{
    static const uint8_t a[4][8] = { { 0, 0x10, 0x38, 0x7C, 0xFE, 0, 0, 0 },
                                     { 0, 0, 0xFE, 0x7C, 0x38, 0x10, 0, 0 },
                                     { 0x10, 0x38, 0x7C, 0xFE, 0x38, 0x38, 0x38, 0 },
                                     { 0x38, 0x38, 0x38, 0xFE, 0x7C, 0x38, 0x10, 0 } };
    const uint8_t *p = a[look->nt * 2 + down];
    uint8_t turned[8];
    int x = s->x + (s->across ? at : 0), y = s->y + (s->across ? 0 : at), i, k;
    if (s->across) {
        for (i = 0; i < 8; i++)
            for (turned[i] = 0, k = 0; k < 8; k++)
                turned[i] |= (uint8_t)((p[k] >> (7 - i) & 1) << (7 - k));
        p = turned;
    }
    dsp_fill(win, x, y, UI_SB, UI_SB, look->face);
    ui_edge(win, x, y, UI_SB, UI_SB, look->frame);
    ui_box(win, x + 1, y + 1, UI_SB - 2, UI_SB - 2, 0);
    dsp_mono(win, x + 5, y + 5, 8, 8, p, 1, look->face_text, DC_NONE);
}
static void trough(uint8_t win, const struct ui_scroll *s)
{
    int l, t = thumb(s, &l), y = UI_SB, e = s->h - UI_SB;
    if (e <= y)
        return;
    sfill(win, s, y, 0, e - y, 1, look->frame);
    sfill(win, s, y, UI_SB - 1, e - y, 1, look->frame);
    if (t > y)
        sfill(win, s, y, 1, t - y, UI_SB - 2, 0xE0E0E0);
    if (t + l < e)
        sfill(win, s, t + l, 1, e - t - l, UI_SB - 2, 0xE0E0E0);
    if (l) {
        sfill(win, s, t, 1, l, UI_SB - 2, look->face);
        if (s->across)
            ui_box(win, s->x + t, s->y + 1, l, UI_SB - 2, 0);
        else
            ui_box(win, s->x + 1, s->y + t, UI_SB - 2, l, 0);
    }
}
void ui_scroll_paint(uint8_t win, const struct ui_scroll *s)
{
    arrow(win, s, 0, 0);
    arrow(win, s, s->h - UI_SB, 1);
    trough(win, s);
}
static void to_pos(struct ui_win *u, struct ui_scroll *s, int p,
                   void (*moved)(void *), void *arg)
{
    p = p > s->max ? s->max : p;
    p = p < 0 ? 0 : p;
    if (p == s->pos)
        return;
    s->pos = p;
    trough(u->id, s);
    moved(arg);
}
void ui_scroll_mouse(struct ui_win *u, struct ui_scroll *s, const struct de *e0,
                     void (*moved)(void *), void *arg)
{
    struct de e = *e0;
#define ALONG(e) (s->across ? (e).x - s->x : (e).y - s->y)
    int l, t = thumb(s, &l), y = ALONG(e), d, way = s->h - 2 * UI_SB - l, at;
    if (l && y >= t && y < t + l) {     /* Schieber ziehen */
        at = y - t;
        while (ui_track(u, &e))
            if (way > 0)
                to_pos(u, s, (int)(((int64_t)(ALONG(e) - at - UI_SB) * s->max + way / 2) / way),
                       moved, arg);
        return;
    }
    d = y < UI_SB ? -s->line : y >= s->h - UI_SB ? s->line : y < t ? -s->page : s->page;
    to_pos(u, s, s->pos + d, moved, arg);
    for (l = 400; held; l = 80) {       /* gehalten: weiter */
        if (!ui_next(&e, (uint32_t)l))
            to_pos(u, s, s->pos + d, moved, arg);
        else if (e.type == DE_MOUSE && e.win == u->id)
            held = e.buttons;
        else
            ui_dispatch(&e);
    }
}

/* --- Dialoge ----------------------------------------------------------------- */

struct dialog {
    struct ui_win u;                    /* zuerst: paint bekommt es */
    struct ui_ctl *c;
    unsigned n;
    int focus, down, result;            /* down: Knopf, den die Maus haelt */
    uint8_t active;
    int (*hook)(struct ui_ctl *c, unsigned what);
    struct dialog *outer;
};
static struct dialog *top;

static int takes(const struct ui_ctl *c)        /* bekommt den Fokus */
{
    return !(c->flags & UF_GRAY) && c->type != UT_LABEL && c->type != UT_ICON &&
           c->type != UT_GROUP && !(c->type == UT_RADIO && !c->value);
}
static int rows(const struct ui_ctl *c) { return (c->h - 4) / 16; }
static struct ui_scroll bar_of(const struct ui_ctl *c)
{
    int max = (int)c->n - rows(c);
    return (struct ui_scroll){ c->x + c->w - UI_SB - 2, c->y + 2, c->h - 4, c->top,
                               max < 0 ? 0 : max, rows(c), 1, 0 };
}
static void dots(uint8_t id, int x, int y, int w, int h)        /* Fokus */
{
    int i;
    static const uint8_t a[40] = { [0 ... 39] = 0xAA };
    for (i = 0; w - i > 0; i += 320) {
        unsigned k = w - i > 320 ? 320 : (unsigned)(w - i);
        dsp_mono(id, x + i, y, k, 1, a, 40, look->text, DC_NONE);
        dsp_mono(id, x + i, y + h - 1, k, 1, a, 40, look->text, DC_NONE);
    }
    for (i = 0; i < h; i += 2) {
        dsp_fill(id, x, y + i, 1, 1, look->text);
        dsp_fill(id, x + w - 1, y + i, 1, 1, look->text);
    }
}

static int part_width(const char *s, int n)
{
    int w = 0;
    while (n-- > 0 && *s)
        w += ui_width[0][(uint8_t)*s++];
    return w;
}
static void edit_paint(struct dialog *d, struct ui_ctl *c, int on)
{
    int x = c->x + 5, room = c->w - 10, at = part_width(c->text, c->caret), w;
    uint32_t bg = c->flags & (UF_FIXED | UF_GRAY) ? look->face : look->window;
    if (at - c->top > room - 2)         /* Schreibmarke im Bild halten */
        c->top = at - room + 2;
    if (at < c->top)
        c->top = at;
    dsp_fill(d->u.id, c->x + 2, c->y + 2, (unsigned)c->w - 4, (unsigned)c->h - 4, bg);
    dsp_clip(d->u.id, x, c->y + 2, (unsigned)room, (unsigned)c->h - 4);
    w = dsp_width(c->text, DF_UI);
    if (on && c->all && w) {
        dsp_fill(d->u.id, x - c->top, c->y + 3, (unsigned)w, (unsigned)c->h - 6, look->pick);
        dsp_label(d->u.id, x - c->top, c->y + 4, c->text, look->pick_text, DC_NONE, DF_UI);
    } else
        dsp_label(d->u.id, x - c->top, c->y + 4, c->text,
                  c->flags & UF_GRAY ? look->gray : look->text, DC_NONE, DF_UI);
    if (on && !c->all)
        dsp_fill(d->u.id, x - c->top + at, c->y + 4, 1, (unsigned)c->h - 8, look->text);
    dsp_clip(d->u.id, 0, 0, 0, 0);
}
static void list_rows(struct dialog *d, struct ui_ctl *c, int on)
{
    int i, w = c->w - 4 - UI_SB, r = rows(c);
    for (i = 0; i <= r; i++) {
        int k = c->top + i, sel = k == c->value, y = c->y + 2 + i * 16,
            h = i < r ? 16 : c->h - 4 - r * 16;
        char t[128];
        if (h <= 0)
            break;
        dsp_fill(d->u.id, c->x + 2, y, (unsigned)w, (unsigned)h,
                 sel && i < r ? look->pick : look->window);
        if (i == r || k >= (int)c->n)
            continue;
        ui_fit(t, c->row((unsigned)k), w - 8, DF_UI);
        dsp_label(d->u.id, c->x + 6, y, t, sel ? look->pick_text : look->text, DC_NONE, DF_UI);
        if (sel && on)
            dots(d->u.id, c->x + 2, y, w, 16);
    }
}
static void ctl_paint(struct dialog *d, struct ui_ctl *c)
{
    uint8_t id = d->u.id;
    int on = d->active && d->focus == (int)(c - d->c), x = c->x, y = c->y, w, down;
    uint32_t fg = c->flags & UF_GRAY ? look->gray : look->face_text;
    static const uint8_t tick[8] = { 0x00, 0x02, 0x06, 0x8C, 0xD8, 0x70, 0x20, 0 },
        ring[24] = { 0x0F, 0x00, 0x30, 0xC0, 0x40, 0x20, 0x40, 0x20, 0x80, 0x10,
                     0x80, 0x10, 0x80, 0x10, 0x80, 0x10, 0x40, 0x20, 0x40, 0x20,
                     0x30, 0xC0, 0x0F, 0x00 },
        cross[22] = { 0x80, 0x20, 0x40, 0x40, 0x20, 0x80, 0x11, 0x00, 0x0A, 0x00,
                      0x04, 0x00, 0x0A, 0x00, 0x11, 0x00, 0x20, 0x80, 0x40, 0x40,
                      0x80, 0x20 },
        dot[6] = { 0x78, 0xFC, 0xFC, 0xFC, 0xFC, 0x78 };
    switch (c->type) {
    case UT_LABEL: {                    /* mehrzeilig mit \n */
        const char *s = c->text;
        dsp_fill(id, x, y, (unsigned)c->w, (unsigned)c->h, look->face);
        while (*s) {
            char b[128];
            unsigned n = 0;
            for (; s[n] && s[n] != '\n' && n < 127; n++)
                b[n] = s[n];
            b[n] = 0;
            ui_amp(id, x, y, b, fg);
            s += n + (s[n] == '\n');
            y += 16;
        }
        break;
    }
    case UT_BUTTON:
        down = d->down == (int)(c - d->c);
        ui_edge(id, x, y, c->w, c->h, look->frame);
        if (look->nt)                   /* runde Ecken */
            for (w = 0; w < 4; w++)
                dsp_fill(id, x + (w & 1 ? c->w - 1 : 0), y + (w & 2 ? c->h - 1 : 0), 1, 1,
                         look->face);
        if (c->flags & UF_DEFAULT)
            ui_edge(id, x + 1, y + 1, c->w - 2, c->h - 2, look->frame);
        w = c->flags & UF_DEFAULT ? 2 : 1;
        dsp_fill(id, x + w, y + w, (unsigned)(c->w - 2 * w), (unsigned)(c->h - 2 * w),
                 look->face);
        if (down) {
            dsp_fill(id, x + w, y + w, (unsigned)(c->w - 2 * w), 1, look->shadow);
            dsp_fill(id, x + w, y + w, 1, (unsigned)(c->h - 2 * w), look->shadow);
        } else
            ui_box(id, x + w, y + w, c->w - 2 * w, c->h - 2 * w, 0);
        w = amp_width(c->text);
        ui_amp(id, x + (c->w - w) / 2 + down, y + (c->h - 15) / 2 + down, c->text, fg);
        if (on)
            dots(id, x + (c->w - w) / 2 - 3 + down, y + (c->h - 15) / 2 - 1 + down,
                 w + 6, 17);
        break;
    case UT_CHECK:
    case UT_RADIO:                      /* der Fokus ragt eine Zeile hinaus */
        dsp_fill(id, x, y - 1, (unsigned)c->w, (unsigned)c->h + 1, look->face);
        if (c->type == UT_CHECK) {
            dsp_fill(id, x, y + 1, 13, 13, look->window);
            ui_edge(id, x, y + 1, 13, 13, look->text);
            if (c->value && look->nt)
                dsp_mono(id, x + 1, y + 2, 11, 11, cross, 2, fg, DC_NONE);
            else if (c->value)
                dsp_mono(id, x + 3, y + 4, 8, 8, tick, 1, fg, DC_NONE);
        } else {
            dsp_mono(id, x, y + 1, 12, 12, ring, 2, look->text, DC_NONE);
            if (c->value)
                dsp_mono(id, x + 3, y + 4, 6, 6, dot, 1, fg, DC_NONE);
        }
        ui_amp(id, x + 20, y, c->text, fg);
        if (on)
            dots(id, x + 17, y - 1, amp_width(c->text) + 6, 17);
        break;
    case UT_EDIT:
        ui_box(id, x, y, c->w, c->h, 1);
        edit_paint(d, c, on);
        break;
    case UT_LIST: {
        struct ui_scroll s = bar_of(c);
        ui_box(id, x, y, c->w, c->h, 1);
        list_rows(d, c, on);
        ui_scroll_paint(id, &s);
        break;
    }
    case UT_ICON:
        dsp_fill(id, x, y, 32, 32, look->face);
        if (c->sym)
            dsp_icon(id, x, y, c->sym);
        break;
    case UT_GROUP:
        ui_edge(id, x + 1, y + 8, c->w - 1, c->h - 8, look->light);
        ui_edge(id, x, y + 7, c->w - 1, c->h - 8, look->shadow);
        dsp_fill(id, x + 7, y, (unsigned)amp_width(c->text) + 6, 15, look->face);
        ui_amp(id, x + 10, y, c->text, fg);
    }
}
static void dlg_paint(struct ui_win *u, int x, int y, int w, int h)
{
    struct dialog *d = (struct dialog *)u;
    unsigned i;
    for (i = 0; i < d->n; i++) {
        struct ui_ctl *c = &d->c[i];
        if (c->x < x + w && c->x + c->w > x && c->y < y + h && c->y + c->h > y)
            ctl_paint(d, c);
    }
}
void ui_refresh(struct ui_ctl *c)
{
    struct dialog *d;
    for (d = top; d; d = d->outer)
        if (c >= d->c && c < d->c + d->n) {
            if (c->type == UT_EDIT && c->caret > (int)ui_len(c->text))
                c->caret = (int)ui_len(c->text);
            if (c->type == UT_LIST) {   /* neuer Inhalt */
                struct ui_scroll s;
                if (c->value >= c->top + rows(c))
                    c->top = c->value - rows(c) + 1;
                if (c->value >= 0 && c->value < c->top)
                    c->top = c->value;
                s = bar_of(c);
                c->top = c->top > s.max ? s.max : c->top;
            }
            ctl_paint(d, c);
        }
}
static void say(struct dialog *d, struct ui_ctl *c, unsigned what)
{
    int r = d->hook ? d->hook(c, what) : 0;
    if (r > 0)
        d->result = r;
    else if (!r && !(what & UI_CHANGED) && c->type == UT_BUTTON && c->flags & UF_END)
        d->result = c->id;
}
static void focus_on(struct dialog *d, int i)
{
    int was = d->focus;
    struct ui_ctl *c = &d->c[i];
    if (i == was)
        return;
    d->focus = i;
    if (c->type == UT_EDIT) {
        c->all = 1;
        c->caret = (int)ui_len(c->text);
    }
    if (was >= 0)
        ctl_paint(d, &d->c[was]);
    ctl_paint(d, c);
}
static void focus_step(struct dialog *d, int s)
{
    int i = d->focus;
    unsigned k;
    for (k = 0; k < d->n; k++) {
        i = (i + s + (int)d->n) % (int)d->n;
        if (takes(&d->c[i])) {
            focus_on(d, i);
            return;
        }
    }
}
static void radio(struct dialog *d, struct ui_ctl *c)   /* alle nebeneinander */
{
    struct ui_ctl *a = c, *b = c;
    while (a > d->c && a[-1].type == UT_RADIO)
        a--;
    while (b < d->c + d->n - 1 && b[1].type == UT_RADIO)
        b++;
    for (; a <= b; a++)
        if (a->value != (a == c)) {
            a->value = a == c;
            ctl_paint(d, a);
        }
    focus_on(d, (int)(c - d->c));
    say(d, c, UI_CHANGED);
}
static void pressed(struct dialog *d, struct ui_ctl *c)
{
    if (c->flags & UF_GRAY)
        return;
    if (c->type == UT_CHECK) {
        c->value = !c->value;
        ctl_paint(d, c);
        say(d, c, UI_CHANGED);
    } else if (c->type == UT_RADIO)
        radio(d, c);
    else if (c->type == UT_BUTTON)
        say(d, c, c->id);
}
static void list_to(struct dialog *d, struct ui_ctl *c, int i)
{
    int t = c->top, was = c->value;
    if (!c->n)
        return;
    i = i >= (int)c->n ? (int)c->n - 1 : i < 0 ? 0 : i;
    c->value = i;
    if (i < c->top)
        c->top = i;
    if (i >= c->top + rows(c))
        c->top = i - rows(c) + 1;
    list_rows(d, c, 1);
    if (t != c->top) {
        struct ui_scroll s = bar_of(c);
        ui_scroll_paint(d->u.id, &s);
    }
    if (was != i)
        say(d, c, UI_CHANGED);
}

static void edit_key(struct dialog *d, struct ui_ctl *c, const struct de *e)
{
    int n = (int)ui_len(c->text), k = UI_CODE(e), i, change = 0, ch = UI_CHAR(e);
    if (k == UK_LEFT || k == UK_RIGHT || k == UK_HOME || k == UK_END) {
        c->caret = k == UK_HOME ? 0 : k == UK_END ? n
                   : k == UK_LEFT ? c->all ? 0 : c->caret - (c->caret > 0)
                   : c->all ? n : c->caret + (c->caret < n);
        c->all = 0;
    } else if (c->flags & UF_FIXED)
        return;
    else if (k == UK_BACK || k == UK_DEL || (ch >= 32 && ch != 127 &&
             !(e->mods & (NKM_CTRL | NKM_ALT)) )) {
        change = 1;
        if (c->all) {
            c->text[0] = 0;
            c->caret = n = 0;
            c->all = 0;
            if (k == UK_BACK || k == UK_DEL)
                goto show;
        }
        if (k == UK_BACK) {
            if (!c->caret)
                return;
            c->caret--;
        }
        if (k == UK_BACK || k == UK_DEL)
            for (i = c->caret; i < n; i++)
                c->text[i] = c->text[i + 1];
        else if (n + 1 < (int)c->n) {
            for (i = n + 1; i > c->caret; i--)
                c->text[i] = c->text[i - 1];
            c->text[c->caret++] = (char)ch;
        }
    } else
        return;
show:
    edit_paint(d, c, 1);
    if (change)
        say(d, c, UI_CHANGED);
}

static void enter(struct dialog *d)
{
    struct ui_ctl *c = &d->c[d->focus];
    unsigned i;
    if (d->focus >= 0 && c->type == UT_BUTTON) {
        pressed(d, c);
        return;
    }
    for (i = 0; i < d->n; i++)
        if (d->c[i].type == UT_BUTTON && d->c[i].flags & UF_DEFAULT)
            pressed(d, &d->c[i]);
}
const struct de *ui_key;
static void dlg_key(struct dialog *d, const struct de *e)
{
    struct ui_ctl *c = d->focus >= 0 ? &d->c[d->focus] : 0;
    int k = UI_CODE(e), i;
    if (!UI_DOWN(e))
        return;
    if (c && c->flags & UF_KEYS && (e->mods & NKM_CTRL || (!(e->mods & NKM_ALT) &&
        k != UK_ESC && k != UK_TAB && k != UK_ENTER))) {
        ui_key = e;
        say(d, c, UI_CHANGED);
        ctl_paint(d, c);
        return;
    }
    /* ohne Alt nur, wo Buchstaben sonst nichts bedeuten */
    if ((e->mods & NKM_ALT && k != 0x38) ||
        (UI_CHAR(e) > 32 && (!c || (c->type != UT_EDIT && c->type != UT_LIST)))) {
        for (i = 0; i < (int)d->n; i++)
            if (d->c[i].type != UT_EDIT && d->c[i].type != UT_LIST &&
                d->c[i].text && amp(d->c[i].text) == letter(e)) {
                if (d->c[i].type == UT_LABEL) { /* gehoert zum naechsten */
                    if (i + 1 < (int)d->n && takes(&d->c[i + 1]))
                        focus_on(d, i + 1);
                } else {
                    if (takes(&d->c[i]))
                        focus_on(d, i);
                    pressed(d, &d->c[i]);
                }
                return;
            }
        return;
    }
    if (k == UK_ESC)
        d->result = UI_CANCEL;
    else if (k == UK_TAB)
        focus_step(d, e->mods & NKM_SHIFT ? -1 : 1);
    else if (k == UK_ENTER)
        enter(d);
    else if (!c)
        ;
    else if (c->type == UT_EDIT)
        edit_key(d, c, e);
    else if (c->type == UT_LIST) {
        int r = rows(c), v = c->value;
        if (k == UK_UP || k == UK_DOWN || k == UK_PGUP || k == UK_PGDN)
            list_to(d, c, v + (k == UK_UP ? -1 : k == UK_DOWN ? 1 : k == UK_PGUP ? -r : r));
        else if (k == UK_HOME || k == UK_END)
            list_to(d, c, k == UK_HOME ? 0 : (int)c->n);
        else if (UI_CHAR(e) > 32)       /* naechste Zeile mit dem Buchstaben */
            for (i = 1; i <= (int)c->n; i++)
                if (up((uint8_t)*c->row((unsigned)(v + i) % c->n)) == up(UI_CHAR(e))) {
                    list_to(d, c, (int)((unsigned)(v + i) % c->n));
                    break;
                }
    } else if (k == UK_SPACE)
        pressed(d, c);
    else if (c->type == UT_RADIO && (k == UK_UP || k == UK_DOWN)) {
        c += k == UK_UP ? -1 : 1;
        if (c >= d->c && c < d->c + d->n && c->type == UT_RADIO)
            radio(d, c);
    } else if (k == UK_LEFT || k == UK_UP || k == UK_RIGHT || k == UK_DOWN)
        focus_step(d, k == UK_LEFT || k == UK_UP ? -1 : 1);
}

struct on_list {
    struct dialog *d;
    struct ui_ctl *c;
    struct ui_scroll s;
};
static void list_moved(void *p)
{
    struct on_list *o = p;
    o->c->top = o->s.pos;
    list_rows(o->d, o->c, 1);
}
static void dlg_mouse(struct dialog *d, struct de *e)
{
    unsigned i;
    int wheel = (int16_t)e->w, x = e->x, y = e->y;
    struct ui_ctl *c = 0;
    for (i = 0; i < d->n && !c; i++)
        if (d->c[i].type != UT_GROUP && x >= d->c[i].x && x < d->c[i].x + d->c[i].w &&
            y >= d->c[i].y && y < d->c[i].y + d->c[i].h)
            c = &d->c[i];
    if (!c)
        return;
    if (wheel && c->type == UT_LIST) {
        struct ui_scroll s = bar_of(c);
        int t = c->top - 3 * wheel;
        t = t > s.max ? s.max : t;
        s.pos = c->top = t < 0 ? 0 : t;
        list_rows(d, c, d->focus == (int)(c - d->c));
        ui_scroll_paint(d->u.id, &s);
    }
    if (!(e->h & 1) || c->flags & UF_GRAY)      /* links gedrueckt */
        return;
    i = (unsigned)(c - d->c);
    if (takes(c))
        focus_on(d, (int)i);
    if (c->type == UT_BUTTON) {
        d->down = (int)i;
        ctl_paint(d, c);
        while (ui_track(&d->u, e)) {
            int in = e->x >= c->x && e->x < c->x + c->w && e->y >= c->y &&
                     e->y < c->y + c->h;
            if (in != (d->down >= 0)) {
                d->down = in ? (int)i : -1;
                ctl_paint(d, c);
            }
        }
        if (d->down >= 0) {
            d->down = -1;
            ctl_paint(d, c);
            pressed(d, c);
        }
    } else if (c->type == UT_CHECK || c->type == UT_RADIO)
        pressed(d, c);
    else if (c->type == UT_LIST) {
        struct on_list o = { d, c, bar_of(c) };
        if (x >= o.s.x)
            ui_scroll_mouse(&d->u, &o.s, e, list_moved, &o);
        else {
            int twice = ui_double(e), k = c->top + (y - c->y - 2) / 16;
            if (k < (int)c->n) {
                list_to(d, c, k);
                if (twice)
                    say(d, c, c->id);
            }
        }
    } else if (c->type == UT_EDIT) {
        int k = 0, px = x - c->x - 5 + c->top;
        while (c->text[k] && part_width(c->text, k + 1) <= px + 2)
            k++;
        c->caret = k;
        c->all = 0;
        edit_paint(d, c, 1);
    }
}
static void dlg_event(struct ui_win *u, struct de *e)
{
    struct dialog *d = (struct dialog *)u;
    switch (e->type) {
    case DE_FOCUS:
        d->active = (uint8_t)e->w;
        if (d->focus >= 0)
            ctl_paint(d, &d->c[d->focus]);
        break;
    case DE_KEY:
        dlg_key(d, e);
        break;
    case DE_MOUSE:
        dlg_mouse(d, e);
        break;
    case DE_CLOSE:
        d->result = UI_CANCEL;
    }
}

int ui_dialog(struct ui_win *owner, const char *title, int w, int h,
              struct ui_ctl *c, unsigned n, int (*hook)(struct ui_ctl *c, unsigned what))
{
    struct dialog d;
    struct de e;
    unsigned i;
    memset(&d, 0, sizeof d);
    d.u.id = depth++;
    d.u.w = w;
    d.u.h = h;
    d.u.paint = dlg_paint;
    d.u.event = dlg_event;
    d.c = c;
    d.n = n;
    d.hook = hook;
    d.focus = d.down = -1;
    for (i = 0; i < n; i++) {
        c[i].top = 0;
        c[i].caret = c[i].type == UT_EDIT ? (int)ui_len(c[i].text) : 0;
        c[i].all = c[i].type == UT_EDIT;
        if (c[i].type == UT_LIST && c[i].value >= rows(&c[i]))
            c[i].top = c[i].value - rows(&c[i]) + 1;
        if (d.focus < 0 && takes(&c[i]))
            d.focus = (int)i;
    }
    d.outer = top;
    top = &d;
    held = 0;
    ui_open(&d.u, DC_ROLE + 15, DW_MODAL, title, 0, 0, owner);
    while (!d.result) {
        ui_next(&e, NK_FOREVER);
        if (e.type == DE_CLOSE && e.win != d.u.id)
            dsp_stay(e.win);            /* erst muss dieser hier fertig sein */
        else
            ui_dispatch(&e);
    }
    top = d.outer;
    ui_close(&d.u);
    depth--;
    held = 0;
    return d.result;
}

int ui_message(struct ui_win *owner, const char *title, const char *text, int kind)
{
    static const struct {
        const char *a, *b;
        uint16_t ia, ib;
    } t[] = { { "OK", 0, UI_OK, 0 }, { "OK", "Abbrechen", UI_OK, UI_CANCEL },
              { "&Ja", "&Nein", UI_YES, UI_NO }, { "&Ja", "&Nein", UI_YES, UI_NO } };
    struct ui_ctl c[4];
    const char *s = text;
    int w = kind == UM_YESNOCANCEL ? 260 : 200, l, h = 1, n = kind == UM_OK ? 2 : 3, first, gap = 96;
    char b[128];
    memset(c, 0, sizeof c);
    while (*s) {
        unsigned i = 0;
        for (; s[i] && s[i] != '\n' && i < 127; i++)
            b[i] = s[i];
        b[i] = 0;
        l = amp_width(b);
        w = l > w ? l : w;
        h += s[i] == '\n';
        s += i + (s[i] == '\n');
    }
    w += 40;
    c[0] = (struct ui_ctl){ .type = UT_LABEL, .x = 20, .y = 18, .w = (int16_t)(w - 40),
                            .h = (int16_t)(h * 16), .text = (char *)text };
    l = h * 16 + 36;
    if (kind == UM_YESNOCANCEL)
        n = 4;
    first = (w - (n - 1) * gap + 16) / 2;
    c[3] = (struct ui_ctl){ .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL,
        .x = (int16_t)(first + 2 * gap), .y = (int16_t)l, .w = 80, .h = 26,
        .text = "Abbrechen" };
    c[1] = (struct ui_ctl){ .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END,
        .id = t[kind].ia, .x = (int16_t)first,
        .y = (int16_t)l, .w = 80, .h = 26, .text = (char *)t[kind].a };
    c[2] = (struct ui_ctl){ .type = UT_BUTTON, .flags = UF_END, .id = t[kind].ib,
        .x = (int16_t)(first + gap), .y = (int16_t)l, .w = 80, .h = 26,
        .text = (char *)t[kind].b };
    return ui_dialog(owner, title, w, l + 40, c, (unsigned)n, 0);
}
