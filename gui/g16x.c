/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - GDI-Ergaenzungen nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"; Liste aus Wine-20020228 dlls/gdi/gdi.spec, X11-Lizenz,
 * nur nachgelesen - der Code ist eigener).
 *
 * Modell large mit -zc -zt0 -zdp wie k16x.c (nichts in DGROUP).
 *
 * Inhalt:
 * - Metadateien: Aufzeichnen (CreateMetaFile/CloseMetaFile; gdi.c ruft fuer
 *   jeden DC gx_rec/gx_text, solange gx_hook gesetzt ist) und Abspielen
 *   (PlayMetaFile, EnumMetaFile, PlayMetaFileRecord, GetMetaFile). Format
 *   wie Windows: METAHEADER (9 Worte), Saetze aus Groesse (Worte, DWORD),
 *   Nummer, Werten in umgekehrter Reihenfolge der Schnittstelle.
 * - Pfade (BeginPath ... StrokePath/FillPath/PathToRegion) fuer MoveTo,
 *   LineTo, Polyline, Polygon, Rectangle, Ellipse und die Boegen.
 * - Boegen als Vielecke nur noch fuer Pfade (Arc/Chord/Pie/RoundRect selbst
 *   in gdi.c wie Windows 3.1), PolyBezier, PolyPolygon, FloodFill.
 * - Kleinkram: DC-Merker (Fuellmodus, Zeichenabstand, Bogenrichtung ...),
 *   Prioritaetsschlangen (PQ), Ex-Aufrufe aus Windows 95.
 */
#include "gui.h"

/* GDI-Aufrufe aus gdi.c/user.c */
DWORD API SetBkColor(HDC h, DWORD c);
short API SetBkMode(HDC h, short m);
short API SetMapMode(HDC h, short m);
short API SetROP2(HDC h, short r);
DWORD API SetTextColor(HDC h, DWORD c);
DWORD API SetWindowOrg(HDC h, short x, short y);
DWORD API SetWindowExt(HDC h, short x, short y);
DWORD API SetViewportOrg(HDC h, short x, short y);
DWORD API SetViewportExt(HDC h, short x, short y);
DWORD API OffsetWindowOrg(HDC h, short x, short y);
DWORD API OffsetViewportOrg(HDC h, short x, short y);
DWORD API ScaleViewportExt(HDC h, short xn, short xd, short yn, short yd);
DWORD API GetWindowExt(HDC h);
DWORD API GetViewportExt(HDC h);
DWORD API GetWindowOrg(HDC h);
DWORD API GetViewportOrg(HDC h);
short API ExcludeClipRect(HDC h, short l, short t, short r, short b);
short API IntersectClipRect(HDC h, short l, short t, short r, short b);
short API OffsetClipRgn(HDC h, short x, short y);
BOOL  API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
short API SaveDC(HDC h);
BOOL  API RestoreDC(HDC h, short n);
DWORD API SetPixel(HDC h, short x, short y, DWORD c);
DWORD API GetPixel(HDC h, short x, short y);
short API Escape(HDC h, short e, short n, LPCSTR in, LPVOID out);
BOOL  API ExtTextOut(HDC h, short x, short y, WORD opt, LPRECT r, LPCSTR s, WORD n, short FAR *dx);
BOOL  API TextOut(HDC h, short x, short y, LPCSTR s, short n);
WORD  API SetTextAlign(HDC h, WORD a);
short API SetTextJustification(HDC h, short extra, short n);
short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys,
                        short ws, short hs, const void FAR *bits, const void FAR *bi,
                        WORD use, DWORD rop);
short API SetDIBitsToDevice(HDC hd, short x, short y, short w, short h, short xs, short ys,
                            WORD start, WORD n, const void FAR *bits, const void FAR *bi, WORD use);
short API SelectClipRgn(HDC h, WORD rgn);
BOOL  API FillRgn(HDC dc, WORD rgn, HBRUSH b);
BOOL  API PaintRgn(HDC h, WORD rgn);
BOOL  API InvertRgn(HDC h, WORD rgn);
WORD  API CreatePalette(const void FAR *lp);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
HPEN  API CreatePenIndirect(void FAR *lp);
HBRUSH API CreateBrushIndirect(void FAR *lp);
HGDIOBJ API CreateFontIndirect(const void FAR *lf);
HBRUSH API CreateSolidBrush(DWORD color);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API DeleteObject(HGDIOBJ o);
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
WORD  API GetPaletteEntries(WORD hp, WORD start, WORD n, void FAR *out);
short API GetDIBits(HDC h, HBITMAP b, WORD start, WORD n, void FAR *bits, void FAR *bi, WORD use);
HBRUSH API CreateDIBPatternBrush(WORD hg, WORD use);
HGDIOBJ dc_bitmap(HDC h);
void  dc_mfmark(HDC h, int on);
int   gdi_patbits(HGDIOBJ o, DWORD FAR *px);
int   gdi_rgnrect(WORD h, short i, RECT FAR *r);
WORD  API CreateRectRgn(short l, short t, short r, short b);
short API OffsetRgn(WORD h, short x, short y);
short API CombineRgn(WORD d, WORD a, WORD b, short mode);
short API GetRgnBox(WORD h, LPRECT r);
short API GetClipBox(HDC h, LPRECT r);
WORD  API CreatePolygonRgn(const POINT FAR *p, short n, short mode);
WORD  API CreateEllipticRgnIndirect(const RECT FAR *r);
DWORD API MoveTo(HDC h, short x, short y);
BOOL  API LineTo(HDC h, short x, short y);
BOOL  API Polyline(HDC h, POINT FAR *p, short n);
BOOL  API Polygon(HDC h, POINT FAR *p, short n);
BOOL  API Rectangle(HDC h, short l, short t, short r, short b);
BOOL  API Ellipse(HDC h, short l, short t, short r, short b);
DWORD API GetCurrentPosition(HDC h);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
WORD  API IsGDIObject(WORD h);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
HBITMAP API CreateDiscardableBitmap(HDC h, short w, short hh);
short API EnumFontFamilies(HDC h, LPCSTR fam, DWORD proc, DWORD data);
HGDIOBJ API GetStockObject(short i);
BOOL  API GetBrushOrgEx(HDC h, POINT FAR *o);
BOOL  API GetBitmapDimensionEx(HBITMAP b, SIZE FAR *s);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalReAlloc(WORD h, DWORD size, WORD flags);
WORD  API GlobalFree(WORD h);
DWORD API GlobalSize(WORD h);
DWORD API GlobalLock(WORD h);
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API f_shut(WORD h);
DWORD API _hread(WORD h, void FAR *p, DWORD n);
DWORD API _hwrite(WORD h, const void FAR *p, DWORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
short API EnumFontFamilies(HDC h, LPCSTR fam, DWORD proc, DWORD data);

/* ---- Merker je DC -------------------------------------------------------- */
#define NDCA 64                                 /* = NDC in gdi.c            */
static struct dca {
    HDC   h;                                /* 0 = Vorgaben              */
    BYTE  poly, relabs, stretch, arcdir;
    short cextra;
    DWORD mapper;                           /* SetMapperFlags: nur gemerkt */
    RECT  bounds;
    WORD  bflags;
    DWORD hook, hdata;
    WORD  hflags;
} dca[NDCA];
static struct dca *da(HDC h)
{
    struct dca *a = &dca[((WORD)h & 0xFF) >> 2];
    if (a->h != h) {
        fmemset(a, 0, sizeof(*a));
        a->h = h;
        a->poly = 1;                            /* ALTERNATE                 */
        a->relabs = 1;
        a->stretch = 1;                         /* BLACKONWHITE              */
        a->arcdir = 1;                          /* AD_COUNTERCLOCKWISE       */
    }
    return a;
}
/* SaveDC/RestoreDC (gdi.c) sichern diese Zustaende mit: Fuellart,
   RelAbs, StretchBlt-Art, Bogenrichtung, Zeichenabstand (6 Byte) */
void dca_get(HDC h, BYTE FAR *x)
{
    struct dca *a = da(h);
    x[0] = a->poly; x[1] = a->relabs; x[2] = a->stretch; x[3] = a->arcdir;
    *(short FAR *)(x + 4) = a->cextra;
}
void dca_set(HDC h, const BYTE FAR *x)
{
    struct dca *a = da(h);
    a->poly = x[0]; a->relabs = x[1]; a->stretch = x[2]; a->arcdir = x[3];
    a->cextra = *(const short FAR *)(x + 4);
}
DWORD API SetMapperFlags(HDC h, DWORD f)
{
    struct dca *a = da(h);
    DWORD o = a->mapper;
    a->mapper = f;
    return o;
}
static int gx_in;                               /* in eigenem Aufruf        */

/* ---- Metadateien: Aufzeichnen ------------------------------------------- */
#define NMFR  4
#define NMOB  64
#define NVOLL 48                                /* mal 64 KB je Bild        */
static struct mfr {
    HDC   h;                                /* Metadatei-DC, 0 = frei    */
    WORD  mem;                              /* Globaler Block (Saetze)   */
    DWORD len;                              /* belegte Worte (mit Kopf)  */
    WORD  maxrec;                           /* laengster Satz (Worte)    */
    WORD  nob;                              /* Objekte im Handle-Feld    */
    HGDIOBJ ob[NMOB];
    HGDIOBJ cur[3];                         /* gewaehlt: Stift, Pinsel, Schrift */
    char  file[80];                         /* Dateiname oder ""         */
    BYTE  emf;                              /* Win32: das DC fuehrt seinen
                                               Zustand mit (gx_path 4)   */
    WORD  wer;                              /* Win32: Programm           */
    WORD  voll[NVOLL], nvoll, vlen[NVOLL];  /* Win32: volle Bloecke      */
} mfr[NMFR];
extern BYTE gx_hook;                            /* gdi.c                  */

static struct mfr *mf_of(HDC h)
{
    short i;
    for (i = 0; i < NMFR; i++)
        if (mfr[i].h && mfr[i].h == h)
            return &mfr[i];
    return 0;
}
/* Stelle o in einem Block ueber 64 KB (Kacheln im Abstand 8) */
#define HP(sel, o) ((BYTE FAR *)MKFP((sel) + (WORD)((o) >> 16) * 8, (WORD)(o)))
/* n Byte zwischen zwei Bloecken, beide duerfen ueber 64 KB gross sein */
static void hcpy(WORD ds, DWORD d, WORD ss, DWORD s, DWORD n)
{
    while (n) {
        WORD k = n > 0x4000 ? 0x4000 : (WORD)n, r = 0 - (WORD)d;
        if (r && k > r) k = r;                  /* bis zum Kachelende     */
        r = 0 - (WORD)s;
        if (r && k > r) k = r;
        fmemcpy(HP(ds, d), HP(ss, s), k);
        d += k; s += k; n -= k;
    }
}
/* Satz anhaengen: Nummer fn, n Worte aus p (schon in Satzreihenfolge) */
static int mf_put(struct mfr *m, WORD fn, WORD n, const WORD FAR *p)
{
    WORD hd[3], i;
    DWORD need = m->len + 3 + n, sz = GlobalSize(m->mem);
    if (need * 2 > sz) {
        DWORD ns = need * 2 + (sz > 0xFFFFUL ? sz / 2 : 4096);
        if (m->emf && ns > 0xFFF0UL)            /* Win32: Bloecke         */
            ns = 0xFFF0UL;
        if (need * 2 > ns && m->emf && m->nvoll < NVOLL && (i = GlobalAlloc(0x0042, 4096)) != 0) {
            m->voll[m->nvoll] = m->mem;         /* naechster Block        */
            m->vlen[m->nvoll++] = (WORD)m->len;
            m->mem = i;
            m->len = 0;
            need = 3 + n;
            sz = 4096;
            ns = need * 2 + 4096 > 0xFFF0UL ? 0xFFF0UL : need * 2 + 4096;
        }
        if (need * 2 > ns)
            return 0;
        if (need * 2 > sz) {                    /* ueber 64 KB: anderer   */
            if ((i = GlobalReAlloc(m->mem, ns, 0x0002)) == 0)   /* Griff  */
                return 0;
            m->mem = i;
        }
    }
    i = SELOF(GlobalLock(m->mem));
    hd[0] = 3 + n;
    hd[1] = 0;
    hd[2] = fn;
    hcpy(i, m->len * 2, SELOF((void FAR *)hd), OFFOF((void FAR *)hd), 6);
    if (n)
        hcpy(i, m->len * 2 + 6, SELOF(p), OFFOF(p), (DWORD)n * 2);
    m->len = need;
    if (3 + n > m->maxrec)
        m->maxrec = 3 + n;
    return 1;
}
/* Grundpalette von Windows 3.1 (DEFAULT_PALETTE, 20 Eintraege) */
static const DWORD __far mf_defpal[20] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL, 0x800000UL, 0x800080UL,
    0x808000UL, 0xC0C0C0UL, 0xC0DCC0UL, 0xF0CAA6UL, 0xF0FBFFUL, 0xA4A0A0UL,
    0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL, 0xFF0000UL, 0xFF00FFUL,
    0xFFFF00UL, 0xFFFFFFUL
};
/* DIB einer Bitmap (BITMAPINFOHEADER, Farben, Bits) ab q; Rueckgabe
   Worte, 0 = Fehler; q = 0: nur Groesse */
