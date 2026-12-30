/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild auf linearem Bildspeicher
 *
 * Fuer Rechner ohne VGA-Textbild (UEFI) und fuer Text, waehrend die Karte im
 * Grafikmodus steht (display.c): eine andere Sitzung vorn, Panik. cons.c
 * schickt dieselben Zellen (Zeichen und Attribut) wie an die VGA; hier wird
 * daraus ein Bild, ganzzahlig vergroessert und in der Mitte. Der Bildspeicher
 * wird nie gelesen (das ist dort sehr langsam): eine Kopie der gezeigten
 * Zellen sagt, was sich geaendert hat, nur das wird gezeichnet (vor pmem_init
 * noch alles). Kosten: 4 KB Kopie und der Zeichensatz, nur solange es ein
 * solches Bild gibt. */
#include "kern.h"
#include "hal.h"
#include "fb.h"
#include "proc.h"

#define COLS 80
#define ROWS 25

struct fbmode fb_boot;
static struct fbmode m;
static uint8_t *image, *base;          /* base: linke obere Ecke des Texts */
static uint32_t colour[16];
static uint16_t *shown;
static const uint8_t *font;
static unsigned width, cells, fh, stride, zoom, cur;
static uint8_t wipe;                    /* Rand und Kopie sind hinfaellig */

static void draw(unsigned pos, uint16_t v, int cursor)
{
    const uint8_t *g = font + (v & 0xFF) * stride;
    uint32_t ink = colour[v >> 8 & 15], paper = colour[v >> 12];
    unsigned y, z, x, n, by = m.bits / 8;
    uint8_t *line = base + pos / width * fh * zoom * m.pitch +
                    pos % width * 8 * zoom * by;

    for (y = 0; y < fh; y++) {
        unsigned bits = cursor && y >= fh - 3 && y < fh - 1 ? 0xFF : g[y];
        for (z = 0; z < zoom; z++, line += m.pitch) {
            volatile uint32_t *p = (volatile uint32_t *)line;
            volatile uint16_t *q = (volatile uint16_t *)line;
            for (x = 0x80; x; x >>= 1)
                for (n = zoom; n; n--)
                    if (by == 4)
                        *p++ = bits & x ? ink : paper;
                    else
                        *q++ = (uint16_t)(bits & x ? ink : paper);
        }
    }
}

static void clear(void)
{
    unsigned x, y;
    for (y = 0; y < m.height; y++) {
        volatile uint32_t *p = (volatile uint32_t *)(image + y * m.pitch);
        for (x = m.width * (m.bits / 8) / 4; x; x--)
            *p++ = 0;
    }
}

void fb_forget(void) { wipe = 1; }

