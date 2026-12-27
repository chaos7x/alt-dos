/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_GAP.EXE (docs/WIN16-TEST.md): Funktionen,
 * die bis zur 6.8 fehlten oder nur als Stummel da waren - Pfadnamen,
 * Klassenliste, Ziehen von Dateien, Blinken, Mausgrenzen, Menues mit
 * eigenem Zeichnen, Spalten und Haken, Bildlaufleisten sperren,
 * serielle Zusatzbefehle, Netzlaufwerke, Umrisse und Daten von
 * TrueType-Schriften.
 * Die Schriftwerte brauchen "Arial" (Schrift von Windows 3.1, fuer den
 * Lauf unter AT-DOS von Hand nach \DOS\FONTS); fehlt sie, steht das im
 * Protokoll.
 */
#include "w16log.h"
#include <shellapi.h>
#include <toolhelp.h>

int WINAPI OpenPathName(LPCSTR, int);
int WINAPI DeletePathName(LPCSTR);
UINT WINAPI WNetGetCaps(UINT);

static HINSTANCE inst;
static char s[300];
static char q[300];
static int qn;
static HWND hw, hw2;
static WORD tick;
static HMENU hod;

static void q_add(LPCSTR t)
{
    if (qn + lstrlen(t) + 2 < (int)sizeof(q)) {
        if (qn)
            q[qn++] = ' ';
        lstrcpy(q + qn, t);
        qn += lstrlen(t);
    }
}
static void q_log(LPCSTR k) { lg_raw(k, qn ? q : "-"); qn = 0; q[0] = 0; }
static void pump(void)
{
    MSG m;
    int i;
    for (i = 0; i < 80 && PeekMessage(&m, 0, 0, 0, PM_REMOVE); i++) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}

