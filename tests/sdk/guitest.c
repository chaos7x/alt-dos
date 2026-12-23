/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Prueft Aussagen aus docs/GUI-REFERENZ.md an der laufenden Oberflaeche.
 * build.sh baut es nach build/guitest.exe; Start in AT-DOS mit
 * "GUI GUITEST.EXE" oder aus der Oberflaeche. Ergebnis in GUITEST.TXT im
 * aktuellen Verzeichnis, letzte Zeile "GUITEST: 0 Fehler". GUITEST /X
 * beendet danach die Oberflaeche. Kein Eingreifen noetig, die Dialoge
 * schliessen sich selbst.
 */
#define FAPI_LIB
#include "../../apps/fapi.h"
#include "../../apps/util.h"
#include "../../apps/atgui.h"
#include "../../include/guiproto.h"

static unsigned fehler, zahl;
static int prot;
static HWND haupt;
static char buf[6000];
static WORD n_create, n_paint, n_timer, n_user, n_size, dlgcmd, dlgparam;
static DWORD altproc;
static WORD vorgeschaltet;

static WORD laenge(const char *s) { WORD n = 0; while (s[n]) n++; return n; }
static int gleich(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static void aus(const char *s) { DosWrite(prot, s, laenge(s)); }
static void hex(DWORD v)
{
    static char t[9];
    unsigned i;
    for (i = 0; i < 8; i++, v <<= 4)
        t[i] = "0123456789ABCDEF"[(WORD)(v >> 28)];
    aus(t);
}
static void soll(const char *was, DWORD ist, DWORD s)
{
    zahl++;
    if (ist == s)
        return;
    fehler++;
    aus("FEHLER ");
    aus(was);
    aus(": ");
    hex(ist);
    aus(" statt ");
    hex(s);
    aus("\r\n");
}
#define JA(was, b)  soll(was, (b) != 0, 1)
#define NEIN(was, b)  soll(was, (b) != 0, 0)

static long hauptproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    switch (m) {
    case WM_CREATE: {
        CREATESTRUCT __far *c = (CREATESTRUCT __far *)lp;
        n_create++;
        soll("lpCreateParams", c->lpCreateParams, 0x12345678UL);
        soll("lpszName", c->lpszName[0], 'G');
        return 0;
    }
    case WM_PAINT:
        n_paint++;
        GuiBeginPaint(h, &ps);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_TIMER:
        n_timer++;
        return 0;
    case WM_SIZE:
        n_size++;
        return 0;
    case WM_USER + 1:
        n_user++;
        return (long)lp + wp;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static long neinproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_CREATE)
        return -1;
    return GuiDefWindowProc(h, m, wp, lp);
}
static long vorproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    vorgeschaltet++;
    return GuiCallWindowProc(altproc, h, m, wp, lp);
}
static void pumpe(WORD ms)
{
    MSG m;
    WORD t0 = DosQTicks();
    do {
        while (GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            GuiTranslateMessage(&m);
            GuiDispatchMessage(&m);
        }
        DosSleep(10);
    } while ((WORD)(DosQTicks() - t0) < ms / 10);
}

