/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Symbole (Icons) wie Windows 3.x: LoadIcon (RT_GROUP_ICON),
 * ExtractIcon aus NE-Dateien, FX-Programmen (Ressourcenteil) und .ICO, CreateIcon, DrawIcon, DestroyIcon.
 * Eigener Code.
 *
 * Ein Symbol = Farbteil (XOR, 16 Farben oder einfarbig) + AND-Maske
 * (einfarbig, 1 = durchsichtig). DrawIcon: Ziel AND Maske, dann XOR
 * Farbteil - wie Windows.
 */
#include "gui.h"

HBITMAP gdi_dib(WORD w, WORD h, WORD bpp, const BYTE FAR *map,
                const BYTE FAR *bits, BYTE np);
const BYTE FAR *gdi_dibhdr(const BYTE FAR *bi, WORD FAR *w, WORD FAR *h,
                           WORD FAR *bpp, BYTE FAR *map);
HDC API CreateCompatibleDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL API DeleteObject(HGDIOBJ o);
BOOL API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
DWORD API SetTextColor(HDC h, DWORD c);
DWORD API SetBkColor(HDC h, DWORD c);
BOOL API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
HBRUSH API CreateSolidBrush(DWORD color);
BOOL API DeleteDC(HDC h);
WORD API CreateIcon(WORD hinst, short w, short h, BYTE planes, BYTE bpp,
                    const void FAR *andb, const void FAR *xorb);

/* Tabelle der Symbole: waechst von NICON auf hoechstens NICON_MAX. LoadIcon
   gibt wie Windows 3.1 fuer dieselbe Ressource immer dasselbe Handle
   (res = Ressource, Modul + 1 im Hochwort); frei wird es mit dem Modul
   (icon_mod_free), nicht mit DestroyIcon. Vorher legte jeder Aufruf ein
   neues Symbol an, und 64 Plaetze reichten neben einem vollen Programm-
   Manager (je Eintrag einer) nicht: dann stand ueberall nur noch
   das Standardfenster (PowerPoint "Neue Praesentation", vom Nutzer
   gemeldet 24.12.2026) */
#define NICON     64
#define NICON_MAX 256
/* Handle = Selektor eines Segments im Format CURSORICONINFO wie unter
   Windows 3.x (Kopf 12 Byte, AND-Maske, Farbteil 4 Bit gepackt) - PROGMAN
   liest es ueber LockResource/DumpIcon und schreibt es in die .GRP */
static struct icn { BYTE used; HBITMAP xb, ab; WORD w, h, sel; DWORD res; } FAR * __far ic;
static WORD ic_n;                       /* Plaetze in ic[]               */
static BYTE imap[256];
void gdi_bm4(HBITMAP o, BYTE FAR *dst, WORD lp);
int gdi_icon(HDC hd, short x, short y, HGDIOBJ abm, HGDIOBJ xbm);
DWORD API GetBitmapBits(HBITMAP o, DWORD n, void FAR *bits);

