/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst DISPLAY.EXE (docs/GRAFIK-7X.md)
 *
 *   DISPLAY [BREITExHOEHE[xBITS]] [PROGRAMM ...]
 *
 * Ein Programm mit Parametern steht in Anfuehrungszeichen: "TERM EDIT A.TXT".
 *
 * Gibt Programmen Fenster auf einem Bildschirm: Rahmen, Reihenfolge, Tasten und
 * Maus. Er kennt kein Subsystem und haelt keine Bilder der Fenster: gezeichnet
 * wird sofort auf die Karte, abgeschnitten an dem, was darueber liegt. Er
 * startet die genannten Programme, laeuft in deren Sitzung und endet mit dem
 * letzten von ihnen; danach steht dort wieder Text.
 *
 * Er rechnet nur, wenn es Eingaben oder Auftraege gibt, sonst schlaeft er. */
#include "display.h"

#define NWIN    32
#define NCLI    24
#define NKID    8
#define NVIS    128                     /* sichtbare Stuecke je Fenster */
#define EDGE    4                       /* Rahmen */
#define BAR     20                      /* Titel */
#define NTITLE  48
#define BUFSIZE (4096 + DM_MAX + 8)

#define C_DESK  0x3A6EA5
#define C_FACE  0xC0C0C0
#define C_LIGHT 0xFFFFFF
#define C_DARK  0x808080
#define C_BLACK 0x000000
#define C_ON    0x000080
#define C_OFF   0x808080

struct client {
    int32_t rd, wr;                     /* wr < 0: frei */
    uint32_t have;
    uint8_t *buf;                       /* BUFSIZE, bleibt fuer den naechsten */
    uint8_t slow;                       /* Pipe war voll: es fehlt noch etwas */
};
struct win {
    struct client *c;                   /* 0 = frei */
    struct rect f;                      /* mit Rahmen */
    struct rect old;                    /* vor dem Vergroessern */
    struct rect need;                   /* noch zu meldendes DE_EXPOSE */
    uint32_t ground;
    uint8_t id, flags, big;
    uint8_t sizing;                     /* DE_SIZE ist unbeantwortet */
    uint8_t resize;                     /* DE_SIZE ist noch zu schicken */
    char title[NTITLE];
    uint8_t known;                      /* vis stimmt */
    uint16_t nvis;
    struct rect vis[NVIS];
};

extern const uint8_t font[256 * 16];    /* efi/font.c */
struct nk_display d;
int W, H;
int32_t dsp = -1;
static const struct card *card;
static uint8_t shown;                   /* der Bildschirm gehoert uns */

static struct client cli[NCLI];
static struct win wins[NWIN], desk;     /* desk: alles, was uebrig bleibt */
static struct win *order[NWIN];         /* 0 = oben */
static unsigned nwin;
static int32_t port, kid[NKID];
static unsigned nkid;
static uint8_t had;                     /* es war schon jemand da */

/* --- Hilfen -------------------------------------------------------------- */

void *memset(void *a, int c, size_t n)
{
    void *r = a;
    __asm__ volatile("rep stosb" : "+D"(a), "+c"(n) : "a"(c) : "memory");
    return r;
}
void *memcpy(void *a, const void *b, size_t n)
{
    void *r = a;
    uint32_t w = n >> 2;
    __asm__ volatile("rep movsl; mov %3, %%ecx; rep movsb"
                     : "+D"(a), "+S"(b), "+c"(w) : "r"(n & 3) : "memory");
    return r;
}
void *memmove(void *a, const void *b, size_t n)
{
    uint8_t *p = a;
    const uint8_t *q = b;
    if (p <= q || p >= q + n)           /* memcpy geht aufwaerts */
        return memcpy(a, b, n);
    p += n - 4;
    q += n - 4;
    if (!((n | (uint32_t)a | (uint32_t)b) & 3)) {
        n >>= 2;
        __asm__ volatile("std; rep movsl; cld" : "+D"(p), "+S"(q), "+c"(n)
                         : : "memory");
        return a;
    }
    p += 3;
    q += 3;
    __asm__ volatile("std; rep movsb; cld" : "+D"(p), "+S"(q), "+c"(n)
                     : : "memory");
    return a;
}
uint64_t now_us(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return t;
}
static unsigned len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}
static void say(const char *s) { nk_write(1, s, len(s)); }
static int bad(int32_t r) { return r < 0 && r > -4096; }

static int cut(struct rect *r, const struct rect *b)    /* 0 = leer */
{
    if (r->x0 < b->x0) r->x0 = b->x0;
    if (r->y0 < b->y0) r->y0 = b->y0;
    if (r->x1 > b->x1) r->x1 = b->x1;
    if (r->y1 > b->y1) r->y1 = b->y1;
    return r->x0 < r->x1 && r->y0 < r->y1;
}
static int inside(const struct rect *r, int x, int y)
{
    return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}
static struct rect screen(void)
{
    return (struct rect){ 0, 0, (int16_t)W, (int16_t)H };
}
/* a ohne b: hoechstens vier Stuecke */
static unsigned without(const struct rect *a, const struct rect *b,
                        struct rect *o)
{
    struct rect m = *a;
    unsigned n = 0;
    if (!cut(&m, b)) {
        o[0] = *a;
        return 1;
    }
    if (a->y0 < m.y0)
        o[n++] = (struct rect){ a->x0, a->y0, a->x1, m.y0 };
    if (a->x0 < m.x0)
        o[n++] = (struct rect){ a->x0, m.y0, m.x0, m.y1 };
    if (m.x1 < a->x1)
        o[n++] = (struct rect){ m.x1, m.y0, a->x1, m.y1 };
    if (m.y1 < a->y1)
        o[n++] = (struct rect){ a->x0, m.y1, a->x1, a->y1 };
    return n;
}
/* b aus der Liste schneiden. Wird sie zu lang, fehlt danach etwas im Bild; mit
 * 32 Fenstern kommt das praktisch nicht vor */
