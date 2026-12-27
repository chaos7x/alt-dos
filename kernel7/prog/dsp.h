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

extern int32_t dsp_in;                  /* zum Warten auf Ereignisse */

/* verbinden; ohne Anzeigedienst endet das Programm mit einer Meldung */
void dsp_start(void);
void dsp_open(uint8_t win, unsigned w, unsigned h, uint32_t ground,
              uint32_t flags, const char *title);
void dsp_close(uint8_t win);
void dsp_title(uint8_t win, const char *s);
void dsp_fill(uint8_t win, int x, int y, unsigned w, unsigned h, uint32_t c);
void dsp_text(uint8_t win, int x, int y, const char *s, uint32_t fg, uint32_t bg);
/* je Zeile stride Byte, Bit 7 links */
void dsp_mono(uint8_t win, int x, int y, unsigned w, unsigned h,
              const uint8_t *bits, unsigned stride, uint32_t fg, uint32_t bg);
void dsp_image(uint8_t win, int x, int y, unsigned w, unsigned h,
               const uint32_t *px, unsigned stride);
void dsp_copy(uint8_t win, int sx, int sy, int dx, int dy, unsigned w, unsigned h);
void dsp_sized(uint8_t win);
void dsp_flush(void);
/* naechstes Ereignis: 1, Frist um: 0. Endet der Dienst, endet das Programm */
int dsp_event(struct de *e, uint32_t ms);
/* 1: das naechste ist schon gelesen; vor eigenem NK_WAIT auf dsp_in fragen */
int dsp_more(void);

void *memcpy(void *a, const void *b, size_t n);
void *memset(void *a, int c, size_t n);
#endif
