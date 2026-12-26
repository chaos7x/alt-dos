/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Konsolen: je Sitzung ein Textbild, Tasten und Strg+C
 *
 * Aufteilung wie in der 6.x: Zeile 0 Titel, dann die Ausgabe, unten der
 * Status. Ein Programm kann das ganze Bild seiner Sitzung bekommen (EDIT);
 * die Ausgabe laeuft darunter weiter und kommt danach zurueck. Auf der Karte
 * ist immer eine Sitzung, die anderen laufen in ihr Bild im Speicher.
 *
 * Hier steht nur, was bei jeder Ausgabe und jeder Taste gebraucht wird, damit
 * sie keinen Prozesswechsel kosten. Titel, Statuszeile und die Liste der
 * Sitzungen macht der Konsolendienst (prog/conhost.c); faellt er aus,
 * laufen die Sitzungen weiter, auch das Umschalten.
 *
 * Geschrieben wird in ein Schattenbild; der Bildspeicher wird nie gelesen
 * (Lesen ist auf ISA- und PCI-Karten teuer). Mit gesperrten Interrupts
 * laeuft nur das Schattenbild, Zeile fuer Zeile; das Kopieren auf die Karte
 * ist langsam und bleibt unterbrechbar. Es kopiert immer nur einer, wer
 * dazukommt, laesst ihm seine Zeilen da: Ausgeben wartet nie, geht also in
 * jedem Zusammenhang. */
#include "proc.h"
#include "fs.h"
#include "fb.h"

#define COLS     80
#define ROWS     25
#define RING     64                     /* Tasten im Voraus */
#define A_BAR    0x1F                   /* weiss auf blau */
#define A_TEXT   0x07
#define A_PANIC  0x4F

struct screen {
    uint16_t *cell;
    uint8_t rows, top;                  /* erste Zeile auf der Karte */
    uint8_t row, col, hidden;           /* Cursor */
};

/* Eine Sitzung: Bild, Tasten, Strg+C. Sie lebt, solange ein Prozess zu ihr
 * gehoert; wer danach noch ein Handle hat, schreibt ins Leere und liest das
 * Ende. Alles hier gilt mit gesperrten Interrupts. */
struct console {
    struct kobj k;                      /* muss vorn stehen */
    struct waitobj ready;               /* gesetzt, solange Tasten da sind */
    struct list all;                    /* nach nr; next 0: nicht drin */
    struct list breaks;                 /* struct ksync.brk */
    struct screen normal, full, *act;   /* full.cell: eine Seite */
    const void *full_owner;
    uint32_t id, shown;                 /* shown: wann zuletzt vorn */
    uint32_t procs;
    uint8_t nr, to_front, closed;
    uint8_t head, tail;
    uint16_t ring[RING];
    char title[NK_TITLE];
};
static struct list sessions;
static uint16_t shadow[COLS * (ROWS - 2)];
struct console cons_first = {           /* die erste, sie bleibt immer */
    .k = { .refs = 1, .kind = KO_CONSOLE, .wo = &cons_first.ready },
    .ready = { .type = WO_MANUAL, .waiters = { &cons_first.ready.waiters,
                                               &cons_first.ready.waiters } },
    .all = { &sessions, &sessions }, .breaks = { &cons_first.breaks,
                                                 &cons_first.breaks },
    .normal = { shadow, ROWS - 2, 1, 0, 0, 0 },
    .act = &cons_first.normal, .id = 1, .nr = 1, .procs = 1, .title = "CMD",
};
static struct list sessions = { &cons_first.all, &cons_first.all };
static struct console *front = &cons_first;     /* auf der Karte */
static uint32_t last_id = 1, last_shown;
static uint16_t bar[2][COLS];           /* Titel und Status */

/* Bildschirm und Systemtasten fuer den Konsolendienst (prog/conhost.c) */
static struct waitobj screen_ev = { .type = WO_MANUAL,
                      .waiters = { &screen_ev.waiters, &screen_ev.waiters } };
struct kobj screen = { .refs = 1, .kind = KO_SCREEN, .wo = &screen_ev };
static uint32_t events;

