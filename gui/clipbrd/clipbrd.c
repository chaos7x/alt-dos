/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CLIPBRD - Ablage-Betrachter der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild der Zwischenablage von Windows 3.1:
 * zeigt den Inhalt und zieht bei jeder Aenderung nach (Betrachterkette),
 * Format waehlbar, Loeschen, Speichern und Laden als .CLP (Format nach
 * dem Windows-3.1-SDK, Programmer's Reference Band 4, Kapitel 2).
 *
 * Win16-Programm statt FX-Prozess: Metadateien, Bilder und Daten, die
 * erst auf Anfrage entstehen, gibt es nur als Griffe der Win16-Schicht.
 * Kleines Modell ohne Watcom-Bibliotheken (osfree/w16libc.c).
 */
#define STRICT
#include <windows.h>
#include "../../osfree/athelp16.h"
#include <commdlg.h>
#include <string.h>

#define ID_OPEN   1
#define ID_SAVE   2
#define ID_EXIT   3
#define ID_CLEAR  4
#define ID_INFO   5
#define ID_AUTO   100                   /* dahinter je Format eins        */
#define MAXFMT    40
#define CLP_ID    0xC350
#define NAMELEN   79

#define T(de, en) ((LPCSTR)(g_en ? (en) : (de)))

#pragma pack(1)
struct clpent { WORD id; DWORD len, off; char name[NAMELEN]; };
#pragma pack()

HINSTANCE g_inst;
HWND g_wnd, g_next;
HMENU g_view;
BOOL g_en;
WORD g_fmt;                             /* gewaehlt, 0 = automatisch      */
WORD g_shown;                           /* gerade gezeigt                 */
WORD g_id[MAXFMT];                      /* Formate im Menue               */
int g_nid;
int g_px, g_py, g_maxx, g_maxy;         /* Bildlauf in Punkten            */
int g_lh;                               /* Zeilenhoehe Text               */
char g_file[144];
static char g_line[200];

long FAR PASCAL WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);

static BOOL IsEnglish(void)
{
    LPSTR p = GetDOSEnvironment();
    for (; *p; p += lstrlen(p) + 1)
        if (p[0] == 'L' && p[1] == 'A' && p[2] == 'N' && p[3] == 'G' && p[4] == '=')
            return (p[5] | 32) == 'e' && (p[6] | 32) == 'n';
    return FALSE;
}

