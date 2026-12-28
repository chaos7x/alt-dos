/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_CTL.EXE (docs/WIN16-TEST.md, Stufe 3):
 * Steuerelemente EDIT, LISTBOX, COMBOBOX, BUTTON, SCROLLBAR, STATIC und
 * die Dlg-Hilfen (GetDlgItemInt & Co.) in einem gewoehnlichen Fenster.
 * Protokolliert Rueckgabewerte, Texte und die Meldungen (WM_COMMAND) an
 * den Elternteil als "ID/Code"-Folge. Idee nach Wines edit.c/listbox.c/
 * combo.c/button.c-Tests (LGPL), Code eigen.
 */
#include "w16log.h"

static HINSTANCE inst;
static HWND P;
static char nt[400];                    /* Meldungen an P              */
static int nnt;
static char b[128], k[48];
static char cc[64];                     /* WM_CTLCOLOR-Arten an P      */
static int ncc, cmode;
static HBRUSH rbr;
static int odl;                         /* WM_DRAWITEM mitschreiben    */

LRESULT CALLBACK __export PProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_COMMAND && LOWORD(l) && nnt < (int)sizeof(nt) - 16) {
        if (nnt)
            nt[nnt++] = ' ';
        nnt += wsprintf(nt + nnt, "%u/%u", w, HIWORD(l));
    }
    if (m == WM_DRAWITEM && odl && nnt < (int)sizeof(nt) - 24) {
        DRAWITEMSTRUCT FAR *d = (DRAWITEMSTRUCT FAR *)l;
        nnt += wsprintf(nt + nnt, "%s%c%d:%x", (LPSTR)(nnt ? " " : ""),
                        d->itemAction == ODA_DRAWENTIRE ? 'g' : d->itemAction == ODA_SELECT ? 'a' :
                        d->itemAction == ODA_FOCUS ? 'f' : '?', d->itemID, d->itemState);
        return 1;
    }
    if (m == WM_CTLCOLOR) {
        if (ncc < (int)sizeof(cc) - 4)
            ncc += wsprintf(cc + ncc, "%u", HIWORD(l));
        if (cmode && HIWORD(l) != CTLCOLOR_DLG) {
            SetBkColor((HDC)w, RGB(255, 0, 0));
            return (LRESULT)(WORD)rbr;
        }
    }
    return DefWindowProc(h, m, w, l);
}

static void nclr(void) { nnt = 0; nt[0] = 0; }
static void nlog(LPCSTR key)            /* Meldungen seit nclr()       */
{
    lg_raw(key, nnt ? nt : "-");
    nclr();
}

static HWND mk(LPCSTR cls, LPCSTR t, DWORD st, int x, int y, int cx, int cy, int id)
{
    return CreateWindow(cls, t, WS_CHILD | WS_VISIBLE | st, x, y, cx, cy, P,
                        (HMENU)id, inst, NULL);
}

static long sm(HWND h, UINT m, WPARAM w, LPARAM l) { return SendMessage(h, m, w, l); }

static void txt(LPCSTR key, HWND h)
{
    GetWindowText(h, b, sizeof(b));
    lg_str(key, b);
}

static void sel(LPCSTR key, HWND h)     /* EM_GETSEL als "von,bis"     */
{
    DWORD r = sm(h, EM_GETSEL, 0, 0);
    wsprintf(b, "%u,%u", LOWORD(r), HIWORD(r));
    lg_raw(key, b);
}

static void ch(HWND h, LPCSTR s)        /* Tippen per WM_CHAR          */
{
    while (*s)
        sm(h, WM_CHAR, (BYTE)*s++, 1);
}

