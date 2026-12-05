/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GTEST - Test der eigenen Schnittstelle der Oberflaeche
 * (docs/GUI-NATIV.md): Fenster, Menue, Knopf, Eingabefeld, Zeichnen,
 * Zeitgeber, Dialog aus einer Vorlage im Speicher. Laeuft als FX-Prozess
 * neben GUI.EXE.
 */
#include "fapi.h"
#include "atgui.h"

#define ID_ENDE  100
#define ID_INFO  101
#define ID_DLG   102
#define ID_TEMPO 103
#define ID_KNOPF 200
#define ID_FELD  201

static HWND hmain, hfeld;
static WORD ticks;
static char txt[64];

static void strcpy_(char *d, const char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}

static void num(char *d, WORD v)
{
    char b[6];
    int i = 0;
    do b[i++] = (char)('0' + v % 10); while (v /= 10);
    while (i) *d++ = b[--i];
    *d = 0;
}

static long dlgproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 10, "Hallo aus dem Dialog");
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, 10, txt, sizeof(txt));
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void dialog(void)
{
    static BYTE tpl[400];
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 30, 160, 70,
             "Eingabe");
    DlgItem(&d, 8, 8, 140, 10, 0xFFFF, SS_LEFT, "STATIC", "Text:");
    DlgItem(&d, 8, 20, 144, 12, 10, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 30, 44, 44, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 86, 44, 44, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, hmain, dlgproc, 0) == IDOK)
        GuiInvalidateRect(hmain, 0, 1);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    RECT r;
    char b[40];
    switch (m) {
    case WM_CREATE:
        GuiCreateWindow(0, "BUTTON", "&Knopf", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        10, 120, 90, 26, h, ID_KNOPF, 0);
        hfeld = GuiCreateWindow(0, "EDIT", "Eingabe", WS_CHILD | WS_VISIBLE | WS_BORDER |
                                ES_AUTOHSCROLL, 110, 122, 200, 22, h, ID_FELD, 0);
        GuiSetTimer(h, 1, 1000);
        return 0;
    case WM_TIMER:
        ticks++;
        r.left = 10; r.top = 90; r.right = 300; r.bottom = 110;
        GuiInvalidateRect(h, &r, 1);
        return 0;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiSetBkMode(dc, TRANSPARENT);
        GuiSetTextColor(dc, RGB(0, 0, 128));
        GuiTextOut(dc, 10, 10, "Eigenes Programm der Oberfl\xE4" "che (FX-Prozess)", -1);
        GuiSetTextColor(dc, RGB(0, 0, 0));
        GuiTextOut(dc, 10, 30, txt[0] ? txt : "(noch kein Dialogtext)", -1);
        GuiSelectObject(dc, GuiGetStockObject(LTGRAY_BRUSH));
        GuiRectangle(dc, 10, 50, 60, 80);
        GuiEllipse(dc, 70, 50, 120, 80);
        GuiMoveTo(dc, 130, 50);
        GuiLineTo(dc, 200, 80);
        num(b, ticks);
        GuiTextOut(dc, 10, 92, "Sekunden: ", -1);
        GuiTextOut(dc, 100, 92, b, -1);
        {   /* TrueType: Core Fonts bzw. freie Gegenstuecke (fonts/) */
            static const char *fn[3] = { "Arial", "Times New Roman", "Courier New" };
            static LOGFONT lf;
            HFONT f, o;
            WORD j, k;
            for (j = 0; j < 3; j++) {
                for (k = 0; k < sizeof(lf); k++)
                    ((char *)&lf)[k] = 0;
                lf.lfHeight = -20;
                lf.lfWeight = j == 1 ? 700 : 400;
                lf.lfItalic = (BYTE)(j == 2);
                strcpy_(lf.lfFaceName, fn[j]);
                f = GuiCreateFontIndirect(&lf);
                o = GuiSelectObject(dc, f);
                GuiTextOut(dc, 10, 140 + j * 26, fn[j], -1);
                GuiTextOut(dc, 190, 140 + j * 26, "\xC4\xD6\xDC\xE4\xF6\xFC\xDF \x80", -1);
                GuiSelectObject(dc, o);
                GuiDeleteObject(f);
            }
        }
        {   /* Farbverlauf: 16 Farben gerastert wie Windows 3.1 */
            RECT r;
            HBRUSH br;
            WORD j;
            for (j = 0; j < 32; j++) {
                r.left = 10 + j * 8; r.right = r.left + 8;
                r.top = 222; r.bottom = 250;
                br = GuiCreateSolidBrush(RGB(0, 0, 255 - j * 8));
                GuiFillRect(dc, &r, br);
                GuiDeleteObject(br);
            }
        }
        GuiEndPaint(h, &ps);
        return 0;
    case WM_COMMAND:
        if (wp == ID_ENDE)
            GuiDestroyWindow(h);
        else if (wp == ID_INFO)
            GuiMessageBox(h, "GTEST - Test der Schnittstelle\nf\xFCr eigene Programme.",
                          "Info", MB_OK | MB_ICONINFORMATION);
        else if (wp == ID_DLG)
            dialog();
        else if (wp == ID_TEMPO) {
            WORD t0 = DosQTicks(), i;
            for (i = 0; i < 200; i++)
                GuiGetSystemMetrics(SM_CXSCREEN);
            t0 = DosQTicks() - t0;
            num(txt, t0 * 10);
            for (i = 0; txt[i]; i++)
                ;
            num(txt + i, 0);
            txt[i] = 0;
            strcpy_(txt + i, " ms f\xFCr 200 Aufrufe");
            GuiInvalidateRect(h, 0, 1);
        }
        else if (wp == ID_KNOPF) {
            GuiGetWindowText(hfeld, txt, sizeof(txt));
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2;
    static char args[FAPI_ARGLEN], title[24] = "GTEST ";
    short k = 0, i;
    DosGetArgs(args);
    for (i = 0; args[i] == ' '; i++)
        ;
    if (args[i]) {
        k = args[i] & 7;
        title[6] = args[i];
        title[7] = 0;
    }
    if (!GuiInit("GTEST")) {
        puts("GTEST l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("GTest", mainproc, CS_HREDRAW | CS_VREDRAW,
                     GuiGetStockObject(WHITE_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_DLG, "&Dialog...");
    GuiAppendMenu(m1, MF_STRING, ID_TEMPO, "&Tempo");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    hmain = GuiCreateWindow(0, "GTest", title, WS_OVERLAPPEDWINDOW, 60 + k * 30, 40 + k * 30, 340, 290,
                            0, mb, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
