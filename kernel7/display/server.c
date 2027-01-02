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
#include "look.h"

#define NWIN    32
#define NCLI    24
#define NKID    8
#define NVIS    128                     /* sichtbare Stuecke je Fenster */
#define EDGE    4                       /* Rahmen */
#define BAR     20                      /* Titel */
#define NTITLE  48
#define BUFSIZE (4096 + DM_MAX + 8)

struct client {
    int32_t rd, wr;                     /* wr < 0: frei */
    uint32_t have;
    uint8_t *buf;                       /* BUFSIZE, bleibt fuer den naechsten */
    uint8_t slow;                       /* Pipe war voll: es fehlt noch etwas */
    uint8_t small;                      /* erstes Fenster als Symbol (DS_NEXT) */
    uint8_t due;                        /* DE_COLOR und DE_CLICKS stehen aus */
    uint8_t asked;                      /* DE_PING: 1 geschickt, 2 passte nicht */
    uint8_t busy;                       /* DE_SYNC ist unbeantwortet */
    uint8_t mute;                       /* nur fuer DM_VIDEO: bekommt keine Meldungen */
    uint32_t proc;                      /* Nummer des Programms */
    uint64_t since;                     /* seit wann gefragt */
};
struct win {
    struct client *c;                   /* 0 = frei */
    struct rect f;                      /* mit Rahmen */
    struct rect old;                    /* vor dem Vergroessern */
    struct rect was;                    /* f, solange es ein Symbol ist */
    struct rect clip;                   /* DM_CLIP im Inhalt, leer = alles */
    struct win *owner;                  /* DW_POPUP, DW_MODAL */
    struct rect need;                   /* noch zu meldendes DE_EXPOSE */
    uint32_t ground, key;               /* key: struct dm_task */
    uint8_t id, flags, big;
    uint8_t sizing;                     /* DE_SIZE ist unbeantwortet */
    uint8_t resize;                     /* DE_SIZE ist noch zu schicken */
    uint8_t moved;                      /* DE_PLACE ist noch zu schicken */
    uint8_t mini;                       /* liegt als Symbol auf dem Grund */
    uint8_t bare;                       /* DM_BARE, 2 = war dabei vergroessert */
    uint8_t has_icon;
    uint8_t relook;                     /* DE_LOOK ist noch zu schicken */
    char title[NTITLE];
    struct symbol icon;
    uint8_t known;                      /* vis stimmt */
    uint16_t nvis;
    struct rect vis[NVIS];
};

extern const uint8_t font[256 * 16];    /* efi/font.c */
extern const uint8_t ui_width[2][256];  /* uifont.c */
extern const uint16_t ui_glyph[2 * 256 * DF_UI_H];
struct nk_display d;
int W, H;
int32_t dsp = -1;
static const struct card *card;
static uint8_t shown;                   /* der Bildschirm gehoert uns */

