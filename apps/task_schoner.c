/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SCHONER.SCR - Bildschirmschoner der Oberflaeche (23.12.2026,
 * docs/GUI-NATIV.md "Systemsteuerung"). Eigener Entwurf, FX-Programm mit
 * der Endung .SCR; Aufruf wie bei Windows 3.1:
 *   /s  laufen, bis Maus oder Taste kommen (GUI.EXE startet ihn so)
 *   /c  einrichten (auch ohne Angabe)
 * Vier Arten: schwarz, Sterne, Linien, Laufschrift. CONTROL.INI
 * [Schoner.AT-DOS] Art=, Text=. Je Takt werden nur wenige Punkte bewegt,
 * damit ein 386SX nebenher weiterarbeiten kann.
 */
#include "fapi.h"
#include "atgui.h"

#define NSTAR   40
#define NLINE   14

static const char ini[] = "CONTROL.INI", sec[] = "Schoner.AT-DOS";
static const char *const art_name[4] = { "Schwarz", "Sterne", "Linien", "Laufschrift" };
static short art, sw, sh, mx = -1, my;
static char text[80];
static BYTE tpl[500];
static WORD rnd = 1;
static HFONT font;

static short slen(const char *s) { short n = 0; while (s[n]) n++; return n; }
static WORD zufall(WORD n)              /* 0..n-1                         */
{
    rnd = rnd * 25173U + 13849U;
    return (rnd ^ rnd >> 7) % n;
}

/* ---- Sterne: Ort in der Tiefe, je Takt naeher ---- */
static struct { short x, y, z, px, py; } st[NSTAR];
static void punkt(HDC dc, short x, short y, short g, BOOL an)
{
    GuiPatBlt(dc, x, y, g, g, an ? 0x00FF0062UL : 0x00000042UL);    /* WHITENESS/BLACKNESS */
}
static void sterne(HDC dc)
{
    short i, x, y;
    for (i = 0; i < NSTAR; i++) {
        if (st[i].px >= 0)
            punkt(dc, st[i].px, st[i].py, st[i].z < 20 ? 3 : st[i].z < 40 ? 2 : 1, 0);
        st[i].z -= 2;
        if (st[i].z > 4) {
            x = sw / 2 + st[i].x / st[i].z;
            y = sh / 2 + st[i].y / st[i].z;
        } else
            x = -1;
        if (x < 0 || y < 0 || x >= sw - 3 || y >= sh - 3) {
            st[i].x = (short)(zufall(16000) - 8000) * 2;
            st[i].y = (short)(zufall(12000) - 6000) * 2;
            st[i].z = 60 + zufall(60);
            st[i].px = -1;
            continue;
        }
        st[i].px = x;
        st[i].py = y;
        punkt(dc, x, y, st[i].z < 20 ? 3 : st[i].z < 40 ? 2 : 1, 1);
    }
}

/* ---- Linien: zwei Punkte, die an den Raendern abprallen ---- */
static short ln[NLINE][4], lv[4], lk;
static BYTE lw[NLINE];
static void linie(HDC dc, const short *l, DWORD c)
{
    HPEN p = GuiCreatePen(PS_SOLID, 1, c);
    HGDIOBJ o = GuiSelectObject(dc, p);
    GuiMoveTo(dc, l[0], l[1]);
    GuiLineTo(dc, l[2], l[3]);
    GuiSelectObjectB(dc, o);
    GuiDeleteObject(p);
}
static void linien(HDC dc)
{
    static const DWORD farb[6] = { 0x0000FFUL, 0x00FFFFUL, 0x00FF00UL, 0xFFFF00UL,
                                   0xFF0000UL, 0xFF00FFUL };
    static WORD t;
    short n = (lk + 1) % NLINE, k;
    if (lw[n])
        linie(dc, ln[n], 0);
    for (k = 0; k < 4; k++) {
        short g = k & 1 ? sh : sw;
        ln[n][k] = ln[lk][k] + lv[k];
        if (ln[n][k] < 0 || ln[n][k] >= g) {
            lv[k] = (short)(3 + zufall(9)) * (ln[n][k] < 0 ? 1 : -1);
            ln[n][k] = ln[n][k] < 0 ? 0 : g - 1;
        }
    }
    linie(dc, ln[n], farb[(t++ / 40) % 6]);
    lw[n] = 1;
    lk = n;
}

/* ---- Laufschrift von rechts nach links ---- */
static short tx, ty, tw, th;
static void lauf(HDC dc)
{
    HGDIOBJ o = GuiSelectObject(dc, font);
    RECT r;
    if (!tw) {
        DWORD e = GuiGetTextExtent(dc, text, slen(text));
        tw = (short)LOWORD(e) + 8;
        th = (short)HIWORD(e);
        tx = sw;
        ty = zufall(sh - th);
    }
    tx -= 6;
    GuiSetTextColor(dc, 0x00FFFFUL);
    GuiSetBkColor(dc, 0);
    GuiSetBkMode(dc, OPAQUE);
    r.left = tx + tw - 8;                       /* Rest hinter dem Text   */
    r.right = r.left + 24;
    r.top = ty;
    r.bottom = ty + th;
    GuiFillRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    GuiTextOut(dc, tx, ty, text, slen(text));   /* deckt sich sonst selbst */
    if (tx + tw + 16 < 0) {
        tx = sw;
        ty = zufall(sh - th);
    }
    GuiSelectObjectB(dc, o);
}

