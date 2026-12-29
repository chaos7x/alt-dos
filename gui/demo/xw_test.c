/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - XW_TEST.EXE, Pruefprogramm fuer Win16 in eigenem Prozess
 * (SET WIN16PROC=1, docs/GUI-WIN16.md "Zwei Prozesse"), laeuft auch unter
 * Windows 3.1. Aufruf mit
 *   T  Zeit je Aufruf messen (Mikrosekunden), C:\XW_TEST.LOG
 *   L  zehn Sekunden rechnen, ohne abzugeben, danach Zahl der WM_TIMER
 *   H  fuer immer rechnen (Task-Manager muss es beenden koennen)
 *   K  wie H, vorher ein Haken fuer alle Programme (WH_GETMESSAGE): er
 *      laeuft, waehrend das Programm selbst rechnet; Zaehler im Titel
 *   S  in fremde Segmente schreiben: wie viele gehen?
 *   F  Schutzverletzung (Schreiben ueber einen falschen Selektor)
 */
#include <windows.h>

static char b[120];
static HFILE f;
static HWND w;
static volatile long z;
static unsigned tm;

static void aus(void)
{
    lstrcat(b, "\r\n");
    _lwrite(f, b, lstrlen(b));
}

LRESULT CALLBACK __export WProc(HWND h, UINT m, WPARAM a, LPARAM l)
{
    if (m == WM_USER)
        return a + 1;
    if (m == WM_TIMER)
        tm++;
    return DefWindowProc(h, m, a, l);
}

static HHOOK hk;
static unsigned hn;
LRESULT CALLBACK __export HProc(int c, WPARAM a, LPARAM l)
{
    if (c >= 0 && !(++hn & 7)) {
        char t[40];
        wsprintf(t, "Haken %u", hn);
        SetWindowText(GetDesktopWindow(), t);
        z = 0;
        { HDC d = GetDC(0); TextOut(d, 400, 10, t, lstrlen(t)); ReleaseDC(0, d); }
    }
    return CallNextHookEx(hk, c, a, l);
}

#define RUNDEN 5000u
#define MESS(name, was) { DWORD t; unsigned i; \
    t = GetTickCount(); while (GetTickCount() == t) ; \
    t = GetTickCount(); for (i = 0; i < RUNDEN; i++) { was; } \
    t = GetTickCount() - t; \
    wsprintf(b, "%-14s %6lu ms fuer %u, je %lu us", (LPSTR)name, t, RUNDEN, (DWORD)MulDiv((int)t, 1000, RUNDEN)); aus(); }

static unsigned verw(unsigned s);
#pragma aux verw = "xor dx,dx" "verw ax" "jnz x" "inc dx" "x:" __parm [__ax] __value [__dx];
static unsigned lsl(unsigned s);
#pragma aux lsl = "xor dx,dx" "lsl dx,ax" "jz x" "xor dx,dx" "x:" __parm [__ax] __value [__dx];
/* Wort unveraendert zurueckschreiben */
static void tupf(unsigned s);
#pragma aux tupf = "push ds" "mov ds,ax" "xor bx,bx" "mov dx,[bx]" "mov [bx],dx" "pop ds" \
    __parm [__ax] __modify [__bx __dx];

int PASCAL WinMain(HINSTANCE h, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS c;
    HDC dc;
    unsigned i, n;
    DWORD t;
    (void)hp;
    while (*cmd == ' ' || *cmd == '/')
        cmd++;
    c.style = 0; c.lpfnWndProc = WProc; c.cbClsExtra = c.cbWndExtra = 0;
    c.hInstance = h; c.hIcon = 0; c.hCursor = LoadCursor(0, IDC_ARROW);
    c.hbrBackground = GetStockObject(WHITE_BRUSH); c.lpszMenuName = 0;
    c.lpszClassName = "XW_TEST";
    RegisterClass(&c);
    w = CreateWindow("XW_TEST", "XW_TEST", WS_OVERLAPPEDWINDOW, 20, 20, 300, 200, 0, 0, h, 0);
    ShowWindow(w, show);
    UpdateWindow(w);
    if (*cmd == 'K')
        hk = SetWindowsHookEx(WH_GETMESSAGE, (HOOKPROC)MakeProcInstance((FARPROC)HProc, h), h, 0);
    if (*cmd == 'H' || *cmd == 'K')
        for (;;)
            z++;
    f = _lcreat("C:\\XW_TEST.LOG", 0);
    if (*cmd == 'T') {
        dc = GetDC(w);
        MESS("GetTickCount", GetTickCount());
        MESS("lstrlen", lstrlen("Oberflaeche"));
        MESS("GetWindowWord", GetWindowWord(w, GWW_HINSTANCE));
        MESS("SendMessage", SendMessage(w, WM_USER, i, 0L));
        MESS("PeekMessage", { MSG m; PeekMessage(&m, 0, 0, 0, PM_NOREMOVE); });
        MESS("SetPixel", SetPixel(dc, i % 200, i / 200, 0L));
        MESS("TextOut", TextOut(dc, 5, 40, "Hallo", 5));
        ReleaseDC(w, dc);
    }
    if (*cmd == 'L') {
        SetTimer(w, 1, 100, 0);
        t = GetTickCount();
        for (n = 0; n < 60000u && GetTickCount() - t < 10000; n++)
            for (i = 0; i < 60000u; i++)
                z++;
        wsprintf(b, "gerechnet: %lu ms, %u Runden", GetTickCount() - t, n);
        aus();
    }
    if (*cmd == 'S') {
        for (i = 0x17, n = 0; i < 0x1000; i += 8)
            if (verw(i))
                n++;
        wsprintf(b, "beschreibbar laut VERW: %u", n);
        aus();
        _lclose(f);
        f = _lopen("C:\\XW_TEST.LOG", WRITE);
        _llseek(f, 0, 2);
        n = cmd[1] >= '0' ? cmd[1] - '0' : 2;           /* S2: Selektor 17h + ... */
        wsprintf(b, "schreibe in %04X, Grenze %04X", n * 8 + 7, lsl(n * 8 + 7));
        aus();
        _lclose(f);
        f = _lopen("C:\\XW_TEST.LOG", WRITE);
        _llseek(f, 0, 2);
        tupf(n * 8 + 7);
        lstrcpy(b, "ging");
        aus();
    }
    if (*cmd == 'F')
        *(LPSTR)MAKELP(0xFFF7u, 16) = 0;
    lstrcpy(b, "FERTIG");
    aus();
    _lclose(f);
    DestroyWindow(w);
    return 0;
}
