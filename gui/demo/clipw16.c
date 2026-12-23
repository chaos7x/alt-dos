/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CLIPW16.EXE - Win16-Gegenstelle zu CLIPTEST.EXE (apps/task_cliptest.c):
 * liest, was CLIPTEST abgelegt hat, legt selbst Text, einen Block ueber
 * 64 KB und ein Format auf Abruf ab und wartet, bis die Ablage geleert
 * wird. Protokoll CLIPW16.LOG. Ohne Laufzeitbibliothek wie HALLOW.
 */
#include <windows.h>

#define BIG1 100000UL
#define BIG2 70001UL

static HFILE lf;
static char buf[128];
static HINSTANCE hin;
static UINT f_big, f_late, f_back;
static int gone;

static void res(LPCSTR what, int ok, long v)
{
    wsprintf(buf, "%s %s (%ld)\r\n", (LPSTR)(ok ? "OK" : "FEHLER"), what, v);
    _lwrite(lf, buf, lstrlen(buf));
}
static BYTE pat(DWORD o) { return (BYTE)(LOWORD(o) ^ LOWORD(o) >> 7 ^ HIWORD(o) * 37); }
static BYTE __far *at(HGLOBAL h, DWORD o)       /* Kacheln im Abstand 8   */
{
    return (BYTE __far *)MAKELP(SELECTOROF(GlobalLock(h)) + HIWORD(o) * 8, LOWORD(o));
}
static HGLOBAL mktext(LPCSTR s)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, lstrlen(s) + 1);
    lstrcpy(GlobalLock(h), s);
    GlobalUnlock(h);
    return h;
}

long FAR PASCAL _export wproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_RENDERFORMAT && wp == f_late) {
        SetClipboardData(f_late, mktext("Win16"));
        return 0;
    }
    if (m == WM_DESTROYCLIPBOARD)
        gone = 1;
    return DefWindowProc(h, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cl, int show)
{
    WNDCLASS wc;
    HWND w;
    HGLOBAL h;
    MSG m;
    DWORD o, t;
    (void)hp; (void)cl;
    hin = hi;
    lf = _lcreat("CLIPW16.LOG", 0);
    wc.style = 0;
    wc.lpfnWndProc = wproc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = 0;
    wc.hCursor = 0;
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = 0;
    wc.lpszClassName = "ClipW16";
    RegisterClass(&wc);
    w = CreateWindow("ClipW16", "CLIPW16", WS_OVERLAPPEDWINDOW, 340, 20, 200, 100, 0, 0, hi, 0);
    ShowWindow(w, show);
    res("fremde Klasse nicht abzumelden", !UnregisterClass("ClipTest", hi), 0);
    f_big = RegisterClipboardFormat("AT-DOS Pruefblock");
    f_late = RegisterClipboardFormat("AT-DOS spaet");
    f_back = RegisterClipboardFormat("AT-DOS zurueck");

    res("Oeffnen", OpenClipboard(w), 0);
    h = GetClipboardData(CF_TEXT);
    res("Text von CLIPTEST", h && !lstrcmp(GlobalLock(h), "von CLIPTEST"), h);
    h = GetClipboardData(f_big);
    res("Groesse", h && GlobalSize(h) >= BIG1, h ? GlobalSize(h) : 0);
    for (o = 0; h && o < BIG1 && *at(h, o) == pat(o); o++)
        ;
    res("100.000 Byte von CLIPTEST", o == BIG1, o);
    h = GetClipboardData(f_late);
    res("Format auf Abruf", h && !lstrcmp(GlobalLock(h), "spaet"), h);

    EmptyClipboard();
    SetClipboardData(CF_TEXT, mktext("von CLIPW16"));
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, BIG2);
    for (o = 0; o < BIG2; o++)
        *at(h, o) = pat(o);
    SetClipboardData(f_back, h);
    SetClipboardData(f_late, 0);
    CloseClipboard();

    t = GetTickCount();
    while (!gone && GetTickCount() - t < 20000UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessage(&m);
        Yield();
    }
    res("WM_DESTROYCLIPBOARD", gone, 0);
    _lclose(lf);
    DestroyWindow(w);
    return 0;
}
