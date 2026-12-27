/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KBDCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Kbd* von
 * OS/2 1.x ueber KbdCharIn/KbdPeek/KbdShift der FAPI. Eigener Code nach
 * der veroeffentlichten Schnittstelle (os2/ordinals.txt).
 */
#include "os2dll.h"

const char os2_mod[] = "KBDCALLS";

/* KBDINFO.fsMask */
#define KM_ECHO_ON   0x0001
#define KM_ECHO_OFF  0x0002
#define KM_BINARY    0x0004
#define KM_ASCII     0x0008

static unsigned mask = KM_ECHO_ON | KM_ASCII;

/* Umschaltzustand wie OS/2 (Bits wie 0040:0017) aus KBDSHIFT_* */
static unsigned state(void)
{
    unsigned k = F(NKD_KBDSHIFT, 0, 0, 0), s = 0;
    if (k & KBDSHIFT_SHIFT)  s |= 0x0002;       /* linke Umschalt         */
    if (k & KBDSHIFT_CTRL)   s |= 0x0104;       /* Strg, linke Strg       */
    if (k & KBDSHIFT_ALT)    s |= 0x0208;       /* Alt, linke Alt         */
    if (k & KBDSHIFT_ALTGR)  s |= 0x0808;       /* rechte Alt             */
    if (k & KBDSHIFT_SCROLL) s |= 0x0010;
    if (k & KBDSHIFT_NUM)    s |= 0x0020;
    if (k & KBDSHIFT_CAPS)   s |= 0x0040;
    return s;
}

/* KBDKEYINFO: chChar, chScan, fbStatus, bNlsShift, fsState, time */
static void fill(PBYTE ki, unsigned k)
{
    unsigned c = k & 0xFF;
    if (c == 0xE0 && k != c)            /* grauer Block als 0: das kennen  */
        c = 0;                          /* alle (Blackbeard schrieb E0h)   */
    ki[0] = (UCHAR)c;
    ki[1] = (UCHAR)(k >> 8);
    ki[2] = k ? (UCHAR)(0x40 | (c ? 0 : 0x02)) : 0;
    ki[3] = 0;
    *(PUSHORT)(ki + 4) = state();
    *(PULONG)(ki + 6) = 0;
}

static unsigned getkey(void)
{
    unsigned k;
    do                                  /* 0 = von einem Signal geweckt    */
        k = F(NKD_KBDCHARIN, 0, 0, 0);
    while (!k || k >= NK_E_FIRST && k != NK_E_INTR);
    return k == NK_E_INTR ? 0 : k;
}

/* wait: 0 warten, 1 nicht warten */
USHORT API KBDCHARIN(PBYTE ki, USHORT wait, USHORT h)
{
    unsigned k;
    (void)h;
    if (wait > 1)
        return ERROR_KBD_INVALID_IOWAIT;
    if (wait) {
        k = F(NKD_KBDPEEK, 0, 0, 0);
        if (k && k < NK_E_FIRST)
            k = F(NKD_KBDCHARIN, 0, 0, 0);
        else
            k = 0;
    } else
        k = getkey();
    fill(ki, k < NK_E_FIRST ? k : 0);
    return NO_ERROR;
}

USHORT API KBDPEEK(PBYTE ki, USHORT h)
{
    unsigned k = F(NKD_KBDPEEK, 0, 0, 0);
    (void)h;
    fill(ki, k < NK_E_FIRST ? k : 0);
    return NO_ERROR;
}

USHORT API KBDFLUSHBUFFER(USHORT h)
{
    unsigned k;
    (void)h;
    while ((k = F(NKD_KBDPEEK, 0, 0, 0)) != 0 && k < NK_E_FIRST)
        F(NKD_KBDCHARIN, 0, 0, 0);
    return NO_ERROR;
}

/* KBDINFO: cb, fsMask, chTurnAround, fsInterim, fsState */
USHORT API KBDGETSTATUS(PUSHORT ki, USHORT h)
{
    (void)h;
    if (ki[0] < 10)
        return 376;                     /* ERROR_KBD_INVALID_LENGTH        */
    ki[1] = mask;
    ki[2] = 0x0D;                       /* Eingabe endet mit CR            */
    ki[3] = 0;
    ki[4] = state();
    return NO_ERROR;
}