static WORD mf_dib(HDC dc, HBITMAP bmp, WORD FAR *q)
{
    WORD bw[7], bpp, nc, row;
    DWORD sz;
    if (!bmp || GetObject(bmp, 14, (void FAR *)bw) < 14)
        return 0;
    bpp = (WORD)(BYTE)bw[4] * (WORD)(BYTE)(bw[4] >> 8);
    bpp = bpp <= 1 ? 1 : bpp <= 4 ? 4 : bpp <= 8 ? 8 : 24;
    nc = bpp <= 8 ? 1 << bpp : 0;
    row = (WORD)((((DWORD)bw[1] * bpp + 31) >> 5) << 2);
    sz = 40 + nc * 4 + (DWORD)row * bw[2];
    if (sz > 0xF000UL)
        return 0;
    if (q) {
        BYTE FAR *b = (BYTE FAR *)q;
        fmemset(b, 0, 40);
        b[0] = 40;
        *(WORD FAR *)(b + 4) = bw[1];
        *(WORD FAR *)(b + 8) = bw[2];
        b[12] = 1;
        b[14] = (BYTE)bpp;
        *(DWORD FAR *)(b + 20) = (DWORD)row * bw[2];
        if (GetDIBits(dc, bmp, 0, bw[2], b + 40 + nc * 4, b, 0) <= 0)
            return 0;
        *(DWORD FAR *)(b + 32) = 0;             /* biClrUsed wie Windows  */
    }
    return (WORD)((sz + 1) / 2);
}
static int mf_put(struct mfr *m, WORD fn, WORD n, const WORD FAR *p);
/* grosse Saetze: Musterpinsel (DIB), Palette, Region */
static int mf_big(struct mfr *m, WORD fn, HGDIOBJ o)
{
    WORD g, n = 0, i;
    WORD FAR *t;
    int ok = 0;
    if (fn == 0x00F7) {                         /* LOGPALETTE             */
        WORD c = 0;
        GetObject(o, 2, (void FAR *)&c);
        if (c > 256)
            return 0;
        n = 2 + 2 * c;
        if ((g = GlobalAlloc(0x0040, (DWORD)n * 2)) == 0)
            return 0;
        t = (WORD FAR *)GlobalLock(g);
        t[0] = 0x0300;
        t[1] = c;
        if (o == GetStockObject(15))
            for (i = 0; i < 20 && i < c; i++)
                *(DWORD FAR *)(t + 2 + 2 * i) = mf_defpal[i];
        else
            GetPaletteEntries(o, 0, c, t + 2);
    } else if (fn == 0x06FF) {                  /* Region in Baendern     */
        /* wie Windows: Streifen gleicher x-Werte von oben nach unten,
           je Streifen Zahl, y0, y1, x-Paare (verschmolzen), Zahl */
        static RECT __far rr[NCLIP];
        static short __far ys[2 * NCLIP], __far xs[2 * NCLIP];
        WORD nr = 0, ny = 0, nb = 0, mx = 0, k, j, nx, pb = 0;
        RECT q;
        while (nr < NCLIP && gdi_rgnrect(o, nr, &q)) {
            rr[nr++] = q;
            for (k = 0; k < 2; k++) {
                short y = k ? q.bottom : q.top;
                for (j = 0; j < ny && ys[j] < y; j++)
                    ;
                if (j < ny && ys[j] == y)
                    continue;
                for (i = ny; i > j; i--)
                    ys[i] = ys[i - 1];
                ys[j] = y;
                ny++;
            }
        }
        if ((g = GlobalAlloc(0x0040, (DWORD)(11 + ny * (4 + 2 * NCLIP)) * 2)) == 0)
            return 0;
        t = (WORD FAR *)GlobalLock(g);
        n = 11;
        for (k = 0; k + 1 < ny; k++) {
            nx = 0;
            for (j = 0; j < nr; j++) {          /* Stuecke dieses Streifens */
                short l = rr[j].left, r = rr[j].right, e;
                if (rr[j].top > ys[k] || rr[j].bottom < ys[k + 1] || l >= r)
                    continue;
                for (e = 0; e < (short)nx && xs[e] < l; e += 2)
                    ;
                for (i = nx; i > (WORD)e; i--)
                    xs[i + 1] = xs[i - 1];
                xs[e] = l;
                xs[e + 1] = r;
                nx += 2;
            }
            for (i = 2, j = 0; i < nx; i += 2)  /* verschmelzen           */
                if (xs[i] <= xs[j + 1]) {
                    if (xs[i + 1] > xs[j + 1])
                        xs[j + 1] = xs[i + 1];
                } else {
                    j += 2;
                    xs[j] = xs[i];
                    xs[j + 1] = xs[i + 1];
                }
            if (nx)
                nx = j + 2;
            if (!nx)
                continue;
            if (nb && t[pb] == nx && t[pb + 2] == (WORD)ys[k]) {
                for (i = 0; i < nx && t[pb + 3 + i] == (WORD)xs[i]; i++)
                    ;
                if (i == nx) {                  /* wie der vorige: laenger */
                    t[pb + 2] = ys[k + 1];
                    continue;
                }
            }
            pb = n;
            t[n++] = nx;
            t[n++] = ys[k];
            t[n++] = ys[k + 1];
            for (i = 0; i < nx; i++)
                t[n++] = xs[i];
            t[n++] = nx;
            nb++;
            if (nx > mx)
                mx = nx;
        }
        t[1] = 6;
        t[4] = n * 2 + 2;
        t[5] = nb;
        t[6] = mx;
        if (nb) {
            t[7] = 0x7FFF; t[9] = 0x8000;
            for (k = 11; k < n; k += 4 + t[k]) {
                if ((short)t[k + 3] < (short)t[7]) t[7] = t[k + 3];
                if ((short)t[k + 2 + t[k]] > (short)t[9]) t[9] = t[k + 2 + t[k]];
            }
            t[8] = t[12];
            t[10] = t[pb + 2];
        }
    } else {                                    /* Musterpinsel -> DIB    */
        static DWORD __far px[64];
        WORD bw[4], y, x;
        BYTE FAR *b;
        int k = gdi_patbits(o, px);
        GetObject(o, 8, (void FAR *)bw);
        if (!k)
            return 0;
        n = 2 + 20 + (k == 2 ? 4 + 16 : 96);
        if ((g = GlobalAlloc(0x0040, (DWORD)n * 2)) == 0)
            return 0;
        t = (WORD FAR *)GlobalLock(g);
        t[0] = bw[0];
        t[1] = 0;
        b = (BYTE FAR *)(t + 2);
        b[0] = 40; b[4] = 8; b[8] = 8; b[12] = 1;
        b[14] = k == 2 ? 1 : 24;
        b[20] = k == 2 ? 32 : 192;
        if (k == 2) {                           /* 1 Bit: schwarz/weiss   */
            b[44] = b[45] = b[46] = 0xFF;
            for (y = 0; y < 8; y++)
                for (x = 0; x < 8; x++)
                    if (px[(7 - y) * 8 + x])
                        b[48 + y * 4 + (x >> 3)] |= 0x80 >> (x & 7);
        } else
            for (y = 0; y < 8; y++)
                for (x = 0; x < 8; x++) {
                    DWORD c = px[(7 - y) * 8 + x];
                    BYTE FAR *d = b + 40 + y * 24 + x * 3;
                    d[0] = (BYTE)(c >> 16); d[1] = (BYTE)(c >> 8); d[2] = (BYTE)c;
                }
    }
    ok = mf_put(m, fn, n, t);
    GlobalFree(g);
    return ok;
}
/* Objekt ins Handle-Feld der Metadatei (Create...-Satz) -> Platz, -1 */
static short mf_obj(struct mfr *m, HGDIOBJ o)
{
    static WORD b[32];
    short i, f = -1;
    WORD ty = o == GetStockObject(15) ? 4 : IsGDIObject(o), fn, n;
    for (i = 0; i < (short)m->nob; i++)
        if (m->ob[i] == o)
            return i;
        else if (!m->ob[i] && f < 0)
            f = i;
    switch (ty) {
    case 1:                                     /* LOGPEN: 5 Worte        */
        GetObject(o, 10, (void FAR *)b);
        fn = 0x02FA; n = 5;
        break;
    case 2:                                     /* LOGBRUSH: 4 Worte      */
        GetObject(o, 8, (void FAR *)b);
        fn = 0x02FC; n = 4;
        if (b[0] == 3 || b[0] == 5)             /* Muster: DIB-Satz       */
            fn = 0x0142;
        break;
    case 3:                                     /* LOGFONT bis zum Namen  */
        GetObject(o, 50, (void FAR *)b);
        fn = 0x02FB;
        n = (fstrlen((LPCSTR)b + 18) + 21) / 2;
        if (n > 25)
            n = 25;
        for (i = 18 + fstrlen((LPCSTR)b + 18); i < 50; i++)
            ((BYTE *)b)[i] = 0;
        break;
    case 4:                                     /* Palette                */
        fn = 0x00F7;
        n = 0;
        break;
    case 6:                                     /* Region                 */
        fn = 0x06FF;
        n = 0;
        break;
    default:
        return -1;
    }
    if (f < 0) {
        if (m->nob >= NMOB)
            return -1;
        f = m->nob++;
    }
    if (fn == 0x0142 || fn == 0x00F7 || fn == 0x06FF) {
        if (!mf_big(m, fn, o))
            return -1;
    } else if (!mf_put(m, fn, n, (const WORD FAR *)b))
        return -1;
    m->ob[f] = o;
    return f;
}
static short pa_rec(HDC h, WORD fn, WORD n, const short FAR *p);

/* ---- Pfade von Win32-Programmen -------------------------------------------
   Hier wird nur mitgeschrieben, was ins DC gezeichnet wuerde: Satz = Nummer
   (wie in Metadateien), Zahl der Worte, Werte in Geraetepunkten. W32GDI.DLL
   (win32/gdi/gdipath.c) holt die Saetze ab und baut den Pfad daraus */
