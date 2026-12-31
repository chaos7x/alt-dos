/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MSG.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Meldungen
 * ausgeben und %1..%9 einsetzen. Meldungsdateien (.MSG, DosGetMessage)
 * kommen spaeter. Eigener Code nach der veroeffentlichten Schnittstelle.
 */
#include "os2dll.h"

const char os2_mod[] = "MSG";

#define MR_TOO_LONG   316
#define MR_BAD_COUNT  320

USHORT API DOSPUTMESSAGE(USHORT h, USHORT n, PSZ m)
{
    unsigned r = fx(NK_WRITE, FP_SEG(m), h, FP_OFF(m), n);
    return r >= NK_E_FIRST ? os2_err(r, ERROR_INVALID_HANDLE) : NO_ERROR;
}

/* tab[0..cnt-1] = Einsetztexte; Ergebnis in d (Platz dlen), Laenge *pn */
USHORT API DOSINSMESSAGE(PSZ __far *tab, USHORT cnt, PSZ m, USHORT mlen,
                         PSZ d, USHORT dlen, PUSHORT pn)
{
    unsigned i, o = 0;
    PSZ s;
    if (cnt > 9)
        return MR_BAD_COUNT;
    for (i = 0; i < mlen; i++) {
        if (m[i] == '%' && i + 1 < mlen && m[i + 1] >= '1' && m[i + 1] <= '9'
            && (unsigned)(m[i + 1] - '1') < cnt) {
            for (s = tab[m[++i] - '1']; *s; s++) {
                if (o >= dlen)
                    goto voll;
                d[o++] = *s;
            }
            continue;
        }
        if (o >= dlen)
            goto voll;
        d[o++] = m[i];
    }
    *pn = o;
    return NO_ERROR;
voll:                                   /* was passt, steht da             */
    *pn = o;
    return MR_TOO_LONG;
}
