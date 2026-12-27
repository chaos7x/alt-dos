/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: Saetze einer Windows-Metadatei in EMF-Saetze umsetzen
 * (docs/WIN32S.md "Stand C4"), fuer CloseEnhMetaFile und SetWinMetaFileBits.
 * Satzaufbau nach den veroeffentlichten Beschreibungen (Windows-3.1-SDK,
 * wingdi.h, MS-WMF, MS-EMF). Eigener Code.
 */
#include "w32gdi.h"

#ifndef EMR_SETTEXTJUSTIFICATION
#define EMR_SETTEXTJUSTIFICATION 120
#endif
#define abs(x) ((x) < 0 ? -(x) : (x))
struct org { int wx, wy, vx, vy; };
struct um {
    u8 *b;
    u32 n, max, z;                      /* Byte, Platz, Saetze            */
    const u16 *rgn[256];                /* Objekt i ist eine Region       */
    u8 da[256];                         /* Platz belegt                   */
    HFONT font[256];                    /* fuer die Zeichenbreiten        */
    double fm[256];
    HFONT akt;
    double am;
    u32 nh;
    struct org o, sv[16];
    int nsv, extra;
    HDC dc;
    BOOL voll;
};
/* Satz mit k Worten zu 32 Bit hinter dem Kopf (genullt) */
static u32 *neu(struct um *u, u32 type, u32 k)
{
    u32 n = 8 + k * 4, *q, i;
    if (u->n + n > u->max) {
        u32 m = u->max * 2 + n + 4096;
        u8 *b = HeapAlloc(GetProcessHeap(), 0, m);
        if (!b) {
            u->voll = TRUE;
            return 0;
        }
        if (u->b) {
            CopyMemory(b, u->b, u->n);
            HeapFree(GetProcessHeap(), 0, u->b);
        }
        u->b = b;
        u->max = m;
    }
    q = (u32 *)(u->b + u->n);
    q[0] = type;
    q[1] = n;
    for (i = 0; i < k; i++)
        q[2 + i] = 0;
    u->n += n;
    u->z++;
    return q + 2;
}
static void satz(struct um *u, u32 type, u32 k, long a, long b, long c, long d, long e, long f, long g, long h)
{
    long v[8];
    u32 *q = neu(u, type, k), i;
    v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = f; v[6] = g; v[7] = h;
    for (i = 0; q && i < k; i++)
        q[i] = v[i];
}
#define S1(t, a) satz(u, t, 1, a, 0, 0, 0, 0, 0, 0, 0)
#define S2(t, a, b) satz(u, t, 2, a, b, 0, 0, 0, 0, 0, 0)
#define S4(t, a, b, c, d) satz(u, t, 4, a, b, c, d, 0, 0, 0, 0)
static void leer(u32 *q) { q[0] = q[1] = 0; q[2] = q[3] = 0xFFFFFFFFUL; }      /* rclBounds */

static u32 frei(struct um *u)           /* naechster freier Platz         */
{
    u32 i;
    for (i = 0; i < 255 && u->da[i]; i++)
        ;
    u->da[i] = 1;
    u->rgn[i] = 0;
    if (i + 2 > u->nh)
        u->nh = i + 2;                  /* Griff 0 ist die Metadatei      */
    return i;
}
/* Region 06FF: Worte 0, 6, Zahl (2), Groesse, Baender, breitestes, Rahmen (4), je Band: Zahl z,
   oben, unten, z Worte Grenzen, z */
