/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - GDI32: Funktionen mit Strukturen, Feldern und Bildbits
 * (der Rest in gui/w32sig.h). Bits bleiben, wo sie sind: die Win16-Funktion
 * bekommt eine Kopie (w32_far).
 */
#include "w32.h"

short API GetObject(HGDIOBJ o, short n, void FAR *buf);
HFONT API CreateFontIndirect(void FAR *lf);
HBRUSH API CreateBrushIndirect(void FAR *lp);
HBRUSH API CreateHatchBrush(short st, DWORD color);
HPEN  API CreatePenIndirect(void FAR *lp);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
DWORD API GetBitmapBits(HBITMAP o, DWORD n, void FAR *bits);
DWORD API SetBitmapBits(HBITMAP o, DWORD n, const void FAR *bits);
short API SetDIBits(HDC hd, HBITMAP b, WORD start, WORD n, const void FAR *bits,
                    const void FAR *bi, WORD use);
short API GetDIBits(HDC hd, HBITMAP hb, WORD start, WORD n, void FAR *bits, void FAR *bi, WORD use);
HBITMAP API CreateDIBitmap(HDC dc, const BYTE FAR *bih, DWORD init, const BYTE FAR *bits,
                           const BYTE FAR *bi, WORD use);
short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys, short ws,
                        short hs, const void FAR *bits, const void FAR *bi, WORD use, DWORD rop);
short API SetDIBitsToDevice(HDC hd, short x, short y, short w, short h, short xs, short ys,
                            WORD start, WORD n, const void FAR *bits, const void FAR *bi, WORD use);
HBRUSH API CreateDIBPatternBrush(WORD hg, WORD use);
WORD  API CreatePalette(const void FAR *lp);
WORD  API GetPaletteEntries(WORD hp, WORD start, WORD n, void FAR *out);
WORD  API SetPaletteEntries(WORD hp, WORD start, WORD n, const void FAR *in);
WORD  API GetSystemPaletteEntries(HDC h, WORD start, WORD n, void FAR *out);
void  API AnimatePalette(WORD hp, WORD start, WORD n, const void FAR *in);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
short API GetTextFace(HDC h, short n, LPSTR buf);
BOOL  API GetTextExtentPoint(HDC h, LPCSTR s, short n, POINT FAR *sz);
BOOL  API GetCharWidth(HDC h, WORD first, WORD last, short FAR *buf);
BOOL  API GetCharABCWidths(HDC h, WORD first, WORD last, short FAR *abc);
BOOL  API Polyline(HDC h, POINT FAR *p, short n);
BOOL  API Polygon(HDC h, POINT FAR *p, short n);
BOOL  API PolyPolygon(HDC h, POINT FAR *p, short FAR *c, short n);
WORD  API CreatePolygonRgn(const POINT FAR *p, short n, short mode);
WORD  API CreatePolyPolygonRgn(const POINT FAR *p, const short FAR *c, short n, short mode);
BOOL  API LPtoDP(HDC h, POINT FAR *p, short n);
BOOL  API DPtoLP(HDC h, POINT FAR *p, short n);
BOOL  API ExtTextOut(HDC h, short x, short y, WORD opt, LPRECT r, LPCSTR s, WORD n, short FAR *dx);
short API EnumFonts(HDC h, LPCSTR face, DWORD proc, DWORD data);
short API EnumFontFamilies(HDC h, LPCSTR fam, DWORD proc, DWORD data);
short API StartDoc(HDC h, const void FAR *di);
short API SetAbortProc(HDC h, DWORD proc);
short API Escape(HDC h, short e, short n, LPCSTR in, LPVOID out);
DWORD API SetBrushOrg(HDC dc, short x, short y);
BOOL  API DeleteObject(WORD h);
void  API PlayMetaFileRecord(HDC h, WORD FAR *tab, const WORD FAR *mr, WORD nh);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
DWORD API GlobalSize(WORD h);

/* ---- Objekte ------------------------------------------------------------- */
#define S_BRUSH "wlc"
#define S_PEN   "wccl"
#define S_BM    "ccccxxl"
#define S_LF    "cccccbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
/* Kopf a eines Abschnitts (auch BITMAPCOREHEADER -> INFOHEADER) -> Felder
   von BITMAP */
static void ds_shape(BYTE FAR *a, DWORD FAR *b)
{
    WORD FAR *w = (WORD FAR *)a;
    if (w[0] == 12) {
        WORD x = w[2], y = w[3], n = w[5];
        fmemset(a, 0, 40);
        w[0] = 40; w[2] = x; w[4] = y; w[6] = 1; w[7] = n;
    }
    b[3] = ((b[1] * w[7] + 31) >> 5) << 2;
    b[4] = 1 | (DWORD)w[7] << 16;
    if (!*(DWORD FAR *)(w + 10))
        *(DWORD FAR *)(w + 10) = b[3] * b[2];
}
static DWORD __far __cdecl g_GetObject(DWORD o, DWORD n, DWORD p)
{
    static const struct { BYTE l16, l32; const char __far *d; } __far t[] = {
        { 14, 24, S_BM }, { 10, 16, S_PEN }, { 8, 12, S_BRUSH }, { 50, 60, S_LF },
        { 2, 2, "bb" }, { 0, 0, 0 }
    };
    BYTE a[64], b[64];
    WORD k = GetObject(LOWORD(o), 50, a), i;
    for (i = 0; t[i].l16 && t[i].l16 != k; i++)
        ;
    if (!t[i].l16)
        return 0;
    k = t[i].l32;
    if (!p)
        return k;
    fmemset(b, 0, sizeof(b));
    w32_cv(t[i].d, a, b, 0);
    if (k == 24 && n >= 24 && (*(DWORD FAR *)(b + 20) = gdi_dsflat(LOWORD(o), a)) != 0) {
        /* DIB-Abschnitt: Zeilenlaenge und Farben des DIB, DIBSECTION     */
        DWORD d[21];
        ds_shape(a, (DWORD FAR *)b);
        if (n >= sizeof(d)) {
            fmemset(d, 0, sizeof(d));
            fmemcpy(d, b, 24);
            fmemcpy(d + 6, a, 40);
            PUT(p, d, sizeof(d));
            return sizeof(d);
        }
    }
    if (n < k)
        k = LOWORD(n);
    PUT(p, b, k);
    return k;
}
/* Unbekannte Familie wie Windows 95: Ersatz nach lfPitchAndFamily, sonst
   Arial. Windows 3.1 (und damit die Oberflaeche) nimmt "System" in fester
   Groesse - Icon-Board: Titel in Brush Script winzig statt gross */
