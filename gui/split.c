/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUI.EXE - Win16-Programme in eigenem Prozess (6.9,
 * docs/ZWEI-PROZESSE.md). An mit dem Haken in den Programmeigenschaften
 * oder fuer alle mit SET WIN16PROC=1, sonst laeuft alles in einem Prozess.
 *
 * Mit dem ersten getrennten Programm startet W16PROC.EXE. Dort laeuft nur noch
 * der Code der Programme und ihrer DLLs; der Kernel (kernel/w16proc.c)
 * wechselt bei jedem Aufruf einer Funktion hierher und bei der Rueckkehr
 * wieder hinueber. Die Funktionen selbst merken davon nichts. Rechnet ein
 * Programm laenger als zwei Takte, kehrt der Kernel in die Hauptschleife
 * zurueck (xw_late): die Oberflaeche bedient die anderen weiter und fragt
 * mit xw_go nach.
 */
#include "gui.h"

int  xw_task;
WORD xw_late;
static WORD xw_on, xw_first;
static void xw_start(void);
static struct fapi_split __far xw_p;
static struct fapi_splitstat xw_s;
extern void __far __cdecl tsw_zur(void);
extern char fbuf[264];
DWORD API RegGetDword(LPCSTR path, LPCSTR name, DWORD def);
BYTE __far xw_ld;                       /* Modul wird geladen: sein Code
                                           laeuft 1 in der GUI, 2 in W    */
WORD API GetSystemDirectory(LPSTR b, WORD n);
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);
static WORD fapi_segx(WORD op, void FAR *p)
{
    return fapi_sel(NK_SEGCTL, SELOF(p), SEG_SPLIT, op, OFFOF(p));
}
unsigned lar_x(unsigned sel);           /* LAR ax,bx; Fehler 0           */
#pragma aux lar_x = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];

/* Beim Start, solange die LDT nur die Segmente von GUI.EXE hat und kein
   Programm: alles darunter ist unser Code */
void xw_own(void)
{
    WORD i;
    for (i = 2; i < 64; i++)
        if (lar_x((i << 3) | 7))
            xw_first = i + 1;
}

/* Wo laeuft der Code des Programms path? SET WIN16PROC=1: alle getrennt, =0:
   keines, sonst nach dem Haken in den Eigenschaften (Programm-Manager), ein
   Eintrag je Dateiname. -> 1 in der GUI, 2 getrennt */
BYTE xw_want(LPCSTR path)
{
    static const char __far key[] = "HKEY_LOCAL_MACHINE\\SOFTWARE\\AT-DOS\\Separate-Process";
    WORD i, k = 0;
    char c = 0;
    if (!NK_FAILED(DosGetEnv("WIN16PROC", fbuf, 4)))
        c = fbuf[0];
    if (c == '0')
        return 1;
    if (c != '1') {
        for (i = 0; path[i]; i++)
            if (path[i] == '\\' || path[i] == ':')
                k = i + 1;
        if (!RegGetDword(key, path + k, 0))
            return 1;
    }
    xw_start();
    return xw_on ? 2 : 1;
}

/* DX fuer SEG_TOCODE und SEG_ALIAS: 1 = neuer Code laeuft in der GUI. Beim
   Laden sagt es das Modul, sonst das laufende Programm */
WORD xw_dx(void)
{
    int t = own_task();
    if (!xw_on)
        return 1;
    if (xw_ld)
        return xw_ld == 1;
    return t < 0 || !wt[t].hmod || wm[wt[t].hmod - HM1].ingui;
}

/* laeuft Programm t ganz in der GUI? Dann darf es weiter, waehrend drueben
   eines rechnet */
int xw_ingui(int t)
{
    t = PROG(t);
    return px_is(t) || w32_task(t) || (wt[t].hmod && wm[wt[t].hmod - HM1].ingui);
}

/* Codesegment kurz beschreibbar machen; -> fuer SEG_TOCODE danach */
WORD xw_todata(WORD sel)
{
    WORD g = (lar_x(sel) & 0x0800) != 0;
    fapi_call(NK_SEGCTL, SEG_TODATA, sel, 0);
    return g;
}

/* Vor dem ersten getrennten Programm (xw_want) */
static void xw_start(void)
{
    static const char __far k_off[] = "Win16 in eigenem Prozess: geht nicht, Fehler ";
    static const char __far k_on[] = "Win16 in eigenem Prozess";
    static const char __far k_exe[] = "\\W16PROC.EXE";
    WORD i, r;
    if (xw_on)
        return;
    if (!(xw_p.fill = seg_new(0)))
        return;
    fmemset(MKFP(xw_p.fill, 0), 0xCD, 0x8000U);
    fmemset(MKFP(xw_p.fill, 0x8000U), 0xCD, 0x8000U);
    xw_p.ip = OFFOF((void FAR *)tsw_zur);
    xw_p.cs = SELOF((void FAR *)tsw_zur);
    xw_p.save = (void FAR *)mainsave;
    xw_p.late = (void FAR *)&xw_late;
    xw_p.cur = (void FAR *)&cur_task;
    xw_p.own = xw_first;
    xw_p.ncs = xw_p.cs;
    r = fapi_segx(SPLIT_OPEN, (void FAR *)&xw_p);
    if (!r) {
        i = GetSystemDirectory(fbuf, 240);
        fstrncpy(fbuf + i, k_exe, sizeof(k_exe));
        r = DosExecPgm(fbuf, EXEC_DETACH);
        for (i = 0; !r && i < 500; i++) {
            if (!fapi_segx(SPLIT_STAT, (void FAR *)&xw_s)) {
                xw_on = 1;
                glogfs("", k_on);
                return;
            }
            DosSleep(10);
        }
        fapi_segx(SPLIT_CLOSE, (void FAR *)&xw_p);
    }
    seg_del(xw_p.fill);
    glogfn(k_off, r);
}

/* task_run: die Frist ist um (1) oder der zweite Prozess beendet (2) */
void xw_after(int t)
{
    xw_task = xw_late == 1 ? t + 1 : 0;
    if (xw_late == 2) {
        xw_on = 0;
        wt[t].quitcode = 0xFF;
        wt[t].state = WT_DEAD;
    }
    xw_late = 0;
}

/* Programm beendet, waehrend es drueben rechnet */
void xw_abort(void)
{
    xw_task = 0;
    fapi_segx(SPLIT_KILL, (void FAR *)&xw_p);
}

/* Zaehler ins GUI.LOG (task_reap) */
void xw_log(void)
{
    static const char __far k[] = "Win16-Prozess: Aufrufe %lu, Rueckwege %lu, "
        "Deskriptoren %lu, INT/#NP/Fehler %lu, Fristen %lu, LDT %u";
    if (xw_on && !fapi_segx(SPLIT_STAT, (void FAR *)&xw_s)) {
        _wsprintf(fbuf, k, xw_s.calls, xw_s.rets, xw_s.lazy, xw_s.faults, xw_s.late, xw_s.ldt);
        glogs("", fbuf);
    }
}