static void t_edit(void)
{
    HWND e, m, u, pw;
    int i;
    lg_group("USER.Ctl.Edit");
    e = mk("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, 5, 5, 120, 20, 201);
    nclr();
    SetWindowText(e, "Hallo Welt");
    nlog("SetWindowText.Meldungen");
    sel("SetWindowText.Sel", e);
    lg_num("GetModify.nachSetText", sm(e, EM_GETMODIFY, 0, 0));
    sm(e, EM_SETSEL, 0, MAKELONG(2, 5));
    sel("SetSel.2.5", e);
    sm(e, EM_SETSEL, 0, MAKELONG(5, 2));
    sel("SetSel.5.2", e);
    sm(e, EM_SETSEL, 0, MAKELONG(0, -1));
    sel("SetSel.0.-1", e);
    sm(e, EM_SETSEL, 0, MAKELONG(-1, 0));
    sel("SetSel.-1.0", e);
    sm(e, EM_SETSEL, 0, MAKELONG(3, 300));
    sel("SetSel.3.300", e);
    sm(e, EM_SETSEL, 0, MAKELONG(2, 5));
    nclr();
    sm(e, EM_REPLACESEL, 0, (LPARAM)(LPSTR)"xy");
    nlog("ReplaceSel.Meldungen");
    txt("ReplaceSel.Text", e);
    sel("ReplaceSel.Sel", e);
    lg_num("GetModify.nachReplaceSel", sm(e, EM_GETMODIFY, 0, 0));
    lg_num("CanUndo", sm(e, EM_CANUNDO, 0, 0));
    lg_num("Undo.rueck", sm(e, EM_UNDO, 0, 0));
    txt("Undo.Text", e);
    sm(e, EM_SETMODIFY, 0, 0);
    lg_num("SetModify.0", sm(e, EM_GETMODIFY, 0, 0));
    lg_num("GetLineCount", sm(e, EM_GETLINECOUNT, 0, 0));
    lg_num("LineLength", sm(e, EM_LINELENGTH, 0, 0));
    lg_num("GetTextLength", sm(e, WM_GETTEXTLENGTH, 0, 0));
    /* Tippen: Ende, dann "ab" */
    sm(e, EM_SETSEL, 0, MAKELONG(-1, -1));
    sel("SetSel.-1.-1", e);
    sm(e, EM_SETSEL, 0, MAKELONG(32767, 32767));
    nclr();
    ch(e, "ab");
    nlog("Char.Meldungen");
    txt("Char.Text", e);
    sel("Char.Sel", e);
    lg_num("GetModify.nachChar", sm(e, EM_GETMODIFY, 0, 0));
    nclr();
    sm(e, WM_CHAR, 8, 1);                       /* Rueckschritt     */
    nlog("Backspace.Meldungen");
    txt("Backspace.Text", e);
    /* Grenze */
    SetWindowText(e, "123");
    sm(e, EM_LIMITTEXT, 5, 0);
    sm(e, EM_SETSEL, 0, MAKELONG(3, 3));
    nclr();
    ch(e, "4567");
    nlog("LimitText.Meldungen");
    txt("LimitText.Text", e);
    SetWindowText(e, "abcdefgh");
    txt("LimitText.SetText", e);
    sm(e, EM_SETSEL, 0, MAKELONG(0, 8));
    nclr();
    sm(e, WM_CLEAR, 0, 0);
    nlog("Clear.Meldungen");
    txt("Clear.Text", e);
    sm(e, EM_LIMITTEXT, 0, 0);
    /* Kopieren und Einfuegen ueber die Ablage */
    SetWindowText(e, "kopie");
    sm(e, EM_SETSEL, 0, MAKELONG(1, 4));
    sm(e, WM_COPY, 0, 0);
    sm(e, EM_SETSEL, 0, MAKELONG(5, 5));
    sm(e, WM_PASTE, 0, 0);
    txt("CopyPaste.Text", e);
    sm(e, EM_SETSEL, 0, MAKELONG(0, 2));
    sm(e, WM_CUT, 0, 0);
    txt("Cut.Text", e);
    lg_num("GetDlgCode.Edit", sm(e, WM_GETDLGCODE, 0, 0));
    lg_hex("Style.Edit", GetWindowLong(e, GWL_STYLE) & 0xFFFF);

    /* mehrzeilig */
    m = mk("EDIT", "", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
           5, 30, 120, 60, 202);
    SetWindowText(m, "a\r\nbb\r\nccc\r\n\r\neeeee");
    lg_num("ML.GetLineCount", sm(m, EM_GETLINECOUNT, 0, 0));
    for (i = 0; i < 6; i++) {
        wsprintf(k, "ML.LineIndex.%d", i);
        lg_num(k, sm(m, EM_LINEINDEX, i, 0));
    }
    lg_num("ML.LineIndex.-1", sm(m, EM_LINEINDEX, (WPARAM)-1, 0));
    lg_num("ML.LineLength.0", sm(m, EM_LINELENGTH, 0, 0));
    lg_num("ML.LineLength.4", sm(m, EM_LINELENGTH, 4, 0));
    lg_num("ML.LineLength.8", sm(m, EM_LINELENGTH, 8, 0));
    lg_num("ML.LineLength.13", sm(m, EM_LINELENGTH, 13, 0));
    for (i = 0; i < 16; i += 3) {
        wsprintf(k, "ML.LineFromChar.%d", i);
        lg_num(k, sm(m, EM_LINEFROMCHAR, i, 0));
    }
    *(WORD *)b = 10;
    i = (int)sm(m, EM_GETLINE, 2, (LPARAM)(LPSTR)b);
    b[i] = 0;
    lg_num("ML.GetLine.2.n", i);
    lg_str("ML.GetLine.2", b);
    *(WORD *)b = 2;
    i = (int)sm(m, EM_GETLINE, 4, (LPARAM)(LPSTR)b);
    lg_num("ML.GetLine.4.n2", i);
    *(WORD *)b = 10;
    lg_num("ML.GetLine.9.n", sm(m, EM_GETLINE, 9, (LPARAM)(LPSTR)b));
    lg_num("ML.FirstVisible", sm(m, EM_GETFIRSTVISIBLELINE, 0, 0));
    sm(m, EM_SETSEL, 0, MAKELONG(4, 4));
    sm(m, EM_LINEFROMCHAR, (WPARAM)-1, 0);
    lg_num("ML.LineFromChar.-1", sm(m, EM_LINEFROMCHAR, (WPARAM)-1, 0));
    lg_num("ML.LineIndex.-1.sel", sm(m, EM_LINEINDEX, (WPARAM)-1, 0));
    lg_num("ML.GetDlgCode", sm(m, WM_GETDLGCODE, 0, 0));
    lg_num("ML.GetTextLength", sm(m, WM_GETTEXTLENGTH, 0, 0));
    nclr();
    sm(m, EM_SETSEL, 0, MAKELONG(0, 0));
    sm(m, WM_CHAR, 13, 1);
    nlog("ML.Enter.Meldungen");
    lg_num("ML.Enter.Lines", sm(m, EM_GETLINECOUNT, 0, 0));
    lg_num("ML.Enter.Len", sm(m, WM_GETTEXTLENGTH, 0, 0));

    /* Grossbuchstaben, Kennwort */
    u = mk("EDIT", "abc", WS_BORDER | ES_UPPERCASE, 130, 5, 60, 20, 203);
    txt("Upper.Create", u);
    SetWindowText(u, "def");
    txt("Upper.SetText", u);
    sm(u, EM_SETSEL, 0, MAKELONG(3, 3));
    ch(u, "gh");
    txt("Upper.Char", u);
    u = mk("EDIT", "", WS_BORDER | ES_LOWERCASE, 130, 30, 60, 20, 204);
    ch(u, "AbC");
    txt("Lower.Char", u);
    pw = mk("EDIT", "geheim", WS_BORDER | ES_PASSWORD, 130, 55, 60, 20, 205);
    lg_num("Password.Char", sm(pw, EM_GETPASSWORDCHAR, 0, 0));
    txt("Password.Text", pw);
    sm(pw, EM_SETPASSWORDCHAR, '#', 0);
    lg_num("Password.SetChar", sm(pw, EM_GETPASSWORDCHAR, 0, 0));
    lg_num("Password.Edit", sm(e, EM_GETPASSWORDCHAR, 0, 0));
    u = mk("EDIT", "fest", WS_BORDER | ES_READONLY, 130, 80, 60, 20, 206);
    sm(u, EM_SETSEL, 0, MAKELONG(4, 4));
    ch(u, "x");
    txt("ReadOnly.Text", u);
    lg_num("ReadOnly.SetReadOnly", sm(u, EM_SETREADONLY, 0, 0));
    ch(u, "y");
    txt("ReadOnly.nachAus", u);
    DestroyWindow(u);
    DestroyWindow(pw);
    DestroyWindow(m);
    DestroyWindow(e);
}

static void lbtext(LPCSTR key, HWND h, int i)
{
    int n = (int)sm(h, LB_GETTEXT, i, (LPARAM)(LPSTR)b);
    if (n < 0)
        wsprintf(b, "<%d>", n);
    lg_str(key, b);
}

static void lball(LPCSTR key, HWND h)   /* alle Eintraege mit | getrennt */
{
    int i, n = (int)sm(h, LB_GETCOUNT, 0, 0), o = 0;
    static char a[200];
    a[0] = 0;
    for (i = 0; i < n && o < 180; i++) {
        sm(h, LB_GETTEXT, i, (LPARAM)(LPSTR)b);
        o += wsprintf(a + o, i ? "|%s" : "%s", (LPSTR)b);
    }
    lg_str(key, a);
}

static void t_list(void)
{
    HWND l, s, m;
    int i, it[8];
    RECT r;
    lg_group("USER.Ctl.List");
    l = mk("LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 5, 5, 100, 80, 301);
    lg_num("Add.0", sm(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"Birne"));
    lg_num("Add.1", sm(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"apfel"));
    lg_num("Add.2", sm(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"Apfelbaum"));
    lg_num("Insert.1", sm(l, LB_INSERTSTRING, 1, (LPARAM)(LPSTR)"Kiwi"));
    lg_num("Insert.-1", sm(l, LB_INSERTSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"Zitrone"));
    lg_num("Insert.99", sm(l, LB_INSERTSTRING, 99, (LPARAM)(LPSTR)"Fehl"));
    lball("Inhalt", l);
    lg_num("GetCount", sm(l, LB_GETCOUNT, 0, 0));
    lg_num("GetTextLen.2", sm(l, LB_GETTEXTLEN, 2, 0));
    lg_num("GetTextLen.9", sm(l, LB_GETTEXTLEN, 9, 0));
    lbtext("GetText.9", l, 9);
    lg_num("Find.apf", sm(l, LB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"APF"));
    lg_num("Find.apf.ab2", sm(l, LB_FINDSTRING, 2, (LPARAM)(LPSTR)"apf"));
    lg_num("Find.apf.ab3", sm(l, LB_FINDSTRING, 3, (LPARAM)(LPSTR)"apf"));
    lg_num("Find.leer", sm(l, LB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)""));
    lg_num("Find.fehlt", sm(l, LB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"xyz"));
    lg_num("FindExact.apfel", sm(l, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(LPSTR)"APFEL"));
    lg_num("FindExact.apf", sm(l, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(LPSTR)"apf"));
    lg_num("GetCurSel.neu", sm(l, LB_GETCURSEL, 0, 0));
    nclr();
    lg_num("SetCurSel.2", sm(l, LB_SETCURSEL, 2, 0));
    nlog("SetCurSel.Meldungen");
    lg_num("GetCurSel", sm(l, LB_GETCURSEL, 0, 0));
    lg_num("SetCurSel.9", sm(l, LB_SETCURSEL, 9, 0));
    lg_num("GetCurSel.nach9", sm(l, LB_GETCURSEL, 0, 0));
    lg_num("SetCurSel.-1", sm(l, LB_SETCURSEL, (WPARAM)-1, 0));
    lg_num("SelectString.ki", sm(l, LB_SELECTSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"ki"));
    lg_num("GetCurSel.nachSelect", sm(l, LB_GETCURSEL, 0, 0));
    lg_num("GetSel.1", sm(l, LB_GETSEL, 1, 0));
    lg_num("SetItemData", sm(l, LB_SETITEMDATA, 1, 0x12345678L));
    lg_hex("GetItemData.1", sm(l, LB_GETITEMDATA, 1, 0));
    lg_hex("GetItemData.0", sm(l, LB_GETITEMDATA, 0, 0));
    lg_num("GetItemData.9", sm(l, LB_GETITEMDATA, 9, 0));
    lg_num("Delete.0", sm(l, LB_DELETESTRING, 0, 0));
    lg_num("Delete.9", sm(l, LB_DELETESTRING, 9, 0));
    lg_num("GetCurSel.nachDelete", sm(l, LB_GETCURSEL, 0, 0));
    lg_hex("GetItemData.0.nachDelete", sm(l, LB_GETITEMDATA, 0, 0));
    lg_num("GetTopIndex", sm(l, LB_GETTOPINDEX, 0, 0));
    lg_num("SetTopIndex.2", sm(l, LB_SETTOPINDEX, 2, 0));
    lg_num("GetItemRect.rueck", sm(l, LB_GETITEMRECT, 0, (LPARAM)(RECT FAR *)&r));
    lg_num("GetItemRect.9", sm(l, LB_GETITEMRECT, 9, (LPARAM)(RECT FAR *)&r));
    lg_env("ItemHeight", sm(l, LB_GETITEMHEIGHT, 0, 0));
    lg_num("GetDlgCode", sm(l, WM_GETDLGCODE, 0, 0));
    nclr();
    sm(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 3));
    sm(l, WM_LBUTTONUP, 0, MAKELONG(5, 3));
    nlog("Klick.Meldungen");
    lg_num("Klick.CurSel", sm(l, LB_GETCURSEL, 0, 0));
    nclr();
    sm(l, WM_KEYDOWN, VK_DOWN, 1);
    nlog("Runter.Meldungen");
    lg_num("Runter.CurSel", sm(l, LB_GETCURSEL, 0, 0));
    nclr();
    sm(l, WM_CHAR, 'z', 1);
    nlog("Char.z.Meldungen");
    lg_num("Char.z.CurSel", sm(l, LB_GETCURSEL, 0, 0));
    sm(l, LB_RESETCONTENT, 0, 0);
    lg_num("Reset.Count", sm(l, LB_GETCOUNT, 0, 0));
    lg_num("Reset.CurSel", sm(l, LB_GETCURSEL, 0, 0));
    /* leere Liste: Index 0 liefert trotzdem ein Rechteck (Wine) */
    r.left = r.top = -7;
    lg_num("GetItemRect.leer.0", sm(l, LB_GETITEMRECT, 0, (LPARAM)(RECT FAR *)&r));
    lg_num("GetItemRect.leer.0.left", r.left);
    lg_num("GetItemRect.leer.0.top", r.top);
    lg_num("GetItemRect.leer.1", sm(l, LB_GETITEMRECT, 1, (LPARAM)(RECT FAR *)&r));

    /* sortiert */
    s = mk("LISTBOX", "", WS_BORDER | LBS_SORT | LBS_NOTIFY, 110, 5, 100, 80, 302);
    lg_num("Sort.Add.b", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"b"));
    lg_num("Sort.Add.A", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"A"));
    lg_num("Sort.Add.a", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"a"));
    lg_num("Sort.Add.C", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"C"));
    lg_num("Sort.Add.ae", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"\xE4"));
    lg_num("Sort.Add.10", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"10"));
    lg_num("Sort.Add.9", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"9"));
    lg_num("Sort.Add.leer", sm(s, LB_ADDSTRING, 0, (LPARAM)(LPSTR)""));
    lg_num("Sort.Insert.0", sm(s, LB_INSERTSTRING, 0, (LPARAM)(LPSTR)"zz"));
    lball("Sort.Inhalt", s);
    lg_hex("Sort.Style", GetWindowLong(s, GWL_STYLE) & 0xFFFF);

    /* Mehrfachauswahl */
    m = mk("LISTBOX", "", WS_BORDER | LBS_MULTIPLESEL, 5, 90, 100, 60, 303);
    for (i = 0; i < 5; i++) {
        wsprintf(b, "E%d", i);
        sm(m, LB_ADDSTRING, 0, (LPARAM)(LPSTR)b);
    }
    lg_num("Multi.SetSel.1", sm(m, LB_SETSEL, 1, MAKELONG(1, 0)));
    lg_num("Multi.SetSel.3", sm(m, LB_SETSEL, 1, MAKELONG(3, 0)));
    lg_num("Multi.SetSel.9", sm(m, LB_SETSEL, 1, MAKELONG(9, 0)));
    lg_num("Multi.GetSelCount", sm(m, LB_GETSELCOUNT, 0, 0));
    for (i = 0; i < 8; i++) it[i] = -7;
    lg_num("Multi.GetSelItems", sm(m, LB_GETSELITEMS, 8, (LPARAM)(int FAR *)it));
    wsprintf(b, "%d,%d,%d", it[0], it[1], it[2]);
    lg_raw("Multi.GetSelItems.Werte", b);
    lg_num("Multi.GetSel.3", sm(m, LB_GETSEL, 3, 0));
    lg_num("Multi.GetSel.2", sm(m, LB_GETSEL, 2, 0));
    lg_num("Multi.GetCurSel", sm(m, LB_GETCURSEL, 0, 0));
    lg_num("Multi.SetCurSel", sm(m, LB_SETCURSEL, 2, 0));
    lg_num("Multi.SetSel.alle", sm(m, LB_SETSEL, 1, MAKELONG(-1, -1)));
    lg_num("Multi.GetSelCount.alle", sm(m, LB_GETSELCOUNT, 0, 0));
    lg_num("Multi.SetSel.keine", sm(m, LB_SETSEL, 0, MAKELONG(-1, -1)));
    lg_num("Multi.GetSelCount.keine", sm(m, LB_GETSELCOUNT, 0, 0));
    lg_num("Single.GetSelCount", sm(s, LB_GETSELCOUNT, 0, 0));
    lg_num("Single.SetSel", sm(s, LB_SETSEL, 1, MAKELONG(1, 0)));
    DestroyWindow(m);
    DestroyWindow(s);
    DestroyWindow(l);
}

