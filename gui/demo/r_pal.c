/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_PAL.EXE (docs/WIN16-TEST.md, Stufe 4):
 * Paletten. Laeuft mit 16 Farben (Protokoll R_PAL.LOG, aus RUNALL) und
 * mit 256 Farben (R_PAL8.LOG; WfW-VM mit SVGA256.DRV in QEMU -vga cirrus,
 * Start "WIN A:\R_PAL.EXE /X"). Gemessen: Logische Paletten (Eintraege,
 * Groesse aendern, naechster Index, AnimatePalette), Standardpalette,
 * Systempalette (Eintraege, SetSystemPaletteUse), Realisieren im Vorder-
 * und Hintergrund mit den Systemplaetzen danach, PC_RESERVED + Animieren
 * wie Winfract (Hintergrund), PALETTEINDEX/PALETTERGB auf Speicher-DCs,
 * DIB_PAL_COLORS. Bildschirmpunkte werden nicht gelesen (der Treiber in
 * der VM zeichnet auf der Cirrus-Karte nicht sauber), nur Speicher-DCs.
 * Ideen nach Wines gdi32-Tests (palette.c, LGPL), Code eigen.
 */
#include "w16log.h"

static HINSTANCE inst;
static HWND wnd;
static char k[64];
static char s[300];

static struct {
    WORD ver, n;
    PALETTEENTRY e[256];
} lp;
static PALETTEENTRY pe[256];
static PALETTEENTRY sys0[256];          /* Systempalette beim Start     */
static int pal;                         /* RC_PALETTE                   */

LRESULT CALLBACK __export PalProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    return DefWindowProc(h, m, w, l);
}

/* Eintraege als "RRGGBBFF ..." (je Zeile hoechstens 16) */
static void lg_pe(LPCSTR name, const PALETTEENTRY FAR *p, int n)
{
    int i, j, o;
    for (i = 0; i < n; i += 16) {
        o = 0;
        for (j = i; j < n && j < i + 16; j++)
            o += wsprintf(s + o, "%s%02X%02X%02X%02X", (LPSTR)(j > i ? " " : ""),
                          p[j].peRed, p[j].peGreen, p[j].peBlue, p[j].peFlags);
        if (n > 16)
            wsprintf(k, "%s.%d", name, i);
        else
            lstrcpy(k, name);
        lg_raw(k, s);
    }
}

static HPALETTE mkpal(int n, int r0, int g0, int b0, BYTE fl)
{
    int i;
    lp.ver = 0x300;
    lp.n = n;
    for (i = 0; i < n; i++) {
        lp.e[i].peRed = (BYTE)(r0 + i * 7);
        lp.e[i].peGreen = (BYTE)(g0 + i * 13);
        lp.e[i].peBlue = (BYTE)(b0 + i * 29);
        lp.e[i].peFlags = fl;
    }
    return CreatePalette((LOGPALETTE FAR *)&lp);
}

static void t_caps(void)
{
    HDC d = GetDC(0);
    lg_group("PAL.Caps");
    lg_yes("RC_PALETTE", (GetDeviceCaps(d, RASTERCAPS) & RC_PALETTE) != 0);
    lg_num("SIZEPALETTE", GetDeviceCaps(d, SIZEPALETTE));
    lg_num("NUMRESERVED", GetDeviceCaps(d, NUMRESERVED));
    lg_num("COLORRES", GetDeviceCaps(d, COLORRES));
    lg_num("NUMCOLORS", GetDeviceCaps(d, NUMCOLORS));
    lg_num("BITSPIXEL", GetDeviceCaps(d, BITSPIXEL));
    lg_num("PLANES", GetDeviceCaps(d, PLANES));
    lg_num("SystemPaletteUse", GetSystemPaletteUse(d));
    ReleaseDC(0, d);
}

