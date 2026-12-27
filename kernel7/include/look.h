/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Aussehen der Oberflaeche
 *
 * Eine Tabelle fuer alle: der Anzeigedienst nimmt daraus Rahmen und Titel, die
 * Bedienelemente (prog/ui.c) Farben und Formen. Der Dienst nennt den Programmen
 * den Platz in der Tabelle (DE_SCREEN, DE_LOOK), umgeschaltet wird mit DM_LOOK.
 * Ein weiteres Aussehen ist eine weitere Zeile. */
#ifndef LOOK_H
#define LOOK_H
#include <stdint.h>

struct look {
    char name[16];
    uint8_t nt;                 /* Titel mittig, Systemmenue links, Pfeile statt
                                 * Kasten und X, flacher Rahmen mit Ecken */
    uint8_t bold;               /* Menues und Beschriftungen fett */
    uint32_t desk, desk_text;   /* Hintergrund, Text unter Symbolen */
    uint32_t on, on_text;       /* Titel des Fensters mit den Tasten */
    uint32_t off, off_text;     /* ... der anderen */
    uint32_t edge, edge_off;    /* Rahmen (nt) */
    uint32_t work;              /* hinter Fenstern im Fenster */
};
#define NLOOK 2
#define LOOK_TABLE { \
    { "NT 3.51", 1, 1, 0xC0C0C0, 0x000000, 0x000080, 0xFFFFFF, 0xFFFFFF, 0x000000, \
      0xC0C0C0, 0xFFFFFF, 0xFFFFFF }, \
    { "AT-DOS", 0, 0, 0x3A6EA5, 0xFFFFFF, 0x000080, 0xFFFFFF, 0x808080, 0xC0C0C0, \
      0xC0C0C0, 0xC0C0C0, 0xA0A0A4 } }

/* Bilder in Titeln, 8 x 8 */
#define LP_CLOSE    0
#define LP_ZOOM     1
#define LP_MINI     2
#define LP_NT       3           /* + LP_ZOOM, LP_MINI */
#define LP_BACK     6           /* nt: wiederherstellen */
#define LOOK_PICS { \
    { 0xC3, 0x66, 0x3C, 0x18, 0x18, 0x3C, 0x66, 0xC3 }, \
    { 0xFF, 0xFF, 0x81, 0x81, 0x81, 0x81, 0x81, 0xFF }, \
    { 0, 0, 0, 0, 0, 0, 0x7E, 0x7E }, { 0 }, \
    { 0, 0, 0x10, 0x38, 0x7C, 0xFE, 0, 0 }, \
    { 0, 0, 0xFE, 0x7C, 0x38, 0x10, 0, 0 }, \
    { 0x10, 0x38, 0x7C, 0, 0, 0x7C, 0x38, 0x10 } }
#endif
