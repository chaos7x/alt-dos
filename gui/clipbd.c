/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Zwischenablage von USER (Win16).
 *
 * Verhalten wie Windows 3.1, gemessen mit dem Vergleichstest R_IPC
 * ("IPC.Clip.*", docs/WIN16-TEST.md): Tabelle der Formate in der
 * Reihenfolge des Setzens, Kennungen bleiben gueltig, bis die Ablage
 * geleert wird (dann GlobalFree bzw. DeleteObject wie Windows);
 * SetClipboardData(f, 0) = verzoegertes Liefern ueber WM_RENDERFORMAT an
 * den Besitzer, beim Zerstoeren des Besitzers WM_RENDERALLFORMATS;
 * EmptyClipboard schickt dem alten Besitzer WM_DESTROYCLIPBOARD;
 * CloseClipboard nach einer Aenderung ergaenzt CF_OEMTEXT zu CF_TEXT
 * (bzw. umgekehrt, erzeugt erst beim Lesen) und schickt dem ersten
 * Betrachter WM_DRAWCLIPBOARD; Betrachterkette mit WM_CHANGECBCHAIN.
 *
 * Text teilt die GUI mit den FAPI-Programmen ueber die Ablage des Kernels
 * (NKD_CLIPPUT/CLIPGET, Zeichen in CP437): gesetzter Text geht sofort
 * dorthin. Steht dort etwas anderes als zuletzt gesehen (ein FAPI-Programm
 * oder ein Eingabefeld hat kopiert), gilt die Ablage als neu: Besitzer
 * bekommt WM_DESTROYCLIPBOARD, die Tabelle enthaelt dann CF_TEXT und
 * CF_OEMTEXT aus der Kernel-Ablage (Kennung CF_FAPI).
 *
 * Modell large mit -zc -zt0 -zdp wie g16x.c (nichts in DGROUP).
 */
#include "gui.h"

WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
BOOL  API GlobalUnlock(WORD h);
DWORD API GlobalSize(WORD h);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL  API DeleteObject(HGDIOBJ o);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
short API GetSystemMetrics(short i);
short API GetDeviceCaps(HDC h, short i);
void  API GetWindowRect(HWND h, LPRECT r);
HWND  API GetActiveWindow(void);
HWND  API GetFocus(void);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
void  API MessageBeep(WORD t);
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
short API GetDIBits(HDC hd, HBITMAP hb, WORD start, WORD n, void FAR *bits, void FAR *bi, WORD use);
WORD  API GetSystemPaletteEntries(HDC h, WORD start, WORD n, void FAR *out);
WORD  API CreatePalette(const void FAR *lp);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
void taskmgr_key(void);                 /* user2.c                       */

#define WM_RENDERFORMAT     0x0305
#define WM_RENDERALLFORMATS 0x0306
#define WM_DESTROYCLIPBOARD 0x0307
#define WM_DRAWCLIPBOARD    0x0308
#define WM_CHANGECBCHAIN    0x030D

#define CF_TEXT     1
#define CF_BITMAP   2
#define CF_OEMTEXT  7
#define CF_PALETTE  9
#define CF_DSPBITMAP 0x82
#define CF_FAPI     0xFFFF                      /* Kennung: aus der Kernel-Ablage */
#define NCF         24
#define CMAX        16384

struct cfe { WORD fmt, h; BYTE synth; };
static struct cfe cft[NCF];
static short cfn;
static BYTE c_open, c_chg, c_rend;
static HWND c_wnd, c_own, c_view;
static WORD k_len, k_sum;                       /* Kernel-Ablage zuletzt gesehen */
static WORD c_sel;                              /* Daten aus der Kernel-Ablage */

static int alive(HWND h) { return h && wptr(h) != 0; }

static int held(void)
{
    if (c_open && c_wnd && !alive(c_wnd))
        c_open = 0;
    return c_open || c_rend;
}

static short cf_find(WORD f)
{
    short i;
    for (i = 0; i < cfn; i++)
        if (cft[i].fmt == f)
            return i;
    return -1;
}

