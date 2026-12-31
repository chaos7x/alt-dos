/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * othello.h - Regeln und Rechner fuer Reversi (othello.c)
 */
#ifndef OTHELLO_H
#define OTHELLO_H

#define O_EMPTY    0
#define O_PLAYER   1
#define O_COMPUTER 5
#define O_OPP(w)   (6 - (w))

struct oboard { unsigned char f[8][8]; };       /* f[Spalte][Zeile]       */

int  oth_can(const struct oboard *b, short x, short y, short who);
int  oth_pass(const struct oboard *b, short who);       /* kein Zug moeglich */
void oth_move(struct oboard *b, short x, short y, short who);
/* besten Zug fuer O_COMPUTER suchen, level 2 bis 5 -> 0 = keiner bzw.
   abgebrochen. rnd waehlt unter gleich guten Zuegen */
int  oth_think(const struct oboard *b, short level, unsigned short (*rnd)(void),
               short *px, short *py);

/* vom Programm: wird beim Rechnen immer wieder gerufen, != 0 = abbrechen */
int  oth_idle(void);
#endif
