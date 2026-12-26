/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild des Kernels, aufgeteilt wie in der 6.x: Zeile 0
 * Titel, dann die Ausgabe, unten der Status.
 *
 * Geschrieben wird in ein Schattenbild; der Bildspeicher wird nie gelesen
 * (Lesen ist auf ISA- und PCI-Karten teuer). Das ist nur die Ausgabe des
 * Kernels selbst - die Konsole der Programme wird ein eigener Dienst
 * (docs/KERNEL-7X.md, "Konsole und CMD"). */
#include "kern.h"
#include "hal.h"

#define COLS     80
#define ROWS     25
#define A_BAR    0x1F                   /* weiss auf blau */
#define A_TEXT   0x07
#define A_PANIC  0x4F

static uint16_t shadow[COLS * (ROWS - 2)];
static volatile uint16_t *vid;          /* 0 = kein Textbild */
static unsigned row, col;
static uint8_t attr = A_TEXT;
static uint8_t frozen;                  /* nach cons_panic */

static void bar(unsigned line, const char *s)
{
    volatile uint16_t *p;
    unsigned x;
    if (!vid)
        return;
    p = vid + line * COLS;
    for (x = 0; x < COLS; x++)
        p[x] = (uint16_t)(A_BAR << 8 | (*s ? (uint8_t)*s++ : ' '));
}

static void show(unsigned from, unsigned to)    /* Zeilen [from, to) */
{
    unsigned i;
    if (vid)
        for (i = from * COLS; i < to * COLS; i++)
            vid[COLS + i] = shadow[i];
}

static void clear_row(unsigned r)
{
    unsigned x;
    for (x = 0; x < COLS; x++)
        shadow[r * COLS + x] = A_TEXT << 8 | ' ';
}

__init void cons_init(const struct bootinfo *bi)
{
    unsigned r;
    if (bi->vid_type == VID_TEXT && bi->vid_width == COLS &&
        bi->vid_height == ROWS && !bi->vid_addr_hi)
        vid = hal_p2v(bi->vid_addr_lo);
    for (r = 0; r < ROWS - 2; r++)
        clear_row(r);
    show(0, ROWS - 2);
    bar(0, " AT-DOS " ATDOS_VER "  -  Kernel-Versuch, 32 Bit");
    bar(ROWS - 1, "");
}

void cons_attr(uint8_t a) { attr = a ? a : A_TEXT; }

void cons_status(const char *s)
{
    uint32_t f = hal_irq_save();
    if (!frozen)
        bar(ROWS - 1, s);
    hal_irq_restore(f);
}

void cons_panic(void)
{
    attr = A_PANIC;
    bar(ROWS - 1, " Angehalten");
    frozen = 1;
}

void cons_write(const char *s, size_t n)
{
    uint32_t f = hal_irq_save();
    unsigned lo = row, hi = row;

    hal_debug_write(s, n);
    for (; n; n--, s++) {
        if (*s == '\n' || col == COLS) {
            col = 0;
            if (++row == ROWS - 2) {
                row--;
                memmove(shadow, shadow + COLS, sizeof shadow - COLS * 2);
                clear_row(row);
                lo = 0;
            }
            hi = row;
            if (*s == '\n')
                continue;
        }
        shadow[row * COLS + col++] = (uint16_t)(attr << 8 | (uint8_t)*s);
    }
    show(lo, hi + 1);                   /* nur, was sich geaendert hat */
    if (vid)
        hal_cursor((row + 1) * COLS + (col < COLS ? col : COLS - 1));
    hal_irq_restore(f);
}
