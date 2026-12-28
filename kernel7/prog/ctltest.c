/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - CTLTEST: Pruefprogramm fuer die Fenster der FAPI32 (gui/)
 *
 * Rahmen mit Menue und Fenstern darin, ein Dialog mit allen Bedienelementen, ein
 * Thread, der eine Liste fuellt. Was geschieht, steht in der Statuszeile und als
 * "CTLTEST ..." auf dem Debugport (guitest.py). */
#include "atgui.h"
#include "nk.h"

static HWND frame, client, status;
static HMENU bar, winmenu;
#define ID_NEW 101
#define ID_DLG 102
#define ID_MSG 103
#define ID_THR 104
#define ID_END 105
#define ID_CHK 106
#define ID_CAS 110
#define ID_TV  111
#define ID_TH  112
#define ID_ARR 113
#define FIRST  5000

static char *num(char *d, int v)
{
    char t[12];
    int n = 0;
    if (v < 0) {
        *d++ = '-';
        v = -v;
    }
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n)
        *d++ = t[--n];
    *d = 0;
    return d;
}
static void say(const char *s, int v)
{
    char b[120], *d = b;
    while (*s && d < b + 90)
        *d++ = *s++;
    *d++ = ' ';
    num(d, v);
    GuiSetWindowText(status, b);
}
static long child(HWND h, WORD m, WORD wp, DWORD lp)
{
    HWND l = (HWND)GuiGetWindowLong(h, 0);
    char b[60];
    int i;
    switch (m) {
    case WM_CREATE:
        l = GuiCreateWindow(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY |
                            LBS_EXTENDEDSEL | LBS_NOINTEGRALHEIGHT | WS_BORDER, 0, 0, 0, 0, h, 1, 0);
        GuiSetWindowLong(h, 0, (long)l);
        for (i = 0; i < 100; i++) {
            char *d = b;
            const char *s = "Eintrag ";
            while (*s) *d++ = *s++;
            num(d, i + 1);
            GuiSendMessageStr(l, LB_ADDSTRING, 0, b);
        }
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED)
            GuiMoveWindow(l, -1, -1, LOWORD(lp) + 2, HIWORD(lp) + 2, 1);
        break;
    case WM_SETFOCUS:
        GuiSetFocus(l);
        return 0;
    case WM_COMMAND:
        if (HIWORD(lp) == LBN_SELCHANGE)
            say("Auswahl", (int)GuiSendMessage(l, LB_GETSELCOUNT, 0, 0));
        if (HIWORD(lp) == LBN_DBLCLK)
            say("Doppelklick", (int)GuiSendMessage(l, LB_GETCARETINDEX, 0, 0));
        return 0;
    }
    return GuiDefMDIChildProc(h, m, wp, lp);
}
static long dlg(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const char *const f[] = { "Rot", "Gelb", "Gr\x81n", "Blau", "Wei\xE1", "Schwarz" };
    unsigned i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 6; i++) {
            GuiSendDlgItemMessage(h, 20, LB_ADDSTRING, 0, (DWORD)(uintptr_t)f[i]);
            GuiSendDlgItemMessage(h, 21, CB_ADDSTRING, 0, (DWORD)(uintptr_t)f[i]);
            GuiSendDlgItemMessage(h, 22, CB_ADDSTRING, 0, (DWORD)(uintptr_t)f[i]);
        }
        GuiSendDlgItemMessage(h, 21, CB_SETCURSEL, 1, 0);
        GuiSendDlgItemMessage(h, 22, CB_SETCURSEL, 2, 0);
        GuiCheckDlgButton(h, 12, 1);
        GuiSetDlgItemText(h, 10, "Hallo Welt");
        GuiSetScrollRange(GuiGetDlgItem(h, 23), SB_CTL, 0, 50, 0);
        return 1;
    }
    if (m == WM_HSCROLL) {
        HWND s = GuiGetDlgItem(h, 23);
        int p = GuiGetScrollPos(s, SB_CTL);
        p = wp == SB_LINEUP ? p - 1 : wp == SB_LINEDOWN ? p + 1 : wp == SB_PAGEUP ? p - 10 : wp == SB_PAGEDOWN
            ? p + 10 : wp == SB_THUMBTRACK ? LOWORD(lp) : p;
        GuiSetScrollPos(s, SB_CTL, p, 1);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        char b[80];
        GuiGetDlgItemText(h, 10, b, 80);
        if (wp == IDOK)
            GuiSetWindowText(status, b);
        GuiEndDialog(h, (int)wp);
        return 1;
    }
    return 0;
}
static void dialog(void)
{
    static BYTE buf[1200];
    struct dlgb d;
    DlgBegin(&d, buf, sizeof buf, WS_POPUP | WS_CAPTION, 0, 0, 210, 130, "Bedienelemente");
    DlgItem(&d, 6, 8, 30, 8, 0xFFFF, WS_VISIBLE, "STATIC", "&Name:");
    DlgItem(&d, 40, 6, 90, 12, 10, WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, "EDIT", "");
    DlgItem(&d, 6, 22, 80, 40, 0xFFFF, WS_VISIBLE | BS_GROUPBOX, "BUTTON", "Gruppe");
    DlgItem(&d, 12, 32, 60, 10, 12, WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON, "BUTTON", "&Eins");
    DlgItem(&d, 12, 46, 60, 10, 13, WS_VISIBLE | BS_AUTORADIOBUTTON, "BUTTON", "&Zwei");
    DlgItem(&d, 6, 66, 80, 10, 14, WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTOCHECKBOX, "BUTTON", "&H\x84kchen");
    DlgItem(&d, 92, 24, 50, 48, 20, WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_SORT, "LISTBOX", "");
    DlgItem(&d, 6, 82, 60, 60, 21, WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, "COMBOBOX", "");
    DlgItem(&d, 74, 82, 60, 60, 22, WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWN | WS_VSCROLL, "COMBOBOX", "");
    DlgItem(&d, 6, 102, 130, 9, 23, WS_VISIBLE | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 158, 6, 46, 14, IDOK, WS_VISIBLE | WS_TABSTOP | WS_GROUP | BS_DEFPUSHBUTTON, "BUTTON", "OK");
    DlgItem(&d, 158, 24, 46, 14, IDCANCEL, WS_VISIBLE | WS_TABSTOP, "BUTTON", "Abbrechen");
    DlgItem(&d, 158, 42, 46, 14, 30, WS_VISIBLE | WS_TABSTOP | WS_DISABLED, "BUTTON", "&Gesperrt");
    GuiDialogBox(buf, d.n, frame, dlg, 0);
}
static void worker(void *p)
{
    int i;
    (void)p;
    for (i = 1; i <= 20; i++) {
        GuiLeave();
        DosSleep(50);
        GuiEnter();
        say("Thread", i);
    }
}
static void neu(void)
{
    static int n;
    char b[40] = "Fenster ";
    num(b + 8, ++n);
    GuiMDICreate(client, "Kind", b, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, 0, 0);
}
static long proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    RECT r;
    switch (m) {
    case WM_CREATE:
        client = GuiCreateMDIClient(h, winmenu, FIRST, 1);
        status = GuiCreateWindow(0, "STATIC", "Bereit", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, h, 2, 0);
        return 0;
    case WM_SIZE:
        GuiGetClientRect(h, &r);
        GuiMoveWindow(client, 0, 0, r.right, r.bottom - 18, 1);
        GuiMoveWindow(status, 0, r.bottom - 18, r.right, 18, 1);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_NEW: neu(); return 0;
        case ID_DLG: dialog(); return 0;
        case ID_MSG:
            say("Antwort", GuiMessageBox(h, "Soll das so bleiben?\nEine zweite Zeile, die etwas l\x84nger ist.",
                                         "Pr\x81" "fprogramm", MB_YESNOCANCEL | MB_ICONQUESTION));
            return 0;
        case ID_THR: GuiThread(worker, 0, 0); return 0;
        case ID_CHK:
            GuiCheckMenuItem(bar, ID_CHK, GuiGetMenuState(bar, ID_CHK, 0) & MF_CHECKED ? 0 : MF_CHECKED);
            return 0;
        case ID_END: GuiSendMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_CAS: GuiSendMessage(client, WM_MDICASCADE, 0, 0); return 0;
        case ID_TV:  GuiSendMessage(client, WM_MDITILE, MDITILE_VERTICAL, 0); return 0;
        case ID_TH:  GuiSendMessage(client, WM_MDITILE, MDITILE_HORIZONTAL, 0); return 0;
        case ID_ARR: GuiSendMessage(client, WM_MDIICONARRANGE, 0, 0); return 0;
        }
        break;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefFrameProc(h, client, m, wp, lp);
}
int main(void)
{
    static const struct gui_accel acc[] = { { GA_VIRTKEY, 0, VK_F2, ID_DLG }, { GA_VIRTKEY | GA_CTRL, 0, 'N', ID_NEW },
                                            { GA_VIRTKEY | GA_SHIFT | 0x80, 0, VK_F5, ID_CAS } };
    HMENU m;
    MSG g;
    GuiInit("CTLTEST");
    GuiRegisterClass("Rahmen", proc, 0, COLOR_BTNFACE + 1, 0, 0);
    GuiRegisterClass("Kind", child, 0, COLOR_WINDOW + 1, 0, 8);
    bar = GuiCreateMenu();
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, 0, ID_NEW, "&Neues Fenster\tStrg+N");
    GuiAppendMenu(m, 0, ID_DLG, "&Dialog...\tF2");
    GuiAppendMenu(m, 0, ID_MSG, "&Meldung...");
    GuiAppendMenu(m, 0, ID_THR, "&Thread");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, 0, ID_CHK, "&H\x84kchen");
    GuiAppendMenu(m, MF_GRAYED, 999, "&Gesperrt");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, 0, ID_END, "&Beenden");
    GuiAppendMenu(bar, MF_POPUP, m, "&Datei");
    winmenu = GuiCreatePopupMenu();
    GuiAppendMenu(winmenu, 0, ID_CAS, "\x9A" "berla&ppend\tUmschalt+F5");
    GuiAppendMenu(winmenu, 0, ID_TV, "&Nebeneinander");
    GuiAppendMenu(winmenu, 0, ID_TH, "&Untereinander");
    GuiAppendMenu(winmenu, 0, ID_ARR, "&Symbole anordnen");
    GuiAppendMenu(bar, MF_POPUP, winmenu, "&Fenster");
    frame = GuiCreateWindow(0, "Rahmen", "CTLTEST", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 20, 20, 560, 420, 0,
                            bar, 0);
    neu();
    GuiShowWindow(frame, SW_SHOW);
    GuiUpdateWindow(frame);
    while (GuiGetMessage(&g, 0, 0, 0)) {
        if (GuiTranslateMDISysAccel(client, &g) || GuiTranslateAccelerator(frame, acc, &g))
            continue;
        GuiTranslateMessage(&g);
        GuiDispatchMessage(&g);
    }
    GuiTerm();
    return 0;
}
