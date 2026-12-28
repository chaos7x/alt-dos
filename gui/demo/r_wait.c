/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_WAIT.EXE, Win16-Vergleichstest: Was weckt ein Programm, das in
 * WaitMessage steht? Startet sich selbst mit /K; das Kind zaehlt in seinem
 * Fenster, wie oft WaitMessage zurueckkommt. Anlass: Der Debugger von
 * Borland C++ 4.52 schaltet mit TaskSwitch zu seiner Oberflaeche um, die in
 * WaitMessage steht.
 */
#include "w16log.h"
#include <toolhelp.h>
void FAR PASCAL PostEvent(HTASK t);

#define W_ZAHL 0                        /* Rueckkehr aus WaitMessage     */
#define W_ALT  2                        /* alte Stelle (TaskGetCSIP)     */
#define W_HIER 6                        /* Rueckruf lief                 */
static const char __based(__segname("_CODE")) kls[] = "R_WAITK";
static const char __based(__segname("_CODE")) hut[] = "K";
static HWND k;

LRESULT CALLBACK __export KProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_CLOSE) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

/* laeuft in der wartenden Task, DS unbekannt: nur Adressen aus dem Code */
static DWORD __near hilf(void)
{
    HWND h = FindWindow((LPCSTR)kls, (LPCSTR)hut);
    SetWindowWord(h, W_HIER, GetWindowWord(h, W_HIER) + 1);
    return MAKELONG(GetWindowWord(h, W_ALT), GetWindowWord(h, W_ALT + 2));
}
static void __declspec(naked) __far ruf(void)
{
    __asm {
        push    ax
        push    ax
        push    bp
        mov     bp, sp
        pusha
        push    ds
        push    es
        call    hilf
        mov     [bp+2], ax
        mov     [bp+4], dx
        pop     es
        pop     ds
        popa
        pop     bp
        retf
    }
}

static void kind(HINSTANCE hi)
{
    static WNDCLASS wc;
    HWND h;
    MSG m;
    wc.lpfnWndProc = KProc;
    wc.hInstance = hi;
    wc.cbWndExtra = 8;
    wc.lpszClassName = "R_WAITK";
    RegisterClass(&wc);
    h = CreateWindow("R_WAITK", "K", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, 0);
    for (;;) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT)
                return;
            DispatchMessage(&m);
        }
        WaitMessage();
        SetWindowWord(h, W_ZAHL, GetWindowWord(h, W_ZAHL) + 1);
    }
}

static WORD vor;
static void warten(WORD ms)
{
    MSG m;
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < ms)
        if (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessage(&m);
}
static void erg(LPCSTR was)
{
    WORD z;
    warten(400);
    z = GetWindowWord(k, W_ZAHL);
    lg_num(was, z - vor);
    vor = z;
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char p[140];
    HTASK t;
    WORD i;
    DWORD a;
    if (cmd[0] == '/' && cmd[1] == 'K') {
        kind(hi);
        return 0;
    }
    lg_open(hi, "R_WAIT");
    lg_group("USER.WaitMessage");
    lg_dir(p, "R_WAIT.EXE /K");
    lg_yes("Start", (WORD)WinExec(p, SW_SHOWNOACTIVATE) >= 32);
    warten(1000);
    k = FindWindow("R_WAITK", "K");
    lg_yes("Fenster", k != 0);
    if (k) {
        t = GetWindowTask(k);
        vor = GetWindowWord(k, W_ZAHL);
        erg("Ruhe");
        DirectedYield(t);
        erg("DirectedYield");
        PostEvent(t);
        erg("PostEvent");
        PostAppMessage(t, WM_USER, 0, 0);
        erg("PostAppMessage");
        PostMessage(k, WM_USER, 0, 0);
        erg("PostMessage");
        SendMessage(k, WM_USER, 0, 0);
        erg("SendMessage");
        for (i = 0; i < 2; i++) {
            a = TaskGetCSIP(t);
            SetWindowWord(k, W_ALT, LOWORD(a));
            SetWindowWord(k, W_ALT + 2, HIWORD(a));
            lg_yes(i ? "TaskSwitch2.Ergebnis" : "TaskSwitch.Ergebnis",
                   TaskSwitch(t, (DWORD)(FARPROC)ruf));
            erg(i ? "TaskSwitch2" : "TaskSwitch");
            lg_num(i ? "TaskSwitch2.Rueckruf" : "TaskSwitch.Rueckruf",
                   GetWindowWord(k, W_HIER));
        }
        PostMessage(k, WM_CLOSE, 0, 0);
        warten(300);
    }
    lg_close();
    return 0;
}