static volatile uint16_t *vid;          /* Textbild der VGA */
static uint8_t fb;                      /* statt dessen Punkte (fb.c) */
static uint8_t attr = A_TEXT;
static uint32_t dirty;                  /* zu kopierende Zeilen der Karte */
static uint8_t painting;                /* jemand kopiert gerade */
static uint8_t frozen;                  /* nach cons_panic */

#define ALL ((1UL << ROWS) - 1)

static void clear_row(struct screen *s, unsigned r)
{
    unsigned x;
    for (x = 0; x < COLS; x++)
        s->cell[r * COLS + x] = A_TEXT << 8 | ' ';
}

static void flush(void)
{
    uint32_t f = hal_irq_save();
    const struct screen *s;

    if ((!vid && !fb) || (painting && !frozen))
        goto out;
    painting = 1;
    while (dirty) {
        unsigned l = (unsigned)__builtin_ctzl(dirty), x;
        volatile uint16_t *p = vid + l * COLS;
        const uint16_t *c = bar[l != 0];
        s = front->act;
        if (l >= s->top && l < (unsigned)s->top + s->rows)
            c = s->cell + (l - s->top) * COLS;
        dirty &= dirty - 1;
        hal_irq_restore(f);             /* aendert sich die Zeile jetzt, */
        if (fb)                         /* kommt sie noch einmal dran */
            fb_row(l, c);
        else
            for (x = 0; x < COLS; x++)
                p[x] = c[x];
        hal_irq_save();
    }
    painting = 0;
    s = front->act;
    (fb ? fb_cursor : hal_cursor)(
        s->hidden ? ROWS * COLS :       /* hinter dem Bild */
        (unsigned)(s->row + s->top) * COLS +
        (s->col < COLS ? s->col : COLS - 1));
out:
    hal_irq_restore(f);
}

static void event(uint32_t e)           /* Interrupts aus */
{
    events |= e;
    event_set(&screen_ev);
}

__init void cons_init(const struct bootinfo *bi)
{
    static const char t[] = " AT-DOS " ATDOS_VER "  -  Kernel-Versuch, 32 Bit";
    unsigned r;
    if (bi->vid_type == VID_TEXT && bi->vid_width == COLS &&
        bi->vid_height == ROWS && !bi->vid_addr_hi)
        vid = hal_p2v(bi->vid_addr_lo);
    else if (bi->vid_type == VID_LINEAR)
        fb = (uint8_t)fb_init(bi, COLS, ROWS);
    for (r = 0; r < ROWS - 2; r++)
        clear_row(&cons_first.normal, r);
    for (r = 0; r < COLS; r++) {
        bar[0][r] = A_BAR << 8 | (r < sizeof t - 1 ? (uint8_t)t[r] : ' ');
        bar[1][r] = A_BAR << 8 | ' ';
    }
    dirty = ALL;
    flush();
}

__init void cons_cache(void)            /* nach pmem_init */
{
    if (fb_cache()) {
        dirty = ALL;
        flush();
    }
}

void cons_attr(uint8_t a) { attr = a ? a : A_TEXT; }

void cons_panic(void)
{
    attr = A_PANIC;
    front = &cons_first;
    front->act = &front->normal;
    dirty = ALL;
    frozen = 1;
}

/* --- Sitzungen ---------------------------------------------------------- */

static void show(struct console *c)     /* Interrupts aus */
{
    if (frozen || c == front)
        return;
    front = c;
    if (c->all.next)
        c->shown = ++last_shown;
    dirty = ALL;
    event(NKE_CHANGED);
}

static struct console *latest(void)     /* die zuletzt gezeigte */
{
    struct console *c, *best = &cons_first;
    struct list *l;
    for (l = sessions.next; l != &sessions; l = l->next) {
        c = list_entry(l, struct console, all);
        if (c->shown > best->shown)
            best = c;
    }
    return best;
}

struct console *cons_new(int to_front)
{
    struct console *c = kmalloc(sizeof *c);
    uint32_t pg = c ? page_alloc() : NOPAGE;
    unsigned r;