/* Owner-Draw-Liste: welche WM_DRAWITEM bei Auswahl und Fokus kommen
   ("Aktion Eintrag:Zustand", g = ganz, a = Auswahl, f = Fokus). "nach" =
   was danach noch als Neuzeichnen ansteht. Das Office-4.2c-Setup fuehrt
   den Balken seiner Optionsliste nur an ODA_FOCUS nach */
static HWND odh;
static void od(LPCSTR key)
{
    char kk[40];
    lg_raw(key, nnt ? nt : "-");
    nclr();
    UpdateWindow(odh);
    wsprintf(kk, "%s.nach", key);
    nlog(kk);
}
static void od_run(LPCSTR nm, DWORD st)
{
    HWND l, e;
    int i;
    char g[32];
    wsprintf(g, "USER.Ctl.Owner.%s", nm);
    lg_group(g);
    e = mk("EDIT", "", WS_BORDER, 5, 200, 100, 20, 311);
    SetFocus(e);
    odl = 1;
    l = odh = mk("LISTBOX", "", WS_BORDER | LBS_NOTIFY | LBS_OWNERDRAWFIXED | st, 5, 5, 100, 82, 310);
    sm(l, LB_SETITEMHEIGHT, 0, 20);             /* genau 4 Zeilen        */
    UpdateWindow(l);
    nclr();
    for (i = 0; i < 3; i++)
        sm(l, LB_ADDSTRING, 0, 100 + i);
    od("Neu");
    sm(l, LB_ADDSTRING, 0, 103);
    od("NochEiner");
    sm(l, LB_SETCURSEL, 1, 0);
    od("SetCurSel.1");
    sm(l, LB_SETSEL, 1, MAKELONG(0, 0));
    od("SetSel.0");
    sm(l, WM_KEYDOWN, VK_DOWN, 1);
    od("Runter.ohneFokus");
    SetFocus(l);
    od("SetFocus");
    sm(l, WM_KEYDOWN, VK_UP, 1);
    od("Hoch");
    sm(l, WM_KEYDOWN, VK_SPACE, 1);
    od("Leertaste");
    sm(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 45));
    od("Klick.2.unten");
    sm(l, WM_LBUTTONUP, 0, MAKELONG(5, 45));
    od("Klick.2.oben");
    sm(l, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    sm(l, WM_LBUTTONUP, 0, MAKELONG(5, 5));
    od("Klick.0");
    sm(l, LB_SETCURSEL, 2, 0);
    od("SetCurSel.2");
    sm(l, LB_SETCURSEL, 2, 0);
    od("SetCurSel.2.nochmal");
    sm(l, LB_SETSEL, 0, MAKELONG(2, 0));
    od("SetSel.2.aus");
    sm(l, LB_SETSEL, 1, MAKELONG(3, 0));
    od("SetSel.3.an");
    sm(l, LB_SETSEL, 1, MAKELONG(-1, -1));
    od("SetSel.alle");
    lg_num("SetCaretIndex.1.rueck", sm(l, LB_SETCARETINDEX, 1, 0));
    lg_num("GetCaretIndex.rueck", sm(l, LB_GETCARETINDEX, 0, 0));
    od("SetCaretIndex.1");
    sm(l, LB_INSERTSTRING, 0, 99);
    od("Insert.0");
    sm(l, LB_DELETESTRING, 0, 0);
    od("Delete.0");
    sm(l, LB_SETCURSEL, (WPARAM)-1, 0);
    od("SetCurSel.-1");
    for (i = 4; i < 9; i++)
        sm(l, LB_ADDSTRING, 0, 100 + i);
    UpdateWindow(l);
    nclr();
    sm(l, LB_SETTOPINDEX, 0, 0);
    sm(l, LB_SETCARETINDEX, 2, 0);
    UpdateWindow(l);
    nclr();
    sm(l, WM_KEYDOWN, VK_END, 1);
    od("Ende.rollt");
    SetFocus(e);
    od("FokusWeg");
    odl = 0;
    DestroyWindow(l);
    DestroyWindow(e);
}
/* Rand der Liste: Lage, Stil und Arbeitsbereich nach dem Anlegen und nach
   dem Fuellen (Bildlaufleiste kommt und geht). Der Objektinspektor von
   Delphi 1.0 richtet seine Spalten danach */
