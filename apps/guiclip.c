/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * guiclip.c - Zwischenablage fuer Programme der Oberflaeche (atgui.h)
 *
 * Eigener Teil der Kundenbibliothek: nur Programme, die ihn brauchen,
 * binden ihn mit ein. Unter Win16 wandern Griffe globaler Bloecke in die
 * Ablage; ein FX-Programm erreicht die Bloecke der Oberflaeche nicht, daher
 * werden Daten hier kopiert - in Stuecken, weil ein Aufruf nur mitnimmt,
 * was ins gemeinsame Segment passt (Server: GnClipPut/GnClipGet,
 * gui/clipbd.c).
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

#define PART 8192                       /* Byte je Aufruf                 */

BOOL GuiOpenClipboard(HWND h) { CALL(OpenClipboard); gw(h); return RW(); }
BOOL GuiCloseClipboard(void) { CALL(CloseClipboard); return RW(); }
BOOL GuiEmptyClipboard(void) { CALL(EmptyClipboard); return RW(); }
BOOL GuiIsClipboardFormatAvailable(WORD fmt)
{
    CALL(IsClipboardFormatAvailable); gw(fmt); return RW();
}
WORD GuiEnumClipboardFormats(WORD fmt) { CALL(EnumClipboardFormats); gw(fmt); return RW(); }
short GuiCountClipboardFormats(void) { CALL(CountClipboardFormats); return (short)RW(); }
HWND GuiGetClipboardOwner(void) { CALL(GetClipboardOwner); return RW(); }
HWND GuiSetClipboardViewer(HWND h) { CALL(SetClipboardViewer); gw(h); return RW(); }
BOOL GuiChangeClipboardChain(HWND h, HWND next)
{
    CALL(ChangeClipboardChain); gw(h); gw(next); return RW();
}
WORD GuiRegisterClipboardFormat(const char *name)
{
    CALL(RegisterClipboardFormat); gfdat(name, slen(name) + 1); return RW();
}

/* CF_BITMAP, CF_PALETTE: Griff statt Daten; fmt mit h = 0: Daten erst auf
   WM_RENDERFORMAT liefern */
WORD GuiSetClipboardHandle(WORD fmt, WORD h)
{
    CALL(SetClipboardData); gw(fmt); gw(h); return RW();
}
WORD GuiGetClipboardHandle(WORD fmt) { CALL(GetClipboardData); gw(fmt); return RW(); }

static BOOL put(WORD fn, WORD fmt, DWORD total, DWORD off, const void __far *p, WORD n)
{
    const BYTE __far *b = p;
    WORD k;
    do {
        k = n > PART ? PART : n;
        gb(fn, GA_NW_GnClipPut, 0);
        gw(fmt);
        gw(HIWORD(total)); gw(LOWORD(total));
        gw(HIWORD(off)); gw(LOWORD(off));
        gfdat(b, k);
        gw(k);
        if (!RW())
            return 0;
        b += k;
        off += k;
        n -= k;
    } while (n);
    return 1;
}
BOOL GuiSetClipboardPart(WORD fmt, DWORD total, DWORD off, const void __far *p, WORD n)
{
    return put(GA_GnClipPut, fmt, total, off, p, n);
}
BOOL GuiSetClipboardFlat(WORD fmt, DWORD total, DWORD off, const void __far *p, WORD n)
{
    return put(GA_GnClipFPut, fmt, total, off, p, n);
}
BOOL GuiSetClipboardData(WORD fmt, const void __far *p, WORD n)
{
    return GuiSetClipboardPart(fmt, n, 0, p, n);
}

DWORD GuiGetClipboardSize(WORD fmt) { CALL(GnClipSize); gw(fmt); return gcall(); }
DWORD GuiGetClipboardFlatSize(WORD fmt) { CALL(GnClipFSize); gw(fmt); return gcall(); }

static WORD get(WORD fn, WORD fmt, DWORD off, void __far *buf, WORD n)
{
    BYTE __far *d = buf;
    WORD got = 0, k, r, o, i;
    while (got < n) {
        k = n - got > PART ? PART : n - got;
        gb(fn, GA_NW_GnClipGet, 0);
        gw(fmt);
        gw(HIWORD(off)); gw(LOWORD(off));
        o = gbuf(k);
        gw(k);
        r = RW();
        for (i = 0; i < r; i++)
            *d++ = FP(o)[i];
        got += r;
        off += r;
        if (r < k)
            break;
    }
    return got;
}
WORD GuiGetClipboardData(WORD fmt, DWORD off, void __far *buf, WORD n)
{
    return get(GA_GnClipGet, fmt, off, buf, n);
}
WORD GuiGetClipboardFlat(WORD fmt, DWORD off, void __far *buf, WORD n)
{
    return get(GA_GnClipFGet, fmt, off, buf, n);
}

/* ---- Inhalt zeigen (gui/clipvw.c) ---- */
short GuiGetClipboardFormatName(WORD fmt, char *buf, short n)
{
    WORD o;
    short r, i;
    if (n <= 0)
        return 0;
    CALL(GetClipboardFormatName); gw(fmt); o = gbuf(n); gw(n);
    r = (short)RW();
    for (i = 0; i < r && i < n - 1; i++)
        buf[i] = FP(o)[i];
    buf[i] = 0;
    return i;
}
DWORD GuiGetClipboardExtent(HWND h, WORD fmt)
{
    CALL(GnClipExtent); gw(h); gw(fmt); return gcall();
}
short GuiDrawClipboard(HWND h, HDC dc, WORD fmt, short x, short y, const RECT *clip)
{
    CALL(GnClipDraw); gw(h); gw(dc); gw(fmt); gw(x); gw(y); gfdat(clip, sizeof(RECT));
    return (short)RW();
}
