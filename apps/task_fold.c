/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FOLD.EXE - lange Zeilen umbrechen, wie fold von Linux:
 *   FOLD [-w Breite] [-s] [-b] [Datei...]
 */
#include "fapi.h"
#include "util.h"
#define PROG "FOLD"
#define TA_FILES
#include "targ.h"
#include "textin.h"

#define WMAX 2000
static char l[WMAX + 2];
static unsigned width = 80;
static int o_s, o_b, rc;

static void usage(void)
{
    puts("Bricht lange Zeilen um (wie fold von Linux).\r\n\r\n"
         "FOLD [-w Breite] [-s] [-b] [Datei...]\r\n\r\n"
         "  -w  h\x94" "chstens so viele Spalten (Vorgabe 80, bis 2000)\r\n"
         "  -s  an Leerzeichen umbrechen, wo es geht\r\n"
         "  -b  Bytes z\x84hlen: Tabulator gilt als ein Zeichen\r\n");
}

static unsigned adv(unsigned col, char c)       /* Spalte nach c         */
{
    if (!o_b) {
        if (c == '\t')
            return (col & ~7U) + 8;
        if (c == '\b')
            return col ? col - 1 : 0;
        if (c == '\r')
            return 0;
    }
    return col + 1;
}

static void put_n(unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        to_put(l[i]);
}

static void one(const char *name)
{
    unsigned h = open_in(name), n = 0, col = 0, i, k;
    int c;
    if (FAPI_FAILED(h)) {
        rc = 1;
        return;
    }
    ti_open(h);
    while ((c = ti_get()) >= 0) {
        if (c == '\n' || (c == '\r' && !o_b)) {
            put_n(n);
            to_put((char)c);
            n = col = 0;
            continue;
        }
        while (n && adv(col, (char)c) > width) {
            k = n;
            if (o_s) {
                for (i = n; i && l[i - 1] != ' ' && l[i - 1] != '\t'; i--)
                    ;
                if (i)
                    k = i;
            }
            put_n(k);
            to_str("\r\n");
            for (i = k, col = 0; i < n; i++) {
                l[i - k] = l[i];
                col = adv(col, l[i]);
            }
            n -= k;
        }
        l[n++] = (char)c;
        col = adv(col, (char)c);
        if (n > WMAX) {                 /* nur Rueckschritte: weg damit  */
            put_n(n);
            n = 0;
        }
    }
    put_n(n);
    if (h != STDIN)
        DosClose(h);
}

void main(void)
{
    char o;

    ta_open();
    while ((o = opt_next("w:sb")) != 0)
        switch (o) {
        case 'w': width = (unsigned)num(opt_arg); break;
        case 's': o_s = 1; break;
        case 'b': o_b = 1; break;
        }
    if (!width || width > WMAX) {
        usage();
        DosExit(2);
    }
    each_file(one);
    to_flush();
    DosExit(rc);
}
