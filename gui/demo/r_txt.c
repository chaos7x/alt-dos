/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_TXT.EXE (docs/WIN16-TEST.md, Stufe 4):
 * Text und Schriften. Damit Windows 3.1 und AT-DOS dieselben Zeichen-
 * bilder haben, laedt der Test die eigene Rasterschrift R_TEST.FON
 * (tools/mkfon.py: RTProp 10/16 Punkte hoch, RTProp fett, RTFix 12)
 * per AddFontResource neben der EXE. Gemessen werden die Schriftwahl
 * (CreateFont -> GetTextMetrics/GetTextFace), EnumFonts, Breiten und
 * Ausmasse (GetCharWidth, GetTextExtent, Zeichenabstand, Blocksatz,
 * Tabulatoren, DrawText DT_CALCRECT) und Bilder wie in R_GDI (CRC +
 * TXT\nnnm.BMP / nnnf.BMP): TextOut mit Ausrichtung, Hintergrund,
 * ExtTextOut mit Rechteck und Abstaenden, kuenstlich fett/kursiv/
 * unterstrichen, vergroesserte Rasterschrift, DrawText, TabbedTextOut.
 * Ideen nach Wines gdi32/user32-Tests (LGPL), Code eigen.
 */
#include "w16log.h"

#define W 96
#define H 48

static HDC dm, df;
static HBITMAP bm, bf, om, of;
static char sfx;
static int ncase;
static char k[64], v[160];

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