void clip_ffree(void);                  /* clipvw.c: Dateiform verwerfen  */
static void cf_freeh(short i)
{
    WORD h = cft[i].h, f = cft[i].fmt;
    clip_ffree();
    cft[i].h = 0;
    if (!h || h == CF_FAPI)
        return;
    if (f == CF_BITMAP || f == CF_PALETTE || f == CF_DSPBITMAP)
        DeleteObject(h);
    else
        GlobalFree(h);
}

static void cf_clear(void)
{
    short i;
    for (i = 0; i < cfn; i++)
        cf_freeh(i);
    cfn = 0;
}

static void own_destroy(void)
{
    if (alive(c_own))
        SendMessage(c_own, WM_DESTROYCLIPBOARD, 0, 0);
}

static void draw_view(void)
{
    if (alive(c_view))
        SendMessage(c_view, WM_DRAWCLIPBOARD, 0, 0);
    else
        c_view = 0;
}

static WORD sum(BYTE FAR *p, WORD n)
{
    WORD s = n, i;
    for (i = 0; i < n; i++)
        s = (WORD)((s << 1) | (s >> 15)) + p[i];
    return s;
}

/* Kernel-Ablage lesen: Selektor mit den Daten (Null dahinter), Laenge */
static WORD kget(WORD FAR *len)
{
    WORD s = seg_new(CMAX + 1), n;
    *len = 0;
    if (!s)
        return 0;
    n = fapi_call(NKD_CLIPGET, s, 0, CMAX);
    if (NK_FAILED(n))
        n = 0;
    ((char FAR *)MKFP(s, 0))[n] = 0;
    *len = n;
    return s;
}

static void kseen(void)
{
    WORD n, s = kget(&n);
    k_len = n;
    k_sum = s ? sum(MKFP(s, 0), n) : 0;
    if (s)
        seg_del(s);
}

static void cf_add(WORD f, WORD h, BYTE synth)
{
    if (cfn < NCF) {
        cft[cfn].fmt = f;
        cft[cfn].h = h;
        cft[cfn].synth = synth;
        cfn++;
    }
}

/* Hat ein anderer (FAPI-Programm, Eingabefeld) Text in die Kernel-Ablage
   gelegt, ist das der neue Inhalt */
static void sync(void)
{
    WORD n, s;
    if (c_rend)
        return;
    s = kget(&n);
    if (!s)
        return;
    if (n != k_len || sum(MKFP(s, 0), n) != k_sum) {
        k_len = n;
        k_sum = sum(MKFP(s, 0), n);
        own_destroy();
        cf_clear();
        c_own = 0;
        if (n) {
            cf_add(CF_TEXT, CF_FAPI, 0);
            cf_add(CF_OEMTEXT, CF_FAPI, 0);
        }
        draw_view();
    }
    seg_del(s);
}

/* Text (ANSI oder OEM) in die Kernel-Ablage */
static void kput(WORD h, int ansi)
{
    char FAR *p = (char FAR *)GlobalLock(h);
    WORD n, i, s;
    if (!p)
        return;
    for (n = 0; p[n] && n < CMAX - 1; n++)
        ;
    s = seg_new(n + 1);
    if (s) {
        for (i = 0; i < n; i++)
            ((char FAR *)MKFP(s, 0))[i] = ansi ? ansi2oem(p[i]) : p[i];
        fapi_call(NKD_CLIPPUT, s, 0, n);
        seg_del(s);
    }
    GlobalUnlock(h);
    kseen();
}

/* Kopie eines Textblocks, umgesetzt ANSI <-> OEM */
static WORD conv(WORD src, int to_oem)
{
    char FAR *p = (char FAR *)GlobalLock(src), FAR *q;
    WORD n, i, h;
    if (!p)
        return 0;
    for (n = 0; p[n] && n < 0xFFF0U; n++)
        ;
    h = GlobalAlloc(0x2042, n + 1);             /* DDESHARE|MOVEABLE|ZEROINIT */
    if (h && (q = (char FAR *)GlobalLock(h)) != 0) {
        for (i = 0; i < n; i++)
            q[i] = to_oem ? ansi2oem(p[i]) : oem2ansi(p[i]);
        q[n] = 0;
        GlobalUnlock(h);
    }
    GlobalUnlock(src);
    return h;
}

