/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_MF.EXE (docs/WIN16-TEST.md, Stufe 4):
 * Metadateien. Gemessen werden die Saetze, die Windows 3.1 beim
 * Aufzeichnen schreibt (GetMetaFileBits: Kopf und jeder Satz als Worte),
 * die Rueckgaben der GDI-Aufrufe auf einem Metadatei-DC, EnumMetaFile,
 * Datei-Metadateien (CreateMetaFile mit Namen, GetMetaFile, CopyMetaFile)
 * und das Abspielen (PlayMetaFile) als Bild wie in R_GDI (CRC +
 * MF\nnnm.BMP / nnnf.BMP). Schrift: R_TEST.FON wie in R_TXT.
 * Ideen nach Wines gdi32-Tests (metafile.c, LGPL), Code eigen.
 */
#include "w16log.h"

int WINAPI SetRelAbs(HDC, int);              /* GDI.5, im SDK ohne Prototyp */

#define W 96
#define H 48


static HDC dm, df;
static HBITMAP bm, bf, om, of;
static char sfx;
static int ncase;
static char k[64], v[200];

static struct {
    BITMAPINFOHEADER h;
    RGBQUAD c[16];
} bi;
static BYTE bits[(W / 2) * H];

static void fill(void FAR *p, int c, unsigned n)
{
    BYTE FAR *b = (BYTE FAR *)p;
    while (n--)
        *b++ = (BYTE)c;
}

static LPCSTR kk(LPCSTR n)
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
    SelectObject(d, sfx == 'm' ? om : of);
    s = GetDC(0);
    if (GetDIBits(s, b, 0, H, bits, (BITMAPINFO FAR *)&bi, DIB_RGB_COLORS) != H)
        fill(bits, 0xEE, n);
    ReleaseDC(0, s);
    SelectObject(d, b);
    ncase++;
    wsprintf(v, "%08lX #%03d", crc32(bits, n), ncase);
    lg_raw(kk(name), v);
    wsprintf(v, "MF\\%03d%c.BMP", ncase, sfx);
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

/* ---- Metadatei ausgeben ---------------------------------------------- */
static LPCSTR grp;
static char key[64];
static LPCSTR K(LPCSTR n)
{
    wsprintf(key, "%s.%s", grp, n);
    return key;
}

/* Fuellbytes am Ende jeder DIB-Zeile auf 0 */
static void dibpad(BYTE FAR *b, WORD nb)
{
    WORD wd = *(WORD FAR *)(b + 4), ht = *(WORD FAR *)(b + 8), bpp = b[14];
    WORD nc = *(WORD FAR *)(b + 32), row, used, y, x;
    if (!nc && bpp <= 8)
        nc = 1 << bpp;
    row = ((wd * bpp + 31) / 32) * 4;
    used = (wd * bpp + 7) / 8;
    b += 40 + nc * 4;
    for (y = 0; y < ht; y++)
        for (x = used; x < row; x++)
            if (40 + nc * 4 + y * row + x < nb)
                b[y * row + x] = 0;
}

/* Kopf und Saetze als Worte: "fn laenge w0 w1 ..." (hoechstens 14 Worte,
   laengere Saetze mit CRC ueber den Rest) */
