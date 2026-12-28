/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst: Hintergrundbild
 *
 * Eine BMP-Datei (1, 4, 8 oder 24 Bit, nicht gepackt). Sie bleibt offen und wird
 * beim Zeichnen Zeile fuer Zeile gelesen: das Bild steht nie im Speicher, was oft
 * gebraucht wird, haelt der Seiten-Cache. */
#include "display.h"

static int32_t file = -1;
static int w, h, bits, down;            /* down: Zeilen von oben nach unten */
static uint32_t at, stride;             /* der Punkte; Byte je Zeile */
static uint32_t pal[256];
static uint8_t *row;                    /* eine Zeile, dahinter px */
static uint32_t *px;
static uint8_t tiled;

static int32_t read(void *b, uint32_t n, uint32_t pos)
{
    return nk5(NK_READ, file, NK_U(b), n, pos, 0);
}
void wall_off(void)
{
    if (file >= 0)
        nk1(NK_CLOSE, file);
    if (row)
        nk2(NK_MEM_FREE, row, 0);
    file = -1;
    row = 0;
}
int wall_load(const char *name, int tile)
{
    struct __attribute__((packed)) {
        uint16_t type;
        uint32_t size, rsv, at, head;
        int32_t w, h;
        uint16_t planes, bits;
        uint32_t pack, image, x, y, used, big;
    } b;
    char p[80];
    unsigned n = 0, i;
    int32_t m;
    wall_off();
    for (i = 0; name[i]; i++)
        n |= name[i] == '\\' || name[i] == ':';
    if (n)
        n = 0;
    else
        for (; n < 7; n++)
            p[n] = "C:/DOS/"[n];
    for (i = 0; name[i] && n < sizeof p; i++)
        p[n++] = name[i] == '\\' ? '/' : name[i];
    file = nk3(NK_OPEN, p, n, 0);
    if (file < 0)
        return 0;
    if (read(&b, sizeof b, 0) != sizeof b || b.type != 0x4D42 || b.head < 40 || b.pack ||
        b.w < 1 || b.w > 4096 || !b.h || b.h > 4096 || b.h < -4096 ||
        (b.bits != 1 && b.bits != 4 && b.bits != 8 && b.bits != 24))
        goto bad;
    w = b.w;
    h = b.h < 0 ? -b.h : b.h;
    down = b.h < 0;
    bits = b.bits;
    at = b.at;
    stride = ((uint32_t)w * b.bits + 31) / 32 * 4;
    tiled = tile != 0;
    memset(pal, 0, sizeof pal);
    n = b.bits == 24 ? 0 : b.used && b.used < 1U << b.bits ? b.used : 1U << b.bits;
    if (n && read(pal, n * 4, 14 + b.head) != (int32_t)(n * 4))
        goto bad;
    for (i = 0; i < n; i++)
        pal[i] &= 0xFFFFFF;
    m = nk3(NK_MEM_ALLOC, 0, stride + (uint32_t)W * 4 + 16, NKP_R | NKP_W);
    if (m < 0 && m > -4096)
        goto bad;
    row = (uint8_t *)m;
    px = (uint32_t *)(row + stride);
    return 1;
bad:
    wall_off();
    return 0;
}
/* Bildschirmzeile y von *x0 bis *x1: die Punkte ab *x0, oder 0 = dort ist kein Bild */
const uint32_t *wall_row(int y, int *x0, int *x1)
{
    int ox = tiled ? 0 : (W - w) / 2, oy = tiled ? 0 : (H - h) / 2, i, k;
    if (file < 0)
        return 0;
    y -= oy;
    if (tiled)
        y %= h;
    else {
        if (*x0 < ox)
            *x0 = ox;
        if (*x1 > ox + w)
            *x1 = ox + w;
        if (y < 0 || y >= h || *x0 >= *x1)
            return 0;
    }
    if (read(row, stride, at + (uint32_t)(down ? y : h - 1 - y) * stride) != (int32_t)stride)
        return 0;
    for (i = 0, k = (*x0 - ox) % w; i < *x1 - *x0; i++) {
        const uint8_t *p = row + k * 3;
        px[i] = bits == 24 ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16
                : pal[bits == 8 ? row[k]
                      : bits == 4 ? row[k >> 1] >> (k & 1 ? 0 : 4) & 15
                      : row[k >> 3] >> (7 - (k & 7)) & 1];
        if (++k == w)
            k = 0;
    }
    return px;
}