#define NPR 4
BOOL API LPtoDP(HDC h, POINT FAR *p, short n);
static struct prec { HDC h; WORD mem, len, wer; } pr[NPR];
int dc_pathtext(HDC h, short x, short y, LPCSTR s, WORD n, const short FAR *dx, WORD FAR *o);
static struct prec *pr_of(HDC h)
{
    short i;
    for (i = 0; i < NPR; i++)
        if (pr[i].mem && pr[i].h == h)
            return &pr[i];
    return 0;
}
/* Platz fuer einen Satz mit n Worten */
static WORD FAR *pr_neu(struct prec *a, WORD fn, WORD n)
{
    DWORD sz = GlobalSize(a->mem), b = ((DWORD)a->len + 2 + n) * 2;
    WORD FAR *w;
    if (b > sz && (b > 0xFFF0UL || !GlobalReAlloc(a->mem, b + 2048 > 0xFFF0UL ? 0xFFF0UL : b + 2048, 0x0002)))
        return 0;
    w = (WORD FAR *)GlobalLock(a->mem) + a->len;
    w[0] = fn;
    w[1] = n;
    a->len += 2 + n;
    return w + 2;
}
static short pr_rec(HDC h, WORD fn, WORD n, const short FAR *p)
{
    struct prec *a = pr_of(h);
    WORD FAR *w;
    WORD k = 0;
    DWORD c;
    if (!a)
        return 0;
    switch (fn) {
    case 0x0214: k = 1; break;
    case 0x0213: k = 2; break;                  /* bisherige Stelle, neue  */
    case 0x0324: case 0x0325: k = n; break;
    case 0x041B: case 0x0418: k = 2; break;
    case 0x061C: k = 3; break;                  /* dazu l + w, t + h       */
    case 0x0817: case 0x0830: case 0x081A: k = 4; break;
    }
    if (!k)
        return 0;
    if ((w = pr_neu(a, fn, k * 2)) != 0) {
        if (fn == 0x0213) {
            c = GetCurrentPosition(h);
            w[0] = LOWORD(c); w[1] = HIWORD(c);
            w[2] = p[0]; w[3] = p[1];
        } else
            fmemcpy(w, p, k * 4);
        if (fn == 0x061C) {
            w[4] += w[0]; w[5] += w[1];
        }
        LPtoDP(h, (POINT FAR *)w, k);
    }
    if (fn == 0x0213) {
        gx_in = 1;
        MoveTo(h, p[0], p[1]);
        gx_in = 0;
    }
    return fn != 0x0214;                        /* MoveTo gilt auch im DC  */
}
/* W32Path (w32w95.c): op 1 anfangen (*n = Programm), 0 aufhoeren, 2 abholen
   -> Block, *n Worte; 3 Programm *n ist zu Ende.
   Metadatei-DC (win32/gdi/gdiemf.c): 4 wird Win32-DC, 5 naechsten Block
   abholen -> Block (Aufrufer gibt ihn frei), *n Worte; 6 zu Ende;
   7 Satz 0EEEh mit *n Worten anhaengen, 8 Stelle setzen ohne Satz */
static struct mfr *mf_of(HDC h);
static WORD mf_aus(HDC h, WORD op, WORD FAR *n);
WORD gx_path(HDC h, WORD op, WORD FAR *n)
{
    struct prec *a = pr_of(h);
    short i;
    if (op > 3)
        return mf_aus(h, op, n);
    if (op == 3) {
        mf_aus(0, 3, n);
        for (i = 0; i < NPR; i++)
            if (pr[i].mem && pr[i].wer == *n) {
                GlobalFree(pr[i].mem);
                pr[i].mem = 0;
                gx_hook--;
            }
        return 0;
    }
    if (op == 1) {
        for (i = 0; !a && i < NPR; i++)
            if (!pr[i].mem) {
                a = &pr[i];
                if ((a->mem = GlobalAlloc(0x0042, 2048)) == 0)
                    return 0;
                a->h = h;
                a->wer = *n;
                gx_hook++;
            }
        if (a)
            a->len = 0;
        return a != 0;
    }
    if (!a)
        return 0;
    *n = a->len;
    a->len = 0;
    if (op == 2)
        return a->mem;
    GlobalFree(a->mem);
    a->mem = 0;
    gx_hook--;
    return 1;
}
static HGDIOBJ gx_sel;
HGDIOBJ gx_lastsel(void) { return gx_sel; }

int gx_rec(HDC h, WORD fn, WORD n, const short FAR *p)
{
    struct mfr *m;
    WORD w[8];
    short i;
    if (gx_in)
        return 0;
    if (pr_rec(h, fn, n, p) || pa_rec(h, fn, n, p))
        return 1;
    if ((m = mf_of(h)) == 0)
        return 0;
    gx_in = 1;
    switch (fn) {
    case 0x012D:                                /* SelectObject: Rueckgabe
                                                   das vorige Objekt der
                                                   Art (R_MF), s. gx_lastsel */
        i = IsGDIObject(p[0]);
        gx_sel = 1;
        if (i >= 1 && i <= 3) {
            gx_sel = m->cur[i - 1];
            m->cur[i - 1] = p[0];
        }
        for (i = 0; m->emf && i < 17; i++)      /* EMF: feste Objekte     */
            if (GetStockObject(i) == p[0]) {
                static WORD so[6] = { 37, 0, 12, 0, 0, 0x8000 };        /* EMR_SELECTOBJECT */
                so[4] = i;
                mf_put(m, 0x0EEE, 6, (const WORD FAR *)so);
                gx_in = 0;
                return 1;
            }
        i = mf_obj(m, p[0]);
        if (i >= 0) {
            w[0] = i;
            mf_put(m, 0x012D, 1, (const WORD FAR *)w);
        }
        break;
    case 0x0201: case 0x0209:                   /* Farben: lo, hi         */
        mf_put(m, fn, 2, (const WORD FAR *)p);
        break;
    case 0x061D:                                /* PatBlt: rop, h, w, y, x */
        w[0] = p[4]; w[1] = p[5]; w[2] = p[3]; w[3] = p[2]; w[4] = p[1]; w[5] = p[0];
        mf_put(m, fn, 6, (const WORD FAR *)w);
        break;
    case 0x041F:                                /* SetPixel: Farbe, y, x  */
        w[0] = p[2]; w[1] = p[3]; w[2] = p[1]; w[3] = p[0];
        mf_put(m, fn, 4, (const WORD FAR *)w);
        break;
    case 0x0324: case 0x0325: {                 /* Polygon/Polyline       */
        WORD FAR *t;
        WORD k = (WORD)n * 2 + 1, g;
        if ((g = GlobalAlloc(0, (DWORD)k * 2)) == 0)
            break;
        t = (WORD FAR *)GlobalLock(g);
        t[0] = n;
        fmemcpy(t + 1, p, n * 4);
        mf_put(m, fn, k, t);
        GlobalFree(g);
        break;
    }
    case 0x0548:                                /* ExtFloodFill: Art, Farbe,
                                                   y, x (R_GD2 Meta.Fuell) */
        w[0] = p[4]; w[1] = p[2]; w[2] = p[3]; w[3] = p[1]; w[4] = p[0];
        mf_put(m, fn, 5, (const WORD FAR *)w);
        break;
    default:                                    /* nur Worte: umgekehrt   */
        for (i = 0; i < (short)n && i < 8; i++)
            w[i] = p[n - 1 - i];
        mf_put(m, fn, n, (const WORD FAR *)w);
    }
    if (m->emf) {                               /* Zustand mitfuehren     */
        if (fn == 0x0213)
            MoveTo(h, p[0], p[1]);
        gx_in = 0;
        return 1;
    }
    gx_in = 0;
    return 2;                                   /* Metadatei: nicht malen */
}
int gx_text(HDC h, short x, short y, WORD opt, const RECT FAR *r, LPCSTR s, WORD n, const short FAR *dx)
{
    struct mfr *m;
    WORD FAR *t;
    WORD k, g, o;
    struct prec *a;
    if (!gx_in && (a = pr_of(h)) != 0 && n && s) {
        if (n > 256)
            n = 256;
        o = a->len;
        k = 44 + n + (n + 1) / 2;
        if ((t = pr_neu(a, 0x0A32, k)) != 0) {
            t[k - 1] = 0;
            fmemcpy(t + 44 + n, s, n);
            if (!dc_pathtext(h, x, y, s, n, dx, t))
                a->len = o;                     /* Rasterschrift: nichts   */
        }
        return 1;
    }
    if (gx_in || (m = mf_of(h)) == 0)
        return 0;
    k = 4 + ((opt & 6) && r ? 4 : 0) + (n + 1) / 2 + (dx ? n : 0);
    if ((g = GlobalAlloc(0x0040, (DWORD)k * 2)) == 0)
        return 0;
    t = (WORD FAR *)GlobalLock(g);
    t[0] = y; t[1] = x; t[2] = n; t[3] = opt;
    o = 4;
    if ((opt & 6) && r) {
        fmemcpy(t + 4, r, 8);
        o = 8;
    } else
        t[3] = opt & ~6;
    fmemcpy(t + o, s, n);
    o += (n + 1) / 2;
    if (dx)
        fmemcpy(t + o, dx, n * 2);
    gx_in = 1;
    mf_put(m, 0x0A32, k, t);
    gx_in = 0;
    GlobalFree(g);
    return 1;
}

/* Escape auf einem Metadatei-DC (print.c): wie Windows als Satz
   META_ESCAPE (Nummer, Laenge, Daten) - Access legt mit MFCOMMENT (15)
   Angaben zu den Berichtsteilen in seine Metadateien und liest sie beim
   Abspielen wieder; ohne den Satz lagen alle Zeilen am Seitenkopf. -1 =
   kein Metadatei-DC */
short gx_escape(HDC h, short e, short n, LPCSTR in)
{
    struct mfr *m;
    WORD FAR *t;
    WORD k, g;
    if (gx_in || (m = mf_of(h)) == 0)
        return -1;
    if (n < 0 || n > 0x7FF0 || (n && !in))
        return 0;
    k = 2 + (n + 1) / 2;
    if ((g = GlobalAlloc(0x0040, (DWORD)k * 2)) == 0)
        return 0;
    t = (WORD FAR *)GlobalLock(g);
    t[0] = e;
    t[1] = n;
    if (n)
        fmemcpy(t + 2, in, n);
    gx_in = 1;
    k = mf_put(m, 0x0626, k, t);
    gx_in = 0;
    GlobalFree(g);
    return k ? 1 : 0;
}

/* ---- Metadatei-DC: weitere Saetze (gdi.c ruft sie fuer GXMF-DCs) ---- */
int gx_ismf(HDC h) { return mf_of(h) != 0; }
/* Metadatei-DC eines Win32-Programms: antwortet wie der Bildschirm */
int gx_isemf(HDC h) { struct mfr *m = mf_of(h); return m && m->emf; }

/* Satz aus n Worten in einem Hilfsblock: Block anlegen -> Zeiger */
static WORD mf_tg;
static WORD FAR *mf_tmp(WORD n)
{
    if ((mf_tg = GlobalAlloc(0x0040, (DWORD)(n ? n : 1) * 2)) == 0)
        return 0;
    return (WORD FAR *)GlobalLock(mf_tg);
}
static int mf_tput(struct mfr *m, WORD fn, WORD n, WORD FAR *t)
{
    int r;
    gx_in = 1;
    r = mf_put(m, fn, n, t);
    gx_in = 0;
    GlobalFree(mf_tg);
    return r;
}

/* DeleteObject: in jeder offenen Metadatei, die das Objekt kennt, ein
   Satz DELETEOBJECT (01F0) und der Platz wird frei; feste Objekte nicht */
int gx_delobj(HGDIOBJ o)
{
    short i, j;
    WORD w;
    for (i = 0; i < 18; i++)
        if (o == GetStockObject(i))
            return 0;
    for (i = 0; i < NMFR; i++)
        if (mfr[i].h)
            for (j = 0; j < (short)mfr[i].nob; j++)
                if (mfr[i].ob[j] == o) {
                    w = j;
                    gx_in = 1;
                    mf_put(&mfr[i], 0x01F0, 1, (const WORD FAR *)&w);
                    gx_in = 0;
                    mfr[i].ob[j] = 0;
                }
    return 0;
}

/* Objekt-Saetze: FillRgn (0228: Region, Pinsel), PaintRgn (012B),
   InvertRgn (012A), SelectClipRgn (012D mit der Region), SelectPalette
   (0234); FrameRgn kennt Windows 3.1 in Metadateien nicht */
int gx_rgnop(HDC h, WORD fn, WORD rgn, HBRUSH b)
{
    struct mfr *m = mf_of(h);
    WORD w[2];
    short i, k;
    if (!m || gx_in)
        return 0;
    if (!rgn) {
        if (m->emf) {                           /* Beschneidung aufheben  */
            w[0] = 0xFFFF;
            mf_put(m, 0x012C, 1, (const WORD FAR *)w);
        }
        return fn == 0x012D;
    }
    if ((i = mf_obj(m, rgn)) < 0)
        return 0;
    w[0] = i;
    if (fn == 0x0228) {
        if ((k = mf_obj(m, b)) < 0)
            return 0;
        w[1] = k;
    }
    gx_in = 1;
    mf_put(m, fn, fn == 0x0228 ? 2 : 1, (const WORD FAR *)w);
    gx_in = 0;
    if (fn == 0x012D)                           /* Beschneidung: Windows
                                                   vergisst die Region
                                                   (kein DeleteObject-Satz) */
        m->ob[i] = 0xFFFF;
    return 1;
}

