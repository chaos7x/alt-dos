/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Stufe W2 (docs/WIN32S.md): USER32, GDI32, ADVAPI32 - Nachrichten,
 * Strukturen, Dialoge, Menues, Ressourcen. Schreibt W32UTEST.LOG ins
 * aktuelle Verzeichnis; tests/win32/soll-u.txt ist dieselbe Datei aus Wine
 * (vergleich.py). Nur Werte, die nicht von Schrift und Aufloesung abhaengen;
 * Zeilen mit # davor haengen vom System ab.
 */
#define STRICT
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *lg;
static HINSTANCE hi;
static HWND top;
static void out(const char *n, long v) { fprintf(lg, "%s = %ld\n", n, v); fflush(lg); }
static void outx(const char *n, DWORD v) { fprintf(lg, "%s = %08lX\n", n, v); fflush(lg); }
static void outs(const char *n, const char *s) { fprintf(lg, "%s = [%s]\n", n, s ? s : "(0)"); fflush(lg); }
static void outr(const char *n, const RECT *r) { fprintf(lg, "%s = %ld %ld %ld %ld\n", n, r->left, r->top, r->right, r->bottom); fflush(lg); }

/* ---- Mitschrift der Nachrichten --------------------------------------------- */
static char spur[2000];
static int an;
static void tr(const char *f, ...)
{
    va_list a;
    char b[200];
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    if (strlen(spur) + strlen(b) < sizeof(spur) - 2) {
        strcat(spur, b);
        strcat(spur, " ");
    }
}
static void spuraus(const char *n)
{
    outs(n, spur);
    spur[0] = 0;
}

/* ---- Hauptfenster ------------------------------------------------------------ */
static HWND k_btn, k_ed, k_lb, k_cb, k_sc, k_od;
static const char *hn(HWND h)
{
    return !h ? "0" : h == top ? "top" : h == k_btn ? "btn" : h == k_ed ? "ed" : h == k_lb ? "lb" :
           h == k_cb ? "cb" : h == k_sc ? "sc" : h == k_od ? "od" : "?";
}
static LRESULT CALLBACK topproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE: {
        CREATESTRUCT *c = (CREATESTRUCT *)l;
        out("create.param", (long)c->lpCreateParams);
        outs("create.name", c->lpszName);
        outs("create.klasse", c->lpszClass);
        outx("create.stil", c->style);
        outx("create.exstil", c->dwExStyle & ~WS_EX_WINDOWEDGE);   /* erst Windows 95 */
        fprintf(lg, "create.lage = %d %d %d %d\n", c->x, c->y, c->cx, c->cy);
        out("create.inst", c->hInstance == hi);
        SetWindowLong(h, 0, 0x12345678);
        SetWindowLong(h, 4, -5);
        break; }
    case WM_COMMAND:
        if (an) tr("CMD(%d,%d,%s)", LOWORD(w), HIWORD(w), hn((HWND)l));
        return 0;
    case WM_HSCROLL: case WM_VSCROLL:
        if (an) tr("%s(%d,%d,%s)", m == WM_HSCROLL ? "HS" : "VS", LOWORD(w), HIWORD(w), hn((HWND)l));
        return 0;
    case WM_STYLECHANGING: case WM_STYLECHANGED: {
        STYLESTRUCT *s = (STYLESTRUCT *)l;
        if (!an) break;
        tr("%s(%d,%lX)", m == WM_STYLECHANGING ? "STILVOR" : "STIL", (int)w, s->styleOld ^ s->styleNew);
        if (m == WM_STYLECHANGING) s->styleNew &= ~WS_MAXIMIZEBOX;      /* Fenster darf aendern */
        return 0; }
    case WM_USER + 1:
        tr("U1(%lX,%lX)", w, l);
        return 0x87654321;
    case WM_USER + 2:
        tr("U2(%lX,%lX)", w, l);
        return 0;
    case WM_TIMER:
        if (an) tr("TIMER(%d)", w);
        return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *i = (MEASUREITEMSTRUCT *)l;
        tr("MEAS(%d,%d,%d,%lX)", (int)w, i->CtlType, i->CtlID, i->itemData);
        i->itemHeight = 20;
        return TRUE; }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *i = (DRAWITEMSTRUCT *)l;
        if (an > 1) tr("DRAW(%d,%d,%d,%d,%d,%d,%s,%ld,%lX)", (int)w, i->CtlType, i->CtlID, i->itemID, i->itemAction, i->itemState,
           hn(i->hwndItem), i->rcItem.bottom - i->rcItem.top, i->itemData);
        return TRUE; }
    case WM_DELETEITEM: {
        DELETEITEMSTRUCT *i = (DELETEITEMSTRUCT *)l;
        tr("DEL(%d,%d,%d,%d,%s,%lX)", (int)w, i->CtlType, i->CtlID, i->itemID, hn(i->hwndItem), i->itemData);
        return TRUE; }
    case WM_COMPAREITEM: {
        COMPAREITEMSTRUCT *i = (COMPAREITEMSTRUCT *)l;
        return i->itemData1 < i->itemData2 ? -1 : i->itemData1 > i->itemData2; }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: case WM_CTLCOLORSTATIC:
        if (an > 1) tr("COL(%X,%d,%s)", m, w != 0, hn((HWND)l));
        break;
    case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED:
        if (an > 2) {
            WINDOWPOS *p = (WINDOWPOS *)l;
            tr("%s(%d,%d,%d,%d,%X)", m == WM_WINDOWPOSCHANGING ? "PCING" : "PCED", p->x, p->y, p->cx, p->cy, p->flags & 0xF7);
        }
        break;
    case WM_GETMINMAXINFO:
        if (an > 2) {
            MINMAXINFO *i = (MINMAXINFO *)l;
            tr("MM(%d,%d)", i->ptMinTrackSize.x > 0, i->ptMaxSize.x > 100);
            i->ptMinTrackSize.x = 200;
            return 0;
        }
        break;
    case WM_MOVE:                       /* WM_SIZE vor dem ersten Zeigen erst ab 95 */
        if (an > 2) tr("MOVE(%d)", w);
        break;
    case WM_SETTEXT:
        if (an) tr("TEXT(%s)", l);
        break;
    case WM_PARENTNOTIFY:
        if (an) tr("PN(%X,%d,%d)", LOWORD(w), HIWORD(w), l != 0);
        break;
    case WM_COPYDATA: {
        COPYDATASTRUCT *c = (COPYDATASTRUCT *)l;
        tr("COPY(%lX,%lu,%s)", c->dwData, c->cbData, c->lpData);
        return 77; }
    }
    return DefWindowProc(h, m, w, l);
}
static void fenster(void)
{
    WNDCLASS c, d;
    WINDOWPLACEMENT p;
    char b[80];
    RECT r;
    memset(&c, 0, sizeof(c));
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = topproc;
    c.cbClsExtra = 8;
    c.cbWndExtra = 12;
    c.hInstance = hi;
    c.hCursor = LoadCursor(0, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszMenuName = "MENUE";
    c.lpszClassName = "w32uTop";
    out("klasse", RegisterClass(&c) != 0);
    out("klasse.nochmal", RegisterClass(&c) != 0);
    memset(&d, 0, sizeof(d));
    out("klasse.info", GetClassInfo(hi, "w32uTop", &d) != 0);
    out("klasse.gleich", d.lpfnWndProc == topproc && d.cbWndExtra == 12 && d.style == CS_DBLCLKS && d.cbClsExtra == 8);
    out("klasse.fehlt", GetClassInfo(hi, "gibtsnicht", &d));
    out("klasse.button", GetClassInfo(0, "BUTTON", &d) != 0);
    top = CreateWindowEx(WS_EX_ACCEPTFILES, "w32uTop", "Haupt\374", WS_OVERLAPPEDWINDOW, 20, 10, 400, 300, 0, 0, hi, (void *)4711);
    out("fenster", top != 0);
    outx("long0", GetWindowLong(top, 0));
    out("long4", GetWindowLong(top, 4));
    outx("long.setz", SetWindowLong(top, 0, 99));
    out("long.proc", GetWindowLong(top, GWL_WNDPROC) == (LONG)topproc);
    out("long.inst", GetWindowLong(top, GWL_HINSTANCE) == (LONG)hi);
    outx("long.stil", GetWindowLong(top, GWL_STYLE));
    an = 1;
    SetWindowLong(top, GWL_STYLE, GetWindowLong(top, GWL_STYLE) ^ WS_THICKFRAME);
    spuraus("long.meldung");
    outx("long.stil2", GetWindowLong(top, GWL_STYLE));
    SetWindowLong(top, GWL_STYLE, GetWindowLong(top, GWL_STYLE) ^ (WS_THICKFRAME | WS_MAXIMIZEBOX));
    an = 0;
    spuraus("long.meldung2");
    outx("long.stil3", GetWindowLong(top, GWL_STYLE));
    SetWindowLong(top, GWL_USERDATA, 0xDEADBEEF);
    outx("long.user", GetWindowLong(top, GWL_USERDATA));
    SetClassLong(top, 4, 0x11223344);
    outx("class.long", GetClassLong(top, 4));
    out("class.wnd", GetClassLong(top, GCL_CBWNDEXTRA));
    out("class.name.n", GetClassName(top, b, sizeof(b)));
    outs("class.name", b);
    out("text.n", GetWindowText(top, b, 5));
    outs("text", b);
    out("text.len", GetWindowTextLength(top));
    out("text.setz", SetWindowText(top, "Neu"));
    GetWindowText(top, b, sizeof(b));
    outs("text.neu", b);
    out("prop.setz", SetProp(top, "Merk", (HANDLE)0x1234));
    out("prop", (long)GetProp(top, "Merk"));
    out("prop.weg", (long)RemoveProp(top, "Merk"));
    out("prop.danach", (long)GetProp(top, "Merk"));
    GetWindowRect(top, &r);
    outr("lage", &r);
    an = 3;
    SetWindowPos(top, 0, 30, 40, 350, 260, SWP_NOZORDER | SWP_NOACTIVATE);
    spuraus("pos");
    an = 0;
    p.length = sizeof(p);
    out("placement", GetWindowPlacement(top, &p));
    out("placement.show", p.showCmd);
    outr("placement.rc", &p.rcNormalPosition);
    ShowWindow(top, SW_SHOWNORMAL);
    UpdateWindow(top);
    out("sichtbar", IsWindowVisible(top));
    out("find", FindWindow("w32uTop", 0) == top);
    out("find.text", FindWindow(0, "Neu") == top);
    out("find.fehlt", FindWindow("w32uTop", "xx") != 0);
    out("thread", GetWindowThreadProcessId(top, 0) == GetCurrentThreadId());
}

/* ---- Senden, Schlange -------------------------------------------------------- */
static LRESULT CALLBACK unter(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC alt = (WNDPROC)GetProp(h, "alt");
    if (m == EM_SETSEL || m == WM_SETTEXT || m == LB_ADDSTRING || m == BM_SETCHECK)
        tr("UNTER(%X)", m);
    if (m == WM_NCDESTROY)
        tr("ENDE");
    return CallWindowProc(alt, h, m, w, l);
}
static void CALLBACK zeit(HWND h, UINT m, UINT id, DWORD t)
{
    static int n;
    if (n++ < 2)
        tr("ZEIT(%s,%X,%d,%d)", hn(h), m, id != 0, t != 0);
}
static void senden(void)
{
    MSG m;
    UINT rm;
    DWORD t0;
    int i;
    COPYDATASTRUCT c;
    outx("send", SendMessage(top, WM_USER + 1, 0xCAFEBABE, 0x89ABCDEF));
    spuraus("send.spur");
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
    out("post", PostMessage(top, WM_USER + 2, 0x7777, 0x89ABCDEF));
    out("peek", PeekMessage(&m, top, WM_USER, WM_USER + 10, PM_NOREMOVE));
    out("peek.gleich", m.hwnd == top && m.message == WM_USER + 2 && m.wParam == 0x7777 && m.lParam == 0x89ABCDEF);
    out("get", GetMessage(&m, 0, WM_USER, WM_USER + 10));
    DispatchMessage(&m);
    spuraus("dispatch");
    rm = RegisterWindowMessage("W32UTEST");
    out("regmsg", rm >= 0xC000 && rm == RegisterWindowMessage("W32UTEST"));
    PostQuitMessage(-3);
    out("quit", GetMessage(&m, 0, 0, 0));
    out("quit.wert", m.message == WM_QUIT ? (long)m.wParam : 0);
    an = 1;
    out("timer", SetTimer(top, 7, 60, 0));
    i = SetTimer(0, 0, 60, zeit);
    out("timer.proc", i != 0);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1500 && strlen(spur) < 60)
        if (PeekMessage(&m, 0, WM_TIMER, WM_TIMER, PM_REMOVE)) {
            if (m.hwnd == top && strstr(spur, "TIMER"))
                continue;
            DispatchMessage(&m);
        }
    out("kill", KillTimer(top, 7));
    KillTimer(0, i);
    SetTimer(top, 9, 65535, 0);         /* lange Frist: jetzt noch nichts   */
    t0 = GetTickCount();
    for (i = 0; GetTickCount() - t0 < 100; )
        if (PeekMessage(&m, 0, WM_TIMER, WM_TIMER, PM_REMOVE) && m.wParam == 9)
            i++;
    out("timer.lang", i);
    KillTimer(top, 9);
    out("timer.top", strstr(spur, "TIMER(7)") != 0);
    out("timer.rueckruf", strstr(spur, "ZEIT(0,113,1,1)") != 0);
    spur[0] = 0;
    an = 0;
    c.dwData = 0x01020304;
    c.cbData = 6;
    c.lpData = "Daten";
    out("copydata", SendMessage(top, WM_COPYDATA, (WPARAM)top, (LPARAM)&c));
    spuraus("copydata.spur");
}

