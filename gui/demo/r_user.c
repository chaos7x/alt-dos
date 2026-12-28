/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_USER.EXE (docs/WIN16-TEST.md, Teil B):
 * USER und KEYBOARD - Rechtecke, Zeichenketten (Ansi*, wsprintf),
 * Klassen, Fenster, Eigenschaften, Nachrichten, Menues, Zwischenablage,
 * Meldungen von Edit-Feldern, Tasten. Noch ohne Nachrichtenfolgen (Stufe 3). Schreibt R_USER.LOG
 * neben die EXE. Randfaelle teils nach den Wine-Tests
 * (dlls/user32/tests/win.c, class.c, clipboard.c, menu.c, wsprintf.c,
 * LGPL) ausgewaehlt, Code eigen.
 */
#include "w16log.h"

static char b[256];
static HINSTANCE inst;
static WORD lastmsg;
static WPARAM lastw;

LRESULT CALLBACK RProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 5) {
        lastmsg = m;
        lastw = w;
        return 0x1234;
    }
    return DefWindowProc(h, m, w, l);
}

static void t_rect(void)
{
    RECT a, c, d;
    POINT p;
    lg_group("USER.Rect");
    SetRect(&a, 10, 10, 50, 40);
    SetRect(&c, 30, 20, 80, 60);
    lg_num("IntersectRect", IntersectRect(&d, &a, &c));
    lg_rect("IntersectRect.r", &d);
    SetRect(&c, 60, 60, 70, 70);
    lg_num("IntersectRect.leer", IntersectRect(&d, &a, &c));
    lg_rect("IntersectRect.leer.r", &d);
    lg_num("UnionRect", UnionRect(&d, &a, &c));
    lg_rect("UnionRect.r", &d);
    SetRectEmpty(&c);
    lg_num("UnionRect.mitleer", UnionRect(&d, &a, &c));
    lg_rect("UnionRect.mitleer.r", &d);
    SetRect(&c, 5, 5, 1, 1);
    lg_num("IsRectEmpty.gekippt", IsRectEmpty(&c));
    lg_num("IsRectEmpty.null", IsRectEmpty(&d) ? 1 : 0);
    CopyRect(&d, &a);
    OffsetRect(&d, -3, 7);
    lg_rect("OffsetRect", &d);
    InflateRect(&d, -30, 2);
    lg_rect("InflateRect.neg", &d);
    lg_num("EqualRect", EqualRect(&a, &a));
    p.x = 50; p.y = 20;
    lg_num("PtInRect.rechts", PtInRect(&a, p));
    p.x = 10; p.y = 10;
    lg_num("PtInRect.links", PtInRect(&a, p));
    p.x = 20; p.y = 40;
    lg_num("PtInRect.unten", PtInRect(&a, p));
}

/* Zeiger als CURSORICONINFO im Speicher: der Office-Manager liest so die
   Form von GetCursor() fuer seine Kurzhilfe */
static void t_curinfo(void)
{
    static BYTE ab[128], xb[128];
    HCURSOR c;
    WORD FAR *p;
    int i;
    for (i = 0; i < 128; i++) { ab[i] = (BYTE)i; xb[i] = (BYTE)(0x80 + i); }
    lg_group("USER.Cursor");
    c = CreateCursor(inst, 3, 5, 32, 32, ab, xb);
    p = (WORD FAR *)LockResource(c);
    lg_yes("CurInfo.lock", p != NULL);
    if (p) {
        lg_num("CurInfo.hotx", p[0]); lg_num("CurInfo.hoty", p[1]);
        lg_num("CurInfo.breite", p[2]); lg_num("CurInfo.hoehe", p[3]);
        lg_num("CurInfo.zeile", p[4]); lg_hex("CurInfo.ebenen", p[5]);
        lg_hex("CurInfo.and", p[6 + 10]); lg_hex("CurInfo.xor", p[6 + 64 + 10]);
        UnlockResource(c);
    }
    DestroyCursor(c);
    p = (WORD FAR *)LockResource(LoadCursor(0, IDC_ARROW));
    if (p) {
        lg_num("CurInfo.pfeil.breite", p[2]); lg_num("CurInfo.pfeil.hoehe", p[3]);
        lg_num("CurInfo.pfeil.zeile", p[4]); lg_hex("CurInfo.pfeil.ebenen", p[5]);
    }
}

/* Symbole: LoadIcon liefert fuer dieselbe Ressource dasselbe Handle, viele
   Symbole zugleich (PowerPoint neben einem vollen Programm-Manager hatte
   in AT-DOS nur noch weisse Standardfenster, 24.12.2026) */
static void t_icon(void)
{
    static BYTE ab[128], xb[128];
    static HICON v[120];
    HICON a, c;
    HDC dc;
    int i, n = 0, ok = 0;
    lg_group("USER.Icon");
    a = LoadIcon(inst, MAKEINTRESOURCE(10));
    lg_yes("LoadIcon.da", a != 0);
    lg_yes("LoadIcon.gleich", a == LoadIcon(inst, MAKEINTRESOURCE(10)));
    lg_yes("LoadIcon.andere", a == LoadIcon(inst, MAKEINTRESOURCE(20)));
    lg_yes("LoadIcon.System.gleich",
           LoadIcon(0, IDI_APPLICATION) == LoadIcon(0, IDI_APPLICATION));
    dc = GetDC(0);
    lg_yes("DestroyIcon.rueck", DestroyIcon(a));
    c = LoadIcon(inst, MAKEINTRESOURCE(10));
    lg_yes("DestroyIcon.neu", c != 0);
    lg_yes("DestroyIcon.neu.zeichnen", DrawIcon(dc, 0, 0, c));
    for (i = 0; i < 128; i++) { ab[i] = 0xFF; xb[i] = 0; }
    for (i = 0; i < 120; i++)
        if ((v[i] = CreateIcon(inst, 32, 32, 1, 1, (LPSTR)ab, (LPSTR)xb)) != 0)
            n++;
    lg_num("Viele.CreateIcon", n);
    for (i = 0; i < 120; i++)
        if (v[i] && DrawIcon(dc, 0, 0, v[i]))
            ok++;
    lg_num("Viele.DrawIcon", ok);
    c = LoadIcon(inst, MAKEINTRESOURCE(20));
    lg_yes("Viele.LoadIcon.eigen", c != 0 && c != LoadIcon(0, IDI_APPLICATION));
    ReleaseDC(0, dc);
    for (i = 0, ok = 0; i < 120; i++)
        if (v[i] && DestroyIcon(v[i]))
            ok++;
    lg_num("Viele.DestroyIcon", ok);
}

