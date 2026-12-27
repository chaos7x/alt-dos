/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TAC.EXE - Zeilen in umgekehrter Reihenfolge, wie tac von Linux:
 *   TAC [Datei...]
 * Gelesen wird von hinten in Fenstern, die Dateigroesse spielt keine
 * Rolle. Die Standardeingabe geht ueber eine Zwischendatei.
 */
#include "fapi.h"
#include "util.h"
#define PROG "TAC"
#define TA_FILES
#include "targ.h"
#define TI_NOIN
#include "textin.h"

#define WIN 8192
static char w[WIN], tmp[FAPI_PATHLEN];
static int rc;

static void usage(void)
{
    puts("Gibt die Zeilen von der letzten zur ersten aus (wie tac von Linux).\r\n\r\n"
         "TAC [Datei...]\r\n\r\n"
         "Beispiel, Neuestes zuerst: TAC PROTOKOL.TXT | MORE\r\n");
}

static unsigned rd_at(unsigned h, unsigned long at, unsigned n)
{
    unsigned r;
    DosSeek(h, &at);
    r = DosRead(h, w, n);
    return FAPI_FAILED(r) ? 0 : r;
}

static void put_range(unsigned h, unsigned long a, unsigned long b)
{
    unsigned n, i;
    while (a < b) {
        n = b - a > WIN ? WIN : (unsigned)(b - a);
        n = rd_at(h, a, n);
        if (!n)
            return;
        for (i = 0; i < n; i++)
            to_put(w[i]);
        a += n;
    }
}

static void rev(unsigned h)
{
    unsigned long end = 0, base, scan;  /* end: Ende der naechsten Zeile */
    unsigned n, i, e;
    int hit;

    if (fapi_call(FAPI_SEEK, h, (unsigned short)&end, 2))
        return;
    while (end) {
        n = end > WIN ? WIN : (unsigned)end;
        base = end - n;
        if (rd_at(h, base, n) != n) {
            fail("Lesefehler", "");
            rc = 1;
            return;
        }
        /* alle Zeilen, die ganz im Fenster anfangen */
        for (e = n, i = n - 1, hit = 0; i; i--)
            if (w[i - 1] == '\n') {
                unsigned k;
                for (k = i; k < e; k++)
                    to_put(w[k]);
                e = i;
                hit = 1;
            }
        if (!base) {
            for (i = 0; i < e; i++)
                to_put(w[i]);
            return;
        }
        end = base + e;
        if (hit)
            continue;
        for (scan = base; scan; scan -= n) {    /* Zeile laenger als das Fenster */
            n = scan > WIN ? WIN : (unsigned)scan;
            if (rd_at(h, scan - n, n) != n)
                break;
            for (i = n; i && w[i - 1] != '\n'; i--)
                ;
            if (i) {
                scan = scan - n + i;
                break;
            }
        }
        put_range(h, scan, end);
        end = scan;
    }
}

static void one(const char *name)
{
    unsigned h = open_in(name), t, n;
    if (FAPI_FAILED(h)) {
        rc = 1;
        return;
    }
    if (DosQHandType(h) != HT_FILE) {   /* Pipe, Tastatur                */
        if (FAPI_FAILED(DosGetEnv("TEMP", tmp, sizeof(tmp) - 14)) || !tmp[0])
            scopy(tmp, ".", sizeof(tmp));
        if (tmp[slen(tmp) - 1] != '\\')
            scat(tmp, "\\", sizeof(tmp));
        scat(tmp, "TAC$", sizeof(tmp));
        n = slen(tmp);
        scat(tmp, "A.TMP", sizeof(tmp));
        while (tmp[n] < 'Z' && !FAPI_FAILED(t = DosOpen(tmp))) {
            DosClose(t);                /* gehoert einem anderen TAC     */
            tmp[n]++;
        }
        t = DosCreate(tmp);
        if (FAPI_FAILED(t)) {
            fail("kann nicht angelegt werden: ", tmp);
            rc = 1;
            return;
        }
        while ((n = DosRead(h, w, 4096)) != 0 && !FAPI_FAILED(n))
            if (DosWrite(t, w, n) != n) {
                fail("Schreibfehler (Datentr\x84ger voll?): ", tmp);
                rc = 1;
                break;
            }
        DosClose(t);
        t = DosOpen(tmp);
        if (!rc && !FAPI_FAILED(t))
            rev(t);
        DosClose(t);
        DosDelete(tmp);
    } else
        rev(h);
    if (h != STDIN)
        DosClose(h);
}

void main(void)
{
    ta_open();
    opt_next("");
    each_file(one);
    to_flush();
    DosExit(rc);
}