static unsigned carve(struct rect *l, unsigned n, const struct rect *b)
{
    unsigned i, m = n;
    for (i = 0; i < n; ) {
        struct rect o[4];
        unsigned k = without(&l[i], b, o), j;
        if (!k) {                       /* ganz weg */
            l[i] = l[--m];
            if (m < n)
                n = m;
            continue;
        }
        l[i++] = o[0];
        for (j = 1; j < k && m < NVIS; j++)
            l[m++] = o[j];
    }
    return m;
}

/* sichtbare Teile eines Fensters */
static void see(struct win *w)
{
    unsigned i;
    struct rect s = screen();
    if (w->known)
        return;
    w->known = 1;
    w->vis[0] = w->f;
    w->nvis = cut(&w->vis[0], &s) ? 1 : 0;
    for (i = 0; i < nwin && order[i] != w && w->nvis; i++)
        w->nvis = (uint16_t)carve(w->vis, w->nvis, &order[i]->f);
}
static void forget(void)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        order[i]->known = 0;
    desk.known = 0;
}
static struct rect content(const struct win *w)
{
    return (struct rect){ (int16_t)(w->f.x0 + EDGE),
                          (int16_t)(w->f.y0 + EDGE + BAR),
                          (int16_t)(w->f.x1 - EDGE), (int16_t)(w->f.y1 - EDGE) };
}

/* --- Zeiger ---------------------------------------------------------------
 * Ohne eigenen Zeiger der Karte malt ihn der Dienst: er verschwindet, bevor
 * etwas an seiner Stelle gezeichnet wird, und kommt vor dem naechsten Warten
 * wieder. */

static const char arrow[19][13] = {
    "X           ", "XX          ", "X.X         ", "X..X        ",
    "X...X       ", "X....X      ", "X.....X     ", "X......X    ",
    "X.......X   ", "X........X  ", "X.........X ", "X......XXXXX",
    "X...X..X    ", "X..XX..X    ", "X.X  X..X   ", "XX   X..X   ",
    "X     X..X  ", "      X..X  ", "       XX   "
};
static int px, py;                      /* Spitze */
static uint8_t drawn;                   /* selbst gemalt, steht im Bild */
static struct rect under_r;
static uint32_t under[12 * 19];

