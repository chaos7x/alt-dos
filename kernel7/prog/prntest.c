/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PRNTEST: Pruefprogramm fuers Drucken (printtest.py)
 *
 *   PRNTEST [Drucker]        zwei Seiten, ohne Name auf dem Standarddrucker
 *
 * Alles liegt in 1/100 Zoll auf dem Blatt, damit jeder Drucker dasselbe Bild geben muss.
 * Laeuft auch ohne Oberflaeche: gezeichnet wird nur in die Seitendatei. */
#include "atgui.h"
#include "lib.h"

static HDC dc;
static int dpi;
static int P(int v) { return v * dpi / 100; }

static void fill(int x, int y, int w, int h, DWORD c)
{
    RECT r = { P(x), P(y), P(x + w), P(y + h) };
    HBRUSH b = GuiCreateSolidBrush(c);
    GuiFillRect(dc, &r, b);
    GuiDeleteObject(b);
}
static HFONT font(const char *face, int points, int bold)
{
    static LOGFONT f;
    int i;
    f.lfHeight = -(points * dpi / 72);
    f.lfWeight = bold ? 700 : 400;
    for (i = 0; (f.lfFaceName[i] = face[i]) != 0; i++)
        ;
    return GuiCreateFontIndirect(&f);
}
static void text(int x, int y, const char *face, int points, int bold, const char *s)
{
    HFONT f = font(face, points, bold), old = GuiSelectObject(dc, f);
    GuiTextOut(dc, P(x), P(y), s, (int)lib_len(s));
    GuiSelectObject(dc, old);
    GuiDeleteObject(f);
}
/* 32 x 32: links rot, rechts blau, die Ecke oben links weiss */
static void picture(int x, int y)
{
    static BYTE head[40] = { 40, 0, 0, 0, 32, 0, 0, 0, 32, 0, 0, 0, 1, 0, 24 }, px[32][96];
    int i, k;
    for (i = 0; i < 32; i++)            /* ab der unteren Zeile, blau zuerst */
        for (k = 0; k < 32; k++) {
            px[i][3 * k] = k >= 16 || i >= 16 ? 255 : 0;
            px[i][3 * k + 1] = k < 16 && i >= 16 ? 255 : 0;
            px[i][3 * k + 2] = k < 16 ? 255 : 0;
        }
    GuiStretchDIBits(dc, P(x), P(y), P(100), P(100), 0, 0, 32, 32, px, sizeof px, head, sizeof head,
                     SRCCOPY);
}

int main(void)
{
    static const DWORD col[] = { 0x0000FF, 0x00FF00, 0xFF0000, 0xFFFF00, 0xFF00FF, 0x00FFFF,
                                 0x000000, 0x808080 };
    static char name[FAPI_ARGLEN];
    int i;
    RECT r;
    HPEN pen;
    DosGetArgs(name);
    for (i = 0; name[i] == ' '; i++)
        ;
    dc = GuiCreateDC("", name + i, "");
    if (!dc) {
        puts("GuiCreateDC\r\n");
        return 1;
    }
    dpi = GuiGetDeviceCaps(dc, LOGPIXELSX);
    if (GuiStartDoc(dc, "PRNTEST") <= 0 || GuiStartPage(dc) <= 0) {
        puts("GuiStartDoc\r\n");
        return 1;
    }
    for (i = 0; i < 8; i++)
        fill(50 + 80 * i, 50, 60, 50, col[i]);
    text(50, 130, "Arial", 14, 0, "\x8Epfel f\x81r die Stra\xE1" "e, 123");
    text(50, 200, "Times New Roman", 72, 1, "Gro\xE1");
    text(400, 200, "Courier New", 72, 0, "M");
    picture(50, 350);
    r = (RECT){ P(200), P(350), P(300), P(370) };
    GuiSetBkMode(dc, TRANSPARENT);
    GuiExtTextOut(dc, P(190), P(350), ETO_CLIPPED, &r, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", 30);
    GuiSetBkMode(dc, OPAQUE);
    GuiSetBkColor(dc, 0x00FFFF);
    text(200, 400, "Arial", 24, 0, "Gelber Grund");
    GuiSetBkColor(dc, 0xFFFFFF);
    pen = GuiSelectObject(dc, GuiCreatePen(0, P(3), 0));
    GuiMoveTo(dc, P(450), P(350));
    GuiLineTo(dc, P(550), P(450));
    GuiRectangle(dc, P(600), P(350), P(680), P(450));
    GuiDeleteObject(GuiSelectObject(dc, pen));
    GuiEndPage(dc);
    GuiStartPage(dc);
    fill(600, 600, 50, 50, 0);
    GuiEndPage(dc);
    if (GuiEndDoc(dc) <= 0)
        puts("GuiEndDoc\r\n");
    GuiDeleteDC(dc);
    return 0;
}