int tt_find(LPCSTR fam, BYTE style);
static HFONT mk_font(BYTE *a)
{
    static const char __far bek[] = "System\0Fixedsys\0Terminal\0";
    const char __far *t = bek, __far *n = "Arial";
    /* ohne Namen, aber mit Familie: ebenso (Monopoly will auf der Besitzkarte
       eine schmale Swiss, mit "System" lief der Text ueber den Rand) */
    if ((a[18] || a[17] & 0xF0) && tt_find((LPCSTR)(a + 18), 0) < 0) {
        while (*t && fstricmp(t, (LPCSTR)(a + 18)))
            while (*t++)
                ;
        if (!*t) {
            if ((a[17] & 0xF0) == 0x30 || (a[17] & 3) == 1)
                n = "Courier New";
            else if ((a[17] & 0xF0) == 0x10)
                n = "Times New Roman";
            fstrncpy((LPSTR)(a + 18), n, 32);
        }
    }
    return CreateFontIndirect(a);
}
static DWORD __far __cdecl g_CreateFontIndirect(DWORD p)
{
    BYTE a[50];
    w32_get(S_LF, a, p);
    return mk_font(a);
}
static DWORD __far __cdecl g_CreateFont(DWORD h, DWORD w, DWORD e, DWORD o, DWORD wt, DWORD it, DWORD ul, DWORD so,
                                        DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, DWORD name)
{
    BYTE a[50];
    fmemset((void FAR *)a, 0, 50);
    ((WORD *)a)[0] = (WORD)h; ((WORD *)a)[1] = (WORD)w; ((WORD *)a)[2] = (WORD)e;
    ((WORD *)a)[3] = (WORD)o; ((WORD *)a)[4] = (WORD)wt;
    a[10] = (BYTE)it; a[11] = (BYTE)ul; a[12] = (BYTE)so; a[13] = (BYTE)cs;
    a[14] = (BYTE)op; a[15] = (BYTE)cp; a[16] = (BYTE)q; a[17] = (BYTE)pf;
    if (name)
        w32_str(ENV->dsel, name, (void FAR *)(a + 18), 32);
    return mk_font(a);
}
/* CreateDC/CreateIC: bei Win32 darf der Treiber leer sein, der Drucker
   allein genuegt (KazStamp: "Printer selected is not valid"); ausserdem
   zaehlt das DEVMODE (Querformat) */
HDC API CreateDC(LPCSTR drv, LPCSTR dev, LPCSTR prt, LPVOID init);
HDC API CreateIC(LPCSTR drv, LPCSTR dev, LPCSTR prt, LPVOID init);
static HDC mk_dc(DWORD drv, DWORD dev, DWORD prt, DWORD init, int ic)
{
    char a[40], b[64], c[80];
    BYTE dm[80];
    LPCSTR d = drv ? w32_text(drv, a, sizeof(a)) : 0, v = dev ? w32_text(dev, b, sizeof(b)) : 0;
    LPCSTR p = prt ? w32_text(prt, c, sizeof(c)) : 0;
    WORD n = 0;
    if (d && v && *v && (!*d || !fstricmp(d, "WINSPOOL")))
        d = 0;
    if (init) {
        fmemset((void FAR *)dm, 0, sizeof(dm));
        GET(init, dm, 40);
        n = *(WORD *)(dm + 36);
        if (n >= 54)
            GET(init, dm, n > 68 ? 68 : n);
    }
    return ic ? CreateIC(d, v, p, n >= 54 ? dm : 0) : CreateDC(d, v, p, n >= 54 ? dm : 0);
}
static DWORD __far __cdecl g_CreateDC(DWORD a, DWORD b, DWORD c, DWORD d) { return mk_dc(a, b, c, d, 0); }
static DWORD __far __cdecl g_CreateIC(DWORD a, DWORD b, DWORD c, DWORD d) { return mk_dc(a, b, c, d, 1); }
static DWORD __far __cdecl g_CreatePenIndirect(DWORD p)
{
    BYTE a[10];
    w32_get(S_PEN, a, p);
    return CreatePenIndirect(a);
}
/* BITMAPINFO nach h (Platz BI_MAX) -> Laenge der Bits fuer n Zeilen (0: laut
   Kopf), 0 = nicht moeglich */