static void dump(HGLOBAL g)
{
    WORD FAR *w = (WORD FAR *)GlobalLock(g);
    DWORD sz = GlobalSize(g), len;
    WORD o, i, n, nr = 0;
    char *p;
    if (!w) {
        lg_raw(K("bits"), "kein Speicher");
        return;
    }
    wsprintf(v, "%04X %04X %04X %04X %04X %04X %04X %04X %04X",
             w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]);
    lg_raw(K("kopf"), v);
    for (o = w[1]; (DWORD)o * 2 + 6 <= sz; ) {
        len = *(DWORD FAR *)(w + o);
        if (len < 3)
            break;
        if (w[o + 2] == 0x02FB && len > 3 + 9) {  /* Schriftname: Rest nach
                                                   der Null ist Zufall    */
            BYTE FAR *b = (BYTE FAR *)(w + o + 3 + 9);
            WORD j = 0, nb = ((WORD)len - 3 - 9) * 2;
            while (j < nb && b[j])
                j++;
            while (j < nb)
                b[j++] = 0;
        }
        if ((w[o + 2] == 0x0142 && len > 3 + 22) || (w[o + 2] == 0x0940 && len > 12) ||
            (w[o + 2] == 0x0B41 && len > 13))   /* DIB: Fuellbytes der
                                                   Zeilen sind Zufall     */
            dibpad((BYTE FAR *)(w + o + 3 + (w[o + 2] == 0x0142 ? 2 : w[o + 2] == 0x0940 ? 8 : 10)),
                   ((WORD)len - 3) * 2);
        if (w[o + 2] == 0x06FF && len > 5)       /* Region: Zaehler von
                                                   Windows, je Lauf anders */
            w[o + 3 + 2] = 0;
        p = v;
        p += wsprintf(p, "%04X %lu:", w[o + 2], len);
        n = (WORD)len - 3;
        for (i = 0; i < n && i < 14; i++)
            p += wsprintf(p, " %04X", w[o + 3 + i]);
        if (n > 14)
            wsprintf(p, " .. %08lX", crc32((const BYTE FAR *)(w + o + 3 + 14), (n - 14) * 2));
        wsprintf(k, "%s.r%02d", grp, nr++);
        lg_raw(k, v);
        if (w[o + 2] == 0x0142 || w[o + 2] == 0x0940 || w[o + 2] == 0x0B41) {
            WORD a;                             /* DIB ganz ausgeben      */
            for (a = 14; a < n; a += 14) {
                p = v;
                for (i = a; i < n && i < a + 14; i++)
                    p += wsprintf(p, " %04X", w[o + 3 + i]);
                wsprintf(k, "%s.r%02d.%d", grp, nr - 1, a / 14);
                lg_raw(k, v);
            }
        }
        if (w[o + 2] == 0 || len > 0x7FFFUL)
            break;
        o += (WORD)len;
    }
    GlobalUnlock(g);
}

static int nenum, nenob;
static char *ep;
int CALLBACK __export EnumProc(HDC d, HANDLETABLE FAR *t, METARECORD FAR *r, int no, LPARAM l)
{
    int i;
    (void)l;
    if (nenum < 30)
        ep += wsprintf(ep, " %X", r->rdFunction);
    nenum++;
    PlayMetaFileRecord(d, t, r, no);
    nenob = 0;
    for (i = 0; i < no; i++)
        if (t->objectHandle[i])
            nenob++;
    return 1;
}
static FARPROC enp;

/* Metadatei schliessen, Saetze ausgeben, abspielen (einfarbig + Farbe),
   aufzaehlen; Rueckgabe der Handle */
static HMETAFILE fin(HDC mf, int vx)
{
    HMETAFILE h = CloseMetaFile(mf);
    HGLOBAL g;
    int i;
    lg_yes(K("CloseMetaFile"), h != 0);
    if (!h)
        return 0;
    g = GetMetaFileBits(h);
    lg_yes(K("GetMetaFileBits"), g != 0);
    dump(g);
    h = SetMetaFileBits(g);
    lg_yes(K("SetMetaFileBits"), h != 0);
    for (i = 0; i < 2; i++) {
        HDC d = i ? df : dm;
        sfx = i ? 'f' : 'm';
        PatBlt(d, 0, 0, W, H, WHITENESS);
        SaveDC(d);
        if (vx) {                               /* Ziel skaliert         */
            SetMapMode(d, MM_ANISOTROPIC);
            SetWindowExt(d, 100, 100);
            SetViewportExt(d, W, H);
        }
        wsprintf(v, "%s.play", grp);
        lg_yes(v, PlayMetaFile(d, h));
        RestoreDC(d, -1);
        snap(grp);
    }
    PatBlt(dm, 0, 0, W, H, WHITENESS);
    nenum = 0;
    nenob = 0;
    ep = v;
    *ep = 0;
    SaveDC(dm);
    i = EnumMetaFile(dm, h, (MFENUMPROC)enp, 0);
    RestoreDC(dm, -1);
    wsprintf(k, "%s.enum", grp);
    lg_raw(k, v);
    wsprintf(v, "rc%d n%d ob%d", i, nenum, nenob);
    wsprintf(k, "%s.enum.n", grp);
    lg_raw(k, v);
    return h;
}

