/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MSVIDEO (Video fuer Windows 1.1) als eingebautes Modul
 * (docs/MULTIMEDIA.md Stufe 4 Schritt 2).
 *
 * DrawDib zeichnet DIBs ueber StretchDIBits (unverdichtet und RLE8, wie
 * GDI sie kennt); eigene Palette je DrawDib-Griff aus der Farbtabelle des
 * letzten Bildes oder per DrawDibSetPalette. Verdichtete Bilder gehen
 * durch die eigenen Dekoder gleich auf den Bildschirm (wie avi.c), fremde
 * Formate durch einen Dekompressor aus ICLocate.
 *
 * Dekompressoren (IC*, Stufe 7): eigene fuer RLE8, MS Video 1 und Cinepak
 * (vdec.c), Funktionen des Programms (ICOpenFunction, ICInstall) und
 * Treiber aus SYSTEM.INI [Drivers] VIDC.xxxx (idrv.c). Verdichten koennen
 * nur fremde. AVI spielt MCI (gui/avi.c), MCIWnd steht in mciwnd.c.
 *
 * Aufnahme (video*): es gibt keine Aufnahmekarte, die Funktionen melden
 * das nur. Ohne sie endete ein Programm, das bloss danach fragt.
 *
 * Ordinalzahlen aus der Exportliste von Wine (dlls/msvideo.dll16, nur
 * nachgelesen); Verhalten nach der Doku des Video-for-Windows-SDK.
 * Liegt eine MSVIDEO.DLL im Suchweg, geht sie vor (exports.c, wie OLE).
 *
 * Modell large mit -zc -zt0 -zdp wie wing.c (nichts in DGROUP).
 */
#include "gui.h"
#include "vdec.h"
#include "idrv.h"

short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys,
                        short ws, short hs, const void FAR *bits, const void FAR *bi,
                        WORD use, DWORD rop);
WORD  API CreatePalette(const void FAR *lp);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
BOOL  API DeleteObject(HGDIOBJ o);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
short API GetPrivateProfileString(LPCSTR s, LPCSTR k, LPCSTR d, LPSTR o, short n, LPCSTR f);
short API GetDeviceCaps(HDC h, short i);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC d);

#define SRCCOPY       0x00CC0020UL
#define NDD           8                 /* DrawDib-Griffe                 */
#define DDF_UPDATE    0x0002
#define DDF_DONTDRAW  0x0010
#define ICERR_OK          0L
#define ICERR_UNSUPPORTED (-1L)
#define ICERR_BADFORMAT   (-2L)
#define ICERR_MEMORY      (-3L)
#define ICERR_BADPARAM    (-6L)
#define ICERR_BADHANDLE   (-8L)
#define FCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | \
                         ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#define VIDC          FCC('v', 'i', 'd', 'c')

static struct {
    BYTE  used, own;                    /* own: Palette selbst angelegt   */
    WORD  pal;
    WORD  nc;                           /* Farben in ct                   */
    BYTE  ct[1024];
    WORD  vs;                           /* Dekoder (struct vdec), 0: keiner */
    WORD  hic;                          /* fremder Dekompressor           */
    WORD  gh;                           /* dessen Bild (GlobalAlloc)      */
    BYTE  key[20];                      /* Format, zu dem sie gehoeren (ab biWidth) */
    WORD  task;                         /* wem der Griff gehoert          */
} dd[NDD];

DWORD API ICClose(WORD h);
static BOOL dd_comp(WORD i, HDC dc, const RECT FAR *d, const RECT FAR *q,
                    const BYTE FAR *bi, const void FAR *bits, WORD fl);

DWORD API VideoForWindowsVersion(void)
{
    return 0x010AUL;                    /* 1.10                           */
}

/* ---- DrawDib ------------------------------------------------------------- */
WORD API DrawDibOpen(void)
{
    WORD i;
    for (i = 0; i < NDD; i++)
        if (!dd[i].used) {
            fmemset(&dd[i], 0, sizeof(dd[i]));
            dd[i].used = 1;
            dd[i].task = cur_task;
            return i + 1;
        }
    return 0;
}
static int bdiff(const BYTE FAR *a, const BYTE FAR *b, WORD n)
{
    while (n--)
        if (*a++ != *b++)
            return 1;
    return 0;
}
static int dd_ok(WORD h)
{
    return h >= 1 && h <= NDD && dd[h - 1].used;
}
static void dd_nopal(WORD i)
{
    if (dd[i].pal && dd[i].own)
        DeleteObject(dd[i].pal);
    dd[i].pal = 0;
    dd[i].own = 0;
}
static void dd_nodec(WORD i)             /* Dekoder freigeben              */
{
    if (dd[i].vs) {
        vd_free((struct vdec FAR *)MKFP(dd[i].vs, 0));
        seg_del(dd[i].vs);
    }
    if (dd[i].hic)
        ICClose(dd[i].hic);
    if (dd[i].gh)
        GlobalFree(dd[i].gh);
    dd[i].vs = dd[i].hic = dd[i].gh = 0;
}
BOOL API DrawDibClose(WORD h)
{
    if (!dd_ok(h))
        return 0;
    dd_nopal(h - 1);
    dd_nodec(h - 1);
    dd[h - 1].used = 0;
    return 1;
}
/* Farbtabelle eines 8-Bit-DIB merken (fuer DrawDibGetPalette/Realize) */
static void dd_take(WORD i, const BYTE FAR *bi)
{
    WORD bpp = *(const WORD FAR *)(bi + 14), n;
    DWORD hs = *(const DWORD FAR *)bi;
    if (bpp > 8 || hs < 40)
        return;
    n = (WORD)*(const DWORD FAR *)(bi + 32);
    if (!n || n > (1u << bpp))
        n = 1u << bpp;
    if (n == dd[i].nc && !bdiff(dd[i].ct, bi + (WORD)hs, n * 4))
        return;
    fmemcpy(dd[i].ct, bi + (WORD)hs, n * 4);
    dd[i].nc = n;
    if (dd[i].own)                      /* eigene Palette neu anlegen     */
        dd_nopal(i);
}
BOOL API DrawDibBegin(WORD h, HDC dc, short dxd, short dyd, const BYTE FAR *bi,
                      short dxs, short dys, WORD fl)
{
    (void)dc; (void)dxd; (void)dyd; (void)dxs; (void)dys; (void)fl;
    if (!dd_ok(h))
        return 0;
    if (bi)
        dd_take(h - 1, bi);
    return 1;
}
BOOL API DrawDibEnd(WORD h)
{
    return dd_ok(h);
}
BOOL API DrawDibStart(WORD h, DWORD rate)
{
    (void)rate;
    return dd_ok(h);
}
BOOL API DrawDibStop(WORD h)
{
    return dd_ok(h);
}
static WORD ctlen(const BYTE FAR *bi)   /* Farben hinter dem Kopf         */
{
    WORD bpp = *(const WORD FAR *)(bi + 14), n;
    if (bpp > 8)
        return 0;
    n = (WORD)*(const DWORD FAR *)(bi + 32);
    return n && n <= (1u << bpp) ? n : 1u << bpp;
}
/* Ziel/Quelle -1 = volle Groesse; ohne Bits stehen sie hinter der
   Farbtabelle. DDF_UPDATE ohne Kopf: das zuletzt dekodierte Bild noch
   einmal (nur verdichtete werden gemerkt) */
