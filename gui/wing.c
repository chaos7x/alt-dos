/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - WinG 1.0 (WING.DLL) als eingebautes Modul.
 *
 * Wie bei Wine (dlls/wing, nur nachgelesen - der Code ist eigener) auf
 * GDI abgebildet: ein WinGDC ist eine Speicher-DC, eine WinGBitmap ein
 * DIB-Abschnitt (CreateDIBSection, gdi.c - die Bits gehoeren dem
 * Programm, auch ueber 64 KB in Kacheln), WinGBitBlt/WinGStretchBlt sind
 * BitBlt/StretchBlt. Ordinalzahlen 1001-1010 aus der Namenstabelle der
 * WING.DLL von Microsoft. Die WING.DLL des Programms wird nicht geladen
 * (sie braucht WINGDIB.DRV und DVA.386).
 *
 * Modell large mit -zc -zt0 -zdp wie g16x.c (nichts in DGROUP).
 */
#include "gui.h"

HDC     API CreateCompatibleDC(HDC h);
HBITMAP API CreateDIBSection(HDC hd, const BYTE FAR *bi, WORD use,
                             DWORD FAR *pbits, WORD sec, DWORD off);
WORD    API SetDIBColorTable(HDC h, WORD st, WORD n, const BYTE FAR *c);
WORD    API GetDIBColorTable(HDC h, WORD st, WORD n, BYTE FAR *c);
WORD    API CreateHalftonePalette(HDC h);
HBRUSH  API CreateSolidBrush(DWORD color);
BOOL    API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
BOOL    API StretchBlt(HDC hd, short x, short y, short w, short h, HDC hs,
                       short sx, short sy, short sw, short sh, DWORD rop);
DWORD   gdi_dsinfo(HGDIOBJ o, BYTE FAR *bi);

#define SRCCOPY 0x00CC0020UL

HDC API WinGCreateDC(void)
{
    return CreateCompatibleDC(0);
}
/* Empfehlung: 8 Bit, Zeilen oben zuerst (Hoehe -1) wie WinG unter
   Windows 3.1 */
BOOL API WinGRecommendDIBFormat(BYTE FAR *bi)
{
    if (!bi)
        return 0;
    fmemset(bi, 0, 40);
    *(DWORD FAR *)bi = 40;
    *(long FAR *)(bi + 4) = 1;
    *(long FAR *)(bi + 8) = -1;
    *(WORD FAR *)(bi + 12) = 1;
    *(WORD FAR *)(bi + 14) = 8;
    return 1;
}
HBITMAP API WinGCreateBitmap(HDC dc, const BYTE FAR *bi, DWORD FAR *bits)
{
    return CreateDIBSection(dc, bi, 0, bits, 0, 0);
}
DWORD API WinGGetDIBPointer(HBITMAP b, BYTE FAR *bi)
{
    return gdi_dsinfo(b, bi);
}
WORD API WinGGetDIBColorTable(HDC dc, WORD st, WORD n, BYTE FAR *c)
{
    return GetDIBColorTable(dc, st, n, c);
}
WORD API WinGSetDIBColorTable(HDC dc, WORD st, WORD n, const BYTE FAR *c)
{
    return SetDIBColorTable(dc, st, n, c);
}
WORD API WinGCreateHalftonePalette(void)
{
    return CreateHalftonePalette(0);
}
/* Halbtonpinsel: bei uns rastert GDI selbst (bfill) - ein einfacher Pinsel */
HBRUSH API WinGCreateHalftoneBrush(HDC dc, DWORD c, short type)
{
    (void)dc; (void)type;
    return CreateSolidBrush(c);
}
BOOL API WinGBitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy)
{
    return BitBlt(hd, x, y, w, h, hs, sx, sy, SRCCOPY);
}
BOOL API WinGStretchBlt(HDC hd, short x, short y, short w, short h, HDC hs,
                        short sx, short sy, short sw, short sh)
{
    return StretchBlt(hd, x, y, w, h, hs, sx, sy, sw, sh, SRCCOPY);
}