static struct client cli[NCLI];
static struct win wins[NWIN], desk;     /* desk: alles, was uebrig bleibt */
static struct win *focus;               /* bekommt die Tasten */
static const struct look looks[NLOOK] = LOOK_TABLE;
static struct look mine;                /* looks[style] mit den Farben aus set */
static const struct look *const look = &mine;
static uint8_t style;
static struct dm_set set;
static struct client self = { .wr = -1, .rd = -1 };     /* fuer das Systemmenue */
static void sys_draw(struct win *w);
static struct client *ending;           /* hat DM_END geschickt */
static uint8_t small_next;              /* DS_NEXT */
static int quiet(void);
static struct win *order[NWIN];         /* 0 = oben */
static unsigned nwin;
static uint32_t last_key;
static struct { struct win *w; struct dm_key k; } hot[NHOT];     /* DM_KEYS */
static unsigned nhot;
static struct win *shell;               /* schickte zuerst DM_KEYS: der Programm-Manager */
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
#define BARE (DW_POPUP | DW_SCREEN)      /* ohne Rahmen */
static int edge_in(const struct look *l, uint32_t flags)        /* Dicke des Rahmens */
{
    return l->nt && !(flags & (DW_SIZEABLE | DW_MODAL)) ? 1 : EDGE;
}
static int edge(uint32_t flags) { return edge_in(look, flags); }
static struct rect content(const struct win *w)
{
    int e = edge(w->flags);
    if (w->mini)
        return (struct rect){ 0, 0, 0, 0 };
    if (w->flags & BARE || w->bare)
        return w->f;
    return (struct rect){ (int16_t)(w->f.x0 + e), (int16_t)(w->f.y0 + e + BAR),
                          (int16_t)(w->f.x1 - e), (int16_t)(w->f.y1 - e) };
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
    if (drawn || card->cursor || !shown || quiet())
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
    card->mono(px, py, dark, 2, 0, DC_NONE, &under_r);
    card->mono(px, py, light, 2, 0xFFFFFF, DC_NONE, &under_r);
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
    card->curpos(px, py, !quiet());
}
static void pointer_to(int x, int y)
{
    px = x < 0 ? 0 : x >= W ? W - 1 : x;
    py = y < 0 ? 0 : y >= H ? H - 1 : y;
    if (card->cursor)
        card->curpos(px, py, !quiet());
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
/* Schrift der Oberflaeche; stride und Hoehe des Streifens sind fest */
#define STRIP 80
static int ui_len(const char *s, unsigned bold)
{
    int n = 0;
    while (*s)
        n += ui_width[bold][(uint8_t)*s++];
    return n;
}
static void ui_text(int x, int y, const char *s, uint32_t fg, uint32_t bg,
                    unsigned bold)
{
    static uint8_t row[STRIP * DF_UI_H + 8];
    while (*s) {
        unsigned at = 0, i;
        memset(row, 0, sizeof row);
        for (; *s && at < STRIP * 8 - 24; s++) {
            const uint16_t *g = ui_glyph + (bold * 256 + (uint8_t)*s) * DF_UI_H;
            uint8_t *p = row + (at >> 3);
            for (i = 0; i < DF_UI_H; i++, p += STRIP) {
                uint32_t v = (uint32_t)g[i] << 8 >> (at & 7);
                p[0] |= (uint8_t)(v >> 16);
                p[1] |= (uint8_t)(v >> 8);
                p[2] |= (uint8_t)v;
            }
            at += ui_width[bold][(uint8_t)*s];
        }
        mono(x, y, (int)at, DF_UI_H, row, STRIP, fg, bg);
        x += (int)at;
    }
}

/* je Farbe eine Schablone: das kann jede Karte selbst */
static void icon(int x, int y, const struct symbol *s)
{
    static const uint32_t color[16] = {
        0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080,
        0xC0C0C0, 0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF,
        0x00FFFF, 0xFFFFFF
    };
    static uint8_t plane[16][32 * 4 + 8];
    unsigned i, used = 0;
    memset(plane, 0, sizeof plane);
    for (i = 0; i < 1024; i++) {
        unsigned c = s->px[i >> 1] >> (i & 1 ? 0 : 4) & 15;
        if (s->mask[i >> 3] << (i & 7) & 0x80)
            continue;
        used |= 1U << c;
        plane[c][i >> 3] |= (uint8_t)(0x80 >> (i & 7));
    }
    for (i = 0; i < 16; i++)
        if (used >> i & 1)
            mono(x, y, 32, 32, plane[i], 4, color[i], DC_NONE);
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
/* --- Filme ------------------------------------------------------------------
 * Speicher der Programme, den DM_VIDEO nennt, bleibt eingeblendet, bis sie ihn
 * hergeben oder gehen. Fehlt ein Platz, weicht der aelteste. */
#define NVIEW   24
static void into(struct win *w, const struct rect *l);
static struct view { uint32_t proc, addr, len, at; } view[NVIEW];
static void view_drop(uint32_t proc)
{
    unsigned i;
    for (i = 0; i < NVIEW; i++)
        if (view[i].at && view[i].proc == proc) {
            nk2(NK_MEM_FREE, view[i].at, 0);
            view[i].at = 0;
        }
}
static struct dm_shown *tail_of(const struct view *v)
{
    return (struct dm_shown *)(v->at + v->len) - 1;
}
static struct view *view_of(uint32_t proc, const struct dm_video *o)
{
    static uint8_t last;
    struct view *v, *f = 0;
    int32_t r;
    for (v = view; v < view + NVIEW; v++) {
        if (v->at && v->proc == proc && v->addr == o->addr) {
            if (v->len == o->len && tail_of(v)->key == o->key)
                return v;
            nk2(NK_MEM_FREE, v->at, 0);         /* dort liegt jetzt anderes */
            v->at = 0;
        }
        if (!v->at)
            f = v;
    }
    if (!f) {
        f = &view[last++ % NVIEW];
        nk2(NK_MEM_FREE, f->at, 0);
        f->at = 0;
    }
    r = nk5(NK_MEM_ALLOC, 0, NK_U(o->len), NKP_R | NKP_W | NKP_SHARE, NK_U(proc), NK_U(o->addr));
    if (bad(r))
        return 0;
    *f = (struct view){ proc, o->addr, o->len, (uint32_t)r };
    return tail_of(f)->key == o->key ? f : 0;
}
/* Bild px auf r, sichtbar davon nur lim (beides am Bildschirm) */
static void stretch(const uint8_t *px, const struct dm_video *o, const struct rect *r)
{
    static uint32_t row[8192];
    uint32_t dx = ((uint32_t)o->w << 16) / o->cx, dy = ((uint32_t)o->h << 16) / o->cy;
    unsigned i;
    for (i = 0; i < on->nvis; i++) {
        struct rect p = *r, q;
        int y, was = -1;
        unsigned n, k;
        if (!cut(&p, &lim) || !cut(&p, &on->vis[i]))
            continue;
        clear_of(&p);
        if (o->w == o->cx && o->h == o->cy) {
            card->image(r->x0, r->y0, (const uint32_t *)px, o->pitch / 4, &p);
            continue;
        }
        q = p;
        n = (unsigned)(p.x1 - p.x0);
        for (y = p.y0; y < p.y1; y++) {
            int from = (int)((uint32_t)(y - r->y0) * dy >> 16);
            if (from != was) {
                const uint32_t *s = (const uint32_t *)(px + (uint32_t)from * o->pitch);
                uint32_t x = (uint32_t)(p.x0 - r->x0) * dx;
                for (k = 0; k < n; k++, x += dx)
                    row[k] = s[x >> 16];
                was = from;
            }
            q.y0 = (int16_t)y;
            q.y1 = (int16_t)(y + 1);
            card->image(p.x0, y, row, n, &q);
        }
    }
}
static int video(struct client *c, uint8_t id, const struct dm_video *o, unsigned n)
{
    const struct dm_clip *k = (const struct dm_clip *)(o + 1);
    struct win *w = 0;
    struct view *v;
    unsigned i;
    if (n < sizeof *o || o->n > DM_VCLIPS || (n - sizeof *o) / sizeof *k < o->n)
        return 0;
    if (!o->len) {
        view_drop(c->proc);
        return 1;
    }
    if (o->len & 4095 || o->addr & 4095 || !o->w || !o->h || !o->cx || !o->cy || o->cx > 8192 ||
        o->cy > 8192 || o->w > 8192 || o->h > 8192 || o->pitch & 3 || o->pitch < o->w * 4U ||
        o->pitch > 65536 || o->pitch * o->h > o->len - sizeof(struct dm_shown))
        return 0;
    for (i = 0; i < nwin && !w; i++)
        if (order[i]->id == id && order[i]->c->proc == c->proc)
            w = order[i];
    if (w && w->c != c)
        c->mute = 1;                    /* dort liest niemand */
    v = view_of(c->proc, o);
    if (!v)
        return 1;
    if (w && shown && !w->mini) {
        struct rect in = content(w), r;
        r = (struct rect){ (int16_t)(in.x0 + o->x), (int16_t)(in.y0 + o->y),
                           (int16_t)(in.x0 + o->x + o->cx), (int16_t)(in.y0 + o->y + o->cy) };
        for (i = 0; i < o->n; i++, k++) {
            struct rect l = { (int16_t)(in.x0 + k->x), (int16_t)(in.y0 + k->y),
                              (int16_t)(in.x0 + k->x + k->w), (int16_t)(in.y0 + k->y + k->h) };
            if (!cut(&l, &in))
                continue;
            into(w, &l);
            stretch((const uint8_t *)v->at, o, &r);
        }
        if (card->idle)
            card->idle();               /* auch eine Karte, die selbst liest, ist fertig */
    }
    __asm__ volatile("" : : : "memory");
    if ((int32_t)(o->seq - tail_of(v)->shown) > 0)
        tail_of(v)->shown = o->seq;
    return 1;
}

/* 0 = Daten falsch */
static int runs(int x, int y, const struct dm_runs *o, uint32_t have)
{
    static uint32_t px[RUNS_W + 2];
    const uint8_t *p = (const uint8_t *)(o + 1), *e = p + o->n;
    const uint32_t *col = (const uint32_t *)(p + ((o->n + 3U) & ~3U));
    uint32_t c = 0, left = 0, n = o->w, at = 0, lit = 0, i, rows = 0;
    int row;
    if (!n || n > RUNS_W || have < ((o->n + 3U) & ~3U) + o->colors * 4U)
        return 0;
    for (row = 0; row < o->h; row++, at = 0) {
        while (at < n) {
            if (!left) {
                if (p >= e)
                    return 0;
                lit = *p < 0x80;
                left = lit ? *p + 1U : *p - 0x7EU;
                p++;
                if (!lit) {
                    if (p >= e || *p >= o->colors)
                        return 0;
                    c = col[*p++];
                    /* ganze Zeilen in einer Farbe gehen als Flaeche */
                    if (!at && (rows = left / n) != 0) {
                        if (rows > (uint32_t)(o->h - row))
                            rows = (uint32_t)(o->h - row);
                        fill(x, y + row, (int)n, (int)rows, c);
                        left -= rows * n;
                        row += (int)rows;
                        if (row >= o->h)
                            return 1;
                        continue;
                    }
                }
            }
            i = left < n - at ? left : n - at;
            left -= i;
            if (lit) {
                if ((uint32_t)(e - p) < i)
                    return 0;
                for (; i; i--, p++) {
                    if (*p >= o->colors)
                        return 0;
                    px[at++] = col[*p];
                }
            } else
                for (; i; i--)
                    px[at++] = c;
        }
        image(x, y + row, (int)n, 1, px);
    }
    return 1;
}
static void invert(int x, int y, int w, int h)
{
    struct rect r = { (int16_t)x, (int16_t)y, (int16_t)(x + w), (int16_t)(y + h) };
    unsigned i;
    if (!shown || !cut(&r, &lim))
        return;
    for (i = 0; i < on->nvis; i++) {
        struct rect p = r;
        if (cut(&p, &on->vis[i])) {
            clear_of(&p);
            card->invert(&p);
        }
    }
}
static void into(struct win *w, const struct rect *l)
{
    see(w);
    on = w;
    lim = *l;
}

#define ICW 96                           /* Platz eines Symbols auf dem Grund */
#define ICH 68

/* Titel unter dem Symbol, hoechstens zwei Zeilen, geteilt am Leerzeichen */
static void label(const struct win *w)
{
    const char *s = w->title;
    int line;
    for (line = 0; line < 2 && *s; line++) {
        char t[NTITLE];
        unsigned n = 0, cut_at = 0;
        int b = 0;
        while (s[n] && b + ui_width[0][(uint8_t)s[n]] <= ICW) {
            if (s[n] == ' ' || (n && s[n - 1] == '-'))
                cut_at = n;
            b += ui_width[0][(uint8_t)s[n]];
            t[n] = s[n];
            n++;
        }
        if (s[n] && !line && cut_at)
            n = cut_at;
        t[n] = 0;
        ui_text(w->f.x0 + (ICW - ui_len(t, 0)) / 2, w->f.y0 + 36 + line * 14, t,
                look->desk_text, DC_NONE, 0);
        s += n;
        while (*s == ' ')
            s++;
    }
}

/* Knoepfe im Titel von rechts nach links, 0 = keiner mehr */
enum { H_NONE, H_INSIDE, H_MOVE, H_SIZE, H_CLOSE, H_ZOOM, H_MINI, H_MENU };
static int button(const struct win *w, unsigned i)
{
    static const uint8_t sizeable[5] = { H_CLOSE, H_ZOOM, H_MINI, 0 },
                         fixed[5] = { H_CLOSE, H_MINI, 0 };
    if (look->nt)
        return w->flags & DW_MODAL ? 0 : (w->flags & DW_SIZEABLE ? sizeable : fixed)[i + 1];
    return w->flags & DW_MODAL ? i ? 0 : H_CLOSE
           : (w->flags & DW_SIZEABLE ? sizeable : fixed)[i];
}

static void box(int x, int y, int b, int h, uint32_t c)
{
    fill(x, y, b, 1, c);
    fill(x, y + h - 1, b, 1, c);
    fill(x, y, 1, h, c);
    fill(x + b - 1, y, 1, h, c);
}
static const uint8_t pics[][8] = LOOK_PICS;

/* der Grund hinter allem, in dem, was gerade zu zeichnen ist */
static void desktop(void)
{
    struct rect s = screen();
    uint32_t p = 0;
    int y, i;
    if (!shown || !cut(&lim, &s))
        return;
    for (i = 0; i < 8; i++)
        p |= set.pattern[i];
    fill(lim.x0, lim.y0, lim.x1 - lim.x0, lim.y1 - lim.y0, look->desk);
    if (p) {
        static uint8_t row[8 * STRIP + 8];
        for (i = 0; i < 8 * STRIP; i++)
            row[i] = set.pattern[i / STRIP];
        for (y = lim.y0 & ~7; y < lim.y1; y += 8)
            for (i = lim.x0 & ~7; i < lim.x1; i += 8 * STRIP)
                mono(i, y, 8 * STRIP, 8, row, STRIP, look->text, DC_NONE);
    }
    if (set.wall)
        for (y = lim.y0; y < lim.y1; y++) {
            int x0 = lim.x0, x1 = lim.x1;
            const uint32_t *q = wall_row(y, &x0, &x1);
            if (q)
                image(x0, y, x1 - x0, 1, q);
        }
}

/* Rahmen und Titel */
static void frame(struct win *w)
{
    int x = w->f.x0, y = w->f.y0, b = w->f.x1 - x, h = w->f.y1 - y, l, r, room, k;
    int top = focus == w, e = edge(w->flags);
    uint32_t c = top ? look->on : look->off;
    char t[NTITLE];
    unsigned i;

    if (w->flags & BARE)
        return;
    if (w->mini) {
        desktop();
        if (w->has_icon)
            icon(x + (ICW - 32) / 2, y + 2, &w->icon);
        else {                          /* kleines Fenster */
            fill(x + (ICW - 32) / 2, y + 5, 32, 26, look->frame);
            fill(x + (ICW - 30) / 2, y + 6, 30, 5, look->on);
            fill(x + (ICW - 30) / 2, y + 12, 30, 18, look->window);
        }
        label(w);
        return;
    }
    if (w->bare)
        return;
    box(x, y, b, h, look->frame);           /* aussen immer schwarz */
    if (look->nt && w->flags & DW_MODAL) {      /* Dialog: in der Farbe des Titels */
        for (i = 1; i < EDGE; i++)
            box(x + (int)i, y + (int)i, b - 2 * (int)i, h - 2 * (int)i, c);
    } else if (look->nt && e == EDGE) {
        uint32_t v = top ? look->edge : look->edge_off;
        k = EDGE + BAR - 1;             /* so weit reichen die Ecken */
        box(x + 1, y + 1, b - 2, h - 2, v);
        box(x + 2, y + 2, b - 4, h - 4, v);
        box(x + 3, y + 3, b - 6, h - 6, look->frame);
        for (i = 0; i < 2; i++) {
            int u = i ? x + b - k - 1 : x + k, q = i ? y + h - k - 1 : y + k;
            fill(u, y + 1, 1, 2, look->frame);
            fill(u, y + h - 3, 1, 2, look->frame);
            fill(x + 1, q, 2, 1, look->frame);
            fill(x + b - 3, q, 2, 1, look->frame);
        }
    } else if (!look->nt) {             /* erhaben */
        fill(x + 1, y + 1, b - 2, 1, look->light);
        fill(x + 1, y + 1, 1, h - 2, look->light);
        fill(x + 1, y + h - 2, b - 2, 1, look->shadow);
        fill(x + b - 2, y + 1, 1, h - 2, look->shadow);
        box(x + 2, y + 2, b - 4, h - 4, look->face);
        box(x + 3, y + 3, b - 6, h - 6, look->face);
    }

    l = x + e;
    r = x + b - e;                      /* rechts die Knoepfe */
    fill(l, y + e, b - 2 * e, BAR - 1, c);
    fill(l, y + e + BAR - 1, b - 2 * e, 1, look->frame);
    if (look->nt) {                     /* links das Systemmenue */
        fill(l, y + e, BAR - 2, BAR - 1, look->face);
        fill(l + 4, y + e + 9, 13, 3, look->shadow);
        fill(l + 3, y + e + 8, 13, 3, look->face_text);
        fill(l + 4, y + e + 9, 11, 1, look->light);
        fill(l + BAR - 2, y + e, 1, BAR - 1, look->frame);
        l += BAR - 1;
    }
    for (i = 0; (k = button(w, i)) != 0; i++) {
        r -= BAR - 1;
        fill(r, y + e, BAR - 1, BAR - 1, look->frame);
        fill(r + 1, y + e, BAR - 2, BAR - 1, look->shadow);
        fill(r + 1, y + e, BAR - 3, BAR - 2, look->light);
        fill(r + 2, y + e + 1, BAR - 4, BAR - 3, look->face);
        k = look->nt ? k == H_ZOOM && w->big ? LP_BACK : LP_NT + k - H_CLOSE : k - H_CLOSE;
        mono(r + 6, y + e + 5, 8, 8, pics[k], 1, look->face_text, DC_NONE);
    }
    room = r - l - 12;
    for (i = 0; w->title[i]; i++) {
        room -= ui_width[1][(uint8_t)w->title[i]];
        if (room < 0) {
            room = 0;
            break;
        }
        t[i] = w->title[i];
    }
    t[i] = 0;
    ui_text(l + 6 + (look->nt ? room / 2 : 0), y + e + 2, t,
            top ? look->on_text : look->off_text, DC_NONE, 1);
}

/* --- Ereignisse an die Programme ------------------------------------------ */

static int tell(struct win *w, uint8_t type, int x, int y, unsigned b,
                unsigned h, uint8_t mods, uint8_t buttons)
{
    struct de e = { type, w->id, mods, buttons, (int16_t)x, (int16_t)y,
                    (uint16_t)b, (uint16_t)h };
    if (w->c == &self)
        return 1;
    /* wartet nie: ein Programm, das nicht liest, haelt niemanden auf */
    if (nk5(NK_WRITE, NK_U(w->c->wr), NK_U(&e), sizeof e, NK_TRY, NK_TRY) ==
        NK_E_FULL) {
        w->c->slow = 1;
        return 0;
    }
    return 1;
}

/* was von der Vorgabe abweicht, oder alles */
static unsigned changes(struct de *e, int all)
{
    unsigned i, n = 0;
    for (i = 0; i < NCOLOR; i++)
        if (all || set.color[i] != DC_NONE)
            e[n++] = (struct de){ .type = DE_COLOR, .win = (uint8_t)i,
                                  .w = (uint16_t)set.color[i],
                                  .h = (uint16_t)(set.color[i] >> 16) };
    e[n++] = (struct de){ .type = DE_CLICKS, .w = set.click_ms };
    return n;
}
/* gesammelte Meldungen: neue Groesse, dann was neu zu zeichnen ist */
static void report(void)
{
    unsigned i;
    for (i = 0; i < NCLI; i++) {
        struct client *c = &cli[i];
        c->slow = 0;
        if (c->wr >= 0 && c->due && !c->mute) {
            struct de e[NCOLOR + 1];
            if (nk5(NK_WRITE, NK_U(c->wr), NK_U(e), changes(e, 1) * sizeof *e, NK_TRY,
                    NK_TRY) == NK_E_FULL)
                c->slow = 1;
            else
                c->due = 0;
        }
    }
    for (i = 0; i < nwin; i++) {
        struct win *w = order[i];
        struct rect c = content(w);
        if (w->c->due)
            continue;                   /* erst die Farben */
        if (w->relook && tell(w, DE_LOOK, style, 0, 0, 0, 0, 0))
            w->relook = 0;
        if (w->resize && !w->sizing && !w->mini &&
            tell(w, DE_SIZE, 0, 0, (unsigned)(c.x1 - c.x0),
                 (unsigned)(c.y1 - c.y0), 0, 0)) {
            w->resize = 0;
            w->sizing = 1;
        }
        if (w->moved) {
            struct rect o = w->owner ? content(w->owner) : (struct rect){ 0, 0, 0, 0 };
            const struct rect *f = w->mini ? &w->was : w->big ? &w->old : &w->f;
            if (!(w->flags & DW_POPUP))
                o.x0 = o.y0 = 0;
            if (tell(w, DE_PLACE, f->x0 - o.x0, f->y0 - o.y0,
                     w->mini ? DS_SYMBOL : w->big ? DS_BIG : DS_NORMAL, 0, 0, 0))
                w->moved = 0;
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
        fill(c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0,
             w->ground & DC_ROLE ? look->color[w->ground & 0xFF] : w->ground);
        if (w->c == &self)
            sys_draw(w);
        for (k = 0; k < w->nvis; k++) {
            struct rect v = w->vis[k];
            if (cut(&v, r))
                need(w, &v);
        }
    }
    into(&desk, r);
    desktop();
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
    struct rect r = { w->f.x0, w->f.y0, w->f.x1, w->f.y1 };
    if (!look->nt)                      /* sonst hat auch der Rahmen eine Farbe */
        r.y1 = (int16_t)(w->f.y0 + EDGE + BAR);
    into(w, &r);
    frame(w);
}

/* das Fenster, das die Tasten bekommen soll */
static struct win *front(void)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (!order[i]->mini && !(order[i]->flags & DW_POPUP))
            return order[i];
    return 0;
}
static void refocus(void)
{
    struct win *w = front(), *was = focus;
    if (w == was)
        return;
    focus = w;
    if (was) {
        retitle(was);
        tell(was, DE_FOCUS, 0, 0, 0, 0, 0, 0);
    }
    if (w) {
        retitle(w);
        tell(w, DE_FOCUS, 0, 0, 1, 0, 0, 0);
    }
}
static struct win *root(struct win *w)
{
    while (w->owner)
        w = w->owner;
    return w;
}
static struct win *cover(void)          /* liegt vor allen (DW_SCREEN) */
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->flags & DW_SCREEN)
            return order[i];
    return 0;
}
static int quiet(void)                  /* kein Mauszeiger */
{
    return nwin && order[0]->flags & DW_SCREEN;
}
static struct win *modal(const struct win *w)   /* wer w sperrt */
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->owner == w && order[i]->flags & DW_MODAL)
            return order[i];
    return 0;
}