static struct icn FAR *iptr(WORD h)
{
    WORD i;
    if (!h)
        return 0;
    for (i = 0; i < ic_n; i++)
        if (ic[i].used && ic[i].sel == h)
            return &ic[i];
    return 0;
}
int icon_is(WORD h) { return iptr(h) != 0; }
#define IC_LA(w)  ((((w) + 15) >> 4) << 1)        /* Zeile AND-Maske */
#define IC_LX(w)  ((((w) * 4 + 15) >> 4) << 1)    /* Zeile Farbteil  */
static int ic_grow(void)                /* 1 = Platz ab ic_n (alt)       */
{
    WORD n = ic_n ? ic_n * 2 : NICON, s;
    if (n > NICON_MAX || !(s = seg_new(n * sizeof(struct icn))))
        return 0;
    fmemset(MKFP(s, 0), 0, n * sizeof(struct icn));
    if (ic_n) {
        fmemcpy(MKFP(s, 0), (void FAR *)ic, ic_n * sizeof(struct icn));
        seg_del(SELOF(ic));
    }
    ic = MKFP(s, 0);
    ic_n = n;
    return 1;
}
static WORD icon_new(HBITMAP xb, HBITMAP ab, WORD w, WORD h)
{
    WORD i, la = IC_LA(w), lx = IC_LX(w);
    WORD FAR *hd;
    for (i = 0; i < ic_n && ic[i].used; i++)
        ;
    if ((i == ic_n && !ic_grow()) || !xb || !ab ||
        !(ic[i].sel = seg_new(12 + (la + lx) * h))) {
        if (xb) DeleteObject(xb);
        if (ab) DeleteObject(ab);
        return 0;
    }
    hd = MKFP(ic[i].sel, 0);
    hd[0] = w / 2; hd[1] = h / 2; hd[2] = w; hd[3] = h; hd[4] = lx;
    hd[5] = 0x0401;                             /* 1 Ebene, 4 Bit        */
    GetBitmapBits(ab, (DWORD)la * h, MKFP(ic[i].sel, 12));
    gdi_bm4(xb, MKFP(ic[i].sel, 12 + la * h), lx);
    ic[i].used = 1; ic[i].res = 0; ic[i].xb = xb; ic[i].ab = ab; ic[i].w = w; ic[i].h = h;
    return ic[i].sel;
}

/* Symbol aus einem Icon-DIB (Hoehe doppelt: Farbteil, dann AND-Maske) */
WORD icon_dib(const BYTE FAR *bi)
{
    WORD w, h, bpp, lp;
    static BYTE amap[2] = { 0, 15 };
    const BYTE FAR *bits = gdi_dibhdr(bi, &w, &h, &bpp, imap);
    HBITMAP xb, ab;
    h /= 2;
    lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2);
    xb = gdi_dib(w, h, bpp, imap, bits, (BYTE)(bpp == 1 ? 1 : 4));   /* 4 = wie der Bildschirm */
    ab = gdi_dib(w, h, 1, amap, bits + (DWORD)lp * h, 1);
    return icon_new(xb, ab, w, h);
}

/* beste Eintragsnummer in einem GRPICONDIR (32x32, dann 16 Farben).
   Massgeblich ist wie unter Windows 3.1 die Farbzahl, die Bittiefe nur ohne
   passende Farbzahl: Access 2.0 hat dasselbe Symbol fuer 8 Farben (deckend
   weiss, auch 4 Bit, steht vorn), 16 Farben und einfarbig */
static WORD grp_best(const BYTE FAR *g, WORD esz, WORD idoff)
{
    WORD n = *(const WORD FAR *)(g + 4), i, best = 0, bs = 0;
    for (i = 0; i < n; i++) {
        const BYTE FAR *e = g + 6 + i * esz;
        WORD s = 0;
        if (e[0] == 32 && e[1] == 32) s += 4;
        if (e[2] == 16) s += 3;
        else if (*(const WORD FAR *)(e + 6) == 4) s += 2;
        else if (e[2] == 2 || *(const WORD FAR *)(e + 6) == 1) s += 1;
        if (s > bs || !i) { bs = s; best = i; }
    }
    return *(const WORD FAR *)(g + 6 + best * esz + idoff);
}

/* eingebaute Symbole (IDI_*), eigener Entwurf: IDI_APPLICATION ein Fenster
   mit blauer Titelleiste, IDI_HAND/QUESTION/EXCLAMATION/ASTERISK (32513..
   32516) runde Zeichen wie Windows 3.1 (rot mit X, ?, gelb mit !, i) -
   MessageBox und Programme mit eigenen Meldungsdialogen (PowerPoint)
   nehmen sie ueber LoadIcon(0, IDI_xxx) */
