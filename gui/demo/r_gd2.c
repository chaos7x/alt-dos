/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_GD2.EXE (docs/WIN16-TEST.md): Raender der
 * GDI, die R_GDI nicht misst - breite Stifte, Region ueber SelectObject,
 * Abbildung mit der Systemschrift, Vielecke mit vielen Punkten, Vielecke
 * als Region, vertauschte Rechtecke, SaveDC, viele DCs und Paletten,
 * Metadateien ueber 64 KB, DIB mit Palettennummern. Fast nur Zahlen; Bilder
 * als Zahl der schwarzen Punkte und CRC.
 */
#include "w16log.h"

#define W 128
#define H 96
static HDC d, sc;                       /* Speicher-DC (mono), Bildschirm */
static HBITMAP bm;
static BYTE bits[W / 8 * H];
static char s[128];
static HINSTANCE inst;

static void fill(void FAR *p, int c, unsigned n)
{
    BYTE FAR *b = (BYTE FAR *)p;
    while (n--)
        *b++ = (BYTE)c;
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
/* schwarze Punkte, ihre Huelle und die CRC des Bildes */
static void snap(LPCSTR k)
{
    int x, y, l = W, t = H, r = -1, b = -1;
    unsigned n = 0;
    GetBitmapBits(bm, sizeof(bits), bits);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            if (!(bits[y * (W / 8) + (x >> 3)] & (0x80 >> (x & 7)))) {
                n++;
                if (x < l) l = x;
                if (x > r) r = x;
                if (y < t) t = y;
                if (y > b) b = y;
            }
    wsprintf(s, "%u (%d,%d,%d,%d) %08lX", n, l, t, r, b, crc32(bits, sizeof(bits)));
    lg_raw(k, s);
}
static void clr(void)
{
    d = CreateCompatibleDC(0);
    SelectObject(d, bm);
    PatBlt(d, 0, 0, W, H, WHITENESS);
}
static void fin(void) { DeleteDC(d); }
static void two(LPCSTR k, DWORD v)
{
    wsprintf(s, "%d,%d", (int)LOWORD(v), (int)HIWORD(v));
    lg_raw(k, s);
}

/* ---- Stifte ---- */
static void t_pen(void)
{
    static const int w[] = { 0, 1, 2, 255, 256, 300, 1000, 32767, -1, -5, -300 };
    LOGPEN lp;
    HPEN p, o;
    int i;
    char k[24];
    lg_group("Stift");
    for (i = 0; i < sizeof(w) / sizeof(w[0]); i++) {
        p = CreatePen(PS_SOLID, w[i], RGB(0, 0, 0));
        lp.lopnWidth.x = 77;
        GetObject(p, sizeof(lp), (LPSTR)&lp);
        wsprintf(k, "Breite.%d", w[i]);
        lg_num(k, lp.lopnWidth.x);
        DeleteObject(p);
    }
    clr();
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 100, 100);
    SetViewportExt(d, 1, 1);
    p = CreatePen(PS_SOLID, 1000, RGB(0, 0, 0));
    o = SelectObject(d, p);
    MoveTo(d, 2000, 4000);
    LineTo(d, 9000, 4000);
    SelectObject(d, o);
    DeleteObject(p);
    snap("Linie1000");
    p = CreatePen(PS_SOLID, 300, RGB(0, 0, 0));
    o = SelectObject(d, p);
    Rectangle(d, 1000, 6000, 9000, 9000);
    SelectObject(d, o);
    DeleteObject(p);
    snap("Rechteck300");
    fin();
    clr();
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 100, 100);
    SetViewportExt(d, 1, 1);
    p = CreatePen(PS_INSIDEFRAME, 600, RGB(0, 0, 0));
    o = SelectObject(d, p);
    Ellipse(d, 1000, 1000, 9000, 9000);
    SelectObject(d, o);
    DeleteObject(p);
    snap("Rahmen600");
    fin();
    clr();
    p = CreatePen(PS_SOLID, -5, RGB(0, 0, 0));
    o = SelectObject(d, p);
    MoveTo(d, 20, 40);
    LineTo(d, 90, 40);
    SelectObject(d, o);
    DeleteObject(p);
    snap("Linie-5");
    fin();
}

/* ---- Auswaehlen und Loeschen ---- */
static void t_sel(void)
{
    HRGN r;
    HBITMAP b, b2;
    HPEN p, o;
    HBRUSH h;
    RECT q;
    HDC c;
    lg_group("Wahl");
    clr();
    r = CreateRectRgn(10, 10, 50, 40);
    lg_num("Region", (WORD)SelectObject(d, r));
    GetClipBox(d, &q);
    lg_rect("Region.Box", &q);
    PatBlt(d, 0, 0, W, H, BLACKNESS);
    snap("Region.Bild");
    SetRectRgn(r, 5, 5, 5, 5);
    lg_num("Region.leer", (WORD)SelectObject(d, r));
    DeleteObject(r);
    fin();
    lg_num("Loesch.Pinsel", DeleteObject(GetStockObject(BLACK_BRUSH)));
    lg_num("Loesch.Stift", DeleteObject(GetStockObject(BLACK_PEN)));
    lg_num("Loesch.Schrift", DeleteObject(GetStockObject(SYSTEM_FONT)));
    lg_num("Loesch.Palette", DeleteObject(GetStockObject(DEFAULT_PALETTE)));
    lg_num("Loesch.0", DeleteObject(0));
    clr();
    h = GetStockObject(BLACK_BRUSH);
    q.left = 0; q.top = 0; q.right = 10; q.bottom = 10;
    FillRect(d, &q, h);
    snap("Loesch.danach");
    fin();
    /* Bitmap loeschen, die gewaehlt ist */
    c = CreateCompatibleDC(0);
    b = CreateBitmap(16, 16, 1, 1, 0);
    b2 = SelectObject(c, b);
    PatBlt(c, 0, 0, 16, 16, WHITENESS);
    lg_num("Bitmap", DeleteObject(b));
    lg_yes("Bitmap.gilt", IsGDIObject(b));
    /* danach zeichnen stuerzt unter Windows ab */
    SelectObject(c, b2);
    DeleteDC(c);
    /* Bitmap in zwei DCs */
    b = CreateBitmap(16, 16, 1, 1, 0);
    c = CreateCompatibleDC(0);
    d = CreateCompatibleDC(0);
    lg_yes("Doppelt.1", SelectObject(c, b) != 0);
    lg_yes("Doppelt.2", SelectObject(d, b) != 0);
    DeleteDC(c);
    DeleteDC(d);
    DeleteObject(b);
    p = CreatePen(PS_SOLID, 3, 0);
    clr();
    o = SelectObject(d, p);
    lg_num("Stift", DeleteObject(p));
    lg_yes("Stift.zurueck", SelectObject(d, o) == p);
    fin();
}