/* logische Paletten ohne Geraet */
static void t_logical(void)
{
    HPALETTE p, q;
    WORD n;
    int i;
    lg_group("PAL.Logisch");
    p = mkpal(8, 10, 20, 30, 0);
    lg_yes("CreatePalette", p != 0);
    n = 0;
    lg_num("GetObject", GetObject(p, sizeof(n), &n));
    lg_num("GetObject.Anzahl", n);
    lg_num("GetObject.groesser", GetObject(p, 10, (LPSTR)s));
    lg_num("GetPaletteEntries", GetPaletteEntries(p, 0, 8, pe));
    lg_pe("Eintraege", pe, 8);
    lg_num("GetPaletteEntries.Teil", GetPaletteEntries(p, 6, 5, pe));
    lg_num("GetPaletteEntries.hinter", GetPaletteEntries(p, 8, 2, pe));
    pe[0].peRed = 1; pe[0].peGreen = 2; pe[0].peBlue = 3; pe[0].peFlags = PC_NOCOLLAPSE;
    pe[1].peRed = 4; pe[1].peGreen = 5; pe[1].peBlue = 6; pe[1].peFlags = PC_EXPLICIT;
    lg_num("SetPaletteEntries", SetPaletteEntries(p, 2, 2, pe));
    lg_num("SetPaletteEntries.ueber", SetPaletteEntries(p, 7, 3, pe));
    GetPaletteEntries(p, 0, 8, pe);
    lg_pe("nachSet", pe, 8);
    lg_yes("ResizePalette.12", ResizePalette(p, 12));
    n = 0;
    GetObject(p, sizeof(n), &n);
    lg_num("Resize.Anzahl", n);
    lg_num("Resize.Get", GetPaletteEntries(p, 0, 12, pe));
    lg_pe("nachResize", pe, 8);         /* neue Eintraege: Zufall (W3.11 /S) */
    lg_yes("ResizePalette.4", ResizePalette(p, 4));
    n = 0;
    GetObject(p, sizeof(n), &n);
    lg_num("Resize4.Anzahl", n);
    lg_yes("ResizePalette.0", ResizePalette(p, 0));
    n = 0;
    GetObject(p, sizeof(n), &n);
    lg_num("Resize0.Anzahl", n);
    DeleteObject(p);
    /* GetNearestPaletteIndex */
    lp.ver = 0x300; lp.n = 6;
    lp.e[0].peRed = 0;   lp.e[0].peGreen = 0;   lp.e[0].peBlue = 0;
    lp.e[1].peRed = 255; lp.e[1].peGreen = 0;   lp.e[1].peBlue = 0;
    lp.e[2].peRed = 0;   lp.e[2].peGreen = 255; lp.e[2].peBlue = 0;
    lp.e[3].peRed = 100; lp.e[3].peGreen = 100; lp.e[3].peBlue = 100;
    lp.e[4].peRed = 100; lp.e[4].peGreen = 100; lp.e[4].peBlue = 100;
    lp.e[5].peRed = 200; lp.e[5].peGreen = 200; lp.e[5].peBlue = 200;
    for (i = 0; i < 6; i++)
        lp.e[i].peFlags = i == 5 ? PC_RESERVED : 0;
    q = CreatePalette((LOGPALETTE FAR *)&lp);
    lg_num("Nearest.schwarz", GetNearestPaletteIndex(q, RGB(0, 0, 0)));
    lg_num("Nearest.rot", GetNearestPaletteIndex(q, RGB(250, 10, 10)));
    lg_num("Nearest.gleich", GetNearestPaletteIndex(q, RGB(100, 100, 100)));
    lg_num("Nearest.hell", GetNearestPaletteIndex(q, RGB(210, 210, 210)));
    lg_num("Nearest.reserviert", GetNearestPaletteIndex(q, RGB(200, 200, 200)));
    lg_num("Nearest.Mitte", GetNearestPaletteIndex(q, RGB(128, 128, 0)));
    lg_num("Nearest.blau", GetNearestPaletteIndex(q, RGB(0, 0, 255)));
    lg_num("Nearest.Index", GetNearestPaletteIndex(q, PALETTEINDEX(2)));
    lg_num("Nearest.PALETTERGB", GetNearestPaletteIndex(q, PALETTERGB(255, 0, 0)));
    /* AnimatePalette ohne Realisieren: nur PC_RESERVED-Eintraege */
    for (i = 0; i < 6; i++) {
        pe[i].peRed = (BYTE)(50 + i); pe[i].peGreen = 60; pe[i].peBlue = 70;
        pe[i].peFlags = PC_RESERVED;
    }
    AnimatePalette(q, 0, 6, pe);
    GetPaletteEntries(q, 0, 6, pe);
    lg_pe("nachAnimate", pe, 6);
    lg_yes("UnrealizeObject", UnrealizeObject(q));
    DeleteObject(q);
    /* Standardpalette */
    p = GetStockObject(DEFAULT_PALETTE);
    n = 0;
    GetObject(p, sizeof(n), &n);
    lg_num("Standard.Anzahl", n);
    lg_num("Standard.Get", GetPaletteEntries(p, 0, 20, pe));
    lg_pe("Standard", pe, 20);
    lg_yes("Standard.Delete", DeleteObject(p));
    lg_yes("Standard.danach", GetPaletteEntries(p, 0, 1, pe) == 1);
    lp.n = 0;
    lg_yes("CreatePalette.0", CreatePalette((LOGPALETTE FAR *)&lp) != 0);
    lp.ver = 0x200; lp.n = 2;
    p = CreatePalette((LOGPALETTE FAR *)&lp);
    lg_yes("CreatePalette.ver200", p != 0);
    if (p)
        DeleteObject(p);
}