HPEN API CreatePen(short style, short width, DWORD color);
HGDIOBJ API GetStockObject(short i);
BOOL API Ellipse(HDC h, short l, short t, short r, short b);
static WORD __far sic[5];
static void ic_box(HDC dc, short x, short y, short w, short h)
{
    PatBlt(dc, x, y, w, h, 0x00F00021UL);
}
static WORD icon_sys_id(WORD id)
{
    static BYTE andb[32 * 4];
    static const DWORD __far fill[5] = { 0, 0x0000FFUL, 0xFFFFFFUL, 0x00FFFFUL, 0xFFFFFFUL };
    static const DWORD __far mark[5] = { 0, 0xFFFFFFUL, 0x800000UL, 0x000000UL, 0x800000UL };
    HBITMAP xb, ab;
    HDC dc;
    HGDIOBJ o, ob, op;
    HBRUSH b;
    HPEN pn;
    WORD i, k = id >= 32513 && id <= 32516 ? id - 32512 : 0;
    if (sic[k] && iptr(sic[k]))
        return sic[k];
    for (i = 0; i < sizeof(andb); i++)
        andb[i] = 0xFF;
    if (!k)
        for (i = 4; i < 28; i++) {              /* deckend 26x24 in der Mitte */
            andb[i * 4] = 0xE0; andb[i * 4 + 1] = 0; andb[i * 4 + 2] = 0; andb[i * 4 + 3] = 0x07;
        }
    ab = CreateBitmap(32, 32, 1, 1, andb);
    xb = CreateBitmap(32, 32, 1, 4, 0);
    dc = CreateCompatibleDC(0);
    if (!dc || !xb || !ab) {
        if (dc) DeleteDC(dc);
        if (xb) DeleteObject(xb);
        if (ab) DeleteObject(ab);
        return 0;
    }
    if (k) {                                    /* Maske: Kreis deckend  */
        o = SelectObject(dc, ab);
        ob = SelectObject(dc, GetStockObject(4));       /* BLACK_BRUSH   */
        op = SelectObject(dc, GetStockObject(7));       /* BLACK_PEN     */
        Ellipse(dc, 1, 1, 31, 31);
        SelectObject(dc, xb);
    } else
        o = SelectObject(dc, xb);
    PatBlt(dc, 0, 0, 32, 32, 0x00000042UL);             /* schwarz     */
    if (k) {
        b = CreateSolidBrush(fill[k]);
        pn = CreatePen(0, 1, 0);
        SelectObject(dc, b);
        SelectObject(dc, pn);
        Ellipse(dc, 1, 1, 31, 31);
        DeleteObject(SelectObject(dc, CreateSolidBrush(mark[k])));
        switch (k) {
        case 1:                                 /* X                     */
            for (i = 0; i < 12; i++) {
                ic_box(dc, 9 + i, 9 + i, 3, 3);
                ic_box(dc, 20 - i, 9 + i, 3, 3);
            }
            break;
        case 2:                                 /* ?                     */
            ic_box(dc, 12, 6, 8, 3);
            ic_box(dc, 10, 8, 3, 3);
            ic_box(dc, 19, 8, 3, 6);
            ic_box(dc, 17, 13, 3, 3);
            ic_box(dc, 15, 15, 3, 5);
            ic_box(dc, 15, 22, 3, 3);
            break;
        case 3:                                 /* !                     */
            ic_box(dc, 14, 6, 4, 13);
            ic_box(dc, 14, 21, 4, 4);
            break;
        default:                                /* i                     */
            ic_box(dc, 14, 6, 4, 4);
            ic_box(dc, 14, 12, 4, 12);
            ic_box(dc, 12, 12, 2, 2);
            ic_box(dc, 12, 23, 8, 2);
            break;
        }
        DeleteObject(SelectObject(dc, ob));
        DeleteObject(SelectObject(dc, op));
    } else {
        b = CreateSolidBrush(0xFFFFFFUL);
        SelectObject(dc, b);
        PatBlt(dc, 4, 5, 24, 22, 0x00F00021UL);         /* weiss       */
        DeleteObject(SelectObject(dc, CreateSolidBrush(0x800000UL)));
        PatBlt(dc, 4, 5, 24, 5, 0x00F00021UL);          /* Titel blau  */
        DeleteObject(SelectObject(dc, b));
    }
    SelectObject(dc, o);
    DeleteDC(dc);
    sic[k] = icon_new(xb, ab, 32, 32);
    return sic[k];
}
#define icon_sys() icon_sys_id(0)

