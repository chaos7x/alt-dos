/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - VFWDRV.DLL: kleinster installierbarer Treiber fuer
   VFWTEST (docs/MULTIMEDIA.md Stufe 7) */
#include <windows.h>

static int len;                         /* Zeichen der Parameter          */

int CALLBACK LibMain(HINSTANCE h, WORD ds, WORD heap, LPSTR cmd)
{
    (void)h; (void)ds; (void)heap; (void)cmd;
    return 1;
}
LRESULT CALLBACK __export DriverProc(DWORD id, HDRVR h, UINT msg, LPARAM a, LPARAM b)
{
    switch (msg) {
    case DRV_OPEN:
        for (len = 0; a && ((LPSTR)a)[len]; len++)
            ;
        return 1;
    case 0x4000: return a + b;
    case 0x4001: return len;
    case 0x400B: return *(DWORD FAR *)(a + 16) == 0x32545354UL ? 0 : -2;    /* "TST2" */
    }
    return msg >= 0x4000 ? -1 : DefDriverProc(id, h, msg, a, b);
}