static void lift(struct win *w)
{
    static struct rect left[NVIS];
    struct rect s = screen();
    unsigned i, n = 1;
    if (order[0] == w)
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
    while (n--)
        damage(&left[n]);
}

/* nach vorn, mit allem, was dazugehoert */
static void raise(struct win *w)
{
    struct win *m = cover();
    w = root(w);
    if (m && m != w)
        return;
    if (w->mini) {
        struct rect cell = w->f;
        w->mini = 0;
        w->moved = 1;
        w->f = w->was;
        forget();
        damage(&cell);
        lift(w);
        damage(&w->f);
    }
    for (m = w; modal(m); m = modal(m))
        ;
    if (front() == m) {
        refocus();                      /* war eben noch ein Symbol */
        return;
    }
    for (lift(w); (w = modal(w)) != 0; )
        lift(w);
    refocus();
}

/* als Symbol unten auf den Grund */
static void lower(struct win *w)
{
    struct rect was = w->f;
    unsigned i, k;
    if (w->mini || w->owner || modal(w) || w->flags & DW_SCREEN)
        return;
    for (k = 0; ; k++) {                /* von links, dann die Reihe darueber */
        int in_row = (W - 8) / (ICW + 4) > 0 ? (W - 8) / (ICW + 4) : 1;
        int x = 8 + (int)k % in_row * (ICW + 4),
            y = H - 4 - ICH - (int)k / in_row * (ICH + 4);
        struct rect c = { (int16_t)x, (int16_t)y, (int16_t)(x + ICW),
                          (int16_t)(y + ICH) };
        for (i = 0; i < nwin; i++) {
            struct rect t = c;
            if (order[i]->mini && cut(&t, &order[i]->f))
                break;
        }
        if (i == nwin || k == NWIN) {
            w->was = w->f;
            w->f = c;
            break;
        }
    }
    w->mini = 1;
    w->moved = 1;
    w->need.x1 = w->need.x0;
    for (i = 0; order[i] != w; i++)
        ;
    for (; i + 1 < nwin; i++)
        order[i] = order[i + 1];
    order[i] = w;
    forget();
    damage(&was);
    damage(&w->f);
    refocus();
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

static struct rect full(void);
/* das Programm will es */
static void put_win(struct win *w, const struct dm_clip *o)
{
    struct rect *f = w->mini ? &w->was : w->big ? &w->old : &w->f, n = *f;
    int e = edge(w->flags), b = n.x1 - n.x0, h = n.y1 - n.y0, x = n.x0, y = n.y0;
    if (w->flags & BARE)
        return;
    if (o->w && o->h && o->w <= 4096 && o->h <= 4096) {
        b = o->w + (w->bare ? 0 : 2 * e);
        h = o->h + (w->bare ? 0 : 2 * e + BAR);
    }
    if (o->x != DI_OWN) {
        x = o->x;
        y = o->y;
    }
    x = x + b > W ? W - b : x;
    y = y + h > H ? H - h : y;
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    n = (struct rect){ (int16_t)x, (int16_t)y, (int16_t)(x + b), (int16_t)(y + h) };
    w->moved = 1;
    if (f == &w->f)
        size(w, &n);
    else
        *f = n;
}
static struct rect full(void)           /* der flache Rahmen liegt ausserhalb */
{
    int e = look->nt ? EDGE : 0;
    return (struct rect){ (int16_t)-e, (int16_t)-e, (int16_t)(W + e), (int16_t)(H + e) };
}
static void zoom(struct win *w)
{
    struct rect s = full();
    if (!(w->flags & DW_SIZEABLE) || w->bare)
        return;
    w->big ^= 1;
    w->moved = 1;
    if (w->big)
        w->old = w->f;
    size(w, w->big ? &s : &w->old);
}
static void bare(struct win *w, unsigned on)
{
    struct rect s = full();
    if (w->flags & BARE || w->mini || !on == !w->bare)
        return;
    if (on) {
        w->bare = (uint8_t)(1 + w->big);
        w->big = 0;
    } else {
        w->big = w->bare == 2;
        w->bare = 0;
        if (w->big)
            size(w, &s);
    }
    w->resize = w->moved = 1;           /* der Inhalt ist jetzt anders gross */
    forget();
    damage(&w->f);
}

static struct win *drag;                /* Fenster, das die Maus haelt */
static struct win *sys;                 /* offenes Systemmenue, owner: wessen */
static struct win *moving;              /* wird mit den Pfeilen bewegt */
/* DM_KEYS: Tasten, die ein Fenster auch hinten bekommt */
static void hot_set(struct win *w, const struct dm_key *k, unsigned n)
{
    unsigned i, m = 0;
    for (i = 0; i < nhot; i++)
        if (hot[i].w != w)
            hot[m++] = hot[i];
    for (i = 0; i < n && m < NHOT; i++, m++) {
        hot[m].w = w;
        hot[m].k = k[i];
    }
    nhot = m;
}

static void shut(struct win *w)
{
    struct rect f = w->f;
    unsigned i;
    for (i = 0; i < nwin; )             /* erst, was daran haengt */
        if (order[i]->owner == w) {
            shut(order[i]);
            i = 0;
        } else
            i++;
    for (i = 0; order[i] != w; i++)
        ;
    for (nwin--; i < nwin; i++)
        order[i] = order[i + 1];
    hot_set(w, 0, 0);
    if (shell == w)
        shell = 0;
    w->c = 0;
    if (drag == w)
        drag = 0;
    if (focus == w)
        focus = 0;
    if (sys == w)
        sys = 0;
    if (moving == w)
        moving = 0;
    forget();
    damage(&f);
    refocus();                          /* das naechste bekommt die Tasten */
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

static struct win *of(struct client *c, uint8_t id)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->c == c && order[i]->id == id)
            return order[i];
    return 0;
}