WORD API LoadIcon(WORD hinst, LPCSTR name)
{
    int m = mod_of_inst(hinst);
    DWORD r, g;
    WORD sel, id, h;
    if (IS_HMOD(hinst))
        m = hinst - HM1;
    if (!hinst && !SELOF(name))                 /* unbekannt: 0 (R_DLG)  */
        return OFFOF(name) - 32512u < 6 ? icon_sys_id(OFFOF(name)) : 0;
    if (m < 0 || !hinst)
        return icon_sys();
    g = r = w16_res_find(m, MKFP(0, 14), name); /* RT_GROUP_ICON         */
    for (h = 0; r && h < ic_n; h++)             /* schon geladen         */
        if (ic[h].used && ic[h].res == r)
            return ic[h].sel;
    if (!r)                                     /* gibt es nicht: 0 wie Windows */
        return 0;
    if (!(sel = w16_res_load(m, r)))
        return icon_sys();
    id = grp_best(MKFP(sel, 0), 14, 12);
    seg_del(sel);
    r = w16_res_find(m, MKFP(0, 3), MKFP(0, id));   /* RT_ICON           */
    if (!r || !(sel = w16_res_load(m, r)))
        return icon_sys();
    h = icon_dib(MKFP(sel, 0));
    seg_del(sel);
    if (!h)
        return icon_sys();
    iptr(h)->res = g;
    return h;
}

static void ic_free(struct icn FAR *c)
{
    DeleteObject(c->xb);
    DeleteObject(c->ab);
    seg_del(c->sel);
    c->used = 0;
}
/* Modul m wird entladen (w16_free): seine Symbole fallen weg */
void icon_mod_free(int m)
{
    WORD i;
    for (i = 0; i < ic_n; i++)
        if (ic[i].used && HIWORD(ic[i].res) == (WORD)(m + 1))
            ic_free(&ic[i]);
}

WORD API CreateIcon(WORD hinst, short w, short h, BYTE planes, BYTE bpp,
                    const void FAR *andb, const void FAR *xorb)
{
    (void)hinst;
    return icon_new(CreateBitmap(w, h, planes, bpp, xorb),
                    CreateBitmap(w, h, 1, 1, andb), w, h);
}

BOOL API DestroyIcon(WORD h)
{
    struct icn FAR *c = iptr(h);
    WORD k;
    if (!c)
        return 0;
    for (k = 0; k < 5; k++)                     /* eingebaute bleiben    */
        if (h == sic[k])
            return 0;
    if (c->res)                                 /* aus LoadIcon: gehoert */
        return 0;                               /* dem Modul (R_USER)    */
    ic_free(c);
    return 1;
}

/* Kopie aus dem CURSORICONINFO eines Symbols (auch eines fremden) */
static WORD icon_info(const WORD FAR *hd)
{
    WORD la = IC_LA(hd[2]);
    return CreateIcon(0, hd[2], hd[3], (BYTE)hd[5], (BYTE)(hd[5] >> 8),
                      (const BYTE FAR *)(hd + 6),
                      (const BYTE FAR *)(hd + 6) + la * hd[3]);
}
WORD API CopyIcon(WORD hinst, WORD h)
{
    (void)hinst;
    return iptr(h) ? icon_info(MKFP(h, 0)) : 0;
}
/* wie Windows: Zeiger auf AND-Maske und Farbteil hinter dem Kopf */
DWORD API DumpIcon(const WORD FAR *hd, WORD FAR *len, LPVOID FAR *xorb, LPVOID FAR *andb)
{
    WORD sa, sx;
    if (!hd)
        return 0;
    sa = IC_LA(hd[2]) * hd[3];
    sx = hd[4] * hd[3];
    if (andb) *andb = (BYTE FAR *)hd + 12;
    if (xorb) *xorb = (BYTE FAR *)hd + 12 + sa;
    if (len) *len = 12 + sa + sx;
    return MAKELONG(sx, sx);
}

/* freier Anteil der Symboltabelle in Prozent (about.c) */
WORD icon_freep(void)
{
    WORD i, n = 0;
    for (i = 0; i < ic_n; i++)
        if (ic[i].used)
            n++;
    return (NICON_MAX - n) * 25 / (NICON_MAX / 4);
}