static void t_str(void)
{
    static char s[40];
    lg_group("USER.Str");
    lstrcpy(s, "aBc\xE4\xF6\xFC\xDF");
    AnsiUpper(s);
    lg_str("AnsiUpper", s);
    AnsiLower(s);
    lg_str("AnsiLower", s);
    lg_hex("AnsiUpper.char", (DWORD)AnsiUpper((LPSTR)MAKELP(0, 0xE4)));
    lg_num("lstrcmp.aB", lstrcmp("a", "B") < 0 ? -1 : lstrcmp("a", "B") > 0 ? 1 : 0);
    lg_num("lstrcmp.Aa", lstrcmp("A", "a") < 0 ? -1 : lstrcmp("A", "a") > 0 ? 1 : 0);
    lg_num("lstrcmpi.Aa", lstrcmpi("A", "a"));
    lg_num("lstrcmp.umlaut", lstrcmp("\xE4", "b") < 0 ? -1 : 1);
    lg_num("lstrcmp.kurz", lstrcmp("ab", "abc") < 0 ? -1 : 1);
    lg_num("IsCharAlpha.ae", IsCharAlpha('\xE4'));
    lg_num("IsCharAlpha.1", IsCharAlpha('1'));
    lg_num("IsCharAlphaNumeric.1", IsCharAlphaNumeric('1'));
    lg_num("IsCharUpper.AE", IsCharUpper('\xC4'));
    lg_num("IsCharLower.ss", IsCharLower('\xDF'));
    lstrcpy(s, "\xE4\xF6\xFC\xC4\xDF\xE9\xA7");
    AnsiToOem(s, b);
    lg_bytes("AnsiToOem", (BYTE FAR *)b, 7);
    lstrcpy(s, "\x84\x94\x81\x8E\xE1\x82\x15");
    OemToAnsi(s, b);
    lg_bytes("OemToAnsi", (BYTE FAR *)b, 7);
    lstrcpy(s, "abc");
    lg_num("AnsiNext", AnsiNext(s) - (LPSTR)s);
    lg_num("AnsiNext.ende", AnsiNext(s + 3) - (LPSTR)s);
    lg_num("AnsiPrev.anfang", AnsiPrev(s, s) - (LPSTR)s);
    lg_group("USER.wsprintf");
    lg_num("len", wsprintf(b, "%d|%u|%x|%X|%ld|%lx|%s|%c", -5, 65535U, 0xABCU, 0xABCU, 70000L, 0x12345678L, (LPSTR)"zk", 'Q'));
    lg_str("mix", b);
    wsprintf(b, "%05d|%-5d|%5s|%-5s|%.2s|%#x|%+d", 42, 42, (LPSTR)"ab", (LPSTR)"ab", (LPSTR)"abcd", 255, 3);
    lg_str("breite", b);
    wsprintf(b, "%i|%li|%lu|%%|%hs|%08lX", -7, -70000L, 4000000000UL, (LPSTR)"h", 0xBEEFL);
    lg_str("sonst", b);
    /* wsprintf mit NULL-Zeiger: unter Windows 3.1 undefiniert (liest
       den Speicher an DS:0), daher kein Fall */
}

static void t_class(void)
{
    WNDCLASS wc;
    ATOM a;
    lg_group("USER.Class");
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = RProc;
    wc.cbClsExtra = 4;
    wc.cbWndExtra = 6;
    wc.hInstance = inst;
    wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "R_Klasse";
    a = RegisterClass(&wc);
    lg_yes("RegisterClass.C000+", a >= 0xC000);
    lg_num("RegisterClass.doppelt", RegisterClass(&wc));
    lg_yes("GetClassInfo.eigen", GetClassInfo(inst, "r_klasse", &wc));
    lg_num("GetClassInfo.cbWndExtra", wc.cbWndExtra);
    lg_num("GetClassInfo.cbClsExtra", wc.cbClsExtra);
    lg_hex("GetClassInfo.style", wc.style);
    lg_yes("GetClassInfo.BUTTON", GetClassInfo(0, "BUTTON", &wc));
    lg_hex("GetClassInfo.BUTTON.style", wc.style);
    lg_num("GetClassInfo.BUTTON.cbWndExtra", wc.cbWndExtra);
    lg_yes("GetClassInfo.EDIT", GetClassInfo(0, "Edit", &wc));
    lg_hex("GetClassInfo.EDIT.style", wc.style);
    lg_num("GetClassInfo.LISTBOX.cbWndExtra", GetClassInfo(0, "LISTBOX", &wc) ? wc.cbWndExtra : -1);
    lg_hex("GetClassInfo.LISTBOX.style", wc.style);
    lg_yes("GetClassInfo.fehlt", GetClassInfo(inst, "R_NIXDA", &wc));
    /* Systemklassen ueber ihr Atom (Graph AutoConvert aus Office 4.2c holt
       die Dialogklasse mit MAKEINTATOM(32770) = 8002h) */
    {
        static char nm[40];
        static char k[32];
        FARPROC dp;
        HWND hd;
        WORD i;
        lg_yes("GetClassInfo.DLG", GetClassInfo(0, "#32770", &wc));
        dp = (FARPROC)wc.lpfnWndProc;
        lg_num("GetClassInfo.DLG.cbWndExtra", wc.cbWndExtra);
        lg_hex("GetClassInfo.DLG.style", wc.style);
        for (i = 0x8000; i <= 0x8004; i++) {
            wsprintf(k, "GetClassInfo.Atom%X", i);
            lg_yes(k, GetClassInfo(0, MAKEINTATOM(i), &wc));
            if (i == 0x8002) {
                lg_yes("GetClassInfo.Atom8002.Proc", (FARPROC)wc.lpfnWndProc == dp);
                lg_num("GetClassInfo.Atom8002.cbWndExtra", wc.cbWndExtra);
            }
        }
        hd = CreateWindow(MAKEINTATOM(0x8002), "R_Dlg", WS_POPUP, 0, 0, 40, 30,
                          0, 0, inst, NULL);
        lg_yes("CreateWindow.Atom8002", hd != 0);
        nm[0] = 0;
        if (hd) {
            GetClassName(hd, nm, sizeof(nm));
            DestroyWindow(hd);
        }
        lg_str("CreateWindow.Atom8002.Klasse", nm);
    }
}

