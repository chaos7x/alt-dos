/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Pruefprogramm fuer FAPI.LIB (sdk/): zwei C-Dateien, die beide fapi.h und
 * fapios2.h einbinden, Rechnen mit long ohne Watcom-Bibliothek, Aufrufe
 * mit OS/2-Signatur. build.sh baut es bei jedem Bau (-zp2, also nicht die
 * Vorgabe des Quellbaums) nach build/libtest.exe; laufen lassen in AT-DOS:
 * letzte Zeile "LIBTEST: 0 Fehler".
 */
#define FAPI_LIB
#include "../../apps/fapi.h"
#include "../../apps/fapios2.h"

extern unsigned zwei_env(void);         /* libtes2.c                      */

static unsigned fehler;
static void pruef(const char *was, int gut)
{
    if (gut)
        return;
    fehler++;
    puts("FEHLER ");
    puts(was);
    puts("\n");
}

/* Vergleichswerte nur mit Schieben und Addieren */
static unsigned long mul_s(unsigned long a, unsigned long b)
{
    unsigned long r = 0;
    for (; b; b >>= 1, a <<= 1)
        if (b & 1)
            r += a;
    return r;
}
static unsigned long div_s(unsigned long a, unsigned long b, unsigned long *rest)
{
    unsigned long q = 0, r = 0;
    unsigned i, c;
    for (i = 0; i < 32; i++) {
        c = (r & 0x80000000UL) != 0;
        r = (r << 1) | (a >> 31);
        a <<= 1;
        q <<= 1;
        if (c || r >= b) {
            r -= b;
            q |= 1;
        }
    }
    *rest = r;
    return q;
}

static unsigned long seed = 0x1986UL;
static unsigned long zufall(void)       /* xorshift, dann beliebig kurz   */
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed >> ((unsigned)(seed >> 7) & 31);
}

static void eins(unsigned long a, unsigned long b)
{
    unsigned long q, r;
    long sa = (long)a, sb = (long)b, sq, sr;
    pruef("a * b", a * b == mul_s(a, b));
    if (!b)
        return;
    q = div_s(a, b, &r);
    pruef("a / b", a / b == q);
    pruef("a % b", a % b == r);
    q = div_s(sa < 0 ? 0 - a : a, sb < 0 ? 0 - b : b, &r);
    sq = (sa < 0) != (sb < 0) ? (long)(0 - q) : (long)q;
    sr = sa < 0 ? (long)(0 - r) : (long)r;
    pruef("a / b mit Vorzeichen", sa / sb == sq);
    pruef("a % b mit Vorzeichen", sa % sb == sr);
}

static void rechnen(void)
{
    static const unsigned long ecke[] = {
        0, 1, 2, 3, 10, 0x7FFF, 0x8000, 0xFFFF, 0x10000UL, 0x10001UL,
        0x1FFFFUL, 0x7FFFFFFFUL, 0x80000000UL, 0x80000001UL, 0xFFFF0000UL,
        0xFFFF0001UL, 0xFFFFFFFEUL, 0xFFFFFFFFUL
    };
    unsigned i, k;
    unsigned long a;
    for (i = 0; i < sizeof(ecke) / sizeof(ecke[0]); i++)
        for (k = 0; k < sizeof(ecke) / sizeof(ecke[0]); k++)
            eins(ecke[i], ecke[k]);
    for (i = 0; i < 5000; i++) {
        a = zufall();
        eins(a, zufall());
    }
}

static void os2(void)
{
    static char buf[8];
    static struct os2_filestatus fs;
    static char name[] = "LIBTEST.TMP";
    unsigned h, hr, hw, n = 0;
    unsigned long pos = 99;

    pruef("Pipe", DosMakePipe(&hr, &hw, 0) == 0);
    pruef("Schreiben", DosWriteFar(hw, "Hallo", 5, &n) == 0 && n == 5);
    pruef("Lesen", DosReadFar(hr, buf, 5, &n) == 0 && n == 5 && buf[4] == 'o');
    DosClose(hr);
    DosClose(hw);
    h = DosCreate(name);
    pruef("Anlegen", h < FAPI_ERR_FIRST);
    DosWrite(h, "0123456789", 10);
    pruef("DosChgFilePtr", DosChgFilePtr(h, -3L, 2, &pos) == 0 && pos == 7);
    pruef("DosQFileInfo", DosQFileInfo(h, 1, &fs, sizeof(fs)) == 0 && fs.cbFile == 10);
    pruef("DosQFileInfo Stufe", DosQFileInfo(h, 9, &fs, sizeof(fs)) == 124);
    DosClose(h);
    DosDelete(name);
    pruef("falsches Handle", DosChgFilePtr(77, 0L, 0, &pos) == 6);
    pruef("DosScanEnv", zwei_env() == 0);
}

static unsigned sig_da;
static void handler(unsigned sig) { sig_da = sig; }

void main(void)
{
    static char z[2];
    pruef("DosSetSigHandler", DosSetSigHandler(handler, SIG_BREAK) < FAPI_ERR_FIRST);
    rechnen();
    os2();
#ifdef MIT_SIGNAL                       /* von Hand: Strg+C druecken      */
    puts("Strg+C druecken\n");
    while (!sig_da)
        DosSleep(50);
    pruef("Signal", sig_da == SIG_BREAK);
#endif
    puts("LIBTEST: ");
    if (fehler > 9)
        fehler = 9;
    z[0] = (char)('0' + fehler);
    puts(z);
    puts(" Fehler\n");
    DosExit(fehler);
}
