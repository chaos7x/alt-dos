/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_DLG.EXE (docs/WIN16-TEST.md, Stufe 3):
 * der Dialog-Manager. Dialoge aus einer Vorlage im Speicher
 * (CreateDialogIndirect, DialogBoxIndirect), Anlegen, erster Fokus,
 * Tab-/Gruppenfolge, Standardknopf (DM_GETDEFID/DM_SETDEFID), Tasten
 * ueber IsDialogMessage (Tab, Pfeile, Enter, Esc, Kuerzel), WM_NEXTDLGCTL,
 * WM_CLOSE, Fensterwoerter DWL_*, modaler Lauf mit EndDialog.
 * Die Dialogprozedur schreibt ausgewaehlte Nachrichten in eine Folge
 * ("*.Seq.<Fall>.<n>", tools/w16cmp.py setzt sie zusammen). Idee nach
 * Wines dialog.c-Tests (LGPL), Code eigen.
 */
#include "w16log.h"

#ifndef DS_MODALFRAME
#define DS_MODALFRAME   0x80L
#endif
#ifndef DWL_MSGRESULT
#define DWL_MSGRESULT   0
#define DWL_DLGPROC     4
#define DWL_USER        8
#endif
#ifndef WM_NEXTDLGCTL
#define WM_NEXTDLGCTL   0x0028
#endif
#ifndef ES_WANTRETURN
#define ES_WANTRETURN   0x1000L
#endif

static HINSTANCE inst;
static HWND P, D;
static FARPROC dproc, eproc;
static FARPROC eold;                     /* Unterklasse Eingabefeld (Destroy) */
static char seq[600];
static int nseq, rec;
static char b[128], k[48];
static int user1;                       /* Aktion bei WM_USER+100 (modal; +0/+1 sind DM_GET/SETDEFID) */
static int initret = TRUE;              /* Rueckgabe von WM_INITDIALOG  */
static int initfocus;                   /* SetFocus in WM_INITDIALOG    */

/* ---- Vorlage im Speicher (Win16-Format) ---- */
static BYTE tb[1200];
static int tn, tcnt;

static void tw(WORD v) { tb[tn++] = (BYTE)v; tb[tn++] = (BYTE)(v >> 8); }
static void tdw(DWORD v) { tw(LOWORD(v)); tw(HIWORD(v)); }
static void ts(LPCSTR s) { do tb[tn++] = *s; while (*s++); }

static void t_begin(DWORD st, int x, int y, int cx, int cy, LPCSTR cap)
{
    tn = 0;
    tdw(st);
    tcnt = tn;
    tb[tn++] = 0;
    tw(x); tw(y); tw(cx); tw(cy);
    ts("");                             /* kein Menue                   */
    ts("");                             /* Standardklasse               */
    ts(cap);
}

static void t_item(int x, int y, int cx, int cy, int id, DWORD st, BYTE cls, LPCSTR t)
{
    tw(x); tw(y); tw(cx); tw(cy); tw(id);
    tdw(st | WS_CHILD);
    tb[tn++] = cls;                     /* 80h Knopf, 81h Edit, 82h Static, 83h Liste */
    ts(t);
    tb[tn++] = 0;                       /* keine Zusatzdaten            */
    tb[tcnt]++;
}

/* Dialog mit Gruppen, unsichtbarem und gesperrtem Element */
static void t_main(DWORD extra)
{
    t_begin(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | extra, 10, 10, 200, 140, "Dialog");
    t_item(5, 5, 40, 10, 101, WS_VISIBLE | SS_LEFT, 0x82, "&Name:");
    t_item(50, 5, 80, 12, 102, WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 0x81, "Text");
    t_item(5, 22, 40, 10, 103, WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON, 0x80, "&Eins");
    t_item(50, 22, 40, 10, 104, WS_VISIBLE | BS_AUTORADIOBUTTON, 0x80, "&Zwei");
    t_item(95, 22, 40, 10, 105, WS_VISIBLE | WS_DISABLED | BS_AUTORADIOBUTTON, 0x80, "&Drei");
    t_item(140, 22, 40, 10, 106, WS_VISIBLE | BS_AUTORADIOBUTTON, 0x80, "&Vier");
    t_item(5, 36, 60, 10, 107, WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTOCHECKBOX, 0x80, "&Kasten");
    t_item(5, 50, 60, 40, 108, WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY, 0x83, "");
    t_item(70, 50, 60, 40, 109, WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_MULTILINE, 0x81, "");
    t_item(135, 50, 50, 14, 110, WS_TABSTOP | BS_PUSHBUTTON, 0x80, "Unsichtbar");
    t_item(5, 100, 50, 14, IDOK, WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_DEFPUSHBUTTON, 0x80, "OK");
    t_item(60, 100, 50, 14, IDCANCEL, WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0x80, "Abbrechen");
    t_item(115, 100, 50, 14, 111, WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0x80, "&Hilfe");
}

