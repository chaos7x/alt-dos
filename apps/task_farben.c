/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FARBEN - Probe der Farbtiefe der Oberflaeche (\DEMO, docs/GUI-NATIV.md)
 *
 * Zeigt die 256 Paletteneintraege (16 Grundfarben, 6x6x6-Wuerfel,
 * Graustufen, Weiss) als 16x16 Felder und darunter Verlaeufe Rot, Gruen,
 * Blau und Grau - mit 16 Farben erscheinen sie als Stufen der naechsten
 * Grundfarbe. Eigener Entwurf, FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"

static BYTE lv6(WORD k) { return (BYTE)(k * 51); }

/* RGB des Paletteneintrags i (Aufbau wie gui/gdi.c pal_rgb) */
static DWORD prgb(WORD i)
{
    static const DWORD base[16] = {
        0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL,
        0x800000UL, 0x800080UL, 0x808000UL, 0xC0C0C0UL,
        0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL,
        0xFF0000UL, 0xFF00FFUL, 0xFFFF00UL, 0xFFFFFFUL };
    BYTE v;
    if (i < 16)
        return base[i];
    if (i == 255)
        return 0xFFFFFFUL;
    if (i >= 232) {
        v = (BYTE)((i - 231) * 255 / 24);
        return RGB(v, v, v);
    }
    i -= 16;
    return RGB(lv6(i / 36), lv6((i / 6) % 6), lv6(i % 6));
}

static void box(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    WORD i;
    short n;
    static char t[40];
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        for (i = 0; i < 256; i++)
            box(dc, 8 + (i & 15) * 14, 8 + (i >> 4) * 14,
                8 + (i & 15) * 14 + 13, 8 + (i >> 4) * 14 + 13, prgb(i));
        for (i = 0; i < 64; i++) {      /* Verlaeufe zu je 64 Stufen    */
            BYTE v = (BYTE)(i * 4 + 3);
            short x = 240 + i * 3;
            box(dc, x, 8, x + 3, 50, RGB(v, 0, 0));
            box(dc, x, 58, x + 3, 100, RGB(0, v, 0));
            box(dc, x, 108, x + 3, 150, RGB(0, 0, v));
            box(dc, x, 158, x + 3, 200, RGB(v, v, v));
        }
        n = GuiGetDeviceCaps(dc, 12);   /* BITSPIXEL                    */
        {
            const char *a = n >= 16 ? "High Color (16 Bit)" : n >= 8 ? "256 Farben" :
                            "16 Farben (VGA)";
            WORD k = 0;
            while (*a) t[k++] = *a++;
            t[k] = 0;
            GuiTextOut(dc, 240, 212, t, (short)k);
        }
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HWND hw;
    if (!GuiInit("FARBEN")) {
        puts("FARBEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Farben", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hw = GuiCreateWindow(0, "Farben", "Farben", WS_OVERLAPPEDWINDOW, 60, 60, 450, 280, 0, 0, 0);
    GuiShowWindow(hw, SW_SHOWNORMAL);
    GuiUpdateWindow(hw);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
