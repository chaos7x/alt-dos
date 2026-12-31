/* SPDX-License-Identifier: GPL-2.0-or-later */
/* zweidlg.c - zwei Programme mit gleichzeitig offenen Standarddialogen
 * (Oeffnen, Farbe): PROG.LOG muss C:\DOS\EINS.TXT und D0C0B nennen, PROG2.LOG
 * C:\O\ZWEI.DAT und 181716. Gebaut und gestartet von prog.sh */
#include "w16log.h"
#include <commdlg.h>
static int nr, tick; static char fn[80], ti[40]; static OPENFILENAME of; static CHOOSECOLOR cc;
static COLORREF cu[16]; static HWND dlg;
static void ms(void FAR *p, unsigned n) { BYTE FAR *b = p; while (n--) *b++ = 0; }
BOOL FAR PASCAL __export En(HWND h, LPARAM l)
{
    static char c[20]; GetClassName(h, c, 20);
    if (IsWindowVisible(h) && c[0] == '#') dlg = h;
    return 1;
}
static FARPROC ep;
void FAR PASCAL __export T(HWND h, UINT m, UINT id, DWORD t)
{
    static char s[60];
    tick++;
    dlg = 0; EnumTaskWindows(GetCurrentTask(), (WNDENUMPROC)ep, 0);
    if (!dlg) return;
    if (tick == (nr == 1 ? 12 : 16) || tick == (nr == 1 ? 32 : 36)) {
        if (tick < 20) {
            SetDlgItemText(dlg, 1152, nr == 1 ? "eins.txt" : "zwei.dat");
            GetDlgItemText(dlg, 1136, s, 60); lg_str("Typ", s);
        } else {
            SetDlgItemText(dlg, 706, nr == 1 ? "11" : "22"); SetDlgItemText(dlg, 707, nr == 1 ? "12" : "23");
            SetDlgItemText(dlg, 708, nr == 1 ? "13" : "24");
        }
        PostMessage(dlg, WM_COMMAND, IDOK, MAKELPARAM(GetDlgItem(dlg, IDOK), BN_CLICKED));
    }
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmdl, int show)
{
    static char me[100]; MSG m;
    nr = cmdl[0] == '2' ? 2 : 1;
    lg_open(hi, nr == 1 ? "PROG" : "PROG2");
    if (nr == 1) { lg_dir(me, "PROG.EXE 2"); WinExec(me, 1); }
    ep = MakeProcInstance((FARPROC)En, hi);
    SetTimer(0, 0, 250, (TIMERPROC)MakeProcInstance((FARPROC)T, hi));
    ms(&of, sizeof(of)); of.lStructSize = sizeof(of); of.hwndOwner = 0;
    of.lpstrFilter = nr == 1 ? "Text\0*.txt\0" : "Daten\0*.dat\0"; of.nFilterIndex = 1;
    of.lpstrFile = fn; of.nMaxFile = sizeof(fn); of.lpstrFileTitle = ti; of.nMaxFileTitle = sizeof(ti);
    of.lpstrInitialDir = nr == 1 ? "C:\\DOS" : "C:\\O";
    lg_yes("Open", GetOpenFileName(&of)); lg_str("Datei", fn); lg_num("tick", tick);
    while (tick < 22) { GetMessage(&m, 0, 0, 0); DispatchMessage(&m); }
    ms(&cc, sizeof(cc)); cc.lStructSize = sizeof(cc); cc.lpCustColors = cu; cc.Flags = CC_RGBINIT | CC_FULLOPEN;
    lg_yes("Farbe", ChooseColor(&cc)); lg_hex("rgb", cc.rgbResult);
    lg_note("Ende"); lg_close();
    while (nr == 1 && tick < 45) { GetMessage(&m, 0, 0, 0); DispatchMessage(&m); }
    if (nr == 1) ExitWindows(0, 0);
    return 0;
}