/* ---- Steuerelemente ----------------------------------------------------------- */
static HWND kind(const char *k, const char *t, DWORD st, int id, int x, int y, int cx, int cy)
{
    return CreateWindow(k, t, WS_CHILD | WS_VISIBLE | st, x, y, cx, cy, top, (HMENU)id, hi, 0);
}
static BOOL CALLBACK zaehl(HWND h, LPARAM l)
{
    tr("%s", hn(h));
    ++*(int *)l;
    return TRUE;
}
static void elemente(void)
{
    char b[80];
    DWORD s, e;
    RECT r;
    SCROLLINFO si;
    int i, j[4], n;
    an = 1;
    k_btn = kind("BUTTON", "&Knopf", BS_AUTOCHECKBOX, 1, 5, 5, 80, 20);
    k_ed = kind("EDIT", "", ES_MULTILINE | ES_AUTOVSCROLL | WS_BORDER, 2, 5, 30, 150, 60);
    k_lb = kind("LISTBOX", "", LBS_NOTIFY | LBS_EXTENDEDSEL | WS_BORDER, 3, 170, 5, 100, 80);
    k_cb = kind("COMBOBOX", "", CBS_DROPDOWN, 4, 170, 90, 100, 100);
    k_sc = kind("SCROLLBAR", "", SBS_HORZ, 5, 5, 100, 150, 16);
    spuraus("kinder.pn");
    out("id", GetDlgCtrlID(k_cb));
    out("item", GetDlgItem(top, 3) == k_lb);
    out("long.id", GetWindowLong(k_ed, GWL_ID));
    /* Knopf */
    SendMessage(k_btn, BM_CLICK, 0, 0);
    SendMessage(k_btn, BM_SETCHECK, 1, 0);
    out("bm.check", SendMessage(k_btn, BM_GETCHECK, 0, 0));
    out("isdlg", IsDlgButtonChecked(top, 1));
    out("bm.state", SendMessage(k_btn, BM_GETSTATE, 0, 0) & 3);
    out("bm.dlgcode", SendMessage(k_btn, WM_GETDLGCODE, 0, 0));
    spur[0] = 0;
    /* Eingabefeld */
    out("em.set", SendMessage(k_ed, WM_SETTEXT, 0, (LPARAM)"Zeile 1\r\nZeile zwei\r\n\374ber"));
    spuraus("em.cmd");
    out("em.lines", SendMessage(k_ed, EM_GETLINECOUNT, 0, 0));
    *(WORD *)b = sizeof(b) - 1;
    n = SendMessage(k_ed, EM_GETLINE, 1, (LPARAM)b);
    b[n] = 0;
    out("em.getline.n", n);
    outs("em.getline", b);
    SendMessage(k_ed, EM_SETSEL, 2, 5);
    s = e = 0;
    outx("em.getsel", SendMessage(k_ed, EM_GETSEL, (WPARAM)&s, (LPARAM)&e));
    out("em.getsel.s", s);
    out("em.getsel.e", e);
    SendMessage(k_ed, EM_REPLACESEL, 0, (LPARAM)"XYZ-");
    out("em.gettext.n", SendMessage(k_ed, WM_GETTEXT, 12, (LPARAM)b));
    outs("em.gettext", b);
    out("em.index", SendMessage(k_ed, EM_LINEINDEX, 1, 0));
    out("em.from", SendMessage(k_ed, EM_LINEFROMCHAR, 10, 0));
    out("em.len", SendMessage(k_ed, EM_LINELENGTH, 10, 0));
    out("em.modify", SendMessage(k_ed, EM_GETMODIFY, 0, 0));
    out("em.undo", SendMessage(k_ed, EM_CANUNDO, 0, 0));
    SendMessage(k_ed, EM_SETSEL, 0, -1);
    SendMessage(k_ed, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    out("em.alles", s == 0 && e == (DWORD)GetWindowTextLength(k_ed));
    SendMessage(k_ed, EM_GETRECT, 0, (LPARAM)&r);
    out("em.rect", r.left >= 0 && r.right > r.left && r.right <= 150 && r.bottom <= 60);
    spur[0] = 0;
    SendMessage(k_ed, WM_CHAR, 'a', 1);
    GetWindowText(k_ed, b, sizeof(b));
    outs("em.char", b);
    spuraus("em.char.cmd");
    /* Liste */
    out("lb.add", SendMessage(k_lb, LB_ADDSTRING, 0, (LPARAM)"Birne"));
    out("lb.ins", SendMessage(k_lb, LB_INSERTSTRING, 0, (LPARAM)"Apfel"));
    out("lb.ins.ende", SendMessage(k_lb, LB_INSERTSTRING, (WPARAM)-1, (LPARAM)"Dattel"));
    SendMessage(k_lb, LB_SETITEMDATA, 1, 0x87654321);
    outx("lb.getdata", SendMessage(k_lb, LB_GETITEMDATA, 1, 0));
    out("lb.count", SendMessage(k_lb, LB_GETCOUNT, 0, 0));
    out("lb.textlen", SendMessage(k_lb, LB_GETTEXTLEN, 2, 0));
    out("lb.text.n", SendMessage(k_lb, LB_GETTEXT, 2, (LPARAM)b));
    outs("lb.text", b);
    out("lb.text.err", SendMessage(k_lb, LB_GETTEXT, 9, (LPARAM)b));
    out("lb.find", SendMessage(k_lb, LB_FINDSTRING, (WPARAM)-1, (LPARAM)"bir"));
    out("lb.exact", SendMessage(k_lb, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)"bir"));
    out("lb.setsel", SendMessage(k_lb, LB_SETSEL, 1, 0));
    out("lb.setsel2", SendMessage(k_lb, LB_SETSEL, 1, 2));
    out("lb.selcount", SendMessage(k_lb, LB_GETSELCOUNT, 0, 0));
    memset(j, 0xFF, sizeof(j));
    out("lb.selitems", SendMessage(k_lb, LB_GETSELITEMS, 4, (LPARAM)j));
    fprintf(lg, "lb.items = %d %d %d %d\n", j[0], j[1], j[2], j[3]);
    memset(&r, 0, sizeof(r));
    SendMessage(k_lb, LB_GETITEMRECT, 1, (LPARAM)&r);
    out("lb.rect", r.bottom - r.top == SendMessage(k_lb, LB_GETITEMHEIGHT, 0, 0) && r.top == r.bottom - r.top);
    out("lb.del", SendMessage(k_lb, LB_DELETESTRING, 0, 0));
    SendMessage(k_lb, LB_RESETCONTENT, 0, 0);
    out("lb.leer", SendMessage(k_lb, LB_GETCOUNT, 0, 0));
    out("lb.cmd", strstr(spur, "CMD") != 0);
    spur[0] = 0;
    /* Kombinationsfeld */
    out("cb.add", SendMessage(k_cb, CB_ADDSTRING, 0, (LPARAM)"Rot"));
    SendMessage(k_cb, CB_ADDSTRING, 0, (LPARAM)"Gelb");
    SendMessage(k_cb, CB_SETITEMDATA, 1, 0xF0000001);
    outx("cb.data", SendMessage(k_cb, CB_GETITEMDATA, 1, 0));
    out("cb.cursel", SendMessage(k_cb, CB_SETCURSEL, 1, 0));
    out("cb.getsel", SendMessage(k_cb, CB_GETCURSEL, 0, 0));
    out("cb.text.n", GetWindowText(k_cb, b, sizeof(b)));
    outs("cb.text", b);
    out("cb.lbtext", SendMessage(k_cb, CB_GETLBTEXT, 0, (LPARAM)b));
    outs("cb.lbtext.s", b);
    out("cb.find", SendMessage(k_cb, CB_FINDSTRING, (WPARAM)-1, (LPARAM)"RO"));
    out("cb.select", SendMessage(k_cb, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)"RO"));
    SendMessage(k_cb, CB_SETEDITSEL, 0, MAKELPARAM(1, 2));
    s = e = 9;
    outx("cb.editsel", SendMessage(k_cb, CB_GETEDITSEL, (WPARAM)&s, (LPARAM)&e));
    out("cb.editsel.s", s);
    out("cb.editsel.e", e);
    SendMessage(k_cb, CB_SHOWDROPDOWN, 1, 0);
    out("cb.offen", SendMessage(k_cb, CB_GETDROPPEDSTATE, 0, 0));
    SendMessage(k_cb, CB_SHOWDROPDOWN, 0, 0);
    out("cb.auf", strncmp(spur, "CMD(4,7,cb) ", 12) == 0);
    out("cb.zu", strstr(spur, "CMD(4,8,cb) ") != 0);
    spur[0] = 0;
    /* Bildlaufleiste */
    out("sb.range", SetScrollRange(k_sc, SB_CTL, 5, 200, FALSE));
    out("sb.set", SetScrollPos(k_sc, SB_CTL, 50, TRUE));
    out("sb.pos", GetScrollPos(k_sc, SB_CTL));
    GetScrollRange(k_sc, SB_CTL, &i, &n);
    out("sb.min", i);
    out("sb.max", n);
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    out("sb.info", GetScrollInfo(k_sc, SB_CTL, &si));
    fprintf(lg, "sb.info.w = %d %d %u %d\n", si.nMin, si.nMax, si.nPage, si.nPos);
    SendMessage(top, WM_HSCROLL, MAKELONG(SB_THUMBPOSITION, 123), (LPARAM)k_sc);
    SendMessage(top, WM_VSCROLL, SB_LINEDOWN, 0);
    spuraus("sb.msg");
    /* Aufzaehlen, Unterklasse */
    n = 0;
    EnumChildWindows(top, zaehl, (LPARAM)&n);
    out("enum.min", n >= 5);
    spur[0] = 0;
    SetProp(k_ed, "alt", (HANDLE)SetWindowLong(k_ed, GWL_WNDPROC, (LONG)unter));
    out("unter.proc", GetWindowLong(k_ed, GWL_WNDPROC) == (LONG)unter);
    SetWindowText(k_ed, "abc");
    SendMessage(k_ed, EM_SETSEL, 1, 2);
    SendMessage(k_ed, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    out("unter.sel", s * 10 + e);
    GetWindowText(k_ed, b, sizeof(b));
    outs("unter.text", b);
    SetWindowLong(k_ed, GWL_WNDPROC, (LONG)GetProp(k_ed, "alt"));
    SendMessage(k_ed, EM_SETSEL, 0, 0);
    spuraus("unter.spur");
    /* Selbst gezeichnet */
    k_od = kind("LISTBOX", "", LBS_OWNERDRAWFIXED | LBS_SORT | WS_BORDER, 6, 5, 120, 100, 60);
    SendMessage(k_od, LB_ADDSTRING, 0, 0x7000000B);
    SendMessage(k_od, LB_ADDSTRING, 0, 0x7000000A);
    outx("od.data0", SendMessage(k_od, LB_GETITEMDATA, 0, 0));
    spuraus("od.meas");
    UpdateWindow(top);
    an = 2;
    SendMessage(k_od, LB_SETCURSEL, 0, 0);
    InvalidateRect(k_od, 0, TRUE);
    UpdateWindow(k_od);
    out("od.draw", strstr(spur, "DRAW(6,2,6,1,1,0,od,20,7000000B)") != 0);
    out("od.sel", strstr(spur, "DRAW(6,2,6,0,1,1,od,20,7000000A)") != 0);
    out("od.farbe", strstr(spur, "COL(134,1,od)") != 0);
    spur[0] = 0;
    InvalidateRect(k_ed, 0, TRUE);
    UpdateWindow(k_ed);
    out("ed.farbe", strstr(spur, "COL(133,1,ed)") != 0);
    spur[0] = 0;
    an = 1;
    DestroyWindow(k_od);
    spuraus("od.weg");
    out("od.fenster", IsWindow(k_od));
    an = 0;
    DestroyWindow(k_ed);
    DestroyWindow(k_btn);
    DestroyWindow(k_lb);
    DestroyWindow(k_cb);
    DestroyWindow(k_sc);
    spur[0] = 0;
}