#define BI_MAX 1080
static DWORD bi_get(DWORD p, DWORD use, BYTE FAR *h, WORD n)
{
    DWORD hs, lp, w, comp = 0;
    WORD bpp, nc, k;
    long hh;
    fmemset(h, 0, BI_MAX);
    GET(p, &hs, 4);
    if (hs == 12) {
        GET(p, h, 12);
        bpp = *(WORD FAR *)(h + 10);
        w = *(WORD FAR *)(h + 4);
        hh = *(WORD FAR *)(h + 6);
        nc = bpp <= 8 ? 1 << bpp : 0;
        k = use ? 2 : 3;
    } else {
        if (hs < 40)
            return 0;
        GET(p, h, 40);
        *(DWORD FAR *)h = 40;
        bpp = *(WORD FAR *)(h + 14);
        w = *(DWORD FAR *)(h + 4);
        hh = *(long FAR *)(h + 8);
        comp = *(DWORD FAR *)(h + 16);
        nc = bpp <= 8 ? 1 << bpp : comp == 3 ? 3 : 0;
        if (bpp <= 8 && *(DWORD FAR *)(h + 32) && *(DWORD FAR *)(h + 32) < nc)
            nc = *(WORD FAR *)(h + 32);
        k = use && bpp <= 8 ? 2 : 4;
    }
    if (nc)                             /* ab V2 stehen die Masken im Kopf */
        GET(p + (comp == 3 && bpp > 8 && hs >= 52 ? 40 : hs), h + *(WORD FAR *)h, nc * k);
    if (comp == 1 || comp == 2)
        return *(DWORD FAR *)(h + 20);
    if (hh < 0)
        hh = -hh;
    if (w > 8192 || hh > 8192)
        return 0;
    lp = ((w * bpp + 31) >> 5) << 2;
    return lp * (n ? n : LOWORD(hh));
}
static void FAR *bits_io(DWORD off, DWORD len, int in)
{
    void FAR *p = off && len ? w32_far(off, len, in) : (void FAR *)0;
    if (off && !p)
        glogfn("W32: Bildbits nicht erreichbar, KB: ", (WORD)(len >> 10));
    return p;
}
#define bits(o, n) bits_io(o, n, 1)
static DWORD __far __cdecl g_SetDIBits(DWORD dc, DWORD hb, DWORD st, DWORD n, DWORD pb, DWORD bi, DWORD use)
{
    BYTE h[BI_MAX];
    void FAR *b = bits(pb, bi_get(bi, use, h, LOWORD(n)));
    DWORD r = b ? SetDIBits(LOWORD(dc), LOWORD(hb), LOWORD(st), LOWORD(n), b, h, LOWORD(use)) : 0;
    w32_fardone(0);
    return r;
}
static DWORD __far __cdecl g_GetDIBits(DWORD dc, DWORD hb, DWORD st, DWORD n, DWORD pb, DWORD bi, DWORD use)
{
    BYTE h[BI_MAX];
    void FAR *b = 0;
    WORD k, bpp, r, core;
    DWORD hs;
    fmemset(h, 0, sizeof(h));
    GET(bi, &hs, 4);
    core = hs == 12;
    GET(bi, h, core ? 12 : 40);
    if (!core)
        *(DWORD FAR *)h = 40;
    if (pb) {                           /* Breite nimmt GDI von der Bitmap */
        BYTE bm[14];
        DWORD len;
        bpp = core ? *(WORD FAR *)(h + 10) : *(WORD FAR *)(h + 14);
        if (GetObject(LOWORD(hb), 14, bm) != 14)
            return 0;
        len = ((((DWORD)*(WORD FAR *)(bm + 2) * bpp + 31) >> 5) << 2) * LOWORD(n);
        if (!(b = bits(pb, len)))         /* mit Inhalt: weniger Zeilen */
            return 0;
    }
    r = GetDIBits(LOWORD(dc), LOWORD(hb), LOWORD(st), LOWORD(n), b, h, LOWORD(use));
    w32_fardone(r != 0);
    if (!r && pb)
        return 0;
    bpp = core ? *(WORD FAR *)(h + 10) : *(WORD FAR *)(h + 14);
    k = core ? 12 : 40;
    if (pb && bpp <= 8)
        k += (use ? 2 : core ? 3 : 4) << bpp;
    PUT(bi, h, k);
    if (!core)
        PUT(bi, &hs, 4);
    return r;
}
static DWORD __far __cdecl g_CreateDIBitmap(DWORD dc, DWORD ih, DWORD init, DWORD pb, DWORD bi, DWORD use)
{
    BYTE h[BI_MAX], ihd[40];
    void FAR *b = 0;
    DWORD hs;
    init &= 4;                          /* CBM_INIT                       */
    fmemset(ihd, 0, sizeof(ihd));
    GET(ih, &hs, 4);
    GET(ih, ihd, hs == 12 ? 12 : 40);
    if (init && bi && !(b = bits(pb, bi_get(bi, use, h, 0))))
        return 0;
    init = CreateDIBitmap(LOWORD(dc), ihd, b ? init : 0, b, b ? h : (BYTE FAR *)0, LOWORD(use));
    w32_fardone(0);
    return init;
}
/* CreateDIBSection (WING32.DLL): die Bits liegen in der Halde des Programms,
   gui/gdi.c gleicht sie mit der Bitmap ab */