BOOL API DrawDibDraw(WORD h, HDC dc, short xd, short yd, short dxd, short dyd,
                     const BYTE FAR *bi, const void FAR *bits,
                     short xs, short ys, short dxs, short dys, WORD fl)
{
    DWORD comp;
    WORD bpp;
    short w, ht;
    RECT d, q;
    if (!dd_ok(h))
        return 0;
    if (!bi) {
        if (!(fl & DDF_UPDATE))
            return 0;
        if (!dd[h - 1].vs)              /* nichts gemerkt: nichts zu tun  */
            return 1;
        comp = 2;
        w = (short)((struct vdec FAR *)MKFP(dd[h - 1].vs, 0))->w;
        ht = (short)((struct vdec FAR *)MKFP(dd[h - 1].vs, 0))->h;
    } else {
        if (*(const DWORD FAR *)bi < 40)
            return 0;
        comp = *(const DWORD FAR *)(bi + 16);
        bpp = *(const WORD FAR *)(bi + 14);
        if (comp == 1 && bpp != 8)
            return 0;
        dd_take(h - 1, bi);
        w = (short)*(const DWORD FAR *)(bi + 4);
        ht = (short)*(const DWORD FAR *)(bi + 8);
        if (ht < 0)
            ht = -ht;
        if (!bits && !(fl & DDF_UPDATE))
            bits = bi + *(const WORD FAR *)bi + ctlen(bi) * 4;
    }
    if (dxs < 0) dxs = w;
    if (dys < 0) dys = ht;
    if (dxd < 0) dxd = dxs;
    if (dyd < 0) dyd = dys;
    if (dd[h - 1].pal) {
        SelectPalette(dc, dd[h - 1].pal, 0);
        RealizePalette(dc);
    }
    if (comp > 1) {
        d.left = xd; d.top = yd; d.right = dxd; d.bottom = dyd;
        q.left = xs; q.top = ys; q.right = dxs; q.bottom = dys;
        return dd_comp(h - 1, dc, &d, &q, bi, bits, fl);
    }
    if (!bits || (fl & DDF_DONTDRAW))
        return 1;
    return StretchDIBits(dc, xd, yd, dxd, dyd, xs, ys, dxs, dys, bits, bi, 0, SRCCOPY) != 0;
}
/* Palette des Griffs: gesetzt oder aus der Farbtabelle angelegt */
static WORD dd_pal(WORD i)
{
    if (!dd[i].pal && dd[i].nc) {
        static BYTE lp[4 + 1024];
        WORD k;
        *(WORD FAR *)lp = 0x300;
        *(WORD FAR *)(lp + 2) = dd[i].nc;
        for (k = 0; k < dd[i].nc; k++) {
            lp[4 + k * 4] = dd[i].ct[k * 4 + 2];
            lp[5 + k * 4] = dd[i].ct[k * 4 + 1];
            lp[6 + k * 4] = dd[i].ct[k * 4];
            lp[7 + k * 4] = 0;
        }
        dd[i].pal = CreatePalette(lp);
        dd[i].own = dd[i].pal != 0;
    }
    return dd[i].pal;
}
WORD API DrawDibGetPalette(WORD h)
{
    return dd_ok(h) ? dd_pal(h - 1) : 0;
}
BOOL API DrawDibSetPalette(WORD h, WORD pal)
{
    if (!dd_ok(h))
        return 0;
    dd_nopal(h - 1);
    dd[h - 1].pal = pal;
    return 1;
}
WORD API DrawDibRealize(WORD h, HDC dc, BOOL bg)
{
    WORD p;
    if (!dd_ok(h) || !dc || (p = dd_pal(h - 1)) == 0)
        return 0;
    SelectPalette(dc, p, bg);
    return RealizePalette(dc);
}
WORD API DrawDibProfileDisplay(const BYTE FAR *bi)
{
    (void)bi;
    return 0;
}

/* ---- Dekompressoren ------------------------------------------------------ */
#define NIC           16
#define NINST         8
#define ICM_GETINFO                0x5002
#define ICM_GETDEFAULTQUALITY      0x501E
#define ICM_COMPRESS_QUERY         0x4006
#define ICM_COMPRESS               0x4008
#define ICM_DECOMPRESS_GET_FORMAT  0x400A
#define ICM_DECOMPRESS_QUERY       0x400B
#define ICM_DECOMPRESS_BEGIN       0x400C
#define ICM_DECOMPRESS             0x400D
#define ICM_DECOMPRESS_END         0x400E
#define ICM_DRAW_BEGIN             0x400F
#define ICM_DECOMPRESS_SET_PALETTE 0x401D
#define ICM_DECOMPRESS_GET_PALETTE 0x401E
#define ICM_DRAW_QUERY             0x401F
#define ICM_DRAW                   0x4021
#define ICM_DECOMPRESSEX_BEGIN     0x403C
#define ICM_DECOMPRESSEX_QUERY     0x403D
#define ICM_DECOMPRESSEX           0x403E
#define ICM_DECOMPRESSEX_END       0x403F
#define ICMODE_COMPRESS       1
#define ICMODE_DECOMPRESS     2
#define ICMODE_FASTDECOMPRESS 3
#define ICMODE_FASTCOMPRESS   5
#define ICMODE_DRAW           8
#define ICDECOMPRESS_NULLFRAME 0x10000000UL
#define VIDCF_TEMPORAL        4
#define ICINFO_SIZE           296       /* 6 DWORD, 16 + 128 + 128 Zeichen */

#define IC_OWN 1                        /* eigener Dekoder                */
#define IC_FN  2                        /* Funktion des Programms         */
#define IC_DRV 3                        /* Treiber (idrv.c)               */
static struct {
    BYTE  kind;                         /* 0 = frei                       */
    BYTE  own;                          /* IC_OWN: Platz in ow[]          */
    WORD  task, inst;                   /* wem es gehoert                 */
    WORD  drv;                          /* IC_DRV: Griff                  */
    void  FAR *fn;
    DWORD id;
    DWORD hand;
    WORD  vs;                           /* IC_OWN: struct vdec            */
    WORD  obpp;                         /* Punkte der Ausgabe             */
    BYTE  haspal;                       /* DECOMPRESS_SET_PALETTE         */
    WORD  ps;                           /* Farbtabelle B-G-R-0 (1024 Byte)
                                           und eine Zeile der Ausgabe     */
} ic[NIC];
static struct { DWORD type, hand; void FAR *fn; WORD task; } inst[NINST];  /* ICInstall */
static const struct { DWORD hand; char name[16]; char desc[40]; } __far ow[3] = {
    { FCC('m', 'r', 'l', 'e'), "AT-DOS RLE", "AT-DOS RLE (8 Bit)" },
    { FCC('m', 's', 'v', 'c'), "AT-DOS Video 1", "AT-DOS Video 1 (8/16 Bit)" },
    { FCC('c', 'v', 'i', 'd'), "AT-DOS Cinepak", "AT-DOS Cinepak" },
};
#define VS(i)  ((struct vdec FAR *)MKFP(ic[i].vs, 0))
#define PS(i)  ((BYTE FAR *)MKFP(ic[i].ps, 0))

