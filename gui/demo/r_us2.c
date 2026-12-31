/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_US2.EXE (docs/WIN16-TEST.md): Raender von
 * USER, die R_USER, R_MSG, R_CTL und R_DLG nicht messen - Menues mit vielen
 * Punkten und langen Texten, Textfelder nahe 64 KB, volle Listen, gescheiterte
 * Fenster, Klassendaten, Meldungsfenster mit Tasten, Bildlaufleiste mit der
 * Maus, GrayString, Schnittstellen (BuildCommDCB). Nur Zahlen und Texte.
 */
#include "w16log.h"

#pragma aux regcall "^" __parm [__ax] [__bx] [__cx] [__dx] __value [__ax] __modify []
void __far mouse_event(UINT ax, UINT bx, UINT cx, UINT dx);
#pragma aux (regcall) mouse_event
void __far keybd_event(UINT ax, UINT bx);
#pragma aux (regcall) keybd_event

static HINSTANCE inst;
static HWND mw;                         /* Hauptfenster                    */
static char s[300], nm[40];
static char seq[200];
static int nseq;

static void add(LPCSTR t)
{
    while (*t && nseq < sizeof(seq) - 1)
        seq[nseq++] = *t++;
    seq[nseq] = 0;
}
static void sq0(void) { nseq = 0; seq[0] = 0; }
static void sq(LPCSTR k) { lg_raw(k, seq[0] ? seq : "-"); }
static void pump(void)
{
    MSG m;
    int i;
    for (i = 0; i < 60; i++)
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
}
static void fill(LPSTR p, char c, unsigned n)
{
    while (n--)
        *p++ = c;
    *p = 0;
}

/* ---- Fenster fuer alles: merkt sich, was ankommt ---- */
static int log_on, cr_ret = 0, nc_ret = 1, abfr;
static int zug_n, zug_alt, zug_pos;
static int track;                       /* Bildlauf: 1 = Lage mitfuehren   */
LRESULT CALLBACK __export WProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[40];
    if (log_on & 1)
        switch (m) {
        case WM_NCCREATE: add("NCC "); break;
        case WM_CREATE: add("C "); break;
        case WM_DESTROY: add("D "); break;
        case WM_NCDESTROY: add("NCD "); break;
        }
    if ((log_on & 2) && m == WM_COMMAND) {
        wsprintf(b, "%u:%u ", w, HIWORD(l));
        add(b);
    }
    if ((log_on & 4) && (m == WM_VSCROLL || m == WM_HSCROLL)) {
        int p = GetScrollPos(h, m == WM_VSCROLL ? SB_VERT : SB_HORZ);
        wsprintf(b, "%u ", w);
        if (nseq < 60)
            add(b);
        if (w == SB_THUMBTRACK && !zug_n++) /* erste Meldung: noch alte Lage? */
            zug_alt = p == 0 && LOWORD(l) > 0;
        if (w == SB_THUMBPOSITION)
            zug_pos = LOWORD(l);
        if (track && (w == SB_THUMBTRACK || w == SB_THUMBPOSITION))
            SetScrollPos(h, SB_VERT, LOWORD(l), TRUE);
    }
    if ((log_on & 8) && (m == WM_VKEYTOITEM || m == WM_CHARTOITEM)) {
        wsprintf(b, "%s(%X,%d) ", m == WM_VKEYTOITEM ? (LPSTR)"VK" : (LPSTR)"CH", w, HIWORD(l));
        add(b);
        return abfr;
    }
    if (m == WM_NCCREATE && !nc_ret)
        return 0;
    if (m == WM_CREATE && cr_ret)
        return cr_ret;
    return DefWindowProc(h, m, w, l);
}

/* ---- Menues ---- */
static void t_menu(void)
{
    HMENU m = CreateMenu(), p = CreatePopupMenu(), q = CreatePopupMenu(), r;
    int i, n;
    lg_group("Menue");
    for (i = 0; i < 60; i++) {
        wsprintf(s, "Punkt %d", i);
        if (!AppendMenu(p, MF_STRING, 1000 + i, s))
            break;
    }
    lg_num("viele", GetMenuItemCount(p));
    lg_num("viele.letzter", (int)GetMenuItemID(p, 59));
    fill(s, 'x', 100);
    lg_num("lang.an", AppendMenu(m, MF_STRING, 50, s) != 0);
    fill(s, 0, 10);
    n = GetMenuString(m, 50, s, 200, MF_BYCOMMAND);
    lg_num("lang.n", n);
    lg_num("lang.len", lstrlen(s));
    lg_num("text.kurz", GetMenuString(m, 50, s, 5, MF_BYCOMMAND));
    lg_str("text.kurz.s", s);
    lg_num("popup.an", AppendMenu(m, MF_POPUP, (UINT)q, "&Popup") != 0);
    AppendMenu(m, MF_SEPARATOR, 0, 0);
    AppendMenu(m, MF_STRING, 51, "Ende");
    lg_num("ID.popup", (int)GetMenuItemID(m, 1));
    lg_num("ID.trenner", (int)GetMenuItemID(m, 2));
    lg_num("ID.hinter", (int)GetMenuItemID(m, 9));
    lg_hex("Stand.popup.leer", GetMenuState(m, 1, MF_BYPOSITION));
    AppendMenu(q, MF_STRING, 60, "A");
    AppendMenu(q, MF_STRING | MF_GRAYED, 61, "B");
    lg_hex("Stand.popup", GetMenuState(m, 1, MF_BYPOSITION));
    lg_hex("Stand.trenner", GetMenuState(m, 2, MF_BYPOSITION));
    lg_hex("Stand.tief", GetMenuState(m, 61, MF_BYCOMMAND));
    lg_hex("Stand.popup.ID", GetMenuState(m, (UINT)q, MF_BYCOMMAND));
    lg_hex("Stand.fehlt", GetMenuState(m, 999, MF_BYCOMMAND));
    lg_num("Haken.fehlt", CheckMenuItem(m, 999, MF_CHECKED));
    lg_num("Haken.1", (int)CheckMenuItem(m, 60, MF_CHECKED));
    lg_num("Haken.2", (int)CheckMenuItem(m, 60, MF_CHECKED));
    lg_num("Grau.fehlt", (int)EnableMenuItem(m, 999, MF_GRAYED));
    lg_num("Grau.1", (int)EnableMenuItem(m, 60, MF_GRAYED));
    lg_num("Grau.2", (int)EnableMenuItem(m, 60, MF_ENABLED));
    lg_num("Einf.vor", InsertMenu(m, 61, MF_BYCOMMAND | MF_STRING, 62, "C") != 0);
    lg_num("Einf.vor.n", GetMenuItemCount(q));
    lg_num("Einf.vor.ID", (int)GetMenuItemID(q, 1));
    lg_num("Einf.fehlt", InsertMenu(m, 999, MF_BYCOMMAND | MF_STRING, 63, "D") != 0);
    lg_num("Einf.fehlt.n", GetMenuItemCount(m));
    lg_num("Einf.hinter", InsertMenu(m, 99, MF_BYPOSITION | MF_STRING, 64, "E") != 0);
    lg_num("Einf.hinter.n", GetMenuItemCount(m));
    lg_num("Einf.ende", InsertMenu(m, (UINT)-1, MF_BYPOSITION | MF_STRING, 65, "F") != 0);
    lg_num("Einf.ende.n", GetMenuItemCount(m));
    lg_num("Aend.popup", ModifyMenu(m, 1, MF_BYPOSITION | MF_STRING, 70, "G") != 0);
    lg_yes("Aend.popup.lebt", IsMenu(q));
    lg_hex("Aend.Stand", GetMenuState(m, 1, MF_BYPOSITION));
    lg_num("Aend.fehlt", ModifyMenu(m, 998, MF_BYCOMMAND | MF_STRING, 70, "G") != 0);
    lg_num("Entf.fehlt", RemoveMenu(m, 998, MF_BYCOMMAND) != 0);
    lg_num("Entf.pos", RemoveMenu(m, 98, MF_BYPOSITION) != 0);
    r = CreatePopupMenu();
    AppendMenu(m, MF_POPUP, (UINT)r, "R");
    n = GetMenuItemCount(m);
    lg_num("Entf.popup", RemoveMenu(m, n - 1, MF_BYPOSITION) != 0);
    lg_yes("Entf.popup.lebt", IsMenu(r));
    AppendMenu(m, MF_POPUP, (UINT)r, "R");
    lg_num("Loe.popup", DeleteMenu(m, n - 1, MF_BYPOSITION) != 0);
    lg_yes("Loe.popup.lebt", IsMenu(r));
    lg_num("Zerst.1", DestroyMenu(m) != 0);
    lg_num("Zerst.2", DestroyMenu(m) != 0);
    lg_num("Zerst.0", DestroyMenu(0) != 0);
    lg_num("Zahl.0", GetMenuItemCount(0));
    lg_num("Zahl.tot", GetMenuItemCount(m));
    DestroyMenu(p);
}

