/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * othello.c - Regeln und Rechner fuer Reversi (REVERSI.EXE)
 *
 * Aus "Othello" von Peter Wansch (OS/2 PM, 1994) in der Win16-Fassung des
 * osFree-Projekts:
 *   Copyright (c) 1994 Peter Wansch
 *   Copyright (c) 2002-2026 osFree Project, https://www.osfree.org
 * (applications/reversi, Stand ef81d0d; Lizenz LICENSES/BSD-3-Clause.txt).
 *
 * Geaendert fuer AT-DOS (30.12.2026): Suche und Bewertung ohne Kopien des
 * Bretts auf dem Stapel, die acht Richtungen und die acht Spiegelungen des
 * Bretts je einmal statt achtmal. Die Zuege sind dieselben (1.530 Suchen
 * verglichen, tests/spiele/othtest.sh); berichtigt ist nur ein Schreibfehler
 * der Vorlage in der Bewertung eines Randfelds (Spalte 7, Zeile 5).
 */
#include "othello.h"

#define IND 32767

static const signed char dir[8][2] = {
    { 0, 1 }, { 0, -1 }, { -1, 0 }, { 1, 0 }, { 1, 1 }, { 1, -1 }, { -1, -1 }, { -1, 1 } };

/* gegnerische Steine, die ein Zug auf x, y in Richtung d umdreht */
static short run(const struct oboard *b, short x, short y, short who, short d)
{
    short dx = dir[d][0], dy = dir[d][1], n = 0, opp = O_OPP(who);
    for (;;) {
        x += dx;
        y += dy;
        if ((x | y) & ~7)
            return 0;
        if (b->f[x][y] != opp)
            return b->f[x][y] == who ? n : 0;
        n++;
    }
}

int oth_can(const struct oboard *b, short x, short y, short who)
{
    short d;
    if (b->f[x][y] != O_EMPTY)
        return 0;
    for (d = 0; d < 8; d++)
        if (run(b, x, y, who, d))
            return 1;
    return 0;
}

int oth_pass(const struct oboard *b, short who)
{
    short x, y;
    for (x = 0; x < 8; x++)
        for (y = 0; y < 8; y++)
            if (oth_can(b, x, y, who))
                return 0;
    return 1;
}

/* ---- Bewertung ------------------------------------------------------------- */
/* Wert eines umgedrehten Steins auf x, y; b ist das Brett vor dem Zug */
static short flipped(const struct oboard *b, short x, short y, short who)
{
    static const short v[4][4] = {
        { 0, 255, 0, 5 }, { 255, 0, -10, 2 }, { 0, -10, -5, 2 }, { 5, 2, 2, 20 } };
    short ex = x < 4 ? x : 7 - x, ey = y < 4 ? y : 7 - y;
    short cx = x < 4 ? 0 : 7, cy = y < 4 ? 0 : 7;
    if (ex == 0 && ey == 2)
        return b->f[x][cy] == who && b->f[x][cy ? 6 : 1] == who ? 150 : 2;
    if (ey == 0 && ex == 2)
        return b->f[cx][y] == who && b->f[cx ? 6 : 1][y] == who ? 150 : 2;
    return v[ex][ey];
}

/* Lage des Felds x, y fuer own. Das Brett wird so gespiegelt, dass das Feld
   im Dreieck links oben liegt: F(0, 0) ist die naechste Ecke, F(1, 0) liegt
   daneben an der langen Seite */
#define F(a, c) p[(a) * sx + (c) * sy]
static short square(const struct oboard *b, short own, short x, short y)
{
    const unsigned char *p = &b->f[0][0];
    short sx = 8, sy = 1, opp = O_OPP(own), i, t;
    if (x > 3) { p += 56; sx = -8; x = 7 - x; }
    if (y > 3) { p += 7; sy = -1; y = 7 - y; }
    if (x < y) {
        t = x; x = y; y = t;
        t = sx; sx = sy; sy = t;
    }
    if (y == 0)
        switch (x) {
        case 0:                                 /* Ecke                   */
            for (i = 0; i < 2; i++) {
                if (F(1, 0) == O_EMPTY && F(2, 0) == own && F(2, 1) == own)
                    return F(6, 0) == own ? 100 : 150;
                t = sx; sx = sy; sy = t;
            }
            return F(1, 0) != O_EMPTY || F(0, 1) != O_EMPTY ? 400 : 255;
        case 1:                                 /* neben der Ecke         */
            if (F(0, 0) == own) return 175;
            if (F(0, 0) == opp) return 2;
            for (i = 2; i < 8; i++) {
                if (F(i, 0) == opp) return -100;
                if (F(i, 0) != O_EMPTY) continue;
                if (i < 4) return -150;
                if (i == 4) return F(3, 1) == opp ? 10 : -150;
                if (i == 5) return 10;
                if (i == 6) return F(5, 1) == own ? -225 : 10;
            }
            return 175;
        case 2:
            if (F(3, 0) != O_EMPTY) return F(2, 1) == O_EMPTY ? 35 : 12;
            if (F(4, 0) == opp) return 25;
            return F(4, 0) == O_EMPTY && F(5, 0) == own ? 35 : 12;
        default:
            if (F(4, 0) == O_EMPTY) return F(5, 0) == opp ? 30 : 12;
            return F(4, 0) == F(2, 0) ? 30 : 12;
        }
    if (y == 1)
        switch (x) {
        case 1:                                 /* schraeg vor der Ecke   */
            if (F(0, 0) == own) return 100;
            if (F(0, 0) == opp) return 2;
            return F(6, 0) == opp || F(0, 6) == opp ? -100 : -200;
        case 2:
            if (F(1, 0) != O_EMPTY && F(2, 0) != O_EMPTY) return 25;
            return F(3, 0) == opp ? 5 : -5;
        default:
            return F(2, 1) != O_EMPTY || F(4, 1) != O_EMPTY ? 30 : 18;
        }
    if (y == 2) {
        if (x == 2)
            return F(3, 2) != O_EMPTY && F(2, 3) != O_EMPTY ? 50 : 20;
        return F(3, 1) != O_EMPTY || F(2, 2) != O_EMPTY ? 40 : 20;
    }
    return 0;                                   /* die vier in der Mitte  */
}