static DWORD dwat(const BYTE FAR *p, WORD o) { return *(const DWORD FAR *)(p + o); }
static WORD  wat(const BYTE FAR *p, WORD o) { return *(const WORD FAR *)(p + o); }
static DWORD lcase(DWORD f)
{
    WORD i;
    BYTE FAR *b = (BYTE FAR *)&f;
    for (i = 0; i < 4; i++)
        if (b[i] >= 'A' && b[i] <= 'Z')
            b[i] += 32;
    return f;
}
/* eigener Dekoder zu einer Kennung bzw. zu CO_*: Platz + 1 */
static WORD own_of(DWORD f)
{
    f = lcase(f);
    if (f == FCC('c', 'r', 'a', 'm') || f == FCC('w', 'h', 'a', 'm'))
        return 2;
    if (f == ow[0].hand || f == 1)
        return 1;
    return f == ow[1].hand ? 2 : f == ow[2].hand ? 3 : 0;
}
static WORD own_co(WORD co)
{
    return co == CO_RLE8 ? 1 : co == CO_CRAM8 || co == CO_CRAM16 ? 2 :
           co == CO_CVID || co == CO_CVID8 ? 3 : 0;
}
/* Speicher ueber Segmentgrenzen (Kacheln wie GlobalAlloc, __AHINCR 8) */
static BYTE FAR *hptr(const void FAR *b, DWORD off)
{
    off += OFFOF(b);
    return (BYTE FAR *)MKFP(SELOF(b) + ((WORD)(off >> 16) << 3), (WORD)off);
}
/* n Byte (unter 64 KB) nach b + off bzw. von dort */
static void hput(void FAR *b, DWORD off, const BYTE FAR *s, WORD n)
{
    WORD k = (WORD)(off + OFFOF(b));
    k = 0 - k;                          /* Rest bis zur Grenze            */
    if (k && k < n) {
        fmemcpy(hptr(b, off), s, k);
        off += k;
        s += k;
        n -= k;
    }
    fmemcpy(hptr(b, off), s, n);
}
/* verdichtetes Bild durch den Dekoder; ueber eine Segmentgrenze hinweg
   erst an ein Stueck kopieren */
static LONG feed(struct vdec FAR *V, const void FAR *bits, DWORD len)
{
    WORD t, k, n = (WORD)len;
    if (!len || !bits)                  /* leeres Bild: das vorige bleibt */
        return ICERR_OK;
    if (len > 0xFF00UL)
        return ICERR_BADPARAM;
    if ((DWORD)OFFOF(bits) + n <= 0x10000UL) {
        vd_frame(V, (const BYTE FAR *)bits, n);
        return ICERR_OK;
    }
    if ((t = seg_new(n)) == 0)
        return ICERR_MEMORY;
    k = 0 - OFFOF(bits);
    fmemcpy(MKFP(t, 0), bits, k);
    fmemcpy(MKFP(t, k), hptr(bits, k), n - k);
    vd_frame(V, (const BYTE FAR *)MKFP(t, 0), n);
    seg_del(t);
    return ICERR_OK;
}
static DWORD dibsize(WORD w, WORD h, WORD bpp)
{
    return ((((DWORD)w * bpp + 31) >> 5) << 2) * h;
}
static WORD habs(const BYTE FAR *b)
{
    long h = (long)dwat(b, 8);
    return (WORD)(h < 0 ? -h : h);
}
/* Farbtabelle (256 x B-G-R-0) aus dem Kopf; keine: grau (Cinepak 8 Bit)
   bzw. Windows-Farben und Wuerfel 6x6x6 */
static void stdpal(BYTE FAR *o)
{
    static const BYTE __far s[20][3] = {
        { 0, 0, 0 }, { 0, 0, 128 }, { 0, 128, 0 }, { 0, 128, 128 }, { 128, 0, 0 },
        { 128, 0, 128 }, { 128, 128, 0 }, { 192, 192, 192 }, { 192, 220, 192 },
        { 240, 202, 166 }, { 240, 251, 255 }, { 164, 160, 160 }, { 128, 128, 128 },
        { 0, 0, 255 }, { 0, 255, 0 }, { 0, 255, 255 }, { 255, 0, 0 }, { 255, 0, 255 },
        { 255, 255, 0 }, { 255, 255, 255 }
    };
    WORD i, r, g, b;
    fmemset(o, 0, 1024);
    for (i = 0; i < 10; i++) {
        fmemcpy(o + i * 4, s[i], 3);
        fmemcpy(o + (246 + i) * 4, s[10 + i], 3);
    }
    o += 40;
    for (r = 0; r < 256; r += 51)
        for (g = 0; g < 256; g += 51)
            for (b = 0; b < 256; b += 51, o += 4) {
                o[0] = (BYTE)b; o[1] = (BYTE)g; o[2] = (BYTE)r;
            }
    for (i = 0; i < 20; i++, o += 4)    /* Rest: Grautoene                */
        o[0] = o[1] = o[2] = (BYTE)(8 + i * 12);
}
static int getct(const BYTE FAR *bi, BYTE FAR *o)       /* 0 = leer       */
{
    WORD n = ctlen(bi), i;
    const BYTE FAR *c = bi + wat(bi, 0);
    fmemset(o, 0, 1024);
    fmemcpy(o, c, n * 4);
    for (i = 0; i < n * 4; i++)
        if (o[i])
            return 1;
    return 0;
}
static void inct(WORD co, const BYTE FAR *bi, BYTE FAR *o)
{
    WORD i;
    if (!getct(bi, o) && co == CO_CVID8)
        for (i = 0; i < 256; i++)
            o[i * 4] = o[i * 4 + 1] = o[i * 4 + 2] = (BYTE)i;
}
#define ISIDX(co) ((co) == CO_RLE8 || (co) == CO_CRAM8 || (co) == CO_CVID8)

