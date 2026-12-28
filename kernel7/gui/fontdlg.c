/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Schriftart waehlen
 *
 * Aufgeteilt wie bei NT 3.51: Schriftart, Schnitt, Groesse, darunter Darstellung (nur
 * wenn das Programm Farben will) und Muster. Die Felder darf man auch von Hand
 * ausfuellen, die Listen laufen mit. Die Schriften kommen aus font.c (reine GPL). */
#include "gi.h"

enum { NAME = 100, NAMES, STYLE, SIZE, SIZES, STRIKE, UNDER, COLOR, SAMPLE };
#define SX      196                     /* Muster */
#define SY      174
#define SW      256
#define SH      76
static struct {
    LOGFONT lf;
    DWORD color;
    int colors, busy;
    HFONT font;
} g;
static const uint8_t points[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72 };
static const char *const styles[4] = { "Normal", "Kursiv", "Fett", "Fett Kursiv" };
static const struct { const char *t; uint32_t c; } cols[16] = {     /* RGB von Win16 */
    { "Schwarz", 0 }, { "Dunkelrot", 0x000080 }, { "Dunkelgrün", 0x008000 }, { "Ocker", 0x008080 },
    { "Dunkelblau", 0x800000 }, { "Violett", 0x800080 }, { "Blaugrün", 0x808000 }, { "Dunkelgrau", 0x808080 },
    { "Hellgrau", 0xC0C0C0 }, { "Rot", 0x0000FF }, { "Grün", 0x00FF00 }, { "Gelb", 0x00FFFF },
    { "Blau", 0xFF0000 }, { "Fuchsin", 0xFF00FF }, { "Zyan", 0xFFFF00 }, { "Weiß", 0xFFFFFF } };

