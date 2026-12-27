/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.x - Ersatz fuer apps/wterm.c: das Fenster von TERMINAL.EXE gibt
 * es nur auf main. SSH (Quelltext wie main) lehnt -W damit ab und laeuft
 * sonst immer auf der Konsole (wt_h bleibt 0).
 */
#include "wterm.h"

unsigned wt_h, wt_rows = 24;

int wt_open(const char *name, unsigned rows) { (void)name; (void)rows; return -1; }
void wt_data(const void *d, unsigned n) { (void)d; (void)n; }
void wt_text(const char *s, unsigned n) { (void)s; (void)n; }
int wt_read(void *b, unsigned max) { (void)b; (void)max; return -1; }
unsigned wt_getc(void) { return 3; }
