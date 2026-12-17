/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS Druckmodule (*.PDR) - gemeinsame Hilfen (include/pdi.h,
 * docs/DDI.md "Drucker - Druck-DDI").
 *
 * Module haben kein Datensegment: keine statischen Variablen, Texte im
 * Code (-zc), Zustand nur im Arbeitsbereich des Auftrags (r->work). Keine
 * Laufzeitbibliothek (-zl), keine 32-Bit-Division (zoege __U4D) - die
 * Module sind 286-Code wie auf 5.x.
 */
#ifndef PDRLIB_H
#define PDRLIB_H

#include "../include/pdi.h"

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
typedef struct pdi_req __far *RQ;
typedef const char __far *LPCSTR;

#define PDIENTRY_DECL short __far __pascal __export PDIENTRY(RQ r)

static WORD p_len(LPCSTR s)
{
    WORD n = 0;
    while (s[n])
        n++;
    return n;
}
static void p_cpy(char __far *d, LPCSTR s, WORD n)
{
    while (n > 1 && *s) {
        *d++ = *s++;
        n--;
    }
    if (n)
        *d = 0;
}
static void p_zero(void __far *d, WORD n)
{
    BYTE __far *p = (BYTE __far *)d;
    while (n--)
        *p++ = 0;
}
static void p_copy(BYTE __far *d, const BYTE __far *s, WORD n)
{
    while (n--)
        *d++ = *s++;
}

/* Ausgabe in den Puffer der GUI; passt es nicht, outmax = 0 (Fehler) */
static void put(RQ r, const BYTE __far *s, WORD n)
{
    if (!r->outmax || n > r->outmax - r->outn) {
        r->outmax = 0;
        return;
    }
    p_copy(r->out + r->outn, s, n);
    r->outn += n;
}
static void pstr(RQ r, LPCSTR s)
{
    put(r, (const BYTE __far *)s, p_len(s));
}
static void numtxt(char __far *b, WORD v)
{
    char t[6];
    short n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        *b++ = t[--n];
    *b = 0;
}

/* PackBits (TIFF, = PostScript RunLengthDecode): n Byte aus s nach d,
   Laenge zurueck; d braucht n + n / 128 + 1 Byte */
static WORD packbits(BYTE __far *d, const BYTE __far *s, WORD n)
{
    WORD i = 0, o = 0;
    while (i < n) {
        WORD r = 1;
        while (i + r < n && r < 128 && s[i + r] == s[i])
            r++;
        if (r >= 2) {
            d[o++] = (BYTE)(257 - r);
            d[o++] = s[i];
            i += r;
        } else {
            WORD a = i, l = 0;
            while (i < n && l < 128 && !(i + 1 < n && s[i + 1] == s[i] &&
                                         (i + 2 >= n || s[i + 2] == s[i]))) {
                i++;
                l++;
            }
            if (!l) {                           /* Paar am Ende          */
                i++;
                l = 1;
            }
            d[o++] = (BYTE)(l - 1);
            p_copy(d + o, s + a, l);
            o += l;
        }
    }
    return o;
}

/* Gemeinsamer Teil von PDI_INFO: Geraet dev aus einer Tabelle */
static short info_put(RQ r, WORD ndev, WORD work, WORD caps, WORD defdpi,
                      LPCSTR name, LPCSTR tech)
{
    struct pdi_info i;
    WORD n = sizeof(i);
    p_zero(&i, sizeof(i));
    i.version = PDI_VERSION;
    i.size = sizeof(i);
    i.ndev = ndev;
    i.work = work;
    i.caps = caps;
    i.dpi = 300;
    i.defdpi = defdpi;
    p_cpy(i.name, name, sizeof(i.name));
    p_cpy(i.tech, tech, sizeof(i.tech));
    if (n > r->outmax)
        n = r->outmax;
    if (n < 4)
        return PDI_ERR_PARM;
    p_copy(r->out, (const BYTE __far *)&i, n);
    r->outn = n;
    return PDI_OK;
}

#endif