/* passt das Format zu diesem Dekoder, das Ziel zum Bild? */
static LONG own_query(WORD i, const BYTE FAR *in, const BYTE FAR *out)
{
    WORD co, b;
    if (!in || dwat(in, 0) < 40)
        return ICERR_BADPARAM;
    co = vd_codec(in);
    if (own_co(co) != ic[i].own + 1u || !dwat(in, 4) || dwat(in, 4) > 4096 ||
        !dwat(in, 8) || dwat(in, 8) > 4096)
        return ICERR_BADFORMAT;
    if (!out)
        return ICERR_OK;
    b = wat(out, 14);
    if (dwat(out, 0) < 40 || dwat(out, 16) || (b != 8 && b != 16 && b != 24 && b != 32) ||
        dwat(out, 4) != dwat(in, 4) || habs(out) != habs(in))
        return ICERR_BADFORMAT;
    return ICERR_OK;
}
static void own_end(WORD i)
{
    if (ic[i].vs) {
        vd_free(VS(i));
        seg_del(ic[i].vs);
    }
    ic[i].vs = 0;
}
static LONG own_begin(WORD i, const BYTE FAR *in, const BYTE FAR *out)
{
    LONG r;
    WORD b, w;
    BYTE vo;
    if (!out)
        return ICERR_BADPARAM;
    if ((r = own_query(i, in, out)) != ICERR_OK)
        return r;
    own_end(i);
    w = (WORD)dwat(in, 4);
    if (!ic[i].ps && (ic[i].ps = seg_new(1024 + 4096 * 4)) == 0)
        return ICERR_MEMORY;
    if ((ic[i].vs = seg_new(sizeof(struct vdec))) == 0)
        return ICERR_MEMORY;
    fmemset(VS(i), 0, sizeof(struct vdec));
    VS(i)->w = w;
    VS(i)->h = habs(in);
    VS(i)->codec = vd_codec(in);
    VS(i)->px = 1;
    ic[i].obpp = b = wat(out, 14);
    if (ISIDX(VS(i)->codec))
        inct(VS(i)->codec, in, PS(i));  /* fuer 16/24/32 Bit              */
    else {
        if (b == 8 && !ic[i].haspal && !getct(out, PS(i)))
            stdpal(PS(i));
        vo = b == 8 ? VO_PAL8 : b == 16 ? VO_555 : VO_32;
        if (!vd_icfmt(VS(i), vo, PS(i)))
            goto mem;
    }
    if (vd_alloc(VS(i)))
        return ICERR_OK;
mem:
    own_end(i);
    return ICERR_MEMORY;
}
/* Zeile s (Punktwerte des Dekoders) als bpp-Zeile nach d */
static void rowout(const BYTE FAR *s, BYTE FAR *d, WORD w, WORD px, WORD bpp,
                   const BYTE FAR *ct)
{
    if (px == 1 && bpp != 8) {
        for (; w; w--) {
            const BYTE FAR *c = ct + *s++ * 4;
            if (bpp == 16) {
                *(WORD FAR *)d = ((WORD)(c[2] >> 3) << 10) | ((WORD)(c[1] >> 3) << 5) | (c[0] >> 3);
                d += 2;
            } else {
                *(WORD FAR *)d = *(const WORD FAR *)c;
                d[2] = c[2];
                if (bpp == 32)
                    d[3] = 0;
                d += bpp >> 3;
            }
        }
    } else if (px == 4 && bpp == 24)
        for (; w; w--, s += 4, d += 3) {
            *(WORD FAR *)d = *(const WORD FAR *)s;
            d[2] = s[2];
        }
    else
        fmemcpy(d, s, w * px);
}
static LONG own_frame(WORD i, const DWORD FAR *p)
{
    /* ICDECOMPRESS(EX): dwFlags, lpbiInput, lpInput, lpbiOutput, lpOutput */
    const BYTE FAR *in = (const BYTE FAR *)p[1], FAR *out = (const BYTE FAR *)p[3];
    void FAR *o = (void FAR *)p[4];
    struct vdec FAR *V;
    WORD y, h, st, n;
    DWORD off = 0;
    LONG r;
    BYTE down;
    if (!in || !out || !o)
        return ICERR_BADPARAM;
    if (!ic[i].vs || VS(i)->codec != vd_codec(in) || VS(i)->w != wat(in, 4) ||
        VS(i)->h != habs(in) || ic[i].obpp != wat(out, 14)) {
        if ((r = own_begin(i, in, out)) != ICERR_OK)
            return r;
    }
    V = VS(i);
    if (!(p[0] & ICDECOMPRESS_NULLFRAME) &&
        (r = feed(V, (const void FAR *)p[2], dwat(in, 20))) != ICERR_OK)
        return r;
    h = V->h;
    n = V->w * (ic[i].obpp >> 3);
    st = (n + 3) & ~3;
    down = (BYTE)((long)dwat(out, 8) < 0);
    for (y = 0; y < h; y++, off += st) {
        const BYTE FAR *s = VROW(V, down ? h - 1 - y : y);
        if ((DWORD)(WORD)(off + OFFOF(o)) + n <= 0x10000UL)
            rowout(s, hptr(o, off), V->w, V->px, ic[i].obpp, PS(i));
        else {
            rowout(s, PS(i) + 1024, V->w, V->px, ic[i].obpp, PS(i));
            hput(o, off, PS(i) + 1024, n);
        }
    }
    return ICERR_OK;
}
/* DECOMPRESSEX: ICDECOMPRESSEX hat den Anfang wie ICDECOMPRESS mit anderer
   Folge (lpbiSrc, lpSrc, lpbiDst, lpDst), dann Ziel- und Quellrechteck.
   Strecken und Ausschnitte koennen wir nicht */
