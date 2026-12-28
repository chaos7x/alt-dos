/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Seitendatei: was ein Programm druckt
 *
 * Ein Programm rastert nicht selbst. Es schreibt auf, was auf der Seite steht, in
 * Punkten des gewaehlten Druckers, und reiht die Datei in die Warteschlange ein.
 * PRINT macht daraus im Hintergrund streifenweise das Bild und mit einem Druckmodul
 * (include/pdi.h) die Sprache des Druckers. So kostet eine Seite im Programm fast
 * nichts, und was hinter der Warteschlange liegt - Module und Anschluesse - kennt nur
 * PRINT.
 *
 * Kopf, dann Saetze: struct pgf_rec und len Byte Daten, aufgefuellt auf 4. Schrift
 * und Ausschnitt gelten ab ihrem Satz bis zum Ende der Seite. Eine Datei ohne
 * PGF_END ist ein abgebrochener Auftrag.
 *
 * VERSUCH: noch nicht festgeschrieben. */
#ifndef PAGE_H
#define PAGE_H
#include <stdint.h>

#define PGF_MAGIC   "ATSEITE1"

struct pgf_head {
    char magic[8];
    uint32_t size;              /* dieses Kopfes */
    char printer[32];           /* wie in WIN.INI */
    char title[64];             /* CP437 */
    uint16_t orient, paper;     /* wie in include/pdi.h */
    uint16_t dpi, copies;
    uint16_t color, ansi;       /* ansi: Texte in CP1252, sonst CP437 */
};
struct pgf_rec {
    uint16_t type, a;
    uint32_t len;
    int32_t x, y, w, h;         /* ab der Ecke des bedruckbaren Teils */
    uint32_t fg, bg;            /* RRGGBB; bg PGF_NONE = durchsichtig */
};
#define PGF_NONE    0xFFFFFFFFUL
enum {
    PGF_PAGE = 1,               /* eine Seite beginnt */
    PGF_ENDPAGE,
    PGF_FILL,                   /* fg */
    PGF_FONT,                   /* Daten: struct pgf_font */
    PGF_TEXT,                   /* w, h: so gross ist er */
    PGF_MONO,                   /* 1 Bit je Punkt, 1 = fg, a Byte je Zeile */
    PGF_PIC,                    /* 256 Farben (00RRGGBB), dann 1 Byte je Punkt; */
    PGF_RGB,                    /* 4 Byte je Punkt. fg, bg: so viele Punkte breit und
                                 * hoch sind die Daten, w und h auf dem Papier */
    PGF_CLIP,                   /* w = 0: keiner mehr */
    PGF_END
};
struct pgf_font { char face[32]; uint16_t em; uint8_t bold, ital, line, rsv[3]; };

#endif