static DWORD __far __cdecl g_CreateDIBSection(DWORD dc, DWORD bi, DWORD use, DWORD ppb, DWORD sec, DWORD off)
{
    BYTE h[BI_MAX];
    DWORD n, p;
    HBITMAP o;
    (void)dc; (void)off;
    if (ppb) {
        p = 0;
        PUT(ppb, &p, 4);
    }
    if (!bi || sec || !(n = bi_get(bi, use, h, 0)) || !(p = w32_galloc(0x40, n)))
        return 0;                       /* 40h: GMEM_FIXED, genullt       */
    o = gdi_dsnew(h, LOWORD(use), ENV->dsel, p);
    if (!o)
        w32_gfree(p);
    else if (ppb)
        PUT(ppb, &p, 4);
    return o;
}
WORD API SetDIBColorTable(HDC h, WORD st, WORD n, const BYTE FAR *c);
WORD API GetDIBColorTable(HDC h, WORD st, WORD n, BYTE FAR *c);
static DWORD __far __cdecl g_SetDIBColorTable(DWORD dc, DWORD st, DWORD n, DWORD p)
{
    BYTE t[1024];
    if (st > 255 || !n)
        return 0;
    if (n > 256)
        n = 256;
    GET(p, t, LOWORD(n) * 4);
    return SetDIBColorTable(LOWORD(dc), LOWORD(st), LOWORD(n), t);
}
static DWORD __far __cdecl g_GetDIBColorTable(DWORD dc, DWORD st, DWORD n, DWORD p)
{
    BYTE t[1024];
    WORD k = st > 255 ? 0 : GetDIBColorTable(LOWORD(dc), LOWORD(st), n > 256 ? 256 : LOWORD(n), t);
    if (k)
        PUT(p, t, k * 4);
    return k;
}
static DWORD __far __cdecl g_StretchDIBits(DWORD dc, DWORD x, DWORD y, DWORD w, DWORD hh, DWORD xs,
    DWORD ys, DWORD ws, DWORD hs, DWORD pb, DWORD bi, DWORD use, DWORD rop)
{
    BYTE h[BI_MAX];
    void FAR *b = bits(pb, bi_get(bi, use, h, 0));
    if (pb && !b)
        return 0;
    rop = (long)StretchDIBits(LOWORD(dc), w32_co(x), w32_co(y), w32_co(w), w32_co(hh), w32_co(xs),
                               w32_co(ys), w32_co(ws), w32_co(hs), b, h, LOWORD(use), rop);
    w32_fardone(0);
    return rop;
}
static DWORD __far __cdecl g_SetDIBitsToDevice(DWORD dc, DWORD x, DWORD y, DWORD w, DWORD hh, DWORD xs,
    DWORD ys, DWORD st, DWORD n, DWORD pb, DWORD bi, DWORD use)
{
    BYTE h[BI_MAX];
    void FAR *b = bits(pb, bi_get(bi, use, h, LOWORD(n)));
    if (!b)
        return 0;
    use = (long)SetDIBitsToDevice(LOWORD(dc), w32_co(x), w32_co(y), w32_co(w), w32_co(hh), w32_co(xs),
                                   w32_co(ys), LOWORD(st), LOWORD(n), b, h, LOWORD(use));
    w32_fardone(0);
    return use;
}
/* Muster: Kopf, Farben und Bits am Stueck in einen Win16-Block */
static DWORD dibpat(DWORD p, DWORD use)
{
    BYTE h[BI_MAX];
    DWORD len = bi_get(p, use, h, 0), hs;
    WORD g, k, bpp, r;
    if (!len || len > 0x8000UL)
        return 0;
    GET(p, &hs, 4);
    bpp = hs == 12 ? *(WORD FAR *)(h + 10) : *(WORD FAR *)(h + 14);
    k = (WORD)hs;
    if (bpp <= 8)
        k += hs != 12 && *(WORD FAR *)(h + 32) ? *(WORD FAR *)(h + 32) * (use ? 2 : 4) :
             (use ? 2 : hs == 12 ? 3 : 4) << bpp;
    if (!(g = GlobalAlloc(0x42, len + k)))
        return 0;
    GET(p, (void FAR *)GlobalLock(g), k + (WORD)len);
    r = CreateDIBPatternBrush(g, LOWORD(use));
    GlobalFree(g);
    return r;
}
static DWORD __far __cdecl g_CreateDIBPatternBrushPt(DWORD p, DWORD use) { return dibpat(p, use); }
static DWORD __far __cdecl g_CreateDIBPatternBrush(DWORD hg, DWORD use)
{
    DWORD p = w32_glock(hg), r;
    if (!p)
        return 0;
    r = dibpat(p, use);
    w32_gunlock(hg);
    return r;
}
static DWORD __far __cdecl g_CreateBrushIndirect(DWORD p)
{
    BYTE a[8];
    DWORD b[3];
    GET(p, b, 12);
    if (LOWORD(b[0]) == 5)              /* BS_DIBPATTERN, BS_DIBPATTERNPT */
        return g_CreateDIBPatternBrush(b[2], b[1]);
    if (LOWORD(b[0]) == 6)
        return dibpat(b[2], b[1]);
    w32_cv(S_BRUSH, a, b, 1);
    return CreateBrushIndirect(a);
}
static DWORD bmp_new(DWORD w, DWORD h, DWORD pl, DWORD bpp, DWORD pb)
{
    void FAR *b = 0;
    if (w > 8192 || h > 8192)
        return 0;
    if (pb && !(b = bits(pb, (((w * bpp + 15) >> 4) << 1) * h * pl)))
        return 0;
    w = CreateBitmap(LOWORD(w), LOWORD(h), (BYTE)pl, (BYTE)bpp, b);
    w32_fardone(0);
    return w;
}
static DWORD __far __cdecl g_CreateBitmap(DWORD w, DWORD h, DWORD pl, DWORD bpp, DWORD pb)
{
    return bmp_new(w, h, pl, bpp, pb);
}
static DWORD __far __cdecl g_CreateBitmapIndirect(DWORD p)
{
    struct { long type, w, h, wb; WORD pl, bpp; DWORD bits; } b;
    GET(p, &b, 24);
    return bmp_new(b.w, b.h, b.pl, b.bpp, b.bits);
}
static DWORD bm_bits(DWORD o, DWORD n, DWORD p, int set)
{
    BYTE bm[14];
    DWORD len;
    void FAR *b;
    if (GetObject(LOWORD(o), 14, bm) != 14)
        return 0;
    len = (DWORD)*(WORD FAR *)(bm + 6) * *(WORD FAR *)(bm + 4) * bm[8];
    if (!p)
        return len;
    if (n > len)
        n = len;
    if (!(b = bits_io(p, n, set)))
        return 0;
    len = set ? SetBitmapBits(LOWORD(o), n, b) : GetBitmapBits(LOWORD(o), n, b);
    w32_fardone(!set);
    return len;
}
static DWORD __far __cdecl g_GetBitmapBits(DWORD o, DWORD n, DWORD p) { return bm_bits(o, n, p, 0); }
static DWORD __far __cdecl g_SetBitmapBits(DWORD o, DWORD n, DWORD p) { return bm_bits(o, n, p, 1); }

