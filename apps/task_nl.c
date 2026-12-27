/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NL.EXE - Zeilen nummerieren, wie nl von Linux (ohne dessen Seitenaufbau):
 *   NL [-b a|t|n] [-n ln|rn|rz] [-w Breite] [-s Trenner] [-v Start] [-i Schritt] [Datei...]
 */
#include "fapi.h"
#include "util.h"
#define PROG "NL"
#define TA_FILES
#include "targ.h"
#include "textin.h"

static char style = 't', fmt = 'r', zero;
static char sep[32] = "\t";
static unsigned width = 6;
static unsigned long no = 1, step = 1;
static int rc;

static void usage(void)
{
    puts("Nummeriert Zeilen (wie nl von Linux).\r\n\r\n"
         "NL [-b a|t|n] [-n ln|rn|rz] [-w Breite] [-s Text] [-v Start] [-i Schritt]\r\n"
         "   [Datei...]\r\n\r\n"
         "  -b  a alle Zeilen, t nur nicht leere (Vorgabe), n keine\r\n"
         "  -n  ln linksb\x81ndig, rn rechtsb\x81ndig (Vorgabe), rz mit f\x81hrenden Nullen\r\n"
         "  -w  Breite der Nummer (Vorgabe 6)     -s  Text dahinter (Vorgabe Tabulator)\r\n"
         "  -v  erste Nummer      -i  Abstand der Nummern\r\n");
}

static void number(unsigned long v)
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL };
    char d[11];
    unsigned i, n = 0;
    char c;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= pw[i]; c++)
            v -= pw[i];
        if (c != '0' || n || i == 9)
            d[n++] = c;
    }
    d[n] = 0;
    if (fmt == 'l')
        to_str(d);
    for (i = n; i < width; i++)
        to_put(zero ? '0' : ' ');
    if (fmt != 'l')
        to_str(d);
}

static void one(const char *name)
{
    unsigned h = open_in(name), i;
    int c, bol = 1, empty;
    if (FAPI_FAILED(h)) {
        rc = 1;
        return;
    }
    ti_open(h);
    while ((c = ti_get()) >= 0) {
        if (bol) {
            empty = c == '\n' || c == '\r';
            if (style == 'a' || (style == 't' && !empty)) {
                number(no);
                to_str(sep);
                no += step;
            } else
                for (i = width + slen(sep); i; i--)
                    to_put(' ');
            bol = 0;
        }
        to_put((char)c);
        if (c == '\n')
            bol = 1;
    }
    if (!bol)                           /* letzte Zeile ohne Ende        */
        to_str("\r\n");
    if (h != STDIN)
        DosClose(h);
}

void main(void)
{
    char o;

    ta_open();
    while ((o = opt_next("b:n:w:s:v:i:")) != 0)
        switch (o) {
        case 'b': style = opt_arg[0]; break;
        case 'n': fmt = opt_arg[0]; zero = opt_arg[1] == 'z'; break;
        case 'w': width = (unsigned)num(opt_arg); break;
        case 's': scopy(sep, opt_arg, sizeof(sep)); break;
        case 'v': no = num(opt_arg); break;
        case 'i': step = num(opt_arg); break;
        }
    if ((style != 'a' && style != 't' && style != 'n') || (fmt != 'l' && fmt != 'r') ||
        !width || width > 40) {
        usage();
        DosExit(2);
    }
    each_file(one);
    to_flush();
    DosExit(rc);
}