/* PolyPolygon (0538): Zahl der Ringe, Punkte je Ring, alle Punkte */
int gx_polypoly(HDC h, const POINT FAR *p, const short FAR *c, short n)
{
    struct mfr *m = mf_of(h);
    WORD FAR *t;
    WORD k = 0, i;
    if (!m || n <= 0)
        return 0;
    for (i = 0; i < (WORD)n; i++)
        k += c[i];
    if (k > 8000 || (t = mf_tmp(1 + n + 2 * k)) == 0)
        return 0;
    t[0] = n;
    fmemcpy(t + 1, c, n * 2);
    fmemcpy(t + 1 + n, p, k * 4);
    return mf_tput(m, 0x0538, 1 + n + 2 * k, t);
}

/* TextOut (0521): Laenge, Text (auf Worte), y, x */
int gx_textout(HDC h, short x, short y, LPCSTR s, short n)
{
    struct mfr *m = mf_of(h);
    WORD FAR *t;
    WORD k;
    if (!m || n < 0)
        return 0;
    k = 3 + (n + 1) / 2;
    if ((t = mf_tmp(k)) == 0)
        return 0;
    t[0] = n;
    fmemcpy(t + 1, s, n);
    t[k - 2] = y;
    t[k - 1] = x;
    return mf_tput(m, 0x0521, k, t);
}

/* BitBlt/StretchBlt: DIBBITBLT (0940) bzw. DIBSTRETCHBLT (0B41) mit der
   ganzen Quellbitmap als DIB; ohne Quelle nur die Werte (0940: ein Wort
   mehr, Windows 3.1) */
int gx_blt(HDC hd, short x, short y, short w, short hh, HDC hs, short sx, short sy,
           short sw, short sh, DWORD rop, int st)
{
    struct mfr *m = mf_of(hd);
    HBITMAP b = hs ? dc_bitmap(hs) : 0;
    WORD FAR *t;
    WORD nd = b ? mf_dib(hs, b, 0) : 0, k, i = 0;
    if (!m)
        return 0;
    k = (st ? 10 : (b ? 8 : 9)) + nd;
    if ((t = mf_tmp(k)) == 0)
        return 0;
    t[i++] = (WORD)rop;
    t[i++] = (WORD)(rop >> 16);
    if (st) {
        t[i++] = sh;
        t[i++] = sw;
    }
    t[i++] = sy;
    t[i++] = sx;
    if (!st && !b)
        t[i++] = 0;
    t[i++] = hh;
    t[i++] = w;
    t[i++] = y;
    t[i++] = x;
    if (nd && !mf_dib(hs, b, t + i)) {
        GlobalFree(mf_tg);
        return 0;
    }
    return mf_tput(m, st ? 0x0B41 : 0x0940, k, t);
}

HDC API CreateMetaFile(LPCSTR name)
{
    short i;
    HDC h;
    for (i = 0; i < NMFR && mfr[i].h; i++)
        ;
    if (i == NMFR || (h = CreateCompatibleDC(0)) == 0)
        return 0;
    fmemset(&mfr[i], 0, sizeof(mfr[i]));
    if ((mfr[i].mem = GlobalAlloc(0x0042, 4096)) == 0) {
        DeleteDC(h);
        return 0;
    }
    mfr[i].h = h;
    mfr[i].len = 9;                             /* Kopf                   */
    mfr[i].cur[0] = GetStockObject(7);          /* BLACK_PEN              */
    mfr[i].cur[1] = GetStockObject(0);          /* WHITE_BRUSH            */
    mfr[i].cur[2] = GetStockObject(13);         /* SYSTEM_FONT            */
    dc_mfmark(h, 1);                            /* zeichnet nicht         */
    if (name)
        fstrncpy(mfr[i].file, name, sizeof(mfr[i].file));
    gx_hook++;
    return h;
}
static WORD mf_aus(HDC h, WORD op, WORD FAR *n)
{
    struct mfr *m = mf_of(h);
    WORD i, r;
    if (op == 3) {                              /* Programmende           */
        for (i = 0; i < NMFR; i++)
            if (mfr[i].h && mfr[i].emf && mfr[i].wer == *n)
                mf_aus(mfr[i].h, 6, n);
        return 0;
    }
    if (!m)
        return 0;
    switch (op) {
    case 4:
        m->emf = 1;
        m->wer = *n;
        m->len = 0;
        dc_mfmark(h, 0);
        return 1;
    case 5:
        if (m->nvoll) {
            r = m->voll[0];
            *n = m->vlen[0];
            m->nvoll--;
            for (i = 0; i < m->nvoll; i++) {
                m->voll[i] = m->voll[i + 1];
                m->vlen[i] = m->vlen[i + 1];
            }
            return r;
        }
        r = m->mem;
        *n = (WORD)m->len;
        m->mem = 0;
        return r;
    case 6:
        for (i = 0; i < m->nvoll; i++)
            GlobalFree(m->voll[i]);
        if (m->mem)
            GlobalFree(m->mem);
        m->h = 0;
        gx_hook--;
        DeleteDC(h);
        return 1;
    case 7:                                     /* *n = Worte, dahinter   */
        return mf_put(m, 0x0EEE, *n, n + 1);
    case 8:                                     /* Stelle ohne Satz        */
        gx_in = 1;
        MoveTo(h, n[0], n[1]);
        gx_in = 0;
        return 1;
    }
    return 0;
}
WORD API CloseMetaFile(HDC h)
{
    struct mfr *m = mf_of(h);
    WORD FAR *w;
    WORD r;
    if (!m)
        return 0;
    mf_put(m, 0, 0, 0);                         /* Ende                   */
    w = (WORD FAR *)GlobalLock(m->mem);
    w[0] = 1; w[1] = 9; w[2] = 0x0300;
    w[3] = LOWORD(m->len); w[4] = HIWORD(m->len);
    w[5] = m->nob;
    w[6] = m->maxrec; w[7] = 0;
    w[8] = 0;
    r = m->mem;
    if (m->file[0]) {                           /* Datei-Metadatei        */
        WORD f = _lcreat(m->file, 0);
        if (f != 0xFFFF) {
            _hwrite(f, w, m->len * 2);
            f_shut(f);
        }
    }
    if (m->file[0])
        w[0] = 2;                               /* Handle: Datei-Metadatei */
    m->h = 0;
    gx_hook--;
    dc_mfmark(h, 0);
    DeleteDC(h);
    return r;
}
/* Datei lesen (Kopf von Aldus "placeable" uebergehen) */
WORD API GetMetaFile(LPCSTR name)
{
    WORD f = _lopen(name, 0), g = 0;
    DWORD sz, key = 0, off = 0;
    if (f == 0xFFFF)
        return 0;
    sz = _llseek(f, 0, 2);
    _llseek(f, 0, 0);
    _hread(f, (void FAR *)&key, 4);
    if (key == 0x9AC6CDD7UL)
        off = 22;
    if (sz > off && sz - off <= 0x1000000UL && (g = GlobalAlloc(0x0042, sz - off)) != 0) {
        _llseek(f, off, 0);
        _hread(f, (void FAR *)GlobalLock(g), sz - off);
        ((WORD FAR *)GlobalLock(g))[0] = 2;     /* Datei-Metadatei         */
    }
    f_shut(f);
    return g;
}
/* Kopie im Speicher (Art 1) oder als Datei (Handle Art 2) */
WORD API CopyMetaFile(WORD mf, LPCSTR name)
{
    DWORD n = GlobalSize(mf);
    WORD c, FAR *w;
    if (!n || (c = GlobalAlloc(0x0042, n)) == 0)
        return 0;
    w = (WORD FAR *)GlobalLock(c);
    hcpy(SELOF(w), 0, SELOF(GlobalLock(mf)), 0, n);
    if (w[0] == 2 && !name)                     /* aus Datei-Metadatei:   */
        *(DWORD FAR *)(w + 3) += 3;             /* Windows 3.1 zaehlt 3
                                                   Worte mehr (R_MF)      */
    w[0] = 1;
    if (name) {
        WORD f = _lcreat(name, 0);
        if (f == 0xFFFF) {
            GlobalFree(c);
            return 0;
        }
        _hwrite(f, w, n < (DWORD)*(DWORD FAR *)(w + 3) * 2 ? n : (DWORD)*(DWORD FAR *)(w + 3) * 2);
        f_shut(f);
        w[0] = 2;
    }
    return c;
}
BOOL API IsValidMetaFile(WORD mf)
{
    WORD FAR *w;
    if (!mf || !GlobalSize(mf))
        return 0;
    w = (WORD FAR *)GlobalLock(mf);
    return w && (w[0] == 1 || w[0] == 2) && w[1] == 9 && (w[2] == 0x0300 || w[2] == 0x0100);
}

/* ---- Metadateien: Abspielen ---------------------------------------------- */
BOOL  API FloodFill(HDC h, short x, short y, DWORD c);
BOOL  API ExtFloodFill(HDC h, short x, short y, DWORD c, WORD type);
BOOL  API Arc(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2);
BOOL  API Pie(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2);
BOOL  API Chord(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2);
static WORD arc_pts(short l, short t, short r, short b, short x1, short y1,
                    short x2, short y2, POINT FAR *o);
BOOL  API RoundRect(HDC h, short l, short t, short r, short b, short w, short hh);
BOOL  API PolyPolygon(HDC h, POINT FAR *p, short FAR *c, short n);
BOOL  API FrameRgn(HDC h, WORD rgn, HBRUSH br, short w, short hh);
DWORD API ScaleWindowExt(HDC h, short xn, short xd, short yn, short yd);
short API SetPolyFillMode(HDC h, short m);
short API SetRelAbs(HDC h, short m);
short API SetStretchBltMode(HDC h, short m);
short API SetTextCharacterExtra(HDC h, short x);

static void ob_put(WORD FAR *tab, WORD n, WORD o)
{
    WORD i;
    for (i = 0; i < n; i++)
        if (!tab[i]) {
            tab[i] = o;
            return;
        }
    if (o)
        DeleteObject(o);                        /* kein Platz: weg        */
}
/* DIB im Satz ab q: BITMAPINFO und die Bits dahinter; use 1 = Palettennummern
   (Worte) statt Farben, 2 = keine Tabelle */
