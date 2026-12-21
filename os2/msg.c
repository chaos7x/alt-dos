/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MSG.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Meldungen
 * ausgeben und %1..%9 einsetzen. Meldungsdateien (.MSG, DosGetMessage)
 * kommen spaeter. Eigener Code nach der veroeffentlichten Schnittstelle.
 */
#include "os2dll.h"

const char os2_mod[] = "MSG";

USHORT API DOSPUTMESSAGE(USHORT h, USHORT n, PSZ m)
{
    unsigned r = fx(FAPI_WRITE, FP_SEG(m), h, FP_OFF(m), n);
    return r >= FAPI_ERR_FIRST ? os2_err(r, ERROR_INVALID_HANDLE) : NO_ERROR;
}

/* tab[0..cnt-1] = Einsetztexte; Ergebnis in d (Platz dlen), Laenge *pn */
USHORT API DOSINSMESSAGE(PSZ __far *tab, USHORT cnt, PSZ m, USHORT mlen,
                         PSZ d, USHORT dlen, PUSHORT pn)
{
    unsigned i, o = 0, k;
    if (cnt > 9)
        return 87;                      /* ERROR_INVALID_PARAMETER         */
    for (i = 0; i < mlen; i++) {
        if (m[i] == '%' && i + 1 < mlen && m[i + 1] >= '1' && m[i + 1] <= '9'
            && (unsigned)(m[i + 1] - '1') < cnt) {
            PSZ s = tab[m[i + 1] - '1'];
            for (k = 0; s[k]; k++) {
                if (o >= dlen)
                    return ERROR_BUFFER_OVERFLOW;
                d[o++] = s[k];
            }
            i++;
            continue;
        }
        if (o >= dlen)
            return ERROR_BUFFER_OVERFLOW;
        d[o++] = m[i];
    }
    *pn = o;
    return NO_ERROR;
}
