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
#include "drivers/mouse.h"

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
struct view;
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
    uint8_t hidden;                     /* NKC_VIEW: nie auf der Karte */
    struct view *view;
    uint8_t head, tail;
    uint8_t guest;                      /* sonst im Fenster, solange image */
    uint8_t image;                      /* zeigt Punkte (NK_CON_IMAGE) */
    uint8_t raw;                        /* NKC_RAW 1, dazu NKC_MOUSE 2 */
    uint16_t ring[RING];
    char title[NK_TITLE];
};
/* Bildschirm und Tastatur einer Konsole im Fenster */
struct view {
    struct kobj k;                      /* muss vorn stehen */
    struct waitobj ev;
    struct console *c;
    uint32_t dirty;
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

/* Anzeigedienst (display.c): vor seiner Sitzung steht sein Bild. ASK: soll es
 * bekommen, sobald hier niemand mehr malt; BACK: soll es abgeben */
static struct console *gfx;
static enum { OWN_NONE, OWN_ASK, OWN_FULL, OWN_BACK } own;

/* Punkte eines Programms (NK_CON_IMAGE). pic: sie stehen auf der Karte; pics zaehlt,
 * wie oft sie verschwanden */
static struct picture {
    struct hal_vga text;                /* der Textmodus, solange pic */
    struct nk_vga now;
    uint32_t colour[256];
    uint8_t line[800];
} *img;                                 /* eine Seite, dahinter der Zeichensatz */
_Static_assert(sizeof(struct picture) <= PAGE_SIZE, "eine Seite");
#define IMG_FONT    ((uint8_t *)img + PAGE_SIZE)
static uint8_t pic;
static uint32_t pics;

static void pic_off(void)               /* wer malen darf */
{
    if (!pic)
        return;
    if (pic == NKCI_VGA)
        hal_vga_restore(&img->text, IMG_FONT);
    else
        fb_forget();
    pic = 0;
    pics++;
    dirty = (1UL << ROWS) - 1;
}

#define ALL ((1UL << ROWS) - 1)

static void clear_row(struct screen *s, unsigned r)
{
    unsigned x;
    for (x = 0; x < COLS; x++)
        s->cell[r * COLS + x] = A_TEXT << 8 | ' ';
}

/* Zeilen, gezaehlt im Bild der Sitzung, sind neu. Interrupts aus */
static void mark(struct console *c, uint32_t rows)
{
    if (c == front)
        dirty |= rows << c->act->top;
    if (c->view) {
        c->view->dirty |= rows;
        event_set(&c->view->ev);
    }
}

static void flush(void)
{
    uint32_t f = hal_irq_save();
    const struct screen *s;

    if ((!vid && !fb) || ((painting || own >= OWN_FULL) && !frozen))
        goto out;
    painting = 1;
    if (pic && (!front->image || own != OWN_NONE))
        pic_off();
    while (dirty && !front->image && (own == OWN_NONE || frozen)) {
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
    if (own == OWN_ASK && !frozen) {
        own = OWN_FULL;
        disp_show(1);
        goto out;
    }
    if (front->image)
        goto out;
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
    front->image = 0;
    dirty = ALL;
    if (own != OWN_NONE)
        fb_forget();
    frozen = 1;
}

/* --- Anzeigedienst ------------------------------------------------------ */

static void turn(void)                  /* Interrupts aus, flush folgt */
{
    if (gfx && front == gfx) {
        if (own == OWN_BACK) {
            own = OWN_FULL;
            disp_show(1);
        } else if (own == OWN_NONE)
            own = OWN_ASK;
    } else if (own == OWN_ASK)
        own = OWN_NONE;
    else if (own == OWN_FULL) {
        own = OWN_BACK;
        disp_show(0);
    }
}

/* Der Dienst hat die Karte aus der Hand gegeben oder antwortet nicht. [I] */
void cons_hidden(void)
{
    uint32_t f = hal_irq_save();
    if (own == OWN_BACK)
        own = OWN_NONE;
    if (own == OWN_NONE) {
        pics++;
        fb_forget();
        dirty = ALL;
    }
    hal_irq_restore(f);
    flush();
}

/* Sitzung c zeigt ab jetzt das Bild des Anzeigedienstes, 0 = keine mehr */
int cons_gfx(struct console *c)
{
    uint32_t f = hal_irq_save();
    int r = 0;
    if (c && (gfx || c->hidden))
        r = NK_E_BUSY;
    else {
        gfx = c;
        if (!c && own != OWN_NONE) {
            own = OWN_NONE;
            fb_forget();
            dirty = ALL;
        }
        turn();
    }
    hal_irq_restore(f);
    flush();
    return r;
}

/* Der Rechner haelt gleich an: der Anzeigedienst gibt die Karte ab und bekommt
 * sie nicht wieder */
void cons_gfx_end(void)
{
    uint32_t f = hal_irq_save();
    gfx = 0;
    turn();
    hal_irq_restore(f);
}

uint8_t mouse_there;
static int raw_to(struct console *c, uint16_t k, uint16_t code);

/* 1 = Tasten und Maus gehoeren dem Anzeigedienst. [I] */
int cons_gfx_front(void) { return own == OWN_FULL && !frozen; }

/* Maus fuer eine Konsole mit NKC_MOUSE. Aufeinander folgende Wege werden ein
 * Satz, damit die Tasten Platz behalten. [I] */
static void mouse_raw(struct console *c, uint8_t buttons, int x, int y, int wheel, int at)
{
    static int lx, ly;
    static uint8_t was;
    uint16_t code;
    unsigned fresh = (c->head + RING - c->tail) % RING, p = (c->head + RING - 2U) % RING;
    if (at) {                           /* Stellen: 640 x 400 Schritte */
        int nx = x * 640 >> 15, ny = y * 400 >> 15;
        x = nx - lx;
        y = ny - ly;
    }
    x = x < -127 ? -127 : x > 127 ? 127 : x;
    y = y < -127 ? -127 : y > 127 ? 127 : y;
    code = (uint16_t)(NKC_M_IS | (buttons & 7) << 12 | (wheel & 15) << 8);
    if (fresh && !(wheel & 15) && c->ring[(p + 1) % RING] == code) {
        int ox = (int8_t)c->ring[p] + x, oy = (int8_t)(c->ring[p] >> 8) + y;
        if (ox >= -127 && ox <= 127 && oy >= -127 && oy <= 127) {
            c->ring[p] = (uint16_t)((ox & 0xFF) | (oy & 0xFF) << 8);
            goto da;
        }
    }
    if (fresh > RING / 2 && was == (buttons & 7))
        return;
    was = buttons & 7;
    raw_to(c, (uint16_t)((x & 0xFF) | (y & 0xFF) << 8), code);
da:
    if (at) {                           /* was fehlt, kommt mit dem naechsten */
        lx += x;
        ly += y;
    }
}

/* Maus: einen Zeiger hat nur der Anzeigedienst. at: x, y sind 0-7FFFh. [I] */
void mouse_event(uint8_t buttons, int x, int y, int wheel, int at)
{
    uint32_t f = hal_irq_save();
    if (cons_gfx_front()) {
        struct nk_input e;
        e.type = at ? NKIN_AT : NKIN_MOVE;
        e.mods = (uint8_t)kbd_mods();
        e.m.buttons = buttons;
        e.m.wheel = (int8_t)wheel;
        e.m.x = (int16_t)x;
        e.m.y = (int16_t)y;
        disp_input(&e);
    } else if (front->raw & 2)
        mouse_raw(front, buttons, x, y, wheel, at);
    hal_irq_restore(f);
}

/* Solange malt niemand Text: Umbau der Karte. [T] */
void cons_hold(void)
{
    for (;;) {
        uint32_t f = hal_irq_save();
        int ok = !painting;
        if (ok)
            painting = 1;
        hal_irq_restore(f);
        if (ok) {
            pic_off();
            return;
        }
        thread_sleep(1);
    }
}
void cons_release(int points)           /* 1: Text jetzt ueber fb.c */
{
    uint32_t f = hal_irq_save();
    fb = (uint8_t)points;
    dirty = ALL;
    painting = 0;
    hal_irq_restore(f);
    flush();
}

/* --- Sitzungen ---------------------------------------------------------- */

static void show(struct console *c)     /* Interrupts aus */
{
    if (frozen || c == front)
        return;
    front = c;
    pics++;
    if (c->all.next)
        c->shown = ++last_shown;
    dirty = ALL;
    turn();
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

struct console *cons_new(uint32_t kind)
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
    c->hidden = kind == NKC_VIEW;
    c->normal.rows = c->hidden ? ROWS : ROWS - 2;
    c->normal.top = !c->hidden;
    c->act = &c->normal;
    /* ein Dienst ohne eigene hat etwas zu sagen, stoert aber kein Grafikbild */
    c->to_front = kind == NKC_NEWFRONT && (current->proc->con ? current->proc->con == front
                                                              : front != gfx);
    for (r = 0; r < c->normal.rows; r++)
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

/* In die Liste der Sitzungen, mit der kleinsten freien Nummer. Interrupts aus */
static int enlist(struct console *c)
{
    struct list *l;
    for (l = sessions.next, c->nr = 1; l != &sessions &&
         list_entry(l, struct console, all)->nr == c->nr; l = l->next)
        c->nr++;
    if (!c->nr)
        return 0;
    list_add_tail(l, &c->all);
    c->id = ++last_id;
    return 1;
}

/* Prozess gehoert ab jetzt dazu; mit dem ersten entsteht die Sitzung und
 * bekommt die kleinste freie Nummer */
int cons_attach(struct console *c, const char *name)
{
    uint32_t f = hal_irq_save();
    int r = 0;

    if (c->closed)
        r = NK_E_NOTFOUND;
    else if (!c->procs && c->hidden) {
        if (!*c->title)
            name_title(c, name);
    } else if (!c->procs) {
        if (!enlist(c))
            r = NK_E_NOMEM;             /* 255 sind genug */
        else {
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
    cons_full(c, owner, 0, 0);
    f = hal_irq_save();
    if (!--c->procs) {
        c->closed = 1;
        mark(c, 0);
        if (!c->hidden)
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

void cons_sys_key(uint32_t e) { event(e); }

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

static int raw_to(struct console *c, uint16_t k, uint16_t code)
{
    unsigned n = c->raw ? 2 : 1;
    if ((c->tail + RING - 1U - c->head) % RING < n)
        return 0;                       /* voll: Taste verfaellt */
    c->ring[c->head] = k;
    if (n == 2)
        c->ring[(c->head + 1U) % RING] = code;
    c->head = (uint8_t)((c->head + n) % RING);
    event_set(&c->ready);
    return 1;
}
static int key_to(struct console *c, uint16_t k) { return raw_to(c, k, 0); }
void cons_key(uint16_t k) { key_to(front, k); }     /* [I] an die vorn */
int  cons_raw(void) { return front->raw; }
void cons_rawkey(uint16_t k, uint16_t code) { raw_to(front, k, code); }

/* [I] Strg+C: an das zuletzt angelegte Ereignis der Sitzung vorn. Hat keins
 * ihrer Programme eins, endet sie (START EDIT und Aehnliches). */
static void break_to(struct console *c)
{
    if (!list_empty(&c->breaks))
        event_set(&list_entry(c->breaks.prev, struct ksync, brk)->m.o);
    else if (c != &cons_first)          /* keiner da, der es behandelt */
        proc_end_session(c);
}
void cons_break(void) { break_to(front); }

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

/* Mit dem Text wieder zurueck in sein Fenster. Interrupts aus */
static void unguest(struct console *c)
{
    if (!c->guest)
        return;
    c->guest = 0;
    c->hidden = 1;
    list_del(&c->all);
    c->all.next = 0;
    if (front == c)
        show(latest());
    event(NKE_CHANGED);
}

/* Niemand zeigt mehr Punkte: die 12 KB zurueck. [T] */
static void pic_free(void)
{
    struct picture *p;
    unsigned i;
    cons_hold();
    p = front->image ? 0 : img;
    if (p)
        img = 0;
    cons_release(fb);
    for (i = 0; p && i < 3; i++)
        page_free(hal_v2p(p) + i * PAGE_SIZE);
}

int cons_full(struct console *c, const void *owner, int on, int raw)
{
    uint32_t f, pg = on && c->full_owner != owner ? page_alloc() : 0;
    const struct screen *vorher;
    uint16_t *alt = 0;
    int r = 0, points = 0;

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
        points = c->image;
        c->image = 0;
        unguest(c);
        c->act = &c->normal;
    }
    if (c->full_owner == (on ? owner : 0) && c->raw && raw)
        c->raw = (uint8_t)raw;
    else if (c->full_owner == (on ? owner : 0) && c->raw != raw) {
        c->raw = (uint8_t)raw;          /* halbe Paare soll keiner lesen */
        c->tail = c->head;
        if (!c->closed)
            event_reset(&c->ready);
    }
    if (c->act != vorher)               /* nicht bei jedem Programmende */
        mark(c, c->hidden || c->act == &c->full ? ALL : ALL >> 2);
    if (c == front && c->act != vorher)
        dirty = ALL;
    hal_irq_restore(f);
    if (pg)
        page_free(pg);
    flush();
    if (alt)
        page_free(hal_v2p(alt));
    if (points)
        pic_free();
    return r;
}

static int pic_open(void)
{
    uint32_t p;
    if (!img && (p = page_alloc_run(3)) != NOPAGE)
        img = hal_p2v(p);
    return img != 0;
}

/* Punkte fuer c, im ist geprueft; 0 = zurueck zum Text. [T] */
int32_t cons_image(struct console *c, const void *owner, const struct nk_picture *im)
{
    uint32_t f = hal_irq_save(), i;
    int32_t r = 0;

    if (c->full_owner != owner) {
        hal_irq_restore(f);
        return im ? NK_E_ARG : 0;
    }
    if (!im) {
        i = c->image;
        c->image = 0;
        unguest(c);
        hal_irq_restore(f);
        if (i)
            pic_free();
        return 0;
    }
    if (!c->image && c->hidden && c->view && enlist(c)) {
        c->hidden = 0;                  /* aus dem Fenster ins ganze Bild */
        c->guest = 1;
        c->image = 1;
        show(c);
        hal_irq_restore(f);
        flush();
        return 0;                       /* der Anzeigedienst gibt gleich ab */
    }
    c->image = 1;
    if (c == front && own == OWN_NONE && !frozen && !painting && (vid || fb))
        r = (int32_t)((fb ? NKCI_PIXELS : NKCI_VGA) | (pics & 0x3FFFFFF) << 4);
    if (!r || !im->kind) {
        hal_irq_restore(f);
        return r;
    }
    painting = 1;
    hal_irq_restore(f);
    if (!pic_open())
        r = NK_E_NOMEM;
    else if (fb) {
        pic = NKCI_PIXELS;
        r = im->kind == NKCI_PIXELS ? fb_image(im, img->colour, img->line) : NK_E_ARG;
    } else if (im->kind == NKCI_PIXELS)
        r = NK_E_ARG;
    else {
        struct nk_vga *v = 0;
        r = 0;
        if (im->kind != NKCI_RUNS) {
            v = kmalloc(sizeof *v);
            r = v ? copy_in(v, (uint32_t)im->vga, sizeof *v) : NK_E_NOMEM;
        }
        if (!r && !pic) {
            if (im->kind != NKCI_NEW)
                r = NK_E_ARG;           /* erst die Register */
            else {
                hal_vga_save(&img->text, IMG_FONT);
                pic = NKCI_VGA;
            }
        }
        if (!r && im->kind == NKCI_NEW)
            hal_vga_regs(v, &img->now, 1);
        for (i = 0; !r && i < im->nrun; i++) {
            struct nk_vgarun u;
            r = copy_in(&u, (uint32_t)&im->run[i], sizeof u);
            if (!r)
                r = hal_vga_run(&u, &img->now);
        }
        if (!r && v)
            hal_vga_regs(v, &img->now, 0);
        kfree(v);
    }
    painting = 0;
    flush();                            /* was sich inzwischen ergab */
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
               (c == front ? NKC_FRONT : 0) | (mouse_there ? NKC_MOUSE : 0);
    i->mods = c == front || (c->view && cons_gfx_front()) ? kbd_mods() : 0;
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
    mark(c, 0);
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
    mark(c, 0);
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
        if (!i || (pos + i) % COLS == 0)
            mark(c, 1UL << (pos + i) / COLS);
    }
    hal_irq_restore(f);
}
void cons_flush(void) { flush(); }

/* dasselbe zurueck: hoechstens n Zellen ab pos lesen -> Anzahl */
uint32_t cons_look(struct console *c, uint32_t pos, uint16_t *z, uint32_t n)
{
    uint32_t f = hal_irq_save(), all = (uint32_t)c->act->rows * COLS;
    n = pos >= all ? 0 : n < all - pos ? n : all - pos;
    memcpy(z, c->act->cell + pos, n * 2);
    hal_irq_restore(f);
    return n;
}

static void put(struct console *k, const char *s, size_t n, int prog, uint8_t attr)
{
    while (n) {                         /* je Durchgang hoechstens 1 Zeile */
        uint32_t f = hal_irq_save(), d = 0;
        struct screen *c = prog ? k->act : &k->normal;
        const char *from = s;
        int ende = 0;

        while (n && !ende) {
            if (*s == '\b' || *s == '\r' || *s == '\a') {      /* Klingel: still, wie 6.x */
                if (*s == '\r')
                    c->col = 0;
                else if (*s == '\b' && c->col)
                    c->col--;
                else if (*s == '\b' && c->row) {        /* lange Eingabezeile */
                    c->row--;
                    c->col = COLS - 1;
                }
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
        if (c == k->act)
            mark(k, d);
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
        put(p->con, s, n, 0, attr);
    put(&cons_first, s, n, 0, attr);
}
void cons_print(struct console *c, const char *s, size_t n, uint32_t color)
{
    put(c, s, n, 1, color ? (uint8_t)color : attr);
}

/* --- Konsole im Fenster (NKO_VIEW) --------------------------------------- */

struct kobj *cons_view(struct console *c, int32_t *err)
{
    struct view *v = kmalloc(sizeof *v);
    uint32_t f;
    if (!v) {
        *err = NK_E_NOMEM;
        return 0;
    }
    v->k.refs = 1;
    v->k.kind = KO_VIEW;
    v->k.wo = &v->ev;
    event_init(&v->ev, WO_MANUAL, 1);
    v->c = c;
    v->dirty = ALL;
    f = hal_irq_save();
    *err = !c->hidden ? NK_E_ARG : c->view ? NK_E_BUSY : 0;
    if (!*err) {
        c->view = v;
        c->k.refs++;
    }
    hal_irq_restore(f);
    if (*err) {
        kfree(v);
        return 0;
    }
    return &v->k;
}

void cons_view_close(struct kobj *k)    /* letzter Verweis */
{
    struct view *v = (struct view *)k;
    uint32_t f = hal_irq_save();
    v->c->view = 0;
    proc_end_session(v->c);
    hal_irq_restore(f);
    kobj_put(&v->c->k);
    kfree(v);
}

/* Aenderungen seit dem letzten Mal: Kopf nach h, Zeilen einzeln ueber
 * cons_view_row, denn dazwischen darf das Kopieren zum Programm warten */
void cons_view_get(struct kobj *k, struct nk_view *h)
{
    struct view *v = (struct view *)k;
    struct console *c = v->c;
    uint32_t f = hal_irq_save();
    h->rows = v->dirty & ((1UL << c->act->rows) - 1);
    v->dirty = 0;
    event_reset(&v->ev);
    h->row = c->act->row;
    h->col = c->act->col < COLS ? c->act->col : COLS - 1;
    h->flags = (c->act->hidden ? NKC_HIDDEN : 0) | (c->closed ? NKC_ENDED : 0);
    h->rsv = 0;
    memcpy(h->title, c->title, sizeof h->title);
    hal_irq_restore(f);
}
void cons_view_row(struct kobj *k, unsigned r, uint16_t *d)
{
    struct console *c = ((struct view *)k)->c;
    uint32_t f = hal_irq_save();
    if (r < c->act->rows)
        memcpy(d, c->act->cell + r * COLS, COLS * 2);
    hal_irq_restore(f);
}
int cons_view_key(struct kobj *k, uint16_t key)         /* 0 = kein Platz */
{
    struct console *c = ((struct view *)k)->c;
    uint32_t f = hal_irq_save();
    int r = 1;
    if (key == NKK_BREAK)
        break_to(c);
    else
        r = key_to(c, key);
    hal_irq_restore(f);
    return r;
}
