/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Maus am 8042 (mouse.c); USB-Maeuse: usbmouse.c */
#ifndef MOUSE_H
#define MOUSE_H
#include <stdint.h>

void mouse_start(void);                 /* [T] mit der ersten Anzeige */
/* [I] Bewegung an den Anzeigedienst; at: x, y sind 0-7FFFh vom Bild */
void mouse_event(uint8_t buttons, int x, int y, int wheel, int at);

extern uint8_t mouse_there;             /* cons.c: es gibt eine */
extern void (*kbd_aux)(uint8_t b);      /* kbd.c: Byte der Maus */
void kbd_irq(void *arg);
#endif