static void t_wnd(void)
{
    HWND w, c1, c2;
    RECT r;
    POINT p;
    int n;
    lg_group("USER.Wnd");
    w = CreateWindow("R_Klasse", "Titel", WS_OVERLAPPEDWINDOW, 10, 10, 200, 150,
                     0, 0, inst, NULL);
    lg_yes("CreateWindow", w != 0);
    GetWindowRect(w, &r);
    lg_rect("GetWindowRect", &r);
    lg_num("IsWindowVisible.neu", IsWindowVisible(w));
    lg_num("ShowWindow.1", ShowWindow(w, SW_SHOWNORMAL) ? 1 : 0);
    lg_num("ShowWindow.2", ShowWindow(w, SW_SHOWNORMAL) ? 1 : 0);
    lg_num("IsWindowVisible", IsWindowVisible(w));
    lg_hex("GetWindowLong.style", GetWindowLong(w, GWL_STYLE));
    lg_num("GetWindowTextLength", GetWindowTextLength(w));
    n = GetWindowText(w, b, 3);
    lg_num("GetWindowText.n3", n);
    lg_str("GetWindowText.n3text", b);
    SetWindowText(w, "Neu");
    GetWindowText(w, b, sizeof(b));
    lg_str("SetWindowText", b);
    lg_num("SendMessage.GETTEXTLENGTH", SendMessage(w, WM_GETTEXTLENGTH, 0, 0));
    SetWindowWord(w, 0, 0x1111);
    SetWindowWord(w, 2, 0x2222);
    lg_hex("SetWindowWord.rueck", SetWindowWord(w, 4, 0x3333));
    lg_hex("GetWindowLong.0", GetWindowLong(w, 0));
    lg_hex("GetWindowWord.4", GetWindowWord(w, 4));
    lg_hex("SetClassWord.rueck", SetClassWord(w, 0, 0x4444));
    lg_hex("GetClassWord.0", GetClassWord(w, 0));
    lg_num("GetClassWord.CBWNDEXTRA", GetClassWord(w, GCW_CBWNDEXTRA));
    lg_num("GetClassWord.CBCLSEXTRA", GetClassWord(w, GCW_CBCLSEXTRA));
    c1 = CreateWindow("BUTTON", "K1", WS_CHILD | WS_VISIBLE, 5, 6, 50, 20, w, (HMENU)101, inst, NULL);
    c2 = CreateWindow("STATIC", "K2", WS_CHILD, 60, 6, 50, 20, w, (HMENU)102, inst, NULL);
    lg_yes("GetParent", GetParent(c1) == w);
    lg_yes("IsChild", IsChild(w, c2));
    lg_num("GetWindowWord.ID", GetWindowWord(c1, GWW_ID));
    lg_num("GetDlgCtrlID", GetDlgCtrlID(c2));
    {                                   /* eigene Instanz, auch bei den  */
        HWND e = CreateWindow("EDIT", "", WS_CHILD, 0, 0, 9, 9, w, (HMENU)103, inst, NULL);
        lg_yes("GetWindowWord.HINSTANCE.EDIT",  /* Klassen des Systems   */
               (HINSTANCE)GetWindowWord(e, GWW_HINSTANCE) == inst);
        DestroyWindow(e);
    }
    lg_yes("GetDlgItem", GetDlgItem(w, 102) == c2);
    lg_yes("GW_CHILD.erstes", GetWindow(w, GW_CHILD) == c1);
    lg_yes("GW_CHILD.zweites", GetWindow(w, GW_CHILD) == c2);
    lg_yes("GW_HWNDNEXT", GetWindow(c1, GW_HWNDNEXT) == c2);
    p.x = 0; p.y = 0;
    ClientToScreen(c1, &p);
    GetWindowRect(c1, &r);
    lg_yes("ClientToScreen=WindowRect", p.x == r.left && p.y == r.top);
    p.x = 0; p.y = 0;
    ClientToScreen(w, &p);
    lg_num("Kind.relativ.x", r.left - p.x);
    lg_num("Kind.relativ.y", r.top - p.y);
    p.x = 3; p.y = 4;
    MapWindowPoints(c1, w, &p, 1);
    lg_num("MapWindowPoints.x", p.x);
    lg_num("MapWindowPoints.y", p.y);
    lg_yes("EnableWindow.1", EnableWindow(c1, FALSE));
    lg_yes("EnableWindow.2", EnableWindow(c1, FALSE));
    lg_num("IsWindowEnabled", IsWindowEnabled(c1));
    lg_yes("EnableWindow.3", EnableWindow(c1, TRUE));
    MoveWindow(c1, 7, 8, 30, 10, FALSE);
    GetClientRect(c1, &r);
    lg_rect("MoveWindow.client", &r);
    SetWindowPos(c1, 0, 20, 21, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    GetWindowRect(c1, &r);
    lg_num("SetWindowPos.breite", r.right - r.left);
    lg_num("SetProp", SetProp(w, "R_Prop", (HANDLE)0x55));
    lg_hex("GetProp", (WORD)GetProp(w, "r_prop"));
    lg_hex("RemoveProp", (WORD)RemoveProp(w, "R_Prop"));
    lg_hex("GetProp.weg", (WORD)GetProp(w, "R_Prop"));
    lg_hex("SendMessage.user", SendMessage(w, WM_USER + 5, 77, 0));
    lg_num("SendMessage.user.w", lastw);
    lg_group("USER.Msg");
    {
        MSG m;
        int i;
        for (i = 0; i < 200 && PeekMessage(&m, 0, 0, 0, PM_REMOVE); i++)
            DispatchMessage(&m);            /* WM_PAINT bleibt sonst stehen */
        UpdateWindow(w);
        lg_num("PeekMessage.leer", PeekMessage(&m, w, WM_USER, WM_USER + 100, PM_REMOVE));
        PostMessage(w, WM_USER + 1, 11, 0x10002L);
        PostMessage(w, WM_USER + 2, 22, 0);
        lg_num("PeekMessage.noremove", PeekMessage(&m, w, WM_USER, WM_USER + 100, PM_NOREMOVE));
        lg_num("Peek.1.msg", m.message - WM_USER);
        PeekMessage(&m, w, WM_USER, WM_USER + 100, PM_REMOVE);
        lg_num("Peek.2.msg", m.message - WM_USER);
        lg_num("Peek.2.w", m.wParam);
        lg_hex("Peek.2.l", m.lParam);
        PeekMessage(&m, w, WM_USER + 2, WM_USER + 2, PM_REMOVE);
        lg_num("Peek.filter.msg", m.message - WM_USER);
        lg_num("PeekMessage.danach", PeekMessage(&m, w, WM_USER, WM_USER + 100, PM_REMOVE));
    }
    lg_group("USER.Wnd");
    DestroyWindow(w);
    lg_num("IsWindow.zerstoert", IsWindow(w));
    lg_num("IsWindow.kind.zerstoert", IsWindow(c1));
    lg_num("UnregisterClass", UnregisterClass("R_Klasse", inst));
}

static void t_menu(void)
{
    HMENU m;
    lg_group("USER.Menu");
    m = CreateMenu();
    AppendMenu(m, MF_STRING, 10, "&Eins");
    AppendMenu(m, MF_STRING, 20, "Zwei");
    AppendMenu(m, MF_SEPARATOR, 0, NULL);
    AppendMenu(m, MF_STRING | MF_GRAYED, 30, "Drei");
    lg_num("GetMenuItemCount", GetMenuItemCount(m));
    lg_num("GetMenuItemID.1", GetMenuItemID(m, 1));
    lg_num("GetMenuItemID.sep", GetMenuItemID(m, 2));
    lg_num("GetMenuString.len", GetMenuString(m, 10, b, sizeof(b), MF_BYCOMMAND));
    lg_str("GetMenuString.text", b);
    lg_num("GetMenuString.n3", GetMenuString(m, 0, b, 3, MF_BYPOSITION));
    lg_str("GetMenuString.n3text", b);
    lg_hex("GetMenuState.grau", GetMenuState(m, 30, MF_BYCOMMAND));
    lg_hex("GetMenuState.sep", GetMenuState(m, 2, MF_BYPOSITION));
    lg_hex("GetMenuState.fehlt", GetMenuState(m, 99, MF_BYCOMMAND));
    lg_hex("CheckMenuItem.1", CheckMenuItem(m, 20, MF_CHECKED));
    lg_hex("CheckMenuItem.2", CheckMenuItem(m, 20, MF_UNCHECKED));
    lg_hex("CheckMenuItem.fehlt", CheckMenuItem(m, 99, MF_CHECKED));
    lg_hex("EnableMenuItem.1", EnableMenuItem(m, 10, MF_GRAYED));
    lg_hex("EnableMenuItem.2", EnableMenuItem(m, 10, MF_ENABLED));
    lg_num("DeleteMenu", DeleteMenu(m, 20, MF_BYCOMMAND));
    lg_num("DeleteMenu.count", GetMenuItemCount(m));
    lg_num("DeleteMenu.fehlt", DeleteMenu(m, 99, MF_BYCOMMAND));
    InsertMenu(m, 0, MF_BYPOSITION | MF_STRING, 5, "Null");
    lg_num("InsertMenu.id0", GetMenuItemID(m, 0));
    lg_num("IsMenu", IsMenu(m));
    DestroyMenu(m);
    lg_num("IsMenu.zerstoert", IsMenu(m));
}

static void t_clip(void)
{
    HWND w;
    HGLOBAL h;
    LPSTR p;
    UINT f, n;
    lg_group("USER.Clip");
    w = CreateWindow("STATIC", "clip", WS_OVERLAPPED, 0, 0, 10, 10, 0, 0, inst, NULL);
    lg_num("OpenClipboard", OpenClipboard(w));
    lg_num("OpenClipboard.2x", OpenClipboard(w));
    lg_num("EmptyClipboard", EmptyClipboard());
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, 16);
    p = GlobalLock(h);
    lstrcpy(p, "Hallo\xE4");
    GlobalUnlock(h);
    lg_yes("SetClipboardData", SetClipboardData(CF_TEXT, h) == h);
    lg_yes("GetClipboardOwner", GetClipboardOwner() == w);
    lg_yes("GetOpenClipboardWindow", GetOpenClipboardWindow() == w);
    lg_num("CloseClipboard", CloseClipboard());
    lg_num("CloseClipboard.2x", CloseClipboard());
    lg_num("IsClipboardFormatAvailable.TEXT", IsClipboardFormatAvailable(CF_TEXT));
    lg_num("IsClipboardFormatAvailable.OEM", IsClipboardFormatAvailable(CF_OEMTEXT));
    lg_num("IsClipboardFormatAvailable.BMP", IsClipboardFormatAvailable(CF_BITMAP));
    lg_num("CountClipboardFormats", CountClipboardFormats());
    lg_num("GetClipboardData.zu", GetClipboardData(CF_TEXT) != 0);
    OpenClipboard(w);
    f = 0;
    n = 0;
    while ((f = EnumClipboardFormats(f)) != 0 && n < 8) {
        wsprintf(b, "EnumClipboardFormats.%d", n++);
        lg_num(b, f);
    }
    h = GetClipboardData(CF_OEMTEXT);
    if (h && (p = GlobalLock(h)) != 0) {
        lg_bytes("GetClipboardData.OEM", (BYTE FAR *)p, 7);
        GlobalUnlock(h);
    } else
        lg_num("GetClipboardData.OEM", 0);
    EmptyClipboard();
    CloseClipboard();
    f = RegisterClipboardFormat("R_Format");
    lg_yes("RegisterClipboardFormat.C000+", f >= 0xC000);
    lg_yes("RegisterClipboardFormat.gleich", RegisterClipboardFormat("r_format") == f);
    lg_num("GetClipboardFormatName.len", GetClipboardFormatName(f, b, sizeof(b)));
    lg_str("GetClipboardFormatName", b);
    lg_num("GetClipboardFormatName.std", GetClipboardFormatName(CF_TEXT, b, sizeof(b)));
    DestroyWindow(w);
}

