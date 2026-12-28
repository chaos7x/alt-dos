/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_LIB1.DLL, R_LIB2.DLL, R_LIB3.DLL, Hilfsmodule des
 * Win16-Vergleichstests R_LIB (docs/WIN16-TEST.md). Merken sich, wie sie
 * gestartet wurden. R_LIB1 bindet R_LIB2 ein, R_LIB3 lehnt den Start ab
 * (LibMain = 0). Eine Quelle, LIBNR waehlt das Modul (build.sh).
 */
#include <windows.h>

extern WORD get_ss(void);
#pragma aux get_ss = "mov ax, ss" value [ax];

/* 0 SS, 1 GetCurrentTask, 2 Reihenfolge, 3 Datensegment, 4 Halde,
   5 Befehlszeile da, 6 Datensegment der rufenden Task (GetCurrentPDB) */
static WORD v[8];

#if LIBNR == 2
static WORD seq;
WORD FAR PASCAL __export Lib2Next(void) { return ++seq; }
WORD FAR PASCAL __export Lib2Get(WORD i) { return v[i & 7]; }
#else
extern WORD FAR PASCAL Lib2Next(void);
#endif
#if LIBNR == 1
/* Speicherblock statt hInstance in CreateWindow: Delphi 1.0 gibt TMemo
   einen eigenen Datenblock mit. GMEM_SHARE gehoert dem Modul des Rufers,
   sonst der Task; gesucht wird die Klasse beim Besitzer. Bits: Fenster mit
   Block der DLL, der Task, mit hInstance der DLL; GetExePtr nennt die DLL,
   das Programm */
static HINSTANCE inst;
UINT WINAPI GetExePtr(HANDLE);
static BOOL win_ok(HANDLE hi)
{
    HWND h = CreateWindow("R_LibKl", "", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, NULL);
    if (h)
        DestroyWindow(h);
    return h != 0;
}
static WORD block(void)
{
    static WNDCLASS c;
    HGLOBAL a = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, 4096);
    HGLOBAL b = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 4096);
    WORD r;
    c.lpfnWndProc = DefWindowProc;
    c.hInstance = inst;
    c.lpszClassName = "R_LibKl";
    RegisterClass(&c);
    r = win_ok(a) | win_ok(b) << 1 | win_ok(inst) << 2 |
        (GetExePtr(a) == GetExePtr(inst)) << 3 |
        (GetExePtr(b) == GetModuleHandle("R_LIB")) << 4 | (GetExePtr(b) == 0) << 5;
    GlobalFree(a);
    GlobalFree(b);
    UnregisterClass("R_LibKl", inst);
    return r;
}
WORD FAR PASCAL __export Lib1Get(WORD i) { return i == 8 ? block() : v[i & 7]; }
#endif
#if LIBNR == 3
WORD FAR PASCAL __export Lib3Get(WORD i) { return v[i & 7]; }
#endif

int FAR PASCAL LibMain(HINSTANCE hi, WORD ds, WORD heap, LPSTR cmd)
{
#if LIBNR == 1
    inst = hi;
#endif
    v[0] = get_ss();
    v[1] = (WORD)GetCurrentTask();
    v[2] = Lib2Next();
    v[3] = (ds | 1) == ((WORD)hi | 1);   /* Windows: DI = Griff, DS = Selektor */
    v[4] = heap;
    v[5] = SELECTOROF(cmd) != 0;
    v[6] = GetCurrentPDB();
#if LIBNR == 3
    GlobalAddAtom("R_LIB3");
    return 0;
#else
    return 1;
#endif
}

int FAR PASCAL __export WEP(int n) { return 1; }