static void lrand(HWND h, LPCSTR n)
{
    RECT r, c;
    POINT p;
    char t[80];
    p.x = p.y = 0;
    ClientToScreen(P, &p);
    GetWindowRect(h, &r);
    GetClientRect(h, &c);
    wsprintf(t, "%08lX %d,%d %dx%d C%dx%d", GetWindowLong(h, GWL_STYLE), r.left - p.x,
             r.top - p.y, r.right - r.left, r.bottom - r.top, c.right, c.bottom);
    p.x = p.y = 0;
    ClientToScreen(h, &p);
    wsprintf(t + lstrlen(t), " +%d,%d", p.x - r.left, p.y - r.top);
    lg_raw(n, t);
}
static void t_lrand(void)
{
    static const struct { LPCSTR n; DWORD st; } f[] = {
        { "leer", 0 },
        { "Rand", WS_BORDER },
        { "Senk", WS_VSCROLL },
        { "RandSenk", WS_BORDER | WS_VSCROLL },
        { "RandWaag", WS_BORDER | WS_HSCROLL },
        { "Fest", WS_BORDER | WS_VSCROLL | LBS_DISABLENOSCROLL },
    };
    static const int g[] = { 0, 60 };
    char k[40];
    HWND h;
    int i, j, n;
    lg_group("USER.Ctl.ListRand");
    for (i = 0; i < sizeof(f) / sizeof(f[0]); i++)
        for (j = 0; j < 2; j++) {
            h = CreateWindow("LISTBOX", "", WS_CHILD | WS_VISIBLE | LBS_NOINTEGRALHEIGHT | f[i].st,
                             20, 30, g[j], g[j], P, (HMENU)7, inst, NULL);
            wsprintf(k, "%s.%d", f[i].n, g[j]);
            lrand(h, k);
            SetWindowPos(h, 0, 25, 35, 80, 70, SWP_NOZORDER);
            wsprintf(k, "%s.%d.Pos", f[i].n, g[j]);
            lrand(h, k);
            for (n = 0; n < 12; n++)
                SendMessage(h, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"x");
            wsprintf(k, "%s.%d.voll", f[i].n, g[j]);
            lrand(h, k);
            DestroyWindow(h);
        }
}