/* ---- Paletten: Eintraege gleich ------------------------------------------- */
static DWORD __far __cdecl g_CreatePalette(DWORD p)
{
    BYTE b[4 + 1024];
    GET(p, b, 4);
    if (*(WORD FAR *)(b + 2) > 256 || !*(WORD FAR *)(b + 2))
        return 0;
    GET(p + 4, b + 4, *(WORD FAR *)(b + 2) * 4);
    return CreatePalette(b);
}
static DWORD __far __cdecl g_GetPaletteEntries(DWORD h, DWORD st, DWORD n, DWORD p)
{
    BYTE b[1024];
    WORD r;
    if (!p)
        return GetPaletteEntries(LOWORD(h), 0, 0, 0);
    if (n > 256)
        n = 256;
    r = GetPaletteEntries(LOWORD(h), LOWORD(st), LOWORD(n), b);
    if (r && r <= 256)
        PUT(p, b, r * 4);
    return r;
}
static DWORD __far __cdecl g_GetSystemPaletteEntries(DWORD dc, DWORD st, DWORD n, DWORD p)
{
    BYTE b[1024];
    WORD r;
    if (!p)
        return GetSystemPaletteEntries(LOWORD(dc), 0, 0, 0);
    if (n > 256)
        n = 256;
    r = GetSystemPaletteEntries(LOWORD(dc), LOWORD(st), LOWORD(n), b);
    if (r && r <= 256)
        PUT(p, b, r * 4);
    return r;
}
static DWORD __far __cdecl g_SetPaletteEntries(DWORD h, DWORD st, DWORD n, DWORD p)
{
    BYTE b[1024];
    if (n > 256)
        n = 256;
    GET(p, b, LOWORD(n) * 4);
    return SetPaletteEntries(LOWORD(h), LOWORD(st), LOWORD(n), b);
}
static DWORD __far __cdecl g_AnimatePalette(DWORD h, DWORD st, DWORD n, DWORD p)
{
    BYTE b[1024];
    if (n > 256)
        n = 256;
    GET(p, b, LOWORD(n) * 4);
    AnimatePalette(LOWORD(h), LOWORD(st), LOWORD(n), b);
    return 1;
}

