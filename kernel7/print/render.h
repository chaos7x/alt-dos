/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Seitendateien fuer PRINT (apps/task_print.c): liest sich wie die Datei,
 * liefert aber schon die Daten fuer den Drucker. Andere Dateien kommen unveraendert */
#ifndef RENDER_H
#define RENDER_H
void     src_open(unsigned h);
unsigned src_read(unsigned h, void *b, unsigned n);     /* wie DosRead */
unsigned long src_done(unsigned long sent);     /* fertig, in Byte der Datei */
/* Abbruch: was der Drucker noch braucht, damit er nicht mitten im Bild stehenbleibt */
unsigned src_abort(void *b, unsigned n);        /* 0 = nichts mehr */
#endif
