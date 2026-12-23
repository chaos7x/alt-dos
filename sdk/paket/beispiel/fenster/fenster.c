/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * FENSTER - Programm der Oberflaeche mit Menue und Dialog
 *
 * Gebaut mit mkfx --gui (GUI = 1 im Makefile): gestartet wird es wie jedes
 * Programm, es braucht aber die laufende Oberflaeche (Befehl GUI). Texte
 * sind dort ANSI (Latin-1), nicht Codepage 437 wie im Textmodus.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"

#define M_TEXT  100
#define M_ENDE  101
#define M_INFO  102
#define M_ROT   110                     /* 110-112: Farben                */
#define E_TEXT  20

static HMENU menue, mfarbe;
static short farbe;                     /* 0 rot, 1 gruen, 2 blau         */
static char text[41] = "Hallo, Fenster!";

/* Dialogprozedur: 1 = Nachricht erledigt */
static long dlgproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSendDlgItemMessage(h, E_TEXT, EM_LIMITTEXT, sizeof(text) - 1, 0);
        GuiSetDlgItemText(h, E_TEXT, text);
        return 1;                       /* Fokus auf das erste Feld       */
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, E_TEXT, text, sizeof(text));
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

/* Dialogvorlage im Speicher bauen (Masse in Dialogeinheiten) */
static void text_dialog(HWND h)
{
    static BYTE vorlage[300];
    struct dlgb d;
    DlgBegin(&d, vorlage, sizeof(vorlage), WS_POPUP | WS_CAPTION | WS_SYSMENU,
             40, 40, 180, 62, "Text \xE4ndern");
    DlgItem(&d, 8, 8, 160, 10, 0xFFFF, SS_LEFT, "STATIC", "&Text:");
    DlgItem(&d, 8, 20, 164, 12, E_TEXT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 36, 41, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 94, 41, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(vorlage, d.n, h, dlgproc, 0) == IDOK)
        GuiInvalidateRect(h, 0, 1);
}

static void menue_bauen(HWND h)
{
    HMENU d = GuiCreatePopupMenu(), i = GuiCreatePopupMenu();
    menue = GuiCreateMenu();
    mfarbe = GuiCreatePopupMenu();
    GuiAppendMenu(d, MF_STRING, M_TEXT, "&Text \xE4ndern...");
    GuiAppendMenu(d, MF_SEPARATOR, 0, "");
    GuiAppendMenu(d, MF_STRING, M_ENDE, "&Beenden");
    GuiAppendMenu(mfarbe, MF_STRING | MF_CHECKED, M_ROT, "&Rot");
    GuiAppendMenu(mfarbe, MF_STRING, M_ROT + 1, "&Gr\xFCn");
    GuiAppendMenu(mfarbe, MF_STRING, M_ROT + 2, "&Blau");
    GuiAppendMenu(i, MF_STRING, M_INFO, "&Info...");
    GuiAppendMenu(menue, MF_POPUP, d, "&Datei");
    GuiAppendMenu(menue, MF_POPUP, mfarbe, "&Farbe");
    GuiAppendMenu(menue, MF_POPUP, i, "&Hilfe");
    GuiSetMenu(h, menue);
}

static void zeichnen(HWND h)
{
    static const DWORD f[3] = { RGB(192, 0, 0), RGB(0, 128, 0), RGB(0, 0, 192) };
    PAINTSTRUCT ps;
    RECT r;
    HDC dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &r);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, f[farbe]);
    GuiDrawTextB(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GuiEndPaint(h, &ps);
}

static long fensterproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_CREATE:
        menue_bauen(h);
        return 0;
    case WM_COMMAND:
        if (wp >= M_ROT && wp < M_ROT + 3) {
            GuiCheckMenuItem(mfarbe, M_ROT + farbe, MF_UNCHECKED);
            farbe = (short)(wp - M_ROT);
            GuiCheckMenuItem(mfarbe, wp, MF_CHECKED);
            GuiInvalidateRect(h, 0, 1);
        } else if (wp == M_TEXT)
            text_dialog(h);
        else if (wp == M_INFO)
            GuiMessageBox(h, "Beispiel aus dem AT-DOS-SDK", "FENSTER",
                          MB_OK | MB_ICONINFORMATION);
        else if (wp == M_ENDE)
            GuiDestroyWindow(h);
        return 0;
    case WM_PAINT:
        zeichnen(h);
        return 0;
    case WM_SIZE:
        GuiInvalidateRect(h, 0, 1);     /* Text neu in die Mitte          */
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HWND h;
    if (!GuiInit("FENSTER")) {
        puts("FENSTER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("SdkFenster", fensterproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    h = GuiCreateWindow(0, "SdkFenster", "SDK-Beispiel", WS_OVERLAPPEDWINDOW,
                        80, 60, 360, 200, 0, 0, 0);
    GuiShowWindow(h, SW_SHOWNORMAL);
    GuiUpdateWindow(h);
    GuiRun();
    GuiTerm();
}
