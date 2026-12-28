/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Menues, Dialoge und Bedienelemente fuer native Fenster
 *
 * Aussehen zwischen Windows 3.1 und dem Presentation Manager. Alles zeichnet das
 * Programm selbst ueber dsp.h, der Dienst weiss nichts davon. Menue und Dialog
 * sind Schleifen: der Aufruf kehrt zurueck, wenn der Benutzer fertig ist, andere
 * Fenster des Programms werden so lange weiter gezeichnet.
 *
 * Texte sind CP437. "&" steht vor dem Buchstaben fuer die Taste.
 * VERSUCH: noch nicht festgeschrieben. */
#ifndef UI_H
#define UI_H
#include "dsp.h"


/* Tasten: Zeichen (UI_CHAR) oder Taste (UI_CODE), das andere ist 0; der
 * Ziffernblock schickt je nach Num eins von beiden */
#define UI_CODE(e)  ((e)->w > 32 && (e)->w < 0x100 ? 0 : (e)->h & 0x7F)
#define UI_DOWN(e)  (!((e)->h & 0x100))
#define UI_CHAR(e)  ((e)->w < 0x100 ? (uint8_t)(e)->w : 0)
#define UK_ESC      0x01
#define UK_BACK     0x0E
#define UK_TAB      0x0F
#define UK_ENTER    0x1C
#define UK_SPACE    0x39
#define UK_F(n)     (0x3A + (n))        /* F1 bis F10 */
#define UK_HOME     0x47
#define UK_UP       0x48
#define UK_PGUP     0x49
#define UK_LEFT     0x4B
#define UK_RIGHT    0x4D
#define UK_END      0x4F
#define UK_DOWN     0x50
#define UK_PGDN     0x51
#define UK_DEL      0x53

struct ui_item {
    const char *text;                   /* "&\x99" "ffnen\tEingabe"; 0: Strich */
    uint16_t id;
    uint8_t flags;
};
#define UI_GRAY     1
#define UI_CHECK    2
struct ui_menu {
    const char *text;
    struct ui_item *item;
    unsigned n;
};

/* Fenster. paint: alles neu, was x, y, w, h beruehrt; der Grund ist schon in
 * der Grundfarbe. Koordinaten zaehlen ab dem Inhalt, die Menueleiste gehoert
 * dazu (UI_BAR hoch). event bekommt alles, was ui.c nicht selbst erledigt */
struct ui_win {
    uint8_t id;
    int w, h;
    struct ui_menu *menu;
    unsigned nmenu;
    void (*paint)(struct ui_win *u, int x, int y, int w, int h);
    void (*command)(struct ui_win *u, unsigned id);
    void (*event)(struct ui_win *u, struct de *e);
    int state, x, y;                    /* aus DE_PLACE */
    struct ui_win *next;                /* ui.c */
};
#define UI_BAR      19

void ui_open(struct ui_win *u, uint32_t ground, uint32_t flags, const char *title,
             int x, int y, struct ui_win *owner);
void ui_close(struct ui_win *u);
/* Menue an der Stelle x, y im Inhalt, key: mit den Tasten. 0 = nichts gewaehlt */
unsigned ui_menu_at(struct ui_win *u, int x, int y, const struct ui_menu *m, int key);
int  ui_next(struct de *e, uint32_t ms);        /* 0 = Frist um */
void ui_dispatch(struct de *e);
/* Maus festhalten: naechste Bewegung, 0 = losgelassen. Anderes laeuft weiter */
int  ui_track(struct ui_win *u, struct de *e);
int  ui_double(const struct de *e);             /* zweiter Klick an der Stelle */

/* Zeichnen */
void ui_box(uint8_t win, int x, int y, int w, int h, int sunk); /* Rand, 2 dick */
void ui_edge(uint8_t win, int x, int y, int w, int h, uint32_t c);
void ui_amp(uint8_t win, int x, int y, const char *s, uint32_t fg);
void ui_fit(char *d, const char *s, int w, unsigned font);      /* kuerzen, d >= 128 */

/* Bildlaufleiste, UI_SB breit und h lang: pos 0 bis max, page = wieviel man sieht */
#define UI_SB       17
struct ui_scroll {
    int x, y, h, pos, max, page, line;
    int across;                         /* waagerecht */
};
void ui_scroll_paint(uint8_t win, const struct ui_scroll *s);
/* bis die Taste losgelassen ist; moved, sooft sich pos aendert */
void ui_scroll_mouse(struct ui_win *u, struct ui_scroll *s, const struct de *e,
                     void (*moved)(void *), void *arg);

/* Dialoge */
struct ui_ctl {
    uint8_t type, flags;
    uint16_t id;
    int16_t x, y, w, h;
    char *text;                 /* UC_EDIT: Puffer */
    int value;                  /* CHECK, RADIO: 0/1; LIST: Zeile oder -1 */
    unsigned n;                 /* EDIT: Groesse des Puffers; LIST: Zeilen */
    const char *(*row)(unsigned i);     /* LIST */
    const struct symbol *sym;   /* ICON */
    int top, caret, all;        /* ui.c: erste Zeile bzw. Punkt, Schreibmarke, markiert */
};
enum { UT_LABEL, UT_BUTTON, UT_CHECK, UT_RADIO, UT_EDIT, UT_LIST, UT_ICON, UT_GROUP };
#define UF_DEFAULT  1           /* BUTTON: Eingabetaste */
#define UF_END      2           /* BUTTON: beendet den Dialog mit id */
#define UF_GRAY     4
#define UF_FIXED    8           /* EDIT: nur ansehen */
#define UF_KEYS     16          /* EDIT: Strg+Taste, Zeichen und F-Tasten nicht eintragen,
                                 * hook liest ui_key und setzt text */
extern const struct de *ui_key;
#define UI_OK       1
#define UI_CANCEL   2
#define UI_YES      3
#define UI_NO       4
#define UI_CHANGED  0x8000      /* hook: Element c hat sich geaendert (sonst: Knopf
                                 * gedrueckt oder Zeile doppelt geklickt) */

/* hook(c, was): 0 = weiter, sonst endet der Dialog damit. Bei Knoepfen mit UF_END
 * wird er vorher gefragt: -1 = doch nicht. Darf fehlen */
int ui_dialog(struct ui_win *owner, const char *title, int w, int h,
              struct ui_ctl *c, unsigned n, int (*hook)(struct ui_ctl *c, unsigned what));
void ui_refresh(struct ui_ctl *c);      /* aus hook: c neu zeichnen */
#define UM_OK       0
#define UM_OKCANCEL 1
#define UM_YESNO    2
#define UM_YESNOCANCEL 3
int ui_message(struct ui_win *owner, const char *title, const char *text, int kind);

unsigned ui_len(const char *s);
void ui_copy(char *d, const char *s, unsigned max);
void ui_add(char *d, const char *s, unsigned max);
#endif