static void fenster(void)
{
    RECT r, w;
    POINT p;
    HWND h, k;
    soll("Klasse zweimal", GuiRegisterClass("GuiTest", hauptproc, 0, 0, 0, 0), 0);
    soll("CreateWindow: Klasse unbekannt",
         GuiCreateWindow(0, "GibtEsNicht", "", WS_POPUP, 0, 0, 9, 9, 0, 0, 0), 0);
    JA("Klasse nein", GuiRegisterClass("GuiNein", neinproc, 0, 0, 0, 0));
    soll("WM_CREATE -1", GuiCreateWindow(0, "GuiNein", "", WS_POPUP, 0, 0, 9, 9, 0, 0, 0), 0);
    JA("Klasse nein abmelden", GuiUnregisterClass("GuiNein"));
    soll("noch einmal", GuiUnregisterClass("GuiNein"), 0);
    soll("Klasse in Benutzung", GuiUnregisterClass("GuiTest"), 0);
    soll("WM_CREATE einmal", n_create, 1);
    JA("IsWindow", GuiIsWindow(haupt));
    NEIN("IsWindow falsch", GuiIsWindow(0x7FFF));
    JA("sichtbar", GuiIsWindowVisible(haupt));
    soll("ShowWindow: war sichtbar", GuiShowWindow(haupt, SW_HIDE) != 0, 1);
    soll("ShowWindow: war versteckt", GuiShowWindow(haupt, SW_SHOW), 0);
    n_size = 0;
    GuiMoveWindow(haupt, 40, 40, 400, 300, 1);
    GuiGetWindowRect(haupt, &w);
    soll("Lage", MAKELONG(w.left, w.top), MAKELONG(40, 40));
    soll("Breite", w.right - w.left, 400);
    soll("WM_SIZE", n_size, 1);
    GuiGetClientRect(haupt, &r);
    soll("Client links oben", MAKELONG(r.left, r.top), 0);
    JA("Client kleiner", r.right < 400 && r.bottom < 300);
    GuiSetWindowPos(haupt, 0, 0, 0, 380, 280, SWP_NOMOVE | SWP_NOZORDER);
    GuiGetWindowRect(haupt, &w);
    soll("SWP_NOMOVE", MAKELONG(w.left, w.right - w.left), MAKELONG(40, 380));
    p.x = p.y = 0;
    GuiClientToScreen(haupt, &p);
    JA("ClientToScreen", p.x > 40 && p.y > 40);
    GuiScreenToClient(haupt, &p);
    soll("ScreenToClient", MAKELONG(p.x, p.y), 0);
    GuiShowWindow(haupt, SW_SHOWMAXIMIZED);
    JA("Vollbild", GuiIsZoomed(haupt));
    GuiShowWindow(haupt, SW_MINIMIZE);
    JA("Symbol", GuiIsIconic(haupt));
    GuiOpenIcon(haupt);
    NEIN("OpenIcon", GuiIsIconic(haupt));
    GuiShowWindow(haupt, SW_RESTORE);

    soll("GetClassName", GuiGetClassName(haupt, buf, 64), 7);
    JA("GetClassName Text", gleich(buf, "GuiTest"));
    GuiSetWindowText(haupt, "Neuer Titel");
    soll("GetWindowText", GuiGetWindowText(haupt, buf, 100), 11);
    JA("GetWindowText Text", gleich(buf, "Neuer Titel"));
    soll("GetWindowText kurz", GuiGetWindowText(haupt, buf, 6), 5);
    JA("GetWindowText kurz Text", gleich(buf, "Neuer"));

    soll("WindowLong neu", GuiSetWindowLong(haupt, 0, 0x11223344UL), 0);
    soll("WindowLong alt", GuiSetWindowLong(haupt, 0, 5), 0x11223344UL);
    soll("WindowWord 62", GuiSetWindowWord(haupt, 62, 77), 0);
    soll("WindowWord 62 lesen", GuiGetWindowWord(haupt, 62), 77);
    soll("WindowLong 62", GuiGetWindowLong(haupt, 62), 0);
    JA("GWL_STYLE", GuiGetWindowLong(haupt, GWL_STYLE) & WS_THICKFRAME);

    GuiCreateChild("BUTTON", "Knopf", WS_CHILD | WS_VISIBLE, 5, 5, 60, 20, haupt, 300);
    h = GuiGetDlgItem(haupt, 300);
    JA("CreateChild", h);
    soll("GetDlgItem unbekannt", GuiGetDlgItem(haupt, 999), 0);
    soll("GetParent", GuiGetParent(h), haupt);
    soll("GetWindow Kind", GuiGetWindow(haupt, GW_CHILD), h);
    soll("GWW_ID", GuiGetWindowWord(h, GWW_ID), 300);
    soll("GWW_HWNDPARENT", GuiGetWindowWord(h, GWW_HWNDPARENT), haupt);
    soll("EnableWindow 0: war frei", GuiEnableWindow(h, 0), 0);
    NEIN("IsWindowEnabled", GuiIsWindowEnabled(h));
    JA("EnableWindow 1: war gesperrt", GuiEnableWindow(h, 1));
    GuiSetFocus(h);
    soll("GetFocus", GuiGetFocus(), h);
    soll("SetFocus alt", GuiSetFocus(haupt), h);
    soll("GetActiveWindow", GuiGetActiveWindow(), haupt);
    GuiShowWindow(haupt, SW_HIDE);
    NEIN("Kind unsichtbar mit Eltern", GuiIsWindowVisible(h));
    GuiShowWindow(haupt, SW_SHOW);
    k = GuiGetWindow(0, GW_CHILD);
    JA("oberstes Hauptfenster", k);
    JA("Destroy", GuiDestroyWindow(h));
    NEIN("Destroy zweimal", GuiDestroyWindow(h));
}