static int ex_plain(const DWORD FAR *p)
{
    const short FAR *r = (const short FAR *)(p + 5);
    const BYTE FAR *in = (const BYTE FAR *)p[1];
    if (!in)
        return 0;
    return !r[0] && !r[1] && r[2] == (short)wat(in, 4) && (WORD)r[3] == habs(in) &&
           !r[4] && !r[5] && r[6] == r[2] && r[7] == r[3];
}
static LONG own_info(WORD k, BYTE FAR *b, DWORD n)
{
    static BYTE x[ICINFO_SIZE];
    DWORD FAR *d = (DWORD FAR *)x;
    if (!b)
        return ICINFO_SIZE;
    fmemset(x, 0, sizeof(x));
    d[0] = ICINFO_SIZE;
    d[1] = VIDC;
    d[2] = ow[k].hand;
    d[3] = VIDCF_TEMPORAL;
    d[4] = 0x00010000UL;
    d[5] = 0x0104;                      /* ICVERSION                      */
    fstrncpy((LPSTR)(x + 24), ow[k].name, 16);
    fstrncpy((LPSTR)(x + 40), ow[k].desc, 128);
    fstrncpy((LPSTR)(x + 168), "MSVIDEO.DLL", 128);
    if (n > ICINFO_SIZE)
        n = ICINFO_SIZE;
    fmemcpy(b, x, (WORD)n);
    return (LONG)n;
}
static LONG own_msg(WORD i, WORD msg, DWORD p1, DWORD p2)
{
    const BYTE FAR *in = (const BYTE FAR *)p1;
    BYTE FAR *out = (BYTE FAR *)p2;
    LONG r;
    WORD co, idx;
    switch (msg) {
    case ICM_GETINFO:
        return own_info(ic[i].own, (BYTE FAR *)p1, p2);
    case ICM_DECOMPRESS_GET_FORMAT:
        if ((r = own_query(i, in, 0)) != ICERR_OK)
            return r;
        co = vd_codec(in);
        idx = ISIDX(co);
        if (!out)
            return idx ? 40 + 1024 : 40;
        fmemcpy(out, in, 40);
        *(DWORD FAR *)out = 40;
        *(DWORD FAR *)(out + 16) = 0;
        *(WORD FAR *)(out + 14) = idx ? 8 : 24;
        *(DWORD FAR *)(out + 20) = dibsize((WORD)dwat(in, 4), habs(in), idx ? 8 : 24);
        *(DWORD FAR *)(out + 32) = idx ? 256 : 0;
        *(DWORD FAR *)(out + 36) = 0;
        if (idx)
            inct(co, in, out + 40);
        return ICERR_OK;
    case ICM_DECOMPRESS_GET_PALETTE:
        if ((r = own_query(i, in, 0)) != ICERR_OK)
            return r;
        if (!out)
            return 40 + 1024;
        if (wat(out, 14) > 8)
            return ICERR_BADFORMAT;
        *(DWORD FAR *)(out + 32) = 256;
        co = vd_codec(in);
        if (ISIDX(co))
            inct(co, in, out + wat(out, 0));
        else if (ic[i].haspal)
            fmemcpy(out + wat(out, 0), PS(i), 1024);
        else
            stdpal(out + wat(out, 0));
        return ICERR_OK;
    case ICM_DECOMPRESS_SET_PALETTE:    /* nur fuer Bilder ohne Farbtabelle */
        ic[i].haspal = 0;
        if (in) {
            if (!ic[i].ps && (ic[i].ps = seg_new(1024 + 4096 * 4)) == 0)
                return ICERR_MEMORY;
            if (ic[i].vs && ISIDX(VS(i)->codec))
                return ICERR_UNSUPPORTED;
            ic[i].haspal = (BYTE)getct(in, PS(i));
        }
        own_end(i);                     /* gilt ab dem naechsten Bild     */
        return ICERR_OK;
    case ICM_DECOMPRESS_QUERY:
        return own_query(i, in, out);
    case ICM_DECOMPRESS_BEGIN:
        return own_begin(i, in, out);
    case ICM_DECOMPRESS_END:
    case ICM_DECOMPRESSEX_END:
        own_end(i);
        return ICERR_OK;
    case ICM_DECOMPRESSEX_QUERY:
    case ICM_DECOMPRESSEX_BEGIN:
    case ICM_DECOMPRESSEX:
        if (!p1)
            return ICERR_BADPARAM;
        if (!ex_plain((const DWORD FAR *)p1))
            return ICERR_BADPARAM;
        in = (const BYTE FAR *)((const DWORD FAR *)p1)[1];
        out = (BYTE FAR *)((const DWORD FAR *)p1)[3];
        return msg == ICM_DECOMPRESSEX ? own_frame(i, (const DWORD FAR *)p1) :
               msg == ICM_DECOMPRESSEX_QUERY ? own_query(i, in, out) : own_begin(i, in, out);
    case ICM_DECOMPRESS:
        return p1 ? own_frame(i, (const DWORD FAR *)p1) : ICERR_BADPARAM;
    }
    return ICERR_UNSUPPORTED;
}

static int ic_ok(WORD h)
{
    return h >= 1 && h <= NIC && ic[h - 1].kind;
}
static void ic_free(WORD i)             /* ohne den Treiber zu fragen     */
{
    own_end(i);
    if (ic[i].ps)
        seg_del(ic[i].ps);
    ic[i].ps = 0;
    ic[i].kind = 0;
}
/* freier Platz; was beendete Programme offen liessen, wird dabei frei */
static WORD ic_new(BYTE kind, DWORD hand)
{
    WORD i, f = NIC, t = cur_task >= 0 ? cur_task : 0xFFFF;
    for (i = 0; i < NIC; i++) {
        if (ic[i].kind && ic[i].task != 0xFFFF &&
            (!wt[ic[i].task].used || wt[ic[i].task].hinst != ic[i].inst)) {
            if (ic[i].kind == IC_DRV)
                CloseDriver(ic[i].drv, 0, 0);
            ic_free(i);
        }
        if (!ic[i].kind && f == NIC)
            f = i;
    }
    if (f < NIC) {
        fmemset(&ic[f], 0, sizeof(ic[f]));
        ic[f].kind = kind;
        ic[f].hand = hand;
        ic[f].task = t;
        ic[f].inst = t != 0xFFFF ? wt[t].hinst : 0;
    }
    return f;
}
/* Programm endet (krnl.c): seine Griffe und Funktionen sind weg. Den
   Treibern sagt ic_new es, sobald jemand wieder einen oeffnet: ihr Code
   liefe hier im beendeten Programm */