/* Edit-Feld: welche Meldungen loest WM_SETTEXT aus? (Excel 5 fuellt
   sein Schriftfeld so und wertet CBN_EDITCHANGE als Eingabe) */
static WORD en_upd, en_chg;
LRESULT CALLBACK EProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_COMMAND) {
        if (HIWORD(l) == EN_UPDATE) en_upd++;
        if (HIWORD(l) == EN_CHANGE) en_chg++;
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void ed_try(const char *name, HWND e, const char *txt)
{
    en_upd = en_chg = 0;
    SendMessage(e, WM_SETTEXT, 0, (LPARAM)(LPSTR)txt);
    wsprintf(b, "%s.EN_UPDATE", (LPSTR)name);
    lg_num(b, en_upd);
    wsprintf(b, "%s.EN_CHANGE", (LPSTR)name);
    lg_num(b, en_chg);
}
static void t_edit(void)
{
    WNDCLASS wc;
    HWND w, e1, e2, e3;
    lg_group("USER.Edit");
    wc.style = 0; wc.lpfnWndProc = EProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = inst; wc.hIcon = 0; wc.hCursor = 0; wc.hbrBackground = 0;
    wc.lpszMenuName = NULL; wc.lpszClassName = "R_Edit";
    RegisterClass(&wc);
    w = CreateWindow("R_Edit", "Edit", WS_OVERLAPPEDWINDOW, 10, 10, 200, 150, 0, 0, inst, NULL);
    e1 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                      5, 5, 100, 20, w, (HMENU)100, inst, NULL);
    e2 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE,
                      5, 30, 100, 40, w, (HMENU)101, inst, NULL);
    e3 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                      5, 75, 100, 20, w, (HMENU)1001, inst, NULL);
    lg_yes("CreateWindow.EDIT", e1 && e2 && e3);
    ed_try("SETTEXT.einzeilig", e1, "Arial");
    ed_try("SETTEXT.gleich", e1, "Arial");
    ed_try("SETTEXT.mehrzeilig", e2, "Arial");
    ed_try("SETTEXT.id1001", e3, "Arial");
    SendMessage(e1, WM_SETREDRAW, FALSE, 0);   /* so fuellt Excel 5 */
    ed_try("SETTEXT.ohneRedraw", e1, "Times");
    en_upd = en_chg = 0;
    SendMessage(e1, EM_SETSEL, 0, MAKELONG(0, -1));
    SendMessage(e1, EM_REPLACESEL, 0, (LPARAM)(LPSTR)"Arial");
    lg_num("REPLACESEL.ohneRedraw.EN_UPDATE", en_upd);
    lg_num("REPLACESEL.ohneRedraw.EN_CHANGE", en_chg);
    SendMessage(e1, WM_SETREDRAW, TRUE, 0);
    ed_try("SETTEXT.mitRedraw", e1, "Arial");
    en_upd = en_chg = 0;
    SendMessage(e1, EM_SETSEL, 0, MAKELONG(0, -1));
    SendMessage(e1, EM_REPLACESEL, 0, (LPARAM)(LPSTR)"Times");
    lg_num("REPLACESEL.EN_UPDATE", en_upd);
    lg_num("REPLACESEL.EN_CHANGE", en_chg);
    ShowWindow(e3, SW_HIDE);
    ed_try("SETTEXT.unsichtbar", e3, "Times");
    ShowWindow(e3, SW_SHOWNA);
    EnableWindow(e3, FALSE);
    ed_try("SETTEXT.gesperrt", e3, "Arial");
    EnableWindow(e3, TRUE);
    ShowWindow(w, SW_SHOWNA);
    ed_try("SETTEXT.Elternsichtbar", e3, "Times");
    SetFocus(e3);
    ed_try("SETTEXT.Fokus", e3, "Arial");
    {   /* Geschwister mit ID 1000 (Liste eines Kombifelds) vor/nach dem Feld */
        HWND c1, c2, e4, e5;
        c1 = CreateWindow("R_Edit", "", WS_CHILD, 0, 100, 150, 30, w, (HMENU)200, inst, NULL);
        CreateWindow("STATIC", "", WS_CHILD, 0, 0, 10, 10, c1, (HMENU)1000, inst, NULL);
        e4 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                          10, 0, 100, 20, c1, (HMENU)1001, inst, NULL);
        ed_try("SETTEXT.Liste1000vorher", e4, "Times");
        c2 = CreateWindow("R_Edit", "", WS_CHILD, 0, 100, 150, 30, w, (HMENU)201, inst, NULL);
        e5 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                          10, 0, 100, 20, c2, (HMENU)1001, inst, NULL);
        CreateWindow("STATIC", "", WS_CHILD, 0, 0, 10, 10, c2, (HMENU)1000, inst, NULL);
        ed_try("SETTEXT.Liste1000nachher", e5, "Times");
        e5 = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | 0x0200,
                          10, 0, 100, 20, c2, (HMENU)1002, inst, NULL);
        ed_try("SETTEXT.Stil0200", e5, "Arial");   /* ES_COMBOBOX, so Excel 5 */
        SendMessage(e5, EM_SETSEL, 0, MAKELONG(0, -1));
        en_upd = en_chg = 0;
        SendMessage(e5, EM_REPLACESEL, 0, (LPARAM)(LPSTR)"Times");
        lg_num("REPLACESEL.Stil0200.EN_CHANGE", en_chg);
    }
    DestroyWindow(w);
    UnregisterClass("R_Edit", inst);
}

