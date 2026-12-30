/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Inhalt der Zwischenablage fuer eigene Programme zeigen und
 * als Bytes herausgeben (apps/guiclip.c, docs/GUI-NATIV.md
 * "Zwischenablage"). Erster Kunde: CLIPBRD.EXE.
 *
 * Bilder, Metadateien und Daten, die erst auf Anfrage entstehen, gibt es
 * nur als Griffe in der Oberflaeche. Ein eigenes Programm bekommt sie nicht
 * in die Hand, sondern
 * - laesst sie zeichnen: GnClipDraw in seinen DC, Masse mit GnClipExtent;
 * - liest und setzt sie in Dateiform: GnClipFSize/FGet/FPut. Das ist je
 *   Format die Form, in der sie auch in .CLP-Dateien stehen (Programmer's
 *   Reference zu Windows 3.1, Band 4, Kapitel 2), feste 16-Bit-Felder:
 *     CF_BITMAP       BITMAP (14 Byte, Zeiger 0), dahinter die Bits
 *     CF_METAFILEPICT METAFILEPICT (8 Byte, Griff 0), dahinter die Saetze
 *     CF_PALETTE      LOGPALETTE
 *     alles andere    die Daten selbst, wie GnClipGet
 *
 * Metadateien spielt WIN16.DLL ab (g16x.c); w16_need() holt sie, falls noch
 * kein Win16-Programm lief (Metadatei aus einer .CLP).
 *
 * Modell large mit -zc -zt0 -zdp wie clipbd.c (nichts in DGROUP).
 */
#include "gui.h"

WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
BOOL  API GlobalUnlock(WORD h);
DWORD API GlobalSize(WORD h);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
void  API GetClientRect(HWND h, LPRECT r);
BOOL  API DeleteObject(HGDIOBJ o);
HGDIOBJ API GetStockObject(short i);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
short API GetDeviceCaps(HDC h, short i);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
BOOL  API Rectangle(HDC h, short l, short t, short r, short b);
HBRUSH API CreateSolidBrush(DWORD c);
short API SaveDC(HDC h);
BOOL  API RestoreDC(HDC h, short n);
short API SetMapMode(HDC h, short m);
DWORD API SetWindowExt(HDC h, short x, short y);
DWORD API SetViewportOrg(HDC h, short x, short y);
DWORD API SetViewportExt(HDC h, short x, short y);
BOOL  API LPtoDP(HDC h, POINT FAR *p, short n);
short API MulDiv(short a, short b, short c);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
WORD  API CreatePalette(const void FAR *lp);
WORD  API GetPaletteEntries(WORD hp, WORD start, WORD n, void FAR *out);
HBITMAP API CreateBitmapIndirect(const void FAR *lp);
DWORD API SetBitmapBits(HBITMAP o, DWORD n, const void FAR *bits);
DWORD API GetBitmapBits(HBITMAP o, DWORD n, void FAR *bits);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
DWORD API GetTabbedTextExtent(HDC dc, LPCSTR s, short n, short nt, short FAR *tabs);
DWORD API TabbedTextOut(HDC dc, short x, short y, LPCSTR s, short n, short nt,
                        short FAR *tabs, short org);
short API SetDIBitsToDevice(HDC hd, short x, short y, short w, short h, short xs, short ys,
                            WORD start, WORD n, const void FAR *bits, const void FAR *bi, WORD use);
BOOL  API PlayMetaFile(HDC h, WORD mf);
WORD  API CopyMetaFile(WORD mf, LPCSTR name);
BOOL  API OpenClipboard(HWND h);
BOOL  API CloseClipboard(void);
HWND  API GetOpenClipboardWindow(void);
HWND  API GetClipboardOwner(void);
WORD  API GetClipboardData(WORD f);
WORD  API SetClipboardData(WORD f, WORD h);
BOOL  API IsClipboardFormatAvailable(WORD f);
BOOL  API GnClipPut(WORD f, DWORD total, DWORD off, const void FAR *p, WORD n);
DWORD API GnClipSize(WORD f);
WORD  API GnClipGet(WORD f, DWORD off, BYTE FAR *p, WORD n);
void clip_part(WORD h, DWORD off, BYTE FAR *p, WORD n, int put);        /* clipbd.c */