static HDC beg(LPCSTR g)
{
    HDC d = CreateMetaFile(NULL);
    grp = g;
    lg_yes(K("CreateMetaFile"), d != 0);
    return d;
}
static void done(HMETAFILE h)
{
    if (h)
        lg_yes(K("DeleteMetaFile"), DeleteMetaFile(h));
}

static HFONT mkfont(LPCSTR face, int h, int wt)
{
    return CreateFont(h, 0, 0, 0, wt, 0, 0, 0, ANSI_CHARSET,
                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                      DEFAULT_PITCH | FF_DONTCARE, face);
}

/* ---- Faelle ---------------------------------------------------------- */
static void m_zustand(void)
{
    HDC d = beg("Zustand");
    lg_hex(K("r.SetMapMode"), SetMapMode(d, MM_ANISOTROPIC));
    lg_hex(K("r.SetWindowOrg"), SetWindowOrg(d, -10, -5));
    lg_hex(K("r.SetWindowExt"), SetWindowExt(d, 200, 100));
    lg_hex(K("r.SetBkColor"), SetBkColor(d, RGB(0, 0, 255)));
    lg_hex(K("r.SetBkMode"), SetBkMode(d, TRANSPARENT));
    lg_hex(K("r.SetTextColor"), SetTextColor(d, RGB(255, 0, 0)));
    lg_hex(K("r.SetROP2"), SetROP2(d, R2_COPYPEN));
    lg_hex(K("r.SetTextAlign"), SetTextAlign(d, TA_LEFT | TA_TOP));
    lg_hex(K("r.SetPolyFillMode"), SetPolyFillMode(d, WINDING));
    lg_hex(K("r.SetStretchBltMode"), SetStretchBltMode(d, COLORONCOLOR));
    lg_hex(K("r.SetTextCharacterExtra"), SetTextCharacterExtra(d, 1));
    lg_hex(K("r.SetRelAbs"), SetRelAbs(d, 1));
    lg_hex(K("r.SaveDC"), SaveDC(d));
    lg_hex(K("r.OffsetWindowOrg"), OffsetWindowOrg(d, 2, 3));
    lg_hex(K("r.ScaleWindowExt"), ScaleWindowExt(d, 1, 1, 1, 1));
    lg_hex(K("r.RestoreDC"), RestoreDC(d, -1));
    lg_hex(K("r.Rectangle"), Rectangle(d, 0, 0, 100, 50));
    lg_hex(K("r.GetDeviceCaps"), GetDeviceCaps(d, TECHNOLOGY));
    lg_hex(K("r.GetMapMode"), GetMapMode(d));
    lg_hex(K("r.GetBkColor"), GetBkColor(d));
    lg_hex(K("r.GetTextColor"), GetTextColor(d));
    lg_hex(K("r.GetCurrentPosition"), GetCurrentPosition(d));
    lg_hex(K("r.GetWindowExt"), GetWindowExt(d));
    done(fin(d, 0));
}

static void m_linien(void)
{
    static POINT pt[4] = { { 5, 40 }, { 20, 5 }, { 40, 30 }, { 60, 8 } };
    HDC d = beg("Linien");
    HPEN p = CreatePen(PS_SOLID, 1, RGB(255, 0, 0));
    HPEN p2 = CreatePen(PS_DOT, 1, RGB(0, 0, 255));
    {
        HGDIOBJ r = SelectObject(d, p);
        lg_raw(K("r.SelectObject"), r == (HGDIOBJ)p ? "neu" : r == GetStockObject(BLACK_PEN) ? "alt" :
               r == (HGDIOBJ)1 ? "1" : "anders");
    }
    lg_hex(K("r.MoveTo"), MoveTo(d, 2, 2));
    lg_hex(K("r.LineTo"), LineTo(d, 90, 10));
    lg_hex(K("r.Polyline"), Polyline(d, pt, 4));
    SelectObject(d, p2);
    lg_hex(K("r.Arc"), Arc(d, 50, 10, 94, 46, 94, 28, 50, 28));
    SelectObject(d, p);                         /* wieder: kein neuer Satz */
    LineTo(d, 90, 46);
    lg_hex(K("r.SetPixel"), SetPixel(d, 1, 46, RGB(0, 0, 0)));
    SelectObject(d, GetStockObject(BLACK_PEN));
    LineTo(d, 2, 46);
    DeleteObject(p);
    DeleteObject(p2);
    done(fin(d, 0));
}