/* ---- Folge ---- */
static int cid(HWND h) { return h ? GetDlgCtrlID(h) : 0; }

static void add(LPCSTR s)
{
    if (!rec || nseq > (int)sizeof(seq) - 40)
        return;
    seq[nseq++] = ' ';
    lstrcpy(seq + nseq, s);
    nseq += lstrlen(s);
}

BOOL CALLBACK __export DProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char t[32];
    switch (m) {
    case WM_INITDIALOG:
        wsprintf(t, "INIT(%d)", cid((HWND)w));
        add(t);
        if (initfocus) {
            SetFocus(GetDlgItem(h, initfocus));
            return FALSE;
        }
        return initret;
    case WM_SETFONT: add("SETFONT"); break;
    case WM_COMMAND:
        wsprintf(t, "CMD(%u/%u)", w, HIWORD(l));
        add(t);
        if (user1 && (w == IDOK || w == IDCANCEL)) {
            EndDialog(h, w == IDOK ? 4711 : 815);
            return TRUE;
        }
        break;
    case WM_CLOSE: add("CLOSE"); break;
    case WM_DESTROY: add("DESTROY"); break;
    case WM_NCDESTROY: add("NCDESTROY"); break;
    case WM_USER + 100:
        wsprintf(t, "USER100(%d)", IsWindowEnabled(P) ? 1 : 0);
        add(t);
        if (user1 == 1)
            EndDialog(h, 1234);
        else if (user1 == 2)
            PostMessage(h, WM_COMMAND, IDOK, MAKELONG(GetDlgItem(h, IDOK), 0));
        return TRUE;
    }
    return FALSE;
}

/* Unterklasse fuer das Eingabefeld 102: Fokusnachrichten in die Folge */
LRESULT CALLBACK __export EProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_KILLFOCUS)
        add("E.KILLFOCUS");
    else if (m == WM_DESTROY)
        add("E.DESTROY");
    return CallWindowProc(eold, h, m, w, l);
}

