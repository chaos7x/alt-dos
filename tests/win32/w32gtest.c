/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s/Windows 95, Stufe C1 (docs/WIN32S.md): Menues, Fenster, Regionen,
 * Kurven und erweiterte Metadateien (EMF) fuer Programme fuer Windows 95.
 * Schreibt W32GTEST.LOG; tests/win32/soll-g.txt ist dieselbe Datei aus
 * Wine 9.0 (vergleich.py).
 */
#define _WIN32_WINNT 0x0400
#define WINVER 0x0400
#include <windows.h>

static HANDLE lf;
static void __cdecl val(const char *f, ...)
{
    char b[600];
    DWORD n;
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    WriteFile(lf, b, lstrlenA(b), &n, 0);
}
/* Bild 64x64, schwarzweiss: Pruefsumme und Zahl der schwarzen Punkte */
static HDC md;
static HBITMAP mb;
static void leer(void) { PatBlt(md, 0, 0, 64, 64, WHITENESS); }
static void bild(const char *n, BOOL grob)
{
    BYTE b[64 * 8];
    DWORD s = 0;
    int i, k, x0 = 64, y0 = 64, x1 = -1, y1 = -1, z = 0;
    GetBitmapBits(mb, sizeof(b), b);
    for (i = 0; i < 64; i++)
        for (k = 0; k < 64; k++)
            if (!(b[i * 8 + k / 8] & 0x80 >> (k & 7))) {
                z++;
                if (k < x0) x0 = k;
                if (k > x1) x1 = k;
                if (i < y0) y0 = i;
                if (i > y1) y1 = i;
            }
    for (i = 0; i < sizeof(b); i++)
        s = (s << 5 | s >> 27) ^ b[i];
    if (grob)                           /* Kurven: Rahmen und Dichte      */
        val("%s = %d %d %d %d ~%d", n, x0, y0, x1, y1, (z + 8) / 16);
    else
        val("%s = %d %d %d %d %d %08X", n, x0, y0, x1, y1, z, s);
}

