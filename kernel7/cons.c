/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild des Kernels, aufgeteilt wie in der 6.x: Zeile 0
 * Titel, dann die Ausgabe, unten der Status. Ein Programm kann das ganze Bild
 * bekommen (EDIT); die Ausgabe laeuft darunter weiter und kommt danach zurueck.
 *
 * Geschrieben wird in ein Schattenbild; der Bildspeicher wird nie gelesen
 * (Lesen ist auf ISA- und PCI-Karten teuer). Mit gesperrten Interrupts
 * laeuft nur das Schattenbild, Zeile fuer Zeile; das Kopieren auf die Karte
 * ist langsam und bleibt unterbrechbar. Es kopiert immer nur einer, wer
 * dazukommt, laesst ihm seine Zeilen da: Ausgeben wartet nie, geht also in
 * jedem Zusammenhang. Das ist nur die Ausgabe des
 * Kernels selbst - die Konsole der Programme wird ein eigener Dienst
 * (docs/KERNEL-7X.md, "Konsole und CMD"). */
#include "kern.h"
#include "hal.h"
#include "nkapi.h"

#define COLS     80
#define ROWS     25
#define A_BAR    0x1F                   /* weiss auf blau */
#define A_TEXT   0x07
#define A_PANIC  0x4F

struct screen {
    uint16_t *cell;
    uint8_t rows, top;                  /* erste Zeile auf der Karte */
    uint8_t row, col, hidden;           /* Cursor */
};
static uint16_t shadow[COLS * (ROWS - 2)];
static struct screen normal = { shadow, ROWS - 2, 1, 0, 0, 0 };
static struct screen full = { 0, ROWS, 0, 0, 0, 0 };    /* cell: eine Seite */
static struct screen *act = &normal;    /* das sichtbare */
static const void *full_owner;
static char status[COLS + 1];
static volatile uint16_t *vid;          /* 0 = kein Textbild */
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

/* Zeile l der Karte; laeuft mit Interrupts */
static void paint(unsigned l)
{
    const struct screen *s = act;
    volatile uint16_t *p = vid + l * COLS;
    const uint16_t *c = s->cell;
    const char *t = l ? status : " AT-DOS " ATDOS_VER
                                 "  -  Kernel-Versuch, 32 Bit";
    unsigned x;
    if (l >= s->top && l < (unsigned)s->top + s->rows)
        for (c += (l - s->top) * COLS, x = 0; x < COLS; x++)
            p[x] = c[x];
    else
        for (x = 0; x < COLS; x++)
            p[x] = (uint16_t)(A_BAR << 8 | (*t ? (uint8_t)*t++ : ' '));
}

static void flush(void)
{
    uint32_t f = hal_irq_save();

    if (!vid || (painting && !frozen))
        goto out;
    painting = 1;
    while (dirty) {
        unsigned l = (unsigned)__builtin_ctzl(dirty);
        dirty &= dirty - 1;
        hal_irq_restore(f);             /* aendert sich die Zeile jetzt, */
        paint(l);                       /* kommt sie noch einmal dran */
        hal_irq_save();
    }
    painting = 0;
    hal_cursor(act->hidden ? ROWS * COLS :      /* hinter dem Bild */
               (unsigned)(act->row + act->top) * COLS +
               (act->col < COLS ? act->col : COLS - 1));
out:
    hal_irq_restore(f);
}

__init void cons_init(const struct bootinfo *bi)
{
    unsigned r;
    if (bi->vid_type == VID_TEXT && bi->vid_width == COLS &&
        bi->vid_height == ROWS && !bi->vid_addr_hi)
        vid = hal_p2v(bi->vid_addr_lo);
    for (r = 0; r < ROWS - 2; r++)
        clear_row(&normal, r);
    dirty = ALL;
    flush();
}

void cons_attr(uint8_t a) { attr = a ? a : A_TEXT; }

void cons_status(const char *s)
{
    uint32_t f = hal_irq_save();
    if (!frozen) {
        ksnprintf(status, sizeof status, "%s", s);
        if (act == &normal)
            dirty |= 1UL << (ROWS - 1);
    }
    hal_irq_restore(f);
    flush();
}

void cons_panic(void)
{
    attr = A_PANIC;
    act = &normal;
    cons_status(" Angehalten");
    dirty = ALL;
    frozen = 1;
}

/* --- fuer Programme (NK_CON_*) ------------------------------------------ */

int cons_full(const void *owner, int on)
{
    uint32_t f, pg = on && full_owner != owner ? page_alloc() : 0;
    uint16_t *alt = 0;
    int r = 0;

    if (pg == NOPAGE)
        return NK_E_NOMEM;
    f = hal_irq_save();
    if (pg && full_owner)
        r = NK_E_BUSY;
    else if (pg) {
        full.cell = hal_p2v(pg);
        for (pg = 0; pg < ROWS; pg++)
            clear_row(&full, pg);
        full.row = full.col = full.hidden = 0;
        pg = 0;
        full_owner = owner;
        act = &full;
        dirty = ALL;
    } else if (!on && full_owner == owner) {
        alt = full.cell;
        full_owner = 0;
        act = &normal;
        dirty = ALL;
    }
    hal_irq_restore(f);
    if (pg)
        page_free(pg);
    flush();
    if (alt)                            /* wer noch daraus kopiert, malt */
        page_free(hal_v2p(alt));        /* die Zeile gleich noch einmal */
    return r;
}

void cons_info(struct nk_coninfo *i)
{
    uint32_t f = hal_irq_save();
    i->cols = COLS;
    i->rows = act->rows;
    i->row = act->row;
    i->col = act->col;
    i->flags = (act == &full ? NKC_FULL : 0) | (act->hidden ? NKC_HIDDEN : 0);
    hal_irq_restore(f);
}

void cons_cursor(uint32_t row, uint32_t col, int hidden)
{
    uint32_t f = hal_irq_save();
    if (row < act->rows && col < COLS) {
        act->row = (uint8_t)row;
        act->col = (uint8_t)col;
    }
    act->hidden = (uint8_t)hidden;
    hal_irq_restore(f);
    flush();
}

/* n Zellen ab pos (Zeile * Spalten + Spalte); was nicht passt, faellt weg.
 * Der Rufer zeigt mit cons_show, wenn alles da ist. */
void cons_cells(uint32_t pos, const uint16_t *c, uint32_t n)
{
    uint32_t f = hal_irq_save(), i;
    for (i = 0; i < n && pos + i < (uint32_t)act->rows * COLS; i++) {
        act->cell[pos + i] = c[i];
        dirty |= 1UL << (act->top + (pos + i) / COLS);
    }
    hal_irq_restore(f);
}
void cons_show(void) { flush(); }

static void put(const char *s, size_t n, int prog)
{
    while (n) {                         /* je Durchgang hoechstens 1 Zeile */
        uint32_t f = hal_irq_save(), d = 0;
        struct screen *c = prog ? act : &normal;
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
        if (c == act)
            dirty |= d << c->top;
        hal_debug_write(from, (uint32_t)(s - from));
        hal_irq_restore(f);
    }
    flush();
}

void cons_write(const char *s, size_t n) { put(s, n, 0); }
void cons_print(const char *s, size_t n) { put(s, n, 1); }