static void pump(void)
{
    MSG m;
    int n;
    for (n = 0; n < 100 && PeekMessage(&m, 0, 0, 0, PM_REMOVE); n++)
        if (!D || !IsDialogMessage(D, &m)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
}

static void start(void) { pump(); nseq = 0; seq[0] = 0; rec = 1; }

static void stop(LPCSTR key0)
{
    char key[48];
    int i = 0, n, part = 0, s0;
    pump();
    rec = 0;
    while (seq[i]) {
        s0 = i;
        for (n = 0; seq[i] && n < 8; ) {
            i++;
            if (seq[i] == ' ' || !seq[i])
                n++;
        }
        {
            char c = seq[i];
            seq[i] = 0;
            wsprintf(key, "Seq.%s.%d", (LPSTR)key0, ++part);
            lg_raw(key, seq + s0 + 1);
            seq[i] = c;
        }
    }
    if (!part) {
        wsprintf(key, "Seq.%s.1", (LPSTR)key0);
        lg_raw(key, "-");
    }
    wsprintf(key, "Seq.%s.Fokus", (LPSTR)key0);
    lg_num(key, cid(GetFocus()));
}

/* Taste als WM_KEYDOWN/WM_KEYUP ueber IsDialogMessage an das Element mit
   dem Fokus; Rueckgabe beider Aufrufe in der Folge */
static void key(UINT vk)
{
    MSG m;
    char t[24];
    int r1, r2;
    m.hwnd = GetFocus(); m.message = WM_KEYDOWN; m.wParam = vk; m.lParam = 1;
    m.time = 0; m.pt.x = m.pt.y = 0;
    r1 = IsDialogMessage(D, &m);
    pump();
    m.hwnd = GetFocus(); m.message = WM_KEYUP; m.lParam = 0xC0000001L;
    r2 = IsDialogMessage(D, &m);
    wsprintf(t, "IDM(%d%d)", r1, r2);
    add(t);
}

static void chr(UINT msg, UINT c)               /* WM_CHAR / WM_SYSCHAR */
{
    MSG m;
    char t[24];
    m.hwnd = GetFocus(); m.message = msg; m.wParam = c;
    m.lParam = msg == WM_SYSCHAR ? 0x20000001L : 1;
    m.time = 0; m.pt.x = m.pt.y = 0;
    wsprintf(t, "IDM(%d)", IsDialogMessage(D, &m));
    add(t);
}

static void defid(LPCSTR key0)
{
    DWORD r = SendMessage(D, DM_GETDEFID, 0, 0);
    char key[48];
    wsprintf(key, "%s.DefId", (LPSTR)key0);
    lg_hex(key, r);
    wsprintf(key, "%s.Stile", (LPSTR)key0);
    wsprintf(b, "%lX,%lX,%lX", GetWindowLong(GetDlgItem(D, IDOK), GWL_STYLE) & 0x0FL,
             GetWindowLong(GetDlgItem(D, IDCANCEL), GWL_STYLE) & 0x0FL,
             GetWindowLong(GetDlgItem(D, 111), GWL_STYLE) & 0x0FL);
    lg_raw(key, b);
}

static void focus(int id) { SetFocus(GetDlgItem(D, id)); }

static void t_create(void)
{
    static const int ids[] = { 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 1, 2, 111 };
    int i, n;
    HWND h;
    RECT r;

    t_main(WS_VISIBLE);
    start();
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    stop("Create");
    lg_yes("Create.ok", D != 0);
    if (!D)
        return;
    GetClassName(D, b, sizeof(b));
    lg_str("Klasse", b);
    lg_hex("Stil", GetWindowLong(D, GWL_STYLE));
    lg_yes("Sichtbar", IsWindowVisible(D));
    lg_yes("Aktiv", GetActiveWindow() == D);
    lg_yes("Besitzer", GetWindowWord(D, GWW_HWNDPARENT) == (WORD)P);
    lg_yes("DWL_DLGPROC", GetWindowLong(D, DWL_DLGPROC) != 0);
    SetWindowLong(D, DWL_USER, 0x12345678L);
    lg_hex("DWL_USER", GetWindowLong(D, DWL_USER));
    lg_hex("DWL_MSGRESULT", GetWindowLong(D, DWL_MSGRESULT));
    lg_hex("Edit.Stil", GetWindowLong(GetDlgItem(D, 102), GWL_STYLE));
    GetDlgItemText(D, 102, b, sizeof(b));
    lg_str("Edit.Text", b);
    {
        DWORD s = SendDlgItemMessage(D, 102, EM_GETSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(s), HIWORD(s));
        lg_raw("Edit.Sel", b);
    }
    lg_hex("Knopf.Stil", GetWindowLong(GetDlgItem(D, IDOK), GWL_STYLE));
    n = 0;
    for (h = GetWindow(D, GW_CHILD); h && n < 30; h = GetWindow(h, GW_HWNDNEXT))
        n++;
    lg_num("Kinder", n);
    /* Lage in Dialogeinheiten -> Bildpunkte haengt an der Schrift */
    GetWindowRect(GetDlgItem(D, 102), &r);
    ScreenToClient(D, (POINT FAR *)&r.left);
    ScreenToClient(D, (POINT FAR *)&r.right);
    lg_env("Edit.links", r.left);
    lg_env("Edit.oben", r.top);
    lg_env("Edit.breit", r.right - r.left);
    lg_env("Edit.hoch", r.bottom - r.top);
    SetRect(&r, 4, 8, 4, 8);
    MapDialogRect(D, &r);
    lg_env("MapDialogRect.x", r.left);
    lg_env("MapDialogRect.y", r.top);
    lg_env("BaseUnits", GetDialogBaseUnits());
    defid("Anfang");

    /* Tab- und Gruppenfolge */
    for (i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); i++) {
        h = GetDlgItem(D, ids[i]);
        wsprintf(b, "%d,%d,%d,%d", cid(GetNextDlgTabItem(D, h, FALSE)),
                 cid(GetNextDlgTabItem(D, h, TRUE)), cid(GetNextDlgGroupItem(D, h, FALSE)),
                 cid(GetNextDlgGroupItem(D, h, TRUE)));
        wsprintf(k, "Naechstes.%d", ids[i]);
        lg_raw(k, b);
    }
    /* GetNextDlgTabItem(D, NULL, ...) stuerzt unter Windows 3.1 ab: nicht pruefen */
}