/* ---- Dialoge ------------------------------------------------------------------ */
static BOOL CALLBACK dlg(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[40];
    BOOL ok;
    HWND x;
    switch (m) {
    case WM_INITDIALOG:
        outx("dlg.param", l);
        out("dlg.fokus", (HWND)w == GetDlgItem(h, 11));
        GetWindowText(h, b, sizeof(b));
        outs("dlg.titel", b);
        GetClassName(h, b, sizeof(b));
        outs("dlg.klasse", b);
        GetDlgItemText(h, 10, b, sizeof(b));
        outs("dlg.item", b);
        SetDlgItemInt(h, 11, (UINT)-17, TRUE);
        out("dlg.int", GetDlgItemInt(h, 11, &ok, TRUE));
        out("dlg.int.ok", ok);
        SetDlgItemInt(h, 11, 40000, FALSE);
        out("dlg.int.u", GetDlgItemInt(h, 11, &ok, FALSE));
        out("dlg.int.u.ok", ok);
        SetDlgItemText(h, 11, "Text");
        out("dlg.gettext", GetDlgItemText(h, 11, b, 3));
        outs("dlg.gettext.s", b);
        SendDlgItemMessage(h, 12, CB_ADDSTRING, 0, (LPARAM)"eins");
        SendDlgItemMessage(h, 13, LB_ADDSTRING, 0, (LPARAM)"zwei");
        out("dlg.lb", SendDlgItemMessage(h, 13, LB_GETCOUNT, 0, 0));
        CheckDlgButton(h, 14, 1);
        CheckRadioButton(h, 15, 16, 16);
        out("dlg.haken", IsDlgButtonChecked(h, 14) * 100 + IsDlgButtonChecked(h, 15) * 10 + IsDlgButtonChecked(h, 16));
        out("dlg.next", GetNextDlgTabItem(h, GetDlgItem(h, 11), FALSE) == GetDlgItem(h, 12));
        out("dlg.gruppe", GetNextDlgGroupItem(h, GetDlgItem(h, 15), FALSE) == GetDlgItem(h, 16));
        out("dlg.def", SendMessage(h, DM_GETDEFID, 0, 0));
        x = GetDlgItem(h, 11);
        outx("dlg.stil", GetWindowLong(x, GWL_STYLE) & ~WS_BORDER);
        SetWindowLong(h, DWL_USER, 0x55AA55AA);
        outx("dlg.user", GetWindowLong(h, DWL_USER));
        SetWindowLong(h, DWL_MSGRESULT, 0x10203040);
        PostMessage(h, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), (LPARAM)GetDlgItem(h, IDOK));
        return TRUE;
    case WM_USER + 5:
        SetWindowLong(h, DWL_MSGRESULT, 0x10203040);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            outx("dlg.result", SendMessage(h, WM_USER + 5, 0, 0));
            out("dlg.cmd", l == (LPARAM)GetDlgItem(h, IDOK) && HIWORD(w) == BN_CLICKED);
            EndDialog(h, 0x12345678);
        }
        return TRUE;
    }
    return FALSE;
}
/* Vorlage im Speicher: ein Text, ein Knopf */
static DWORD mem[96];
static WORD *ws(WORD *p, const char *s)
{
    do *p++ = (BYTE)*s; while (*s++);
    return p;
}
static void vorlage(void)
{
    WORD *p = (WORD *)mem;
    *(DWORD *)p = WS_POPUP | WS_CAPTION | DS_MODALFRAME; p += 4;
    *p++ = 2;
    *p++ = 5; *p++ = 5; *p++ = 100; *p++ = 60;
    *p++ = 0; *p++ = 0;
    p = ws(p, "Aus dem Speicher");
    p = (WORD *)(((DWORD)p + 3) & ~3);
    *(DWORD *)p = WS_CHILD | WS_VISIBLE; p += 4;
    *p++ = 5; *p++ = 5; *p++ = 60; *p++ = 10; *p++ = 10;
    *p++ = 0xFFFF; *p++ = 0x82;
    p = ws(p, "Hallo");
    *p++ = 0;
    p = (WORD *)(((DWORD)p + 3) & ~3);
    *(DWORD *)p = WS_CHILD | WS_VISIBLE | WS_TABSTOP; p += 4;
    *p++ = 5; *p++ = 25; *p++ = 40; *p++ = 14; *p++ = IDOK;
    p = ws(p, "BUTTON");
    p = ws(p, "Gut");
    *p++ = 0;
}
static BOOL CALLBACK dlg2(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[40];
    if (m == WM_INITDIALOG) {
        GetWindowText(h, b, sizeof(b));
        outs("mdlg.titel", b);
        GetDlgItemText(h, 10, b, sizeof(b));
        outs("mdlg.text", b);
        GetClassName(GetDlgItem(h, IDOK), b, sizeof(b));
        outs("mdlg.klasse", b);
        out("mdlg.param", l);
        out("mdlg.menu", GetMenu(h) ? GetMenuItemCount(GetMenu(h)) : -1);
        EndDialog(h, -9);
        return TRUE;
    }
    return FALSE;
}
static void dialoge(void)
{
    HWND h;
    RECT r;
    outx("dlg", DialogBoxParam(hi, "DLG", top, dlg, 0xABCD1234));
    out("dlg.fehlt", DialogBoxParam(hi, "NIX", top, dlg, 0));
    vorlage();
    out("mdlg", DialogBoxIndirectParam(hi, (DLGTEMPLATE *)mem, top, dlg2, 321));
    h = CreateDialog(hi, "DLG", top, dlg2);
    out("ndlg", IsWindow(h));
    SetRect(&r, 0, 0, 4, 8);
    MapDialogRect(h, &r);
    out("ndlg.map", MAKELONG(LOWORD(GetDialogBaseUnits()), 0) > 0 && r.right > 4);
    out("ndlg.weg", DestroyWindow(h));
}