static void pointer_off(void)
{
    if (drawn)
        card->put(&under_r, under);
    drawn = 0;
}
static void pointer_on(void)
{
    struct rect s = screen();
    uint8_t dark[19 * 2 + 8], light[19 * 2 + 8];
    int x, y;
    if (drawn || card->cursor || !shown)
        return;
    under_r = (struct rect){ (int16_t)px, (int16_t)py, (int16_t)(px + 12),
                             (int16_t)(py + 19) };
    if (!cut(&under_r, &s))
        return;
    memset(dark, 0, sizeof dark);
    memset(light, 0, sizeof light);
    for (y = 0; y < 19; y++)
        for (x = 0; x < 12; x++)
            if (arrow[y][x] != ' ')
                (arrow[y][x] == 'X' ? dark : light)[y * 2 + (x >> 3)] |=
                    (uint8_t)(0x80 >> (x & 7));
    card->save(&under_r, under);
    card->mono(px, py, dark, 2, C_BLACK, DC_NONE, &under_r);
    card->mono(px, py, light, 2, C_LIGHT, DC_NONE, &under_r);
    drawn = 1;
}
static void pointer_load(void)
{
    uint8_t a[128], b[128];
    int x, y;
    if (!card->cursor)
        return;
    memset(a, 0xFF, sizeof a);
    memset(b, 0, sizeof b);
    for (y = 0; y < 19; y++)
        for (x = 0; x < 12; x++)
            if (arrow[y][x] != ' ') {
                a[y * 4 + (x >> 3)] &= (uint8_t)~(0x80 >> (x & 7));
                if (arrow[y][x] == '.')
                    b[y * 4 + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
            }
    card->cursor(a, b);
    card->curpos(px, py, 1);
}
static void pointer_to(int x, int y)
{
    px = x < 0 ? 0 : x >= W ? W - 1 : x;
    py = y < 0 ? 0 : y >= H ? H - 1 : y;
    if (card->cursor)
        card->curpos(px, py, 1);
    else if (drawn && (under_r.x0 != px || under_r.y0 != py))
        pointer_off();
}
static void clear_of(const struct rect *r)      /* gleich wird r bemalt */
{
    struct rect u = under_r;
    if (drawn && cut(&u, r))
        pointer_off();
}

/* --- Zeichnen ------------------------------------------------------------ */

static struct win *on;                  /* gezeichnet wird in on->vis ... */
static struct rect lim;                 /* ... und innerhalb von lim */

static void fill(int x, int y, int w, int h, uint32_t c)
{
    struct rect r = { (int16_t)x, (int16_t)y, (int16_t)(x + w), (int16_t)(y + h) };
    unsigned i;
    if (!shown || !cut(&r, &lim))
        return;
    for (i = 0; i < on->nvis; i++) {
        struct rect p = r;
        if (cut(&p, &on->vis[i])) {
            clear_of(&p);
            card->fill(&p, c);
        }
    }
}
static void mono(int x, int y, int w, int h, const uint8_t *bits,
                 unsigned stride, uint32_t fg, uint32_t bg)
{
    struct rect r = { (int16_t)x, (int16_t)y, (int16_t)(x + w), (int16_t)(y + h) };
    unsigned i;
    if (!shown || !cut(&r, &lim))
        return;
    for (i = 0; i < on->nvis; i++) {
        struct rect p = r;
        if (cut(&p, &on->vis[i])) {
            clear_of(&p);
            card->mono(x, y, bits, stride, fg, bg, &p);
        }
    }
}
static void text(int x, int y, const char *s, uint32_t fg, uint32_t bg)
{
    static uint8_t row[16 * 80 + 8];
    unsigned n, i, k;
    for (; *s; s += n, x += (int)(n * 8)) {
        for (n = 0; n < 80 && s[n]; n++) {
            const uint8_t *g = font + (uint8_t)s[n] * 16;
            for (i = 0, k = n; i < 16; i++, k += 80)
                row[k] = g[i];
        }
        mono(x, y, (int)n * 8, 16, row, 80, fg, bg);
    }
}
static void image(int x, int y, int w, int h, const uint32_t *p32)
{
    struct rect r = { (int16_t)x, (int16_t)y, (int16_t)(x + w), (int16_t)(y + h) };
    unsigned i;
    if (!shown || !cut(&r, &lim))
        return;
    for (i = 0; i < on->nvis; i++) {
        struct rect p = r;
        if (cut(&p, &on->vis[i])) {
            clear_of(&p);
            card->image(x, y, p32, (unsigned)w, &p);
        }
    }
}
static void into(struct win *w, const struct rect *l)
{
    see(w);
    on = w;
    lim = *l;
}

/* Rahmen und Titel */
static void frame(struct win *w)
{
    int x = w->f.x0, y = w->f.y0, b = w->f.x1 - x, h = w->f.y1 - y, r;
    int top = nwin && order[0] == w;
    uint32_t c = top ? C_ON : C_OFF;
    char t[NTITLE];
    unsigned i, room;

    fill(x, y, b, 1, C_BLACK);          /* aussen schwarz, dann erhaben */
    fill(x, y, 1, h, C_BLACK);
    fill(x, y + h - 1, b, 1, C_BLACK);
    fill(x + b - 1, y, 1, h, C_BLACK);
    fill(x + 1, y + 1, b - 2, 1, C_LIGHT);
    fill(x + 1, y + 1, 1, h - 2, C_LIGHT);
    fill(x + 1, y + h - 2, b - 2, 1, C_DARK);
    fill(x + b - 2, y + 1, 1, h - 2, C_DARK);
    fill(x + 2, y + 2, b - 4, 2, C_FACE);
    fill(x + 2, y + 2, 2, h - 4, C_FACE);
    fill(x + 2, y + h - 4, b - 4, 2, C_FACE);
    fill(x + b - 4, y + 2, 2, h - 4, C_FACE);

    r = x + b - EDGE;                   /* rechts die Knoepfe */
    fill(x + EDGE, y + EDGE, b - 2 * EDGE, BAR - 1, c);
    fill(x + EDGE, y + EDGE + BAR - 1, b - 2 * EDGE, 1, C_BLACK);
    for (i = 0; i < (w->flags & DW_SIZEABLE ? 2U : 1U); i++) {
        static const uint8_t cross[16] = { 0xC3, 0x66, 0x3C, 0x18, 0x18, 0x3C,
                                          0x66, 0xC3 };
        static const uint8_t box[16] = { 0xFF, 0xFF, 0x81, 0x81, 0x81, 0x81,
                                        0x81, 0xFF };
        r -= BAR - 1;
        fill(r, y + EDGE, BAR - 1, BAR - 1, C_BLACK);
        fill(r + 1, y + EDGE, BAR - 2, BAR - 1, C_DARK);
        fill(r + 1, y + EDGE, BAR - 3, BAR - 2, C_LIGHT);
        fill(r + 2, y + EDGE + 1, BAR - 4, BAR - 3, C_FACE);
        mono(r + 6, y + EDGE + 5, 8, 8, i ? box : cross, 1, C_BLACK, DC_NONE);
    }
    room = r - x - EDGE - 12 > 0 ? (unsigned)(r - x - EDGE - 12) / 8 : 0;
    for (i = 0; i < room && w->title[i]; i++)
        t[i] = w->title[i];
    t[i] = 0;
    text(x + EDGE + 6, y + EDGE + 1, t, top ? C_LIGHT : C_FACE, DC_NONE);
}

/* --- Ereignisse an die Programme ------------------------------------------ */

static int tell(struct win *w, uint8_t type, int x, int y, unsigned b,
                unsigned h, uint8_t mods, uint8_t buttons)
{
    struct de e = { type, w->id, mods, buttons, (int16_t)x, (int16_t)y,
                    (uint16_t)b, (uint16_t)h };
    /* wartet nie: ein Programm, das nicht liest, haelt niemanden auf */
    if (nk5(NK_WRITE, NK_U(w->c->wr), NK_U(&e), sizeof e, NK_TRY, NK_TRY) ==
        NK_E_FULL) {
        w->c->slow = 1;
        return 0;
    }
    return 1;
}

/* gesammelte Meldungen: neue Groesse, dann was neu zu zeichnen ist */
static void report(void)
{
    unsigned i;
    for (i = 0; i < NCLI; i++)
        cli[i].slow = 0;
    for (i = 0; i < nwin; i++) {
        struct win *w = order[i];
        struct rect c = content(w);
        if (w->resize && !w->sizing &&
            tell(w, DE_SIZE, 0, 0, (unsigned)(c.x1 - c.x0),
                 (unsigned)(c.y1 - c.y0), 0, 0)) {
            w->resize = 0;
            w->sizing = 1;
        }
        if (w->need.x0 < w->need.x1 &&
            tell(w, DE_EXPOSE, w->need.x0, w->need.y0,
                 (unsigned)(w->need.x1 - w->need.x0),
                 (unsigned)(w->need.y1 - w->need.y0), 0, 0))
            w->need.x1 = w->need.x0;
    }
}

static void need(struct win *w, const struct rect *r)   /* r am Bildschirm */
{
    struct rect c = content(w), n = *r;
    if (!cut(&n, &c))
        return;
    n.x0 = (int16_t)(n.x0 - c.x0);
    n.x1 = (int16_t)(n.x1 - c.x0);
    n.y0 = (int16_t)(n.y0 - c.y0);
    n.y1 = (int16_t)(n.y1 - c.y0);
    if (w->need.x0 >= w->need.x1)
        w->need = n;
    else {
        if (n.x0 < w->need.x0) w->need.x0 = n.x0;
        if (n.y0 < w->need.y0) w->need.y0 = n.y0;
        if (n.x1 > w->need.x1) w->need.x1 = n.x1;
        if (n.y1 > w->need.y1) w->need.y1 = n.y1;
    }
}

/* r am Bildschirm stimmt nicht mehr: Rahmen und Grund zeichnet der Dienst */
static void damage(const struct rect *r)
{
    unsigned i, k;
    for (i = 0; i < nwin; i++) {
        struct win *w = order[i];
        struct rect a = w->f, c = content(w);
        see(w);
        if (!cut(&a, r))
            continue;
        into(w, &a);
        frame(w);
        fill(c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0, w->ground);
        for (k = 0; k < w->nvis; k++) {
            struct rect v = w->vis[k];
            if (cut(&v, r))
                need(w, &v);
        }
    }
    into(&desk, r);
    fill(r->x0, r->y0, r->x1 - r->x0, r->y1 - r->y0, C_DESK);
}
static void repaint(void)
{
    struct rect s = screen();
    damage(&s);
}
static void damage_less(const struct rect *a, const struct rect *b)
{
    struct rect o[4];
    unsigned n = without(a, b, o);
    while (n--)
        damage(&o[n]);
}

/* --- Fenster --------------------------------------------------------------- */

static void retitle(struct win *w)
{
    struct rect r = { w->f.x0, w->f.y0, w->f.x1, (int16_t)(w->f.y0 + EDGE + BAR) };
    into(w, &r);
    frame(w);
}

static void raise(struct win *w)
{
    static struct rect left[NVIS];
    struct win *was = nwin ? order[0] : 0;
    struct rect s = screen();
    unsigned i, n = 1;
    if (was == w)
        return;
    see(w);
    left[0] = w->f;                     /* was jetzt noch verdeckt ist */
    if (!cut(&left[0], &s))
        n = 0;
    for (i = 0; i < w->nvis && n; i++)
        n = carve(left, n, &w->vis[i]);
    for (i = 0; order[i] != w; i++)
        ;
    for (; i; i--)
        order[i] = order[i - 1];
    order[0] = w;
    forget();
    retitle(was);
    retitle(w);
    while (n--)
        damage(&left[n]);
    tell(was, DE_FOCUS, 0, 0, 0, 0, 0, 0);
    tell(w, DE_FOCUS, 0, 0, 1, 0, 0, 0);
}

/* ganz oben liegt es; verschieben, so weit es geht, auf der Karte */
static void move(struct win *w, int x, int y)
{
    struct rect old = w->f, s = screen(), from = old, to;
    int dx = x - old.x0, dy = y - old.y0;
    if (!dx && !dy)
        return;
    w->f = (struct rect){ (int16_t)x, (int16_t)y, (int16_t)(old.x1 + dx),
                          (int16_t)(old.y1 + dy) };
    forget();
    if (!shown)
        return;
    to = (struct rect){ 0, 0, 0, 0 };
    if (card->copy && cut(&from, &s)) {
        to = (struct rect){ (int16_t)(from.x0 + dx), (int16_t)(from.y0 + dy),
                            (int16_t)(from.x1 + dx), (int16_t)(from.y1 + dy) };
        if (cut(&to, &s)) {
            struct rect both = to;
            clear_of(&from);
            clear_of(&both);
            card->copy(to.x0 - dx, to.y0 - dy, &to);
        } else
            to = (struct rect){ 0, 0, 0, 0 };
    }
    damage_less(&w->f, &to);
    damage_less(&old, &w->f);
}

static void size(struct win *w, const struct rect *f)
{
    struct rect old = w->f;
    if (old.x0 == f->x0 && old.y0 == f->y0 && old.x1 == f->x1 && old.y1 == f->y1)
        return;
    w->f = *f;
    w->resize = 1;
    forget();
    damage(&w->f);
    damage_less(&old, &w->f);
}

static void zoom(struct win *w)
{
    struct rect s = screen();
    if (!(w->flags & DW_SIZEABLE))
        return;
    w->big ^= 1;
    if (w->big)
        w->old = w->f;
    size(w, w->big ? &s : &w->old);
}

static struct win *drag;                /* Fenster, das die Maus haelt */
static void shut(struct win *w)
{
    struct rect f = w->f;
    unsigned i;
    for (i = 0; order[i] != w; i++)
        ;
    for (nwin--; i < nwin; i++)
        order[i] = order[i + 1];
    w->c = 0;
    if (drag == w)
        drag = 0;
    forget();
    damage(&f);
    if (nwin) {                         /* das naechste bekommt die Tasten */
        retitle(order[0]);
        tell(order[0], DE_FOCUS, 0, 0, 1, 0, 0, 0);
    }
}

static void set_title(struct win *w, const char *s)
{
    unsigned i;
    for (i = 0; i < NTITLE - 1 && s[i]; i++)
        w->title[i] = s[i];
    w->title[i] = 0;
}

/* freier Platz rechts neben oder unter einem Fenster */
static int place(int b, int h, int *x, int *y)
{
    unsigned i, k;
    for (i = 0; i < 2 * nwin; i++) {
        struct rect o = order[i / 2]->f, r;
        r.x0 = (int16_t)(i & 1 ? o.x0 : o.x1 + 12);
        r.y0 = (int16_t)(i & 1 ? o.y1 + 12 : o.y0);
        r.x1 = (int16_t)(r.x0 + b);
        r.y1 = (int16_t)(r.y0 + h);
        if (r.x0 < 0 || r.y0 < 0 || r.x1 > W || r.y1 > H)
            continue;
        for (k = 0; k < nwin; k++) {
            struct rect t = r;
            if (cut(&t, &order[k]->f))
                break;
        }
        if (k == nwin) {
            *x = r.x0;
            *y = r.y0;
            return 1;
        }
    }
    return 0;
}

static int open_win(struct client *c, uint8_t id, const struct dm_open *o,
                    const char *title)
{
    static unsigned step;
    struct win *w, *was = nwin ? order[0] : 0;
    int b = o->w + 2 * EDGE, h = o->h + 2 * EDGE + BAR, x, y;
    unsigned i;

    if (nwin == NWIN || !o->w || !o->h || o->w > 4096 || o->h > 4096)
        return 0;
    for (w = wins; w->c; w++)
        ;
    if (!place(b, h, &x, &y)) {         /* kein Platz: versetzt darueber */
        x = 24 + (int)(step % 8) * 24;
        y = 24 + (int)(step++ % 8) * 24;
    }
    if (x + b > W)
        x = W > b ? W - b : 0;
    if (y + h > H)
        y = H > h ? H - h : 0;
    memset(w, 0, offsetof(struct win, vis));
    w->c = c;
    w->id = id;
    w->flags = (uint8_t)o->flags;
    w->ground = o->ground & 0xFFFFFF;
    w->f = (struct rect){ (int16_t)x, (int16_t)y, (int16_t)(x + b),
                          (int16_t)(y + h) };
    set_title(w, title);
    for (i = nwin++; i; i--)
        order[i] = order[i - 1];
    order[0] = w;
    forget();
    if (was) {
        retitle(was);
        tell(was, DE_FOCUS, 0, 0, 0, 0, 0, 0);
    }
    tell(w, DE_FOCUS, 0, 0, 1, 0, 0, 0);
    damage(&w->f);
    return 1;
}

/* --- Auftraege ------------------------------------------------------------- */

static struct win *of(struct client *c, uint8_t id)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->c == c && order[i]->id == id)
            return order[i];
    return 0;
}