    if (pg == NOPAGE) {
        kfree(c);
        return 0;
    }
    memset(c, 0, sizeof *c);
    c->k.refs = 1;
    c->k.kind = KO_CONSOLE;
    c->k.wo = &c->ready;
    event_init(&c->ready, WO_MANUAL, 0);
    list_init(&c->breaks);
    c->normal.cell = hal_p2v(pg);
    c->normal.rows = ROWS - 2;
    c->normal.top = 1;
    c->act = &c->normal;
    c->to_front = to_front && current->proc->con == front;
    for (r = 0; r < ROWS - 2; r++)
        clear_row(&c->normal, r);
    return c;
}

void cons_free(struct console *c)       /* letzter Verweis */
{
    uint32_t f = hal_irq_save();
    while (!list_empty(&c->breaks)) {
        struct list *l = c->breaks.next;
        list_del(l);
        list_init(l);                   /* bleibt ein Strg+C-Ereignis */
    }
    if (front == c)
        show(latest());
    hal_irq_restore(f);
    flush();                            /* wer noch aus der Seite malt, malt */
    page_free(hal_v2p(c->normal.cell)); /* die Zeile gleich noch einmal */
    kfree(c);
}

/* Titel aus dem Programmnamen (UTF-8), gross wie in der 6.x */
static void name_title(struct console *c, const char *name)
{
    uint32_t n = strlen(name), i = 0;
    while (n && i < NK_TITLE - 1)
        c->title[i++] = (char)(uni_cp437(uni_up(utf8_get(&name, &n))) ?: '?');
    c->title[i] = 0;
}

/* Prozess gehoert ab jetzt dazu; mit dem ersten entsteht die Sitzung und
 * bekommt die kleinste freie Nummer */
int cons_attach(struct console *c, const char *name)
{
    uint32_t f = hal_irq_save();
    struct list *l;
    int r = 0;

    if (c->closed)
        r = NK_E_NOTFOUND;
    else if (!c->procs) {
        for (l = sessions.next, c->nr = 1; l != &sessions &&
             list_entry(l, struct console, all)->nr == c->nr; l = l->next)
            c->nr++;
        if (!c->nr)
            r = NK_E_NOMEM;             /* 255 sind genug */
        else {
            list_add_tail(l, &c->all);
            c->id = ++last_id;
            if (!*c->title)
                name_title(c, name);
            if (c->to_front)
                show(c);
            event(NKE_CHANGED);
        }
    }
    if (!r) {
        c->procs++;
        c->k.refs++;
    }
    hal_irq_restore(f);
    flush();
    return r;
}

void cons_detach(struct console *c, const void *owner)
{
    uint32_t f;
    cons_full(c, owner, 0);
    f = hal_irq_save();
    if (!--c->procs) {
        c->closed = 1;
        list_del(&c->all);
        c->all.next = 0;
        event_set(&c->ready);           /* Leser bekommen das Ende */
        if (front == c)
            show(latest());
        event(NKE_CHANGED);
    }
    hal_irq_restore(f);
    flush();
    kobj_put(&c->k);
}

/* Alt+Esc: die naechste (dir 1) oder vorige Nummer */
void cons_next(int dir)
{
    uint32_t f = hal_irq_save();
    struct console *c = front->all.next ? front : latest();
    struct list *l = dir > 0 ? c->all.next : c->all.prev;
    if (l == &sessions)
        l = dir > 0 ? l->next : l->prev;
    show(front == c ? list_entry(l, struct console, all) : c);
    hal_irq_restore(f);
    flush();
}

void cons_list_key(void) { event(NKE_LIST); }

static struct console *find(uint32_t id, int next)      /* Interrupts aus */
{
    struct console *c;
    struct list *l;
    for (l = sessions.next; l != &sessions; l = l->next) {
        c = list_entry(l, struct console, all);
        if (next ? c->nr > id : c->id == id)
            return c;
    }
    return 0;
}

int cons_session(uint32_t nr, struct nk_session *s)
{
    uint32_t f = hal_irq_save();
    struct console *c = find(nr, 1);
    if (c) {
        s->id = c->id;
        s->nr = c->nr;
        s->flags = c == front ? NKC_FRONT : 0;
        memcpy(s->title, c->title, sizeof s->title);
    }
    hal_irq_restore(f);
    return c ? 0 : NK_E_NOTFOUND;
}

