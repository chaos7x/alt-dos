/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Werkzeugleiste und Statuszeile von WINFILE, siehe wfbar.h */
#include "winfile.h"

static void fill(HDC dc, int x, int y, int w, int h, int color)
{
    RECT r = { x, y, x + w, y + h };
    HBRUSH b = CreateSolidBrush(GetSysColor(color));
    FillRect(dc, &r, b);
    DeleteObject(b);
}
static void edge(HDC dc, int x, int y, int w, int h, int lt, int rb)
{
    fill(dc, x, y, w - 1, 1, lt);
    fill(dc, x, y, 1, h - 1, lt);
    fill(dc, x, y + h - 1, w, 1, rb);
    fill(dc, x + w - 1, y, 1, h, rb);
}
static int width_of(HWND h)
{
    RECT r;
    GetClientRect(GetParent(h), &r);
    return r.right;
}

/* --- Werkzeugleiste -------------------------------------------------------- */

#define BARY    27
#define BW      24
#define BH      22
#define IMGW    16
#define IMGH    15
#define SEP     8
#define NBTN    24
static TBBUTTON tb[NBTN];
static int ntb, bar_images, pressed = -1;
static unsigned bar_bitmap, bar_help;
static HBITMAP bar_bm[2];               /* 1: grau, erst beim ersten Gebrauch */