/* Systemplaetze a..a+n-1; mit Palette erscheinen freie Plaetze (10-245),
   die noch ihre Farbe vom Start haben, als "=" - was dort anfangs steht,
   haengt am Treiber (WfW: Reste, AT-DOS: Farbwuerfel) */
static void sys_log(LPCSTR name, HDC d, int a, int n)
{
    int r, i, j, o;
    for (r = 0; r < n; r++)
        pe[r].peRed = pe[r].peGreen = pe[r].peBlue = pe[r].peFlags = 0xEE;
    wsprintf(k, "%s.Rueck", name);
    lg_num(k, GetSystemPaletteEntries(d, a, n, pe));
    for (i = 0; i < n; i += 16) {
        o = 0;
        for (j = i; j < n && j < i + 16; j++) {
            if (j > i)
                s[o++] = ' ';
            if (pal && a + j >= 10 && a + j <= 245 &&
                pe[j].peRed == sys0[a + j].peRed && pe[j].peGreen == sys0[a + j].peGreen &&
                pe[j].peBlue == sys0[a + j].peBlue)
                o += wsprintf(s + o, "=");
            else
                o += wsprintf(s + o, "%02X%02X%02X%02X", pe[j].peRed, pe[j].peGreen,
                              pe[j].peBlue, pe[j].peFlags);
        }
        if (n > 16)
            wsprintf(k, "%s.%d", name, i);
        else
            lstrcpy(k, name);
        lg_raw(k, s);
    }
}