static void eintrag(const char *n, HMENU m, UINT id, BOOL by)
{
    MENUITEMINFOA i;
    char t[40] = "-";
    BOOL r;
    ZeroMemory(&i, sizeof(i));
    i.cbSize = sizeof(i);
    i.fMask = MIIM_TYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU;
    i.dwTypeData = t;
    i.cch = sizeof(t);
    r = GetMenuItemInfoA(m, id, by, &i);
    if (!r)
        val("%s = fehlt", n);
    else
        val("%s = typ %X stand %X nr %u unter %d [%s] %u", n, i.fType, i.fState, i.wID, i.hSubMenu != 0,
            i.fType & (MFT_SEPARATOR | MFT_BITMAP) ? "" : t, i.fType & MFT_SEPARATOR ? 0 : i.cch);
}
static void menues(void)
{
    HMENU m = CreatePopupMenu(), u = CreatePopupMenu();
    MENUITEMINFOA i;
    int k;
    char n[20];
    ZeroMemory(&i, sizeof(i));
    i.cbSize = sizeof(i);
    i.fMask = MIIM_TYPE | MIIM_ID | MIIM_STATE;
    i.fType = MFT_STRING;
    i.wID = 10;
    i.dwTypeData = "Erster";
    val("menue.ein1 = %d", InsertMenuItemA(m, 0, TRUE, &i));
    i.wID = 11; i.dwTypeData = "Zweiter"; i.fState = MFS_CHECKED;
    val("menue.ein2 = %d", InsertMenuItemA(m, 0xFFFF, TRUE, &i));
    i.wID = 12; i.dwTypeData = "Vor zwei"; i.fState = MFS_GRAYED;
    val("menue.ein3 = %d", InsertMenuItemA(m, 11, FALSE, &i));
    i.wID = 0; i.fType = MFT_SEPARATOR; i.fState = 0; i.dwTypeData = 0;
    val("menue.ein4 = %d", InsertMenuItemA(m, 3, TRUE, &i));
    AppendMenuA(u, MF_STRING, 30, "Drin");
    i.fType = MFT_STRING; i.wID = 13; i.fMask |= MIIM_SUBMENU; i.hSubMenu = u; i.dwTypeData = "Unter";
    val("menue.ein5 = %d", InsertMenuItemA(m, 4, TRUE, &i));
    val("menue.zahl = %d", GetMenuItemCount(m));
    for (k = 0; k < 5; k++) {
        wsprintfA(n, "menue.%d", k);
        eintrag(n, m, k, TRUE);
    }
    eintrag("menue.nr11", m, 11, FALSE);
    eintrag("menue.nr99", m, 99, FALSE);
    i.fMask = MIIM_STATE; i.fState = MFS_CHECKED | MFS_GRAYED;
    val("menue.set1 = %d", SetMenuItemInfoA(m, 10, FALSE, &i));
    eintrag("menue.set1", m, 0, TRUE);
    i.fMask = MIIM_TYPE; i.fType = MFT_STRING; i.dwTypeData = "Neu";
    val("menue.set2 = %d", SetMenuItemInfoA(m, 1, TRUE, &i));
    eintrag("menue.set2", m, 1, TRUE);
    i.fMask = MIIM_ID; i.wID = 77;
    val("menue.set3 = %d", SetMenuItemInfoA(m, 11, FALSE, &i));
    eintrag("menue.set3", m, 77, FALSE);
    val("menue.set4 = %d", SetMenuItemInfoA(m, 999, FALSE, &i));
    DestroyMenu(m);

    m = CreatePopupMenu();
    for (k = 1; k < 6; k++)
        AppendMenuA(m, MF_STRING, k, "x");
    CheckMenuItem(m, 5, MF_CHECKED);
    val("menue.radio = %d", CheckMenuRadioItem(m, 1, 4, 3, MF_BYCOMMAND));
    val("menue.radio2 = %d", CheckMenuRadioItem(m, 1, 4, 2, MF_BYCOMMAND));
    for (k = 1; k < 6; k++)
        val("menue.radio.%d = %X", k, GetMenuState(m, k, MF_BYCOMMAND) & 8);
    DestroyMenu(m);
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }
static void fenster(HINSTANCE hi)
{
    WNDCLASSA c;
    HWND h, a, b, d;
    POINT p;
    HDC dc;
    HRGN r;
    ZeroMemory(&c, sizeof(c));
    c.lpfnWndProc = wp;
    c.hInstance = hi;
    c.lpszClassName = "GTest";
    c.style = CS_OWNDC;
    RegisterClassA(&c);
    h = CreateWindowExA(0, "GTest", "Haupt", WS_POPUP, 0, 0, 200, 200, 0, 0, hi, 0);
    a = CreateWindowExA(0, "BUTTON", "eins", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50, h, (HMENU)1, hi, 0);
    b = CreateWindowExA(0, "BUTTON", "zwei", WS_CHILD, 60, 0, 50, 50, h, (HMENU)2, hi, 0);
    d = CreateWindowExA(0, "EDIT", "drei", WS_CHILD | WS_VISIBLE | WS_DISABLED, 0, 60, 50, 50, h, (HMENU)3, hi, 0);
#define WER(x) ((x) == h ? "h" : (x) == a ? "a" : (x) == b ? "b" : (x) == d ? "d" : (x) ? "?" : "0")
    val("fenster.ex1 = %s", WER(FindWindowExA(h, 0, 0, 0)));
    val("fenster.ex2 = %s", WER(FindWindowExA(h, a, "button", 0)));
    val("fenster.ex3 = %s", WER(FindWindowExA(h, 0, "EDIT", 0)));
    val("fenster.ex4 = %s", WER(FindWindowExA(h, 0, 0, "zwei")));
    val("fenster.ex5 = %s", WER(FindWindowExA(h, d, 0, 0)));
    val("fenster.ex6 = %s", WER(FindWindowExA(0, 0, "GTest", "Haupt")));
    val("fenster.ex7 = %s", WER(FindWindowExA(h, 0, "EDIT", "zwei")));
    p.x = 70; p.y = 10;
    val("fenster.cp1 = %s", WER(ChildWindowFromPointEx(h, p, CWP_ALL)));
    val("fenster.cp2 = %s", WER(ChildWindowFromPointEx(h, p, CWP_SKIPINVISIBLE)));
    p.x = 10; p.y = 70;
    val("fenster.cp3 = %s", WER(ChildWindowFromPointEx(h, p, CWP_SKIPDISABLED)));
    p.x = 300;
    val("fenster.cp4 = %s", WER(ChildWindowFromPointEx(h, p, CWP_ALL)));
    dc = GetDC(h);
    val("fenster.vondc = %s", WER(WindowFromDC(dc)));
    val("fenster.dctyp = %d %d", GetObjectType(dc), GetObjectType(md));
    ReleaseDC(h, dc);
    val("fenster.hilfe = %d", SetWindowContextHelpId(h, 0x12345));
    val("fenster.hilfe.nr = %u", GetWindowContextHelpId(h));
    r = CreateRectRgn(0, 0, 200, 200);
    val("fenster.region = %d", SetWindowRgn(h, r, FALSE));
    SendNotifyMessageA(a, WM_SETTEXT, 0, (LPARAM)"neu");
    val("fenster.notify = %s", WER(FindWindowExA(h, 0, 0, "neu")));
    DestroyWindow(h);
}

