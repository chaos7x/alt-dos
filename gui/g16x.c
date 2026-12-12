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
 * - Arc, Pie, Chord, RoundRect als Vielecke (vorher Arc ohne Wirkung, Pie =
 *   Ellipse), PolyBezier, PolyPolygon, FloodFill.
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
WORD  API CreateRectRgn(short l, short t, short r, short b);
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
WORD  API _lclose(WORD h);
DWORD API _hread(WORD h, void FAR *p, DWORD n);
DWORD API _hwrite(WORD h, const void FAR *p, DWORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
short API EnumFontFamilies(HDC h, LPCSTR fam, DWORD proc, DWORD data);

/* ---- Merker je DC -------------------------------------------------------- */
#define NDCA 32
static struct dca {
    HDC   h;                                /* 0 = Vorgaben              */
    BYTE  poly, relabs, stretch, arcdir;
    short cextra;
    RECT  bounds;
    WORD  bflags;
    DWORD hook, hdata;
    WORD  hflags;
} dca[NDCA];
static struct dca *da(HDC h)
{
    struct dca *a = &dca[((WORD)h & 0x7F) >> 2];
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
static int gx_in;                               /* in eigenem Aufruf        */

/* ---- Metadateien: Aufzeichnen ------------------------------------------- */
#define NMFR  4
#define NMOB  64
static struct mfr {
    HDC   h;                                /* Metadatei-DC, 0 = frei    */
    WORD  mem;                              /* Globaler Block (Saetze)   */
    WORD  len;                              /* belegte Worte (mit Kopf)  */
    WORD  maxrec;                           /* laengster Satz (Worte)    */
    WORD  nob;                              /* Objekte im Handle-Feld    */
    HGDIOBJ ob[NMOB];
    char  file[80];                         /* Dateiname oder ""         */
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
/* Satz anhaengen: Nummer fn, n Worte aus p (schon in Satzreihenfolge) */
static int mf_put(struct mfr *m, WORD fn, WORD n, const WORD FAR *p)
{
    WORD FAR *w;
    WORD need = m->len + 3 + n, i;
    DWORD sz = GlobalSize(m->mem);
    if ((DWORD)need * 2 > sz) {
        DWORD ns = sz + 4096 > 0xFFF0UL ? 0xFFF0UL : sz + 4096;
        if ((DWORD)need * 2 > ns || !GlobalReAlloc(m->mem, ns, 0x0002))
            return 0;
    }
    w = (WORD FAR *)GlobalLock(m->mem);
    w += m->len;
    w[0] = 3 + n;
    w[1] = 0;
    w[2] = fn;
    for (i = 0; i < n; i++)
        w[3 + i] = p[i];
    m->len = need;
    if (3 + n > m->maxrec)
        m->maxrec = 3 + n;
    return 1;
}
/* Objekt ins Handle-Feld der Metadatei (Create...-Satz) -> Platz, -1 */
static short mf_obj(struct mfr *m, HGDIOBJ o)
{
    static WORD b[32];
    short i, f = -1;
    WORD ty = IsGDIObject(o), fn, n;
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
        break;
    case 3:                                     /* LOGFONT: 25 Worte      */
        GetObject(o, 50, (void FAR *)b);
        fn = 0x02FB; n = 25;
        break;
    default:
        return -1;
    }
    if (f < 0) {
        if (m->nob >= NMOB)
            return -1;
        f = m->nob++;
    }
    if (!mf_put(m, fn, n, (const WORD FAR *)b))
        return -1;
    m->ob[f] = o;
    return f;
}
static short pa_rec(HDC h, WORD fn, WORD n, const short FAR *p);

int gx_rec(HDC h, WORD fn, WORD n, const short FAR *p)
{
    struct mfr *m;
    WORD w[8];
    short i;
    if (gx_in)
        return 0;
    if (pa_rec(h, fn, n, p))
        return 1;
    if ((m = mf_of(h)) == 0)
        return 0;
    gx_in = 1;
    switch (fn) {
    case 0x012D:                                /* SelectObject           */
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
    default:                                    /* nur Worte: umgekehrt   */
        for (i = 0; i < (short)n && i < 8; i++)
            w[i] = p[n - 1 - i];
        mf_put(m, fn, n, (const WORD FAR *)w);
    }
    gx_in = 0;
    return 0;
}
int gx_text(HDC h, short x, short y, WORD opt, const RECT FAR *r, LPCSTR s, WORD n, const short FAR *dx)
{
    struct mfr *m;
    WORD FAR *t;
    WORD k, g, o;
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
    return 0;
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
    if (name)
        fstrncpy(mfr[i].file, name, sizeof(mfr[i].file));
    gx_hook++;
    return h;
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
    w[3] = m->len; w[4] = 0;
    w[5] = m->nob;
    w[6] = m->maxrec; w[7] = 0;
    w[8] = 0;
    r = m->mem;
    if (m->file[0]) {                           /* Datei-Metadatei        */
        WORD f = _lcreat(m->file, 0);
        if (f != 0xFFFF) {
            _hwrite(f, w, (DWORD)m->len * 2);
            _lclose(f);
        }
    }
    m->h = 0;
    gx_hook--;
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
    if (sz > off && sz - off <= 0xFFF0UL && (g = GlobalAlloc(0x0042, sz - off)) != 0) {
        _llseek(f, off, 0);
        _hread(f, (void FAR *)GlobalLock(g), sz - off);
        ((WORD FAR *)GlobalLock(g))[0] = 1;     /* im Speicher             */
    }
    _lclose(f);
    return g;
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
/* DIB im Satz ab q: BITMAPINFO und die Bits dahinter */
static const BYTE FAR *dib_bits(const BYTE FAR *bi)
{
    DWORD hs = *(const DWORD FAR *)bi, nc = *(const DWORD FAR *)(bi + 32);
    WORD bc = *(const WORD FAR *)(bi + 14);
    if (hs == 12) {                             /* BITMAPCOREHEADER       */
        bc = *(const WORD FAR *)(bi + 10);
        return bi + 12 + (bc <= 8 ? (3U << bc) : 0);
    }
    if (!nc && bc <= 8)
        nc = 1U << bc;
    return bi + (WORD)hs + (WORD)nc * 4;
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
    case 0x012D: if (p[0] < (short)nh && tab[p[0]]) SelectObject(h, tab[p[0]]); break;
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
    case 0x0142: case 0x01F9:                   /* Musterpinsel: Flaeche  */
        ob_put(tab, nh, CreateSolidBrush(0xC0C0C0UL));
        break;
    case 0x06FF:                                /* Region: Huelle         */
        ob_put(tab, nh, CreateRectRgn(p[6], p[7], p[8], p[9]));
        break;
    case 0x0F43: {                              /* StretchDIBits          */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 11);
        StretchDIBits(h, p[10], p[9], p[8], p[7], p[6], p[5], p[4], p[3],
                      dib_bits(bi), bi, p[2], *(const DWORD FAR *)p);
        break;
    }
    case 0x0B41: {                              /* DIBStretchBlt          */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 10);
        if (rsz > 3 + 10)
            StretchDIBits(h, p[9], p[8], p[7], p[6], p[5], p[4], p[3], p[2],
                          dib_bits(bi), bi, 0, *(const DWORD FAR *)p);
        else
            PatBlt(h, p[9], p[8], p[7], p[6], *(const DWORD FAR *)p);
        break;
    }
    case 0x0940: {                              /* DIBBitBlt              */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 8);
        if (rsz > 3 + 8)
            StretchDIBits(h, p[7], p[6], p[5], p[4], p[3], p[2], p[5], p[4],
                          dib_bits(bi), bi, 0, *(const DWORD FAR *)p);
        else
            PatBlt(h, p[7], p[6], p[5], p[4], *(const DWORD FAR *)p);
        break;
    }
    case 0x0D33: {                              /* SetDIBitsToDevice      */
        const BYTE FAR *bi = (const BYTE FAR *)(p + 9);
        SetDIBitsToDevice(h, p[8], p[7], p[6], p[5], p[4], p[3], p[2], p[1],
                          dib_bits(bi), bi, p[0]);
        break;
    }
    }
}
/* Saetze ablaufen: proc 0 = abspielen, sonst EnumMetaFile-Rueckruf */
static BOOL mf_walk(HDC h, WORD mf, DWORD proc, DWORD lp)
{
    WORD FAR *w, FAR *tab;
    WORD nh, g, o;
    DWORD len, sz;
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
    for (o = w[1] * 2; (DWORD)o + 6 <= sz; ) {
        WORD FAR *mr = (WORD FAR *)((BYTE FAR *)w + o);
        len = *(DWORD FAR *)mr;
        if (len < 3 || mr[2] == 0 || (DWORD)o + len * 2 > sz)
            break;
        if (proc) {
            WORD a[8];
            a[0] = h;
            a[1] = SELOF(tab); a[2] = OFFOF(tab);
            a[3] = SELOF(mr); a[4] = OFFOF(mr);
            a[5] = nh;
            a[6] = HIWORD(lp); a[7] = LOWORD(lp);
            if (!call16f((void FAR *)proc, cur_task >= 0 ? wt[cur_task].hinst : gui_ds, 8, a)) {
                ok = 0;
                break;
            }
        } else
            PlayMetaFileRecord(h, tab, mr, nh);
        if (len > 0x7FFFUL)
            break;
        o += (WORD)len * 2;
    }
    if (!proc) {
        RestoreDC(h, -1);
        for (o = 0; o < nh; o++)
            if (tab[o])
                DeleteObject(tab[o]);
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
static POINT ap[104];
BOOL API Arc(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    WORD n = arc_pts(l, t, r, b, x1, y1, x2, y2, ap);
    return Polyline(h, ap, n);
}
BOOL API Chord(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    WORD n = arc_pts(l, t, r, b, x1, y1, x2, y2, ap);
    return Polygon(h, ap, n);
}
BOOL API Pie(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    WORD n = arc_pts(l, t, r, b, x1, y1, x2, y2, ap);
    ap[n].x = (short)(((long)l + r) / 2);
    ap[n].y = (short)(((long)t + b) / 2);
    return Polygon(h, ap, n + 1);
}
BOOL API RoundRect(HDC h, short l, short t, short r, short b, short w, short hh)
{
    WORD n = 0, k, m;
    static POINT q[30];
    short rx = w / 2, ry = hh / 2;
    if (rx <= 0 || ry <= 0 || rx * 2 > r - l || ry * 2 > b - t)
        return Rectangle(h, l, t, r, b);
    /* vier Viertel: oben rechts, oben links, unten links, unten rechts */
    ell_pts(r - 2 * rx, t, r, t + 2 * ry, 0, 90, q, &m);
    for (k = 0; k < m; k++) ap[n++] = q[k];
    ell_pts(l, t, l + 2 * rx, t + 2 * ry, 90, 180, q, &m);
    for (k = 0; k < m; k++) ap[n++] = q[k];
    ell_pts(l, b - 2 * ry, l + 2 * rx, b, 180, 270, q, &m);
    for (k = 0; k < m; k++) ap[n++] = q[k];
    ell_pts(r - 2 * rx, b - 2 * ry, r, b, 270, 360, q, &m);
    for (k = 0; k < m; k++) ap[n++] = q[k];
    return Polygon(h, ap, n);
}
BOOL API PolyPolygon(HDC h, POINT FAR *p, short FAR *c, short n)
{
    short i;
    for (i = 0; i < n; i++) {
        Polygon(h, p, c[i]);
        p += c[i];
    }
    return 1;
}
WORD API CreatePolyPolygonRgn(const POINT FAR *p, const short FAR *c, short n, short mode)
{
    WORD r = 0, q;
    short i;
    for (i = 0; i < n; i++) {
        q = CreatePolygonRgn(p, c[i], mode);
        p += c[i];
        if (!r)
            r = q;
        else {
            CombineRgn(r, r, q, 2);             /* RGN_OR                 */
            DeleteObject(q);
        }
    }
    return r ? r : CreateRectRgn(0, 0, 0, 0);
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
#define NFS 512
static short fsx[NFS], fsy[NFS];
/* Merkliste von ExtFloodFill: Bit je Punkt (x, y) der Flaeche cb */
static BOOL seen(WORD bm, WORD bw, const RECT FAR *cb, short x, short y)
{
    DWORD i;
    if (!bm || x < cb->left || y < cb->top || x >= cb->right || y >= cb->bottom)
        return 0;
    i = (DWORD)(WORD)(y - cb->top) * bw + (WORD)(x - cb->left);
    return (((BYTE FAR *)MKFP(bm, 0))[(WORD)(i >> 3)] & (1 << ((WORD)i & 7))) != 0;
}
static void mark(WORD bm, WORD bw, const RECT FAR *cb, short l, short r, short y)
{
    DWORD i;
    if (!bm)
        return;
    for (; l <= r; l++) {
        if (l < cb->left || l >= cb->right || y < cb->top || y >= cb->bottom)
            continue;
        i = (DWORD)(WORD)(y - cb->top) * bw + (WORD)(l - cb->left);
        ((BYTE FAR *)MKFP(bm, 0))[(WORD)(i >> 3)] |= (BYTE)(1 << ((WORD)i & 7));
    }
}
BOOL API ExtFloodFill(HDC h, short x, short y, DWORD c, WORD type)
{
    RECT cb;
    short sp = 0, l, r, xx;
    WORD bw, bh, bm = 0;
    DWORD v, bits;
    long guard = 0;
    GetClipBox(h, &cb);
    /* Merkliste gefuellter Punkte (1 Bit je Punkt der Clip-Flaeche): bei
       FloodFill bleibt Gefuelltes "fuellbar" (Pinsel != Randfarbe) - ohne
       sie fuellte die Schleife dieselben Zeilen bis zur Notbremse (auf dem
       386 2 min fuer 80x50 Punkte) */
    bw = cb.right > cb.left ? cb.right - cb.left : 0;
    bh = cb.bottom > cb.top ? cb.bottom - cb.top : 0;
    bits = (DWORD)bw * bh;
    if (bits && bits <= 0x7FFF8UL)
        bm = seg_new((WORD)((bits + 7) >> 3));
#define FILLABLE(px, py) (!seen(bm, bw, &cb, px, py) && \
                          (v = GetPixel(h, px, py)) != 0xFFFFFFFFUL && \
                          (type ? v == c : v != c))
    if (!FILLABLE(x, y)) {
        if (bm) seg_del(bm);
        return 0;
    }
    fsx[sp] = x; fsy[sp++] = y;
    while (sp && guard++ < 20000) {
        x = fsx[--sp]; y = fsy[sp];
        if (!FILLABLE(x, y))
            continue;
        for (l = x; l > cb.left && FILLABLE(l - 1, y); l--)
            ;
        for (r = x; r + 1 < cb.right && FILLABLE(r + 1, y); r++)
            ;
        PatBlt(h, l, y, r - l + 1, 1, 0x00F00021UL);
        mark(bm, bw, &cb, l, r, y);
        if (type && GetPixel(h, l, y) == c)
            break;                              /* Pinsel = Flaechenfarbe */
        for (xx = l; xx <= r; xx++) {
            if (y > cb.top && sp < NFS - 1 && FILLABLE(xx, y - 1) &&
                (xx == l || !FILLABLE(xx - 1, y - 1))) {
                fsx[sp] = xx; fsy[sp++] = y - 1;
            }
            if (y + 1 < cb.bottom && sp < NFS - 1 && FILLABLE(xx, y + 1) &&
                (xx == l || !FILLABLE(xx - 1, y + 1))) {
                fsx[sp] = xx; fsy[sp++] = y + 1;
            }
        }
    }
#undef FILLABLE
    if (bm)
        seg_del(bm);
    return 1;
}
BOOL API FloodFill(HDC h, short x, short y, DWORD c) { return ExtFloodFill(h, x, y, c, 0); }

/* ---- Merker je DC -------------------------------------------------------- */
short API SetPolyFillMode(HDC h, short m) { struct dca *a = da(h); short o = a->poly; a->poly = (BYTE)m; return o; }
short API GetPolyFillMode(HDC h) { return da(h)->poly; }
short API SetRelAbs(HDC h, short m) { struct dca *a = da(h); short o = a->relabs; a->relabs = (BYTE)m; return o; }
short API GetRelAbs(HDC h) { return da(h)->relabs; }
short API SetStretchBltMode(HDC h, short m)
{
    struct dca *a = da(h);
    short o = a->stretch;
    if (gx_hook) {
        short v[1];
        v[0] = m;
        gx_rec(h, 0x0107, 1, (const short FAR *)v);
    }
    a->stretch = (BYTE)m;
    return o;
}
short API GetStretchBltMode(HDC h) { return da(h)->stretch; }
short API SetTextCharacterExtra(HDC h, short x) { struct dca *a = da(h); short o = a->cextra; a->cextra = x; return o; }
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
    DWORD e = GetWindowExt(h);
    short x = (short)LOWORD(e), y = (short)HIWORD(e);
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
BOOL API FrameRgn(HDC h, WORD rgn, HBRUSH br, short w, short hh)
{
    RECT b, q;
    if (!GetRgnBox(rgn, &b))
        return 0;
    q = b; q.bottom = q.top + hh; FillRect(h, &q, br);
    q = b; q.top = q.bottom - hh; FillRect(h, &q, br);
    q = b; q.right = q.left + w; FillRect(h, &q, br);
    q = b; q.left = q.right - w; FillRect(h, &q, br);
    return 1;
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
WORD API SetSystemPaletteUse(HDC h, WORD u) { WORD o = sys_pal_use; (void)h; sys_pal_use = u; return o; }
WORD API GetSystemPaletteUse(HDC h) { (void)h; return sys_pal_use; }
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
/* Druckwarteschlange des Spoolers: ohne Drucker */
short API OpenJob(LPCSTR port, LPCSTR doc, HDC h) { (void)port; (void)doc; (void)h; return -1; }
short API WriteSpool(short j, LPCSTR d, WORD n) { (void)j; (void)d; (void)n; return -1; }
short API WriteDialog(short j, LPCSTR m, WORD n) { (void)j; (void)m; (void)n; return -1; }
short API CloseJob(short j) { (void)j; return -1; }
short API DeleteJob(short j, WORD f) { (void)j; (void)f; return -1; }
short API StartSpoolPage(short j) { (void)j; return -1; }
short API EndSpoolPage(short j) { (void)j; return -1; }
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
