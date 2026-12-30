/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - RUNALL.EXE startet die Win16-Vergleichstests R_*.EXE aus dem
 * eigenen Verzeichnis nacheinander und wartet jeweils auf ihr Ende
 * (docs/WIN16-TEST.md, Teil B). Mit /X am Ende ExitWindows - so laeuft
 * der Sollwert-Lauf unter Windows 3.1 ohne Eingriff (WIN.INI run=).
 * Schreibt RUNALL.LOG (welcher Test, Rueckgabe von WinExec).
 */
#include "w16log.h"

static const char *const tests[] = { "R_KRNL.EXE", "R_USER.EXE", "R_MSG.EXE", "R_CTL.EXE", "R_DLG.EXE", "R_GDI.EXE", "R_TXT.EXE", "R_MF.EXE", "R_PRN.EXE", "R_PAL.EXE", "R_IPC.EXE", "R_DISP.EXE", "R_GAP.EXE", "R_GD2.EXE",
    "R_LIB.EXE", "R_WAIT.EXE" };

static void wait_end(HINSTANCE h)
{
    MSG m;
    DWORD t0 = GetTickCount();
    while (GetModuleUsage(h) > 0 && GetTickCount() - t0 < 120000UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char p[160];
    unsigned i;
    HINSTANCE h;
    lg_open(hi, "RUNALL");
    lg_group("RUNALL");
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        lg_dir(p, tests[i]);
        h = WinExec(p, SW_SHOWMINNOACTIVE);
        lg_num(tests[i], (WORD)h >= 32 ? 32 : (WORD)h);
        if ((WORD)h >= 32)
            wait_end(h);
    }
    lg_close();
    while (*cmd == ' ')
        cmd++;
    if (cmd[0] == '/' && (cmd[1] == 'X' || cmd[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}
