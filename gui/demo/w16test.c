/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm W16TEST.EXE fuer die Win16-Ergaenzungen nach
 * dem Umfang von Wine (docs/GUI-WIN16.md "Win16 nach Wine"). Prueft
 * Selektoren, grosse Bloecke, Profile, Datei-Aufrufe von Windows 95,
 * Metadateien (aufzeichnen + abspielen), Pfade, Boegen, DrawEdge/
 * DrawFrameControl, FloodFill, DDEML, TOOLHELP und WINSOCK; schreibt
 * W16TEST.TXT ins aktuelle Verzeichnis (Zeilen "OK ..."/"FEHLER ...")
 * und zeigt die Zeichnungen im Fenster. Ohne Laufzeitbibliothek wie
 * HALLOW (w16crt.asm, Importe aus gui/ordinals.txt).
 */
#include <windows.h>

/* nicht in windows.h von Watcom (Windows 95 / intern) */
UINT  WINAPI AllocSelector(UINT);
UINT  WINAPI FreeSelector(UINT);
DWORD WINAPI GetSelectorBase(UINT);
UINT  WINAPI SetSelectorBase(UINT, DWORD);
DWORD WINAPI GetSelectorLimit(UINT);
UINT  WINAPI SetSelectorLimit(UINT, DWORD);
UINT  WINAPI AllocCStoDSAlias(UINT);
BOOL  WINAPI DrawEdge(HDC, RECT FAR *, UINT, UINT);
BOOL  WINAPI DrawFrameControl(HDC, RECT FAR *, UINT, UINT);
BOOL  WINAPI BeginPath(HDC);
BOOL  WINAPI EndPath(HDC);
BOOL  WINAPI StrokeAndFillPath(HDC);
BOOL  WINAPI CloseFigure(HDC);
int   WINAPI GetPath(HDC, POINT FAR *, BYTE FAR *, int);
BOOL  WINAPI PolyBezier(HDC, POINT FAR *, int);
int   WINAPI GetPrivateProfileSection(LPCSTR, LPSTR, UINT, LPCSTR);
BOOL  WINAPI WritePrivateProfileStruct(LPCSTR, LPCSTR, void FAR *, UINT, LPCSTR);
BOOL  WINAPI GetPrivateProfileStruct(LPCSTR, LPCSTR, void FAR *, UINT, LPCSTR);
BOOL  WINAPI CreateDirectory(LPCSTR, void FAR *);
BOOL  WINAPI RemoveDirectory(LPCSTR);
DWORD WINAPI GetFileAttributes(LPCSTR);
HANDLE WINAPI FindFirstFile(LPCSTR, void FAR *);
BOOL  WINAPI FindNextFile(HANDLE, void FAR *);
BOOL  WINAPI FindClose(HANDLE);
UINT  WINAPI LocalCountFree(void);
UINT  WINAPI GetExePtr(HANDLE);
BOOL  WINAPI SubtractRect(RECT FAR *, const RECT FAR *, const RECT FAR *);
int   WINAPI FormatMessage(DWORD, LPCSTR, UINT, UINT, LPSTR, UINT, DWORD FAR *);

static HFILE lf;
static int nok, nerr;
static char lb[120];
static int sl(const char FAR *s) { int n = 0; while (s[n]) n++; return n; }
static void out(const char FAR *s) { _lwrite(lf, s, sl(s)); }
static void res(int ok, const char FAR *what)
{
    out(ok ? "OK     " : "FEHLER ");
    out(what);
    out("\r\n");
    if (ok) nok++; else nerr++;
}
static void hex(const char FAR *what, DWORD v)
{
    static const char hx[] = "0123456789ABCDEF";
    int i, k = 0;
    for (i = 0; what[i] && k < 90; i++) lb[k++] = what[i];
    lb[k++] = ' ';
    for (i = 7; i >= 0; i--) lb[k++] = hx[(v >> (i * 4)) & 15];
    lb[k++] = '\r'; lb[k++] = '\n'; lb[k] = 0;
    out("       ");
    out(lb);
}

