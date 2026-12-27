/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wterm.h - SSH.EXE und TELNET.EXE hinter dem Fenster von TERMINAL.EXE
 *
 * TERMINAL legt eine Named Pipe an (eine Leitung in beide Richtungen) und
 * startet das Programm losgeloest mit "-W Pipe Zeilen". Hinein kommen die
 * Tasten fertig als Bytes fuer die Gegenseite, hinaus geht der Datenstrom des
 * Servers unveraendert; das Fenster wertet ihn aus. Eigene Texte (CP437)
 * stehen zwischen CSI ?437h und CSI ?437l, weil das Fenster sonst den
 * Zeichensatz des Servers erwartet (vt.h). Schliesst eine Seite die Pipe,
 * endet die Verbindung.
 */
#ifndef WTERM_H
#define WTERM_H

extern unsigned wt_h;                   /* Pipe, 0 = nicht am Fenster     */
extern unsigned wt_rows;                /* Zeilen des Fensters            */

int  wt_open(const char *name, unsigned rows);          /* 0 = ok        */
void wt_data(const void *d, unsigned n);                /* vom Server     */
void wt_text(const char *s, unsigned n);                /* eigener Text   */
/* Tasten, ohne zu warten -> Anzahl; -1 = Fenster zu */
int  wt_read(void *b, unsigned max);
/* eine Taste, wartet; Pfeiltasten u. a. werden uebergangen; 3 (Strg+C),
   wenn das Fenster zu ist */
unsigned wt_getc(void);

#endif