/* Systempalette und Realisieren */
static void t_realize(void)
{
    HDC d, d2, m;
    HPALETTE p, q, r, o;
    HBITMAP b, ob;
    HBRUSH br;
    int i;
    lg_group("PAL.Real");
    d = GetDC(wnd);
    sys_log("Sys.vorher.0", d, 0, 16);
    sys_log("Sys.vorher.240", d, 240, 16);
    lg_num("Sys.hinter", GetSystemPaletteEntries(d, 250, 10, pe));
    /* Vordergrund */
    p = mkpal(12, 5, 9, 17, 0);
    o = SelectPalette(d, p, FALSE);
    lg_yes("Select.alt.Standard", o == GetStockObject(DEFAULT_PALETTE));
    lg_num("Realize.vorn", RealizePalette(d));
    lg_num("Realize.vorn.nochmal", RealizePalette(d));
    sys_log("Sys.vorn", d, 8, 24);
    lg_hex("NearestColor.Index3", GetNearestColor(d, PALETTEINDEX(3)));
    lg_hex("NearestColor.PALRGB", GetNearestColor(d, PALETTERGB(5 + 21, 9 + 39, 17 + 87)));
    lg_hex("NearestColor.RGB", GetNearestColor(d, RGB(5 + 21, 9 + 39, 17 + 87)));
    lg_hex("NearestColor.Index99", GetNearestColor(d, PALETTEINDEX(99)));
    /* zweite Palette im Hintergrund, eigenes DC */
    d2 = GetDC(wnd);
    q = mkpal(8, 200, 3, 77, 0);
    SelectPalette(d2, q, TRUE);
    lg_num("Realize.hinten", RealizePalette(d2));
    sys_log("Sys.hinten", d2, 8, 32);
    lg_hex("hinten.NearestColor.Index0", GetNearestColor(d2, PALETTEINDEX(0)));
    lg_hex("hinten.NearestColor.Index5", GetNearestColor(d2, PALETTEINDEX(5)));
    /* gleiche Farbe wie die Vordergrundpalette */
    lp.ver = 0x300; lp.n = 2;
    lp.e[0].peRed = 5 + 7; lp.e[0].peGreen = 9 + 13; lp.e[0].peBlue = 17 + 29; lp.e[0].peFlags = 0;
    lp.e[1].peRed = 1; lp.e[1].peGreen = 254; lp.e[1].peBlue = 3; lp.e[1].peFlags = PC_NOCOLLAPSE;
    r = CreatePalette((LOGPALETTE FAR *)&lp);
    SelectPalette(d2, r, TRUE);
    lg_num("Realize.hinten.gleich", RealizePalette(d2));
    sys_log("Sys.hinten.gleich", d2, 8, 32);
    SelectPalette(d2, GetStockObject(DEFAULT_PALETTE), TRUE);
    ReleaseDC(wnd, d2);
    DeleteObject(q);
    DeleteObject(r);
    /* Speicher-DC mit Palette: PALETTEINDEX-Pinsel, GetPixel */
    m = CreateCompatibleDC(d);
    b = CreateCompatibleBitmap(d, 16, 4);
    ob = SelectObject(m, b);
    SelectPalette(m, p, FALSE);
    lg_num("Mem.Realize", RealizePalette(m));
    for (i = 0; i < 4; i++) {
        static const COLORREF c[4] = { PALETTEINDEX(3), PALETTERGB(26, 48, 104), RGB(26, 48, 104), PALETTEINDEX(11) };
        br = CreateSolidBrush(c[i]);
        {
            RECT rc;
            SetRect(&rc, i * 4, 0, i * 4 + 4, 4);
            FillRect(m, &rc, br);
        }
        DeleteObject(br);
        wsprintf(k, "Mem.Pixel%d", i);
        lg_hex(k, GetPixel(m, i * 4 + 1, 1));
    }
    lg_hex("Mem.SetPixel.Index", SetPixel(m, 0, 3, PALETTEINDEX(7)));
    lg_hex("Mem.GetPixel.Index", GetPixel(m, 0, 3));
    lg_hex("Mem.SetPixel.RGB", SetPixel(m, 1, 3, RGB(255, 128, 0)));
    lg_hex("Mem.SetPixel.PALRGB", SetPixel(m, 2, 3, PALETTERGB(255, 128, 0)));
    /* DIB_PAL_COLORS: Werte sind Indizes der gewaehlten Palette */
    {
        static struct { BITMAPINFOHEADER h; WORD ix[16]; } bi;
        static BYTE bits[8 * 2];
        static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bo;
        static BYTE bb[32 * 4];
        bi.h.biSize = sizeof(BITMAPINFOHEADER);
        bi.h.biWidth = 16; bi.h.biHeight = 1; bi.h.biPlanes = 1; bi.h.biBitCount = 4;
        for (i = 0; i < 16; i++)
            bi.ix[i] = (WORD)(i < 12 ? 11 - i : i);
        for (i = 0; i < 8; i++)
            bits[i] = (BYTE)((2 * i) << 4 | (2 * i + 1));
        lg_num("SetDIBits.PAL", SetDIBits(m, b, 0, 1, bits, (BITMAPINFO FAR *)&bi, DIB_PAL_COLORS));
        for (i = 0; i < 4; i++) {
            wsprintf(k, "DIBPAL.Pixel%d", i);
            lg_hex(k, GetPixel(m, i * 3, 3));
        }
        SelectObject(m, ob);
        bo.h.biSize = sizeof(BITMAPINFOHEADER);
        bo.h.biWidth = 16; bo.h.biHeight = 4; bo.h.biPlanes = 1; bo.h.biBitCount = 8;
        lg_num("GetDIBits.PAL", GetDIBits(m, b, 0, 4, bb, (BITMAPINFO FAR *)&bo, DIB_PAL_COLORS));
        lg_bytes("GetDIBits.PAL.Index", (BYTE FAR *)bo.c, 24);
        lg_bytes("GetDIBits.PAL.Zeile", bb + 48, 12);
        SelectObject(m, b);
    }
    SelectPalette(m, GetStockObject(DEFAULT_PALETTE), FALSE);
    SelectObject(m, ob);
    DeleteObject(b);
    DeleteDC(m);
    SelectPalette(d, o, FALSE);
    lg_num("Realize.Standard", RealizePalette(d));
    sys_log("Sys.zurueck", d, 8, 16);
    lg_yes("Delete.gewaehlt", DeleteObject(p));
    ReleaseDC(wnd, d);
}