/* ---- Textfelder ---- */
static HWND ed(DWORD st)
{
    return CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | st, 10, 10, 200, 60,
                        mw, (HMENU)7, inst, NULL);
}
static void ed_chars(HWND e, LPCSTR t)
{
    for (; *t; t++)
        SendMessage(e, WM_CHAR, (BYTE)*t, 1);
}
static void t_edit(void)
{
    HWND e;
    HGLOBAL g;
    LPSTR p;
    WORD w[60];
    lg_group("Edit");
    e = ed(0);
    SetWindowText(e, "Hallo Welt");
    *(WORD *)s = 100;
    lg_num("Zeile.1zeilig.3", (int)SendMessage(e, EM_GETLINE, 3, (LPARAM)(LPSTR)s));
    lg_num("AnzZeilen", (int)SendMessage(e, EM_GETLINECOUNT, 0, 0));
    lg_num("Undo.leer", (int)SendMessage(e, EM_UNDO, 0, 0));
    lg_num("KannUndo", (int)SendMessage(e, EM_CANUNDO, 0, 0));
    SendMessage(e, EM_SETSEL, 0, MAKELONG(5, 2));
    lg_hex("Sel.verkehrt", SendMessage(e, EM_GETSEL, 0, 0));
    SendMessage(e, EM_SETSEL, 0, MAKELONG(3, 500));
    lg_hex("Sel.zuweit", SendMessage(e, EM_GETSEL, 0, 0));
    SendMessage(e, EM_SETSEL, 0, MAKELONG(0, 5));
    lg_num("ZLaenge.-1", (int)SendMessage(e, EM_LINELENGTH, (WPARAM)-1, 0));
    log_on = 2; sq0();
    SendMessage(e, EM_REPLACESEL, 0, (LPARAM)(LPSTR)"Guten");
    sq("Meld.replacesel"); sq0();
    SendMessage(e, WM_CHAR, 'x', 1);
    sq("Meld.char"); sq0();
    lg_num("Undo.char", (int)SendMessage(e, EM_UNDO, 0, 0));
    sq("Meld.undo"); sq0();
    SetWindowText(e, "neu");
    sq("Meld.settext"); sq0();
    SendMessage(e, EM_SETSEL, 0, MAKELONG(0, 3));
    SendMessage(e, WM_CLEAR, 0, 0);
    sq("Meld.clear"); sq0();
    SendMessage(e, WM_CLEAR, 0, 0);
    sq("Meld.clear.leer"); sq0();
    SendMessage(e, EM_LIMITTEXT, 3, 0);
    ed_chars(e, "abcd");
    sq("Meld.grenze"); sq0();
    GetWindowText(e, s, 100);
    lg_str("Text.grenze", s);
    SetWindowText(e, "laenger als drei");
    lg_num("SetText.grenze", GetWindowTextLength(e));
    log_on = 0;
    SetWindowText(e, "");
    SendMessage(e, EM_LIMITTEXT, 0, 0);
    ed_chars(e, "a\x7f" "b\x01" "c\x0a" "d\x1a" "e");
    GetWindowText(e, s, 100);
    lg_str("Steuer.1zeilig", s);
    SetWindowText(e, "eins zwei  drei");
    SendMessage(e, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(45, 8));
    SendMessage(e, WM_LBUTTONUP, 0, MAKELONG(45, 8));
    SendMessage(e, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(45, 8));
    SendMessage(e, WM_LBUTTONUP, 0, MAKELONG(45, 8));
    lg_hex("Doppelklick", SendMessage(e, EM_GETSEL, 0, 0));
    DestroyWindow(e);

    e = ed(ES_MULTILINE | WS_VSCROLL | ES_AUTOVSCROLL);
    ed_chars(e, "a\x7f" "b\x0a" "c\r" "d\t" "e");
    GetWindowText(e, s, 100);
    lg_str("Steuer.mehr", s);
    SetWindowText(e, "eins\r\nzwei\r\ndrei\r\nvier\r\nfuenf\r\nsechs");
    lg_num("Zeilen", (int)SendMessage(e, EM_GETLINECOUNT, 0, 0));
    *(WORD *)s = 3;
    lg_num("Zeile.kurz", (int)SendMessage(e, EM_GETLINE, 2, (LPARAM)(LPSTR)s));
    *(WORD *)s = 90;
    lg_num("Zeile.zuweit", (int)SendMessage(e, EM_GETLINE, 9, (LPARAM)(LPSTR)s));
    lg_num("Index.2", (int)SendMessage(e, EM_LINEINDEX, 2, 0));
    lg_num("Index.99", (int)SendMessage(e, EM_LINEINDEX, 99, 0));
    SendMessage(e, EM_SETSEL, 0, MAKELONG(2, 9));
    lg_num("Index.-1", (int)SendMessage(e, EM_LINEINDEX, (WPARAM)-1, 0));
    lg_num("AusZ.-1", (int)SendMessage(e, EM_LINEFROMCHAR, (WPARAM)-1, 0));
    lg_num("AusZ.7", (int)SendMessage(e, EM_LINEFROMCHAR, 7, 0));
    lg_num("AusZ.999", (int)SendMessage(e, EM_LINEFROMCHAR, 999, 0));
    lg_num("Laenge.-1.sel", (int)SendMessage(e, EM_LINELENGTH, (WPARAM)-1, 0));
    lg_num("Laenge.7", (int)SendMessage(e, EM_LINELENGTH, 7, 0));
    log_on = 2; sq0();
    SendMessage(e, WM_VSCROLL, SB_LINEDOWN, 0);
    sq("Meld.vscroll"); sq0();
    lg_num("ErsteZeile", (int)SendMessage(e, EM_GETFIRSTVISIBLELINE, 0, 0));
    SendMessage(e, WM_VSCROLL, SB_ENDSCROLL, 0);
    sq("Meld.vscroll.ende"); sq0();
    log_on = 0;
    w[0] = 40;
    lg_num("Tab.setz", (int)SendMessage(e, EM_SETTABSTOPS, 1, (LPARAM)(LPINT)w));
    DestroyWindow(e);

    /* gross: 40.000 Zeichen setzen, dann 20.000 dazu */
    e = ed(ES_MULTILINE | ES_AUTOHSCROLL);
    SendMessage(e, EM_LIMITTEXT, 0, 0);
    g = GlobalAlloc(GMEM_MOVEABLE, 66000L);
    p = GlobalLock(g);
    if (p) {
        unsigned i;
        for (i = 0; i < 30000; i++)
            p[i] = i % 50 == 48 ? '\r' : i % 50 == 49 ? '\n' : 'a';
        p[30000] = 0;
        SetWindowText(e, p);
        lg_num("gross.30000", GetWindowTextLength(e));
        lg_num("gross.Zeilen", (int)SendMessage(e, EM_GETLINECOUNT, 0, 0));
        p[100] = 0;
        SendMessage(e, EM_SETSEL, 0, 0);
        SendMessage(e, EM_REPLACESEL, 0, (LPARAM)p);
        lg_num("gross.dazu", GetWindowTextLength(e));
        SetWindowText(e, "");
        SendMessage(e, EM_LIMITTEXT, 0xFFFF, 0);
        ed_chars(e, "xyz");
        lg_num("grenze.FFFF", GetWindowTextLength(e));
    }
    GlobalUnlock(g);
    GlobalFree(g);
    DestroyWindow(e);
    e = ed(ES_PASSWORD);
    SetWindowText(e, "geheim");
    log_on = 0;
    SendMessage(e, EM_SETSEL, 0, MAKELONG(0, 6));
    SetWindowText(mw, "x");
    if (OpenClipboard(mw)) { EmptyClipboard(); CloseClipboard(); }
    SendMessage(e, WM_COPY, 0, 0);
    lg_yes("Kennwort.kopie", IsClipboardFormatAvailable(CF_TEXT));
    SendMessage(e, WM_CUT, 0, 0);
    lg_num("Kennwort.schnitt", GetWindowTextLength(e));
    DestroyWindow(e);
}

