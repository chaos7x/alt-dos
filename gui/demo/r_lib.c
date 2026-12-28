/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_LIB.EXE, Win16-Vergleichstest (docs/WIN16-TEST.md): wie und
 * auf wessen Stapel der Startcode (LibEntry/LibMain) von DLLs laeuft, die
 * ein Programm fest einbindet. Anlass: Das Setup von Borland Delphi 1.0
 * merkt sich dort SS und erkennt daran spaeter Zeiger auf den Stapel; mit
 * dem Stapel des Aufrufers uebersprang es alle Auswahldialoge.
 */
#include "w16log.h"

extern WORD FAR PASCAL Lib1Get(WORD i);
extern WORD FAR PASCAL Lib2Get(WORD i);
extern WORD get_ss(void);
#pragma aux get_ss = "mov ax, ss" value [ax];

static void one(LPCSTR g, WORD (FAR PASCAL *f)(WORD))
{
    lg_group(g);
    lg_yes("SS.wie.Programm", f(0) == get_ss());
    lg_yes("Task.wie.Programm", f(1) == (WORD)GetCurrentTask());
    lg_yes("PDB.wie.Programm", f(6) == GetCurrentPDB());
    lg_num("Reihenfolge", f(2));
    lg_num("DS=hInstance", f(3));
    lg_num("Halde", f(4));
    lg_num("Befehlszeile", f(5));
}

static void weg(ATOM a)
{
    if (a)
        GlobalDeleteAtom(a);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char p[160];
    MSG m;
    DWORD t0;
    HINSTANCE h;
    ATOM a;
    lg_open(hi, "R_LIB");
    one("KERNEL.LibMain.direkt", Lib1Get);
    one("KERNEL.LibMain.ueber.DLL", Lib2Get);
    lg_group("KERNEL.LibMain.0");
    lg_dir(p, "R_LIB3.DLL");
    h = LoadLibrary(p);
    lg_yes("LoadLibrary.Fehler", (WORD)h < 32);
    lg_num("LoadLibrary", (WORD)h < 32 ? (WORD)h : 32);
    a = GlobalFindAtom("R_LIB3");
    lg_yes("LibMain.lief", a != 0);
    weg(a);
    lg_dir(p, "R_LIBX.EXE");
    h = WinExec(p, SW_SHOWNOACTIVATE);
    lg_num("WinExec", (WORD)h < 32 ? (WORD)h : 32);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1500)
        if (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessage(&m);
    a = GlobalFindAtom("R_LIB3");
    lg_yes("Programm.LibMain.lief", a != 0);
    weg(a);
    a = GlobalFindAtom("R_LIBX");
    lg_yes("Programm.lief", a != 0);
    weg(a);
    lg_yes("Modul.danach", GetModuleHandle("R_LIB3") != 0);
    lg_close();
    return 0;
}