static void copy_win(struct win *w, const struct dm_copy *o)
{
    struct rect c = content(w), t, s;
    unsigned i;
    int dx = o->dx - o->sx, dy = o->dy - o->sy;
    into(w, &c);
    if (!shown || !o->w || !o->h || !w->nvis)
        return;
    t = (struct rect){ (int16_t)(c.x0 + o->dx), (int16_t)(c.y0 + o->dy),
                       (int16_t)(c.x0 + o->dx + o->w),
                       (int16_t)(c.y0 + o->dy + o->h) };
    if (!cut(&t, &c))
        return;
    /* nur ein sichtbares Stueck: verschieben. Sonst muesste man auf die
     * Reihenfolge achten, dann lieber neu zeichnen */
    s = (struct rect){ (int16_t)(t.x0 - dx), (int16_t)(t.y0 - dy),
                       (int16_t)(t.x1 - dx), (int16_t)(t.y1 - dy) };
    if (card->copy && w->nvis == 1 && cut(&s, &c) && cut(&s, &w->vis[0])) {
        struct rect to = { (int16_t)(s.x0 + dx), (int16_t)(s.y0 + dy),
                           (int16_t)(s.x1 + dx), (int16_t)(s.y1 + dy) };
        struct rect o4[4];
        if (cut(&to, &w->vis[0])) {
            clear_of(&s);
            clear_of(&to);
            card->copy(to.x0 - dx, to.y0 - dy, &to);
            i = without(&t, &to, o4);
            while (i--)
                need(w, &o4[i]);
            return;
        }
    }
    for (i = 0; i < w->nvis; i++) {
        struct rect v = w->vis[i];
        if (cut(&v, &t))
            need(w, &v);
    }
}