/* ---- Vorlagen von Windows 95: MENUEX, DIALOGEX ------------------------------- */
static void zeige(const char *n, HMENU m, int tief)
{
    char b[80], t[120];
    int i, k = GetMenuItemCount(m);
    for (i = 0; i < k; i++) {
        HMENU s = GetSubMenu(m, i);
        UINT f = GetMenuState(m, i, MF_BYPOSITION);
        b[0] = 0;
        GetMenuString(m, i, b, sizeof(b), MF_BYPOSITION);
        sprintf(t, "%s.%d.%d", n, tief, i);
        /* MF_USECHECKBITMAPS (Punkt statt Haken) gibt es in 3.1 nicht */
        fprintf(lg, "%s = '%s' %d %04X\n", t, b, s ? -1 : (int)GetMenuItemID(m, i), s ? f & 0xFF10 :
                f & MF_SEPARATOR ? f & ~3 : f & ~0x200);   /* Trennlinie: 3.1 auch gesperrt */
        if (s)
            zeige(n, s, tief + 1);
    }
}
static BOOL CALLBACK dlg95(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[40];
    RECT r, q;
    if (m == WM_INITDIALOG) {
        GetWindowText(h, b, sizeof(b));
        outs("dlg95.titel", b);
        out("dlg95.param", l);
        outx("dlg95.stil", GetWindowLong(h, GWL_STYLE) & 0x80C80000);
        out("dlg95.schrift", SendMessage(h, WM_GETFONT, 0, 0) != 0);
        GetDlgItemText(h, 10, b, sizeof(b));
        outs("dlg95.10", b);
        out("dlg95.11", IsWindow(GetDlgItem(h, 11)));
        GetClassName(GetDlgItem(h, 14), b, sizeof(b));
        outs("dlg95.14.klasse", b);
        GetDlgItemText(h, 14, b, sizeof(b));
        outs("dlg95.14", b);
        outx("dlg95.14.stil", GetWindowLong(GetDlgItem(h, 14), GWL_STYLE));
        out("dlg95.13", SendDlgItemMessage(h, 13, LB_ADDSTRING, 0, (LPARAM)"x"));
        out("dlg95.def", SendMessage(h, DM_GETDEFID, 0, 0));
        SetRect(&q, 80, 60, 40, 14);
        MapDialogRect(h, &q);
        GetClientRect(GetDlgItem(h, IDOK), &r);
        out("dlg95.ok.w", r.right == q.right && r.bottom == q.bottom);
        EndDialog(h, 95);
        return TRUE;
    }
    return FALSE;
}
/* dieselben im Speicher */
static void vorlage95(void)
{
    WORD *p = (WORD *)mem;
    *p++ = 1; *p++ = 0xFFFF;
    *(DWORD *)p = 7; p += 2;                    /* Hilfe, erw. Stil, Stil */
    *(DWORD *)p = 0; p += 2;
    *(DWORD *)p = WS_POPUP | WS_CAPTION | DS_MODALFRAME | DS_SETFONT; p += 2;
    *p++ = 2;
    *p++ = 5; *p++ = 5; *p++ = 100; *p++ = 60;
    *p++ = 0xFFFF; *p++ = 95; *p++ = 0;         /* Menue 95, Klasse       */
    p = ws(p, "Aus dem Speicher");
    *p++ = 8; *p++ = 400; *p++ = 0x0100;
    p = ws(p, "MS Shell Dlg");
    p = (WORD *)(((DWORD)p + 3) & ~3);
    *(DWORD *)p = 0; *(DWORD *)(p + 2) = 0;
    *(DWORD *)(p + 4) = WS_CHILD | WS_VISIBLE; p += 6;
    *p++ = 5; *p++ = 5; *p++ = 60; *p++ = 10; *(DWORD *)p = 10; p += 2;
    *p++ = 0xFFFF; *p++ = 0x82;
    p = ws(p, "Hallo");
    *p++ = 0;
    p = (WORD *)(((DWORD)p + 3) & ~3);
    *(DWORD *)p = 0; *(DWORD *)(p + 2) = 0;
    *(DWORD *)(p + 4) = WS_CHILD | WS_VISIBLE | WS_TABSTOP; p += 6;
    *p++ = 5; *p++ = 25; *p++ = 40; *p++ = 14; *(DWORD *)p = IDOK; p += 2;
    p = ws(p, "BUTTON");
    p = ws(p, "Gut");
    *p++ = 0;
}
static WORD *mx(WORD *p, DWORD typ, DWORD st, DWORD id, WORD ri, const char *t)
{
    p = (WORD *)(((DWORD)p + 3) & ~3);
    *(DWORD *)p = typ; *(DWORD *)(p + 2) = st; *(DWORD *)(p + 4) = id;
    p[6] = ri;
    p = ws(p + 7, t);
    if (ri & 1) {
        p = (WORD *)(((DWORD)p + 3) & ~3);
        *(DWORD *)p = 0;
        p += 2;
    }
    return p;
}
static void neu95(void)
{
    WORD *p = (WORD *)mem;
    HMENU m = LoadMenu(hi, MAKEINTRESOURCE(95));
    zeige("mx", m, 0);
    out("mx.weg", DestroyMenu(m));
    *p++ = 1; *p++ = 4;
    *(DWORD *)p = 0; p += 2;
    p = mx(p, 0, 0, 0, 1, "Auf");
    p = mx(p, 0, 0, 0, 1, "Zu");
    p = mx(p, 0, 8, 501, 0x80, "Innen");
    p = mx(p, 0, 0, 502, 0x80, "Danach");
    p = mx(p, 0, 0, 0, 0x81, "Letzt");
    p = mx(p, 0, 0, 503, 0, "Eins");
    p = mx(p, 0, 3, 504, 0x80, "Zwei");
    m = LoadMenuIndirect((MENUTEMPLATE *)mem);
    zeige("mxi", m, 0);
    DestroyMenu(m);
    out("dlg95", DialogBoxParam(hi, "DLG95", top, dlg95, 4242));
    vorlage95();
    out("mdlg95", DialogBoxIndirectParam(hi, (DLGTEMPLATE *)mem, top, dlg2, 322));
}