static void nachrichten(void)
{
    MSG m;
    WORD i, t0;
    HWND feld;
    pumpe(100);
    soll("Peek leer", GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE), 0);
    soll("SendMessage", GuiSendMessage(haupt, WM_USER + 1, 5, 0x10000UL), 0x10005UL);
    i = n_user;
    soll("PostMessage", GuiPostMessage(haupt, WM_USER + 1, 0, 0), 1);
    GuiFlush();
    soll("Post wartet", n_user, i);
    JA("Peek bleibt", GuiPeekMessage(&m, 0, WM_USER + 1, WM_USER + 1, PM_NOREMOVE));
    pumpe(50);
    soll("Post angekommen", n_user, i + 1);
    GuiPostMessage(0x7FFF, WM_USER + 1, 0, 0);          /* ohne Wirkung   */
    GuiPostQuitMessage(7);
    JA("Peek: WM_QUIT ist 1", GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE));
    soll("WM_QUIT", m.message, WM_QUIT);
    soll("Kode", m.wParam, 7);
    GuiPostQuitMessage(9);
    soll("GuiRun", GuiRun(), 9);

    soll("SetTimer", GuiSetTimer(haupt, 5, 100), 5);
    n_timer = 0;
    pumpe(1000);
    JA("Zeitgeber etwa 10", n_timer >= 6 && n_timer <= 11);
    JA("KillTimer", GuiKillTimer(haupt, 5));
    soll("KillTimer zweimal", GuiKillTimer(haupt, 5), 0);

    n_paint = 0;
    GuiInvalidateRect(haupt, 0, 1);
    GuiUpdateWindow(haupt);
    GuiFlush();
    soll("UpdateWindow: sofort", n_paint, 1);

    /* Prozedur vor ein Steuerelement haengen */
    feld = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE |
                           ES_AUTOVSCROLL | WS_VSCROLL, 5, 30, 200, 60, haupt, 301, 0);
    altproc = GuiSetWindowLong(feld, GWL_WNDPROC, (long)GuiProc(vorproc));
    JA("alte Prozedur", altproc);
    GuiSetWindowText(feld, "abc");
    soll("davor: Text", GuiGetWindowText(feld, buf, 20), 3);
    JA("davor: Aufrufe", vorgeschaltet >= 2);
    GuiSetWindowLong(feld, GWL_WNDPROC, altproc);

    /* lange Texte: einzeln geschickt, das Buendel davor bleibt heil */
    for (i = 0; i < 5000; i++)
        buf[i] = (char)(i % 50 == 48 ? '\r' : i % 50 == 49 ? '\n' : 'a' + i % 26);
    buf[5000] = 0;
    GuiSetWindowText(haupt, "vor dem langen Text");
    GuiSetWindowText(feld, buf);
    soll("5000 Zeichen", GuiGetWindowTextLength(feld), 5000);
    soll("GetWindowText hoechstens 2047", GuiGetWindowText(feld, buf, 5000), 2047);
    soll("TextPart ab 4990", GuiGetTextPart(feld, 4990, buf, 100), 10);
    soll("TextPart Inhalt", (BYTE)buf[0], 'a' + 4990 % 26);
    soll("TextPart Ende", GuiGetTextPart(feld, 5000, buf, 100), 0);
    GuiGetWindowText(haupt, buf, 100);
    JA("Titel davor kam an", gleich(buf, "vor dem langen Text"));
    /* mehrere mittlere Texte: zusammen mehr als ein Buendel */
    for (i = 0; i < 1000; i++)
        buf[i] = 'x';
    buf[1000] = 0;
    for (t0 = 0; t0 < 6; t0++) {
        buf[0] = (char)('0' + t0);
        GuiSetWindowText(feld, buf);
        GuiSetWindowText(haupt, "danach");
    }
    GuiGetWindowText(feld, buf, 100);
    soll("sechs Texte zu 1000", (BYTE)buf[0], '5');
    GuiDestroyWindow(feld);
}