/* 0 = Satz falsch */
static int order_one(struct client *c, const struct dm *m)
{
    const void *b = m + 1;
    unsigned n = m->len - sizeof *m;
    struct win *w = of(c, m->win);
    struct rect r;

    if (m->op == DM_OPEN) {
        const struct dm_open *o = b;
        if (w || n <= sizeof *o || ((const char *)b)[n - 1])
            return 0;
        return open_win(c, m->win, o, (const char *)(o + 1));
    }
    if (!w)
        return 1;                       /* gibt es nicht mehr */
    r = content(w);
    switch (m->op) {
    case DM_CLOSE:
        shut(w);
        return 1;
    case DM_TITLE:
        if (!n || ((const char *)b)[n - 1])
            return 0;
        set_title(w, b);
        retitle(w);
        return 1;
    case DM_SIZED:
        w->sizing = 0;
        return 1;
    case DM_FILL: {
        const struct dm_fill *o = b;
        if (n < sizeof *o)
            return 0;
        into(w, &r);
        fill(r.x0 + o->x, r.y0 + o->y, o->w > 8192 ? 8192 : o->w,
             o->h > 8192 ? 8192 : o->h, o->color);
        return 1;
    }
    case DM_TEXT: {
        const struct dm_text *o = b;
        if (n <= sizeof *o || ((const char *)b)[n - 1])
            return 0;
        into(w, &r);
        text(r.x0 + o->x, r.y0 + o->y, (const char *)(o + 1), o->fg, o->bg);
        return 1;
    }
    case DM_MONO: {
        const struct dm_mono *o = b;
        if (n < sizeof *o || n - sizeof *o < (uint32_t)o->h * ((o->w + 7U) / 8))
            return 0;
        into(w, &r);
        mono(r.x0 + o->x, r.y0 + o->y, o->w, o->h, (const uint8_t *)(o + 1),
             (o->w + 7U) / 8, o->fg, o->bg);
        return 1;
    }
    case DM_IMAGE: {
        const struct dm_image *o = b;
        if (n < sizeof *o || (n - sizeof *o) / 4 < (uint32_t)o->h * o->w)
            return 0;
        into(w, &r);
        image(r.x0 + o->x, r.y0 + o->y, o->w, o->h, (const uint32_t *)(o + 1));
        return 1;
    }
    case DM_COPY:
        if (n < sizeof(struct dm_copy))
            return 0;
        copy_win(w, b);
        return 1;
    }
    return 0;
}

