/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_PKG.EXE: kleiner OLE-2-Container fuer Pakete des
 * Objekt-Managers (gui/packager/). Von Hand, nicht in RUNALL: ein Paket
 * im Fenster, Bedienung mit Tasten bzw. Doppelklick.
 *
 *   D Paket aus der Datei der Befehlszeile    V aus der Zwischenablage
 *   A oder Doppelklick aktivieren             B bearbeiten
 *   R speichern, freigeben und neu laden      S Protokollzeile schreiben
 *
 * Protokoll R_PKG.LOG: Ergebnisse, Bildgroesse, Strom "\1Ole10Native".
 */
#include <windows.h>
#include "w16log.h"

#pragma disable_message(309)

typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
#define REL(o)  do { if (o) M(o, 2)((void FAR *)(o)); (o) = 0; } while (0)
typedef void FAR *PU;
#define METH FAR __cdecl __loadds

typedef DWORD (FAR PASCAL *T_INIT)(PU);
typedef void  (FAR PASCAL *T_UNINIT)(void);
typedef DWORD (FAR PASCAL *T_CREATE)(LPCSTR, DWORD, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_OPEN)(LPCSTR, PU, DWORD, void FAR *, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_FILE)(const void FAR *, LPCSTR, const void FAR *, DWORD, void FAR *, PU, PU,
                                   PU FAR *);
typedef DWORD (FAR PASCAL *T_CFD)(PU, const void FAR *, DWORD, void FAR *, PU, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_GETCB)(PU FAR *);
typedef DWORD (FAR PASCAL *T_OLOAD)(PU, const void FAR *, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_OSAVE)(PU, PU, BOOL);
typedef DWORD (FAR PASCAL *T_ODRAW)(PU, DWORD, HDC, const RECT FAR *);

static T_CREATE pCreate;
static T_OPEN pOpen;
static T_FILE pFile;
static T_CFD pCFD;
static T_GETCB pGet;
static T_OLOAD pLoad;
static T_OSAVE pSave;
static T_ODRAW pDraw;

static BYTE iid[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static const BYTE cnul[16];
static PU oo, stg;
static HWND wnd;
static char path[144], file[144], line[160];
static WORD saves;
static RECT rc;

static const BYTE FAR *mkiid(WORD n)
{
    iid[0] = (BYTE)n;
    iid[1] = (BYTE)(n >> 8);
    return iid;
}
static DWORD SaveIt(void)
{
    PU ps = 0;
    DWORD r = M(oo, 0)(oo, (const void FAR *)mkiid(0x10A), (PU FAR *)&ps);
    if (r)
        return r;
    r = pSave(ps, stg, TRUE);
    M(ps, 8)(ps, (PU)0);
    M(stg, 9)(stg, 0L);
    REL(ps);
    return r;
}

/* Client-Site und Senke: eine Tabelle je Schnittstelle, kein Zaehler */
static DWORD METH st_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    *pv = 0;
    if (r[1] || (r[0] != 0 && r[0] != 0x18))
        if (!(r[1] == 1 && r[0] == 0x18))
            return 0x80000004UL;
    *pv = t;
    return 0;
}
static DWORD METH sk_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    *pv = r[0] == 0 || (r[1] == 1 && r[0] == 0x0F) ? t : (PU)0;
    return *pv ? 0 : 0x80000004UL;
}
static DWORD METH one(PU t) { (void)t; return 1; }
static DWORD METH nul(PU t) { (void)t; return 0; }
static DWORD METH nimp(PU t) { (void)t; return 0x80000001UL; }
static DWORD METH st_save(PU t)
{
    DWORD r = SaveIt();
    (void)t;
    saves++;
    lg_hex("site.saveobject", r);
    return r;
}
static DWORD METH redraw(PU t)
{
    (void)t;
    InvalidateRect(wnd, NULL, TRUE);
    return 0;
}
static const MF vt_site[] = {
    (MF)st_qi, (MF)one, (MF)one, (MF)st_save, (MF)nimp, (MF)nimp, (MF)nul, (MF)nul, (MF)nimp
};
static const MF vt_sink[] = {
    (MF)sk_qi, (MF)one, (MF)one, (MF)redraw, (MF)redraw, (MF)nul, (MF)redraw, (MF)nul
};
static const void FAR *site = (const void FAR *)vt_site;
static const void FAR *sink = (const void FAR *)vt_sink;