static const BYTE FAR *dib_bits(const BYTE FAR *bi, WORD use)
{
    DWORD hs = *(const DWORD FAR *)bi, nc = *(const DWORD FAR *)(bi + 32);
    WORD bc = *(const WORD FAR *)(bi + 14);
    if (hs == 12) {                             /* BITMAPCOREHEADER       */
        bc = *(const WORD FAR *)(bi + 10);
        return bi + 12 + (bc > 8 || use == 2 ? 0 : (use ? 2U : 3U) << bc);
    }
    if (!nc && bc <= 8)
        nc = 1U << bc;
    return bi + (WORD)hs + (use == 2 ? 0 : (WORD)nc * (use ? 2 : 4));
}
void API PlayMetaFileRecord(HDC h, WORD FAR *tab, const WORD FAR *mr, WORD nh)
{
    WORD fn = mr[2];
    const short FAR *p = (const short FAR *)(mr + 3);
    DWORD rsz = *(const DWORD FAR *)mr;
    switch (fn) {
    case 0x0201: SetBkColor(h, *(const DWORD FAR *)p); break;
    case 0x0102: SetBkMode(h, p[0]); break;
    case 0x0103: SetMapMode(h, p[0]); break;
    case 0x0104: SetROP2(h, p[0]); break;
    case 0x0105: SetRelAbs(h, p[0]); break;
    case 0x0106: SetPolyFillMode(h, p[0]); break;
    case 0x0107: SetStretchBltMode(h, p[0]); break;
    case 0x0108: SetTextCharacterExtra(h, p[0]); break;
    case 0x0209: SetTextColor(h, *(const DWORD FAR *)p); break;
    case 0x020A: SetTextJustification(h, p[1], p[0]); break;
    case 0x020B: SetWindowOrg(h, p[1], p[0]); break;
    case 0x020C: SetWindowExt(h, p[1], p[0]); break;
    case 0x020D: SetViewportOrg(h, p[1], p[0]); break;
    case 0x020E: SetViewportExt(h, p[1], p[0]); break;
    case 0x020F: OffsetWindowOrg(h, p[1], p[0]); break;
    case 0x0410: ScaleWindowExt(h, p[3], p[2], p[1], p[0]); break;
    case 0x0211: OffsetViewportOrg(h, p[1], p[0]); break;
    case 0x0412: ScaleViewportExt(h, p[3], p[2], p[1], p[0]); break;
    case 0x0213: LineTo(h, p[1], p[0]); break;
    case 0x0214: MoveTo(h, p[1], p[0]); break;
    case 0x0415: ExcludeClipRect(h, p[3], p[2], p[1], p[0]); break;
    case 0x0416: IntersectClipRect(h, p[3], p[2], p[1], p[0]); break;
    case 0x0817: Arc(h, p[7], p[6], p[5], p[4], p[3], p[2], p[1], p[0]); break;
    case 0x0418: Ellipse(h, p[3], p[2], p[1], p[0]); break;
    case 0x0419: FloodFill(h, p[3], p[2], *(const DWORD FAR *)p); break;
    case 0x0548: ExtFloodFill(h, p[4], p[3], *(const DWORD FAR *)(p + 1), p[0]); break;
    case 0x081A: Pie(h, p[7], p[6], p[5], p[4], p[3], p[2], p[1], p[0]); break;
    case 0x0830: Chord(h, p[7], p[6], p[5], p[4], p[3], p[2], p[1], p[0]); break;
    case 0x041B: Rectangle(h, p[3], p[2], p[1], p[0]); break;
    case 0x061C: RoundRect(h, p[5], p[4], p[3], p[2], p[1], p[0]); break;
    case 0x061D: PatBlt(h, p[5], p[4], p[3], p[2], *(const DWORD FAR *)p); break;
    case 0x001E: SaveDC(h); break;
    case 0x0127: RestoreDC(h, p[0]); break;
    case 0x041F: SetPixel(h, p[3], p[2], *(const DWORD FAR *)p); break;
    case 0x0220: OffsetClipRgn(h, p[1], p[0]); break;
    case 0x0521: {                              /* TextOut                */
        WORD n = p[0];
        TextOut(h, p[2 + (n + 1) / 2], p[1 + (n + 1) / 2], (LPCSTR)(p + 1), n);
        break;
    }
    case 0x0A32: {                              /* ExtTextOut             */
        WORD n = p[2], o = 4, opt = p[3];
        RECT FAR *r = 0;
        short FAR *dx = 0;
        if (opt & 6) {
            r = (RECT FAR *)(p + 4);
            o = 8;
        }
        if (rsz >= 3 + o + (n + 1) / 2 + n)
            dx = (short FAR *)(p + o + (n + 1) / 2);
        ExtTextOut(h, p[1], p[0], opt, r, (LPCSTR)(p + o), n, dx);
        break;
    }
    case 0x0324: Polygon(h, (POINT FAR *)(p + 1), p[0]); break;
    case 0x0325: Polyline(h, (POINT FAR *)(p + 1), p[0]); break;
    case 0x0538: {                              /* PolyPolygon            */
        WORD n = p[0];
        PolyPolygon(h, (POINT FAR *)(p + 1 + n), (short FAR *)(p + 1), n);
        break;
    }
    case 0x0228: if (p[0] < (short)nh && p[1] < (short)nh) FillRgn(h, tab[p[0]], tab[p[1]]); break;
    case 0x0429: if (p[0] < (short)nh && p[1] < (short)nh) FrameRgn(h, tab[p[0]], tab[p[1]], p[3], p[2]); break;
    case 0x012A: if (p[0] < (short)nh) InvertRgn(h, tab[p[0]]); break;
    case 0x012B: if (p[0] < (short)nh) PaintRgn(h, tab[p[0]]); break;
    case 0x012C: SelectClipRgn(h, p[0] < (short)nh ? tab[p[0]] : 0); break;
    case 0x012D:                                /* Region = Beschneidung  */
        if (p[0] < (short)nh && tab[p[0]]) {
            if (IsGDIObject(tab[p[0]]) == 6)
                SelectClipRgn(h, tab[p[0]]);
            else if (IsGDIObject(tab[p[0]]) == 4)
                SelectPalette(h, tab[p[0]], 0);
            else
                SelectObject(h, tab[p[0]]);
        }
        break;
    case 0x012E: SetTextAlign(h, p[0]); break;
    case 0x0234: if (p[0] < (short)nh && tab[p[0]]) SelectPalette(h, tab[p[0]], 0); break;
    case 0x0035: RealizePalette(h); break;
    case 0x0626:                                /* Escape (nicht MFCOMMENT) */
        if (p[0] != 15)
            Escape(h, p[0], p[1], (LPCSTR)(p + 2), 0);
        break;
    case 0x01F0:                                /* DeleteObject           */
        if (p[0] < (short)nh && tab[p[0]]) {
            DeleteObject(tab[p[0]]);
            tab[p[0]] = 0;
        }
        break;
    case 0x02FA: ob_put(tab, nh, CreatePenIndirect((void FAR *)p)); break;
    case 0x02FC: ob_put(tab, nh, CreateBrushIndirect((void FAR *)p)); break;
    case 0x02FB: ob_put(tab, nh, CreateFontIndirect((const void FAR *)p)); break;
    case 0x00F7: ob_put(tab, nh, CreatePalette((const void FAR *)p)); break;
    case 0x0142: {                              /* DIB-Musterpinsel       */
        WORD g, nb = rsz > 5 ? (WORD)(rsz - 5) * 2 : 0;
        HBRUSH b = 0;
        if (nb >= 40 && (g = GlobalAlloc(0x0042, nb)) != 0) {
            fmemcpy((void FAR *)GlobalLock(g), p + 2, nb);
            b = CreateDIBPatternBrush(g, p[1]);
            GlobalFree(g);
        }
        ob_put(tab, nh, b ? b : CreateSolidBrush(0xC0C0C0UL));
        break;
    }
    case 0x01F9:                                /* alter Musterpinsel     */
        ob_put(tab, nh, CreateSolidBrush(0xC0C0C0UL));
        break;
    case 0x06FF: {                              /* Region aus Baendern    */
        WORD r = CreateRectRgn(0, 0, 0, 0), q, b, i, o = 11;
        for (b = 0; b < (WORD)p[5] && (DWORD)o + 3 <= rsz - 3; b++) {
            WORD c = p[o];
            for (i = 0; i + 1 < c && (DWORD)o + 4 + i <= rsz - 3; i += 2) {
                q = CreateRectRgn(p[o + 3 + i], p[o + 1], p[o + 4 + i], p[o + 2]);
                CombineRgn(r, r, q, 2);         /* RGN_OR                 */
                DeleteObject(q);
            }
            o += 4 + c;                         /* Zahl, y0, y1, x.., Zahl */
        }
        ob_put(tab, nh, r);
        break;
    }
    case 0x0F43: {                              /* StretchDIBits          */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 11);
        StretchDIBits(h, p[10], p[9], p[8], p[7], p[6], p[5], p[4], p[3],
                      dib_bits(bi, p[2]), bi, p[2], *(const DWORD FAR *)p);
        break;
    }
    case 0x0B41: {                              /* DIBStretchBlt          */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 10);
        if (rsz > 3 + 10)                       /* mit DIB: laenger als 13 */
            StretchDIBits(h, p[9], p[8], p[7], p[6], p[5], p[4], p[3], p[2],
                          dib_bits(bi, 0), bi, 0, *(const DWORD FAR *)p);
        else
            PatBlt(h, p[9], p[8], p[7], p[6], *(const DWORD FAR *)p);
        break;
    }
    case 0x0940: {                              /* DIBBitBlt              */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 8);
        if (rsz > 3 + 9)                        /* mit DIB: laenger als 12 */
            StretchDIBits(h, p[7], p[6], p[5], p[4], p[3], p[2], p[5], p[4],
                          dib_bits(bi, 0), bi, 0, *(const DWORD FAR *)p);
        else                                    /* ohne Quelle: 1 Wort mehr */
            PatBlt(h, p[8], p[7], p[6], p[5], *(const DWORD FAR *)p);
        break;
    }
    case 0x0D33: {                              /* SetDIBitsToDevice      */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 9);
        SetDIBitsToDevice(h, p[8], p[7], p[6], p[5], p[4], p[3], p[2], p[1],
                          dib_bits(bi, p[0]), bi, p[0]);
        break;
    }
    }
}
/* Saetze ablaufen: proc 0 = abspielen, sonst EnumMetaFile-Rueckruf */
static BOOL mf_walk(HDC h, WORD mf, DWORD proc, DWORD lp)
{
    WORD FAR *w, FAR *tab;
    WORD nh, g, k, sel;
    DWORD len, sz, o;
    BOOL ok = 1;
    if (!mf || (sz = GlobalSize(mf)) < 18)
        return 0;
    w = (WORD FAR *)GlobalLock(mf);
    nh = w[5];
    g = GlobalAlloc(0x0042, (DWORD)(nh ? nh : 1) * 2);
    if (!g)
        return 0;
    tab = (WORD FAR *)GlobalLock(g);
    if (!proc)
        SaveDC(h);
    sel = SELOF(w);
    for (o = w[1] * 2; o + 6 <= sz; o += len * 2) {
        WORD FAR *mr = (WORD FAR *)HP(sel, o);
        WORD hd[3], t = 0;
        hcpy(SELOF((void FAR *)hd), OFFOF((void FAR *)hd), sel, o, 6);
        len = *(DWORD *)hd;
        if (len < 3 || hd[2] == 0 || len > (sz - o) / 2)
            break;
        if ((WORD)o + len * 2 > 0x10000UL) {    /* ueber eine Grenze von  */
            if ((t = GlobalAlloc(0x0042, len * 2)) == 0) {      /* 64 KB: */
                ok = 0;                         /* Kopie am Stueck        */
                break;
            }
            mr = (WORD FAR *)GlobalLock(t);
            hcpy(SELOF(mr), 0, sel, o, len * 2);
        }
        if (proc) {
            WORD a[8];
            a[0] = h;
            a[1] = SELOF(tab); a[2] = OFFOF(tab);
            a[3] = SELOF(mr); a[4] = OFFOF(mr);
            a[5] = nh;
            a[6] = HIWORD(lp); a[7] = LOWORD(lp);
            if (!call16f((void FAR *)proc, cur_task >= 0 ? wt[cur_task].hinst : gui_ds, 8, a))
                ok = 0;
        } else
            PlayMetaFileRecord(h, tab, mr, nh);
        if (t)
            GlobalFree(t);
        if (!ok)
            break;
    }
    if (!proc) {
        RestoreDC(h, -1);
        for (k = 0; k < nh; k++)
            if (tab[k])
                DeleteObject(tab[k]);
    }
    GlobalFree(g);
    return ok;
}
BOOL API PlayMetaFile(HDC h, WORD mf) { return mf_walk(h, mf, 0, 0); }
BOOL API EnumMetaFile(HDC h, WORD mf, DWORD proc, DWORD lp)
{
    return proc ? mf_walk(h, mf, proc, lp) : 0;
}

