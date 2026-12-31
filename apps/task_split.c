/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SPLIT.EXE - Datei in Stuecke teilen, Bedienung wie split von Linux:
 *
 *   SPLIT [-l Zeilen | -b Bytes[K|M] | -n Anzahl] [-d] [-a Stellen] [Datei [Vorsatz]]
 *
 * Vorgabe: je 1000 Zeilen, Namen xaa, xab ... Zusammensetzen mit
 * COPY /B xaa+xab ZIEL oder CAT x?? > ZIEL.
 */
#include "fapi.h"
#include "util.h"
#define PROG "SPLIT"
#include "targ.h"
#include "textin.h"

static char name[FAPI_PATHLEN], pre[FAPI_PATHLEN];
static unsigned char idx[8];
static unsigned alen = 2, o_d, hout = 0xFFFF;

static void usage(void)
{
    puts("Teilt eine Datei in St\x81" "cke (wie split von Linux).\r\n\r\n"
         "SPLIT [-l Zeilen | -b Bytes | -n Anzahl] [-d] [-a Stellen] [Datei [Vorsatz]]\r\n\r\n"
         "  -l  Zeilen je St\x81" "ck (Vorgabe 1000)   -b  Bytes je St\x81" "ck, auch 100K, 1M\r\n"
         "  -n  in so viele gleich gro\xE1" "e St\x81" "cke  -d  Ziffern statt Buchstaben\r\n"
         "  -a  Stellen der Endung (Vorgabe 2)  Vorsatz: Anfang der Namen (Vorgabe x)\r\n\r\n"
         "Beispiel: SPLIT -b 1440K GROSS.ZIP TEIL.    zur\x81" "ck: CAT TEIL.?? > GROSS.ZIP\r\n");
}

static void next_file(void)
{
    unsigned i, k, base = o_d ? 10 : 26;
    static int first = 1;
    if (hout != 0xFFFF && FAPI_FAILED(DosClose(hout))) {
        fail("Schreibfehler (Datentr\x84ger voll?): ", name);
        DosExit(1);
    }
    if (!first) {
        for (i = alen; i; ) {
            if (++idx[--i] < base)
                break;
            idx[i] = 0;
            if (!i) {
                fail("mehr St\x81" "cke als Namen (-a gr\x94\xE1" "er w\x84hlen)", "");
                DosExit(1);
            }
        }
    }
    first = 0;
    scopy(name, pre, sizeof(name) - 9);
    k = slen(name);
    for (i = 0; i < alen; i++)
        name[k++] = (char)((o_d ? '0' : 'a') + idx[i]);
    name[k] = 0;
    hout = DosCreate(name);
    if (FAPI_FAILED(hout)) {
        fail("kann nicht angelegt werden: ", name);
        DosExit(1);
    }
}

static void flush(void)                 /* mit Pruefung, anders als to_flush */
{
    if (to_pos && DosWrite(hout, to_buf, to_pos) != to_pos) {
        fail("Schreibfehler (Datentr\x84ger voll?): ", name);
        DosExit(1);
    }
    to_pos = 0;
}

void main(void)
{
    unsigned long lines = 1000, bytes = 0, parts = 0, n = 0, size = 0, q, r;
    unsigned h, i;
    int c, fresh = 1;
    char o;

    ta_open();
    while ((o = opt_next("l:b:n:da:")) != 0)
        switch (o) {
        case 'l': lines = num(opt_arg); bytes = 0; break;
        case 'b': bytes = num(opt_arg); lines = 0; break;
        case 'n': parts = num(opt_arg); break;
        case 'd': o_d = 1; break;
        case 'a': alen = (unsigned)num(opt_arg); break;
        }
    if (alen < 1 || alen > 8 || (!lines && !bytes) || nops > 2) {
        usage();
        DosExit(2);
    }
    scopy(pre, nops > 1 ? op(1) : "x", sizeof(pre));
    h = open_in(nops ? op(0) : "-");
    if (FAPI_FAILED(h))
        DosExit(1);
    if (parts) {                        /* aufgerundet; braucht die Groesse */
        if (h == STDIN || fapi_call(FAPI_SEEK, h, (unsigned short)&size, 2)) {
            fail("-n braucht eine Datei", "");
            DosExit(1);
        }
        n = 0;
        DosSeek(h, &n);
        for (q = 0, r = 0, i = 32; i--; ) {
            r = (r << 1) | ((size >> i) & 1);
            q <<= 1;
            if (r >= parts) {
                r -= parts;
                q |= 1;
            }
        }
        bytes = r ? q + 1 : q;
        if (!bytes)
            bytes = 1;
        lines = 0;
        n = 0;
    }
    ti_open(h);
    while ((c = ti_get()) >= 0) {
        if (fresh) {
            if (hout != 0xFFFF)
                flush();
            next_file();
            fresh = 0;
        }
        to_buf[to_pos++] = (unsigned char)c;
        if (to_pos == sizeof(to_buf))
            flush();
        if (bytes ? ++n == bytes : c == '\n' && ++n == lines) {
            n = 0;
            fresh = 1;
        }
    }
    if (hout != 0xFFFF) {
        flush();
        if (FAPI_FAILED(DosClose(hout))) {
            fail("Schreibfehler (Datentr\x84ger voll?): ", name);
            DosExit(1);
        }
    }
}