static void t_keys(void)
{
    focus(102);
    start(); key(VK_TAB); stop("Tab.vonEdit");
    start(); key(VK_TAB); stop("Tab.2");
    start(); key(VK_TAB); stop("Tab.3");
    start(); key(VK_TAB); stop("Tab.4");
    start(); key(VK_TAB); stop("Tab.5");
    start(); key(VK_TAB); stop("Tab.6");
    defid("Tab6");
    start(); key(VK_TAB); stop("Tab.7");
    defid("Tab7");
    start(); key(VK_TAB); stop("Tab.8");
    defid("Tab8");
    start(); key(VK_TAB); stop("Tab.9");
    focus(102);
    {
        DWORD s = SendDlgItemMessage(D, 102, EM_GETSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(s), HIWORD(s));
        lg_raw("SetFocus.Edit.Sel", b);
    }
    SendDlgItemMessage(D, 102, EM_SETSEL, 0, MAKELONG(1, 1));
    focus(111);
    start(); key(VK_TAB); stop("Tab.zumEdit");
    {
        DWORD s = SendDlgItemMessage(D, 102, EM_GETSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(s), HIWORD(s));
        lg_raw("Tab.zumEdit.Sel", b);
    }
    /* Pfeile in der Optionsgruppe */
    CheckRadioButton(D, 103, 106, 103);
    focus(103);
    start(); key(VK_DOWN); stop("Pfeil.runter");
    wsprintf(b, "%d%d%d%d", IsDlgButtonChecked(D, 103), IsDlgButtonChecked(D, 104),
             IsDlgButtonChecked(D, 105), IsDlgButtonChecked(D, 106));
    lg_raw("Pfeil.runter.Wahl", b);
    start(); key(VK_DOWN); stop("Pfeil.runter2");
    wsprintf(b, "%d%d%d%d", IsDlgButtonChecked(D, 103), IsDlgButtonChecked(D, 104),
             IsDlgButtonChecked(D, 105), IsDlgButtonChecked(D, 106));
    lg_raw("Pfeil.runter2.Wahl", b);
    start(); key(VK_DOWN); stop("Pfeil.runter3");
    start(); key(VK_UP); stop("Pfeil.hoch");
    start(); key(VK_RIGHT); stop("Pfeil.rechts");
    /* Leertaste auf dem Kontrollkaestchen */
    focus(107);
    start(); key(VK_SPACE); stop("Leertaste.Kasten");
    lg_num("Leertaste.Kasten.Wahl", IsDlgButtonChecked(D, 107));
    /* Enter und Esc */
    focus(102);
    start(); key(VK_RETURN); stop("Enter.Edit");
    start(); chr(WM_CHAR, 13); stop("Enter.Edit.Char");
    focus(109);
    start(); key(VK_RETURN); stop("Enter.Mehrzeilig");
    start(); key(VK_ESCAPE); stop("Esc.Mehrzeilig");
    focus(111);
    start(); key(VK_RETURN); stop("Enter.Hilfe");
    defid("EnterHilfe");
    focus(108);
    start(); key(VK_ESCAPE); stop("Esc.Liste");
    start(); chr(WM_CHAR, 27); stop("Esc.Liste.Char");
    /* Kuerzel */
    focus(108);
    start(); chr(WM_SYSCHAR, 'k'); stop("Alt.k");
    lg_num("Alt.k.Wahl", IsDlgButtonChecked(D, 107));
    start(); chr(WM_SYSCHAR, 'n'); stop("Alt.n");
    start(); chr(WM_SYSCHAR, 'd'); stop("Alt.d.gesperrt");
    start(); chr(WM_SYSCHAR, 'q'); stop("Alt.q.fehlt");
    focus(1);
    start(); chr(WM_CHAR, 'h'); stop("Char.h.vonKnopf");
    focus(102);
    start(); chr(WM_CHAR, 'h'); stop("Char.h.vonEdit");
    GetDlgItemText(D, 102, b, sizeof(b));
    lg_str("Char.h.vonEdit.Text", b);
}

static void t_defid(void)
{
    focus(102);
    lg_num("SetDefId.rueck", SendMessage(D, DM_SETDEFID, IDCANCEL, 0));
    defid("SetDefId.2");
    start(); key(VK_RETURN); stop("Enter.nachSetDefId");
    focus(1);
    defid("FokusOK");
    focus(102);
    defid("FokusEdit");
    SendMessage(D, DM_SETDEFID, 999, 0);
    defid("SetDefId.999");
    start(); key(VK_RETURN); stop("Enter.Def999");
    SendMessage(D, DM_SETDEFID, IDOK, 0);
    EnableWindow(GetDlgItem(D, IDOK), FALSE);
    start(); key(VK_RETURN); stop("Enter.OKgesperrt");
    EnableWindow(GetDlgItem(D, IDOK), TRUE);
    /* WM_NEXTDLGCTL */
    focus(102);
    start(); SendMessage(D, WM_NEXTDLGCTL, 0, 0); stop("NextDlgCtl.vor");
    start(); SendMessage(D, WM_NEXTDLGCTL, 1, 0); stop("NextDlgCtl.zurueck");
    start(); SendMessage(D, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(D, 111), 1); stop("NextDlgCtl.Hilfe");
    defid("NextDlgCtl.Hilfe");
    start(); SendMessage(D, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(D, 102), 1); stop("NextDlgCtl.Edit");
    {
        DWORD s = SendDlgItemMessage(D, 102, EM_GETSEL, 0, 0);
        wsprintf(b, "%u,%u", LOWORD(s), HIWORD(s));
        lg_raw("NextDlgCtl.Edit.Sel", b);
    }
    /* WM_CLOSE, IDCANCEL gesperrt */
    start(); SendMessage(D, WM_CLOSE, 0, 0); stop("Close");
    EnableWindow(GetDlgItem(D, IDCANCEL), FALSE);
    start(); SendMessage(D, WM_CLOSE, 0, 0); stop("Close.gesperrt");
    EnableWindow(GetDlgItem(D, IDCANCEL), TRUE);
    EndDialog(D, 5);
    lg_yes("EndDialog.ohneModal.lebt", IsWindow(D));
    /* Zustand vor DestroyWindow und Fokusnachrichten am Eingabefeld */
    lg_yes("Destroy.vorher.sichtbar", IsWindowVisible(D));
    lg_yes("Destroy.vorher.aktiv", GetActiveWindow() == D);
    lg_num("Destroy.vorher.fokus", cid(GetFocus()));
    eold = (FARPROC)SetWindowLong(GetDlgItem(D, 102), GWL_WNDPROC, (LONG)eproc);
    start(); DestroyWindow(D); stop("Destroy");
    D = 0;
}