BOOL API DrawIcon(HDC hdc, short x, short y, WORD h)
{
    static HDC mdc;
    struct icn FAR *c = iptr(h);
    HGDIOBJ o;
    DWORD tc, bc;
    if (!c)
        return cur_icon(hdc, x, y, h);
    if (gdi_icon(hdc, x, y, c->ab, c->xb))
        return 1;
    if (!mdc && !(mdc = CreateCompatibleDC(0)))
        return 0;
    tc = SetTextColor(hdc, 0);                  /* einfarbig: 0 schwarz, */
    bc = SetBkColor(hdc, 0xFFFFFFUL);           /* 1 weiss               */
    o = SelectObject(mdc, c->ab);
    BitBlt(hdc, x, y, c->w, c->h, mdc, 0, 0, 0x008800C6UL);     /* SRCAND    */
    SelectObject(mdc, c->xb);
    BitBlt(hdc, x, y, c->w, c->h, mdc, 0, 0, 0x00660046UL);     /* SRCINVERT */
    SelectObject(mdc, o);
    SetTextColor(hdc, tc);
    SetBkColor(hdc, bc);
    return 1;
}

/* ---- ExtractIcon: Symbol aus einer anderen Datei (NE oder .ICO) ---- */
static WORD xh;
static unsigned long xpos;
static int xseek(unsigned long p) { xpos = p; return NK_FAILED(DosSeek(xh, &xpos)); }
static WORD xsel;                               /* 16 KB Arbeitspuffer   */
#define XB ((BYTE FAR *)MKFP(xsel, 0))
static int xread(WORD off, WORD n)
{
    WORD r = fapi_sel(NK_READ, xsel, xh, off, n);
    return NK_FAILED(r) || r != n;
}

/* NE: Ressourcentabelle nach xsel:8192, -> Verschiebung (0 = Fehler) */
static WORD ne_restab(WORD FAR *nt)
{
    unsigned long ne;
    WORD rt, rn;
    if (xseek(0) || xread(0, 64) || XB[0] != 'M' || XB[1] != 'Z')
        return 0;
    ne = *(DWORD FAR *)(XB + 0x3C);
    if (xseek(ne) || xread(0, 64) || XB[0] != 'N' || XB[1] != 'E')
        return 0;
    rt = *(WORD FAR *)(XB + 0x24);
    rn = *(WORD FAR *)(XB + 0x26);             /* = Tabelle der Namen   */
    if (rn <= rt || rn - rt > 8000)
        return 0;
    if (xseek(ne + rt) || xread(8192, rn - rt))
        return 0;
    *nt = rn - rt;
    return 1;
}
/* Eintrag (Typ, n-ter bzw. Kennung) in der Tabelle bei 8192: -> Stelle in
   Datei und Laenge; idx < 0x8000: n-ter, sonst Kennung = idx */
static int ne_find(WORD type, WORD idx, unsigned long FAR *pos, WORD FAR *len)
{
    WORD sh = *(WORD FAR *)(XB + 8192), o = 8194, n, k;
    for (;;) {
        WORD t = *(WORD FAR *)(XB + o);
        if (!t)
            return 0;
        n = *(WORD FAR *)(XB + o + 2);
        o += 8;
        for (k = 0; k < n; k++, o += 12) {
            BYTE FAR *e = XB + o;
            if (t != type)
                continue;
            if ((idx & 0x8000u) ? *(WORD FAR *)(e + 6) == idx : k == idx) {
                *pos = (unsigned long)*(WORD FAR *)e << sh;
                *len = (WORD)((unsigned long)*(WORD FAR *)(e + 2) << sh);
                return 1;
            }
        }
    }
}
static WORD ne_count(WORD type)
{
    WORD o = 8194;
    for (;;) {
        WORD t = *(WORD FAR *)(XB + o), n;
        if (!t)
            return 0;
        n = *(WORD FAR *)(XB + o + 2);
        if (t == type)
            return n;
        o += 8 + n * 12;
    }
}

/* .ICO ab Stelle base der Datei (ganze Datei oder Ressource eines
   FX-Programms): idx 0xFFFF -> 1, sonst Symbol 0 in der besten Form */