/* ---- Menues, Ressourcen --------------------------------------------------------- */
static void menues(void)
{
    HMENU m = GetMenu(top), s, p;
    char b[80];
    HACCEL a;
    HRSRC r;
    HGLOBAL g;
    WORD *w;
    MSG q;
    HBITMAP bm;
    BITMAP bi;
    int i;
    out("menu", IsMenu(m));
    out("menu.n", GetMenuItemCount(m));
    s = GetSubMenu(m, 0);
    out("menu.sub.n", GetMenuItemCount(s));
    out("menu.str.n", GetMenuString(s, 0, b, sizeof(b), MF_BYPOSITION));
    outs("menu.str", b);
    out("menu.id", GetMenuItemID(s, 0));
    out("menu.id.sep", GetMenuItemID(s, 1));
    out("menu.id.pop", GetMenuItemID(s, 4));
    outx("menu.state.grau", GetMenuState(m, 101, MF_BYCOMMAND));
    outx("menu.state.haken", GetMenuState(m, 102, MF_BYCOMMAND));
    outx("menu.state.pop", GetMenuState(s, 4, MF_BYPOSITION));
    outx("menu.state.fehlt", GetMenuState(m, 999, MF_BYCOMMAND));
    out("menu.check", CheckMenuItem(m, 100, MF_CHECKED));
    out("menu.check2", CheckMenuItem(m, 100, MF_UNCHECKED));
    out("menu.check.fehlt", CheckMenuItem(m, 999, MF_CHECKED));
    out("menu.enable", EnableMenuItem(m, 101, MF_ENABLED));
    out("menu.append", AppendMenu(s, MF_STRING, 120, "Neu dazu"));
    out("menu.insert", InsertMenu(m, 120, MF_BYCOMMAND, 119, "Davor"));
    out("menu.id5", GetMenuItemID(s, 5));
    AppendMenuA(s, MF_STRING, 0xE123, "E");
    out("menu.id.hoch", GetMenuItemID(s, GetMenuItemCount(s) - 1));
    out("menu.modify", ModifyMenu(m, 119, MF_BYCOMMAND | MF_GRAYED, 118, "Anders"));
    GetMenuString(m, 118, b, sizeof(b), MF_BYCOMMAND);
    outs("menu.anders", b);
    out("menu.del", DeleteMenu(m, 118, MF_BYCOMMAND));
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, 300, "Popup");
    out("menu.append.pop", AppendMenu(m, MF_POPUP, (UINT)p, "Mehr"));
    out("menu.sub2", GetSubMenu(m, 2) == p);
    out("menu.remove", RemoveMenu(m, 2, MF_BYPOSITION));
    out("menu.destroy", DestroyMenu(p));
    a = LoadAccelerators(hi, "TASTEN");
    out("acc", a != 0);
    memset(&q, 0, sizeof(q));
    q.hwnd = top;
    q.message = WM_KEYDOWN;
    q.wParam = VK_F2;
    q.lParam = 1;
    an = 1;
    out("acc.f2", TranslateAccelerator(top, a, &q));
    q.wParam = VK_F3;
    out("acc.f3", TranslateAccelerator(top, a, &q));
    q.message = WM_CHAR;
    q.wParam = 'x';
    out("acc.x", TranslateAccelerator(top, a, &q));
    spuraus("acc.cmd");
    an = 0;
    out("str.1", LoadString(hi, 1, b, sizeof(b)));
    outs("str.1.s", b);
    LoadString(hi, 15, b, sizeof(b));
    outs("str.15", b);
    out("str.kurz", LoadString(hi, 16, b, 5));
    outs("str.kurz.s", b);
    out("str.4000", LoadString(hi, 4000, b, sizeof(b)));
    out("str.fehlt", LoadString(hi, 77, b, sizeof(b)));
    r = FindResource(hi, "ROH", RT_RCDATA);
    out("res.size", SizeofResource(hi, r));
    g = LoadResource(hi, r);
    w = LockResource(g);
    fprintf(lg, "res = %u %u %.3s\n", w[0], w[1], (char *)&w[2]);
    out("res.fehlt", FindResource(hi, "NIX", RT_RCDATA) != 0);
    bm = LoadBitmap(hi, "BILD");
    out("bmp", GetObject(bm, sizeof(bi), &bi));
    fprintf(lg, "bmp.w = %ld %ld\n", bi.bmWidth, bi.bmHeight);
    {
        HDC d = CreateCompatibleDC(0);
        HGDIOBJ o = SelectObject(d, bm);
        for (i = 0; i < 8; i++)
            b[i] = GetPixel(d, i, 0) ? '1' : '0';
        b[8] = 0;
        outs("bmp.zeile0", b);
        for (i = 0; i < 8; i++)
            b[i] = GetPixel(d, i, 7) ? '1' : '0';
        outs("bmp.zeile7", b);
        SelectObject(d, o);
        DeleteDC(d);
    }
    DeleteObject(bm);
    out("icon", LoadIcon(hi, "GIBTSNICHT") != 0);
    out("icon.sys", LoadIcon(0, IDI_HAND) != 0);
}

