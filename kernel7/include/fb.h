/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild auf linearem Bildspeicher (fb.c) */
#ifndef FB_H
#define FB_H
#include "bootinfo.h"

struct fbmode {
    uint32_t phys, width, height, pitch;
    uint8_t bits;                       /* 16 (5:6:5) oder 32 */
    uint8_t red, green, blue;           /* Lage der je 8 Bit bei 32 */
};
extern struct fbmode fb_boot;           /* Bild der Firmware; bits 0: keins */

int  fb_init(const struct bootinfo *bi, unsigned cols, unsigned rows);
int  fb_cache(void);
/* Bild eines Grafiktreibers statt des Textmodus: Zeichensatz mit stride Byte
 * und h Zeilen je Zeichen. 0 = geht nicht. [T], niemand darf gerade malen */
int  fb_open(const struct fbmode *m, const uint8_t *font, unsigned stride,
             unsigned h);
void fb_close(void);
void fb_forget(void);                   /* [I] jemand hat darueber gemalt */
void fb_row(unsigned row, const uint16_t *cell);
int32_t fb_image(const struct nk_picture *im, uint32_t *col, uint8_t *line);     /* [T] */
void fb_cursor(unsigned pos);           /* hinter dem Bild: keiner */

#endif
