/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Mauszeiger wie Windows 3.x: LoadCursor (eingebaute Formen
 * IDC_* und RT_GROUP_CURSOR/RT_CURSOR der Programme), CreateCursor,
 * CopyCursor, DestroyCursor, SetCursor, GetCursor, ShowCursor. Eigener
 * Code; die eingebauten Formen sind ein eigener Entwurf (16x16, erzeugt
 * mit einem kleinen Python-Skript aus Pixelbildern).
 *
 * Ein Zeiger = Segment im Format CURSORICONINFO wie unter Windows 3.1
 * (Kopf 12 Byte: Hotspot x/y, Breite, Hoehe, Byte je Zeile, Ebenen, Bit;
 * dann je 32 Zeilen UND- und XOR-Maske zu 4 Byte, links = hoechstes Bit).
 * Programme lesen das ueber LockResource(GetCursor()): der Office-Manager
 * sucht so die Unterkante des Zeigers fuer seine Kurzhilfe und teilte bei
 * unserem alten Kopf durch 0. Dahinter Eigenes: Kennung und belegte
 * Zeilen. Das Zeichnen macht gdi.c (gdi_setshape kopiert die Form).
 */
#include "gui.h"

WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lread(WORD h, LPVOID p, WORD n);
WORD  API _lclose(WORD h);
DWORD API _llseek(WORD h, DWORD pos, short how);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API DeleteObject(HGDIOBJ o);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
DWORD API SetTextColor(HDC h, DWORD c);
DWORD API SetBkColor(HDC h, DWORD c);

#define CU_MAGIC 0x5543
#define CU_SIZE  272
#define CU_TAIL  268                    /* Kennung, Zeilen */
#define NSYSC    11

/* Pfeil, I-Balken, Sanduhr, Kreuz, Pfeil hoch, Groesse (vier Richtungen),
   Symbol (= Pfeil), Groesse NW-SO, NO-SW, W-O, N-S */