#define WM_PAINTCLIPBOARD 0x0309
#define WM_SIZECLIPBOARD  0x030B

#define CF_TEXT      1
#define CF_BITMAP    2
#define CF_META      3
#define CF_OEMTEXT   7
#define CF_DIB       8
#define CF_PALETTE   9
#define CF_OWNER     0x80
#define CF_DSPTEXT   0x81
#define CF_DSPBITMAP 0x82
#define CF_DSPMETA   0x83
#define MM_ISO       7
#define MM_ANISO     8
#define LINE         1000               /* Zeichen je Zeile, mehr nie     */

struct mfpict { short mm, x, y; WORD h; };
struct bmhdr { short type, w, h, wb; BYTE np, bpp; DWORD bits; };

static int is_text(WORD f) { return f == CF_TEXT || f == CF_OEMTEXT || f == CF_DSPTEXT; }
static int is_bmp(WORD f)  { return f == CF_BITMAP || f == CF_DSPBITMAP; }
static int is_meta(WORD f) { return f == CF_META || f == CF_DSPMETA; }

/* ---- Zugriff --------------------------------------------------------------- */
/* -> 0 ein anderer hat sie, 1 war offen, 2 hier geoeffnet (wieder zu) */
static int cb_open(HWND h)
{
    if (h && GetOpenClipboardWindow() == h)
        return 1;
    return OpenClipboard(h) ? 2 : 0;
}

/* Text s..e: Ende ist die 0, der Block oder 64 KB (Zeiger bleibt im Segment) */
static WORD tx_end(WORD h, LPCSTR s)
{
    DWORD n = GlobalSize(h);
    WORD room = 0xFFFFU - OFFOF(s);
    return OFFOF(s) + (n > room ? room : (WORD)n);
}
/* naechste Zeile ab *s: Laenge (hoechstens LINE), *s dahinter */
static WORD tx_line(LPCSTR FAR *s, WORD e)
{
    LPCSTR p = *s;
    WORD k, a = OFFOF(p);
    while (OFFOF(p) < e && *p && *p != '\r' && *p != '\n')
        p++;
    k = OFFOF(p) - a;
    if (OFFOF(p) < e && *p == '\r') p++;
    if (OFFOF(p) < e && *p == '\n') p++;
    *s = p;
    return k > LINE ? LINE : k;
}
static HGDIOBJ tx_font(HDC dc, WORD f)  /* OEM_FIXED_FONT, SYSTEM_FONT    */
{
    return SelectObject(dc, GetStockObject(f == CF_OEMTEXT ? 10 : 13));
}
static short tx_height(HDC dc)
{
    static short tm[16];
    GetTextMetrics(dc, (void FAR *)tm);
    return tm[0] + tm[4] > 0 ? tm[0] + tm[4] : 16;      /* mit Durchschuss */
}

/* Groesse einer Metadatei in Punkten; r: Fenster, wo sie keine nennt */
static void mf_size(HDC dc, const struct mfpict FAR *m, const RECT FAR *r,
                    short FAR *w, short FAR *h)
{
    static POINT p;
    short o;
    if (m->mm == MM_ISO || m->mm == MM_ANISO) {
        *w = r->right;
        *h = r->bottom;
        if (m->x > 0 && m->y > 0) {             /* 0,01 mm                */
            *w = MulDiv(m->x, GetDeviceCaps(dc, 88), 2540);
            *h = MulDiv(m->y, GetDeviceCaps(dc, 90), 2540);
        } else if (m->x < 0 && m->y < 0) {      /* nur das Verhaeltnis    */
            *h = MulDiv(r->right, m->y, m->x);
            if (*h > r->bottom) {
                *h = r->bottom;
                *w = MulDiv(r->bottom, m->x, m->y);
            }
        }
        return;
    }
    o = SaveDC(dc);
    SetMapMode(dc, m->mm);
    p.x = m->x;
    p.y = m->y;
    LPtoDP(dc, (POINT FAR *)&p, 1);
    RestoreDC(dc, o);
    *w = p.x < 0 ? -p.x : p.x;
    *h = p.y < 0 ? -p.y : p.y;
}