static WORD ico_at(unsigned long base, WORD idx)
{
    WORD n, i, bi = 0, bs = 0, len;
    const BYTE FAR *e;
    if (xseek(base) || xread(0, 6) || *(WORD FAR *)XB != 0 ||
        *(WORD FAR *)(XB + 2) != 1)
        return 0;
    n = *(WORD FAR *)(XB + 4);
    if (idx == 0xFFFF)
        return 1;
    if (idx || !n || n > 64 || xseek(base) || xread(0, 6 + n * 16))
        return 0;
    for (i = 0; i < n; i++) {                   /* wie grp_best, Index   */
        WORD s = 0;
        e = XB + 6 + i * 16;
        if (e[0] == 32 && e[1] == 32) s += 4;
        if (e[2] == 16) s += 2;
        if (s > bs || !i) { bs = s; bi = i; }
    }
    e = XB + 6 + bi * 16;
    len = (WORD)*(DWORD FAR *)(e + 8);
    if (len > 16000 || xseek(base + *(DWORD FAR *)(e + 12)) || xread(0, len))
        return 0;
    return icon_dib(XB);
}

/* FX-Programm (eigene Programme, include/fx.h): Symbol idx aus dem
   Ressourcenteil (FX_FLAG_RES), 0xFFFF = Anzahl; 0xFFFE = kein FX */
static WORD fx_icon(WORD idx)
{
    unsigned long ro, o;
    WORD n, i, k = 0;
    if (xseek(0) || xread(0, 64) || XB[0] != 'M' || XB[1] != 'Z')
        return 0xFFFE;
    if (xseek(*(DWORD FAR *)(XB + 0x3C)) || xread(0, 22) || XB[0] != 'C' ||
        XB[1] != 'H')
        return 0xFFFE;
    if (*(WORD FAR *)(XB + 2) != 2 || !(*(WORD FAR *)(XB + 14) & 0x0020))
        return 0;                               /* FX ohne Symbole       */
    ro = *(DWORD FAR *)(XB + 18);
    if (xseek(ro) || xread(0, 4) || *(WORD FAR *)XB != 0x5352)
        return 0;
    n = *(WORD FAR *)(XB + 2);
    if (!n || n > 64 || xseek(ro + 4) || xread(0, n * 12))
        return 0;
    for (i = 0; i < n; i++) {
        BYTE FAR *e = XB + i * 12;
        if (*(WORD FAR *)e != 1)                /* FXR_ICON              */
            continue;
        if (idx == k) {
            o = ro + *(DWORD FAR *)(e + 4);
            return ico_at(o, 0);
        }
        k++;
    }
    return idx == 0xFFFF ? k : 0;
}

static char xpath[FAPI_PATHLEN];
WORD API ExtractIcon(WORD hinst, LPCSTR file, WORD idx)
{
    WORD r = 0, nt, len, id;
    unsigned long pos;
    (void)hinst;
    if (!xsel && !(xsel = seg_new(16384)))
        return 0;
    fstrncpy(xpath, file, sizeof(xpath));
    xh = DosOpen(xpath);
    if (NK_FAILED(xh)) {                      /* "CALC.EXE": wie beim  */
        int path_find(LPCSTR name, LPSTR out, WORD n);  /* Laden suchen */
        if (!path_find(file, xpath, sizeof(xpath)))
            return 0;
        xh = DosOpen(xpath);
        if (NK_FAILED(xh))
            return 0;
    }
    if (ne_restab(&nt)) {
        if (idx == 0xFFFF)
            r = ne_count(0x800E);
        else if (ne_find(0x800E, idx, &pos, &len) && len <= 8000 &&
                 !xseek(pos) && !xread(0, len)) {
            id = grp_best(XB, 14, 12) | 0x8000u;
            if (ne_find(0x8003, id, &pos, &len) && len <= 16000 &&
                !xseek(pos) && !xread(0, len))
                r = icon_dib(XB);
        }
    } else if ((r = fx_icon(idx)) == 0xFFFE)    /* sonst .ICO            */
        r = ico_at(0, idx);
    DosClose(xh);
    return r;
}