static void t_key(void)
{
    lg_group("KEYBOARD");
    lg_hex("VkKeyScan.A", VkKeyScan('A'));
    lg_hex("VkKeyScan.a", VkKeyScan('a'));
    lg_hex("VkKeyScan.z", VkKeyScan('z'));
    lg_hex("VkKeyScan.y", VkKeyScan('y'));
    lg_hex("VkKeyScan.ae", VkKeyScan('\xE4'));
    lg_hex("VkKeyScan.at", VkKeyScan('@'));
    lg_hex("MapVirtualKey.0.A", MapVirtualKey('A', 0));
    lg_hex("MapVirtualKey.1.1E", MapVirtualKey(0x1E, 1));
    lg_hex("MapVirtualKey.2.A", MapVirtualKey('A', 2));
    lg_hex("MapVirtualKey.0.RETURN", MapVirtualKey(VK_RETURN, 0));
    lg_num("GetKeyNameText.len", GetKeyNameText(0x1E0000L, b, sizeof(b)));
    lg_str("GetKeyNameText.A", b);
    GetKeyNameText(0x1C0000L, b, sizeof(b));
    lg_str("GetKeyNameText.Enter", b);
    GetKeyNameText(0x2A0000L, b, sizeof(b));
    lg_str("GetKeyNameText.Shift", b);
    lg_num("GetKBCodePage", GetKBCodePage());
    lg_num("GetKeyboardType.0", GetKeyboardType(0));
    lg_hex("GetKeyState.SHIFT", GetKeyState(VK_SHIFT) & 0x8000);
}

/* Tastenvorlauf (PowerPoint auf dem 386 mit 4 MB verlor Zeichen): mehr
   Tasten in der Schlange, als das Programm uebersetzt hat, gleiche
   Taste doppelt, eine Taste ohne TranslateMessage (Kuerzel), eine erst
   spaet uebersetzt. keybd_event wie in W16TEST. */
#pragma aux regcall "^" __parm [__ax] [__bx] [__cx] [__dx] __value [__ax] __modify []
void __far keybd_event(UINT ax, UINT bx);
#pragma aux (regcall) keybd_event
static char kch[48];
static int nkch, nkdown;
LRESULT CALLBACK __export KeyProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_CHAR && nkch < (int)sizeof(kch) - 1) {
        kch[nkch++] = (char)w;
        kch[nkch] = 0;
    }
    if (m == WM_KEYDOWN)
        nkdown++;
    return DefWindowProc(h, m, w, l);
}
static void k_send(const char *s)
{
    for (; *s; s++) {
        UINT vk = *s == ' ' ? VK_SPACE : (UINT)(*s - 32);
        UINT sc = MapVirtualKey(vk, 0);
        keybd_event(vk, sc);
        keybd_event(0x8000 | vk, sc);
    }
}
static void k_reset(void)
{
    MSG m;
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
    nkch = 0; nkdown = 0; kch[0] = 0;
}
/* Schlange abarbeiten; skip: soundsovielte WM_KEYDOWN (1..) ohne
   TranslateMessage; late: diese WM_KEYDOWN erst nach der naechsten
   uebersetzen */
static void k_pump(int skip, int late)
{
    MSG m, held;
    int n = 0, hold = 0;
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_KEYDOWN) {
            n++;
            if (n == late) {
                held = m;
                hold = 1;
                DispatchMessage(&m);
                continue;
            }
            if (n != skip)
                TranslateMessage(&m);
            if (hold && n == late + 1) {
                TranslateMessage(&held);
                hold = 0;
            }
        }
        DispatchMessage(&m);
    }
}
static void t_typeahead(void)
{
    static WNDCLASS wc;
    HWND h;
    lg_group("KEYBOARD.Vorlauf");
    wc.lpfnWndProc = KeyProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_Key";
    RegisterClass(&wc);
    h = CreateWindow("R_Key", "Tasten", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                     50, 50, 200, 100, 0, 0, inst, NULL);
    SetActiveWindow(h);
    SetFocus(h);
    k_reset();
    k_send("ppt hallo w");             /* 11 Tasten, keine dazwischen    */
    k_pump(0, 0);
    lg_str("elf.Zeichen", kch);
    lg_num("elf.KeyDown", nkdown);
    k_reset();
    k_send("xxy");
    k_pump(1, 0);                       /* erstes x wie ein Kuerzel       */
    lg_str("ohneTranslate.Zeichen", kch);
    k_reset();
    k_send("abc");
    k_pump(0, 1);                       /* a erst nach b uebersetzt       */
    lg_str("spaet.Zeichen", kch);
    k_reset();
    DestroyWindow(h);
}

/* Bitte der Archiv-Sitzung: Calmira (WM_QUERYOPEN bei SW_SHOWMINNOACTIVE
   auf ein unsichtbares Fenster, danach SW_SHOWNORMAL; Rueckgabe 0 =
   bleibt minimiert?) und WNeko (GetDesktopWindow, seine Fensterprozedur) */
static int nqo, qo_ret;
LRESULT CALLBACK __export QoProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_QUERYOPEN) {
        nqo++;
        return qo_ret;
    }
    return DefWindowProc(h, m, w, l);
}
static void t_qopen(void)
{
    static WNDCLASS wc;
    HWND h, d;
    lg_group("USER.QueryOpen");
    wc.lpfnWndProc = QoProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_Qo";
    RegisterClass(&wc);
    for (qo_ret = 0; qo_ret < 2; qo_ret++) {
        static char k[40];
        h = CreateWindow("R_Qo", "Qo", WS_OVERLAPPEDWINDOW, 50, 50, 200, 100, 0, 0, inst, NULL);
        nqo = 0;
        ShowWindow(h, SW_SHOWMINNOACTIVE);
        wsprintf(k, "Rueck%d.nachMin.QUERYOPEN", qo_ret);
        lg_num(k, nqo);
        wsprintf(k, "Rueck%d.nachMin.Iconic", qo_ret);
        lg_yes(k, IsIconic(h));
        wsprintf(k, "Rueck%d.nachMin.Visible", qo_ret);
        lg_yes(k, IsWindowVisible(h));
        nqo = 0;
        ShowWindow(h, SW_SHOWNORMAL);
        wsprintf(k, "Rueck%d.Normal.QUERYOPEN", qo_ret);
        lg_num(k, nqo);
        wsprintf(k, "Rueck%d.Normal.Iconic", qo_ret);
        lg_yes(k, IsIconic(h));
        DestroyWindow(h);
    }
    lg_group("USER.Desktop");
    d = GetDesktopWindow();
    lg_yes("GetDesktopWindow", d != 0);
    lg_yes("IsWindow", IsWindow(d));
    lg_yes("GWL_WNDPROC", GetWindowLong(d, GWL_WNDPROC) != 0);
    lg_yes("GetParent.0", GetParent(d) == 0);
    lg_yes("Visible", IsWindowVisible(d));
    GetClassName(d, b, sizeof(b));
    lg_str("Klasse", b);
    lg_hex("GCW_ATOM", GetClassWord(d, GCW_ATOM));
}