static void zeichnen(void)
{
    TEXTMETRIC tm;
    LOGFONT lf;
    RECT r;
    short breite[3];
    HDC dc = GuiGetDC(haupt), m;
    HBITMAP b;
    HGDIOBJ o, p;
    DWORD e;
    WORD i;
    JA("GetDC", dc);
    GuiGetTextMetrics(dc, &tm);
    JA("Schrifthoehe", tm.tmHeight > 5 && tm.tmHeight < 40);
    e = GuiGetTextExtent(dc, "WWW", -1);
    soll("TextExtent Hoehe", HIWORD(e), tm.tmHeight);
    soll("TextExtent leer", GuiGetTextExtent(dc, "", 0), 0);
    GuiGetCharWidth(dc, 'W', 'Y', breite);
    JA("GetCharWidth", breite[0] > 0 && LOWORD(e) >= 3 * breite[0]);
    r.left = r.top = 0;
    r.right = 100;
    r.bottom = 10;
    i = GuiDrawText(dc, "eins\nzwei", -1, &r, DT_CALCRECT);
    soll("DrawText misst", r.bottom, i);
    JA("zwei Zeilen", i >= 2 * tm.tmHeight);
    p = GuiCreatePen(PS_SOLID, 1, RGB(255, 0, 0));
    JA("CreatePen", p);
    o = GuiSelectObject(dc, p);
    soll("Vorgabe schwarzer Stift", o, GuiGetStockObject(BLACK_PEN));
    soll("SelectObject alt", GuiSelectObject(dc, o), p);
    soll("SelectObject falsch", GuiSelectObject(dc, 0x7FFF), 0);
    GuiDeleteObject(p);
    soll("geloeschter Stift", GuiSelectObject(dc, p), 0);
    soll("Vorgabe weisser Pinsel", GuiSelectObject(dc, GuiGetStockObject(NULL_BRUSH)),
         GuiGetStockObject(WHITE_BRUSH));
    for (i = 0; i < sizeof(lf); i++)
        ((char *)&lf)[i] = 0;
    lf.lfHeight = -32;
    lf.lfWeight = FW_BOLD;
    for (i = 0; i < 6; i++)
        lf.lfFaceName[i] = "Arial"[i];
    p = GuiCreateFontIndirect(&lf);
    o = GuiSelectObject(dc, p);
    GuiGetTextMetrics(dc, &tm);
    JA("grosse Schrift", tm.tmHeight >= 28 && tm.tmHeight <= 44);
    GuiSelectObjectB(dc, o);
    GuiDeleteObject(p);
    m = GuiCreateCompatibleDC(dc);
    b = GuiCreateCompatibleBitmap(dc, 50, 50);
    JA("Bitmap", m && b);
    o = GuiSelectObject(m, b);
    JA("Bitmap waehlen", o);
    soll("Bitmap nur im Speicher-DC", GuiSelectObject(dc, b), 0);
    GuiSelectObjectB(m, o);
    GuiDeleteDC(m);
    GuiDeleteObject(b);
    soll("HORZRES", GuiGetDeviceCaps(dc, HORZRES), GuiGetSystemMetrics(SM_CXSCREEN));
    soll("LOGPIXELSX", GuiGetDeviceCaps(dc, LOGPIXELSX), 96);
    soll("Mass unbekannt", GuiGetSystemMetrics(200), 0);
    GuiReleaseDC(haupt, dc);
    JA("Symbol eingebaut", GuiLoadIcon(IDI_APPLICATION));
    soll("Symbole: keine Datei", GuiExtractIcon("FEHLT.XYZ", 0), 0);
    JA("Symbole zaehlen", GuiExtractIcon("CALC.EXE", 0xFFFF) >= 1);
    JA("Zeiger", GuiLoadCursor(IDC_WAIT));
}