/* ---- Rechtecke mit vertauschten Kanten, Abbildung nach oben ---- */
static void rg(LPCSTR k, HRGN r)
{
    RECT q;
    char n[32];
    int t = GetRgnBox(r, &q);
    lg_rect(k, &q);
    wsprintf(n, "%s.Art", k);
    lg_num(n, t);
}
static void t_rect(void)
{
    HRGN r, r2;
    RECT q;
    lg_group("Tausch");
    r = CreateRectRgn(50, 40, 10, 20);
    rg("Rgn", r);
    SetRectRgn(r, 30, 35, 5, 8);
    rg("SetRgn", r);
    lg_num("PtIn", PtInRegion(r, 10, 10));
    r2 = CreateRectRgn(0, 0, 20, 20);
    lg_num("Combine", CombineRgn(r, r, r2, RGN_OR));
    rg("Oder", r);
    DeleteObject(r);
    DeleteObject(r2);
    clr();
    lg_num("Intersect", IntersectClipRect(d, 60, 50, 20, 10));
    GetClipBox(d, &q);
    lg_rect("Intersect.Box", &q);
    fin();
    clr();
    lg_num("Exclude", ExcludeClipRect(d, 60, 50, 20, 10));
    PatBlt(d, 0, 0, W, H, BLACKNESS);
    snap("Exclude.Bild");
    fin();
    clr();
    q.left = 60; q.top = 50; q.right = 20; q.bottom = 10;
    FillRect(d, &q, GetStockObject(BLACK_BRUSH));
    snap("FillRect");
    FrameRect(d, &q, GetStockObject(BLACK_BRUSH));
    snap("FrameRect");
    InvertRect(d, &q);
    snap("InvertRect");
    SetBkColor(d, 0);
    ExtTextOut(d, 0, 0, ETO_OPAQUE, &q, "", 0, 0);
    snap("Opaque");
    fin();
    clr();
    PatBlt(d, 60, 50, -20, -10, BLACKNESS);
    snap("PatBlt");
    Rectangle(d, 100, 90, 70, 60);
    snap("Rectangle");
    fin();
    /* y nach oben */
    lg_group("Hoch");
    clr();
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 1, -1);
    SetViewportExt(d, 1, 1);
    SetViewportOrg(d, 0, 90);
    lg_num("Intersect", IntersectClipRect(d, 20, 50, 60, 10));
    GetClipBox(d, &q);
    lg_rect("Intersect.Box", &q);
    PatBlt(d, 0, 0, W, H, BLACKNESS);
    snap("Intersect.Bild");
    fin();
    clr();
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 1, -1);
    SetViewportExt(d, 1, 1);
    SetViewportOrg(d, 0, 90);
    lg_num("Exclude", ExcludeClipRect(d, 20, 50, 60, 10));
    q.left = 0; q.top = 90; q.right = 100; q.bottom = 5;
    FillRect(d, &q, GetStockObject(BLACK_BRUSH));
    snap("Exclude.Bild");
    lg_num("Sicht", RectVisible(d, &q));
    lg_num("Offset", OffsetClipRgn(d, 0, 10));
    fin();
    clr();
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 1, -1);
    SetViewportExt(d, 1, 1);
    SetViewportOrg(d, 0, 90);
    q.left = 10; q.top = 60; q.right = 80; q.bottom = 20;
    FrameRect(d, &q, GetStockObject(BLACK_BRUSH));
    snap("FrameRect");
    InvertRect(d, &q);
    snap("InvertRect");
    q.left = 10; q.top = 20; q.right = 80; q.bottom = 60;
    FillRect(d, &q, GetStockObject(BLACK_BRUSH));
    snap("FillRect.unten");
    fin();
}