#define NOBJ 32
static HGDIOBJ obj[NOBJ];
static int nobj;
static HGDIOBJ O(HGDIOBJ h)
{
    if (nobj < NOBJ)
        obj[nobj++] = h;
    return h;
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
    wsprintf(v, "TXT\\%03d%c.BMP", ncase, sfx);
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

/* Schrift anlegen (Hoehe wie CreateFont: >0 Zelle, <0 Zeichen) */
static HFONT mkfont(LPCSTR face, int h, int wt, int it, int ul, int so)
{
    return CreateFont(h, 0, 0, 0, wt, (BYTE)it, (BYTE)ul, (BYTE)so, ANSI_CHARSET,
                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                      DEFAULT_PITCH | FF_DONTCARE, face);
}
static HFONT F(HDC d, LPCSTR face, int h, int wt, int it, int ul, int so)
{
    HFONT f = (HFONT)O(mkfont(face, h, wt, it, ul, so));
    SelectObject(d, f);
    return f;
}
#define P10(d) F(d, "RTProp", 10, 400, 0, 0, 0)
#define P16(d) F(d, "RTProp", 16, 400, 0, 0, 0)
#define FIX(d) F(d, "RTFix", 12, 400, 0, 0, 0)

static void dot(HDC d, int x, int y) { SetPixel(d, x, y, RGB(0, 0, 0)); }

/* ---- Bilder ---------------------------------------------------------- */
static void c_basis(HDC d)
{
    P10(d);
    TextOut(d, 2, 1, "AbCd09xy", 8);
    P16(d);
    TextOut(d, 2, 12, "AbCd09", 6);
    FIX(d);
    TextOut(d, 2, 30, "AbCd09xy", 8);
}

static void c_hinter(HDC d)
{
    PatBlt(d, 0, 0, W / 2, H, BLACKNESS);
    P10(d);
    SetBkMode(d, TRANSPARENT);
    TextOut(d, 2, 2, "AbCd0123", 8);
    SetTextColor(d, RGB(255, 255, 255));
    TextOut(d, 2, 14, "AbCd0123", 8);
    SetBkMode(d, OPAQUE);
    SetBkColor(d, RGB(0, 0, 0));
    TextOut(d, 40, 26, "AbCd0123", 8);
    SetTextColor(d, RGB(0, 0, 0));
    SetBkColor(d, RGB(255, 255, 255));
    TextOut(d, 40, 37, "AbCd0123", 8);
}

static void c_farbe(HDC d)
{
    P10(d);
    SetTextColor(d, RGB(255, 0, 0));
    SetBkColor(d, RGB(255, 255, 0));
    TextOut(d, 2, 2, "AbCd0123", 8);
    SetTextColor(d, RGB(0, 0, 255));
    SetBkColor(d, RGB(128, 128, 128));
    TextOut(d, 2, 14, "AbCd0123", 8);
    SetTextColor(d, RGB(192, 192, 192));
    SetBkColor(d, RGB(0, 128, 0));
    TextOut(d, 2, 26, "AbCd0123", 8);
    SetTextColor(d, RGB(255, 255, 255));
    SetBkColor(d, RGB(0, 0, 128));
    TextOut(d, 2, 37, "AbCd0123", 8);
}

static void c_align(HDC d)
{
    P10(d);
    SetTextAlign(d, TA_CENTER | TA_TOP);
    TextOut(d, 48, 1, "AbCd", 4);
    dot(d, 48, 0);
    SetTextAlign(d, TA_RIGHT | TA_TOP);
    TextOut(d, 94, 12, "AbCd", 4);
    SetTextAlign(d, TA_LEFT | TA_BOTTOM);
    TextOut(d, 2, 34, "AbCd", 4);
    dot(d, 1, 34);
    SetTextAlign(d, TA_LEFT | TA_BASELINE);
    TextOut(d, 40, 34, "AbCd", 4);
    dot(d, 39, 34);
    SetTextAlign(d, TA_RIGHT | TA_BASELINE);
    TextOut(d, 94, 46, "AbCd", 4);
    dot(d, 95, 46);
}

static void c_cp(HDC d)
{
    P10(d);
    SetTextAlign(d, TA_UPDATECP);
    MoveTo(d, 2, 2);
    TextOut(d, 50, 30, "Ab", 2);
    TextOut(d, 50, 30, "Cd", 2);
    SetTextAlign(d, TA_UPDATECP | TA_RIGHT);
    MoveTo(d, 90, 20);
    TextOut(d, 0, 0, "Ab", 2);
    TextOut(d, 0, 0, "Cd", 2);
}

static void c_extclip(HDC d)
{
    RECT r;
    P16(d);
    SetRect(&r, 4, 3, 30, 12);
    ExtTextOut(d, 2, 1, ETO_CLIPPED, &r, "AbCdEf", 6, NULL);
    SetBkColor(d, RGB(0, 0, 0));
    SetTextColor(d, RGB(255, 255, 255));
    SetRect(&r, 40, 2, 92, 22);
    ExtTextOut(d, 44, 4, ETO_OPAQUE, &r, "AbCd", 4, NULL);
    SetRect(&r, 4, 26, 40, 46);
    ExtTextOut(d, 10, 22, ETO_OPAQUE | ETO_CLIPPED, &r, "AbCdEf", 6, NULL);
    SetRect(&r, 50, 30, 52, 32);
    ExtTextOut(d, 50, 28, ETO_OPAQUE, &r, "AbCd", 4, NULL);
}

/* Beschnitt bis an den Rand von 16 Bit: mit verschobenem Ursprung darf
   nichts ueberlaufen (StarOffice 4.0 schreibt so seine Knopftexte) */
static void c_extweit(HDC d)
{
    RECT r;
    P10(d);
    SetViewportOrg(d, 10, 8);
    SetRect(&r, 0, 0, 32765, 32765);
    ExtTextOut(d, 0, 0, ETO_CLIPPED, &r, "AbCdEf", 6, NULL);
    SetRect(&r, 4, 12, 32765, 32765);
    DrawText(d, "AbCd", 4, &r, DT_SINGLELINE);
}

static void c_extdx(HDC d)
{
    static int dx[6] = { 3, 8, 0, 12, 5, 6 };
    static int dy[4] = { 10, 10, 10, 10 };
    P10(d);
    ExtTextOut(d, 2, 2, 0, NULL, "AbCdEf", 6, dx);
    FIX(d);
    ExtTextOut(d, 2, 16, 0, NULL, "AbCd", 4, dy);
    SetTextAlign(d, TA_RIGHT);
    ExtTextOut(d, 94, 32, 0, NULL, "AbCdEf", 6, dx);
}

static void c_extra(HDC d)
{
    P10(d);
    SetTextCharacterExtra(d, 2);
    TextOut(d, 2, 2, "AbCd09", 6);
    SetTextCharacterExtra(d, -1);
    TextOut(d, 50, 2, "AbCd09", 6);
    SetTextCharacterExtra(d, 0);
    SetTextJustification(d, 11, 2);
    TextOut(d, 2, 16, "Ab Cd 09", 8);
    SetTextJustification(d, 0, 0);
    SetTextJustification(d, 5, 3);
    TextOut(d, 2, 30, "A b C", 5);
    TextOut(d, 50, 30, "A b C", 5);
}

static void c_synth(HDC d)
{
    F(d, "RTProp", 10, 400, 1, 0, 0);
    TextOut(d, 2, 1, "AbCd09", 6);
    F(d, "RTProp", 10, 400, 0, 1, 0);
    TextOut(d, 50, 1, "AbCd09", 6);
    F(d, "RTProp", 10, 400, 0, 0, 1);
    TextOut(d, 2, 13, "AbCd09", 6);
    F(d, "RTFix", 12, 700, 0, 0, 0);
    TextOut(d, 50, 13, "AbCd", 4);
    F(d, "RTFix", 12, 700, 1, 1, 1);
    TextOut(d, 2, 28, "AbCd", 4);
    F(d, "RTProp", 10, 700, 0, 0, 0);
    TextOut(d, 50, 28, "AbCd09", 6);
}

static void c_gross(HDC d)
{
    F(d, "RTProp", 20, 400, 0, 0, 0);
    TextOut(d, 2, 1, "AbCd", 4);
    F(d, "RTFix", 24, 400, 0, 0, 0);
    TextOut(d, 2, 22, "AbC", 3);
    F(d, "RTProp", 32, 400, 0, 0, 0);
    TextOut(d, 50, 2, "Ab", 2);
}

static void c_steuer(HDC d)
{
    P10(d);
    TextOut(d, 2, 2, "A\x01\x09\x0A\x0D\x1F" "B", 7);
    TextOut(d, 2, 16, "\xA0\xE4\xFC\xFF", 4);
    TextOut(d, -3, 30, "AbCdEf", 6);
    TextOut(d, 80, 40, "AbCdEf", 6);
}

static void c_clip(HDC d)
{
    HRGN r = (HRGN)O(CreateRectRgn(10, 6, 60, 30));
    SelectClipRgn(d, r);
    P16(d);
    TextOut(d, 2, 2, "AbCdEfGh", 8);
    SetBkMode(d, TRANSPARENT);
    FIX(d);
    TextOut(d, 30, 22, "AbCdEf", 6);
}

static void c_draw(HDC d)
{
    RECT r;
    P10(d);
    SetRect(&r, 0, 0, 48, 16);
    FrameRect(d, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    DrawText(d, "AbC", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetRect(&r, 48, 0, 96, 16);
    DrawText(d, "AbC", -1, &r, DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);
    SetRect(&r, 0, 16, 40, 48);
    DrawText(d, "Ab Cd Ef Gh Ij", -1, &r, DT_WORDBREAK | DT_CENTER);
    SetRect(&r, 40, 16, 96, 30);
    DrawText(d, "&Ab&&C&d", -1, &r, DT_LEFT);
    SetRect(&r, 40, 30, 96, 48);
    DrawText(d, "&Ab\tC&d", -1, &r, DT_NOPREFIX | DT_EXPANDTABS);
}

/* Umbruch und Zentrieren ueber mehrere Zeilen */
static void c_umbruch(HDC d)
{
    RECT r;
    P10(d);
    SetRect(&r, 0, 0, 40, 24);
    DrawText(d, "Ab Cd Ef Gh Ij", -1, &r, DT_WORDBREAK | DT_RIGHT);
    SetRect(&r, 48, 0, 96, 12);
    DrawText(d, "Ab Cd", -1, &r, DT_WORDBREAK | DT_CENTER);
    SetRect(&r, 48, 12, 96, 24);
    DrawText(d, "AbC", -1, &r, DT_CENTER);
    SetRect(&r, 0, 24, 48, 48);
    DrawText(d, "AbCdEfGhIj Kl", -1, &r, DT_WORDBREAK | DT_CENTER);
    SetRect(&r, 48, 24, 96, 48);
    DrawText(d, "Ab  Cd Ef Gh", -1, &r, DT_WORDBREAK | DT_CENTER);
}

static void c_tabs(HDC d)
{
    static int t2[2] = { 30, 60 };
    static int t1[1] = { 12 };
    P10(d);
    TabbedTextOut(d, 2, 2, "A\tBc\tD\tE", 8, 0, NULL, 0);
    TabbedTextOut(d, 2, 14, "A\tBc\tD\tE", 8, 2, t2, 0);
    TabbedTextOut(d, 2, 26, "A\tBc\tD\tE", 8, 1, t1, 10);
    SetBkMode(d, TRANSPARENT);
    TabbedTextOut(d, 2, 37, "AbCdEfGh\tI", 10, 1, t1, 0);
}

/* ---- Werte ----------------------------------------------------------- */
static const struct {
    const char *face;
    int h, wt, it, ul, so;
} fl[] = {
    { "RTProp", 10, 400 }, { "RTProp", -8, 400 }, { "RTProp", 16, 400 },
    { "RTProp", -13, 400 }, { "RTProp", 12, 400 }, { "RTProp", 14, 400 },
    { "RTProp", 9, 400 }, { "RTProp", 20, 400 }, { "RTProp", 32, 400 },
    { "RTProp", -20, 400 }, { "RTProp", 0, 400 }, { "RTProp", 10, 700 },
    { "RTProp", 16, 700 }, { "RTProp", 10, 400, 1 }, { "RTProp", 10, 400, 0, 1 },
    { "RTProp", 10, 400, 0, 0, 1 }, { "RTProp", 10, 900 }, { "RTProp", 10, 100 },
    { "RTFix", 12, 400 }, { "RTFix", 24, 400 }, { "RTFix", 36, 400 },
    { "RTFix", 12, 700 }, { "RTFix", 12, 400, 1 }, { "RTFix", 6, 400 },
    { "rtfix", 12, 400 },
    /* Vergroessern: groesster Faktor, Hoehe 0, Grenzen */
    { "RTProp", 25, 400 }, { "RTProp", 29, 400 }, { "RTProp", 30, 400 },
    { "RTProp", 40, 400 }, { "RTProp", 64, 400 }, { "RTProp", 100, 400 },
    { "RTProp", 160, 400 }, { "RTProp", -1, 400 }, { "RTFix", 0, 400 },
    { "RTFix", 48, 400 }, { "RTFix", 84, 400 }, { "RTFix", 100, 400 },
    /* kuenstlich fett: Schwelle */
    { "RTProp", 10, 500 }, { "RTProp", 10, 550 }, { "RTProp", 10, 600 },
    { "RTProp", 10, 650 }, { "RTProp", 10, 800 }, { "RTProp", 16, 500 },
    { "RTProp", 16, 550 }, { "RTProp", 16, 600 }, { "RTProp", 16, 900 },
    { "RTProp", 10, 700, 1 }, { "RTProp", 20, 700, 1 },
};

static void metrics(HDC d)
{
    unsigned i;
    TEXTMETRIC tm;
    static char face[40];
    lg_group("TXT.Metrik");
    for (i = 0; i < sizeof(fl) / sizeof(fl[0]); i++) {
        HFONT f = mkfont(fl[i].face, fl[i].h, fl[i].wt, fl[i].it, fl[i].ul, fl[i].so);
        HFONT o = SelectObject(d, f);
        DWORD e;
        fill(&tm, 0, sizeof(tm));
        GetTextMetrics(d, &tm);
        face[0] = 0;
        GetTextFace(d, sizeof(face), face);
        wsprintf(k, "%s.%d.%d.%d%d%d", (LPCSTR)fl[i].face, fl[i].h, fl[i].wt,
                 fl[i].it, fl[i].ul, fl[i].so);
        wsprintf(v, "%s h%d a%d d%d il%d el%d av%d mx%d w%d i%d u%d s%d",
                 (LPSTR)face, tm.tmHeight, tm.tmAscent, tm.tmDescent,
                 tm.tmInternalLeading, tm.tmExternalLeading, tm.tmAveCharWidth,
                 tm.tmMaxCharWidth, tm.tmWeight, tm.tmItalic, tm.tmUnderlined,
                 tm.tmStruckOut);
        lg_raw(k, v);
        e = GetTextExtent(d, "AbCd 09", 7);
        wsprintf(v, "fc%d lc%d dc%d bc%d pf%02X cs%d ov%d asp%d/%d ext%d/%d",
                 tm.tmFirstChar, tm.tmLastChar, tm.tmDefaultChar, tm.tmBreakChar,
                 tm.tmPitchAndFamily, tm.tmCharSet, tm.tmOverhang,
                 tm.tmDigitizedAspectX, tm.tmDigitizedAspectY, LOWORD(e), HIWORD(e));
        wsprintf(k + lstrlen(k), "+");
        lg_raw(k, v);
        SelectObject(d, o);
        DeleteObject(f);
    }
}

/* Bestandsschriften (WordPerfect 6.0 schreibt Leisten in ANSI_VAR_FONT) */
static void bestand(HDC d)
{
    static const char *nm[7] = { "OEM_FIXED", "ANSI_FIXED", "ANSI_VAR", "SYSTEM",
                                 "DEVICE_DEFAULT", "", "SYSTEM_FIXED" };
    int i;
    LOGFONT lf;
    TEXTMETRIC tm;
    static char face[40];
    lg_group("TXT.Bestand");
    for (i = 0; i < 7; i++) {
        HFONT f, o;
        DWORD e;
        if (i == 5)
            continue;
        f = GetStockObject(OEM_FIXED_FONT + i);
        fill(&lf, 0, sizeof(lf));
        wsprintf(k, "%s.LOGFONT", (LPCSTR)nm[i]);
        wsprintf(v, "n%d", GetObject(f, sizeof(lf), &lf));
        wsprintf(v + lstrlen(v), " h%d", lf.lfHeight);
        wsprintf(v + lstrlen(v), " w%d wt%d cs%d p%02X %s", lf.lfWidth, lf.lfWeight,
                 lf.lfCharSet, lf.lfPitchAndFamily, (LPSTR)lf.lfFaceName);
        lg_raw(k, v);
        o = SelectObject(d, f);
        GetTextMetrics(d, &tm);
        face[0] = 0;
        GetTextFace(d, sizeof(face), face);
        e = GetTextExtent(d, "AbCd 09", 7);
        wsprintf(k, "%s.Masse", (LPCSTR)nm[i]);
        wsprintf(v, "%s h%d a%d il%d av%d mx%d w%d cs%d pf%02X ext%d/%d", (LPSTR)face,
                 tm.tmHeight, tm.tmAscent, tm.tmInternalLeading, tm.tmAveCharWidth,
                 tm.tmMaxCharWidth, tm.tmWeight, tm.tmCharSet, tm.tmPitchAndFamily,
                 LOWORD(e), HIWORD(e));
        lg_raw(k, v);
        SelectObject(d, o);
    }
}

/* TrueType: Hoehen je Groesse. Windows nimmt sie aus der Tabelle VDMX der
   Schrift, gerundete Masse liegen oft um einen Punkt daneben - Graph 5
   waehlt danach die Teilung der Achse. Je Zeile zehn Groessen, je Groesse
   Hoehe/Aufstrich/innerer Durchschuss (em = Hoehe - Durchschuss),
   dazu mittlere Breite/aeusserer Durchschuss.
   tools/mkfonts.py --hoehen liest die Sollwerte fuer die eigenen Schriften */
static void tthoehen(HDC d)
{
    static LPCSTR fc[3] = { "Arial", "Times New Roman", "Courier New" };
    static LPCSTR nm[3] = { "Arial", "Times", "CourierNew" };   /* ohne Leerzeichen */
    static LPCSTR vz[3] = { "em", "zelle", "breite" };
    int f, s, z, i, h;
    TEXTMETRIC tm;
    lg_group("TXT.TrueType");
    for (f = 0; f < 3; f++)
        for (s = 0; s < 4; s++)
            for (z = 0; z < 3; z++)
                for (h = z == 1 ? 13 : z ? 10 : 8; h < (z ? 68 : 128); h += 10) {
                    v[0] = 0;
                    for (i = h; i < h + 10; i++) {
                        HFONT n = mkfont(fc[f], z == 1 ? i : -i, s & 1 ? 700 : 400, s >> 1, 0, 0);
                        HFONT o = SelectObject(d, n);
                        GetTextMetrics(d, &tm);
                        if (z == 2)
                            wsprintf(v + lstrlen(v), " %d/%d", tm.tmAveCharWidth,
                                     tm.tmExternalLeading);
                        else
                            wsprintf(v + lstrlen(v), " %d/%d/%d", tm.tmHeight,
                                     tm.tmAscent, tm.tmInternalLeading);
                        SelectObject(d, o);
                        DeleteObject(n);
                    }
                    wsprintf(k, "%s.%s%s.%s.%d", nm[f], (LPCSTR)(s & 1 ? "fett" : "normal"),
                             (LPCSTR)(s & 2 ? "kursiv" : ""), vz[z], h);
                    lg_raw(k, v);
                }
}

/* Rasterschriften von Windows: bei uns zeichnet eine TrueType-Schrift, die
   Masse muessen trotzdem stimmen (Dialogeinheiten). Je Groesse Hoehe/
   Aufstrich/innerer Durchschuss/mittlere/groesste Breite */
static void rasmasse(HDC d)
{
    static LPCSTR fc[4] = { "MS Sans Serif", "MS Serif", "Courier", "Helv" };
    static LPCSTR nm[4] = { "MSSans", "MSSerif", "Courier", "Helv" };
    int f, b, z, i, h;
    TEXTMETRIC tm;
    lg_group("TXT.Raster");
    for (f = 0; f < 4; f++)
        for (b = 0; b < 2; b++)
            for (z = 0; z < 2; z++)
                for (h = 10; h < 30; h += 5) {
                    v[0] = 0;
                    for (i = h; i < h + 5; i++) {
                        HFONT n = mkfont(fc[f], z ? i : -i, b ? 700 : 400, 0, 0, 0);
                        HFONT o = SelectObject(d, n);
                        GetTextMetrics(d, &tm);
                        wsprintf(v + lstrlen(v), " %d/%d/%d/%d/%d", tm.tmHeight, tm.tmAscent,
                                 tm.tmInternalLeading, tm.tmAveCharWidth, tm.tmMaxCharWidth);
                        SelectObject(d, o);
                        DeleteObject(n);
                    }
                    wsprintf(k, "%s.%d.%s.%d", nm[f], b ? 700 : 400,
                             (LPCSTR)(z ? "zelle" : "em"), h);
                    lg_raw(k, v);
                }
}

static void widths(HDC d, LPCSTR face, int h, int wt)
{
    static int w[224];
    static BYTE b[60];
    int i, j;
    HFONT f = mkfont(face, h, wt, 0, 0, 0), o = SelectObject(d, f);
    fill(w, 0xFF, sizeof(w));
    wsprintf(k, "%s.%d.%d.r", face, h, wt);
    lg_num(k, GetCharWidth(d, 32, 255, w));
    for (i = 0; i < 224; i += 56) {
        for (j = 0; j < 56; j++)
            b[j] = (BYTE)w[i + j];
        wsprintf(k, "%s.%d.%d.%d", face, h, wt, 32 + i);
        lg_bytes(k, b, 56);
    }
    wsprintf(k, "%s.%d.%d.0-31", face, h, wt);
    fill(w, 0xFF, sizeof(w));
    lg_num(k, GetCharWidth(d, 0, 31, w) ? w[0] * 100 + w[31] : -1);
    SelectObject(d, o);
    DeleteObject(f);
}

static void ext(LPCSTR n, DWORD e)
{
    wsprintf(v, "%d/%d", LOWORD(e), HIWORD(e));
    lg_raw(n, v);
}

/* Leere Zeichenkette: Breite und ob die Hoehe die Schrifthoehe ist
   (H), sonst 0 oder x - schriftunabhaengig fuer TrueType/System */
static void ext_leer(HDC d, LPCSTR n, HFONT f)
{
    TEXTMETRIC tm;
    HFONT o = SelectObject(d, f);
    DWORD e;
    GetTextMetrics(d, &tm);
    e = GetTextExtent(d, "", 0);
    wsprintf(v, "%d/%s", LOWORD(e), (LPSTR)(HIWORD(e) == (WORD)tm.tmHeight ? "H"
             : HIWORD(e) ? "x" : "0"));
    lg_raw(n, v);
    SelectObject(d, o);
}

static void extents(HDC d)
{
    static int t2[2] = { 30, 60 };
    static int t1[1] = { 12 };
    HFONT f = mkfont("RTProp", 10, 400, 0, 0, 0), o = SelectObject(d, f);
    RECT r;
    POINT p;
    int n;
    lg_group("TXT.Ausmass");
    ext("leer", GetTextExtent(d, "", 0));
    {
        HFONT a = CreateFont(-16, 0, 0, 0, 400, 0, 0, 0, ANSI_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, "Arial");
        ext_leer(d, "leer.tt", a);
        DeleteObject(a);
        ext_leer(d, "leer.sys", GetStockObject(SYSTEM_FONT));
        ext_leer(d, "leer.ansivar", GetStockObject(ANSI_VAR_FONT));
    }
    ext("A", GetTextExtent(d, "A", 1));
    ext("AB", GetTextExtent(d, "AB", 2));
    ext("A B", GetTextExtent(d, "A B", 3));
    ext("steuer", GetTextExtent(d, "\x01\x09\x7F", 3));
    SetTextCharacterExtra(d, 2);
    lg_num("extra.get", GetTextCharacterExtra(d));
    ext("extra.ABC", GetTextExtent(d, "ABC", 3));
    SetTextCharacterExtra(d, -1);
    ext("extra-1.ABC", GetTextExtent(d, "ABC", 3));
    SetTextCharacterExtra(d, 0);
    SetTextJustification(d, 10, 2);
    ext("just.A B C", GetTextExtent(d, "A B C", 5));
    ext("just.zweimal", GetTextExtent(d, "A B C", 5));
    SetTextJustification(d, 7, 3);
    ext("just.7/3", GetTextExtent(d, "A B C D", 7));
    SetTextJustification(d, 0, 0);
    ext("just.aus", GetTextExtent(d, "A B C", 5));
    ext("tab.null", GetTabbedTextExtent(d, "A\tBc\tD", 6, 0, NULL));
    ext("tab.2", GetTabbedTextExtent(d, "A\tBc\tD\tE", 8, 2, t2));
    ext("tab.1", GetTabbedTextExtent(d, "A\tBc\tD\tE", 8, 1, t1));
    ext("tab.ende", GetTabbedTextExtent(d, "A\t", 2, 1, t1));
    SetTextAlign(d, TA_UPDATECP);
    MoveTo(d, 5, 7);
    TextOut(d, 0, 0, "AbCd", 4);
    GetCurrentPositionEx(d, &p);
    wsprintf(v, "%d,%d", p.x, p.y);
    lg_raw("cp.nach", v);
    SetTextAlign(d, TA_UPDATECP | TA_RIGHT);
    TextOut(d, 0, 0, "Ab", 2);
    GetCurrentPositionEx(d, &p);
    wsprintf(v, "%d,%d", p.x, p.y);
    lg_raw("cp.rechts", v);
    lg_hex("align", GetTextAlign(d));
    SetTextAlign(d, TA_LEFT);
    p.x = (int)TabbedTextOut(d, 0, 60, "A\tB", 3, 1, t1, 0);
    lg_hex("tto.ret", TabbedTextOut(d, 0, 60, "A\tB", 3, 1, t1, 0));
    SetRect(&r, 0, 0, 40, 0);
    n = DrawText(d, "Ab Cd Ef Gh Ij", -1, &r, DT_CALCRECT | DT_WORDBREAK);
    lg_num("calc.wb", n);
    lg_rect("calc.wb.r", &r);
    SetRect(&r, 5, 5, 6, 6);
    n = DrawText(d, "Ab Cd", -1, &r, DT_CALCRECT | DT_SINGLELINE);
    lg_num("calc.sl", n);
    lg_rect("calc.sl.r", &r);
    SetRect(&r, 0, 0, 100, 0);
    n = DrawText(d, "A\r\nBc\nD", -1, &r, DT_CALCRECT);
    lg_num("calc.zeilen", n);
    lg_rect("calc.zeilen.r", &r);
    SetRect(&r, 0, 0, 100, 0);
    n = DrawText(d, "A\tB&c", -1, &r, DT_CALCRECT | DT_EXPANDTABS);
    lg_num("calc.tab", n);
    lg_rect("calc.tab.r", &r);
    SetRect(&r, 0, 0, 100, 0);
    n = DrawText(d, "A\tB&c", -1, &r, DT_CALCRECT | DT_EXPANDTABS | DT_NOPREFIX);
    lg_rect("calc.np.r", &r);
    SetRect(&r, 0, 0, 100, 0);
    n = DrawText(d, "Ab", -1, &r, DT_CALCRECT | DT_EXTERNALLEADING);
    lg_num("calc.el", n);
    {   /* Umbruch: '&' vor einem Buchstaben zaehlt nicht zur Breite
           (Delphi 1.0, Beispiel DDECLI: "&DDE Data:") */
        static const LPCSTR z[] = { "&Ab Cd", "Ab &Cd", "A&&b Cd", "Ab Cd&", "Ab Cd &Ef" };
        static char k[24];
        int i, j, vor;
        for (i = 0; i < 5; i++)
            for (j = 0; j < 2; j++) {
                int b;
                lstrcpy(v, "");
                vor = -1;
                for (b = 19; b < 90; b++) {     /* Breiten, an denen sich */
                    SetRect(&r, 0, 0, b, 0);    /* der Umbruch aendert    */
                    n = DrawText(d, z[i], -1, &r, DT_CALCRECT | DT_WORDBREAK |
                                 (j ? DT_NOPREFIX : 0));
                    if (n * 100 + r.right != vor)
                        wsprintf(v + lstrlen(v), " %d:%d/%d", b, n, r.right);
                    vor = n * 100 + r.right;
                }
                wsprintf(k, "calc.und%d.%d", i, j);
                lg_raw(k, v + 1);
            }
    }
    SelectObject(d, o);
    DeleteObject(f);
    /* Abbildungsmodus: Ausmass in logischen Einheiten */
    SaveDC(d);
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 2, 3);
    SetViewportExt(d, 1, 1);
    f = mkfont("RTProp", 30, 400, 0, 0, 0);
    o = SelectObject(d, f);
    ext("aniso.AbCd", GetTextExtent(d, "AbCd", 4));
    {
        TEXTMETRIC tm;
        GetTextMetrics(d, &tm);
        wsprintf(v, "h%d av%d", tm.tmHeight, tm.tmAveCharWidth);
        lg_raw("aniso.tm", v);
    }
    SelectObject(d, o);
    DeleteObject(f);
    RestoreDC(d, -1);
}

/* Zeichenabstand, Blocksatz, Tabulatoren mit anderen Schriften */
static void extents2(HDC d)
{
    static const int ex[] = { -3, -2, -1, 1, 3 };
    static const char *const st[] = { "A", "ABC", "AB CD" };
    unsigned i, j;
    RECT r;
    HFONT f = mkfont("RTProp", 10, 400, 0, 0, 0), o = SelectObject(d, f);
    lg_group("TXT.Ausmass2");
    for (i = 0; i < sizeof(ex) / sizeof(ex[0]); i++)
        for (j = 0; j < 3; j++) {
            SetTextCharacterExtra(d, ex[i]);
            wsprintf(k, "extra%d.%d", ex[i], j);
            ext(k, GetTextExtent(d, st[j], lstrlen(st[j])));
        }
    SetTextCharacterExtra(d, 0);
    SetTextJustification(d, 9, 2);
    ext("just.ohne", GetTextExtent(d, "ABC", 3));
    ext("just.eins", GetTextExtent(d, "A BC", 4));
    SetTextJustification(d, 9, 2);
    ext("just.drei", GetTextExtent(d, "A B C D", 7));
    SetTextJustification(d, -4, 2);
    ext("just.neg", GetTextExtent(d, "A B C", 5));
    SetTextJustification(d, 0, 0);
    SelectObject(d, o);
    DeleteObject(f);
    for (i = 0; i < 3; i++) {
        static const char *const fn[3] = { "RTProp", "RTProp", "RTFix" };
        static const int fh[3] = { 16, 20, 12 };
        f = mkfont(fn[i], fh[i], 400, 0, 0, 0);
        o = SelectObject(d, f);
        wsprintf(k, "tab.null.%s%d", (LPCSTR)fn[i], fh[i]);
        ext(k, GetTabbedTextExtent(d, "A\tB\tC", 5, 0, NULL));
        SetRect(&r, 0, 0, 100, 0);
        DrawText(d, "A\tB", -1, &r, DT_CALCRECT | DT_EXPANDTABS);
        wsprintf(k, "dt.tab.%s%d", (LPCSTR)fn[i], fh[i]);
        lg_rect(k, &r);
        SetRect(&r, 0, 0, 100, 0);
        DrawText(d, "A\tB", -1, &r, DT_CALCRECT | DT_EXPANDTABS | DT_TABSTOP | 0x0300);
        wsprintf(k, "dt.tab3.%s%d", (LPCSTR)fn[i], fh[i]);
        lg_rect(k, &r);
        wsprintf(k, "ext.%s%d", (LPCSTR)fn[i], fh[i]);
        ext(k, GetTextExtent(d, "\x01\x7F" "Ab", 4));
        SelectObject(d, o);
        DeleteObject(f);
    }
}

static int nenum;
int CALLBACK __export EnumProc(const LOGFONT FAR *lf, const TEXTMETRIC FAR *tm, int t, LPARAM l)
{
    (void)l;
    nenum++;
    wsprintf(k, "%s.%d", (LPCSTR)lf->lfFaceName, nenum);
    wsprintf(v, "lf%d/%d/%d tm%d/%d/%d typ%d pf%02X", lf->lfHeight, lf->lfWidth, lf->lfWeight,
             tm->tmHeight, tm->tmAveCharWidth, tm->tmWeight, t, lf->lfPitchAndFamily);
    lg_raw(k, v);
    return nenum < 20;
}

static void enums(HDC d, HINSTANCE hi)
{
    FARPROC p = MakeProcInstance((FARPROC)EnumProc, hi);
    lg_group("TXT.Enum");
    nenum = 0;
    lg_num("RTProp", EnumFonts(d, "RTProp", (FONTENUMPROC)p, 0));
    nenum = 0;
    lg_num("RTFix", EnumFonts(d, "RTFix", (FONTENUMPROC)p, 0));
    nenum = 0;
    lg_num("fehlt", EnumFonts(d, "RTGibtsNicht", (FONTENUMPROC)p, 0));
    FreeProcInstance(p);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char fon[160];
    HDC s;
    (void)hp; (void)cmd; (void)show;
    lg_open(hi, "R_TXT");
    lg_group("TXT");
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
    bestand(dm);
    metrics(dm);
    widths(dm, "RTProp", 10, 400);
    widths(dm, "RTProp", 20, 400);
    widths(dm, "RTProp", 10, 700);
    widths(dm, "RTFix", 12, 700);
    widths(dm, "RTProp", 10, 900);
    widths(dm, "RTProp", 16, 700);
    widths(dm, "RTFix", 24, 400);
    extents2(dm);
    extents(dm);
    enums(dm, hi);
    tthoehen(dm);
    rasmasse(dm);
    lg_group("TXT.Bild");
    run("Basis", c_basis);
    run("Hintergrund", c_hinter);
    run("Farbe", c_farbe);
    run("Ausrichtung", c_align);
    run("UPDATECP", c_cp);
    run("ExtTextOut.Rechteck", c_extclip);
    run("ExtTextOut.Dx", c_extdx);
    run("Abstand.Blocksatz", c_extra);
    run("Kuenstlich", c_synth);
    run("Vergroessert", c_gross);
    run("Steuerzeichen", c_steuer);
    run("Clip", c_clip);
    run("DrawText", c_draw);
    run("TabbedTextOut", c_tabs);
    run("DrawText.Umbruch", c_umbruch);
    run("ExtTextOut.Weit", c_extweit);
    SelectObject(dm, om); SelectObject(df, of);
    DeleteDC(dm); DeleteDC(df);
    DeleteObject(bm); DeleteObject(bf);
    lg_group("TXT");
    lg_yes("RemoveFontResource", RemoveFontResource(fon));
    lg_close();
    return 0;
}