static void Box(LPCSTR s)
{
    MessageBox(g_wnd, s, T("Zwischenablage", "Clipboard"), MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Formate -------------------------------------------------------------- */
static void FmtName(WORD f, LPSTR d, int n)
{
    LPCSTR s = 0;
    switch (f) {
    case CF_TEXT: s = "&Text"; break;
    case CF_BITMAP: s = T("&Bild", "&Bitmap"); break;
    case CF_METAFILEPICT: s = T("&Metadatei", "&Picture"); break;
    case CF_SYLK: s = "SYLK"; break;
    case CF_DIF: s = "DIF"; break;
    case CF_TIFF: s = "TIFF"; break;
    case CF_OEMTEXT: s = T("&DOS-Text", "&OEM Text"); break;
    case CF_DIB: s = T("Bild, &ger\xE4teunabh\xE4ngig", "&DIB Bitmap"); break;
    case CF_PALETTE: s = T("&Palette", "Pa&lette"); break;
    case CF_PENDATA: s = "Pen"; break;
    case CF_RIFF: s = "RIFF"; break;
    case CF_WAVE: s = T("&Klang", "&Wave Audio"); break;
    case CF_OWNERDISPLAY: s = T("Vom Besitzer gezeichnet", "Owner Display"); break;
    case CF_DSPTEXT: s = "DSP Text"; break;
    case CF_DSPBITMAP: s = "DSP Bitmap"; break;
    case CF_DSPMETAFILEPICT: s = "DSP Picture"; break;
    }
    if (s)
        lstrcpyn(d, s, n);
    else if (!GetClipboardFormatName(f, d, n))
        wsprintf(d, "%04X", f);
}

static BOOL CanShow(WORD f)
{
    return f == CF_TEXT || f == CF_OEMTEXT || f == CF_BITMAP || f == CF_DIB || f == CF_PALETTE ||
           f == CF_METAFILEPICT || f == CF_OWNERDISPLAY || f == CF_DSPTEXT ||
           f == CF_DSPBITMAP || f == CF_DSPMETAFILEPICT;
}

/* Menue "Anzeige" und das gezeigte Format neu bestimmen */
static void Formats(void)
{
    static const WORD best[] = { CF_OWNERDISPLAY, CF_TEXT, CF_DSPTEXT, CF_BITMAP, CF_DSPBITMAP,
                                 CF_DIB, CF_METAFILEPICT, CF_DSPMETAFILEPICT, CF_PALETTE };
    WORD f = 0;
    int i;
    while (GetMenuItemCount(g_view) > 0)
        DeleteMenu(g_view, 0, MF_BYPOSITION);
    AppendMenu(g_view, MF_STRING, ID_AUTO, T("&Automatisch", "&Auto"));
    g_nid = 0;
    g_shown = 0;
    if (!OpenClipboard(g_wnd))
        return;
    while (g_nid < MAXFMT && (f = EnumClipboardFormats(f)) != 0) {
        if (!g_nid)
            AppendMenu(g_view, MF_SEPARATOR, 0, 0);
        g_id[g_nid++] = f;
        FmtName(f, g_line, 60);
        AppendMenu(g_view, MF_STRING | (CanShow(f) ? 0 : MF_GRAYED), ID_AUTO + g_nid, g_line);
        if (f == g_fmt)
            g_shown = f;
    }
    CloseClipboard();
    if (!g_shown) {
        g_fmt = 0;
        for (i = 0; i < sizeof(best) / sizeof(best[0]) && !g_shown; i++)
            if (IsClipboardFormatAvailable(best[i]))
                g_shown = best[i];
    }
    CheckMenuItem(g_view, ID_AUTO, g_fmt ? MF_UNCHECKED : MF_CHECKED);
    for (i = 0; i < g_nid; i++)
        if (g_fmt && g_id[i] == g_fmt)
            CheckMenuItem(g_view, ID_AUTO + 1 + i, MF_CHECKED);
}

/* ---- Groesse und Bildlauf ---------------------------------------------------- */
static HFONT TextFont(void)
{
    return GetStockObject(g_shown == CF_OEMTEXT ? OEM_FIXED_FONT : SYSTEM_FONT);
}

static int DibColors(LPBITMAPINFOHEADER b)
{
    if (b->biClrUsed && b->biClrUsed <= 256)
        return (int)b->biClrUsed;
    return b->biBitCount <= 8 ? 1 << b->biBitCount : 0;
}

static void MfSize(HDC dc, METAFILEPICT FAR *mp, int cx, int cy, int *w, int *h)
{
    if (mp->mm == MM_ISOTROPIC || mp->mm == MM_ANISOTROPIC) {
        *w = cx;
        *h = cy;
        if (mp->xExt > 0 && mp->yExt > 0) {     /* 0,01 mm                */
            *w = MulDiv(mp->xExt, GetDeviceCaps(dc, LOGPIXELSX), 2540);
            *h = MulDiv(mp->yExt, GetDeviceCaps(dc, LOGPIXELSY), 2540);
        } else if (mp->xExt < 0 && mp->yExt < 0) {      /* nur Verhaeltnis */
            *h = MulDiv(cx, mp->yExt, mp->xExt);
            if (*h > cy) {
                *h = cy;
                *w = MulDiv(cy, mp->xExt, mp->yExt);
            }
        }
    } else {
        POINT p;
        int o = SaveDC(dc);
        SetMapMode(dc, mp->mm);
        p.x = mp->xExt;
        p.y = mp->yExt;
        LPtoDP(dc, &p, 1);
        RestoreDC(dc, o);
        *w = p.x < 0 ? -p.x : p.x;
        *h = p.y < 0 ? -p.y : p.y;
    }
}

/* Ende des Textes in d: Block oder 64 KB (der Zeiger bleibt im Segment),
   auch wenn die Null fehlt */
static LPSTR TextEnd(HANDLE d, LPSTR s)
{
    DWORD n = GlobalSize(d);
    return s + (n > 0xFFFFUL - LOWORD(s) ? 0xFFFFU - LOWORD(s) : (WORD)n);
}

/* Masse des Inhalts -> g_maxx/g_maxy (0 = passt immer) */
static void Measure(HWND h, int *pw, int *ph)
{
    HDC dc = GetDC(h);
    HANDLE d;
    RECT r;
    long w = 0, y = 0;
    GetClientRect(h, &r);
    if (g_shown && OpenClipboard(h)) {
        d = GetClipboardData(g_shown);
        switch (g_shown) {
        case CF_TEXT: case CF_OEMTEXT: case CF_DSPTEXT: {
            LPSTR s = d ? GlobalLock(d) : 0, a, e;
            TEXTMETRIC tm;
            HFONT of = SelectObject(dc, TextFont());
            GetTextMetrics(dc, &tm);
            g_lh = tm.tmHeight + tm.tmExternalLeading;
            e = s ? TextEnd(d, s) : 0;
            while (s < e && *s) {
                WORD k;
                for (a = s; s < e && *s && *s != '\r' && *s != '\n'; s++)
                    ;
                k = (WORD)(s - a);
                if (k > 1000) k = 1000;
                if (k) {
                    k = LOWORD(GetTabbedTextExtent(dc, a, k, 0, 0));
                    if (k + 8L > w) w = k + 8;
                }
                y += g_lh;
                if (s < e && *s == '\r') s++;
                if (s < e && *s == '\n') s++;
            }
            if (d) GlobalUnlock(d);
            SelectObject(dc, of);
            break;
        }
        case CF_BITMAP: case CF_DSPBITMAP: {
            BITMAP b;
            if (d && GetObject(d, sizeof(b), (LPSTR)&b)) {
                w = b.bmWidth;
                y = b.bmHeight;
            }
            break;
        }
        case CF_DIB: {
            LPBITMAPINFOHEADER b = d ? (LPBITMAPINFOHEADER)GlobalLock(d) : 0;
            if (b) {
                w = b->biWidth;
                y = b->biHeight;
                GlobalUnlock(d);
            }
            break;
        }
        case CF_METAFILEPICT: case CF_DSPMETAFILEPICT: {
            METAFILEPICT FAR *mp = d ? (METAFILEPICT FAR *)GlobalLock(d) : 0;
            int a, b;
            if (mp) {
                MfSize(dc, mp, r.right, r.bottom, &a, &b);
                w = a;
                y = b;
                GlobalUnlock(d);
            }
            break;
        }
        }
        CloseClipboard();
    }
    ReleaseDC(h, dc);
    *pw = w > 32000 ? 32000 : (int)w;
    *ph = y > 32000 ? 32000 : (int)y;
}

static void Bars(HWND h)
{
    RECT r;
    int w, y, i;
    Measure(h, &w, &y);
    for (i = 0; i < 2; i++) {           /* eine Leiste nimmt der anderen Platz */
        GetClientRect(h, &r);
        g_maxx = w > r.right ? w - r.right : 0;
        g_maxy = y > r.bottom ? y - r.bottom : 0;
        SetScrollRange(h, SB_HORZ, 0, g_maxx, FALSE);
        SetScrollRange(h, SB_VERT, 0, g_maxy, FALSE);
    }
    if (g_px > g_maxx) g_px = g_maxx;
    if (g_py > g_maxy) g_py = g_maxy;
    SetScrollPos(h, SB_HORZ, g_px, TRUE);
    SetScrollPos(h, SB_VERT, g_py, TRUE);
}

static void Changed(HWND h)
{
    g_px = g_py = 0;
    Formats();
    Bars(h);
    InvalidateRect(h, NULL, TRUE);
}

static void Scroll(HWND h, int bar, WORD code, int pos)
{
    RECT r;
    int *p = bar == SB_HORZ ? &g_px : &g_py, max = bar == SB_HORZ ? g_maxx : g_maxy, o = *p, page;
    int step = g_lh ? g_lh : 16;
    long n = o;
    GetClientRect(h, &r);
    page = (bar == SB_HORZ ? r.right : r.bottom) - step;
    if (page < step) page = step;
    switch (code) {
    case SB_LINEUP: n -= step; break;
    case SB_LINEDOWN: n += step; break;
    case SB_PAGEUP: n -= page; break;
    case SB_PAGEDOWN: n += page; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: n = pos; break;
    case SB_TOP: n = 0; break;
    case SB_BOTTOM: n = max; break;
    }
    if (n > max) n = max;
    if (n < 0) n = 0;
    if (n == o)
        return;
    *p = (int)n;
    SetScrollPos(h, bar, *p, TRUE);
    ScrollWindow(h, bar == SB_HORZ ? o - *p : 0, bar == SB_VERT ? o - *p : 0, NULL, NULL);
    UpdateWindow(h);
}

/* ---- Zeichnen ------------------------------------------------------------------ */
static void OwnerMsg(HWND h, UINT m, WPARAM wp, LPVOID p, WORD n)
{
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, n);
    HWND o = GetClipboardOwner();
    if (!g)
        return;
    hmemcpy(GlobalLock(g), p, n);
    GlobalUnlock(g);
    if (o)
        SendMessage(o, m, wp ? wp : (WPARAM)h, MAKELPARAM(g, 0));
    GlobalFree(g);
}

static void Center(HDC dc, HWND h, LPCSTR s)
{
    RECT r;
    GetClientRect(h, &r);
    r.top += 8;
    DrawText(dc, s, -1, &r, DT_CENTER | DT_WORDBREAK);
}

static void PaintText(HDC dc, LPSTR s, LPSTR e, RECT FAR *clip)
{
    LPSTR a;
    long y = -g_py;
    HFONT of = SelectObject(dc, TextFont());
    while (s < e && *s && y < clip->bottom) {
        WORD k;
        for (a = s; s < e && *s && *s != '\r' && *s != '\n'; s++)
            ;
        k = (WORD)(s - a);
        if (k > 1000) k = 1000;
        if (k && y + g_lh > clip->top)
            TabbedTextOut(dc, 4 - g_px, (int)y, a, k, 0, NULL, 4 - g_px);
        y += g_lh;
        if (s < e && *s == '\r') s++;
        if (s < e && *s == '\n') s++;
    }
    SelectObject(dc, of);
}

static void PaintPalette(HDC dc, HWND h)
{
    RECT r;
    WORD n = 0;
    int i, x, y;
    HPALETTE p = GetClipboardData(CF_PALETTE);
    if (!p || !GetObject(p, sizeof(n), (LPSTR)&n) || !n)
        return;
    GetClientRect(h, &r);
    if (n > 256) n = 256;
    for (i = 0; i < n; i++) {
        HBRUSH b = CreateSolidBrush(PALETTEINDEX(i)), o;
        x = i % 16 * (r.right / 16);
        y = i / 16 * (r.bottom / ((n + 15) / 16));
        o = SelectObject(dc, b);
        Rectangle(dc, x, y, x + r.right / 16 + 1, y + r.bottom / ((n + 15) / 16) + 1);
        SelectObject(dc, o);
        DeleteObject(b);
    }
}

static void Paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    HANDLE d;
    HPALETTE pal = 0, op = 0;
    if (!g_shown) {
        Center(dc, h, CountClipboardFormats() ?
               T("Der Inhalt der Zwischenablage l\xE4\xDFt sich nicht anzeigen.",
                 "The contents of the clipboard cannot be displayed.") :
               T("Die Zwischenablage ist leer.", "The clipboard is empty."));
        EndPaint(h, &ps);
        return;
    }
    if (g_shown == CF_OWNERDISPLAY) {
        OwnerMsg(h, WM_PAINTCLIPBOARD, 0, &ps, sizeof(ps));
        EndPaint(h, &ps);
        return;
    }
    if (!OpenClipboard(h)) {
        EndPaint(h, &ps);
        return;
    }
    if (g_shown != CF_TEXT && IsClipboardFormatAvailable(CF_PALETTE) &&
        (pal = GetClipboardData(CF_PALETTE)) != 0) {
        op = SelectPalette(dc, pal, FALSE);
        RealizePalette(dc);
    }
    d = GetClipboardData(g_shown);
    if (!d)
        Center(dc, h, T("Das Programm hat die Daten nicht geliefert.",
                        "The application did not supply the data."));
    else
        switch (g_shown) {
        case CF_TEXT: case CF_OEMTEXT: case CF_DSPTEXT: {
            LPSTR s = GlobalLock(d);
            if (s) PaintText(dc, s, TextEnd(d, s), &ps.rcPaint);
            GlobalUnlock(d);
            break;
        }
        case CF_BITMAP: case CF_DSPBITMAP: {
            BITMAP b;
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP ob = SelectObject(mem, d);
            GetObject(d, sizeof(b), (LPSTR)&b);
            if (pal) {
                SelectPalette(mem, pal, FALSE);
                RealizePalette(mem);
            }
            BitBlt(dc, -g_px, -g_py, b.bmWidth, b.bmHeight, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteDC(mem);
            break;
        }
        case CF_DIB: {
            LPBITMAPINFOHEADER b = (LPBITMAPINFOHEADER)GlobalLock(d);
            if (b) {
                LPSTR bits = (LPSTR)b + (WORD)b->biSize + DibColors(b) * sizeof(RGBQUAD);
                SetDIBitsToDevice(dc, -g_px, -g_py, (WORD)b->biWidth, (WORD)b->biHeight, 0, 0, 0,
                                  (WORD)b->biHeight, bits, (LPBITMAPINFO)b, DIB_RGB_COLORS);
            }
            GlobalUnlock(d);
            break;
        }
        case CF_METAFILEPICT: case CF_DSPMETAFILEPICT: {
            METAFILEPICT FAR *mp = (METAFILEPICT FAR *)GlobalLock(d);
            RECT r;
            int w, y, o;
            if (mp) {
                GetClientRect(h, &r);
                MfSize(dc, mp, r.right, r.bottom, &w, &y);
                o = SaveDC(dc);
                SetMapMode(dc, mp->mm);
                SetViewportOrg(dc, -g_px, -g_py);
                if (mp->mm == MM_ISOTROPIC || mp->mm == MM_ANISOTROPIC) {
                    if (mp->mm == MM_ISOTROPIC && mp->xExt && mp->yExt)
                        SetWindowExt(dc, mp->xExt < 0 ? -mp->xExt : mp->xExt,
                                     mp->yExt < 0 ? -mp->yExt : mp->yExt);
                    SetViewportExt(dc, w, y);
                }
                PlayMetaFile(dc, mp->hMF);
                RestoreDC(dc, o);
            }
            GlobalUnlock(d);
            break;
        }
        case CF_PALETTE:
            PaintPalette(dc, h);
            break;
        default:
            Center(dc, h, T("Dieses Format l\xE4\xDFt sich nicht anzeigen.",
                            "This format cannot be displayed."));
        }
    if (op)
        SelectPalette(dc, op, FALSE);
    CloseClipboard();
    EndPaint(h, &ps);
}

/* ---- .CLP ------------------------------------------------------------------------ */
static BOOL FileDlg(BOOL save, char *f, int n)
{
    static OPENFILENAME o;
    static char flt[80];
    int i;
    lstrcpy(flt, T("Zwischenablage (*.CLP)|*.CLP|Alle Dateien (*.*)|*.*|",
                   "Clipboard Files (*.CLP)|*.CLP|All Files (*.*)|*.*|"));
    for (i = 0; flt[i]; i++)
        if (flt[i] == '|')
            flt[i] = 0;
    flt[i + 1] = 0;
    memset(&o, 0, sizeof(o));
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_wnd;
    o.lpstrFilter = flt;
    o.nFilterIndex = 1;
    o.lpstrFile = f;
    o.nMaxFile = n;
    o.lpstrDefExt = "CLP";
    o.Flags = OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileName(&o) : GetOpenFileName(&o);
}

/* Bild -> gepacktes DIB (Griff eines Speicherblocks), damit die Datei auch
   mit anderer Farbtiefe lesbar bleibt */
static HGLOBAL MakeDib(HBITMAP hb)
{
    BITMAP b;
    BITMAPINFOHEADER bh;
    LPBITMAPINFOHEADER p;
    HGLOBAL g;
    HDC dc;
    HPALETTE pal = IsClipboardFormatAvailable(CF_PALETTE) ? GetClipboardData(CF_PALETTE) : 0, op = 0;
    DWORD n;
    if (!GetObject(hb, sizeof(b), (LPSTR)&b))
        return 0;
    memset(&bh, 0, sizeof(bh));
    bh.biSize = sizeof(bh);
    bh.biWidth = b.bmWidth;
    bh.biHeight = b.bmHeight;
    bh.biPlanes = 1;
    bh.biBitCount = b.bmPlanes * b.bmBitsPixel;
    bh.biBitCount = bh.biBitCount == 1 ? 1 : bh.biBitCount <= 4 ? 4 : bh.biBitCount <= 8 ? 8 : 24;
    bh.biSizeImage = (((DWORD)b.bmWidth * bh.biBitCount + 31) / 32) * 4 * b.bmHeight;
    n = sizeof(bh) + DibColors(&bh) * sizeof(RGBQUAD);
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n + bh.biSizeImage);
    if (!g)
        return 0;
    p = (LPBITMAPINFOHEADER)GlobalLock(g);
    *p = bh;
    dc = GetDC(g_wnd);
    if (pal) {
        op = SelectPalette(dc, pal, FALSE);
        RealizePalette(dc);
    }
    GetDIBits(dc, hb, 0, b.bmHeight, (LPSTR)p + (WORD)n, (LPBITMAPINFO)p, DIB_RGB_COLORS);
    p->biSizeImage = bh.biSizeImage;
    if (op)
        SelectPalette(dc, op, FALSE);
    ReleaseDC(g_wnd, dc);
    GlobalUnlock(g);
    return g;
}