static void t_init(void)
{
    /* WM_INITDIALOG FALSE ohne SetFocus, mit SetFocus, Dialog unsichtbar */
    initret = FALSE;
    t_main(WS_VISIBLE);
    start();
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    stop("Init.FALSE");
    DestroyWindow(D);
    initret = TRUE;
    initfocus = 111;
    start();
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    stop("Init.SetFocus");
    defid("Init.SetFocus");
    DestroyWindow(D);
    initfocus = 0;
    t_main(0);
    start();
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    stop("Init.unsichtbar");
    lg_yes("Init.unsichtbar.Sichtbar", IsWindowVisible(D));
    DestroyWindow(D);
    /* unsichtbar ohne Fokus, dann von aussen: Dialog selbst, Kind, Zeigen */
    initret = FALSE;
    SetFocus(P);
    start();
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    stop("Verst.anlegen");
    lg_yes("Verst.anlegen.aktiv", GetActiveWindow() == D);
    start(); SetFocus(D); stop("Verst.Dialog");
    lg_yes("Verst.Dialog.aktiv", GetActiveWindow() == D);
    lg_yes("Verst.Dialog.Fokus", GetFocus() == D);
    DestroyWindow(D);
    SetFocus(P);
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    start(); SetFocus(GetDlgItem(D, 111)); stop("Verst.Kind");
    lg_yes("Verst.Kind.aktiv", GetActiveWindow() == D);
    start(); ShowWindow(D, SW_SHOW); stop("Verst.zeigen");
    DestroyWindow(D);
    SetFocus(P);
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    start(); SetFocus(GetDlgItem(D, 109)); stop("Verst.Edit");
    DestroyWindow(D);
    initret = TRUE;
    D = 0;
}

static void t_modal(void)
{
    HGLOBAL g;
    LPSTR p;
    int r;
    t_main(0);
    g = GlobalAlloc(GMEM_MOVEABLE, tn);
    p = GlobalLock(g);
    hmemcpy(p, tb, tn);
    GlobalUnlock(g);
    /* EndDialog aus WM_USER+100, angestossen ueber P per Post */
    user1 = 1;
    initret = TRUE;
    start();
    PostMessage(P, WM_USER + 7, 0, 0);      /* geht an PProc -> Post an den Dialog */
    r = DialogBoxIndirect(inst, g, P, (DLGPROC)dproc);
    stop("Modal.EndDialog");
    lg_num("Modal.EndDialog.rueck", r);
    lg_yes("Modal.EndDialog.P.frei", IsWindowEnabled(P));
    lg_yes("Modal.EndDialog.P.aktiv", GetActiveWindow() == P);
    /* IDOK per Post -> EndDialog in WM_COMMAND */
    user1 = 2;
    start();
    PostMessage(P, WM_USER + 7, 0, 0);
    r = DialogBoxIndirect(inst, g, P, (DLGPROC)dproc);
    stop("Modal.IDOK");
    lg_num("Modal.IDOK.rueck", r);
    user1 = 0;
    GlobalFree(g);
    lg_num("Modal.ohneVorlage", DialogBoxIndirect(inst, 0, P, (DLGPROC)dproc));
}

/* Lage auf dem Schirm: Vorlage x/y = Arbeitsbereich relativ zum
   Arbeitsbereich des Besitzers (ohne Besitzer: Schirm), Fenster links auf
   8 Punkte ausgerichtet, am Rand begrenzt (SDK-Beispiel LOWPASS, Besitzer
   0). Rahmenbreiten sind in AT-DOS eigene, daher abgeleitete Werte:
   dy = Abstand oben in Punkten minus Vorlage, dx innerhalb der Ausrichtung,
   links durch 8 teilbar, Abstand unten und rechts zum Schirmrand */