/* Text aus der Kernel-Ablage; der Selektor gilt bis zum naechsten Aufruf */
static WORD fapi_text(WORD f)
{
    WORD n, i;
    char FAR *p;
    if (c_sel)
        seg_del(c_sel);
    c_sel = kget(&n);
    if (!c_sel)
        return 0;
    p = MKFP(c_sel, 0);
    if (f == CF_TEXT)
        for (i = 0; i < n; i++)
            p[i] = oem2ansi(p[i]);
    return c_sel;
}

static WORD data(WORD f)
{
    short i = cf_find(f), j;
    if (i < 0)
        return 0;
    if (cft[i].h == CF_FAPI)
        return fapi_text(f);
    if (cft[i].h)
        return cft[i].h;
    if (cft[i].synth) {                         /* CF_OEMTEXT <-> CF_TEXT  */
        WORD src = data(f == CF_TEXT ? CF_OEMTEXT : CF_TEXT);
        if (!src || (i = cf_find(f)) < 0)
            return 0;
        cft[i].h = conv(src, f == CF_OEMTEXT);
        return cft[i].h;
    }
    if (!alive(c_own))
        return 0;
    c_rend++;
    SendMessage(c_own, WM_RENDERFORMAT, f, 0);
    c_rend--;
    j = cf_find(f);
    return j >= 0 && cft[j].h != CF_FAPI ? cft[j].h : 0;
}

BOOL API OpenClipboard(HWND h)
{
    if (held() && c_open && c_wnd != h)
        return 0;
    if (!c_open)
        sync();
    c_open = 1;
    c_wnd = h;
    return 1;
}

static void dib_free(void);
BOOL API CloseClipboard(void)
{
    if (!c_open || (c_wnd && !alive(c_wnd))) {
        c_open = 0;
        return 0;
    }
    c_open = 0;
    dib_free();
    clip_ffree();
    if (c_chg) {
        c_chg = 0;
        if (cf_find(CF_TEXT) >= 0 && cf_find(CF_OEMTEXT) < 0)
            cf_add(CF_OEMTEXT, 0, 1);
        else if (cf_find(CF_OEMTEXT) >= 0 && cf_find(CF_TEXT) < 0)
            cf_add(CF_TEXT, 0, 1);
        draw_view();
    }
    return 1;
}

HWND API GetOpenClipboardWindow(void) { return held() && c_open ? c_wnd : 0; }
HWND API GetClipboardOwner(void) { return alive(c_own) ? c_own : 0; }

BOOL API EmptyClipboard(void)
{
    if (!held())
        return 0;
    own_destroy();
    cf_clear();
    dib_free();
    c_own = c_wnd;
    c_chg = 1;
    fapi_call(NKD_CLIPPUT, 0, 0, 0);
    kseen();
    return 1;
}

WORD API SetClipboardData(WORD f, WORD h)
{
    short i, k;
    if (!held() || !f)
        return 0;
    if (h) {                            /* gehoert jetzt der Ablage und   */
        own_set(h, 0);                  /* ueberlebt das Programm         */
        if (f == 3) {     /* CF_METAFILEPICT */ /* samt der Metadatei darin       */
            WORD FAR *q = (WORD FAR *)GlobalLock(h);
            if (q)
                own_set(q[3], 0);
        }
    }
    i = cf_find(f);
    if (i >= 0) {
        if (cft[i].h != h)              /* derselbe Griff noch einmal     */
            cf_freeh(i);
        cft[i].h = h;
        cft[i].synth = 0;
    } else
        cf_add(f, h, 0);
    if (f == CF_TEXT || f == CF_OEMTEXT)        /* abgeleitete Kopie neu    */
        for (k = 0; k < cfn; k++)
            if (cft[k].synth)
                cf_freeh(k);
    if (!c_rend)
        c_chg = 1;
    if (h && (f == CF_TEXT || (f == CF_OEMTEXT && cf_find(CF_TEXT) < 0)))
        kput(h, f == CF_TEXT);
    return h;
}

WORD API GetClipboardData(WORD f)
{
    if (!held())                                /* wie Windows: nur offen   */
        return 0;
    return data(f);
}