/* CF_OWNERDISPLAY: der Besitzer zeichnet selbst, Daten als globaler Block */
static BOOL to_owner(HWND h, WORD m, const void FAR *p, WORD n)
{
    HWND o = GetClipboardOwner();
    WORD g = o ? GlobalAlloc(0x2002, n) : 0;
    if (!g)
        return 0;
    fmemcpy((void FAR *)GlobalLock(g), p, n);
    GlobalUnlock(g);
    SendMessage(o, m, h, g);
    GlobalFree(g);
    return 1;
}

/* ---- Masse ------------------------------------------------------------------- */
/* Breite | Hoehe << 16 des Inhalts in Punkten, 0 = passt immer. Nach jeder
   Groessenaenderung rufen: ein Besitzer, der selbst zeichnet, erfaehrt
   dabei die Groesse des Fensters */
DWORD API GnClipExtent(HWND h, WORD f)
{
    static RECT r;
    static struct bmhdr b;
    long w = 0, y = 0;
    WORD d;
    HDC dc;
    int op;
    GetClientRect(h, (LPRECT)&r);
    if (f == CF_OWNER) {
        to_owner(h, WM_SIZECLIPBOARD, &r, sizeof(r));
        return 0;
    }
    if ((op = cb_open(h)) == 0)
        return 0;
    d = GetClipboardData(f);
    dc = GetDC(h);
    if (d && is_text(f)) {
        LPCSTR s = (LPCSTR)GlobalLock(d), a;
        if (s) {
            HGDIOBJ o = tx_font(dc, f);
            WORD e = tx_end(d, s), k;
            short lh = tx_height(dc);
            while (OFFOF(s) < e && *s) {
                a = s;
                if ((k = tx_line(&s, e)) != 0) {
                    k = LOWORD(GetTabbedTextExtent(dc, a, k, 0, 0));
                    if (k + 8L > w)
                        w = k + 8L;
                }
                y += lh;
            }
            SelectObject(dc, o);
            GlobalUnlock(d);
        }
    } else if (d && is_bmp(f)) {
        if (GetObject(d, sizeof(b), (void FAR *)&b)) {
            w = b.w;
            y = b.h;
        }
    } else if (d && f == CF_DIB) {
        const long FAR *q = (const long FAR *)GlobalLock(d);
        if (q) {
            w = q[1];
            y = q[2] < 0 ? -q[2] : q[2];
            GlobalUnlock(d);
        }
    } else if (d && is_meta(f)) {
        const struct mfpict FAR *m = (const struct mfpict FAR *)GlobalLock(d);
        short a, c;
        if (m) {
            mf_size(dc, m, &r, &a, &c);
            w = a;
            y = c;
            GlobalUnlock(d);
        }
    }
    ReleaseDC(h, dc);
    if (op == 2)
        CloseClipboard();
    if (w < 0) w = 0;
    if (w > 32000) w = 32000;
    if (y > 32000) y = 32000;
    return (DWORD)w | ((DWORD)y << 16);
}

