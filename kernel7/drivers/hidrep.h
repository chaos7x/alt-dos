/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Berichte von Maeusen und Zeigegeraeten (USB HID 1.11, 6.2.2)
 *
 * Das Geraet beschreibt selbst, an welcher Stelle seiner Berichte Tasten, Weg
 * und Rad stehen. Nur Rechnen, kein Kernel: hidtest.c prueft es auf dem
 * Baurechner. */
#ifndef HIDREP_H
#define HIDREP_H
#include <stdint.h>

#define HR_MAX  64                      /* Bytes je Bericht, die zaehlen */

enum { HF_X, HF_Y, HF_WHEEL, HF_B1, HF_B2, HF_B3, HF_N };

struct hidfld {
    int32_t min, max;
    uint16_t pos;                       /* erstes Bit im Bericht */
    uint8_t size;                       /* Bits, 0 = gibt es nicht */
    uint8_t id;                         /* Nummer des Berichts */
};

struct hidmouse {
    struct hidfld f[HF_N];
    uint8_t ids;                        /* Byte 0 ist die Nummer */
    uint8_t at;                         /* meldet Stellen statt Schritten */
    uint8_t buttons;                    /* zuletzt gemeldet, Bit 0 = links */
};

struct hidmove { int x, y, wheel; };    /* bei at: 0-7FFFh vom Bild */

/* Beschreibung d (n Byte) lesen. 1 = ein Zeigegeraet, m ist gefuellt */
int hid_parse(struct hidmouse *m, const uint8_t *d, unsigned n);
/* Bericht b (n Byte) auswerten. 0 = geht den Zeiger nichts an */
int hid_report(struct hidmouse *m, const uint8_t *b, unsigned n,
               struct hidmove *r);
#endif