static void objekte(void)
{
    HPEN p = CreatePen(PS_SOLID, 3, 0);
    HBRUSH b = CreateSolidBrush(0xFF);
    HRGN r = CreateRectRgn(1, 2, 30, 40), q = CreateRectRgn(0, 0, 1, 1), s;
    HFONT f = GetStockObject(SYSTEM_FONT);
    HGDIOBJ op, ob;
    BYTE buf[400];
    RGNDATA *d = (RGNDATA *)buf;
    RECT k;
    DWORD n, i;
    ICONINFO ii;
    BITMAP bm;
    HICON ic;
    BYTE an[128], xo[128];
    val("obj.typ = %d %d %d %d %d", GetObjectType(p), GetObjectType(b), GetObjectType(r), GetObjectType(f), GetObjectType(mb));
    val("obj.typ0 = %d", GetObjectType(0));
    op = SelectObject(md, p);
    ob = SelectObject(md, b);
    val("obj.jetzt = %d %d %d", GetCurrentObject(md, OBJ_PEN) == p, GetCurrentObject(md, OBJ_BRUSH) == b,
        GetCurrentObject(md, OBJ_BITMAP) == mb);
    SelectObject(md, op);
    SelectObject(md, ob);
    val("obj.clip0 = %d", GetClipRgn(md, q));
    SelectClipRgn(md, r);
    val("obj.clip1 = %d", GetClipRgn(md, q));
    val("obj.clip2 = %d", EqualRgn(q, r));
    SetRectRgn(q, 0, 0, 10, 10);
    val("obj.extclip = %d", ExtSelectClipRgn(md, q, RGN_AND));
    GetClipBox(md, &k);
    val("obj.clipbox = %d %d %d %d", k.left, k.top, k.right, k.bottom);
    SelectClipRgn(md, 0);
    /* Regionen als Rechtecke */
    val("rgn.gross = %d", GetRegionData(r, 0, 0));
    n = GetRegionData(r, sizeof(buf), d);
    val("rgn.eins = %d %d %d", n, d->rdh.dwSize, d->rdh.nCount);
    k = *(RECT *)d->Buffer;
    val("rgn.eins.r = %d %d %d %d", k.left, k.top, k.right, k.bottom);
    SetRectRgn(q, 50, 10, 60, 20);
    CombineRgn(q, q, r, RGN_OR);
    n = GetRegionData(q, sizeof(buf), d);
    val("rgn.zwei = %d %d", n > 0, d->rdh.rcBound.right);
    s = ExtCreateRegion(0, n, d);
    val("rgn.neu = %d", s && EqualRgn(s, q));
    DeleteObject(s);
    DeleteObject(q);
    DeleteObject(r);
    DeleteObject(p);
    DeleteObject(b);
    /* Symbol: Maske und Farbe */
    for (i = 0; i < 128; i++) {
        an[i] = i < 64 ? 0xFF : 0;
        xo[i] = i >= 64 && (i & 3) < 2 ? 0xFF : 0;
    }
    ic = CreateIcon(GetModuleHandleA(0), 32, 32, 1, 1, an, xo);
    val("symbol.info = %d", GetIconInfo(ic, &ii));
    val("symbol.art = %d %d %d", ii.fIcon, ii.xHotspot, ii.yHotspot);
    GetObjectA(ii.hbmMask, sizeof(bm), &bm);
    val("symbol.maske = %d", bm.bmWidth);
    DestroyIcon(ic);
}