static void leisten_menues(void)
{
    HMENU m = GuiCreateMenu(), d = GuiCreatePopupMenu();
    GuiSetScrollRange(haupt, SB_VERT, 0, 100, 1);
    soll("ScrollPos alt", GuiSetScrollPos(haupt, SB_VERT, 40, 1), 0);
    soll("ScrollPos", GuiGetScrollPos(haupt, SB_VERT), 40);
    GuiSetScrollPos(haupt, SB_VERT, 200, 1);
    soll("ScrollPos begrenzt", GuiGetScrollPos(haupt, SB_VERT), 100);
    GuiSetScrollRange(haupt, SB_VERT, 50, 10, 1);
    GuiSetScrollPos(haupt, SB_VERT, 70, 1);
    soll("Bereich falsch herum: bleibt", GuiGetScrollPos(haupt, SB_VERT), 70);
    JA("Leiste da", GuiGetWindowLong(haupt, GWL_STYLE) & WS_VSCROLL);
    GuiSetScrollRange(haupt, SB_VERT, 0, 0, 1);
    GuiFlush();
    NEIN("Leiste weg", GuiGetWindowLong(haupt, GWL_STYLE) & WS_VSCROLL);

    GuiAppendMenu(d, MF_STRING, 10, "&Eins");
    GuiAppendMenu(d, MF_STRING, 12, "&Drei");
    GuiInsertMenu(d, 12, MF_STRING, 11, "&Zwei");
    GuiInsertMenu(d, 0, MF_BYPOSITION | MF_SEPARATOR, 0, 0);
    soll("Punkte", GuiGetMenuItemCount(d), 4);
    GuiDeleteMenu(d, 0, MF_BYPOSITION);
    GuiDeleteMenu(d, 11, MF_BYCOMMAND);
    soll("Punkte geloescht", GuiGetMenuItemCount(d), 2);
    soll("Punkte falsch", (WORD)GuiGetMenuItemCount(0x7FFF), 0xFFFF);
    GuiAppendMenu(m, MF_POPUP, d, "&Datei");
    GuiSetMenu(haupt, m);
    soll("GetMenu", GuiGetMenu(haupt), m);
    soll("GetSubMenu", GuiGetSubMenu(m, 0), d);
    soll("GetSubMenu keins", GuiGetSubMenu(d, 0), 0);
}

static long dlgproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_INITDIALOG) {
        dlgparam = (WORD)lp;
        GuiSetDlgItemText(h, 100, "Feldtext");
        soll("DlgItemText", GuiGetDlgItemText(h, 100, buf, 50), 8);
        GuiCheckDlgButton(h, 101, 1);
        soll("Kaestchen", GuiIsDlgButtonChecked(h, 101), 1);
        GuiCheckDlgButton(h, 101, 0);
        soll("Kaestchen leer", GuiIsDlgButtonChecked(h, 101), 0);
        GuiSendMessageStr(GuiGetDlgItem(h, 102), LB_ADDSTRING, 0, "zwei");
        GuiSendMessageStr(GuiGetDlgItem(h, 102), LB_ADDSTRING, 0, "eins");
        soll("Liste", GuiSendDlgItemMessage(h, 102, LB_GETCOUNT, 0, 0), 2);
        soll("Liste: keiner", (WORD)GuiSendDlgItemMessage(h, 102, LB_GETCURSEL, 0, 0), 0xFFFF);
        GuiSendMessageBuf(GuiGetDlgItem(h, 102), LB_GETTEXT, 0, buf, 20, 1);
        JA("Liste sortiert", gleich(buf, "eins"));
        GuiPostMessage(h, WM_CLOSE, 0, 0);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) {
        dlgcmd++;
        GuiEndDialog(h, 55);
        return 1;
    }
    return 0;
}
static void dialog(void)
{
    static BYTE v[400];
    struct dlgb d;
    DlgBegin(&d, v, sizeof(v), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 20, 160, 100, "Test");
    DlgItem(&d, 8, 8, 100, 12, 100, WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 24, 100, 12, 101, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "Kasten");
    DlgItem(&d, 8, 40, 100, 40, 102, LBS_STANDARD | WS_TABSTOP, "LISTBOX", "");
    soll("Dialog", GuiDialogBox(v, d.n, haupt, dlgproc, 4711), 55);
    soll("WM_CLOSE wird IDCANCEL", dlgcmd, 1);
    soll("Dialogparameter", dlgparam, 4711);
    d.max = 0;
    DlgBegin(&d, v, 20, WS_POPUP, 0, 0, 10, 10, "viel zu langer Titel");
    soll("Vorlage voll: n = max", d.n, 20);
}