/* c: eine bestimmte, sonst die Sitzung id */
int cons_show(struct console *c, uint32_t id)
{
    uint32_t f = hal_irq_save();
    if (!c)
        c = find(id, 0);
    if (c)
        show(c);
    hal_irq_restore(f);
    flush();
    return c ? 0 : NK_E_NOTFOUND;
}

int cons_kill(uint32_t id)
{
    uint32_t f = hal_irq_save();
    struct console *c = find(id, 0);
    if (c)
        proc_end_session(c);
    hal_irq_restore(f);
    return c ? 0 : NK_E_NOTFOUND;
}

void cons_bar(unsigned i, const uint16_t *c)
{
    uint32_t f = hal_irq_save();
    memcpy(bar[i], c, sizeof bar[i]);
    if (!frozen && front->act == &front->normal)
        dirty |= 1UL << (i ? ROWS - 1 : 0);
    hal_irq_restore(f);
    flush();
}

uint32_t cons_events(void)
{
    uint32_t f = hal_irq_save(), e = events;
    events = 0;
    event_reset(&screen_ev);
    hal_irq_restore(f);
    return e;
}

uint32_t cons_nr(const struct console *c) { return c ? c->nr : 0; }

/* --- Tasten ------------------------------------------------------------- */

void cons_key(uint16_t k)               /* [I] an die Sitzung vorn */
{
    struct console *c = front;
    uint8_t n = (uint8_t)((c->head + 1) % RING);
    if (n == c->tail)
        return;                         /* voll: Taste verfaellt */
    c->ring[c->head] = k;
    c->head = n;
    event_set(&c->ready);
}

/* [I] Strg+C: an das zuletzt angelegte Ereignis der Sitzung vorn. Hat keins
 * ihrer Programme eins, endet sie (START EDIT und Aehnliches). */
void cons_break(void)
{
    if (!list_empty(&front->breaks))
        event_set(&list_entry(front->breaks.prev, struct ksync, brk)->m.o);
    else if (front != &cons_first)      /* keiner da, der es behandelt */
        proc_end_session(front);
}

void cons_add_break(struct console *c, struct ksync *s)
{
    uint32_t f = hal_irq_save();
    list_add_tail(&c->breaks, &s->brk);
    hal_irq_restore(f);
}

/* wartet nicht; -1: geschlossen und leer */
int32_t cons_read(struct console *c, uint16_t *d, uint32_t n)
{
    uint32_t f = hal_irq_save(), i;
    int32_t r;
    for (i = 0; i < n && c->tail != c->head; i++) {
        d[i] = c->ring[c->tail];
        c->tail = (uint8_t)((c->tail + 1) % RING);
    }
    r = !i && c->closed ? -1 : (int32_t)i;
    if (c->tail == c->head && !c->closed)
        event_reset(&c->ready);
    hal_irq_restore(f);
    return r;
}
struct waitobj *cons_ready(struct console *c) { return &c->ready; }

/* --- Bild fuer Programme (NK_CON_*) ------------------------------------- */

int cons_full(struct console *c, const void *owner, int on)
{
    uint32_t f, pg = on && c->full_owner != owner ? page_alloc() : 0;
    const struct screen *vorher;
    uint16_t *alt = 0;
    int r = 0;

    if (pg == NOPAGE)
        return NK_E_NOMEM;
    f = hal_irq_save();
    vorher = c->act;
    if (pg && c->full_owner)
        r = NK_E_BUSY;
    else if (pg) {
        c->full.cell = hal_p2v(pg);
        c->full.rows = ROWS;
        for (pg = 0; pg < ROWS; pg++)
            clear_row(&c->full, pg);
        c->full.row = c->full.col = c->full.hidden = 0;
        pg = 0;
        c->full_owner = owner;
        c->act = &c->full;
    } else if (!on && c->full_owner == owner) {
        alt = c->full.cell;
        c->full_owner = 0;
        c->act = &c->normal;
    }
    if (c == front && c->act != vorher)
        dirty = ALL;                    /* nicht bei jedem Programmende */
    hal_irq_restore(f);
    if (pg)
        page_free(pg);
    flush();
    if (alt)
        page_free(hal_v2p(alt));
    return r;
}

