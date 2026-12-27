/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * COMM.EXE - zwei sortierte Dateien zeilenweise abgleichen, wie comm von
 * Linux:
 *   COMM [-1] [-2] [-3] [-i] Datei1 Datei2
 * Spalte 1 nur in Datei1, 2 nur in Datei2, 3 in beiden. Die Reihenfolge
 * ist die der Zeichennummern; SORT ordnet ohne Gross/klein - dafuer -i.
 */
#include "fapi.h"
#include "util.h"
#define PROG "COMM"
#define TA_RD 2048
#include "targ.h"
#define TI_NOIN
#include "textin.h"

#define LMAX 2048
static struct rd f[2];
static char l[2][LMAX + 1], last[2][LMAX + 1];
static int have[2], warned, o_i;
static int show[4] = { 0, 1, 1, 1 };

static void usage(void)
{
    puts("Vergleicht zwei sortierte Dateien Zeile f\x81r Zeile (wie comm von Linux).\r\n\r\n"
         "COMM [-1] [-2] [-3] [-i] Datei1 Datei2\r\n\r\n"
         "Spalte 1: nur in Datei1, Spalte 2: nur in Datei2, Spalte 3: in beiden.\r\n"
         "  -1 -2 -3  diese Spalte weglassen     -i  Gro\xE1/klein egal (wie SORT ordnet)\r\n\r\n"
         "Beispiel, was in beiden steht: COMM -i -1 -2 A.TXT B.TXT\r\n");
}

static int cmp(const char *a, const char *b)
{
    unsigned char x, y;
    do {
        x = (unsigned char)(o_i ? up(*a) : *a);
        y = (unsigned char)(o_i ? up(*b) : *b);
        a++;
        b++;
    } while (x && x == y);
    return x < y ? -1 : x > y;
}

static void next(int i)
{
    int c;
    unsigned n = 0;
    if (have[i])
        scopy(last[i], l[i], sizeof(last[i]));
    while ((c = rd_get(&f[i])) >= 0 && c != '\n')
        if (c != '\r' && n < LMAX)
            l[i][n++] = (char)c;
    l[i][n] = 0;
    if (have[i] && (n || c >= 0) && !warned && cmp(last[i], l[i]) > 0) {
        fail("nicht sortiert: ", op((unsigned)i));
        warned = 1;
    }
    have[i] = n || c >= 0;
}

static void out(int col, const char *s)
{
    int i;
    if (!show[col])
        return;
    for (i = 1; i < col; i++)
        if (show[i])
            to_put('\t');
    to_str(s);
    to_str("\r\n");
}

void main(void)
{
    char o;
    int r;

    ta_open();
    while ((o = opt_next("123i")) != 0)
        if (o == 'i')
            o_i = 1;
        else
            show[o - '0'] = 0;
    if (nops != 2) {
        usage();
        DosExit(2);
    }
    f[0].h = open_in(op(0));
    f[1].h = open_in(op(1));
    if (FAPI_FAILED(f[0].h) || FAPI_FAILED(f[1].h))
        DosExit(1);
    next(0);
    next(1);
    while (have[0] || have[1]) {
        r = !have[1] ? -1 : !have[0] ? 1 : cmp(l[0], l[1]);
        out(r < 0 ? 1 : r ? 2 : 3, r > 0 ? l[1] : l[0]);
        if (r <= 0)
            next(0);
        if (r >= 0)
            next(1);
    }
    to_flush();
    DosExit(warned);
}
