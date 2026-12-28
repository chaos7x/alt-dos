/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_GDI.EXE (docs/WIN16-TEST.md, Stufe 4):
 * GDI pixelgenau. Jeder Fall zeichnet in eine Speicher-Bitmap 64x48,
 * einmal monochrom (".m") und einmal bildschirmvertraeglich (".f"),
 * GetDIBits holt die Bits (1 bzw. 4 Bit je Punkt), ins Protokoll kommt
 * eine CRC-32 und die Fallnummer; das Bild selbst steht in GDI\nnnm.BMP
 * bzw. nnnf.BMP neben der EXE (tools/w16gdi.py zeigt Unterschiede).
 * Dazu Zahlenwerte (Regionen, Abbildungsmodi, GetNearestColor ...).
 * Text nur ohne Schrift (ExtTextOut mit ETO_OPAQUE und leerem Text) -
 * die Schriften sind verschieden. Ideen nach Wines gdi32-Tests (LGPL),
 * Code eigen.
 */
#include "w16log.h"

#define W 64
#define H 48

static HDC dm, df;                      /* Zeichenflaechen mono/farbig */
static HBITMAP bm, bf, om, of;
static HDC sm, sf;                      /* Quellen 16x16 mono/farbig   */
static HBITMAP sbm, sbf, osm, osf;
static char sfx;                        /* 'm' oder 'f'                */
static int ncase;
static char k[64], v[64];

static struct {
    BITMAPINFOHEADER h;
    RGBQUAD c[16];
} bi;
static BYTE bits[(W / 2) * H];          /* 4 Bit: 32 Byte je Zeile     */

static void fill(void FAR *p, int c, unsigned n)
{
    BYTE FAR *b = (BYTE FAR *)p;
    while (n--)
        *b++ = (BYTE)c;
}

#define NOBJ 64
static HGDIOBJ obj[NOBJ];
static int nobj;
static HGDIOBJ O(HGDIOBJ h)             /* nach dem Fall loeschen      */
{
    if (nobj < NOBJ)
        obj[nobj++] = h;
    return h;
}

static LPCSTR kk(LPCSTR n)              /* Schluessel mit .m/.f        */
{
    wsprintf(k, "%s.%c", n, sfx);
    return k;
}

static DWORD crc32(const BYTE FAR *p, unsigned n)
{
    DWORD c = 0xFFFFFFFFUL;
    int i;
    while (n--) {
        c ^= *p++;
        for (i = 0; i < 8; i++)
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
    }
    return ~c;
}

static void put16(BYTE *p, WORD x) { p[0] = (BYTE)x; p[1] = (BYTE)(x >> 8); }
static void put32(BYTE *p, DWORD x) { put16(p, LOWORD(x)); put16(p + 2, HIWORD(x)); }

/* Bits der Zeichenflaeche holen, CRC protokollieren, BMP schreiben */
static void snap(LPCSTR name)
{
    HDC d = sfx == 'm' ? dm : df;
    HBITMAP b = sfx == 'm' ? bm : bf;
    int bpp = sfx == 'm' ? 1 : 4, nc = 1 << bpp;
    unsigned row = sfx == 'm' ? W / 8 : W / 2, n = row * H;
    HDC s;
    HFILE f;
    static BYTE hd[14];
    static char fn[160];
    fill(&bi, 0, sizeof(bi));
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    bi.h.biWidth = W;
    bi.h.biHeight = H;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = bpp;
    SelectObject(d, sfx == 'm' ? om : of);  /* Bitmap freigeben         */
    s = GetDC(0);
    if (GetDIBits(s, b, 0, H, bits, (BITMAPINFO FAR *)&bi, DIB_RGB_COLORS) != H)
        fill(bits, 0xEE, n);
    ReleaseDC(0, s);
    SelectObject(d, b);
    ncase++;
    wsprintf(v, "%08lX #%03d", crc32(bits, n), ncase);
    lg_raw(kk(name), v);
    wsprintf(v, "GDI\\%03d%c.BMP", ncase, sfx);
    lg_dir(fn, v);
    f = _lcreat(fn, 0);
    if (f == HFILE_ERROR)
        return;
    hd[0] = 'B'; hd[1] = 'M';
    put32(hd + 2, 14UL + sizeof(BITMAPINFOHEADER) + nc * 4 + n);
    put32(hd + 6, 0);
    put32(hd + 10, 14UL + sizeof(BITMAPINFOHEADER) + nc * 4);
    _lwrite(f, (LPCSTR)hd, 14);
    bi.h.biSizeImage = n;
    _lwrite(f, (LPCSTR)&bi, sizeof(BITMAPINFOHEADER) + nc * 4);
    _lwrite(f, (LPCSTR)bits, n);
    _lclose(f);
}

typedef void (*CF)(HDC);

/* Fall auf beiden Flaechen: weiss loeschen, Zustand sichern, zeichnen */
static void run(LPCSTR name, CF fn)
{
    int i;
    for (i = 0; i < 2; i++) {
        HDC d = i ? df : dm;
        sfx = i ? 'f' : 'm';
        PatBlt(d, 0, 0, W, H, WHITENESS);
        SaveDC(d);
        nobj = 0;
        fn(d);
        RestoreDC(d, -1);
        while (nobj)
            DeleteObject(obj[--nobj]);
        snap(name);
    }
}

static HPEN pen(int st, int w, COLORREF c) { return (HPEN)O(CreatePen(st, w, c)); }
static HBRUSH brs(COLORREF c) { return (HBRUSH)O(CreateSolidBrush(c)); }
static void line(HDC d, int x1, int y1, int x2, int y2) { MoveTo(d, x1, y1); LineTo(d, x2, y2); }
static void lhalf(HDC d) { PatBlt(d, 0, 0, W / 2, H, BLACKNESS); }  /* links schwarz */

/* ---- Punkte und Linien ------------------------------------------------ */
static void c_pixel(HDC d)
{
    static const COLORREF c[8] = {
        RGB(0, 0, 0), RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255),
        RGB(128, 128, 128), RGB(192, 192, 192), RGB(200, 100, 50), RGB(255, 255, 0)
    };
    int i;
    for (i = 0; i < 8; i++) {
        wsprintf(v, "SetPixel.%d", i);
        lg_hex(kk(v), SetPixel(d, 4 + i * 7, 10, c[i]));
        wsprintf(v, "GetPixel.%d", i);
        lg_hex(kk(v), GetPixel(d, 4 + i * 7, 10));
    }
    lg_hex(kk("GetPixel.aussen"), GetPixel(d, W + 5, 3));
    lg_hex(kk("SetPixel.aussen"), SetPixel(d, -1, 3, 0));
}
static void c_lines(HDC d)
{
    line(d, 2, 2, 60, 2);
    line(d, 2, 4, 2, 44);
    line(d, 4, 4, 60, 44);
    line(d, 60, 6, 6, 40);
    line(d, 10, 10, 50, 14);
    line(d, 10, 20, 14, 46);
    line(d, 30, 30, 30, 30);
    line(d, 40, 30, 41, 31);
    line(d, 62, 46, 50, 46);
}
static void c_clipline(HDC d)
{
    line(d, -100, -100, 200, 150);
    line(d, -32000, 20, 32000, 21);
    line(d, 50, -500, 10, 500);
}
static void c_pen3(HDC d)
{
    SelectObject(d, pen(PS_SOLID, 3, RGB(0, 0, 0)));
    line(d, 5, 5, 58, 5);
    line(d, 5, 10, 5, 42);
    line(d, 10, 12, 58, 42);
    line(d, 20, 40, 21, 40);
}
static void c_pen5(HDC d)
{
    SelectObject(d, pen(PS_SOLID, 5, RGB(255, 0, 0)));
    line(d, 6, 8, 56, 8);
    line(d, 8, 14, 50, 40);
    SelectObject(d, GetStockObject(NULL_BRUSH));
    Rectangle(d, 34, 14, 60, 30);
}
static void c_styles(HDC d)
{
    static const int st[4] = { PS_DASH, PS_DOT, PS_DASHDOT, PS_DASHDOTDOT };
    int i;
    for (i = 0; i < 4; i++) {
        SelectObject(d, pen(st[i], 1, RGB(0, 0, 0)));
        line(d, 1, 3 + i * 4, 63, 3 + i * 4);
        line(d, 1 + i * 6, 20, 30 + i * 6, 47);
    }
    SetBkMode(d, OPAQUE);
    SetBkColor(d, RGB(128, 128, 128));
    SelectObject(d, pen(PS_DASH, 1, RGB(0, 0, 255)));
    line(d, 1, 19, 63, 19);
}
static void c_nullpen(HDC d)
{
    SelectObject(d, GetStockObject(NULL_PEN));
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Rectangle(d, 4, 4, 30, 20);
    Ellipse(d, 34, 4, 60, 30);
    SelectObject(d, pen(PS_INSIDEFRAME, 5, RGB(0, 0, 0)));
    SelectObject(d, GetStockObject(WHITE_BRUSH));
    Rectangle(d, 4, 24, 30, 46);
    Ellipse(d, 34, 32, 62, 47);
}
static void rop2(HDC d, COLORREF c)
{
    int i;
    lhalf(d);
    SelectObject(d, pen(PS_SOLID, 1, c));
    for (i = 1; i <= 16; i++) {
        SetROP2(d, i);
        line(d, 2, i * 2 + 4, 62, i * 2 + 4);
    }
    SetROP2(d, R2_XORPEN);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    Rectangle(d, 10, 1, 54, 12);
}
static void c_rop2b(HDC d) { rop2(d, RGB(0, 0, 0)); }
static void c_rop2w(HDC d) { rop2(d, RGB(255, 255, 255)); }
static void c_rop2r(HDC d) { rop2(d, RGB(255, 0, 0)); }

