/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PASTE.EXE - Zeilen mehrerer Dateien nebeneinander, wie paste von Linux:
 *   PASTE [-s] [-d Trennzeichen] Datei...       ("-" = Standardeingabe)
 * -d nimmt mehrere Zeichen reihum, \t \n \\ \0 (keins) moeglich.
 */
#include "fapi.h"
#include "util.h"
#define PROG "PASTE"
#define TA_RD 1024
#include "targ.h"
#define TI_NOIN
#include "textin.h"

#define NF 12
static struct rd f[NF];
static char del[32];
static unsigned char dnone[32];
static unsigned nd;

static void usage(void)
{
    puts("Setzt Zeilen mehrerer Dateien nebeneinander (wie paste von Linux).\r\n\r\n"
         "PASTE [-s] [-d Zeichen] Datei...\r\n\r\n"
         "  -s  jede Datei f\x81r sich, alle ihre Zeilen in eine\r\n"
         "  -d  Trennzeichen statt Tabulator, reihum (\\t \\n \\\\ \\0 = keins)\r\n\r\n"
         "Bis 12 Dateien, - ist die Standardeingabe.  Beispiel: PASTE -d; A.TXT B.TXT\r\n");
}

static void sep(unsigned i)
{
    while (i >= nd)
        i -= nd;
    if (!dnone[i])
        to_put(del[i]);
}

/* eine Zeile ohne Ende ausgeben; 0 = Datei zu Ende, nichts gelesen */
static int line(struct rd *r)
{
    int c, any = 0, cr = 0;
    while ((c = rd_get(r)) >= 0 && c != '\n') {
        if (cr)
            to_put('\r');
        cr = c == '\r';
        if (!cr)
            to_put((char)c);
        any = 1;
    }
    return any || c >= 0;
}

/* steht noch etwas an? (naechstes Byte ansehen) */
static int more(struct rd *r)
{
    if (rd_get(r) < 0)
        return 0;
    r->pos--;
    return 1;
}

void main(void)
{
    unsigned i, any, sidx = 0xFFFF, ix[NF];
    char o, *p;
    int o_s = 0;

    del[0] = '\t';
    nd = 1;
    ta_open();
    while ((o = opt_next("sd:")) != 0)
        if (o == 's')
            o_s = 1;
        else {
            for (nd = 0, p = opt_arg; *p && nd < sizeof(del); p++, nd++) {
                dnone[nd] = 0;
                if (*p == '\\' && p[1]) {
                    p++;
                    del[nd] = *p == 't' ? '\t' : *p == 'n' ? '\n' : *p;
                    dnone[nd] = *p == '0';
                } else
                    del[nd] = *p;
            }
            if (!nd) {
                nd = 1;
                dnone[0] = 1;
            }
        }
    if (nops > NF) {
        fail("h\x94" "chstens 12 Dateien", "");
        DosExit(2);
    }
    if (!nops) {
        usage();
        DosExit(2);
    }
    for (i = 0; i < nops; i++) {
        ix[i] = i;
        f[i].h = open_in(op(i));
        if (FAPI_FAILED(f[i].h))
            DosExit(1);
        if (f[i].h == STDIN) {          /* mehrmals "-": ein Puffer      */
            if (sidx == 0xFFFF)
                sidx = i;
            ix[i] = sidx;
        }
    }
    if (o_s) {
        for (i = 0; i < nops; i++) {
            for (any = 0; more(&f[ix[i]]); any++) {
                if (any)
                    sep((any - 1) % nd);
                line(&f[ix[i]]);
            }
            to_str("\r\n");
        }
    } else
        for (;;) {
            for (any = 0, i = 0; i < nops; i++)
                if (more(&f[ix[i]]))
                    any = 1;
            if (!any)
                break;
            for (i = 0; i < nops; i++) {
                if (i)
                    sep(i - 1);
                line(&f[ix[i]]);
            }
            to_str("\r\n");
        }
    to_flush();
}
