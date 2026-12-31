/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Desktop und Einstellungen der Systemsteuerung (6.7/5.7,
 * docs/GUI-NATIV.md "Systemsteuerung"): Muster und Hintergrundbild,
 * Bildschirmschoner, Blinkrate der Schreibmarke, Mausbeschleunigung,
 * SystemParametersInfo. Schluessel wie Windows 3.1:
 *   WIN.INI [Desktop]  Pattern (acht Zahlen oder "(None)"), Wallpaper,
 *                      TileWallpaper
 *   WIN.INI [windows]  ScreenSaveActive, ScreenSaveTimeOut (Sekunden),
 *                      CursorBlinkRate (ms), MouseSpeed, MouseThreshold1/2
 *   ab 6.8/5.8 dazu    [windows] CoolSwitch, BorderWidth; [Desktop]
 *                      DragFullWindows, GridGranularity, IconSpacing,
 *                      IconTitleWrap (docs/GUI-NATIV.md "Ausbau 6.8")
 *   SYSTEM.INI [boot]  SCRNSAVE.EXE
 * Eigener Code nach dem Verhalten, das die Windows-3.1-SDK beschreibt.
 *
 * Modell large mit -zc -zt0 wie u16x.c: nichts in DGROUP.
 *
 * Kosten: ohne Bild und Muster fuellt gfx_fill wie bisher. Ein Bild liegt
 * einmal im Format des Bildschirms im (auslagerbaren) Speicher der GUI,
 * gelesen wird es in Streifen von hoechstens 32 KB. Geladen wird nur aus
 * der Hauptschleife (Stapel der GUI), nie beim Zeichnen in einer Task.
 */
#include "gui.h"

WORD  API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
WORD  API f_shut(WORD h);
WORD  API _lread(WORD h, LPVOID p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
BOOL  API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val);
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def,
                                  LPSTR buf, short n, LPCSTR f);
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh);
HBITMAP API CreateDIBitmap(HDC dc, const BYTE FAR *bih, DWORD init,
                           const void FAR *bits, const BYTE FAR *bi, WORD use);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
HBRUSH  API CreatePatternBrush(HBITMAP hb);
short API SetDIBits(HDC hd, HBITMAP b, WORD start, WORD n, const void FAR *bits,
                    const void FAR *bi, WORD use);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
BOOL  API DeleteObject(HGDIOBJ o);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
DWORD API SetTextColor(HDC h, DWORD c);
DWORD API SetBkColor(HDC h, DWORD c);
BOOL  API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
HBRUSH API CreateSolidBrush(DWORD c);
DWORD pal_rgb(BYTE i);
HGDIOBJ API GetStockObject(short i);
BOOL  API SetSolidBrush(HBRUSH h, DWORD c);
short API GetSystemMetrics(short i);
short API GetDeviceCaps(HDC h, short i);
void  API InvalidateRect(HWND h, const RECT FAR *r, BOOL erase);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
HWND  API GetActiveWindow(void);
void  API SetDoubleClickTime(WORD ms);
WORD  API GetDoubleClickTime(void);
BOOL  API SwapMouseButton(BOOL on);
WORD  API ArrangeIconicWindows(HWND h);
WORD  API WinExec(LPCSTR cmd, WORD show);
DWORD API GetTickCount(void);

#define BAND    32000u                  /* Lesepuffer                     */
#define PATHN   128

BYTE FAR dsk_in = 0;                       /* user_input: Maus oder Taste kam */
static HBITMAP wp_bm;                   /* Bild im Format des Schirms     */
static short wp_w, wp_h, wp_tile, wp_scw, wp_sch, wp_bpp;
static BYTE pat_on, reload = 1;
static HBRUSH pat_br;
static WORD blink = 530, ss_time;       /* ms; Sekunden, 0 = aus          */
static BYTE ss_sent;
static DWORD in_t, bl_t;
static short mou[3];                    /* Schwelle 1, 2, Stufe           */
BYTE  FAR dsk_cool = 1, FAR dsk_full, FAR dsk_wrap = 1;
short FAR dsk_grid, FAR dsk_ic = ICW + 4, FAR dsk_bw = 4;
static char v[PATHN + 8];
static BYTE of[136];