static void t_odlist(void)
{
    od_run("Einzel", 0);
    od_run("Mehrfach", LBS_MULTIPLESEL);
    od_run("Erweitert", LBS_EXTENDEDSEL);
}

static void cbtext(LPCSTR key, HWND h)
{
    GetWindowText(h, b, sizeof(b));
    lg_str(key, b);
}

static void t_combo(void)
{
    HWND c, d;
    lg_group("USER.Ctl.Combo");
    c = mk("COMBOBOX", "", CBS_DROPDOWNLIST | CBS_SORT | WS_VSCROLL, 5, 5, 100, 100, 401);
    lg_num("List.Add.b", sm(c, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"beta"));
    lg_num("List.Add.a", sm(c, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"Alpha"));
    lg_num("List.Add.g", sm(c, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"gamma"));
    lg_num("List.GetCount", sm(c, CB_GETCOUNT, 0, 0));
    lg_num("List.GetCurSel", sm(c, CB_GETCURSEL, 0, 0));
    cbtext("List.Text.neu", c);
    nclr();
    lg_num("List.SetCurSel.1", sm(c, CB_SETCURSEL, 1, 0));
    nlog("List.SetCurSel.Meldungen");
    cbtext("List.Text.nach1", c);
    lg_num("List.GetTextLength", sm(c, WM_GETTEXTLENGTH, 0, 0));
    lg_num("List.SetCurSel.9", sm(c, CB_SETCURSEL, 9, 0));
    lg_num("List.GetCurSel.nach9", sm(c, CB_GETCURSEL, 0, 0));
    cbtext("List.Text.nach9", c);
    lg_num("List.SelectString.g", sm(c, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"G"));
    cbtext("List.Text.nachSelect", c);
    lg_num("List.Find.al", sm(c, CB_FINDSTRING, (WPARAM)-1, (LPARAM)(LPSTR)"al"));
    lg_num("List.FindExact.beta", sm(c, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(LPSTR)"BETA"));
    lg_num("List.GetLBText.0", sm(c, CB_GETLBTEXT, 0, (LPARAM)(LPSTR)b));
    lg_str("List.GetLBText.0.Text", b);
    lg_num("List.GetLBTextLen.2", sm(c, CB_GETLBTEXTLEN, 2, 0));
    lg_num("List.GetLBText.9", sm(c, CB_GETLBTEXT, 9, (LPARAM)(LPSTR)b));
    lg_num("List.GetEditSel", sm(c, CB_GETEDITSEL, 0, 0));
    lg_num("List.LimitText", sm(c, CB_LIMITTEXT, 3, 0));
    lg_num("List.SetEditSel", sm(c, CB_SETEDITSEL, 0, 0));
    SetWindowText(c, "beta");
    lg_num("List.GetCurSel.nachSetText", sm(c, CB_GETCURSEL, 0, 0));
    SetWindowText(c, "nix");
    cbtext("List.Text.nachFehlt", c);
    lg_num("List.SetItemData", sm(c, CB_SETITEMDATA, 0, 0x55AA55AAL));
    lg_hex("List.GetItemData", sm(c, CB_GETITEMDATA, 0, 0));
    lg_num("List.GetDroppedState", sm(c, CB_GETDROPPEDSTATE, 0, 0));
    lg_num("List.GetExtendedUI", sm(c, CB_GETEXTENDEDUI, 0, 0));
    lg_num("List.SetExtendedUI", sm(c, CB_SETEXTENDEDUI, 1, 0));
    lg_num("List.GetExtendedUI.nach", sm(c, CB_GETEXTENDEDUI, 0, 0));
    lg_num("List.Delete.0", sm(c, CB_DELETESTRING, 0, 0));
    lg_num("List.Delete.9", sm(c, CB_DELETESTRING, 9, 0));
    lg_num("List.GetDlgCode", sm(c, WM_GETDLGCODE, 0, 0));
    sm(c, CB_RESETCONTENT, 0, 0);
    lg_num("List.Reset.Count", sm(c, CB_GETCOUNT, 0, 0));
    cbtext("List.Reset.Text", c);

    d = mk("COMBOBOX", "", CBS_DROPDOWN | WS_VSCROLL, 110, 5, 100, 100, 402);
    {                                   /* breiter: Eingabefeld geht mit */
        RECT r0, r1;
        GetWindowRect(GetWindow(d, GW_CHILD), &r0);
        MoveWindow(d, 110, 5, 140, 100, TRUE);
        GetWindowRect(GetWindow(d, GW_CHILD), &r1);
        lg_num("Drop.breiter.Feld", (r1.right - r1.left) - (r0.right - r0.left));
        MoveWindow(d, 110, 5, 100, 100, TRUE);
    }
    sm(d, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"eins");
    sm(d, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"zwei");
    nclr();
    SetWindowText(d, "zwei");
    nlog("Drop.SetText.Meldungen");
    lg_num("Drop.GetCurSel.nachSetText", sm(d, CB_GETCURSEL, 0, 0));
    nclr();
    lg_num("Drop.SetCurSel.0", sm(d, CB_SETCURSEL, 0, 0));
    nlog("Drop.SetCurSel.Meldungen");
    cbtext("Drop.Text.nach0", d);
    {
        DWORD r = sm(d, CB_GETEDITSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(r), HIWORD(r));
        lg_raw("Drop.GetEditSel", b);
    }
    lg_num("Drop.SetEditSel", sm(d, CB_SETEDITSEL, 0, MAKELONG(1, 3)));
    {
        DWORD r = sm(d, CB_GETEDITSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(r), HIWORD(r));
        lg_raw("Drop.GetEditSel.1.3", b);
    }
    lg_num("Drop.SetCurSel.-1", sm(d, CB_SETCURSEL, (WPARAM)-1, 0));
    cbtext("Drop.Text.nach-1", d);
    lg_num("Drop.LimitText", sm(d, CB_LIMITTEXT, 3, 0));
    SetWindowText(d, "abcdef");
    cbtext("Drop.Text.lang", d);
    lg_num("Drop.GetDlgCode", sm(d, WM_GETDLGCODE, 0, 0));
    lg_num("Drop.Edit.GetDlgCode", sm(GetWindow(d, GW_CHILD), WM_GETDLGCODE, 0, 0));
    lg_hex("Drop.Edit.Style", GetWindowLong(GetWindow(d, GW_CHILD), GWL_STYLE));
    lg_hex("Drop.Edit.ExStyle", GetWindowLong(GetWindow(d, GW_CHILD), GWL_EXSTYLE));
    lg_num("Drop.Edit.ID", GetDlgCtrlID(GetWindow(d, GW_CHILD)));
    DestroyWindow(d);
    DestroyWindow(c);
}