static void ablage_ini(void)
{
    WORD f, i;
    JA("Oeffnen", GuiOpenClipboard(haupt));
    JA("Leeren", GuiEmptyClipboard());
    soll("Besitzer", GuiGetClipboardOwner(), haupt);
    JA("Ablegen", GuiSetClipboardData(CF_TEXT, "Gr\xFC\xDF" "e", 5));
    JA("Schliessen", GuiCloseClipboard());
    JA("da", GuiIsClipboardFormatAvailable(CF_TEXT));
    JA("auch OEM", GuiIsClipboardFormatAvailable(CF_OEMTEXT));
    NEIN("kein Bitmap", GuiIsClipboardFormatAvailable(CF_BITMAP));
    JA("Oeffnen 2", GuiOpenClipboard(haupt));
    soll("Groesse mit Null", GuiGetClipboardSize(CF_TEXT), 6);
    soll("OEM lesen", GuiGetClipboardData(CF_OEMTEXT, 0, buf, 100), 6);
    soll("OEM ue", (BYTE)buf[2], 0x81);
    soll("ab 3", GuiGetClipboardData(CF_TEXT, 3, buf, 100), 3);
    soll("ab Ende", GuiGetClipboardData(CF_TEXT, 6, buf, 100), 0);
    soll("anderes Format", GuiGetClipboardData(CF_DIB, 0, buf, 100), 0);
    GuiEmptyClipboard();
    GuiCloseClipboard();
    f = GuiRegisterClipboardFormat("GuiTest Format");
    JA("eigenes Format", f >= 0xC000);
    soll("gleicher Name", GuiRegisterClipboardFormat("GuiTest Format"), f);

    JA("INI schreiben", GuiWriteProfile("GUITEST.INI", "Teil", "Zahl", "0x1F"));
    JA("INI schreiben 2", GuiWriteProfile("GUITEST.INI", "Teil", "Text", "Wert"));
    soll("INI lesen", GuiGetProfile("GUITEST.INI", "Teil", "Text", "", buf, 50), 4);
    soll("INI Vorgabe", GuiGetProfile("GUITEST.INI", "Teil", "Fehlt", "abc", buf, 50), 3);
    soll("INI Zahl", GuiGetProfileInt("GUITEST.INI", "Teil", "Zahl", 0), 0x1F);
    soll("INI Zahl fehlt", GuiGetProfileInt("GUITEST.INI", "Teil", "Fehlt", 3), 3);
    GuiGetProfile("GUITEST.INI", "Teil", 0, "", buf, 50);
    JA("INI Namen", gleich(buf, "Zahl") && gleich(buf + 5, "Text") && !buf[10]);
    GuiWriteProfile("GUITEST.INI", "Teil", "Text", 0);
    soll("INI geloescht", GuiGetProfile("GUITEST.INI", "Teil", "Text", "", buf, 50), 0);
    f = GuiGetWindowsDirectory(buf, 100);
    JA("Verzeichnis", f == laenge(buf) && buf[1] == ':');
    buf[f++] = '\\';
    for (i = 0; (buf[f + i] = "GUITEST.INI"[i]) != 0; i++)
        ;
    soll("INI liegt dort", DosDelete(buf), 0);

    soll("Registry fehlt", GuiRegGetDword("HKEY_LOCAL_MACHINE\\Software\\GuiTest", "x", 9), 9);
    soll("Registry schreiben",
         GuiRegSetDword("HKEY_LOCAL_MACHINE\\Software\\GuiTest", "x", 123456UL), 0);
    soll("Registry lesen",
         GuiRegGetDword("HKEY_LOCAL_MACHINE\\Software\\GuiTest", "x", 9), 123456UL);
    JA("Registry falscher Pfad", GuiRegSetDword("Software\\GuiTest", "x", 1));

    soll("WinExec fehlt", GuiWinExec("GIBTSNI.EXE", SW_SHOW) < 32, 1);
    soll("Hotkey", GuiSetHotKey(haupt, 1, 0x200 | VK_F8), 1);
    soll("Hotkey weg", GuiSetHotKey(haupt, 1, 0), 1);
    soll("SysParam unbekannt", GuiSysParam(0x77, 0, 0, 0, 0), 0);
    soll("Klang fehlt", GuiPlaySound("FEHLT.WAV", SND_ASYNC | SND_NODEFAULT), 0);
    JA("MCI-Fehler", (f = (WORD)GuiMciSend("quatsch mit sosse", buf, 100)) != 0);
    JA("MCI-Fehlertext", GuiMciError(f, buf, 100) && buf[0]);
    soll("MCI-Fehler unbekannt", GuiMciError(9999, buf, 100), 0);
    soll("Drucker fehlt", GuiCreateDC("GIBTSNI", "Kein Drucker", "LPT1:"), 0);
}

