/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Standarddialoge fuer die Programme aus osfree/: Datei und Farbe
 *
 * Eigener Code. Die Farbe waehlt man aus 48 Feldern oder gibt Rot, Gruen und Blau an. */
#include "gi.h"
#include "commdlg.h"
#include "clib.h"

BOOL w_file(OPENFILENAME *o, BOOL save)
{
    char f[400];
    const char *s = o->lpstrFilter;
    int n = 0, r;
    for (; *s && n < (int)sizeof f - 1; s++) {  /* \0 dazwischen wird | */
        for (; *s && n < (int)sizeof f - 2; s++)
            f[n++] = *s;
        f[n++] = '|';
    }
    f[n] = 0;
    gui_file_type = (int)o->nFilterIndex;
    r = GuiFileDialog(o->hwndOwner, save, save ? "Speichern unter" : "\xD6" "ffnen", f, o->lpstrFile, o->nMaxFile);
    if (r)
        o->nFilterIndex = (DWORD)r;
    return r != 0;
}

enum { GRID = 100, SHOW, RED, GREEN, BLUE };
#define CW 26
#define CH 20
static struct { COLORREF c; int busy, focus; } g;
/* sechs Reihen: hell, satt, dunkel ... unten Grau; Reihenfolge der Farben wie im Regenbogen */
static COLORREF cell(int i)
{
    static const uint8_t row[5][2] = { { 255, 128 }, { 255, 0 }, { 192, 64 }, { 128, 0 }, { 64, 0 } };
    static const uint8_t hue[8] = { 1, 1, 3, 2, 6, 4, 5, 7 };   /* Bit 0 Rot, 1 Gruen, 2 Blau */
    int y = i / 8, x = i % 8, v;
    if (y == 5)
        return (COLORREF)(x * 255 / 7) * 0x010101;
    if (x == 1)                         /* Orange */
        return RGB(row[y][0], (row[y][0] + row[y][1]) / 2, row[y][1]);
    if (x == 7)                         /* Rosa bis Weinrot */
        return RGB(row[y][0], row[y][1], (row[y][0] + row[y][1]) / 2);
    v = hue[x];
    return RGB(row[y][!(v & 1)], row[y][!(v & 2)], row[y][!(v & 4)]);
}
static void fields(HWND d)
{
    g.busy = 1;
    SetDlgItemInt(d, RED, g.c & 255, 0);
    SetDlgItemInt(d, GREEN, g.c >> 8 & 255, 0);
    SetDlgItemInt(d, BLUE, g.c >> 16 & 255, 0);
    g.busy = 0;
}
static void again(HWND d)
{
    GuiInvalidateRect(GuiGetDlgItem(d, GRID), 0, 0);
    GuiInvalidateRect(GuiGetDlgItem(d, SHOW), 0, 0);
}
static long fields_proc(HWND h, unsigned m, unsigned wp, DWORD lp)      /* Farbfelder und Muster */
{
    struct wnd *w = W(h);
    HWND d = GuiGetParent(h);
    int i, at = -1;
    for (i = 47; i >= 0; i--)
        at = cell(i) == g.c ? i : at;
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        struct dc *p = DCP(dc);
        if (p && w->id == SHOW) {
            d_box(p, 0, 0, w->w, w->h_, 1);
            d_fill(p, 1, 1, w->w - 2, w->h_ - 2, SWAPC(g.c));
        } else if (p)
            for (i = 0; i < 48; i++) {
                int x = i % 8 * CW, y = i / 8 * CH;
                d_edge(p, x, y, CW, CH, i == at ? 0 : look->face);
                d_edge(p, x + 1, y + 1, CW - 2, CH - 2, i == at && g.focus ? 0 : look->face);
                d_box(p, x + 2, y + 2, CW - 4, CH - 4, 1);
                d_fill(p, x + 3, y + 3, CW - 6, CH - 6, SWAPC(cell(i)));
            }
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        g.focus = m == WM_SETFOCUS;
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_KEYDOWN:
        at = at < 0 ? 0 : at + (wp == VK_LEFT ? -1 : wp == VK_RIGHT ? 1 : wp == VK_UP ? -8 : wp == VK_DOWN ? 8 : 0);
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (w->id == SHOW)
            return 0;
        GuiSetFocus(h);
        at = GET_X(lp) / CW + GET_Y(lp) / CH * 8;
        break;
    default:
        return GuiDefWindowProc(h, m, wp, lp);
    }
    if (at >= 0 && at < 48) {
        g.c = cell(at);
        fields(d);
        again(d);
        if (m == WM_LBUTTONDBLCLK)
            GuiPostMessage(d, WM_COMMAND, IDOK, 0);
    }
    return 0;
}
static long proc(HWND d, unsigned m, unsigned wp, DWORD lp)
{
    if (m == WM_INITDIALOG) {
        fields(d);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == IDOK || wp == IDCANCEL)
        GuiEndDialog(d, wp == IDOK);
    if (wp >= RED && wp <= BLUE && (uint16_t)HIWORD(lp) == EN_CHANGE && !g.busy) {
        UINT r = GetDlgItemInt(d, RED, 0, 0), n = GetDlgItemInt(d, GREEN, 0, 0), b = GetDlgItemInt(d, BLUE, 0, 0);
        g.c = RGB(min(r, 255), min(n, 255), min(b, 255));
        again(d);
    }
    return 1;
}
BOOL ChooseColor(CHOOSECOLOR *c)
{
    static const char *const name[3] = { "&Rot:", "&Gr\xFCn:", "&Blau:" };
    static int ready;
    HWND d;
    int i;
    if (!ready)
        ready = GuiRegisterClass("W_COLORS", fields_proc, CS_DBLCLKS, COLOR_BTNFACE + 1, 0, 0);
    g.c = c->rgbResult & 0xFFFFFF;
    d = dlg_shell("Farben", 12 + 8 * CW + 12 + 100 + 12, 12 + 6 * CH + 12 + 26 + 12, c->hwndOwner, proc);
    if (!d)
        return 0;
    GuiCreateChild("W_COLORS", "", WS_VISIBLE | WS_TABSTOP, 12, 12, 8 * CW, 6 * CH, d, GRID);
    for (i = 0; i < 3; i++) {
        GuiCreateChild("STATIC", name[i], WS_VISIBLE, 24 + 8 * CW, 15 + i * 26, 46, 16, d, 0xFFFF);
        GuiCreateChild("EDIT", "", WS_VISIBLE | WS_BORDER | WS_TABSTOP, 72 + 8 * CW, 12 + i * 26, 52, 22, d, RED + i);
    }
    GuiCreateChild("W_COLORS", "", WS_VISIBLE, 24 + 8 * CW, 94, 100, 38, d, SHOW);
    GuiCreateChild("BUTTON", "OK", WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 12, 24 + 6 * CH, 92, 26, d, IDOK);
    GuiCreateChild("BUTTON", "Abbrechen", WS_VISIBLE | WS_TABSTOP, 112, 24 + 6 * CH, 92, 26, d, IDCANCEL);
    if (dlg_modal(d, c->hwndOwner, 0) != 1)
        return 0;
    c->rgbResult = g.c;
    return 1;
}
