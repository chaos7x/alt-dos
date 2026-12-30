/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_MSG.EXE (docs/WIN16-TEST.md, Stufe 3):
 * Nachrichtenfolgen. Eine Fensterprozedur und Unterklassen der Felder
 * schreiben jede Nachricht in eine Folge ("Fenster:Nachricht(Kurzform)"),
 * je Fall wird die Folge protokolliert. Faelle: Fokus zwischen Feldern
 * und Kombinationsfeld, SetCapture/ReleaseCapture, Klick (WM_LBUTTONDOWN/
 * UP an ein Feld), Sperren, Aktivieren, Zerstoeren. Idee nach den
 * msg-Tests von Wine (dlls/user32/tests/msg.c, LGPL), Code eigen.
 * Zeichnen (WM_PAINT, WM_NCPAINT, WM_ERASEBKGND, WM_CTLCOLOR) und
 * Zeitgeber bleiben aus der Folge: ihr Zeitpunkt haengt am Bildschirm.
 */
#include "w16log.h"

static HINSTANCE inst;
static HWND hw[8];                      /* P A B C CE D Q (Namen unten) */
static const char nm[] = "PABCEDQ";
static WNDPROC old_a, old_b, old_c, old_ce;
static char seq[1600];
static int nseq, rec;

static char wname(HWND h)
{
    int i;
    if (!h) return '0';
    for (i = 0; i < 7; i++)
        if (hw[i] == h) return nm[i];
    return '?';
}

static const struct { WORD m; const char *n; } mn[] = {
    { 0x0001, "CREATE" }, { 0x0002, "DESTROY" }, { 0x0003, "MOVE" },
    { 0x0005, "SIZE" }, { 0x0006, "ACTIVATE" }, { 0x0007, "SETFOCUS" },
    { 0x0008, "KILLFOCUS" }, { 0x000A, "ENABLE" }, { 0x000B, "SETREDRAW" },
    { 0x000C, "SETTEXT" }, { 0x000D, "GETTEXT" }, { 0x000E, "GETTEXTLEN" },
    { 0x0010, "CLOSE" }, { 0x0018, "SHOWWINDOW" }, { 0x001C, "ACTIVATEAPP" },
    { 0x001F, "CANCELMODE" }, { 0x0020, "SETCURSOR" },
    { 0x0021, "MOUSEACTIVATE" }, { 0x0024, "GETMINMAXINFO" },
    { 0x0030, "SETFONT" }, { 0x0031, "GETFONT" }, { 0x0046, "WPCHANGING" },
    { 0x0047, "WPCHANGED" }, { 0x0081, "NCCREATE" }, { 0x0082, "NCDESTROY" },
    { 0x0083, "NCCALCSIZE" }, { 0x0084, "NCHITTEST" },
    { 0x0086, "NCACTIVATE" }, { 0x0087, "GETDLGCODE" }, { 0x0100, "KEYDOWN" },
    { 0x0101, "KEYUP" }, { 0x0102, "CHAR" }, { 0x0111, "COMMAND" },
    { 0x0200, "MOUSEMOVE" }, { 0x0201, "LBDOWN" }, { 0x0202, "LBUP" },
    { 0x0210, "PARENTNOTIFY" }, { 0x0215, "CAPTURECHANGED" },
    { 0x0112, "SYSCOMMAND" }, { 0x0013, "QUERYOPEN" }, { 0x0026, "PAINTICON" },
    { 0x0027, "ICONERASEBKGND" }, { 0x0022, "CHILDACTIVATE" }, { 0, 0 }
};

static void add(LPCSTR s)
{
    while (*s && nseq < (int)sizeof(seq) - 1)
        seq[nseq++] = *s++;
    seq[nseq] = 0;
}

static int kw_t;                        /* t_kweg laeuft                  */
static HWND ob_t;                       /* t_oben, t_verst: ohne Maus und Titel */
static void note(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[40];
    int i;
    if (!rec || m == 0x000F || m == 0x0085 || m == 0x0014 || m == 0x0019 ||
        m == 0x0113 || m == 0x0118 || m == 0x0121)
        return;
    if (ob_t && (m == 0x0084 || m == 0x0020 || m == 0x000D || m == 0x0200))
        return;                         /* t_oben: ohne Zeiger und Titel */
    if (kw_t && (m == 0x0009 || m == 0x0087 || m == 0x0404))
        return;                         /* t_kweg: nur der Weg des Fokus */
    for (i = 0; mn[i].n && mn[i].m != m; i++)
        ;
    if (mn[i].n)
        wsprintf(b, " %c:%s", wname(h), (LPSTR)mn[i].n);
    else
        wsprintf(b, " %c:%04X", wname(h), m);
    add(b);
    switch (m) {                        /* Kurzform der Argumente   */
    case 0x0007: case 0x0008:
        wsprintf(b, "(%c)", wname((HWND)w)); add(b); break;
    case 0x0006: case 0x0086: case 0x000A: case 0x0018: case 0x001C:
        wsprintf(b, "(%u)", LOWORD(w) ? 1 : 0); add(b); break;
    case 0x0111:
        wsprintf(b, "(%u/%u)", w, HIWORD(l)); add(b); break;
    case 0x0210:
        wsprintf(b, "(%u)", w); add(b); break;
    case 0x0020:
        wsprintf(b, "(%c,%d,%X)", wname((HWND)w), (int)LOWORD(l), HIWORD(l)); add(b); break;
    case 0x0005: case 0x0112:           /* Art bzw. SC_*            */
        if (w) { wsprintf(b, "(%X)", w); add(b); }
        break;
    case 0x0046: case 0x0047:
        wsprintf(b, "(%X)", ((WINDOWPOS FAR *)l)->flags); add(b); break;
    case 0x0021:
        wsprintf(b, "(%d,%X)", (int)LOWORD(l), HIWORD(l)); add(b); break;
    case 0x0201: case 0x0202:
        wsprintf(b, "(%X,%d,%d)", w, (int)LOWORD(l), (int)HIWORD(l)); add(b); break;
    default:
        if (m >= 0x0400 && m < 0x0500) {    /* EM_/CB_ und interne     */
            wsprintf(b, "(%X,%lX)", w, l); add(b);
        }
    }
}

LRESULT CALLBACK __export LogProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    note(h, m, w, l);
    return DefWindowProc(h, m, w, l);
}
/* Fokus waehrend WM_KILLFOCUS von A (WinVN): 1 = GetFocus notieren,
   2 = dazu noch einmal SetFocus auf das neue Fenster (hoechstens 3 mal),
   3 = SetFocus auf P */
static int kf_mode, kf_n;
LRESULT CALLBACK __export SubA(HWND h, UINT m, WPARAM w, LPARAM l)
{
    note(h, m, w, l);
    if (m == WM_KILLFOCUS && kf_mode) {
        char b[16];
        wsprintf(b, " A:GF=%c", wname(GetFocus()));
        add(b);
        if (kf_mode == 2 && kf_n++ < 3)
            SetFocus((HWND)w);
        else if (kf_mode == 3 && kf_n++ < 1)
            SetFocus(hw[0]);
    }
    return CallWindowProc((FARPROC)old_a, h, m, w, l);
}
LRESULT CALLBACK __export SubB(HWND h, UINT m, WPARAM w, LPARAM l)
{ note(h, m, w, l); return CallWindowProc((FARPROC)old_b, h, m, w, l); }
LRESULT CALLBACK __export SubC(HWND h, UINT m, WPARAM w, LPARAM l)
{ note(h, m, w, l); return CallWindowProc((FARPROC)old_c, h, m, w, l); }
LRESULT CALLBACK __export SubCE(HWND h, UINT m, WPARAM w, LPARAM l)
{ note(h, m, w, l); return CallWindowProc((FARPROC)old_ce, h, m, w, l); }

static void pump(void)
{
    MSG m;
    int n;
    for (n = 0; n < 100 && PeekMessage(&m, 0, 0, 0, PM_REMOVE); n++) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}

static void start(void) { pump(); nseq = 0; seq[0] = 0; rec = 1; }

/* Folge in Stuecken zu 8 Eintraegen, dazu Fokus und Capture danach */
static void stop(LPCSTR k)
{
    char key[40], b[40];
    int i = 0, n = 0, part = 0, s0;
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
            wsprintf(key, "%s.%d", (LPSTR)k, ++part);
            lg_raw(key, seq + s0 + 1);
            seq[i] = c;
        }
    }
    if (!part) {
        wsprintf(key, "%s.1", (LPSTR)k);
        lg_raw(key, "-");
    }
    wsprintf(key, "%s.danach", (LPSTR)k);
    wsprintf(b, "Fokus=%c Capture=%c Aktiv=%c", wname(GetFocus()),
             wname(GetCapture()), wname(GetActiveWindow()));
    lg_raw(key, b);
}

static WNDPROC sub(HWND h, FARPROC p)
{
    return (WNDPROC)SetWindowLong(h, GWL_WNDPROC, (LONG)p);
}

/* Klick in ein inaktives MDI-Kind, wenn das Programm den MDI-Client
   unterklasst hat (PowerPoint 4.0: dessen Prozedur lief bei uns in der
   Hauptschleife der Oberflaeche, Ausnahme 13). Die Unterklasse merkt sich
   WM_MDIACTIVATE und ob sie in der eigenen Task laeuft. */
