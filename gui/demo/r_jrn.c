/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_JRN.EXE: WH_JOURNALRECORD und WH_JOURNALPLAYBACK
 * (docs/WIN16-TEST.md). Nicht in RUNALL: er braucht echte Eingaben, in
 * QEMU kommen sie vom Monitor (sendkey, mouse_move, mouse_button).
 *
 * Ein Fenster mit Textfeld zeichnet 12 s lang auf (oder bis F10), schreibt
 * jedes Ereignis ins Protokoll, leert dann das Feld und spielt alles
 * wieder ab. Am Ende stehen beide Texte in R_JRN.LOG und muessen gleich
 * sein. Laeuft auch unter Windows 3.1.
 */
#include <windows.h>
#include "w16log.h"

#define NEV 400
#define T_END 1
#define T_CHK 2
static EVENTMSG __far ev[NEV];
static WORD nev, pos, skips, phase;
static HWND edit;
static HHOOK hk;
static HINSTANCE inst;
static FARPROC thunk;
static char s[80], t1[128], t2[128];
static WORD moves, keys, clicks, ctx_ok = 1;
static HTASK me;

LRESULT CALLBACK __export rec(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        EVENTMSG FAR *e = (EVENTMSG FAR *)lp;
        if (GetCurrentTask() != me)
            ctx_ok = 0;
        if (nev < NEV)
            ev[nev++] = *e;
        if (e->message == WM_KEYDOWN && (e->paramL & 0xFF) == VK_F10)
            PostMessage(GetParent(edit), WM_TIMER, T_END, 0L);
        return 0;
    }
    return CallNextHookEx(hk, code, wp, lp);
}
LRESULT CALLBACK __export play(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_SKIP) {
        skips++;
        if (++pos >= nev) {
            UnhookWindowsHookEx(hk);
            hk = 0;
            SetTimer(GetParent(edit), T_CHK, 500, NULL);
        }
        return 0;
    }
    if (code == HC_GETNEXT && pos < nev) {
        *(EVENTMSG FAR *)lp = ev[pos];
        return 0;
    }
    return CallNextHookEx(hk, code, wp, lp);
}
static void start_play(HWND h)
{
    WORD i;
    KillTimer(h, T_END);
    UnhookWindowsHookEx(hk);
    FreeProcInstance(thunk);
    GetWindowText(edit, t1, sizeof(t1));
    for (i = 0; i < nev; i++) {
        if (ev[i].message == WM_MOUSEMOVE)
            moves++;
        else if (ev[i].message < WM_MOUSEFIRST)
            keys++;
        else
            clicks++;
        if (ev[i].message != WM_MOUSEMOVE) {
            wsprintf(s, "ev%03u", i);
            wsprintf(lg_buf, "%04X %04X %04X", ev[i].message, ev[i].paramL, ev[i].paramH);
            lg_raw(s, lg_buf);
        }
    }
    lg_num("tasten", keys);
    lg_num("klicks", clicks);
    lg_yes("bewegung", moves != 0);
    lg_yes("eigene_task", ctx_ok);
    for (i = 1; i < nev && ev[i].time >= ev[i - 1].time; i++)
        ;
    lg_yes("zeit.steigend", i >= nev);
    SetWindowText(edit, "");
    SetFocus(edit);
    phase = 1;
    pos = 0;
    thunk = MakeProcInstance((FARPROC)play, inst);
    if (!nev) {
        SetTimer(h, T_CHK, 500, NULL);
        return;
    }
    hk = SetWindowsHookEx(WH_JOURNALPLAYBACK, (HOOKPROC)thunk, inst, NULL);
    lg_yes("play.haken", hk != 0);
}
LRESULT CALLBACK __export wp_main(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        edit = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 10, 10, 300, 28,
                            h, (HMENU)1, inst, NULL);
        return 0;
    case WM_SETFOCUS:
        SetFocus(edit);
        return 0;
    case WM_TIMER:
        if (w == T_END && !phase)
            start_play(h);
        if (w == T_CHK) {
            KillTimer(h, T_CHK);
            GetWindowText(edit, t2, sizeof(t2));
            lg_str("text.auf", t1);
            lg_str("text.ab", t2);
            lg_yes("gleich", !lstrcmp(t1, t2));
            lg_num("skips", (long)skips - (long)nev);
            DestroyWindow(h);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS c;
    MSG m;
    HWND h;
    (void)hp; (void)cmd; (void)show;
    inst = hi;
    me = GetCurrentTask();
    lg_open(hi, "R_JRN");
    c.style = 0;
    c.lpfnWndProc = wp_main;
    c.cbClsExtra = c.cbWndExtra = 0;
    c.hInstance = hi;
    c.hIcon = 0;
    c.hCursor = LoadCursor(NULL, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszMenuName = NULL;
    c.lpszClassName = "RJrn";
    RegisterClass(&c);
    h = CreateWindow("RJrn", "R_JRN", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 340, 120, 0, 0, hi, NULL);
    thunk = MakeProcInstance((FARPROC)rec, hi);
    hk = SetWindowsHookEx(WH_JOURNALRECORD, (HOOKPROC)thunk, hi, NULL);
    lg_yes("rec.haken", hk != 0);
    SetTimer(h, T_END, 12000, NULL);
    while (GetMessage(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    lg_note("ende");
    lg_close();
    return 0;
}