static void put_num(LPSTR d, WORD n)
{
    char t[6];
    short k = 0;
    do { t[k++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (k)
        *d++ = t[--k];
    *d = 0;
}
static BOOL is_none(LPCSTR s)           /* leer, "(None)", "(Kein)"       */
{
    return !s[0] || s[0] == '(';
}

/* ---- Laden --------------------------------------------------------------- */
static void drop_wp(void)
{
    if (wp_bm)
        DeleteObject(wp_bm);
    wp_bm = 0;
}

/* Bis 256 Farben: Bilder mit 256 Farben oder True Color rastern (Bayer
   4 x 4): bei 256 Farben auf sechs Stufen je Grundfarbe (der Farbwuerfel
   der GUI), bei 16 Farben dunkle Punkte aus den acht dunklen, helle aus den
   acht hellen Farben. So braucht das Bild keine eigene Palette
   (die nehmen sich die Programme) und zeigt doch Verlaeufe. Farben der
   VGA-Palette bleiben, wie sie sind.
   Segment: +0 Kopf und Farbtafel der Ausgabe (40 + 1024), +DT_T Tafel:
   256 Farben: [Farbe << 4 | Stelle] -> Nummer; True Color: [Anteil << 4 |
   Stelle] -> Stufe */
#define DT_T    1064u
#define DT_LEN  (DT_T + 4096u)
static const BYTE bay[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
static BYTE lev;                                /* 6 Stufen, 2 = 16 Farben,
                                                   0 = nicht rastern        */

static BYTE stufe(WORD c, WORD k)               /* 0..lev-1               */
{
    return (BYTE)((c * (lev - 1) + bay[k] * 16 + 7) / 255);
}
static BYTE farb16(WORD r, WORD g, WORD b, WORD k)      /* -> VGA-Farbe     */
{
    BYTE hi = r > 128 || g > 128 || b > 128, i;
    WORD t = bay[k] * 16 + 8;
    if (!hi) {
        r += r; g += g; b += b;
    }
    i = (BYTE)((r > t) | (g > t) << 1 | (b > t) << 2);
    return !i ? 0 : hi ? i + 8 : i == 7 ? 8 : i;
}
static void dit_init(BYTE FAR *t, const BYTE FAR *b)
{
    const DWORD FAR *q = (const DWORD FAR *)(b + 54);
    DWORD FAR *pal = (DWORD FAR *)(t + 40);
    BYTE FAR *x = t + DT_T;
    WORD i, k, v, n = lev == 6 ? 216 : 0, st = 51;
    fmemcpy(t, b + 14, 40);
    t[14] = 8;
    *(DWORD FAR *)(t + 32) = 0;
    for (i = 0; i < n; i++)                     /* Farbtafel: Blau zuerst */
        pal[i] = (DWORD)(i % lev * st) | ((DWORD)(i / lev % lev * st) << 8) |
                 ((DWORD)(i / lev / lev * st) << 16);
    for (i = 0; i < 16; i++) {                  /* dahinter die VGA-Farben */
        DWORD c = i == 7 ? 0xC0C0C0UL : i == 8 ? 0x808080UL : 0;
        if (i != 7 && i != 8) {
            v = i > 8 ? 255 : 128;
            c = ((i & 1) ? (DWORD)v << 16 : 0) | ((i & 2) ? (DWORD)v << 8 : 0) |
                ((i & 4) ? v : 0);
        }
        pal[n + i] = c;
    }
    for (i = 0; i < 256; i++) {
        WORD vga = 16;
        if (b[28] == 8)
            for (vga = 0; vga < 16 && pal[n + vga] != (q[i] & 0xFFFFFFUL); vga++)
                ;
        for (k = 0; k < 16; k++)
            *x++ = b[28] != 8 ? stufe(i, k) : vga < 16 ? (BYTE)(n + vga) :
                   lev == 2 ? farb16(b[56 + i * 4], b[55 + i * 4], b[54 + i * 4], k) :
                   (BYTE)((stufe(b[56 + i * 4], k) * lev + stufe(b[55 + i * 4], k)) * lev +
                          stufe(b[54 + i * 4], k));
    }
}
/* eine Zeile an Ort und Stelle (24 -> 8 Bit wird kuerzer) */
static void dit_row(BYTE FAR *d, const BYTE FAR *s, const BYTE FAR *t, WORD w, WORD y, BYTE tc)
{
    WORD x, k = (y & 3) << 2;
    t += DT_T;
    if (!tc) {
        for (x = 0; x < w; x++)
            *d++ = t[((WORD)*s++ << 4) | k | (x & 3)];
        return;
    }
    for (x = 0; x < w; x++, s += 3) {
        WORD o = k | (x & 3);
        if (lev == 2)
            *d++ = farb16(s[2], s[1], s[0], o);
        else *d++ = (BYTE)((t[((WORD)s[2] << 4) | o] * lev + t[((WORD)s[1] << 4) | o]) * lev +
                      t[((WORD)s[0] << 4) | o]);
    }
}

/* BMP lesen: unkomprimiert in Streifen, RLE nur, wenn die Datei in ein
   Segment passt; OS/2-1.x-Kopf (BITMAPCOREHEADER) wird umgeschrieben */
static void load_wp(LPCSTR name)
{
    WORD h, hs, ds = 0, ht = 0, nc, i, hd, w, rows = 0, n, y;
    DWORD row, off, rle;
    BYTE FAR *b, FAR *d, FAR *t;
    HDC dc;
    if ((h = OpenFile(name, of, 0)) == 0xFFFF)
        return;
    if ((hs = seg_new(14 + 40 + 1024 + 16)) == 0)
        goto done;
    b = (BYTE FAR *)MKFP(hs, 0);
    if (_lread(h, b, 54) != 54 || b[0] != 'B' || b[1] != 'M')
        goto done;
    off = *(DWORD FAR *)(b + 10);
    hd = *(WORD FAR *)(b + 14);
    if (hd == 12) {                             /* Kopf von OS/2 1.x      */
        WORD ww = *(WORD FAR *)(b + 18), hh = *(WORD FAR *)(b + 20);
        WORD bc = *(WORD FAR *)(b + 24);
        fmemset(b + 14, 0, 40);
        *(DWORD FAR *)(b + 14) = 40;
        *(DWORD FAR *)(b + 18) = ww;
        *(DWORD FAR *)(b + 22) = hh;
        *(WORD FAR *)(b + 26) = 1;
        *(WORD FAR *)(b + 28) = bc;
        nc = bc <= 8 ? 1u << bc : 0;
        _llseek(h, 26, 0);
        for (i = 0; i < nc; i++) {
            if (_lread(h, b + 54 + i * 4, 3) != 3)
                goto done;
            b[57 + i * 4] = 0;
        }
    } else {
        if (hd < 40)
            goto done;
        nc = *(WORD FAR *)(b + 46);
        if (b[28] <= 8 && (!nc || nc > (1u << b[28])))
            nc = 1u << b[28];
        if (b[28] > 8)
            nc = 0;
        *(DWORD FAR *)(b + 14) = 40;            /* laengere Koepfe (V4)   */
        *(DWORD FAR *)(b + 46) = nc;
        _llseek(h, 14 + (DWORD)hd, 0);
        if (nc && _lread(h, b + 54, nc * 4) != nc * 4)
            goto done;
    }
    if (*(WORD FAR *)(b + 20) || *(WORD FAR *)(b + 24) || *(WORD FAR *)(b + 26) != 1)
        goto done;                              /* zu gross, von oben     */
    w = *(WORD FAR *)(b + 18);
    rows = *(WORD FAR *)(b + 22);
    rle = *(DWORD FAR *)(b + 30);
    if (!w || !rows || w > 4096 || rows > 4096 || rle > 2 ||
        (b[28] != 1 && b[28] != 4 && b[28] != 8 && b[28] != 24))
        goto done;
    if ((dc = dc_get(0, 0, 0)) == 0)
        goto done;
    if (rle) {
        DWORD len = _llseek(h, 0, 2) - off;
        if (len < 0xF000UL && (ds = seg_new((WORD)len)) != 0) {
            d = (BYTE FAR *)MKFP(ds, 0);
            _llseek(h, off, 0);
            *(DWORD FAR *)(b + 34) = len;
            if (_lread(h, d, (WORD)len) == (WORD)len)
                wp_bm = CreateDIBitmap(dc, b + 14, 4, d, b + 14, 0);
        }
    } else {
        row = (((DWORD)w * b[28] + 31) >> 5) << 2;
        n = (WORD)(BAND / (WORD)row);
        if (n > rows)
            n = rows;
        lev = b[28] < 8 || wp_bpp > 8 ? 0 : wp_bpp == 8 ? 6 : 2;
        if (lev && (ht = seg_new(DT_LEN)) == 0)
            lev = 0;
        t = lev ? (BYTE FAR *)MKFP(ht, 0) : b + 14;
        if (lev)
            dit_init(t, b);
        wp_bm = CreateCompatibleBitmap(dc, w, rows);
        if (wp_bm && (ds = seg_new((WORD)row * n)) != 0) {
            d = (BYTE FAR *)MKFP(ds, 0);
            _llseek(h, off, 0);
            for (y = 0; y < rows; y += n) {
                if (n > rows - y)
                    n = rows - y;
                if (_lread(h, d, (WORD)row * n) != (WORD)row * n)
                    i = 0;
                else {
                    if (lev)
                        for (i = 0; i < n; i++)
                            dit_row(d + i * ((w + 3) & ~3u), d + i * (WORD)row, t, w,
                                    y + i, b[28] == 24);
                    i = SetDIBits(dc, wp_bm, y, n, d, t, 0);
                }
                if (!i) {
                    drop_wp();
                    break;
                }
            }
        } else
            drop_wp();
    }
    dc_release(dc);
    wp_w = w;
    wp_h = rows;
done:
    if (ht)
        seg_del(ht);
    if (ds)
        seg_del(ds);
    if (hs)
        seg_del(hs);
    f_shut(h);
    if (!wp_bm)
        glogfn("Hintergrundbild nicht geladen, Hoehe ", rows);
}

static short nums(LPCSTR s, short FAR *o, short n)
{
    short k = 0;
    while (k < n) {
        while (*s == ' ' || *s == ',')
            s++;
        if (*s < '0' || *s > '9')
            break;
        for (o[k] = 0; *s >= '0' && *s <= '9'; s++)
            o[k] = o[k] * 10 + (*s - '0');
        k++;
    }
    return k;
}

static void load_desk(void)
{
    short p[8], k;
    reload = 0;
    drop_wp();
    if (pat_br)
        DeleteObject(pat_br);
    pat_br = 0;
    GetProfileString("Desktop", "Pattern", "", v, sizeof(v));
    pat_on = 0;
    if (!is_none(v) && nums(v, p, 8) == 8) {
        WORD bits[8];
        HBITMAP b;
        for (k = 0; k < 8; k++)                 /* 1 = Fenstertextfarbe   */
            bits[k] = (WORD)(BYTE)~p[k];        /* (Bit 0 = Textfarbe)    */
        b = CreateBitmap(8, 8, 1, 1, bits);
        if (b) {
            pat_br = CreatePatternBrush(b);
            DeleteObject(b);
        }
        pat_on = pat_br != 0;
    }
    wp_tile = GetProfileInt("Desktop", "TileWallpaper", 0) != 0;
    wp_scw = GetSystemMetrics(0);
    wp_sch = GetSystemMetrics(1);
    wp_bpp = GetDeviceCaps(0, 12) * GetDeviceCaps(0, 14);
    GetProfileString("Desktop", "Wallpaper", "", v, PATHN);
    if (!is_none(v))
        load_wp(v);
}

/* ---- Systemfarben fuer Menues und Dialoge (30.12.2026) --------------------- */
/* Der Grund von Dialogen und Meldungen ist die Menuefarbe (COLOR_MENU):
   im Schema "AT-DOS" weiss wie bei Windows 3.1, bei "Redmond" grau.
   Felder und Listen behalten COLOR_WINDOW, ebenso alles in Fenstern, die
   kein Dialog sind (Win16-Programme mit weissem Grund). */
static HBRUSH sysbr[21];
HBRUSH API GetSysColorBrush(WORD i)
{
    if (i > 20)
        return 0;
    if (!sysbr[i]) {
        sysbr[i] = CreateSolidBrush(GetSysColor(i));
        gdi_brkeep(sysbr[i]);
    }
    return sysbr[i];
}
/* nach SetSysColors: dieselben Griffe, neue Farben */
void sysbr_upd(void)
{
    WORD i;
    for (i = 0; i <= 20; i++)
        if (sysbr[i])
            SetSolidBrush(sysbr[i], GetSysColor(i));
}
BYTE sysc(WORD i) { return rgb2c(GetSysColor(i)); }
HBRUSH face_br(void)
{
    return GetSysColor(4) == 0xFFFFFFUL ? 0 : GetSysColorBrush(4);
}
LONG ctl_def(HWND h, HDC dc, WORD type)
{
    WORD k = type != 1 && type != 2 && dlg_is(h) ? 4 : 5;   /* nicht EDIT, LISTBOX */
    DWORD c = GetSysColor(k);
    SetBkColor(dc, c);
    SetTextColor(dc, GetSysColor(8));           /* COLOR_WINDOWTEXT       */
    return c == 0xFFFFFFUL ? GetStockObject(0) : GetSysColorBrush(k);
}

/* ---- Zeichnen (user_paint_pending) ---------------------------------------- */
static void pic(HDC dc, HDC m, const RECT FAR *r, short x, short y)
{
    short l = r->left > x ? r->left : x, t = r->top > y ? r->top : y;
    short rr = r->right < x + wp_w ? r->right : x + wp_w;
    short b = r->bottom < y + wp_h ? r->bottom : y + wp_h;
    if (l < rr && t < b)
        BitBlt(dc, l, t, rr - l, b - t, m, l - x, t - y, 0x00CC0020UL);
}
int desk_pat(void) { return pat_on; }
void desk_paint(HDC dc, struct clip FAR *c, BYTE col)
{
    short k, x, y, fx = 0, fy = 0, full;
    HDC m = 0;
    HGDIOBJ ob, om, fb = 0;
    RECT FAR *r;
    if (wp_bm && wp_scw == GetSystemMetrics(0) && wp_sch == GetSystemMetrics(1) &&
        wp_bpp == GetDeviceCaps(0, 12) * GetDeviceCaps(0, 14))
        m = CreateCompatibleDC(dc);             /* anderer Modus: bis zum */
    if (m) {                                    /* Neuladen ohne Bild     */
        om = SelectObject(m, wp_bm);
        fx = (wp_scw - wp_w) / 2;
        fy = (wp_sch - wp_h) / 2;
    }
    full = m && (wp_tile || (fx <= 0 && fy <= 0));
    if (pat_on) {
        ob = SelectObject(dc, pat_br);
        SetTextColor(dc, GetSysColor(8));       /* COLOR_WINDOWTEXT       */
        SetBkColor(dc, GetSysColor(1));         /* COLOR_BACKGROUND       */
    } else if (!full && col < 16 && pal_rgb(col) != GetSysColor(1) &&
               GetSysColor(1) != 0xA56E3AUL &&  /* Vorgabe: glatt (rgb2c) */
               (fb = CreateSolidBrush(GetSysColor(1))) != 0)
        ob = SelectObject(dc, fb);              /* 16 Farben: gerastert   */
    for (k = 0; k < c->n; k++) {
        r = &c->r[k];
        if (full)
            ;                                   /* Bild deckt alles       */
        else if (pat_on || fb)
            PatBlt(dc, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   0x00F00021UL);
        else
            gfx_fill(r->left, r->top, r->right, r->bottom, col);
        if (!m)
            continue;
        if (!wp_tile) {
            pic(dc, m, r, fx, fy);
            continue;
        }
        for (y = r->top - r->top % wp_h; y < r->bottom; y += wp_h)
            for (x = r->left - r->left % wp_w; x < r->right; x += wp_w)
                pic(dc, m, r, x, y);
    }
    if (pat_on || fb)
        SelectObject(dc, ob);
    if (fb)
        DeleteObject(fb);
    if (m) {
        SelectObject(m, om);
        DeleteDC(m);
    }
}

/* ---- Maus ----------------------------------------------------------------- */
/* Stufe 0 = Zeiger folgt der Maus 1:1, 1 = ab Schwelle 1 doppelt, 2 = ab
   Schwelle 2 vierfach (wie MouseSpeed bei Windows 3.1); rechnet der Kernel */
static void mou_set(void)
{
    WORD s = mou[2] < 0 ? 0 : mou[2] > 2 ? 2 : mou[2];
    fapi_call(NKD_MOUSHOWPTR, MOU_ACCEL,
              s ? (s << 14) | ((mou[1] & 127) << 7) | (mou[0] & 127) : 0, 0);
}

/* ---- Bildschirmschoner ----------------------------------------------------- */
/* DefWindowProc bei WM_SYSCOMMAND SC_SCREENSAVE: SCRNSAVE.EXE mit /s */
void desk_saver(void)
{
    short n;
    GetPrivateProfileString("boot", "SCRNSAVE.EXE", "", v, PATHN, "SYSTEM.INI");
    if (is_none(v))
        return;
    n = fstrlen(v);
    v[n] = ' '; v[n + 1] = '/'; v[n + 2] = 's'; v[n + 3] = 0;
    WinExec(v, 1);
}

static short lim(short v, short lo, short hi) { return v < lo ? lo : v > hi ? hi : v; }
static short bw_read(void)              /* wie Windows: Rand + 1          */
{
    return lim((short)GetProfileInt("windows", "BorderWidth", 3), 1, 20) + 1;
}
/* Raster: Lage bzw. gezogene Kanten auf Vielfache von dsk_grid */
static short grid(short v)
{
    short g = dsk_grid, h = g >> 1;
    return v >= 0 ? (v + h) / g * g : -((h - v) / g * g);
}
void dsk_snap(RECT FAR *r, BYTE e)
{
    short x, y;
    if (!dsk_grid)
        return;
    if (!e) {
        x = grid(r->left) - r->left;
        y = grid(r->top) - r->top;
        r->left += x; r->right += x;
        r->top += y; r->bottom += y;
        return;
    }
    if (e & 1) r->left = grid(r->left);
    if (e & 2) r->right = grid(r->right);
    if (e & 4) r->top = grid(r->top);
    if (e & 8) r->bottom = grid(r->bottom);
}

static void ini_read(void)
{
    WORD b = GetProfileInt("windows", "CursorBlinkRate", 530);
    blink = b < 100 ? 530 : b > 5000 ? 5000 : b;
    ss_time = GetProfileInt("windows", "ScreenSaveActive", 0) ?
              GetProfileInt("windows", "ScreenSaveTimeOut", 120) : 0;
    mou[0] = GetProfileInt("windows", "MouseThreshold1", 5);
    mou[1] = GetProfileInt("windows", "MouseThreshold2", 10);
    mou[2] = GetProfileInt("windows", "MouseSpeed", 0);
    dsk_cool = GetProfileInt("windows", "CoolSwitch", 1) != 0;
    dsk_full = GetProfileInt("Desktop", "DragFullWindows", 0) != 0;
    wheel_init();
    dsk_wrap = GetProfileInt("Desktop", "IconTitleWrap", 1) != 0;
    dsk_grid = lim((short)GetProfileInt("Desktop", "GridGranularity", 0), 0, 49) * 8;
    dsk_ic = lim((short)GetProfileInt("Desktop", "IconSpacing", ICW + 4), ICW, 512);
}
void desk_init(void)
{
    ini_read();
    dsk_bw = bw_read();
    mou_set();
    in_t = bl_t = GetTickCount();
}

/* aus der Hauptschleife, einmal je Runde (hoechstens 100-mal je Sekunde) */
void desk_poll(void)
{
    DWORD now = GetTickCount();
    if (!reload && (wp_bm != 0) && (wp_scw != GetSystemMetrics(0) ||
        wp_sch != GetSystemMetrics(1) ||
        wp_bpp != GetDeviceCaps(0, 12) * GetDeviceCaps(0, 14)))
        reload = 1;                             /* Aufloesung gewechselt  */
    if (reload) {
        BYTE was = wp_bm || pat_on;
        load_desk();
        if (was || wp_bm || pat_on)
            InvalidateRect(desktop, 0, 1);
    }
    if (dsk_in) {
        dsk_in = 0;
        ss_sent = 0;
        in_t = now;
    }
    if (now - bl_t < blink)
        return;
    bl_t = now;
    /* Hinten nicht zeichnen (ein Portzugriff wartete, bis die Sitzung
       wieder vorn ist) und keinen Bildschirmschoner starten */
    if (!fapi_call(NKD_MOUSHOWPTR, MOU_ISFG, 0, 0)) {
        in_t = now;
        return;
    }
    caret_blink();
    if (ss_time && !ss_sent && now - in_t >= (DWORD)ss_time * 1000UL) {
        HWND h = GetActiveWindow();
        ss_sent = 1;                            /* bis zur naechsten Eingabe */
        if (h)
            PostMessage(h, 0x0112, 0xF140, 0);  /* SC_SCREENSAVE          */
        else
            desk_saver();
    }
}

/* ---- Anschluesse ------------------------------------------------------------ */
/* WIN.INI [ports] COMn:=Baud,Paritaet,Daten,Stopp[,x|p] beim Oeffnen eines
   Anschlusses. Die Vorgabe 9600,n,8,1,x aendert nichts: dann gilt weiter,
   was MODE eingestellt hat */
void com_ini(WORD n, WORD FAR *div, BYTE FAR *lcr)
{
    char key[6], t[24];
    LPCSTR s = t;
    WORD k;
    DWORD b = 0;
    BYTE l;
    key[0] = 'C'; key[1] = 'O'; key[2] = 'M'; key[3] = (char)('1' + n);
    key[4] = ':'; key[5] = 0;
    GetProfileString("ports", key, "", t, sizeof(t));
    while (*s >= '0' && *s <= '9')
        b = b * 10 + (*s++ - '0');
    if (b < 50 || b > 115200UL || *s != ',' || !s[1] || s[2] != ',' ||
        s[3] < '5' || s[3] > '8' || s[4] != ',')
        return;
    l = (BYTE)(s[3] - '5');
    if (s[5] == '2' || (s[5] == '1' && s[6] == '.'))
        l |= 4;                                 /* 2 bzw. 1,5 Stoppbits   */
    k = s[1] | 0x20;
    l |= k == 'o' ? 0x08 : k == 'e' ? 0x18 : k == 'm' ? 0x28 : k == 's' ? 0x38 : 0;
    if (b == 9600 && l == 3)
        return;
    *div = (WORD)(115200UL / b);
    *lcr = l;
}

/* ---- API ------------------------------------------------------------------- */
WORD API GetCaretBlinkTime(void) { return blink; }
void API SetCaretBlinkTime(WORD ms) { blink = ms < 100 ? 100 : ms; }
BOOL API SetDeskPattern(void) { reload = 1; return 1; }
BOOL API SetDeskWallPaper(LPCSTR f)
{
    if ((LONG)f != -1L)                         /* -1: aus der WIN.INI    */
        WriteProfileString("Desktop", "Wallpaper", f ? f : "(None)");
    reload = 1;
    return 1;
}
static void put_sec(LPCSTR sec, LPCSTR key, WORD n)
{
    char t[8];
    put_num(t, n);
    WriteProfileString(sec, key, t);
}
static void put_ini(LPCSTR key, WORD n) { put_sec("windows", key, n); }
BOOL API SystemParametersInfo(WORD act, WORD p, void FAR *pv, WORD ini)
{
    short FAR *o = pv;
    short r = 0;
    switch (act) {
    case 0x0001: r = 1; break;                  /* SPI_GETBEEP            */
    case 0x0003:                                /* SPI_GETMOUSE           */
        if (o)
            fmemcpy(o, mou, 6);
        return 1;
    case 0x0004:                                /* SPI_SETMOUSE           */
        if (!o)
            return 0;
        fmemcpy(mou, o, 6);
        mou_set();
        if (ini & 1) {
            put_ini("MouseThreshold1", mou[0]);
            put_ini("MouseThreshold2", mou[1]);
            put_ini("MouseSpeed", mou[2]);
        }
        goto changed;
    case 0x0005: r = dsk_bw - 1; break;         /* GETBORDER              */
    case 0x0006:                                /* SETBORDER: gilt ab dem */
        if (ini & 1)                            /* naechsten GUI-Start    */
            put_ini("BorderWidth", lim((short)p, 1, 20));
        goto changed;
    case 0x000D: case 0x0018:                   /* ICONHORZ/VERTSPACING   */
        if (!o) {                               /* setzen                 */
            if (act == 0x000D && p) {
                dsk_ic = lim((short)p, ICW, 512);
                if (ini & 1)
                    put_sec("Desktop", "IconSpacing", dsk_ic);
                ArrangeIconicWindows(0);
            }
            goto changed;
        }
        r = act == 0x000D ? dsk_ic : ICH + 4;
        break;
    case 0x000E:                                /* GETSCREENSAVETIMEOUT   */
        r = GetProfileInt("windows", "ScreenSaveTimeOut", 120);
        break;
    case 0x000F:                                /* SETSCREENSAVETIMEOUT   */
        if (ini & 1)
            put_ini("ScreenSaveTimeOut", p);
        if (ss_time)
            ss_time = p;
        in_t = GetTickCount();
        goto changed;
    case 0x0010: r = ss_time != 0; break;       /* GETSCREENSAVEACTIVE    */
    case 0x0011:                                /* SETSCREENSAVEACTIVE    */
        if (ini & 1)
            put_ini("ScreenSaveActive", p != 0);
        ss_time = p ? GetProfileInt("windows", "ScreenSaveTimeOut", 120) : 0;
        in_t = GetTickCount();
        goto changed;
    case 0x0012: r = dsk_grid >> 3; break;      /* GETGRIDGRANULARITY     */
    case 0x0013:                                /* SETGRIDGRANULARITY     */
        dsk_grid = lim((short)p, 0, 49) * 8;
        if (ini & 1)
            put_sec("Desktop", "GridGranularity", dsk_grid >> 3);
        goto changed;
    case 0x0014:                                /* SETDESKWALLPAPER       */
        SetDeskWallPaper((LPCSTR)pv);
        goto changed;
    case 0x0015:                                /* SETDESKPATTERN         */
        if (p != 0xFFFF && pv)
            WriteProfileString("Desktop", "Pattern", (LPCSTR)pv);
        reload = 1;
        goto changed;
    case 0x000A: case 0x0016: case 0x001B: break;  /* KEYBOARDSPEED/-DELAY, */
    case 0x0019: r = dsk_wrap; break;              /* MENUDROPALIGN, ICONTITLEWRAP */
    case 0x001A:                                /* SETICONTITLEWRAP       */
        dsk_wrap = p != 0;
        if (ini & 1)
            put_sec("Desktop", "IconTitleWrap", dsk_wrap);
        InvalidateRect(0, 0, 1);
        goto changed;
    case 0x0020:                                /* SETDOUBLECLICKTIME     */
        SetDoubleClickTime(p);
        if (ini & 1)
            put_ini("DoubleClickSpeed", p);
        goto changed;
    case 0x0021:                                /* SETMOUSEBUTTONSWAP     */
        SwapMouseButton(p != 0);
        if (ini & 1)
            put_ini("SwapMouseButtons", p != 0);
        goto changed;
    case 0x0023: r = dsk_cool; break;           /* GETFASTTASKSWITCH      */
    case 0x0024:                                /* SETFASTTASKSWITCH      */
        dsk_cool = p != 0;
        if (ini & 1)
            put_ini("CoolSwitch", dsk_cool);
        goto changed;
    case 0x0025:                                /* SETDRAGFULLWINDOWS     */
        dsk_full = p != 0;
        if (ini & 1)
            put_sec("Desktop", "DragFullWindows", dsk_full);
        goto changed;
    case 0x0026: r = dsk_full; break;           /* GETDRAGFULLWINDOWS     */
    case 0x0068: r = whl_ln; break;             /* GETWHEELSCROLLLINES    */
    case 0x0069:                                /* SETWHEELSCROLLLINES    */
        whl_ln = p > 20 ? 20 : (BYTE)p;
        if (ini & 1)
            put_ini("WheelScrollLines", whl_ln);
        goto changed;
    case 0x0057: cursor_ini(); return 1;        /* SETCURSORS             */
    default:
        return 0;
    }
    if (o)
        *o = r;
    return 1;
changed:
    if (ini & 2)                                /* WM_WININICHANGE        */
        PostMessage(0xFFFF, 0x001A, 0, 0);
    return 1;
}

/* aus user.c (dessen Segment ist voll) */
short API GetSystemMetrics(short i)
{
    switch (i) {
    case 0: return SCR_W;               /* SM_CXSCREEN */
    case 1: return SCR_H;
    case 2: case 3: return 16;          /* Bildlaufleisten */
    case 4: return CAPH;                /* SM_CYCAPTION */
    case 5: case 6: return 1;           /* Rand */
    case 7: case 8: return 3;           /* DLGFRAME */
    case 11: case 12: return 32;        /* Symbol */
    case 13: case 14: return 32;        /* Zeiger */
    case 9: case 10: return 16;         /* SM_CYVTHUMB, SM_CXHTHUMB */
    case 15: return CAPH;               /* SM_CYMENU */
    case 16: return SCR_W;              /* SM_CXFULLSCREEN: Arbeitsflaeche */
    case 17: return SCR_H - CAPH;       /* SM_CYFULLSCREEN */
    case 19: return 1;                  /* SM_MOUSEPRESENT */
    case 20: case 21: return 16;        /* SM_CYVSCROLL, SM_CXHSCROLL */
    case 28: return 100; case 29: return CAPH + 8;  /* SM_CXMIN, SM_CYMIN */
    case 30: case 31: return CAPH;      /* SM_CXSIZE, SM_CYSIZE (Knoepfe) */
    case 32: case 33: return dsk_bw;    /* SM_CXFRAME */
    case 34: return 100; case 35: return 60;
    case 36: case 37: return 4;         /* SM_CXDOUBLECLK */
    case 38: return dsk_ic; case 39: return ICH + 4;    /* SM_CXICONSPACING */
    case 43: return 3;                  /* SM_CMOUSEBUTTONS */
    case 75: return 1;                  /* SM_MOUSEWHEELPRESENT (Win32)   */
    default: return 0;
    }
}