/* ---- Rechtecke bei gespiegelten Achsen: was genau wird getroffen ---- */
static void t_flip(void)
{
    static const int m[5][4] = { { 1, -1, 1, 1 }, { -1, 1, 1, 1 }, { 1, 1, 2, -2 },
                                 { 100, 100, 64, -48 }, { 2, -2, 1, 1 } };
    static const char *const nm[] = { "PatBlt", "PatCopy", "PatBlt.neg", "FillRect",
        "Clip", "Exclude", "Punkt", "Linie", "Rectangle", "Opaque", "BitBlt", "Invert",
        "Ellipse", "Stretch", "DIB" };
    char k[32];
    int i, j;
    RECT q;
    POINT o[2], v[3];
    HDC c;
    HBITMAP b, ob;
    static struct { BITMAPINFOHEADER h; RGBQUAD q[2]; } bi;
    static BYTE nul[128];
    lg_group("Spiegel");
    c = CreateCompatibleDC(0);
    b = CreateBitmap(200, 200, 1, 1, 0);
    ob = SelectObject(c, b);
    PatBlt(c, 0, 0, 200, 200, BLACKNESS);
    for (i = 0; i < 5; i++)
        for (j = 0; j < 15; j++) {
            clr();
            SetMapMode(d, MM_ANISOTROPIC);
            SetWindowExt(d, m[i][0], m[i][1]);
            SetViewportExt(d, m[i][2], m[i][3]);
            /* Rechteck in Geraetepunkten um 20,20 - 60,50 */
            SetViewportOrg(d, 0, 0);
            SetWindowOrg(d, 0, 0);
            o[0].x = 20; o[0].y = 20; o[1].x = 60; o[1].y = 50;
            DPtoLP(d, o, 2);
            q.left = o[0].x; q.top = o[0].y; q.right = o[1].x; q.bottom = o[1].y;
            if (q.left > q.right) { q.left = o[1].x; q.right = o[0].x; }
            if (q.top < q.bottom && j != 7 && i != 1) { q.top = o[1].y; q.bottom = o[0].y; }
            wsprintf(k, "%d.%s", i, (LPSTR)nm[j]);
            SelectObject(d, GetStockObject(j == 7 || j == 8 || j == 12 ? WHITE_BRUSH : BLACK_BRUSH));
            switch (j) {
            case 0: PatBlt(d, q.left, q.top, q.right - q.left, q.bottom - q.top, BLACKNESS); break;
            case 1: PatBlt(d, q.left, q.top, q.right - q.left, q.bottom - q.top, PATCOPY); break;
            case 2: PatBlt(d, q.right, q.bottom, q.left - q.right, q.top - q.bottom, PATCOPY); break;
            case 3: FillRect(d, &q, GetStockObject(BLACK_BRUSH)); break;
            case 4:
                IntersectClipRect(d, q.left, q.top, q.right, q.bottom);
                SetMapMode(d, MM_TEXT);
                PatBlt(d, 0, 0, W, H, BLACKNESS);
                break;
            case 5:
                ExcludeClipRect(d, q.left, q.top, q.right, q.bottom);
                SetMapMode(d, MM_TEXT);
                PatBlt(d, 0, 0, W, H, BLACKNESS);
                break;
            case 6: SetPixel(d, q.left, q.top, 0); break;
            case 7: MoveTo(d, q.left, q.top); LineTo(d, q.right, q.top); break;
            case 8: Rectangle(d, q.left, q.top, q.right, q.bottom); break;
            case 9: SetBkColor(d, 0); ExtTextOut(d, 0, 0, ETO_OPAQUE, &q, "", 0, 0); break;
            case 10: BitBlt(d, q.left, q.top, q.right - q.left, q.bottom - q.top, c, 100, 100, SRCCOPY); break;
            case 11: InvertRect(d, &q); break;
            case 12: Ellipse(d, q.left, q.top, q.right, q.bottom); break;
            case 13: StretchBlt(d, q.left, q.top, q.right - q.left, q.bottom - q.top, c, 0, 0, 30, 30, SRCCOPY); break;
            case 14:
                bi.h.biSize = 40; bi.h.biWidth = 16; bi.h.biHeight = 16; bi.h.biPlanes = 1; bi.h.biBitCount = 1;
                bi.q[1].rgbRed = bi.q[1].rgbGreen = bi.q[1].rgbBlue = 255;
                StretchDIBits(d, q.left, q.top, q.right - q.left, q.bottom - q.top, 0, 0, 16, 16, nul,
                              (BITMAPINFO FAR *)&bi, 0, SRCCOPY);
            }
            snap(k);
            fin();
        }
    SelectObject(c, ob);
    DeleteDC(c);
    DeleteObject(b);
    (void)v;
    /* Umrechnen, wenn der Faktor genau +-1 ist */
    lg_group("Faktor");
    for (i = 0; i < 8; i++) {
        static const int e[8][2] = { { 1, -1 }, { -1, 1 }, { 100, -100 }, { -300, 300 },
                                     { -1, -1 }, { 1, 1 }, { 2, -1 }, { 1, -3 } };
        static const int y[7] = { -20, -1, 0, 1, 2, 20, 301 };
        d = CreateCompatibleDC(0);
        SetMapMode(d, MM_ANISOTROPIC);
        SetWindowExt(d, 1, e[i][0]);
        SetViewportExt(d, 1, e[i][1]);
        SetViewportOrg(d, 0, 100);
        s[0] = 0;
        for (j = 0; j < 7; j++) {
            o[0].x = 0; o[0].y = y[j];
            LPtoDP(d, o, 1);
            wsprintf(s + lstrlen(s), "%d ", o[0].y);
        }
        wsprintf(k, "LP.%d.%d", e[i][0], e[i][1]);
        lg_raw(k, s);
        s[0] = 0;
        for (j = 0; j < 7; j++) {
            o[0].x = 0; o[0].y = 100 + y[j];
            DPtoLP(d, o, 1);
            wsprintf(s + lstrlen(s), "%d ", o[0].y);
        }
        wsprintf(k, "DP.%d.%d", e[i][0], e[i][1]);
        lg_raw(k, s);
        SetWindowOrg(d, 0, 7);
        SetViewportOrg(d, 0, 0);
        o[0].x = 0; o[0].y = 7;
        o[1].x = 0; o[1].y = 27;
        LPtoDP(d, o, 2);
        wsprintf(s, "%d %d", o[0].y, o[1].y);
        wsprintf(k, "Org.%d.%d", e[i][0], e[i][1]);
        lg_raw(k, s);
        DeleteDC(d);
    }
}