static void t_button(void)
{
    static const struct { DWORD st; const char *n; } bs[] = {
        { BS_PUSHBUTTON, "Push" }, { BS_DEFPUSHBUTTON, "DefPush" },
        { BS_CHECKBOX, "Check" }, { BS_AUTOCHECKBOX, "AutoCheck" },
        { BS_RADIOBUTTON, "Radio" }, { BS_3STATE, "3State" },
        { BS_AUTO3STATE, "Auto3State" }, { BS_GROUPBOX, "Group" },
        { BS_AUTORADIOBUTTON, "AutoRadio" }, { BS_OWNERDRAW, "Owner" },
    };
    HWND h, r1, r2, r3;
    int i;
    lg_group("USER.Ctl.Button");
    for (i = 0; i < (int)(sizeof(bs) / sizeof(bs[0])); i++) {
        h = mk("BUTTON", "K", bs[i].st, 5, 5, 60, 20, 500 + i);
        wsprintf(k, "%s.GetDlgCode", (LPSTR)bs[i].n);
        lg_num(k, sm(h, WM_GETDLGCODE, 0, 0));
        wsprintf(k, "%s.GetCheck", (LPSTR)bs[i].n);
        lg_num(k, sm(h, BM_GETCHECK, 0, 0));
        sm(h, BM_SETCHECK, 1, 0);
        wsprintf(k, "%s.SetCheck1", (LPSTR)bs[i].n);
        lg_num(k, sm(h, BM_GETCHECK, 0, 0));
        sm(h, BM_SETCHECK, 2, 0);
        wsprintf(k, "%s.SetCheck2", (LPSTR)bs[i].n);
        lg_num(k, sm(h, BM_GETCHECK, 0, 0));
        wsprintf(k, "%s.GetState", (LPSTR)bs[i].n);
        lg_hex(k, sm(h, BM_GETSTATE, 0, 0));
        sm(h, BM_SETCHECK, 0, 0);
        nclr();
        sm(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(2, 2));
        wsprintf(k, "%s.State.gedrueckt", (LPSTR)bs[i].n);
        lg_hex(k, sm(h, BM_GETSTATE, 0, 0));
        sm(h, WM_LBUTTONUP, 0, MAKELONG(2, 2));
        wsprintf(k, "%s.Klick.Meldungen", (LPSTR)bs[i].n);
        nlog(k);
        wsprintf(k, "%s.Klick.Check", (LPSTR)bs[i].n);
        lg_num(k, sm(h, BM_GETCHECK, 0, 0));
        wsprintf(k, "%s.Style", (LPSTR)bs[i].n);
        lg_hex(k, GetWindowLong(h, GWL_STYLE) & 0xFFFF);
        DestroyWindow(h);
    }
    h = mk("BUTTON", "K", BS_PUSHBUTTON, 5, 5, 60, 20, 520);
    sm(h, BM_SETSTATE, 1, 0);
    lg_hex("SetState.1", sm(h, BM_GETSTATE, 0, 0));
    sm(h, BM_SETSTATE, 0, 0);
    sm(h, BM_SETSTYLE, BS_DEFPUSHBUTTON, 0);
    lg_hex("SetStyle.Def", GetWindowLong(h, GWL_STYLE) & 0xFFFF);
    lg_num("SetStyle.Def.DlgCode", sm(h, WM_GETDLGCODE, 0, 0));
    nclr();
    sm(h, WM_KEYDOWN, VK_SPACE, 1);
    sm(h, WM_KEYUP, VK_SPACE, 0xC0000001L);
    nlog("Leertaste.Meldungen");
    DestroyWindow(h);

    /* Gruppe automatischer Optionsfelder, Dlg-Hilfen */
    r1 = mk("BUTTON", "1", BS_AUTORADIOBUTTON | WS_GROUP, 5, 30, 50, 20, 531);
    r2 = mk("BUTTON", "2", BS_AUTORADIOBUTTON, 60, 30, 50, 20, 532);
    r3 = mk("BUTTON", "3", BS_AUTORADIOBUTTON, 115, 30, 50, 20, 533);
    CheckRadioButton(P, 531, 533, 532);
    wsprintf(b, "%d%d%d", IsDlgButtonChecked(P, 531), IsDlgButtonChecked(P, 532),
             IsDlgButtonChecked(P, 533));
    lg_raw("CheckRadioButton", b);
    nclr();
    sm(r3, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(2, 2));
    sm(r3, WM_LBUTTONUP, 0, MAKELONG(2, 2));
    nlog("AutoRadio.Klick.Meldungen");
    wsprintf(b, "%d%d%d", IsDlgButtonChecked(P, 531), IsDlgButtonChecked(P, 532),
             IsDlgButtonChecked(P, 533));
    lg_raw("AutoRadio.Klick", b);
    CheckDlgButton(P, 531, 2);
    lg_num("CheckDlgButton.2", IsDlgButtonChecked(P, 531));
    lg_num("IsDlgButtonChecked.fehlt", IsDlgButtonChecked(P, 999));
    DestroyWindow(r1);
    DestroyWindow(r2);
    DestroyWindow(r3);
}

