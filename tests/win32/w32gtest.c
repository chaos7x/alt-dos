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

/* ---- Pfade (Stufe C4) --------------------------------------------------- */
static void punkte(const char *n, HDC dc)
{
    POINT p[64];
    BYTE t[64];
    char b[512];
    int i, k = GetPath(dc, p, t, 64), l;
    l = wsprintfA(b, "%s = %d", n, k);
    for (i = 0; i < k && i < 20; i++)
        l += wsprintfA(b + l, " %d:%d,%d", t[i], p[i].x, p[i].y);
    val("%s", b);
}
static void rahmen(const char *n, HDC dc)       /* Rahmen, erster Punkt, letzte Art */
{
    POINT p[64];
    BYTE t[64];
    int i, k = GetPath(dc, p, t, 64), x = 99, y = 99, r = -99, b = -99;
    for (i = 0; i < k; i++) {
        if (p[i].x < x) x = p[i].x;
        if (p[i].x > r) r = p[i].x;
        if (p[i].y < y) y = p[i].y;
        if (p[i].y > b) b = p[i].y;
    }
#define V(z) (((z) + 2) / 4)            /* Wine schneidet 19,999 ab       */
    val("%s = %d %d %d %d ab %d,%d Ende %d bei %d,%d", n, V(x), V(y), V(r), V(b), V(p[0].x), V(p[0].y), t[k - 1],
        V(p[k - 1].x), V(p[k - 1].y));
}
static void pfad(HDC dc)                /* Haus mit Loch und Bogen        */
{
    static const POINT bz[] = { { 40, 20 }, { 60, 20 }, { 60, 60 } }, lo[] = { { 20, 30 }, { 30, 30 }, { 30, 45 }, { 20, 45 } };
    BeginPath(dc);
    MoveToEx(dc, 10, 60, 0);
    LineTo(dc, 10, 20);
    PolyBezierTo(dc, bz, 3);
    CloseFigure(dc);
    Polygon(dc, lo, 4);
    EndPath(dc);
}
static void pfade(void)
{
    static const POINT pl[] = { { 5, 5 }, { 20, 8 }, { 9, 30 } }, zw[] = { { 1, 1 }, { 9, 1 }, { 9, 9 }, { 20, 20 }, { 30, 20 }, { 30, 30 } };
    static const INT an[] = { 3, 3 };
    HRGN r;
    RECT q;
    HPEN stift, op;
    HBRUSH pin, ob;
    LOGBRUSH lb;
    POINT p;
    int i;
    SetLastError(0);
    val("pfad.leer = %d %d", GetPath(md, 0, 0, 0), GetLastError());
    val("pfad.ende0 = %d", EndPath(md));
    val("pfad.anfang = %d", BeginPath(md));
    val("pfad.offen = %d", GetPath(md, 0, 0, 0));
    val("pfad.malen0 = %d", StrokePath(md));
    MoveToEx(md, 3, 3, 0);
    LineTo(md, 30, 3);
    GetCurrentPositionEx(md, &p);
    val("pfad.stelle = %d %d", p.x, p.y);
    val("pfad.zu = %d", CloseFigure(md));
    LineTo(md, 30, 30);
    val("pfad.ende = %d", EndPath(md));
    punkte("pfad.linien", md);
    val("pfad.ab = %d", AbortPath(md));
    leer();
    BeginPath(md); Rectangle(md, 4, 5, 20, 30); EndPath(md); punkte("pfad.rechteck", md);
    BeginPath(md); Polyline(md, pl, 3); PolylineTo(md, pl, 2); EndPath(md); punkte("pfad.zug", md);
    BeginPath(md); Polygon(md, pl, 3); EndPath(md); punkte("pfad.vieleck", md);
    BeginPath(md); PolyPolygon(md, zw, an, 2); EndPath(md); punkte("pfad.vielecke", md);
    BeginPath(md); PolyBezier(md, zw, 4); EndPath(md); punkte("pfad.bezier", md);
    BeginPath(md); MoveToEx(md, 10, 60, 0); LineTo(md, 10, 20); PolyBezierTo(md, zw + 1, 3);
    LineTo(md, 40, 60); CloseFigure(md); EndPath(md); punkte("pfad.nachbezier", md);
    BeginPath(md); Ellipse(md, 4, 4, 45, 25); EndPath(md); punkte("pfad.ellipse", md);
    BeginPath(md); Arc(md, 0, 0, 41, 41, 40, 20, 20, 0); EndPath(md); rahmen("pfad.bogen", md);
    BeginPath(md); Pie(md, 0, 0, 41, 41, 40, 20, 0, 20); EndPath(md); rahmen("pfad.torte", md);
    BeginPath(md); Chord(md, 0, 0, 41, 41, 20, 0, 40, 20); EndPath(md); rahmen("pfad.sehne", md);
    BeginPath(md); RoundRect(md, 2, 2, 50, 40, 10, 12); EndPath(md); punkte("pfad.rund", md);
    MoveToEx(md, 2, 2, 0);
    BeginPath(md); ArcTo(md, 0, 0, 41, 41, 40, 20, 20, 0); EndPath(md); rahmen("pfad.bogenzu", md);
    bild("pfad.nichts", FALSE);
    /* Abbildung zwischen Aufzeichnen und Malen */
    BeginPath(md); MoveToEx(md, 4, 4, 0); LineTo(md, 8, 12); EndPath(md);
    SetMapMode(md, MM_ANISOTROPIC);
    SetViewportExtEx(md, 2, 2, 0);
    punkte("pfad.massstab", md);
    SetMapMode(md, MM_TEXT);
    pfad(md);
    punkte("pfad.haus", md);
    val("pfad.flach = %d", FlattenPath(md));
    i = GetPath(md, 0, 0, 0);
    val("pfad.flach.n = %d", i > 9);
    AbortPath(md);
    leer();
    pin = CreateSolidBrush(0);
    ob = SelectObject(md, pin);
    pfad(md); val("pfad.fuellen = %d", FillPath(md)); bild("pfad.fuellen", TRUE);
    val("pfad.verbraucht = %d", GetPath(md, 0, 0, 0));
    leer(); pfad(md); val("pfad.umriss = %d", StrokePath(md)); bild("pfad.umriss", TRUE);
    SelectObject(md, GetStockObject(WHITE_BRUSH));
    PatBlt(md, 0, 0, 64, 64, BLACKNESS); pfad(md); val("pfad.beides = %d", StrokeAndFillPath(md)); bild("pfad.beides", TRUE);
    SelectObject(md, pin);
    SetPolyFillMode(md, WINDING);
    leer(); pfad(md); FillPath(md); bild("pfad.winding", TRUE);
    pfad(md); r = PathToRegion(md);
    val("pfad.region = %d", r != 0);
    val("pfad.region.art = %d", GetRgnBox(r, &q));
    val("pfad.region.box = %d %d %d %d", q.left, q.top, q.right, q.bottom);
    val("pfad.region.in = %d %d %d", PtInRegion(r, 25, 35), PtInRegion(r, 12, 30), PtInRegion(r, 60, 60));
    DeleteObject(r);
    SetPolyFillMode(md, ALTERNATE);
    pfad(md); r = PathToRegion(md);
    val("pfad.region.loch = %d %d", PtInRegion(r, 25, 35), PtInRegion(r, 12, 30));
    DeleteObject(r);
    leer();
    SaveDC(md);
    pfad(md); val("pfad.schnitt = %d", SelectClipPath(md, RGN_COPY));
    PatBlt(md, 0, 0, 64, 64, BLACKNESS);
    RestoreDC(md, -1);
    bild("pfad.schnitt", TRUE);
    /* Schrift: Umrisse des I und des O */
    {
        HFONT f = CreateFontA(-40, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, 0, 0, 0, 0, "Arial"), of = SelectObject(md, f);
        POINT z[200];
        BYTE t[200];
        int m, k, ob = 99, un = -99, zu = 0;
        SetBkMode(md, TRANSPARENT);
        BeginPath(md); val("pfad.text = %d", TextOutA(md, 4, 4, "IO", 2)); EndPath(md);
        m = GetPath(md, z, t, 200);
        for (k = 0; k < m; k++) {
            if (z[k].y < ob) ob = z[k].y;
            if (z[k].y > un) un = z[k].y;
            zu += t[k] & 1;
        }
        val("pfad.text.zu = %d", zu > 1);
        val("pfad.text.hoehe = %d", (un - ob + 1) / 4);
        leer(); FillPath(md); bild("pfad.text", TRUE);
        SelectObject(md, of);
        DeleteObject(f);
    }
    /* breiter Stift */
    lb.lbStyle = BS_SOLID; lb.lbColor = 0; lb.lbHatch = 0;
    stift = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT | PS_JOIN_MITER, 6, &lb, 0, 0);
    op = SelectObject(md, stift);
    leer(); BeginPath(md); MoveToEx(md, 10, 10, 0); LineTo(md, 50, 10); LineTo(md, 50, 50); EndPath(md);
    val("pfad.breit = %d", WidenPath(md));
    FillPath(md); bild("pfad.breit", TRUE);
    leer(); BeginPath(md); Rectangle(md, 10, 10, 50, 40); EndPath(md);
    WidenPath(md); FillPath(md); bild("pfad.breit.zu", TRUE);
    SelectObject(md, op);
    DeleteObject(stift);
    SelectObject(md, ob);
    DeleteObject(pin);
}

