/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WING32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand WING32"):
 * WinG 1.0 fuer 32-Bit-Programme, eigener Code nach dem veroeffentlichten
 * WING.H, wie gui/wing.c fuer 16 Bit. Eine WinG-Bitmap ist ein
 * DIB-Abschnitt (CreateDIBSection von GDI32), ein WinG-DC eine Speicher-DC.
 */
#define STRICT 1
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>

#define OL
typedef unsigned char  u8;
typedef unsigned long  u32;

static void copy(void *d, const void *s, u32 n)
{
    u8 *a = d;
    const u8 *b = s;
    while (n--)
        *a++ = *b++;
}

OL HDC WINAPI WinGCreateDC(void) { return CreateCompatibleDC(NULL); }
/* 8 Bit, Zeilen von oben (Hoehe -1) wie die 16-Bit-Fassung */
OL BOOL WINAPI WinGRecommendDIBFormat(BITMAPINFO *bi)
{
    u32 *p = (u32 *)bi, i;
    if (!bi)
        return FALSE;
    for (i = 0; i < 10; i++)
        p[i] = 0;
    bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi->bmiHeader.biWidth = 1;
    bi->bmiHeader.biHeight = -1;
    bi->bmiHeader.biPlanes = 1;
    bi->bmiHeader.biBitCount = 8;
    return TRUE;
}
OL HBITMAP WINAPI WinGCreateBitmap(HDC dc, const BITMAPINFO *bi, void **bits)
{
    void *p;
    HBITMAP b = bi ? CreateDIBSection(dc, bi, DIB_RGB_COLORS, &p, NULL, 0) : NULL;
    if (bits)
        *bits = b ? p : NULL;
    return b;
}
OL void *WINAPI WinGGetDIBPointer(HBITMAP b, BITMAPINFO *bi)
{
    DIBSECTION d;
    if (GetObjectA(b, sizeof(d), &d) != sizeof(d))
        return NULL;
    if (bi)
        copy(bi, &d.dsBmih, sizeof(BITMAPINFOHEADER));
    return d.dsBm.bmBits;
}
OL UINT WINAPI WinGGetDIBColorTable(HDC dc, UINT st, UINT n, RGBQUAD *c)
{
    return GetDIBColorTable(dc, st, n, c);
}
OL UINT WINAPI WinGSetDIBColorTable(HDC dc, UINT st, UINT n, const RGBQUAD *c)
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
static const u8 ht_pos[216] = {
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
static const u8 ht_sys[20][3] = {
    {0,0,0}, {128,0,0}, {0,128,0}, {128,128,0}, {0,0,128}, {128,0,128},
    {0,128,128}, {192,192,192}, {192,220,192}, {166,202,240},
    {255,251,240}, {160,160,164}, {128,128,128}, {255,0,0}, {0,255,0},
    {255,255,0}, {0,0,255}, {255,0,255}, {0,255,255}, {255,255,255}
};
OL HPALETTE WINAPI WinGCreateHalftonePalette(void)
{
    struct { WORD ver, n; PALETTEENTRY e[256]; } p;
    UINT i;
    p.ver = 0x300;
    p.n = 256;
    for (i = 0; i < 256; i++) {                 /* freie Plaetze: Grau    */
        p.e[i].peRed = p.e[i].peGreen = p.e[i].peBlue = (BYTE)i;
        p.e[i].peFlags = 0;
    }
    for (i = 0; i < 216; i++) {
        PALETTEENTRY *q = &p.e[ht_pos[i]];
        q->peRed = (BYTE)(i % 6 * 51);
        q->peGreen = (BYTE)(i / 6 % 6 * 51);
        q->peBlue = (BYTE)(i / 36 * 51);
    }
    for (i = 0; i < 20; i++) {
        PALETTEENTRY *q = &p.e[i < 10 ? i : 236 + i];
        q->peRed = ht_sys[i][0];
        q->peGreen = ht_sys[i][1];
        q->peBlue = ht_sys[i][2];
    }
    return CreatePalette((LOGPALETTE *)&p);
}
/* GDI rastert selbst: ein einfacher Pinsel */
OL HBRUSH WINAPI WinGCreateHalftoneBrush(HDC dc, COLORREF c, int type)
{
    (void)dc; (void)type;
    return CreateSolidBrush(c);
}
OL BOOL WINAPI WinGBitBlt(HDC hd, int x, int y, int w, int h, HDC hs, int sx, int sy)
{
    return BitBlt(hd, x, y, w, h, hs, sx, sy, SRCCOPY);
}
OL BOOL WINAPI WinGStretchBlt(HDC hd, int x, int y, int w, int h, HDC hs, int sx, int sy, int sw, int sh)
{
    return StretchBlt(hd, x, y, w, h, hs, sx, sy, sw, sh, SRCCOPY);
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)h; (void)why; (void)r;
    return TRUE;
}