/* ein Format an die Datei haengen -> Laenge, -1 = Fehler, 0 = nichts */
static long PutFmt(HFILE f, WORD id, HANDLE d)
{
    long n = 0, r;
    switch (id) {
    case CF_OWNERDISPLAY:
        return 0;
    case CF_BITMAP: case CF_DSPBITMAP: {
        BITMAP b;
        HGLOBAL g;
        void __huge *p;
        if (!GetObject(d, sizeof(b), (LPSTR)&b))
            return 0;
        b.bmBits = 0;
        n = (long)b.bmWidthBytes * b.bmHeight * b.bmPlanes;
        g = GlobalAlloc(GMEM_MOVEABLE, n);
        if (!g)
            return -1;
        p = GlobalLock(g);
        GetBitmapBits(d, n, p);
        r = _lwrite(f, (LPSTR)&b, sizeof(b)) == sizeof(b) && _hwrite(f, p, n) == n;
        GlobalUnlock(g);
        GlobalFree(g);
        return r ? n + sizeof(b) : -1;
    }
    case CF_METAFILEPICT: case CF_DSPMETAFILEPICT: {
        METAFILEPICT FAR *mp = (METAFILEPICT FAR *)GlobalLock(d);
        METAFILEPICT m;
        HMETAFILE c;
        HGLOBAL g;
        if (!mp)
            return 0;
        m = *mp;
        GlobalUnlock(d);
        c = CopyMetaFile(m.hMF, NULL);          /* GetMetaFileBits nimmt sie weg */
        g = c ? GetMetaFileBits(c) : 0;
        if (!g)
            return -1;
        n = GlobalSize(g);
        m.hMF = 0;
        r = _lwrite(f, (LPSTR)&m, sizeof(m)) == sizeof(m) && _hwrite(f, GlobalLock(g), n) == n;
        GlobalUnlock(g);
        c = SetMetaFileBits(g);
        if (c)
            DeleteMetaFile(c);
        return r ? n + sizeof(m) : -1;
    }
    case CF_PALETTE: {
        static struct { WORD ver, n; PALETTEENTRY e[256]; } lp;
        lp.ver = 0x300;
        lp.n = 0;
        GetObject(d, sizeof(lp.n), (LPSTR)&lp.n);
        if (!lp.n || lp.n > 256)
            return 0;
        GetPaletteEntries(d, 0, lp.n, lp.e);
        n = 4 + lp.n * 4;
        return _lwrite(f, (LPSTR)&lp, (UINT)n) == (UINT)n ? n : -1;
    }
    }
    n = GlobalSize(d);
    if (!n)
        return 0;
    r = _hwrite(f, GlobalLock(d), n) == n;
    GlobalUnlock(d);
    return r ? n : -1;
}