void cons_info(struct console *c, struct nk_coninfo *i)
{
    uint32_t f = hal_irq_save();
    i->cols = COLS;
    i->rows = c->act->rows;
    i->row = c->act->row;
    i->col = c->act->col;
    i->flags = (c->act == &c->full ? NKC_FULL : 0) |
               (c->act->hidden ? NKC_HIDDEN : 0) |
               (c == front ? NKC_FRONT : 0);
    i->mods = c == front ? kbd_mods() : 0;
    memcpy(i->title, c->title, sizeof i->title);
    hal_irq_restore(f);
}

void cons_title(struct console *c, const char *t)
{
    uint32_t f = hal_irq_save();
    if (*t)
        ksnprintf(c->title, sizeof c->title, "%s", t);
    else
        name_title(c, current->proc->name);
    event(NKE_CHANGED);
    hal_irq_restore(f);
}

void cons_cursor(struct console *c, uint32_t row, uint32_t col, int hidden)
{
    uint32_t f = hal_irq_save();
    if (row < c->act->rows && col < COLS) {
        c->act->row = (uint8_t)row;
        c->act->col = (uint8_t)col;
    }
    c->act->hidden = (uint8_t)hidden;
    hal_irq_restore(f);
    if (c == front)
        flush();
}

/* n Zellen ab pos (Zeile * Spalten + Spalte); was nicht passt, faellt weg.
 * Der Rufer zeigt mit cons_flush, wenn alles da ist. */
void cons_cells(struct console *c, uint32_t pos, const uint16_t *z, uint32_t n)
{
    uint32_t f = hal_irq_save(), i;
    for (i = 0; i < n && pos + i < (uint32_t)c->act->rows * COLS; i++) {
        c->act->cell[pos + i] = z[i];
        if (c == front)
            dirty |= 1UL << (c->act->top + (pos + i) / COLS);
    }
    hal_irq_restore(f);
}
void cons_flush(void) { flush(); }

static void put(struct console *k, const char *s, size_t n, int prog)
{
    while (n) {                         /* je Durchgang hoechstens 1 Zeile */
        uint32_t f = hal_irq_save(), d = 0;
        struct screen *c = prog ? k->act : &k->normal;
        const char *from = s;
        int ende = 0;

        while (n && !ende) {
            if (*s == '\b' || *s == '\r') {
                c->col = *s == '\r' ? 0 : c->col ? c->col - 1 : 0;
                s++, n--;
                continue;
            }
            if (*s == '\f') {           /* Bild loeschen */
                for (c->row = c->rows; c->row--;)
                    clear_row(c, c->row);
                c->row = c->col = 0;
                d = (1UL << c->rows) - 1;
                s++, n--;
                continue;
            }
            if (*s == '\t' && c->col < COLS) {
                d |= 1UL << c->row;
                do
                    c->cell[c->row * COLS + c->col++] =
                        (uint16_t)(attr << 8 | ' ');
                while (c->col & 7);
                s++, n--;
                continue;
            }
            if (*s == '\n' || c->col == COLS) {
                ende = 1;
                c->col = 0;
                if (++c->row == c->rows) {
                    c->row--;
                    memmove(c->cell, c->cell + COLS, c->row * COLS * 2);
                    clear_row(c, c->row);
                    d = (1UL << c->rows) - 1;
                }
                if (*s == '\n') {
                    s++, n--;
                    continue;
                }
            }
            c->cell[c->row * COLS + c->col++] =
                (uint16_t)(attr << 8 | (uint8_t)*s);
            d |= 1UL << c->row;
            s++, n--;
        }
        if (k == front && c == k->act)
            dirty |= d << c->top;
        hal_debug_write(from, (uint32_t)(s - from));
        hal_irq_restore(f);
    }
    flush();
}

/* Meldungen des Kernels: in die Sitzung des Programms, das gerade laeuft,
 * und in die erste, denn eine andere schliesst sich nach einem Absturz */
void cons_write(const char *s, size_t n)
{
    struct process *p = current && !frozen ? current->proc : 0;
    if (p && p->con && p->con != &cons_first)
        put(p->con, s, n, 0);
    put(&cons_first, s, n, 0);
}
void cons_print(struct console *c, const char *s, size_t n) { put(c, s, n, 1); }