void fb_row(unsigned row, const uint16_t *cell)
{
    unsigned pos = row * width, end = pos + width;
    if (wipe) {
        wipe = 0;
        clear();
        if (shown)
            memset(shown, 0, PAGE_SIZE);        /* schwarz auf schwarz */
    }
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

static int setup(const struct fbmode *n, const uint8_t *f, unsigned st,
                 unsigned h)
{
    static const uint8_t rgb[16] = {    /* RGB, je 2 Bit: Farben der VGA */
        0x00, 0x02, 0x08, 0x0A, 0x20, 0x22, 0x24, 0x2A,
        0x15, 0x17, 0x1D, 0x1F, 0x35, 0x37, 0x3D, 0x3F
    };
    unsigned i, z, y;

    z = n->width / (COLS * 8);
    y = n->height / (ROWS * h);
    if (z > y)
        z = y;
    if (!z || n->pitch < n->width * (n->bits / 8))
        return 0;
    image = hal_map_screen(n->phys, n->pitch * n->height);
    if (!image)
        return 0;
    memcpy(&m, n, sizeof m);
    zoom = z;
    base = image + (m.height - ROWS * h * z) / 2 * m.pitch +
           (m.width - COLS * 8 * z) / 2 * (m.bits / 8);
    for (i = 0; i < 16; i++) {
        uint32_t r = (rgb[i] >> 4) * 85U, g = (rgb[i] >> 2 & 3) * 85U,
                 b = (rgb[i] & 3) * 85U;
        colour[i] = m.bits == 32 ? r << m.red | g << m.green | b << m.blue
                                 : (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
    }
    font = f;
    stride = st;
    fh = h;
    width = COLS;
    cells = cur = COLS * ROWS;
    wipe = 1;
    return 1;
}

/* 0 = kein Bild moeglich */
__init int fb_init(const struct bootinfo *bi, unsigned cols, unsigned rows)
{
    struct fbmode n;
    if (!BI_HAS(bi, font_h) || bi->vid_bpp != 32 || bi->vid_addr_hi ||
        !bi->font_h || bi->font_off > bi->total_size ||
        bi->total_size - bi->font_off < bi->font_h * 256U ||
        cols != COLS || rows != ROWS)
        return 0;
    n.phys = bi->vid_addr_lo;
    n.width = bi->vid_width;
    n.height = bi->vid_height;
    n.pitch = bi->vid_pitch;
    n.bits = 32;
    n.red = bi->vid_red;
    n.green = bi->vid_green;
    n.blue = bi->vid_blue;
    if (!setup(&n, (const uint8_t *)bi + bi->font_off, bi->font_h, bi->font_h))
        return 0;
    memcpy(&fb_boot, &n, sizeof n);
    return 1;
}

/* nach pmem_init: 1 = Kopie angelegt, alles einmal neu zeichnen */
int fb_cache(void)
{
    uint32_t p;
    if (!base || (p = page_alloc()) == NOPAGE)
        return 0;
    shown = hal_p2v(p);
    memset(shown, 0xFF, PAGE_SIZE);
    return 1;
}

int fb_open(const struct fbmode *n, const uint8_t *f, unsigned st, unsigned h)
{
    if (!setup(n, f, st, h))
        return 0;
    fb_cache();                         /* geht auch ohne */
    return 1;
}

void fb_close(void)
{
    uint16_t *s = shown;
    shown = 0;
    base = 0;
    hal_unmap_screen();
    if (s)
        page_free(hal_v2p(s));
}

/* --- Punkte eines Programms (NKCI_PIXELS) -------------------------------- */

/* col: 256 Farben der Karte, line: 800 Byte */
int32_t fb_image(const struct nk_picture *im, uint32_t *col, uint8_t *line)
{
    static uint16_t lw, lh;
    unsigned z = m.width / im->width, dw, dh, x, y, i, n, d, end;
    uint8_t *at;
    int32_t e;

    if (!base)
        return NK_E_NOTFOUND;
    while (z > 1 && im->width * z / 4 * 3 > m.height)
        z--;
    z = z ? z : 1;
    dw = im->width * z;
    dh = dw / 4 * 3;
    if (dh > m.height)
        dh = m.height;
    n = dw > m.width ? m.width : im->width;
    if (wipe || lw != im->width || lh != im->height) {
        wipe = 0;
        lw = (uint16_t)im->width;
        lh = (uint16_t)im->height;
        clear();
        if (shown)
            memset(shown, 0, PAGE_SIZE);
    }
    if (im->colour) {
        e = copy_in(col, (uint32_t)im->colour, 1024);
        if (e)
            return e;
        for (i = 0; i < 256; i++) {
            uint32_t r = col[i] >> 16 & 255, g = col[i] >> 8 & 255, b = col[i] & 255;
            col[i] = m.bits == 32 ? r << m.red | g << m.green | b << m.blue
                                  : ((r >> 3) << 11 | (g >> 2) << 5 | b >> 3) * 0x10001UL;
        }
    }
    at = image + (m.height - dh) / 2 * m.pitch +
         (dw < m.width ? (m.width - dw) / 2 & ~1U : 0) * (m.bits / 8);
    for (i = 0; i < im->lines; i++) {
        y = im->first + i;
        e = copy_in(line, (uint32_t)im->bits + i * im->pitch, n);
        if (e)
            return e;
        d = (y * dh + im->height - 1) / im->height;
        end = ((y + 1) * dh + im->height - 1) / im->height;
        for (; d < end; d++) {
            volatile uint32_t *p = (volatile uint32_t *)(at + d * m.pitch);
            volatile uint16_t *q = (volatile uint16_t *)p;
            unsigned k;
            if (m.bits == 32)
                for (x = 0; x < n; x++)
                    for (k = z; k; k--)
                        *p++ = col[line[x]];
            else if (z == 2)
                for (x = 0; x < n; x++)
                    *p++ = col[line[x]];
            else if (z == 1)
                for (x = 0; x + 1 < n; x += 2)
                    *p++ = (col[line[x]] & 0xFFFF) | col[line[x + 1]] << 16;
            else
                for (x = 0; x < n; x++)
                    for (k = z; k; k--)
                        *q++ = (uint16_t)col[line[x]];
        }
    }
    return 0;
}