/* ---- Flaechen --------------------------------------------------------- */
static void c_rect(HDC d)
{
    Rectangle(d, 2, 2, 30, 20);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Rectangle(d, 34, 2, 62, 20);
    Rectangle(d, 60, 46, 40, 25);       /* gekippt                     */
    Rectangle(d, 5, 30, 6, 31);
    Rectangle(d, 5, 35, 7, 37);
    Rectangle(d, 10, 30, 13, 33);
    SelectObject(d, GetStockObject(LTGRAY_BRUSH));
    Rectangle(d, 16, 24, 36, 46);
}
static void c_round(HDC d)
{
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    RoundRect(d, 2, 2, 40, 30, 10, 8);
    RoundRect(d, 42, 2, 62, 46, 20, 20);
    RoundRect(d, 2, 34, 30, 46, 40, 40);
}
static void c_ellipse(HDC d)
{
    Ellipse(d, 2, 2, 30, 20);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Ellipse(d, 32, 2, 62, 46);
    Ellipse(d, 5, 25, 8, 28);
    Ellipse(d, 10, 30, 25, 31);
    Ellipse(d, 10, 34, 25, 36);
    Ellipse(d, 4, 38, 9, 47);
}
static void c_arc(HDC d)
{
    Arc(d, 2, 2, 40, 40, 40, 20, 20, 2);
    Arc(d, 30, 8, 62, 46, 30, 30, 62, 30);
    Arc(d, 4, 30, 20, 46, 12, 30, 12, 30);  /* ganzer Kreis           */
}
static void c_chord(HDC d)
{
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Chord(d, 2, 2, 40, 40, 40, 20, 2, 30);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    Chord(d, 34, 4, 62, 46, 62, 10, 34, 10);
}
static void c_pie(HDC d)
{
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Pie(d, 2, 2, 40, 40, 40, 20, 20, 2);
    SelectObject(d, GetStockObject(LTGRAY_BRUSH));
    Pie(d, 30, 8, 62, 46, 30, 8, 62, 46);
}
static const POINT star[5] = { { 32, 2 }, { 50, 46 }, { 4, 16 }, { 60, 16 }, { 14, 46 } };
static void c_polyalt(HDC d)
{
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    SetPolyFillMode(d, ALTERNATE);
    Polygon(d, star, 5);
}
static void c_polywind(HDC d)
{
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    SetPolyFillMode(d, WINDING);
    Polygon(d, star, 5);
}
static void c_polyline(HDC d)
{
    static const POINT p[6] = { { 2, 2 }, { 60, 4 }, { 8, 20 }, { 56, 30 }, { 4, 46 }, { 62, 46 } };
    static const POINT q[8] = { { 4, 4 }, { 28, 4 }, { 28, 28 }, { 4, 28 },
                                { 34, 10 }, { 60, 10 }, { 47, 44 }, { 34, 10 } };
    static const int n[2] = { 4, 4 };
    Polyline(d, p, 6);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    PolyPolygon(d, q, n, 2);
}

/* ---- Pinsel ----------------------------------------------------------- */
static void c_solid(HDC d)
{
    static const COLORREF c[8] = {
        RGB(128, 128, 128), RGB(192, 192, 192), RGB(200, 100, 50), RGB(255, 255, 0),
        RGB(0, 128, 0), RGB(100, 100, 255), RGB(64, 64, 64), RGB(240, 240, 240)
    };
    RECT r;
    int i;
    for (i = 0; i < 8; i++) {
        SetRect(&r, (i & 3) * 16, (i >> 2) * 24, (i & 3) * 16 + 16, (i >> 2) * 24 + 24);
        FillRect(d, &r, brs(c[i]));
    }
}
static void c_hatch(HDC d)
{
    RECT r;
    int i;
    PatBlt(d, 0, 24, W, 24, BLACKNESS);
    for (i = 0; i < 6; i++) {
        SetRect(&r, (i % 3) * 21, (i / 3) * 12, (i % 3) * 21 + 20, (i / 3) * 12 + 11);
        FillRect(d, &r, (HBRUSH)O(CreateHatchBrush(i, RGB(0, 0, 0))));
    }
    SetBkMode(d, TRANSPARENT);
    SelectObject(d, GetStockObject(NULL_PEN));
    for (i = 0; i < 6; i++) {
        SelectObject(d, O(CreateHatchBrush(i, RGB(255, 255, 255))));
        Rectangle(d, (i % 3) * 21, 24 + (i / 3) * 12, (i % 3) * 21 + 21, 24 + (i / 3) * 12 + 12);
    }
}
static const WORD pat8[8] = { 0x81, 0x42, 0x24, 0x18, 0x0F, 0xF0, 0x55, 0x33 };
static void c_pattern(HDC d)
{
    HBITMAP pb = (HBITMAP)O(CreateBitmap(8, 8, 1, 1, NULL));
    static BYTE pp[16];
    int i;
    RECT r;
    for (i = 0; i < 8; i++)
        pp[i * 2] = (BYTE)pat8[i];
    SetBitmapBits(pb, 16, pp);
    SetRect(&r, 1, 1, 30, 30);
    FillRect(d, &r, (HBRUSH)O(CreatePatternBrush(pb)));
    SetTextColor(d, RGB(255, 0, 0));
    SetBkColor(d, RGB(0, 0, 255));
    SetRect(&r, 33, 1, 63, 30);
    FillRect(d, &r, (HBRUSH)O(CreatePatternBrush(pb)));
    SetBkColor(d, RGB(255, 255, 255));
    SetTextColor(d, RGB(0, 0, 0));
    {
        HBRUSH b = (HBRUSH)O(CreatePatternBrush(pb));
        UnrealizeObject(b);
        SetBrushOrg(d, 3, 2);
        SetRect(&r, 1, 33, 63, 47);
        FillRect(d, &r, b);
    }
}
static void c_patblt(HDC d)
{
    static const DWORD rop[8] = { PATCOPY, PATINVERT, DSTINVERT, BLACKNESS,
                                  WHITENESS, 0x00A000C9L, 0x00FA0089L, 0x000A0329L };
    int i;
    lhalf(d);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    for (i = 0; i < 8; i++)
        PatBlt(d, 4, 2 + i * 5, 56, 4, rop[i]);
}
static void c_frame(HDC d)
{
    RECT r;
    lhalf(d);
    SetRect(&r, 4, 4, 60, 20);
    FrameRect(d, &r, (HBRUSH)GetStockObject(GRAY_BRUSH));
    SetRect(&r, 20, 10, 44, 30);
    InvertRect(d, &r);
    SetRect(&r, 6, 24, 58, 44);
    DrawFocusRect(d, &r);
    SetRect(&r, 40, 34, 30, 40);        /* gekippt                     */
    InvertRect(d, &r);
}
static void c_opaque(HDC d)             /* ExtTextOut ohne Text        */
{
    RECT r;
    SetBkColor(d, RGB(0, 0, 0));
    SetRect(&r, 4, 4, 30, 20);
    ExtTextOut(d, 4, 4, ETO_OPAQUE, &r, "", 0, NULL);
    SetBkColor(d, RGB(128, 128, 128));
    SetRect(&r, 34, 10, 60, 44);
    ExtTextOut(d, 0, 0, ETO_OPAQUE, &r, NULL, 0, NULL);
    SetBkColor(d, RGB(0, 0, 255));
    SetRect(&r, 4, 24, 30, 46);
    ExtTextOut(d, 0, 0, ETO_OPAQUE | ETO_CLIPPED, &r, "", 0, NULL);
}

/* Rasterung einfarbiger Pinsel: je Bild 48 Farben als 8x8-Felder
   (Reihenfolge der Tabelle dith[], zeilenweise 8 je Zeile) */
#define NDITH 432
static COLORREF dithc(int i)
{
    static const BYTE l5[5] = { 0, 64, 128, 192, 255 };
    if (i < 33)                         /* Grau 0, 8, ... 248, 255      */
        return i == 32 ? RGB(255, 255, 255) : RGB(i * 8, i * 8, i * 8);
    i -= 33;
    if (i < 125)                        /* Gitter 5x5x5                 */
        return RGB(l5[i / 25], l5[(i / 5) % 5], l5[i % 5]);
    i -= 125;
    if (i < 48) {                       /* Rampen R, G, B in 16er-Schritten */
        BYTE x = (BYTE)((i % 16) * 16 + 8);
        return i < 16 ? RGB(x, 0, 0) : i < 32 ? RGB(0, x, 0) : RGB(0, 0, x);
    }
    i -= 48;
    if (i < 64)                         /* Grau 0, 2, ... 126: Reihenfolge */
        return RGB(i * 2, i * 2, i * 2);    /* der Punkte im Raster    */
    i -= 64;
    if (i < 64)                         /* (255, 4k, 0): Reihenfolge im */
        return RGB(255, i * 4, 0);      /* hellen Teil                 */
    i -= 64;
    return RGB((i * 167 + 13) & 255, (i * 91 + 71) & 255, (i * 53 + 29) & 255);   /* gemischt */
}
static int dpage;
static void c_dith(HDC d)
{
    int i, n;
    RECT r;
    for (i = 0; i < 48; i++) {
        n = dpage * 48 + i;
        if (n >= NDITH)
            break;
        SetRect(&r, (i & 7) * 8, (i >> 3) * 8, (i & 7) * 8 + 8, (i >> 3) * 8 + 8);
        FillRect(d, &r, brs(dithc(n)));
    }
}