static void leave(struct client *c)
{
    unsigned i;
    for (i = 0; i < nwin; )
        if (order[i]->c == c)
            shut(order[i]);
        else
            i++;
    nk1(NK_CLOSE, c->rd);
    nk1(NK_CLOSE, c->wr);
    c->wr = -1;
}

static void serve(struct client *c)
{
    int32_t n = nk5(NK_READ, NK_U(c->rd), NK_U(c->buf + c->have), 4096,
                    NK_POS, NK_POS);
    uint32_t o = 0;
    if (n <= 0) {
        leave(c);
        return;
    }
    c->have += (uint32_t)n;
    while (c->have - o >= sizeof(struct dm)) {
        const struct dm *m = (const struct dm *)(c->buf + o);
        if (m->len < sizeof *m || m->len > DM_MAX || m->len & 3) {
            leave(c);
            return;
        }
        if (m->len > c->have - o)
            break;
        if (!order_one(c, m)) {
            leave(c);
            return;
        }
        o += m->len;
    }
    c->have -= o;
    memmove(c->buf, c->buf + o, c->have);
}

static void welcome(void)
{
    int32_t h[2], m;
    struct client *c;
    struct de e = { .type = DE_SCREEN, .w = (uint16_t)W, .h = (uint16_t)H };
    if (nk2(NK_ACCEPT, port, h))
        return;
    for (c = cli; c < cli + NCLI && c->wr >= 0; c++)
        ;
    if (c < cli + NCLI && !c->buf) {
        m = nk3(NK_MEM_ALLOC, 0, BUFSIZE, NKP_R | NKP_W);
        c->buf = bad(m) ? 0 : (uint8_t *)m;
    }
    if (c == cli + NCLI || !c->buf) {
        nk1(NK_CLOSE, h[0]);
        nk1(NK_CLOSE, h[1]);
        return;
    }
    c->rd = h[0];
    c->wr = h[1];
    c->have = 0;
    had = 1;
    nk5(NK_WRITE, NK_U(c->wr), NK_U(&e), sizeof e, NK_TRY, NK_TRY);
}

/* --- Eingaben --------------------------------------------------------------- */

enum { H_NONE, H_INSIDE, H_MOVE, H_SIZE, H_CLOSE, H_ZOOM };
static uint8_t held, buttons, tabs;
static uint8_t edges;                   /* H_SIZE: 1 links 2 oben 4 rechts 8 unten */
static int gx, gy;                      /* wo die Maus es haelt */
static uint64_t click;                  /* letzter Druck auf den Titel */

static int part(struct win *w, int x, int y)
{
    struct rect c = content(w);
    int r = w->f.x1 - EDGE;
    if (inside(&c, x, y))
        return H_INSIDE;
    if (y >= w->f.y0 + EDGE && y < c.y0 && x >= c.x0 && x < r) {
        if (x >= r - (BAR - 1))
            return H_CLOSE;
        if (w->flags & DW_SIZEABLE && x >= r - 2 * (BAR - 1))
            return H_ZOOM;
        return H_MOVE;
    }
    if (!(w->flags & DW_SIZEABLE) || w->big)
        return H_NONE;
    edges = (uint8_t)((x < w->f.x0 + 12) | (y < w->f.y0 + 12) << 1 |
                      (x >= w->f.x1 - 12) << 2 | (y >= w->f.y1 - 12) << 3);
    if (x >= c.x0 && x < c.x1)          /* an der langen Seite nur die eine, */
        edges &= (uint8_t)~(y < c.y0 || y >= c.y1 ? 0 : 5);     /* Ecken beide */
    return H_SIZE;
}