static void kurven(void)
{
    static const POINT bz[] = { { 5, 50 }, { 5, 5 }, { 55, 5 }, { 55, 50 } }, li[] = { { 60, 5 }, { 60, 60 } };
    static const BYTE t[] = { PT_MOVETO, PT_LINETO, PT_LINETO, PT_LINETO | PT_CLOSEFIGURE };
    static const POINT pd[] = { { 10, 10 }, { 50, 10 }, { 50, 40 }, { 10, 40 } };
    POINT p;
    HBITMAP m, om, src;
    HDC s;
    BYTE mu[8 * 2];
    int i;
    leer();
    val("kurve.bezier = %d", PolyBezier(md, bz, 4));
    bild("kurve.bezier", TRUE);
    val("kurve.bezier5 = %d", PolyBezier(md, bz, 3));
    leer();
    MoveToEx(md, 5, 5, 0);
    val("kurve.plto = %d", PolylineTo(md, li, 2));
    GetCurrentPositionEx(md, &p);
    val("kurve.plto.pos = %d %d", p.x, p.y);
    bild("kurve.plto", FALSE);
    leer();
    val("kurve.draw = %d", PolyDraw(md, pd, t, 4));
    bild("kurve.draw", FALSE);
    leer();
    MoveToEx(md, 32, 32, 0);
    val("kurve.angle = %d", AngleArc(md, 32, 32, 20, 0.0f, 90.0f));
    GetCurrentPositionEx(md, &p);
    val("kurve.angle.pos = %d %d", p.x, p.y);
    bild("kurve.angle", TRUE);
    val("kurve.richtung = %d", SetArcDirection(md, AD_CLOCKWISE));
    val("kurve.richtung2 = %d", SetArcDirection(md, AD_COUNTERCLOCKWISE));
    /* MaskBlt */
    s = CreateCompatibleDC(md);
    src = CreateBitmap(16, 8, 1, 1, 0);
    om = SelectObject(s, src);
    PatBlt(s, 0, 0, 16, 8, BLACKNESS);
    for (i = 0; i < 16; i++)
        mu[i] = i & 1 ? 0x0F : 0xF0;
    m = CreateBitmap(16, 8, 1, 1, mu);
    leer();
    val("mask.blt = %d", MaskBlt(md, 8, 8, 16, 8, s, 0, 0, m, 0, 0, MAKEROP4(SRCCOPY, 0x00AA0029)));
    bild("mask.blt", FALSE);
    SelectObject(s, om);
    DeleteDC(s);
    DeleteObject(src);
    DeleteObject(m);
}

