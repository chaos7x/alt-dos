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
/* Halbtonpalette von WinG: 256 Eintraege, 0-9 und 246-255 die 20
   Systemfarben, dazu der Wuerfel 6x6x6 (Stufen 0, 51 .. 255) in einer
   festen, unregelmaessigen Anordnung - Programme rastern selbst gegen
   diese Nummern (HALFTONE aus dem SDK). Platz des Wuerfeleintrags
   r + 6g + 36b, nachgelesen in HTTABLES.C (aWinGHalftoneTranslation)
   des WinG-SDK; Wuerfelfarben, die auf Systemfarben fallen, stehen dort
   schon. Freie Plaetze: Grau. */
static const BYTE __far ht_pos[216] = {
    0, 29, 30, 31, 32, 249, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44,
    45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 250, 250, 57, 58, 59, 251,
    60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77,
    78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 250, 90, 91, 92, 93, 94,
    95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 227,
    112, 113, 114, 115, 116, 117, 118, 119, 151, 120, 121, 122, 123, 124, 228, 125, 126, 229,
    133, 162, 135, 131, 132, 137, 166, 134, 140, 130, 136, 143, 138, 139, 174, 141, 142, 177,
    129, 144, 145, 146, 147, 148, 149, 150, 157, 152, 153, 154, 155, 156, 192, 158, 159, 160,
    161, 196, 163, 164, 165, 127, 199, 167, 168, 169, 170, 171, 172, 173, 207, 175, 176, 210,
    178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 224, 193, 194, 195,
    252, 252, 197, 198, 128, 253, 252, 200, 201, 202, 203, 204, 205, 206, 230, 208, 209, 231,
    211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 254, 223, 232, 225, 226, 255,
};
static const BYTE __far ht_sys[20][3] = {
    {0,0,0}, {128,0,0}, {0,128,0}, {128,128,0}, {0,0,128}, {128,0,128},
    {0,128,128}, {192,192,192}, {192,220,192}, {166,202,240},
    {255,251,240}, {160,160,164}, {128,128,128}, {255,0,0}, {0,255,0},
    {255,255,0}, {0,0,255}, {255,0,255}, {0,255,255}, {255,255,255}
};
static BYTE __far ht_lp[4 + 256 * 4];
WORD API CreatePalette(const void FAR *lp);
WORD API WinGCreateHalftonePalette(void)
{
    WORD i, r, g, b;
    BYTE FAR *e = ht_lp + 4;
    for (i = 0; i < 256; i++) {                 /* frei: Grau             */
        e[i * 4] = e[i * 4 + 1] = e[i * 4 + 2] = (BYTE)i;
        e[i * 4 + 3] = 0;
    }
    for (b = 0; b < 6; b++)
        for (g = 0; g < 6; g++)
            for (r = 0; r < 6; r++) {
                BYTE FAR *q = e + ht_pos[r + 6 * g + 36 * b] * 4;
                q[0] = (BYTE)(r * 51); q[1] = (BYTE)(g * 51); q[2] = (BYTE)(b * 51);
            }
    for (i = 0; i < 20; i++) {
        BYTE FAR *q = e + (i < 10 ? i : 236 + i) * 4;
        q[0] = ht_sys[i][0]; q[1] = ht_sys[i][1]; q[2] = ht_sys[i][2];
    }
    ht_lp[0] = 0; ht_lp[1] = 3;                 /* Version 300h           */
    ht_lp[2] = 0; ht_lp[3] = 1;                 /* 256 Eintraege          */
    return CreatePalette((const void FAR *)ht_lp);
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