static void m_flaechen(void)
{
    static POINT pt[5] = { { 50, 4 }, { 70, 44 }, { 30, 20 }, { 70, 20 }, { 30, 44 } };
    static POINT pp[6] = { { 2, 30 }, { 12, 30 }, { 7, 46 }, { 14, 30 }, { 24, 30 }, { 19, 46 } };
    static int pc[2] = { 3, 3 };
    HDC d = beg("Flaechen");
    HBRUSH b = CreateSolidBrush(RGB(0, 255, 0));
    HBRUSH hb = CreateHatchBrush(HS_DIAGCROSS, RGB(0, 0, 0));
    SelectObject(d, b);
    lg_hex(K("r.Rectangle"), Rectangle(d, 2, 2, 30, 20));
    lg_hex(K("r.Ellipse"), Ellipse(d, 32, 2, 60, 20));
    SelectObject(d, hb);
    lg_hex(K("r.RoundRect"), RoundRect(d, 62, 2, 94, 20, 8, 8));
    SetPolyFillMode(d, WINDING);
    lg_hex(K("r.Polygon"), Polygon(d, pt, 5));
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    lg_hex(K("r.PolyPolygon"), PolyPolygon(d, pp, pc, 2));
    lg_hex(K("r.Pie"), Pie(d, 70, 22, 94, 46, 94, 34, 82, 22));
    SelectObject(d, GetStockObject(NULL_BRUSH));
    lg_hex(K("r.Chord"), Chord(d, 26, 30, 50, 46, 50, 38, 26, 38));
    lg_hex(K("r.PatBlt"), PatBlt(d, 52, 40, 16, 6, PATINVERT));
    lg_hex(K("r.DeleteObject"), DeleteObject(b));
    DeleteObject(hb);
    done(fin(d, 0));
}

static void m_text(void)
{
    static int dx[4] = { 9, 8, 7, 6 };
    RECT r;
    HDC d = beg("Text");
    HFONT f = mkfont("RTProp", 10, 400), f2 = mkfont("RTFix", 12, 700);
    SelectObject(d, f);
    lg_hex(K("r.TextOut"), TextOut(d, 2, 1, "AbCd09", 6));
    SetTextColor(d, RGB(255, 0, 0));
    SetBkColor(d, RGB(255, 255, 0));
    SetRect(&r, 2, 12, 60, 23);
    lg_hex(K("r.ExtTextOut"), ExtTextOut(d, 4, 12, ETO_OPAQUE | ETO_CLIPPED, &r, "Clip-Text", 9, NULL));
    SelectObject(d, f2);
    SetTextColor(d, RGB(0, 0, 0));
    SetBkMode(d, TRANSPARENT);
    ExtTextOut(d, 2, 24, 0, NULL, "AbCd", 4, dx);
    SetTextAlign(d, TA_RIGHT | TA_BOTTOM);
    TextOut(d, 94, 46, "xyz", 3);
    lg_hex(K("r.GetTextExtent"), GetTextExtent(d, "AbCd", 4));
    lg_hex(K("r.Escape"), Escape(d, MFCOMMENT, 5, "Notiz", NULL));
    SelectObject(d, GetStockObject(SYSTEM_FONT));
    DeleteObject(f);
    DeleteObject(f2);
    done(fin(d, 0));
}

static void m_clip(void)
{
    HDC d = beg("Clip");
    HRGN rg = CreateRectRgn(10, 10, 60, 40);
    lg_hex(K("r.IntersectClipRect"), IntersectClipRect(d, 4, 4, 90, 44));
    lg_hex(K("r.ExcludeClipRect"), ExcludeClipRect(d, 30, 0, 40, 48));
    SelectObject(d, GetStockObject(DKGRAY_BRUSH));
    PatBlt(d, 0, 0, W, H, PATCOPY);
    lg_hex(K("r.SelectClipRgn"), SelectClipRgn(d, rg));
    lg_hex(K("r.OffsetClipRgn"), OffsetClipRgn(d, 4, 2));
    PatBlt(d, 0, 0, W, H, DSTINVERT);
    DeleteObject(rg);
    done(fin(d, 0));
}