static void lage(LPCSTR fall, DWORD st, int x, int y, HWND own)
{
    RECT r, ro;
    POINT pt, po;
    int dx, dy;
    t_begin(st, x, y, 100, 50, "Lage");
    t_item(5, 5, 50, 14, IDOK, WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0x80, "OK");
    D = CreateDialogIndirect(inst, (LPCSTR)tb, own, (DLGPROC)dproc);
    if (!D) {
        lg_raw(fall, "-");
        return;
    }
    GetWindowRect(D, &r);
    pt.x = pt.y = 0;
    ClientToScreen(D, &pt);
    po.x = po.y = 0;
    if (own)
        ClientToScreen(own, &po);
    SetRect(&ro, x, y, 0, 0);
    MapDialogRect(D, &ro);
    dx = pt.x - po.x - ro.left;
    dy = pt.y - po.y - ro.top;
    if (r.top == 0 || 480 - r.bottom <= 4)
        dy = 999;                       /* am Rand begrenzt: Rahmenhoehe */
    wsprintf(b, "dy=%d dx%s links8=%s oben=%d rechts=%s unten=%d", dy,
             (LPSTR)(dx >= -4 && dx <= 4 ? "ok" : "falsch"),
             (LPSTR)(r.left % 8 ? "nein" : "ja"), r.top < 0 ? -1 : r.top == 0 ? 0 : 1,
             (LPSTR)(r.right > 640 ? "drueber" : 640 - r.right <= 11 ? "Rand" : "frei"),
             480 - r.bottom > 20 ? 99 : 480 - r.bottom);
    wsprintf(k, "Lage.%s", fall);
    lg_raw(k, b);
    DestroyWindow(D);
    D = 0;
}

static void t_lage(void)
{
    DWORD cap = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    lage("Besitzer", cap, 10, 10, P);
    lage("ohne", cap, 10, 10, 0);
    lage("ohne.60", cap, 60, 60, 0);
    lage("Rahmen", WS_POPUP | WS_BORDER, 10, 10, P);
    lage("Modal", WS_POPUP | DS_MODALFRAME, 10, 10, P);
    lage("Kind0", WS_POPUP | WS_DLGFRAME, 0, 0, P);
    lage("Rand", cap, 500, 400, 0);
    lage("Rand.Besitzer", cap, 400, 300, P);
    lage("negativ", cap, -20, -30, P);
    lage("Overlapped", WS_CAPTION | WS_SYSMENU, 10, 10, P);
}

static int syslog;                      /* WM_SYSCOMMAND von P mitschreiben */