static int nca;                         /* WM_NCACTIVATE mitschreiben    */
static int mis, dis;
LRESULT CALLBACK __export GapProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static char t[80];
    if (nca && m == WM_NCACTIVATE) {
        wsprintf(t, "%s:NCA%d", (LPSTR)(h == hw ? "1" : "2"), w);
        q_add(t);
    }
    if (m == WM_MEASUREITEM) {
        MEASUREITEMSTRUCT FAR *p = (MEASUREITEMSTRUCT FAR *)l;
        wsprintf(t, "M%d,%d,%u,%d,%d,%lX", p->CtlType, p->CtlID, p->itemID,
                 p->itemWidth, p->itemHeight, p->itemData);
        if (mis++ < 6)
            q_add(t);
        p->itemWidth = 40 + (p->itemID & 7) * 10;
        p->itemHeight = 20 + (p->itemID & 7) * 2;
        return TRUE;
    }
    if (m == WM_DRAWITEM) {
        DRAWITEMSTRUCT FAR *p = (DRAWITEMSTRUCT FAR *)l;
        char k[40];
        wsprintf(t, "%d,%d,a%X,s%X,%s,%d,%d,%lX", p->CtlType, p->CtlID, p->itemAction,
                 p->itemState, (LPSTR)((HMENU)p->hwndItem == hod ? "M" : "?"),
                 p->rcItem.right - p->rcItem.left, p->rcItem.bottom - p->rcItem.top, p->itemData);
        wsprintf(k, "Draw.%u", p->itemID);
        if (dis++ < 6) {
            lg_raw(k, t);
            wsprintf(k, "Draw.%u.lage", p->itemID);
            wsprintf(t, "%d,%d", p->rcItem.left, p->rcItem.top);
            lg_raw(k, t);
            wsprintf(k, "Draw.%u.farbe", p->itemID);
            wsprintf(t, "%lX,%lX", GetTextColor(p->hDC), GetBkColor(p->hDC));
            lg_raw(k, t);
        }
        return TRUE;
    }
    if (m == WM_TIMER && w == 7) {
        HWND mw = FindWindow("#32768", 0);
        KillTimer(h, 7);
        tick++;
        if (mw) {
            RECT r;
            GetWindowRect(mw, &r);
            wsprintf(t, "%d,%d", r.right - r.left, r.bottom - r.top);
            lg_raw("Menue.groesse", t);
        } else
            lg_raw("Menue.groesse", "?");
        SendMessage(h, WM_CANCELMODE, 0, 0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

/* ---- KERNEL --------------------------------------------------------- */
static void t_path(void)
{
    static char p[144];
    int f, n;
    lg_group("KERNEL.Pfad");
    lg_dir(p, "R_GAP.TMP");
    f = _lcreat(p, 0);
    _lwrite(f, "Hallo", 5);
    _lclose(f);
    f = OpenPathName(p, OF_READ);
    lg_yes("open", f != -1);
    if (f != -1) {
        s[0] = 0;
        n = _lread(f, s, 20);
        s[n > 0 ? n : 0] = 0;
        lg_num("read", n);
        lg_str("text", s);
        _lclose(f);
    }
    lg_yes("delete", DeletePathName(p) != -1);
    lg_num("open.fehlt", OpenPathName(p, OF_READ));
    lg_num("delete.fehlt", DeletePathName(p));
}

/* ---- TOOLHELP ------------------------------------------------------- */
static void t_class(void)
{
    static CLASSENTRY c;
    int ok, n = 0, mine = 0, inst_ok = 0;
    lg_group("TOOLHELP.Klassen");
    lg_num("sizeof", sizeof(c));
    c.dwSize = 1;
    lg_num("falsche_groesse", ClassFirst(&c));
    c.dwSize = sizeof(c);
    for (ok = ClassFirst(&c); ok && n < 500; ok = ClassNext(&c)) {
        n++;
        if (!lstrcmpi(c.szClassName, "GapTest")) {
            mine++;
            inst_ok = c.hInst == GetModuleHandle("R_GAP") || (HINSTANCE)c.hInst == inst;
        }
        if (!lstrcmpi(c.szClassName, "Button"))
            lg_yes("button", 1);
        if (!lstrcmpi(c.szClassName, "ListBox"))
            lg_yes("listbox", 1);
    }
    lg_num("eigene", mine);
    lg_yes("eigene.modul", inst_ok);
    lg_env("anzahl", n);
}

/* ---- SHELL: Ziehen -------------------------------------------------- */
#ifndef WM_DROPOBJECT
#define WM_DROPOBJECT 0x022A
#define WM_QUERYDROPOBJECT 0x022B
#endif
static void t_drop(void)
{
    static const char names[] = "C:\\EINS.TXT\0C:\\ORDNER\\ZWEI.DAT\0";
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT | GMEM_DDESHARE, 8 + sizeof(names));
    WORD FAR *p = (WORD FAR *)GlobalLock(h);
    LPSTR d;
    POINT pt;
    unsigned i;
    struct { HWND src, sink; WORD fmt; DWORD data; POINT pt; DWORD ci; } ds;
    lg_group("SHELL.Drop");
    p[0] = 8; p[1] = 12; p[2] = 34; p[3] = 1;
    d = (LPSTR)(p + 4);
    for (i = 0; i < sizeof(names); i++)
        d[i] = names[i];
    GlobalUnlock(h);
    lg_num("anzahl", DragQueryFile(h, 0xFFFF, 0, 0));
    lstrcpy(s, "?");
    lg_num("0.laenge", DragQueryFile(h, 0, 0, 0));
    lg_num("0.rc", DragQueryFile(h, 0, s, 100));
    lg_str("0", s);
    lg_num("1.rc", DragQueryFile(h, 1, s, 100));
    lg_str("1", s);
    lstrcpy(s, "?????????");
    lg_num("1.kurz.rc", DragQueryFile(h, 1, s, 5));
    lg_str("1.kurz", s);
    lstrcpy(s, "?");
    lg_num("2.rc", DragQueryFile(h, 2, s, 100));
    lg_str("2", s);
    pt.x = pt.y = 0;
    lg_num("punkt.rc", DragQueryPoint(h, &pt));
    wsprintf(s, "%d,%d", pt.x, pt.y);
    lg_raw("punkt", s);
    p = (WORD FAR *)GlobalLock(h);
    p[3] = 0;
    GlobalUnlock(h);
    lg_num("punkt.innen", DragQueryPoint(h, &pt));
    DragFinish(h);
    lg_yes("frei", GlobalSize(h) == 0);
    lg_hex("exstyle.vorher", GetWindowLong(hw, GWL_EXSTYLE));
    ds.src = hw2; ds.sink = hw; ds.fmt = 0x8001; ds.data = 0; ds.pt.x = 5; ds.pt.y = 5; ds.ci = 0;
    lg_hex("query.aus", DefWindowProc(hw, WM_QUERYDROPOBJECT, 0, (LPARAM)(LPVOID)&ds));
    lg_hex("drop.aus", DefWindowProc(hw, WM_DROPOBJECT, 0, (LPARAM)(LPVOID)&ds));
    DragAcceptFiles(hw, TRUE);
    lg_hex("exstyle.an", GetWindowLong(hw, GWL_EXSTYLE));
    lg_hex("query.client", DefWindowProc(hw, WM_QUERYDROPOBJECT, 1, (LPARAM)(LPVOID)&ds));
    lg_hex("query.nc", DefWindowProc(hw, WM_QUERYDROPOBJECT, 0, (LPARAM)(LPVOID)&ds));
    lg_hex("drop", DefWindowProc(hw, WM_DROPOBJECT, 1, (LPARAM)(LPVOID)&ds));
    ds.fmt = 0x8002;
    lg_hex("query.fmt2", DefWindowProc(hw, WM_QUERYDROPOBJECT, 1, (LPARAM)(LPVOID)&ds));
    DragAcceptFiles(hw, FALSE);
    lg_hex("exstyle.aus", GetWindowLong(hw, GWL_EXSTYLE));
}

/* ---- USER: Fenster -------------------------------------------------- */
static void t_win(void)
{
    RECT r, c;
    POINT p;
    HWND o;
    lg_group("USER.Fenster");
    SetActiveWindow(hw);
    pump();
    nca = 1;
    lg_num("flash.aktiv", FlashWindow(hw, TRUE) != 0);
    q_log("flash.aktiv.folge");
    lg_num("flash.aktiv2", FlashWindow(hw, TRUE) != 0);
    q_log("flash.aktiv2.folge");
    lg_num("flash.aktiv.aus", FlashWindow(hw, FALSE) != 0);
    q_log("flash.aktiv.aus.folge");
    lg_num("flash.inaktiv", FlashWindow(hw2, TRUE) != 0);
    q_log("flash.inaktiv.folge");
    lg_num("flash.inaktiv2", FlashWindow(hw2, TRUE) != 0);
    q_log("flash.inaktiv2.folge");
    lg_num("flash.inaktiv.aus", FlashWindow(hw2, FALSE) != 0);
    q_log("flash.inaktiv.aus.folge");
    nca = 0;

    GetClipCursor(&r);
    lg_yes("clip.vorgabe", !r.left && !r.top && r.right == GetSystemMetrics(SM_CXSCREEN) &&
           r.bottom == GetSystemMetrics(SM_CYSCREEN));
    SetRect(&c, 100, 110, 200, 220);
    ClipCursor(&c);
    GetClipCursor(&r);
    lg_rect("clip", &r);
    SetCursorPos(10, 10);
    GetCursorPos(&p);
    wsprintf(s, "%d,%d", p.x, p.y);
    lg_raw("clip.linksoben", s);
    SetCursorPos(400, 400);
    GetCursorPos(&p);
    wsprintf(s, "%d,%d", p.x, p.y);
    lg_raw("clip.rechtsunten", s);
    SetRect(&c, -50, 300, 5000, 5000);
    ClipCursor(&c);
    GetClipCursor(&r);
    if (r.right == GetSystemMetrics(SM_CXSCREEN)) r.right = 9999;
    if (r.bottom == GetSystemMetrics(SM_CYSCREEN)) r.bottom = 9999;
    lg_rect("clip.rand", &r);
    ClipCursor(0);
    GetClipCursor(&r);
    lg_yes("clip.aus", !r.left && r.right == GetSystemMetrics(SM_CXSCREEN));

    lg_yes("sysmodal.vorher", GetSysModalWindow() == 0);
    o = SetSysModalWindow(hw);
    lg_yes("sysmodal.alt", o == 0);
    lg_yes("sysmodal", GetSysModalWindow() == hw);
    o = SetSysModalWindow(0);
    lg_yes("sysmodal.zurueck", o == hw);
    lg_yes("sysmodal.danach", GetSysModalWindow() == 0);

    pump();
    lg_num("inputstate", GetInputState());
    lg_num("extrainfo", GetMessageExtraInfo());
    lg_num("lock", LockWindowUpdate(hw));
    lg_num("lock.zweites", LockWindowUpdate(hw2));
    lg_num("lock.aus", LockWindowUpdate(0));
    lg_num("lock.aus2", LockWindowUpdate(0));
    lg_num("lockinput", LockInput(0, hw, TRUE));
    lg_num("lockinput.aus", LockInput(0, 0, FALSE));

    lg_num("sb.ohne", EnableScrollBar(hw2, SB_VERT, ESB_DISABLE_BOTH));
    lg_num("sb.aus", EnableScrollBar(hw, SB_VERT, ESB_DISABLE_BOTH));
    lg_num("sb.aus2", EnableScrollBar(hw, SB_VERT, ESB_DISABLE_BOTH));
    lg_num("sb.oben", EnableScrollBar(hw, SB_VERT, ESB_DISABLE_UP));
    lg_num("sb.beide", EnableScrollBar(hw, SB_BOTH, ESB_ENABLE_BOTH));
    lg_num("sb.beide2", EnableScrollBar(hw, SB_BOTH, ESB_ENABLE_BOTH));
    lg_num("querysend", QuerySendMessage(0, 0, 0, 0));
}

/* ---- USER: Menues --------------------------------------------------- */
static void t_menu(void)
{
    HMENU m = CreateMenu(), p = CreatePopupMenu();
    HBITMAP b1 = CreateBitmap(8, 8, 1, 1, 0), b2 = CreateBitmap(8, 8, 1, 1, 0);
    HBITMAP bb = CreateBitmap(50, 24, 1, 1, 0);
    DWORD d;
    lg_group("USER.Menue");
    AppendMenu(p, MF_STRING, 101, "Eins");
    AppendMenu(p, MF_STRING | MF_MENUBREAK, 102, "Zwei");
    AppendMenu(p, MF_STRING | MF_MENUBARBREAK, 103, "Drei");
    AppendMenu(p, MF_OWNERDRAW, 104, (LPCSTR)0x12345678L);
    AppendMenu(p, MF_BITMAP, 105, (LPCSTR)(DWORD)(WORD)bb);
    AppendMenu(m, MF_POPUP, (UINT)p, "Test");
    AppendMenu(m, MF_STRING, 110, "Befehl");
    SetMenu(hw, m);
    lg_num("hilite", HiliteMenuItem(hw, m, 110, MF_BYCOMMAND | MF_HILITE));
    lg_hex("hilite.state", GetMenuState(m, 110, MF_BYCOMMAND));
    lg_num("hilite.nochmal", HiliteMenuItem(hw, m, 110, MF_BYCOMMAND | MF_HILITE));
    lg_num("unhilite", HiliteMenuItem(hw, m, 1, MF_BYPOSITION | MF_UNHILITE));
    lg_hex("unhilite.state", GetMenuState(m, 110, MF_BYCOMMAND));
    lg_num("hilite.fehlt", HiliteMenuItem(hw, m, 999, MF_BYCOMMAND | MF_HILITE));
    lg_hex("break", GetMenuState(p, 102, MF_BYCOMMAND));
    lg_hex("barbreak", GetMenuState(p, 103, MF_BYCOMMAND));
    lg_hex("ownerdraw", GetMenuState(p, 104, MF_BYCOMMAND));
    lg_hex("bitmap", GetMenuState(p, 105, MF_BYCOMMAND));
    lstrcpy(s, "?");
    lg_num("od.string", GetMenuString(p, 104, s, 20, MF_BYCOMMAND));
    lg_num("bm.string", GetMenuString(p, 105, s, 20, MF_BYCOMMAND));
    d = GetMenuCheckMarkDimensions();
    lg_env("haken.b", LOWORD(d));
    lg_env("haken.h", HIWORD(d));
    lg_num("bitmaps", SetMenuItemBitmaps(p, 101, MF_BYCOMMAND, b1, b2));
    lg_num("bitmaps.fehlt", SetMenuItemBitmaps(p, 999, MF_BYCOMMAND, b1, b2));
    lg_num("bitmaps.aus", SetMenuItemBitmaps(p, 101, MF_BYCOMMAND, 0, 0));
    SetMenu(hw, 0);
    DestroyMenu(m);

    /* selbst gezeichnet, zwei Spalten */
    hod = CreatePopupMenu();
    AppendMenu(hod, MF_OWNERDRAW, 1, (LPCSTR)0x11110001L);
    AppendMenu(hod, MF_OWNERDRAW | MF_CHECKED, 2, (LPCSTR)0x22220002L);
    AppendMenu(hod, MF_OWNERDRAW | MF_GRAYED, 3, (LPCSTR)0x33330003L);
    AppendMenu(hod, MF_OWNERDRAW | MF_MENUBREAK, 4, (LPCSTR)0x44440004L);
    AppendMenu(hod, MF_OWNERDRAW, 5, (LPCSTR)0x55550005L);
    SetTimer(hw, 7, 400, 0);
    mis = dis = 0;
    lg_num("track", TrackPopupMenu(hod, 0, 50, 60, 0, hw, 0));
    q_log("measure");
    lg_num("draw.anzahl", dis);
    lg_num("tick", tick);
    /* zweites Mal: wird neu gemessen? */
    SetTimer(hw, 7, 400, 0);
    mis = 0;
    dis = 100;
    TrackPopupMenu(hod, 0, 50, 60, 0, hw, 0);
    qn = 0;
    lg_num("measure.zweitesmal", mis);
    DestroyMenu(hod);
    /* Bitmap-Eintraege: Groesse der Bitmaps, Trenner */
    hod = CreatePopupMenu();
    AppendMenu(hod, MF_BITMAP, 1, (LPCSTR)(DWORD)(WORD)bb);
    AppendMenu(hod, MF_BITMAP, 2, (LPCSTR)(DWORD)(WORD)bb);
    SetTimer(hw, 7, 400, 0);
    TrackPopupMenu(hod, 0, 50, 60, 0, hw, 0);
    DestroyMenu(hod);
    hod = CreatePopupMenu();
    AppendMenu(hod, MF_BITMAP, 1, (LPCSTR)(DWORD)(WORD)bb);
    AppendMenu(hod, MF_BITMAP | MF_MENUBARBREAK, 2, (LPCSTR)(DWORD)(WORD)bb);
    SetTimer(hw, 7, 400, 0);
    TrackPopupMenu(hod, 0, 50, 60, 0, hw, 0);
    DestroyMenu(hod);
    DeleteObject(b1);
    DeleteObject(b2);
    DeleteObject(bb);
}

/* ---- COMM ----------------------------------------------------------- */
static void t_comm(void)
{
    int c;
    static DCB d;
    lg_group("USER.Seriell");
    c = OpenComm("COM1", 128, 128);
    lg_yes("open", c >= 0);
    if (c < 0)
        return;
    GetCommState(c, &d);
    lg_num("setdtr", EscapeCommFunction(c, SETDTR));
    lg_num("clrdtr", EscapeCommFunction(c, CLRDTR));
    lg_num("setrts", EscapeCommFunction(c, SETRTS));
    lg_num("clrrts", EscapeCommFunction(c, CLRRTS));
    lg_num("setxoff", EscapeCommFunction(c, SETXOFF));
    lg_num("setxon", EscapeCommFunction(c, SETXON));
    lg_num("maxlpt", EscapeCommFunction(c, GETMAXLPT));
    lg_env("maxcom", EscapeCommFunction(c, GETMAXCOM));
    lg_num("irq", EscapeCommFunction(c, GETBASEIRQ));
    lg_num("falsch", EscapeCommFunction(c, 77));
    lg_num("break", SetCommBreak(c));
    lg_num("break.aus", ClearCommBreak(c));
    CloseComm(c);
    lg_num("zu", EscapeCommFunction(c, SETDTR));
}

/* ---- WNet ----------------------------------------------------------- */
static void t_net(void)
{
    UINT n = 100;
    lg_group("USER.Netz");
    lstrcpy(s, "?");
    lg_num("get.C", WNetGetConnection("C:", s, &n));
    lg_num("get.C.n", n);
    lg_str("get.C.name", s);
    lg_num("get.X", WNetGetConnection("X:", s, &n));
    lg_num("cancel.X", WNetCancelConnection("X:", FALSE));
    lg_hex("caps.spec", WNetGetCaps(1));
    lg_hex("caps.driver", WNetGetCaps(3));
    lg_hex("caps.net", WNetGetCaps(2));
    lg_hex("caps.user", WNetGetCaps(4));
    lg_hex("caps.conn", WNetGetCaps(6));
    lg_hex("caps.print", WNetGetCaps(7));
    lg_hex("caps.dialog", WNetGetCaps(8));
    lg_hex("caps.admin", WNetGetCaps(9));
    lg_hex("caps.error", WNetGetCaps(10));
}

/* ---- GDI: Schriften ------------------------------------------------- */
static DWORD sum(const BYTE FAR *p, WORD n)
{
    DWORD c = 0x12345678UL;
    while (n--) {
        c = (c << 1) | (c >> 31);
        c ^= *p++;
    }
    return c;
}
static HFONT mk(int h, int bold, int ital)
{
    return CreateFont(h, 0, 0, 0, bold ? 700 : 400, (BYTE)ital, 0, 0, ANSI_CHARSET,
                      OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, PROOF_QUALITY, 0, "Arial");
}
static void lg4(LPCSTR k, long a, long b, long c, long d)
{
    wsprintf(s, "%ld,%ld,%ld,%ld", a, b, c, d);
    lg_raw(k, s);
}
#define TG(a,b,c,d) ((DWORD)(BYTE)(a) | (DWORD)(BYTE)(b) << 8 | (DWORD)(BYTE)(c) << 16 | (DWORD)(BYTE)(d) << 24)
static void t_font1(HDC dc, int h, int bold, int ital, LPCSTR pre)
{
    HFONT f = mk(h, bold, ital), o = SelectObject(dc, f);
    static char g[60];
    static OUTLINETEXTMETRIC tm;
    static KERNINGPAIR kp[8];
    static ABC ab[4];
    static GLYPHMETRICS gm;
    static MAT2 mt;
    static const BYTE chs[] = { 'A', 'g', 0xC4, ' ', 'W' };
    DWORD n;
    HGLOBAL hg;
    BYTE FAR *bp;
    OUTLINETEXTMETRIC FAR *ot;
    int i;
    char k[24];
    wsprintf(g, "GDI.TT.%s", pre);
    lg_group(g);
    GetTextFace(dc, sizeof(s), s);
    lg_str("face", s);
    GetTextMetrics(dc, &tm.otmTextMetrics);
    lg_yes("tt", tm.otmTextMetrics.tmPitchAndFamily & 4);
    if (!(tm.otmTextMetrics.tmPitchAndFamily & 4))
        goto end;
    n = GetOutlineTextMetrics(dc, 0, 0);
    lg_num("otm.size", n);
    hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n + 64);
    ot = (OUTLINETEXTMETRIC FAR *)GlobalLock(hg);
    lg_num("otm.rc", GetOutlineTextMetrics(dc, (UINT)n, ot));
    lg_num("otmSize", ot->otmSize);
    lg_bytes("panose", (BYTE FAR *)&ot->otmPanoseNumber, 10);
    lg_hex("fsSelection", ot->otmfsSelection);
    lg_hex("fsType", ot->otmfsType);
    lg4("caret", ot->otmsCharSlopeRise, ot->otmsCharSlopeRun, ot->otmItalicAngle, ot->otmEMSquare);
    lg4("hhea", ot->otmAscent, ot->otmDescent, ot->otmLineGap, 0);
    lg4("cap", ot->otmsCapEmHeight, ot->otmsXHeight, ot->otmMacAscent, ot->otmMacDescent);
    lg_num("macgap", ot->otmMacLineGap);
    lg_num("minppem", ot->otmusMinimumPPEM);
    lg_rect("fontbox", &ot->otmrcFontBox);
    lg4("sub", ot->otmptSubscriptSize.x, ot->otmptSubscriptSize.y, ot->otmptSubscriptOffset.x, ot->otmptSubscriptOffset.y);
    lg4("super", ot->otmptSuperscriptSize.x, ot->otmptSuperscriptSize.y, ot->otmptSuperscriptOffset.x, ot->otmptSuperscriptOffset.y);
    lg4("strich", ot->otmsStrikeoutSize, ot->otmsStrikeoutPosition, ot->otmsUnderscoreSize, ot->otmsUnderscorePosition);
    lg4("offs", (WORD)ot->otmpFamilyName, (WORD)ot->otmpFaceName, (WORD)ot->otmpStyleName, (WORD)ot->otmpFullName);
    lg_str("family", (LPSTR)ot + (WORD)ot->otmpFamilyName);
    lg_str("facename", (LPSTR)ot + (WORD)ot->otmpFaceName);
    lg_str("style", (LPSTR)ot + (WORD)ot->otmpStyleName);
    lg_str("full", (LPSTR)ot + (WORD)ot->otmpFullName);
    lg4("tm", ot->otmTextMetrics.tmHeight, ot->otmTextMetrics.tmAscent, ot->otmTextMetrics.tmDescent, ot->otmTextMetrics.tmInternalLeading);
    lg_num("otm.kurz", GetOutlineTextMetrics(dc, 40, ot));
    GlobalUnlock(hg);
    GlobalFree(hg);

    i = GetKerningPairs(dc, 0, 0);
    lg_num("kern.n", i);
    lg_num("kern.rc", GetKerningPairs(dc, 8, kp));
    for (i = 0; i < 8; i++)
        wsprintf(s + i * 11, "%02X%02X:%4d, ", kp[i].wFirst, kp[i].wSecond, kp[i].iKernAmount);
    lg_raw("kern", s);
    GetCharABCWidths(dc, 'f', 'i', ab);
    for (i = 0; i < 4; i++) {
        wsprintf(k, "abc.%c", 'f' + i);
        lg4(k, ab[i].abcA, ab[i].abcB, ab[i].abcC, 0);
    }
    GetCharABCWidths(dc, ' ', ' ', ab);
    lg4("abc.leer", ab[0].abcA, ab[0].abcB, ab[0].abcC, 0);
    GetCharABCWidths(dc, 'A', 'A', ab);
    lg4("abc.A", ab[0].abcA, ab[0].abcB, ab[0].abcC, 0);
    GetCharABCWidths(dc, 'j', 'j', ab);
    lg4("abc.j", ab[0].abcA, ab[0].abcB, ab[0].abcC, 0);
    mt.eM11.value = mt.eM22.value = 1;
    for (i = 0; i < (int)sizeof(chs); i++) {
        wsprintf(k, "gm.%02X", chs[i]);
        n = GetGlyphOutline(dc, chs[i], GGO_METRICS, &gm, 0, 0, &mt);
        wsprintf(s, "%ld,%u,%u,%d,%d,%d,%d", n, gm.gmBlackBoxX, gm.gmBlackBoxY,
                 gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y, gm.gmCellIncX, gm.gmCellIncY);
        lg_raw(k, s);
        n = GetGlyphOutline(dc, chs[i], GGO_BITMAP, &gm, 0, 0, &mt);
        wsprintf(k, "gb.%02X.size", chs[i]);
        lg_num(k, n);
        if ((long)n > 0 && (hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n)) != 0) {
            bp = (BYTE FAR *)GlobalLock(hg);
            GetGlyphOutline(dc, chs[i], GGO_BITMAP, &gm, n, bp, &mt);
            wsprintf(k, "gb.%02X.sum", chs[i]);
            lg_hex(k, sum(bp, (WORD)n));
            wsprintf(k, "gb.%02X.hex", chs[i]);
            lg_bytes(k, bp, n > 48 ? 48 : (int)n);
            GlobalUnlock(hg);
            GlobalFree(hg);
        }
        n = GetGlyphOutline(dc, chs[i], GGO_NATIVE, &gm, 0, 0, &mt);
        wsprintf(k, "gn.%02X.size", chs[i]);
        lg_num(k, n);
        if ((long)n > 0 && (hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n)) != 0) {
            int j;
            bp = (BYTE FAR *)GlobalLock(hg);
            GetGlyphOutline(dc, chs[i], GGO_NATIVE, &gm, n, bp, &mt);
            /* je Kontur: Laenge, Anfang in ganzen Punkten, Art und Zahl
               der Stuecke - Form der Antwort, nicht der Umriss selbst */
            for (j = 0; j < (int)n; ) {
                int e = j + *(int FAR *)(bp + j), q = j + 16, l;
                l = wsprintf(s, "%d,%d,%d:", e - j,
                             *(int FAR *)(bp + j + 10) + (*(WORD FAR *)(bp + j + 8) >> 15),
                             *(int FAR *)(bp + j + 14) + (*(WORD FAR *)(bp + j + 12) >> 15));
                while (q < e && l < 200) {
                    l += wsprintf(s + l, " %d/%d", *(int FAR *)(bp + q), *(int FAR *)(bp + q + 2));
                    q += 4 + 8 * *(int FAR *)(bp + q + 2);
                }
                wsprintf(k, "gn.%02X.k%d", chs[i], j);
                lg_raw(k, s);
                if (e <= j)
                    break;
                j = e;
            }
            GlobalUnlock(hg);
            GlobalFree(hg);
        }
    }
    n = GetFontData(dc, 0, 0, 0, 0);
    lg_num("fd.datei", n);
    n = GetFontData(dc, TG('h','e','a','d'), 0, 0, 0);
    lg_num("fd.head", n);
    lg_num("fd.head.rc", GetFontData(dc, TG('h','e','a','d'), 0, s, 54));
    lg_bytes("fd.head.b", s, 54);
    lg_num("fd.teil", GetFontData(dc, TG('h','e','a','d'), 50, s, 54));
    lg_num("fd.fehlt", GetFontData(dc, TG('Z','Z','Z','Z'), 0, s, 54));
    lg_num("fd.dir.rc", GetFontData(dc, 0, 0, s, 12));
    lg_bytes("fd.dir", s, 12);