/* ---- Zeichnen ------------------------------------------------------------------ */
static void dr_text(HDC dc, WORD f, WORD d, short x, short y0, const RECT FAR *c)
{
    LPCSTR s = (LPCSTR)GlobalLock(d), a;
    HGDIOBJ o;
    WORD e, k;
    long y = y0;
    short lh;
    if (!s)
        return;
    o = tx_font(dc, f);
    lh = tx_height(dc);
    e = tx_end(d, s);
    while (OFFOF(s) < e && *s && y < c->bottom) {
        a = s;
        k = tx_line(&s, e);
        if (k && y + lh > c->top)
            TabbedTextOut(dc, x + 4, (short)y, a, k, 0, 0, x + 4);
        y += lh;
    }
    SelectObject(dc, o);
    GlobalUnlock(d);
}
static void dr_bmp(HDC dc, WORD d, WORD pal, short x, short y)
{
    static struct bmhdr b;
    HDC m;
    HGDIOBJ o;
    if (!GetObject(d, sizeof(b), (void FAR *)&b) || !(m = CreateCompatibleDC(dc)))
        return;
    o = SelectObject(m, d);
    if (pal) {
        SelectPalette(m, pal, 0);
        RealizePalette(m);
    }
    BitBlt(dc, x, y, b.w, b.h, m, 0, 0, 0x00CC0020UL);
    SelectObject(m, o);
    DeleteDC(m);
}
static void dr_dib(HDC dc, WORD d, short x, short y)
{
    BYTE FAR *b = (BYTE FAR *)GlobalLock(d);
    WORD bpp, nc, h;
    if (!b)
        return;
    bpp = *(WORD FAR *)(b + 14);
    nc = *(WORD FAR *)(b + 32);                 /* biClrUsed              */
    if (!nc || nc > 256)
        nc = bpp <= 8 ? 1 << bpp : 0;
    h = *(WORD FAR *)(b + 8);
    SetDIBitsToDevice(dc, x, y, *(WORD FAR *)(b + 4), h, 0, 0, 0, h,
                      b + *(WORD FAR *)b + nc * 4, b, 0);
    GlobalUnlock(d);
}
static BOOL dr_meta(HWND h, HDC dc, WORD d, short x, short y)
{
    static RECT r;
    const struct mfpict FAR *m;
    short w, hh, o;
    if (!w16_need() || !(m = (const struct mfpict FAR *)GlobalLock(d)))
        return 0;
    GetClientRect(h, (LPRECT)&r);
    mf_size(dc, m, &r, &w, &hh);
    o = SaveDC(dc);
    SetMapMode(dc, m->mm);
    SetViewportOrg(dc, x, y);
    if (m->mm == MM_ISO || m->mm == MM_ANISO) {
        if (m->mm == MM_ISO && m->x && m->y)
            SetWindowExt(dc, m->x < 0 ? -m->x : m->x, m->y < 0 ? -m->y : m->y);
        SetViewportExt(dc, w, hh);
    }
    PlayMetaFile(dc, m->h);
    RestoreDC(dc, o);
    GlobalUnlock(d);
    return 1;
}
/* 16 Felder je Zeile, das Fenster fuellend */
static void dr_pal(HWND h, HDC dc, WORD d)
{
    static RECT r;
    static WORD n;
    WORD i, rows;
    n = 0;
    if (!GetObject(d, sizeof(n), (void FAR *)&n) || !n)
        return;
    GetClientRect(h, (LPRECT)&r);
    if (n > 256) n = 256;
    rows = (n + 15) >> 4;
    for (i = 0; i < n; i++) {
        HBRUSH b = CreateSolidBrush(0x01000000UL | i);  /* PALETTEINDEX   */
        HGDIOBJ o = SelectObject(dc, b);
        short x = (i & 15) * (r.right >> 4), y = (i >> 4) * (r.bottom / rows);
        Rectangle(dc, x, y, x + (r.right >> 4) + 1, y + r.bottom / rows + 1);
        SelectObject(dc, o);
        DeleteObject(b);
    }
}

/* Format f in den DC des Fensters h zeichnen, linke obere Ecke bei x, y
   (Bildlauf: negativ); clip = was neu zu zeichnen ist.
   -> 1 gezeichnet, 0 nicht da oder nicht darstellbar, -1 ein anderes
   Programm hat die Ablage gerade offen */
