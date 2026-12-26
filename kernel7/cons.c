/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild des Kernels, aufgeteilt wie in der 6.x: Zeile 0
 * Titel, dann die Ausgabe, unten der Status.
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

#define COLS     80
#define ROWS     25
#define A_BAR    0x1F                   /* weiss auf blau */
#define A_TEXT   0x07
#define A_PANIC  0x4F

static uint16_t shadow[COLS * (ROWS - 2)];
static volatile uint16_t *vid;          /* 0 = kein Textbild */
static unsigned row, col;
static uint8_t attr = A_TEXT;
static uint32_t dirty;                  /* zu kopierende Zeilen, 1 Bit je */
static uint8_t painting;                /* jemand kopiert gerade */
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

static void clear_row(unsigned r)
{
    unsigned x;
    for (x = 0; x < COLS; x++)
        shadow[r * COLS + x] = A_TEXT << 8 | ' ';
}

static void flush(void)
{
    uint32_t f = hal_irq_save();

    if (!vid || (painting && !frozen))
        goto out;
    painting = 1;
    while (dirty) {
        unsigned r = (unsigned)__builtin_ctzl(dirty), x;
        dirty &= dirty - 1;
        hal_irq_restore(f);             /* aendert sich die Zeile jetzt, */
        for (x = r * COLS; x < (r + 1) * COLS; x++)     /* kommt sie noch */
            vid[COLS + x] = shadow[x];                  /* einmal dran */
        hal_irq_save();
    }
    painting = 0;
    hal_cursor((row + 1) * COLS + (col < COLS ? col : COLS - 1));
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
        clear_row(r);
    dirty = (1UL << (ROWS - 2)) - 1;
    flush();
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

void cons_size(uint32_t *cols, uint32_t *rows)
{
    *cols = COLS;
    *rows = ROWS - 2;
}

void cons_write(const char *s, size_t n)
{
    while (n) {                         /* je Durchgang hoechstens 1 Zeile */
        uint32_t f = hal_irq_save();
        const char *from = s;
        int ende = 0;

        while (n && !ende) {
            if (*s == '\b' || *s == '\r') {
                col = *s == '\r' ? 0 : col ? col - 1 : 0;
                s++, n--;
                continue;
            }
            if (*s == '\f') {           /* Bild loeschen */
                for (row = ROWS - 2; row--;)
                    clear_row(row);
                row = col = 0;
                dirty = (1UL << (ROWS - 2)) - 1;
                s++, n--;
                continue;
            }
            if (*s == '\t' && col < COLS) {
                dirty |= 1UL << row;
                do
                    shadow[row * COLS + col++] = (uint16_t)(attr << 8 | ' ');
                while (col & 7);
                s++, n--;
                continue;
            }
            if (*s == '\n' || col == COLS) {
                ende = 1;
                col = 0;
                if (++row == ROWS - 2) {
                    row--;
                    memmove(shadow, shadow + COLS, sizeof shadow - COLS * 2);
                    clear_row(row);
                    dirty = (1UL << (ROWS - 2)) - 1;
                }
                if (*s == '\n') {
                    s++, n--;
                    continue;
                }
            }
            shadow[row * COLS + col++] = (uint16_t)(attr << 8 | (uint8_t)*s);
            dirty |= 1UL << row;
            s++, n--;
        }
        hal_debug_write(from, (uint32_t)(s - from));
        hal_irq_restore(f);
    }
    flush();
}