static void m_regionen(void)
{
    HDC d = beg("Regionen");
    HRGN rg = CreateRectRgn(4, 4, 40, 30), r2 = CreateRectRgn(50, 10, 90, 40), r3, r4;
    HBRUSH b = CreateSolidBrush(RGB(0, 0, 255));
    lg_hex(K("r.FillRgn"), FillRgn(d, rg, b));
    lg_hex(K("r.FrameRgn"), FrameRgn(d, r2, GetStockObject(BLACK_BRUSH), 2, 3));
    SelectObject(d, GetStockObject(LTGRAY_BRUSH));
    lg_hex(K("r.PaintRgn"), PaintRgn(d, r2));
    lg_hex(K("r.InvertRgn"), InvertRgn(d, rg));
    r3 = CreateRectRgn(4, 32, 20, 46);
    r4 = CreateRectRgn(10, 38, 40, 44);
    CombineRgn(r3, r3, r4, RGN_OR);
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    PaintRgn(d, r3);
    DeleteObject(r3);
    DeleteObject(r4);
    DeleteObject(rg);
    DeleteObject(r2);
    DeleteObject(b);
    done(fin(d, 0));
}

static void m_bitmap(void)
{
    static const WORD pat[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xFF, 0x00, 0xFF, 0x00 };
    HDC d = beg("Bitmap");
    HBITMAP b = CreateBitmap(8, 8, 1, 1, pat);
    HBRUSH pb = CreatePatternBrush(b);
    HDC s = CreateCompatibleDC(dm);
    HBITMAP o = SelectObject(s, b);
    SelectObject(d, pb);
    lg_hex(K("r.PatBlt"), PatBlt(d, 2, 2, 30, 20, PATCOPY));
    lg_hex(K("r.BitBlt"), BitBlt(d, 40, 2, 8, 8, s, 0, 0, SRCCOPY));
    lg_hex(K("r.StretchBlt"), StretchBlt(d, 52, 2, 32, 16, s, 0, 0, 8, 8, SRCCOPY));
    lg_hex(K("r.BitBlt.Muster"), BitBlt(d, 2, 30, 20, 10, NULL, 0, 0, PATINVERT));
    SelectObject(d, GetStockObject(WHITE_BRUSH));
    SelectObject(s, o);
    DeleteDC(s);
    DeleteObject(pb);
    DeleteObject(b);
    done(fin(d, 0));
}

static void m_palette(void)
{
    static struct { WORD v, n; PALETTEENTRY e[4]; } lp = { 0x300, 4,
        { { 0, 0, 0, 0 }, { 255, 0, 0, 0 }, { 0, 255, 0, 0 }, { 0, 0, 255, 0 } } };
    HDC d = beg("Palette");
    HPALETTE p = CreatePalette((LOGPALETTE FAR *)&lp);
    lg_hex(K("r.SelectPalette"), SelectPalette(d, p, FALSE));
    lg_hex(K("r.RealizePalette"), RealizePalette(d));
    SelectObject(d, GetStockObject(BLACK_BRUSH));
    Rectangle(d, 10, 10, 40, 40);
    SelectPalette(d, GetStockObject(DEFAULT_PALETTE), FALSE);
    DeleteObject(p);
    done(fin(d, 0));
}

static void m_skaliert(void)
{
    HDC d = beg("Skaliert");
    SelectObject(d, GetStockObject(BLACK_PEN));
    SelectObject(d, GetStockObject(LTGRAY_BRUSH));
    Rectangle(d, 0, 0, 50, 50);
    Ellipse(d, 50, 0, 100, 100);
    MoveTo(d, 0, 99);
    LineTo(d, 99, 50);
    done(fin(d, 1));
}