static int open_win(struct client *c, uint8_t id, const struct dm_open *o,
                    const char *title)
{
    static unsigned step;
    struct win *w, *own = 0;
    int pop = o->flags & DW_POPUP, b = o->w, h = o->h, x, y;
    unsigned i, k;

    if (nwin == NWIN || !o->w || !o->h || o->w > 4096 || o->h > 4096)
        return 0;
    if (o->flags & (DW_POPUP | DW_MODAL)) {
        own = of(c, o->owner);
        if (!own)
            return 0;
    }
    if (!(o->flags & BARE)) {
        b += 2 * edge(o->flags);
        h += 2 * edge(o->flags) + BAR;
    }
    for (w = wins; w->c; w++)
        ;
    x = o->x;
    y = o->y;
    if (pop) {
        struct rect r = content(own);
        x += r.x0;
        y += r.y0;
    } else if (o->flags & DW_SCREEN) {
        if (own)
            return 0;
        x = y = 0;
        b = W;
        h = H;
    } else if (own) {                   /* Dialog: mitten darueber */
        x = (own->f.x0 + own->f.x1 - b) / 2;
        y = (own->f.y0 + own->f.y1 - h) / 2;
    } else if (!(o->flags & DW_PLACE) && !place(b, h, &x, &y)) {
        x = 24 + (int)(step % 8) * 24;  /* kein Platz: versetzt darueber */
        y = 24 + (int)(step++ % 8) * 24;
    }
    if (x + b > W)
        x = W - b;
    if (y + h > H)
        y = H - h;
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    memset(w, 0, offsetof(struct win, vis));
    w->c = c;
    w->id = id;
    w->flags = (uint8_t)o->flags;
    w->owner = own;
    w->ground = o->ground & (DC_ROLE | 0xFFFFFF);
    if (w->ground & DC_ROLE && (w->ground & 0xFFFFFF) >= NCOLOR)
        w->ground = DC_ROLE;
    w->key = ++last_key;
    w->moved = 1;
    w->relook = !own;                   /* kann sich seit DE_SCREEN geaendert haben */
    w->f = (struct rect){ (int16_t)x, (int16_t)y, (int16_t)(x + b),
                          (int16_t)(y + h) };
    if (o->flags & DW_BIG && o->flags & DW_SIZEABLE) {
        w->old = w->f;
        w->f = full();
        w->big = 1;
        w->resize = 1;
    }
    if (w->flags & DW_SCREEN)
        w->resize = 1;
    set_title(w, title);
    for (k = 0, i = 0; cover() && root(w) != cover() && i < nwin; i++)
        if (root(order[i]) == cover())
            k = i + 1;                  /* dahinter */
    for (i = nwin++; i > k; i--)
        order[i] = order[i - 1];
    order[k] = w;
    forget();
    if ((o->flags & DW_SYMBOL || c->small) && !own) {
        c->small = 0;
        lower(w);
        return 1;
    }
    refocus();
    damage(&w->f);
    return 1;
}

/* --- Auftraege ------------------------------------------------------------- */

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

static void journal_gone(struct client *c);
static void leave(struct client *c)
{
    unsigned i;
    journal_gone(c);
    if (c == ending)
        ending = 0;
    for (i = 0; i < nwin; )
        if (order[i]->c == c) {
            shut(order[i]);
            i = 0;
        } else
            i++;
    view_drop(c->proc);
    nk1(NK_CLOSE, c->rd);
    nk1(NK_CLOSE, c->wr);
    c->wr = -1;
}

static void state(struct win *w, uint32_t s)
{
    if (s == DS_NEXT)
        small_next = 1;
    else if (s == DS_SYMBOL)
        lower(w);
    else {
        raise(w);
        if ((s == DS_BIG && !w->big) || (s == DS_NORMAL && w->big))
            zoom(w);
    }
}

/* --- Ende der Oberflaeche: einer will es, die anderen duerfen widersprechen */

static void end_done(unsigned stay)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->c == ending && !order[i]->owner) {
            tell(order[i], DE_END, 0, 0, stay, 0, 0, 0);
            break;
        }
    ending = 0;
}
static void end_all(struct client *c, uint32_t force)
{
    unsigned i;
    if (force > 2) {                    /* wer DM_KEYS hat, fuehrt es aus */
        if (shell && !ending)
            tell(shell, DE_END, 0, 0, force, 0, 0, 0);
        return;
    }
    ending = force == 2 ? 0 : c;
    if (force == 2)
        return;
    for (i = 0; i < nwin && !force; i++)
        if (order[i]->c != c && !order[i]->owner)
            tell(order[i], DE_CLOSE, 0, 0, 0, 0, 0, 0);
    for (i = 0; i < NCLI && force; i++)
        if (cli[i].wr >= 0 && &cli[i] != c)
            leave(&cli[i]);
}
static void end_check(void)
{
    unsigned i;
    for (i = 0; i < NCLI; i++)
        if (cli[i].wr >= 0 && &cli[i] != ending)
            return;
    end_done(0);
}

/* --- Aussehen, Zwischenablage ------------------------------------------------ */

static void grow(struct rect *r, int e)
{
    r->x0 = (int16_t)(r->x0 - e);
    r->y0 = (int16_t)(r->y0 - e);
    r->x1 = (int16_t)(r->x1 + e);
    r->y1 = (int16_t)(r->y1 + e);
}
static void mix(void)                   /* mine aus Aussehen und Einstellungen */
{
    unsigned i;
    memcpy(&mine, &looks[style], sizeof mine);
    for (i = 0; i < NCOLOR; i++)
        if (set.color[i] != DC_NONE)
            mine.color[i] = set.color[i] & 0xFFFFFF;
}
static void restyle(uint32_t n)         /* die Inhalte bleiben, wo sie sind */
{
    const struct look *was = &looks[style];
    unsigned i;
    if (n >= NLOOK || n == style)
        return;
    if (sys)
        shut(sys);
    style = (uint8_t)n;
    mix();
    for (i = 0; i < nwin; i++) {
        struct win *w = order[i];
        int e = edge(w->flags) - edge_in(was, w->flags);
        w->relook = w->moved = 1;
        if (w->bare == 2)
            grow(&w->old, e);
        if (w->flags & BARE || w->bare)
            continue;
        if (w->big) {
            grow(&w->old, e);
            *(w->mini ? &w->was : &w->f) = full();
            w->resize = 1;
        } else
            grow(w->mini ? &w->was : &w->f, e);
    }
    forget();
    if (shown)
        repaint();
}
static void wall(void)
{
    if (!set.wall)
        wall_off();
    else if (!wall_load(set.wallpaper, set.wall == 2))
        set.wall = 0;
}
static int differ(const void *a, const void *b, unsigned n)
{
    const uint8_t *p = a, *q = b;
    while (n && *p == *q)
        n--, p++, q++;
    return n != 0;
}
static int set_all(const struct dm_set *n)
{
    static struct dm_set was;
    unsigned i;
    int colors, paper;
    if (n->saver[sizeof n->saver - 1] || n->wallpaper[sizeof n->wallpaper - 1])
        return 0;
    memcpy(&was, &set, sizeof was);
    memcpy(&set, n, sizeof set);
    if (set.click_ms < 100)
        set.click_ms = 100;
    colors = differ(was.color, set.color, sizeof set.color);
    paper = set.wall != was.wall || differ(was.wallpaper, set.wallpaper, sizeof set.wallpaper);
    if (paper)
        wall();
    for (i = 0; i < NCLI; i++)
        cli[i].due |= colors || set.click_ms != was.click_ms;
    if (colors) {
        if (sys)
            shut(sys);
        mix();
        for (i = 0; i < nwin; i++)
            order[i]->relook = 1;
        if (shown)
            repaint();
    } else if (shown && (paper || differ(was.pattern, set.pattern, 8))) {
        struct rect s = screen();
        for (i = 0; i < nwin; i++)      /* Symbole haben den Grund hinter sich */
            if (order[i]->mini) {
                into(order[i], &order[i]->f);
                frame(order[i]);
            }
        into(&desk, &s);
        desktop();
    }
    return 1;
}