static const WORD __far sc_and[NSYSC][16] = {
    { 0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
      0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC7F },
    { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
      0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
    { 0x000F, 0x000F, 0x000F, 0x801F, 0x801F, 0xC03F, 0xE07F, 0xF0FF,
      0xF0FF, 0xE07F, 0xC03F, 0x801F, 0x801F, 0x000F, 0x000F, 0x000F },
    { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
      0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
    { 0xFC7F, 0xF83F, 0xF01F, 0xE00F, 0xC007, 0x8003, 0x8003, 0x8003,
      0xF83F, 0xF83F, 0xF83F, 0xF83F, 0xF83F, 0xF83F, 0xF83F, 0xFFFF },
    { 0xFC7F, 0xF83F, 0xF01F, 0xE00F, 0xC007, 0x8003, 0x0001, 0x0001,
      0x0001, 0x8003, 0xC007, 0xE00F, 0xF01F, 0xF83F, 0xFC7F, 0xFFFF },
    { 0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
      0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC7F },
    { 0x01FF, 0x01FF, 0x01FF, 0x01FF, 0x00FF, 0x007F, 0x103F, 0xF81F,
      0xFC01, 0xFE01, 0xFF01, 0xFF81, 0xFF01, 0xFF01, 0xFF01, 0xFFFF },
    { 0xFF01, 0xFF01, 0xFF01, 0xFF01, 0xFE01, 0xFC01, 0xF811, 0xF03F,
      0x007F, 0x00FF, 0x01FF, 0x03FF, 0x01FF, 0x01FF, 0x01FF, 0xFFFF },
    { 0xFFFF, 0xFFFF, 0xFFFF, 0xE38F, 0xC387, 0x8383, 0x0001, 0x0001,
      0x0001, 0x8383, 0xC387, 0xE38F, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
    { 0xFC7F, 0xF83F, 0xF01F, 0xE00F, 0xE00F, 0xE00F, 0xFC7F, 0xFC7F,
      0xFC7F, 0xE00F, 0xE00F, 0xE00F, 0xF01F, 0xF83F, 0xFC7F, 0xFFFF },
};
static const WORD __far sc_xor[NSYSC][16] = {
    { 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
      0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 },
    { 0xEE00, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000,
      0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0xEE00 },
    { 0x0000, 0x7FE0, 0x0000, 0x3FC0, 0x2040, 0x1080, 0x0900, 0x0600,
      0x0600, 0x0F00, 0x1D80, 0x30C0, 0x2040, 0x0000, 0x7FE0, 0x0000 },
    { 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0xFFFE,
      0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0100, 0x0000 },
    { 0x0000, 0x0100, 0x0380, 0x07C0, 0x0FE0, 0x1FF0, 0x3FF8, 0x0380,
      0x0380, 0x0380, 0x0380, 0x0380, 0x0380, 0x0380, 0x0000, 0x0000 },
    { 0x0000, 0x0100, 0x0380, 0x07C0, 0x0FE0, 0x1930, 0x3938, 0x7FFC,
      0x3938, 0x1930, 0x0FE0, 0x07C0, 0x0380, 0x0100, 0x0000, 0x0000 },
    { 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
      0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 },
    { 0x0000, 0x7C00, 0x7800, 0x7800, 0x6C00, 0x4600, 0x0300, 0x0180,
      0x00C0, 0x0064, 0x003C, 0x001C, 0x003C, 0x007C, 0x0000, 0x0000 },
    { 0x0000, 0x007C, 0x003C, 0x003C, 0x006C, 0x00C4, 0x0180, 0x0300,
      0x0600, 0x4C00, 0x7800, 0x7000, 0x7800, 0x7C00, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0820, 0x1830, 0x3838, 0x7FFC,
      0x3838, 0x1830, 0x0820, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0100, 0x0380, 0x07C0, 0x0FE0, 0x0100, 0x0100, 0x0100,
      0x0100, 0x0100, 0x0FE0, 0x07C0, 0x0380, 0x0100, 0x0000, 0x0000 },
};
static const BYTE __far sc_hot[NSYSC][2] = {
    { 0, 0 }, { 3, 8 }, { 6, 8 }, { 7, 7 }, { 7, 1 }, { 7, 7 }, { 0, 0 }, { 7, 7 }, { 7, 7 }, { 7, 7 }, { 7, 7 }
};

#pragma aux cu_verr = 0xB8 0x01 0x00 0x0F 0x00 0xE3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
#pragma aux cu_lsl = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
unsigned cu_verr(unsigned sel);
unsigned cu_lsl(unsigned sel);

static WORD scur[NSYSC];                /* eingebaute, beim ersten Gebrauch */
static WORD cur_h;                      /* SetCursor                      */
static short cur_cnt;                   /* ShowCursor                     */

static int cu_ok(WORD c)
{
    return c && cu_verr(c) && cu_lsl(c) >= CU_SIZE - 1 &&
           *(WORD FAR *)MKFP(c, CU_TAIL) == CU_MAGIC;
}
/* leerer Zeiger in einem Segment von CU_SIZE Byte */
static void cu_head(WORD s, short hx, short hy, short h)
{
    WORD FAR *p = MKFP(s, 0);
    p[0] = hx; p[1] = hy;
    p[2] = p[3] = 32; p[4] = 4;
    p[5] = 0x0101;                      /* 1 Ebene, 1 Bit                */
    p[CU_TAIL / 2] = CU_MAGIC;
    p[CU_TAIL / 2 + 1] = h > 32 ? 32 : h;
    fmemset(MKFP(s, 12), 0xFF, 128);    /* UND: durchsichtig             */
    fmemset(MKFP(s, 140), 0, 128);
}
static WORD cu_new(short hx, short hy, short h)
{
    WORD s = seg_new(CU_SIZE);
    if (s)
        cu_head(s, hx, hy, h);
    return s;
}
#define CU_AND(s, r) ((BYTE FAR *)MKFP(s, 12 + (r) * 4))
#define CU_XOR(s, r) ((BYTE FAR *)MKFP(s, 140 + (r) * 4))

static int is_sys(WORD c)
{
    short i;
    for (i = 0; i < NSYSC; i++)
        if (scur[i] && scur[i] == c)
            return 1;
    return 0;
}

/* BITMAPINFOHEADER mit doppelter Hoehe, 2 Farben, XOR-Bild, dann UND-Bild,
   je von unten; len = Platz dahinter (0 = Ressource, nicht geprueft).
   s = vorhandener Zeiger, der neu gefuellt wird, 0 = neuer */
static WORD cu_bi(const BYTE FAR *bi, WORD len, short hx, short hy, WORD s)
{
    const BYTE FAR *xb;
    const BYTE FAR *ab;
    DWORD hs = *(const DWORD FAR *)bi;
    short w, h, r, k, st, n;
    if (hs != 40 || *(const WORD FAR *)(bi + 14) != 1)
        return 0;                       /* nur einfarbig, neues Format   */
    w = (short)*(const DWORD FAR *)(bi + 4);
    h = (short)(*(const DWORD FAR *)(bi + 8) / 2);
    if (w <= 0 || h <= 0 || (len && (w > 64 || h > 64)))
        return 0;
    n = *(const WORD FAR *)(bi + 32) ? *(const WORD FAR *)(bi + 32) : 2;
    st = ((w + 31) / 32) * 4;
    xb = bi + 40 + n * 4;
    ab = xb + st * h;
    if (len && (n != 2 || 40 + 8 + 2 * st * h > len))
        return 0;
    if (s)
        cu_head(s, hx, hy, h);
    else if (!(s = cu_new(hx, hy, h)))
        return 0;
    for (r = 0; r < h && r < 32; r++)
        for (k = 0; k < 4 && k < st; k++) {
            BYTE a = ab[(h - 1 - r) * st + k], x = xb[(h - 1 - r) * st + k];
            if (k * 8 + 8 > w) {        /* Rest rechts durchsichtig      */
                BYTE m = (BYTE)(0xFF >> (w - k * 8 > 0 ? w - k * 8 : 0));
                if (w - k * 8 <= 0) m = 0xFF;
                a |= m; x &= (BYTE)~m;
            }
            CU_AND(s, r)[k] = a;
            CU_XOR(s, r)[k] = x;
        }
    return s;
}

/* RT_CURSOR (Windows 3.x): Hotspot (2 Worte), dann das Bild */
static WORD cu_dib(const BYTE FAR *p)
{
    return cu_bi(p + 4, 0, *(const short FAR *)p, *(const short FAR *)(p + 2), 0);
}

/* .CUR-Datei: Verzeichnis (Art 2) mit Eintraegen zu 16 Byte, Hotspot bei
   4/6, Laenge 8, Ort 12. Nur einfarbige bis 64 Punkte, genommen wird 32x32,
   sonst das erste Bild. */
#define CF_MAX 1200
static int cu_file(WORD s, LPCSTR name)
{
    BYTE FAR *d;
    WORD f = _lopen(name, 0), b, n, i, len, ok = 0;
    DWORD off;
    short hx, hy;
    if (f == 0xFFFF)
        return 0;
    if ((b = seg_new(CF_MAX)) != 0) {
        d = MKFP(b, 0);
        n = _lread(f, d, 6 + 16 * 8);
        if (n != 0xFFFF && n >= 22 && ((WORD FAR *)d)[0] == 0 && ((WORD FAR *)d)[1] == 2) {
            n = (n - 6) / 16;
            if (((WORD FAR *)d)[2] < n)
                n = ((WORD FAR *)d)[2];
            for (i = 0; i < n && d[6 + i * 16] != 32; i++) ;
            d += 6 + (i < n ? i : 0) * 16;
            hx = ((short FAR *)d)[2]; hy = ((short FAR *)d)[3];
            off = *(DWORD FAR *)(d + 12);
            d = MKFP(b, 0);
            if (n && _llseek(f, off, 0) == off && (len = _lread(f, d, CF_MAX)) != 0xFFFF && len >= 48)
                ok = cu_bi(d, len, hx, hy, s) != 0;
        }
        seg_del(b);
    }
    _lclose(f);
    return ok;
}

/* Namen in WIN.INI [Cursors] wie NT (dort in der Registry); Symbol (6)
   nimmt den Pfeil */
static const char __far cu_key[NSYSC][10] = {
    "Arrow", "IBeam", "Wait", "Crosshair", "UpArrow", "SizeAll", "Arrow",
    "SizeNWSE", "SizeNESW", "SizeWE", "SizeNS"
};
static const char __far cu_sec[] = "Cursors", __far cu_sch[] = "Scheme", __far cu_nix[] = "";
/* eingebaute Form i nach s: eigene Datei, sonst unser Entwurf nach Scheme=
   (Bit 0 schwarz statt weiss, Bit 1 doppelt so gross) */
static void cu_std(WORD s, short i)
{
    static char __far nm[128];
    WORD art, a, x, m;
    short r, k, g;
    if (GetProfileString(cu_sec, cu_key[i], cu_nix, nm, sizeof(nm)) > 0 && cu_file(s, nm))
        return;
    art = GetProfileInt(cu_sec, cu_sch, 0);
    g = (art & 2) != 0;
    cu_head(s, sc_hot[i][0] << g, sc_hot[i][1] << g, 16 << g);
    for (r = 0; r < 16; r++) {
        a = sc_and[i][r];
        x = sc_xor[i][r];
        if (art & 1)
            x ^= ~a;                    /* nur im deckenden Teil          */
        if (!g) {
            CU_AND(s, r)[0] = (BYTE)(a >> 8); CU_AND(s, r)[1] = (BYTE)a;
            CU_XOR(s, r)[0] = (BYTE)(x >> 8); CU_XOR(s, r)[1] = (BYTE)x;
            continue;
        }
        for (k = 0, m = 0x8000; k < 16; k++, m >>= 1) {
            BYTE b = (BYTE)(0xC0 >> ((k & 3) * 2));
            if (!(a & m)) {
                CU_AND(s, r * 2)[k >> 2] &= (BYTE)~b;
                CU_AND(s, r * 2 + 1)[k >> 2] &= (BYTE)~b;
            }
            if (x & m) {
                CU_XOR(s, r * 2)[k >> 2] |= b;
                CU_XOR(s, r * 2 + 1)[k >> 2] |= b;
            }
        }
    }
}

WORD cursor_sys(int i)
{
    WORD s;
    if (i < 0 || i >= NSYSC)
        i = 0;
    if (scur[i] && cu_ok(scur[i]))
        return scur[i];
    if (!(s = cu_new(0, 0, 16)))
        return 0;
    cu_std(s, i);
    return scur[i] = s;
}

/* Form an gdi.c: ausgeblendet (ShowCursor < 0) oder kein gueltiger Zeiger
   = keiner */
static void cu_apply(void)
{
    gdi_setshape(cur_cnt >= 0 && cu_ok(cur_h) ? cur_h : 0);
}

/* IDC_*: 32512-32516 und 32640-32645 */
static int sys_index(LPCSTR id)
{
    WORD n;
    if (SELOF(id))
        return -1;
    n = OFFOF(id);
    if (n >= 32512 && n <= 32516)
        return n - 32512;
    if (n >= 32640 && n <= 32645)
        return n - 32640 + 5;
    return -1;
}

WORD API LoadCursor(WORD hinst, LPCSTR id)
{
    int m, i = sys_index(id);
    DWORD r;
    WORD sel, cid, h, n, best = 0;
    const BYTE FAR *g;
    if (!hinst)
        return cursor_sys(i);
    m = mod_of_inst(hinst);
    if (hinst > 0 && hinst <= NMOD)
        m = hinst - 1;
    if (m < 0)
        return i >= 0 ? cursor_sys(i) : 0;
    r = w16_res_find(m, MKFP(0, 12), id);       /* RT_GROUP_CURSOR       */
    if (!r || !(sel = w16_res_load(m, r)))
        return i >= 0 ? cursor_sys(i) : 0;
    g = MKFP(sel, 0);
    n = *(const WORD FAR *)(g + 4);
    for (h = 0; h < n; h++)                     /* 32 breit, sonst erster */
        if (*(const WORD FAR *)(g + 6 + h * 14) == 32) {
            best = h;
            break;
        }
    cid = n ? *(const WORD FAR *)(g + 6 + best * 14 + 12) : 0;
    seg_del(sel);
    r = cid ? w16_res_find(m, MKFP(0, 1), MKFP(0, cid)) : 0;   /* RT_CURSOR */
    if (!r || !(sel = w16_res_load(m, r)))
        return cursor_sys(0);
    h = cu_dib(MKFP(sel, 0));
    seg_del(sel);
    return h ? h : cursor_sys(0);
}

/* einfarbige Masken von oben, Zeilen auf Worte aufgefuellt */
WORD API CreateCursor(WORD hinst, short hx, short hy, short w, short h,
                      const void FAR *andb, const void FAR *xorb)
{
    const BYTE FAR *a = andb;
    const BYTE FAR *x = xorb;
    short st = ((w + 15) / 16) * 2, r, k;
    WORD s;
    (void)hinst;
    if (w <= 0 || h <= 0 || !a || !x || !(s = cu_new(hx, hy, h)))
        return 0;
    for (r = 0; r < h && r < 32; r++)
        for (k = 0; k < 4 && k < st; k++) {
            BYTE m = 0;
            if (k * 8 + 8 > w)
                m = w - k * 8 > 0 ? (BYTE)(0xFF >> (w - k * 8)) : 0xFF;
            CU_AND(s, r)[k] = (BYTE)(a[r * st + k] | m);
            CU_XOR(s, r)[k] = (BYTE)(x[r * st + k] & ~m);
        }
    return s;
}

WORD API CopyCursor(WORD hinst, WORD c)
{
    WORD s;
    (void)hinst;
    if (!cu_ok(c) || !(s = seg_new(CU_SIZE)))
        return 0;
    fmemcpy(MKFP(s, 0), MKFP(c, 0), CU_SIZE);
    return s;
}

BOOL API DestroyCursor(WORD c)
{
    if (!cu_ok(c) || is_sys(c))
        return 0;
    if (c == cur_h) {
        cur_h = 0;
        cu_apply();
    }
    seg_del(c);
    return 1;
}

WORD API SetCursor(WORD c)
{
    WORD o = cur_h;
    if (c != cur_h) {
        cur_h = c;
        cu_apply();
    }
    return o;
}
WORD API GetCursor(void) { return cur_h; }

short API ShowCursor(BOOL show)
{
    short o = cur_cnt;
    cur_cnt += show ? 1 : -1;
    if ((o >= 0) != (cur_cnt >= 0))
        cu_apply();
    return cur_cnt;
}

/* Systemsteuerung "Cursor" (SPI_SETCURSORS): vorhandene Zeiger an Ort und
   Stelle neu fuellen, damit die Handles der Programme gueltig bleiben */
void cursor_ini(void)
{
    short i;
    for (i = 0; i < NSYSC; i++)
        if (scur[i] && cu_ok(scur[i]))
            cu_std(scur[i], i);
    cu_apply();
}

/* DrawIcon mit einem Mauszeiger (Windows zeichnet beides) */
int cur_icon(HDC dc, short x, short y, WORD c)
{
    HDC m;
    HBITMAP a, b;
    HGDIOBJ o;
    DWORD tc, bc;
    if (!cu_ok(c) || !(m = CreateCompatibleDC(0)))
        return 0;
    a = CreateBitmap(32, 32, 1, 1, CU_AND(c, 0));
    b = CreateBitmap(32, 32, 1, 1, CU_XOR(c, 0));
    if (a && b) {
        tc = SetTextColor(dc, 0);
        bc = SetBkColor(dc, 0xFFFFFFUL);
        o = SelectObject(m, a);
        BitBlt(dc, x, y, 32, 32, m, 0, 0, 0x008800C6UL);    /* SRCAND    */
        SelectObject(m, b);
        BitBlt(dc, x, y, 32, 32, m, 0, 0, 0x00660046UL);    /* SRCINVERT */
        SelectObject(m, o);
        SetTextColor(dc, tc);
        SetBkColor(dc, bc);
    }
    if (a) DeleteObject(a);
    if (b) DeleteObject(b);
    DeleteDC(m);
    return a && b;
}

void cursor_init(void)
{
    SetCursor(cursor_sys(0));
}
