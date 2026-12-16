/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SWPTEST.EXE - Test fuer die seitenweise Auslagerung (6.6,
 * docs/OPTIMIERUNG.md A1: behaltene Plaetze in der Auslagerungsdatei):
 *
 *   SWPTEST [n] [runden]
 *
 * Legt n Segmente zu 64 KB an (Vorgabe 48 = 3 MB, mehr als auf einem
 * Rechner mit 4 MB frei ist) und laeuft runden-mal (Vorgabe 6) ueber alle:
 * jede Seite wird geprueft, danach wird jede zweite Seite neu beschrieben
 * (Muster der Runde), die anderen bleiben unveraendert. So gehen Seiten
 * unveraendert (ohne Schreiben, Platz behalten) und veraendert (in
 * denselben Platz) hinaus und wieder herein. Jeder Fehler wird gemeldet.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

#define NMAX 200
static unsigned sel[NMAX];
static unsigned char gen[NMAX][16];     /* Runde des Musters je Seite    */
static char args[FAPI_ARGLEN];

static unsigned val(unsigned s, unsigned pg, unsigned i, unsigned g)
{
    return (unsigned)(s ^ (pg << 11) ^ (i * 7) ^ (g * 0x9E37U));
}

static void put(unsigned s, unsigned pg, unsigned g)
{
    unsigned __far *p = MK_FP(s, pg << 12);
    unsigned i;
    for (i = 0; i < 2048; i++)
        p[i] = val(s, pg, i, g);
}

static unsigned bad(unsigned s, unsigned pg, unsigned g)
{
    unsigned __far *p = MK_FP(s, pg << 12);
    unsigned i;
    for (i = 0; i < 2048; i++)
        if (p[i] != val(s, pg, i, g))
            return 1;
    return 0;
}

static unsigned num(char *a, unsigned d)
{
    unsigned v = 0;
    if (*a < '0' || *a > '9')
        return d;
    while (*a >= '0' && *a <= '9')
        v = v * 10 + (*a++ - '0');
    return v;
}

void main(void)
{
    unsigned n, rounds, r, i, pg, s, errs = 0;
    char *a;

    DosGetArgs(args);
    a = skip(args);
    n = num(a, 48);
    a = next_word(a);
    rounds = num(a, 6);
    if (n > NMAX)
        n = NMAX;
    for (i = 0; i < n; i++) {
        if ((s = DosAllocSeg(0)) == FAPI_ERROR)
            break;
        sel[i] = s;
        for (pg = 0; pg < 16; pg++) {
            put(s, pg, 0);
            gen[i][pg] = 0;
        }
    }
    n = i;
    puts("SWPTEST: ");
    put_num(n, 0, 0);
    puts(" Segmente zu 64 KB\r\n");
    for (r = 1; r <= rounds; r++) {
        for (i = 0; i < n; i++)
            for (pg = 0; pg < 16; pg++) {
                if (bad(sel[i], pg, gen[i][pg]))
                    errs++;
                if (((pg + i + r) & 1) == 0) {
                    put(sel[i], pg, r);
                    gen[i][pg] = (unsigned char)r;
                }
            }
        puts("Runde ");
        put_num(r, 0, 0);
        puts(": ");
        put_num(errs, 0, 0);
        puts(" Fehler\r\n");
    }
    puts(errs ? "SWPTEST: FEHLER\r\n" : "SWPTEST: alles gleich\r\n");
    DosExit(errs ? 1 : 0);
}
