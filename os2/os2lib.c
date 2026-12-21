/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OS/2-1.x-Schicht: gemeinsame Hilfen, in jede DLL gebunden */
#include "os2dll.h"

USHORT os2_err(unsigned r, USHORT allg)
{
<<<<<<< Updated upstream
    return FAPI_OS2ERR(r, allg);        /* Tabelle in fapi_abi.h          */
=======
    return FAPI_ERRCODE(r, allg, FERR_OS2);     /* include/fapi_err.h */
>>>>>>> Stashed changes
}

unsigned os2_strlen(const char __far *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

/* "OS/2: DOSCALLS.123 fehlt" auf die Fehlerausgabe (Handle 2) - so sieht
   man, welche Funktion ein Programm noch braucht */
void __far __loadds os2_missing(unsigned ord)
{
    const char *mod = os2_mod;
    static char m[48];
    static const char a[] = "OS/2-Schicht: ";
    static const char b[] = " fehlt\r\n";
    unsigned n = 0, i, d;
    for (i = 0; a[i]; i++)
        m[n++] = a[i];
    for (i = 0; mod[i] && i < 8; i++)
        m[n++] = mod[i];
    m[n++] = '.';
    for (d = 1000; d > 1 && d > ord; d /= 10)
        ;
    for (; d; d /= 10)
        m[n++] = (char)('0' + ord / d % 10);
    for (i = 0; b[i]; i++)
        m[n++] = b[i];
    F(FAPI_WRITE, 2, OWN(m), n);
}