/* Brett nach dem Zug von who auf mx, my: Beweglichkeit und Lage */
static short rate(const struct oboard *b, short mx, short my, short who)
{
    short x, y, n = 0, m = 0;
    for (x = 0; x < 8; x++)
        for (y = 0; y < 8; y++) {
            short bx = x == 1 || x == 6, by = y == 1 || y == 6, e;
            if (!oth_can(b, x, y, who))
                continue;
            n++;
            e = b->f[x < 4 ? 0 : 7][y < 4 ? 0 : 7] == O_EMPTY;
            if (bx && by)
                m += e ? 0 : 40;
            else if ((bx && (y == 0 || y == 7)) || (by && (x == 0 || x == 7)))
                m += e ? 20 : 40;
            else
                m += 40;
        }
    if (n == 1)
        m = 0;
    m += square(b, who, mx, my);
    return who == O_COMPUTER ? m : -m;
}

/* ---- Zuege -------------------------------------------------------------------- */
/* Zug ausfuehren; old != 0 (Brett davor): bewerten */
static short flip(struct oboard *b, short x, short y, short who, const struct oboard *old)
{
    static const signed char dv[4] = { 0, 0, 5, 15 };
    short d, i, nd = 0, v = 0;
    b->f[x][y] = (unsigned char)who;
    for (d = 0; d < 8; d++) {
        i = run(b, x, y, who, d);
        if (i)
            nd++;
        for (; i > 0; i--) {
            short tx = x + i * dir[d][0], ty = y + i * dir[d][1];
            b->f[tx][ty] = (unsigned char)who;
            if (old)
                v += flipped(old, tx, ty, who);
        }
    }
    v -= nd > 3 ? 20 : nd ? dv[nd] : 20;
    return who == O_COMPUTER ? v : -v;
}

void oth_move(struct oboard *b, short x, short y, short who)
{
    flip(b, x, y, who, 0);
}

static signed char stop;

static short search(const struct oboard *old, short x, short y, short level, short max,
                    short who, short prev)
{
    struct oboard b;
    short v, min = IND;
    for (v = 0; v < 64; v++)
        b.f[0][v] = old->f[0][v];
    if (level == 2 && !stop && oth_idle())
        stop = 1;
    prev += flip(&b, x, y, who, old);
    prev += rate(&b, x, y, who);
    if (level == max)
        return prev;
    who = O_OPP(who);
    for (x = 0; x < 8 && !stop; x++)
        for (y = 0; y < 8; y++)
            if (oth_can(&b, x, y, who)) {
                v = search(&b, x, y, level + 1, max, who, prev);
                if (v < min)
                    min = v;
            }
    return min;
}

int oth_think(const struct oboard *b, short level, unsigned short (*rnd)(void),
              short *px, short *py)
{
    static unsigned char best[64];
    short x, y, v, n = 0, max = -IND;
    stop = 0;
    for (x = 0; x < 8; x++)
        for (y = 0; y < 8; y++) {
            if (!oth_can(b, x, y, O_COMPUTER))
                continue;
            v = search(b, x, y, 1, level, O_COMPUTER, 0);
            if (stop)
                return 0;
            if (v > max) {
                max = v;
                n = 0;
            }
            if (v == max)
                best[n++] = (unsigned char)(x << 3 | y);
        }
    if (!n)
        return 0;
    v = best[rnd() % n];
    *px = v >> 3;
    *py = v & 7;
    return 1;
}