static u32 baender(const u16 *p, u32 n, RECT *o, u32 max)
{
    u32 i = 11, b, k, r = 0;
    for (b = p[5]; b && i + 3 <= n; b--) {
        u32 z = p[i];
        for (k = 0; k + 1 < z && i + 4 + k < n; k += 2, r++)
            if (o && r < max)
                SetRect(&o[r], (short)p[i + 3 + k], (short)p[i + 1], (short)p[i + 4 + k], (short)p[i + 2]);
        i += 4 + z;
    }
    return r;
}
/* Regionssatz: vor Worte, dann die Daten; pos = Wort mit der Laenge     */
static u32 *region(struct um *u, u32 type, const u16 *p, u32 vor, u32 pos)
{
    u32 n = baender(p, *(const u32 *)(p - 3) - 3, 0, 0), *q = neu(u, type, vor + 8 + n * 4);
    RGNDATA *g;
    if (!q)
        return 0;
    g = (RGNDATA *)(q + vor);
    q[pos] = 32 + n * 16;
    g->rdh.dwSize = 32;
    g->rdh.iType = RDH_RECTANGLES;
    g->rdh.nCount = n;
    g->rdh.nRgnSize = n * 16;
    SetRect(&g->rdh.rcBound, (short)p[7], (short)p[8], (short)p[9], (short)p[10]);
    baender(p, *(const u32 *)(p - 3) - 3, (RECT *)g->Buffer, n);
    return q;
}
static void text(struct um *u, int x, int y, u32 opt, const RECT *r, const char *s, u32 n, const short *dx)
{
    u32 w = (n + 1) / 2, k = 17 + w + n, i, *q = neu(u, EMR_EXTTEXTOUTW, k);
    EMRTEXT *t;
    SIZE z;
    int alt = 0;
    HGDIOBJ o;
    if (!q)
        return;
    leer(q);
    q[4] = GM_COMPATIBLE;
    ((FLOAT *)q)[5] = ((FLOAT *)q)[6] = 1;
    t = (EMRTEXT *)(q + 7);
    t->ptlReference.x = x;
    t->ptlReference.y = y;
    t->nChars = n;
    t->offString = 8 + 17 * 4;
    t->fOptions = opt;
    if (r)
        t->rcl = *(const RECTL *)r;
    t->offDx = t->offString + w * 4;
    MultiByteToWideChar(CP_ACP, 0, s, n, (LPWSTR)(q + 17), n);
    q += 17 + w;
    if (dx) {
        for (i = 0; i < n; i++)
            q[i] = dx[i];
        return;
    }
    o = SelectObject(u->dc, u->akt ? u->akt : GetStockObject(SYSTEM_FONT));
    for (i = 0; i < n; i++) {           /* Vorschub aus der Laenge        */
        int l;
        GetTextExtentPoint32A(u->dc, s, i + 1, &z);
        l = (int)(z.cx * u->am + 0.5) + (int)(i + 1) * u->extra;
        q[i] = l - alt;
        alt = l;
    }
    SelectObject(u->dc, o);
}
/* Bild: DIB ab d (n Byte) */
static void dib(struct um *u, const u8 *d, u32 n, int x, int y, int w, int h, int sx, int sy, int sw, int sh,
                BOOL oben, u32 use, u32 rop)
{
    const BITMAPINFOHEADER *b = (const BITMAPINFOHEADER *)d;
    u32 hs, *q;
    if (n < 40 || b->biSize < 40 || b->biSize > n)
        return;
    hs = b->biSize;
    if (b->biBitCount <= 8)
        hs += (b->biClrUsed ? b->biClrUsed : 1UL << b->biBitCount) * (use ? 2 : 4);
    else if (b->biCompression == BI_BITFIELDS)
        hs += 12;
    if (hs > n)
        return;
    if (oben && b->biHeight > 0)        /* sy zaehlt von oben             */
        sy = b->biHeight - sy - sh;
    if (!(q = neu(u, EMR_STRETCHDIBITS, 18 + ((hs + 3) >> 2) + ((n - hs + 3) >> 2))))
        return;
    leer(q);
    q[4] = x; q[5] = y; q[6] = sx; q[7] = sy; q[8] = sw; q[9] = sh;
    q[10] = 80; q[11] = hs;
    q[12] = 80 + ((hs + 3) & ~3UL); q[13] = n - hs;
    q[14] = use; q[15] = rop; q[16] = w; q[17] = h;
    CopyMemory(q + 18, d, hs);
    CopyMemory((u8 *)(q + 18) + ((hs + 3) & ~3UL), d + hs, n - hs);
}
static void patblt(struct um *u, int x, int y, int w, int h, u32 rop)
{
    u32 *q = neu(u, EMR_BITBLT, 23);
    if (!q)
        return;
    leer(q);
    q[4] = x; q[5] = y; q[6] = w; q[7] = h; q[8] = rop;
    ((FLOAT *)q)[11] = ((FLOAT *)q)[14] = 1;    /* xformSrc = Einheit     */
}
static void schrift(struct um *u, u32 i, const u16 *p, u32 n)
{
    u32 *q = neu(u, EMR_EXTCREATEFONTINDIRECTW, 1 + 80), k;
    LOGFONTA f;
    LOGFONTW *w;
    for (k = 0; k < sizeof(f); k++)
        ((u8 *)&f)[k] = 0;
    f.lfHeight = (short)p[0]; f.lfWidth = (short)p[1]; f.lfEscapement = (short)p[2];
    f.lfOrientation = (short)p[3]; f.lfWeight = (short)p[4];
    CopyMemory(&f.lfItalic, p + 5, 8);
    for (k = 0; k < 31 && 9 * 2 + k < n * 2; k++)
        if (!(f.lfFaceName[k] = ((const char *)p)[18 + k]))
            break;
    if (!q)
        return;
    q[0] = i + 1;
    w = (LOGFONTW *)(q + 1);
    CopyMemory(w, &f, 28);
    MultiByteToWideChar(CP_ACP, 0, f.lfFaceName, -1, w->lfFaceName, 32);
    k = abs(f.lfHeight);                /* gemessen hoechstens mit 180 Punkten */
    u->fm[i] = 1;
    if (k > 180) {
        u->fm[i] = k / 180.0;
        f.lfHeight = f.lfHeight < 0 ? -180 : 180;
        f.lfWidth = (int)(f.lfWidth / u->fm[i]);
    }
    u->font[i] = CreateFontIndirectA(&f);
}
static void ein(struct um *u, u32 fn, const u16 *w, u32 n)
{
    const short *p = (const short *)w;
    u32 i, k, *q;
    RECT r;
#define L(j) (*(const u32 *)(w + (j)))
#define NEED(j) if (n < (j)) return
    if ((fn >> 8) <= 8 && n < fn >> 8 && fn != 0x0626)
        return;
    switch (fn) {
    case 0x0201: S1(EMR_SETBKCOLOR, L(0)); break;
    case 0x0209: S1(EMR_SETTEXTCOLOR, L(0)); break;
    case 0x0102: S1(EMR_SETBKMODE, w[0]); break;
    case 0x0103: S1(EMR_SETMAPMODE, w[0]); break;
    case 0x0104: S1(EMR_SETROP2, w[0]); break;
    case 0x0106: S1(EMR_SETPOLYFILLMODE, w[0]); break;
    case 0x0107: S1(EMR_SETSTRETCHBLTMODE, w[0]); break;
    case 0x0108: u->extra = p[0]; break;
    case 0x012E: S1(EMR_SETTEXTALIGN, w[0]); break;
    case 0x020A: S2(EMR_SETTEXTJUSTIFICATION, p[1], p[0]); break;
    case 0x020B: u->o.wx = p[1]; u->o.wy = p[0]; S2(EMR_SETWINDOWORGEX, p[1], p[0]); break;
    case 0x020D: u->o.vx = p[1]; u->o.vy = p[0]; S2(EMR_SETVIEWPORTORGEX, p[1], p[0]); break;
    case 0x020F: u->o.wx += p[1]; u->o.wy += p[0]; S2(EMR_SETWINDOWORGEX, u->o.wx, u->o.wy); break;
    case 0x0211: u->o.vx += p[1]; u->o.vy += p[0]; S2(EMR_SETVIEWPORTORGEX, u->o.vx, u->o.vy); break;
    case 0x020C: S2(EMR_SETWINDOWEXTEX, p[1], p[0]); break;
    case 0x020E: S2(EMR_SETVIEWPORTEXTEX, p[1], p[0]); break;
    case 0x0410: S4(EMR_SCALEWINDOWEXTEX, p[3], p[2], p[1], p[0]); break;
    case 0x0412: S4(EMR_SCALEVIEWPORTEXTEX, p[3], p[2], p[1], p[0]); break;
    case 0x0213: S2(EMR_LINETO, p[1], p[0]); break;
    case 0x0214: S2(EMR_MOVETOEX, p[1], p[0]); break;
    case 0x0415: S4(EMR_EXCLUDECLIPRECT, p[3], p[2], p[1], p[0]); break;
    case 0x0416: S4(EMR_INTERSECTCLIPRECT, p[3], p[2], p[1], p[0]); break;
    case 0x0220: S2(EMR_OFFSETCLIPRGN, p[1], p[0]); break;
    case 0x0817: case 0x0830: case 0x081A:
        satz(u, fn == 0x0817 ? EMR_ARC : fn == 0x0830 ? EMR_CHORD : EMR_PIE, 8,
             p[7], p[6], p[5] - 1, p[4] - 1, p[3], p[2], p[1], p[0]);
        break;
    case 0x0418: S4(EMR_ELLIPSE, p[3], p[2], p[1] - 1, p[0] - 1); break;
    case 0x041B: S4(EMR_RECTANGLE, p[3], p[2], p[1] - 1, p[0] - 1); break;
    case 0x061C: satz(u, EMR_ROUNDRECT, 6, p[5], p[4], p[3] - 1, p[2] - 1, p[1], p[0], 0, 0); break;
    case 0x0419: S4(EMR_EXTFLOODFILL, p[3], p[2], L(0), 0); break;
    case 0x0548: S4(EMR_EXTFLOODFILL, p[4], p[3], L(1), w[0]); break;
    case 0x041F: satz(u, EMR_SETPIXELV, 3, p[3], p[2], L(0), 0, 0, 0, 0, 0); break;
    case 0x061D: patblt(u, p[5], p[4], p[3], p[2], L(0)); break;
    case 0x001E:
        if (u->nsv < 16)
            u->sv[u->nsv] = u->o;
        u->nsv++;
        neu(u, EMR_SAVEDC, 0);
        break;
    case 0x0127:                        /* EMF kennt nur von hinten       */
        i = p[0] < 0 ? -p[0] : u->nsv - p[0] + 1;
        if ((int)i < 1 || (int)i > u->nsv)
            break;
        u->nsv -= i;
        if (u->nsv < 16)
            u->o = u->sv[u->nsv];
        S1(EMR_RESTOREDC, -(long)i);
        break;
    case 0x0521:
        k = w[0];
        i = 1 + (k + 1) / 2;
        NEED(i + 2);
        text(u, p[i + 1], p[i], 0, 0, (const char *)(w + 1), k, 0);
        break;
    case 0x0A32:
        NEED(4);
        k = w[2];
        i = 4;
        if (w[3] & 6) {
            NEED(8);
            SetRect(&r, p[4], p[5], p[6], p[7]);
            i = 8;
        }
        NEED(i + (k + 1) / 2);
        text(u, p[1], p[0], w[3] & 6, w[3] & 6 ? &r : 0, (const char *)(w + i), k,
             n >= i + (k + 1) / 2 + k && k ? p + i + (k + 1) / 2 : 0);
        break;
    case 0x0324: case 0x0325:
        k = w[0];
        NEED(1 + 2 * k);
        if ((q = neu(u, fn == 0x0324 ? EMR_POLYGON16 : EMR_POLYLINE16, 5 + k)) != 0) {
            leer(q);
            q[4] = k;
            CopyMemory(q + 5, w + 1, k * 4);
        }
        break;
    case 0x0538: {
        u32 s = 0;
        k = w[0];
        NEED(1 + k);
        for (i = 0; i < k; i++)
            s += w[1 + i];
        NEED(1 + k + 2 * s);
        if ((q = neu(u, EMR_POLYPOLYGON16, 6 + k + s)) != 0) {
            leer(q);
            q[4] = k;
            q[5] = s;
            for (i = 0; i < k; i++)
                q[6 + i] = w[1 + i];
            CopyMemory(q + 6 + k, w + 1 + k, s * 4);
        }
        break; }
    case 0x0228: case 0x012A: case 0x012B:
        if (w[0] > 255 || !u->rgn[w[0]])
            break;
        if ((q = region(u, fn == 0x0228 ? EMR_FILLRGN : fn == 0x012A ? EMR_INVERTRGN : EMR_PAINTRGN,
                        u->rgn[w[0]], fn == 0x0228 ? 6 : 5, 4)) != 0) {
            leer(q);
            if (fn == 0x0228)
                q[5] = w[1] + 1;
        }
        break;
    case 0x012C: case 0x012D:
        i = w[0];
        if (i > 255 || !u->da[i] || (fn == 0x012C && !u->rgn[i])) {
            if (fn == 0x012C)
                S2(EMR_EXTSELECTCLIPRGN, 0, RGN_COPY);
        } else if (u->rgn[i]) {
            if ((q = region(u, EMR_EXTSELECTCLIPRGN, u->rgn[i], 2, 0)) != 0)
                q[1] = RGN_COPY;
        } else {
            if (u->font[i])
                u->akt = u->font[i], u->am = u->fm[i];
            S1(EMR_SELECTOBJECT, i + 1);
        }
        break;
    case 0x0234: S1(EMR_SELECTPALETTE, w[0] + 1); break;
    case 0x0035: neu(u, EMR_REALIZEPALETTE, 0); break;
    case 0x01F0:
        i = w[0];
        if (i > 255 || !u->da[i])
            break;
        u->da[i] = 0;
        if (u->font[i]) {
            if (u->akt == u->font[i])
                u->akt = 0, u->am = 1;
            DeleteObject(u->font[i]);
            u->font[i] = 0;
        }
        if (!u->rgn[i])
            S1(EMR_DELETEOBJECT, i + 1);
        u->rgn[i] = 0;
        break;
    case 0x02FA:
        NEED(5);
        satz(u, EMR_CREATEPEN, 5, frei(u) + 1, w[0], p[1], 0, L(3), 0, 0, 0);
        break;
    case 0x02FC:
        NEED(4);
        S4(EMR_CREATEBRUSHINDIRECT, frei(u) + 1, w[0], L(1), w[3]);
        break;
    case 0x02FB:
        NEED(9);
        schrift(u, frei(u), w, n);
        break;
    case 0x00F7:
        NEED(2);
        k = w[1];
        NEED(2 + 2 * k);
        i = frei(u);
        if ((q = neu(u, EMR_CREATEPALETTE, 2 + k)) != 0) {
            q[0] = i + 1;
            CopyMemory(q + 1, w, 4 + 4 * k);
        }
        break;
    case 0x0142: {                      /* Musterpinsel                   */
        const BITMAPINFOHEADER *b = (const BITMAPINFOHEADER *)(w + 2);
        u32 len = (n - 2) * 2, hs;
        i = frei(u);
        NEED(22);
        hs = b->biSize + (b->biBitCount <= 8 ? (b->biClrUsed ? b->biClrUsed : 1UL << b->biBitCount) * (w[1] ? 2 : 4) : 0);
        if (hs > len)
            break;
        if ((q = neu(u, EMR_CREATEDIBPATTERNBRUSHPT, 6 + ((len + 3) >> 2))) != 0) {
            q[0] = i + 1; q[1] = w[1];
            q[2] = 32; q[3] = hs; q[4] = 32 + hs; q[5] = len - hs;
            CopyMemory(q + 6, b, len);
        }
        break; }
    case 0x01F9:                        /* altes Muster: weisser Pinsel   */
        S4(EMR_CREATEBRUSHINDIRECT, frei(u) + 1, BS_SOLID, 0xFFFFFF, 0);
        break;
    case 0x06FF:
        i = frei(u);
        if (n >= 11)
            u->rgn[i] = w;
        break;
    case 0x0940:
        if (n == 9)
            patblt(u, p[8], p[7], p[6], p[5], L(0));
        else if (n > 8)
            dib(u, (const u8 *)(w + 8), (n - 8) * 2, p[7], p[6], p[5], p[4], p[3], p[2], p[5], p[4], TRUE, 0, L(0));
        break;
    case 0x0B41:
        if (n > 10)
            dib(u, (const u8 *)(w + 10), (n - 10) * 2, p[9], p[8], p[7], p[6], p[5], p[4], p[3], p[2], TRUE, 0, L(0));
        break;
    case 0x0F43:
        if (n > 11)
            dib(u, (const u8 *)(w + 11), (n - 11) * 2, p[10], p[9], p[8], p[7], p[6], p[5], p[4], p[3], FALSE, w[2], L(0));
        break;
    case 0x0D33:
        if (n > 9)
            dib(u, (const u8 *)(w + 9), (n - 9) * 2, p[8], p[7], p[6], p[5], p[4], p[3], p[6], p[5], FALSE, w[0], SRCCOPY);
        break;
    case 0x0626:                        /* Escape: MFCOMMENT              */
        if (w[0] == MFCOMMENT && n >= 2u + (w[1] + 1) / 2 &&
            (q = neu(u, EMR_GDICOMMENT, 1 + (w[1] + 3) / 4)) != 0) {
            q[0] = w[1];
            CopyMemory(q + 1, w + 2, w[1]);
        }
        break;
    case 0x0EEE:                        /* fertiger Satz (emf_roh)        */
        NEED(4);
        k = L(2);
        if (k >= 8 && k <= n * 2 && (q = neu(u, L(0), (k - 8) / 4)) != 0)
            CopyMemory(q, w + 4, k - 8);
        i = L(4);                       /* feste Schrift gewaehlt         */
        if (L(0) == EMR_SELECTOBJECT && k == 12 && (i & 0x1F) >= OEM_FIXED_FONT && (i & 0x1F) != DEFAULT_PALETTE)
            u->akt = GetStockObject(i & 0x1F), u->am = 1;
        break;
    }
}
u8 *wmf2emf(const u8 *w, u32 n, BOOL kopf, const RECT *frame, HDC ref, u32 *len, u32 *saetze, u32 *griffe)
{
    struct um *u = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*u));
    u32 i, *q, k;
    u8 *r;
    if (!u)
        return 0;
    u->nh = 1;
    u->am = 1;
    u->dc = CreateCompatibleDC(0);
    i = 0;
    if (kopf) {                         /* Windows-Metadatei: ihr Fenster
                                           fuellt den Rahmen              */
        int sw = GetDeviceCaps(ref, HORZRES), sh = GetDeviceCaps(ref, VERTRES);
        int mw = GetDeviceCaps(ref, HORZSIZE) * 100, mh = GetDeviceCaps(ref, VERTSIZE) * 100;
        int x = MulDiv(frame->left, sw, mw), y = MulDiv(frame->top, sh, mh);
        int cx = MulDiv(frame->right, sw, mw) - x, cy = MulDiv(frame->bottom, sh, mh) - y;
        i = 18;
        S1(EMR_SETMAPMODE, MM_ANISOTROPIC);
        S2(EMR_SETVIEWPORTORGEX, x, y);
        S2(EMR_SETVIEWPORTEXTEX, cx, cy);
        S2(EMR_SETWINDOWORGEX, 0, 0);
        S2(EMR_SETWINDOWEXTEX, cx, cy);
        u->o.vx = x;
        u->o.vy = y;
    }
    for (; i + 6 <= n; i += k * 2) {
        k = *(const u32 *)(w + i);
        if (k < 3 || k > (n - i) / 2 || !*(const u16 *)(w + i + 4))
            break;
        ein(u, *(const u16 *)(w + i + 4), (const u16 *)(w + i + 6), k - 3);
    }
    if ((q = neu(u, EMR_EOF, 3)) != 0)
        q[1] = 16, q[2] = 20;
    for (i = 0; i < 256; i++)
        if (u->font[i])
            DeleteObject(u->font[i]);
    DeleteDC(u->dc);
    r = u->b;
    if (u->voll && r) {
        HeapFree(GetProcessHeap(), 0, r);
        r = 0;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    *len = u->n;
    *saetze = u->z;
    *griffe = u->nh;
    HeapFree(GetProcessHeap(), 0, u);
    return r;
}