void vid_task_end(int t)
{
    WORD i;
    for (i = 0; i < NINST; i++)
        if (inst[i].fn && inst[i].task == (WORD)t)
            inst[i].fn = 0;
    for (i = 0; i < NDD; i++)
        if (dd[i].used && dd[i].task == (WORD)t) {
            if (dd[i].hic && ic_ok(dd[i].hic) && ic[dd[i].hic - 1].kind != IC_DRV)
                ic_free(dd[i].hic - 1);
            dd[i].hic = dd[i].gh = 0;   /* Speicher geht mit dem Programm */
            DrawDibClose(i + 1);
        }
    for (i = 0; i < NIC; i++)
        if (ic[i].kind && ic[i].kind != IC_DRV && ic[i].task == (WORD)t)
            ic_free(i);
}
DWORD API ICSendMessage(WORD h, WORD msg, DWORD p1, DWORD p2)
{
    if (!ic_ok(h))
        return ICERR_BADHANDLE;
    h--;
    switch (ic[h].kind) {
    case IC_OWN: return own_msg(h, msg, p1, p2);
    case IC_FN:  return drv_call(ic[h].fn, ic[h].id, h + 1, msg, p1, p2);
    }
    return SendDriverMessage(ic[h].drv, msg, p1, p2);
}
/* ICOPEN fuer DRV_OPEN: dwSize, Art, Kennung, Version, Modus, Fehler */
static DWORD icopen[6];
static void mkopen(DWORD type, DWORD hand, WORD mode)
{
    icopen[0] = sizeof(icopen);
    icopen[1] = type;
    icopen[2] = hand;
    icopen[3] = 0x0104;
    icopen[4] = mode;
    icopen[5] = 0;
}
WORD API ICOpenFunction(DWORD type, DWORD hand, WORD mode, void FAR *fn)
{
    WORD i;
    if (!fn || (i = ic_new(IC_FN, hand)) == NIC)
        return 0;
    ic[i].fn = fn;
    mkopen(type, hand, mode);
    if (drv_call(fn, 0, i + 1, 1, 0, 0)) {              /* DRV_LOAD       */
        drv_call(fn, 0, i + 1, 2, 0, 0);                /* DRV_ENABLE     */
        ic[i].id = drv_call(fn, 0, i + 1, 3, 0, (DWORD)(void FAR *)icopen);
        if (ic[i].id)
            return i + 1;
        drv_call(fn, 0, i + 1, 5, 0, 0);                /* DISABLE, FREE  */
        drv_call(fn, 0, i + 1, 6, 0, 0);
    }
    ic[i].kind = 0;
    return 0;
}
DWORD API ICClose(WORD h)
{
    if (!ic_ok(h))
        return ICERR_BADHANDLE;
    h--;
    if (ic[h].kind == IC_FN) {
        drv_call(ic[h].fn, ic[h].id, h + 1, 4, 0, 0);
        drv_call(ic[h].fn, 0, h + 1, 5, 0, 0);
        drv_call(ic[h].fn, 0, h + 1, 6, 0, 0);
    } else if (ic[h].kind == IC_DRV)
        CloseDriver(ic[h].drv, 0, 0);
    ic_free(h);
    return ICERR_OK;
}
static WORD drv_open(DWORD type, DWORD hand, WORD mode)     /* VIDC.xxxx  */
{
    char k[10];
    static char f[16];
    WORD i, d;
    for (i = 0; i < 4; i++) {
        k[i] = (char)(BYTE)(type >> (i * 8));
        k[i + 5] = (char)(BYTE)(hand >> (i * 8));
    }
    k[4] = '.';
    k[9] = 0;
    if (GetPrivateProfileString("drivers", k, "", f, sizeof(f), "SYSTEM.INI") == 0)
        return 0;
    if ((i = ic_new(IC_DRV, hand)) == NIC)
        return 0;
    mkopen(type, hand, mode);
    if ((d = OpenDriver(k, "drivers", (DWORD)(void FAR *)icopen)) == 0) {
        ic[i].kind = 0;
        return 0;
    }
    ic[i].drv = d;
    return i + 1;
}
WORD API ICOpen(DWORD type, DWORD hand, WORD mode)
{
    WORD i, k;
    if (!type)
        type = VIDC;
    for (i = 0; i < NINST; i++)         /* ICInstall geht vor             */
        if (inst[i].fn && lcase(inst[i].type) == lcase(type) && lcase(inst[i].hand) == lcase(hand))
            return ICOpenFunction(type, hand, mode, inst[i].fn);
    if (lcase(type) == VIDC && (k = own_of(hand)) != 0 && mode != ICMODE_COMPRESS &&
        mode != ICMODE_FASTCOMPRESS && mode != ICMODE_DRAW) {
        if ((i = ic_new(IC_OWN, hand)) == NIC)
            return 0;
        ic[i].own = (BYTE)(k - 1);
        return i + 1;
    }
    return drv_open(type, hand, mode);
}
/* Kennung des n-ten Treibers dieser Art in SYSTEM.INI, 0 = keiner mehr */
static DWORD drv_nth(DWORD type, WORD n)
{
    static char l[512];
    LPSTR p = l;
    GetPrivateProfileString("drivers", 0, "", l, sizeof(l), "SYSTEM.INI");
    for (; *p; p++) {
        if (lcase(*(DWORD FAR *)p) == lcase(type) && p[4] == '.' && !own_of(*(DWORD FAR *)(p + 5)))
            if (!n--)
                return *(DWORD FAR *)(p + 5);
        while (*p)
            p++;
    }
    return 0;
}
/* hand: Kennung oder laufende Nummer */
BOOL API ICInfo(DWORD type, DWORD hand, BYTE FAR *info)
{
    WORD k, i;
    DWORD FAR *d = (DWORD FAR *)info;
    if (!info || (type && lcase(type) != VIDC))
        return 0;
    if (hand < 256) {
        k = (WORD)hand;
        if (k < 3)
            return own_info(k, info, ICINFO_SIZE) != 0;
        k -= 3;
        for (i = 0; i < NINST; i++)
            if (inst[i].fn && !k--)
                break;
        hand = i < NINST ? inst[i].hand : drv_nth(VIDC, k);
    } else if ((k = own_of(hand)) != 0)
        return own_info(k - 1, info, ICINFO_SIZE) != 0;
    if (!hand)
        return 0;
    if ((i = ICOpen(VIDC, hand, 4)) == 0)               /* ICMODE_QUERY   */
        return 0;
    fmemset(info, 0, ICINFO_SIZE);
    d[0] = ICINFO_SIZE;
    d[1] = VIDC;
    d[2] = hand;
    ICSendMessage(i, ICM_GETINFO, (DWORD)info, ICINFO_SIZE);
    ICClose(i);
    return 1;
}
DWORD API ICGetInfo(WORD h, BYTE FAR *info, DWORD n)
{
    return ic_ok(h) ? ICSendMessage(h, ICM_GETINFO, (DWORD)info, n) : 0;
}
/* fl: 1 = Funktion des Programms (Treiber gehoeren in die SYSTEM.INI) */
BOOL API ICInstall(DWORD type, DWORD hand, DWORD lp, LPCSTR desc, WORD fl)
{
    WORD i;
    (void)desc;
    if (!(fl & 1) || !lp)
        return 0;
    for (i = 0; i < NINST; i++)
        if (!inst[i].fn) {
            inst[i].type = type;
            inst[i].hand = hand;
            inst[i].fn = (void FAR *)lp;
            inst[i].task = cur_task;
            return 1;
        }
    return 0;
}
BOOL API ICRemove(DWORD type, DWORD hand, WORD fl)
{
    WORD i;
    (void)fl;
    for (i = 0; i < NINST; i++)
        if (inst[i].fn && lcase(inst[i].type) == lcase(type) && lcase(inst[i].hand) == lcase(hand)) {
            inst[i].fn = 0;
            return 1;
        }
    return 0;
}
/* einen oeffnen und fragen, ob er das Format kann */
static WORD ic_try(DWORD type, DWORD hand, const BYTE FAR *in, const BYTE FAR *out, WORD mode)
{
    WORD h, m = mode == ICMODE_DRAW ? ICM_DRAW_QUERY :
                mode == ICMODE_COMPRESS || mode == ICMODE_FASTCOMPRESS ? ICM_COMPRESS_QUERY :
                ICM_DECOMPRESS_QUERY;
    if (!hand || (h = ICOpen(type, hand, mode)) == 0)
        return 0;
    if (!in || (long)ICSendMessage(h, m, (DWORD)in, (DWORD)out) == ICERR_OK)
        return h;
    ICClose(h);
    return 0;
}
WORD API ICLocate(DWORD type, DWORD hand, const BYTE FAR *in,
                  const BYTE FAR *out, WORD mode)
{
    WORD h, i;
    DWORD f;
    if (!type)
        type = VIDC;
    if ((h = ic_try(type, hand, in, out, mode)) != 0)
        return h;
    if (in && (h = ic_try(type, dwat(in, 16), in, out, mode)) != 0)
        return h;
    for (i = 0; i < NINST; i++)
        if (inst[i].fn && lcase(inst[i].type) == lcase(type) &&
            (h = ic_try(type, inst[i].hand, in, out, mode)) != 0)
            return h;
    for (i = 0; i < 32 && (f = drv_nth(type, i)) != 0; i++)
        if ((h = ic_try(type, f, in, out, mode)) != 0)
            return h;
    return 0;
}
/* Ausgabeformat, das der Dekompressor kann; bpp 0 = wie der Bildschirm */
WORD API ICGetDisplayFormat(WORD h, const BYTE FAR *in, BYTE FAR *out,
                            short bpp, short dx, short dy)
{
    static const BYTE __far bt[4] = { 8, 16, 24, 32 };
    WORD o = h, i;
    HDC dc;
    if (!in || !out || (!h && (h = ICLocate(VIDC, 0, in, 0, ICMODE_DECOMPRESS)) == 0))
        return 0;
    if (!bpp) {
        dc = GetDC(0);
        bpp = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
        ReleaseDC(0, dc);
        if (bpp > 8)
            bpp = 24;
    }
    if (dx <= 0 || dy <= 0) {
        dx = (short)wat(in, 4);
        dy = (short)habs(in);
    }
    for (i = 0; i < 9; i++) {
        WORD b = !i ? bpp : bt[(i - 1) & 3];
        if (i > 4) {                    /* gestreckt kann er es nicht     */
            dx = (short)wat(in, 4);
            dy = (short)habs(in);
        } else if (i && b < (WORD)bpp)
            continue;
        fmemcpy(out, in, 40);
        *(DWORD FAR *)out = 40;
        *(DWORD FAR *)(out + 4) = dx;
        *(DWORD FAR *)(out + 8) = dy;
        *(WORD FAR *)(out + 14) = b;
        *(DWORD FAR *)(out + 16) = 0;
        *(DWORD FAR *)(out + 20) = dibsize(dx, dy, b);
        *(DWORD FAR *)(out + 32) = 0;
        *(DWORD FAR *)(out + 36) = 0;
        if ((long)ICSendMessage(h, ICM_DECOMPRESS_QUERY, (DWORD)in, (DWORD)out) == ICERR_OK) {
            if (b == 8)
                ICSendMessage(h, ICM_DECOMPRESS_GET_PALETTE, (DWORD)in, (DWORD)out);
            return h;
        }
    }
    if ((long)ICSendMessage(h, ICM_DECOMPRESS_GET_FORMAT, (DWORD)in, (DWORD)out) == ICERR_OK)
        return h;
    if (!o)
        ICClose(h);
    return 0;
}
/* cdecl: die Parameter hinter dem Griff liegen auf dem Stapel wie die
   Felder der Struktur, die der Treiber bekommt */