/* ---- Bitmaps ---------------------------------------------------------- */
static void c_bitblt(HDC d)
{
    static const DWORD rop[12] = { SRCCOPY, SRCPAINT, SRCAND, SRCINVERT,
                                   SRCERASE, NOTSRCCOPY, NOTSRCERASE, MERGECOPY,
                                   MERGEPAINT, PATPAINT, PATCOPY, 0x00B8074AL };
    int i;
    lhalf(d);
    PatBlt(d, 0, 0, W, 6, BLACKNESS);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    for (i = 0; i < 12; i++)
        BitBlt(d, (i & 3) * 16, (i >> 2) * 16, 16, 16, sm, 0, 0, rop[i]);
}
static void c_bltcol(HDC d)             /* farbige Quelle              */
{
    lhalf(d);
    BitBlt(d, 0, 0, 16, 16, sf, 0, 0, SRCCOPY);
    BitBlt(d, 24, 0, 16, 16, sf, 0, 0, SRCINVERT);
    BitBlt(d, 44, 4, 16, 16, sf, 0, 0, SRCAND);
    SetBkColor(sf, RGB(255, 0, 0));     /* farbig -> mono: Bk wird weiss */
    BitBlt(d, 0, 24, 16, 16, sf, 0, 0, SRCCOPY);
    SetBkColor(sf, RGB(0, 0, 255));
    BitBlt(d, 20, 24, 16, 16, sf, 0, 0, SRCCOPY);
    SetBkColor(sf, RGB(255, 255, 255));
    BitBlt(d, 40, 24, 16, 16, sf, 4, 4, SRCPAINT);
}
static void c_bltmono(HDC d)            /* mono -> farbig mit Text/Bk  */
{
    SetTextColor(d, RGB(255, 0, 0));
    SetBkColor(d, RGB(0, 255, 0));
    BitBlt(d, 0, 0, 16, 16, sm, 0, 0, SRCCOPY);
    SetTextColor(d, RGB(128, 128, 128));
    SetBkColor(d, RGB(0, 0, 255));
    BitBlt(d, 20, 0, 16, 16, sm, 0, 0, SRCCOPY);
    SetTextColor(d, RGB(255, 255, 255));
    SetBkColor(d, RGB(0, 0, 0));
    BitBlt(d, 40, 0, 16, 16, sm, 0, 0, SRCCOPY);
    BitBlt(d, 0, 20, 16, 16, sm, 8, 8, SRCCOPY);   /* teils ausserhalb */
    BitBlt(d, 56, 40, 16, 16, sm, 0, 0, SRCCOPY);
    BitBlt(d, 20, 20, 30, 20, d, 0, 0, SRCCOPY);   /* auf sich selbst  */
}
static void c_stretch(HDC d)
{
    lhalf(d);
    StretchBlt(d, 0, 0, 32, 24, sm, 0, 0, 16, 16, SRCCOPY);
    SetStretchBltMode(d, BLACKONWHITE);
    StretchBlt(d, 34, 0, 8, 8, sm, 0, 0, 16, 16, SRCCOPY);
    SetStretchBltMode(d, WHITEONBLACK);
    StretchBlt(d, 44, 0, 8, 8, sm, 0, 0, 16, 16, SRCCOPY);
    SetStretchBltMode(d, COLORONCOLOR);
    StretchBlt(d, 54, 0, 8, 8, sm, 0, 0, 16, 16, SRCCOPY);
    StretchBlt(d, 34 + 15, 10, -15, 15, sm, 0, 0, 16, 16, SRCCOPY);   /* gespiegelt */
    StretchBlt(d, 0, 26, 24, 20, sf, 0, 0, 16, 16, SRCCOPY);
    StretchBlt(d, 30, 28, 33, 5, sm, 0, 0, 16, 16, NOTSRCCOPY);
    StretchBlt(d, 30, 36, 33, 11, sm, 3, 3, 7, 5, SRCINVERT);
}
static struct {
    BITMAPINFOHEADER h;
    RGBQUAD c[16];
} di;
static BYTE dbits[8 * 8];
static void dib_hdr(int bpp, int w, int h)
{
    static const BYTE col[16][3] = {
        { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 },
        { 0, 0, 128 }, { 128, 0, 128 }, { 0, 128, 128 }, { 192, 192, 192 },
        { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 },
        { 0, 0, 255 }, { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 }
    };
    int i;
    fill(&di, 0, sizeof(di));
    di.h.biSize = sizeof(BITMAPINFOHEADER);
    di.h.biWidth = w;
    di.h.biHeight = h;
    di.h.biPlanes = 1;
    di.h.biBitCount = bpp;
    for (i = 0; i < 16; i++) {
        di.c[i].rgbRed = col[i][0];
        di.c[i].rgbGreen = col[i][1];
        di.c[i].rgbBlue = col[i][2];
    }
    if (bpp == 1) {                     /* rot/blau                    */
        di.c[0].rgbRed = 255; di.c[0].rgbGreen = 0; di.c[0].rgbBlue = 0;
        di.c[1].rgbRed = 0; di.c[1].rgbGreen = 0; di.c[1].rgbBlue = 255;
    }
}
/* SetDIBitsToDevice auf eine Speicher-DC: Windows 3.1 (VGA-Treiber)
   liefert -1 und zeichnet nichts, AT-DOS zeichnet (abweich.txt). Daher
   in eine eigene Bitmap gleicher Art, damit das Bild von d nur
   StretchDIBits zeigt; gemessen wird die Rueckgabe */
static int sdtd(HDC d, int x, int y, WORD st, WORD n)
{
    HBITMAP b = (HBITMAP)O(CreateCompatibleBitmap(d, 64, 48));
    HDC t = CreateCompatibleDC(d);
    HBITMAP ob = SelectObject(t, b);
    int r = SetDIBitsToDevice(t, x, y, 8, 8, 0, 0, st, n, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS);
    SelectObject(t, ob);
    DeleteDC(t);
    return r;
}
static void c_dib4(HDC d)
{
    int x, y;
    dib_hdr(4, 8, 8);                   /* 4 Byte je Zeile             */
    for (y = 0; y < 8; y++)
        for (x = 0; x < 4; x++)
            dbits[y * 4 + x] = (BYTE)((((y * 2 + x * 2) & 15) << 4) | ((y * 2 + x * 2 + 1) & 15));
    lg_num(kk("DIB4.SetDIBitsToDevice"), sdtd(d, 2, 2, 0, 8));
    lg_num(kk("DIB4.StretchDIBits"), StretchDIBits(d, 14, 2, 32, 24, 0, 0, 8, 8, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS, SRCCOPY));
    StretchDIBits(d, 48, 2, 14, 40, 2, 2, 4, 5, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS, SRCCOPY);
    lg_num(kk("DIB4.SetDIBitsToDevice.teil"), sdtd(d, 2, 30, 2, 4));
}
static void c_dib1(HDC d)
{
    int y;
    dib_hdr(1, 8, 8);                   /* 4 Byte je Zeile (DWORD)     */
    fill(dbits, 0, sizeof(dbits));
    for (y = 0; y < 8; y++)
        dbits[y * 4] = (BYTE)pat8[y];
    StretchDIBits(d, 2, 2, 24, 24, 0, 0, 8, 8, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS, SRCCOPY);
    lg_num(kk("DIB1.SetDIBitsToDevice"), sdtd(d, 30, 2, 0, 8));
    lhalf(d);
    StretchDIBits(d, 2, 28, 40, 16, 0, 0, 8, 8, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS, SRCINVERT);
}
static void c_setdib(HDC d)             /* SetDIBits in eine Bitmap    */
{
    HBITMAP b = (HBITMAP)O(CreateCompatibleBitmap(d, 8, 8));
    HDC t = CreateCompatibleDC(d);
    HBITMAP ob;
    int x, y;
    dib_hdr(4, 8, 8);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 4; x++)
            dbits[y * 4 + x] = (BYTE)(((x + y) & 1) ? 0x9C : 0xF0);
    lg_num(kk("SetDIBits"), SetDIBits(d, b, 0, 8, dbits, (BITMAPINFO FAR *)&di, DIB_RGB_COLORS));
    ob = SelectObject(t, b);
    StretchBlt(d, 4, 4, 40, 40, t, 0, 0, 8, 8, SRCCOPY);
    SelectObject(t, ob);
    DeleteDC(t);
}
static void c_flood(HDC d)
{
    SelectObject(d, GetStockObject(NULL_BRUSH));
    Ellipse(d, 2, 2, 40, 40);
    Rectangle(d, 44, 4, 62, 44);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    lg_num(kk("FloodFill"), FloodFill(d, 20, 20, RGB(0, 0, 0)));
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    lg_num(kk("ExtFloodFill"), ExtFloodFill(d, 50, 20, RGB(255, 255, 255), FLOODFILLSURFACE));
    lg_num(kk("FloodFill.aussen"), FloodFill(d, 100, 20, RGB(0, 0, 0)));
}

/* ---- Abbildungsmodi --------------------------------------------------- */
static void c_aniso(HDC d)
{
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 100, 100);
    SetViewportExt(d, 64, -48);
    SetViewportOrg(d, 0, 48);
    Rectangle(d, 10, 10, 90, 50);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Ellipse(d, 60, 60, 95, 95);
    line(d, 0, 0, 100, 100);
}
static void c_iso(HDC d)
{
    SetMapMode(d, MM_ISOTROPIC);
    SetWindowExt(d, 100, 50);
    SetViewportExt(d, 64, 48);
    SetWindowOrg(d, -10, -5);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    Rectangle(d, 0, 0, 80, 40);
    line(d, 0, 0, 80, 40);
}
static void c_orgs(HDC d)
{
    SetViewportOrg(d, 10, 8);
    SetWindowOrg(d, 4, -2);
    Rectangle(d, 0, 0, 30, 20);
    OffsetViewportOrg(d, 20, 10);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Ellipse(d, 0, 0, 20, 20);
}
static void maps(void)
{
    HDC d = dm;
    POINT p[2];
    DWORD r;
    lg_group("GDI.Map");
    SaveDC(d);
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 100, 100);
    SetViewportExt(d, 64, -48);
    SetViewportOrg(d, 0, 48);
    p[0].x = 50; p[0].y = 50; p[1].x = 33; p[1].y = 99;
    LPtoDP(d, p, 2);
    wsprintf(v, "%d,%d %d,%d", p[0].x, p[0].y, p[1].x, p[1].y);
    lg_raw("aniso.LPtoDP", v);
    p[0].x = 10; p[0].y = 10; p[1].x = 63; p[1].y = 1;
    DPtoLP(d, p, 2);
    wsprintf(v, "%d,%d %d,%d", p[0].x, p[0].y, p[1].x, p[1].y);
    lg_raw("aniso.DPtoLP", v);
    r = GetViewportExt(d);
    wsprintf(v, "%d,%d", (int)LOWORD(r), (int)HIWORD(r));
    lg_raw("aniso.ViewportExt", v);
    SetMapMode(d, MM_ISOTROPIC);
    SetWindowExt(d, 100, 50);
    SetViewportExt(d, 64, 48);
    r = GetViewportExt(d);
    wsprintf(v, "%d,%d", (int)LOWORD(r), (int)HIWORD(r));
    lg_raw("iso.ViewportExt", v);
    r = GetWindowExt(d);
    wsprintf(v, "%d,%d", (int)LOWORD(r), (int)HIWORD(r));
    lg_raw("iso.WindowExt", v);
    p[0].x = 100; p[0].y = 50;
    LPtoDP(d, p, 1);
    wsprintf(v, "%d,%d", p[0].x, p[0].y);
    lg_raw("iso.LPtoDP", v);
    lg_num("SetMapMode.alt", SetMapMode(d, MM_TEXT));
    lg_num("GetMapMode", GetMapMode(d));
    r = SetViewportOrg(d, 5, 6);
    wsprintf(v, "%d,%d", (int)LOWORD(r), (int)HIWORD(r));
    lg_raw("SetViewportOrg.alt", v);
    r = OffsetWindowOrg(d, 3, -4);
    wsprintf(v, "%d,%d", (int)LOWORD(r), (int)HIWORD(r));
    lg_raw("OffsetWindowOrg.alt", v);
    p[0].x = 0; p[0].y = 0;
    LPtoDP(d, p, 1);
    wsprintf(v, "%d,%d", p[0].x, p[0].y);
    lg_raw("Org.LPtoDP", v);
    SetMapMode(d, MM_LOMETRIC);
    p[0].x = 254; p[0].y = 254;
    LPtoDP(d, p, 1);
    lg_env("LOMETRIC.LPtoDP.x", p[0].x);
    lg_env("LOMETRIC.LPtoDP.y", p[0].y);
    RestoreDC(d, -1);
    lg_num("SaveDC.1", SaveDC(d));
    lg_num("SaveDC.2", SaveDC(d));
    lg_num("RestoreDC.-1", RestoreDC(d, -1));
    lg_num("RestoreDC.1", RestoreDC(d, 1));
    lg_num("RestoreDC.leer", RestoreDC(d, -1));
}