/* ---- Pfade --------------------------------------------------------------- */
#define NPATH  2
#define PPTS   1024
static struct path {
    HDC   h;                                    /* 0 = frei               */
    BYTE  open;                                 /* zeichnet auf           */
    WORD  n;
    POINT p[PPTS];
    BYTE  t[PPTS];                              /* 6 MoveTo, 2 LineTo, |1 schliesst */
} pth[NPATH];
static struct path *pa_of(HDC h, int mk)
{
    short i;
    for (i = 0; i < NPATH; i++)
        if (pth[i].h == h)
            return &pth[i];
    if (!mk)
        return 0;
    for (i = 0; i < NPATH; i++)
        if (!pth[i].h) {
            pth[i].h = h;
            pth[i].n = 0;
            pth[i].open = 0;
            gx_hook++;
            return &pth[i];
        }
    return 0;
}
static void pa_free(struct path *a)
{
    if (a && a->h) {
        a->h = 0;
        gx_hook--;
    }
}
static void pa_add(struct path *a, short x, short y, BYTE t)
{
    if (a->n < PPTS) {
        a->p[a->n].x = x;
        a->p[a->n].y = y;
        a->t[a->n++] = t;
    }
}
static void pa_close(struct path *a)
{
    if (a->n)
        a->t[a->n - 1] |= 1;
}
static void ell_pts(short l, short t, short r, short b, int t0, int t1, POINT FAR *o, WORD FAR *n);
static short pa_rec(HDC h, WORD fn, WORD n, const short FAR *p)
{
    struct path *a = pa_of(h, 0);
    DWORD c;
    WORD k, m;
    static POINT e[100];
    if (!a || !a->open)
        return 0;
    switch (fn) {
    case 0x0214:                                /* MoveTo: neue Figur     */
        pa_add(a, p[0], p[1], 6);
        return 0;
    case 0x0213:                                /* LineTo                 */
        if (!a->n) {
            c = GetCurrentPosition(h);
            pa_add(a, LOWORD(c), HIWORD(c), 6);
        }
        pa_add(a, p[0], p[1], 2);
        gx_in = 1;
        MoveTo(h, p[0], p[1]);
        gx_in = 0;
        return 1;
    case 0x0325: case 0x0324:                   /* Polyline/Polygon       */
        for (k = 0; k < n; k++)
            pa_add(a, p[2 * k], p[2 * k + 1], k ? 2 : 6);
        if (fn == 0x0324)
            pa_close(a);
        return 1;
    case 0x041B:                                /* Rectangle              */
        pa_add(a, p[0], p[1], 6); pa_add(a, p[2], p[1], 2);
        pa_add(a, p[2], p[3], 2); pa_add(a, p[0], p[3], 2);
        pa_close(a);
        return 1;
    case 0x0418:                                /* Ellipse                */
        ell_pts(p[0], p[1], p[2], p[3], 0, 360, e, &m);
        for (k = 0; k < m; k++)
            pa_add(a, e[k].x, e[k].y, k ? 2 : 6);
        pa_close(a);
        return 1;
    case 0x0817: case 0x0830: case 0x081A:      /* Arc, Chord, Pie        */
        m = arc_pts(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], e);
        for (k = 0; k < m; k++)
            pa_add(a, e[k].x, e[k].y, k ? 2 : 6);
        if (fn == 0x081A)
            pa_add(a, (short)(((long)p[0] + p[2]) / 2), (short)(((long)p[1] + p[3]) / 2), 2);
        if (fn != 0x0817)
            pa_close(a);
        return 1;
    }
    return 0;
}
BOOL API BeginPath(HDC h)
{
    struct path *a = pa_of(h, 1);
    if (!a)
        return 0;
    a->n = 0;
    a->open = 1;
    return 1;
}
BOOL API EndPath(HDC h)
{
    struct path *a = pa_of(h, 0);
    if (!a || !a->open)
        return 0;
    a->open = 0;
    return 1;
}
BOOL API AbortPath(HDC h) { pa_free(pa_of(h, 0)); return 1; }
BOOL API CloseFigure(HDC h)
{
    struct path *a = pa_of(h, 0);
    if (!a || !a->open)
        return 0;
    pa_close(a);
    return 1;
}
BOOL API FlattenPath(HDC h) { return pa_of(h, 0) != 0; }
BOOL API WidenPath(HDC h) { return pa_of(h, 0) != 0; }
short API GetPath(HDC h, POINT FAR *p, BYTE FAR *t, short n)
{
    struct path *a = pa_of(h, 0);
    short i;
    if (!a)
        return -1;
    if (!n)
        return a->n;
    if (n < (short)a->n)
        return -1;
    for (i = 0; i < (short)a->n; i++) {
        p[i] = a->p[i];
        t[i] = a->t[i];
    }
    return a->n;
}
/* je Figur: Umriss (stroke) oder Flaeche (fill) */
static BOOL pa_draw(HDC h, int fill, int stroke)
{
    struct path *a = pa_of(h, 0);
    WORD i, s, k;
    if (!a || a->open)
        return 0;
    gx_in = 1;
    for (s = 0; s < a->n; s = i) {
        for (i = s + 1; i < a->n && a->t[i] != 6; i++)
            ;
        k = i - s;
        if (fill && k >= 3) {
            HGDIOBJ op = SelectObject(h, GetStockObject(8));   /* NULL_PEN */
            Polygon(h, (POINT FAR *)&a->p[s], k);
            SelectObject(h, op);
        }
        if (stroke && k >= 2) {
            Polyline(h, (POINT FAR *)&a->p[s], k);
            if (a->t[i - 1] & 1) {
                MoveTo(h, a->p[i - 1].x, a->p[i - 1].y);
                LineTo(h, a->p[s].x, a->p[s].y);
            }
        }
    }
    gx_in = 0;
    pa_free(a);
    return 1;
}
BOOL API StrokePath(HDC h) { return pa_draw(h, 0, 1); }
BOOL API FillPath(HDC h) { return pa_draw(h, 1, 0); }
BOOL API StrokeAndFillPath(HDC h) { return pa_draw(h, 1, 1); }
WORD API PathToRegion(HDC h)
{
    struct path *a = pa_of(h, 0);
    WORD r;
    if (!a || a->open || !a->n)
        return 0;
    r = CreatePolygonRgn((POINT FAR *)a->p, a->n, 1);
    pa_free(a);
    return r;
}
BOOL API SelectClipPath(HDC h, short mode)
{
    WORD r = PathToRegion(h);
    RECT b;
    if (!r)
        return 0;
    GetRgnBox(r, &b);
    if (mode == 4)                              /* RGN_DIFF               */
        ExcludeClipRect(h, b.left, b.top, b.right, b.bottom);
    else if (mode == 5)                         /* RGN_COPY               */
        SelectClipRgn(h, r);
    else
        IntersectClipRect(h, b.left, b.top, b.right, b.bottom);
    DeleteObject(r);
    return 1;
}

/* ---- Boegen als Vielecke -------------------------------------------------- */
/* sin(0..90 Grad) * 16384 */
static const short sn[91] = {
    0, 286, 572, 857, 1143, 1428, 1713, 1997, 2280, 2563, 2845, 3126, 3406,
    3686, 3964, 4240, 4516, 4790, 5063, 5334, 5604, 5872, 6138, 6402, 6664,
    6924, 7182, 7438, 7692, 7943, 8192, 8438, 8682, 8923, 9162, 9397, 9630,
    9860, 10087, 10311, 10531, 10749, 10963, 11174, 11381, 11585, 11786,
    11982, 12176, 12365, 12551, 12733, 12911, 13085, 13255, 13421, 13583,
    13741, 13894, 14044, 14189, 14330, 14466, 14598, 14726, 14849, 14968,
    15082, 15191, 15296, 15396, 15491, 15582, 15668, 15749, 15826, 15897,
    15964, 16026, 16083, 16135, 16182, 16225, 16262, 16294, 16322, 16344,
    16362, 16374, 16382, 16384 };
static short isin(int a)
{
    a %= 360;
    if (a < 0) a += 360;
    if (a <= 90) return sn[a];
    if (a <= 180) return sn[180 - a];
    if (a <= 270) return -sn[a - 180];
    return -sn[360 - a];
}
static short icos(int a) { return isin(a + 90); }
/* Winkel (Grad, gegen den Uhrzeigersinn auf dem Bildschirm) von (dx, dy) */
static int iang(long dx, long dy)
{
    long ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int t;
    for (t = 0; t < 90 && (long)sn[t] * ax < (long)sn[90 - t] * ay; t++)
        ;
    dy = -dy;                                   /* y waechst nach unten   */
    if (dx >= 0 && dy >= 0) return t;
    if (dx < 0 && dy >= 0) return 180 - t;
    if (dx < 0) return 180 + t;
    return t ? 360 - t : 0;
}
/* Punkte der Ellipse im Rechteck von Winkel t0 bis t1 (t1 > t0) */
static void ell_pts(short l, short t, short r, short b, int t0, int t1, POINT FAR *o, WORD FAR *n)
{
    long cx2 = (long)l + r, cy2 = (long)t + b, a = (long)r - l, bb = (long)b - t;
    int st = (t1 - t0) > 180 ? 6 : 4, k;
    WORD m = 0;
    for (k = t0; ; k += st) {
        if (k > t1)
            k = t1;
        o[m].x = (short)((cx2 + a * icos(k) / 16384) / 2);
        o[m].y = (short)((cy2 - bb * isin(k) / 16384) / 2);
        m++;
        if (k == t1 || m >= 98)
            break;
    }
    *n = m;
}
static WORD arc_pts(short l, short t, short r, short b, short x1, short y1,
                    short x2, short y2, POINT FAR *o)
{
    long cx2 = (long)l + r, cy2 = (long)t + b;
    int a0 = iang(2L * x1 - cx2, 2L * y1 - cy2), a1 = iang(2L * x2 - cx2, 2L * y2 - cy2);
    WORD n;
    if (a1 <= a0)
        a1 += 360;
    ell_pts(l, t, r, b, a0, a1, o, &n);
    return n;
}
WORD gdi_prgn(const POINT FAR *p, WORD n, const short FAR *c, short nr, short mode); /* gdi.c */
WORD API CreatePolyPolygonRgn(const POINT FAR *p, const short FAR *c, short n, short mode)
{
    WORD t = 0;
    short i;
    for (i = 0; i < n; i++)
        t += c[i];
    return gdi_prgn(p, t, c, n, mode);
}
WORD API CreateEllipticRgn(short l, short t, short r, short b)
{
    RECT q;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    return CreateEllipticRgnIndirect(&q);
}
/* Bezier: je 3 Punkte ein Stueck, in 16 Schritten */
static WORD bez(POINT FAR *s, POINT FAR *o)
{
    WORD k;
    for (k = 1; k <= 16; k++) {
        long t = k, u = 16 - k;
        long b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
        o[k - 1].x = (short)((b0 * s[0].x + b1 * s[1].x + b2 * s[2].x + b3 * s[3].x + 2048) / 4096);
        o[k - 1].y = (short)((b0 * s[0].y + b1 * s[1].y + b2 * s[2].y + b3 * s[3].y + 2048) / 4096);
    }
    return 16;
}
static POINT ap[18];
BOOL API PolyBezier(HDC h, POINT FAR *p, short n)
{
    short i;
    if (n < 4)
        return 0;
    for (i = 0; i + 3 < n; i += 3) {
        ap[0] = p[i];
        bez(p + i, ap + 1);
        Polyline(h, ap, 17);
    }
    return 1;
}
BOOL API PolyBezierTo(HDC h, POINT FAR *p, short n)
{
    static POINT s[4];
    DWORD c = GetCurrentPosition(h);
    short i;
    s[0].x = LOWORD(c); s[0].y = HIWORD(c);
    for (i = 0; i + 2 < n; i += 3) {
        s[1] = p[i]; s[2] = p[i + 1]; s[3] = p[i + 2];
        ap[0] = s[0];
        bez(s, ap + 1);
        Polyline(h, ap, 17);
        s[0] = s[3];
    }
    MoveTo(h, s[0].x, s[0].y);
    return 1;
}

/* ---- Fuellen (FloodFill): Zeilen ueber GetPixel/PatBlt ------------------ */
#define NFS 16000                       /* offene Stellen: Raster und Schraffur
                                           brauchen Tausende, mit 512 blieben
                                           Loecher (R_GD2 Fuellen.Gross)     */
/* Merkliste von ExtFloodFill: Bit je Punkt der Clip-Flaeche, gesetzt = Wand
   oder schon gefuellt. Die Waende traegt gdi_ffrow beim ersten Zugriff ein,
   je Zeile in acht Stuecken (ein Merkbit je Stueck in fz) */
extern void gdi_ffrow(HDC h, short x, short y, short n, DWORD c, WORD type, BYTE FAR *bits);
static struct {
    HDC h; WORD bm, bw, bs, type; RECT cb; DWORD c; BYTE FAR *fz;
} __far ff;
static BYTE __far ffb[512];
/* Merkbyte der acht Punkte um Spalte px, Zeile py (ab Clip-Ecke) */
static BYTE ff8(WORD px, WORD py)
{
    WORD k = px / ff.bs;
    DWORD i;
    BYTE m;
    m = (BYTE)(1 << k);
    if (!(ff.fz[py] & m)) {
        WORD n = (WORD)(ff.cb.right - ff.cb.left) - k * ff.bs;
        if (n > ff.bs) n = ff.bs;
        gdi_ffrow(ff.h, ff.cb.left + k * ff.bs, ff.cb.top + py, n, ff.c, ff.type, ffb);
        i = (DWORD)py * ff.bw + ((k * ff.bs) >> 3);
        if (n & 7)                              /* hinter dem Rand: Wand  */
            ffb[n >> 3] |= (BYTE)(0xFF << (n & 7));
        for (k = 0; k < (n + 7) >> 3; k++, i++)
            *HP(ff.bm, i) = ffb[k];
        ff.fz[py] |= m;
    }
    i = (DWORD)py * ff.bw + (px >> 3);
    return *HP(ff.bm, i);
}
static BOOL frei(short x, short y)
{
    WORD px;
    if (x < ff.cb.left || y < ff.cb.top || x >= ff.cb.right || y >= ff.cb.bottom)
        return 0;
    if (!ff.bm) {                               /* kein Speicher          */
        DWORD v = GetPixel(ff.h, x, y);
        return v != 0xFFFFFFFFUL && (ff.type ? v == ff.c : v != ff.c);
    }
    px = x - ff.cb.left;
    return !(ff8(px, y - ff.cb.top) & (1 << (px & 7)));
}
/* acht Punkte ab x auf einmal: 0 = alle frei, FFh = keiner, 1 = einzeln
   nachsehen (x nicht auf Bytegrenze, Rand, keine Merkliste) */
