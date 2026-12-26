/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - installierbare Treiber fuer Win16-Programme: OpenDriver,
 * CloseDriver, SendDriverMessage, GetDriverModuleHandle, GetNextDriver,
 * GetDriverInfo (docs/MULTIMEDIA.md Stufe 7). Ein Treiber ist eine DLL
 * mit DriverProc; Namen stehen in SYSTEM.INI [Drivers] (Schluessel =
 * Datei Parameter) oder sind gleich der Dateiname.
 *
 * Reihenfolge der Nachrichten nach der Doku des Windows-3.1-SDK: beim
 * ersten Oeffnen DRV_LOAD, DRV_ENABLE, dann DRV_OPEN (Ergebnis = Kennung
 * fuer alle weiteren); beim Schliessen DRV_CLOSE, beim letzten
 * DRV_DISABLE und DRV_FREE.
 *
 * Modell large mit -zc -zt0 -zdp wie wing.c (nichts in DGROUP).
 */
#include "gui.h"
#include "idrv.h"

WORD  API LoadLibrary(LPCSTR name);
void  API FreeLibrary(WORD h);
DWORD API GetProcAddress(WORD h, LPCSTR name);
WORD  API SetErrorMode(WORD m);
short API GetPrivateProfileString(LPCSTR s, LPCSTR k, LPCSTR d, LPSTR o, short n, LPCSTR f);

#define DRV_LOAD    1
#define DRV_ENABLE  2
#define DRV_OPEN    3
#define DRV_CLOSE   4
#define DRV_DISABLE 5
#define DRV_FREE    6
#define NDRV        16

static struct {
    WORD  hmod;                         /* 0 = frei                       */
    void  FAR *fn;
    DWORD id;
    char  name[32];                     /* Name, mit dem geoeffnet wurde  */
} dr[NDRV];

/* DriverProc(id, h, msg, a, b) mit dem Datensegment der DLL */
DWORD drv_call(void FAR *fn, DWORD id, WORD h, WORD m, DWORD a, DWORD b)
{
    WORD w[8];
    w[0] = HIWORD(id); w[1] = LOWORD(id);
    w[2] = h; w[3] = m;
    w[4] = HIWORD(a); w[5] = LOWORD(a);
    w[6] = HIWORD(b); w[7] = LOWORD(b);
    return (DWORD)call16f(fn, ds_of_code(SELOF(fn), cur_task >= 0 ? wt[cur_task].hinst : gui_ds),
                          8, (const WORD FAR *)w);
}
static int dr_ok(WORD h)
{
    return h >= 1 && h <= NDRV && dr[h - 1].hmod;
}
static WORD dr_uses(WORD hmod)
{
    WORD i, n = 0;
    for (i = 0; i < NDRV; i++)
        if (dr[i].hmod == hmod)
            n++;
    return n;
}
WORD API OpenDriver(LPCSTR name, LPCSTR sect, DWORD lp)
{
    static char f[144];
    char FAR *par;
    WORD i, em, hm;
    DWORD first;
    if (!name || !*name)
        return 0;
    for (i = 0; i < NDRV && dr[i].hmod; i++)
        ;
    if (i == NDRV)
        return 0;
    if (GetPrivateProfileString(sect && *sect ? sect : (LPCSTR)"drivers", name, "", f,
                                sizeof(f), "SYSTEM.INI") == 0)
        fstrncpy(f, name, sizeof(f));
    for (par = f; *par && *par != ' ' && *par != '\t'; par++)
        ;
    if (*par)                           /* Rest der Zeile fuer DRV_OPEN   */
        *par++ = 0;
    while (*par == ' ' || *par == '\t')
        par++;
    em = SetErrorMode(0x8001);          /* fehlt die Datei: still         */
    hm = LoadLibrary(f);
    SetErrorMode(em);
    if (hm < 32)
        return 0;
    dr[i].fn = (void FAR *)GetProcAddress(hm, "DRIVERPROC");
    if (!dr[i].fn) {
        FreeLibrary(hm);
        return 0;
    }
    first = dr_uses(hm);
    dr[i].hmod = hm;                    /* belegt, bevor der Treiber laeuft */
    dr[i].id = 0;
    fstrncpy(dr[i].name, name, sizeof(dr[i].name));
    if (!first) {
        if (!drv_call(dr[i].fn, 0, i + 1, DRV_LOAD, 0, 0))
            goto fail;
        drv_call(dr[i].fn, 0, i + 1, DRV_ENABLE, 0, 0);
    }
    dr[i].id = drv_call(dr[i].fn, 0, i + 1, DRV_OPEN, *par ? (DWORD)par : 0, lp);
    if (dr[i].id)
        return i + 1;
    if (!first) {
        drv_call(dr[i].fn, 0, i + 1, DRV_DISABLE, 0, 0);
        drv_call(dr[i].fn, 0, i + 1, DRV_FREE, 0, 0);
    }
fail:
    dr[i].hmod = 0;
    FreeLibrary(hm);
    return 0;
}
LONG API SendDriverMessage(WORD h, WORD m, DWORD a, DWORD b)
{
    return dr_ok(h) ? (LONG)drv_call(dr[h - 1].fn, dr[h - 1].id, h, m, a, b) : 0;
}
LONG API CloseDriver(WORD h, DWORD a, DWORD b)
{
    WORD hm;
    if (!dr_ok(h) || !SendDriverMessage(h, DRV_CLOSE, a, b))
        return 0;
    hm = dr[h - 1].hmod;
    if (dr_uses(hm) == 1) {
        drv_call(dr[h - 1].fn, 0, h, DRV_DISABLE, 0, 0);
        drv_call(dr[h - 1].fn, 0, h, DRV_FREE, 0, 0);
    }
    dr[h - 1].hmod = 0;
    FreeLibrary(hm);
    return 1;
}
WORD API GetDriverModuleHandle(WORD h)
{
    return dr_ok(h) ? dr[h - 1].hmod : 0;
}
/* fl: 1 = je Treiber nur der erste Griff, 2 = rueckwaerts; h = 0: Anfang */
WORD API GetNextDriver(WORD h, DWORD fl)
{
    short i, k, d = (fl & 2) ? -1 : 1;
    for (i = h ? (short)(h - 1) + d : d > 0 ? 0 : NDRV - 1; i >= 0 && i < NDRV; i += d) {
        if (!dr[i].hmod)
            continue;
        for (k = 0; (fl & 1) && k < i && dr[k].hmod != dr[i].hmod; k++)
            ;
        if (!(fl & 1) || k == i)
            return i + 1;
    }
    return 0;
}
/* DRIVERINFOSTRUCT: length, hDriver, hModule, szAliasName[128] */
BOOL API GetDriverInfo(WORD h, WORD FAR *p)
{
    if (!dr_ok(h) || !p || p[0] < 134)
        return 0;
    p[1] = h;
    p[2] = dr[h - 1].hmod;
    fstrncpy((LPSTR)(p + 3), dr[h - 1].name, 128);
    return 1;
}
