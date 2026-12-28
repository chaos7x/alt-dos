/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_WAIT.EXE, Win16-Vergleichstest: Was weckt ein Programm, das in
 * WaitMessage steht? Startet sich selbst mit /K; das Kind zaehlt in seinem
 * Fenster, wie oft WaitMessage zurueckkommt. Anlass: Der Debugger von
 * Borland C++ 4.52 schaltet mit TaskSwitch zu seiner Oberflaeche um, die in
 * WaitMessage steht. Danach: Wer liegt oben, wenn ein Programm seinem
 * Fenster den Fokus gibt, waehrend ein anderes aktiv ist (Container nach
 * "Objekt einfuegen", der Server hat sich gerade gezeigt)?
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
    if (m == WM_USER + 1) {                     /* nach vorn wie ein Server */
        ShowWindow(h, SW_SHOWNORMAL);
        BringWindowToTop(h);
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

static HWND a, e1, e2;
static void stand(LPCSTR n)
{
    static char was[50];
    HWND h;
    warten(300);
    for (h = GetWindow(a, GW_HWNDFIRST); h && h != a && h != k; h = GetWindow(h, GW_HWNDNEXT))
        ;
    lstrcpy(was, n);
    lstrcat(was, ".oben");
    lg_str(was, h == k ? "K" : "A");
    lstrcpy(was + lstrlen(n), ".aktiv");
    h = GetActiveWindow();
    lg_num(was, h == 0 ? 0 : h == a ? 1 : h == k ? 2 : 3);
    h = GetFocus();
    lstrcpy(was + lstrlen(n), ".fokus");
    lg_num(was, h == 0 ? 0 : h == a ? 1 : h == e1 ? 2 : h == e2 ? 3 : h == k ? 4 : 5);
}
static void fremd(HINSTANCE hi)
{
    static const char * const n[] = { "Fokus.anderes", "Fokus.dasselbe", "Fokus.selbst", "Active", "Oben", "Show" };
    static WNDCLASS wc;
    WORD i;
    wc.lpfnWndProc = KProc;
    wc.hInstance = hi;
    wc.cbWndExtra = 8;
    wc.lpszClassName = "R_WAITA";
    RegisterClass(&wc);
    a = CreateWindow("R_WAITA", "A", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 200, 0, 0, hi, 0);
    e1 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE, 0, 0, 50, 20, a, (HMENU)1, hi, 0);
    e2 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE, 0, 30, 50, 20, a, (HMENU)2, hi, 0);
    lg_group("USER.Fremd");
    for (i = 0; i < 6; i++) {
        static char b[40];
        SetActiveWindow(a);
        SetFocus(e1);
        warten(200);
        SendMessage(k, WM_USER + 1, 0, 0);
        lstrcpy(b, n[i]);
        lstrcat(b, ".vor");
        stand(b);
        switch (i) {
        case 0: SetFocus(e2); break;
        case 1: SetFocus(e1); break;
        case 2: SetFocus(a); break;
        case 3: SetActiveWindow(a); break;
        case 4: BringWindowToTop(a); break;
        case 5: ShowWindow(a, SW_SHOW); break;
        }
        stand(n[i]);
    }
    lg_group("USER.Timer");                     /* geht mit seinem Fenster */
    lg_yes("SetTimer", SetTimer(a, 7, 60000U, NULL) != 0);
    DestroyWindow(a);
    lg_yes("KillTimer.zerstoert", KillTimer(a, 7));
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char p[140];
    HTASK t;
    WORD i;
    DWORD ip;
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
            ip = TaskGetCSIP(t);
            SetWindowWord(k, W_ALT, LOWORD(ip));
            SetWindowWord(k, W_ALT + 2, HIWORD(ip));
            lg_yes(i ? "TaskSwitch2.Ergebnis" : "TaskSwitch.Ergebnis",
                   TaskSwitch(t, (DWORD)(FARPROC)ruf));
            erg(i ? "TaskSwitch2" : "TaskSwitch");
            lg_num(i ? "TaskSwitch2.Rueckruf" : "TaskSwitch.Rueckruf",
                   GetWindowWord(k, W_HIER));
        }
        fremd(hi);
        PostMessage(k, WM_CLOSE, 0, 0);
        warten(300);
    }
    lg_close();
    return 0;
}
