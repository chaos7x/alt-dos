/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * DRUCKEN - eine Seite ueber den Standarddrucker der Oberflaeche
 *
 * Gezeichnet wird auf den Drucker wie ins Fenster, nur sind die Punkte
 * kleiner: Groessen immer aus LOGPIXELSX/Y und HORZRES/VERTRES rechnen.
 * Der Spooler und das Druckmodul machen den Rest.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"

#define HORZRES     8                   /* GuiGetDeviceCaps: wie Windows  */
#define VERTRES     10
#define LOGPIXELSX  88
#define LOGPIXELSY  90

/* -> 0 = gedruckt, 1 = kein Drucker, 2 = abgebrochen oder Fehler */
static int drucken(void)
{
    static LOGFONT lf;
    HDC dc = GuiCreateDC(0, "", 0);     /* Standarddrucker                */
    HFONT f, alt;
    HPEN stift, astift;
    short b, h, dx, dy, i;
    int rc = 2;

    if (!dc)
        return 1;
    b = GuiGetDeviceCaps(dc, HORZRES);
    h = GuiGetDeviceCaps(dc, VERTRES);
    dx = GuiGetDeviceCaps(dc, LOGPIXELSX);
    dy = GuiGetDeviceCaps(dc, LOGPIXELSY);
    if (GuiStartDoc(dc, "SDK-Beispiel") > 0 && GuiStartPage(dc) > 0) {
        lf.lfHeight = -(dy / 3);        /* 24 Punkt = 1/3 Zoll            */
        lf.lfWeight = 700;
        scopy(lf.lfFaceName, "Arial", sizeof(lf.lfFaceName));
        f = GuiCreateFontIndirect(&lf);
        stift = GuiCreatePen(PS_SOLID, dx / 100 + 1, RGB(0, 0, 0));
        alt = GuiSelectObject(dc, f);
        astift = GuiSelectObject(dc, stift);
        GuiSelectObject(dc, GuiGetStockObject(NULL_BRUSH));
        GuiTextOut(dc, dx, dy, "Gedruckt mit dem AT-DOS-SDK", 27);
        for (i = 0; i < 5; i++)         /* Rahmen, je 1/8 Zoll enger      */
            GuiRectangle(dc, dx + i * (dx / 8), dy * 2 + i * (dy / 8),
                         b - dx - i * (dx / 8), h - dy - i * (dy / 8));
        GuiSelectObject(dc, astift);
        GuiSelectObject(dc, alt);
        GuiDeleteObject(stift);
        GuiDeleteObject(f);
        if (GuiEndPage(dc) > 0 && GuiEndDoc(dc) > 0)
            rc = 0;
    }
    GuiDeleteDC(dc);
    return rc;
}

void main(void)
{
    int rc;
    if (!GuiInit("DRUCKEN")) {
        puts("DRUCKEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    if (GuiMessageBox(0, "Eine Probeseite drucken?", "DRUCKEN",
                      MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
        rc = drucken();
        if (rc)
            GuiMessageBox(0, rc == 1 ? "Es ist kein Drucker eingerichtet." :
                          "Der Druck ist abgebrochen.", "DRUCKEN",
                          MB_OK | MB_ICONEXCLAMATION);
    }
    GuiTerm();
}