/* ---- Regionen und Clipping ------------------------------------------- */
static HRGN rr(int a, int b, int c, int e) { return (HRGN)O(CreateRectRgn(a, b, c, e)); }
static void c_rgnfill(HDC d)
{
    HRGN e = (HRGN)O(CreateEllipticRgn(2, 2, 40, 30));
    HRGN r = (HRGN)O(CreateRoundRectRgn(34, 4, 62, 46, 12, 12));
    HRGN c = rr(0, 0, 1, 1);
    FillRgn(d, e, (HBRUSH)GetStockObject(BLACK_BRUSH));
    FrameRgn(d, r, (HBRUSH)GetStockObject(BLACK_BRUSH), 2, 1);
    CombineRgn(c, e, r, RGN_XOR);
    OffsetRgn(c, 0, 14);
    InvertRgn(d, c);
}
static void c_clip(HDC d)
{
    HRGN e = (HRGN)O(CreateEllipticRgn(4, 4, 60, 44));
    SelectClipRgn(d, e);
    ExcludeClipRect(d, 20, 10, 44, 20);
    IntersectClipRect(d, 0, 0, 50, 48);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Rectangle(d, 0, 0, W, H);
    SelectClipRgn(d, NULL);
    line(d, 0, 46, 63, 46);
}
static void c_cliporg(HDC d)            /* Clip in Geraetekoordinaten  */
{
    HRGN r = rr(10, 10, 40, 30);
    SetViewportOrg(d, 8, 6);
    SelectClipRgn(d, r);
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    Rectangle(d, -8, -6, 60, 40);
    OffsetClipRgn(d, 15, 12);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Ellipse(d, 0, 0, 56, 42);
}
static void rgnbox(LPCSTR n, HRGN h)
{
    RECT r;
    int t = GetRgnBox(h, &r);
    wsprintf(v, "%d %d,%d,%d,%d", t, r.left, r.top, r.right, r.bottom);
    lg_raw(n, v);
}
static void regions(void)
{
    HRGN a, b, c;
    RECT r;
    lg_group("GDI.Rgn");
    nobj = 0;
    a = rr(0, 0, 20, 20);
    b = rr(10, 10, 30, 30);
    c = rr(0, 0, 0, 0);
    rgnbox("leer.Box", c);
    lg_num("AND", CombineRgn(c, a, b, RGN_AND));
    rgnbox("AND.Box", c);
    lg_num("OR", CombineRgn(c, a, b, RGN_OR));
    rgnbox("OR.Box", c);
    lg_num("XOR", CombineRgn(c, a, b, RGN_XOR));
    lg_num("DIFF", CombineRgn(c, a, b, RGN_DIFF));
    rgnbox("DIFF.Box", c);
    lg_num("COPY", CombineRgn(c, a, NULL, RGN_COPY));
    lg_num("AND.leer", CombineRgn(c, a, rr(40, 40, 50, 50), RGN_AND));
    rgnbox("AND.leer.Box", c);
    lg_num("OR.gleich", CombineRgn(c, a, rr(0, 0, 20, 20), RGN_OR));
    lg_num("OR.nebenan", CombineRgn(c, a, rr(20, 0, 40, 20), RGN_OR));
    rgnbox("OR.nebenan.Box", c);
    lg_num("PtInRegion.innen", PtInRegion(a, 5, 5));
    lg_num("PtInRegion.rand.r", PtInRegion(a, 20, 5));
    lg_num("PtInRegion.rand.l", PtInRegion(a, 0, 0));
    SetRect(&r, 19, 19, 25, 25);
    lg_num("RectInRegion.teils", RectInRegion(a, &r));
    SetRect(&r, 20, 20, 25, 25);
    lg_num("RectInRegion.daneben", RectInRegion(a, &r));
    lg_num("EqualRgn.ja", EqualRgn(a, rr(0, 0, 20, 20)));
    lg_num("EqualRgn.nein", EqualRgn(a, b));
    lg_num("OffsetRgn", OffsetRgn(b, -10, 5));
    rgnbox("OffsetRgn.Box", b);
    a = (HRGN)O(CreateEllipticRgn(0, 0, 21, 15));
    rgnbox("Ellipse.Box", a);
    lg_num("Ellipse.Pt.10,0", PtInRegion(a, 10, 0));
    lg_num("Ellipse.Pt.0,7", PtInRegion(a, 0, 7));
    lg_num("Ellipse.Pt.1,1", PtInRegion(a, 1, 1));
    lg_num("Ellipse.Pt.20,7", PtInRegion(a, 20, 7));
    a = rr(30, 30, 10, 10);
    rgnbox("gekippt.Box", a);
    SetRectRgn(a, 5, 6, 7, 8);
    rgnbox("SetRectRgn.Box", a);
    SaveDC(dm);
    lg_num("SelectClipRgn", SelectClipRgn(dm, b));
    lg_num("GetClipBox", GetClipBox(dm, &r));
    wsprintf(v, "%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
    lg_raw("GetClipBox.r", v);
    lg_num("ExcludeClipRect", ExcludeClipRect(dm, 2, 18, 5, 20));
    lg_num("IntersectClipRect.leer", IntersectClipRect(dm, 40, 40, 50, 50));
    lg_num("PtVisible", PtVisible(dm, 45, 45));
    lg_num("SelectClipRgn.NULL", SelectClipRgn(dm, NULL));
    GetClipBox(dm, &r);
    wsprintf(v, "%d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
    lg_raw("GetClipBox.ohne", v);
    SetRect(&r, 60, 40, 70, 50);
    lg_num("RectVisible.teils", RectVisible(dm, &r));
    RestoreDC(dm, -1);
    /* 90 wachsende Rechtecke ausschliessen und dazwischen fuellen
       (Verlauf des Multimedia Viewers): alles wird schwarz */
    {
        HDC m = CreateCompatibleDC(NULL);
        HBITMAP b0, bt = CreateBitmap(96, 96, 1, 1, NULL);
        int i, x, y, k = 0, weiss = 0;
        b0 = SelectObject(m, bt);
        PatBlt(m, 0, 0, 96, 96, WHITENESS);
        for (i = 1; i <= 90; i++) {
            PatBlt(m, 0, 0, i, i, BLACKNESS);
            k = ExcludeClipRect(m, 0, 0, i, i);
        }
        lg_num("Winkel.Art", k);
        PatBlt(m, 0, 0, 96, 96, BLACKNESS);
        SelectClipRgn(m, NULL);
        for (y = 0; y < 96; y++)
            for (x = 0; x < 96; x++)
                if (GetPixel(m, x, y))
                    weiss++;
        lg_num("Winkel.weiss", weiss);
        SelectObject(m, b0);
        DeleteDC(m);
        DeleteObject(bt);
    }
    while (nobj)
        DeleteObject(obj[--nobj]);
}

static void colors(void)
{
    static const COLORREF c[8] = {
        RGB(128, 128, 128), RGB(192, 192, 192), RGB(200, 100, 50), RGB(250, 250, 10),
        RGB(0, 100, 0), RGB(100, 100, 255), RGB(64, 64, 64), RGB(130, 0, 0)
    };
    int i;
    lg_group("GDI.Farbe");
    for (i = 0; i < 8; i++) {
        wsprintf(v, "Nearest.f.%d", i);
        lg_hex(v, GetNearestColor(df, c[i]));
        wsprintf(v, "Nearest.m.%d", i);
        lg_hex(v, GetNearestColor(dm, c[i]));
    }
    lg_env("BITSPIXEL", GetDeviceCaps(df, BITSPIXEL));
    lg_env("PLANES", GetDeviceCaps(df, PLANES));
    lg_num("mono.BITSPIXEL", GetDeviceCaps(dm, BITSPIXEL) * GetDeviceCaps(dm, PLANES));
    lg_hex("SetTextColor.alt", SetTextColor(dm, RGB(1, 2, 3)));
    lg_hex("GetTextColor", GetTextColor(dm));
    SetTextColor(dm, 0);
    lg_hex("SetBkColor.alt", SetBkColor(dm, RGB(4, 5, 6)));
    SetBkColor(dm, RGB(255, 255, 255));
    lg_num("SetROP2.alt", SetROP2(dm, R2_NOT));
    SetROP2(dm, R2_COPYPEN);
    lg_num("GetBkMode", GetBkMode(dm));
    lg_num("GetPolyFillMode", GetPolyFillMode(dm));
    lg_num("GetStretchBltMode", GetStretchBltMode(dm));
}

/* Farbabbildung: GetNearestColor ueber ein Gitter 9x9x9 - je (R,G) eine
   Zeile mit 9 Zeichen fuer B: Nummer der VGA-Grundfarbe (0-F) bzw. 0/1
   fuer mono, '?' fuer andere Werte */
static const BYTE lv[9] = { 0, 32, 64, 96, 128, 160, 192, 224, 255 };
static const COLORREF vga[16] = {
    RGB(0, 0, 0), RGB(128, 0, 0), RGB(0, 128, 0), RGB(128, 128, 0),
    RGB(0, 0, 128), RGB(128, 0, 128), RGB(0, 128, 128), RGB(192, 192, 192),
    RGB(128, 128, 128), RGB(255, 0, 0), RGB(0, 255, 0), RGB(255, 255, 0),
    RGB(0, 0, 255), RGB(255, 0, 255), RGB(0, 255, 255), RGB(255, 255, 255)
};
static void colortab(void)
{
    int r, g, b, i, f;
    COLORREF c;
    char m[12], q[12];
    lg_group("GDI.Farbtab");
    for (r = 0; r < 9; r++)
        for (g = 0; g < 9; g++) {
            for (b = 0; b < 9; b++) {
                c = GetNearestColor(df, RGB(lv[r], lv[g], lv[b]));
                q[b] = '?';
                for (i = 0; i < 16; i++)
                    if (c == vga[i])
                        q[b] = (char)(i < 10 ? '0' + i : 'A' + i - 10);
                c = GetNearestColor(dm, RGB(lv[r], lv[g], lv[b]));
                m[b] = c == 0 ? '0' : c == RGB(255, 255, 255) ? '1' : '?';
            }
            q[9] = m[9] = 0;
            f = wsprintf(v, "%d.%d.f", lv[r], lv[g]);
            v[f - 1] = 'f';
            lg_raw(v, q);
            v[f - 1] = 'm';
            lg_raw(v, m);
        }
}

/* Punktauswahl beim Strecken/Stauchen (COLORONCOLOR): Quelle mit den 16
   Grundfarben je Spalte bzw. Zeile, Ziel 1 Punkt breit/hoch; Wert = Nummer
   der Quellspalte je Zielpunkt. M = gespiegelt (negative Breite, Ziel ab
   x = 0, gelesen 0..D), B/W = BLACKONWHITE/WHITEONBLACK, D = StretchDIBits */
static char sidx(COLORREF c)
{
    int i;
    for (i = 0; i < 16; i++)
        if (c == vga[i])
            return (char)(i < 10 ? '0' + i : 'A' + i - 10);
    return '?';
}
static struct {
    BITMAPINFOHEADER h;
    RGBQUAD c[16];
} sdi;
static BYTE sdb[8];
static void smrow(char t, int o, int s, int dd)
{
    char q[44];
    int x, n = t == 'M' ? dd + 1 : dd;
    PatBlt(df, 0, 0, 48, 48, WHITENESS);
    if (t == 'D')
        StretchDIBits(df, 0, 0, dd, 1, 0, 0, s, 1, sdb, (BITMAPINFO FAR *)&sdi, DIB_RGB_COLORS, SRCCOPY);
    else if (t == 'M')
        StretchBlt(df, dd, 0, -dd, 1, sf, 0, 0, s, 1, SRCCOPY);
    else if (o)
        StretchBlt(df, 0, 0, 1, dd, sf, 0, 0, 1, s, SRCCOPY);
    else
        StretchBlt(df, 0, 0, dd, 1, sf, 0, 0, s, 1, SRCCOPY);
    for (x = 0; x < n; x++)
        q[x] = sidx(GetPixel(df, o ? 0 : x, o ? x : 0));
    q[n] = 0;
    wsprintf(v, "%c.%d.%d", t, s, dd);
    lg_raw(v, q);
}
/* wie smrow fuer einfarbige Wege (m = mono -> mono, k = farbig -> mono,
   n = mono -> farbig): Nummer der Quellspalte in vier Durchgaengen je
   Bit (Quelle weiss, wenn das Bit gesetzt ist), Ziel weiss = Bit */
static char sbt[5][41][41];
static void stretchbits(char t, HDC sq, HDC dz)
{
    static const int ss[5] = { 3, 4, 5, 7, 16 };
    int i, o, dd, b, x, y;
    SaveDC(dz);
    SetStretchBltMode(dz, COLORONCOLOR);
    SetBkColor(sq, RGB(255, 255, 255));
    SetTextColor(dz, RGB(0, 0, 0));
    SetBkColor(dz, RGB(255, 255, 255));
    for (o = 0; o < 2; o++) {
        for (i = 0; i < 5; i++)
            for (dd = 1; dd <= 40; dd++)
                for (x = 0; x < 41; x++)
                    sbt[i][dd][x] = 0;
        for (b = 0; b < 4; b++) {
            for (x = 0; x < 16; x++)
                for (y = 0; y < 16; y++)
                    SetPixel(sq, x, y, ((o ? y : x) >> b) & 1 ? RGB(255, 255, 255) : RGB(0, 0, 0));
            for (i = 0; i < 5; i++)
                for (dd = 1; dd <= 40; dd++) {
                    if (o)
                        StretchBlt(dz, 0, 0, 1, dd, sq, 0, 0, 1, ss[i], SRCCOPY);
                    else
                        StretchBlt(dz, 0, 0, dd, 1, sq, 0, 0, ss[i], 1, SRCCOPY);
                    for (x = 0; x < dd; x++)
                        if (GetPixel(dz, o ? 0 : x, o ? x : 0) == RGB(255, 255, 255))
                            sbt[i][dd][x] |= 1 << b;
                }
        }
        for (i = 0; i < 5; i++)
            for (dd = 1; dd <= 40; dd++) {
                char FAR *q = sbt[i][dd];
                for (x = 0; x < dd; x++)
                    q[x] = (char)(q[x] < 10 ? '0' + q[x] : 'A' + q[x] - 10);
                q[dd] = 0;
                wsprintf(v, "%c%c.%d.%d", t, o ? 'V' : 'H', ss[i], dd);
                lg_raw(v, q);
            }
    }
    RestoreDC(dz, -1);
}

static void stretchmap(void)
{
    static const int ss[6] = { 2, 3, 4, 5, 7, 16 };
    int i, x, y, dd, o;
    lg_group("GDI.Stretch");
    SaveDC(df);
    SetStretchBltMode(df, COLORONCOLOR);
    for (o = 0; o < 2; o++) {
        for (x = 0; x < 16; x++)
            for (y = 0; y < 16; y++)
                SetPixel(sf, x, y, vga[o ? y : x]);
        for (i = 0; i < 6; i++)
            for (dd = 1; dd <= 40; dd++)
                smrow((char)(o ? 'V' : 'H'), o, ss[i], dd);
    }
    for (x = 0; x < 16; x++)
        for (y = 0; y < 16; y++)
            SetPixel(sf, x, y, vga[x]);
    for (dd = 1; dd <= 20; dd++) {
        smrow('M', 0, 16, dd);
        smrow('M', 0, 5, dd);
    }
    SetStretchBltMode(df, BLACKONWHITE);
    for (dd = 1; dd <= 12; dd++)
        smrow('B', 0, 16, dd);
    SetStretchBltMode(df, WHITEONBLACK);
    for (dd = 1; dd <= 12; dd++)
        smrow('W', 0, 16, dd);
    SetStretchBltMode(df, COLORONCOLOR);
    sdi.h.biSize = sizeof(BITMAPINFOHEADER);
    sdi.h.biWidth = 16;
    sdi.h.biHeight = 1;
    sdi.h.biPlanes = 1;
    sdi.h.biBitCount = 4;
    for (i = 0; i < 16; i++) {
        sdi.c[i].rgbRed = GetRValue(vga[i]);
        sdi.c[i].rgbGreen = GetGValue(vga[i]);
        sdi.c[i].rgbBlue = GetBValue(vga[i]);
    }
    for (i = 0; i < 8; i++)
        sdb[i] = (BYTE)((i * 2) << 4 | (i * 2 + 1));
    for (i = 2; i < 6; i++)
        for (dd = 1; dd <= 40; dd++)
            smrow('D', 0, ss[i], dd);
    RestoreDC(df, -1);
    stretchbits('m', sm, dm);
    stretchbits('k', sf, dm);
    stretchbits('n', sm, df);
}

/* Gleichstand duenner Linien je Richtung: Linie von (20,20) um (dx,dy),
   Wert = Versatz der Nebenachse je Schritt der Hauptachse ('a' + 10 +
   Versatz, '-' kein Punkt, '+' mehrere); Endpunkt fehlt (LineTo) */
static void linemap(void)
{
    static const signed char vec[6][2] = { {8,2}, {8,4}, {8,6}, {2,8}, {4,8}, {6,8} };
    int i, sg, k, o, n, hit, mx, x, y;
    char q[24];
    lg_group("GDI.Linie");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    for (i = 0; i < 6; i++)
        for (sg = 0; sg < 4; sg++) {
            int dx = (sg & 1) ? -vec[i][0] : vec[i][0], dy = (sg & 2) ? -vec[i][1] : vec[i][1];
            mx = vec[i][0] > vec[i][1];
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            MoveTo(dm, 20, 20);
            LineTo(dm, 20 + dx, 20 + dy);
            n = mx ? vec[i][0] : vec[i][1];
            for (k = 0; k <= n; k++) {
                hit = 0;
                q[k] = '-';
                for (o = -10; o <= 10; o++) {
                    x = mx ? 20 + ((sg & 1) ? -k : k) : 20 + o;
                    y = mx ? 20 + o : 20 + ((sg & 2) ? -k : k);
                    if (GetPixel(dm, x, y) == 0) {
                        q[k] = hit ? '+' : (char)('a' + 10 + o);
                        hit = 1;
                    }
                }
            }
            q[n + 1] = 0;
            wsprintf(v, "%d.%d", dx, dy);
            lg_raw(v, q);
        }
}

/* Ellipsen mit Abbildung (Map.ANISO): je Geraetezeile linker und
   rechter Rand ('0' + x, '-' = leer), schwarzer Pinsel und Stift */
static void ellmap(void)
{
    static const short cs[8][8] = {     /* vx, vy, ox, oy, l, t, r, b */
        { 64, -48, 0, 48, 60, 60, 95, 95 }, { 64, 48, 0, 0, 10, 10, 45, 45 },
        { 48, 64, 0, 0, 5, 5, 60, 40 }, { 100, 100, 0, 0, 10, 10, 40, 30 },
        { 32, 48, 0, 0, 10, 20, 90, 70 }, { 64, -48, 0, 48, 10, 40, 80, 90 },
        { -64, 48, 64, 0, 10, 10, 50, 60 }, { 50, 30, 0, 0, 0, 0, 99, 99 } };
    int i, x, y, n, L, R;
    char q[2 * H + 2];
    lg_group("GDI.EllMap");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    SelectObject(dm, GetStockObject(BLACK_BRUSH));
    for (i = 0; i < 8; i++) {
        PatBlt(dm, 0, 0, W, H, WHITENESS);
        SetMapMode(dm, MM_ANISOTROPIC);
        SetWindowExt(dm, 100, 100);
        SetViewportExt(dm, cs[i][0], cs[i][1]);
        SetViewportOrg(dm, cs[i][2], cs[i][3]);
        Ellipse(dm, cs[i][4], cs[i][5], cs[i][6], cs[i][7]);
        SetMapMode(dm, MM_TEXT);
        SetViewportOrg(dm, 0, 0);
        n = 0;
        for (y = 0; y < H; y++) {
            L = R = -1;
            for (x = 0; x < W; x++)
                if (GetPixel(dm, x, y) == 0) {
                    if (L < 0) L = x;
                    R = x;
                }
            q[n++] = (char)(L < 0 ? '-' : '0' + L);
            q[n++] = (char)(R < 0 ? '-' : '0' + R);
        }
        q[n] = 0;
        wsprintf(v, "%d", i);
        lg_raw(v, q);
    }
}

/* Ellipsen verschiedener Groesse (Regel des Mittelpunktverfahrens):
   je Zeile der linke Rand ('0' + x, '-' = leer) */
static void ellsize(void)
{
    static const char ws[14] = { 5, 8, 11, 14, 17, 20, 23, 26, 29, 33, 40, 47, 55, 62 };
    static const char hs[10] = { 5, 9, 13, 17, 21, 25, 30, 36, 42, 47 };
    int i, j, x, y, n;
    char q[H + 2];
    lg_group("GDI.EllSize");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    SelectObject(dm, GetStockObject(BLACK_BRUSH));
    for (i = 0; i < 14; i++)
        for (j = 0; j < 10; j++) {
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            Ellipse(dm, 0, 0, ws[i], hs[j]);
            n = 0;
            for (y = 0; y < hs[j]; y++) {
                for (x = 0; x <= ws[i] / 2; x++)
                    if (GetPixel(dm, x, y) == 0)
                        break;
                q[n++] = (char)(x > ws[i] / 2 ? '-' : '0' + x);
            }
            q[n] = 0;
            wsprintf(v, "%d.%d", ws[i], hs[j]);
            lg_raw(v, q);
        }
}

/* flache und schmale Ellipsen (Rest der Regel): linker Rand je Zeile */
static void ellflach(void)
{
    static const char ws[19] = { 5, 6, 7, 8, 9, 10, 12, 14, 16, 19, 22, 25, 29, 33, 38, 44, 50, 57, 62 };
    int i, j, x, y, n, w, h;
    char q[H + 2];
    lg_group("GDI.EllFlach");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    SelectObject(dm, GetStockObject(BLACK_BRUSH));
    for (i = 0; i < 19; i++)
        for (j = 3; j <= 12; j++) {
            w = ws[i]; h = j;
            if (i >= 14) { w = j; h = 20 + (i - 14) * 6; } /* schmal, hoch */
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            Ellipse(dm, 0, 0, w, h);
            n = 0;
            for (y = 0; y < h; y++) {
                for (x = 0; x <= w / 2; x++)
                    if (GetPixel(dm, x, y) == 0)
                        break;
                q[n++] = (char)(x > w / 2 ? '-' : '0' + x);
            }
            q[n] = 0;
            wsprintf(v, "%d.%d", w, h);
            lg_raw(v, q);
        }
}

/* rechter Rand je Zeile ('0' + x, '-' = leer) bei gerader Breite */
static void ellrechts(void)
{
    static const char ws[9] = { 6, 8, 10, 14, 20, 28, 36, 44, 56 };
    static const char hs[8] = { 5, 8, 11, 15, 20, 27, 35, 47 };
    int i, j, x, y, n;
    char q[H + 2];
    lg_group("GDI.EllRechts");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    SelectObject(dm, GetStockObject(BLACK_BRUSH));
    for (i = 0; i < 9; i++)
        for (j = 0; j < 8; j++) {
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            Ellipse(dm, 0, 0, ws[i], hs[j]);
            n = 0;
            for (y = 0; y < hs[j]; y++) {
                for (x = ws[i] - 1; x >= ws[i] / 2; x--)
                    if (GetPixel(dm, x, y) == 0)
                        break;
                q[n++] = (char)(x < ws[i] / 2 ? '-' : '0' + x);
            }
            q[n] = 0;
            wsprintf(v, "%d.%d", ws[i], hs[j]);
            lg_raw(v, q);
        }
}

/* Ellipse mit breitem Stift: je Zeile aussen links, Loch links, Loch
   rechts, aussen rechts ('0' + x, '-' = keins); weisser Pinsel */
static void ringrows(char *q)
{
    int x, y, n = 0, a[4];
    for (y = 0; y < H; y++) {
        a[0] = a[1] = a[2] = a[3] = -1;
        for (x = 0; x < W; x++) {
            int bl = GetPixel(dm, x, y) == 0;
            if (bl && a[0] < 0) a[0] = x;
            if (bl) a[3] = x;
            if (a[0] >= 0 && !bl && a[1] < 0) a[1] = x;
            if (a[1] >= 0 && bl && x > a[1] && a[2] < 0) a[2] = x - 1;
        }
        if (a[2] < 0) a[1] = -1;
        q[n++] = (char)(a[0] < 0 ? '-' : '0' + a[0]);
        q[n++] = (char)(a[1] < 0 ? '-' : '0' + a[1]);
        q[n++] = (char)(a[2] < 0 ? '-' : '0' + a[2]);
        q[n++] = (char)(a[3] < 0 ? '-' : '0' + a[3]);
    }
    q[n] = 0;
}
static void ellring(void)
{
    static const char sz[6][2] = { { 28, 15 }, { 21, 21 }, { 40, 30 }, { 17, 33 }, { 50, 20 }, { 33, 44 } };
    int i, k, w, h, o;
    char q[4 * H + 2];
    lg_group("GDI.EllRing");
    SelectObject(dm, GetStockObject(WHITE_BRUSH));
    for (k = 0; k < 4; k++)
        for (i = 0; i < 6; i++) {
            HPEN p = CreatePen((k & 1) ? PS_INSIDEFRAME : PS_SOLID, (k & 2) ? 5 : 3, RGB(0, 0, 0));
            HPEN op = SelectObject(dm, p);
            w = sz[i][0]; h = sz[i][1]; o = 3;
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            Ellipse(dm, o, 2, o + w, 2 + h);
            SelectObject(dm, op);
            DeleteObject(p);
            ringrows(q);
            wsprintf(v, "%d.%d.%d", k, w, h);
            lg_raw(v, q);
        }
}

/* Runde Ecken und elliptische Regionen (24.12.2026): RoundRect mit
   0 NULL-, 1 duennem Stift, 2 PS_SOLID 3, 3 PS_SOLID 4, 4 PS_INSIDEFRAME 3,
   5 CreateRoundRectRgn, 6 CreateEllipticRgn, 7 Ellipse ohne Stift; je
   Breite, Hoehe, Ecke; Zeilen wie EllRing */
static void formen(void)
{
    static const char sz[6][4] = {
        { 41, 31, 11, 9 }, { 40, 30, 20, 15 }, { 28, 21, 3, 3 },
        { 33, 40, 33, 40 }, { 24, 17, 1, 8 }, { 22, 26, 4, 7 }
    };
    int i, k, w, h, cw, ch;
    char q[4 * H + 2];
    lg_group("GDI.Formen");
    for (k = 0; k < 8; k++)
        for (i = 0; i < 6; i++) {
            HPEN p = CreatePen(k == 0 || k == 7 ? PS_NULL : k == 4 ? PS_INSIDEFRAME : PS_SOLID,
                               k == 2 || k == 4 ? 3 : k == 3 ? 4 : 1, RGB(0, 0, 0));
            HPEN op = SelectObject(dm, p);
            HBRUSH ob = SelectObject(dm, GetStockObject(k >= 1 && k <= 4 ? WHITE_BRUSH : BLACK_BRUSH));
            w = sz[i][0]; h = sz[i][1]; cw = sz[i][2]; ch = sz[i][3];
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            if (k < 5)
                RoundRect(dm, 3, 2, 3 + w, 2 + h, cw, ch);
            else if (k == 7)
                Ellipse(dm, 3, 2, 3 + w, 2 + h);
            else {
                HRGN r = k == 5 ? CreateRoundRectRgn(3, 2, 3 + w, 2 + h, cw, ch)
                                : CreateEllipticRgn(3, 2, 3 + w, 2 + h);
                PaintRgn(dm, r);
                DeleteObject(r);
            }
            SelectObject(dm, ob);
            SelectObject(dm, op);
            DeleteObject(p);
            ringrows(q);
            wsprintf(v, "%d.%d.%d.%d", k, w, h, cw);
            lg_raw(v, q);
        }
}

/* Boegen (24.12.2026): 0 Arc, 1 Chord, 2 Pie mit 0 duennem Stift,
   1 PS_SOLID 2, 2 PS_SOLID 3, 3 PS_SOLID 5, 4 PS_INSIDEFRAME 3, 5 ohne
   Stift (schwarzer Pinsel), 6 duenn mit R2_NOT (schwarzer Pinsel); je
   Groesse und Zielpunkte ab der Mitte. L: Linie mit rundem Stift 6.
   Zeilen wie EllRing */
static void bogen(void)
{
    static const signed char sz[4][6] = {
        { 40, 30, 80, -30, -40, -70 }, { 33, 36, 0, 40, 20, -9 },
        { 21, 17, -30, 5, 50, 45 }, { 38, 24, -7, -6, 3, -50 }
    };
    static const char st[7][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 5 }, { 6, 3 }, { 5, 1 }, { 0, 1 } };
    int f, i, k, w, h, l, t, mx, my;
    HPEN p, op;
    HBRUSH ob;
    char q[4 * H + 2];
    lg_group("GDI.Bogen");
    for (f = 0; f < 4; f++)
        for (k = 0; k < 7; k++)
            for (i = 0; i < 4; i++) {
                if ((f == 0 && k == 5) || (f == 3 && k))
                    continue;
                w = sz[i][0]; h = sz[i][1];
                l = 5; t = 5;
                mx = l + (w - 1) / 2; my = t + (h - 1) / 2;
                p = CreatePen(f == 3 ? PS_SOLID : st[k][0], f == 3 ? 6 : st[k][1], RGB(0, 0, 0));
                op = SelectObject(dm, p);
                ob = SelectObject(dm, GetStockObject(k >= 5 ? BLACK_BRUSH : WHITE_BRUSH));
                PatBlt(dm, 0, 0, W, H, WHITENESS);
                if (k == 6)
                    SetROP2(dm, R2_NOT);
                if (f == 0)
                    Arc(dm, l, t, l + w, t + h, mx + sz[i][2], my + sz[i][3], mx + sz[i][4], my + sz[i][5]);
                else if (f == 1)
                    Chord(dm, l, t, l + w, t + h, mx + sz[i][2], my + sz[i][3], mx + sz[i][4], my + sz[i][5]);
                else if (f == 2)
                    Pie(dm, l, t, l + w, t + h, mx + sz[i][2], my + sz[i][3], mx + sz[i][4], my + sz[i][5]);
                else {
                    MoveTo(dm, l + (i & 1 ? w : 0), t);
                    LineTo(dm, l + (i & 1 ? 0 : w), t + h / (i + 1));
                }
                SetROP2(dm, R2_COPYPEN);
                SelectObject(dm, ob);
                SelectObject(dm, op);
                DeleteObject(p);
                ringrows(q);
                if (f == 3)
                    wsprintf(v, "L.%d", i);
                else
                    wsprintf(v, "%d.%d.%d", f, k, i);
                lg_raw(v, q);
            }
}

/* Gestrichelte Kanten (24.12.2026): 0 Rectangle, 1 Chord, 2 Pie,
   3 RoundRect, 4 Polygon je Linienstil 1-4 und Groesse; Windows zaehlt
   das Muster ueber die Ecken weiter. Je Zeile 32 Punkte als 8 Hexziffern */
static void kanten(void)
{
    static const signed char sz[3][6] = {
        { 29, 21, 40, -30, -20, 5 }, { 24, 18, 3, 40, 30, 4 }, { 15, 20, -20, -9, 10, 30 }
    };
    int f, i, k, w, h, mx, my, x, y, n, b;
    HPEN p, op;
    HBRUSH ob = SelectObject(dm, GetStockObject(WHITE_BRUSH));
    POINT pt[3];
    char q[4 * H + 2];
    lg_group("GDI.Kanten");
    for (f = 0; f < 5; f++)
        for (k = 1; k <= 4; k++)
            for (i = 0; i < 3; i++) {
                w = sz[i][0]; h = sz[i][1];
                mx = 2 + (w - 1) / 2; my = 2 + (h - 1) / 2;
                p = CreatePen(k, 1, RGB(0, 0, 0));
                op = SelectObject(dm, p);
                PatBlt(dm, 0, 0, W, H, WHITENESS);
                if (f == 0)
                    Rectangle(dm, 2, 2, 2 + w, 2 + h);
                else if (f == 1)
                    Chord(dm, 2, 2, 2 + w, 2 + h, mx + sz[i][2], my + sz[i][3], mx + sz[i][4], my + sz[i][5]);
                else if (f == 2)
                    Pie(dm, 2, 2, 2 + w, 2 + h, mx + sz[i][2], my + sz[i][3], mx + sz[i][4], my + sz[i][5]);
                else if (f == 3)
                    RoundRect(dm, 2, 2, 2 + w, 2 + h, 11, 9);
                else {
                    pt[0].x = 2; pt[0].y = 2;
                    pt[1].x = 1 + w; pt[1].y = 2 + i * 3;
                    pt[2].x = 6; pt[2].y = 1 + h;
                    Polygon(dm, pt, 3);
                }
                SelectObject(dm, op);
                DeleteObject(p);
                n = 0;
                for (y = 0; y < 24; y++)
                    for (x = 0; x < 32; x += 4) {
                        b = 0;
                        for (mx = 0; mx < 4; mx++)
                            b = b * 2 + (GetPixel(dm, x + mx, y) == 0);
                        q[n++] = (char)(b < 10 ? '0' + b : 'A' + b - 10);
                    }
                q[n] = 0;
                wsprintf(v, "%d.%d.%d", f, k, i);
                lg_raw(v, q);
            }
    SelectObject(dm, ob);
}

/* Linienstile: Punkte entlang der Linie ('#' gezeichnet, '.' nicht),
   Weg nach derselben Regel wie GDI.Linie (von oben nach unten gezogen,
   Gleichstand ohne Schritt); Faelle: Start, Richtung, Steigung, Folge */
static void stilpath(LPCSTR key, int x0, int y0, int x1, int y1)
{
    char q[64];
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = y1 < y0, n = 0;
    while ((x0 != x1 || y0 != y1) && n < 60) {
        q[n++] = GetPixel(dm, x0, y0) == 0 ? '#' : '.';
        if (dx >= dy) { x0 += sx; e += 2 * dy; if (e > dx) { y0 += sy; e -= 2 * dx; } }
        else { y0 += sy; e += 2 * dx; if (e > dy) { x0 += sx; e -= 2 * dy; } }
    }
    q[n] = 0;
    lg_raw(key, q);
}
static void stilmap(void)
{
    static const int st[4] = { PS_DASH, PS_DOT, PS_DASHDOT, PS_DASHDOTDOT };
    static const signed char ln[11][4] = {
        { 0, 2, 48, 2 }, { 1, 2, 49, 2 }, { 5, 2, 53, 2 }, { 50, 2, 2, 2 },
        { 2, 0, 2, 44 }, { 2, 44, 2, 0 }, { 0, 0, 40, 40 }, { 0, 0, 48, 12 },
        { 0, 0, 40, 30 }, { 0, 0, 12, 44 }, { 40, 0, 0, 30 }
    };
    int i, j;
    char key[16];
    lg_group("GDI.Stil");
    for (i = 0; i < 4; i++) {
        SelectObject(dm, pen(st[i], 1, RGB(0, 0, 0)));
        for (j = 0; j < 11; j++) {
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            MoveTo(dm, ln[j][0], ln[j][1]);
            LineTo(dm, ln[j][2], ln[j][3]);
            wsprintf(key, "%d.%d", st[i], j);
            stilpath(key, ln[j][0], ln[j][1], ln[j][2], ln[j][3]);
        }
        /* Folge: zweites LineTo setzt das Muster fort? */
        PatBlt(dm, 0, 0, W, H, WHITENESS);
        MoveTo(dm, 0, 2);
        LineTo(dm, 21, 2);
        LineTo(dm, 50, 2);
        wsprintf(key, "%d.folge", st[i]);
        stilpath(key, 0, 2, 50, 2);
        PatBlt(dm, 0, 0, W, H, WHITENESS);
        MoveTo(dm, 0, 2);
        LineTo(dm, 21, 2);
        MoveTo(dm, 21, 2);
        LineTo(dm, 50, 2);
        wsprintf(key, "%d.neu", st[i]);
        stilpath(key, 0, 2, 50, 2);
        SelectObject(dm, GetStockObject(BLACK_PEN));
        while (nobj)
            DeleteObject(obj[--nobj]);
    }
    /* einfarbig: Stiftfarbe und Lueckenfarbe (OPAQUE) je Farbe (Stufen
       0/128/255 je Kanal, dazu C0C0C0): '1' = weiss */
    {
        static const BYTE lvl[3] = { 0, 128, 255 };
        char pq[32], bq[32];
        int r, g, b, n = 0;
        COLORREF c;
        SaveDC(dm);
        SetBkMode(dm, OPAQUE);
        for (r = 0; r < 4; r++)
            for (g = 0; g < 3; g++)
                for (b = 0; b < 3; b++) {
                    if (r == 3 && (g || b))
                        continue;
                    c = r == 3 ? RGB(192, 192, 192) : RGB(lvl[r], lvl[g], lvl[b]);
                    PatBlt(dm, 0, 0, W, H, BLACKNESS);
                    SelectObject(dm, pen(PS_SOLID, 1, c));
                    line(dm, 0, 2, 20, 2);
                    pq[n] = GetPixel(dm, 1, 2) ? '1' : '0';
                    SelectObject(dm, pen(PS_DOT, 1, RGB(0, 0, 0)));
                    SetBkColor(dm, c);
                    line(dm, 0, 4, 20, 4);
                    bq[n] = GetPixel(dm, 5, 4) ? '1' : '0';
                    n++;
                    SelectObject(dm, GetStockObject(BLACK_PEN));
                    while (nobj)
                        DeleteObject(obj[--nobj]);
                }
        pq[n] = bq[n] = 0;
        RestoreDC(dm, -1);
        lg_raw("Mono.Stift", pq);
        lg_raw("Mono.Luecke", bq);
    }
}

static void setup(void)
{
    HDC s = GetDC(0);
    bm = CreateBitmap(W, H, 1, 1, NULL);
    bf = CreateCompatibleBitmap(s, W, H);
    dm = CreateCompatibleDC(s);
    df = CreateCompatibleDC(s);
    om = SelectObject(dm, bm);
    of = SelectObject(df, bf);
    sbm = CreateBitmap(16, 16, 1, 1, NULL);
    sbf = CreateCompatibleBitmap(s, 16, 16);
    sm = CreateCompatibleDC(s);
    sf = CreateCompatibleDC(s);
    osm = SelectObject(sm, sbm);
    osf = SelectObject(sf, sbf);
    ReleaseDC(0, s);
    /* Quelle mono: linke Haelfte schwarz, Diagonale, Punkt */
    PatBlt(sm, 0, 0, 16, 16, WHITENESS);
    PatBlt(sm, 0, 0, 8, 16, BLACKNESS);
    MoveTo(sm, 0, 0);
    LineTo(sm, 16, 16);
    PatBlt(sm, 12, 2, 2, 2, BLACKNESS);
    /* Quelle farbig: vier Viertel rot/gruen/blau/gelb, Rand schwarz */
    {
        RECT r;
        HBRUSH b;
        static const COLORREF c[4] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0) };
        int i;
        for (i = 0; i < 4; i++) {
            SetRect(&r, (i & 1) * 8, (i >> 1) * 8, (i & 1) * 8 + 8, (i >> 1) * 8 + 8);
            b = CreateSolidBrush(c[i]);
            FillRect(sf, &r, b);
            DeleteObject(b);
        }
        SelectObject(sf, GetStockObject(NULL_BRUSH));
        Rectangle(sf, 0, 0, 16, 16);
    }
}