static uint8_t *clip, *fresh;           /* gilt; kommt gerade */
static uint32_t clip_len, clip_count, clip_kind, fresh_len, fresh_at;
static int put_clip(const struct dm_put *o, uint32_t have)      /* have: Byte dahinter */
{
    const uint8_t *b = (const uint8_t *)(o + 1);
    uint32_t n = o->total - o->at;
    if (n > DM_PIECE)
        n = DM_PIECE;
    if (o->total > DM_CLIPMAX || o->at > o->total || n > have)
        return 0;
    if (!o->at) {
        if (fresh)
            nk2(NK_MEM_FREE, fresh, 0);
        fresh = 0;
        fresh_at = 0;
        fresh_len = o->total;
        if (o->total) {
            int32_t m = nk3(NK_MEM_ALLOC, 0, o->total, NKP_R | NKP_W);
            fresh = bad(m) ? 0 : (uint8_t *)m;
        }
    }
    if (o->total != fresh_len || o->at != fresh_at || (o->total && !fresh))
        return 1;                       /* zwei zugleich oder kein Platz */
    memcpy(fresh + o->at, b, n);
    fresh_at += n;
    if (fresh_at == fresh_len) {
        if (clip)
            nk2(NK_MEM_FREE, clip, 0);
        clip = fresh;
        clip_len = fresh_len;
        clip_kind = o->kind;
        clip_count++;
        fresh = 0;
    }
    return 1;
}
static int answer(struct client *c, uint32_t at, const void *p, uint32_t len, uint32_t count)
{
    static struct { struct dm_data d; uint8_t b[DM_PIECE]; } a;
    a.d.count = count;
    a.d.total = len;
    a.d.n = at < len ? len - at : 0;
    if (a.d.n > DM_PIECE)
        a.d.n = DM_PIECE;
    memcpy(a.b, (const uint8_t *)p + at, a.d.n);
    /* wer fragt, ohne die Antworten abzuholen, fliegt hinaus */
    return nk5(NK_WRITE, NK_U(c->wr), NK_U(&a), sizeof a.d + a.d.n, NK_TRY, NK_TRY) !=
           NK_E_FULL;
}

/* --- Liste fuer einen Task-Manager --------------------------------------------- */

static int task_list(struct client *c, uint32_t at)
{
    static struct dm_task t[NWIN];
    static unsigned n;
    unsigned i;
    uint64_t now;
    if (at)
        return answer(c, at, t, n * sizeof *t, 0);
    nk1(NK_CLOCK, &now);
    for (i = n = 0; i < nwin; i++) {
        struct win *w = order[i];
        struct client *k = w->c;
        if (w->owner || k == &self)
            continue;
        if (k->asked != 1) {
            if (!k->asked)
                k->since = now;
            k->asked = tell(w, DE_PING, 0, 0, 0, 0, 0, 0) ? 1 : 2;
        }
        t[n].key = w->key;
        t[n].proc = k->proc;
        t[n].state = (w->mini ? DS_SYMBOL : w->big ? DS_BIG : DS_NORMAL) |
                     (now - k->since > 5000000 ? DT_HUNG : 0);
        memcpy(t[n++].title, w->title, sizeof w->title);
    }
    return answer(c, 0, t, n * sizeof *t, 0);
}
static void task_do(uint32_t key, uint32_t what)
{
    unsigned i;
    for (i = 0; i < nwin && (order[i]->key != key || order[i]->owner); i++)
        ;
    if (i == nwin)
        return;
    if (what != DT_CLOSE)
        state(order[i], what);
    else if (modal(order[i]))           /* erst muss der Dialog weg */
        raise(order[i]);
    else
        tell(order[i], DE_CLOSE, 0, 0, 0, 0, 0, 0);
}

static void put_pointer(struct win *w, const struct dm_point *p);
static void rec_set(struct win *w, int on);
static int play_set(struct win *w, const struct dm_play *p, unsigned n);
/* 0 = Satz falsch */
static int order_one(struct client *c, const struct dm *m)
{
    const void *b = m + 1;
    unsigned n = m->len - sizeof *m;
    struct win *w = of(c, m->win);
    struct rect r, l;                   /* Inhalt, davon zu bemalen */

    if (m->op == DM_OPEN) {
        const struct dm_open *o = b;
        if (w || n <= sizeof *o || ((const char *)b)[n - 1])
            return 0;
        return open_win(c, m->win, o, (const char *)(o + 1));
    }
    if (m->op == DM_VIDEO)
        return video(c, m->win, b, n);
    if (m->op == DM_PUT)
        return n >= sizeof(struct dm_put) && put_clip(b, n - sizeof(struct dm_put));
    if (m->op == DM_GET)
        return n >= 8 && answer(c, *(const uint32_t *)b, clip,
                                ((const uint32_t *)b)[1] == clip_kind ? clip_len : 0, clip_count);
    if (m->op == DM_FONT) {
        const uint32_t *q = b;
        if (n < 8 || q[1] > DF_BOLD)
            return 0;
        return q[1] == DF_FIXED ? answer(c, *q, font, 256 * 16, 0)
               : answer(c, *q, ui_glyph + (q[1] == DF_BOLD ? 256 * DF_UI_H : 0),
                        256 * DF_UI_H * 2, 0);
    }
    if (m->op == DM_TASKS)
        return n >= 4 && task_list(c, *(const uint32_t *)b);
    if (m->op == DM_TASK) {
        if (n < 8)
            return 0;
        task_do(((const uint32_t *)b)[0], ((const uint32_t *)b)[1]);
        return 1;
    }
    if (m->op == DM_SYNC) {
        c->busy = 0;
        return 1;
    }
    if (m->op == DM_PONG) {
        c->asked = 0;
        return 1;
    }
    if (m->op == DM_SET)
        return n >= sizeof(struct dm_set) && set_all(b);
    if (m->op == DM_ASK)
        return n >= 4 && answer(c, *(const uint32_t *)b, &set, sizeof set, 0);
    if (m->op == DM_END && !w) {        /* CFGEDIT: Fenster schon zu, Neustart */
        if (n < 4)
            return 0;
        if (*(const uint32_t *)b > 2)
            end_all(c, *(const uint32_t *)b);
        return 1;
    }
    if (m->op == DM_LOOK) {
        if (n < 4)
            return 0;
        restyle(*(const uint32_t *)b);
        return 1;
    }
    if (!w)
        return 1;                       /* gibt es nicht mehr */
    r = content(w);
    if (w->clip.x0 < w->clip.x1) {
        struct rect k = { (int16_t)(r.x0 + w->clip.x0), (int16_t)(r.y0 + w->clip.y0),
                          (int16_t)(r.x0 + w->clip.x1), (int16_t)(r.y0 + w->clip.y1) };
        l = r;
        if (!cut(&l, &k))
            l.x1 = l.x0;
    } else
        l = r;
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
        into(w, &l);
        fill(r.x0 + o->x, r.y0 + o->y, o->w > 8192 ? 8192 : o->w,
             o->h > 8192 ? 8192 : o->h, o->color);
        return 1;
    }
    case DM_TEXT: {
        const struct dm_text *o = b;
        if (n <= sizeof *o || ((const char *)b)[n - 1])
            return 0;
        into(w, &l);
        if (o->font == DF_FIXED)
            text(r.x0 + o->x, r.y0 + o->y, (const char *)(o + 1), o->fg, o->bg);
        else
            ui_text(r.x0 + o->x, r.y0 + o->y, (const char *)(o + 1), o->fg, o->bg,
                    o->font == DF_BOLD);
        return 1;
    }
    case DM_MONO: {
        const struct dm_mono *o = b;
        if (n < sizeof *o || n - sizeof *o < (uint32_t)o->h * ((o->w + 7U) / 8))
            return 0;
        into(w, &l);
        mono(r.x0 + o->x, r.y0 + o->y, o->w, o->h, (const uint8_t *)(o + 1),
             (o->w + 7U) / 8, o->fg, o->bg);
        return 1;
    }
    case DM_IMAGE: {
        const struct dm_image *o = b;
        if (n < sizeof *o || (n - sizeof *o) / 4 < (uint32_t)o->h * o->w)
            return 0;
        into(w, &l);
        image(r.x0 + o->x, r.y0 + o->y, o->w, o->h, (const uint32_t *)(o + 1));
        return 1;
    }
    case DM_PLACE:
        if (n < sizeof(struct dm_clip))
            return 0;
        if (!drag)                      /* der Benutzer hat Vorrang */
            put_win(w, b);
        return 1;
    case DM_RUNS:
        if (n < sizeof(struct dm_runs))
            return 0;
        into(w, &l);
        return runs(r.x0 + ((const struct dm_runs *)b)->x, r.y0 + ((const struct dm_runs *)b)->y,
                    b, n - sizeof(struct dm_runs));
    case DM_INVERT: {
        const struct dm_clip *o = b;
        if (n < sizeof *o)
            return 0;
        into(w, &l);
        invert(r.x0 + o->x, r.y0 + o->y, o->w > 8192 ? 8192 : o->w, o->h > 8192 ? 8192 : o->h);
        return 1;
    }
    case DM_COPY:
        if (n < sizeof(struct dm_copy))
            return 0;
        copy_win(w, b);
        return 1;
    case DM_CLIP: {
        const struct dm_clip *o = b;
        if (n < sizeof *o)
            return 0;
        w->clip = (struct rect){ 0, 0, 0, 0 };
        if (o->w)
            w->clip = (struct rect){ o->x, o->y,
                (int16_t)(o->x + (o->w > 8192 ? 8192 : o->w)),
                (int16_t)(o->y + (o->h > 8192 ? 8192 : o->h)) };
        return 1;
    }
    case DM_ICON: {
        const struct dm_icon *o = b;
        if (n < sizeof *o)
            return 0;
        if (o->x == DI_OWN) {
            memcpy(&w->icon, &o->s, sizeof w->icon);
            w->has_icon = 1;
            if (w->mini)
                damage(&w->f);
        } else {
            into(w, &l);
            icon(r.x0 + o->x, r.y0 + o->y, &o->s);
        }
        return 1;
    }
    case DM_KEYS:
        if (n % sizeof(struct dm_key) || n > NHOT * sizeof(struct dm_key))
            return 0;
        hot_set(w, b, n / sizeof(struct dm_key));
        if (!shell)                     /* der erste ist der Programm-Manager, danach */
            shell = w;                  /* kommt hoechstens der Makrorecorder */
        return 1;
    case DM_JOURNAL:
        if (n < 4)
            return 0;
        rec_set(w, *(const uint32_t *)b != 0);
        return 1;
    case DM_PLAY:
        return n % sizeof(struct dm_play) ? 0 : play_set(w, b, n / sizeof(struct dm_play));
    case DM_STATE:
        if (n < 4)
            return 0;
        state(w, *(const uint32_t *)b);
        return 1;
    case DM_BARE:
        if (n < 4)
            return 0;
        bare(w, *(const uint32_t *)b != 0);
        return 1;
    case DM_END:
        if (n < 4)
            return 0;
        end_all(c, *(const uint32_t *)b);
        return 1;
    case DM_POINT:
        if (n < sizeof(struct dm_point))
            return 0;
        put_pointer(w, b);
        return 1;
    case DM_STAY:
        if (ending && ending != c)
            end_done(1);
        return 1;
    }
    return 0;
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
    int32_t h[2], m, who;
    struct client *c;
    struct de e[NCOLOR + 2];
    unsigned n;
    who = nk2(NK_ACCEPT, port, h);
    if (who < 0)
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
    c->proc = (uint32_t)who;
    c->asked = c->busy = c->mute = 0;
    c->small = small_next;
    small_next = 0;
    had = 1;
    c->due = 0;
    n = changes(e, 0);
    e[n++] = (struct de){ .type = DE_SCREEN, .x = style, .w = (uint16_t)W, .h = (uint16_t)H };
    nk5(NK_WRITE, NK_U(c->wr), NK_U(e), n * sizeof *e, NK_TRY, NK_TRY);
}

