/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Programme finden, ansehen und starten (Programm-Manager und
 * Datei-Manager; braucht FAPI32) */
#ifndef RUN_H
#define RUN_H
#include "ui.h"
/* erstes Wort der Befehlszeile, auch in "..."; liefert, was danach kommt */
const char *run_word(const char *s, char *d, unsigned max);
/* ganzer Name des Programms: Verzeichnis dir ("" = keins), dann PATH */
int run_find(const char *cmd, const char *dir, char *p, unsigned max);
/* Abschnitt .atdos: Anzahl der Symbole oder -1; Symbol nr nach s. flags: DA_* */
int run_about(const char *path, unsigned nr, struct symbol *s, uint32_t *flags);
/* starten: Fensterprogramme selbst, andere in TERM, Texte in NOTEPAD. small: als
 * Symbol. Fehler meldet es selbst (Titel who), dann 0 */
int run_start(struct ui_win *me, const char *who, const char *title, const char *cmd,
              const char *dir, int small);
#endif
