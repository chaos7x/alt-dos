/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MOUCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Stufe 1 meldet
 * "keine Maus", damit Programme ohne Maus weiterlaufen; die Maus selbst
 * (FAPI MouOpen/MouReadEvent) kommt in einer spaeteren Stufe.
 */
#include "os2dll.h"

const char os2_mod[] = "MOUCALLS";

#define ERROR_MOUSE_NO_DEVICE 385

USHORT API MOUOPEN(PSZ drv, PUSHORT h)
{
    (void)drv;
    *h = 0;
    return ERROR_MOUSE_NO_DEVICE;
}

USHORT API MOUCLOSE(USHORT h)
{
    (void)h;
    return NO_ERROR;
}