/* ---- Abbildung und Systemschrift ---- */
static int first(int y0, int y1, int from)      /* erste schwarze Spalte */
{
    int x, y;
    for (x = from; x < W; x++)
        for (y = y0; y < y1; y++)
            if (!(bits[y * (W / 8) + (x >> 3)] & (0x80 >> (x & 7))))
                return x;
    return -1;
}
static void t_map(void)
{
    TEXTMETRIC a, b;
    DWORD e, f;
    int i, p, q, fh;
    static int dx[4];
    static const int mm[] = { 0, 1, 2, 7, 8, 9, 100 };
    char k[24];
    lg_group("Abbild");
    for (i = 0; i < sizeof(mm) / sizeof(mm[0]); i++) {
        d = CreateCompatibleDC(0);
        wsprintf(k, "Mode%d", mm[i]);
        lg_num(k, SetMapMode(d, mm[i]));
        wsprintf(k, "Mode%d.danach", mm[i]);
        lg_num(k, GetMapMode(d));
        if (mm[i] == 7 || mm[i] == 8) {
            wsprintf(k, "Mode%d.Win", mm[i]);
            two(k, GetWindowExt(d));
            wsprintf(k, "Mode%d.View", mm[i]);
            two(k, GetViewportExt(d));
        }
        DeleteDC(d);
    }
    lg_group("Systemschrift");
    clr();
    e = GetTextExtent(d, "Hallo", 5);
    GetTextMetrics(d, &a);
    fh = a.tmHeight;
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 4, 2);
    SetViewportExt(d, 1, 1);
    f = GetTextExtent(d, "Hallo", 5);
    GetTextMetrics(d, &b);
    lg_yes("Breite*4", LOWORD(f) == LOWORD(e) * 4);
    lg_yes("Hoehe*2", HIWORD(f) == HIWORD(e) * 2);
    lg_yes("tmHeight*2", b.tmHeight == a.tmHeight * 2);
    lg_yes("tmAscent*2", b.tmAscent == a.tmAscent * 2);
    lg_yes("tmMaxCharWidth*4", b.tmMaxCharWidth == a.tmMaxCharWidth * 4);
    GetCharWidth(d, 'H', 'H', (int FAR *)&i);
    lg_yes("GetCharWidth*4", i > 20);
    SetTextAlign(d, TA_UPDATECP);
    MoveTo(d, 0, 0);
    TextOut(d, 0, 0, "Hallo", 5);
    lg_yes("Stelle*4", LOWORD(GetCurrentPosition(d)) == LOWORD(f));
    fin();
    clr();
    SetTextAlign(d, TA_UPDATECP | TA_RIGHT);
    MoveTo(d, 100, 0);
    TextOut(d, 0, 0, "Hallo", 5);
    lg_yes("Stelle.rechts", LOWORD(GetCurrentPosition(d)) == 100 - LOWORD(e));
    fin();
    clr();
    SetTextAlign(d, TA_UPDATECP | TA_CENTER);
    MoveTo(d, 100, 0);
    TextOut(d, 0, 0, "Hallo", 5);
    lg_num("Stelle.Mitte", LOWORD(GetCurrentPosition(d)));
    fin();
    clr();                                  /* Abstaende von Hand */
    dx[0] = 40; dx[1] = 30; dx[2] = 9;
    ExtTextOut(d, 0, 0, 0, 0, "III", 3, dx);
    GetBitmapBits(bm, sizeof(bits), bits);
    p = first(0, fh, 0);
    q = first(0, fh, 35);
    lg_num("lpDx.1", q - p);
    p = first(0, fh, 60);
    lg_num("lpDx.2", p - q);
    fin();
    clr();
    SetTextCharacterExtra(d, 12);
    lg_yes("Extra.Ausmass", LOWORD(GetTextExtent(d, "Hallo", 5)) == LOWORD(e) + 60);
    TextOut(d, 0, 0, "II", 2);
    GetBitmapBits(bm, sizeof(bits), bits);
    p = first(0, fh, 0);
    q = first(0, fh, p + 6);
    GetCharWidth(d, 'I', 'I', (int FAR *)&i);
    lg_yes("Extra.Bild", q - p == i || q - p == i + 12);
    fin();
    clr();
    e = GetTextExtent(d, "a b", 3);
    SetTextJustification(d, 25, 1);
    lg_num("Blocksatz", LOWORD(GetTextExtent(d, "a b", 3)) - LOWORD(e));
    fin();
}

/* ---- FloodFill mit Abbildung ---- */
static void t_flood(void)
{
    static const int m[4][4] = { { 1, 1, 1, 1 }, { 1, 2, 1, -2 }, { 10, 10, 3, -3 }, { 1, 1, 3, 3 } };
    int i, r;
    char k[16];
    POINT p;
    lg_group("Fuellen");
    for (i = 0; i < 4; i++) {
        clr();
        SelectObject(d, GetStockObject(WHITE_BRUSH));
        Ellipse(d, 10, 10, 110, 80);
        Rectangle(d, 40, 30, 70, 50);
        SetMapMode(d, MM_ANISOTROPIC);
        SetWindowExt(d, m[i][0], m[i][1]);
        SetViewportExt(d, m[i][2], m[i][3]);
        SetViewportOrg(d, 0, 90);
        p.x = 90; p.y = 45;
        DPtoLP(d, &p, 1);
        SelectObject(d, GetStockObject(BLACK_BRUSH));
        r = FloodFill(d, p.x, p.y, 0);
        wsprintf(k, "Flood%d", i);
        lg_num(k, r);
        wsprintf(k, "Flood%d.Bild", i);
        snap(k);
        fin();
    }
    /* grosses Bild: ein Weg durch 174 Spalten, dazu Punkte im Raster */
    {
        HDC c = CreateCompatibleDC(0);
        HBITMAP b = CreateBitmap(696, 500, 1, 1, 0), ob;
        int x, y;
        DWORD t, t2;
        ob = SelectObject(c, b);
        PatBlt(c, 0, 0, 696, 500, WHITENESS);
        for (x = 3; x < 696; x += 4) {
            MoveTo(c, x, x & 4 ? 0 : 1);
            LineTo(c, x, x & 4 ? 499 : 500);
        }
        for (y = 5; y < 500; y += 10)
            for (x = 1; x < 696; x += 8)
                SetPixel(c, x, y, 0);
        SelectObject(c, GetStockObject(BLACK_BRUSH));
        t = GetTickCount();
        lg_num("Gross", FloodFill(c, 0, 250, 0));
        t = GetTickCount() - t;
        for (r = i = 0, y = 0; y < 500; y += 7)
            for (x = 0; x < 696; x += 9)
                if (GetPixel(c, x, y) != 0)
                    r++;
        lg_num("Gross.weiss", r);
        lg_num("Gross.Ende", GetPixel(c, 693, 400) == 0);
        PatBlt(c, 0, 0, 696, 500, WHITENESS);
        t2 = GetTickCount();
        lg_num("Leer", FloodFill(c, 100, 250, 0));
        t2 = GetTickCount() - t2;
        lg_num("Leer.Ende", GetPixel(c, 693, 499) == 0);
        lg_group("env");                        /* nur zum Ansehen        */
        lg_num("FloodFill.ms", (long)t);
        lg_num("FloodFill.leer.ms", (long)t2);
        SelectObject(c, ob);
        DeleteObject(b);
        DeleteDC(c);
    }
}