static void press(int down, uint8_t mods, uint8_t which)
{
    unsigned i;
    struct win *w = 0;
    if (!down) {
        if (drag && held == H_CLOSE && part(drag, px, py) == H_CLOSE)
            tell(drag, DE_CLOSE, 0, 0, 0, 0, 0, 0);
        else if (drag && held == H_ZOOM && part(drag, px, py) == H_ZOOM)
            zoom(drag);
        return;
    }
    for (i = 0; i < nwin && !w; i++)
        if (inside(&order[i]->f, px, py))
            w = order[i];
    if (!w)
        return;
    raise(w);
    drag = w;
    held = which & 1 ? (uint8_t)part(w, px, py)
                     : part(w, px, py) == H_INSIDE ? H_INSIDE : H_NONE;
    if (held == H_MOVE) {
        uint64_t t = now_us();
        gx = px - w->f.x0;
        gy = py - w->f.y0;
        if (t - click < 400000) {
            zoom(w);
            held = H_NONE;
            t = 0;
        }
        click = t;
        if (w->big)
            held = H_NONE;
    } else if (held == H_SIZE) {
        gx = px - (edges & 1 ? w->f.x0 : w->f.x1);
        gy = py - (edges & 2 ? w->f.y0 : w->f.y1);
    }
    (void)mods;
}

static void pull(void)                  /* Rand folgt der Maus */
{
    struct rect f = drag->f;
    int least_w = 2 * EDGE + 96, least_h = 2 * EDGE + BAR + 32;
    int x = px - gx, y = py - gy;
    if (drag->sizing)                   /* erst fertig zeichnen lassen */
        return;
    if (edges & 1)
        f.x0 = (int16_t)(x < f.x1 - least_w ? x : f.x1 - least_w);
    if (edges & 4)
        f.x1 = (int16_t)(x > f.x0 + least_w ? x : f.x0 + least_w);
    if (edges & 2)
        f.y0 = (int16_t)(y < f.y1 - least_h ? y : f.y1 - least_h);
    if (edges & 8)
        f.y1 = (int16_t)(y > f.y0 + least_h ? y : f.y0 + least_h);
    size(drag, &f);
}

static void mouse(const struct nk_input *e)
{
    uint8_t now = e->m.buttons, diff = now ^ buttons;
    struct win *w = 0;
    unsigned i;

    if (e->type == NKIN_AT)
        pointer_to((e->m.x * W) >> 15, (e->m.y * H) >> 15);
    else
        pointer_to(px + e->m.x, py + e->m.y);
    if (!buttons && now)
        press(1, e->mods, now);
    if (drag && held == H_MOVE)
        move(drag, px - gx, py - gy < 0 ? 0 : py - gy);
    else if (drag && held == H_SIZE)
        pull();
    /* wer sie haelt, bekommt alles, sonst das Fenster unter ihr */
    if (drag && held == H_INSIDE)
        w = drag;
    else if (!drag)
        for (i = 0; i < nwin && !w; i++)
            if (inside(&order[i]->f, px, py))
                w = order[i];
    if (w && (held == H_INSIDE || part(w, px, py) == H_INSIDE)) {
        struct rect c = content(w);
        tell(w, DE_MOUSE, px - c.x0, py - c.y0, (uint16_t)e->m.wheel, 0,
             e->mods, now);
    }
    buttons = now;
    if (diff && !now) {
        press(0, e->mods, 0);
        drag = 0;
        held = H_NONE;
    }
}

static void key(const struct nk_input *e)
{
    uint8_t code = e->k.code & 0x7F;
    if (!(e->mods & NKM_ALT))
        tabs = 0;
    if (e->mods & NKM_ALT && code == 0x0F) {    /* Alt+Tab: je weiter, desto */
        if (!e->k.up && nwin > 1) {             /* laenger nicht benutzt */
            tabs = (uint8_t)(tabs + 1U < nwin ? tabs + 1 : 1);
            raise(order[tabs]);
        }
        return;
    }
    if (!nwin)
        return;
    if (e->mods & NKM_ALT && code == 0x3E) {
        if (!e->k.up)
            tell(order[0], DE_CLOSE, 0, 0, 0, 0, 0, 0);
        return;
    }
    tell(order[0], DE_KEY, 0, 0, e->k.key, e->k.code | (e->k.up ? 0x100U : 0),
         e->mods, buttons);
}

static void input(void)
{
    struct nk_input e[32];
    int32_t n, i;
    while ((n = nk5(NK_READ, NK_U(dsp), NK_U(e), sizeof e, NK_POS, NK_POS)) > 0)
        for (i = 0; i < n / (int32_t)sizeof *e; i++)
            switch (e[i].type) {
            case NKIN_SHOW:
                if (shown)
                    break;
                shown = 1;
                buttons = 0;
                drag = 0;
                drawn = 0;
                pointer_load();
                repaint();
                break;
            case NKIN_HIDE:
                pointer_off();
                if (card->cursor)
                    card->curpos(0, 0, 0);
                card->idle();
                shown = 0;
                nk2(NK_DISPLAY, dsp, NKDI_HIDDEN);
                break;
            case NKIN_KEY:
                key(&e[i]);
                break;
            default:
                mouse(&e[i]);
            }
}

/* --- Start und Ende --------------------------------------------------------- */

static const char *env;
static uint32_t env_len;

/* Programm wie in der Befehlszeile: ohne Pfad aus C:\DOS */
static void launch(const char *s, unsigned all)
{
    struct nk_start p;
    char b[128];
    unsigned i = 0, k, dots = 0, path = 0, n;

    for (n = 0; n < all && s[n] != ' '; n++)
        ;
    for (k = 0; k < n; k++) {
        path |= s[k] == '\\' || s[k] == ':';
        dots |= s[k] == '.';
    }
    if (!path)
        for (; i < 7; i++)
            b[i] = "C:/DOS/"[i];
    for (k = 0; k < n && i < sizeof b - 6; k++)
        b[i++] = s[k];
    if (!dots)
        for (k = 0; k < 4; k++)
            b[i++] = ".EXE"[k];
    b[i] = 0;
    memset(&p, 0, sizeof p);
    p.name = b;
    p.name_len = i;
    p.args = s + n;
    p.args_len = all - n;
    p.std[0] = p.std[1] = p.std[2] = 1;
    p.filter = NK_ALLCALLS;
    p.env = env;
    p.env_len = env_len;
    kid[nkid] = nk1(NK_PROC_START, &p);
    if (kid[nkid] >= 0)
        nkid++;
    else {
        say(b);
        say(": startet nicht\n");
    }
}

