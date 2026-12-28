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
WORD FAR PASCAL __export Lib1Get(WORD i) { return v[i & 7]; }
#endif
#if LIBNR == 3
WORD FAR PASCAL __export Lib3Get(WORD i) { return v[i & 7]; }
#endif

int FAR PASCAL LibMain(HINSTANCE hi, WORD ds, WORD heap, LPSTR cmd)
{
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