static void cleanup(void)
{
    SelectObject(dm, om); SelectObject(df, of);
    SelectObject(sm, osm); SelectObject(sf, osf);
    DeleteDC(dm); DeleteDC(df); DeleteDC(sm); DeleteDC(sf);
    DeleteObject(bm); DeleteObject(bf); DeleteObject(sbm); DeleteObject(sbf);
}

/* ROP3 wie DTA aus dem DDK (Options/ROP3s): Quelle gelb, Ziel cyan,
   Muster magenta, Ergebnis als Farbnummer 0-F. Die Treiber von Windows
   werten das untere Wort des ROP-Codes aus, daher nur vollstaendige
   Codes: die benannten aus WINDOWS.H, dazu DPSoon und PSDPxax */
static char c16(COLORREF c)
{
    static const COLORREF t[16] = {
        RGB(0,0,0), RGB(128,0,0), RGB(0,128,0), RGB(128,128,0), RGB(0,0,128),
        RGB(128,0,128), RGB(0,128,128), RGB(128,128,128), RGB(192,192,192),
        RGB(255,0,0), RGB(0,255,0), RGB(255,255,0), RGB(0,0,255),
        RGB(255,0,255), RGB(0,255,255), RGB(255,255,255) };
    int i;
    for (i = 0; i < 16; i++)
        if (t[i] == (c & 0xFFFFFFUL))
            return "0123456789ABCDEF"[i];
    return '?';
}
static void rop3map(void)
{
    static const DWORD rc[17] = {
        0x00000042UL, 0x00010289UL, 0x001100A6UL, 0x00330008UL, 0x00440328UL,
        0x00550009UL, 0x005A0049UL, 0x00660046UL, 0x008800C6UL, 0x00B8074AUL,
        0x00BB0226UL, 0x00C000CAUL, 0x00CC0020UL, 0x00EE0086UL, 0x00F00021UL,
        0x00FB0A09UL, 0x00FF0062UL };
    HDC s = GetDC(0);
    HDC qs = CreateCompatibleDC(s);
    HBITMAP qb = CreateCompatibleBitmap(s, 4, 4), oq;
    HBRUSH by = CreateSolidBrush(RGB(255, 255, 0));
    HBRUSH bc = CreateSolidBrush(RGB(0, 255, 255));
    HBRUSH bp = CreateSolidBrush(RGB(255, 0, 255)), ob;
    RECT r;
    char key[16], q[4];
    int i;
    ReleaseDC(0, s);
    oq = SelectObject(qs, qb);
    SetRect(&r, 0, 0, 4, 4);
    FillRect(qs, &r, by);
    lg_group("GDI.Rop3");
    ob = SelectObject(df, bp);
    for (i = 0; i < 17; i++) {
        SetRect(&r, 0, 0, 4, 4);
        FillRect(df, &r, bc);
        BitBlt(df, 0, 0, 4, 4, qs, 0, 0, rc[i]);
        q[0] = c16(GetPixel(df, 1, 1));
        q[1] = 0;
        wsprintf(key, "%02X", (int)HIWORD(rc[i]));
        lg_raw(key, q);
    }
    SelectObject(df, ob);
    s = GetDC(0);                       /* dasselbe auf dem Bildschirm */
    ob = SelectObject(s, bp);
    for (i = 0; i < 17; i++) {
        SetRect(&r, 0, 0, 4, 4);
        FillRect(s, &r, bc);
        BitBlt(s, 0, 0, 4, 4, qs, 0, 0, rc[i]);
        q[0] = c16(GetPixel(s, 1, 1));
        q[1] = 0;
        wsprintf(key, "Schirm.%02X", (int)HIWORD(rc[i]));
        lg_raw(key, q);
    }
    SelectObject(s, ob);
    ReleaseDC(0, s);
    SelectObject(qs, oq);
    DeleteDC(qs);
    DeleteObject(qb);
    DeleteObject(by);
    DeleteObject(bc);
    DeleteObject(bp);
}