DWORD APIC ICMessage(WORD h, WORD msg, WORD cb, DWORD a)
{
    return ICSendMessage(h, msg, (DWORD)(void FAR *)&a, cb);
}
DWORD APIC ICDecompress(WORD h, DWORD fl, const BYTE FAR *bin, void FAR *din,
                        const BYTE FAR *bout, void FAR *dout)
{
    DWORD p[6];
    p[0] = fl; p[1] = (DWORD)bin; p[2] = (DWORD)din;
    p[3] = (DWORD)bout; p[4] = (DWORD)dout; p[5] = 0;
    return ICSendMessage(h, ICM_DECOMPRESS, (DWORD)(void FAR *)p, sizeof(p));
}
DWORD APIC ICCompress(WORD h, DWORD fl)
{
    return ICSendMessage(h, ICM_COMPRESS, (DWORD)(void FAR *)&fl, 48);
}
DWORD APIC ICDrawBegin(WORD h, DWORD fl)
{
    return ICSendMessage(h, ICM_DRAW_BEGIN, (DWORD)(void FAR *)&fl, 42);
}
DWORD APIC ICDraw(WORD h, DWORD fl)
{
    return ICSendMessage(h, ICM_DRAW, (DWORD)(void FAR *)&fl, 20);
}

/* ---- DrawDib: verdichtete Bilder ----------------------------------------- */
static BYTE dbi[40 + 1024];             /* Kopf fuer die Ausgabe          */
static void dd_hdr(WORD i, WORD w, WORD h, WORD bpp)
{
    fmemset(dbi, 0, 40);
    *(WORD FAR *)dbi = 40;
    *(WORD FAR *)(dbi + 4) = w;
    *(WORD FAR *)(dbi + 8) = h;
    *(WORD FAR *)(dbi + 12) = 1;
    *(WORD FAR *)(dbi + 14) = bpp;
    if (bpp == 8) {
        *(WORD FAR *)(dbi + 32) = 256;
        fmemset(dbi + 40, 0, 1024);
        fmemcpy(dbi + 40, dd[i].ct, dd[i].nc * 4);
    }
}
/* Bild des eigenen Dekoders: ganz und auf den Bildschirm geht es ohne
   Umweg, sonst als DIB ueber StretchDIBits */