static void t_scroll(void)
{
    HWND s;
    int lo, hi;
    lg_group("USER.Ctl.Scroll");
    s = mk("SCROLLBAR", "", SBS_HORZ, 5, 5, 150, 16, 601);
    GetScrollRange(s, SB_CTL, &lo, &hi);
    wsprintf(b, "%d,%d", lo, hi);
    lg_raw("Range.neu", b);
    lg_num("Pos.neu", GetScrollPos(s, SB_CTL));
    SetScrollRange(s, SB_CTL, 0, 100, FALSE);
    lg_num("SetPos.50", SetScrollPos(s, SB_CTL, 50, FALSE));
    lg_num("SetPos.150", SetScrollPos(s, SB_CTL, 150, FALSE));
    lg_num("Pos.nach150", GetScrollPos(s, SB_CTL));
    lg_num("SetPos.-5", SetScrollPos(s, SB_CTL, -5, FALSE));
    lg_num("Pos.nach-5", GetScrollPos(s, SB_CTL));
    SetScrollPos(s, SB_CTL, 80, FALSE);
    SetScrollRange(s, SB_CTL, 0, 50, FALSE);
    lg_num("Pos.nachRange50", GetScrollPos(s, SB_CTL));
    SetScrollRange(s, SB_CTL, 20, 10, FALSE);
    GetScrollRange(s, SB_CTL, &lo, &hi);
    wsprintf(b, "%d,%d", lo, hi);
    lg_raw("Range.20.10", b);
    lg_num("Pos.nachRange20.10", GetScrollPos(s, SB_CTL));
    lg_num("GetDlgCode", sm(s, WM_GETDLGCODE, 0, 0));
    DestroyWindow(s);
    /* Leisten des Fensters */
    lg_hex("Fenster.Style.vorher", GetWindowLong(P, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL));
    SetScrollRange(P, SB_VERT, 0, 10, FALSE);
    lg_hex("Fenster.Style.Range10", GetWindowLong(P, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL));
    lg_num("Fenster.SetPos.4", SetScrollPos(P, SB_VERT, 4, FALSE));
    lg_num("Fenster.GetPos", GetScrollPos(P, SB_VERT));
    SetScrollRange(P, SB_VERT, 0, 0, FALSE);
    lg_hex("Fenster.Style.Range0", GetWindowLong(P, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL));
    lg_num("Fenster.GetPos.Range0", GetScrollPos(P, SB_VERT));
    GetScrollRange(P, SB_HORZ, &lo, &hi);
    wsprintf(b, "%d,%d", lo, hi);
    lg_raw("Fenster.Range.Horz", b);
}

static void t_static(void)
{
    HWND s;
    BOOL ok;
    lg_group("USER.Ctl.Static");
    s = mk("STATIC", "Text", SS_LEFT, 5, 5, 60, 16, 701);
    lg_num("GetDlgCode", sm(s, WM_GETDLGCODE, 0, 0));
    SetWindowText(s, "Neu");
    txt("SetText", s);
    lg_hex("Style", GetWindowLong(s, GWL_STYLE) & 0xFFFF);
    DestroyWindow(s);
    /* Dlg-Hilfen am gewoehnlichen Fenster */
    lg_group("USER.Ctl.Dlg");
    s = mk("EDIT", "", WS_BORDER, 5, 5, 60, 20, 702);
    lg_yes("GetDlgItem", GetDlgItem(P, 702) == s);
    lg_yes("GetDlgItem.fehlt", GetDlgItem(P, 999) != 0);
    lg_num("GetDlgCtrlID", GetDlgCtrlID(s));
    SetDlgItemInt(P, 702, (UINT)-12, TRUE);
    txt("SetDlgItemInt.signed", s);
    SetDlgItemInt(P, 702, (UINT)-12, FALSE);
    txt("SetDlgItemInt.unsigned", s);
    {
        static const char *const in[] = { "42", " 42", "42 ", "-42", "4x", "", "+7",
                                          "70000", "-40000", "0x10" };
        int i;
        UINT v;
        for (i = 0; i < 10; i++) {
            SetWindowText(s, in[i]);
            ok = 77;
            v = GetDlgItemInt(P, 702, &ok, TRUE);
            wsprintf(b, "%d,%d", (int)v, ok);
            wsprintf(k, "GetDlgItemInt.s.%d", i);
            lg_raw(k, b);
            ok = 77;
            v = GetDlgItemInt(P, 702, &ok, FALSE);
            wsprintf(b, "%u,%d", v, ok);
            wsprintf(k, "GetDlgItemInt.u.%d", i);
            lg_raw(k, b);
        }
    }
    SetDlgItemText(P, 702, "dlg");
    lg_num("GetDlgItemText.n", GetDlgItemText(P, 702, b, sizeof(b)));
    lg_str("GetDlgItemText", b);
    lg_num("GetDlgItemText.n2", GetDlgItemText(P, 702, b, 2));
    lg_str("GetDlgItemText.2", b);
    lg_num("SendDlgItemMessage", SendDlgItemMessage(P, 702, WM_GETTEXTLENGTH, 0, 0));
    DestroyWindow(s);
}