end:
    SelectObject(dc, o);
    DeleteObject(f);
}
static void t_font(void)
{
    HDC dc = GetDC(hw);
    static GLYPHMETRICS gm;
    static MAT2 mt;
    SIZE z;
    HBITMAP b;
    HFONT f;
    DWORD n;
    /* die Sollwerte gelten fuer Arial; ohne sie (AT Sans springt ein)
       laesst w16cmp.py die Gruppe aus */
    f = SelectObject(dc, mk(-40, 0, 0));
    s[0] = 0;
    n = GetFontData(dc, TG('k','e','r','n'), 0, 0, 0);
    DeleteObject(SelectObject(dc, f));
    if ((long)n <= 0) {
        lg_group("env");
        lg_raw("fehlt", "GDI.TT.*");
        goto rest;
    }
    t_font1(dc, -40, 0, 0, "40");
    t_font1(dc, 24, 1, 0, "24b");
    t_font1(dc, -13, 0, 1, "13i");
    lg_group("GDI.TT.matrix");
    f = SelectObject(dc, mk(-40, 0, 0));
    mt.eM11.value = 2;
    mt.eM22.value = 1;
    n = GetGlyphOutline(dc, 'A', GGO_METRICS, &gm, 0, 0, &mt);
    wsprintf(s, "%ld,%u,%u,%d,%d,%d,%d", n, gm.gmBlackBoxX, gm.gmBlackBoxY,
             gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y, gm.gmCellIncX, gm.gmCellIncY);
    lg_raw("breit", s);
    mt.eM11.value = 0; mt.eM22.value = 0;
    mt.eM12.value = 1; mt.eM21.value = -1;
    n = GetGlyphOutline(dc, 'A', GGO_METRICS, &gm, 0, 0, &mt);
    wsprintf(s, "%ld,%u,%u,%d,%d,%d,%d", n, gm.gmBlackBoxX, gm.gmBlackBoxY,
             gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y, gm.gmCellIncX, gm.gmCellIncY);
    lg_raw("gedreht", s);
    DeleteObject(SelectObject(dc, f));

rest:
    lg_group("GDI.Rest");
    f = SelectObject(dc, GetStockObject(SYSTEM_FONT));
    lg_num("sys.otm", GetOutlineTextMetrics(dc, 0, 0));
    lg_num("sys.kern", GetKerningPairs(dc, 0, 0));
    lg_num("sys.fd", GetFontData(dc, 0, 0, 0, 0));
    lg_num("sys.gm", GetGlyphOutline(dc, 'A', GGO_METRICS, &gm, 0, 0, &mt));
    SelectObject(dc, f);
    lg_num("mapper", SetMapperFlags(dc, 1));
    lg_num("mapper2", SetMapperFlags(dc, 0));
    lg_num("mapper3", SetMapperFlags(dc, 0));
    b = CreateBitmap(8, 8, 1, 1, 0);
    lg_hex("dim", GetBitmapDimension(b));
    lg_hex("dim.set", SetBitmapDimension(b, 120, 340));
    lg_hex("dim.get", GetBitmapDimension(b));
    lg_num("dimex.set", SetBitmapDimensionEx(b, 5, 6, &z));
    wsprintf(s, "%d,%d", z.cx, z.cy);
    lg_raw("dimex.alt", s);
    lg_num("dimex.get", GetBitmapDimensionEx(b, &z));
    wsprintf(s, "%d,%d", z.cx, z.cy);
    lg_raw("dimex", s);
    DeleteObject(b);
    lg_num("updatecolors", UpdateColors(dc));
    ReleaseDC(hw, dc);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    (void)prev; (void)show;
    inst = hi;
    wc.style = 0;
    wc.lpfnWndProc = (WNDPROC)GapProc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = 0;
    wc.lpszClassName = "GapTest";
    RegisterClass(&wc);
    SetErrorMode(0x8001);
    lg_open(hi, "R_GAP");
    hw2 = CreateWindow("GapTest", "Zwei", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 60, 200, 150, 0, 0, hi, 0);
    hw = CreateWindow("GapTest", "Eins", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL,
                      40, 40, 240, 200, 0, 0, hi, 0);
    SetScrollRange(hw, SB_VERT, 0, 100, TRUE);
    SetScrollRange(hw, SB_HORZ, 0, 100, TRUE);
    pump();
    t_path();
    t_class();
    t_drop();
    t_win();
    t_menu();
    t_font();
    t_net();
    t_comm();
    lg_note("Ende");
    lg_close();
    DestroyWindow(hw);
    DestroyWindow(hw2);
    if (cmd[0] == '/' && (cmd[1] == 'X' || cmd[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}