#pragma aux regcall "^" __parm [__ax] [__bx] [__cx] [__dx] __value [__ax] __modify []
void __far mouse_event(UINT ax, UINT bx, UINT cx, UINT dx);
#pragma aux (regcall) mouse_event
void __far keybd_event(UINT ax, UINT bx);
#pragma aux (regcall) keybd_event
static HWND mdi_cl, mdi_k[2];
static WNDPROC old_m;
static int mdi_n, mdi_kid, mdi_task;
static HTASK my_task;
static int mdi_log;                     /* t_mdidbl: Befehle notieren    */
static void mdi_note(char c, UINT m, WPARAM w)
{
    char b[24];
    if (mdi_log == 2) {                 /* t_eigdbl                      */
        if (m == 0x00A3 && w == HTMENU)
            add(" NC");                 /* WM_NCLBUTTONDBLCLK            */
        return;
    }
    if (!mdi_log || (m != WM_COMMAND && m != WM_SYSCOMMAND && m != WM_CLOSE))
        return;
    if (m == WM_SYSCOMMAND && (w & 0xFFF0) == 0xF090)   /* SC_MOUSEMENU  */
        return;
    wsprintf(b, " %c:%s(%X)", c, m == WM_COMMAND ? (LPSTR)"COMMAND" :
             m == WM_CLOSE ? (LPSTR)"CLOSE" : (LPSTR)"SYSCOMMAND", w);
    add(b);
}
LRESULT CALLBACK __export FrameProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    mdi_note('F', m, w);
    return DefFrameProc(h, mdi_cl, m, w, l);
}
LRESULT CALLBACK __export KidProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    mdi_note('K', m, w);
    return DefMDIChildProc(h, m, w, l);
}
LRESULT CALLBACK __export SubM(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_MDIACTIVATE) {
        char b[8];                      /* lokal: Stapel = eigenes DS? */
        mdi_n++;
        wsprintf(b, "%d", (int)w);
        if ((HWND)w == mdi_k[0])
            mdi_kid = 1;
        if (GetCurrentTask() == my_task && b[0])
            mdi_task++;
    }
    return CallWindowProc((FARPROC)old_m, h, m, w, l);
}
static void click_at(HWND h, int x, int y)
{
    POINT p;
    p.x = x; p.y = y;
    ClientToScreen(h, &p);
    SetCursorPos(p.x, p.y);
    mouse_event(0x0002, 0, 0, 0);
    mouse_event(0x0004, 0, 0, 0);
}
static void t_mdi(HINSTANCE hi)
{
    static WNDCLASS wc;
    CLIENTCREATESTRUCT cc;
    MDICREATESTRUCT mc;
    HWND f;
    MSG m;
    DWORD t0;
    int i;
    my_task = GetCurrentTask();
    wc.lpfnWndProc = FrameProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_APPWORKSPACE + 1);
    wc.lpszClassName = "R_MdiF";
    RegisterClass(&wc);
    wc.lpfnWndProc = KidProc;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_MdiK";
    RegisterClass(&wc);
    f = CreateWindow("R_MdiF", "MDI", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                     20, 20, 420, 300, 0, 0, hi, NULL);
    cc.hWindowMenu = 0;
    cc.idFirstChild = 500;
    mdi_cl = CreateWindow("MDICLIENT", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
                          0, 0, 400, 250, f, (HMENU)1, hi, (LPSTR)&cc);
    old_m = (WNDPROC)SetWindowLong(mdi_cl, GWL_WNDPROC,
                                   (LONG)MakeProcInstance((FARPROC)SubM, hi));
    for (i = 0; i < 2; i++) {
        mc.szClass = "R_MdiK";
        mc.szTitle = i ? "K2" : "K1";
        mc.hOwner = hi;
        mc.x = i ? 180 : 0; mc.y = 0; mc.cx = 170; mc.cy = 120;
        mc.style = 0; mc.lParam = 0;
        mdi_k[i] = (HWND)SendMessage(mdi_cl, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
    }
    SetActiveWindow(f);
    pump();
    lg_yes("MDI.vorher.K2aktiv",
           (HWND)LOWORD(SendMessage(mdi_cl, WM_MDIGETACTIVE, 0, 0)) == mdi_k[1]);
    mdi_n = 0; mdi_kid = 0; mdi_task = 0;
    click_at(mdi_k[0], 60, 50);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1500UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
    lg_yes("MDI.Klick.K1aktiv",
           (HWND)LOWORD(SendMessage(mdi_cl, WM_MDIGETACTIVE, 0, 0)) == mdi_k[0]);
    lg_yes("MDI.Klick.Client.MDIACTIVATE", mdi_n > 0);
    lg_yes("MDI.Klick.Client.eigeneTask", mdi_n == 0 || mdi_task == mdi_n);
    /* Bildlaufleisten des Clients: ein Kind ragt hinaus, dann ein
       maximiertes Kind (1-2-3 R5 legt sein Tabellenfenster mit
       WS_MAXIMIZE an - die Leisten des Clients verdeckten sonst seine);
       Leisten nur mit WS_HSCROLL/WS_VSCROLL beim Anlegen */
    MoveWindow(mdi_k[1], 300, 0, 170, 120, TRUE);
    pump();
    lg_hex("MDI.raus.Leisten", GetWindowLong(mdi_cl, GWL_STYLE) & 0x00300000L);
    {
        RECT r;
        HWND c2, k;
        char tb[40];
        c2 = CreateWindow("MDICLIENT", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE |
                          WS_HSCROLL | WS_VSCROLL, 0, 0, 400, 250, f, (HMENU)2, hi, (LPSTR)&cc);
        lg_hex("MDI2.neu.Leisten", GetWindowLong(c2, GWL_STYLE) & 0x00300000L);
        mc.szClass = "R_MdiK";
        mc.szTitle = "K4";
        mc.hOwner = hi;
        mc.x = 300; mc.y = 0; mc.cx = 170; mc.cy = 120;
        mc.style = 0; mc.lParam = 0;
        k = (HWND)SendMessage(c2, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
        pump();
        lg_hex("MDI2.raus.Leisten", GetWindowLong(c2, GWL_STYLE) & 0x00300000L);
        mc.szTitle = "K5";
        mc.x = 10; mc.y = 10; mc.cx = 100; mc.cy = 80;
        mc.style = WS_MAXIMIZE;
        k = (HWND)SendMessage(c2, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
        pump();
        /* MULTIPAD (SDK): Kind mit WS_MAXIMIZE erscheint maximiert */
        lg_yes("MDI2.max.gezoomt", IsZoomed(k));
        GetWindowText(f, tb, sizeof(tb));
        lg_str("MDI2.max.Rahmentitel", tb);
        lg_hex("MDI2.max.Leisten", GetWindowLong(c2, GWL_STYLE) & 0x00300000L);
        GetClientRect(c2, &r);
        lg_rect("MDI2.max.Client", &r);
        lg_hex("MDI2.max.aktiv", HIWORD(SendMessage(c2, WM_MDIGETACTIVE, 0, 0)));
        (void)k;
        DestroyWindow(c2);
    }
    SetWindowLong(mdi_cl, GWL_WNDPROC, (LONG)old_m);
    DestroyWindow(f);
    pump();
}

/* Maximiertes MDI-Kind im Rahmen mit Menue (MULTIPAD, Word, Excel):
   Windows 3.1 schiebt Titel und Rahmen des Kindes aus dem Bild und haengt
   Systemfeld (vorn) und Wiederherstellen (hinten) an die Menueleiste */
static void mmenu(LPCSTR key, HMENU mb)
{
    char nm[40];
    int n = GetMenuItemCount(mb);
    wsprintf(nm, "MDI3.%s.Anzahl", key);
    lg_num(nm, n);
    wsprintf(nm, "MDI3.%s.erster", key);
    lg_hex(nm, GetMenuState(mb, 0, MF_BYPOSITION));
    wsprintf(nm, "MDI3.%s.erster.Popup", key);
    lg_yes(nm, GetSubMenu(mb, 0) != 0);
    wsprintf(nm, "MDI3.%s.letzter.ID", key);
    lg_hex(nm, GetMenuItemID(mb, n - 1));
    wsprintf(nm, "MDI3.%s.letzter", key);
    lg_hex(nm, GetMenuState(mb, n - 1, MF_BYPOSITION));
}

/* Doppelklick auf das Systemfeld eines MDI-Kindes schliesst das Kind,
   auch wenn es maximiert ist und das Feld in der Menueleiste des Rahmens
   sitzt (Word 6). ms = Pause zwischen den Klicks: 0 = der zweite liegt
   schon in der Schlange, bevor das Menue offen ist */
static UINT dbl_n;
void CALLBACK __export DblTimer(HWND h, UINT m, UINT id, DWORD t)
{
    static const UINT ev[4] = { 0x0004, 0x0002, 0x0004, 0 };
    if (dbl_n < 3)
        mouse_event(ev[dbl_n], 0, 0, 0);
    else if (dbl_n == 14 || dbl_n == 16) {   /* noch offen: Esc    */
        keybd_event(0x1B, 0x01);
        keybd_event(0x801B, 0x01);
    }
    dbl_n++;
}
static void t_mdidbl(HINSTANCE hi, LPCSTR key, HWND f, HWND c, int max, UINT ms)
{
    MDICREATESTRUCT mc;
    HWND k;
    RECT r;
    DWORD t0;
    UINT id;
    char nm[40];
    mc.szClass = "R_MdiK";
    mc.szTitle = "KD";
    mc.hOwner = hi;
    mc.x = 10; mc.y = 10; mc.cx = 150; mc.cy = 100;
    mc.style = max ? WS_MAXIMIZE : 0; mc.lParam = 0;
    k = (HWND)SendMessage(c, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
    SetActiveWindow(f);
    pump();
    GetWindowRect(max ? f : k, &r);
    r.left += GetSystemMetrics(SM_CXFRAME) + 8;
    r.top += GetSystemMetrics(SM_CYFRAME) + 8;
    if (max)
        r.top += GetSystemMetrics(SM_CYCAPTION);
    nseq = 0; seq[0] = 0; mdi_log = 1;
    SetCursorPos(r.left, r.top);
    mouse_event(0x0002, 0, 0, 0);
    if (!ms) {
        mouse_event(0x0004, 0, 0, 0);
        mouse_event(0x0002, 0, 0, 0);
        mouse_event(0x0004, 0, 0, 0);
    }
    dbl_n = ms ? 0 : 4;
    id = SetTimer(0, 0, ms ? ms : 60, (TIMERPROC)MakeProcInstance((FARPROC)DblTimer, hi));
    t0 = GetTickCount();
    while (dbl_n < 18 && GetTickCount() - t0 < 12000)
        pump();
    KillTimer(0, id);
    mdi_log = 0;
    wsprintf(nm, "MDI5.%s.Folge", key);
    lg_raw(nm, seq[0] ? seq + 1 : "-");
    wsprintf(nm, "MDI5.%s.Kind.weg", key);
    lg_yes(nm, !IsWindow(k));
    wsprintf(nm, "MDI5.%s.Rahmen.da", key);
    lg_yes(nm, IsWindow(f));
    if (IsWindow(k))
        SendMessage(c, WM_MDIDESTROY, (WPARAM)k, 0);
    pump();
}

/* Dasselbe mit eigenem Klappmenue als Bild in der Leiste, ohne MDI-Client
   (so baut es Word 6): der zweite Klick kommt als WM_NCLBUTTONDBLCLK mit
   HTMENU beim Fenster an, darauf schliesst Word sein Dokument */
static void t_eigdbl(HINSTANCE hi, LPCSTR key, UINT ms)
{
    HMENU mb = CreateMenu(), p = CreatePopupMenu();
    HWND f, sv = mdi_cl;
    RECT r;
    UINT id;
    DWORD t0;
    char nm[40];
    AppendMenu(p, MF_STRING, 0xF120, "&Wiederherstellen");
    AppendMenu(p, MF_STRING, 0xF060, "S&chlie\xDF" "en");
    AppendMenu(mb, MF_POPUP | MF_BITMAP, (UINT)p, (LPCSTR)1L);
    AppendMenu(mb, MF_STRING, 10, "&Datei");
    mdi_cl = 0;
    f = CreateWindow("R_MdiF", "EIG", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                     20, 20, 420, 300, 0, mb, hi, NULL);
    SetActiveWindow(f);
    pump();
    GetWindowRect(f, &r);
    nseq = 0; seq[0] = 0; mdi_log = 2;
    SetCursorPos(r.left + GetSystemMetrics(SM_CXFRAME) + 8,
                 r.top + GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CYCAPTION) + 8);
    mouse_event(0x0002, 0, 0, 0);
    dbl_n = 0;
    id = SetTimer(0, 0, ms, (TIMERPROC)MakeProcInstance((FARPROC)DblTimer, hi));
    t0 = GetTickCount();
    while (dbl_n < 18 && GetTickCount() - t0 < 14000)
        pump();
    KillTimer(0, id);
    mdi_log = 0;
    wsprintf(nm, "MDI6.%s.Doppelklick", key);
    {
        int i, n = 0;
        for (i = 0; seq[i]; i++)
            if (seq[i] == 'N' && seq[i + 1] == 'C')
                n++;
        lg_num(nm, n);
    }
    DestroyWindow(f);
    mdi_cl = sv;
    pump();
}

static void t_mdimax(HINSTANCE hi)
{
    CLIENTCREATESTRUCT cc;
    MDICREATESTRUCT mc;
    HWND f, c3, k, sv = mdi_cl;
    HMENU mb;
    RECT r, rc;
    POINT pt;
    char tb[40];
    mb = CreateMenu();
    AppendMenu(mb, MF_STRING, 10, "&Datei");
    AppendMenu(mb, MF_STRING, 11, "&Hilfe");
    f = CreateWindow("R_MdiF", "MDI", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                     20, 20, 420, 300, 0, mb, hi, NULL);
    cc.hWindowMenu = 0;
    cc.idFirstChild = 600;
    c3 = CreateWindow("MDICLIENT", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
                      0, 0, 400, 230, f, (HMENU)3, hi, (LPSTR)&cc);
    mdi_cl = c3;
    pump();
    mmenu("vorher", mb);
    mc.szClass = "R_MdiK";
    mc.szTitle = "K6";
    mc.hOwner = hi;
    mc.x = 10; mc.y = 10; mc.cx = 150; mc.cy = 100;
    mc.style = WS_MAXIMIZE; mc.lParam = 0;
    k = (HWND)SendMessage(c3, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
    pump();
    mmenu("max", mb);
    lg_yes("MDI3.max.Menue.gleich", GetMenu(f) == mb);
    GetWindowRect(k, &r);
    pt.x = pt.y = 0;
    ClientToScreen(c3, &pt);
    lg_yes("MDI3.max.Kind.links.Rand", r.left - pt.x == -GetSystemMetrics(SM_CXFRAME));
    lg_yes("MDI3.max.Kind.oben.Titel", r.top - pt.y < -GetSystemMetrics(SM_CYCAPTION));
    {                                   /* Arbeitsbereich des Kindes deckt */
        POINT q;                        /* den des Clients (eigene Rahmen- */
        q.x = q.y = 0;                  /* maße von AT-DOS gleichen sich so */
        ClientToScreen(k, &q);          /* aus)                            */
        lg_yes("MDI3.max.Kind.Ursprung.gleich", q.x == pt.x && q.y == pt.y);
    }
    GetClientRect(k, &r);
    GetClientRect(c3, &rc);
    lg_yes("MDI3.max.Kind.Arbeitsbereich.gleich",
           r.right == rc.right && r.bottom == rc.bottom);
    MoveWindow(c3, 0, 10, 380, 200, TRUE);      /* Client neu bemessen:  */
    pump();                                     /* Titel bleibt draussen */
    {                                           /* (WordPerfect 6.0)     */
        POINT q;
        q.x = q.y = pt.x = pt.y = 0;
        ClientToScreen(k, &q);
        ClientToScreen(c3, &pt);
        lg_yes("MDI3.max.neueGroesse.Ursprung.gleich", q.x == pt.x && q.y == pt.y);
    }
    GetClientRect(k, &r);
    GetClientRect(c3, &rc);
    lg_yes("MDI3.max.neueGroesse.Arbeitsbereich.gleich",
           r.right == rc.right && r.bottom == rc.bottom);
    {                                   /* zweites Kind, dann das erste  */
        HWND k2;                        /* nach vorn (StarOffice 4.0)    */
        mc.szTitle = "K7";
        mc.style = 0;
        k2 = (HWND)SendMessage(c3, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
        pump();
        lg_yes("MDI3.zwei.K7aktiv",
               (HWND)LOWORD(SendMessage(c3, WM_MDIGETACTIVE, 0, 0)) == k2);
        lg_yes("MDI3.zwei.K7max", IsZoomed(k2));
        lg_yes("MDI3.zwei.K6max", IsZoomed(k));
        BringWindowToTop(k);
        pump();
        lg_yes("MDI3.vorn.K6aktiv",
               (HWND)LOWORD(SendMessage(c3, WM_MDIGETACTIVE, 0, 0)) == k);
        lg_yes("MDI3.vorn.K6max", IsZoomed(k));
        lg_yes("MDI3.vorn.K7max", IsZoomed(k2));
        SendMessage(c3, WM_MDIDESTROY, (WPARAM)k2, 0);
        SendMessage(c3, WM_MDIMAXIMIZE, (WPARAM)k, 0);
        mc.szTitle = "K9";              /* beide maximiert: Wechsel      */
        mc.style = WS_MAXIMIZE;
        k2 = (HWND)SendMessage(c3, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
        pump();
        lg_yes("MDI3.zweimax.K9max", IsZoomed(k2));
        lg_yes("MDI3.zweimax.K6max", IsZoomed(k));
        BringWindowToTop(k);
        pump();
        lg_yes("MDI3.vornmax.K6aktiv",
               (HWND)LOWORD(SendMessage(c3, WM_MDIGETACTIVE, 0, 0)) == k);
        lg_yes("MDI3.vornmax.K6max", IsZoomed(k));
        lg_yes("MDI3.vornmax.K9max", IsZoomed(k2));
        SendMessage(c3, WM_MDIDESTROY, (WPARAM)k2, 0);
        SendMessage(c3, WM_MDIMAXIMIZE, (WPARAM)k, 0);
        pump();
    }
    SendMessage(c3, WM_MDIRESTORE, (WPARAM)k, 0);
    pump();
    mmenu("zurueck", mb);
    GetWindowText(f, tb, sizeof(tb));
    lg_str("MDI3.zurueck.Rahmentitel", tb);
    SendMessage(c3, WM_MDIMAXIMIZE, (WPARAM)k, 0);
    pump();
    mmenu("wieder", mb);
    SendMessage(c3, WM_MDIDESTROY, (WPARAM)k, 0);
    pump();
    mmenu("zerstoert", mb);
    GetWindowText(f, tb, sizeof(tb));
    lg_str("MDI3.zerstoert.Rahmentitel", tb);
    t_mdidbl(hi, "normal", f, c3, 0, 100);
    t_mdidbl(hi, "max", f, c3, 1, 100);
    t_mdidbl(hi, "normal.schnell", f, c3, 0, 0);
    t_mdidbl(hi, "max.schnell", f, c3, 1, 0);
    t_mdidbl(hi, "normal.langsam", f, c3, 0, 700);
    t_mdidbl(hi, "max.langsam", f, c3, 1, 700);
    t_eigdbl(hi, "eigenes", 100);
    t_eigdbl(hi, "eigenes.langsam", 700);
    DestroyWindow(c3);
    /* MDIS_ALLCHILDSTYLES: Stil unveraendert, ohne WS_VISIBLE unsichtbar */
    c3 = CreateWindow("MDICLIENT", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE |
                      MDIS_ALLCHILDSTYLES, 0, 0, 400, 230, f, (HMENU)4, hi, (LPSTR)&cc);
    mdi_cl = c3;
    mc.szTitle = "K8";
    mc.style = WS_BORDER;
    k = (HWND)SendMessage(c3, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
    pump();
    lg_yes("MDI4.alle.da", k != 0);
    lg_hex("MDI4.alle.Stil", GetWindowLong(k, GWL_STYLE));
    lg_yes("MDI4.alle.aktiv", (HWND)LOWORD(SendMessage(c3, WM_MDIGETACTIVE, 0, 0)) == k);
    DestroyWindow(f);
    mdi_cl = sv;
    pump();
}

/* Fenster erscheint unter dem Mauszeiger: Windows schickt ohne Bewegung
   WM_SETCURSOR/WM_MOUSEMOVE (SDK-Beispiel INPUT, Zeiger der Klasse) */
static void wait_pump(DWORD ms)
{
    DWORD t = GetTickCount();
    while (GetTickCount() - t < ms)
        pump();
}

static void t_unter(HINSTANCE hi)
{
    HWND P;
    hw[0] = hw[1] = 0;
    SetCursorPos(250, 250);
    wait_pump(200);
    start();
    P = hw[0] = CreateWindow("R_Log", "Unter", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 300, 200, 0, 0, hi, NULL);
    wait_pump(300);
    stop("UnterMaus.Fenster");
    start();
    hw[1] = CreateWindow("R_Log", "k", WS_CHILD | WS_VISIBLE | WS_BORDER,
                         100, 80, 100, 100, P, (HMENU)101, hi, NULL);
    wait_pump(300);
    stop("UnterMaus.Kind");
    start();
    ShowWindow(hw[1], SW_HIDE);
    wait_pump(300);
    stop("UnterMaus.Verstecken");
    start();
    wait_pump(300);
    stop("UnterMaus.still");
    DestroyWindow(P);
    hw[0] = hw[1] = 0;
    SetCursorPos(2, 470);
}

/* Freigelegter Bereich: ein Kindfenster verschwindet oder rueckt weiter -
   ungueltig wird nur sein Elternfenster, nicht die Vorfahren darueber
   (1-2-3 R5 versteckt im WM_PAINT seiner Tabelle das Zellfenster und gibt
   die Stelle per ValidateRect frei - sonst zeichnen Vorfahren endlos) */
static void upd(LPCSTR k, HWND h)
{
    static char b[48];
    RECT r;
    BOOL u = GetUpdateRect(h, &r, FALSE);
    if (u)
        wsprintf(b, "%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
    else
        lstrcpy(b, "leer");
    lg_raw(k, b);
}
/* Nachricht an ein Fenster, das vor dem Abholen zerstoert wird (Access
   2.0 beim Beenden: DDEML-Horchfenster nach DdeUninitialize) */
static void t_posttot(HINSTANCE hi)
{
    HWND q = CreateWindow("R_Log", "", WS_POPUP, 0, 0, 10, 10, 0, 0, hi, NULL);
    MSG m;
    lg_group("USER.Post");
    PostMessage(q, WM_USER + 77, 1, 2);
    DestroyWindow(q);
    lg_yes("tot.abgeholt", PeekMessage(&m, 0, WM_USER + 77, WM_USER + 77, PM_REMOVE));
    PostMessage(q, WM_USER + 77, 1, 2);
    lg_yes("tot.PostMessage", PeekMessage(&m, 0, WM_USER + 77, WM_USER + 77, PM_REMOVE));
}
/* Inhalt einer neuen kompatiblen Bitmap (Access 2.0: Symbolleiste
   zeichnet ohne fErase den Grund nicht und kopiert die ganze neue
   Bitmap - unter Windows stand dort noch das alte Bild) */
static void t_newbmp(void)
{
    HDC dc = GetDC(0), m = CreateCompatibleDC(dc);
    HBITMAP b, o;
    RECT r;
    lg_group("GDI.NeuBitmap");
    SetRect(&r, 0, 0, 640, 28);
    b = CreateCompatibleBitmap(dc, 640, 28);
    o = SelectObject(m, b);
    FillRect(m, &r, GetStockObject(LTGRAY_BRUSH));
    SelectObject(m, o);
    DeleteObject(b);
    b = CreateCompatibleBitmap(dc, 640, 28);
    o = SelectObject(m, b);
    lg_hex("gleich.Punkt", GetPixel(m, 5, 5) & 0xFFFFFFL);
    FillRect(m, &r, GetStockObject(LTGRAY_BRUSH));
    SelectObject(m, o);
    DeleteObject(b);
    b = CreateCompatibleBitmap(dc, 100, 10);
    o = SelectObject(m, b);
    lg_hex("kleiner.Punkt", GetPixel(m, 5, 5) & 0xFFFFFFL);
    SelectObject(m, o);
    DeleteObject(b);
    DeleteDC(m);
    ReleaseDC(0, dc);
}
static void t_expose(HINSTANCE hi)
{
    HWND g, p, c;
    lg_group("USER.Expose");
    g = CreateWindow("R_Log", "Frei", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                     60, 60, 300, 200, 0, 0, hi, NULL);
    p = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE, 10, 10, 200, 120, g, (HMENU)1, hi, NULL);
    c = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE | WS_BORDER, 20, 20, 50, 30, p, (HMENU)2, hi, NULL);
    UpdateWindow(g); UpdateWindow(p); UpdateWindow(c); pump();
    upd("vorher.G", g);
    upd("vorher.P", p);
    ShowWindow(c, SW_HIDE);
    upd("hide.G", g);
    upd("hide.P", p);
    ValidateRect(p, NULL);
    upd("hide.valid.G", g);
    ShowWindow(c, SW_SHOWNA);
    upd("show.G", g);
    upd("show.P", p);
    upd("show.C", c);
    UpdateWindow(g); UpdateWindow(p); UpdateWindow(c); pump();
    MoveWindow(c, 80, 20, 50, 30, TRUE);
    upd("move.G", g);
    upd("move.P", p);
    /* SWP_NOREDRAW: Access 2.0 versteckt sein Eingabefeld so und laesst
       dessen Bild als Feldinhalt stehen - nichts wird ungueltig */
    UpdateWindow(g); UpdateWindow(p); UpdateWindow(c); pump();
    SetWindowPos(c, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOREDRAW | SWP_NOMOVE |
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    upd("nr.hide.G", g);
    upd("nr.hide.P", p);
    UpdateWindow(p); pump();
    {
        HDC dc = GetDC(p);
        lg_hex("nr.hide.Bild", GetPixel(dc, 80, 20) & 0xFFFFFFL);
        ReleaseDC(p, dc);
    }
    SetWindowPos(c, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOREDRAW | SWP_NOMOVE |
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    upd("nr.show.P", p);
    upd("nr.show.C", c);
    lg_yes("nr.show.sichtbar", IsWindowVisible(c));
    UpdateWindow(c); pump();
    {
        HWND q = CreateWindow("R_Log", "", WS_POPUP | WS_BORDER,   /* wie die */
                              100, 100, 60, 40, g, 0, hi, NULL);   /* Liste */
        ShowWindow(q, SW_SHOWNA);
        UpdateWindow(q); pump();
        SetWindowPos(q, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOREDRAW | SWP_NOMOVE |
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        upd("nr.popup.G", g);
        DestroyWindow(q);
    }
    /* oberstes Fenster ueber SetWindowPos verstecken und wieder zeigen:
       es bleibt aktiv und behaelt den Fokus (Access 2.0 beim Laden) */
    {
        HWND q = CreateWindow("R_Log", "", WS_OVERLAPPEDWINDOW,
                              90, 90, 120, 90, 0, 0, hi, NULL);
        HWND k = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE,
                              5, 5, 30, 20, q, (HMENU)1, hi, NULL);
        ShowWindow(q, SW_SHOW); SetFocus(k); pump();
        SetWindowPos(q, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE |
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump();
        lg_yes("SwpHide.sichtbar", IsWindowVisible(q));
        lg_yes("SwpHide.aktiv", GetActiveWindow() == q);
        lg_yes("SwpHide.fokus", GetFocus() == k);
        SetWindowPos(q, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE |
                     SWP_NOSIZE | SWP_NOZORDER);
        pump();
        lg_yes("SwpHide.zeigen.aktiv", GetActiveWindow() == q);
        lg_yes("SwpHide.zeigen.fokus", GetFocus() == k);
        ShowWindow(q, SW_HIDE); pump();
        lg_yes("SwpHide.sw.aktiv", GetActiveWindow() == q);
        DestroyWindow(q); pump();
    }
    /* Liste ohne SWP_NOREDRAW versteckt, danach gibt das Programm sein
       Fenster per ValidateRect frei (Access 2.0 "Gesuchter Artikel"
       nach dem Wechsel des Datensatzes): bleibt das Bild der Liste? */
    {
        HWND q = CreateWindow("R_Log", "", WS_POPUP | WS_BORDER,
                              100, 100, 60, 40, g, 0, hi, NULL);
        POINT o;
        HDC dc;
        ShowWindow(q, SW_SHOWNA);
        UpdateWindow(q); pump();
        o.x = 100; o.y = 100;
        ScreenToClient(g, &o);
        SetWindowPos(q, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE |
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        lg_yes("popup.hide.G", GetUpdateRect(g, NULL, FALSE));
        ValidateRect(g, NULL);
        UpdateWindow(g);
        dc = GetDC(g);
        lg_hex("popup.valid.Bild", GetPixel(dc, o.x, o.y) & 0xFFFFFFL);
        ReleaseDC(g, dc);
        DestroyWindow(q);
        pump();
    }
    /* CS_SAVEBITS (Access 2.0: Liste ODCombo loescht den Formulargrund
       nicht): Windows stellt das Bild darunter beim Verstecken zurueck,
       solange darunter nichts ungueltig wurde. "sb.*.G" Aktualisierung
       von g, "Bild" Punkt unter der Liste (g war schwarz gefuellt) */
    {
        HWND q = CreateWindow("R_Sb", "", WS_POPUP | WS_BORDER,
                              100, 100, 60, 40, g, 0, hi, NULL);
        POINT o;
        RECT r;
        HDC dc;
        int k;
        static const char *const nm[5] = { "sb.hide", "sb.getdc", "sb.inval",
                                           "sb.getdc.weg", "sb.getdc.leer" };
        char b[32];
        o.x = 110; o.y = 110;
        ScreenToClient(g, &o);
        for (k = 0; k < 5; k++) {
            UpdateWindow(g); pump();
            dc = GetDC(g);                      /* Grund schwarz, gueltig */
            GetClientRect(g, &r);
            FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
            ReleaseDC(g, dc);
            ShowWindow(q, SW_SHOWNA);
            UpdateWindow(q); pump();
            if (k == 1) {                       /* darunter zeichnen */
                dc = GetDC(g);
                FillRect(dc, &r, GetStockObject(GRAY_BRUSH));
                ReleaseDC(g, dc);
            } else if (k == 2) {                /* darunter ungueltig */
                InvalidateRect(g, NULL, FALSE);
                ValidateRect(g, NULL);
            } else if (k == 3) {                /* abseits der Liste */
                RECT e;
                SetRect(&e, 0, 0, 10, 10);
                dc = GetDC(g);
                FillRect(dc, &e, GetStockObject(GRAY_BRUSH));
                ReleaseDC(g, dc);
            } else if (k == 4) {                /* DC ohne Ausgabe */
                dc = GetDC(g);
                ReleaseDC(g, dc);
            }
            SetWindowPos(q, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE |
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            lstrcpy(b, nm[k]); lstrcat(b, ".G");
            lg_yes(b, GetUpdateRect(g, NULL, FALSE));
            dc = GetDC(g);
            lstrcpy(b, nm[k]); lstrcat(b, ".Bild");
            lg_hex(b, GetPixel(dc, o.x, o.y) & 0xFFFFFFL);
            ReleaseDC(g, dc);
            ValidateRect(g, NULL);
        }
        DestroyWindow(q);
        pump();
    }
    /* Kind einer versteckten Liste aendern, zeigen, verstecken (Access 2.0
       tut es vor jedem Aufklappen): darunter wird nichts ungueltig */
    {
        HWND q = CreateWindow("R_Sb", "", WS_POPUP | WS_BORDER,
                              100, 100, 60, 40, g, 0, hi, NULL);
        HWND k = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE, 0, 0, 58, 38,
                              q, (HMENU)3, hi, NULL);
        POINT o;
        RECT r;
        HDC dc;
        o.x = 110; o.y = 110;
        ScreenToClient(g, &o);
        UpdateWindow(g); pump();
        dc = GetDC(g);                          /* Grund schwarz, gueltig */
        GetClientRect(g, &r);
        FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
        ReleaseDC(g, dc);
        ShowWindow(k, SW_HIDE);
        upd("sb.kind.hide.G", g);
        ShowWindow(k, SW_SHOWNA);
        upd("sb.kind.show.G", g);
        MoveWindow(k, 0, 0, 58, 30, TRUE);
        upd("sb.kind.move.G", g);
        ShowWindow(q, SW_SHOWNA);
        UpdateWindow(q); UpdateWindow(k); pump();
        SetWindowPos(q, 0, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE |
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        lg_yes("sb.kind.G", GetUpdateRect(g, NULL, FALSE));
        dc = GetDC(g);
        lg_hex("sb.kind.Bild", GetPixel(dc, o.x, o.y) & 0xFFFFFFL);
        ReleaseDC(g, dc);
        DestroyWindow(q);
        pump();
    }
    DestroyWindow(g);
    pump();
}

/* CREATESTRUCT bei verschachteltem CreateWindow: jedes Fenster behaelt
   seine Struktur (WordPerfect 6.0 legt in WM_NCCREATE weitere Fenster an
   und liest danach lpCreateParams) */
static HWND nest_in;
static DWORD nest_ncc, nest_cre, nest_inp;
static int nest_same;
LRESULT CALLBACK __export NestProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    CREATESTRUCT FAR *c = (CREATESTRUCT FAR *)l;
    if (m == WM_NCCREATE) {
        if ((DWORD)c->lpCreateParams == 1) {
            nest_in = CreateWindow("R_Nest", "innen", WS_POPUP, 0, 0, 10, 10, 0, 0,
                                   inst, (LPVOID)2L);
            nest_ncc = (DWORD)c->lpCreateParams;
        } else {
            nest_inp = (DWORD)c->lpCreateParams;
            nest_same = 1;
        }
    } else if (m == WM_CREATE && (DWORD)c->lpCreateParams != 2)
        nest_cre = (DWORD)c->lpCreateParams;
    return DefWindowProc(h, m, w, l);
}
static void t_nest(HINSTANCE hi)
{
    WNDCLASS wc;
    HWND o;
    lg_group("USER.Nest");
    wc.style = 0; wc.lpfnWndProc = NestProc; wc.cbClsExtra = 0;
    wc.cbWndExtra = 0; wc.hInstance = hi; wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = 0;
    wc.lpszMenuName = 0; wc.lpszClassName = "R_Nest";
    RegisterClass(&wc);
    o = CreateWindow("R_Nest", "aussen", WS_POPUP, 0, 0, 20, 20, 0, 0, hi, (LPVOID)1L);
    lg_yes("innen", nest_in != 0);
    lg_hex("innen.param", nest_inp);
    lg_hex("aussen.ncc", nest_ncc);
    lg_hex("aussen.create", nest_cre);
    lg_yes("innen.nccreate", nest_same);
    if (nest_in) DestroyWindow(nest_in);
    if (o) DestroyWindow(o);
}

/* Access 2.0 (Aufklapplisten im Formular, 17.12.2026): Das Bereichsfenster
   S im MDI-Kind K antwortet auf WM_NCHITTEST mit HTTRANSPARENT, der Klick
   gehoert dann K; das Feld E in S behaelt den Fokus (Klick in das schon
   aktive Kind). K zeigt in WM_LBUTTONDOWN eine Liste P mit SetWindowPos
   (SWP_SHOWWINDOW | SWP_NOACTIVATE), faengt die Maus und wartet mit
   GetKeyState auf das Loslassen: Windows 3.1 gibt das schon wartende
   WM_LBUTTONUP an P und meldet die Taste gedrueckt, bis es abgeholt ist. */
static HWND ac_f, ac_k, ac_s, ac_e, ac_p, ac_up;
static int ac_nch, ac_dn, ac_key, ac_act, ac_vis, ac_ma, ac_pdn, ac_vs;
static LPARAM ac_mal;
static LPARAM ac_lp;
static POINT ac_pt;
LRESULT CALLBACK __export AccKProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_LBUTTONDOWN && h == ac_k && ac_dn == 0) {
        MSG q;
        DWORD t0;
        ac_dn = 'K';
        ac_p = CreateWindow("R_AccS", NULL, WS_POPUP | WS_BORDER | WS_VSCROLL,
                            ac_pt.x - 20, ac_pt.y + 30, 80, 60, h, 0, inst, NULL);
        SetScrollRange(ac_p, SB_VERT, 0, 10, FALSE);
        SetWindowPos(ac_p, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE |
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
        ac_act = GetActiveWindow() == ac_f;
        ac_vis = IsWindowVisible(ac_p);
        SetCapture(ac_p);
        ac_key = GetKeyState(VK_LBUTTON) < 0;
        t0 = GetTickCount();
        while (GetKeyState(VK_LBUTTON) < 0 && GetTickCount() - t0 < 2000UL) {
            if (PeekMessage(&q, 0, 0, 0, PM_REMOVE)) {
                if (q.message == WM_LBUTTONUP) {
                    ac_up = q.hwnd;
                    ac_lp = q.lParam;
                }
                DispatchMessage(&q);
            } else
                Yield();
        }
        ReleaseCapture();
        return 0;
    }
    return DefMDIChildProc(h, m, w, l);
}
LRESULT CALLBACK __export AccSProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (h == ac_s) {
        if (m == WM_NCHITTEST) {
            ac_nch++;
            return -1;                  /* HTTRANSPARENT            */
        }
        if (m == WM_LBUTTONDOWN && !ac_dn)
            ac_dn = 'S';
    }
    if (h == ac_p && ac_p) {            /* Liste: wie Access nicht    */
        if (m == WM_MOUSEACTIVATE) {    /* aktivieren                 */
            ac_ma++;
            ac_mal = l;
            return MA_NOACTIVATE;
        }
        if (m == WM_LBUTTONDOWN)
            ac_pdn++;
        if (m == WM_VSCROLL)
            ac_vs++;
    }
    return DefWindowProc(h, m, w, l);
}
/* Klick auf ein Steuerelement SCROLLBAR in der offenen Liste (Word 6,
   Oeffnen, "Laufwerke", 30.12.2026): wer fragt, wer bekommt Fokus und
   Klick - ohne und mit WS_TABSTOP, gesperrt */
static void ac_leiste(LPCSTR k, DWORD st)
{
    char b[48];
    HWND s, f = GetFocus();
    MSG m;
    DWORD t0;
    s = CreateWindow("SCROLLBAR", NULL, WS_CHILD | WS_VISIBLE | SBS_VERT | st,
                     5, 5, 17, 45, ac_p, (HMENU)9, inst, NULL);
    SetScrollRange(s, SB_CTL, 0, 10, FALSE);
    pump();
    ac_ma = 0; ac_pdn = 0; ac_vs = 0; ac_mal = 0;
    click_at(ac_p, 12, 45);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1000UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
    wsprintf(b, "%s.MOUSEACTIVATE", k); lg_num(b, ac_ma);
    wsprintf(b, "%s.MOUSEACTIVATE.ht", k); lg_num(b, LOWORD(ac_mal));
    wsprintf(b, "%s.VSCROLL", k); lg_yes(b, ac_vs > 0);
    wsprintf(b, "%s.LBDOWN.Liste", k); lg_num(b, ac_pdn);
    wsprintf(b, "%s.Fokus.Leiste", k); lg_yes(b, GetFocus() == s);
    wsprintf(b, "%s.Fokus.bleibt", k); lg_yes(b, GetFocus() == f);
    wsprintf(b, "%s.Fenster.aktiv", k); lg_yes(b, GetActiveWindow() == ac_f);
    DestroyWindow(s);
    SetActiveWindow(ac_f);
    SetFocus(f);
    pump();
}
static void t_access(HINSTANCE hi)
{
    static WNDCLASS wc;
    CLIENTCREATESTRUCT cc;
    MDICREATESTRUCT mc;
    HWND cl;
    MSG m;
    DWORD t0;
    POINT o;
    lg_group("USER.Durch");
    wc.lpfnWndProc = AccKProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_AccK";
    RegisterClass(&wc);
    wc.lpfnWndProc = AccSProc;
    wc.lpszClassName = "R_AccS";
    RegisterClass(&wc);
    ac_f = CreateWindow("R_MdiF", "Access", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                        20, 20, 420, 300, 0, 0, hi, NULL);
    cc.hWindowMenu = 0;
    cc.idFirstChild = 500;
    cl = CreateWindow("MDICLIENT", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
                      0, 0, 400, 250, ac_f, (HMENU)1, hi, (LPSTR)&cc);
    mdi_cl = cl;                        /* FrameProc                */
    mc.szClass = "R_AccK";
    mc.szTitle = "Formular";
    mc.hOwner = hi;
    mc.x = 10; mc.y = 10; mc.cx = 300; mc.cy = 200;
    mc.style = 0; mc.lParam = 0;
    ac_k = (HWND)SendMessage(cl, WM_MDICREATE, 0, (LPARAM)(LPSTR)&mc);
    ac_s = CreateWindow("R_AccS", NULL, WS_CHILD | WS_VISIBLE,
                        0, 20, 280, 140, ac_k, (HMENU)2, hi, NULL);
    ac_e = CreateWindow("EDIT", "feld", WS_CHILD | WS_VISIBLE | WS_BORDER,
                        10, 10, 100, 20, ac_s, (HMENU)3, hi, NULL);
    SetActiveWindow(ac_f);
    pump();
    SetFocus(ac_e);
    pump();
    lg_yes("vorher.Fokus.E", GetFocus() == ac_e);
    ac_nch = 0; ac_dn = 0; ac_key = 0; ac_act = 0; ac_vis = 0;
    ac_up = 0; ac_lp = 0; ac_p = 0;
    o.x = 200; o.y = 100;               /* in S, neben E            */
    ClientToScreen(ac_s, &o);
    ac_pt = o;
    click_at(ac_s, 200, 100);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1500UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
    lg_yes("S.NCHITTEST", ac_nch > 0);
    lg_num("LBDOWN.an", ac_dn);             /* 'K' = 75                 */
    lg_yes("Fokus.E", GetFocus() == ac_e);
    lg_yes("K.aktiv", (HWND)LOWORD(SendMessage(cl, WM_MDIGETACTIVE, 0, 0)) == ac_k);
    lg_yes("Liste.sichtbar", ac_vis);
    lg_yes("Liste.nichtaktiv", ac_act);
    lg_yes("Fang.Taste.unten", ac_key);
    lg_yes("Fang.LBUP.Liste", ac_up != 0 && ac_up == ac_p);
    if (ac_p) {
        o = ac_pt;
        ScreenToClient(ac_p, &o);
        lg_yes("Fang.LBUP.lParam", ac_up && LOWORD(ac_lp) == (WORD)o.x &&
               HIWORD(ac_lp) == (WORD)o.y);
        lg_yes("Liste.zuletzt.sichtbar", IsWindowVisible(ac_p));
        /* zweiter Klick in die offene Liste (Auswahl): MA_NOACTIVATE -
           die Liste wird nicht aktiv, das Hauptfenster bleibt es */
        ac_ma = 0; ac_pdn = 0;
        click_at(ac_p, 10, 10);
        t0 = GetTickCount();
        while (GetTickCount() - t0 < 1000UL) {
            while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessage(&m);
            }
            Yield();
        }
        lg_num("Auswahl.MOUSEACTIVATE", ac_ma);
        lg_num("Auswahl.LBDOWN", ac_pdn);
        lg_yes("Auswahl.Liste.nichtaktiv", GetActiveWindow() != ac_p);
        lg_yes("Auswahl.Fenster.aktiv", GetActiveWindow() == ac_f);
        /* Klick in die Bildlaufleiste der offenen Liste (Access 2.0,
           "Gesuchter Artikel"): auch hier erst WM_MOUSEACTIVATE */
        {
            RECT r;
            ac_ma = 0; ac_vs = 0; ac_mal = 0;
            GetClientRect(ac_p, &r);
            click_at(ac_p, r.right + 8, r.bottom - 4);
            t0 = GetTickCount();
            while (GetTickCount() - t0 < 1000UL) {
                while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&m);
                    DispatchMessage(&m);
                }
                Yield();
            }
            lg_num("Bild.MOUSEACTIVATE", ac_ma);
            lg_num("Bild.MOUSEACTIVATE.ht", LOWORD(ac_mal));
            lg_num("Bild.MOUSEACTIVATE.msg", HIWORD(ac_mal));
            lg_yes("Bild.VSCROLL", ac_vs > 0);
            lg_yes("Bild.Liste.nichtaktiv", GetActiveWindow() != ac_p);
            lg_yes("Bild.Fenster.aktiv", GetActiveWindow() == ac_f);
        }
        ac_leiste("Leiste", 0);             /* Word 6, "Laufwerke"  */
        ac_leiste("LeisteAus", WS_DISABLED);
        ac_leiste("LeisteTab", WS_TABSTOP);
        DestroyWindow(ac_p);
    }
    lg_yes("Fenster.aktiv", GetActiveWindow() == ac_f);
    DestroyWindow(ac_f);
    pump();
}

/* Liste ohne Besitzer ueber dem aktiven Fenster (Excel 5: Schriftart und
   Groesse der Symbolleiste, 24.12.2026): ein Klick ins Hauptfenster darf
   ihm kein neues WM_ACTIVATE schicken. Leiste T antwortet wie Excel
   MA_NOACTIVATE auf WM_MOUSEACTIVATE, Feld U daneben nicht. */
LRESULT CALLBACK __export LeistProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    note(h, m, w, l);
    if (m == WM_MOUSEACTIVATE && h == ob_t)
        return MA_NOACTIVATE;
    return DefWindowProc(h, m, w, l);
}
/* liegt die Liste ueber dem Hauptfenster (bzw. dem Dialog ob_d)? */
static HWND ob_d;
static int ob_oben(void)
{
    HWND h;
    for (h = hw[6]; h; h = GetWindow(h, GW_HWNDNEXT))
        if (h == (ob_d ? ob_d : hw[0]))
            return 1;
    return 0;
}
static void ob_klick(HWND h, LPCSTR k)
{
    char b[40];
    MSG m;
    DWORD t0;
    SetWindowPos(hw[6], 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pump();
    start();
    click_at(h, 20, ob_d ? 120 : 10);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1000UL) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            if (m.message == WM_MOUSEMOVE)
                continue;
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
    stop(k);
    wsprintf(b, "%s.ListeOben", (LPSTR)k);
    lg_yes(b, ob_oben());
}
static void t_oben(HINSTANCE hi)
{
    static WNDCLASS wc;
    lg_group("USER.Seq");
    wc.lpfnWndProc = LeistProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_Leist";
    RegisterClass(&wc);
    hw[0] = CreateWindow("R_Log", "Oben", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                         100, 100, 300, 200, 0, 0, hi, NULL);
    ob_t = hw[1] = CreateWindow("R_Leist", "", WS_CHILD | WS_VISIBLE, 0, 0, 280, 30,
                                hw[0], (HMENU)1, hi, NULL);
    hw[2] = CreateWindow("R_Leist", "", WS_CHILD | WS_VISIBLE, 0, 40, 100, 30,
                         hw[0], (HMENU)2, hi, NULL);
    hw[6] = CreateWindow("R_Log", "", WS_POPUP | WS_BORDER, 250, 190, 100, 60, 0, 0, hi, NULL);
    ShowWindow(hw[6], SW_SHOWNA);
    SetActiveWindow(hw[0]);
    ob_klick(hw[1], "Oben.Klick.NOACTIVATE");
    ob_klick(hw[2], "Oben.Klick.ACTIVATE");
    SetWindowPos(hw[6], 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    start(); SetActiveWindow(hw[0]); stop("Oben.SetActiveWindow");
    lg_yes("Oben.SetActiveWindow.ListeOben", ob_oben());
    SetWindowPos(hw[6], 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    start(); BringWindowToTop(hw[0]); stop("Oben.BringWindowToTop");
    lg_yes("Oben.BringWindowToTop.ListeOben", ob_oben());
    /* Dialog des gesperrten Hauptfensters aktiv, Liste ohne Besitzer
       darueber (Word 6, Oeffnen, "Laufwerke"): Klick ins Hauptfenster */
    ob_d = hw[3] = CreateWindow("R_Log", "", WS_POPUP | WS_CAPTION | WS_VISIBLE,
                                180, 150, 100, 60, hw[0], 0, hi, NULL);
    EnableWindow(hw[0], FALSE);
    SetActiveWindow(hw[3]);
    ob_klick(hw[0], "Oben.Klick.gesperrt");
    lg_yes("Oben.Klick.gesperrt.Dialog.aktiv", GetActiveWindow() == hw[3]);
    SetActiveWindow(hw[6]);                 /* Dialog nicht aktiv       */
    ob_klick(hw[0], "Oben.Klick.gesperrt2");
    lg_yes("Oben.Klick.gesperrt2.Dialog.aktiv", GetActiveWindow() == hw[3]);
    lg_yes("Oben.Klick.gesperrt2.Liste.aktiv", GetActiveWindow() == hw[6]);
    EnableWindow(hw[0], TRUE);
    DestroyWindow(hw[3]);
    ob_d = hw[3] = 0;
    DestroyWindow(hw[6]);
    DestroyWindow(hw[0]);
    hw[0] = hw[1] = hw[2] = hw[6] = ob_t = 0;
    pump();
}

/* Dialog, der erst unsichtbar den Fokus bekommt und danach ohne Aktivieren
   gezeigt wird (Excel 5, Extras > Makro): SetFocus auf ein Kind des
   versteckten Fensters, dann SetWindowPos(SWP_SHOWWINDOW|SWP_NOACTIVATE) */
static void vf_st(LPCSTR n)
{
    char b[48];
    wsprintf(b, "Verst.%s.aktiv", n); lg_num(b, wname(GetActiveWindow()));
    wsprintf(b, "Verst.%s.fokus", n); lg_num(b, wname(GetFocus()));
}
static void vf_do(LPCSTR n, HWND q, HWND k, int was)
{
    char b[48];
    pump();
    start();
    if (was == 0) SetFocus(k);
    if (was == 1) SetWindowPos(q, 0, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE |
                               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (was == 2) DestroyWindow(q);
    if (was == 3) ShowWindow(q, SW_HIDE);
    if (was == 4) EnableWindow(hw[0], FALSE);
    if (was == 5) EnableWindow(hw[0], TRUE);
    wsprintf(b, "Verst.%s", n);
    stop(b);
    vf_st(n);
}
static void t_verst(HINSTANCE hi)
{
    int i;
    lg_group("USER.Seq");
    ob_t = hw[0] = CreateWindow("R_Log", "Verst", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                100, 100, 300, 200, 0, 0, hi, NULL);
    hw[2] = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE, 5, 5, 60, 30,
                         hw[0], (HMENU)1, hi, NULL);
    for (i = 0; i < 2; i++) {
        char n[8];
        #define VN(s) (lstrcpy(n, i ? "S" : "F"), lstrcat(n, s), (LPCSTR)n)
        SetActiveWindow(hw[0]);
        SetFocus(hw[2]);
        if (i)
            vf_do("S.sperren", 0, 0, 4);
        hw[6] = CreateWindow("R_Log", "Q", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                             150, 150, 120, 80, hw[0], 0, hi, NULL);
        hw[1] = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE, 5, 5, 40, 20,
                             hw[6], (HMENU)1, hi, NULL);
        vf_do(VN(".fokus"), hw[6], hw[1], 0);
        vf_do(VN(".zeig"), hw[6], hw[1], 1);
        if (i)
            vf_do("S.frei", 0, 0, 5);
        vf_do(VN(".weg"), hw[6], hw[1], 2);
        hw[6] = hw[1] = 0;
    }
    DestroyWindow(hw[0]);
    hw[0] = hw[2] = ob_t = 0;
}

/* Kindfenster zerstoeren, waehrend ein Enkel den Fokus hat (Setup von
   Access 2.0: "Setup beenden" ist ein Kind-Dialog; danach lag der Fokus bei
   uns auf dem Hauptfenster statt nirgends, und das Setup gab ihn nicht mehr
   an den ersten Dialog zurueck). "K": gewoehnliches Fenster Q, "D": Dialog
   Q, je mit A und B; ".A"/".B": dieses Kind hat den Fokus, ".nurA": nur A
   selbst wird zerstoert */
static WNDPROC old_q;
LRESULT CALLBACK __export SubQ(HWND h, UINT m, WPARAM w, LPARAM l)
{ note(h, m, w, l); return CallWindowProc((FARPROC)old_q, h, m, w, l); }
BOOL CALLBACK __export KwDlg(HWND h, UINT m, WPARAM w, LPARAM l)
{ (void)h; (void)w; (void)l; return m == WM_INITDIALOG; }

static HWND kw_dlg(HINSTANCE hi, HWND p)
{
    static WORD t[40];
    static BYTE FAR *q;
    int i;
    q = (BYTE FAR *)t;
#define KW(v) (*(WORD FAR *)q = (WORD)(v), q += 2)
    *(DWORD FAR *)q = WS_CHILD | WS_VISIBLE | WS_CAPTION; q += 4;
    *q++ = 2;
    KW(5); KW(5); KW(120); KW(50);
    *q++ = 0; *q++ = 0; *q++ = 0;           /* Menue, Klasse, Titel     */
    for (i = 0; i < 2; i++) {
        KW(5 + 50 * i); KW(5); KW(40); KW(14); KW(1 + i);
        *(DWORD FAR *)q = WS_CHILD | WS_VISIBLE | WS_TABSTOP; q += 4;
        *q++ = 0x80; *q++ = 0; *q++ = 0;    /* BUTTON, kein Text        */
    }
    return CreateDialogIndirect(hi, t, p, (DLGPROC)MakeProcInstance((FARPROC)KwDlg, hi));
}

static void t_kweg(HINSTANCE hi)
{
    static const char *n[6] = { "K.A", "K.B", "K.nurA", "D.A", "D.B", "D.nurA" };
    int i;
    char b[24];
    kw_t = 1;
    lg_group("USER.Seq");
    ob_t = hw[0] = CreateWindow("R_Log", "Kweg", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                100, 100, 400, 250, 0, 0, hi, NULL);
    for (i = 0; i < 6; i++) {
        if (i < 3) {
            hw[6] = CreateWindow("R_Log", "", WS_CHILD | WS_VISIBLE, 5, 5, 200, 80,
                                 hw[0], (HMENU)1, hi, NULL);
            hw[1] = CreateWindow("BUTTON", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                 5, 5, 40, 20, hw[6], (HMENU)1, hi, NULL);
            hw[2] = CreateWindow("BUTTON", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                 55, 5, 40, 20, hw[6], (HMENU)2, hi, NULL);
        } else {
            hw[6] = kw_dlg(hi, hw[0]);
            hw[1] = GetDlgItem(hw[6], 1);
            hw[2] = GetDlgItem(hw[6], 2);
            old_q = sub(hw[6], (FARPROC)SubQ);
        }
        old_a = sub(hw[1], (FARPROC)SubA);
        old_b = sub(hw[2], (FARPROC)SubB);
        SetFocus(hw[i % 3 == 1 ? 2 : 1]);
        start();
        DestroyWindow(hw[i % 3 == 2 ? 1 : 6]);
        wsprintf(b, "Kweg.%s", (LPSTR)n[i]);
        stop(b);
        if (i % 3 == 2)
            DestroyWindow(hw[6]);
        hw[6] = hw[1] = hw[2] = 0;
    }
    /* Kind-Dialog Q, der sich selbst WM_ACTIVATE schickt (dasselbe Setup) */
    hw[6] = kw_dlg(hi, hw[0]);
    hw[1] = GetDlgItem(hw[6], 1);
    hw[2] = GetDlgItem(hw[6], 2);
    old_q = sub(hw[6], (FARPROC)SubQ);
    old_a = sub(hw[1], (FARPROC)SubA);
    old_b = sub(hw[2], (FARPROC)SubB);
    SetFocus(hw[2]);
    for (i = 0; i < 9; i++) {
        start();
        switch (i) {
        case 0: SendMessage(hw[6], WM_ACTIVATE, 1, 0); break;   /* Fokus B */
        case 1: SendMessage(hw[6], WM_ACTIVATE, 0, 0); break;
        case 2: SetFocus(hw[0]); break;
        case 3: SendMessage(hw[6], WM_ACTIVATE, 1, 0); break;   /* Fokus P */
        case 4: SetFocus(hw[0]); break;                         /* ohne (0) */
        case 5: SendMessage(hw[6], WM_ACTIVATE, 1, 0); break;
        case 6: ShowWindow(hw[6], SW_HIDE); break;
        case 7: SetFocus(0); ShowWindow(hw[6], SW_SHOW); break;
        case 8: SendMessage(hw[6], WM_ACTIVATE, 1, 0); break;   /* Fokus 0 */
        }
        wsprintf(b, "Kakt.%d", i);
        stop(b);
    }
    DestroyWindow(hw[0]);
    hw[0] = hw[1] = hw[2] = hw[6] = ob_t = 0;
    kw_t = 0;
}

/* lParam von WM_NCACTIVATE: das andere Fenster und dessen Task */
static HWND na_w[2];
static char na_buf[120];
LRESULT CALLBACK __export NcaProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCACTIVATE && lstrlen(na_buf) < 90) {
        HWND o = (HWND)LOWORD(l);
        wsprintf(na_buf + lstrlen(na_buf), "%s%c(%d) %s,%s", (LPSTR)(na_buf[0] ? " " : ""),
                 h == na_w[0] ? 'X' : h == na_w[1] ? 'Y' : '?', w,
                 (LPSTR)(!o ? "0" : o == na_w[0] ? "X" : o == na_w[1] ? "Y" : "?"),
                 (LPSTR)(!HIWORD(l) ? "0" : HIWORD(l) == GetCurrentTask() ? "Task" : "?"));
    }
    return DefWindowProc(h, m, w, l);
}
static void t_ncact(HINSTANCE hi)
{
    static WNDCLASS c;
    int i;
    c.lpfnWndProc = NcaProc;
    c.hInstance = hi;
    c.lpszClassName = "RNca";
    RegisterClass(&c);
    lg_group("USER.NcAct");
    for (i = 0; i < 2; i++)
        na_w[i] = CreateWindow("RNca", "n", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                               20 * i, 20 * i, 100, 80, NULL, NULL, hi, NULL);
    pump(); na_buf[0] = 0;
    SetActiveWindow(na_w[0]); pump(); lg_str("SetActive.X", na_buf); na_buf[0] = 0;
    SetFocus(na_w[1]); pump(); lg_str("SetFocus.Y", na_buf); na_buf[0] = 0;
    DestroyWindow(na_w[1]); pump(); lg_str("Destroy.Y", na_buf); na_buf[0] = 0;
    DestroyWindow(na_w[0]); pump();
}

/* Zwei Wege, auf denen Visual Basic 4.0 an seine Fenster kommt:
   Vb.Combo*: eine Taste an das (verborgene) Kombinationsfeld meldet sich
   erst bei ihm selbst mit dem Fenster der Liste, dann beim Elternteil;
   Vb.SysChar*: WM_SYSCHAR wird auch ohne Menue zu SC_KEYMENU */
static char vb_buf[200];
static HWND vb_c;
static WNDPROC vb_old;
static void vb_add(char w, UINT m, WPARAM p, LPARAM l)
{
    char b[48];
    if (m == WM_COMMAND)
        wsprintf(b, "%s%c:COMMAND(%u/%u%s)", (LPSTR)(vb_buf[0] ? " " : ""), w, p, HIWORD(l),
                 (LPSTR)((HWND)LOWORD(l) == vb_c ? "/Feld" : IsWindow((HWND)LOWORD(l)) ? "/Liste" : ""));
    else
        wsprintf(b, "%s%c:SYSCOMMAND(%X/%lX)", (LPSTR)(vb_buf[0] ? " " : ""), w, p, l);
    if (lstrlen(vb_buf) + lstrlen(b) < sizeof(vb_buf))
        lstrcat(vb_buf, b);
}
LRESULT CALLBACK __export VbSub(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_COMMAND)
        vb_add('K', m, w, l);
    return CallWindowProc((FARPROC)vb_old, h, m, w, l);
}
static int vb_all;
LRESULT CALLBACK __export VbProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (vb_all && (m == WM_SIZE || m == WM_MOVE || m == WM_WINDOWPOSCHANGED ||
                   m == WM_WINDOWPOSCHANGING || m == WM_NCCALCSIZE)) {
        char t[12];
        wsprintf(t, vb_buf[0] ? " %02X" : "%02X", m);
        if (lstrlen(vb_buf) + 4 < sizeof(vb_buf))
            lstrcat(vb_buf, t);
    }
    if (m == WM_COMMAND)
        vb_add('E', m, w, l);
    if (m == WM_SYSCOMMAND) {
        vb_add('E', m, w, l);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void vb_end(LPCSTR k) { lg_str(k, vb_buf[0] ? vb_buf : "-"); vb_buf[0] = 0; }
/* Lage des Kindes in der Arbeitsflaeche */
static void vb_pos(LPSTR k, HWND p, HWND q)
{
    RECT r;
    GetWindowRect(q, &r);
    ScreenToClient(p, (POINT FAR *)&r);
    lstrcat(k, ".Kind");
    lg_hex(k, MAKELONG(r.left, r.top));
}
static void t_vb(HINSTANCE hi)
{
    static WNDCLASS c;
    static const DWORD st[2] = { CBS_DROPDOWNLIST, CBS_DROPDOWN };
    HWND p;
    FARPROC f;
    int i;
    char k[24];
    c.lpfnWndProc = VbProc;
    c.hInstance = hi;
    c.lpszClassName = "RVb";
    RegisterClass(&c);
    lg_group("USER.Vb");
    p = CreateWindow("RVb", "v", WS_OVERLAPPEDWINDOW, 20, 20, 200, 160, NULL, NULL, hi, NULL);
    f = MakeProcInstance((FARPROC)VbSub, hi);
    for (i = 0; i < 2; i++) {
        vb_c = CreateWindow("COMBOBOX", "", WS_CHILD | WS_VSCROLL | st[i], 5, 5, 120, 80,
                            p, (HMENU)300, hi, NULL);
        SendMessage(vb_c, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"eins");
        SendMessage(vb_c, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"zwei");
        vb_old = (WNDPROC)SetWindowLong(vb_c, GWL_WNDPROC, (LONG)f);
        vb_buf[0] = 0;
        SendMessage(vb_c, WM_KEYDOWN, VK_DOWN, 1);
        wsprintf(k, "Combo%d.ab", i); vb_end(k);
        SendMessage(vb_c, WM_KEYDOWN, VK_END, 1);
        wsprintf(k, "Combo%d.ende", i); vb_end(k);
        if (!i) {
            SendMessage(vb_c, WM_CHAR, 'e', 1);
            vb_end("Combo0.e");
            SendMessage(vb_c, WM_CHAR, 'e', 1);
            vb_end("Combo0.e.gleich");
        }
        DestroyWindow(vb_c);
        vb_c = 0;
        vb_buf[0] = 0;
    }
    DefWindowProc(p, WM_SYSCHAR, 'f', 0x20000001L); vb_end("SysChar.f");
    DefWindowProc(p, WM_SYSCHAR, ' ', 0x20000001L); vb_end("SysChar.leer");
    DestroyWindow(p);
    FreeProcInstance(f);
    /* SetMenu nach dem Anlegen der Kindfenster (Formulare von VB) */
    for (i = 0; i < 2; i++) {
        HWND q;
        HMENU m = CreateMenu();
        static const LPSTR nm[2] = { "Weg", "Da" };
        AppendMenu(m, MF_STRING, 100, "Punkt");
        p = CreateWindow("RVb", "v", WS_OVERLAPPEDWINDOW | (i ? WS_VISIBLE : 0), 20, 20, 200, 160,
                         NULL, NULL, hi, NULL);
        q = CreateWindow("BUTTON", "q", WS_CHILD | WS_VISIBLE, 10, 30, 40, 20, p, (HMENU)7, hi, NULL);
        UpdateWindow(p);
        vb_buf[0] = 0;
        vb_all = 1;
        SetMenu(p, m);
        vb_all = 0;
        wsprintf(k, "SetMenu%s.an", nm[i]); vb_end(k);
        vb_pos(k, p, q);
        vb_all = 1;
        SetMenu(p, NULL);
        vb_all = 0;
        wsprintf(k, "SetMenu%s.ab", nm[i]); vb_end(k);
        vb_pos(k, p, q);
        DestroyWindow(p);
        DestroyMenu(m);
    }
}

/* Menue per Tastatur aus einem Fenster ohne Menue (Editor von Delphi 1.0):
   DefWindowProc schickt WM_SYSCOMMAND/SC_KEYMENU auch dann; das Programm
   reicht es an sein Hauptfenster weiter. Nur mitschreiben, kein Menue. */
LRESULT CALLBACK __export KeyMProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_SYSCOMMAND) {
        char b[48];
        wsprintf(b, " %c:SYSCOMMAND(%X,%lX)", wname(h), w, l);
        add(b);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void t_keym(HINSTANCE hi)
{
    static const struct { LPCSTR n; UINT m; WPARAM w; LPARAM l; } f[] = {
        { "Alt.x",       WM_SYSCHAR, 'x',       0x20000001L },
        { "Alt.leer",    WM_SYSCHAR, ' ',       0x20000001L },
        { "Alt.esc",     WM_SYSCHAR, 27,        0x20000001L },
        { "Alt.tab",     WM_SYSCHAR, 9,         0x20000001L },
        { "ohneAlt.x",   WM_SYSCHAR, 'x',       0x00000001L },
        { "F10.ab",      WM_SYSKEYDOWN, VK_F10, 0x00000001L },
        { "F10.auf",     WM_SYSKEYUP, VK_F10,   0xC0000001L },
        { "Alt.ab",      WM_SYSKEYDOWN, VK_MENU, 0x20000001L },
        { "Alt.auf",     WM_KEYUP, VK_MENU,     0xC0000001L },
        { "Alt.ab2",     WM_SYSKEYDOWN, VK_MENU, 0x20000001L },
        { "Alt.auf2",    WM_SYSKEYUP, VK_MENU,  0xC0000001L },
    };
    static const char wer[] = "OMK";
    HWND x[3];
    HMENU mb;
    static WNDCLASS c;
    char k[40];
    int i, j;
    c.lpfnWndProc = KeyMProc;
    c.hInstance = hi;
    c.lpszClassName = "R_KeyM";
    RegisterClass(&c);
    lg_group("USER.Taste");
    mb = CreateMenu();
    AppendMenu(mb, MF_STRING, 1, "&Datei");
    x[0] = CreateWindow("R_KeyM", "O", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 200, 100, 0, 0, hi, NULL);
    x[1] = CreateWindow("R_KeyM", "M", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 120, 200, 100, 0, mb, hi, NULL);
    x[2] = CreateWindow("R_KeyM", "K", WS_CHILD | WS_VISIBLE, 0, 0, 50, 20, x[0], 0, hi, NULL);
    for (j = 0; j < 3; j++) {
        SetFocus(x[j]);
        for (i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
            hw[0] = x[0]; hw[1] = x[1]; hw[2] = x[2];
            pump(); nseq = 0; seq[0] = 0;
            SendMessage(x[j], f[i].m, f[i].w, f[i].l);
            wsprintf(k, "%c.%s", wer[j], f[i].n);
            lg_raw(k, seq[0] ? seq + 1 : "-");
        }
    }
    DestroyWindow(x[1]);
    DestroyWindow(x[0]);
    hw[0] = hw[1] = hw[2] = 0;
}

/* Buchstaben im Menue: Eintraege ohne '&' hoeren auf den ersten Buchstaben
   (Delphi 1.0, Beispiel DDECLI: "File" ohne Unterstreichung, Alt+F) */
static char mbs[200];
static UINT mbk;                                /* Taste fuer das Klappmenue */
void __far keybd_event(UINT ax, UINT bx);
#pragma aux (regcall) keybd_event
LRESULT CALLBACK __export MBuchProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_TIMER && mbk) {                 /* das Menue ist offen */
        UINT k = mbk;
        mbk = 0;
        KillTimer(h, 1);
        keybd_event(LOBYTE(k), HIBYTE(k));
        keybd_event(0x8000 | LOBYTE(k), HIBYTE(k));
    }
    if (m == WM_COMMAND)
        wsprintf(mbs + lstrlen(mbs), " B%u", w);
    if (m == WM_MENUCHAR) {
        wsprintf(mbs + lstrlen(mbs), " Z%X/%X", w, LOWORD(l));
        return MAKELONG(0, 1);                  /* schliessen */
    }
    if (m == WM_MENUSELECT && LOWORD(l) != 0xFFFF && !(LOWORD(l) & MF_POPUP))
        wsprintf(mbs + lstrlen(mbs), " W%u", w);
    return DefWindowProc(h, m, w, l);
}
static void t_buch(HINSTANCE hi)
{
    static const char z[] = "deibgskx&";
    static const BYTE sc[] = { 0x20, 0x12, 0x17, 0x30, 0x22, 0x1F, 0x25, 0x2D };
    static WNDCLASS c;
    HMENU mb, pu;
    HWND h;
    char k[40];
    int i, j;
    c.lpfnWndProc = MBuchProc;
    c.hInstance = hi;
    c.lpszClassName = "R_MBuch";
    RegisterClass(&c);
    lg_group("USER.MenuBuchstabe");
    mb = CreateMenu();
    pu = CreatePopupMenu();
    for (j = 0; j < 2; j++) {
        HMENU q = j ? pu : mb;
        int b = j ? 20 : 0;
        AppendMenu(q, MF_STRING, b + 1, "&Datei");
        AppendMenu(q, MF_STRING, b + 2, "Extras");
        AppendMenu(q, MF_STRING, b + 3, "Info");
        AppendMenu(q, MF_STRING, b + 4, "B&ild");
        AppendMenu(q, MF_STRING, b + 5, "gross");
        AppendMenu(q, MF_STRING, b + 6, "  Spalte");
        AppendMenu(q, MF_STRING, b + 7, "&&Komma");
    }
    AppendMenu(mb, MF_POPUP, (UINT)pu, "&Popup");
    h = CreateWindow("R_MBuch", "M", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 500, 100, 0, mb, hi, NULL);
    SetFocus(h);
    pump();
    for (j = 0; j < 2; j++)
        for (i = 0; z[i]; i++) {
            mbs[0] = 0;
            if (j) {
                if (z[i] == '&')
                    break;
                mbk = (z[i] - 32) | (sc[i] << 8);
                SetTimer(h, 1, 200, NULL);
            }
            SendMessage(h, WM_SYSCOMMAND, SC_KEYMENU, j ? 'p' : z[i]);
            pump();
            wsprintf(k, "%s.%c", (LPSTR)(j ? "Klapp" : "Leiste"), z[i] == '&' ? 'U' : z[i]);
            lg_raw(k, mbs[0] ? mbs + 1 : "-");
        }
    DestroyWindow(h);
}