static BOOL dd_show(WORD i, HDC dc, const RECT FAR *d, const RECT FAR *q)
{
    struct vdec FAR *V = (struct vdec FAR *)MKFP(dd[i].vs, 0);
    WORD y, bpp = V->vf ? 24 : 8, st, g, t = 0;
    void FAR *o;
    int r;
    dd_hdr(i, V->w, V->h, bpp);
    if (V->codec == CO_CVID8 && !dd[i].nc)
        inct(CO_CVID8, dbi, dbi + 40);
    if (!q->left && !q->top && q->right == (short)V->w && q->bottom == (short)V->h &&
        gdi_video(dc, d, V->w, V->h, (BYTE FAR * FAR *)MKFP(V->rowsel, 0), V->vf ? 0 : dbi))
        return 1;
    if ((g = GlobalAlloc(2, dibsize(V->w, V->h, bpp))) == 0)
        return 0;
    if (V->vf && (t = seg_new(V->w * 3 + 3)) == 0) {
        GlobalFree(g);
        return 0;
    }
    o = (void FAR *)GlobalLock(g);
    st = (WORD)dibsize(V->w, 1, bpp);
    for (y = 0; y < V->h; y++) {
        const BYTE FAR *s = VROW(V, y);
        if (t) {
            gdi_vrgb(s, (BYTE FAR *)MKFP(t, 0), V->w);
            s = (const BYTE FAR *)MKFP(t, 0);
        }
        hput(o, (DWORD)y * st, s, V->w * (bpp >> 3));
    }
    r = StretchDIBits(dc, d->left, d->top, d->right, d->bottom, q->left, q->top,
                      q->right, q->bottom, o, dbi, 0, SRCCOPY);
    if (t)
        seg_del(t);
    GlobalFree(g);
    return r != 0;
}
static BOOL dd_comp(WORD i, HDC dc, const RECT FAR *d, const RECT FAR *q,
                    const BYTE FAR *bi, const void FAR *bits, WORD fl)
{
    static BYTE obi[40 + 1024];
    struct vdec FAR *V;
    WORD co;
    if (bi && (bdiff(dd[i].key, bi + 4, 16) || (!dd[i].vs && !dd[i].hic))) {
        dd_nodec(i);                    /* anderes Format                 */
        fmemcpy(dd[i].key, bi + 4, 16);
        co = vd_codec(bi);
        if (own_co(co)) {
            if ((dd[i].vs = seg_new(sizeof(struct vdec))) == 0)
                return 0;
            V = (struct vdec FAR *)MKFP(dd[i].vs, 0);
            fmemset(V, 0, sizeof(struct vdec));
            V->w = wat(bi, 4);
            V->h = habs(bi);
            V->codec = co;
            V->px = 1;
            if (!ISIDX(co))
                vd_devfmt(V);
            if (!vd_alloc(V)) {
                dd_nodec(i);
                return 0;
            }
        } else if ((dd[i].hic = ICGetDisplayFormat(0, bi, obi, 0, 0, 0)) != 0) {
            if ((dd[i].gh = GlobalAlloc(0x42, dibsize(wat(obi, 4), habs(obi), wat(obi, 14)))) == 0 ||
                (long)ICSendMessage(dd[i].hic, ICM_DECOMPRESS_BEGIN, (DWORD)bi,
                                    (DWORD)(void FAR *)obi) != ICERR_OK) {
                dd_nodec(i);
                return 0;
            }
        } else
            return 0;
    }
    if (dd[i].vs) {
        V = (struct vdec FAR *)MKFP(dd[i].vs, 0);
        if (V->vf && V->vf != gdi_vfmt()) {     /* Palette, Farbtiefe     */
            if (V->px == 1 && (gdi_vfmt() & 7) == 1)
                vd_remap(V);
            else {
                vd_free(V);
                vd_devfmt(V);
                if (!vd_alloc(V)) {
                    dd_nodec(i);
                    return 0;
                }
            }
        }
        if (bi && !(fl & DDF_UPDATE) && feed(V, bits, dwat(bi, 20)) != ICERR_OK)
            return 0;
        return (fl & DDF_DONTDRAW) ? 1 : dd_show(i, dc, d, q);
    }
    if (!bi || !dd[i].hic || !ICGetDisplayFormat(dd[i].hic, bi, obi, 0, 0, 0))
        return 0;
    if (!(fl & DDF_UPDATE) &&
        (long)ICDecompress(dd[i].hic, 0, bi, (void FAR *)bits, obi,
                           (void FAR *)GlobalLock(dd[i].gh)) < 0)
        return 0;
    if (fl & DDF_DONTDRAW)
        return 1;
    return StretchDIBits(dc, d->left, d->top, d->right, d->bottom, q->left, q->top, q->right,
                         q->bottom, (void FAR *)GlobalLock(dd[i].gh), obi, 0, SRCCOPY) != 0;
}
/* Dateidialoge mit Vorschau: hier ohne */
BOOL API GetOpenFileName(BYTE FAR *o);
BOOL API GetSaveFileName(BYTE FAR *o);
BOOL API GetOpenFileNamePreview(BYTE FAR *o) { return GetOpenFileName(o); }
BOOL API GetSaveFileNamePreview(BYTE FAR *o) { return GetSaveFileName(o); }

/* ----- Aufnahme: keine Karte da ----------------------------------------- */
#define DV_NOHANDLE     5               /* MMSYSERR_INVALHANDLE           */
#define DV_NOTDETECTED  7               /* DV_ERR_NOTDETECTED             */
/* 0 vorn: davor liegt eine Tabelle, tools/nls.py braucht den Textanfang */
static const char __far k_vnone[] = "\0Kein Ger\xE4t zur Videoaufnahme.";
DWORD API VideoGetNumDevs(void) { return 0; }
WORD  API VideoCapDriverDescAndVer(WORD i, LPSTR d, WORD nd, LPSTR v, WORD nv)
{
    (void)i;
    if (SELOF(d) && nd) *d = 0;
    if (SELOF(v) && nv) *v = 0;
    return DV_NOTDETECTED;
}
DWORD API VideoGetErrorText(WORD h, WORD e, LPSTR s, WORD n)
{
    WORD i;
    (void)h; (void)e;
    if (!SELOF(s) || !n)
        return DV_NOHANDLE;
    for (i = 0; i + 1 < n && k_vnone[i + 1]; i++)
        s[i] = k_vnone[i + 1];
    s[i] = 0;
    return 0;
}
DWORD API VideoOpen(WORD FAR *ph, DWORD dev, DWORD fl)
{
    (void)dev; (void)fl;
    if (SELOF(ph))
        *ph = 0;
    return DV_NOTDETECTED;
}
/* alle uebrigen brauchen einen Griff aus videoOpen, den es nie gibt */
#define VNONE(name, args) DWORD API name args { return DV_NOHANDLE; }
#pragma disable_message(303)            /* Parameter unbenutzt            */
VNONE(VideoClose, (WORD h))
VNONE(VideoDialog, (WORD h, HWND w, DWORD fl))
VNONE(VideoFrame, (WORD h, LPSTR hdr))
VNONE(VideoConfigure, (WORD h, WORD msg, DWORD fl, LPSTR r, LPSTR d1, DWORD s1, LPSTR d2, DWORD s2))
VNONE(VideoConfigureStorage, (WORD h, LPSTR id, DWORD fl))
VNONE(VideoGetChannelCaps, (WORD h, LPSTR caps, DWORD n))
VNONE(VideoUpdate, (WORD h, HWND w, HDC dc))
VNONE(VideoStreamAddBuffer, (WORD h, LPSTR hdr, DWORD n))
VNONE(VideoStreamFini, (WORD h))
VNONE(VideoStreamGetError, (WORD h, LPSTR e, LPSTR n))
VNONE(VideoStreamGetPosition, (WORD h, LPSTR t, DWORD n))
VNONE(VideoStreamInit, (WORD h, DWORD us, DWORD cb, DWORD inst, DWORD fl))
VNONE(VideoStreamPrepareHeader, (WORD h, LPSTR hdr, DWORD n))
VNONE(VideoStreamReset, (WORD h))
VNONE(VideoStreamStart, (WORD h))
VNONE(VideoStreamStop, (WORD h))
VNONE(VideoStreamUnprepareHeader, (WORD h, LPSTR hdr, DWORD n))
VNONE(VideoStreamAllocHdrAndBuffer, (WORD h, LPSTR hdr, DWORD n))
VNONE(VideoStreamFreeHdrAndBuffer, (WORD h, LPSTR hdr))
VNONE(VideoMessage, (WORD h, WORD msg, DWORD a, DWORD b))
