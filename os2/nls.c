/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Laenderangaben
 * aus COUNTRY= (Tabelle apps/country.h wie bei den eigenen Programmen),
 * Grossschreibung fuer CP437/850. Eigener Code nach der
 * veroeffentlichten Schnittstelle (os2/ordinals.txt).
 */
#include "os2dll.h"

const char os2_mod[] = "NLS";

#define FAPI_FAILED(r) NK_FAILED(r)    /* fuer apps/country.h; nkcheck: ok */

#define DosGetEnv(n, b, l)   F(FAPI_GETENV, OWN(n), OWN(b), (l))
#define CTRY_MIN
#include "../apps/country.h"

/* Gross: ASCII und die Buchstaben, die CP437 und CP850 gemeinsam haben */
static unsigned char upper(unsigned char c)
{
    static const unsigned char lo[] = "\x81\x82\x84\x86\x87\x91\x94\xA4";
    static const unsigned char hi[] = "\x9A\x90\x8E\x8F\x80\x92\x99\xA5";
    unsigned i;
    if (c >= 'a' && c <= 'z')
        return c - 32;
    for (i = 0; lo[i]; i++)
        if (c == lo[i])
            return hi[i];
    return c;
}

/* COUNTRYINFO (38 Byte) */
USHORT API DOSGETCTRYINFO(USHORT cb, PUSHORT cc, PBYTE ci, PUSHORT got)
{
    static unsigned char b[38];
    unsigned i, n;
    (void)cc;                           /* immer das eingestellte Land     */
    ctry_init();
    for (i = 0; i < sizeof(b); i++)
        b[i] = 0;
    *(unsigned short *)b = ctry.code;
    *(unsigned short *)(b + 2) = F(FAPI_CODEPAGE, 0, 0, 0);
    *(unsigned short *)(b + 4) = ctry.dfmt == 0 ? 0 : ctry.dfmt == 1 ? 1 : 2;
    for (i = 0; i < 4 && ctry.cur[i]; i++)
        b[6 + i] = ctry.cur[i];
    b[11] = ctry.th;
    b[13] = ctry.dec;
    b[15] = ctry.dsep;
    b[17] = ctry.tsep;
    b[19] = ctry.cfmt;
    b[20] = 2;                          /* Nachkommastellen                */
    b[21] = ctry.h12 ? 0 : 1;           /* 1 = 24 Stunden                  */
    b[26] = ';';                        /* Listentrenner                   */
    n = cb < sizeof(b) ? cb : sizeof(b);
    for (i = 0; i < n; i++)
        ci[i] = b[i];
    *got = n;
    return n < sizeof(b) ? 397 : NO_ERROR;      /* ERROR_NLS_TRUNCATED   */
}

USHORT API DOSCASEMAP(USHORT n, PUSHORT cc, PBYTE s)
{
    unsigned i;
    (void)cc;
    for (i = 0; i < n; i++)
        s[i] = upper(s[i]);
    return NO_ERROR;
}

/* Sortierfolge: Grossbuchstaben gleich behandeln */
USHORT API DOSGETCOLLATE(USHORT cb, PUSHORT cc, PBYTE t, PUSHORT got)
{
    unsigned i, n = cb < 256 ? cb : 256;
    (void)cc;
    for (i = 0; i < n; i++)
        t[i] = upper((unsigned char)i);
    *got = n;
    return n < 256 ? 397 : NO_ERROR;
}

/* keine Doppelbyte-Zeichensaetze: leere Liste (zwei Nullbytes) */
USHORT API DOSGETDBCSEV(USHORT cb, PUSHORT cc, PBYTE t)
{
    unsigned i;
    (void)cc;
    for (i = 0; i < cb; i++)
        t[i] = 0;
    return NO_ERROR;
}