static void Save(void)
{
    static struct clpent e;
    WORD hdr[2], i, k = 0, n;
    HFILE f;
    HGLOBAL g = 0;
    long r, off;
    BOOL ok = TRUE, dib = FALSE;
    if (!CountClipboardFormats()) {
        Box(T("Die Zwischenablage ist leer.", "The clipboard is empty."));
        return;
    }
    if (!FileDlg(TRUE, g_file, sizeof(g_file)))
        return;
    if (!OpenClipboard(g_wnd))
        return;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    f = _lcreat(g_file, 0);
    if (f == HFILE_ERROR) {
        CloseClipboard();
        Box(T("Die Datei l\xE4\xDFt sich nicht anlegen.", "The file cannot be created."));
        return;
    }
    n = g_nid;
    if (IsClipboardFormatAvailable(CF_BITMAP) && !IsClipboardFormatAvailable(CF_DIB))
        dib = TRUE;
    hdr[0] = CLP_ID;
    hdr[1] = 0;
    off = sizeof(hdr) + (long)(n + dib) * sizeof(e);
    memset(&e, 0, sizeof(e));                   /* Platz fuer das Verzeichnis */
    _lwrite(f, (LPSTR)hdr, sizeof(hdr));
    for (i = 0; i < n + dib; i++)
        ok &= _lwrite(f, (LPSTR)&e, sizeof(e)) == sizeof(e);
    for (i = 0; ok && i < n + dib; i++) {
        HANDLE d;
        memset(&e, 0, sizeof(e));
        if (i < n) {
            e.id = g_id[i];
            d = GetClipboardData(e.id);
        } else {
            e.id = CF_DIB;
            d = g = MakeDib(GetClipboardData(CF_BITMAP));
        }
        if (!d)
            continue;
        _llseek(f, off, 0);
        r = PutFmt(f, e.id, d);
        if (r < 0)
            ok = FALSE;
        if (r <= 0)
            continue;
        e.len = r;
        e.off = off;
        if (e.id >= 0xC000)
            GetClipboardFormatName(e.id, e.name, NAMELEN);
        _llseek(f, sizeof(hdr) + (long)k * sizeof(e), 0);
        ok &= _lwrite(f, (LPSTR)&e, sizeof(e)) == sizeof(e);
        off += r;
        k++;
    }
    if (g)
        GlobalFree(g);
    hdr[1] = k;
    _llseek(f, 0L, 0);
    ok &= _lwrite(f, (LPSTR)hdr, sizeof(hdr)) == sizeof(hdr);
    _lclose(f);
    CloseClipboard();
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    if (!ok)
        Box(T("Fehler beim Schreiben (Datentr\xE4ger voll?).", "Error writing the file (disk full?)."));
}