/* PALETTEINDEX ohne eigene Palette: Eintraege von DEFAULT_PALETTE (der
   Editor von Borland C++ 4.52 faerbt so) - vorher ein anderer DC mit
   eigener Palette, dessen Farben hier nicht gelten */
static void t_standard(void)
{
    static const BYTE k[] = { 0, 2, 9, 10, 16, 19, 20 };
    static char key[24];
    HDC d = GetDC(wnd), m = CreateCompatibleDC(d);
    HBITMAP b = CreateCompatibleBitmap(d, 16, 16), ob;
    HPALETTE p = mkpal(12, 5, 9, 17, 0), o;
    int i;
    lg_group("PAL.Standard");
    ob = SelectObject(m, b);
    for (i = 0; i < sizeof(k); i++) {
        wsprintf(key, "Nearest.Index%d", (int)k[i]);
        lg_hex(key, GetNearestColor(d, PALETTEINDEX(k[i])));
        o = SelectPalette(d, p, FALSE);         /* anderer DC zeichnet   */
        SetPixel(d, 0, 0, PALETTEINDEX(3));
        SelectPalette(d, o, FALSE);
        SetTextColor(m, PALETTEINDEX(k[i]));
        SetBkColor(m, PALETTEINDEX(k[i]));
        SetBkMode(m, OPAQUE);
        TextOut(m, 0, 0, "A", 1);
        wsprintf(key, "Text.Index%d", (int)k[i]);
        lg_hex(key, GetPixel(m, 1, 1));
    }
    SelectObject(m, ob);
    DeleteObject(b);
    DeleteDC(m);
    DeleteObject(p);
    ReleaseDC(wnd, d);
}

/* Winfract: PC_RESERVED vorn realisieren, dann im Hintergrund animieren */
static void t_anim(void)
{
    HDC d, d2;
    HPALETTE p;
    int i;
    lg_group("PAL.Anim");
    d = GetDC(wnd);
    p = mkpal(16, 30, 40, 50, PC_RESERVED);
    SelectPalette(d, p, FALSE);
    lg_num("Realize.vorn", RealizePalette(d));
    sys_log("Sys.vorn", d, 8, 48);
    d2 = GetDC(wnd);
    SelectPalette(d2, p, TRUE);
    lg_num("Realize.hinten", RealizePalette(d2));
    for (i = 0; i < 16; i++) {
        pe[i].peRed = (BYTE)(100 + i); pe[i].peGreen = 1; pe[i].peBlue = 2;
        pe[i].peFlags = PC_RESERVED;
    }
    AnimatePalette(p, 4, 8, pe);
    lg_num("Realize.danach", RealizePalette(d2));
    GetPaletteEntries(p, 0, 16, pe);
    lg_pe("Logisch", pe, 16);
    sys_log("Sys.animiert", d2, 8, 48);
    lg_hex("NearestColor.Index4", GetNearestColor(d2, PALETTEINDEX(4)));
    /* ohne PC_RESERVED: AnimatePalette aendert nichts */
    SelectPalette(d2, GetStockObject(DEFAULT_PALETTE), TRUE);
    ReleaseDC(wnd, d2);
    SelectPalette(d, GetStockObject(DEFAULT_PALETTE), FALSE);
    RealizePalette(d);
    DeleteObject(p);
    /* SetSystemPaletteUse */
    lg_num("SysUse.NOSTATIC", SetSystemPaletteUse(d, SYSPAL_NOSTATIC));
    lg_num("SysUse.Get", GetSystemPaletteUse(d));
    p = mkpal(256, 0, 0, 0, PC_NOCOLLAPSE);
    SelectPalette(d, p, FALSE);
    lg_num("NOSTATIC.Realize", RealizePalette(d));
    sys_log("NOSTATIC.Sys", d, 0, 16);
    sys_log("NOSTATIC.Sys.248", d, 248, 8);
    SelectPalette(d, GetStockObject(DEFAULT_PALETTE), FALSE);
    lg_num("SysUse.STATIC", SetSystemPaletteUse(d, SYSPAL_STATIC));
    lg_num("NOSTATIC.Standard", RealizePalette(d));
    sys_log("STATIC.Sys", d, 0, 16);
    DeleteObject(p);
    ReleaseDC(wnd, d);
}

/* PC_EXPLICIT: Eintrag = Index der Systempalette (SDK-Beispiele PALETTE
   und MYPAL); naechste Farbe, Pinsel PALETTEINDEX auf Bildschirm- und
   Speicher-DC (Bildschirm nur mit 16 Farben gelesen) */