/* ---- Text ------------------------------------------------------------------ */
/* TEXTMETRIC: 16 Bit 31 Byte, 32 Bit 56 (NEWTEXTMETRIC 41 bzw. 72) */
static void tm_cv(const BYTE FAR *a, long FAR *b, int neu)
{
    const short FAR *s = (const short FAR *)a;
    BYTE FAR *c = (BYTE FAR *)b + 44;
    WORD i;
    for (i = 0; i < 8; i++)
        b[i] = s[i];
    for (i = 0; i < 3; i++)             /* Ueberhang, Seitenverhaeltnis   */
        b[8 + i] = *(const short FAR *)(a + 25 + 2 * i);
    c[0] = a[19]; c[1] = a[20];         /* erstes, letztes, Ersatz, Trenn */
    c[2] = a[21]; c[3] = a[22];
    c[4] = a[16]; c[5] = a[17]; c[6] = a[18];   /* kursiv, unter-, durch- */
    c[7] = a[23]; c[8] = a[24];         /* Art, Zeichensatz               */
    c[9] = c[10] = c[11] = 0;
    if (neu) {
        b[14] = *(const DWORD FAR *)(a + 31);
        b[15] = *(const WORD FAR *)(a + 35);
        b[16] = *(const WORD FAR *)(a + 37);
        b[17] = *(const WORD FAR *)(a + 39);
    }
}
static DWORD __far __cdecl g_GetTextMetrics(DWORD dc, DWORD p)
{
    BYTE a[64];
    long b[18];
    if (!GetTextMetrics(LOWORD(dc), a))
        return 0;
    tm_cv(a, b, 0);
    PUT(p, b, 56);
    return 1;
}
short __far __pascal __loadds W32_FP(BYTE FAR *lf, BYTE FAR *tm, short type, DWORD lp, DWORD proc)
{
    struct { BYTE lf[60 + 64 + 32]; long tm[18]; } b;
    DWORD a[4], flat = ENV->flat + OFFOF((void FAR *)&b);
    fmemset(&b, 0, sizeof(b));
    w32_cv(S_LF, lf, b.lf, 0);
    if (type & 4) {                     /* TrueType: voller Name und Stil */
        fstrncpy((LPSTR)b.lf + 60, (LPCSTR)lf + 50, 64);
        fstrncpy((LPSTR)b.lf + 124, (LPCSTR)lf + 114, 32);
    } else
        fstrncpy((LPSTR)b.lf + 60, (LPCSTR)lf + 18, 32);
    tm_cv(tm, b.tm, type & 4);
    a[0] = flat;
    a[1] = flat + sizeof(b.lf);
    a[2] = type;
    a[3] = lp;
    return (short)w32_call(proc, 4, a);
}
static DWORD __far __cdecl g_EnumFonts(DWORD dc, DWORD s, DWORD proc, DWORD lp)
{
    char f[40];
    return (long)EnumFonts(LOWORD(dc), w32_text(s, f, sizeof(f)), w32_mkproc(proc, P_FONT), lp);
}
static DWORD __far __cdecl g_EnumFontFamilies(DWORD dc, DWORD s, DWORD proc, DWORD lp)
{
    char f[40];
    return (long)EnumFontFamilies(LOWORD(dc), w32_text(s, f, sizeof(f)), w32_mkproc(proc, P_FONT), lp);
}
static DWORD __far __cdecl g_GetTextFace(DWORD dc, DWORD n, DWORD p)
{
    char b[64];
    WORD k;
    if (!p)
        n = sizeof(b);
    if (n > sizeof(b))
        n = sizeof(b);
    if (!n)
        return 0;
    b[0] = 0;
    k = GetTextFace(LOWORD(dc), (short)n, b);
    if (p)
        PUT(p, b, fstrlen(b) + 1);
    return p ? k : k + 1;
}
static DWORD widths(DWORD dc, DWORD a, DWORD b, DWORD p, WORD k)
{
    short w[256 * 3];
    long v;
    WORD i, n;
    if (a > 255 || b > 255 || b < a)
        return 0;
    n = (WORD)(b - a + 1) * k;
    if (!(k == 1 ? GetCharWidth(LOWORD(dc), LOWORD(a), LOWORD(b), w) :
                   GetCharABCWidths(LOWORD(dc), LOWORD(a), LOWORD(b), w)))
        return 0;
    for (i = 0; i < n; i++, p += 4) {
        v = w[i];
        PUT(p, &v, 4);
    }
    return 1;
}
static DWORD __far __cdecl g_GetCharWidth(DWORD dc, DWORD a, DWORD b, DWORD p)
{
    return widths(dc, a, b, p, 1);
}
static DWORD __far __cdecl g_GetCharABCWidths(DWORD dc, DWORD a, DWORD b, DWORD p)
{
    return widths(dc, a, b, p, 3);
}
/* Feld aus n Zahlen -> Selektor mit WORDs, 0 = nicht moeglich */
static WORD nums(DWORD p, DWORD n)
{
    WORD sel, i;
    short FAR *q;
    long v[32];
    if (!n || n > 0x7FF0UL || !(sel = seg_new((WORD)n * 2)))
        return 0;
    q = MKFP(sel, 0);
    for (i = 0; i < (WORD)n; i++) {
        if (!(i & 31))
            GET(p + 4UL * i, v, (WORD)n - i < 32 ? ((WORD)n - i) * 4 : 128);
        q[i] = w32_co(v[i & 31]);
    }
    return sel;
}
static DWORD __far __cdecl g_ExtTextOut(DWORD dc, DWORD x, DWORD y, DWORD opt, DWORD pr, DWORD s,
                                        DWORD n, DWORD pdx)
{
    char t[256];
    LPSTR q = t;
    WORD ts = 0, ds = 0, r = 0;
    RECT rc;
    if (n > 0x7FF0UL)
        n = 0x7FF0;
    if (n > sizeof(t)) {
        if (!(ts = seg_new((WORD)n)))
            return 0;
        q = MKFP(ts, 0);
    }
    if (n)
        GET(s, q, (WORD)n);
    if (pr)
        w32_get("cccc", &rc, pr);
    if (!pdx || !n || (ds = nums(pdx, n)) != 0)
        r = ExtTextOut(LOWORD(dc), w32_co(x), w32_co(y), LOWORD(opt), pr ? &rc : (RECT FAR *)0, q,
                       LOWORD(n), ds ? MKFP(ds, 0) : (short FAR *)0);
    if (ts)
        seg_del(ts);
    if (ds)
        seg_del(ds);
    return r;
}
static DWORD __far __cdecl g_GetTextExtentExPoint(DWORD dc, DWORD s, DWORD n, DWORD max, DWORD pfit,
                                                  DWORD pdx, DWORD psz)
{
    char t[512];
    POINT p;
    DWORD fit = 0;
    WORD i;
    long v[2];
    if (n > sizeof(t))
        n = sizeof(t);
    if (n)
        GET(s, t, (WORD)n);
    if (pfit || pdx)
        for (i = 1; i <= (WORD)n; i++) {
            GetTextExtentPoint(LOWORD(dc), t, i, &p);
            v[0] = p.x;
            if (pfit && v[0] > (long)max)
                break;
            fit = i;
            if (pdx)
                PUT(pdx + 4UL * (i - 1), v, 4);
        }
    if (pfit)
        PUT(pfit, &fit, 4);
    i = GetTextExtentPoint(LOWORD(dc), t, (short)n, &p);
    v[0] = p.x;
    v[1] = p.y;
    PUT(psz, v, 8);
    return i;
}

/* ---- Punkte ----------------------------------------------------------------- */
static DWORD __far __cdecl g_Polyline(DWORD dc, DWORD p, DWORD n)
{
    WORD s = nums(p, n * 2), r;
    if (!s)
        return 0;
    r = Polyline(LOWORD(dc), MKFP(s, 0), (short)n);
    seg_del(s);
    return r;
}
static DWORD __far __cdecl g_Polygon(DWORD dc, DWORD p, DWORD n)
{
    WORD s = nums(p, n * 2), r;
    if (!s)
        return 0;
    r = Polygon(LOWORD(dc), MKFP(s, 0), (short)n);
    seg_del(s);
    return r;
}
static DWORD __far __cdecl g_PolyPolygon(DWORD dc, DWORD p, DWORD c, DWORD n)
{
    WORD cs = nums(c, n), s, z, i, k, r = 0;
    DWORD sum = 0;
    if (!cs)
        return 0;
    for (i = 0; i < (WORD)n; i++)
        sum += ((WORD FAR *)MKFP(cs, 0))[i];
    if ((s = nums(p, sum * 2)) != 0) {
        /* Win32 schliesst die Ringe selbst, Windows 3.1 nicht (gdi.c) */
        if (sum + n < 16000 && (z = seg_new((WORD)(sum + n) * 4)) != 0) {
            DWORD FAR *a = MKFP(s, 0), FAR *b = MKFP(z, 0);
            for (i = 0; i < (WORD)n; i++) {
                WORD FAR *m = (WORD FAR *)MKFP(cs, 0) + i;
                k = *m;
                if (!k)
                    continue;
                fmemcpy(b, a, k * 4);
                b += k;
                if (a[0] != a[k - 1]) {
                    *b++ = a[0];
                    ++*m;
                }
                a += k;
            }
            r = PolyPolygon(LOWORD(dc), MKFP(z, 0), MKFP(cs, 0), (short)n);
            seg_del(z);
        }
        seg_del(s);
    }
    seg_del(cs);
    return r;
}
static DWORD __far __cdecl g_PolyPolyline(DWORD dc, DWORD p, DWORD c, DWORD n)
{
    WORD i, r = 1;
    DWORD k;
    for (i = 0; i < (WORD)n; i++, c += 4) {
        GET(c, &k, 4);
        r &= g_Polyline(dc, p, k) != 0;
        p += k * 8;
    }
    return r;
}
static DWORD lpdp(DWORD dc, DWORD p, DWORD n, int dir)
{
    POINT q;
    for (; (long)n > 0; n--, p += 8) {
        w32_get("cc", &q, p);
        if (!(dir ? DPtoLP(LOWORD(dc), &q, 1) : LPtoDP(LOWORD(dc), &q, 1)))
            return 0;
        w32_put("cc", &q, p);
    }
    return 1;
}
static DWORD __far __cdecl g_LPtoDP(DWORD dc, DWORD p, DWORD n) { return lpdp(dc, p, n, 0); }
static DWORD __far __cdecl g_DPtoLP(DWORD dc, DWORD p, DWORD n) { return lpdp(dc, p, n, 1); }
static DWORD __far __cdecl g_SetBrushOrgEx(DWORD dc, DWORD x, DWORD y, DWORD p)
{
    DWORD o = SetBrushOrg(LOWORD(dc), w32_co(x), w32_co(y));
    if (p)
        w32_put("cc", &o, p);
    return 1;
}
static DWORD __far __cdecl g_GdiFlush(void) { gdi_dsflush(); return 1; }
static DWORD __far __cdecl g_GdiSetBatchLimit(DWORD n) { (void)n; return 1; }

