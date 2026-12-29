/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst, innen */
#ifndef DISPLAY_INT_H
#define DISPLAY_INT_H
#include <stddef.h>
#include "nk.h"
#include "../include/display.h"
#include "../include/look.h"

struct rect { int16_t x0, y0, x1, y1; };        /* [x0, x1) x [y0, y1) */

/* Ein Kartentreiber. Rechtecke liegen im Bild und sind nicht leer */
struct card {
    const char *name;
    /* 0 = diese Karte ist es nicht, -1 = geht nicht. Fuellt W, H und d.image */
    int (*begin)(int w, int h, int bits);
    void (*end)(void);                  /* zurueck, danach NKDI_TEXT */
    void (*fill)(const struct rect *r, uint32_t c);
    void (*invert)(const struct rect *r);
    /* 0: gibt es nicht oder es waere langsamer als neu zeichnen */
    void (*copy)(int sx, int sy, const struct rect *d);
    /* Bild ab x, y; stride Byte je Zeile, clip ist der sichtbare Teil. Hinter
     * dem Bild muessen 8 Byte lesbar sein */
    void (*mono)(int x, int y, const uint8_t *bits, unsigned stride,
                 uint32_t fg, uint32_t bg, const struct rect *clip);
    void (*image)(int x, int y, const uint32_t *px, unsigned stride,
                  const struct rect *clip);
    void (*idle)(void);                 /* fertig mit allem */
    /* 0: der Dienst malt den Zeiger selbst */
    void (*cursor)(const uint8_t *andm, const uint8_t *xorm);
    void (*curpos)(int x, int y, int on);
    /* dafuer: Punkte lesen und schreiben, wie sie im Bildspeicher stehen */
    void (*save)(const struct rect *r, uint32_t *px);
    void (*put)(const struct rect *r, const uint32_t *px);
    /* 0 oder: vor jedem Warten; wie lange es hoechstens dauern darf, ms */
    uint32_t (*flush)(int shown);
};
extern const struct card card_mga, card_s3, card_trio, card_cl, card_vmw, card_vmw0, card_bochs,
                         card_linear;
extern struct nk_display d;
extern int W, H;
extern int32_t dsp;                     /* Handle der Anzeige */

void *memcpy(void *a, const void *b, size_t n);
void *memset(void *a, int c, size_t n);
void *memmove(void *a, const void *b, size_t n);
uint64_t now_us(void);

void setup_read(struct dm_set *s);      /* setup.c */
uint16_t cp437_uni(uint8_t c);          /* utf.c */
uint32_t utf8_put(char *d, uint16_t u);
int wall_load(const char *name, int tile);      /* wall.c: 0 = geht nicht */
void wall_off(void);
const uint32_t *wall_row(int y, int *x0, int *x1);

#endif