/* Menueleiste mit Alt und Pfeiltasten: ohne offenes Klappmenue wandert nur
   die Markierung; Esc im Klappmenue kehrt zur Leiste zurueck */
static const UINT __far mlk[] = {               /* Scancode << 8 | Taste */
    0x4D00 | VK_RIGHT, 0x5000 | VK_DOWN, 0x0100 | VK_ESCAPE, 0x4D00 | VK_RIGHT,
    0x4B00 | VK_LEFT, 0x4B00 | VK_LEFT, 0x1C00 | VK_RETURN, 0x4D00 | VK_RIGHT,
    0x0100 | VK_ESCAPE, 0x4800 | VK_UP, 0x0100 | VK_ESCAPE, 0x0100 | VK_ESCAPE, 0 };
static int mli;
LRESULT CALLBACK __export MLeistProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static const char __far na[] = "RDERLLNREUEE";
    if (m == WM_TIMER) {
        UINT k = mlk[mli];
        if (!k) {
            KillTimer(h, 1);
            return 0;
        }
        wsprintf(mbs + lstrlen(mbs), " %c:", na[mli++]);
        keybd_event(LOBYTE(k), HIBYTE(k));
        keybd_event(0x8000 | LOBYTE(k), HIBYTE(k));
        return 0;
    }
    if (m == WM_MENUSELECT) {
        if (LOWORD(l) == 0xFFFF)
            lstrcat(mbs, "x");
        else
            wsprintf(mbs + lstrlen(mbs), "%s%c", (LPSTR)(LOWORD(l) & MF_POPUP ? "P" : "W"),
                     LOWORD(l) & MF_POPUP ? '0' + GetMenuItemCount((HMENU)w) : '0' + (int)w);
    }
    if (m == WM_INITMENUPOPUP)
        lstrcat(mbs, "I");
    return DefWindowProc(h, m, w, l);
}
static void t_leist(HINSTANCE hi)
{
    static WNDCLASS c;
    HMENU mb;
    HWND h;
    int i, j;
    c.lpfnWndProc = MLeistProc;
    c.hInstance = hi;
    c.lpszClassName = "R_MLeist";
    RegisterClass(&c);
    lg_group("USER.MenuLeiste");
    mb = CreateMenu();
    for (i = 1; i < 4; i++) {                   /* P1 bis P3: 1 bis 3 Zeilen */
        HMENU pu = CreatePopupMenu();
        for (j = 0; j < i; j++)
            AppendMenu(pu, MF_STRING, i * 2 + j, "Eintrag");
        AppendMenu(mb, MF_POPUP, (UINT)pu, "&Menue");
    }
    h = CreateWindow("R_MLeist", "M", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 400, 100, 0, mb, hi, NULL);
    SetFocus(h);
    pump();
    mli = 0;
    mbs[0] = 0;
    SetTimer(h, 1, 150, NULL);
    SendMessage(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
    KillTimer(h, 1);
    pump();
    wsprintf(mbs + lstrlen(mbs), " Ende%d", mli);
    lg_raw("Tasten", mbs);
    DestroyWindow(h);
}

/* Fenster, die kleiner sind als ihr Rahmen: Arbeitsbereich nach
   WM_NCCALCSIZE, WM_SIZE und GetClientRect. Der Objektinspektor von
   Delphi 1.0 legt seine Liste mit 0 x 0 an und merkt sich daraus die
   Spaltenbreite. Ohne Rand ist die Bildlaufleiste in AT-DOS 16 statt 17
   Punkte breit, die Raender mit Titel sind anders - nicht gemessen */
static char nseqs[160];
LRESULT CALLBACK __export NullProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_SIZE && lstrlen(nseqs) < 120)
        wsprintf(nseqs + lstrlen(nseqs), " S%u:%d,%d", w, (int)LOWORD(l), (int)HIWORD(l));
    if (m == WM_NCCALCSIZE) {
        LRESULT r = DefWindowProc(h, m, w, l);
        RECT FAR *q = (RECT FAR *)l;
        if (lstrlen(nseqs) < 120)
            wsprintf(nseqs + lstrlen(nseqs), " N%d,%d,h%d", q->left, q->right, q->bottom - q->top);
        return r;
    }
    return DefWindowProc(h, m, w, l);
}
static void t_null(HINSTANCE hi)
{
    static const struct { LPCSTR n; DWORD st; } f[] = {
        { "leer",   0 },
        { "Rand",   WS_BORDER },
        { "RandSenk", WS_BORDER | WS_VSCROLL },
        { "beide",  WS_BORDER | WS_VSCROLL | WS_HSCROLL },
        { "Dick",   WS_THICKFRAME },
    };
    static const int g[] = { 0, 1, 10, 18, 40 };
    static WNDCLASS c;
    HWND p, x;
    RECT r;
    char k[40];
    int i, j;
    c.lpfnWndProc = NullProc;
    c.hInstance = hi;
    c.lpszClassName = "R_Null";
    RegisterClass(&c);
    lg_group("USER.Klein");
    p = CreateWindow("R_Null", "P", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 300, 200, 0, 0, hi, NULL);
    for (i = 0; i < sizeof(f) / sizeof(f[0]); i++)
        for (j = 0; j < sizeof(g) / sizeof(g[0]); j++) {
            nseqs[0] = 0;
            x = CreateWindow("R_Null", "K", WS_CHILD | WS_VISIBLE | f[i].st, 5, 5, g[j], g[j], p, 0, hi, NULL);
            GetClientRect(x, &r);
            wsprintf(nseqs + lstrlen(nseqs), " C%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
            wsprintf(k, "%s.%d", f[i].n, g[j]);
            lg_raw(k, nseqs + 1);
            nseqs[0] = 0;
            if (!j) {                           /* wachsen und schrumpfen */
                SetWindowPos(x, 0, 5, 5, 60, 60, SWP_NOZORDER);
                SetWindowPos(x, 0, 5, 5, 1, 1, SWP_NOZORDER);
                wsprintf(k, "%s.Pos", f[i].n);
                lg_raw(k, nseqs + 1);
            }
            DestroyWindow(x);
        }
    DestroyWindow(p);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND P;
    (void)hp; (void)cmd; (void)show;
    inst = hi;
    lg_open(hi, "R_MSG");
    lg_group("USER.Seq");
    SetCursorPos(2, 470);               /* Maus weit weg von allen Fenstern */
    wc.style = 0; wc.lpfnWndProc = LogProc; wc.cbClsExtra = 0;
    wc.cbWndExtra = 0; wc.hInstance = hi; wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = 0; wc.lpszClassName = "R_Log";
    RegisterClass(&wc);
    wc.style = CS_SAVEBITS; wc.lpszClassName = "R_Sb";
    RegisterClass(&wc);
    wc.style = 0;

    start();
    P = hw[0] = CreateWindow("R_Log", "Folge", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 300, 200, 0, 0, hi, NULL);
    stop("CreateWindow.P");

    start();
    hw[1] = CreateWindow("EDIT", "a", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                         10, 10, 100, 20, P, (HMENU)101, hi, NULL);
    hw[2] = CreateWindow("EDIT", "b", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                         10, 40, 100, 20, P, (HMENU)102, hi, NULL);
    hw[3] = CreateWindow("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | WS_VSCROLL,
                         150, 10, 100, 100, P, (HMENU)103, hi, NULL);
    hw[4] = GetWindow(hw[3], GW_CHILD);
    hw[5] = CreateWindow("BUTTON", "d", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                         150, 60, 60, 24, P, (HMENU)104, hi, NULL);
    stop("Kinder");
    lg_yes("Kinder.A", hw[1] != 0);
    lg_yes("Kinder.B", hw[2] != 0);
    lg_yes("Kinder.Combo", hw[3] != 0);
    lg_yes("Kinder.D", hw[5] != 0);
    lg_yes("Combo.Edit", hw[4] != 0 && GetDlgCtrlID(hw[4]) == 1001);
    old_a = sub(hw[1], MakeProcInstance((FARPROC)SubA, hi));
    old_b = sub(hw[2], MakeProcInstance((FARPROC)SubB, hi));
    old_c = sub(hw[3], MakeProcInstance((FARPROC)SubC, hi));
    if (hw[4])
        old_ce = sub(hw[4], MakeProcInstance((FARPROC)SubCE, hi));

    start(); SetFocus(hw[1]); stop("SetFocus.A");
    start(); SetFocus(hw[2]); stop("SetFocus.B");
    start(); SetFocus(hw[3]); stop("SetFocus.Combo");
    start(); SetFocus(hw[1]); stop("SetFocus.A.vonCombo");
    start(); SetFocus(0); stop("SetFocus.0");
    start(); SetFocus(hw[1]); stop("SetFocus.A.von0");
    /* Fokus waehrend WM_KILLFOCUS abfragen bzw. neu setzen */
    kf_mode = 1; start(); SetFocus(hw[2]); stop("SetFocus.B.GetFocusInKill");
    SetFocus(hw[1]);
    kf_mode = 2; kf_n = 0; start(); SetFocus(hw[2]); stop("SetFocus.B.nochmalInKill");
    lg_num("Seq.SetFocus.B.nochmalInKill.anzahl", kf_n);
    SetFocus(hw[1]);
    kf_mode = 3; kf_n = 0; start(); SetFocus(hw[2]); stop("SetFocus.B.PinKill");
    kf_mode = 0;
    SetFocus(hw[1]);

    start(); SetCapture(hw[1]); stop("SetCapture.A");
    start(); ReleaseCapture(); stop("ReleaseCapture.A");
    start(); SetCapture(hw[4]); stop("SetCapture.CE");
    start(); SetCapture(hw[2]); stop("SetCapture.B.vonCE");
    start(); ReleaseCapture(); stop("ReleaseCapture.B");

    /* Klick, wie ihn die Maus ausloest: Fokus auf B, dann A angeklickt */
    SetFocus(hw[2]);
    start();
    SendMessage(hw[1], WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    stop("Klick.A.down");
    start();
    SendMessage(hw[1], WM_LBUTTONUP, 0, MAKELONG(5, 5));
    stop("Klick.A.up");
    /* Excel-Fall: Feld des Kombinationsfelds hat den Fokus, Klick woanders */
    start();
    SendMessage(hw[4], WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    SendMessage(hw[4], WM_LBUTTONUP, 0, MAKELONG(5, 5));
    stop("Klick.CE");
    start();
    SendMessage(hw[2], WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(5, 5));
    SendMessage(hw[2], WM_LBUTTONUP, 0, MAKELONG(5, 5));
    stop("Klick.B.vonCE");
    start();
    SetWindowText(hw[3], "xyz");
    stop("SetWindowText.Combo");
    start();
    SendMessage(hw[3], CB_SHOWDROPDOWN, 1, 0);
    stop("ShowDropDown.1");
    start();
    SendMessage(hw[3], CB_SHOWDROPDOWN, 0, 0);
    stop("ShowDropDown.0");
    /* offene Liste, Feld hat den Fokus, dann Fokus woanders (Excel) */
    SetFocus(hw[3]);
    start();
    SendMessage(hw[3], CB_SHOWDROPDOWN, 1, 0);
    stop("ShowDropDown.1.Fokus");
    start(); SetFocus(hw[1]); stop("SetFocus.A.offen");
    lg_num("GetDroppedState", (int)SendMessage(hw[3], CB_GETDROPPEDSTATE, 0, 0));

    SetFocus(hw[1]);
    start(); EnableWindow(hw[1], FALSE); stop("EnableWindow.A.aus");
    start(); EnableWindow(hw[1], TRUE); stop("EnableWindow.A.an");

    start();
    hw[6] = CreateWindow("R_Log", "Zweites", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                         150, 150, 200, 120, 0, 0, hi, NULL);
    stop("CreateWindow.Q");
    start(); SetActiveWindow(P); stop("SetActiveWindow.P");
    start(); SetFocus(hw[6]); stop("SetFocus.Q");
    start(); DestroyWindow(hw[6]); hw[6] = 0; stop("DestroyWindow.Q");

    /* Lage aendern: MoveWindow/SetWindowPos am Hauptfenster und am Kind A
       (WM_WINDOWPOSCHANGING/-CHANGED, WM_NCCALCSIZE, WM_SIZE/WM_MOVE) */
    start(); MoveWindow(P, 110, 110, 300, 200, TRUE); stop("MoveWindow.P.lage");
    start(); MoveWindow(P, 110, 110, 300, 200, TRUE); stop("MoveWindow.P.gleich");
    start(); MoveWindow(P, 110, 110, 320, 210, TRUE); stop("MoveWindow.P.groesse");
    start(); SetWindowPos(P, 0, 0, 0, 300, 200, SWP_NOMOVE | SWP_NOZORDER);
    stop("SetWindowPos.P.groesse");
    start(); SetWindowPos(P, 0, 100, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    stop("SetWindowPos.P.lage");
    start(); SetWindowPos(P, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    stop("SetWindowPos.P.nichts");
    start(); SetWindowPos(P, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                          SWP_NOACTIVATE | 0x0020 /* SWP_FRAMECHANGED */);
    stop("SetWindowPos.P.rahmen");
    start(); MoveWindow(hw[1], 12, 10, 100, 20, TRUE); stop("MoveWindow.A.lage");
    start(); SetWindowPos(hw[1], 0, 0, 0, 104, 22, SWP_NOMOVE | SWP_NOZORDER);
    stop("SetWindowPos.A.groesse");
    start(); SetWindowPos(hw[1], (HWND)1, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    stop("SetWindowPos.A.unten");
    start(); SetWindowPos(hw[1], 0, 10, 10, 100, 20, SWP_NOZORDER | SWP_NOACTIVATE);
    stop("SetWindowPos.A.zurueck");
    /* Minimieren, Maximieren, Wiederherstellen per ShowWindow */
    start(); ShowWindow(P, SW_MINIMIZE); stop("ShowWindow.P.min");
    start(); ShowWindow(P, SW_RESTORE); stop("ShowWindow.P.restore1");
    start(); ShowWindow(P, SW_MAXIMIZE); stop("ShowWindow.P.max");
    start(); ShowWindow(P, SW_RESTORE); stop("ShowWindow.P.restore2");
    start(); SendMessage(P, WM_SYSCOMMAND, SC_MAXIMIZE, 0); stop("SysCommand.P.max");
    start(); SendMessage(P, WM_SYSCOMMAND, SC_RESTORE, 0); stop("SysCommand.P.restore");
    /* Verschieben und Groesse per Tastatur (wie mit der Maus: Ende mit
       SetWindowPos); die Tasten liegen schon in der Schlange */
    start();
    PostMessage(P, WM_KEYDOWN, VK_RIGHT, 0);
    PostMessage(P, WM_KEYDOWN, VK_RETURN, 0);
    SendMessage(P, WM_SYSCOMMAND, SC_MOVE, 0);
    stop("SysCommand.P.move");
    start();
    PostMessage(P, WM_KEYDOWN, VK_DOWN, 0);     /* Kante waehlen        */
    PostMessage(P, WM_KEYDOWN, VK_DOWN, 0);     /* 8 Pixel hoeher       */
    PostMessage(P, WM_KEYDOWN, VK_RETURN, 0);
    SendMessage(P, WM_SYSCOMMAND, SC_SIZE, 0);
    stop("SysCommand.P.size");
    SetFocus(P);
    {
        static char b[48];
        RECT r;
        GetWindowRect(P, &r);
        wsprintf(b, "%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
        lg_raw("Lage.P", b);
        GetWindowRect(hw[1], &r);
        wsprintf(b, "%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
        lg_raw("Lage.A", b);
    }

    SetFocus(hw[2]);
    start(); DestroyWindow(hw[2]); hw[2] = 0; stop("DestroyWindow.B.fokus");
    /* Felder anlegen: mehrzeilig mit Text, einzeilig ohne Text */
    start();
    hw[2] = CreateWindow("EDIT", "m", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE,
                         10, 40, 100, 40, P, (HMENU)105, hi, NULL);
    DestroyWindow(hw[2]);
    stop("CreateWindow.EDIT.mehrzeilig");
    start();
    hw[2] = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER,
                         10, 40, 100, 20, P, (HMENU)106, hi, NULL);
    DestroyWindow(hw[2]);
    hw[2] = 0;
    stop("CreateWindow.EDIT.leer");
    start(); DestroyWindow(P); stop("DestroyWindow.P");
    t_mdi(hi);
    t_mdimax(hi);
    t_unter(hi);
    t_expose(hi);
    t_posttot(hi);
    t_newbmp();
    t_nest(hi);
    t_access(hi);
    t_oben(hi);
    t_verst(hi);
    t_kweg(hi);
    t_ncact(hi);
    t_vb(hi);
    t_keym(hi);
    t_buch(hi);
    t_leist(hi);
    t_null(hi);
    lg_close();
    return 0;
}