/* Daten eines Formats lesen -> Griff fuer SetClipboardData, 0 = geht nicht */
static HANDLE GetFmt(HFILE f, WORD id, long n, long fsize, long off)
{
    HGLOBAL g;
    HANDLE r = 0;
    BITMAP b;
    METAFILEPICT m;
    if (n <= 0 || off < 0 || off > fsize || n > fsize - off)
        return 0;
    _llseek(f, off, 0);
    if (id == CF_BITMAP || id == CF_DSPBITMAP) {
        HDC dc = GetDC(g_wnd);
        int pl = GetDeviceCaps(dc, PLANES), bp = GetDeviceCaps(dc, BITSPIXEL);
        ReleaseDC(g_wnd, dc);
        if (n <= sizeof(b) || _lread(f, (LPSTR)&b, sizeof(b)) != sizeof(b))
            return 0;
        n -= sizeof(b);
        if (b.bmWidth <= 0 || b.bmHeight <= 0 || !b.bmPlanes || !b.bmBitsPixel ||
            b.bmWidthBytes != (int)(((DWORD)b.bmWidth * b.bmBitsPixel + 15) / 16 * 2) ||
            n < (long)b.bmWidthBytes * b.bmHeight * b.bmPlanes ||
            !((b.bmPlanes == 1 && b.bmBitsPixel == 1) || (b.bmPlanes == pl && b.bmBitsPixel == bp)))
            return 0;                           /* andere Farbtiefe: das DIB gilt */
    } else if (id == CF_METAFILEPICT || id == CF_DSPMETAFILEPICT) {
        if (n <= sizeof(m) || _lread(f, (LPSTR)&m, sizeof(m)) != sizeof(m))
            return 0;
        n -= sizeof(m);
    }
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, n);
    if (!g)
        return 0;
    if (_hread(f, GlobalLock(g), n) != n) {
        GlobalUnlock(g);
        GlobalFree(g);
        return 0;
    }
    switch (id) {
    case CF_BITMAP: case CF_DSPBITMAP:
        b.bmBits = 0;
        r = CreateBitmapIndirect(&b);
        if (r)
            SetBitmapBits(r, n, GlobalLock(g));
        break;
    case CF_METAFILEPICT: case CF_DSPMETAFILEPICT: {
        HMETAFILE mf;
        METAFILEPICT FAR *mp;
        GlobalUnlock(g);
        mf = SetMetaFileBits(g);                /* gehoert jetzt der Metadatei */
        r = mf ? GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(m)) : 0;
        if (r) {
            mp = (METAFILEPICT FAR *)GlobalLock(r);
            *mp = m;
            mp->hMF = mf;
            GlobalUnlock(r);
        }
        return r;
    }
    case CF_PALETTE: {
        LPLOGPALETTE p = (LPLOGPALETTE)GlobalLock(g);
        if (n >= 8 && n >= 4L + p->palNumEntries * 4L)
            r = CreatePalette(p);
        break;
    }
    default:
        GlobalUnlock(g);
        return g;
    }
    GlobalUnlock(g);
    GlobalFree(g);
    return r;
}