/* ---- Zeichnen -------------------------------------------------------------------- */
static int CALLBACK schrift(const LOGFONT *f, const TEXTMETRIC *t, DWORD art, LPARAM l)
{
    if (f->lfFaceName[0] && f->lfFaceName[1])
        *(int *)l |= 1 | (t->tmHeight > 0 && t->tmHeight == f->lfHeight ? 2 : 0) | (art <= 7 ? 4 : 0);
    return 1;
}
static VOID CALLBACK punkt(int x, int y, LPARAM l)
{
    *(int *)l += x * 10 + y;
}
static void zeichnen(void)
{
    static struct { BITMAPINFOHEADER h; RGBQUAD q[4]; } bi;
    static BYTE bits[4 * 16], zur[4 * 16];
    HDC w = GetDC(top), d = CreateCompatibleDC(w);
    HBITMAP bm, alt;
    HFONT f;
    LOGFONT lf;
    LOGPEN lp;
    LOGBRUSH lb;
    SIZE z;
    POINT p;
    HRGN r1, r2;
    RECT r;
    HPEN pen;
    HBRUSH br;
    TEXTMETRIC t;
    int i, n;
    COLORREF c;
    out("gdi.dc", w && d);
    bm = CreateCompatibleBitmap(w, 40, 30);
    alt = SelectObject(d, bm);
    out("gdi.alt", alt != 0);
    PatBlt(d, 0, 0, 40, 30, WHITENESS);
    br = CreateSolidBrush(RGB(255, 0, 0));
    out("gdi.lb", GetObject(br, sizeof(lb), &lb));
    outx("gdi.lb.farbe", lb.lbColor);
    SetRect(&r, 5, 5, 15, 15);
    out("gdi.fill", FillRect(d, &r, br) != 0);
    outx("gdi.px.rot", GetPixel(d, 5, 5));
    outx("gdi.px.weiss", GetPixel(d, 15, 15));
    outx("gdi.setpixel", SetPixel(d, 20, 20, RGB(0, 0, 255)));
    pen = CreatePen(PS_DASH, 1, RGB(0, 128, 0));
    out("gdi.lp", GetObject(pen, sizeof(lp), &lp));
    fprintf(lg, "gdi.lp.w = %u %ld %08lX\n", lp.lopnStyle, lp.lopnWidth.x, lp.lopnColor);
    out("gdi.moveto", MoveToEx(d, 3, 4, &p));
    MoveToEx(d, 7, 8, &p);
    fprintf(lg, "gdi.pos = %ld %ld\n", p.x, p.y);
    out("gdi.lineto", LineTo(d, 12, 8));
    GetCurrentPositionEx(d, &p);
    fprintf(lg, "gdi.pos2 = %ld %ld\n", p.x, p.y);
    out("gdi.rop", SetROP2(d, R2_XORPEN));
    out("gdi.bkmode", SetBkMode(d, TRANSPARENT));
    outx("gdi.text", SetTextColor(d, RGB(1, 2, 3)));
    outx("gdi.text2", GetTextColor(d));
    outx("gdi.align", SetTextAlign(d, TA_RIGHT));
    out("gdi.map", SetMapMode(d, MM_ANISOTROPIC));
    SetWindowExtEx(d, 100, 100, &z);
    fprintf(lg, "gdi.wext = %ld %ld\n", z.cx, z.cy);
    SetViewportExtEx(d, 200, 50, 0);
    SetViewportOrgEx(d, 3, 4, &p);
    p.x = 10; p.y = 20;
    LPtoDP(d, &p, 1);
    fprintf(lg, "gdi.lptodp = %ld %ld\n", p.x, p.y);
    SetMapMode(d, MM_TEXT);
    SetViewportOrgEx(d, 0, 0, 0);
    i = SaveDC(d);
    out("gdi.save", i);
    out("gdi.restore", RestoreDC(d, -1));
    r1 = CreateRectRgn(0, 0, 10, 10);
    r2 = CreateRectRgn(5, 5, 20, 20);
    out("rgn.and", CombineRgn(r1, r1, r2, RGN_AND));
    out("rgn.box", GetRgnBox(r1, &r));
    outr("rgn.box.r", &r);
    out("rgn.in", PtInRegion(r1, 6, 6) * 10 + PtInRegion(r1, 2, 2));
    out("rgn.xor", CombineRgn(r1, r1, r2, RGN_XOR));
    out("rgn.gleich", EqualRgn(r1, r2));
    out("rgn.clip", SelectClipRgn(d, r2));
    out("rgn.clipbox", GetClipBox(d, &r));
    outr("rgn.clipbox.r", &r);
    out("rgn.vis", RectVisible(d, &r));
    SelectClipRgn(d, 0);
    DeleteObject(r1);
    DeleteObject(r2);
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -20;
    lf.lfWeight = FW_BOLD;
    lf.lfItalic = 1;
    strcpy(lf.lfFaceName, "Arial");
    f = CreateFontIndirect(&lf);
    memset(&lf, 0, sizeof(lf));
    out("font", GetObject(f, sizeof(lf), &lf));
    fprintf(lg, "font.w = %ld %ld %d %s\n", lf.lfHeight, lf.lfWeight, lf.lfItalic, lf.lfFaceName);
    f = SelectObject(d, f);
    out("font.tm", GetTextMetrics(d, &t));
    fprintf(lg, "font.tm.w = %d %ld %d\n", t.tmHeight > 18 && t.tmHeight < 28, t.tmHeight - t.tmInternalLeading, t.tmItalic != 0);
    GetTextExtentPoint(d, "Breite", 6, &z);
    out("font.ext", z.cy == t.tmHeight && z.cx > 40 && z.cx < 90);
    DeleteObject(SelectObject(d, f));
    n = 0;
    EnumFontFamilies(w, 0, (FONTENUMPROC)schrift, (LPARAM)&n);
    out("font.enum", n);
    n = 0;
    out("dda", LineDDA(0, 0, 3, 0, (LINEDDAPROC)punkt, (LPARAM)&n));
    out("dda.sum", n);
    /* DIB */
    bi.h.biSize = sizeof(bi.h);
    bi.h.biWidth = 8;
    bi.h.biHeight = 4;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 1;
    bi.q[1].rgbRed = bi.q[1].rgbGreen = bi.q[1].rgbBlue = 255;
    for (i = 0; i < 4; i++)
        bits[i * 4] = (BYTE)(0x81 >> i);
    DeleteObject(SelectObject(d, alt));
    bm = CreateDIBitmap(w, &bi.h, CBM_INIT, bits, (BITMAPINFO *)&bi, DIB_RGB_COLORS);
    out("dib", bm != 0);
    out("dib.get", GetDIBits(w, bm, 0, 4, zur, (BITMAPINFO *)&bi, DIB_RGB_COLORS));
    out("dib.gleich", zur[0] == 0x81 && zur[4] == 0x40 && zur[8] == 0x20 && zur[12] == 0x10);
    fprintf(lg, "dib.bits = %02X %02X %02X %02X\n", zur[0], zur[4], zur[8], zur[12]);
    memset(&bi.h.biWidth, 0, sizeof(bi.h) - 4);
    out("dib.info", GetDIBits(w, bm, 0, 0, 0, (BITMAPINFO *)&bi, DIB_RGB_COLORS) != 0);
    fprintf(lg, "dib.info.w = %ld %ld\n", bi.h.biWidth, bi.h.biHeight);
    DeleteObject(bm);
    bm = CreateCompatibleBitmap(w, 16, 16);
    alt = SelectObject(d, bm);
    PatBlt(d, 0, 0, 16, 16, BLACKNESS);
    bi.h.biWidth = 8;
    bi.h.biHeight = 4;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 1;
    bi.h.biCompression = bi.h.biSizeImage = bi.h.biClrUsed = bi.h.biClrImportant = 0;
    out("dib.setdev", SetDIBitsToDevice(d, 2, 3, 8, 4, 0, 0, 0, 4, bits, (BITMAPINFO *)&bi, DIB_RGB_COLORS));
    outx("dib.px", GetPixel(d, 2, 6));
    outx("dib.px2", GetPixel(d, 3, 6));
    out("dib.stretch", StretchDIBits(d, 0, 0, 16, 8, 0, 0, 8, 4, bits, (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY) != 0);
    outx("dib.str.px", GetPixel(d, 1, 7));
    out("blt", BitBlt(d, 8, 8, 8, 8, d, 0, 0, SRCINVERT));
    c = GetNearestColor(d, RGB(255, 255, 255));
    outx("nah", c);
    SelectObject(d, alt);
    DeleteObject(bm);
    DeleteObject(br);
    DeleteObject(pen);
    out("caps.typ", GetDeviceCaps(w, TECHNOLOGY));
    out("caps.x", GetDeviceCaps(w, HORZRES) == GetSystemMetrics(SM_CXSCREEN));
    out("dc.weg", DeleteDC(d));
    out("dc.frei", ReleaseDC(top, w));
    {                                   /* Metadatei                      */
        HDC m = CreateMetaFile(0);
        HMETAFILE h;
        Rectangle(m, 1, 2, 3, 4);
        h = CloseMetaFile(m);
        out("mf", h != 0);
        out("mf.bits", GetMetaFileBitsEx(h, 0, 0));
        out("mf.weg", DeleteMetaFile(h));
    }
}

/* ---- Rechtecke, Texte, Zwischenablage, Registrierung ------------------------------ */
/* Metadatei Satz fuer Satz */
static int CALLBACK satz(HDC dc, HANDLETABLE *t, METARECORD *r, int n, LPARAM lp)
{
    long *z = (long *)lp;
    z[0]++;
    z[1] = z[1] * 3 + r->rdFunction;
    z[2] += r->rdSize;
    z[3] = n;
    PlayMetaFileRecord(dc, t, r, n);
    return z[0] < z[4];
}
static void metadatei(void)
{
    HDC m = CreateMetaFile(0), dc = CreateCompatibleDC(0);
    HBITMAP b = CreateCompatibleBitmap(GetDC(top), 20, 20);
    HBRUSH br = CreateSolidBrush(RGB(255, 0, 0));
    HMETAFILE f;
    long z[5];
    SelectObject(m, br);
    SelectObject(m, GetStockObject(NULL_PEN));
    Rectangle(m, 2, 2, 12, 12);
    f = CloseMetaFile(m);
    SelectObject(dc, b);
    PatBlt(dc, 0, 0, 20, 20, WHITENESS);
    memset(z, 0, sizeof(z));
    z[4] = 100;
    out("mf.enum", EnumMetaFile(dc, f, satz, (LPARAM)z));
    out("mf.saetze", z[0]);
    out("mf.art", z[1]);
    out("mf.worte", z[2]);
    out("mf.griffe", z[3]);
    out("mf.innen", GetPixel(dc, 5, 5));
    out("mf.aussen", GetPixel(dc, 15, 15));
    memset(z, 0, sizeof(z));
    z[4] = 2;
    out("mf.abbruch", EnumMetaFile(dc, f, satz, (LPARAM)z));
    out("mf.saetze2", z[0]);
    DeleteMetaFile(f);
    DeleteDC(dc);
    DeleteObject(b);
    DeleteObject(br);
}

static void rest(void)
{
    RECT a, b, r;
    POINT p;
    char t[80];
    HGLOBAL g;
    char *q;
    HKEY k, k2;
    DWORD n, ty, dw;
    SetRect(&a, 0, 0, 10, 10);
    SetRect(&b, 5, 5, 20, 20);
    out("rc.schnitt", IntersectRect(&r, &a, &b));
    outr("rc.schnitt.r", &r);
    UnionRect(&r, &a, &b);
    outr("rc.verein", &r);
    out("rc.minus", SubtractRect(&r, &a, &b));
    outr("rc.minus.r", &r);
    InflateRect(&r, -100000, 5);
    outr("rc.weit", &r);
    p.x = 10; p.y = 5;
    out("rc.punkt", PtInRect(&a, p));
    out("ws", wsprintf(t, "%05d|%-6s|%#x|%c|%lu|%.2s|%%|%8.3X", -42, "ab", 255, 'z', 0xFFFFFFFF, "xyz", 0x1F));
    outs("ws.s", t);
    strcpy(t, "Gr\374\337e");
    outs("upper", CharUpper(t));
    outs("lower", CharLower(t));
    outx("upper.c", (DWORD)CharUpper((LPSTR)0xE4));
    out("alpha", IsCharAlpha('\344') != 0);
    out("cb.open", OpenClipboard(top));
    out("cb.empty", EmptyClipboard());
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, 20);
    q = GlobalLock(g);
    strcpy(q, "Ablage");
    GlobalUnlock(g);
    out("cb.set", SetClipboardData(CF_TEXT, g) != 0);
    out("cb.close", CloseClipboard());
    out("cb.da", IsClipboardFormatAvailable(CF_TEXT));
    OpenClipboard(top);
    g = GetClipboardData(CF_TEXT);
    q = g ? GlobalLock(g) : 0;
    outs("cb.get", q);
    if (g) GlobalUnlock(g);
    out("cb.enum", EnumClipboardFormats(0));
    CloseClipboard();
    n = RegisterClipboardFormat("W32U Format");
    out("cb.reg", n >= 0xC000);
    out("cb.name", GetClipboardFormatName(n, t, sizeof(t)));
    outs("cb.name.s", t);
    out("reg.create", RegCreateKeyEx(HKEY_CURRENT_USER, "Software\\W32UTEST", 0, 0, 0, KEY_ALL_ACCESS, 0, &k, 0));
    out("reg.set", RegSetValueEx(k, "Text", 0, REG_SZ, (BYTE *)"Wert", 5));
    dw = 0xFEDCBA98;
    out("reg.setdw", RegSetValueEx(k, "Zahl", 0, REG_DWORD, (BYTE *)&dw, 4));
    n = sizeof(t);
    out("reg.get", RegQueryValueEx(k, "Text", 0, &ty, (BYTE *)t, &n));
    fprintf(lg, "reg.get.w = %lu %lu %s\n", ty, n, t);
    n = 4;
    dw = 0;
    out("reg.getdw", RegQueryValueEx(k, "Zahl", 0, &ty, (BYTE *)&dw, &n));
    fprintf(lg, "reg.getdw.w = %lu %lu %08lX\n", ty, n, dw);
    n = 2;
    out("reg.klein", RegQueryValueEx(k, "Text", 0, &ty, (BYTE *)t, &n));
    out("reg.klein.n", n);
    out("reg.fehlt", RegQueryValueEx(k, "Nix", 0, 0, 0, 0));
    out("reg.sub", RegCreateKey(k, "Unter", &k2));
    RegCloseKey(k2);
    out("reg.enum", RegEnumKey(k, 0, t, sizeof(t)));
    outs("reg.enum.s", t);
    out("reg.enum.ende", RegEnumKey(k, 1, t, sizeof(t)));
    n = sizeof(t);
    out("reg.enumval", RegEnumValue(k, 0, t, &n, 0, &ty, 0, 0));
    outs("reg.enumval.s", t);
    out("reg.delval", RegDeleteValue(k, "Text"));
    out("reg.delsub", RegDeleteKey(k, "Unter"));
    out("reg.close", RegCloseKey(k));
    out("reg.del", RegDeleteKey(HKEY_CURRENT_USER, "Software\\W32UTEST"));
    out("reg.weg", RegOpenKeyEx(HKEY_CURRENT_USER, "Software\\W32UTEST", 0, KEY_READ, &k));
    out("metrik", GetSystemMetrics(SM_CXICON) * 1000 + GetSystemMetrics(SM_CYCURSOR));
    out("desktop", GetDesktopWindow() != 0 && GetParent(top) == 0);
}