static int CALLBACK jeder(HDC dc, HANDLETABLE *t, const ENHMETARECORD *r, int n, LPARAM l)
{
    ((DWORD *)l)[0]++;
    ((DWORD *)l)[2] = r->iType;
    return 1;
}
static void emf(void)
{
    static const RECT fr = { 0, 0, 2000, 2000 };
    RECT z = { 0, 0, 64, 64 };
    HDC dc = CreateEnhMetaFileA(0, 0, 0, "AT-DOS\0Probe\0");
    HENHMETAFILE h, h2;
    ENHMETAHEADER k;
    HBRUSH b;
    HGDIOBJ o;
    DWORD n, w[3];
    BYTE *p;
    char t[40];
    val("emf.dc = %d", dc != 0);
    b = CreateSolidBrush(0);
    o = SelectObject(dc, b);
    Rectangle(dc, 5, 5, 30, 25);
    SelectObject(dc, o);
    DeleteObject(b);
    MoveToEx(dc, 2, 40, 0);
    LineTo(dc, 50, 40);
    h = CloseEnhMetaFile(dc);
    val("emf.typ = %d", GetObjectType(h));
    val("emf.kopf = %d", GetEnhMetaFileHeader(h, sizeof(k), &k) != 0);
    val("emf.sig = %08X %X", k.dSignature, k.nVersion);
    val("emf.grenzen = %d %d %d %d", k.rclBounds.left, k.rclBounds.top, k.rclBounds.right, k.rclBounds.bottom);
    n = GetEnhMetaFileDescriptionA(h, sizeof(t), t);
    val("emf.text = %d [%s] [%s]", n, t, t + 7);
    ZeroMemory(w, sizeof(w));
    val("emf.enum = %d", EnumEnhMetaFile(0, h, (ENHMFENUMPROC)jeder, w, &z));
    val("emf.saetze = %d %d", w[0] == k.nRecords, w[2]);
    n = GetEnhMetaFileBits(h, 0, 0);
    val("emf.laenge = %d", n == k.nBytes);
    p = HeapAlloc(GetProcessHeap(), 0, n);
    GetEnhMetaFileBits(h, n, p);
    h2 = SetEnhMetaFileBits(n, p);
    val("emf.bits = %d", h2 != 0);
    HeapFree(GetProcessHeap(), 0, p);
    val("emf.datei = %d", (dc = CopyEnhMetaFileA(h2, "W32GTEST.EMF")) != 0);
    DeleteEnhMetaFile((HENHMETAFILE)dc);
    DeleteEnhMetaFile(h2);
    h2 = GetEnhMetaFileA("W32GTEST.EMF");
    val("emf.lesen = %d", h2 != 0);
    DeleteFileA("W32GTEST.EMF");
    leer();
    /* im Rahmen der eigenen Grenzen: 1:1 */
    val("emf.spielen = %d", PlayEnhMetaFile(md, h2, &k.rclBounds));
    bild("emf.spielen", TRUE);
    leer();
    val("emf.skaliert = %d", PlayEnhMetaFile(md, h, &z));
    bild("emf.skaliert", TRUE);
    val("emf.weg = %d %d", DeleteEnhMetaFile(h), DeleteEnhMetaFile(h2));
    dc = CreateEnhMetaFileA(0, 0, &fr, 0);
    LineTo(dc, 10, 10);
    h = CloseEnhMetaFile(dc);
    GetEnhMetaFileHeader(h, sizeof(k), &k);
    val("emf.rahmen = %d %d %d %d", k.rclFrame.left, k.rclFrame.top, k.rclFrame.right, k.rclFrame.bottom);
    DeleteEnhMetaFile(h);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR c, int s)
{
    lf = CreateFileA("W32GTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    md = CreateCompatibleDC(0);
    mb = CreateBitmap(64, 64, 1, 1, 0);
    SelectObject(md, mb);
    val("start = 1");
    menues();
    fenster(hi);
    objekte();
    kurven();
    emf();
    DeleteDC(md);
    DeleteObject(mb);
    val("ende = 1");
    CloseHandle(lf);
    return 0;
}