/* Rasteroperationen mit Grau in 16 Farben: Windows rechnet auf den
   Ebenenbits (808080 = 0111, C0C0C0 = 1000) - DDK DTA ROP3-Test */
static void rop3g1(HDC h, const char *pre, int i, COLORREF dc, COLORREF sc,
                   COLORREF pc, DWORD rop)
{
    HDC s = GetDC(0);
    HDC qs = CreateCompatibleDC(s);
    HBITMAP qb = CreateCompatibleBitmap(s, 4, 4), oq;
    HBRUSH bd = CreateSolidBrush(dc), bs = CreateSolidBrush(sc);
    HBRUSH bp = CreateSolidBrush(pc), ob;
    RECT r;
    char key[24], q[4];
    ReleaseDC(0, s);
    oq = SelectObject(qs, qb);
    SetRect(&r, 0, 0, 4, 4);
    FillRect(qs, &r, bs);
    FillRect(h, &r, bd);
    ob = SelectObject(h, bp);
    BitBlt(h, 0, 0, 4, 4, qs, 0, 0, rop);
    q[0] = c16(GetPixel(h, 1, 1));
    q[1] = 0;
    wsprintf(key, "%s%d.%02X", (LPSTR)pre, i, (int)HIWORD(rop));
    lg_raw(key, q);
    SelectObject(h, ob);
    SelectObject(qs, oq);
    DeleteDC(qs);
    DeleteObject(qb);
    DeleteObject(bd);
    DeleteObject(bs);
    DeleteObject(bp);
}
static void rop3grau(void)
{
    static const COLORREF t[9][3] = {
        { RGB(192,192,192), RGB(255,0,0), 0 },
        { RGB(128,128,128), RGB(255,255,0), 0 },
        { RGB(128,128,0), RGB(0,0,128), 0 },
        { RGB(192,192,192), RGB(128,128,128), 0 },
        { RGB(255,255,0), RGB(0,0,255), 0 },
        { 0, RGB(0,255,255), RGB(192,192,192) },
        { RGB(255,0,255), 0, RGB(128,128,128) },
        { RGB(0,0,128), RGB(192,192,192), 0 },
        { RGB(0,255,0), RGB(128,128,128), RGB(255,0,0) } };
    static const DWORD rc[9] = {
        0x008800C6UL, 0x008800C6UL, 0x00EE0086UL, 0x00660046UL, 0x00660046UL,
        0x00C000CAUL, 0x005A0049UL, 0x00440328UL, 0x00B8074AUL };
    HDC s;
    int i;
    lg_group("GDI.Rop3.Grau");
    for (i = 0; i < 9; i++)
        rop3g1(df, "", i, t[i][0], t[i][1], t[i][2], rc[i]);
    s = GetDC(0);
    for (i = 0; i < 9; i++)
        rop3g1(s, "Schirm.", i, t[i][0], t[i][1], t[i][2], rc[i]);
    ReleaseDC(0, s);
}

