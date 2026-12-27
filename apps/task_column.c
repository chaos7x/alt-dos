/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * COLUMN.EXE - Text in Spalten setzen, wie column von Linux:
 *   COLUMN [-t] [-s Zeichen] [-o Text] [-x] [-c Breite] [Datei...]
 * -t richtet die Woerter der Zeilen als Tabelle aus; sonst werden die
 * Zeilen nebeneinander auf die Bildschirmbreite verteilt (-x zeilenweise).
 * Der Text liegt in 64-KB-Segmenten, eine Zeile nie ueber die Grenze.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#define PROG "COLUMN"
#define TA_FILES
#include "targ.h"
#include "textin.h"

#define NSEG  32                        /* 2 MB Text                     */
#define NLINE 16000                     /* Verzeichnis: 4 Byte je Zeile  */
#define LMAX  2000
#define NCOL  64
static unsigned seg[NSEG], ns, off, isel, nl;
static unsigned wid[NCOL], width = 80;
static char in_sep[16], out_sep[32] = "  ", l[LMAX + 1];
static int o_t, o_x, rc;

#define IDX(i) (((unsigned __far *)MK_FP(isel, 0)) + (i) * 2U)

static void usage(void)
{
    puts("Setzt Text in Spalten (wie column von Linux).\r\n\r\n"
         "COLUMN [-t] [-s Zeichen] [-o Text] [-x] [-c Breite] [Datei...]\r\n\r\n"
         "  -t  Tabelle: die W\x94rter jeder Zeile untereinander ausrichten\r\n"
         "  -s  Zeichen, die bei -t trennen (Vorgabe Leerzeichen und Tabulator)\r\n"
         "  -o  Text zwischen den Spalten der Tabelle (Vorgabe zwei Leerzeichen)\r\n"
         "  -x  ohne -t: erst die Zeilen, dann die Spalten f\x81llen\r\n"
         "  -c  Breite der Ausgabe (Vorgabe 80)\r\n\r\n"
         "Beispiel: TYPE PREISE.CSV | COLUMN -t -s;\r\n");
}

static void nomem(void)
{
    fail("zu viel Text", "");
    DosExit(1);
}

static void store(unsigned n)
{
    unsigned i;
    char __far *p;
    if (nl == NLINE)
        nomem();
    if (!ns || off > 0xFFFFU - n - 1) {
        if (ns == NSEG)
            nomem();
        i = DosAllocSeg(0);
        if (FAPI_FAILED(i) || !i)
            nomem();
        seg[ns++] = i;
        off = 0;
    }
    p = MK_FP(seg[ns - 1], off);
    for (i = 0; i <= n; i++)
        p[i] = l[i];
    IDX(nl)[0] = off;
    IDX(nl)[1] = seg[ns - 1];
    nl++;
    off += n + 1;
}

static void one(const char *name)
{
    unsigned h = open_in(name), n = 0, any = 0;
    int c;
    if (FAPI_FAILED(h)) {
        rc = 1;
        return;
    }
    ti_open(h);
    do {
        c = ti_get();
        if (c == '\n' || c < 0) {
            l[n] = 0;
            if (any)                    /* leere Zeilen fallen weg       */
                store(n);
            n = any = 0;
        } else if (c != '\r' && n < LMAX) {
            l[n++] = (char)c;
            if (c != ' ' && c != '\t')
                any = 1;
        }
    } while (c >= 0);
    if (h != STDIN)
        DosClose(h);
}

static void load(unsigned i)
{
    char __far *p = MK_FP(IDX(i)[1], IDX(i)[0]);
    unsigned k = 0;
    while ((l[k] = p[k]) != 0)
        k++;
}

static int is_sep(char c)
{
    const char *s;
    if (!in_sep[0])
        return c == ' ' || c == '\t';
    for (s = in_sep; *s; s++)
        if (*s == c)
            return 1;
    return 0;
}

/* naechstes Feld ab *p: Anfang, Laenge; 0 = keins. Mit -s zaehlen auch
   leere Felder, ohne -s gelten mehrere Leerzeichen als eins */
static int field(char **p, char **s, unsigned *n, int first)
{
    char *q = *p;
    if (in_sep[0]) {
        if (!first) {
            if (!*q)
                return 0;
            q++;
        }
    } else {
        while (*q && is_sep(*q))
            q++;
        if (!*q)
            return 0;
    }
    *s = q;
    while (*q && !is_sep(*q))
        q++;
    *n = (unsigned)(q - *s);
    *p = q;
    return 1;
}

static void table(void)
{
    unsigned i, k, n, j, pad;
    char *p, *s;
    for (i = 0; i < nl; i++) {
        load(i);
        for (p = l, k = 0; k < NCOL && field(&p, &s, &n, !k); k++)
            if (n > wid[k])
                wid[k] = n;
    }
    for (i = 0; i < nl; i++) {
        load(i);
        for (p = l, k = 0, pad = 0; field(&p, &s, &n, !k); k++) {
            if (k) {
                while (pad--)
                    to_put(' ');
                to_str(out_sep);
            }
            for (j = 0; j < n; j++)
                to_put(s[j]);
            pad = k < NCOL ? wid[k] - n : 0;
        }
        to_str("\r\n");
    }
}

static void fill(void)
{
    unsigned i, k, r, c, max = 0, cols, rows;
    for (i = 0; i < nl; i++) {
        load(i);
        k = slen(l);
        if (k > max)
            max = k;
    }
    max = (max + 8) & ~7U;              /* auf Tabulatorstellen          */
    cols = width / max;
    if (!cols)
        cols = 1;
    rows = (nl + cols - 1) / cols;
    for (r = 0; r < rows; r++) {
        for (c = 0; c < cols; c++) {
            i = o_x ? r * cols + c : c * rows + r;
            if (i >= nl)
                break;
            load(i);
            to_str(l);
            if ((o_x ? i + 1 : i + rows) < nl && c + 1 < cols)
                for (k = slen(l); k < max; k++)
                    to_put(' ');
        }
        to_str("\r\n");
    }
}

void main(void)
{
    char o;

    ta_open();
    while ((o = opt_next("ts:o:xc:")) != 0)
        switch (o) {
        case 't': o_t = 1; break;
        case 's': scopy(in_sep, opt_arg, sizeof(in_sep)); break;
        case 'o': scopy(out_sep, opt_arg, sizeof(out_sep)); break;
        case 'x': o_x = 1; break;
        case 'c': width = (unsigned)num(opt_arg); break;
        }
    isel = DosAllocSeg(NLINE * 4U);
    if (FAPI_FAILED(isel))
        nomem();
    each_file(one);
    if (o_t)
        table();
    else if (nl)
        fill();
    to_flush();
    DosExit(rc);
}