/* ---- Drucken, Metadateien --------------------------------------------------- */
static DWORD __far __cdecl g_StartDoc(DWORD dc, DWORD p)
{
    DWORD d[3];
    char t[64], o[128];
    struct { short cb; LPCSTR name, out; } i;
    GET(p, d, 12);
    i.cb = 10;
    i.name = w32_text(d[1], t, sizeof(t));
    i.out = w32_text(d[2], o, sizeof(o));
    return (long)StartDoc(LOWORD(dc), &i);
}
static DWORD __far __cdecl g_SetAbortProc(DWORD dc, DWORD proc)
{
    return (long)SetAbortProc(LOWORD(dc), w32_mkproc(proc, P_ABORT));
}
static DWORD __far __cdecl g_Escape(DWORD dc, DWORD e, DWORD n, DWORD in, DWORD out)
{
    char b[256];
    short r;
    POINT pt;
    LPVOID o = 0;
    if ((WORD)e == 9)                   /* SETABORTPROC                   */
        return g_SetAbortProc(dc, in);
    if ((WORD)e == 12 || (WORD)e == 13 || (WORD)e == 14)
        o = &pt;                        /* Seite, Rand, Massstab          */
    if ((WORD)e == 19 && in) {          /* PASSTHROUGH: die Laenge steht vorn */
        WORD l, g;
        GET(in, &l, 2);
        if (l > 0x7FF0 || !(g = GlobalAlloc(0x42, l + 2UL)))
            return -1;
        GET(in, (void FAR *)GlobalLock(g), l + 2);
        r = Escape(LOWORD(dc), 19, l, (LPCSTR)GlobalLock(g), 0);
        GlobalFree(g);
        return (long)r;
    }
    if (n > sizeof(b))
        n = sizeof(b);
    if (in && n)
        GET(in, b, (WORD)n);
    r = Escape(LOWORD(dc), (short)e, (short)n, in ? b : (LPCSTR)0, o);
    if (o && out && r > 0)
        w32_put("cc", o, out);
    return (long)r;
}
static DWORD __far __cdecl g_GetMetaFileBitsEx(DWORD mf, DWORD n, DWORD p)
{
    DWORD k = GlobalSize(LOWORD(mf)), sz;
    BYTE FAR *q = (BYTE FAR *)GlobalLock(LOWORD(mf));
    if (!q || k < 18)
        return 0;
    sz = *(DWORD FAR *)(q + 6) * 2;     /* mtSize                         */
    if (sz && sz < k)
        k = sz;
    if (!p)
        return k;
    if (n < k)
        k = n;
    w32_big(p, q, k, 1);
    return k;
}
static DWORD __far __cdecl g_SetMetaFileBitsEx(DWORD n, DWORD p)
{
    WORD h;
    if (n < 18 || !(h = GlobalAlloc(0x42, n)))
        return 0;
    w32_big(p, (void FAR *)GlobalLock(h), n, 0);
    return h;
}

/* Metadateien Satz fuer Satz: Win32 hat eine Tabelle aus 32-Bit-Griffen, die
   Saetze sind gleich. Satz und Tabelle liegen dafuer im Speicher des Programms */