LRESULT CALLBACK __export PProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (syslog && m == WM_INITMENU)
        add("P.INITMENU");
    if (syslog && m == WM_COMMAND) {
        char t[32];
        wsprintf(t, "P.CMD(%u)", w);
        add(t);
    }
    if (m == WM_SYSCOMMAND && syslog) { /* nicht weiter (kein Menue)  */
        char t[32];
        wsprintf(t, "P.SYSCMD(%X/%lX)", w, l);
        add(t);
        return 0;
    }
    if (m == WM_USER + 7) {             /* Dialog laeuft modal: anstossen */
        HWND d = GetLastActivePopup(h);
        if (d && d != h)
            PostMessage(d, WM_USER + 100, 0, 0);
        else
            PostMessage(h, WM_USER + 7, 0, 0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

/* Dialog als Kindfenster (PRNTTEST aus dem DDK: Hauptfenster mit Menue,
   darin ein nichtmodaler Kind-Dialog): Alt+Buchstabe ohne Kuerzel im
   Dialog oeffnet das Menue des Hauptfensters - Windows 3.1 ruft dabei
   die Fensterprozedur des Hauptfensters nicht mit WM_SYSCOMMAND */
#pragma aux regcall "^" __parm [__ax] [__bx] [__cx] [__dx] __value [__ax] __modify []
void __far keybd_event(UINT ax, UINT bx);
#pragma aux (regcall) keybd_event
static void kalt(UINT vk)               /* Alt+Taste als echte Eingabe   */
{
    UINT sa = MapVirtualKey(VK_MENU, 0), sc = MapVirtualKey(vk, 0);
    keybd_event(VK_MENU, sa);
    keybd_event(vk, sc);
    keybd_event(0x8000 | vk, sc);
    keybd_event(0x8000 | VK_MENU, sa);
}
static void t_kind(void)
{
    HMENU hm = CreateMenu();
    AppendMenu(hm, MF_STRING, 900, "&Ende");
    SetMenu(P, hm);
    t_begin(WS_CHILD | WS_VISIBLE, 0, 0, 200, 60, "");
    t_item(50, 5, 80, 12, 102, WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 0x81, "Text");
    t_item(5, 22, 60, 10, 107, WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0x80, "&Kasten");
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    lg_yes("Kind.ok", D != 0);
    if (!D)
        return;
    focus(102);
    syslog = 1;
    start(); chr(WM_SYSCHAR, 'e'); stop("Kind.Alt.e");
    start(); chr(WM_SYSCHAR, 'k'); stop("Kind.Alt.k");
    focus(102);
    start(); kalt('E'); stop("Kind.echt.Alt.e");
    focus(102);
    start(); kalt('Q'); stop("Kind.echt.Alt.q");
    syslog = 0;
    SetMenu(P, 0);
    DestroyWindow(D);
    D = 0;
    DestroyMenu(hm);
}

/* Was ein Haken (WH_CBT) beim Anlegen sieht: CTL3D erkennt Dialoge an der
   Klasse als Atom 8002h und faerbt sie grau. Die Elemente danach kommen
   unter Windows mit einem Atom und USER als hInstance, hier mit Namen und
   dem Programm (nicht verglichen: die Atome wechseln je Lauf) */
static HHOOK hk;
static int hk_n;
LRESULT CALLBACK __export CbtHook(int c, WPARAM w, LPARAM l)
{
    if (c == HCBT_CREATEWND && hk_n < 1) {
        CREATESTRUCT FAR *cs = ((CBT_CREATEWND FAR *)l)->lpcs;
        char k[24];
        wsprintf(k, "Haken.%d.Klasse", hk_n);
        if (SELECTOROF(cs->lpszClass))
            lg_str(k, cs->lpszClass);
        else
            lg_hex(k, OFFSETOF(cs->lpszClass));
        wsprintf(k, "Haken.%d.Daten", hk_n);
        lg_yes(k, cs->hInstance == inst && cs->lpCreateParams == 0);
        hk_n++;
    }
    return CallNextHookEx(hk, c, w, l);
}
static void t_haken(void)
{
    FARPROC f = MakeProcInstance((FARPROC)CbtHook, inst);
    t_begin(WS_POPUP | WS_CAPTION, 0, 0, 200, 60, "Haken");
    t_item(50, 5, 80, 12, 102, WS_VISIBLE | WS_BORDER | WS_TABSTOP, 0x81, "Text");
    t_item(5, 22, 60, 10, 107, WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0x80, "&Kasten");
    t_item(5, 34, 60, 10, 108, WS_VISIBLE, 0x82, "Schrift");
    hk = SetWindowsHookEx(WH_CBT, (HOOKPROC)f, inst, GetCurrentTask());
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    UnhookWindowsHookEx(hk);
    if (D)
        DestroyWindow(D);
    D = 0;
    FreeProcInstance(f);
}

/* Text eines Elements als Nummer (FFh, Wort) in der Vorlage: was eine
   fremde Klasse in WM_CREATE sieht (Bildfeld im Setup von Delphi 1.0) */
LRESULT CALLBACK __export NrProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCCREATE || m == WM_CREATE) {
        const BYTE FAR *n = (const BYTE FAR *)((CREATESTRUCT FAR *)l)->lpszName;
        char k[16], t[24];
        wsprintf(k, "Nummer.%s", (LPSTR)(m == WM_CREATE ? "Create" : "NC"));
        if (!SELECTOROF(n))
            wsprintf(t, "0:%u", OFFSETOF(n));
        else
            wsprintf(t, "%02X %02X %02X", n[0], n[0] ? n[1] : 0, n[0] ? n[2] : 0);
        lg_str(k, t);
        n = (const BYTE FAR *)((CREATESTRUCT FAR *)l)->lpCreateParams;
        wsprintf(k, "Daten.%s", (LPSTR)(m == WM_CREATE ? "Create" : "NC"));
        if (!SELECTOROF(n))
            wsprintf(t, "0:%u", OFFSETOF(n));
        else
            wsprintf(t, "%02X %02X %02X", n[0], n[1], n[2]);
        lg_str(k, t);
    }
    return DefWindowProc(h, m, w, l);
}
static void t_nummer(void)
{
    WNDCLASS wc;
    HWND h;
    int i, n;
    wc.style = 0; wc.cbClsExtra = wc.cbWndExtra = 0; wc.hIcon = 0; wc.hCursor = 0;
    wc.hbrBackground = 0; wc.lpszMenuName = 0;
    wc.lpfnWndProc = NrProc;
    wc.hInstance = inst;
    wc.lpszClassName = "R_Nr";
    RegisterClass(&wc);
    t_begin(WS_POPUP | WS_CAPTION, 0, 0, 200, 60, "Nummer");
    tw(5); tw(5); tw(20); tw(20); tw(101);
    tdw(WS_CHILD | WS_VISIBLE);
    ts("R_Nr");
    tb[tn++] = 0xFF; tw(0x1234);
    tb[tn++] = 0;
    tb[tcnt]++;
    tw(30); tw(5); tw(20); tw(20); tw(102);     /* dasselbe mit Zusatzdaten */
    tdw(WS_CHILD | WS_VISIBLE);
    ts("R_Nr"); ts("T");
    tb[tn++] = 5; tb[tn++] = 0xA1; tb[tn++] = 0xB2; tb[tn++] = 0xC3; tb[tn++] = 0xD4; tb[tn++] = 0xE5;
    tb[tcnt]++;
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    h = GetDlgItem(D, 101);
    lg_num("Nummer.Laenge", GetWindowTextLength(h));
    n = GetWindowText(h, b, 20);
    lg_num("Nummer.Text", n);
    for (i = 0; i < 3; i++) {
        char k[16];
        wsprintf(k, "Nummer.Text.%d", i);
        lg_hex(k, i < n ? (BYTE)b[i] : 0);
    }
    if (D)
        DestroyWindow(D);
    D = 0;
    UnregisterClass("R_Nr", inst);
}