/* ---- Vielecke ---- */
static POINT pt[1300];
static int cnt[80];
static void t_poly(void)
{
    static const int nn[] = { 200, 256, 257, 400, 1000 };
    int i, k, n;
    char g[24];
    lg_group("Vieleck");
    for (k = 0; k < 5; k++) {               /* Kamm: Zacken auf und ab */
        n = nn[k];
        for (i = 0; i < n - 2; i++) {
            pt[i].x = 4 + i % 120;
            pt[i].y = (i & 1) ? 10 + i / 120 * 4 : 40 + i / 120 * 3;
        }
        pt[n - 2].x = 123; pt[n - 2].y = 90;
        pt[n - 1].x = 4; pt[n - 1].y = 90;
        clr();
        SelectObject(d, GetStockObject(BLACK_BRUSH));
        SelectObject(d, GetStockObject(NULL_PEN));
        lg_num((wsprintf(g, "Poly%d.rc", n), g), Polygon(d, pt, n));
        snap((wsprintf(g, "Poly%d", n), g));
        fin();
        clr();
        SelectObject(d, GetStockObject(BLACK_BRUSH));
        SelectObject(d, GetStockObject(NULL_PEN));
        SetPolyFillMode(d, WINDING);
        Polygon(d, pt, n);
        snap((wsprintf(g, "Poly%d.w", n), g));
        fin();
    }
    for (k = 20; k <= 70; k += 25) {        /* Rahmen mit Loechern */
        pt[0].x = 2; pt[0].y = 2; pt[1].x = 126; pt[1].y = 2;
        pt[2].x = 126; pt[2].y = 94; pt[3].x = 2; pt[3].y = 94; pt[4] = pt[0];
        cnt[0] = 5;
        for (i = 1; i < k; i++) {
            int x = 6 + (i % 10) * 12, y = 6 + (i / 10) * 12;
            pt[i * 5].x = x; pt[i * 5].y = y;
            pt[i * 5 + 1].x = x + 7; pt[i * 5 + 1].y = y;
            pt[i * 5 + 2].x = x + 7; pt[i * 5 + 2].y = y + 6;
            pt[i * 5 + 3].x = x; pt[i * 5 + 3].y = y + 6;
            pt[i * 5 + 4] = pt[i * 5];
            cnt[i] = 5;
        }
        clr();
        SelectObject(d, GetStockObject(BLACK_BRUSH));
        SelectObject(d, GetStockObject(NULL_PEN));
        PolyPolygon(d, pt, cnt, k);
        snap((wsprintf(g, "Ringe%d", k), g));
        fin();
    }
}

/* ---- Vieleck als Region ---- */
static void in5(LPCSTR k, HRGN r)
{
    int x, y, n = 0;
    for (y = 2; y < H; y += 5)
        for (x = 2; x < W; x += 5)
            if (PtInRegion(r, x, y))
                n++;
    lg_num(k, n);
}
static void t_prgn(void)
{
    static POINT tri[3] = { { 10, 80 }, { 60, 10 }, { 110, 80 } };
    static POINT st[5] = { { 64, 4 }, { 94, 90 }, { 14, 36 }, { 114, 36 }, { 34, 90 } };
    static POINT le[6] = { { 10, 10 }, { 50, 10 }, { 50, 50 }, { 110, 50 }, { 110, 85 }, { 10, 85 } };
    static POINT ho[8] = { { 10, 10 }, { 110, 10 }, { 110, 90 }, { 10, 90 },
                           { 30, 30 }, { 90, 30 }, { 90, 70 }, { 30, 70 } };
    static int hc[2] = { 4, 4 };
    static POINT kl[3] = { { 10, 10 }, { 30, 10 }, { 20, 30 } };
    HRGN r;
    int m;
    char k[24];
    lg_group("Region");
    r = CreatePolygonRgn(tri, 3, ALTERNATE);
    rg("Dreieck", r);
    in5("Dreieck.Punkte", r);
    clr(); FillRgn(d, r, GetStockObject(BLACK_BRUSH)); snap("Dreieck.Bild");
    SelectClipRgn(d, r);
    fin();
    clr(); SelectClipRgn(d, r); PatBlt(d, 0, 0, W, H, BLACKNESS); snap("Dreieck.Clip"); fin();
    DeleteObject(r);
    r = CreatePolygonRgn(kl, 3, ALTERNATE);
    rg("Klein", r);
    clr(); PaintRgn(d, r); FillRgn(d, r, GetStockObject(BLACK_BRUSH)); snap("Klein.Bild"); fin();
    clr(); InvertRgn(d, r); snap("Klein.Invert"); fin();
    DeleteObject(r);
    for (m = ALTERNATE; m <= WINDING; m++) {
        r = CreatePolygonRgn(st, 5, m);
        wsprintf(k, "Stern%d", m);
        rg(k, r);
        wsprintf(k, "Stern%d.Punkte", m);
        in5(k, r);
        clr(); FillRgn(d, r, GetStockObject(BLACK_BRUSH));
        snap((wsprintf(k, "Stern%d.Bild", m), k)); fin();
        DeleteObject(r);
    }
    r = CreatePolygonRgn(le, 6, ALTERNATE);
    rg("Winkel", r);
    in5("Winkel.Punkte", r);
    clr(); FillRgn(d, r, GetStockObject(BLACK_BRUSH)); snap("Winkel.Bild"); fin();
    DeleteObject(r);
    r = CreatePolyPolygonRgn(ho, hc, 2, ALTERNATE);
    rg("Loch", r);
    lg_num("Loch.Mitte", PtInRegion(r, 60, 50));
    lg_num("Loch.Rand", PtInRegion(r, 20, 20));
    clr(); FillRgn(d, r, GetStockObject(BLACK_BRUSH)); snap("Loch.Bild"); fin();
    DeleteObject(r);
    r = CreatePolygonRgn(tri, 2, ALTERNATE);
    lg_yes("Zwei", r != 0);
    if (r) { rg("Zwei.Box", r); DeleteObject(r); }
}

