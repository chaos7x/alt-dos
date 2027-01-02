/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster fuer native Programme (Anzeigedienst, display.h)
 *
 * Auftraege werden gesammelt und gehen mit dsp_event, dsp_flush oder vollem
 * Puffer hinaus. VERSUCH: noch nicht festgeschrieben. */
#ifndef DSP_H
#define DSP_H
#include <stddef.h>
#include "nk.h"
#include "display.h"
#include "look.h"

extern const struct look *look;         /* Aussehen, stellt dsp_event um */
extern int32_t dsp_in;                  /* zum Warten auf Ereignisse */

/* verbinden; ohne Anzeigedienst endet das Programm mit einer Meldung */
void dsp_start(void);
void dsp_open(uint8_t win, unsigned w, unsigned h, uint32_t ground,
              uint32_t flags, const char *title);
/* mit Ort oder zu einem anderen Fenster: DW_PLACE, DW_POPUP, DW_MODAL */
void dsp_open_at(uint8_t win, unsigned w, unsigned h, uint32_t ground,
                 uint32_t flags, const char *title, int x, int y, uint8_t owner);
void dsp_close(uint8_t win);
void dsp_title(uint8_t win, const char *s);
void dsp_fill(uint8_t win, int x, int y, unsigned w, unsigned h, uint32_t c);
void dsp_text(uint8_t win, int x, int y, const char *s, uint32_t fg, uint32_t bg);
/* Schrift der Oberflaeche: DF_UI, DF_BOLD */
void dsp_label(uint8_t win, int x, int y, const char *s, uint32_t fg, uint32_t bg,
               unsigned font);
int dsp_width(const char *s, unsigned font);
extern const uint8_t ui_width[2][256];          /* DF_UI - 1, DF_BOLD - 1 */
void dsp_clip(uint8_t win, int x, int y, unsigned w, unsigned h);       /* w = 0: aus */
void dsp_icon(uint8_t win, int x, int y, const struct symbol *s);
void dsp_state(uint8_t win, uint32_t ds);       /* DS_* */
void dsp_bare(uint8_t win, uint32_t on);           /* ohne Rahmen, DM_BARE */
void dsp_end(uint8_t win, uint32_t force);      /* DM_END */
void dsp_stay(uint8_t win);                     /* DM_STAY */
extern unsigned dsp_click;              /* Doppelklick, ms */
/* Einstellungen fuer alle Programme: erst holen (0 = ging nicht), dann aendern */
int dsp_ask(struct dm_set *s);
void dsp_set(const struct dm_set *s);
const struct look *dsp_plain(void);             /* ohne die geaenderten Farben */
/* Tasten fuer dieses Fenster, auch wenn ein anderes vorn ist (DE_HOT) */
void dsp_keys(uint8_t win, const struct dm_key *k, unsigned n);
void dsp_point(uint8_t win, int x, int y);       /* DM_POINT */
void dsp_look(uint32_t n);                      /* DM_LOOK, fuer alle */
/* Zwischenablage, CP437 mit CR LF; geht auch ohne dsp_start. put: 0 = nein. get:
 * Laenge, hoechstens max; mit d = 0 nur die Laenge */
int dsp_put_clip(unsigned kind, const char *s, uint32_t n);                 /* DK_* */
static inline int dsp_put_text(const char *s, uint32_t n) { return dsp_put_clip(DK_TEXT, s, n); }
uint32_t dsp_get_clip(unsigned kind, char *d, uint32_t max);
static inline uint32_t dsp_get_text(char *d, uint32_t max) { return dsp_get_clip(DK_TEXT, d, max); }

/* Angaben eines Programms fuer den Programm-Manager und fuer sein Fenster: ein
 * eigener Abschnitt der ELF-Datei, build.sh erzeugt ihn (mksym.py). */
struct dsp_about {
    char magic[4];              /* "ATS1" */
    uint32_t flags;             /* DA_* */
    struct symbol sym[];        /* das erste gehoert dem Fenster */
};
#define DA_WINDOW   1           /* hat ein Fenster, sonst laeuft es in TERM */
#define DA_SECTION  ".atdos"
extern const struct dsp_about dsp_about __attribute__((weak));

/* je Zeile stride Byte, Bit 7 links */
void dsp_mono(uint8_t win, int x, int y, unsigned w, unsigned h,
              const uint8_t *bits, unsigned stride, uint32_t fg, uint32_t bg);
void dsp_image(uint8_t win, int x, int y, unsigned w, unsigned h,
               const uint32_t *px, unsigned stride);
/* Bild mit einer Farbtafel, je Punkt ein Byte: viel weniger als dsp_image */
void dsp_runs(uint8_t win, int x, int y, unsigned w, unsigned h,
              const uint8_t *px, unsigned stride, const uint32_t *pal);
/* x = DI_OWN: bleibt dort; w, h: Inhalt, 0 = bleibt so gross */
void dsp_place(uint8_t win, int x, int y, unsigned w, unsigned h);
/* nur in dem, was gerade ganz neu gezeichnet wurde */
void dsp_invert(uint8_t win, int x, int y, unsigned w, unsigned h);
/* Bild der Schrift holen, um selbst Text in ein Bild zu setzen: 256 mal DF_UI_H
 * Worte, bei DF_FIXED 256 mal 16 Byte. 0 = ging nicht */
int dsp_font(unsigned font, void *d);
/* Fenster aller Programme: Zahl, hoechstens max. dsp_task: DS_* oder DT_CLOSE */
unsigned dsp_tasks(struct dm_task *t, unsigned max);
void dsp_task(uint32_t key, uint32_t what);
void dsp_copy(uint8_t win, int sx, int sy, int dx, int dy, unsigned w, unsigned h);
void dsp_sized(uint8_t win);
void dsp_send(const struct dm *m);               /* fertiger Satz */
int dsp_line(int32_t *h);                       /* zweite Verbindung (DM_VIDEO), 0 = ging nicht */
void dsp_flush(void);
/* naechstes Ereignis: 1, Frist um: 0. Endet der Dienst, endet das Programm */
int dsp_event(struct de *e, uint32_t ms);
/* 1: das naechste ist schon gelesen; vor eigenem NK_WAIT auf dsp_in fragen */
int dsp_more(void);
/* das Programm hat nichts zu tun: vor eigenem NK_WAIT rufen (DE_SYNC) */
void dsp_idle(void);
/* Eingaben aufzeichnen und abspielen: DM_JOURNAL, DM_PLAY; n = 0 hoert auf */
void dsp_journal(uint8_t win, uint32_t on);
void dsp_play(uint8_t win, const struct dm_play *p, unsigned n);

void *memcpy(void *a, const void *b, size_t n);
void *memset(void *a, int c, size_t n);
#endif