#define MFAT(q, o) MKFP(SELOF(q) + (HIWORD(o) << 3), LOWORD(o))
static DWORD __far __cdecl g_EnumMetaFile(DWORD dc, DWORD mf, DWORD proc, DWORD lp)
{
    DWORD k = GlobalSize(LOWORD(mf)), o, n, a[5], ht, hr, z;
    BYTE FAR *q = (BYTE FAR *)GlobalLock(LOWORD(mf));
    WORD nh, i, hd[3];
    BOOL ok = 1;
    if (!q || !proc || k < 18)
        return 0;
    nh = *(WORD FAR *)(q + 10);
    n = *(DWORD FAR *)(q + 12) * 2;     /* mtMaxRecord                    */
    if (n < 6 || n > k)
        n = k;
    ht = w32_galloc(0x42, (nh ? nh : 1) * 4UL);
    hr = w32_galloc(0x42, n);
    if (ht && hr) {
        a[0] = dc;
        a[1] = w32_glock(ht);
        a[2] = w32_glock(hr);
        a[3] = nh;
        a[4] = lp;
        for (o = *(WORD FAR *)(q + 2) * 2; o + 6 <= k; o += n) {
            w32_big(a[2], MFAT(q, o), 6, 1);    /* kann ueber 64 KB reichen */
            GET(a[2], hd, 6);
            n = *(DWORD *)hd;
            if (n < 3 || n > k || o + (n *= 2) > k || !hd[2])
                break;
            if (n > w32_gsize(hr))
                break;
            w32_big(a[2], MFAT(q, o), n, 1);
            if (!w32_call(proc, 5, a)) {
                ok = 0;
                break;
            }
        }
        for (i = 0; i < nh; i++) {      /* was das Programm liegen liess  */
            GET(a[1] + i * 4UL, &z, 4);
            if (z)
                DeleteObject(LOWORD(z));
        }
    } else
        ok = 0;
    if (ht)
        w32_gfree(ht);
    if (hr)
        w32_gfree(hr);
    return ok;
}
static DWORD __far __cdecl g_PlayMetaFileRecord(DWORD dc, DWORD tab, DWORD mr, DWORD nh)
{
    DWORD n, v;
    WORD g, h, FAR *t, i;
    GET(mr, &n, 4);
    if (n < 3 || n > 0x100000UL || nh > 0x1000)
        return 0;
    n *= 2;
    if (!(h = GlobalAlloc(0x42, (nh ? nh : 1) * 2)))
        return 0;
    if (!(g = GlobalAlloc(0x42, n))) {
        GlobalFree(h);
        return 0;
    }
    t = (WORD FAR *)GlobalLock(h);
    w32_big(mr, (void FAR *)GlobalLock(g), n, 0);
    for (i = 0; i < (WORD)nh; i++) {
        GET(tab + i * 4UL, &v, 4);
        t[i] = LOWORD(v);
    }
    PlayMetaFileRecord(LOWORD(dc), t, (void FAR *)GlobalLock(g), (WORD)nh);
    for (i = 0; i < (WORD)nh; i++) {
        v = t[i];
        PUT(tab + i * 4UL, &v, 4);
    }
    GlobalFree(h);
    GlobalFree(g);
    return 1;
}

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_gditab[] = {      /* GDI32                  */
    F("GetObjectA", g_GetObject, 3),
    F("CreateDCA", g_CreateDC, 4),
    F("CreateICA", g_CreateIC, 4),
    F("CreateFontA", g_CreateFont, 14),
    F("CreateFontIndirectA", g_CreateFontIndirect, 1),
    F("CreatePenIndirect", g_CreatePenIndirect, 1),
    F("CreateBrushIndirect", g_CreateBrushIndirect, 1),
    F("CreateBitmap", g_CreateBitmap, 5),
    F("CreateBitmapIndirect", g_CreateBitmapIndirect, 1),
    F("GetBitmapBits", g_GetBitmapBits, 3),
    F("SetBitmapBits", g_SetBitmapBits, 3),
    F("SetDIBits", g_SetDIBits, 7),
    F("GetDIBits", g_GetDIBits, 7),
    F("CreateDIBitmap", g_CreateDIBitmap, 6),
    F("CreateDIBSection", g_CreateDIBSection, 6), F("SetDIBColorTable", g_SetDIBColorTable, 4),
    F("GetDIBColorTable", g_GetDIBColorTable, 4),
    F("StretchDIBits", g_StretchDIBits, 13),
    F("SetDIBitsToDevice", g_SetDIBitsToDevice, 12),
    F("CreateDIBPatternBrush", g_CreateDIBPatternBrush, 2),
    F("CreateDIBPatternBrushPt", g_CreateDIBPatternBrushPt, 2),
    F("CreatePalette", g_CreatePalette, 1),
    F("GetPaletteEntries", g_GetPaletteEntries, 4),
    F("SetPaletteEntries", g_SetPaletteEntries, 4),
    F("GetSystemPaletteEntries", g_GetSystemPaletteEntries, 4),
    F("AnimatePalette", g_AnimatePalette, 4),
    F("GetTextMetricsA", g_GetTextMetrics, 2),
    F("GetTextFaceA", g_GetTextFace, 3),
    F("EnumFontsA", g_EnumFonts, 4),
    F("EnumFontFamiliesA", g_EnumFontFamilies, 4),
    F("GetCharWidthA", g_GetCharWidth, 4),
    F("GetCharWidth32A", g_GetCharWidth, 4),
    F("GetCharABCWidthsA", g_GetCharABCWidths, 4),
    F("ExtTextOutA", g_ExtTextOut, 8),
    F("GetTextExtentExPointA", g_GetTextExtentExPoint, 7),
    F("Polyline", g_Polyline, 3),
    F("Polygon", g_Polygon, 3),
    F("PolyPolygon", g_PolyPolygon, 4),
    F("PolyPolyline", g_PolyPolyline, 4),
    F("LPtoDP", g_LPtoDP, 3),
    F("DPtoLP", g_DPtoLP, 3),
    F("SetBrushOrgEx", g_SetBrushOrgEx, 4),
    F("GdiFlush", g_GdiFlush, 0),
    F("GdiSetBatchLimit", g_GdiSetBatchLimit, 1),
    F("StartDocA", g_StartDoc, 2),
    F("SetAbortProc", g_SetAbortProc, 2),
    F("Escape", g_Escape, 5),
    F("EnumMetaFile", g_EnumMetaFile, 4),
    F("PlayMetaFileRecord", g_PlayMetaFileRecord, 4),
    F("GetMetaFileBitsEx", g_GetMetaFileBitsEx, 3),
    F("SetMetaFileBitsEx", g_SetMetaFileBitsEx, 2),
    { 0, 0, 0 }
};
