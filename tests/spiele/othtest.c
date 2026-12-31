/* SPDX-License-Identifier: GPL-2.0-or-later */
/* othtest.c - Vergleich der Rechner von Reversi, siehe othtest.sh */
#include <stdio.h>
#include "old.c"
#include "../../apps/othello.c"

int oth_idle(void) { return 0; }
static unsigned short null(void) { return 0; }

int main(int ac, char **av)
{
    int g, l, ply, x, y, bad = 0, n = 0, from = atoi(av[1]), to = atoi(av[2]), max = atoi(av[3]);
    int sq[8][8] = { 0 };
    for (g = from; g < to; g++) {
        BOARD o;
        struct oboard b;
        int who = g & 1 ? PLAYER : COMPUTER;
        srandom(g);
        memset(&o, 0, sizeof(o));
        o.sField[3][3] = o.sField[4][4] = PLAYER;
        o.sField[3][4] = o.sField[4][3] = COMPUTER;
        for (ply = 0; ply < 60; ply++, who = 6 - who) {
            int k = 0, mv[64];
            for (x = 0; x < 64; x++)
                b.f[x / 8][x % 8] = o.sField[x / 8][x % 8];
            for (x = 0; x < 8; x++)
                for (y = 0; y < 8; y++) {
                    int c = fIsMovePossible(o, x, y, who);
                    if (c != oth_can(&b, x, y, who)) bad++;
                    if (c) mv[k++] = x * 8 + y;
                    if (sSquare(o, who, 6 - who, x, y) != square(&b, who, x, y)) sq[x][y]++;
                }
            for (l = 2; who == COMPUTER && l <= max; l++, n++) {
                short ax = -1, ay = -1, bx = -1, by = -1;
                BOOL f;
                int q;
                sOthello(o, 0, 0, 0, l, COMPUTER, &ax, &ay, &f, 0);
                q = oth_think(&b, l, null, &bx, &by);
                if (q != f || (q && (ax != bx || ay != by))) bad++;
            }
            if (k) {
                int m = mv[random() % k];
                MakeMove(&o, m / 8, m % 8, who, 1, 0, 0, 0, 0);
                oth_move(&b, m / 8, m % 8, who);
                for (x = 0; x < 64; x++)
                    if (b.f[x / 8][x % 8] != o.sField[x / 8][x % 8]) bad++;
            }
        }
    }
    printf("%d Suchen, %d Abweichungen\n", n, bad);
    for (x = 0; x < 64; x++)
        if (sq[x / 8][x % 8]) printf("Bewertung Feld %d,%d: %d-mal anders\n", x / 8, x % 8, sq[x / 8][x % 8]);
    return bad != 0;
}