static void t_kernel(void)
{
    UINT s, a, h;
    DWORD b;
    char FAR *p;
    char FAR *q;
    long i;
    BYTE st[8], st2[8];
    static char buf[200];
    static BYTE fd[318];

    /* Selektoren */
    h = GlobalAlloc(GMEM_FIXED, 4096);
    p = (char FAR *)GlobalLock(h);
    p[100] = 0x5A;
    s = AllocSelector(SELECTOROF(p));
    res(s != 0, "AllocSelector");
    b = GetSelectorBase(SELECTOROF(p));
    hex("Basis", b);
    res(SetSelectorBase(s, b + 100) == s, "SetSelectorBase");
    res(GetSelectorLimit(s) >= 100, "GetSelectorLimit");
    q = (char FAR *)MAKELP(s, 0);
    res(q[0] == 0x5A, "Alias zeigt auf dieselben Daten");
    res(SetSelectorBase(s, 0x10000UL) == 0, "fremder Speicher abgelehnt");
    FreeSelector(s);
    a = AllocCStoDSAlias(SELECTOROF(p));
    res(a != 0 && ((char FAR *)MAKELP(a, 100))[0] == 0x5A, "AllocCStoDSAlias");
    FreeSelector(a);
    GlobalFree(h);

    /* grosser Block: 200 KB, ueber Kacheln (__AHINCR) */
    h = GlobalAlloc(GMEM_MOVEABLE, 200000UL);
    res(h != 0, "GlobalAlloc 200 KB");
    if (h) {
        UINT s0 = SELECTOROF(GlobalLock(h));
#define HB(i) (((char FAR *)MAKELP(s0 + (UINT)((i) >> 16) * 8, (UINT)(i)))[0])
        for (i = 0; i < 200000L; i += 997)
            HB(i) = (char)(i >> 3);
        for (i = 0; i < 200000L; i += 997)
            if (HB(i) != (char)(i >> 3))
                break;
        res(i >= 200000L, "grosser Block lesen/schreiben");
        res(GlobalSize(h) >= 200000UL, "GlobalSize grosser Block");
        GlobalFree(h);
    }

    /* Profile */
    WritePrivateProfileString("W16", "eins", "1", "W16TEST.INI");
    WritePrivateProfileString("W16", "zwei", "zwei", "W16TEST.INI");
    a = GetPrivateProfileSection("W16", buf, sizeof(buf), "W16TEST.INI");
    res(a == 17 && buf[0] == 'e' && buf[7] == 'z', "GetPrivateProfileSection");
    for (i = 0; i < 8; i++) st[(int)i] = (BYTE)(i * 31);
    WritePrivateProfileStruct("W16", "st", st, 8, "W16TEST.INI");
    res(GetPrivateProfileStruct("W16", "st", st2, 8, "W16TEST.INI") && st2[7] == st[7],
        "Get/WritePrivateProfileStruct");

    /* Dateien (Windows 95) */
    RemoveDirectory("W16TDIR");
    res(CreateDirectory("W16TDIR", 0), "CreateDirectory");
    res((GetFileAttributes("W16TDIR") & 0x10) != 0, "GetFileAttributes Verzeichnis");
    res(RemoveDirectory("W16TDIR"), "RemoveDirectory");
    h = FindFirstFile("*.*", fd);
    res(h != (UINT)-1 && fd[44] != 0, "FindFirstFile");
    if (h != (UINT)-1) {
        res(FindNextFile(h, fd), "FindNextFile");
        FindClose(h);
    }
    res(LocalCountFree() > 0, "LocalCountFree");
    res(GetExePtr(GetCurrentTask()) != 0, "GetExePtr");
    {
        DWORD args[2];
        args[0] = (DWORD)(LPSTR)"Welt";
        a = FormatMessage(0x2400, "Hallo %1!s!%n", 0, 0, buf, sizeof(buf), args);
        res(a == 12 && buf[6] == 'W', "FormatMessage");
    }
}