static long proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    HDC dc;
    short x, y;
    switch (m) {
    case WM_TIMER:
        dc = GuiGetDC(h);
        if (art == 1) sterne(dc);
        else if (art == 2) linien(dc);
        else if (art == 3) lauf(dc);
        GuiReleaseDC(h, dc);
        return 0;
    case WM_MOUSEMOVE:                          /* erst ab 4 Punkten      */
        x = (short)LOWORD(lp);
        y = (short)HIWORD(lp);
        if (mx < 0) {
            mx = x;
            my = y;
        }
        if (x - mx < 4 && mx - x < 4 && y - my < 4 && my - y < 4)
            return 0;
        /* weiter */
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_CLOSE:
        GuiDestroyWindow(h);
        return 0;
    case WM_ACTIVATE:                           /* anderes Programm vorn  */
        if (!wp)
            GuiPostMessage(h, WM_CLOSE, 0, 0);
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == 0xF140)            /* laeuft schon           */
            return 0;
        break;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void laufen(void)
{
    static LOGFONT lf;
    WORD i;
    HWND h;
    static WORD now[2];
    DosGetDateTime(now);
    rnd = now[1] | 1;
    sw = GuiGetSystemMetrics(SM_CXSCREEN);
    sh = GuiGetSystemMetrics(SM_CYSCREEN);
    for (i = 0; i < NSTAR; i++) {
        st[i].z = 0;
        st[i].px = -1;
    }
    for (i = 0; i < 4; i++) {
        ln[0][i] = zufall(i & 1 ? sh : sw);
        lv[i] = 4 + zufall(8);
    }
    lf.lfHeight = sh / 8;
    lf.lfWeight = 700;
    lf.lfFaceName[0] = 'A'; lf.lfFaceName[1] = 'r'; lf.lfFaceName[2] = 'i';
    lf.lfFaceName[3] = 'a'; lf.lfFaceName[4] = 'l';
    font = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("AtSchoner", proc, 0, GuiGetStockObject(BLACK_BRUSH), 0, 0);
    h = GuiCreateWindow(WS_EX_TOPMOST, "AtSchoner", "Bildschirmschoner", WS_POPUP | WS_VISIBLE,
                        0, 0, sw, sh, 0, 0, 0);
    if (!h)
        return;
    GuiSetActiveWindow(h);
    GuiSetFocus(h);
    GuiUpdateWindow(h);
    GuiShowCursor(0);
    if (art)
        GuiSetTimer(h, 1, 55);
    GuiRun();
    GuiShowCursor(1);
    GuiDeleteObject(font);
}

static long d_ein(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 4; i++)
            GuiSendMessageStr(GuiGetDlgItem(h, 11), CB_ADDSTRING, 0, art_name[i]);
        GuiSendDlgItemMessage(h, 11, CB_SETCURSEL, art, 0);
        GuiSendDlgItemMessage(h, 12, EM_LIMITTEXT, sizeof(text) - 1, 0);
        GuiSetDlgItemText(h, 12, text);
        GuiEnableWindow(GuiGetDlgItem(h, 12), art == 3);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 11 && HIWORD(lp) == CBN_SELCHANGE) {
        art = (short)GuiSendDlgItemMessage(h, 11, CB_GETCURSEL, 0, 0);
        GuiEnableWindow(GuiGetDlgItem(h, 12), art == 3);
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, 12, text, sizeof(text));
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void einrichten(void)
{
    struct dlgb d;
    char z[2];
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 190, 78,
             "AT-DOS-Bildschirmschoner");
    DlgItem(&d, 8, 10, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "&Art:\0");
    DlgItem(&d, 50, 8, 132, 60, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 30, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "&Text:");
    DlgItem(&d, 50, 28, 132, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 41, 54, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 99, 54, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, GuiGetActiveWindow(), d_ein, 0) != IDOK)
        return;
    z[0] = (char)('0' + (art & 3));
    z[1] = 0;
    GuiWriteProfile(ini, sec, "Art", z);
    GuiWriteProfile(ini, sec, "Text", text);
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *a = args;
    if (!GuiInit("SCHONER")) {
        puts("SCHONER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    while (*a == ' ')
        a++;
    if (*a == '/' || *a == '-')
        a++;
    art = GuiGetProfileInt(ini, sec, "Art", 1) & 3;
    GuiGetProfile(ini, sec, "Text", "AT-DOS", text, sizeof(text));
    if (*a == 's' || *a == 'S')
        laufen();
    else
        einrichten();
    GuiTerm();
    DosExit(0);
}