short API GnClipDraw(HWND h, HDC dc, WORD f, short x, short y, const RECT FAR *clip)
{
    WORD d, pal = 0, old = 0;
    short rc = 1;
    int op;
    if (!clip)
        return 0;
    if (f == CF_OWNER) {
        static struct { HDC dc; BOOL er; RECT r; BYTE res[20]; } ps;
        ps.dc = dc;
        ps.er = 0;
        ps.r = *clip;
        return to_owner(h, WM_PAINTCLIPBOARD, &ps, sizeof(ps));
    }
    if ((op = cb_open(h)) == 0)
        return -1;
    if (!is_text(f) && IsClipboardFormatAvailable(CF_PALETTE) &&
        (pal = GetClipboardData(CF_PALETTE)) != 0) {
        old = SelectPalette(dc, pal, 0);
        RealizePalette(dc);
    }
    d = GetClipboardData(f);
    if (!d)
        rc = 0;
    else if (is_text(f))
        dr_text(dc, f, d, x, y, clip);
    else if (is_bmp(f))
        dr_bmp(dc, d, pal, x, y);
    else if (f == CF_DIB)
        dr_dib(dc, d, x, y);
    else if (is_meta(f))
        rc = dr_meta(h, dc, d, x, y);
    else if (f == CF_PALETTE)
        dr_pal(h, dc, d);
    else
        rc = 0;
    if (old)
        SelectPalette(dc, old, 0);
    if (op == 2)
        CloseClipboard();
    return rc;
}

/* ---- Dateiform: lesen ------------------------------------------------------------ */
static BYTE fh[14];                     /* Kopf vor den Daten             */
static WORD f_hl, f_h, f_fmt;           /* Kopflaenge, Block, Format      */
static BYTE f_own;                      /* Block gehoert uns              */
static DWORD f_n;                       /* Byte im Block                  */

/* clipbd.c: Inhalt aendert sich oder die Ablage geht zu */
void clip_ffree(void)
{
    if (f_own && f_h)
        GlobalFree(f_h);
    f_h = f_fmt = 0;
    f_own = 0;
}
static int is_flat(WORD f) { return is_bmp(f) || is_meta(f) || f == CF_PALETTE; }

static BOOL flat(WORD f)
{
    WORD d;
    if (f_h && f_fmt == f)
        return 1;
    clip_ffree();
    d = GetClipboardData(f);
    if (!d)
        return 0;
    if (is_bmp(f)) {
        struct bmhdr FAR *b = (struct bmhdr FAR *)fh;
        if (!GetObject(d, 14, b))
            return 0;
        b->bits = 0;
        f_hl = 14;
        f_n = (DWORD)b->wb * b->h * b->np;
        if (!f_n || !(f_h = GlobalAlloc(0x0042, f_n)))
            return 0;
        f_own = 1;
        GetBitmapBits(d, f_n, (void FAR *)GlobalLock(f_h));
        GlobalUnlock(f_h);
    } else if (is_meta(f)) {
        struct mfpict FAR *m = (struct mfpict FAR *)GlobalLock(d);
        WORD mf;
        const WORD FAR *w;
        if (!m)
            return 0;
        fmemcpy(fh, m, 8);
        mf = m->h;
        GlobalUnlock(d);
        ((struct mfpict FAR *)fh)->h = 0;
        f_hl = 8;
        w = mf ? (const WORD FAR *)GlobalLock(mf) : 0;
        if (!w)
            return 0;
        if (*w == 2 && w16_need()) {            /* aus einer Datei: als   */
            mf = CopyMetaFile(mf, 0);           /* Speicher-Metadatei     */
            f_own = 1;
        }
        f_h = mf;
        f_n = mf ? GlobalSize(mf) : 0;
    } else {                                    /* CF_PALETTE             */
        static WORD n;
        WORD FAR *p;
        n = 0;
        if (!GetObject(d, sizeof(n), (void FAR *)&n) || !n || n > 256)
            return 0;
        f_hl = 0;
        f_n = 4 + n * 4;
        if (!(f_h = GlobalAlloc(0x0042, f_n)))
            return 0;
        f_own = 1;
        p = (WORD FAR *)GlobalLock(f_h);
        p[0] = 0x300;
        p[1] = n;
        GetPaletteEntries(d, 0, n, p + 2);
        GlobalUnlock(f_h);
    }
    f_fmt = f;
    return f_h != 0;
}

DWORD API GnClipFSize(WORD f)
{
    if (!is_flat(f))
        return GnClipSize(f);
    return flat(f) ? f_hl + f_n : 0;
}