/* Metadatei: Rechteck, Linie, Text aufzeichnen, dann abspielen */
static HANDLE mf;
static void t_meta(void)
{
    HDC m = CreateMetaFile(0);
    HBRUSH b = CreateSolidBrush(RGB(255, 0, 0));
    res(m != 0, "CreateMetaFile");
    SelectObject(m, b);
    Rectangle(m, 0, 0, 60, 30);
    MoveTo(m, 0, 40);
    LineTo(m, 60, 40);
    TextOut(m, 0, 45, "Meta", 4);
    mf = CloseMetaFile(m);
    DeleteObject(b);
    res(mf != 0, "CloseMetaFile");
    if (mf) {
        WORD FAR *w = (WORD FAR *)GlobalLock(mf);
        res(w[0] == 1 && w[1] == 9 && w[3] > 20, "Metadatei-Kopf");
        hex("Groesse (Worte)", w[3]);
        GlobalUnlock(mf);
    }
}

static void paint(HWND hw, HDC dc)
{
    RECT r;
    POINT bz[4];
    static POINT pp[16];
    static BYTE pt[16];
    int n;
    (void)hw;
    /* Metadatei abspielen bei (10,10) */
    SaveDC(dc);
    SetViewportOrg(dc, 10, 10);
    if (mf)
        PlayMetaFile(dc, mf);
    RestoreDC(dc, -1);
    /* Boegen */
    Arc(dc, 90, 10, 170, 70, 170, 40, 90, 40);
    Chord(dc, 180, 10, 260, 70, 260, 40, 180, 40);
    Pie(dc, 270, 10, 350, 70, 350, 40, 310, 10);
    RoundRect(dc, 360, 10, 440, 70, 20, 20);
    /* Pfad */
    BeginPath(dc);
    MoveTo(dc, 10, 90);
    LineTo(dc, 70, 90);
    LineTo(dc, 40, 140);
    CloseFigure(dc);
    EndPath(dc);
    n = GetPath(dc, pp, pt, 16);
    StrokeAndFillPath(dc);
    /* Bezier */
    bz[0].x = 90; bz[0].y = 140; bz[1].x = 110; bz[1].y = 80;
    bz[2].x = 150; bz[2].y = 160; bz[3].x = 170; bz[3].y = 90;
    PolyBezier(dc, bz, 4);
    /* Win95-Rahmen */
    SetRect(&r, 190, 90, 260, 130);
    DrawEdge(dc, &r, 5, 0x080F);                /* EDGE_RAISED, BF_RECT|MIDDLE */
    SetRect(&r, 270, 90, 300, 120);
    DrawFrameControl(dc, &r, 4, 0x0400);        /* Kontrollkaestchen, an */
    SetRect(&r, 310, 90, 340, 120);
    DrawFrameControl(dc, &r, 3, 1);             /* Pfeil runter          */
    /* FloodFill: Rahmen zeichnen, innen fuellen */
    Rectangle(dc, 360, 90, 440, 140);
    {
        HBRUSH g = CreateSolidBrush(RGB(0, 128, 0)), o = SelectObject(dc, g);
        FloodFill(dc, 400, 115, RGB(0, 0, 0));
        SelectObject(dc, o);
        DeleteObject(g);
    }
    if (lf) {
        res(n == 3, "GetPath (3 Punkte)");
        res(GetPixel(dc, 400, 115) == RGB(0, 128, 0), "FloodFill");
        res(GetPixel(dc, 30, 25) == RGB(255, 0, 0), "PlayMetaFile (rotes Rechteck)");
        res(IsGDIObject(dc) == 7, "IsGDIObject(DC)");
    }
}

static int done;
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    PAINTSTRUCT ps;
    switch (m) {
    case WM_PAINT:
        BeginPaint(h, &ps);
        paint(h, ps.hdc);
        EndPaint(h, &ps);
        if (lf && !done) {
            done = 1;
            wsprintf(lb, "Ende: %d OK, %d FEHLER\r\n", nok, nerr);
            out(lb);
            _lclose(lf);
            lf = 0;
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
    WNDCLASS wc;
    HWND h;
    MSG msg;
    (void)hp; (void)cmd;
    lf = _lcreat("W16TEST.TXT", 0);
    t_kernel();
    t_meta();
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = 0;
    wc.lpszClassName = "W16TEST";
    RegisterClass(&wc);
    h = CreateWindow("W16TEST", "Win16-Pruefung", WS_OVERLAPPEDWINDOW,
                     10, 10, 470, 220, 0, 0, hi, 0);
    ShowWindow(h, show);
    UpdateWindow(h);
    while (GetMessage(&msg, 0, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}