/* GetBitmapBits/SetBitmapBits einer farbigen (geraetabhaengigen) Bitmap:
   Aufbau der Bytes (DTA aus dem DDK rechnet ROP3 darauf nach) */
static void bmbits(void)
{
    static const COLORREF c[16] = {
        RGB(0,0,0), RGB(255,0,0), RGB(0,255,0), RGB(0,0,255),
        RGB(255,255,255), RGB(255,255,0), RGB(0,255,255), RGB(128,128,128),
        RGB(128,0,0), RGB(0,128,0), RGB(0,0,128), RGB(192,192,192),
        RGB(255,0,255), RGB(128,128,0), RGB(0,128,128), RGB(128,0,128) };
    HDC s = GetDC(0);
    HDC q = CreateCompatibleDC(s);
    HBITMAP b = CreateCompatibleBitmap(s, 8, 2), b2 = CreateCompatibleBitmap(s, 8, 2), ob;
    BITMAP bo;
    static BYTE buf[64];
    char key[24], v[24];
    DWORD n;
    int i;
    ReleaseDC(0, s);
    lg_group("GDI.BmBits");
    ob = SelectObject(q, b);
    for (i = 0; i < 16; i++)
        SetPixel(q, i & 7, i >> 3, c[i]);
    SelectObject(q, ob);
    GetObject(b, sizeof(bo), &bo);
    lg_num("Breite.Bytes", bo.bmWidthBytes);
    lg_num("Ebenen", bo.bmPlanes);
    lg_num("BitsProPunkt", bo.bmBitsPixel);
    fill(buf, 0xEE, sizeof(buf));
    n = GetBitmapBits(b, sizeof(buf), buf);
    lg_num("Get", (long)n);
    lg_bytes("Get.Bytes", buf, (int)(n > 0 && n <= 32 ? n : 16));
    n = GetBitmapBits(b, 3, buf);
    lg_num("Get.3", (long)n);
    GetBitmapBits(b, sizeof(buf), buf);
    lg_num("Set", (long)SetBitmapBits(b2, sizeof(buf), buf));
    ob = SelectObject(q, b2);
    for (i = 0; i < 16; i++)
        v[i] = c16(GetPixel(q, i & 7, i >> 3));
    v[16] = 0;
    lg_raw("Set.Punkte", v);
    SelectObject(q, ob);
    {                                   /* CreateBitmap mit diesen Bytes */
        HBITMAP b3 = CreateBitmap(bo.bmWidth, bo.bmHeight, bo.bmPlanes, bo.bmBitsPixel, buf);
        ob = SelectObject(q, b3);
        for (i = 0; i < 16; i++)
            v[i] = c16(GetPixel(q, i & 7, i >> 3));
        v[16] = 0;
        lg_raw("neu.Punkte", v);
        SelectObject(q, ob);
        DeleteObject(b3);
    }
    DeleteObject(b2);
    DeleteObject(b);
    DeleteDC(q);
    (void)key;
}