/* Symbol-Feld (SS_ICON): Meldungsfenster von Excel 5 nennen in der Vorlage
   nur die Nummer eines Systemsymbols und als Groesse 0 x 0 */
static void sym(LPCSTR k, HINSTANCE hi, LPCSTR t, int cx, int cy, DWORD st)
{
    char b[60];
    RECT r;
    HWND h = CreateWindow("STATIC", t, WS_CHILD | WS_VISIBLE | SS_ICON | st, 10, 8, cx, cy, P, (HMENU)5, hi, NULL);
    HICON ic = (HICON)SendMessage(h, STM_GETICON, 0, 0L);
    GetWindowRect(h, &r);
    wsprintf(b, "%s,%d,%d", ic == 0 ? (LPSTR)"0" : ic == LoadIcon(0, IDI_QUESTION) ? (LPSTR)"Frage" :
             ic == LoadIcon(0, IDI_APPLICATION) ? (LPSTR)"Programm" : (LPSTR)"anderes",
             r.right - r.left, r.bottom - r.top);
    lg_raw(k, b);
    SetWindowPos(h, 0, 0, 0, 50, 40, SWP_NOMOVE | SWP_NOZORDER);
    SendMessage(h, STM_SETICON, (WPARAM)LoadIcon(0, IDI_HAND), 0L);
    GetWindowRect(h, &r);
    wsprintf(b, "%d,%d", r.right - r.left, r.bottom - r.top);
    { char n[40]; wsprintf(n, "%s.Set", k); lg_raw(n, b); }
    DestroyWindow(h);
}
static void t_symbol(void)
{
    static char num[4] = { (char)0xFF, 0x02, 0x7F, 0 }, eig[4] = { (char)0xFF, 0x34, 0x12, 0 };
    HWND h;
    RECT r;
    HICON ic;
    char b[60];
    sym("Symbol.0x0", inst, num, 0, 0, 0);
    sym("Symbol.20x20", inst, num, 20, 20, 0);
    sym("Symbol.60x50", inst, num, 60, 50, 0);
    sym("Symbol.Rahmen", inst, num, 0, 0, WS_BORDER);
    sym("Symbol.ohneInst", 0, num, 0, 0, 0);
    sym("Symbol.fehlt", inst, eig, 0, 0, 0);
    sym("Symbol.fehlt.gross", inst, eig, 60, 50, 0);
    sym("Symbol.Name.fehlt", inst, "NIXDA", 60, 50, 0);
    sym("Symbol.leer", inst, "", 60, 50, 0);
    lg_yes("Symbol.LoadIcon.fehlt", LoadIcon(inst, IDI_QUESTION) == 0);
    lg_yes("Symbol.LoadIcon.Sys.fehlt", LoadIcon(0, MAKEINTRESOURCE(0x1234)) == 0);
    t_begin(WS_POPUP | WS_CAPTION, 0, 0, 200, 60, "Symbol");
    tw(10); tw(8); tw(0); tw(0); tw(-1);
    tdw(WS_CHILD | WS_VISIBLE | WS_GROUP | SS_ICON);
    tb[tn++] = 0x82;
    tb[tn++] = 0xFF; tw(0x7F02);
    tb[tn++] = 0;
    tb[tcnt]++;
    D = CreateDialogIndirect(inst, (LPCSTR)tb, P, (DLGPROC)dproc);
    h = GetWindow(D, GW_CHILD);
    ic = (HICON)SendMessage(h, STM_GETICON, 0, 0L);
    GetWindowRect(h, &r);
    wsprintf(b, "%s,%d,%d", ic == LoadIcon(0, IDI_QUESTION) ? (LPSTR)"Frage" : ic ? (LPSTR)"anderes" : (LPSTR)"0",
             r.right - r.left, r.bottom - r.top);
    lg_raw("Symbol.Vorlage", b);
    if (D)
        DestroyWindow(D);
    D = 0;
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    (void)hp; (void)cmd; (void)show;
    inst = hi;
    lg_open(hi, "R_DLG");
    lg_group("USER.Dlg");
    wc.style = 0; wc.lpfnWndProc = PProc; wc.cbClsExtra = 0;
    wc.cbWndExtra = 0; wc.hInstance = hi; wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_Dlg";
    RegisterClass(&wc);
    P = CreateWindow("R_Dlg", "Dialoge", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                     20, 20, 500, 380, 0, 0, hi, NULL);
    dproc = MakeProcInstance((FARPROC)DProc, hi);
    eproc = MakeProcInstance((FARPROC)EProc, hi);
    t_create();
    t_keys();
    t_defid();
    t_init();
    t_modal();
    t_lage();
    t_kind();
    t_haken();
    t_nummer();
    t_symbol();
    FreeProcInstance(dproc);
    FreeProcInstance(eproc);
    DestroyWindow(P);
    lg_close();
    return 0;
}