/* --- Eingaben --------------------------------------------------------------- */

static uint8_t held, buttons, tabs;
static uint8_t edges;                   /* H_SIZE: 1 links 2 oben 4 rechts 8 unten */
static int gx, gy;                      /* wo die Maus es haelt */
static uint64_t last_in;                /* letzte Eingabe */
static uint64_t click;                  /* letzter Druck auf den Titel */

static int part(struct win *w, int x, int y)
{
    struct rect c = content(w);
    int r = c.x1;
    if (w->mini)
        return H_MOVE;                  /* fuer den Doppelklick */
    if (inside(&c, x, y))
        return H_INSIDE;
    if (y >= c.y0 - BAR && y < c.y0 && x >= c.x0 && x < r) {
        if (look->nt && x < c.x0 + BAR - 1)
            return H_MENU;
        int k = button(w, (unsigned)(r - 1 - x) / (BAR - 1) > 3 ? 3
                          : (unsigned)(r - 1 - x) / (BAR - 1));
        return k ? k : H_MOVE;
    }
    if (!(w->flags & DW_SIZEABLE) || w->big)
        return H_NONE;
    edges = (uint8_t)((x < w->f.x0 + 12) | (y < w->f.y0 + 12) << 1 |
                      (x >= w->f.x1 - 12) << 2 | (y >= w->f.y1 - 12) << 3);
    if (x >= c.x0 && x < c.x1)          /* an der langen Seite nur die eine, */
        edges &= (uint8_t)~(y < c.y0 || y >= c.y1 ? 0 : 5);     /* Ecken beide */
    return H_SIZE;
}

/* Klappmenues bitten zu gehen */
static void pops(void)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (order[i]->flags & DW_POPUP && order[i] != sys)
            tell(order[i], DE_CLOSE, 0, 0, 0, 0, 0, 0);
}

/* --- Systemmenue: das einzige, das der Dienst selbst macht --------------------- */

enum { S_BACK, S_MOVE, S_SIZE, S_MINI, S_ZOOM, S_LINE, S_CLOSE, S_N };
static const char *const sys_t[S_N] = { "Wiederherstellen", "Verschieben",
    "Gr\x94\xE1" "e \x84ndern", "Symbol", "Vollbild", 0, "Schlie\xE1" "en" };
static const uint8_t sys_u[S_N] = { 0, 0, 0, 1, 3, 0, 0 };       /* Buchstabe */
static int sys_sel;
static struct rect moved_from;
static uint8_t moving_size;
#define SROW 18
#define SW   190

