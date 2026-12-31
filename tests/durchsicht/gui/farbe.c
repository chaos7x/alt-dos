/* SPDX-License-Identifier: GPL-2.0-or-later */
/* farbe.c - Wechsel der Farbtiefe zur Laufzeit: oben die 16 Grundfarben
 * als DIB ueber eine Speicher-Bitmap (wie die Symbole des Geraete-Managers),
 * darunter dieselben als Vollpinsel. Leertaste stellt die naechste Farbtiefe
 * ein. Gebaut und ausgewertet von farbe.sh */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
static struct { DWORD size; long w, h; WORD pl, bits; DWORD comp, sz; long xp, yp; DWORD used, imp;
                DWORD pal[16]; } bmi = {
    40, 16, 16, 1, 4, 0, 128, 0, 0, 16, 16,
    { 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
      0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF } };
static BYTE cell[128];
static const WORD tiefe[] = { 32, 16, 8, 32, 8, 16, 4, 16, 4, 8, 4, 32 };
static WORD nr;
static void malen(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps), m = GuiCreateCompatibleDC(dc);
    HBITMAP b = GuiCreateCompatibleBitmap(dc, 256, 16), o = GuiSelectObject(m, b);
    short i, k;
    for (i = 0; i < 16; i++) {
        RECT r;
        DWORD c = bmi.pal[i];
        HBRUSH br = GuiCreateSolidBrush((c & 0xFF) << 16 | (c & 0xFF00) | c >> 16);
        for (k = 0; k < 128; k++)
            cell[k] = (BYTE)(i << 4 | i);
        GuiStretchDIBits(m, i * 16, 0, 16, 16, 0, 0, 16, 16, cell, 128, &bmi, sizeof(bmi), SRCCOPY);
        r.left = i * 16; r.right = r.left + 16; r.top = 16; r.bottom = 32;
        GuiFillRect(dc, &r, br);
        GuiDeleteObject(br);
    }
    GuiBitBlt(dc, 0, 0, 256, 16, m, 0, 0, SRCCOPY);
    GuiSelectObject(m, o);
    GuiDeleteObject(b);
    GuiDeleteDC(m);
    GuiEndPaint(h, &ps);
}
static long proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_PAINT) {
        malen(h);
        return 0;
    }
    if (m == WM_CHAR && wp == ' ' && nr < sizeof(tiefe) / sizeof(tiefe[0])) {
        GuiChangeDisplay(tiefe[nr++], 640, 480);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
void main(void)
{
    MSG m;
    if (!GuiInit("Farbe"))
        DosExit(1);
    GuiRegisterClass("Farbe", proc, 0, 0, 0, 0);
    GuiCreateWindow(0, "Farbe", "", WS_POPUP | WS_VISIBLE, 0, 100, 256, 32, 0, 0, 0);
    while (GuiGetMessage(&m, 0, 0, 0)) {
        GuiTranslateMessage(&m);
        GuiDispatchMessage(&m);
    }
    DosExit(0);
}