/* ---- Ordnerwahl ------------------------------------------------------------- */
struct browse { HWND own; const void *root; LPSTR name; LPCSTR title; UINT fl;
                int (CALLBACK *fn)(HWND, UINT, LPARAM, LPARAM); LPARAM lp; int img; };
void *WINAPI SHBrowseForFolderA(struct browse *);
BOOL WINAPI SHGetPathFromIDListA(const void *, LPSTR);
static char ziel[MAX_PATH], gew[MAX_PATH];
static int CALLBACK ruf(HWND h, UINT m, LPARAM l, LPARAM a)
{
    if (m == 1) {
        val("ordner.init = %d", a);
        SendMessageA(h, WM_USER + 102, TRUE, (LPARAM)ziel);
        if (a == 1)
            PostMessageA(h, WM_COMMAND, IDOK, 0);
        else {
            SendMessageA(h, WM_USER + 101, 0, 0);
            val("ordner.ok.aus = %d", IsWindowEnabled(GetDlgItem(h, IDOK)));
            PostMessageA(h, WM_COMMAND, IDCANCEL, 0);
        }
    } else if (m == 2)
        SHGetPathFromIDListA((void *)l, gew);
    return 0;
}
static void ordner(void)
{
    struct browse b;
    char n[MAX_PATH], p[MAX_PATH];
    void *id;
    GetWindowsDirectoryA(ziel, sizeof(ziel));
    ZeroMemory(&b, sizeof(b));
    b.name = n;
    b.title = "Probe";
    b.fl = 1;
    b.fn = ruf;
    b.lp = 1;
    n[0] = p[0] = 0;
    id = SHBrowseForFolderA(&b);
    val("ordner.liste = %d", id != 0);
    SHGetPathFromIDListA(id, p);
    val("ordner.pfad = %d %d", lstrcmpiA(p, ziel), lstrcmpiA(gew, ziel));
    val("ordner.name = %d", n[0] != 0);
    b.lp = 2;
    val("ordner.abbruch = %d", SHBrowseForFolderA(&b) != 0);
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

/* Saetze einer EMF: welche Arten kommen vor? */
static BYTE art[128];
static int CALLBACK sammeln(HDC dc, HANDLETABLE *t, const ENHMETARECORD *r, int n, LPARAM l)
{
    if (r->iType < 128 && r->nSize >= 8 && !(r->nSize & 3))
        art[r->iType]++;
    else
        ((DWORD *)l)[0]++;
    return 1;
}
static void arten(const char *name, HENHMETAFILE h, const BYTE *a, int n)
{
    RECT z = { 0, 0, 64, 64 };
    DWORD falsch = 0;
    char t[200];
    int i, k = 0;
    ZeroMemory(art, sizeof(art));
    EnumEnhMetaFile(0, h, (ENHMFENUMPROC)sammeln, &falsch, &z);
    for (i = 0; i < n; i++)
        k += wsprintfA(t + k, " %d:%d", a[i], art[a[i]]);
    val("%s.arten = %d%s", name, falsch, t);
}
static void emf_saetze(void)
{
    static const BYTE a1[] = { EMR_RECTANGLE, EMR_ELLIPSE, EMR_ROUNDRECT, EMR_ARC, EMR_PIE, EMR_CHORD, EMR_POLYGON16,
        EMR_POLYLINE16, EMR_CREATEPEN, EMR_CREATEBRUSHINDIRECT, EMR_BITBLT, EMR_SETBKMODE, EMR_SETTEXTCOLOR,
        EMR_SAVEDC, EMR_RESTOREDC, EMR_INTERSECTCLIPRECT, EMR_EOF, EMR_HEADER };
    static const BYTE a2[] = { EMR_BEGINPATH, EMR_ENDPATH, EMR_CLOSEFIGURE, EMR_FILLPATH, EMR_GDICOMMENT,
        EMR_SELECTCLIPPATH, EMR_EXTCREATEFONTINDIRECTW, EMR_EXTTEXTOUTW, EMR_STRETCHDIBITS, EMR_EXTSELECTCLIPRGN };
    static const POINT dr[3] = { { 40, 40 }, { 60, 40 }, { 50, 60 } };
    static const POINT bz[4] = { { 4, 60 }, { 4, 40 }, { 30, 40 }, { 30, 60 } };
    static const DWORD bits[8] = { 0xFF, 0x81, 0xBD, 0xA5, 0xA5, 0xBD, 0x81, 0xFF };
    struct { BITMAPINFOHEADER h; RGBQUAD c[2]; } bi;
    RECT g = { 0, 0, 64, 64 }, c;
    HDC dc, s = GetDC(0);
    HENHMETAFILE h;
    HMETAFILE m;
    METAFILEPICT mp;
    ENHMETAHEADER k;
    HGDIOBJ b, p, o, q;
    HRGN r;
    HFONT f;
    LOGFONTA lf2;
    BYTE *z;
    DWORD n;
    POINT pt;
    dc = CreateEnhMetaFileA(0, 0, 0, 0);
    val("emfs.dc = %d %d", GetObjectType(dc), GetDeviceCaps(dc, HORZRES) == GetDeviceCaps(s, HORZRES));
    val("emfs.sichtbar = %d %d", RectVisible(dc, &g), PtVisible(dc, 20, 20));
    b = CreateSolidBrush(0);
    p = CreatePen(PS_SOLID, 1, 0);
    val("emfs.wahl = %d", (o = SelectObject(dc, b)) != 0);
    q = SelectObject(dc, p);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, 0);
    Rectangle(dc, 2, 2, 12, 12);
    Ellipse(dc, 14, 2, 34, 22);
    RoundRect(dc, 36, 2, 60, 20, 8, 8);
    SaveDC(dc);
    IntersectClipRect(dc, 0, 24, 10, 40);
    PatBlt(dc, 2, 24, 30, 6, PATCOPY);
    RestoreDC(dc, -1);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Arc(dc, 14, 24, 34, 40, 34, 32, 14, 32);
    Pie(dc, 2, 40, 20, 60, 20, 50, 11, 40);
    Chord(dc, 20, 42, 38, 60, 38, 50, 20, 50);
    Polygon(dc, dr, 3);
    MoveToEx(dc, 1, 62, 0);
    LineTo(dc, 30, 62);
    GetCurrentPositionEx(dc, &pt);
    val("emfs.stelle = %d %d", pt.x, pt.y);
    Polyline(dc, dr, 2);
    SelectObject(dc, o);
    SelectObject(dc, q);
    DeleteObject(b);
    DeleteObject(p);
    h = CloseEnhMetaFile(dc);
    GetEnhMetaFileHeader(h, sizeof(k), &k);
    val("emfs.grenzen = %d %d %d %d", k.rclBounds.left, k.rclBounds.top, k.rclBounds.right, k.rclBounds.bottom);
    val("emfs.griffe = %d", k.nHandles);
    arten("emfs", h, a1, sizeof(a1));
    leer();
    val("emfs.spielen = %d", PlayEnhMetaFile(md, h, &k.rclBounds));
    bild("emfs.spielen", TRUE);
    DeleteEnhMetaFile(h);

    dc = CreateEnhMetaFileA(0, 0, 0, 0);
    val("emfp.anfang = %d", BeginPath(dc));
    MoveToEx(dc, 2, 2, 0);
    LineTo(dc, 30, 2);
    LineTo(dc, 30, 30);
    val("emfp.zu = %d", CloseFigure(dc));
    val("emfp.ende = %d", EndPath(dc));
    b = SelectObject(dc, GetStockObject(BLACK_BRUSH));
    val("emfp.fuellen = %d", FillPath(dc));
    val("emfp.bezier = %d", PolyBezier(dc, bz, 4));
    MoveToEx(dc, 34, 60, 0);
    val("emfp.bezierto = %d", PolyBezierTo(dc, bz + 1, 3));
    GetCurrentPositionEx(dc, &pt);
    val("emfp.stelle = %d %d", pt.x, pt.y);
    val("emfp.notiz = %d", GdiComment(dc, 5, (const BYTE *)"Notiz"));
    r = CreateRectRgn(36, 4, 60, 40);
    val("emfp.region = %d", SelectClipRgn(dc, r) != 0);
    DeleteObject(r);
    PatBlt(dc, 40, 0, 10, 60, BLACKNESS);
    ZeroMemory(&bi, sizeof(bi));
    bi.h.biSize = 40;
    bi.h.biWidth = bi.h.biHeight = 8;
    bi.h.biPlanes = bi.h.biBitCount = 1;
    bi.c[1].rgbBlue = bi.c[1].rgbGreen = bi.c[1].rgbRed = 255;
    SelectClipRgn(dc, 0);
    StretchDIBits(dc, 50, 44, 8, 8, 0, 0, 8, 8, bits, (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
    SelectObject(dc, b);
    h = CloseEnhMetaFile(dc);
    GetEnhMetaFileHeader(h, sizeof(k), &k);
    val("emfp.grenzen = %d %d %d %d", k.rclBounds.left, k.rclBounds.top, k.rclBounds.right, k.rclBounds.bottom);
    arten("emfp", h, a2, sizeof(a2));
    leer();
    val("emfp.spielen = %d", PlayEnhMetaFile(md, h, &k.rclBounds));
    bild("emfp.spielen", TRUE);
    DeleteEnhMetaFile(h);

    dc = CreateEnhMetaFileA(0, 0, 0, 0);        /* Text                   */
    ZeroMemory(&lf2, sizeof(lf2));
    lf2.lfHeight = -20;
    lstrcpyA(lf2.lfFaceName, "Arial");
    f = CreateFontIndirectA(&lf2);
    b = SelectObject(dc, f);
    val("emft.text = %d", TextOutA(dc, 4, 10, "HiH", 3));
    SetRect(&c, 0, 40, 20, 60);
    val("emft.flaeche = %d", ExtTextOutA(dc, 0, 40, ETO_OPAQUE, &c, "", 0, 0));
    SelectObject(dc, b);
    DeleteObject(f);
    h = CloseEnhMetaFile(dc);
    arten("emft", h, a2, sizeof(a2));
    leer();
    GetEnhMetaFileHeader(h, sizeof(k), &k);
    val("emft.spielen = %d", PlayEnhMetaFile(md, h, &k.rclBounds));
    DeleteEnhMetaFile(h);

    dc = CreateMetaFileA(0);                    /* aus einer WMF          */
    val("wmf.dc = %d", GetObjectType(dc));
    SetMapMode(dc, MM_ANISOTROPIC);
    SetWindowOrgEx(dc, 0, 0, 0);
    SetWindowExtEx(dc, 100, 100, 0);
    b = SelectObject(dc, GetStockObject(BLACK_BRUSH));
    Rectangle(dc, 0, 0, 50, 100);
    SelectObject(dc, b);
    m = CloseMetaFile(dc);
    n = GetMetaFileBitsEx(m, 0, 0);
    z = HeapAlloc(GetProcessHeap(), 0, n);
    GetMetaFileBitsEx(m, n, z);
    mp.mm = MM_ANISOTROPIC;
    mp.xExt = mp.yExt = 2000;
    mp.hMF = 0;
    h = SetWinMetaFileBits(n, z, 0, &mp);
    val("wmf.zu = %d", h != 0);
    arten("wmf", h, a1, sizeof(a1));
    leer();
    val("wmf.spielen = %d", PlayEnhMetaFile(md, h, &g));
    bild("wmf.spielen", TRUE);
    HeapFree(GetProcessHeap(), 0, z);
    DeleteMetaFile(m);
    DeleteEnhMetaFile(h);
    ReleaseDC(0, s);
}

/* ---- Bitmap mit eigenen Bildpunkten (CreateDIBSection), WING32.DLL ------ */
typedef HDC (WINAPI *wgdc_t)(void);
typedef HBITMAP (WINAPI *wgbm_t)(HDC, const BITMAPINFO *, void **);
typedef UINT (WINAPI *wgct_t)(HDC, UINT, UINT, RGBQUAD *);
typedef BOOL (WINAPI *wgbb_t)(HDC, int, int, int, int, HDC, int, int);
typedef BOOL (WINAPI *wgsb_t)(HDC, int, int, int, int, HDC, int, int, int, int);
typedef BOOL (WINAPI *wgrf_t)(BITMAPINFO *);
typedef void *(WINAPI *wgbp_t)(HBITMAP, BITMAPINFO *);

static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;

static void kopf(int w, int h, int n)
{
    int i;
    ZeroMemory(&bi, sizeof(bi));
    bi.h.biSize = sizeof(bi.h);
    bi.h.biWidth = w;
    bi.h.biHeight = h;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = n;
    for (i = 0; i < 256; i++)           /* 0 weiss, sonst schwarz          */
        bi.c[i].rgbRed = bi.c[i].rgbGreen = bi.c[i].rgbBlue = i ? 0 : 255;
}
static void dibs(void)
{
    BYTE *b;
    HBITMAP h, o;
    HDC dc = CreateCompatibleDC(0);
    DIBSECTION ds;
    BITMAP bm;
    RGBQUAD q[4];
    HINSTANCE l;
    void *vb;
    RECT r;
    int i;
    kopf(20, 16, 8);
    b = 0;
    h = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&b, 0, 0);
    val("dib.neu = %d %d", h != 0, b != 0);
    if (!h || !b)
        return;
    ZeroMemory(b, 20 * 16);             /* Programm schreibt selbst        */
    for (i = 0; i < 16; i++)
        b[i * 20 + i] = 1;
    val("dib.klein = %d", GetObjectA(h, sizeof(bm), &bm));
    val("dib.bitmap = %d %d %d %d %d %d", bm.bmWidth, bm.bmHeight, bm.bmWidthBytes, bm.bmPlanes, bm.bmBitsPixel, bm.bmBits == b);
    val("dib.gross = %d", GetObjectA(h, sizeof(ds), &ds));
    val("dib.kopf = %d %d %d %d %d", ds.dsBmih.biWidth, ds.dsBmih.biHeight, ds.dsBmih.biBitCount, ds.dsBmih.biCompression, ds.dsBmih.biSizeImage);
    o = SelectObject(dc, h);
    leer();
    BitBlt(md, 0, 0, 20, 16, dc, 0, 0, SRCCOPY);
    bild("dib.programm", FALSE);
    SetRect(&r, 10, 0, 20, 1);          /* GDI zeichnet, unten im Speicher */
    FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
    GdiFlush();
    for (i = 0; b[15 * 20 + 10 + i] && i < 10; i++)
        ;
    val("dib.gdi = %d %d", i, b[14 * 20 + 10]);
    SetRect(&r, 0, 0, 4, 1);            /* beide abwechselnd in einer Zeile */
    FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
    GdiFlush();
    b[15 * 20 + 2] = 0;
    b[15 * 20 + 8] = 1;
    SetRect(&r, 6, 0, 7, 1);
    FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
    GdiFlush();
    for (i = 0; i < 10; i++)
        b[14 * 20 + i] = b[15 * 20 + i] ? '1' : '0';
    b[14 * 20 + 10] = 0;
    val("dib.wechsel = %s", b + 14 * 20);
    ZeroMemory(b + 14 * 20, 11);
    val("dib.farben = %d", GetDIBColorTable(dc, 0, 2, q));
    val("dib.farbe0 = %d %d %d", q[0].rgbRed, q[0].rgbGreen, q[0].rgbBlue);
    q[0].rgbRed = q[0].rgbGreen = q[0].rgbBlue = 0;
    val("dib.setzen = %d", SetDIBColorTable(dc, 0, 1, q));
    val("dib.umgefaerbt = %06X %06X", GetPixel(dc, 1, 0), GetPixel(dc, 15, 0));
    SelectObject(dc, o);
    val("dib.weg = %d", DeleteObject(h));

    kopf(20, -16, 24);                  /* oben zuerst, 24 Bit             */
    h = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&b, 0, 0);
    val("dib24.neu = %d", h != 0 && b != 0);
    FillMemory(b, 60 * 16, 255);
    ZeroMemory(b, 60 * 4);
    o = SelectObject(dc, h);
    leer();
    BitBlt(md, 0, 0, 20, 16, dc, 0, 0, SRCCOPY);
    bild("dib24.oben", FALSE);
    SelectObject(dc, o);
    DeleteObject(h);
    DeleteDC(dc);

    kopf(20, 16, 8);                    /* CreateDIBitmap nur mit Kopf     */
    dc = GetDC(0);
    h = CreateDIBitmap(dc, &bi.h, 0, 0, 0, 0);
    val("ddb.kopf = %d", h != 0);
    GetObjectA(h, sizeof(bm), &bm);
    val("ddb.masse = %d %d", bm.bmWidth, bm.bmHeight);
    DeleteObject(h);
    ReleaseDC(0, dc);

    l = LoadLibraryA("WING32.DLL");
    val("wing.da = %d", (DWORD)l > 32);
    if ((DWORD)l <= 32)
        return;
    val("wing.format = %d", ((wgrf_t)GetProcAddress(l, "WinGRecommendDIBFormat"))((BITMAPINFO *)&bi));
    val("wing.bits = %d %d", bi.h.biBitCount, bi.h.biHeight == 1 || bi.h.biHeight == -1);
    dc = ((wgdc_t)GetProcAddress(l, "WinGCreateDC"))();
    val("wing.dc = %d", dc != 0);
    kopf(20, 16, 8);
    h = ((wgbm_t)GetProcAddress(l, "WinGCreateBitmap"))(dc, (BITMAPINFO *)&bi, &vb);
    val("wing.neu = %d %d", h != 0, vb != 0);
    b = vb;
    ZeroMemory(b, 20 * 16);
    for (i = 0; i < 16; i++)
        b[i * 20 + 3] = 1;
    val("wing.zeiger = %d", ((wgbp_t)GetProcAddress(l, "WinGGetDIBPointer"))(h, (BITMAPINFO *)&bi) == vb);
    o = SelectObject(dc, h);
    leer();
    val("wing.blt = %d", ((wgbb_t)GetProcAddress(l, "WinGBitBlt"))(md, 8, 8, 20, 16, dc, 0, 0));
    bild("wing.blt", FALSE);
    leer();
    val("wing.dehnen = %d", ((wgsb_t)GetProcAddress(l, "WinGStretchBlt"))(md, 0, 0, 40, 32, dc, 0, 0, 20, 16));
    bild("wing.dehnen", FALSE);
    q[0].rgbRed = q[0].rgbGreen = q[0].rgbBlue = q[0].rgbReserved = 0;
    val("wing.farben = %d", ((wgct_t)GetProcAddress(l, "WinGSetDIBColorTable"))(dc, 0, 1, q));
    val("wing.lesen = %d", ((wgct_t)GetProcAddress(l, "WinGGetDIBColorTable"))(dc, 0, 2, q));
    val("wing.farbe0 = %d", q[0].rgbRed);
    SelectObject(dc, o);
    DeleteObject(h);
    DeleteDC(dc);
    FreeLibrary(l);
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
    pfade();
    emf();
    emf_saetze();
    ordner();
    dibs();
    DeleteDC(md);
    DeleteObject(mb);
    val("ende = 1");
    CloseHandle(lf);
    return 0;
}
