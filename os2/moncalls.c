/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MONCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Geraetemonitore
 * (Tastaturfilter und Aehnliches) gibt es bei AT-DOS nicht. Programme, die
 * sie nur anbieten, laden so und bekommen beim Oeffnen einen Fehler.
 */
#include "os2dll.h"

const char os2_mod[] = "MONCALLS";

USHORT API DOSMONOPEN(PSZ dev, PUSHORT h)
{
    (void)dev; (void)h;
    return 165;                         /* ERROR_MONITORS_NOT_SUPPORTED    */
}

USHORT API DOSMONCLOSE(USHORT h) { (void)h; return ERROR_INVALID_HANDLE; }