static unsigned number(const char **s)
{
    unsigned v = 0;
    while (**s >= '0' && **s <= '9')
        v = v * 10 + (unsigned)(*(*s)++ - '0');
    if (**s == 'x' || **s == 'X')
        ++*s;
    return v;
}

static void hex4(char *b, unsigned v)
{
    unsigned i;
    for (i = 0; i < 4; i++)
        b[i] = "0123456789ABCDEF"[v >> (12 - 4 * i) & 15];
}

static void fail(const char *s)
{
    say(s);
    nk_exit(1);
}

static int begin(int w, int h, int bits)
{
    static const struct card *const all[] = { &card_linear, &card_mga, &card_bochs };
    unsigned i;
    int r;
    for (i = 0; i < sizeof all / sizeof *all; i++) {
        r = all[i]->begin(w, h, bits);
        if (r > 0) {
            card = all[i];
            return 1;
        }
        if (r < 0)
            return -1;
    }
    return 0;
}

static void run(void)
{
    int32_t h[2 + NKID + NCLI];
    struct client *who[2 + NKID + NCLI];
    unsigned i, n, turn = 0, late;
    int32_t r;

    for (;;) {
        report();
        pointer_on();
        n = late = 0;
        h[n++] = dsp;
        h[n++] = port;
        for (i = 0; i < nkid; i++)
            h[n++] = kid[i];
        for (i = 0; i < NCLI; i++) {    /* reihum, keiner draengt sich vor */
            struct client *c = &cli[(turn + i) % NCLI];
            if (c->wr < 0)
                continue;
            late |= c->slow;
            who[n] = c;
            h[n++] = c->rd;
        }
        if (n == 2 && (had || !nkid))
            return;
        r = nk4(NK_WAIT, h, n, NKW_ANY, late ? 50 : NK_FOREVER);
        if (r < 0 && r != NK_E_TIMEOUT)
            return;
        input();
        if (r == 1)
            welcome();
        else if (r > 1 && r < 2 + (int32_t)nkid) {
            nk1(NK_CLOSE, kid[r - 2]);
            kid[r - 2] = kid[--nkid];
        } else if (r > 1) {
            serve(who[r]);
            turn = (unsigned)(who[r] - cli) + 1;
        }
    }
}

void _start(const char *a, const char *e, uint32_t e_len)
{
    struct nk_input in;
    int w = 1024, h = 768, bits = 0, r;
    unsigned n;

    env = e;
    env_len = e_len;
    for (n = 0; n < NCLI; n++)
        cli[n].wr = -1;
    while (*a == ' ')
        a++;
    if (*a >= '0' && *a <= '9') {
        w = (int)number(&a);
        h = (int)number(&a);
        bits = (int)number(&a);
    }
    port = nk2(NK_PORT, DSP_PORT, sizeof DSP_PORT - 1);
    dsp = port < 0 ? port : nk2(NK_CREATE, NKO_DISPLAY, 0);
    if (port == NK_E_EXISTS || dsp == NK_E_BUSY)
        fail("Der Anzeigedienst l\xE4uft schon.\n");
    if (dsp < 0)
        fail("Keine Grafikkarte gefunden.\n");
    do                                  /* erst wenn die Sitzung vorn ist */
        if (nk_wait1(dsp, NK_FOREVER) < 0)
            nk_exit(1);
    while (nk5(NK_READ, NK_U(dsp), NK_U(&in), sizeof in, NK_POS, NK_POS) <= 0 ||
           in.type != NKIN_SHOW);
    nk3(NK_DISPLAY, dsp, NKDI_INFO, &d);
    r = begin(w, h, bits);
    if (!r) {
        char t[] = "F\x81r diese Grafikkarte gibt es noch keinen Treiber (PCI 0000:0000).\n";
        hex4(t + sizeof t - 13, d.vendor);
        hex4(t + sizeof t - 8, d.device);
        nk1(NK_CLOSE, dsp);
        fail(t);
    }
    if (r < 0) {
        if (!(d.flags & NKDF_GRAPHICS))
            nk2(NK_DISPLAY, dsp, NKDI_TEXT);
        nk1(NK_CLOSE, dsp);
        fail("Die Grafikkarte nimmt diese Aufl\x94sung nicht an.\n");
    }
    if (!(d.flags & NKDF_FIRMWARE))
        nk3(NK_DISPLAY, dsp, NKDI_MODE, &d);
    desk.f = screen();
    pointer_to(W / 2, H / 2);
    shown = 1;
    pointer_load();
    repaint();
    if (!*a)
        a = "TERM";
    while (*a && nkid < NKID) {
        while (*a == ' ')
            a++;
        r = *a == '"' ? *a++ : ' ';
        for (n = 0; a[n] && a[n] != r; n++)
            ;
        if (n)
            launch(a, n);
        a += n + (r != ' ' && a[n]);
    }
    run();
    pointer_off();
    card->end();
    nk2(NK_DISPLAY, dsp, NKDI_TEXT);
    nk1(NK_CLOSE, dsp);
    nk_exit(0);
}