static void taskliste(void)
{
    static struct gtask g;
    WORD i, ich = 0xFFFF;
    for (i = 0; GuiTaskInfo(i, &g); i++)
        if (g.used && gleich(g.name, "GUITEST"))
            ich = i;
    soll("Plaetze", i, 12);
    JA("in der Taskliste", ich != 0xFFFF);
    soll("EndTask leer", GuiEndTask(99, 0), 0);
}

void main(void)
{
    static char a[FAPI_ARGLEN];
    char o[3];
    WORD i;
    DosGetArgs(a);
    if (!GuiInit("GUITEST")) {
        puts("GUITEST l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    prot = DosCreate("GUITEST.TXT");
    GuiOemToAnsi("\x84\xC4", o);
    soll("OemToAnsi", (BYTE)o[0], 0xE4);
    soll("OemToAnsi Rahmen", (BYTE)o[1], '?');
    GuiAnsiToOem(o, o);
    soll("AnsiToOem", (BYTE)o[0], 0x84);
    JA("RegisterClass", GuiRegisterClass("GuiTest", hauptproc, 0,
                                         GuiGetStockObject(WHITE_BRUSH), 0, 64));
    haupt = GuiCreateWindow(0, "GuiTest", "GUITEST", WS_OVERLAPPEDWINDOW, 20, 20, 300, 200,
                            0, 0, 0x12345678UL);
    GuiShowWindow(haupt, SW_SHOWNORMAL);
    aus("Fenster\r\n");      fenster();
    aus("Nachrichten\r\n");  nachrichten();
    aus("Zeichnen\r\n");     zeichnen();
    aus("Leisten\r\n");      leisten_menues();
    aus("Dialog\r\n");       dialog();
    aus("Ablage, INI\r\n");  ablage_ini();
    aus("Taskliste\r\n");    taskliste();
    aus("GUITEST: ");
    for (i = 10000; i > 1 && zahl < i; i /= 10)
        ;
    for (; i; i /= 10) {
        o[0] = (char)('0' + zahl / i % 10);
        o[1] = 0;
        aus(o);
    }
    aus(" Pruefungen, ");
    o[0] = (char)('0' + (fehler > 9 ? 9 : fehler));
    o[1] = 0;
    aus(o);
    aus(fehler > 9 ? "+ Fehler\r\n" : " Fehler\r\n");
    DosClose(prot);
    GuiDestroyWindow(haupt);
    for (i = 0; a[i]; i++)
        if (a[i] == '/' && (a[i + 1] & 0xDF) == 'X')
            GuiExitWindows();
    GuiTerm();
    DosExit(fehler != 0);
}
