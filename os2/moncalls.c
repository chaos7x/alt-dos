/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MONCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Geraetemonitore.
 * AT-DOS kennt nur den fuer die Tastatur (KBD$), und nur im eigenen
 * Prozess: so lesen Programmer's WorkBench und QuickHelp ihre Tasten. Die
 * Arbeit macht KBDCALLS.DLL (ATMON*), weil Kbd* und DosMon* dieselbe
 * Schlange brauchen. Andere Geraete (MOUSE$, LPT1) meldet DosMonOpen ab.
 */
#include "os2dll.h"

const char os2_mod[] = "MONCALLS";

#define ERROR_MONITORS_NOT_SUPPORTED 165
#define HMON 1

extern USHORT __far __pascal ATMONREG(USHORT on);
extern USHORT __far __pascal ATMONREAD(USHORT wait, PBYTE p, USHORT cb);
extern USHORT __far __pascal ATMONWRITE(PBYTE p);

static unsigned char open;

USHORT API DOSMONOPEN(PSZ dev, PUSHORT h)
{
    static const char kbd[] = "KBD$";
    unsigned i, k = 0;
    if (dev[0] == '\\')                 /* \DEV\KBD$                       */
        k = 5;
    for (i = 0; i < sizeof(kbd); i++)
        if (dev[k + i] != kbd[i] && (dev[k + i] & 0xDF) != kbd[i])
            return ERROR_MONITORS_NOT_SUPPORTED;
    open = 1;
    *h = HMON;
    return NO_ERROR;
}

USHORT API DOSMONCLOSE(USHORT h)
{
    if (h != HMON || !open)
        return ERROR_INVALID_HANDLE;
    open = 0;
    return ATMONREG(0);
}

/* Die Puffer des Programms braucht AT-DOS nicht; `index` (Sitzung) gilt
   immer der eigenen */
USHORT API DOSMONREG(USHORT h, PBYTE in, PBYTE out, USHORT pos, USHORT index)
{
    (void)in; (void)out; (void)pos; (void)index;
    if (h != HMON || !open)
        return ERROR_INVALID_HANDLE;
    return ATMONREG(1);
}

USHORT API DOSMONREAD(PBYTE in, USHORT wait, PBYTE data, PUSHORT cb)
{
    USHORT r;
    (void)in;
    r = ATMONREAD(wait, data, *cb);
    *cb = r ? 0 : 14;
    return r;
}

USHORT API DOSMONWRITE(PBYTE out, PBYTE data, USHORT cb)
{
    (void)out;
    return cb < 14 ? ERROR_INVALID_PARAMETER : ATMONWRITE(data);
}
