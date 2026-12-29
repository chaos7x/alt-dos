/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OS/2-1.x-Schicht: gemeinsame Hilfen, in jede DLL gebunden */
#include "os2dll.h"

USHORT os2_err(unsigned r, USHORT allg)
{
    return FAPI_OS2ERR(r, allg);        /* include/fapi_err.h             */
}

unsigned os2_strlen(const char __far *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

unsigned os2_npset(USHORT h, PNPS p)
{
    p->name = 0;
    return fx(NK_NPIPE, FP_SEG(p), NPIPE_STATE, h, FP_OFF(p));
}

unsigned os2_npstat(USHORT h, PNPS p)
{
    p->mask = 0;
    return os2_npset(h, p);
}

USHORT os2_nperr(USHORT h, unsigned r)
{
    struct fapi_npstate s;
    if (r == NK_E_AGAIN)
        return ERROR_NO_DATA;
    if (r != NK_ERROR)
        return os2_err(r, ERROR_BAD_PIPE);
    if (os2_npstat(h, &s) || s.state == NPS_DISC || s.state == NPS_LISTEN)
        return ERROR_PIPE_NOT_CONNECTED;
    return ERROR_BROKEN_PIPE;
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
    F(NK_WRITE, 2, OWN(m), n);
}