static void Info(void)
{
    PU stm = 0;
    DWORD r, n = 0;
    long e[2];
    BYTE b[64];
    if (!oo)
        return;
    r = M(oo, 18)(oo, 1L, (long FAR *)e);
    lg_hex("getextent", r);
    if (!r) {
        HDC d = GetDC(wnd);
        SetRect(&rc, 20, 20, 20 + MulDiv((int)e[0], GetDeviceCaps(d, LOGPIXELSX), 2540),
                20 + MulDiv((int)e[1], GetDeviceCaps(d, LOGPIXELSY), 2540));
        ReleaseDC(wnd, d);
        lg_rect("bild", &rc);
    }
    r = M(stg, 4)(stg, (LPCSTR)"\1Ole10Native", (void FAR *)0, 0x10L, 0L, (PU FAR *)&stm);
    lg_hex("strom", r);
    if (!r) {
        M(stm, 3)(stm, (void FAR *)b, (DWORD)sizeof(b), (DWORD FAR *)&n);
        lg_bytes("strom.anfang", b, (int)n);
        REL(stm);
    }
    InvalidateRect(wnd, NULL, TRUE);
}
static void Attach(void)
{
    DWORD c = 0;
    lg_hex("advise", M(oo, 19)(oo, (PU)&sink, (DWORD FAR *)&c));
    M(oo, 5)(oo, (LPCSTR)"R_PKG", (LPCSTR)"Test");
}
static void Drop(void)
{
    if (oo)
        lg_hex("close", M(oo, 6)(oo, 1L));
    REL(oo);
    REL(stg);
}
static BOOL NewStg(void)
{
    DWORD r;
    Drop();
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&stg);
    lg_hex("stgcreate", r);
    return !r;
}

static void Key(char k)
{
    DWORD r;
    PU d = 0;
    MSG m;
    m.message = 0;
    wsprintf(line, "Taste %c", k);
    lg_note(line);
    switch (k) {
    case 'D':
        if (!NewStg())
            break;
        r = pFile((const void FAR *)cnul, file, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0,
                  (PU)&site, stg, (PU FAR *)&oo);
        lg_hex("olecreatefromfile", r);
        if (!r) {
            Attach();
            lg_hex("speichern", SaveIt());
            Info();
        }
        break;
    case 'V':
        if (!NewStg())
            break;
        r = pGet((PU FAR *)&d);
        lg_hex("olegetclipboard", r);
        if (r)
            break;
        r = pCFD(d, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site, stg, (PU FAR *)&oo);
        lg_hex("olecreatefromdata", r);
        REL(d);
        if (!r) {
            Attach();
            lg_hex("speichern", SaveIt());
            Info();
        }
        break;
    case 'R':
        if (!oo)
            break;
        lg_hex("speichern", SaveIt());
        Drop();
        r = pOpen(path, (PU)0, 0x12L, (void FAR *)0, 0L, (PU FAR *)&stg);
        lg_hex("stgopen", r);
        if (r)
            break;
        r = pLoad(stg, (const void FAR *)mkiid(0x112), (PU)&site, (PU FAR *)&oo);
        lg_hex("oleload", r);
        if (!r) {
            Attach();
            Info();
        }
        break;
    case 'A':
    case 'B':
        if (oo)
            lg_hex("doverb", M(oo, 11)(oo, k == 'B' ? 1L : 0L, (void FAR *)0, (PU)&site, 0L, (WORD)wnd,
                                       (void FAR *)&rc));
        break;
    case 'S':
        lg_num("saves", saves);
        Info();
        break;
    }
}

long FAR PASCAL __export WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CHAR:
        Key((char)(wp & 0xDF));
        return 0;
    case WM_LBUTTONDBLCLK:
        Key('A');
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (oo)
            pDraw(oo, 1L, dc, (const RECT FAR *)&rc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG m;
    HINSTANCE ho, hs;
    T_INIT pI;
    T_UNINIT pU;
    (void)prev;
    lg_open(hi, "R_PKG");
    lg_dir(path, "R_PKG.STG");
    lstrcpy(file, cmd);
    ho = LoadLibrary("OLE2.DLL");
    hs = LoadLibrary("STORAGE.DLL");
    pI = (T_INIT)GetProcAddress(ho, "OleInitialize");
    pU = (T_UNINIT)GetProcAddress(ho, "OleUninitialize");
    pCreate = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
    pOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    pFile = (T_FILE)GetProcAddress(ho, "OleCreateFromFile");
    pCFD = (T_CFD)GetProcAddress(ho, "OleCreateFromData");
    pGet = (T_GETCB)GetProcAddress(ho, "OleGetClipboard");
    pLoad = (T_OLOAD)GetProcAddress(ho, "OleLoad");
    pSave = (T_OSAVE)GetProcAddress(ho, "OleSave");
    pDraw = (T_ODRAW)GetProcAddress(ho, "OleDraw");
    lg_yes("procs", pI && pU && pCreate && pOpen && pFile && pCFD && pGet && pLoad && pSave && pDraw);
    if (!(pI && pU && pCreate && pOpen && pFile && pCFD && pGet && pLoad && pSave && pDraw))
        return 1;
    lg_hex("oleinitialize", pI(0));
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = (WNDPROC)WndProc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "RPkg";
    RegisterClass(&wc);
    wnd = CreateWindow("RPkg", "R_PKG", WS_OVERLAPPEDWINDOW, 20, 300, 260, 160, NULL, NULL, hi, NULL);
    ShowWindow(wnd, show);
    while (GetMessage(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    Drop();
    pU();
    lg_close();
    return 0;
}
