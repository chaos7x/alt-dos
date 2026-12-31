/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Drucken aus Programmen: Drucker, Einstellungen, Seitendatei
 *
 * Kennt keine Fenster: gui/print.c macht daraus einen DC fuer die Programme der
 * FAPI32, der Editor ruft es direkt. */
#ifndef PRN_H
#define PRN_H
#include "../include/page.h"
#include "pdr32.h"
#include "../../include/pdi.h"

struct prn_dev {                        /* print/mkprn.c schreibt die Liste */
    char name[32];
    uint8_t mod, dev;                   /* Druckmodul, Geraet darin */
    uint16_t caps, defdpi, res[5];      /* 0 = Ende */
};
extern const struct prn_dev prn_devs[];
extern const unsigned prn_ndev;

struct prn_set {
    const struct prn_dev *d;
    char port[32];                      /* "LPT1:", "FILE:" */
    unsigned orient, paper, dpi, copies, color;
    unsigned pw, ph, ox, oy, w, h;      /* Papier, Rand, bedruckbar in Punkten */
};
/* name 0: der Standarddrucker (es gibt immer einen) */
void prn_load(struct prn_set *s, const char *name);
void prn_opts(struct prn_set *s);       /* Papier, Lage ... fuer d an port */
void prn_save(const struct prn_set *s); /* alles ausser Anschluss und Kopien */
void prn_geom(struct prn_set *s);       /* Masse; vorher gueltig machen */
const char *prn_paper(const struct prn_dev *d, unsigned i, unsigned *id);  /* 0 = Ende */

/* Seitendatei. Immer nur eine zugleich; 0 = geht nicht */
int  pg_open(const struct prn_set *s, const char *title, int ansi);
void pg_rec(unsigned type, unsigned a, int x, int y, int w, int h, uint32_t fg, uint32_t bg,
            const void *p, unsigned len);
void pg_more(const void *p, unsigned len);      /* Daten in Stuecken: pg_rec mit p = 0 */
void pg_font(const char *face, unsigned em, unsigned bold, unsigned ital, unsigned line);
int  pg_close(int ok);                  /* einreihen bzw. wegwerfen; 0 = ging nicht */
int  pg_bad(void);                      /* 1 = es ging etwas nicht auf die Platte */

/* Fliesstext in AT Mono, 10 Punkt, mit Titel und Seitenzahl. next liefert die naechste
 * Zeile (ohne Zeilenende, Tabulatoren erlaubt) und ihre Laenge, -1 = Ende. 0 = ging nicht */
int  prn_text(const char *title, int ansi, int (*next)(char *b, int max));

#endif
