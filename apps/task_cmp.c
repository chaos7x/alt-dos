/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CMP.EXE - zwei Dateien Byte fuer Byte vergleichen, wie cmp von Linux:
 *   CMP [-s] [-l] [-n Bytes] Datei1 Datei2      ("-" = Standardeingabe)
 * Rueckgabe 0 gleich, 1 verschieden, 2 Fehler. Anders als COMP und FC
 * ohne Rueckfrage und fuer Stapeldateien gedacht.
 */
#include "fapi.h"
#include "util.h"
#define PROG "CMP"
#define TA_RD 4096
#include "targ.h"

static struct rd a, b;
static int o_s, o_l;

static void usage(void)
{
    puts("Vergleicht zwei Dateien Byte f\x81r Byte (wie cmp von Linux).\r\n\r\n"
         "CMP [-s] [-l] [-n Bytes] Datei1 Datei2\r\n\r\n"
         "  -s  nichts ausgeben, nur ERRORLEVEL (0 gleich, 1 verschieden, 2 Fehler)\r\n"
         "  -l  alle Abweichungen: Stelle und beide Bytes (oktal wie cmp)\r\n"
         "  -n  h\x94" "chstens so viele Bytes vergleichen\r\n");
}

static void oct(unsigned v)
{
    int i;
    putc(' ');
    for (i = 6; i >= 0; i -= 3)
        putc((char)(v >> i || !i ? '0' + ((v >> i) & 7) : ' '));
}

void main(void)
{
    unsigned long max = 0xFFFFFFFFUL, n = 0, line = 1;
    int ca = 0, cb = 0, rc = 0;
    char o;

    ta_open();
    while ((o = opt_next("sln:")) != 0)
        switch (o) {
        case 's': o_s = 1; break;
        case 'l': o_l = 1; break;
        case 'n': max = num(opt_arg); break;
        }
    if (nops != 2) {
        usage();
        DosExit(2);
    }
    a.h = open_in(op(0));
    b.h = open_in(op(1));
    if (FAPI_FAILED(a.h) || FAPI_FAILED(b.h))
        DosExit(2);
    while (n < max) {
        ca = rd_get(&a);
        cb = rd_get(&b);
        if (ca < 0 || cb < 0)
            break;
        n++;
        if (ca != cb) {
            rc = 1;
            if (o_s)
                break;
            if (!o_l) {
                puts(op(0));
                putc(' ');
                puts(op(1));
                puts(" sind verschieden: Byte ");
                put_num(n, 0, 0);
                puts(", Zeile ");
                put_num(line, 0, 0);
                puts("\r\n");
                break;
            }
            put_num(n, 8, 0);
            oct((unsigned)ca);
            oct((unsigned)cb);
            puts("\r\n");
        }
        if (ca == '\n')
            line++;
    }
    if ((ca < 0) != (cb < 0)) {
        rc = 1;
        if (!o_s) {
            puts("CMP: ");
            puts(op(ca < 0 ? 0 : 1));
            puts(" endet schon nach Byte ");
            put_num(n, 0, 0);
            puts("\r\n");
        }
    }
    DosExit(rc);
}