/* SHELL: Symbol zu einer Datei (sonst das eingebaute) */
WORD API ExtractAssociatedIcon(WORD hinst, LPSTR file, WORD FAR *idx)
{
    static char ap[FAPI_PATHLEN];
    int shell_assoc(LPCSTR file, LPSTR prog, WORD n);
    WORD h = ExtractIcon(hinst, file, idx ? *idx : 0);
    if ((!h || h == 1) && shell_assoc(file, ap, sizeof(ap))) {
        int path_find(LPCSTR name, LPSTR out, WORD n);
        h = path_find(ap, ap, sizeof(ap)) ? ExtractIcon(hinst, ap, 0) : 0;
        if (h == 1)                             /* Symbol des Programms  */
            h = 0;
    }
    if (!h || h == 1) {
        if (idx) *idx = 0;
        h = icon_sys();
    }
    return h;
}
/* Symbol zu einer Befehlszeile (Programm-Manager): das des Programms,
   "WINHELP datei" auch ohne .EXE; nennt sie ein Dokument, das des
   zugeordneten Programms wie Windows 3.1. 0 = keins */
WORD API GnCmdIcon(LPCSTR cmd)
{
    int shell_doc(LPCSTR cmd, LPCSTR FAR *out);
    char *p = xpath;                            /* ExtractIcon nimmt ihn */
    WORD i, h, dot = 0;
    if (shell_doc(cmd, &cmd) == 31)
        return 0;
    while (*cmd == ' ')
        cmd++;
    for (i = 0; cmd[i] && cmd[i] != ' ' && i < sizeof(xpath) - 5; i++) {
        p[i] = cmd[i];
        if (p[i] == '.') dot = 1;
        else if (p[i] == '\\') dot = 0;
    }
    p[i] = 0;
    if (!i)
        return 0;
    if (!dot)
        fstrncpy(p + i, ".EXE", 5);
    h = ExtractIcon(0, p, 0);
    return h == 1 ? 0 : h;
}
/* SHELL: n Symbole ab idx als Feld von Handles in einem Speicherblock */
WORD API GlobalAlloc(WORD flags, DWORD size);
WORD API InternalExtractIcon(WORD hinst, LPCSTR file, WORD idx, WORD n)
{
    WORD g, i;
    WORD FAR *p;
    if (!n || !(g = GlobalAlloc(0x40, (DWORD)n * 2)))
        return 0;
    p = MKFP(g, 0);
    if (idx == 0xFFFF)
        p[0] = ExtractIcon(hinst, file, 0xFFFF);
    else
        for (i = 0; i < n; i++)
            p[i] = ExtractIcon(hinst, file, idx + i);
    return g;
}

/* CreateIconFromResourceEx (Windows 95): Daten eines Symbols (DIB) bzw.
   Zeigers (vorn 4 Byte Brennpunkt) aus einer Ressource */
WORD API CreateIconFromResourceEx(const BYTE FAR *bits, DWORD size, BOOL icon,
                                  DWORD ver, short cx, short cy, WORD fl)
{
    (void)ver; (void)cx; (void)cy; (void)fl;
    if (!bits || size < 44)
        return 0;
    return icon_dib(icon ? bits : bits + 4);
}
/* CreateCursorIconIndirect: CURSORICONINFO (Brennpunkt, Breite, Hoehe,
   Bytes je Zeile, Ebenen, Bits) + AND- und XOR-Bild */
WORD API CreateCursorIconIndirect(WORD hinst, const BYTE FAR *ci, const void FAR *andb,
                                  const void FAR *xorb)
{
    WORD API CreateCursor(WORD hinst, short hx, short hy, short w, short h,
                          const void FAR *andb, const void FAR *xorb);
    const short FAR *s = (const short FAR *)ci;
    if (!ci)
        return 0;
    if ((s[0] || s[1]) && ci[10] == 1 && ci[11] == 1)
        return CreateCursor(hinst, s[0], s[1], s[2], s[3], andb, xorb);
    return CreateIcon(hinst, s[2], s[3], ci[10], ci[11], andb, xorb);
}