/* Kombinationsfeld: wann ist der Text ausgewaehlt? (UltraEdit "Replace") */
static void kombi(void)
{
    HWND c = CreateWindow("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN, 5, 5, 100, 100, top, (HMENU)77, hi, 0);
    SendMessage(c, CB_ADDSTRING, 0, (LPARAM)"Eins");
    SendMessage(c, CB_ADDSTRING, 0, (LPARAM)"Drei");
    ShowWindow(top, SW_SHOW);
    SetFocus(top);
    SendMessage(c, CB_SETCURSEL, 0, 0);
    outx("kombi.ohne", SendMessage(c, CB_GETEDITSEL, 0, 0));
    SetFocus(c);
    outx("kombi.fokus", SendMessage(c, CB_GETEDITSEL, 0, 0));
    SetWindowText(c, "Vier5");
    outx("kombi.text", SendMessage(c, CB_GETEDITSEL, 0, 0));
    SendMessage(c, CB_SETCURSEL, 1, 0);
    outx("kombi.cursel", SendMessage(c, CB_GETEDITSEL, 0, 0));
    SendMessage(c, CB_SETEDITSEL, 0, MAKELPARAM(1, 2));    /* # 3.1: weg/alles, NT: bleibt */
    SetFocus(top);
    outx("# kombi.weg", SendMessage(c, CB_GETEDITSEL, 0, 0));
    SetFocus(c);
    outx("# kombi.wieder", SendMessage(c, CB_GETEDITSEL, 0, 0));
    DestroyWindow(c);
}

/* Bilder in Text- und Knopffeldern (Windows 95) */
#ifndef STM_SETIMAGE
#define STM_SETIMAGE 0x0172
#define STM_GETIMAGE 0x0173
#endif
static int kl_n;
static LRESULT CALLBACK bild_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_COMMAND)
        kl_n += LOWORD(w) * 10 + HIWORD(w);
    return DefWindowProc(h, m, w, l);
}
static void bilder(void)
{
    WNDCLASS wc;
    HWND p, c;
    HBITMAP b1 = CreateBitmap(20, 10, 1, 1, 0), b2 = CreateBitmap(33, 17, 1, 1, 0);
    HICON ic = LoadIcon(0, IDI_APPLICATION);
    RECT r;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = bild_proc;
    wc.hInstance = hi;
    wc.lpszClassName = "w32uBild";
    RegisterClass(&wc);
    p = CreateWindow("w32uBild", "", WS_OVERLAPPED | WS_VISIBLE, 0, 0, 200, 200, 0, 0, hi, 0);
    c = CreateWindow("STATIC", "", WS_CHILD | WS_VISIBLE | 0x0E, 5, 5, 50, 50, p, (HMENU)5, hi, 0);
    out("bild.alt", SendMessage(c, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)b1));
    out("bild.ist", SendMessage(c, STM_GETIMAGE, IMAGE_BITMAP, 0) == (LRESULT)b1);
    GetClientRect(c, &r);
    out("bild.gross", r.right * 1000 + r.bottom);
    out("bild.neu", SendMessage(c, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)b2) == (LRESULT)b1);
    GetClientRect(c, &r);
    out("bild.gross2", r.right * 1000 + r.bottom);
    DestroyWindow(c);
    c = CreateWindow("STATIC", "", WS_CHILD | WS_VISIBLE | 0x0E | 0x200, 5, 5, 50, 50, p, (HMENU)5, hi, 0);
    SendMessage(c, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)b2);
    GetClientRect(c, &r);
    out("bild.mitte", r.right * 1000 + r.bottom);
    DestroyWindow(c);
    c = CreateWindow("STATIC", "x", WS_CHILD | WS_VISIBLE | 0x100, 5, 5, 50, 50, p, (HMENU)5, hi, 0);
    kl_n = 0;
    SendMessage(c, WM_LBUTTONDOWN, 1, 0);
    out("bild.klick", kl_n);
    SendMessage(c, WM_LBUTTONDBLCLK, 1, 0);
    out("bild.doppelt", kl_n);
    DestroyWindow(c);
    c = CreateWindow("BUTTON", "x", WS_CHILD | WS_VISIBLE | 0x40, 5, 5, 50, 50, p, (HMENU)7, hi, 0);
    out("knopf.alt", SendMessage(c, 0x00F7, IMAGE_ICON, (LPARAM)ic));
    out("knopf.ist", SendMessage(c, 0x00F6, IMAGE_ICON, 0) == (LRESULT)ic);
    UpdateWindow(p);
    kl_n = 0;
    SendMessage(c, 0x00F5, 0, 0);
    out("knopf.klick", kl_n);
    DestroyWindow(p);
    UnregisterClass("w32uBild", hi);
    DeleteObject(b1);
    DeleteObject(b2);
}

