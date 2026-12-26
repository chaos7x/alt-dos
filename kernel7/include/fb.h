/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textbild auf linearem Bildspeicher (fb.c) */
#ifndef FB_H
#define FB_H
#include "bootinfo.h"

int  fb_init(const struct bootinfo *bi, unsigned cols, unsigned rows);
int  fb_cache(void);
void fb_row(unsigned row, const uint16_t *cell);
void fb_cursor(unsigned pos);           /* hinter dem Bild: keiner */

#endif