/* ---- SaveDC, viele DCs ---- */
static void t_dc(void)
{
    static HDC c[40];
    int i, k, n = 0, ok = 1;
    RECT q;
    HRGN r;
    lg_group("DC");
    clr();
    for (i = 1; i <= 40; i++)
        if (SaveDC(d) == i)
            n = i;
        else
            ok = 0;
    lg_num("Save40", n);
    lg_yes("Save40.ok", ok);
    lg_num("Restore0", RestoreDC(d, 0));
    lg_num("Restore99", RestoreDC(d, 99));
    lg_num("Restore-50", RestoreDC(d, -50));
    lg_num("Restore3", RestoreDC(d, 3));
    lg_num("danach", SaveDC(d));
    lg_num("Restore-2", RestoreDC(d, -2));
    lg_num("danach2", SaveDC(d));
    fin();
    clr();
    IntersectClipRect(d, 10, 10, 60, 60);
    SaveDC(d);
    r = CreateRectRgn(20, 20, 90, 90);
    SelectClipRgn(d, r);
    SetPolyFillMode(d, WINDING);
    SetTextCharacterExtra(d, 4);
    SetMapMode(d, MM_LOENGLISH);
    RestoreDC(d, -1);
    GetClipBox(d, &q);
    lg_rect("Clip", &q);
    lg_num("Fuell", GetPolyFillMode(d));
    lg_num("Extra", GetTextCharacterExtra(d));
    lg_num("Mode", GetMapMode(d));
    lg_num("OffsetClip", OffsetClipRgn(d, 100, 0));
    GetClipBox(d, &q);
    lg_rect("OffsetClip.Box", &q);
    lg_num("OffsetClip2", OffsetClipRgn(d, -100, 0));
    GetClipBox(d, &q);
    lg_rect("OffsetClip2.Box", &q);
    SelectClipRgn(d, 0);
    lg_num("OffsetOhne", OffsetClipRgn(d, 20, 10));
    GetClipBox(d, &q);
    lg_rect("OffsetOhne.Box", &q);
    SelectClipRgn(d, r);
    GetClipBox(d, &q);
    lg_rect("Select.Box", &q);
    OffsetClipRgn(d, 100, 0);
    GetClipBox(d, &q);
    lg_rect("Weg.Box", &q);
    SelectClipRgn(d, 0);
    GetClipBox(d, &q);
    lg_rect("Null.Box", &q);
    DeleteObject(r);
    fin();
    /* welche Stufe stellt RestoreDC her */
    for (k = 0; k < 9; k++) {
        static const int lv[9] = { 0, 1, 2, 3, 4, -1, -2, -3, -4 };
        char g[24];
        clr();
        SelectObject(d, bm);
        for (i = 1; i <= 3; i++) {
            SetTextColor(d, i);
            SaveDC(d);
        }
        SetTextColor(d, 9);
        i = RestoreDC(d, lv[k]);
        wsprintf(g, "Stufe%d", lv[k]);
        wsprintf(s, "%d %ld", i, GetTextColor(d));
        lg_raw(g, s);
        wsprintf(g, "Stufe%d.neu", lv[k]);
        lg_num(g, SaveDC(d));
        fin();
    }
    /* bleibt die gewaehlte Bitmap */
    clr();
    SaveDC(d);
    {
        HBITMAP b = CreateBitmap(8, 8, 1, 1, 0);
        SelectObject(d, b);
        RestoreDC(d, -1);
        lg_yes("Bitmap.zurueck", SelectObject(d, b) == bm);
        SelectObject(d, bm);
        DeleteObject(b);
    }
    fin();
    for (i = n = 0; i < 40; i++)
        if ((c[i] = CreateCompatibleDC(0)) != 0) {
            n++;
            SetPolyFillMode(c[i], WINDING);
            SetTextCharacterExtra(c[i], i + 1);
        }
    lg_num("Viele", n);
    for (i = n = 0; i < 40; i++)
        if (c[i] && GetPolyFillMode(c[i]) == WINDING && GetTextCharacterExtra(c[i]) == i + 1)
            n++;
    lg_num("Viele.Zustand", n);
    for (i = 0; i < 40; i++)
        if (c[i])
            DeleteDC(c[i]);
}