BOOL API IsClipboardFormatAvailable(WORD f)
{
    if (!c_open)
        sync();
    return cf_find(f) >= 0;
}

WORD API EnumClipboardFormats(WORD f)
{
    short i;
    if (!held())
        return 0;
    if (!f)
        return cfn ? cft[0].fmt : 0;
    i = cf_find(f);
    return i >= 0 && i + 1 < cfn ? cft[i + 1].fmt : 0;
}

short API CountClipboardFormats(void)
{
    if (!c_open)
        sync();
    return cfn;
}

/* ---- eigene Programme (FX-Kunden, apps/guiclip.c) --------------------
   Sie erreichen die globalen Bloecke hier nicht: Daten werden in Stuecken
   kopiert. Bloecke ueber 64 KB liegen in Kacheln im Abstand 8 */
static WORD p_h, p_fmt;                         /* Block im Aufbau        */

static int is_obj(WORD f) { return f == CF_BITMAP || f == CF_PALETTE || f == CF_DSPBITMAP; }
static int is_txt(WORD f) { return f == CF_TEXT || f == CF_OEMTEXT; }

/* Stueck n Byte zwischen p und dem Block ab off (Kachelgrenze beachten) */
void clip_part(WORD h, DWORD off, BYTE FAR *p, WORD n, int put)
{
    WORD sel = SELOF((void FAR *)GlobalLock(h)), o, k;
    while (n) {
        BYTE FAR *q;
        o = LOWORD(off);
        q = MKFP(sel + HIWORD(off) * 8, o);
        k = o && n > (WORD)(0 - o) ? (WORD)(0 - o) : n;
        if (put)
            fmemcpy(q, p, k);
        else
            fmemcpy(p, q, k);
        p += k;
        off += k;
        n -= k;
    }
    GlobalUnlock(h);
}

/* total Byte anlegen (off = 0), Stuecke fuellen, nach dem letzten in die
   Ablage. Text bekommt immer eine 0 dahinter */
BOOL API GnClipPut(WORD f, DWORD total, DWORD off, const void FAR *p, WORD n)
{
    if (!off) {
        if (p_h)
            GlobalFree(p_h);
        p_h = 0;
    }
    if (!held() || !f || is_obj(f) || !total || total > 0x3FFFF0UL ||
        off > total || n > total - off)
        return 0;
    if (!off) {
        p_h = GlobalAlloc(0x2042, total + (is_txt(f) ? 1 : 0));
        p_fmt = f;
    }
    if (!p_h || p_fmt != f)
        return 0;
    clip_part(p_h, off, (BYTE FAR *)p, n, 1);
    if (off + n < total)
        return 1;
    if (!SetClipboardData(f, p_h)) {
        GlobalFree(p_h);
        p_h = 0;
        return 0;
    }
    p_h = 0;
    return 1;
}

/* Laenge der Daten: Text samt 0, sonst Groesse des Blocks */
static DWORD clen(WORD f, WORD h)
{
    DWORD n = GlobalSize(h);
    if (is_txt(f)) {
        char FAR *q = (char FAR *)GlobalLock(h);
        WORD i, m = n > 0xFFF0UL ? 0xFFF0u : (WORD)n;
        if (!q)
            return 0;
        for (i = 0; i < m && q[i]; i++)
            ;
        GlobalUnlock(h);
        n = i < m ? i + 1 : i;
    }
    return n;
}