static long to(HWND d, int id, unsigned m, unsigned wp, const char *s)
{
    return GuiSendMessageStr(GuiGetDlgItem(d, id), m, wp, s);
}
static void num(char *t, int v)
{
    if (v >= 100)
        *t++ = (char)('0' + v / 100);
    if (v >= 10)
        *t++ = (char)('0' + v / 10 % 10);
    *t++ = (char)('0' + v % 10);
    *t = 0;
}
/* Felder nach g.lf; 0 = Groesse taugt nichts */
static int fetch(HWND d)
{
    char t[8];
    int n = 0, i;
    GuiGetDlgItemText(d, NAME, g.lf.lfFaceName, sizeof g.lf.lfFaceName);
    i = (int)GuiSendDlgItemMessage(d, STYLE, LB_GETCURSEL, 0, 0);
    if (i >= 0) {
        g.lf.lfItalic = (uint8_t)(i & 1);
        g.lf.lfWeight = i & 2 ? 700 : 400;
    }
    if (g.colors) {
        g.lf.lfStrikeOut = GuiIsDlgButtonChecked(d, STRIKE) != 0;
        g.lf.lfUnderline = GuiIsDlgButtonChecked(d, UNDER) != 0;
        i = (int)GuiSendDlgItemMessage(d, COLOR, CB_GETCURSEL, 0, 0);
        if (i >= 0)
            g.color = cols[i].c;
    }
    GuiGetDlgItemText(d, SIZE, t, sizeof t);
    for (i = 0; t[i] >= '0' && t[i] <= '9'; i++)
        n = n * 10 + t[i] - '0';
    if (n < 4 || n > 127 || t[i])
        return 0;
    g.lf.lfHeight = -(n * 96 + 36) / 72;
    return 1;
}
static void sample(HWND d)
{
    HWND s = GuiGetDlgItem(d, SAMPLE);
    HFONT old = g.font;
    int h;
    if (g.busy || !fetch(d))
        return;
    g.font = GuiCreateFontIndirect(&g.lf);
    h = font_h(font_df(g.font));
    h = h > SH - 4 ? SH - 4 : h;
    send(s, WM_SETFONT, g.font, 0);
    if (old)
        GuiDeleteObject(old);
    GuiMoveWindow(s, SX + 2, SY + (SH - h) / 2, SW - 4, h, 0);
    GuiInvalidateRect(d, &(RECT){ SX + 1, SY + 1, SX + SW - 1, SY + SH - 1 }, 1);
    GuiInvalidateRect(s, 0, 1);
}
static void fill(HWND d)
{
    char *l = GuiAlloc(8192), t[8];
    struct ttspec ts;
    unsigned i, sel;
    if (l) {
        GuiFontList(l, 8192);
        for (i = 0; l[i]; i += (unsigned)s_len(l + i) + 1)
            to(d, NAMES, LB_ADDSTRING, 0, l + i + 1);
        GuiFree(l);
    }
    for (i = 0; i < 4; i++)
        to(d, STYLE, LB_ADDSTRING, 0, styles[i]);
    for (i = 0; i < sizeof points; i++) {
        num(t, points[i]);
        to(d, SIZES, LB_ADDSTRING, 0, t);
    }
    GuiSetDlgItemText(d, NAME, g.lf.lfFaceName);
    /* Arial und andere fremde Namen: die eigene Schrift dafuer zeigen */
    to(d, NAMES, LB_SELECTSTRING, (WORD)-1, tt_spec(&g.lf, &ts) ? tt_face(&ts) : g.lf.lfFaceName);
    GuiSendDlgItemMessage(d, STYLE, LB_SETCURSEL, (g.lf.lfWeight > 550 ? 2 : 0) + !!g.lf.lfItalic, 0);
    i = (unsigned)(g.lf.lfHeight < 0 ? -g.lf.lfHeight : g.lf.lfHeight);
    i = i ? (i * 72 + 48) / 96 : 10;
    num(t, (int)(i > 127 ? 127 : i));
    GuiSetDlgItemText(d, SIZE, t);
    to(d, SIZES, LB_SELECTSTRING, (WORD)-1, t);
    if (!g.colors)
        return;
    GuiCheckDlgButton(d, STRIKE, g.lf.lfStrikeOut != 0);
    GuiCheckDlgButton(d, UNDER, g.lf.lfUnderline != 0);
    for (i = sel = 0; i < 16; i++) {
        to(d, COLOR, CB_ADDSTRING, 0, own(cols[i].t));
        sel = cols[i].c == g.color ? i : sel;
    }
    GuiSendDlgItemMessage(d, COLOR, CB_SETCURSEL, sel, 0);
}
static long proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    char t[sizeof g.lf.lfFaceName];
    unsigned what = HIWORD(lp);
    int i;
    switch (m) {
    case WM_INITDIALOG:
        g.busy = 1;
        fill(d);
        g.busy = 0;
        sample(d);
        return 1;
    case WM_CTLCOLOR:
        if ((HWND)LOWORD(lp) != GuiGetDlgItem(d, SAMPLE))
            return 0;
        GuiSetTextColor(wp, g.color);
        GuiSetBkColor(wp, GuiGetSysColor(COLOR_BTNFACE));
        return COLOR_BTNFACE + 1;
    case WM_COMMAND:
        break;
    default:
        return 0;
    }
    switch (wp) {
    case IDCANCEL:
        GuiEndDialog(d, 0);
        return 1;
    case IDOK:
        if (fetch(d) && g.lf.lfFaceName[0]) {
            GuiEndDialog(d, 1);
            return 1;
        }
        GuiMessageBox(d, own("Bitte eine Schriftart und eine Größe von 4 bis 127 Punkt angeben."),
                      "Schriftart", MB_OK | MB_ICONEXCLAMATION);
        return 1;
    case NAMES:
    case SIZES:
        if (what == LBN_DBLCLK)
            GuiSendMessage(d, WM_COMMAND, IDOK, 0);
        if (what == LBN_SELCHANGE) {
            i = (int)GuiSendDlgItemMessage(d, (int)wp, LB_GETCURSEL, 0, 0);
            if (i < 0)
                return 1;
            to(d, (int)wp, LB_GETTEXT, (WORD)i, t);
            g.busy = 1;
            GuiSetDlgItemText(d, (int)wp - 1, t);
            g.busy = 0;
            sample(d);
        }
        return 1;
    case NAME:
    case SIZE:
        if (what == EN_CHANGE && !g.busy) {     /* von Hand: Liste nachziehen */
            GuiGetDlgItemText(d, (int)wp, t, sizeof t);
            if (*t)
                to(d, (int)wp + 1, LB_SELECTSTRING, (WORD)-1, t);
            sample(d);
        }
        return 1;
    case STYLE:
        if (what == LBN_DBLCLK)
            GuiSendMessage(d, WM_COMMAND, IDOK, 0);
        if (what == LBN_SELCHANGE)
            sample(d);
        return 1;
    case STRIKE:
    case UNDER:
        sample(d);
        return 1;
    case COLOR:
        if (what == CBN_SELCHANGE)
            sample(d);
        return 1;
    }
    return 0;
}
BOOL GuiChooseFont(HWND owner, LOGFONT *lf, DWORD *color)
{
    const long list = WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY;
    HWND d;
    int ok;
    g.lf = *lf;
    g.colors = color != 0;
    g.color = color ? *color : 0;
    g.font = 0;
    d = dlg_shell("Schriftart", 560, 264, owner, proc);
    if (!d)
        return 0;
    GuiCreateChild("STATIC", "Schrift&art:", WS_VISIBLE, 12, 10, 172, 16, d, 0xFFFF);
    GuiCreateChild("EDIT", "", WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 12, 28, 172, 22, d, NAME);
    GuiCreateChild("LISTBOX", "", list | LBS_SORT, 12, 52, 172, 104, d, NAMES);
    GuiCreateChild("STATIC", "S&chriftschnitt:", WS_VISIBLE, 196, 10, 150, 16, d, 0xFFFF);
    GuiCreateChild("LISTBOX", "", list, 196, 28, 150, 128, d, STYLE);
    GuiCreateChild("STATIC", own("&Größe:"), WS_VISIBLE, 358, 10, 80, 16, d, 0xFFFF);
    GuiCreateChild("EDIT", "", WS_VISIBLE | WS_BORDER | WS_TABSTOP, 358, 28, 80, 22, d, SIZE);
    GuiCreateChild("LISTBOX", "", list, 358, 52, 80, 104, d, SIZES);
    if (color) {
        GuiCreateChild("BUTTON", "&Durchgestrichen", WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                       12, 164, 172, 18, d, STRIKE);
        GuiCreateChild("BUTTON", "&Unterstrichen", WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                       12, 184, 172, 18, d, UNDER);
        GuiCreateChild("STATIC", "&Farbe:", WS_VISIBLE, 12, 208, 172, 16, d, 0xFFFF);
        GuiCreateChild("COMBOBOX", "", WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                       12, 226, 172, 120, d, COLOR);
    }
    GuiCreateChild("BUTTON", "Muster", WS_VISIBLE | BS_GROUPBOX, SX - 6, SY - 16, SW + 12, SH + 24, d, 0xFFFF);
    GuiCreateChild("STATIC", "AaBbYyZz", WS_VISIBLE | SS_CENTER | SS_NOPREFIX, SX + 2, SY, SW - 4, SH, d, SAMPLE);
    GuiCreateChild("BUTTON", "OK", WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 456, 12, 92, 26, d, IDOK);
    GuiCreateChild("BUTTON", "Abbrechen", WS_VISIBLE | WS_TABSTOP, 456, 44, 92, 26, d, IDCANCEL);
    ok = dlg_modal(d, owner, 0) == 1;
    if (g.font)
        GuiDeleteObject(g.font);
    if (ok) {
        *lf = g.lf;
        if (color)
            *color = g.color;
    }
    return ok;
}
