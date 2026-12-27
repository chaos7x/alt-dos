/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Anzeigedienst: was Programme und DISPLAY.EXE einander sagen
 *
 * Neutral wie die native API: Fenster, Zeichnen, Eingaben, sonst nichts. Fenster
 * innerhalb von Fenstern, Menues und Knoepfe macht das Subsystem darueber.
 * Verbunden wird mit NK_CONNECT("DISPLAY"); Programme nehmen prog/dsp.h.
 *
 * Auftraege sind Saetze aus struct dm und dem Rumpf, len = beides, Vielfaches
 * von 4, hoechstens DM_MAX. Ein falscher Satz beendet die Verbindung. Geantwortet
 * wird nicht, der Dienst schickt nur Ereignisse (struct de).
 *
 * Fenster haben kein Bild im Speicher: der Dienst schneidet ab, was verdeckt
 * ist, und schickt DE_EXPOSE, wenn etwas frei wird. Er fuellt es vorher mit der
 * Grundfarbe des Fensters, der Rest ist Sache des Programms. Koordinaten
 * gelten ab der linken oberen Ecke des Inhalts, Farben sind RRGGBBh.
 *
 * VERSUCH: noch NICHT festgeschrieben. */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>

#define DSP_PORT    "DISPLAY"
#define DM_MAX      2048

struct dm {
    uint16_t len;
    uint8_t op;                 /* DM_* */
    uint8_t win;                /* Nummer, vergibt das Programm */
};
#define DM_OPEN     1           /* struct dm_open, Titel */
#define DM_CLOSE    2
#define DM_TITLE    3           /* CP437 mit 0 am Ende */
#define DM_FILL     4           /* struct dm_fill */
#define DM_TEXT     5           /* struct dm_text, CP437 mit 0 am Ende: feste
                                 * Schrift, 8 x 16 */
#define DM_MONO     6           /* struct dm_mono, je Zeile (w + 7) / 8 Byte */
#define DM_IMAGE    7           /* struct dm_image, Punkte 00RRGGBBh */
#define DM_COPY     8           /* struct dm_copy; was verdeckt war, kommt als
                                 * DE_EXPOSE */
#define DM_SIZED    9           /* DE_SIZE ist verarbeitet */

struct dm_open {
    uint16_t w, h;              /* Inhalt */
    uint32_t ground;            /* Grundfarbe */
    uint32_t flags;             /* DW_* */
};
#define DW_SIZEABLE 1           /* Groesse aenderbar */
struct dm_fill {
    int16_t x, y;
    uint16_t w, h;
    uint32_t color;
};
#define DC_NONE     0xFF000000UL        /* bg: durchsichtig */
struct dm_text {
    int16_t x, y;
    uint32_t fg, bg;
};
struct dm_mono {
    int16_t x, y;
    uint16_t w, h;
    uint32_t fg, bg;            /* Bit 1 = fg */
};
struct dm_image {
    int16_t x, y;
    uint16_t w, h;
};
struct dm_copy {
    int16_t sx, sy, dx, dy;
    uint16_t w, h;
};

struct de {
    uint8_t type;               /* DE_* */
    uint8_t win;
    uint8_t mods;               /* NKM_* */
    uint8_t buttons;            /* 1 links, 2 rechts, 4 Mitte */
    int16_t x, y;
    uint16_t w, h;
};
#define DE_SCREEN   1           /* gleich nach dem Verbinden: w, h */
#define DE_EXPOSE   2           /* x, y, w, h neu zeichnen */
#define DE_KEY      3           /* w: Taste wie von der Konsole oder 0, h: Code
                                 * | 100h beim Loslassen */
#define DE_MOUSE    4           /* x, y, w: Rad (int16_t). Bei gedrueckter Taste
                                 * auch ausserhalb des Fensters */
#define DE_SIZE     5           /* neue Groesse w, h; danach DM_SIZED schicken */
#define DE_CLOSE    6           /* der Benutzer moechte es schliessen */
#define DE_FOCUS    7           /* w: 1 = bekommt jetzt die Tasten */

#endif