USHORT API KBDSETSTATUS(PUSHORT ki, USHORT h)
{
    unsigned m;
    (void)h;
    if (ki[0] < 10)
        return 376;
    m = ki[1];
    if (m & KM_ECHO_ON)
        mask = (mask & ~KM_ECHO_OFF) | KM_ECHO_ON;
    if (m & KM_ECHO_OFF)
        mask = (mask & ~KM_ECHO_ON) | KM_ECHO_OFF;
    if (m & KM_BINARY)
        mask = (mask & ~KM_ASCII) | KM_BINARY;
    if (m & KM_ASCII)
        mask = (mask & ~KM_BINARY) | KM_ASCII;
    return NO_ERROR;
}

static char echo[3];

static void out(const char *s, unsigned n)
{
    if (mask & KM_ECHO_ON)
        F(NKD_VIOWRTTTY, OWN(s), n, 0);
}

/* STRINGINBUF: cb (Platz), cchIn (gelesen). ASCII: Zeile bis Enter mit
   Ruecktaste und Echo; binaer: cb Zeichen */
USHORT API KBDSTRINGIN(PBYTE b, PUSHORT si, USHORT wait, USHORT h)
{
    unsigned n = 0, max = si[0], k, c;
    (void)h;
    if (wait > 1)
        return ERROR_KBD_INVALID_IOWAIT;
    if (!max)
        return NO_ERROR;
    while (n < max) {
        if (wait) {
            k = F(NKD_KBDPEEK, 0, 0, 0);
            if (!k || k >= NK_E_FIRST)
                break;
        }
        k = getkey();
        if (!k)
            break;
        c = k & 0xFF;
        if (mask & KM_BINARY) {
            b[n++] = (UCHAR)c;
            continue;
        }
        if (c == 0x0D) {
            b[n] = 0x0D;                /* bleibt hinter cchIn stehen      */
            echo[0] = 0x0D; echo[1] = 0x0A;
            out(echo, 2);
            break;
        }
        if (c == 8) {
            if (n) {
                n--;
                echo[0] = 8; echo[1] = ' '; echo[2] = 8;
                out(echo, 3);
            }
            continue;
        }
        if (c == 0 || c == 0xE0)        /* Sondertasten                    */
            continue;
        if (n + 1 >= max)               /* Platz fuer CR lassen            */
            continue;
        b[n++] = (UCHAR)c;
        echo[0] = (char)c;
        out(echo, 1);
    }
    si[1] = n;
    return NO_ERROR;
}

USHORT API KBDGETCP(ULONG rsv, PUSHORT cp, USHORT h)
{
    (void)rsv; (void)h;
    *cp = F(FAPI_CODEPAGE, 0, 0, 0);
    return NO_ERROR;
}

USHORT API KBDOPEN(PUSHORT h)
{
    *h = 0;
    return NO_ERROR;
}

USHORT API KBDCLOSE(USHORT h)          { (void)h; return NO_ERROR; }
USHORT API KBDGETFOCUS(USHORT w, USHORT h) { (void)w; (void)h; return NO_ERROR; }
USHORT API KBDFREEFOCUS(USHORT h)      { (void)h; return NO_ERROR; }
USHORT API KBDSYNCH(USHORT w)          { (void)w; return NO_ERROR; }

/* Codepage der Tastatur folgt der Sitzung; eigene Tabellen nimmt AT-DOS an,
   benutzt aber die Belegung aus KEYB */
USHORT API KBDSETCP(USHORT rsv, USHORT cp, USHORT h)
{
    (void)h;
    return rsv || (cp && F(FAPI_CODEPAGE, cp, 0, 0)) ? 472 : NO_ERROR;
}                                       /* ERROR_INVALID_CODE_PAGE         */

USHORT API KBDSETCUSTXT(PVOID t, USHORT h) { (void)t; (void)h; return NO_ERROR; }

USHORT API KBDGETHWID(PUSHORT p, USHORT h)
{
    (void)h;
    if (p[0] < 4)
        return ERROR_INVALID_PARAMETER;
    p[1] = 0xAB41;                      /* erweiterte Tastatur             */
    return NO_ERROR;
}