static void Load(LPCSTR name)
{
    static struct clpent e;
    WORD hdr[2], i, k = 0;
    long size;
    HFILE f = _lopen(name, OF_READ);
    if (f == HFILE_ERROR) {
        Box(T("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.", "The file cannot be opened."));
        return;
    }
    size = _llseek(f, 0L, 2);
    _llseek(f, 0L, 0);
    if (_lread(f, (LPSTR)hdr, sizeof(hdr)) != sizeof(hdr) || hdr[0] != CLP_ID || !hdr[1] ||
        hdr[1] > 200) {
        _lclose(f);
        Box(T("Das ist keine Datei der Zwischenablage.", "This is not a clipboard file."));
        return;
    }
    if (CountClipboardFormats() &&
        MessageBox(g_wnd, T("Inhalt der Zwischenablage ersetzen?", "Clear the contents of the clipboard?"),
                   T("Zwischenablage", "Clipboard"), MB_YESNO | MB_ICONQUESTION) != IDYES) {
        _lclose(f);
        return;
    }
    if (OpenClipboard(g_wnd)) {
        SetCursor(LoadCursor(NULL, IDC_WAIT));
        EmptyClipboard();
        for (i = 0; i < hdr[1]; i++) {
            HANDLE d;
            _llseek(f, sizeof(hdr) + (long)i * sizeof(e), 0);
            if (_lread(f, (LPSTR)&e, sizeof(e)) != sizeof(e))
                break;
            e.name[NAMELEN - 1] = 0;
            d = GetFmt(f, e.id, e.len, size, e.off);
            if (e.id >= 0xC000)
                e.id = RegisterClipboardFormat(e.name);
            if (d && e.id) {
                SetClipboardData(e.id, d);
                k++;
            }
        }
        CloseClipboard();
        SetCursor(LoadCursor(NULL, IDC_ARROW));
        if (!k)
            Box(T("Die Datei enth\xE4lt nichts Lesbares.", "The file contains nothing readable."));
    }
    _lclose(f);
}

