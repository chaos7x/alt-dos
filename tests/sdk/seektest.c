/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SEEKTEST Datei [MB] - DosSetFilePtrL und Lesen ueber 4 GB (6.10). Die Datei
 * legt tests/sdk/seektest.py duenn belegt an (auf dem SMB-Server): je 8 Byte
 * steht dort die eigene Stelle, um jede geprueft Grenze und am Ende. Mit MB
 * danach fortlaufend lesen, ueber die 4-GB-Grenze hinweg, in Stuecken zu
 * 16 KB, mit Zeit. Eine Datei unter 4 GB geht auch (jedes Laufwerk).
 */
#include "../../apps/fapi.h"
#include "../../apps/util.h"

static char args[FAPI_ARGLEN], name[FAPI_PATHLEN], b[32767];
static unsigned bad, cnt, h;
static unsigned long p[2], sz[2];

static void zahl(unsigned long v)       /* ohne 32-Bit-Division            */
{
    static const unsigned long z10[10] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    char z[11];
    unsigned i, n = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= z10[i])
            v -= z10[i], c++;
        if (n || c > '0' || i == 9)
            z[n++] = c;
    }
    z[n] = 0;
    puts(z);
}

static void ck(const char *was, int ok)
{
    cnt++;
    if (ok)
        return;
    bad++;
    puts("FEHLER: ");
    puts(was);
    puts(" ");
    zahl(p[1]);
    puts(":");
    zahl(p[0]);
    puts("\r\n");
}

static int set(unsigned long lo, unsigned long hi, unsigned how)
{
    p[0] = lo;
    p[1] = hi;
    return !DosSetFilePtrL(h, p, how);
}

/* steht in b (n Byte ab Stelle hi:lo) je 8 Byte die Stelle? */
static int muster(unsigned long lo, unsigned long hi, unsigned n)
{
    unsigned i = (8 - ((unsigned)lo & 7)) & 7;
    unsigned long v;
    for (; i + 8 <= n; i += 8) {
        v = lo + i;
        if (*(unsigned long *)(b + i) != v || *(unsigned long *)(b + i + 4) != hi + (v < lo))
            return 0;
    }
    return 1;
}

static void stelle(const char *was, unsigned long lo, unsigned long hi, unsigned n)
{
    unsigned i, r;
    unsigned long o;
    ck(was, set(lo, hi, 0) && p[0] == lo && p[1] == hi);
    for (i = 0; i < 4; i++) {           /* fortlaufend, so liest es voraus */
        r = DosRead(h, b, n);
        ck(was, r == n && muster(lo, hi, n));
        o = lo;
        lo += n;
        hi += lo < o;
    }
    ck("ab hier", set(0, 0, 1) && p[0] == lo && p[1] == hi);
}

void main(void)
{
    unsigned i, mb = 0, r, t0;
    unsigned long o, t, s;
    char *q = args;
    DosGetArgs(args);
    while (*q == ' ') q++;
    for (i = 0; *q > ' '; q++)
        name[i++] = *q;
    for (; *q; q++)
        if (*q >= '0' && *q <= '9')
            mb = mb * 10 + *q - '0';
    h = DosOpen(name);
    if (FAPI_FAILED(h)) {
        puts("Datei fehlt\r\n");
        DosExit(2);
    }
    ck("Ende", set(0, 0, 2));
    sz[0] = p[0];
    sz[1] = p[1];
    puts("Groesse ");
    zahl(sz[1]);
    puts(" * 4 GB + ");
    zahl(sz[0]);
    puts("\r\n");
    ck("hinter dem Ende", set(100, sz[1] + 3, 0) && p[0] == sz[0] && p[1] == sz[1]);
    ck("Ende lesen", DosRead(h, b, 512) == 0);
    ck("vor dem Anfang", !set(0xFFFFFFFFUL, 0xFFFFFFFFUL, 0) && !set(0, 0xFFFFFF00UL, 2));
    stelle("Anfang", 0, 0, 16384);
    ck("vom Ende", set(0 - 1000UL, 0xFFFFFFFFUL, 2));
    s = p[0];
    t = p[1];
    r = DosRead(h, b, 2000);
    ck("letzte 1000", r == 1000 && muster(s, t, r));
    if (sz[1]) {
        stelle("unter 4 GB", 0xFFFF0000UL, 0, 16384);   /* endet genau dort */
        stelle("an 4 GB", 0xFFFFC000UL, 0, 16384);
        stelle("quer, klein", 0xFFFFFF38UL, 0, 1000);
        stelle("quer, krumm", 0xFFFFD001UL, 0, 5003);
        stelle("quer, gross", 0xFFFF9000UL, 0, 32760);
        stelle("ab 4 GB", 0, 1, 16384);
        if (sz[1] > 1)
            stelle("gleiche Stelle oben", 0xFFFF0000UL, 1, 4096);
        stelle("gleiche Stelle unten", 0xFFFF0000UL, 0, 4096);
        ck("zurueck", set(0xFFFFFFF0UL, 0, 0) && set(16, 0, 1) && p[1] == 1 && !p[0] &&
                      set(0xFFFFFFFFUL, 0xFFFFFFFFUL, 1) && p[0] == 0xFFFFFFFFUL && !p[1]);
        ck("DosSeek", set(0, 1, 0) && (o = 8, !DosSeek(h, &o)) && o == 8 &&
                      DosRead(h, b, 800) == 800 && muster(8, 0, 800));
        ck("DosSeek Ende", (o = 0, !fapi_call(FAPI_SEEK, h, (unsigned short)&o, 2)) &&
                           o == 0xFFFFFFFFUL);
        DosClose(h);
        h = DosOpenRW(name);
        if (!FAPI_FAILED(h)) {          /* ab 4 GB darf nichts ankommen   */
            ck("Schreiben ab 4 GB", set(0, 1, 0) && DosWrite(h, "x", 1) == FAPI_ERR_FULL);
            ck("quer vorher", set(0xFFFFFFF0UL, 0, 0) && DosRead(h, b, 100) == 100 &&
                              muster(0xFFFFFFF0UL, 0, 100) && set(0xFFFFFFF0UL, 0, 0));
            r = DosWrite(h, b, 100);    /* hoechstens bis vor die Grenze  */
            ck("Schreiben quer", r == FAPI_ERR_FULL || r < 16);
            ck("Schliessen", DosClose(h) == 0);
        }
        h = DosOpen(name);
        ck("quer nachher", set(0xFFFFFFF0UL, 0, 0) && DosRead(h, b, 100) == 100 &&
                           muster(0xFFFFFFF0UL, 0, 100));
    }
    if (mb) {
        s = (unsigned long)mb << 19;    /* halb davor, halb dahinter      */
        ck("Start", sz[1] ? set(0 - s, 0, 0) : set(0, 0, 0));
        t0 = DosQTicks();
        for (s = 0, i = mb << 6; i; i--) {
            o = p[0];
            r = DosRead(h, b, 16384);
            s += r;
            if (r != 16384 || (sz[1] && !muster(o, p[1], 16))) {
                ck("fortlaufend", 0);
                break;
            }
            p[0] += r;
            p[1] += p[0] < o;
        }
        t = (unsigned)(DosQTicks() - t0);       /* Takte zu 10 ms, bis 655 s */
        zahl(s >> 10);
        puts(" KB in ");
        zahl((t << 3) + (t << 1));
        puts(" ms\r\n");
    }
    DosClose(h);
    zahl(cnt);
    puts(" Pruefungen, ");
    zahl(bad);
    puts(" Fehler\r\n");
    DosExit(bad != 0);
}