/* Bitmap -> DIB am Stueck, pal: Palette zu 256 Farben oder 0 (auch fuer OleCreateStaticFromData, oledh.c) */
static WORD bmp_dibp(HBITMAP hb, WORD pal)
{
    WORD bm[7], h, bpp, nc;
    DWORD row;
    BYTE FAR *b;
    HDC dc;
    short n;
    if (GetObject(hb, 14, (void FAR *)bm) < 14 || !bm[1] || !bm[2])
        return 0;
    bpp = (bm[4] & 255) * (bm[4] >> 8);         /* bmPlanes * bmBitsPixel  */
    bpp = bpp <= 1 ? 1 : bpp <= 4 ? 4 : bpp <= 8 ? 8 : 24;
    nc = bpp <= 8 ? 1 << bpp : 0;
    row = (((DWORD)bm[1] * bpp + 31) >> 5) << 2;
    h = GlobalAlloc(0x2042, 40 + nc * 4 + row * bm[2]);
    if (!h)
        return 0;
    b = (BYTE FAR *)GlobalLock(h);
    b[0] = 40;
    *(WORD FAR *)(b + 4) = bm[1];
    *(WORD FAR *)(b + 8) = bm[2];
    b[12] = 1;
    b[14] = (BYTE)bpp;
    dc = GetDC(0);
    if (pal) {
        pal = SelectPalette(dc, pal, 0);
        RealizePalette(dc);
    }
    n = GetDIBits(dc, hb, 0, bm[2], b + 40 + nc * 4, b, 0);
    if (pal)
        SelectPalette(dc, pal, 0);
    ReleaseDC(0, dc);
    if (n <= 0) {
        GlobalFree(h);
        return 0;
    }
    return h;
}

WORD bmp_dib(HBITMAP hb) { return bmp_dibp(hb, 0); }

/* CF_DIB fuer FAPI-Programme aus CF_BITMAP bilden (Schreibprogramm: Bild aus
   Paintbrush einfuegen). Win16-Programme sehen es wie unter Windows 3.1
   nicht. Bleibt bis zum naechsten Bild oder CloseClipboard. */
static WORD d_h, d_bmp;
static void dib_free(void)
{
    if (d_h)
        GlobalFree(d_h);
    d_h = d_bmp = 0;
}
static WORD cdata(WORD f)
{
    WORD b;
    if (is_obj(f))
        return 0;
    if (f != 8 || cf_find(8) >= 0 || cf_find(CF_BITMAP) < 0)
        return GetClipboardData(f);
    b = GetClipboardData(CF_BITMAP);
    if (b != d_bmp || !d_h) {
        dib_free();
        d_bmp = b;
        d_h = b ? bmp_dibp(b, cf_find(CF_PALETTE) >= 0 ? GetClipboardData(CF_PALETTE) : 0) : 0;
    }
    return d_h;
}

DWORD API GnClipSize(WORD f)
{
    WORD h = cdata(f);
    return h ? clen(f, h) : 0;
}

WORD API GnClipGet(WORD f, DWORD off, BYTE FAR *p, WORD n)
{
    WORD h = cdata(f);
    DWORD len = h ? clen(f, h) : 0;
    if (off >= len)
        return 0;
    if (n > len - off)
        n = (WORD)(len - off);
    clip_part(h, off, p, n, 0);
    return n;
}

/* Betrachterkette: nur der erste steht hier, jeder merkt sich den naechsten */
HWND API GetClipboardViewer(void)
{
    if (!alive(c_view))
        c_view = 0;
    return c_view;
}

HWND API SetClipboardViewer(HWND h)
{
    HWND o = GetClipboardViewer();
    c_view = h;
    if (alive(h))
        SendMessage(h, WM_DRAWCLIPBOARD, 0, 0);
    return o;
}

BOOL API ChangeClipboardChain(HWND h, HWND next)
{
    HWND v = GetClipboardViewer();
    if (!v)
        return 0;
    if (v == h) {                               /* Kopf: ohne Nachricht     */
        c_view = next;
        return 1;
    }
    return (BOOL)SendMessage(v, WM_CHANGECBCHAIN, h, (DWORD)next);
}

/* DestroyWindow (user.c), vor WM_DESTROY: Besitzer mit verzoegerten
   Formaten bekommt WM_RENDERALLFORMATS */
void clip_wdestroy(HWND h)
{
    short i, k;
    if (h == c_own) {
        for (i = 0; i < cfn; i++)
            if (!cft[i].h && !cft[i].synth)
                break;
        if (i < cfn) {
            c_rend++;
            SendMessage(h, WM_RENDERALLFORMATS, 0, 0);
            c_rend--;
            for (i = k = 0; i < cfn; i++)       /* nicht geliefert: weg   */
                if (cft[i].h || cft[i].synth)   /* wie Windows (R_KR2)    */
                    cft[k++] = cft[i];
            cfn = k;
        }
        c_own = 0;
    }
    if (h == c_view)
        c_view = 0;
}