static void t_env(void)
{
    lg_group("USER");
    lg_env("SM_CXSCREEN", GetSystemMetrics(SM_CXSCREEN));
    lg_env("SM_CYSCREEN", GetSystemMetrics(SM_CYSCREEN));
    lg_env("SM_CYCAPTION", GetSystemMetrics(SM_CYCAPTION));
    lg_env("SM_CXFRAME", GetSystemMetrics(SM_CXFRAME));
    lg_env("SM_CYMENU", GetSystemMetrics(SM_CYMENU));
    lg_env("SM_CXVSCROLL", GetSystemMetrics(SM_CXVSCROLL));
    lg_env("SM_CXICON", GetSystemMetrics(SM_CXICON));
    lg_env("DialogBaseUnits", GetDialogBaseUnits());
    lg_env("GetDoubleClickTime", GetDoubleClickTime());
    lg_env("GetCaretBlinkTime", GetCaretBlinkTime());
    lg_env("COLOR_WINDOW", GetSysColor(COLOR_WINDOW));
    lg_env("COLOR_BTNFACE", GetSysColor(COLOR_BTNFACE));
}

/* Klassen ueber Modulgrenzen: R_CLS2.EXE (zweites Modul) fragt die
   lokale Klasse R_Lokal und die globale R_Global ab und meldet Bits an
   das Fenster R_Empf (Eudora-Light-Setup, InstallShield 3) */