/* ---- Listen ---- */
static HWND lb(DWORD st)
{
    return CreateWindow("LISTBOX", "", WS_CHILD | WS_VISIBLE | LBS_NOTIFY | st, 10, 10, 200, 100,
                        mw, (HMENU)8, inst, NULL);
}
static void t_list(void)
{
    HWND l;
    int i, n, f;
    lg_group("Liste");
    l = lb(LBS_HASSTRINGS);
    SendMessage(l, WM_SETREDRAW, 0, 0);
    for (i = 0; i < 1500; i++) {
        wsprintf(s, "Eintrag %d", i);
        if ((n = (int)SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s)) < 0)
            break;
    }
    lg_num("viele", (int)SendMessage(l, LB_GETCOUNT, 0, 0));
    lg_num("viele.Text", (int)SendMessage(l, LB_GETTEXT, 1499, (LPARAM)(LPSTR)s));
    lg_str("viele.Text.s", s);
    lg_num("viele.Find", (int)SendMessage(l, LB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"Eintrag 1234"));
    SendMessage(l, LB_RESETCONTENT, 0, 0);
    /* Protokollfenster: hinten dazu, vorn weg */
    fill(s, 'p', 100);
    for (f = 0, i = 0; i < 3000; i++) {
        s[0] = (char)('A' + i % 26);
        if ((int)SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s) < 0)
            f++;
        if (i >= 20)
            SendMessage(l, LB_DELETESTRING, 0, 0);
    }
    lg_num("Umlauf.Fehler", f);
    lg_num("Umlauf.n", (int)SendMessage(l, LB_GETCOUNT, 0, 0));
    SendMessage(l, LB_GETTEXT, 0, (LPARAM)(LPSTR)s);
    s[3] = 0;
    lg_str("Umlauf.0", s);
    SendMessage(l, LB_RESETCONTENT, 0, 0);
    fill(s, 'q', 290);
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
    lg_num("lang.n", (int)SendMessage(l, LB_GETTEXTLEN, 0, 0));
    fill(s, 0, 5);
    lg_num("lang.gib", (int)SendMessage(l, LB_GETTEXT, 0, (LPARAM)(LPSTR)s));
    lg_num("lang.len", lstrlen(s));
    SendMessage(l, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < 6; i++) {
        wsprintf(s, "%c", 'a' + i);
        SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
        SendMessage(l, LB_SETITEMDATA, i, 100 + i);
    }
    SendMessage(l, LB_SETCURSEL, 3, 0);
    SendMessage(l, LB_DELETESTRING, 1, 0);
    lg_num("Loe.davor", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    lg_num("Loe.davor.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
    SendMessage(l, LB_INSERTSTRING, 0, (LPARAM)(LPSTR)"z");
    lg_num("Einf.davor", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    lg_num("Einf.davor.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
    SendMessage(l, LB_SETCURSEL, 3, 0);
    lg_num("Loe.gewaehlt.r", (int)SendMessage(l, LB_DELETESTRING, 3, 0));
    lg_num("Loe.gewaehlt", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    lg_num("Daten", (int)SendMessage(l, LB_GETITEMDATA, 3, 0));
    lg_num("Daten.zuweit", SendMessage(l, LB_GETITEMDATA, 99, 0));
    lg_num("Loe.zuweit", (int)SendMessage(l, LB_DELETESTRING, 99, 0));
    lg_num("Einf.zuweit", (int)SendMessage(l, LB_INSERTSTRING, 99, (LPARAM)(LPSTR)"y"));
    lg_num("Wahl.zuweit", (int)SendMessage(l, LB_SETCURSEL, 99, 0));
    lg_num("Wahl.danach", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    DestroyWindow(l);

    l = lb(LBS_HASSTRINGS | LBS_SORT);
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"m");
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"\xE4pfel");
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"Zebra");
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"b");
    SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"M");
    sq0();
    for (i = 0; i < 5; i++) {
        SendMessage(l, LB_GETTEXT, i, (LPARAM)(LPSTR)s);
        add(s); add(" ");
    }
    sq("Reihe");
    lg_num("Find.Umlaut", (int)SendMessage(l, LB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"\xC4P"));
    lg_num("Find.genau", (int)SendMessage(l, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(LPSTR)"zebra"));
    lg_num("Waehl", (int)SendMessage(l, LB_SELECTSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"ze"));
    DestroyWindow(l);

    l = lb(LBS_HASSTRINGS | LBS_MULTIPLESEL);
    for (i = 0; i < 6; i++)
        SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"e");
    lg_num("Bereich", (int)SendMessage(l, LB_SELITEMRANGE, 1, MAKELONG(1, 3)));
    lg_num("Bereich.n", (int)SendMessage(l, LB_GETSELCOUNT, 0, 0));
    SendMessage(l, LB_DELETESTRING, 0, 0);
    lg_num("Bereich.1weg", (int)SendMessage(l, LB_GETSEL, 0, 0));
    lg_num("Bereich.3", (int)SendMessage(l, LB_GETSEL, 3, 0));
    SendMessage(l, LB_SELITEMRANGE, 0, MAKELONG(0, 5));
    lg_num("Bereich.verkehrt", (int)SendMessage(l, LB_SELITEMRANGE, 1, MAKELONG(3, 1)));
    lg_num("Bereich.verkehrt.n", (int)SendMessage(l, LB_GETSELCOUNT, 0, 0));
    DestroyWindow(l);

    l = lb(LBS_HASSTRINGS | LBS_WANTKEYBOARDINPUT);
    for (i = 0; i < 6; i++) {
        wsprintf(s, "%c", 'a' + i);
        SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
    }
    SendMessage(l, LB_SETCURSEL, 1, 0);
    log_on = 8 | 2; sq0();
    abfr = -1;
    SendMessage(l, WM_KEYDOWN, VK_DOWN, 1);
    SendMessage(l, WM_CHAR, 'e', 1);
    sq("VK.-1"); sq0();
    lg_num("VK.-1.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    abfr = -2;
    SendMessage(l, WM_KEYDOWN, VK_DOWN, 1);
    lg_num("VK.-2.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    abfr = 5;
    SendMessage(l, WM_KEYDOWN, VK_DOWN, 1);
    lg_num("VK.5.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    sq("VK.rest");
    log_on = 0;
    DestroyWindow(l);

    /* Knopf gedrueckt, ueber andere Zeilen gezogen */
    l = lb(LBS_HASSTRINGS);
    for (i = 0; i < 6; i++) {
        wsprintf(s, "%c", 'a' + i);
        SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)s);
    }
    f = (int)SendMessage(l, LB_GETITEMHEIGHT, 0, 0);
    log_on = 2; sq0();
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
    sq("Zieh.runter"); sq0();
    lg_yes("Zieh.fang", GetCapture() == l);
    SendMessage(l, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(5, 3 * f + 2));
    sq("Zieh.weg"); sq0();
    lg_num("Zieh.weg.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(5, 3 * f + 2));
    sq("Zieh.hoch"); sq0();
    lg_num("Zieh.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    sq0();                              /* derselbe Eintrag, Doppelklick   */
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 3 * f + 2));
    SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(5, 3 * f + 2));
    sq("Klick.gleich"); sq0();
    SendMessage(l, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(5, 3 * f + 2));
    SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(5, 3 * f + 2));
    sq("Klick.doppelt"); sq0();
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
    SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(200, 300));
    sq("Klick.hoch.weg"); sq0();
    lg_num("Klick.hoch.weg.sel", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
    SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(5, 2));
    sq("Klick.zweimal"); sq0();
    SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
    SetFocus(mw);
    sq("Klick.Fokusweg"); sq0();
    lg_yes("Klick.Fokusweg.fang", GetCapture() == l);
    ReleaseCapture();
    SetFocus(l);
    SendMessage(l, LB_SETCURSEL, 2, 0);
    SendMessage(l, LB_DELETESTRING, 2, 0);
    lg_num("Loe.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
    SendMessage(l, WM_KEYDOWN, VK_DOWN, 1);
    lg_num("Loe.Marke.runter", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, LB_SETCURSEL, 4, 0);
    SendMessage(l, LB_DELETESTRING, 4, 0);
    lg_num("Loe.Ende", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    lg_num("Loe.Ende.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
    SendMessage(l, LB_SETCURSEL, 3, 0);
    SendMessage(l, LB_DELETESTRING, 0, 0);
    lg_num("Loe.vor.letztem", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, LB_SETCURSEL, 1, 0);
    SendMessage(l, LB_SETCURSEL, (WPARAM)-1, 0);
    lg_num("Ohne.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
    SendMessage(l, WM_KEYDOWN, VK_DOWN, 1);
    lg_num("Ohne.runter", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, LB_SETCURSEL, (WPARAM)-1, 0);
    SendMessage(l, WM_KEYDOWN, VK_UP, 1);
    lg_num("Ohne.hoch", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, LB_SETCURSEL, (WPARAM)-1, 0);
    SendMessage(l, WM_KEYDOWN, VK_NEXT, 1);
    lg_num("Ohne.Bildrunter", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    SendMessage(l, LB_SETCURSEL, (WPARAM)-1, 0);
    SendMessage(l, WM_CHAR, 'b', 1);
    lg_num("Ohne.Zeichen", (int)SendMessage(l, LB_GETCURSEL, 0, 0));
    DestroyWindow(l);
    for (i = 0; i < 2; i++) {           /* Mehrfachauswahl ziehen          */
        int k;
        l = lb(LBS_HASSTRINGS | (i ? LBS_EXTENDEDSEL : LBS_MULTIPLESEL));
        for (k = 0; k < 6; k++)
            SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"e");
        sq0();
        SendMessage(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 2));
        SendMessage(l, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(5, 2 * f + 2));
        SendMessage(l, WM_LBUTTONUP, 0, MAKELONG(5, 2 * f + 2));
        for (k = 0; k < 6; k++)
            add(SendMessage(l, LB_GETSEL, k, 0) ? "x" : ".");
        sq(i ? "Zieh.erweitert" : "Zieh.mehrfach");
        lg_num(i ? "Zieh.erweitert.Marke" : "Zieh.mehrfach.Marke", (int)SendMessage(l, LB_GETCARETINDEX, 0, 0));
        DestroyWindow(l);
    }
    log_on = 0;
}

/* ---- Knoepfe ---- */
static void t_knopf(void)
{
    int i;
    HWND b = CreateWindow("BUTTON", "K", WS_CHILD | WS_VISIBLE, 10, 10, 80, 30, mw, (HMENU)9, inst, NULL);
    lg_group("Knopf");
    log_on = 2; sq0();
    SendMessage(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    lg_hex("runter", SendMessage(b, BM_GETSTATE, 0, 0));
    SendMessage(b, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(200, 200));
    lg_hex("hinaus", SendMessage(b, BM_GETSTATE, 0, 0));
    SendMessage(b, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(5, 5));
    lg_hex("zurueck", SendMessage(b, BM_GETSTATE, 0, 0));
    SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(200, 200));
    lg_hex("hoch.aussen", SendMessage(b, BM_GETSTATE, 0, 0));
    sq("Meld.aussen"); sq0();
    SetFocus(b);
    SendMessage(b, WM_KEYDOWN, VK_SPACE, 1);
    lg_hex("Leer", SendMessage(b, BM_GETSTATE, 0, 0));
    SetFocus(mw);
    lg_hex("Leer.Fokusweg", SendMessage(b, BM_GETSTATE, 0, 0));
    lg_yes("Leer.fang", GetCapture() == b);
    sq("Meld.Fokusweg"); sq0();
    ReleaseCapture();
    DestroyWindow(b);
    b = CreateWindow("BUTTON", "R", WS_CHILD | WS_VISIBLE | BS_RADIOBUTTON, 10, 10, 80, 30, mw, (HMENU)9, inst, NULL);
    SendMessage(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
    sq("Meld.radio.1"); sq0();
    SendMessage(b, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(5, 5));
    SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
    sq("Meld.radio.doppelt"); sq0();
    SendMessage(b, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(5, 5));
    lg_hex("radio.doppelt.Stand", SendMessage(b, BM_GETSTATE, 0, 0));
    sq("Meld.radio.doppelt.unten"); sq0();
    SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
    sq("Meld.radio.doppelt.hoch"); sq0();
    ReleaseCapture();
    DestroyWindow(b);
    b = CreateWindow("BUTTON", "R", WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON, 10, 10, 80, 30, mw, (HMENU)9, inst, NULL);
    SendMessage(b, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(5, 5));
    sq("Meld.auto.doppelt.unten"); sq0();
    SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
    sq("Meld.auto.doppelt.hoch"); sq0();
    lg_num("auto.doppelt.an", (int)SendMessage(b, BM_GETCHECK, 0, 0));
    DestroyWindow(b);
    b = CreateWindow("BUTTON", "R", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 10, 10, 80, 30, mw, (HMENU)9, inst, NULL);
    SendMessage(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    SetFocus(mw);
    sq("Meld.haken.Fokusweg"); sq0();
    lg_num("haken.Fokusweg.an", (int)SendMessage(b, BM_GETCHECK, 0, 0));
    lg_hex("haken.Fokusweg.Stand", SendMessage(b, BM_GETSTATE, 0, 0));
    lg_yes("haken.Fokusweg.fang", GetCapture() == b);
    ReleaseCapture();
    SetFocus(b);
    SendMessage(b, WM_KEYDOWN, VK_SPACE, 1);
    SetFocus(mw);
    sq("Meld.haken.Leer.Fokusweg"); sq0();
    lg_num("haken.Leer.Fokusweg.an", (int)SendMessage(b, BM_GETCHECK, 0, 0));
    ReleaseCapture();
    DestroyWindow(b);
    for (i = 0; i < 2; i++) {
        b = CreateWindow("BUTTON", "R", WS_CHILD | WS_VISIBLE | (i ? BS_OWNERDRAW : BS_PUSHBUTTON), 10, 10, 80, 30, mw, (HMENU)9, inst, NULL);
        SendMessage(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
        SetFocus(mw);
        sq(i ? "Eigen.Fokusweg" : "Druck.Fokusweg"); sq0();
        lg_yes(i ? "Eigen.Fokusweg.fang" : "Druck.Fokusweg.fang", GetCapture() == b);
        SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
        sq(i ? "Eigen.Fokusweg.hoch" : "Druck.Fokusweg.hoch"); sq0();
        ReleaseCapture();
        SendMessage(b, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(5, 5));
        sq(i ? "Eigen.doppelt.unten" : "Druck.doppelt.unten"); sq0();
        SendMessage(b, WM_LBUTTONUP, 0, MAKELONG(5, 5));
        sq(i ? "Eigen.doppelt.hoch" : "Druck.doppelt.hoch"); sq0();
        ReleaseCapture();
        if (!i) DestroyWindow(b);
    }
    log_on = 0;
    DestroyWindow(b);
}

/* ---- Fenster ---- */
static HWND top_w(LPCSTR t)
{
    return CreateWindow("R_US2", t, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 150, 0, 0, inst, NULL);
}
static HWND own_top(HWND h)             /* naechstes eigenes darunter       */
{
    char c[10];
    while (h) {
        if (IsWindowVisible(h) && GetClassName(h, c, sizeof(c)) && !lstrcmp(c, "R_US2"))
            return h;
        h = GetWindow(h, GW_HWNDNEXT);
    }
    return 0;
}
static void zfolge(LPCSTR k, HWND *w, int n)
{
    HWND h;
    int i;
    sq0();
    for (h = own_top(GetWindow(GetDesktopWindow(), GW_CHILD)); h; h = own_top(GetWindow(h, GW_HWNDNEXT)))
        for (i = 0; i < n; i++)
            if (w[i] == h) {
                char b[2];
                b[0] = (char)('A' + i); b[1] = 0;
                add(b);
            }
    sq(k);
    for (i = 0; i < n; i++)
        if (w[i] == GetActiveWindow()) {
            wsprintf(nm, "%s.aktiv", k);
            lg_num(nm, i);
        }
}
static void t_fenster(void)
{
    HWND a[3], h, k;
    HMENU m;
    MSG g;
    lg_group("Fenster");
    log_on = 1; sq0();
    cr_ret = -1;
    h = CreateWindow("R_US2", "x", WS_CHILD, 0, 0, 10, 10, mw, 0, inst, NULL);
    cr_ret = 0;
    lg_yes("Create.-1", h != 0);
    sq("Create.-1.Folge"); sq0();
    m = CreateMenu();
    cr_ret = -1;
    h = CreateWindow("R_US2", "x", WS_OVERLAPPED, 0, 0, 10, 10, 0, m, inst, NULL);
    cr_ret = 0;
    lg_yes("Create.-1.Menue.lebt", IsMenu(m));
    sq0();
    nc_ret = 0;
    h = CreateWindow("R_US2", "x", WS_CHILD, 0, 0, 10, 10, mw, 0, inst, NULL);
    nc_ret = 1;
    lg_yes("NCCreate.0", h != 0);
    sq("NCCreate.0.Folge");
    log_on = 0;
    a[0] = top_w("A"); a[1] = top_w("B"); a[2] = top_w("C");
    pump();
    zfolge("Z.Start", a, 3);
    SetWindowPos(a[2], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Z.unten", a, 3);
    SetWindowPos(a[0], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Z.oben", a, 3);
    SetWindowPos(a[0], a[1], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Z.hinter", a, 3);
    SetWindowPos(a[2], a[1], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Z.hinter2", a, 3);
    lg_num("Find.oberstes", FindWindow("R_US2", 0) == a[0] ? 0 : FindWindow("R_US2", 0) == a[1] ? 1 : 2);
    SetWindowText(a[0], "gleich"); SetWindowText(a[1], "gleich");
    lg_num("Find.Titel", FindWindow(0, "gleich") == a[0] ? 0 : FindWindow(0, "gleich") == a[1] ? 1 : 2);
    /* Klasse */
    h = a[0];
    lg_yes("GCW.Atom", GetClassWord(h, -32) >= 0xC000u);
    lg_yes("GCL.Menue", GetClassLong(h, -8) != 0);
    lg_num("GCW.cbWnd", GetClassWord(h, GCW_CBWNDEXTRA));
    k = CreateWindow("R_US2", "P", WS_POPUP, 0, 0, 10, 10, a[0], 0, inst, NULL);
    lg_yes("GWW.Eltern", GetWindowWord(k, GWW_HWNDPARENT) == a[0]);
    lg_yes("GWW.Eltern.setz", SetWindowWord(k, GWW_HWNDPARENT, a[1]) == a[0]);
    lg_yes("GWW.Eltern.neu", GetWindow(k, GW_OWNER) == a[1]);
    DestroyWindow(a[1]);
    lg_yes("GWW.Eltern.weg", !IsWindow(k));
    DestroyWindow(a[2]);
    s[0] = 'q';
    lg_num("Text.n0", GetWindowText(a[0], s, 0));
    lg_num("Text.n1", GetWindowText(a[0], s, 1));
    lg_num("Text.n4", GetWindowText(a[0], s, 4));
    DestroyWindow(a[0]);
    pump();
    /* PostMessage ohne Fenster, Lage der Nachricht */
    lg_num("Post.0", PostMessage(0, WM_USER + 7, 3, 4) != 0);
    lg_num("Post.0.da", PeekMessage(&g, 0, WM_USER + 7, WM_USER + 7, PM_REMOVE) ? (long)g.wParam : -1);
    SetCursorPos(300, 200);
    pump();
    PostMessage(mw, WM_USER + 8, 0, 0);
    SetCursorPos(310, 210);
    if (PeekMessage(&g, mw, WM_USER + 8, WM_USER + 8, PM_REMOVE)) {
        lg_yes("Pos.gleich", GetMessagePos() == *(DWORD *)&g.pt);
        lg_yes("Zeit.gleich", (DWORD)GetMessageTime() == g.time);
    }
    pump();
}

/* ---- Meldungsfenster mit Tasten (Zeitgeber drueckt sie) ---- */
static BYTE keys[4];
static int kn;
void CALLBACK __export KTimer(HWND h, UINT m, UINT id, DWORD t)
{
    BYTE k;
    if (kn > 3 + 6) {                   /* haengt: Eingabe als Notausgang   */
        k = kn & 1 ? VK_RETURN : VK_ESCAPE;
        kn++;
    } else if (kn > 3 || (k = keys[kn]) == 0) {
        kn++;
        return;
    } else
        kn++;
    keybd_event(k, 0);
    keybd_event(0x8000 | k, 0);
}
static void mbox(LPCSTR k, UINT type, BYTE k0, BYTE k1, BYTE k2)
{
    UINT id;
    int r;
    keys[0] = k0; keys[1] = k1; keys[2] = k2; keys[3] = 0;
    kn = 0;
    id = SetTimer(0, 0, 150, (TIMERPROC)MakeProcInstance((FARPROC)KTimer, inst));
    r = MessageBox(mw, "Text", "Titel", type);
    KillTimer(0, id);
    wsprintf(nm, "%s", k);
    lg_num(nm, r);
    wsprintf(nm, "%s.n", k);
    lg_num(nm, kn);
    pump();
}
static void t_mbox(void)
{
    lg_group("Meldung");
    mbox("JN.Eingabe", MB_YESNO, VK_RETURN, 0, 0);
    mbox("JN.Vorgabe2", MB_YESNO | MB_DEFBUTTON2, VK_RETURN, 0, 0);
    mbox("JNA.Vorgabe3", MB_YESNOCANCEL | MB_DEFBUTTON3, VK_RETURN, 0, 0);
    mbox("OA.Vorgabe2", MB_OKCANCEL | MB_DEFBUTTON2, VK_RETURN, 0, 0);
    mbox("OK.Vorgabe2", MB_OK | MB_DEFBUTTON2, VK_RETURN, 0, 0);
    mbox("JN.Tab", MB_YESNO, VK_TAB, VK_RETURN, 0);
    mbox("JN.Rechts", MB_YESNO, VK_RIGHT, VK_RETURN, 0);
    mbox("JNA.Links", MB_YESNOCANCEL, VK_LEFT, VK_RETURN, 0);
    mbox("JNA.TabTab", MB_YESNOCANCEL, VK_TAB, VK_TAB, VK_RETURN);
    mbox("JN.Leer", MB_YESNO | MB_DEFBUTTON2, VK_SPACE, 0, 0);
    mbox("JN.Esc", MB_YESNO, VK_ESCAPE, VK_RETURN, 0);
    mbox("AWI.Esc", MB_ABORTRETRYIGNORE, VK_ESCAPE, VK_RETURN, 0);
    mbox("JNA.Esc", MB_YESNOCANCEL, VK_ESCAPE, 0, 0);
    mbox("OK.Esc", MB_OK, VK_ESCAPE, 0, 0);
    EnableWindow(mw, FALSE);
    mbox("gesperrt", MB_OK, VK_RETURN, 0, 0);
    lg_yes("gesperrt.danach", IsWindowEnabled(mw));
    EnableWindow(mw, TRUE);
}

/* ---- Bildlaufleiste mit der Maus ---- */
static void maus(HWND h, int x, int y, UINT f)
{
    POINT p;
    p.x = x; p.y = y;
    ClientToScreen(h, &p);
    SetCursorPos(p.x, p.y);
    if (f)
        mouse_event(f, 0, 0, 0);
}
static void t_scroll(void)
{
    HWND h = CreateWindow("R_US2", "S", WS_OVERLAPPED | WS_VSCROLL | WS_VISIBLE, 100, 100, 200, 300,
                          0, 0, inst, NULL);
    RECT r;
    int i;
    lg_group("Bildlauf");
    SetScrollRange(h, SB_VERT, 0, 100, TRUE);
    SetActiveWindow(h);
    pump();
    GetClientRect(h, &r);
    for (i = 0; i < 2; i++) {
        track = i;
        SetScrollPos(h, SB_VERT, 0, TRUE);
        log_on = 4; sq0(); zug_n = zug_alt = zug_pos = 0;
        maus(h, r.right + 5, GetSystemMetrics(SM_CYVSCROLL) + 5, 2);
        maus(h, r.right + 5, r.bottom / 2, 1);
        maus(h, r.right + 5, r.bottom / 2, 4);
        pump();
        log_on = 0;
        wsprintf(nm, "Zug%d.Pos", i);
        lg_yes(nm, GetScrollPos(h, SB_VERT) == 0);
        wsprintf(nm, "Zug%d.vorher0", i);
        lg_yes(nm, zug_alt);
        wsprintf(nm, "Zug%d.Mitte", i);
        lg_yes(nm, zug_pos > 25 && zug_pos < 75);
    }
    track = 0;
    SetScrollPos(h, SB_VERT, 50, TRUE);
    log_on = 4; sq0();
    maus(h, r.right + 5, 3, 2);
    maus(h, r.right + 5, 3, 4);
    pump();
    log_on = 0;
    sq("Pfeil");
    DestroyWindow(h);
    pump();
}

/* ---- Sonstiges ---- */
static int gs_n, gs_len;
BOOL CALLBACK __export GProc(HDC dc, LPARAM l, int n)
{
    gs_n++;
    gs_len = n;
    TextOut(dc, 0, 0, (LPSTR)l, n);
    return TRUE;
}
static void t_rest(void)
{
    HDC dc = GetDC(mw);
    DCB c;
    static const char *const bd[] = { "COM1:110,n,8,1", "COM1:300,e,7,2", "COM1:2400,o,8,1",
                                      "COM1:9600,m,8,1", "COM1:19200,s,7,1", "COM1:12,n,8", "COM1:96,N,8,1,P" };
    int i;
    DWORD d;
    lg_group("Rest");
    lg_num("Grau.Rueckruf", GrayString(dc, 0, (GRAYSTRINGPROC)MakeProcInstance((FARPROC)GProc, inst),
                                       (LPARAM)(LPSTR)"grau", 4, 0, 0, 0, 0) != 0);
    lg_num("Grau.Rufe", gs_n);
    lg_num("Grau.Laenge", gs_len);
    ReleaseDC(mw, dc);
    for (i = 0; i < sizeof(bd) / sizeof(bd[0]); i++) {
        fill((LPSTR)&c, 0, sizeof(c) - 1);
        wsprintf(nm, "DCB.%d", i);
        wsprintf(s, "%d %u %u %u %u", BuildCommDCB(bd[i], &c), c.BaudRate, c.ByteSize, c.Parity, c.StopBits);
        lg_raw(nm, s);
    }
    lstrcpy(s, "a\xE4\xDF" "Z");
    AnsiUpperBuff(s, 2);
    lg_str("GrossTeil", s);
    lstrcpy(s, "ABC\xC4");
    AnsiLowerBuff(s, 2);
    lg_str("KleinTeil", s);
    SetTimer(mw, 5, 1000, 0);
    lg_num("Zeit.neu", SetTimer(mw, 5, 1000, 0) != 0);
    lg_num("Zeit.weg", KillTimer(mw, 5) != 0);
    lg_num("Zeit.weg2", KillTimer(mw, 5) != 0);
    d = GetTickCount();
    lg_yes("Uhr", GetTickCount() >= d);
}

/* ---- Besitzer, Besitzfolge und abgeleitete Klassen ---- */
static HWND bes;                        /* Besitzer des Dialogs            */
static int dl_frei, dl_zeig, dl_ende;
BOOL CALLBACK __export DProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)l;
    if (m == WM_INITDIALOG) {
        dl_frei = IsWindowEnabled(bes);
        EndDialog(h, 7);
        dl_ende = 1;
        return TRUE;
    }
    if (dl_ende && m == WM_SHOWWINDOW && w)
        dl_zeig++;
    return FALSE;
}
static FARPROC alt;
static int uc_nc;
LRESULT CALLBACK __export UProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    LRESULT r = CallWindowProc(alt, h, m, w, l);
    if (m == WM_NCCREATE)
        uc_nc = r != 0;
    return r;
}
static void t_mehr(void)
{
    static const char *const kl[] = { "BUTTON", "EDIT", "STATIC", "LISTBOX", "COMBOBOX", "SCROLLBAR" };
    HGLOBAL g;
    HWND a[3], h;
    BYTE FAR *p;
    WNDCLASS w;
    int i;
    lg_group("Mehr");
    g = GlobalAlloc(GHND, 64);
    p = (BYTE FAR *)GlobalLock(g);
    *(DWORD FAR *)p = WS_POPUP | WS_CAPTION | WS_VISIBLE;
    *(int FAR *)(p + 5) = 10; *(int FAR *)(p + 7) = 10;
    *(int FAR *)(p + 9) = 50; *(int FAR *)(p + 11) = 30;
    GlobalUnlock(g);
    bes = mw;
    for (i = 0; i < 2; i++) {
        EnableWindow(mw, i == 0);
        dl_frei = -1; dl_zeig = dl_ende = 0;
        wsprintf(nm, "Dlg%d.Wert", i);
        lg_num(nm, DialogBoxIndirect(inst, g, mw, (DLGPROC)MakeProcInstance((FARPROC)DProc, inst)));
        wsprintf(nm, "Dlg%d.Besitzer.frei", i); lg_num(nm, dl_frei != 0);
        wsprintf(nm, "Dlg%d.gezeigt", i); lg_num(nm, dl_zeig);
        wsprintf(nm, "Dlg%d.danach.frei", i); lg_num(nm, IsWindowEnabled(mw) != 0);
    }
    EnableWindow(mw, TRUE);
    GlobalFree(g);
    pump();
    /* B gehoert A, C steht fuer sich */
    a[0] = top_w("A");
    a[1] = CreateWindow("R_US2", "B", WS_POPUP | WS_VISIBLE, 100, 100, 90, 90, a[0], 0, inst, NULL);
    a[2] = top_w("C");
    pump();
    zfolge("Bes.Start", a, 3);
    SetWindowPos(a[0], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Bes.oben", a, 3);
    SetWindowPos(a[1], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Bes.Kind.unten", a, 3);
    SetWindowPos(a[2], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Bes.fremd.oben", a, 3);
    SetWindowPos(a[1], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Bes.Kind.oben", a, 3);
    SetWindowPos(a[0], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    zfolge("Bes.unten", a, 3);
    SetWindowPos(a[2], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pump();
    zfolge("Bes.unten.aktiv", a, 3);
    SetWindowPos(a[0], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pump();
    zfolge("Bes.oben.aktiv", a, 3);
    SetActiveWindow(a[2]);
    pump();
    zfolge("Bes.C", a, 3);
    SetWindowPos(a[0], 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    pump();
    zfolge("Bes.nurakt", a, 3);
    SetActiveWindow(a[2]);
    SetWindowPos(a[0], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pump();
    zfolge("Bes.unten.akt2", a, 3);
    SetActiveWindow(a[2]);
    SetWindowPos(a[0], a[2], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pump();
    zfolge("Bes.hinter.akt", a, 3);
    SetActiveWindow(a[2]);
    pump();
    SetActiveWindow(a[1]);
    pump();
    zfolge("Bes.Popup.akt", a, 3);
    SetActiveWindow(a[2]);
    pump();
    SetWindowPos(a[0], 0, 110, 110, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    pump();
    zfolge("Bes.Lage.akt", a, 3);
    DestroyWindow(a[0]);
    DestroyWindow(a[2]);
    pump();
    /* fertige Klassen unter eigenem Namen: WM_NCCREATE muss gelingen */
    for (i = 0; i < 6; i++) {
        GetClassInfo(0, kl[i], &w);
        alt = (FARPROC)w.lpfnWndProc;
        wsprintf(s, "U%s", (LPSTR)kl[i]);
        w.lpszClassName = s;
        w.hInstance = inst;
        w.lpfnWndProc = UProc;
        w.style &= ~CS_GLOBALCLASS;
        RegisterClass(&w);
        uc_nc = -1;
        h = CreateWindow(s, "u", WS_CHILD | (i == 4 ? CBS_DROPDOWN : 0), 0, 0, 60, 60, mw, (HMENU)77, inst, NULL);
        wsprintf(nm, "Ueber.%s", (LPSTR)kl[i]);
        lg_num(nm, uc_nc);
        wsprintf(nm, "Ueber.%s.da", (LPSTR)kl[i]);
        lg_num(nm, h != 0);
        if (h)
            DestroyWindow(h);
    }
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS w;
    (void)prev; (void)show;
    inst = hi;
    SetErrorMode(0x8001);
    lg_open(hi, "R_US2");
    fill((LPSTR)&w, 0, sizeof(w) - 1);
    w.lpfnWndProc = WProc;
    w.hInstance = hi;
    w.hCursor = LoadCursor(0, IDC_ARROW);
    w.hbrBackground = GetStockObject(WHITE_BRUSH);
    w.lpszClassName = "R_US2";
    w.lpszMenuName = "NIX";
    w.cbWndExtra = 6;
    RegisterClass(&w);
    mw = CreateWindow("R_US2", "R_US2", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 400, 300, 0, 0, hi, NULL);
    pump();
    t_menu();
    t_edit();
    t_list();
    t_knopf();
    t_fenster();
    t_rest();
    t_mehr();
    t_scroll();
    t_mbox();
    DestroyWindow(mw);
    lg_note("Ende");
    lg_close();
    if (cmd[0] == '/' && (cmd[1] == 'X' || cmd[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}