/* ---- Fenster ----------------------------------------------------------------------- */
long FAR PASCAL WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CREATE:
        g_wnd = h;
        g_next = SetClipboardViewer(h);
        return 0;
    case WM_DRAWCLIPBOARD:
        Changed(h);
        if (g_next)
            SendMessage(g_next, m, wp, lp);
        return 0;
    case WM_CHANGECBCHAIN:
        if ((HWND)wp == g_next)
            g_next = (HWND)LOWORD(lp);
        else if (g_next)
            SendMessage(g_next, m, wp, lp);
        return 0;
    case WM_SIZE:
        if (g_shown == CF_OWNERDISPLAY) {
            RECT r;
            GetClientRect(h, &r);
            OwnerMsg(h, WM_SIZECLIPBOARD, 0, &r, sizeof(r));
        }
        if (wp != SIZE_MINIMIZED) {
            Bars(h);
            if (g_shown == CF_METAFILEPICT || g_shown == CF_PALETTE)
                InvalidateRect(h, NULL, TRUE);
        }
        return 0;
    case WM_PAINT:
        Paint(h);
        return 0;
    case WM_QUERYNEWPALETTE:
    case WM_PALETTECHANGED:
        if ((HWND)wp != h && g_shown && g_shown != CF_TEXT)
            InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_HSCROLL:
        Scroll(h, SB_HORZ, wp, LOWORD(lp));
        return 0;
    case WM_VSCROLL:
        Scroll(h, SB_VERT, wp, LOWORD(lp));
        return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_DELETE: PostMessage(h, WM_COMMAND, ID_CLEAR, 0); break;
        case VK_UP: Scroll(h, SB_VERT, SB_LINEUP, 0); break;
        case VK_DOWN: Scroll(h, SB_VERT, SB_LINEDOWN, 0); break;
        case VK_PRIOR: Scroll(h, SB_VERT, SB_PAGEUP, 0); break;
        case VK_NEXT: Scroll(h, SB_VERT, SB_PAGEDOWN, 0); break;
        case VK_HOME: Scroll(h, SB_VERT, SB_TOP, 0); break;
        case VK_END: Scroll(h, SB_VERT, SB_BOTTOM, 0); break;
        case VK_LEFT: Scroll(h, SB_HORZ, SB_LINEUP, 0); break;
        case VK_RIGHT: Scroll(h, SB_HORZ, SB_LINEDOWN, 0); break;
        }
        return 0;
    case WM_INITMENUPOPUP: {
        UINT g = CountClipboardFormats() ? MF_ENABLED : MF_GRAYED;
        EnableMenuItem((HMENU)wp, ID_CLEAR, g);
        EnableMenuItem((HMENU)wp, ID_SAVE, g);
        return 0;
    }
    case WM_COMMAND:
        if (wp >= ID_AUTO && wp <= ID_AUTO + g_nid) {
            g_fmt = wp == ID_AUTO ? 0 : g_id[wp - ID_AUTO - 1];
            Changed(h);
            return 0;
        }
        switch (wp) {
        case ID_OPEN:
            if (FileDlg(FALSE, g_file, sizeof(g_file)))
                Load(g_file);
            return 0;
        case ID_SAVE: Save(); return 0;
        case ID_EXIT: PostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_CLEAR:
            if (CountClipboardFormats() &&
                MessageBox(h, T("Inhalt der Zwischenablage l\xF6schen?",
                                "Clear the contents of the clipboard?"),
                           T("Zwischenablage", "Clipboard"), MB_YESNO | MB_ICONQUESTION) == IDYES &&
                OpenClipboard(h)) {
                EmptyClipboard();
                CloseClipboard();
            }
            return 0;
        case AT_IDHELP:
            AtHelp(h, HLP_CLIPBRD);
            return 0;
        case ID_INFO:
            MessageBox(h, T("Zwischenablage - zeigt, was Ausschneiden und Kopieren\n"
                            "abgelegt haben, und speichert es als .CLP-Datei.",
                            "Clipboard - shows what Cut and Copy have stored\n"
                            "and saves it as a .CLP file."), "Info", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_DESTROY:
        ChangeClipboardChain(h, g_next);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG msg;
    HMENU mb, p;
    HWND h;
    if (prev) {                                 /* einer reicht           */
        h = FindWindow("ClipbrdWndClass", NULL);
        if (h) {
            if (IsIconic(h))
                ShowWindow(h, SW_RESTORE);
            BringWindowToTop(h);
            return 0;
        }
    }
    g_inst = inst;
    g_en = IsEnglish();
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = (WNDPROC)WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "ClipbrdWndClass";
    if (!prev && !RegisterClass(&wc))
        return 1;
    mb = CreateMenu();
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, ID_OPEN, T("\xD6&ffnen...", "&Open..."));
    AppendMenu(p, MF_STRING, ID_SAVE, T("Speichern &unter...", "Save &As..."));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_EXIT, T("&Beenden", "E&xit"));
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Datei", "&File"));
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, ID_CLEAR, T("&L\xF6schen\tEntf", "&Delete\tDel"));
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Bearbeiten", "&Edit"));
    g_view = CreatePopupMenu();
    AppendMenu(mb, MF_POPUP, (UINT)g_view, T("&Anzeige", "&Display"));
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, AT_IDHELP, T("&Inhalt\tF1", "&Index\tF1"));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_INFO, "I&nfo...");
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Hilfe", "&Help"));
    h = CreateWindow("ClipbrdWndClass", T("Zwischenablage", "Clipboard"),
                     WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_VSCROLL,
                     CW_USEDEFAULT, 0, 420, 280, NULL, mb, inst, NULL);
    if (!h)
        return 1;
    ShowWindow(h, show);
    UpdateWindow(h);
    while (*cmd == ' ')
        cmd++;
    if (*cmd) {
        lstrcpyn(g_file, cmd, sizeof(g_file));
        Load(g_file);
    }
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1)
            AtHelp(h, HLP_CLIPBRD);
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}