WORD API GnClipFGet(WORD f, DWORD off, BYTE FAR *p, WORD n)
{
    WORD k = 0;
    if (!is_flat(f))
        return GnClipGet(f, off, p, n);
    if (!flat(f) || off >= f_hl + f_n)
        return 0;
    if (n > f_hl + f_n - off)
        n = (WORD)(f_hl + f_n - off);
    if (off < f_hl) {
        k = f_hl - (WORD)off;
        if (k > n)
            k = n;
        fmemcpy(p, fh + (WORD)off, k);
    }
    if (n > k)
        clip_part(f_h, off + k - f_hl, p + k, n - k, 0);
    return n;
}

/* ---- Dateiform: setzen ----------------------------------------------------------- */
static BYTE ph[14];
static WORD p_h, p_fmt;                 /* Block im Aufbau                */

static void p_drop(void)
{
    if (p_h)
        GlobalFree(p_h);
    p_h = 0;
}

/* Griff aus Kopf ph und Block p_h (n Byte), 0 = passt nicht. Ein Bild mit
   anderer Farbtiefe als die Anzeige gilt nicht, dafuer liegt CF_DIB dabei */
static WORD p_make(WORD f, DWORD n)
{
    void FAR *q = (void FAR *)GlobalLock(p_h);
    WORD r = 0;
    if (!q)
        return 0;
    if (is_bmp(f)) {
        struct bmhdr FAR *b = (struct bmhdr FAR *)ph;
        HDC dc = GetDC(0);
        short pl = GetDeviceCaps(dc, 14), bp = GetDeviceCaps(dc, 12);
        ReleaseDC(0, dc);
        if (b->w <= 0 || b->h <= 0 || !b->np || !b->bpp ||
            b->wb != (short)((((DWORD)b->w * b->bpp + 15) >> 4) << 1) || b->wb <= 0 ||
            n < (DWORD)b->wb * b->h * b->np ||
            !((b->np == 1 && b->bpp == 1) || (b->np == pl && b->bpp == bp)))
            return 0;
        b->bits = 0;
        if ((r = CreateBitmapIndirect(b)) != 0)
            SetBitmapBits(r, n, q);
    } else if (is_meta(f)) {
        const WORD FAR *w = q;
        struct mfpict FAR *m;
        if (n < 18 || (w[0] != 1 && w[0] != 2) || w[1] != 9 ||
            (w[2] != 0x0300 && w[2] != 0x0100))
            return 0;
        if (!(r = GlobalAlloc(0x2042, 8)))
            return 0;
        m = (struct mfpict FAR *)GlobalLock(r);
        fmemcpy(m, ph, 8);
        m->h = p_h;                             /* gehoert jetzt der Ablage */
        GlobalUnlock(r);
        p_h = 0;
        return r;
    } else {
        const WORD FAR *w = q;
        if (n >= 8 && w[1] && w[1] <= 256 && n >= 4 + (DWORD)w[1] * 4)
            r = CreatePalette(q);
    }
    GlobalUnlock(p_h);
    return r;
}

/* wie GnClipPut: Stuecke mit off steigend ab 0, das erste mit dem Kopf */
BOOL API GnClipFPut(WORD f, DWORD total, DWORD off, const void FAR *p, WORD n)
{
    WORD hl = is_bmp(f) ? 14 : is_meta(f) ? 8 : 0, k = 0, h;
    if (!is_flat(f))
        return GnClipPut(f, total, off, p, n);
    if (!off)
        p_drop();
    if (total <= hl || total > 0x3FFFF0UL || off > total || n > total - off ||
        (!off && n < hl) || (off && off < hl))
        return 0;
    if (!off) {
        p_h = GlobalAlloc(0x2042, total - hl);
        p_fmt = f;
        fmemcpy(ph, p, hl);
        k = hl;
    }
    if (!p_h || p_fmt != f)
        return 0;
    if (n > k)
        clip_part(p_h, off + k - hl, (BYTE FAR *)p + k, n - k, 1);
    if (off + n < total)
        return 1;
    h = p_make(f, total - hl);
    p_drop();
    if (!h)
        return 0;
    if (SetClipboardData(f, h))
        return 1;
    if (is_meta(f)) {
        GlobalFree(((struct mfpict FAR *)GlobalLock(h))->h);
        GlobalFree(h);
    } else
        DeleteObject(h);
    return 0;
}
