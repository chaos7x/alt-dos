/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_CLS2.EXE, Hilfsprogramm des Win16-Vergleichstests R_USER
 * (docs/WIN16-TEST.md): ein zweites Modul fragt die Klassen ab, die
 * R_USER angemeldet hat - lokal ("R_Lokal") und mit CS_GLOBALCLASS
 * ("R_Global") - und meldet das Ergebnis als Bits per SendMessage an das
 * Empfangsfenster "R_Empf" von R_USER. Anlass: das Setup von Eudora
 * Light (InstallShield 3) bekam unter AT-DOS die lokale Klasse eines
 * anderen Moduls.
 */
#include "w16log.h"

LRESULT CALLBACK __export Cls2Proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    return DefWindowProc(h, m, w, l);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static WNDCLASS wc;
    HWND e = FindWindow(NULL, "R_Empf"), h;
    WORD r = 0;
    if (GetClassInfo(hi, "R_Lokal", &wc)) r |= 1;
    if (GetClassInfo(0, "R_Lokal", &wc)) r |= 2;
    h = CreateWindow("R_Lokal", "x", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, NULL);
    if (h) { r |= 4; DestroyWindow(h); }
    if (GetClassInfo(hi, "R_Global", &wc)) r |= 8;
    h = CreateWindow("R_Global", "x", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, NULL);
    if (h) { r |= 16; DestroyWindow(h); }
    /* eigene lokale Klasse gleichen Namens */
    wc.style = 0;
    wc.lpfnWndProc = (WNDPROC)MakeProcInstance((FARPROC)Cls2Proc, hi);
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = 0;
    wc.hCursor = 0;
    wc.hbrBackground = 0;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "R_Lokal";
    if (RegisterClass(&wc)) r |= 32;
    h = CreateWindow("R_Lokal", "x", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, NULL);
    if (h) {
        if ((FARPROC)GetWindowLong(h, GWL_WNDPROC) == (FARPROC)wc.lpfnWndProc)
            r |= 64;
        DestroyWindow(h);
    }
    if (e)
        SendMessage(e, WM_USER + 7, r, 0);
    return 0;
}