/* WM_CTLCOLOR beim Zeichnen (Fund mit SDK-DlgEdit, 15.12.2026):
   welche Arten kommen beim Elternteil an, welche Farbe hat der Grund
   (Vorgabe bzw. roter Pinsel aus dem Elternteil) */
static void cpaint(LPCSTR nm, LPCSTR cls, DWORD st, int cx, int cy, int px, int py)
{
    HWND h;
    HDC dc;
    int m;
    for (m = 0; m < 2; m++) {
        cmode = m;
        h = mk(cls, "", st, 5, 5, cx, cy, 300);
        ncc = 0; cc[0] = 0;
        InvalidateRect(h, NULL, TRUE);
        UpdateWindow(h);
        wsprintf(k, "%s.%s.Arten", nm, m ? "rot" : "vor");
        lg_raw(k, ncc ? cc : "-");
        dc = GetDC(h);
        wsprintf(k, "%s.%s.Grund", nm, m ? "rot" : "vor");
        lg_hex(k, GetPixel(dc, px, py));
        ReleaseDC(h, dc);
        DestroyWindow(h);
        UpdateWindow(P);                /* Grund fuer das naechste frisch */
    }
    cmode = 0;
}

static void t_color(void)
{
    lg_group("USER.Ctl.Farbe");
    rbr = CreateSolidBrush(RGB(255, 0, 0));
    cpaint("Edit", "EDIT", WS_BORDER, 120, 20, 110, 10);
    cpaint("EditAus", "EDIT", WS_BORDER | WS_DISABLED, 120, 20, 110, 10);
    cpaint("EditNurLesen", "EDIT", WS_BORDER | ES_READONLY, 120, 20, 110, 10);
    cpaint("Liste", "LISTBOX", WS_BORDER, 120, 60, 100, 40);
    cpaint("Kombi", "COMBOBOX", CBS_DROPDOWNLIST, 120, 80, 10, 8);
    cpaint("Knopf", "BUTTON", BS_PUSHBUTTON, 80, 24, 40, 12);
    cpaint("Kreuz", "BUTTON", BS_CHECKBOX, 80, 20, 76, 10);
    cpaint("Radio", "BUTTON", BS_RADIOBUTTON, 80, 20, 76, 10);
    cpaint("Gruppe", "BUTTON", BS_GROUPBOX, 80, 40, 40, 25);
    cpaint("Statisch", "STATIC", SS_LEFT, 80, 20, 76, 10);
    cpaint("Bildlauf", "SCROLLBAR", SBS_HORZ, 120, 16, 60, 8);
    DeleteObject(rbr);
}

/* Bildlaufleiste von Liste und mehrzeiligem Feld: nur sichtbar, wenn
   noetig (SDK-Beispiel DRAGDROP: leere Liste mit WS_VSCROLL) */
static void bar(LPCSTR key, HWND h)
{
    RECT r;
    GetClientRect(h, &r);
    wsprintf(b, "%d,%d,%s", (GetWindowLong(h, GWL_STYLE) & WS_VSCROLL) ? 1 : 0,
             (GetWindowLong(h, GWL_STYLE) & WS_HSCROLL) ? 1 : 0,
             (LPSTR)(r.right >= 98 ? "voll" : "schmal"));    /* Leistenbreite eigen */
    lg_raw(key, b);
}

static void t_bar(void)
{
    HWND l;
    int i;
    lg_group("USER.Ctl.Leiste");
    l = mk("LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 5, 5, 100, 80, 311);
    bar("Liste.leer", l);
    for (i = 0; i < 3; i++)
        sm(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"Zeile");
    bar("Liste.3", l);
    for (i = 0; i < 12; i++)
        sm(l, LB_ADDSTRING, 0, (LPARAM)(LPSTR)"Zeile");
    bar("Liste.15", l);
    sm(l, LB_DELETESTRING, 0, 0);
    bar("Liste.14", l);
    sm(l, LB_RESETCONTENT, 0, 0);
    bar("Liste.Reset", l);
    DestroyWindow(l);
    l = mk("LISTBOX", "", WS_BORDER | WS_VSCROLL | 0x1000L, 5, 5, 100, 80, 312);
    bar("Liste.NoScroll.leer", l);
    lg_yes("Liste.NoScroll.frei", IsWindowEnabled(l));
    DestroyWindow(l);
    l = mk("LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_SORT, 5, 5, 100, 80, 313);
    bar("Liste.Sort.leer", l);
    DestroyWindow(l);
    l = mk("EDIT", "", WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE, 5, 5, 100, 80, 314);
    bar("Edit.leer", l);
    for (i = 0; i < 10; i++)
        ch(l, "Zeile\r");
    bar("Edit.10", l);
    DestroyWindow(l);
    UpdateWindow(P);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    (void)hp; (void)cmd; (void)show;
    inst = hi;
    lg_open(hi, "R_CTL");
    wc.style = 0; wc.lpfnWndProc = PProc; wc.cbClsExtra = 0;
    wc.cbWndExtra = 0; wc.hInstance = hi; wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_Ctl";
    RegisterClass(&wc);
    P = CreateWindow("R_Ctl", "Steuerelemente", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                     50, 50, 400, 300, 0, 0, hi, NULL);
    t_edit();
    t_list();
    t_combo();
    t_button();
    t_scroll();
    t_static();
    t_color();
    t_bar();
    t_odlist();
    t_lrand();
    DestroyWindow(P);
    lg_close();
    return 0;
}