static BYTE acht(short x, short y)
{
    WORD px = x - ff.cb.left;
    BYTE b;
    if (!ff.bm || x < ff.cb.left || (px & 7) || x > ff.cb.right - 8 ||
        y < ff.cb.top || y >= ff.cb.bottom)
        return 1;
    b = ff8(px, y - ff.cb.top);
    return b && b != 0xFF ? 1 : b;
}
static void mark(short l, short r, short y)
{
    DWORD i;
    WORD px;
    if (!ff.bm)
        return;
    i = (DWORD)(WORD)(y - ff.cb.top) * ff.bw;
    for (; l <= r; l++) {
        px = l - ff.cb.left;
        if (!(px & 7) && l + 7 <= r) {
            *HP(ff.bm, i + (px >> 3)) = 0xFF;
            l += 7;
            continue;
        }
        *HP(ff.bm, i + (px >> 3)) |= (BYTE)(1 << (px & 7));
    }
}
static BOOL ff_do(HDC h, short x, short y, DWORD c, WORD type)
{
    short l, r, xx, dy;
    WORD w, hh, bm = 0, st, fz, sp = 0, nfs = NFS;
    POINT FAR *fs;
    long guard = 0;
    ff.h = h; ff.c = c; ff.type = type;
    GetClipBox(h, &ff.cb);
    w = ff.cb.right > ff.cb.left ? ff.cb.right - ff.cb.left : 0;
    hh = ff.cb.bottom > ff.cb.top ? ff.cb.bottom - ff.cb.top : 0;
    if (!w || !hh)
        return 0;
    ff.bw = (w + 7) >> 3;
    ff.bs = (((w + 7) >> 3) + 7) & ~7;          /* 8 Stuecke, volle Byte  */
    /* ohne die Merkliste liefe FloodFill (Gefuelltes bleibt fuellbar) bis
       zur Notbremse; ab 1024x768 ist sie ueber 64 KB gross */
    ff.bm = 0;
    if ((fz = GlobalAlloc(0x0040, hh)) != 0) {
        ff.fz = (BYTE FAR *)GlobalLock(fz);
        if ((bm = GlobalAlloc(0x0042, (DWORD)ff.bw * hh)) != 0)
            ff.bm = SELOF(GlobalLock(bm));
    }
    if ((st = GlobalAlloc(0, NFS * 4UL)) == 0)
        st = GlobalAlloc(0, (nfs = 500) * 4UL);
    if (!st || !frei(x, y)) {
        if (st) GlobalFree(st);
        if (bm) GlobalFree(bm);
        if (fz) GlobalFree(fz);
        return 0;
    }
    fs = (POINT FAR *)GlobalLock(st);
    fs[sp].x = x; fs[sp++].y = y;
    while (sp && (bm || guard++ < 20000)) {
        x = fs[--sp].x; y = fs[sp].y;
        if (!frei(x, y))
            continue;
        for (l = x; ; )
            if (!acht(l - 8, y))
                l -= 8;
            else if (frei(l - 1, y))
                l--;
            else
                break;
        for (r = x; ; )
            if (!acht(r + 1, y))
                r += 8;
            else if (frei(r + 1, y))
                r++;
            else
                break;
        mark(l, r, y);
        PatBlt(h, l, y, r - l + 1, 1, 0x00F00021UL);
        /* Pinsel = Flaechenfarbe: ohne Merkliste Ende; mit ihr weiter
           (gerasterter Pinsel mit Punkten der Flaechenfarbe, R_GDI
           FloodFill.m: Windows 3.1 fuellt die ganze Flaeche) */
        if (!bm && type && GetPixel(h, l, y) == c)
            break;
        for (dy = -1; dy <= 1; dy += 2) {
            BOOL v = 0, f;
            if (y + dy < ff.cb.top || y + dy >= ff.cb.bottom)
                continue;
            for (xx = l; xx <= r; xx++, v = f) {
                BYTE a = xx + 7 <= r ? acht(xx, y + dy) : 1;
                if (a == 0xFF) {                /* acht Waende            */
                    xx += 7; f = 0;
                    continue;
                }
                f = !a || frei(xx, y + dy);
                if (f && !v && sp < nfs) {
                    fs[sp].x = xx; fs[sp++].y = y + dy;
                }
                if (!a)                         /* acht freie: weiter     */
                    xx += 7;
            }
        }
    }
    GlobalFree(st);
    if (bm)
        GlobalFree(bm);
    if (fz)
        GlobalFree(fz);
    return 1;
}
/* gefuellt wird in Geraetepunkten: mit Abbildungsmodus (y nach oben,
   Massstab) lief die Suche sonst ueber logische Einheiten und fand nichts
   oder liess Luecken */
short API GetMapMode(HDC h);
BOOL API ExtFloodFill(HDC h, short x, short y, DWORD c, WORD type)
{
    POINT p;
    BOOL r;
    BYTE in = gx_in;
    if (gx_hook) {
        WORD v[5];
        v[0] = x; v[1] = y; v[2] = LOWORD(c); v[3] = HIWORD(c); v[4] = type;
        if (gx_rec(h, 0x0548, 5, (const short FAR *)v) == 2)
            return 1;
    }
    p.x = x; p.y = y;
    LPtoDP(h, &p, 1);
    if ((p.x == x && p.y == y && GetMapMode(h) == 1) || !SaveDC(h))
        return ff_do(h, x, y, c, type);
    gx_in = 1;
    SetMapMode(h, 1);
    SetWindowOrg(h, 0, 0);
    SetViewportOrg(h, 0, 0);
    r = ff_do(h, p.x, p.y, c, type);
    RestoreDC(h, -1);
    gx_in = in;
    return r;
}
BOOL API FloodFill(HDC h, short x, short y, DWORD c) { return ExtFloodFill(h, x, y, c, 0); }

/* ---- Merker je DC -------------------------------------------------------- */
/* Merker auf einem Metadatei-DC: nur der Satz, Rueckgabe 1 (R_MF) */
static int gx_set1(HDC h, WORD fn, short v)
{
    return gx_hook && gx_rec(h, fn, 1, (const short FAR *)&v) == 2;
}
short API SetPolyFillMode(HDC h, short m)
{
    struct dca *a;
    short o;
    if (gx_set1(h, 0x0106, m))
        return 1;
    a = da(h);
    o = a->poly;
    a->poly = (BYTE)m;
    return o;
}
short API GetPolyFillMode(HDC h) { return da(h)->poly; }
short API SetRelAbs(HDC h, short m)
{
    struct dca *a;
    short o;
    if (gx_set1(h, 0x0105, m))
        return 1;
    a = da(h);
    o = a->relabs;
    a->relabs = (BYTE)m;
    return o;
}
short API GetRelAbs(HDC h) { return da(h)->relabs; }
short API SetStretchBltMode(HDC h, short m)
{
    struct dca *a;
    short o;
    if (gx_set1(h, 0x0107, m))
        return 1;
    a = da(h);
    o = a->stretch;
    a->stretch = (BYTE)m;
    return o;
}
short API GetStretchBltMode(HDC h) { return da(h)->stretch; }
short API SetTextCharacterExtra(HDC h, short x)
{
    struct dca *a;
    short o;
    if (gx_set1(h, 0x0108, x))
        return 1;
    a = da(h);
    o = a->cextra;
    a->cextra = x;
    return o;
}
short API GetTextCharacterExtra(HDC h) { return da(h)->cextra; }
short API SetArcDirection(HDC h, short d) { struct dca *a = da(h); short o = a->arcdir; a->arcdir = (BYTE)d; return o; }
short API GetArcDirection(HDC h) { return da(h)->arcdir; }
WORD API SetBoundsRect(HDC h, const RECT FAR *r, WORD f)
{
    struct dca *a = da(h);
    WORD o = a->bflags ? a->bflags : 2;         /* DCB_RESET|... wie Wine */
    if (r && (f & 2))                           /* DCB_ACCUMULATE         */
        a->bounds = *r;
    if (f & 1)                                  /* DCB_RESET              */
        a->bounds.left = a->bounds.top = a->bounds.right = a->bounds.bottom = 0;
    a->bflags = f & 0x0C ? f & 0x0C : a->bflags;
    return o;
}
WORD API GetBoundsRect(HDC h, LPRECT r, WORD f)
{
    struct dca *a = da(h);
    *r = a->bounds;
    if (f & 1)
        a->bounds.left = a->bounds.top = a->bounds.right = a->bounds.bottom = 0;
    return a->bounds.right > a->bounds.left ? 2 : 1;    /* DCB_SET : RESET */
}
BOOL API SetDCHook(HDC h, DWORD proc, DWORD data)
{
    struct dca *a = da(h);
    a->hook = proc;
    a->hdata = data;
    return 1;
}
DWORD API GetDCHook(HDC h, DWORD FAR *proc)
{
    struct dca *a = da(h);
    if (proc)
        *proc = a->hook;
    return a->hdata;
}
WORD API SetHookFlags(HDC h, WORD f) { struct dca *a = da(h); WORD o = a->hflags; a->hflags = f; return o; }

/* ---- Abbildung (Ex-Fassungen) -------------------------------------------- */
DWORD API ScaleWindowExt(HDC h, short xn, short xd, short yn, short yd)
{
    DWORD e;
    short x, y;
    if (gx_hook) {
        short v[4];
        v[0] = xn; v[1] = xd; v[2] = yn; v[3] = yd;
        if (gx_rec(h, 0x0410, 4, (const short FAR *)v) == 2)
            return 1;
    }
    e = GetWindowExt(h);
    x = (short)LOWORD(e);
    y = (short)HIWORD(e);
    if (xd && yd)
        SetWindowExt(h, (short)((long)x * xn / xd), (short)((long)y * yn / yd));
    return e;
}
BOOL API ScaleWindowExtEx(HDC h, short xn, short xd, short yn, short yd, SIZE FAR *s)
{
    DWORD e = ScaleWindowExt(h, xn, xd, yn, yd);
    if (s) { s->cx = LOWORD(e); s->cy = HIWORD(e); }
    return 1;
}
BOOL API GetViewportExtEx(HDC h, SIZE FAR *s)
{
    DWORD e = GetViewportExt(h);
    s->cx = LOWORD(e); s->cy = HIWORD(e);
    return 1;
}
BOOL API GetViewportOrgEx(HDC h, POINT FAR *p)
{
    DWORD e = GetViewportOrg(h);
    p->x = LOWORD(e); p->y = HIWORD(e);
    return 1;
}
BOOL API OffsetViewportOrgEx(HDC h, short x, short y, POINT FAR *p)
{
    DWORD e = OffsetViewportOrg(h, x, y);
    if (p) { p->x = LOWORD(e); p->y = HIWORD(e); }
    return 1;
}
BOOL API OffsetWindowOrgEx(HDC h, short x, short y, POINT FAR *p)
{
    DWORD e = OffsetWindowOrg(h, x, y);
    if (p) { p->x = LOWORD(e); p->y = HIWORD(e); }
    return 1;
}
DWORD API GetAspectRatioFilter(HDC h) { (void)h; return 0; }   /* GDI.353: kein Filter (MS-Setup MSDETSTF) */
BOOL API GetAspectRatioFilterEx(HDC h, SIZE FAR *s) { (void)h; s->cx = s->cy = 0; return 1; }
DWORD API GetBrushOrg(HDC h)
{
    POINT p;
    GetBrushOrgEx(h, &p);
    return MAKELONG(p.x, p.y);
}
DWORD API GetBitmapDimension(HBITMAP b)
{
    SIZE s;
    GetBitmapDimensionEx(b, &s);
    return MAKELONG(s.cx, s.cy);
}