static void t_explicit(void)
{
    HDC d, m;
    HPALETTE p, o, o2;
    HBITMAP b, ob;
    HBRUSH br, obr;
    int i, a, n;
    lg_group("PAL.Explizit");
    lp.ver = 0x300;
    lp.n = 40;
    for (i = 0; i < 40; i++) {
        lp.e[i].peRed = (BYTE)(i < 20 ? i : 255 - i);   /* 235..216: Index > 15 */
        lp.e[i].peGreen = (BYTE)(i < 20 ? 0 : 0);
        lp.e[i].peBlue = 0;
        lp.e[i].peFlags = PC_EXPLICIT;
    }
    p = CreatePalette((LOGPALETTE FAR *)&lp);
    d = GetDC(wnd);
    o = SelectPalette(d, p, FALSE);
    lg_num("Realize", RealizePalette(d));
    for (a = 0; a < 40; a += 10) {
        n = 0;
        for (i = a; i < a + 10; i++)
            n += wsprintf(s + n, "%s%06lX", (LPSTR)(i > a ? " " : ""),
                          GetNearestColor(d, PALETTEINDEX(i)) & 0xFFFFFFL);
        wsprintf(k, "Nearest.%d", a);
        lg_raw(k, s);
    }
    lg_hex("Nearest.RGB", GetNearestColor(d, RGB(7, 0, 0)));
    lg_hex("Nearest.PALRGB", GetNearestColor(d, PALETTERGB(255, 0, 0)));
    m = CreateCompatibleDC(d);
    b = CreateCompatibleBitmap(d, 40, 1);
    ob = SelectObject(m, b);
    o2 = SelectPalette(m, p, FALSE);
    RealizePalette(m);
    for (i = 0; i < 40; i++) {
        br = CreateSolidBrush(PALETTEINDEX(i));
        obr = SelectObject(m, br);
        PatBlt(m, i, 0, 1, 1, PATCOPY);
        SelectObject(m, obr);
        DeleteObject(br);
        if (!pal) {
            br = CreateSolidBrush(PALETTEINDEX(i));
            obr = SelectObject(d, br);
            PatBlt(d, i, 0, 1, 1, PATCOPY);
            SelectObject(d, obr);
            DeleteObject(br);
        }
    }
    for (a = 0; a < 40; a += 10) {
        n = 0;
        for (i = a; i < a + 10; i++)
            n += wsprintf(s + n, "%s%06lX", (LPSTR)(i > a ? " " : ""),
                          GetPixel(m, i, 0) & 0xFFFFFFL);
        wsprintf(k, "Speicher.%d", a);
        lg_raw(k, s);
        if (!pal) {
            n = 0;
            for (i = a; i < a + 10; i++)
                n += wsprintf(s + n, "%s%06lX", (LPSTR)(i > a ? " " : ""),
                              GetPixel(d, i, 0) & 0xFFFFFFL);
            wsprintf(k, "Schirm.%d", a);
            lg_raw(k, s);
        }
    }
    SelectPalette(m, o2, FALSE);
    SelectObject(m, ob);
    DeleteObject(b);
    DeleteDC(m);
    SelectPalette(d, o, FALSE);
    RealizePalette(d);
    ReleaseDC(wnd, d);
    DeleteObject(p);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static WNDCLASS wc;
    HDC d;
    (void)hp; (void)show;
    inst = hi;
    d = GetDC(0);
    pal = (GetDeviceCaps(d, RASTERCAPS) & RC_PALETTE) != 0;
    if (pal)
        GetSystemPaletteEntries(d, 0, 256, sys0);
    ReleaseDC(0, d);
    lg_open(hi, pal ? "R_PAL8" : "R_PAL");
    SetErrorMode(SEM_NOOPENFILEERRORBOX);
    wc.lpfnWndProc = PalProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "R_Pal";
    RegisterClass(&wc);
    wnd = CreateWindow("R_Pal", "Palette", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                       40, 40, 200, 120, 0, 0, hi, NULL);
    SetActiveWindow(wnd);
    t_caps();
    t_logical();
    t_realize();
    t_anim();
    t_explicit();
    if (!pal)
        t_standard();
    DestroyWindow(wnd);
    lg_close();
    if (cmd && (cmd[0] == '/' || cmd[0] == '-') && (cmd[1] == 'x' || cmd[1] == 'X'))
        ExitWindows(0, 0);
    return 0;
}
