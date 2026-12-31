/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MSVIDEO (Video fuer Windows 1.1) als eingebautes Modul
 * (docs/MULTIMEDIA.md Stufe 4 Schritt 2).
 *
 * DrawDib zeichnet DIBs ueber StretchDIBits (unverdichtet und RLE8, wie
 * GDI sie kennt); eigene Palette je DrawDib-Griff aus der Farbtabelle des
 * letzten Bildes oder per DrawDibSetPalette. Die Dekompressoren (IC*)
 * bietet das Modul nicht an: ICOpen/ICLocate finden nichts, ICInfo
 * meldet keinen Eintrag - Programme fallen dann auf MCI avivideo oder
 * ihre eigene Fehlermeldung zurueck. AVI spielt MCI (gui/avi.c) mit
 * eigenen Dekodern (RLE8, MS Video 1, Cinepak).
 *
 * Ordinalzahlen aus der Exportliste von Wine (dlls/msvideo.dll16, nur
 * nachgelesen); Verhalten nach der Doku des Video-for-Windows-SDK.
 * Liegt eine MSVIDEO.DLL im Suchweg, geht sie vor (exports.c, wie OLE).
 *
 * Modell large mit -zc -zt0 -zdp wie wing.c (nichts in DGROUP).
 */
#include "gui.h"

short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys,
                        short ws, short hs, const void FAR *bits, const void FAR *bi,
                        WORD use, DWORD rop);
WORD  API CreatePalette(const void FAR *lp);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
BOOL  API DeleteObject(HGDIOBJ o);

#define SRCCOPY       0x00CC0020UL
#define NDD           8                 /* DrawDib-Griffe                 */
#define DDF_UPDATE    0x0002
#define ICERR_UNSUPPORTED (-1L)

static struct {
    BYTE  used, own;                    /* own: Palette selbst angelegt   */
    WORD  pal;
    WORD  nc;                           /* Farben in ct                   */
    BYTE  ct[1024];
    WORD  task;                         /* wem der Griff gehoert          */
} dd[NDD];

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
BOOL API DrawDibClose(WORD h)
{
    if (!dd_ok(h))
        return 0;
    dd_nopal(h - 1);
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
/* Ziel/Quelle -1 = volle Groesse; ohne Bits stehen sie hinter der
   Farbtabelle. Nur BI_RGB (0) und BI_RLE8 (1), sonst FALSE wie ohne
   passenden Dekompressor */
BOOL API DrawDibDraw(WORD h, HDC dc, short xd, short yd, short dxd, short dyd,
                     const BYTE FAR *bi, const void FAR *bits,
                     short xs, short ys, short dxs, short dys, WORD fl)
{
    DWORD comp, hs;
    WORD bpp, nc;
    short w, ht;
    if (!dd_ok(h))
        return 0;
    if (!bi)
        return (fl & DDF_UPDATE) != 0;  /* nichts gemerkt: nichts zu tun  */
    hs = *(const DWORD FAR *)bi;
    comp = *(const DWORD FAR *)(bi + 16);
    bpp = *(const WORD FAR *)(bi + 14);
    if (hs < 40 || comp > 1 || (comp == 1 && bpp != 8))
        return 0;
    dd_take(h - 1, bi);
    w = (short)*(const DWORD FAR *)(bi + 4);
    ht = (short)*(const DWORD FAR *)(bi + 8);
    if (ht < 0)
        ht = -ht;
    if (dxs < 0) dxs = w;
    if (dys < 0) dys = ht;
    if (dxd < 0) dxd = dxs;
    if (dyd < 0) dyd = dys;
    if (!bits) {
        nc = bpp <= 8 ? (WORD)*(const DWORD FAR *)(bi + 32) : 0;
        if (bpp <= 8 && !nc)
            nc = 1u << bpp;
        bits = bi + (WORD)hs + nc * 4;
    }
    if (dd[h - 1].pal) {
        SelectPalette(dc, dd[h - 1].pal, 0);
        RealizePalette(dc);
    }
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

/* Programm endet (krnl.c): seine Griffe werden frei */
void vid_task_end(int t)
{
    WORD i;
    for (i = 0; i < NDD; i++)
        if (dd[i].used && dd[i].task == (WORD)t)
            DrawDibClose(i + 1);
}

/* ---- Dekompressoren: keine eingebauten ---------------------------------- */
BOOL API ICInfo(DWORD type, DWORD handler, BYTE FAR *info)
{
    (void)type; (void)handler; (void)info;
    return 0;
}
WORD API ICOpen(DWORD type, DWORD handler, WORD mode)
{
    (void)type; (void)handler; (void)mode;
    return 0;
}
WORD API ICOpenFunction(DWORD type, DWORD handler, WORD mode, void FAR *fn)
{
    (void)type; (void)handler; (void)mode; (void)fn;
    return 0;
}
DWORD API ICClose(WORD h)
{
    (void)h;
    return ICERR_UNSUPPORTED;
}
DWORD API ICSendMessage(WORD h, WORD msg, DWORD p1, DWORD p2)
{
    (void)h; (void)msg; (void)p1; (void)p2;
    return ICERR_UNSUPPORTED;
}
DWORD API ICGetInfo(WORD h, BYTE FAR *info, DWORD n)
{
    (void)h; (void)info; (void)n;
    return 0;
}
WORD API ICLocate(DWORD type, DWORD handler, const BYTE FAR *in,
                  const BYTE FAR *out, WORD mode)
{
    (void)type; (void)handler; (void)in; (void)out; (void)mode;
    return 0;
}
WORD API ICGetDisplayFormat(WORD h, const BYTE FAR *in, BYTE FAR *out,
                            short bpp, short dx, short dy)
{
    (void)h; (void)in; (void)out; (void)bpp; (void)dx; (void)dy;
    return 0;
}
/* cdecl mit festem Anfang (Griff); Rest wird nicht gelesen */
DWORD APIC ICMessage(WORD h, WORD msg, WORD cb)
{
    (void)h; (void)msg; (void)cb;
    return ICERR_UNSUPPORTED;
}
DWORD APIC ICDecompress(WORD h, DWORD fl, const BYTE FAR *bin, void FAR *din,
                        const BYTE FAR *bout, void FAR *dout)
{
    (void)h; (void)fl; (void)bin; (void)din; (void)bout; (void)dout;
    return ICERR_UNSUPPORTED;
}
DWORD APIC ICCompress(WORD h, DWORD fl)
{
    (void)h; (void)fl;
    return ICERR_UNSUPPORTED;
}
DWORD APIC ICDrawBegin(WORD h, DWORD fl)
{
    (void)h; (void)fl;
    return ICERR_UNSUPPORTED;
}
DWORD APIC ICDraw(WORD h, DWORD fl)
{
    (void)h; (void)fl;
    return ICERR_UNSUPPORTED;
}
/* MCIWnd (Fensterklasse mit Bedienleiste) gibt es nicht */
WORD APIC MCIWndCreate(HWND parent, WORD inst, DWORD style, LPCSTR file)
{
    (void)parent; (void)inst; (void)style; (void)file;
    return 0;
}
BOOL APIC MCIWndRegisterClass(void)
{
    return 0;
}