/* ---- Bitmaps ---- */
static void t_bmp(void)
{
    static BYTE v[64];
    HBITMAP b;
    HDC c;
    static struct { BITMAPINFOHEADER h; RGBQUAD q[16]; } bi;
    BITMAPINFO FAR *pb;
    WORD FAR *pw;
    HGLOBAL g;
    int i;
    lg_group("Bits");
    b = CreateBitmap(32, 8, 1, 1, 0);
    fill(v, 0, 64);
    lg_num("Set32", SetBitmapBits(b, 32, v));
    fill(v, 0xFF, 64);
    lg_num("Set8", SetBitmapBits(b, 8, v));
    fill(v, 0x55, 64);
    lg_num("Get32", GetBitmapBits(b, 32, v));
    lg_bytes("Get32.Bytes", v, 34);
    fill(v, 0x55, 64);
    lg_num("Get10", GetBitmapBits(b, 10, v));
    lg_bytes("Get10.Bytes", v, 12);
    fill(v, 0x55, 64);
    lg_num("Get60", GetBitmapBits(b, 60, v));
    lg_bytes("Get60.Bytes", v + 28, 8);
    fill(v, 0xF0, 64);
    lg_num("Set7", SetBitmapBits(b, 7, v));
    GetBitmapBits(b, 32, v);
    lg_bytes("Set7.Bytes", v, 12);
    lg_num("Set60", SetBitmapBits(b, 60, v));
    lg_num("Get0", GetBitmapBits(b, 0, v));
    DeleteObject(b);
    /* SetDIBits mit einem DIB, das niedriger ist als die Bitmap */
    b = CreateBitmap(32, 16, 1, 1, 0);
    c = CreateCompatibleDC(0);
    SelectObject(c, b);
    PatBlt(c, 0, 0, 32, 16, WHITENESS);
    DeleteDC(c);
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    bi.h.biWidth = 32;
    bi.h.biHeight = 4;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 1;
    bi.q[1].rgbRed = bi.q[1].rgbGreen = bi.q[1].rgbBlue = 255;
    fill(v, 0, 64);
    v[0] = v[1] = 0xFF;
    lg_num("SetDIB.niedrig", SetDIBits(sc, b, 0, 4, v, (BITMAPINFO FAR *)&bi, 0));
    fill(v, 0x55, 64);
    GetBitmapBits(b, 64, v);
    lg_bytes("SetDIB.niedrig.Bild", v, 64);
    DeleteObject(b);
    /* DIB_PAL_COLORS: Kopf und 16 Woerter in einem Block genau dieser
       Groesse */
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + 32);
    pb = (BITMAPINFO FAR *)GlobalLock(g);
    pb->bmiHeader = bi.h;
    pb->bmiHeader.biBitCount = 4;
    pw = (WORD FAR *)((LPSTR)pb + sizeof(BITMAPINFOHEADER));
    for (i = 0; i < 16; i++)
        pw[i] = 15 - i;
    for (i = 0; i < 64; i++)
        v[i] = (BYTE)((i & 7) * 0x22 + ((i & 7) + ((i & 7) << 4)));
    clr();
    lg_num("Pal.Stretch", StretchDIBits(d, 0, 0, 32, 4, 0, 0, 32, 4, v, pb, DIB_PAL_COLORS, SRCCOPY));
    snap("Pal.Bild");
    b = CreateDIBitmap(sc, &pb->bmiHeader, CBM_INIT, v, pb, DIB_PAL_COLORS);
    c = CreateCompatibleDC(sc);
    SelectObject(c, b);
    for (i = 0; i < 4; i++) {
        char k[16];
        wsprintf(k, "Pal.Punkt%d", i);
        lg_hex(k, GetPixel(c, i * 2, 0));
    }
    DeleteDC(c);
    DeleteObject(b);
    fin();
    GlobalUnlock(g);
    GlobalFree(g);
}

/* ---- Paletten ---- */
static void t_pal(void)
{
    static struct { WORD v, n; PALETTEENTRY e[4]; } p = { 0x300, 4 };
    static HPALETTE h[40];
    int i, n = 0;
    lg_group("Palette");
    for (i = 0; i < 40; i++) {
        p.e[0].peRed = (BYTE)i;
        if ((h[i] = CreatePalette((LOGPALETTE FAR *)&p)) != 0)
            n++;
    }
    lg_num("Viele", n);
    for (i = n = 0; i < 40; i++)
        if (h[i]) {
            PALETTEENTRY e;
            e.peRed = 99;
            GetPaletteEntries(h[i], 0, 1, &e);
            if (e.peRed == i)
                n++;
            DeleteObject(h[i]);
        }
    lg_num("Viele.gleich", n);
}