static WORD cls2_r, cls2_ok;
LRESULT CALLBACK __export EmpfProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 7) {
        cls2_r = w;
        cls2_ok = 1;
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void t_cls2(void)
{
    static WNDCLASS wc;
    static char p[160];
    static const char *const k[] = { "Lokal.GetClassInfo.eigeneInst", "Lokal.GetClassInfo.0",
        "Lokal.CreateWindow", "Global.GetClassInfo", "Global.CreateWindow",
        "Lokal.RegisterClass.gleicherName", "Lokal.CreateWindow.eigeneKlasse" };
    FARPROC ep = MakeProcInstance((FARPROC)EmpfProc, inst);
    HWND e;
    MSG m;
    DWORD t0;
    HINSTANCE hc;
    int i;
    lg_group("USER.Class2");
    wc.style = 0;
    wc.lpfnWndProc = (WNDPROC)ep;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = inst;
    wc.hIcon = 0;
    wc.hCursor = 0;
    wc.hbrBackground = 0;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "R_Lokal";
    RegisterClass(&wc);
    wc.style = CS_GLOBALCLASS;
    wc.lpszClassName = "R_Global";
    lg_yes("Global.RegisterClass", RegisterClass(&wc) != 0);
    e = CreateWindow("R_Lokal", "R_Empf", WS_POPUP, 0, 0, 10, 10, 0, 0, inst, NULL);
    lg_dir(p, "R_CLS2.EXE");
    hc = WinExec(p, SW_SHOWMINNOACTIVE);
    lg_yes("WinExec", (WORD)hc >= 32);
    t0 = GetTickCount();
    /* bis R_CLS2 geantwortet hat und beendet ist (sonst laeuft sein Ende
       in den naechsten Test hinein) */
    while ((!cls2_ok || ((WORD)hc >= 32 && GetModuleHandle("R_CLS2"))) &&
           GetTickCount() - t0 < 15000UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
    lg_yes("Antwort", cls2_ok);
    for (i = 0; i < 7; i++)
        lg_yes(k[i], (cls2_r >> i) & 1);
    if (e)
        DestroyWindow(e);
    UnregisterClass("R_Global", inst);
}

/* Vorgabelage CW_USEDEFAULT (Fund mit SDK-HeapWalk/DDESpy, 15.12.2026):
   Lage und Groesse neuer Hauptfenster nacheinander */
static void t_cwdef(void)
{
    HWND w[12];
    RECT r;
    int i;
    char nm[24];
    WNDCLASS wc;
    lg_group("USER.CWDef");
    wc.style = 0; wc.lpfnWndProc = RProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = inst; wc.hIcon = 0; wc.hCursor = 0;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_CWDef";
    RegisterClass(&wc);
    for (i = 0; i < 10; i++) {
        w[i] = CreateWindow("R_CWDef", "D", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0,
                            CW_USEDEFAULT, 0, 0, 0, inst, NULL);
        GetWindowRect(w[i], &r);
        wsprintf(nm, "Folge.%d", i);
        lg_rect(nm, &r);
    }
    w[10] = CreateWindow("R_CWDef", "D", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0,
                         200, 100, 0, 0, inst, NULL);
    GetWindowRect(w[10], &r);
    lg_rect("NurLage", &r);
    w[11] = CreateWindow("R_CWDef", "D", WS_OVERLAPPEDWINDOW, 50, 40,
                         CW_USEDEFAULT, 0, 0, 0, inst, NULL);
    GetWindowRect(w[11], &r);
    lg_rect("NurGroesse", &r);
    for (i = 0; i < 12; i++)
        DestroyWindow(w[i]);
    w[0] = CreateWindow("R_CWDef", "D", WS_POPUP | WS_CAPTION, CW_USEDEFAULT, 0,
                        CW_USEDEFAULT, 0, 0, 0, inst, NULL);
    GetWindowRect(w[0], &r);
    lg_rect("Popup", &r);
    DestroyWindow(w[0]);
    w[0] = CreateWindow("R_CWDef", "D", WS_OVERLAPPED, CW_USEDEFAULT, 0,
                        CW_USEDEFAULT, 0, 0, 0, inst, NULL);
    GetWindowRect(w[0], &r);
    lg_rect("Overlapped", &r);
    DestroyWindow(w[0]);
    UnregisterClass("R_CWDef", inst);
}

/* Menueleiste mit "\a" bzw. MF_HELP: Rest rechtsbuendig (SDK-Beispiel
   DRAGDROP "\a&Help"). Gelesen werden schwarze Punkte der Leiste: Luecken
   ueber 40 Punkte, Abstand des letzten Textpunkts zum rechten Rand */
static void mbar(LPCSTR key, LPCSTR t2, UINT fl)
{
    HWND w;
    HMENU m;
    HDC d;
    RECT wr;
    POINT pt;
    MSG ms;
    int x, y, yy, last = -1, gaps = 0, any, i;
    char nm[32];
    m = CreateMenu();
    AppendMenu(m, MF_STRING, 1, "&Datei");
    AppendMenu(m, MF_STRING | fl, 2, t2);
    w = CreateWindow("R_CWDef", "M", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20,
                     400, 150, 0, m, inst, NULL);
    UpdateWindow(w);
    for (i = 0; i < 50 && PeekMessage(&ms, 0, 0, 0, PM_REMOVE); i++)
        DispatchMessage(&ms);
    GetWindowRect(w, &wr);
    pt.x = pt.y = 0;
    ClientToScreen(w, &pt);
    y = pt.y - wr.top - GetSystemMetrics(SM_CYMENU) / 2;
    d = GetWindowDC(w);
    for (x = 8; x < wr.right - wr.left - 8; x++) {
        any = 0;
        for (yy = y - 4; yy <= y + 4; yy++)
            if ((GetPixel(d, x, yy) & 0xFFFFFFL) == 0)
                any = 1;
        if (any) {
            if (last >= 0 && x - last > 40)
                gaps++;
            last = x;
        }
    }
    ReleaseDC(w, d);
    wsprintf(nm, "%s.Luecken", key);
    lg_num(nm, gaps);
    wsprintf(nm, "%s.rechts", key);
    lg_yes(nm, last > (wr.right - wr.left) - 40);
    wsprintf(nm, "%s.Text", key);
    GetMenuString(m, 2, b, sizeof(b), MF_BYCOMMAND);
    lg_str(nm, b);
    wsprintf(nm, "%s.Status", key);
    lg_hex(nm, GetMenuState(m, 2, MF_BYCOMMAND));
    DestroyWindow(w);
}

static void t_mbar(void)
{
    WNDCLASS wc;
    lg_group("USER.MenuRechts");
    wc.style = 0; wc.lpfnWndProc = RProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = inst; wc.hIcon = 0; wc.hCursor = 0;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_CWDef";
    RegisterClass(&wc);
    mbar("Normal", "&Hilfe", 0);
    mbar("Bell", "\a&Hilfe", 0);
    mbar("Backspace", "\b&Hilfe", 0);
    mbar("MF_HELP", "&Hilfe", 0x4000);
    UnregisterClass("R_CWDef", inst);
}

static void kindtitel(void);
static void t_scroll(void);

/* Ueberlappte Fenster ohne WS_CAPTION (SDK-Beispiel EXPENSE): Windows 3.1
   ergaenzt WS_CAPTION und WS_CLIPSIBLINGS, Popups bleiben, wie sie sind */
static void ovl(LPCSTR key, DWORD st)
{
    HWND w;
    RECT wr;
    POINT pt;
    char nm[32];
    w = CreateWindow("R_CWDef", "O", st, 20, 20, 300, 120, 0, 0, inst, NULL);
    GetWindowRect(w, &wr);
    pt.x = pt.y = 0;
    ClientToScreen(w, &pt);
    wsprintf(nm, "%s.Stil", key);
    lg_hex(nm, GetWindowLong(w, GWL_STYLE));
    wsprintf(nm, "%s.Titel", key);
    lg_yes(nm, pt.y - wr.top >= GetSystemMetrics(SM_CYCAPTION) - 1);
    wsprintf(nm, "%s.Rand", key);
    lg_yes(nm, pt.x > wr.left);
    DestroyWindow(w);
}

static void t_ovl(void)
{
    WNDCLASS wc;
    lg_group("USER.Ueberlappt");
    wc.style = 0; wc.lpfnWndProc = RProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = inst; wc.hIcon = 0; wc.hCursor = 0;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_CWDef";
    RegisterClass(&wc);
    ovl("SysMenu", WS_OVERLAPPED | WS_SYSMENU | WS_MINIMIZEBOX);
    ovl("Nackt", WS_OVERLAPPED);
    ovl("Rahmen", WS_OVERLAPPED | WS_THICKFRAME);
    ovl("Popup", WS_POPUP | WS_SYSMENU);
    ovl("PopupRand", WS_POPUP | WS_BORDER);
    kindtitel();
    t_scroll();
    UnregisterClass("R_CWDef", inst);
}

/* Farbe der Titelleiste im Bildpunkt x, 6 */
static void cap_col(LPCSTR key, HWND h, int x)
{
    MSG ms;
    HDC d;
    COLORREF c;
    int i;
    for (i = 0; i < 50 && PeekMessage(&ms, 0, 0, 0, PM_REMOVE); i++)
        DispatchMessage(&ms);
    d = GetWindowDC(h);
    c = GetPixel(d, x, 6);
    lg_str(key, c == GetNearestColor(d, GetSysColor(COLOR_ACTIVECAPTION)) ? "aktiv" :
           c == GetNearestColor(d, GetSysColor(COLOR_INACTIVECAPTION)) ? "inaktiv" : "anders");
    ReleaseDC(h, d);
}
/* Titelleiste eines Kindfensters mit WS_CAPTION (SDK-Beispiel PENAPP):
   Windows 3.1 zeichnet sie inaktiv, auch wenn das Hauptfenster aktiv ist */
static void kindtitel(void)
{
    HWND w, k;
    LONG l;
    MSG ms;
    int i;
    w = CreateWindow("R_CWDef", "T", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20,
                     300, 200, 0, 0, inst, NULL);
    k = CreateWindow("R_CWDef", "K", WS_CHILD | WS_BORDER | WS_CAPTION | WS_VISIBLE,
                     10, 10, 200, 100, w, (HMENU)5, inst, NULL);
    SetActiveWindow(w);
    UpdateWindow(w);
    for (i = 0; i < 50 && PeekMessage(&ms, 0, 0, 0, PM_REMOVE); i++)
        DispatchMessage(&ms);
    cap_col("KindTitel", k, 170);
    lg_yes("KindTitel.Hauptfenster.aktiv", GetActiveWindow() == w);
    /* WM_NCACTIVATE faerbt die Titelleiste (Tabellenfenster von Graph 5) */
    lg_num("KindTitel.NCAct1", SendMessage(k, 0x0086, 1, 0));
    cap_col("KindTitel.NCAct1.Farbe", k, 170);
    SetWindowPos(k, 0, 0, 0, 0, 0, 0x37);           /* Rahmen neu        */
    cap_col("KindTitel.NCAct1.Rahmen", k, 170);
    SetFocus(k);
    cap_col("KindTitel.NCAct1.Fokus", k, 170);
    SetFocus(w);
    cap_col("KindTitel.NCAct1.Fokus.weg", k, 170);
    lg_num("KindTitel.NCAct0", SendMessage(k, 0x0086, 0, 0));
    cap_col("KindTitel.NCAct0.Farbe", k, 170);
    l = GetWindowLong(k, GWL_STYLE);                /* unsichtbar gesetzt */
    SetWindowLong(k, GWL_STYLE, l & ~WS_VISIBLE);
    lg_num("KindTitel.NCAct1.unsichtbar", SendMessage(k, 0x0086, 1, 0));
    SetWindowLong(k, GWL_STYLE, l);
    cap_col("KindTitel.NCAct1.unsichtbar.Farbe", k, 170);
    SetWindowPos(k, 0, 0, 0, 0, 0, 0x37);
    cap_col("KindTitel.NCAct1.unsichtbar.Rahmen", k, 170);
    lg_num("HauptTitel.NCAct0", SendMessage(w, 0x0086, 0, 0));
    cap_col("HauptTitel.NCAct0.Farbe", w, 60);
    lg_num("HauptTitel.NCAct1", SendMessage(w, 0x0086, 1, 0));
    cap_col("HauptTitel.NCAct1.Farbe", w, 60);
    DestroyWindow(w);
}

/* ScrollWindow und Kindfenster: unsichtbar/sichtbar, mit/ohne Rechteck.
   FontEdit rollt seinen Oeffnen-Dialog in WM_INITDIALOG, solange er noch
   unsichtbar ist - Windows 3.1 tut dann nichts */
static int kid_y(HWND k, HWND w)
{
    RECT r;
    POINT p;
    GetWindowRect(k, &r);
    p.x = r.left; p.y = r.top;
    ScreenToClient(w, &p);
    return p.y;
}
static void scr1(LPCSTR key, int vis, int rect, DWORD xs)
{
    HWND w, k;
    RECT r;
    char b[40];
    w = CreateWindow("R_CWDef", "S", WS_OVERLAPPEDWINDOW | xs | (vis ? WS_VISIBLE : 0), 20, 20,
                     300, 200, 0, 0, inst, NULL);
    k = CreateWindow("R_CWDef", "K", WS_CHILD | WS_BORDER | WS_VISIBLE,
                     10, 50, 100, 40, w, (HMENU)5, inst, NULL);
    if (vis)
        UpdateWindow(w);
    GetClientRect(w, &r);
    ScrollWindow(w, 0, -30, rect ? (RECT FAR *)&r : (RECT FAR *)0, (RECT FAR *)0);
    { MSG ms; int i; for (i = 0; i < 50 && PeekMessage(&ms, 0, 0, 0, PM_REMOVE); i++) DispatchMessage(&ms); }
    lstrcpy(b, key);
    lg_num(b, kid_y(k, w));
    DestroyWindow(w);
}
/* ScrollWindow mit Ausschnitt (letztes Argument), Access 2.0 rollt so die
   Tabelle unter den Spaltenkoepfen: wohin wandern sichtbares Kind (50/100),
   verstecktes Kind (150/60), was ist danach im Fenster und im Kind
   ungueltig, welche Bildpunkte stehen da (Strich bei y = 90 und y = 25) */
static void scr2(LPCSTR key, int dx, int dy, int ky, const RECT FAR *r, const RECT FAR *c)
{
    HWND w, k, v;
    RECT u, q;
    HDC dc;
    char b[80];
    int i;
    w = CreateWindow("R_CWDef", "", WS_POPUP | WS_VISIBLE, 20, 20, 300, 200, 0, 0, inst, NULL);
    k = CreateWindow("R_CWDef", "", WS_CHILD | WS_BORDER | WS_VISIBLE, 50, ky, 100, 40, w,
                     (HMENU)5, inst, NULL);
    v = CreateWindow("R_CWDef", "", WS_CHILD | WS_BORDER, 150, 60, 50, 20, w, (HMENU)6, inst, NULL);
    { MSG ms; for (i = 0; i < 50 && PeekMessage(&ms, 0, 0, 0, PM_REMOVE); i++) DispatchMessage(&ms); }
    ValidateRect(w, NULL); ValidateRect(k, NULL);
    dc = GetDC(w);
    PatBlt(dc, 0, 90, 300, 1, BLACKNESS);
    PatBlt(dc, 0, 25, 300, 1, BLACKNESS);
    ReleaseDC(w, dc);
    ScrollWindow(w, dx, dy, r, c);
    SetRectEmpty(&u); SetRectEmpty(&q);
    GetUpdateRect(w, &u, FALSE);
    GetUpdateRect(k, &q, FALSE);
    dc = GetDC(w);
    wsprintf(b, "%d %d upd %d,%d,%d,%d kind %d,%d,%d,%d bild", kid_y(k, w), kid_y(v, w),
             u.left, u.top, u.right, u.bottom, q.left, q.top, q.right, q.bottom);
    for (i = 0; i < 200; i++)
        if (GetPixel(dc, 250, i) == 0)
            wsprintf(b + lstrlen(b), " %d", i);
    ReleaseDC(w, dc);
    lg_str(key, b);
    DestroyWindow(w);
}
static void t_scroll(void)
{
    lg_group("USER.Scroll");
    scr1("Kind.unsichtbar.null", 0, 0, 0);
    scr1("Kind.unsichtbar.rect", 0, 1, 0);
    scr1("Kind.sichtbar.null", 1, 0, 0);
    scr1("Kind.sichtbar.rect", 1, 1, 0);
    scr1("Kind.clipchildren.null", 1, 0, WS_CLIPCHILDREN);
    {
        RECT c, r;
        SetRect(&c, 0, 20, 300, 200);
        SetRect(&r, 0, 40, 300, 180);
        scr2("Aus.ohne", 0, -13, 120, NULL, NULL);
        scr2("Aus.clip", 0, -13, 120, NULL, &c);
        scr2("Aus.clip.ab", 0, 13, 120, NULL, &c);
        scr2("Aus.clip.rand", 0, -13, 25, NULL, &c);
        scr2("Aus.clip.quer", -20, 0, 120, NULL, &c);
        scr2("Aus.clip.rect", 0, -13, 120, &r, &c);
        scr2("Aus.clip.weit", 0, -150, 120, NULL, &c);
    }
}

/* Reihenfolge der Aufzaehlungen: Fenster heissen A, B, C ... */
static char en_buf[32];
BOOL FAR PASCAL __export en_cb(HWND h, LPARAM lp)
{
    char t[4];
    (void)lp;
    if (GetWindowText(h, t, sizeof(t)) == 1 && lstrlen(en_buf) < 30)
        lstrcat(en_buf, t);
    return TRUE;
}
static void t_enum(void)
{
    static char nm[2] = "A";
    HWND w[3], k[4];
    short i;
    FARPROC f = MakeProcInstance((FARPROC)en_cb, inst);
    lg_group("USER.Enum");
    for (i = 0; i < 3; i++) {
        nm[0] = 'A' + i;
        w[i] = CreateWindow("STATIC", nm, WS_POPUP, 0, 0, 50, 50, NULL, NULL, inst, NULL);
    }
    for (i = 0; i < 3; i++) {
        nm[0] = 'a' + i;
        k[i] = CreateWindow("STATIC", nm, WS_CHILD, 0, 0, 20, 20, w[0], NULL, inst, NULL);
    }
    k[3] = CreateWindow("STATIC", "x", WS_CHILD, 0, 0, 20, 20, k[1], NULL, inst, NULL);
    en_buf[0] = 0; EnumWindows((WNDENUMPROC)f, 0); lg_str("Windows", en_buf);
    en_buf[0] = 0; EnumTaskWindows(GetCurrentTask(), (WNDENUMPROC)f, 0); lg_str("Task", en_buf);
    en_buf[0] = 0; EnumChildWindows(w[0], (WNDENUMPROC)f, 0); lg_str("Child", en_buf);
    en_buf[0] = 0; EnumChildWindows(GetDesktopWindow(), (WNDENUMPROC)f, 0); lg_str("Desktop", en_buf);
    en_buf[0] = 0; EnumChildWindows(NULL, (WNDENUMPROC)f, 0); lg_str("Null", en_buf);
    SetWindowPos(w[1], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(k[2], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    en_buf[0] = 0; EnumWindows((WNDENUMPROC)f, 0); lg_str("Windows.vorn", en_buf);
    en_buf[0] = 0; EnumChildWindows(w[0], (WNDENUMPROC)f, 0); lg_str("Child.vorn", en_buf);
    for (i = 0; i < 3; i++)
        DestroyWindow(w[i]);
    FreeProcInstance(f);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    inst = hi;
    lg_open(hi, "R_USER");
    t_rect();
    t_curinfo(); t_icon(); t_str();
    t_class();
    t_cls2();
    t_wnd();
    t_menu();
    t_clip();
    t_edit();
    t_key();
    t_typeahead();
    t_qopen();
    t_env();
    t_cwdef();
    t_mbar();
    t_ovl();
    t_enum();
    lg_close();
    return 0;
}