/* EnumObjects (DDK PRNTTEST zaehlt Stifte und Pinsel des Geraets):
   LOGPEN Stil/Breite/Farbe, LOGBRUSH Stil/Farbe/Schraffur */
static int eo_n, eo_a[4];
static char eo_s[4][200];
int CALLBACK __export EoProc(LPVOID o, LPARAM l)
{
    WORD FAR *w = (WORD FAR *)o;
    char t[24];
    int j;
    char *z = 0;
    for (j = 0; j < 4; j++)             /* je Zeile 10 ab eo_a[j]       */
        if (eo_n >= eo_a[j] && eo_n < eo_a[j] + 10)
            z = eo_s[j];
    if (z) {
        if (l == 1)
            wsprintf(t, " %X/%X/%lX", w[0], w[1], *(DWORD FAR *)(w + 3));
        else
            wsprintf(t, " %X/%lX/%X", w[0], *(DWORD FAR *)(w + 1), w[3]);
        lstrcat(z, t);
    }
    eo_n++;
    return 1;
}
static void enumobj(HINSTANCE hi)
{
    FARPROC fp = MakeProcInstance((FARPROC)EoProc, hi);
    HDC s = GetDC(0);
    char key[24];
    int k, r;
    lg_group("GDI.EnumObj");
    for (k = 1; k <= 2; k++) {
        static const int a1[4] = { 0, 10, 60, 70 }, a2[4] = { 0, 120, 130, 211 };
        int j;
        eo_n = 0;
        for (j = 0; j < 4; j++) {
            eo_a[j] = k == 1 ? a1[j] : a2[j];
            eo_s[j][0] = 0;
        }
        r = EnumObjects(s, k, (GOBJENUMPROC)fp, (LPSTR)(DWORD)k);
        wsprintf(key, "%s.rueck", (LPSTR)(k == 1 ? "Stift" : "Pinsel"));
        lg_num(key, r);
        wsprintf(key, "%s.Anzahl", (LPSTR)(k == 1 ? "Stift" : "Pinsel"));
        lg_num(key, eo_n);
        for (j = 0; j < 4; j++) {
            wsprintf(key, "%s.%d", (LPSTR)(k == 1 ? "Stift" : "Pinsel"), eo_a[j]);
            lg_raw(key, eo_s[j][0] ? eo_s[j] + 1 : "-");
        }
    }
    ReleaseDC(0, s);
    FreeProcInstance(fp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    (void)hp; (void)cmd; (void)show;
    lg_open(hi, "R_GDI");
    setup();
    lg_group("GDI.Bild");
    run("Pixel", c_pixel);
    run("Linien", c_lines);
    run("Linien.Clip", c_clipline);
    run("Stift.3", c_pen3);
    run("Stift.5", c_pen5);
    run("Stift.Stile", c_styles);
    run("Stift.Null.Inside", c_nullpen);
    run("ROP2.schwarz", c_rop2b);
    run("ROP2.weiss", c_rop2w);
    run("ROP2.rot", c_rop2r);
    run("Rectangle", c_rect);
    run("RoundRect", c_round);
    run("Ellipse", c_ellipse);
    run("Arc", c_arc);
    run("Chord", c_chord);
    run("Pie", c_pie);
    run("Polygon.ALTERNATE", c_polyalt);
    run("Polygon.WINDING", c_polywind);
    run("Polyline.PolyPolygon", c_polyline);
    run("Pinsel.Farben", c_solid);
    for (dpage = 0; dpage * 48 < NDITH; dpage++) {
        static char dn[16];
        wsprintf(dn, "Raster.%d", dpage);
        run(dn, c_dith);
    }
    run("Pinsel.Schraffur", c_hatch);
    run("Pinsel.Muster", c_pattern);
    run("PatBlt", c_patblt);
    run("FrameRect.InvertRect", c_frame);
    run("ExtTextOut.OPAQUE", c_opaque);
    run("BitBlt.ROPs", c_bitblt);
    run("BitBlt.farbig", c_bltcol);
    run("BitBlt.mono", c_bltmono);
    run("StretchBlt", c_stretch);
    run("DIB.4", c_dib4);
    run("DIB.1", c_dib1);
    run("SetDIBits", c_setdib);
    run("FloodFill", c_flood);
    run("Map.ANISO", c_aniso);
    run("Map.ISO", c_iso);
    run("Map.Org", c_orgs);
    run("Rgn.Fuellen", c_rgnfill);
    run("Rgn.Clip", c_clip);
    run("Rgn.ClipOrg", c_cliporg);
    maps();
    regions();
    colors();
    colortab();
    stretchmap();
    linemap();
    stilmap();
    ellmap();
    ellsize();
    ellflach();
    ellrechts();
    ellring();
    formen();
    bogen();
    kanten();
    rop3map();
    rop3grau();
    bmbits();
    enumobj(hi);
    cleanup();
    lg_close();
    return 0;
}