/* ---- Metadateien ---- */
static unsigned long nrec;
int CALLBACK __export EnumProc(HDC h, HANDLETABLE FAR *t, METARECORD FAR *m, int n, LPARAM l)
{
    (void)h; (void)t; (void)m; (void)n; (void)l;
    nrec++;
    return 1;
}
static WORD mfw[64];
static int mfn;
static void rec(WORD fn, int n, WORD a, WORD b, WORD c, WORD e)
{
    mfw[mfn++] = 3 + n; mfw[mfn++] = 0; mfw[mfn++] = fn;
    if (n > 0) mfw[mfn++] = a;
    if (n > 1) mfw[mfn++] = b;
    if (n > 2) mfw[mfn++] = c;
    if (n > 3) mfw[mfn++] = e;
}
static void t_mf(void)
{
    HDC m;
    HMETAFILE f, f2;
    FARPROC p;
    long i;
    HGLOBAL g;
    WORD FAR *w;
    int k;
    lg_group("Meta");
    /* 6.000 Rechtecke zu 14 Byte = 84 KB, das letzte allein unten */
    m = CreateMetaFile(0);
    for (i = 0; i < 6000; i++) {
        k = (int)i % 100;
        Rectangle(m, k, 0, k + 10, 20);
    }
    Rectangle(m, 100, 80, 120, 90);
    f = CloseMetaFile(m);
    lg_yes("Gross", f != 0);
    if (f) {
        lg_num("Gross.Bytes", (long)GlobalSize(f) >= 84000L);
        p = MakeProcInstance((FARPROC)EnumProc, inst);
        nrec = 0;
        lg_num("Gross.Enum", EnumMetaFile(sc, f, (MFENUMPROC)p, 0));
        lg_num("Gross.Saetze", (long)nrec);
        FreeProcInstance(p);
        clr();
        SelectObject(d, GetStockObject(BLACK_BRUSH));
        lg_num("Gross.Play", PlayMetaFile(d, f));
        snap("Gross.Bild");
        fin();
        f2 = CopyMetaFile(f, "C:\\R_GD2.WMF");
        lg_yes("Gross.Datei", f2 != 0);
        if (f2) DeleteMetaFile(f2);
        DeleteMetaFile(f);
        f = GetMetaFile("C:\\R_GD2.WMF");
        lg_yes("Gross.Lesen", f != 0);
        if (f) {
            clr();
            SelectObject(d, GetStockObject(BLACK_BRUSH));
            lg_num("Gross.Play2", PlayMetaFile(d, f));
            snap("Gross.Bild2");
            fin();
            DeleteMetaFile(f);
        }
        _lclose(_lcreat("C:\\R_GD2.WMF", 0));
    }
    /* FloodFill aufzeichnen, Nummer und Laenge der Saetze */
    m = CreateMetaFile(0);
    MoveTo(m, 5, 5);
    FloodFill(m, 20, 21, RGB(1, 2, 3));
    ExtFloodFill(m, 30, 31, RGB(4, 5, 6), FLOODFILLSURFACE);
    f = CloseMetaFile(m);
    w = (WORD FAR *)GlobalLock(f);
    lg_num("Fuell.Worte", w[3]);
    lg_bytes("Fuell.Saetze", (BYTE FAR *)w + 18, (w[3] - 9) * 2);
    GlobalUnlock(f);
    DeleteMetaFile(f);
    /* von Hand: SaveDC ohne RestoreDC */
    mfn = 9;
    rec(0x001E, 0, 0, 0, 0, 0);
    rec(0x0103, 1, 8, 0, 0, 0);
    rec(0x020C, 2, 50, 50, 0, 0);
    rec(0x001E, 0, 0, 0, 0, 0);
    rec(0x0108, 1, 7, 0, 0, 0);
    rec(0, 0, 0, 0, 0, 0);
    mfw[0] = 1; mfw[1] = 9; mfw[2] = 0x300; mfw[3] = mfn; mfw[4] = 0; mfw[5] = 0; mfw[6] = 5;
    g = GlobalAlloc(GMEM_MOVEABLE, mfn * 2);
    w = (WORD FAR *)GlobalLock(g);
    for (k = 0; k < mfn; k++)
        w[k] = mfw[k];
    GlobalUnlock(g);
    f = SetMetaFileBits(g);
    clr();
    lg_num("Offen.Play", PlayMetaFile(d, f));
    lg_num("Offen.Mode", GetMapMode(d));
    lg_num("Offen.Extra", GetTextCharacterExtra(d));
    lg_num("Offen.Save", SaveDC(d));
    fin();
    DeleteMetaFile(f);
    /* StretchDIBits mit Palettennummern im Satz */
    k = 9;
    mfw[0] = 1; mfw[1] = 9; mfw[2] = 0x300; mfw[4] = 0; mfw[5] = 0; mfw[6] = 60;
    mfw[k++] = 3 + 11 + 20 + 2 + 2; mfw[k++] = 0; mfw[k++] = 0x0F43;
    mfw[k++] = 0x0020; mfw[k++] = 0x00CC;   /* SRCCOPY */
    mfw[k++] = 1;                           /* DIB_PAL_COLORS */
    mfw[k++] = 1; mfw[k++] = 16; mfw[k++] = 0; mfw[k++] = 0;
    mfw[k++] = 1; mfw[k++] = 16; mfw[k++] = 0; mfw[k++] = 0;
    {
        BITMAPINFOHEADER *b = (BITMAPINFOHEADER *)(mfw + k);
        fill(b, 0, sizeof(*b));
        b->biSize = 40; b->biWidth = 16; b->biHeight = 1; b->biPlanes = 1; b->biBitCount = 1;
        k += 20;
    }
    mfw[k++] = 0; mfw[k++] = 19;            /* schwarz, weiss */
    mfw[k++] = 0x0FF0; mfw[k++] = 0;
    mfw[k++] = 3; mfw[k++] = 0; mfw[k++] = 0;
    mfw[3] = k;
    g = GlobalAlloc(GMEM_MOVEABLE, k * 2);
    w = (WORD FAR *)GlobalLock(g);
    while (k--)
        w[k] = mfw[k];
    GlobalUnlock(g);
    f = SetMetaFileBits(g);
    clr();
    PlayMetaFile(d, f);
    snap("PalDIB");
    fin();
    DeleteMetaFile(f);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev; (void)show;
    inst = hi;
    SetErrorMode(0x8001);
    lg_open(hi, "R_GD2");
    sc = GetDC(0);
    bm = CreateBitmap(W, H, 1, 1, 0);
    t_pen();
    t_sel();
    t_rect();
    t_flip();
    t_map();
    t_flood();
    t_poly();
    t_prgn();
    t_dc();
    t_bmp();
    t_pal();
    t_mf();
    DeleteObject(bm);
    ReleaseDC(0, sc);
    lg_note("Ende");
    lg_close();
    if (cmd[0] == '/' && (cmd[1] == 'X' || cmd[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}