/* Datei-Metadatei: Kopf im Speicher und in der Datei */
static void file_hdr(LPCSTR n, LPCSTR fn)
{
    HFILE f = _lopen(fn, OF_READ);
    static WORD w[9];
    long sz;
    if (f == HFILE_ERROR) {
        lg_raw(K(n), "fehlt");
        return;
    }
    sz = _llseek(f, 0, 2);
    _llseek(f, 0, 0);
    _lread(f, (LPSTR)w, 18);
    _lclose(f);
    wsprintf(v, "%ld: %04X %04X %04X %04X %04X %04X %04X %04X %04X", sz,
             w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]);
    lg_raw(K(n), v);
}
static void mem_hdr(LPCSTR n, HMETAFILE h)
{
    HGLOBAL g = GetMetaFileBits(h);
    WORD FAR *w;
    if (!g || (w = (WORD FAR *)GlobalLock(g)) == 0) {
        lg_raw(K(n), "kein");
        return;
    }
    wsprintf(v, "%04X %04X %04X %04X %04X %04X %04X %04X %04X",
             w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]);
    lg_raw(K(n), v);
    GlobalUnlock(g);
    SetMetaFileBits(g);
}

static void m_datei(void)
{
    static char fn[160], fn2[160];
    HMETAFILE h, h2, h3;
    HDC d;
    grp = "Datei";
    lg_dir(fn, "MF\\T1.WMF");
    lg_dir(fn2, "MF\\T2.WMF");
    d = CreateMetaFile(fn);
    lg_yes(K("CreateMetaFile"), d != 0);
    if (!d)
        return;
    SelectObject(d, GetStockObject(GRAY_BRUSH));
    Rectangle(d, 10, 10, 80, 40);
    h = CloseMetaFile(d);
    lg_yes(K("CloseMetaFile"), h != 0);
    file_hdr("datei", fn);
    mem_hdr("speicher", h);
    h2 = CopyMetaFile(h, NULL);
    lg_yes(K("CopyMetaFile.mem"), h2 != 0);
    if (h2) {
        HGLOBAL g = GetMetaFileBits(h2);
        grp = "Datei.kopie";
        dump(g);
        grp = "Datei";
        h2 = SetMetaFileBits(g);
    }
    h3 = CopyMetaFile(h, fn2);
    lg_yes(K("CopyMetaFile.datei"), h3 != 0);
    file_hdr("datei2", fn2);
    if (h3)
        mem_hdr("kopie2", h3);
    lg_yes(K("DeleteMetaFile"), DeleteMetaFile(h));
    h = GetMetaFile(fn);
    lg_yes(K("GetMetaFile"), h != 0);
    if (h) {
        mem_hdr("geladen", h);
        PatBlt(dm, 0, 0, W, H, WHITENESS);
        lg_yes(K("play"), PlayMetaFile(dm, h));
        sfx = 'm';
        snap("Datei");
        DeleteMetaFile(h);
    }
    if (h2)
        DeleteMetaFile(h2);
    if (h3)
        DeleteMetaFile(h3);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char fon[160];
    HDC s;
    (void)hp; (void)cmd; (void)show;
    lg_open(hi, "R_MF");
    SetErrorMode(SEM_NOOPENFILEERRORBOX);
    lg_group("MF");
    lg_dir(fon, "R_TEST.FON");
    lg_num("AddFontResource", AddFontResource(fon));
    s = GetDC(0);
    bm = CreateBitmap(W, H, 1, 1, NULL);
    bf = CreateCompatibleBitmap(s, W, H);
    dm = CreateCompatibleDC(s);
    df = CreateCompatibleDC(s);
    ReleaseDC(0, s);
    om = SelectObject(dm, bm);
    of = SelectObject(df, bf);
    enp = MakeProcInstance((FARPROC)EnumProc, hi);
    m_zustand();
    m_linien();
    m_flaechen();
    m_text();
    m_clip();
    m_regionen();
    m_bitmap();
    m_palette();
    m_skaliert();
    m_datei();
    FreeProcInstance(enp);
    SelectObject(dm, om); SelectObject(df, of);
    DeleteDC(dm); DeleteDC(df);
    DeleteObject(bm); DeleteObject(bf);
    lg_group("MF");
    lg_yes("RemoveFontResource", RemoveFontResource(fon));
    lg_close();
    return 0;
}
