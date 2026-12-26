/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * guifont.c - Schriftliste und Schriftdialog fuer Programme der Oberflaeche
 * (atgui.h)
 *
 * Eigener Teil der Kundenbibliothek wie guiclip.c: nur wer ihn braucht,
 * bindet ihn mit ein. Rueckrufe wie bei EnumFonts gibt es fuer FX-Programme
 * nicht, daher kommt die Liste am Stueck (Server: GnFontList, gui/misc.c).
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

static void get(void *d, WORD o, WORD n)
{
    BYTE *p = d;
    WORD i;
    for (i = 0; i < n; i++)
        p[i] = FP(o)[i];
}

WORD GuiFontList(char *buf, WORD n)
{
    WORD o, r;
    if (n > 8192) n = 8192;
    CALL(GnFontList); o = gbuf(n); gw(n);
    r = RW();
    get(buf, o, n);
    if (!r)
        buf[0] = 0;
    return r;
}

/* CHOOSEFONT (46 Byte) und LOGFONT in einem Puffer: der zweite Zeiger zeigt
   mit hinein, deshalb kein eigenes Argument */
BOOL GuiChooseFont(HWND owner, LOGFONT *lf, DWORD *color)
{
    WORD o, i;
    BYTE __far *c;
    CALL(ChooseFont); o = gbuf(46 + sizeof(LOGFONT));
    c = FP(o);
    for (i = 0; i < 46; i++)
        c[i] = 0;
    for (i = 0; i < sizeof(LOGFONT); i++)
        c[46 + i] = ((BYTE *)lf)[i];
    *(DWORD __far *)c = 46;
    *(WORD __far *)(c + 4) = owner;
    *(DWORD __far *)(c + 8) = ((DWORD)guii_csel << 16) | (o + 46);
    *(DWORD __far *)(c + 14) = 0x41UL | (color ? 0x100UL : 0);  /* SCREENFONTS |
                                           INITTOLOGFONTSTRUCT, EFFECTS   */
    if (color)
        *(DWORD __far *)(c + 18) = *color;
    if (!RW())
        return 0;
    get(lf, o + 46, sizeof(LOGFONT));
    if (color)
        *color = *(DWORD __far *)(FP(o) + 18);
    return 1;
}