/* ---- Druck-Taste (6.8) -----------------------------------------------
   Wie Windows: Druck legt den ganzen Bildschirm, Alt+Druck das aktive
   Fenster als CF_BITMAP in die Ablage (mit 256 Farben dazu die Palette);
   die Taste selbst kommt beim Programm nur als WM_KEYUP mit VK_SNAPSHOT
   an - CONHOST holt sich daran die Tasten zurueck */
static void clip_screen(HWND h)
{
    RECT r;
    HDC d, m;
    HBITMAP b;
    HGDIOBJ o;
    short x = GetSystemMetrics(0), y = GetSystemMetrics(1);
    if (held()) {                       /* jemand arbeitet gerade damit  */
        MessageBeep(0);
        return;
    }
    r.left = r.top = 0;
    r.right = x;
    r.bottom = y;
    if (h) {
        GetWindowRect(h, &r);
        if (r.left < 0) r.left = 0;
        if (r.top < 0) r.top = 0;
        if (r.right > x) r.right = x;
        if (r.bottom > y) r.bottom = y;
    }
    x = r.right - r.left;
    y = r.bottom - r.top;
    if (x <= 0 || y <= 0 || !(d = GetDC(0)))
        return;
    m = CreateCompatibleDC(d);
    b = m ? CreateCompatibleBitmap(d, x, y) : 0;
    if (b) {
        o = SelectObject(m, b);
        BitBlt(m, 0, 0, x, y, d, r.left, r.top, 0x00CC0020UL);
        SelectObject(m, o);
    }
    if (m)
        DeleteDC(m);
    if (b) {
        own_destroy();
        cf_clear();
        c_own = 0;
        fapi_call(NKD_CLIPPUT, 0, 0, 0);
        kseen();
        own_set(b, 0);
        cf_add(CF_BITMAP, b, 0);
        if (GetDeviceCaps(d, 38) & 0x0100) {    /* RASTERCAPS, RC_PALETTE */
            WORD s = seg_new(4 + 256 * 4), FAR *p;
            if (s) {
                p = (WORD FAR *)MKFP(s, 0);
                p[0] = 0x300;
                p[1] = 256;
                GetSystemPaletteEntries(d, 0, 256, p + 2);
                if ((o = CreatePalette(p)) != 0) {
                    own_set(o, 0);
                    cf_add(CF_PALETTE, o, 0);
                }
                seg_del(s);
            }
        }
    }
    ReleaseDC(0, d);
    if (b)
        draw_view();
    else
        MessageBeep(0);
}

/* Tasten, die der Kernel mit Zeichen FFh durchreicht (key_event) */
int sys_key(WORD k)
{
    HWND h;
    if (k == KEY_TASKMGR)
        taskmgr_key();
    else if (k == KEY_CTRLALTDEL)       /* Dialog wie NT (TASKMGR /C)    */
        cad_key();
    else if (k == KEY_PRTSC || k == KEY_ALTPRTSC) {
        clip_screen(k == KEY_PRTSC ? 0 : GetActiveWindow());
        if ((h = GetFocus()) != 0 || (h = GetActiveWindow()) != 0)
            PostMessage(h, 0x0101, 0x2C, 0xC1370001UL);
    } else if (k == KEY_BREAK) {        /* Strg+Untbr: VK_CANCEL          */
        if ((h = GetFocus()) != 0 || (h = GetActiveWindow()) != 0) {
            PostMessage(h, 0x0100, 3, 0x05460001UL);
            PostMessage(h, 0x0101, 3, 0xC5460001UL);
        }
    } else
        return 0;
    return 1;
}

/* Einfuegen im Eingabefeld (edit.c): CF_TEXT, auch ohne offene Ablage;
   0 = nichts */
char FAR *clip_text(void)
{
    WORD h;
    if (!c_open)
        sync();
    c_rend++;
    h = data(CF_TEXT);
    c_rend--;
    if (!h)
        return 0;
    if (h == c_sel)
        return MKFP(c_sel, 0);
    {
        char FAR *p = (char FAR *)GlobalLock(h);
        if (p)
            GlobalUnlock(h);                    /* Block bleibt bewegungslos */
        return p;
    }
}