/* ---- Regionen und Clipping ----------------------------------------------- */
/* Rahmen wie Windows: Region ohne den Teil, der um w nach links/rechts,
   hh nach oben/unten und schraeg um beides verschoben noch ganz in ihr
   liegt (schraeg: Innenecken runder Regionen, R_GDI Rgn.Fuellen) */
BOOL API FrameRgn(HDC h, WORD rgn, HBRUSH br, short w, short hh)
{
    static const signed char __far d[8][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 },
        { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
    WORD in, s;
    short i;
    BOOL ok = 0;
    if (gx_hook && gx_ismf(h))                  /* Metadatei: kennt 3.1   */
        return 0;                               /* nicht (R_MF)           */
    in = CreateRectRgn(0, 0, 0, 0);
    s = CreateRectRgn(0, 0, 0, 0);
    if (in && s && CombineRgn(in, rgn, 0, 5) != 0) {
        for (i = 0; i < 8; i++) {
            CombineRgn(s, rgn, 0, 5);
            OffsetRgn(s, d[i][0] * w, d[i][1] * hh);
            CombineRgn(in, in, s, 1);
        }
        CombineRgn(s, rgn, in, 4);
        ok = FillRgn(h, s, br);
    }
    if (in) DeleteObject(in);
    if (s) DeleteObject(s);
    return ok;
}
BOOL API EqualRgn(WORD a, WORD b)
{
    RECT x, y;
    short ta = GetRgnBox(a, &x), tb = GetRgnBox(b, &y);
    return ta == tb && x.left == y.left && x.top == y.top &&
           x.right == y.right && x.bottom == y.bottom;
}
WORD API GetClipRgn(HDC h)
{
    RECT b;
    GetClipBox(h, &b);
    return CreateRectRgn(b.left, b.top, b.right, b.bottom);
}
short API ExtSelectClipRgn(HDC h, WORD rgn, short mode)
{
    RECT b;
    if (mode == 5 || !rgn)                      /* RGN_COPY               */
        return SelectClipRgn(h, rgn);
    GetRgnBox(rgn, &b);
    if (mode == 4)
        return ExcludeClipRect(h, b.left, b.top, b.right, b.bottom);
    return IntersectClipRect(h, b.left, b.top, b.right, b.bottom);
}
/* RGNDATA: Kopf (32 Byte) + ein Rechteck (Regionen sind Rechtecke) */
DWORD API GetRegionData(WORD rgn, DWORD n, BYTE FAR *d)
{
    RECT b;
    if (!GetRgnBox(rgn, &b))
        return 0;
    if (!d || n < 48)
        return 48;
    fmemset(d, 0, 48);
    *(DWORD FAR *)d = 32;
    *(DWORD FAR *)(d + 4) = 1;                  /* RDH_RECTANGLES         */
    *(DWORD FAR *)(d + 8) = 1;
    *(DWORD FAR *)(d + 12) = 16;
    fmemcpy(d + 16, &b, 8);                     /* rcBound (16 Bit)       */
    fmemcpy(d + 32, &b, 8);
    return 48;
}
/* USER-interne Sichtregion: auf das Clipping abgebildet */
short API ExcludeVisRect(HDC h, short l, short t, short r, short b) { return ExcludeClipRect(h, l, t, r, b); }
short API IntersectVisRect(HDC h, short l, short t, short r, short b) { return IntersectClipRect(h, l, t, r, b); }
short API OffsetVisRgn(HDC h, short x, short y) { return OffsetClipRgn(h, x, y); }
short API SelectVisRgn(HDC h, WORD rgn) { return SelectClipRgn(h, rgn); }
WORD API SaveVisRgn(HDC h) { return GetClipRgn(h); }
short API RestoreVisRgn(HDC h) { (void)h; return 2; }
WORD API InquireVisRgn(HDC h) { return GetClipRgn(h); }

/* ---- Paletten ------------------------------------------------------------ */
WORD API GDISelectPalette(HDC h, WORD p, WORD bg) { return SelectPalette(h, p, bg); }
WORD API GDIRealizePalette(HDC h) { return RealizePalette(h); }
WORD API RealizeDefaultPalette(HDC h) { (void)h; return 0; }
BOOL API IsDCCurrentPalette(HDC h) { (void)h; return 1; }
/* nur Geraete mit Palette (RC_PALETTE), sonst 0 wie Windows 3.1 (R_PAL) */
WORD API SetSystemPaletteUse(HDC h, WORD u)
{
    WORD o = sys_pal_use;
    if (!(GetDeviceCaps(h, 38) & 0x100))
        return 0;
    pal_setuse(u);
    return o;
}
WORD API GetSystemPaletteUse(HDC h)
{
    return GetDeviceCaps(h, 38) & 0x100 ? sys_pal_use : 0;
}
/* 6x6x6-Wuerfel + Grau wie die Halbtonpalette */
WORD API CreateHalftonePalette(HDC h)
{
    static BYTE lp[4 + 256 * 4];
    WORD n = 0, r, g, b;
    (void)h;
    for (r = 0; r < 6; r++)
        for (g = 0; g < 6; g++)
            for (b = 0; b < 6; b++) {
                lp[4 + n * 4] = (BYTE)(r * 51);
                lp[5 + n * 4] = (BYTE)(g * 51);
                lp[6 + n * 4] = (BYTE)(b * 51);
                lp[7 + n * 4] = 0;
                n++;
            }
    for (r = 1; r <= 20; r++, n++) {
        lp[4 + n * 4] = lp[5 + n * 4] = lp[6 + n * 4] = (BYTE)(r * 12);
        lp[7 + n * 4] = 0;
    }
    lp[0] = 0; lp[1] = 3;                       /* Version 300h           */
    lp[2] = (BYTE)n; lp[3] = (BYTE)(n >> 8);
    return CreatePalette((const void FAR *)lp);
}
void API SetMagicColors(HDC h, DWORD c, WORD i) { (void)h; (void)c; (void)i; }

/* ---- Objekte, Treiber, Kleinkram ------------------------------------------ */
BOOL API SetObjectOwner(WORD h, WORD o) { (void)h; (void)o; return 1; }
void API MakeObjectPrivate(WORD h, BOOL p) { (void)h; (void)p; }
DWORD API GdiSeeGdiDo(WORD a, WORD b, WORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 0; }
WORD API GdiFreeResources(DWORD x) { (void)x; return 90; }
WORD API GetTextCharset(HDC h) { (void)h; return 0; }
DWORD API GetFontLanguageInfo(HDC h) { (void)h; return 0; }
HGDIOBJ API GetCurLogFont(HDC h)
{
    HGDIOBJ f = SelectObject(h, GetStockObject(13));
    SelectObject(h, f);
    return f;
}
WORD API Death(HDC h) { (void)h; return 1; }
WORD API Resurrection(HDC h, WORD a, WORD b, WORD c, WORD d, WORD e, WORD f) { (void)h; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return 1; }
WORD API GdiInit2(WORD a, WORD b) { (void)a; (void)b; return 0; }
void API FinalGdiInit(WORD b) { (void)b; }
BOOL API FastWindowFrame(HDC h, const RECT FAR *r, short w, short hh, DWORD rop)
{
    PatBlt(h, r->left, r->top, r->right - r->left, hh, rop);
    PatBlt(h, r->left, r->bottom - hh, r->right - r->left, hh, rop);
    PatBlt(h, r->left, r->top + hh, w, r->bottom - r->top - 2 * hh, rop);
    PatBlt(h, r->right - w, r->top + hh, w, r->bottom - r->top - 2 * hh, rop);
    return 1;
}
HBITMAP API CreateUserBitmap(short w, short hh, WORD planes, WORD bits, const void FAR *b)
{
    return CreateBitmap(w, hh, (BYTE)planes, (BYTE)bits, b);
}
HBITMAP API CreateUserDiscardableBitmap(WORD dummy, short w, short hh)
{
    (void)dummy;
    return CreateDiscardableBitmap(0, w, hh);
}
short API SetEnvironment(LPCSTR port, LPCSTR env, WORD n) { (void)port; (void)env; (void)n; return 0; }
short API GetEnvironment(LPCSTR port, LPSTR env, WORD n) { (void)port; (void)env; (void)n; return 0; }
BOOL API QueryAbort(HDC h, WORD r) { (void)h; (void)r; return 1; }
WORD API EnumCallback(LPVOID a, LPVOID b, WORD c, DWORD d) { (void)a; (void)b; (void)c; (void)d; return 1; }
WORD API dmEnumDFonts(LPVOID a, LPCSTR b, DWORD c, LPVOID d) { (void)a; (void)b; (void)c; (void)d; return 0; }
DWORD API dmRealizeObject(LPVOID a, short b, LPVOID c, LPVOID d, DWORD e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
WORD API EngineEnumerateFont(LPCSTR a, DWORD b, DWORD c) { (void)a; (void)b; (void)c; return 0; }
WORD API EngineDeleteFont(LPVOID a) { (void)a; return 0; }
WORD API EngineRealizeFont(LPVOID a, LPVOID b, LPVOID c) { (void)a; (void)b; (void)c; return 0; }
WORD API EngineGetCharWidth(LPVOID a, WORD b, WORD c, LPVOID d) { (void)a; (void)b; (void)c; (void)d; return 0; }
WORD API EngineRealizeFontExt(DWORD a, DWORD b, DWORD c, DWORD d) { (void)a; (void)b; (void)c; (void)d; return 0; }
/* Druckwarteschlange des Spoolers: OpenJob ... SpoolFile in print.c */
short API WriteDialog(short j, LPCSTR m, WORD n) { (void)j; (void)m; (void)n; return -1; }
void API Copy(LPVOID s, LPVOID d, WORD n) { fmemmove(d, s, n); }

/* Prioritaetsschlange (GDI-intern, PQ): Paare Marke/Schluessel in einem
   globalen Block - Kopf: Anzahl, Groesse */
WORD API CreatePQ(short n)
{
    WORD g;
    if (n <= 0 || n > 4000 || (g = GlobalAlloc(0x0042, 4 + (DWORD)n * 4)) == 0)
        return 0;
    ((WORD FAR *)GlobalLock(g))[1] = n;
    return g;
}
short API DeletePQ(WORD q) { GlobalFree(q); return 0; }
static short pq_min(WORD q, int take)
{
    short FAR *w;
    short i, b = -1, t;
    if (!q)
        return -1;
    w = (short FAR *)GlobalLock(q);
    for (i = 0; i < w[0]; i++)
        if (b < 0 || w[3 + 2 * i] < w[3 + 2 * b])
            b = i;
    if (b < 0)
        return -1;
    t = w[2 + 2 * b];
    if (take) {
        w[2 + 2 * b] = w[2 + 2 * (w[0] - 1)];
        w[3 + 2 * b] = w[3 + 2 * (w[0] - 1)];
        w[0]--;
    }
    return t;
}
short API MinPQ(WORD q) { return pq_min(q, 0); }
short API ExtractPQ(WORD q) { return pq_min(q, 1); }
short API InsertPQ(WORD q, short tag, short key)
{
    short FAR *w;
    if (!q)
        return -1;
    w = (short FAR *)GlobalLock(q);
    if (w[0] >= w[1])
        return -1;
    w[2 + 2 * w[0]] = tag;
    w[3 + 2 * w[0]] = key;
    w[0]++;
    return tag;
}
short API SizePQ(WORD q, short d)
{
    short FAR *w;
    short n;
    if (!q)
        return -1;
    w = (short FAR *)GlobalLock(q);
    n = w[1] + d;
    if (n < w[0] || n <= 0 || !GlobalReAlloc(q, 4 + (DWORD)n * 4, 0x0002))
        return -1;
    ((short FAR *)GlobalLock(q))[1] = n;
    return n;
}

/* EnumFontFamiliesEx: wie EnumFontFamilies mit dem Namen aus dem LOGFONT */
short API EnumFontFamiliesEx(HDC h, const BYTE FAR *lf, DWORD proc, DWORD lp, DWORD fl)
{
    (void)fl;
    return EnumFontFamilies(h, lf && lf[18] ? (LPCSTR)(lf + 18) : 0, proc, lp);
}