/* ---- Funde an fremden Programmen, 86Box-Nachtest (docs/WIN32S.md) -------- */
static int npost;
static BOOL CALLBACK dlgerg(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 1) {             /* setzt ein Ergebnis              */
        SetWindowLong(h, DWL_MSGRESULT, 77);
        return TRUE;
    }
    if (m == WM_USER + 2)               /* setzt keines: 0, nicht 77       */
        return TRUE;
    return FALSE;
}
static LRESULT CALLBACK postz(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 9)
        npost++;
    return DefWindowProc(h, m, w, l);
}
static void nachtest(void)
{
    WNDCLASS c;
    HWND a, b, d, li;
    MSG m;
    HKEY k;
    DWORD di = 0, i;
    BYTE ks[256];
    static HWND viele[100];
    HANDLE f;
    char t[MAX_PATH];
    struct { DLGTEMPLATE t; WORD x[4]; } v;

    memset(&c, 0, sizeof(c));           /* Post fuer ein totes Fenster     */
    c.lpfnWndProc = postz;
    c.hInstance = hi;
    c.lpszClassName = "w32uPost";
    RegisterClass(&c);
    a = CreateWindow("w32uPost", "", WS_CHILD, 0, 0, 10, 10, top, 0, hi, 0);
    PostMessage(a, WM_USER + 9, 0, 0);
    DestroyWindow(a);
    b = CreateWindow("w32uPost", "", WS_CHILD, 0, 0, 10, 10, top, 0, hi, 0);
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
    out("post.tot", npost);
    PostMessage(b, WM_USER + 9, 0, 0);
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
    out("post.lebt", npost);
    a = CreateWindow("w32uPost", "", WS_CHILD, 0, 0, 10, 10, top, 0, hi, 0);
    PostMessage(a, WM_QUIT, 5, 0);      /* WM_QUIT an ein eigenes Fenster  */
    DestroyWindow(b);
    for (i = 0; i < 20 && PeekMessage(&m, 0, 0, 0, PM_REMOVE) && m.message != WM_QUIT; i++)
        ;
    out("post.quit", m.message == WM_QUIT ? (long)m.wParam : -1);
    DestroyWindow(a);
    UnregisterClass("w32uPost", hi);

    for (i = 0; i < 100; i++) {         /* viele Fenster, je vier Werte    */
        viele[i] = CreateWindow("STATIC", "", WS_CHILD, 0, 0, 5, 5, top, 0, hi, 0);
        SetProp(viele[i], "w32uA", (HANDLE)(0x10001 + i));
        SetProp(viele[i], "w32uB", (HANDLE)(0x20001 + i));
    }
    for (di = i = 0; i < 100; i++)
        di += GetProp(viele[i], "w32uA") == (HANDLE)(0x10001 + i) && GetProp(viele[i], "w32uB") == (HANDLE)(0x20001 + i);
    out("prop.viele", di);
    out("prop.weg", (long)RemoveProp(viele[50], "w32uA"));
    out("prop.weg2", (long)GetProp(viele[50], "w32uA"));
    out("prop.bleibt", (long)GetProp(viele[50], "w32uB"));
    for (i = 0; i < 100; i++)
        DestroyWindow(viele[i]);
    di = 0;

    memset(&v, 0, sizeof(v));           /* Ergebnis der Dialogprozedur     */
    v.t.style = WS_POPUP;
    v.t.cx = v.t.cy = 20;
    d = CreateDialogIndirect(hi, &v.t, top, dlgerg);
    out("dlg.erg.1", SendMessage(d, WM_USER + 1, 0, 0));
    out("dlg.erg.2", SendMessage(d, WM_USER + 2, 0, 0));
    DestroyWindow(d);

    GetKeyboardState(ks);               /* SetKeyboardState                */
    ks[VK_CAPITAL] = 1;
    ks[VK_CONTROL] = 0x80;
    out("tast.setzen", SetKeyboardState(ks));
    out("tast.strg", GetKeyState(VK_CONTROL) < 0);
    out("tast.fest", GetKeyState(VK_CAPITAL) & 1);
    memset(ks, 0, sizeof(ks));
    SetKeyboardState(ks);
    out("tast.weg", GetKeyState(VK_CONTROL) < 0);

    out("reg.neu", RegCreateKeyEx(HKEY_CURRENT_USER, "Software\\AT-DOS-Probe", 0, 0, 0, KEY_ALL_ACCESS, 0, &k, &di));
    out("reg.neu.art", di);
    RegCloseKey(k);
    out("reg.da", RegCreateKeyEx(HKEY_CURRENT_USER, "Software\\AT-DOS-Probe", 0, 0, 0, KEY_ALL_ACCESS, 0, &k, &di));
    out("reg.da.art", di);
    RegCloseKey(k);
    out("reg.weg", RegDeleteKey(HKEY_CURRENT_USER, "Software\\AT-DOS-Probe"));

    CreateDirectory("W32UDIR", 0);      /* Dateiliste                      */
    for (i = 0; i < 3; i++) {
        wsprintf(t, "W32UDIR\\%s", i == 0 ? "A.TXT" : i == 1 ? "B.TXT" : "C.DAT");
        f = CreateFile(t, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        CloseHandle(f);
    }
    li = CreateWindow("LISTBOX", "", WS_CHILD | LBS_SORT, 0, 0, 100, 100, top, 0, hi, 0);
    out("lb.dir", SendMessage(li, LB_DIR, 0, (LPARAM)"W32UDIR\\*.TXT"));
    out("lb.dir.n", SendMessage(li, LB_GETCOUNT, 0, 0));
    SendMessage(li, LB_GETTEXT, 0, (LPARAM)t);
    outs("lb.dir.0", CharUpper(t));
    out("lb.addfile", SendMessage(li, LB_ADDFILE, 0, (LPARAM)"W32UDIR\\C.DAT"));
    out("lb.addfile.n", SendMessage(li, LB_GETCOUNT, 0, 0));
    out("lb.dir.fehlt", SendMessage(li, LB_DIR, 0, (LPARAM)"W32UDIR\\*.XYZ"));
    DestroyWindow(li);
    DeleteFile("W32UDIR\\A.TXT");
    DeleteFile("W32UDIR\\B.TXT");
    DeleteFile("W32UDIR\\C.DAT");
    RemoveDirectory("W32UDIR");
}

int PASCAL WinMain(HINSTANCE i, HINSTANCE v, LPSTR cmd, int show)
{
    hi = i;
    lg = fopen("W32UTEST.LOG", "w");
    fenster();
    senden();
    elemente();
    dialoge();
    neu95();
    menues();
    zeichnen();
    metadatei();
    rest();
    kombi();
    bilder();
    nachtest();
    out("destroy", DestroyWindow(top));
    out("unreg", UnregisterClass("w32uTop", hi));
    outs("ende", "ja");
    fclose(lg);
    if (!strstr(cmd, "/S"))
        MessageBox(0, "Fertig: W32UTEST.LOG", "W32UTEST", MB_OK);
    return 0;
}