static int sys_can(const struct win *w, int i)
{
    int size = w->flags & DW_SIZEABLE, own = w->owner != 0;
    return i == S_BACK ? w->mini || w->big : i == S_MOVE ? !w->mini && !w->big
           : i == S_SIZE ? size && !w->mini && !w->big : i == S_MINI ? !w->mini && !own
           : i == S_ZOOM ? size && (w->mini || !w->big) : i == S_CLOSE;
}
static int sys_y(int i) { return 2 + i * SROW - (i > S_LINE ? SROW - 8 : 0); }
static void sys_row(struct win *w, int i)
{
    int x = w->f.x0, y = w->f.y0 + sys_y(i), on = i == sys_sel, k, at = 22;
    uint32_t c = !sys_can(w->owner, i) ? look->gray : on ? look->on_text : look->menu_text;
    const char *s = sys_t[i];
    if (!s) {
        fill(x, y + 4, SW, 1, look->frame);
        return;
    }
    fill(x + 1, y, SW - 2, SROW, on ? look->on : look->menu);
    ui_text(x + at, y + 2, s, c, DC_NONE, look->bold);
    for (k = 0; k < sys_u[i]; k++)
        at += ui_width[look->bold][(uint8_t)s[k]];
    fill(x + at, y + 15, ui_width[look->bold][(uint8_t)s[k]] - 1, 1, c);
    if (i == S_CLOSE)
        ui_text(x + SW - 60, y + 2, "Alt+F4", c, DC_NONE, look->bold);
}
static void sys_draw(struct win *w)
{
    int i;
    box(w->f.x0, w->f.y0, w->f.x1 - w->f.x0, w->f.y1 - w->f.y0, look->frame);
    for (i = 0; i < S_N; i++)
        sys_row(w, i);
}
static void sys_to(int i)
{
    int was = sys_sel;
    if (i == was)
        return;
    sys_sel = i;
    into(sys, &sys->f);
    if (was >= 0)
        sys_row(sys, was);
    if (i >= 0)
        sys_row(sys, i);
}
static void sys_step(int d)
{
    int i = sys_sel, n;
    for (n = 0; n < S_N; n++) {
        i = i < 0 ? d > 0 ? 0 : S_N - 1 : (i + d + S_N) % S_N;
        if (sys_can(sys->owner, i))
            break;
    }
    sys_to(i);
}
static void sys_open(struct win *w, int keys)
{
    struct win *m;
    struct rect c = w->mini ? w->f : content(w);
    unsigned i;
    int h = sys_y(S_N) + 2, x = c.x0, y = w->mini ? c.y0 - h : c.y0 - 1;
    pops();
    if (sys)
        shut(sys);
    if (nwin == NWIN)
        return;
    for (m = wins; m->c; m++)
        ;
    x = x + SW > W ? W - SW : x < 0 ? 0 : x;
    y = y + h > H ? H - h : y < 0 ? 0 : y;
    memset(m, 0, offsetof(struct win, vis));
    m->c = &self;
    m->flags = DW_POPUP;
    m->owner = w;
    m->ground = DC_ROLE + 4;
    m->f = (struct rect){ (int16_t)x, (int16_t)y, (int16_t)(x + SW), (int16_t)(y + h) };
    for (i = nwin++; i; i--)
        order[i] = order[i - 1];
    order[0] = sys = m;
    sys_sel = -1;
    forget();
    damage(&m->f);
    if (keys)
        sys_step(1);
}
static void sys_do(int i)
{
    struct win *w = sys->owner;
    if (i < 0 || !sys_can(w, i))
        return;
    shut(sys);
    if (i == S_BACK && w->mini)
        raise(w);
    else if (i == S_BACK || i == S_ZOOM) {
        raise(w);
        if ((i == S_BACK) == w->big)
            zoom(w);
    } else if (i == S_MINI)
        lower(w);
    else if (i == S_CLOSE)
        tell(w, DE_CLOSE, 0, 0, 0, 0, 0, 0);
    else {                              /* weiter mit den Pfeilen */
        moving = w;
        moving_size = i == S_SIZE;
        moved_from = w->f;
    }
}
static int sys_at(void)
{
    int i;
    if (sys && inside(&sys->f, px, py))
        for (i = 0; i < S_N; i++)
            if (py >= sys->f.y0 + sys_y(i) && py < sys->f.y0 + sys_y(i + 1))
                return i;
    return -1;
}
static void sys_key(const struct nk_input *e)
{
    int code = e->k.code & 0x7F, i;
    if (e->k.up)
        return;
    if (code == 0x01 || code == 0x38)
        shut(sys);
    else if (code == 0x48 || code == 0x50)
        sys_step(code == 0x48 ? -1 : 1);
    else if (code == 0x1C)
        sys_do(sys_sel);
    else
        for (i = 0; i < S_N; i++)
            if (sys_t[i] && ((uint8_t)e->k.key | 32) == (sys_t[i][sys_u[i]] | 32)) {
                sys_do(i);
                break;
            }
}
static void moving_key(const struct nk_input *e)
{
    static const int8_t to[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    static const uint8_t codes[4] = { 0x4B, 0x4D, 0x48, 0x50 };
    int code = e->k.code & 0x7F, i, d = e->mods & NKM_CTRL ? 1 : 16;
    struct win *w = moving;
    struct rect f = w->f;
    if (e->k.up)
        return;
    if (code == 0x1C || code == 0x01) {
        if (code == 0x01 && moving_size)
            size(w, &moved_from);
        else if (code == 0x01)
            move(w, moved_from.x0, moved_from.y0);
        w->moved = 1;
        moving = 0;
    }
    for (i = 0; i < 4; i++) {
        int x = to[i][0] * d, y = to[i][1] * d;
        if (code != codes[i])
            continue;
        if (!moving_size) {
            x += f.x0;
            y += f.y0;
            move(w, x < 40 - (f.x1 - f.x0) ? f.x0 : x > W - 40 ? f.x0 : x,
                 y < 0 ? 0 : y > H - BAR ? f.y0 : y);
        } else if (!w->sizing && f.x1 + x - f.x0 >= 2 * EDGE + 96 &&
                   f.y1 + y - f.y0 >= 2 * EDGE + BAR + 32) {
            f.x1 = (int16_t)(f.x1 + x);
            f.y1 = (int16_t)(f.y1 + y);
            size(w, &f);
        }
    }
}

static struct win *under_pointer(void)
{
    unsigned i;
    for (i = 0; i < nwin; i++)
        if (inside(&order[i]->f, px, py))
            return order[i];
    return 0;
}

static uint8_t still;                   /* Symbol gedrueckt, noch nicht gezogen */
static int still_x, still_y;
static void press(int down, uint8_t which)
{
    static struct win *last;            /* letzter Druck auf den Titel */
    struct win *w, *pop = 0;
    uint64_t t;
    unsigned i;
    if (!down) {
        int p = drag ? part(drag, px, py) : H_NONE;
        if (!drag || held != p)
            return;
        if (held == H_CLOSE)
            tell(drag, DE_CLOSE, 0, 0, 0, 0, 0, 0);
        else if (held == H_ZOOM)
            zoom(drag);
        else if (held == H_MINI)
            lower(drag);
        return;
    }
    w = under_pointer();
    moving = 0;
    if (sys && w != sys)
        shut(sys);
    for (i = 0; i < nwin && !pop; i++)
        if (order[i]->flags & DW_POPUP)
            pop = order[i];
    /* das Fenster des Menues entscheidet selbst, was ein Klick darin heisst */
    if (pop && w != pop && (w != pop->owner || part(w, px, py) != H_INSIDE))
        pops();
    if (!w)
        return;
    drag = w;
    held = H_NONE;
    if (w->flags & DW_POPUP) {
        held = H_INSIDE;
        return;
    }
    if (w->flags & DW_SCREEN && !modal(w)) {
        held = H_INSIDE;
        return;
    }
    if (modal(w)) {                     /* gesperrt: der Dialog kommt vor */
        raise(w);
        return;
    }
    if (!w->mini)
        raise(w);
    held = which & 1 ? (uint8_t)part(w, px, py)
                     : part(w, px, py) == H_INSIDE ? H_INSIDE : H_NONE;
    if (held == H_MOVE || held == H_MENU) {
        t = now_us();
        gx = px - w->f.x0;
        gy = py - w->f.y0;
        if (w == last && t - click < set.click_ms * 1000U) {
            if (held == H_MENU)         /* wie bei Windows: schliessen */
                tell(w, DE_CLOSE, 0, 0, 0, 0, 0, 0);
            else if (w->mini)
                raise(w);
            else
                zoom(w);
            held = H_NONE;
            t = 0;
        } else if (held == H_MENU)
            sys_open(w, 0);
        else if (w->mini) {             /* Menue erst beim Loslassen, falls nicht gezogen */
            still = 1;
            still_x = px;
            still_y = py;
        }
        last = w;
        click = t;
        if (w->big || held == H_MENU)
            held = H_NONE;
    } else if (held == H_SIZE) {
        gx = px - (edges & 1 ? w->f.x0 : w->f.x1);
        gy = py - (edges & 2 ? w->f.y0 : w->f.y1);
    }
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

static int faster(int v)
{
    int n = v < 0 ? -v : v;
    return !set.speed || n <= set.near ? v : set.speed == 2 && n > set.far ? 4 * v : 2 * v;
}
static void mouse(const struct nk_input *e);
static void put_pointer(struct win *w, const struct dm_point *p)
{
    struct nk_input e;
    struct rect c = content(w);
    if (front() != w || w->mini || buttons || drag || modal(w))
        return;
    pointer_to(c.x0 + p->x, c.y0 + p->y);
    memset(&e, 0, sizeof e);            /* als haette sich die Maus bewegt */
    e.type = NKIN_MOVE;
    mouse(&e);
}
static uint8_t swapped(uint8_t b)       /* linke und rechte Taste vertauscht? */
{
    return set.swap ? (uint8_t)((b & 4) | (b & 1) << 1 | (b >> 1 & 1)) : b;
}
static void aim(const struct nk_input *e)
{
    if (e->type == NKIN_AT)
        pointer_to((e->m.x * W) >> 15, (e->m.y * H) >> 15);
    else
        pointer_to(px + faster(e->m.x), py + faster(e->m.y));
}
/* was sich am Zeiger geaendert hat, steht schon in px und py */
static void mouse(const struct nk_input *e)
{
    uint8_t now = swapped(e->m.buttons), diff = now ^ buttons;
    struct win *w = 0;

    if (!buttons && now)
        press(1, now);
    if (sys && (now || inside(&sys->f, px, py)))
        sys_to(sys_can(sys->owner, sys_at()) ? sys_at() : -1);
    if (sys && buttons && !now && inside(&sys->f, px, py))
        sys_do(sys_at());
    if (drag && held == H_MOVE && drag->mini) {
        int x = px - gx, y = py - gy;
        if (still && px - still_x < 4 && still_x - px < 4 && py - still_y < 4 &&
            still_y - py < 4)
            ;
        else {
            struct rect was = drag->f;
            still = 0;
            click = 0;
            move(drag, x < 0 ? 0 : x > W - ICW ? W - ICW : x, y < 0 ? 0 : y > H - 40 ? H - 40 : y);
            if (was.x0 != drag->f.x0 || was.y0 != drag->f.y0) {
                into(drag, &drag->f);   /* der Grund hinter ihm ist ein anderer */
                frame(drag);
            }
        }
    } else if (drag && held == H_MOVE)
        move(drag, px - gx, py - gy < 0 ? 0 : py - gy);
    else if (drag && held == H_SIZE)
        pull();
    /* wer sie haelt, bekommt alles, sonst das Fenster unter ihr */
    if (drag && held == H_INSIDE)
        w = drag;
    else if (!drag)
        w = under_pointer();
    if (w && !w->mini && !modal(w) && (held == H_INSIDE || part(w, px, py) == H_INSIDE)) {
        struct rect c = content(w);
        tell(w, DE_MOUSE, px - c.x0, py - c.y0, (uint16_t)e->m.wheel, 0,
             e->mods, now);
    }
    buttons = now;
    if (diff && !now) {
        if (drag && (held == H_MOVE || held == H_SIZE))
            drag->moved = 1;
        if (drag && still && held == H_MOVE && drag->mini)
            sys_open(drag, 0);
        still = 0;
        press(0, 0);
        drag = 0;
        held = H_NONE;
    }
}

static void next(void)                  /* Alt+Tab: je weiter, desto laenger */
{                                       /* nicht benutzt */
    unsigned i, n = 0;
    struct win *r[NWIN], *f = front();
    if (f)
        r[n++] = root(f);
    for (i = 0; i < nwin; i++)
        if (!order[i]->owner && (!f || order[i] != root(f)))
            r[n++] = order[i];
    if (n < 2U - !f)
        return;
    pops();
    tabs = (uint8_t)(tabs + 1U < n ? tabs + 1 : 1);
    raise(r[f ? tabs : 0]);
}

/* gehoert die Taste einem Fenster, das sie immer will? Einmal je Druck */
static int hot_key(const struct nk_input *e)
{
    static uint8_t down;
    const uint8_t which = NKM_SHIFT | NKM_CTRL | NKM_ALT | NKM_ALTGR;
    uint8_t code = e->k.code & 0x7F;
    unsigned i;
    if (down && code == down) {
        if (e->k.up)
            down = 0;
        return 1;
    }
    if (e->k.up || (e->mods & NKM_ALT && (code == 0x3E || code == 0x39) &&
                    !(e->mods & NKM_CTRL)))
        return 0;
    for (i = 0; i < nhot; i++)
        if (hot[i].k.code == code && hot[i].k.mods == (e->mods & which)) {
            down = code;
            tell(hot[i].w, DE_HOT, 0, 0, hot[i].k.id, 0, 0, 0);
            return 1;
        }
    return 0;
}

static void key(const struct nk_input *e)
{
    uint8_t code = e->k.code & 0x7F;
    if (!(e->mods & NKM_ALT))
        tabs = 0;
    if (code == 0x01 && e->mods & (NKM_ALT | NKM_CTRL))
        return;                         /* Sitzungen und Task-Manager: nahm der Kernel */
    if (cover()) {                      /* nur er und seine Dialoge */
        if (focus && !(e->mods & NKM_ALT && code == 0x0F))
            tell(focus, DE_KEY, 0, 0, e->k.key, e->k.code | (e->k.up ? 0x100U : 0), e->mods,
                 buttons);
        return;
    }
    if (e->mods & NKM_ALT && code == 0x0F) {
        if (sys)
            shut(sys);
        if (!e->k.up)
            next();
        return;
    }
    if (sys) {
        sys_key(e);
        return;
    }
    if (moving) {
        moving_key(e);
        return;
    }
    if (hot_key(e) || !focus)
        return;
    if (e->mods & NKM_ALT && code == 0x3E) {
        if (!e->k.up)
            tell(focus, DE_CLOSE, 0, 0, 0, 0, 0, 0);
        return;
    }
    if (e->mods & NKM_ALT && code == 0x39) {
        if (!e->k.up)
            sys_open(focus, 1);
        return;
    }
    tell(focus, DE_KEY, 0, 0, e->k.key, e->k.code | (e->k.up ? 0x100U : 0),
         e->mods, buttons);
}

/* --- Eingaben aufzeichnen und abspielen (DM_JOURNAL, DM_PLAY) ------------------
 * Aufgezeichnet und abgespielt wird an derselben Stelle: das, was der Kernel meldet,
 * ehe es ein Fenster bekommt. */

static struct client *rec, *player;
static struct win *rec_w, *play_w;      /* bekommen die Meldungen */
static uint64_t rec_t, play_t;          /* Zeit der vorigen Eingabe */
static uint32_t rec_top;
static int16_t rec_x, rec_y;
static uint8_t rec_new;                 /* DE_JTOP steht noch aus */
static uint8_t skip;                    /* der Klick, der die Aufnahme beendet */
static struct dm_play play[NPLAY];
static unsigned nplay, iplay;
static uint8_t told;                    /* JR_EMPTY gemeldet */

static uint16_t rec_wait(void)
{
    uint64_t t = now_us(), d = (t - rec_t) >> 3;       /* ohne 64-Bit-Division */
    uint32_t ms = d > 0x800000 ? 0xFFFF : (uint32_t)d / 125;
    rec_t = t;
    return ms > 0xFFFF ? 0xFFFF : (uint16_t)ms;
}
/* wem die naechste Eingabe gilt */
static void rec_for(struct win *w)
{
    struct win *r = w ? root(w) : 0;
    uint32_t k = r ? r->key : 0;
    int16_t x = r ? r->f.x0 : 0, y = r ? r->f.y0 : 0;
    if (!rec_new && k == rec_top && x == rec_x && y == rec_y)
        return;
    rec_new = (uint8_t)!tell(rec_w, DE_JTOP, x, y, (uint16_t)k, k >> 16, 0, 0);
    rec_top = k;
    rec_x = x;
    rec_y = y;
}
static int ours(struct win *w) { return w && root(w)->c == rec; }
static int rec_mouse(const struct nk_input *e)          /* 1 = verbraucht */
{
    uint8_t now = swapped(e->m.buttons);
    struct win *w = drag ? drag : under_pointer();
    if (skip) {
        skip = now != 0;
        return 1;
    }
    if (!rec)
        return 0;
    if (ours(w)) {
        if (buttons || !now)
            return 0;
        skip = 1;
        tell(rec_w, DE_JEND, 0, 0, JR_STOP, 0, 0, 0);
        return 1;
    }
    rec_for(w);
    tell(rec_w, DE_JMOUSE, px, py, rec_wait(), 0, e->mods, now);
    return 0;
}
static int is_break(const struct nk_input *e)
{
    return (e->k.code & 0x7F) == 0x46 && e->mods & NKM_CTRL;
}
static int rec_key(const struct nk_input *e)
{
    uint8_t c = e->k.code & 0x7F;
    if (!rec)
        return 0;
    if (is_break(e)) {
        if (!e->k.up)
            tell(rec_w, DE_JEND, 0, 0, JR_STOP, 0, 0, 0);
        return 1;
    }
    /* Umschalttasten stehen bei jeder Taste dabei; Alt allein kommt beim Loslassen */
    if (e->k.key != NKK_ALT && (e->k.up || c == 0x1D || c == 0x2A || c == 0x36 || c == 0x38))
        return 0;
    if (ours(focus))
        return 0;
    rec_for(focus);
    tell(rec_w, DE_JKEY, rec_wait(), 0, e->k.key, e->k.code, e->mods, 0);
    return 0;
}
static void rec_set(struct win *w, int on)
{
    if (on && rec && rec != w->c)
        tell(w, DE_JEND, 0, 0, JR_BUSY, 0, 0, 0);
    else if (on) {
        rec = w->c;
        rec_w = w;
        rec_t = now_us();
        rec_new = 1;
    } else if (rec == w->c)
        rec = 0;
}

static void play_end(unsigned why)
{
    struct nk_input e;
    if (!player)
        return;
    player = 0;
    nplay = iplay = 0;
    if (buttons) {                      /* nichts bleibt gedrueckt */
        memset(&e, 0, sizeof e);
        e.type = NKIN_MOVE;
        mouse(&e);
    }
    if (why)
        tell(play_w, DE_JEND, 0, 0, why, 0, 0, 0);
}
static int play_set(struct win *w, const struct dm_play *p, unsigned n)
{
    if (player && player != w->c) {
        if (n)
            tell(w, DE_JEND, 0, 0, JR_BUSY, 0, 0, 0);
        return 1;
    }
    if (!n) {
        play_end(0);
        return 1;
    }
    if (!player)
        play_t = now_us();
    memmove(play, play + iplay, (nplay - iplay) * sizeof *play);
    nplay -= iplay;
    iplay = 0;
    if (n > NPLAY - nplay)
        return 0;
    memcpy(play + nplay, p, n * sizeof *p);
    nplay += n;
    player = w->c;
    play_w = w;
    told = 0;
    return 1;
}
static void play_one(const struct dm_play *p)
{
    struct nk_input e;
    struct win *w = focus ? root(focus) : 0;
    int x = p->x, y = p->y;
    unsigned i;
    memset(&e, 0, sizeof e);
    e.mods = p->mods;
    if (p->what == DP_KEY) {
        e.type = NKIN_KEY;
        e.k.key = p->key;
        e.k.code = p->code;
        if (p->key != NKK_ALT)
            key(&e);
        e.k.up = 1;
        e.k.key = p->key == NKK_ALT ? NKK_ALT : 0;
        key(&e);
        return;
    }
    for (i = 0; p->top && i < nwin; i++)
        if (order[i]->key == p->top)
            w = order[i];
    if (p->what == DP_WINDOW && w) {
        x += w->f.x0;
        y += w->f.y0;
    }
    pointer_to(x, y);
    e.type = NKIN_MOVE;
    e.m.buttons = swapped((uint8_t)p->key);     /* mouse tauscht zurueck */
    mouse(&e);
}
/* faellige Eingaben weitergeben; ms bis zur naechsten */
static uint32_t play_step(void)
{
    while (player && shown) {
        const struct dm_play *p = play + iplay;
        struct client *c = focus ? focus->c : 0;
        uint32_t want = iplay < nplay ? p->wait : 0;
        uint64_t t = now_us() - play_t;
        if (c && c != &self && c->busy)
            want += 3000;               /* so lange rechnet es hoechstens */
        if (t < want * 1000ULL)
            return (uint32_t)(want * 1000 - (uint32_t)t) / 1000 + 1;
        if (iplay == nplay) {
            if (!told)
                tell(play_w, DE_JEND, 0, 0, JR_EMPTY, 0, 0, 0);
            told = 1;
            return NK_FOREVER;
        }
        iplay++;
        last_in = play_t = now_us();
        play_one(p);
        report();                       /* DE_SYNC kommt hinter allem anderen an */
        c = focus ? focus->c : 0;
        if (c && c != &self)
            c->busy = (uint8_t)tell(focus, DE_SYNC, 0, 0, 0, 0, 0, 0);
    }
    return NK_FOREVER;
}
static void journal_gone(struct client *c)
{
    if (rec == c)
        rec = 0;
    if (player == c)
        play_end(0);
}

static void input(void)
{
    struct nk_input e[32];
    int32_t n, i;
    while ((n = nk5(NK_READ, NK_U(dsp), NK_U(e), sizeof e, NK_POS, NK_POS)) > 0) {
        last_in = now_us();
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
                if (player) {
                    if (is_break(&e[i]) && !e[i].k.up)
                        play_end(JR_BREAK);
                } else if (!rec_key(&e[i]))
                    key(&e[i]);
                break;
            default:
                if (player)
                    break;
                aim(&e[i]);
                if (!rec_mouse(&e[i]))
                    mouse(&e[i]);
            }
    }
}

/* --- Start und Ende --------------------------------------------------------- */

static const char *env;
static uint32_t env_len;

/* Programm wie in der Befehlszeile: ohne Pfad aus C:\DOS */
static int32_t launch(const char *s, unsigned all)
{
    struct nk_start p;
    char b[128], args[512];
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
    if (kid[nkid] == NK_E_FORMAT && p.args_len + i + 3 <= sizeof args) {
        args[0] = '"';                  /* eins der 6.x: das macht FAPI16W */
        for (k = 0; k < i; k++)
            args[k + 1] = b[k];
        args[++k] = '"';
        for (n = 0; n < p.args_len; n++)
            args[++k] = p.args[n];
        p.name = "C:/DOS/FAPI16W.EXE";
        p.name_len = 18;
        p.args = args;
        p.args_len = k + 1;
        kid[nkid] = nk1(NK_PROC_START, &p);
    }
    if (kid[nkid] >= 0)
        return kid[nkid++];
    else {
        say(b);
        say(": startet nicht\n");
    }
    return -1;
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
    static const struct card *const all[] = {
        &card_linear, &card_mga, &card_s3, &card_trio, &card_cl, &card_vmw,
        &card_vmw0, &card_bochs
    };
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

/* Bildschirmschoner: wie lange noch, ms */
static int32_t saver = -1;
static uint32_t idle(void)
{
    char b[sizeof set.saver + 4];
    uint64_t t;
    unsigned n;
    if (!set.saver_s || !*set.saver || !shown || saver >= 0 || nkid == NKID)
        return NK_FOREVER;
    t = now_us() - last_in;
    if (t < set.saver_s * 1000000ULL)
        return (uint32_t)((set.saver_s * 1000000ULL - t) / 1000) + 1;
    n = len(set.saver);
    memcpy(b, set.saver, n);
    memcpy(b + n, " /s", 3);
    pops();
    if (sys)
        shut(sys);
    saver = launch(b, n + 3);
    last_in = now_us();
    return NK_FOREVER;
}

static void run(void)
{
    int32_t h[2 + NKID + NCLI];
    struct client *who[2 + NKID + NCLI];
    unsigned i, n, turn = 0, late, was = 0;
    uint32_t ms;
    int32_t r;

    for (;;) {
        if (ending)
            end_check();
        ms = idle();
        if (player) {
            uint32_t t = play_step();
            ms = t < ms ? t : ms;
        }
        report();
        if (was != (unsigned)quiet()) {
            was = !was;
            if (card->cursor)
                card->curpos(px, py, !was);
            else
                pointer_off();
        }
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
        if (late)
            ms = 50;
        if (card->flush) {
            uint32_t t = card->flush(shown);
            ms = t < ms ? t : ms;
        }
        r = nk4(NK_WAIT, h, n, NKW_ANY, ms);
        if (r < 0 && r != NK_E_TIMEOUT)
            return;
        input();
        if (r == 1)
            welcome();
        else if (r > 1 && r < 2 + (int32_t)nkid) {
            if (kid[r - 2] == saver) {
                saver = -1;
                last_in = now_us();
            }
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
    int w = 0, h = 0, bits = 0, r;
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
    if (w)
        r = begin(w, h, bits);
    else if ((r = begin(1024, 768, 0)) < 0 && (r = begin(800, 600, 0)) < 0)
        r = begin(640, 480, 0);         /* wenig Speicher, kleine Karte */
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
    setup_read(&set);
    mix();
    wall();
    last_in = now_us();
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