static HBITMAP images(int grey)
{
    static const DWORD plain[] = { 0xC0C0C0, 0 };
    DWORD map[32];
    int i;
    if (!bar_bm[grey]) {
        for (i = 0; i < 16; i++) {
            static const DWORD vga[16] = { 0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080,
                0x808000, 0x808080, 0xC0C0C0, 0x0000FF, 0x00FF00, 0x00FFFF, 0xFF0000, 0xFF00FF,
                0xFFFF00, 0xFFFFFF };
            map[2 * i] = vga[i];
            map[2 * i + 1] = GetSysColor(vga[i] == 0xC0C0C0 ? COLOR_BTNFACE :
                                         vga[i] == 0xFFFFFF ? COLOR_BTNHIGHLIGHT : COLOR_BTNSHADOW);
        }
        if (!grey) {
            map[0] = plain[0];
            map[1] = GetSysColor(COLOR_BTNFACE);
        }
        bar_bm[grey] = GuiLoadDIB(wf_bitmap(bar_bitmap), map, grey ? 16 : 1);
    }
    return bar_bm[grey];
}
static int place(int n)                 /* linker Rand von Knopf n */
{
    int i, x = SEP;
    for (i = 0; i < n; i++)
        x += tb[i].fsStyle & TBSTYLE_SEP ? (tb[i].iBitmap ? tb[i].iBitmap : SEP) : BW;
    return x;
}
static int index_of(unsigned id)
{
    int i;
    for (i = 0; i < ntb; i++)
        if (!(tb[i].fsStyle & TBSTYLE_SEP) && (unsigned)tb[i].idCommand == id)
            return i;
    return -1;
}
static int button_at(int x, int y)
{
    int i, l;
    if (y < (BARY - BH) / 2 || y >= (BARY - BH) / 2 + BH)
        return -1;
    for (i = 0; i < ntb; i++) {
        l = place(i);
        if (x >= l && x < l + BW && !(tb[i].fsStyle & TBSTYLE_SEP))
            return i;
    }
    return -1;
}
static void again(HWND h, int i)
{
    RECT r;
    int x = place(i);
    SetRect(&r, x, 0, x + BW, BARY);
    InvalidateRect(h, &r, FALSE);
}
static void draw_button(HDC dc, HDC mem, int i)
{
    int x = place(i), y = (BARY - BH) / 2, st = tb[i].fsState;
    int down = st & (TBSTATE_PRESSED | TBSTATE_CHECKED) ? 1 : 0;
    HBITMAP old;
    fill(dc, x, y, BW, BH, COLOR_BTNFACE);
    edge(dc, x, y, BW, BH, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME);
    edge(dc, x + 1, y + 1, BW - 2, BH - 2, down ? COLOR_BTNSHADOW : COLOR_BTNHIGHLIGHT,
         down ? COLOR_BTNFACE : COLOR_BTNSHADOW);
    old = SelectObject(mem, images(!(st & TBSTATE_ENABLED)));
    BitBlt(dc, x + (BW - IMGW) / 2 + down, y + (BH - IMGH) / 2 + down, IMGW, IMGH, mem,
           tb[i].iBitmap * IMGW, 0, SRCCOPY);
    SelectObject(mem, old);
}
static void press(HWND h, int on)       /* der gedrueckte Knopf geht rein oder raus */
{
    BYTE was = tb[pressed].fsState;
    tb[pressed].fsState = (BYTE)(on ? was | TBSTATE_PRESSED : was & ~TBSTATE_PRESSED);
    if (was != tb[pressed].fsState) {
        again(h, pressed);
        UpdateWindow(h);
    }
}
static long bar_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    int i;
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT r;
        HDC dc = BeginPaint(h, &ps), mem = CreateCompatibleDC(dc);
        GetClientRect(h, &r);
        for (i = 0; i < ntb; i++)
            if (!(tb[i].fsStyle & TBSTYLE_SEP))
                draw_button(dc, mem, i);
        fill(dc, 0, BARY - 1, r.right, 1, COLOR_WINDOWFRAME);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (!lp)                        /* vom Hauptfenster: Breite anpassen */
            MoveWindow(h, 0, 0, width_of(h), BARY, TRUE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        i = button_at(GET_X(lp), GET_Y(lp));
        if (i < 0 || !(tb[i].fsState & TBSTATE_ENABLED))
            return 0;
        pressed = i;
        SetCapture(h);
        press(h, 1);
        MenuHelp((WPARAM)tb[i].idCommand, MAKELONG(0, 1), 0, hwndStatus);
        return 0;
    case WM_MOUSEMOVE:
        if (pressed >= 0)
            press(h, button_at(GET_X(lp), GET_Y(lp)) == pressed);
        return 0;
    case WM_LBUTTONUP:
        if (pressed < 0)
            return 0;
        ReleaseCapture();
        press(h, 0);
        i = pressed;
        pressed = -1;
        SendMessage(hwndStatus, SB_SIMPLE, 0, 0L);
        if (button_at(GET_X(lp), GET_Y(lp)) == i)
            PostMessage(GetParent(h), WM_COMMAND, tb[i].idCommand, MAKELONG(h, 0));
        return 0;
    case WM_COMMAND:                    /* die Laufwerksliste darin */
    case WM_DRAWITEM:
    case WM_MEASUREITEM:
        return SendMessage(GetParent(h), m, wp, lp);
    case TB_ENABLEBUTTON:
    case TB_CHECKBUTTON:
        i = index_of(wp);
        if (i >= 0) {
            BYTE bit = m == TB_CHECKBUTTON ? TBSTATE_CHECKED : TBSTATE_ENABLED, was = tb[i].fsState;
            tb[i].fsState = (BYTE)(lp ? was | bit : was & ~bit);
            if (was != tb[i].fsState)
                again(h, i);
        }
        return i >= 0;
    case TB_ADDBUTTONS:
        for (i = 0; i < (int)wp && ntb < NBTN; i++)
            tb[ntb++] = ((const TBBUTTON *)GUI_PTR(lp))[i];
        InvalidateRect(h, 0, TRUE);
        return 1;
    case WM_DESTROY:
        for (i = 0; i < 2; i++)
            if (bar_bm[i])
                DeleteObject(bar_bm[i]);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
HWND CreateToolbarEx(HWND parent, DWORD style, int id, int nbitmaps, unsigned bitmap, unsigned helpbase)
{
    GuiRegisterClass("WFS_Toolbar", bar_proc, CS_DBLCLKS, COLOR_BTNFACE + 1, 0, 0);
    bar_images = nbitmaps;
    bar_bitmap = bitmap;
    bar_help = helpbase;
    return GuiCreateWindow(0, "WFS_Toolbar", "", style, 0, 0, 640, BARY, parent, (WORD)id, 0);
}

/* --- Statuszeile ------------------------------------------------------------ */

#define NPART   4
static struct { char text[256]; int flat; } part[NPART + 1];    /* zuletzt: der einzige Text */
static int right[NPART], nparts = 1, simple;

static void draw_part(HDC dc, int x, int w, int h, int k)
{
    RECT r;
    if (!part[k].flat)
        edge(dc, x, 2, w, h - 3, COLOR_BTNSHADOW, COLOR_BTNHIGHLIGHT);
    SetRect(&r, x + 4, 3, x + w - 3, h - 2);
    DrawText(dc, part[k].text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
static long status_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    unsigned k;
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT r;
        int i, x = 2;
        HDC dc = BeginPaint(h, &ps);
        GetClientRect(h, &r);
        SelectObject(dc, GetStockObject(ANSI_VAR_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        if (simple)
            draw_part(dc, 2, r.right - 4, r.bottom, NPART);
        else
            for (i = 0; i < nparts; i++) {
                int e = i == nparts - 1 || right[i] < 0 || right[i] > r.right - 2 ? r.right - 2 : right[i];
                if (e > x)
                    draw_part(dc, x, e - x, r.bottom, i);
                x = e + 2;
            }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (!lp) {
            RECT r;
            int y = dyText + 7 > 20 ? dyText + 7 : 20;
            GetClientRect(GetParent(h), &r);
            MoveWindow(h, 0, r.bottom - y, r.right, y, TRUE);
        }
        return 0;
    case SB_SETPARTS:
        nparts = min((int)wp, NPART);
        for (k = 0; k < (unsigned)nparts; k++)
            right[k] = ((const int *)GUI_PTR(lp))[k];
        InvalidateRect(h, 0, TRUE);
        return 1;
    case SB_SETTEXT:
        k = wp & 0xFF;
        if (k >= NPART)
            k = NPART;
        if (!lstrcmp(part[k].text, lp ? (const char *)GUI_PTR(lp) : "") &&
            part[k].flat == ((wp & SBT_NOBORDERS) != 0))
            return 1;
        StrNCpy(part[k].text, lp ? GUI_PTR(lp) : "", sizeof part[k].text);
        part[k].flat = (wp & SBT_NOBORDERS) != 0;
        if (simple == (k == NPART))
            InvalidateRect(h, 0, TRUE);
        return 1;
    case SB_SIMPLE:
        if (simple != (wp != 0)) {
            simple = wp != 0;
            InvalidateRect(h, 0, TRUE);
        }
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
HWND CreateStatusWindow(DWORD style, const char *text, HWND parent, int id)
{
    GuiRegisterClass("WFS_Status", status_proc, 0, COLOR_BTNFACE + 1, 0, 0);
    StrNCpy(part[0].text, text, sizeof part[0].text);
    return GuiCreateWindow(0, "WFS_Status", "", style & ~WS_BORDER, 0, 0, 640, 20, parent, (WORD)id, 0);
}

void MenuHelp(WPARAM wp, LPARAM lp, HMENU main, HWND status)
{
    UINT fl = GET_WM_MENUSELECT_FLAGS(wp, lp), id;
    char t[160];
    int i, n;
    if ((WORD)LOWORD(lp) == 0xFFFF && !HIWORD(lp)) {
        SendMessage(status, SB_SIMPLE, 0, 0L);
        return;
    }
    t[0] = 0;
    if (fl & MF_POPUP) {
        n = GetMenuItemCount(main);
        for (i = 0; i < n && GetSubMenu(main, i) != (HMENU)wp; i++)
            ;
        id = i < n ? MH_POPUP + (UINT)i : 0;
    } else
        id = fl & MF_SEPARATOR ? 0 : wp >= IDM_CHILDSTART && wp < IDM_CHILDSTART + 9
             ? MH_MYITEMS + IDM_CHILDSTART : MH_MYITEMS + wp;
    if (id)
        LoadString(0, id, t, sizeof t);
    SendMessage(status, SB_SETTEXT, SBT_NOBORDERS | 255, (LPARAM)t);
    SendMessage(status, SB_SIMPLE, 1, 0L);
    UpdateWindow(status);
}
