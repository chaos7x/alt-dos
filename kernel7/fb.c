/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild auf linearem Bildspeicher (UEFI, spaeter VBE)
 *
 * Fuer Rechner ohne VGA-Textbild. cons.c schickt dieselben Zellen (Zeichen
 * und Attribut) wie an die VGA; hier wird daraus ein Bild, ganzzahlig
 * vergroessert und in der Mitte. Der Bildspeicher wird nie gelesen (das ist
 * dort sehr langsam): eine Kopie der gezeigten Zellen sagt, was sich
 * geaendert hat, nur das wird gezeichnet (vor pmem_init noch alles). Kosten: 4 KB Kopie und 4 KB
 * Zeichensatz, beides nur auf solchen Rechnern. */
#include "kern.h"
#include "hal.h"
#include "fb.h"

static uint8_t *base;                   /* linke obere Ecke des Textbilds */
static uint32_t pitch, colour[16];
static uint16_t *shown;
static const uint8_t *font;
static unsigned width, cells, fh, zoom, cur;

static void draw(unsigned pos, uint16_t v, int cursor)
{
    const uint8_t *g = font + (v & 0xFF) * fh;
    uint32_t ink = colour[v >> 8 & 15], paper = colour[v >> 12];
    uint8_t *line = base + pos / width * fh * zoom * pitch +
                    pos % width * 8 * zoom * 4;
    unsigned y, z, x, n;

    for (y = 0; y < fh; y++) {
        unsigned bits = cursor && y >= fh - 3 && y < fh - 1 ? 0xFF : g[y];
        for (z = 0; z < zoom; z++, line += pitch) {
            volatile uint32_t *p = (volatile uint32_t *)line;
            for (x = 0x80; x; x >>= 1)
                for (n = zoom; n; n--)
                    *p++ = bits & x ? ink : paper;
        }
    }
}

void fb_row(unsigned row, const uint16_t *cell)
{
    unsigned pos = row * width, end = pos + width;
    for (; pos < end; pos++, cell++) {
        uint16_t v = *cell;             /* ein Interrupt kann sie aendern */
        if (shown) {
            if (shown[pos] == v)
                continue;
            shown[pos] = v;
        }
        draw(pos, v, pos == cur);
    }
}

void fb_cursor(unsigned pos)
{
    unsigned old = cur;
    if (pos == old || !shown)
        return;
    cur = pos;
    if (old < cells)
        draw(old, shown[old], 0);
    if (pos < cells)
        draw(pos, shown[pos], 1);
}

/* 0 = kein Bild moeglich */
__init int fb_init(const struct bootinfo *bi, unsigned cols, unsigned rows)
{
    /* Farben der VGA, je 1/3 von 255 */
    static const uint8_t rgb[16][3] = {
        { 0, 0, 0 }, { 0, 0, 2 }, { 0, 2, 0 }, { 0, 2, 2 },
        { 2, 0, 0 }, { 2, 0, 2 }, { 2, 1, 0 }, { 2, 2, 2 },
        { 1, 1, 1 }, { 1, 1, 3 }, { 1, 3, 1 }, { 1, 3, 3 },
        { 3, 1, 1 }, { 3, 1, 3 }, { 3, 3, 1 }, { 3, 3, 3 },
    };
    unsigned i, x, y;

    if (!BI_HAS(bi, font_h) || bi->vid_bpp != 32 || bi->vid_addr_hi ||
        !bi->font_h || bi->font_off > bi->total_size ||
        bi->total_size - bi->font_off < bi->font_h * 256U)
        return 0;
    fh = bi->font_h;
    pitch = bi->vid_pitch;
    zoom = bi->vid_width / (cols * 8);
    if (zoom > bi->vid_height / (rows * fh))
        zoom = bi->vid_height / (rows * fh);
    if (!zoom || pitch < bi->vid_width * 4U)
        return 0;
    base = hal_map_screen(bi->vid_addr_lo, pitch * bi->vid_height);
    if (!base)
        return 0;
    for (y = 0; y < bi->vid_height; y++) {
        volatile uint32_t *p = (volatile uint32_t *)(base + y * pitch);
        for (x = bi->vid_width; x; x--)
            *p++ = 0;
    }
    base += (bi->vid_height - rows * fh * zoom) / 2 * pitch +
            (bi->vid_width - cols * 8 * zoom) / 2 * 4;
    for (i = 0; i < 16; i++)
        colour[i] = (uint32_t)rgb[i][0] * 85 << bi->vid_red |
                    (uint32_t)rgb[i][1] * 85 << bi->vid_green |
                    (uint32_t)rgb[i][2] * 85 << bi->vid_blue;
    font = (const uint8_t *)bi + bi->font_off;
    width = cols;
    cells = cur = cols * rows;
    return 1;
}

/* nach pmem_init: 1 = Kopie angelegt, alles einmal neu zeichnen */
__init int fb_cache(void)
{
    uint32_t p;
    if (!base || (p = page_alloc()) == NOPAGE)
        return 0;
    shown = hal_p2v(p);
    memset(shown, 0xFF, PAGE_SIZE);
    return 1;
}
