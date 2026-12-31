/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WINHELP - Hilfe der Oberflaeche: zeigt Hilfedateien von Windows 3.1
 * (.HLP) an (docs/WINHELP.md). FX-Prozess neben GUI.EXE (atgui).
 *
 * Fenster der Klasse MS_WINHELP (wie Windows): Knopfleiste, Bereich ohne
 * Bildlauf, Text mit Bildlauf; Popups in eigenem Fenster. WinHelp() der
 * Programme legt Auftraege in GUI.EXE ab und schickt WM_HLPREQ, WINHELP
 * holt sie mit GuiHelpReq ab (auch beim Start). Befehlszeile:
 * WINHELP [datei.hlp] [-i Kontextnummer | -k Stichwort].
 *
 * Darstellung: je Thema eine Liste von Textstuecken (x, y, Breite,
 * Schrift, Verweis) in eigenen Segmenten, Breiten aus GetCharWidth je
 * Schrift (16 Schriften im Zwischenspeicher).
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "hlpfile.h"

typedef unsigned short W16;         /* in der Datei; WORD hat in der 7.x 32 Bit */
#ifdef FAPI32
typedef int CW;                     /* Breiten: atgui.h hat dort int */
#else
typedef short CW;
#endif

#define WM_HLPREQ   (WM_USER + 0x0700)

#define ID_OEFFNEN  100
#define ID_DRUCKEN  101
#define ID_ENDE     102
#define ID_KOPIEREN 110
#define ID_HHILFE   120
#define ID_INFO     121
#define ID_INHALT   200
#define ID_SUCHEN   201
#define ID_ZURUECK  202
#define ID_BISHER   203
#define ID_PREV     204
#define ID_NEXT     205
#define ID_BTN      206             /* CreateButton: 206..211 = hbtn[6..11] */
#define NBTN        12
#define NUBTN       6

#define BARH        26

#pragma pack(push, 1)
struct hlpreq {                     /* wie WinHelp() in gui/misc.c       */
    W16 cmd;
    DWORD data;
    W16 owner;
    char file[128];
    char key[160];
};
#pragma pack(pop)

/* ---- Darstellung ---------------------------------------------------------- */
#pragma pack(push, 1)
struct item { short x, y, w; W16 font, link, txt; BYTE len, fl; };
struct link { BYTE kind, clr; DWORD hash; W16 file, mac; };
#pragma pack(pop)
#define LK_JUMP  1
#define LK_POPUP 2
#define LK_MACRO 3
#define IT_SIZE  14
#define LK_SIZE  10
#define MAXI     4600
#define MAXT     60000u
#ifdef FAPI32
#define PICMAX   0x800000u              /* groesstes Bild, entpackt         */
#else
#define PICMAX   60000u
#endif
#define MAXL     2000
#define NOLINK   0xFFFF

struct view {
    HWND h;
    HS isel, tsel, lsel;
    WORD ni, nl;
    WORD nt;
    short height, width, scroll;
    short ypara;                    /* y des gesuchten Absatzes           */
    short focus;                    /* Verweis mit Tastaturauswahl, -1    */
};
#define V_NS  0
#define V_TXT 1
#define V_POP 2
static struct view vw[3];

#define FPB(s, o) ((BYTE __far *)MK_FP((s), (WORD)(o)))
#define ITEM(v, i) ((struct item __far *)FPB((v)->isel, (WORD)(i) * IT_SIZE))
#define LINK(v, i) ((struct link __far *)FPB((v)->lsel, (WORD)(i) * LK_SIZE))
#define TXT(v, o)  ((char __far *)FPB((v)->tsel, (o)))

static HWND hmain, hbtn[NBTN];
static short dpi = 96;
static char line[300], tmp[300];
static char cur_file[128];          /* ANSI, voller Pfad                  */
static DWORD cur_topic = HLP_NONE;  /* TOPICPOS des Themenkopfs           */
static DWORD next_off, prev_off;    /* Blaettern (Themenoffset)            */
static DWORD contents_off = HLP_NONE;   /* HELP_SETCONTENTS               */
static BYTE browse;                 /* BrowseButtons()                     */
static char ubtn_mac[NUBTN][160];
static char ubtn_id[NUBTN][24];
static BYTE nubtn;
static BYTE pop_mode;                /* Datei nur fuer ein Popup    */
static const char FILTER[] = "Hilfedateien (*.HLP)|*.HLP|Alle Dateien (*.*)|*.*";

static void fcpy(BYTE __far *d, const BYTE __far *s, WORD n)
{
    while (n--)
        *d++ = *s++;
}
static void fcopy(char *d, const char __far *s, WORD max)
{
    WORD i;
    for (i = 0; i + 1 < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* 16x16 -> 32 Bit, / 16 Bit (ohne Laufzeitsystem) */
unsigned muldiv(unsigned a, unsigned b, unsigned c);
#ifdef FAPI32
unsigned muldiv(unsigned a, unsigned b, unsigned c) { return a * b / c; }
#else
#pragma aux muldiv = "mul dx" "div cx" __parm [__ax] [__dx] [__cx] __value [__ax] __modify [__dx];
#endif

static short hp2px(short hp)            /* halbe Punkte -> Bildpunkte  */
{
    if (hp < 0)
        return -(short)muldiv((unsigned)-hp, dpi, 144);
    return (short)muldiv((unsigned)hp, dpi, 144);
}

/* ---- Schriften ------------------------------------------------------------- */
#define NFC 16
static WORD fc_num[NFC];
static HFONT fc_h[NFC];
static short fc_asc[NFC], fc_hgt[NFC];
static WORD fc_age[NFC], fcage;
static HS wsel;                     /* Breiten [NFC][256] Byte            */
static CW cw[256];

static void fonts_reset(void)
{
    short i;
    for (i = 0; i < NFC; i++) {
        if (fc_h[i])
            GuiDeleteObject(fc_h[i]);
        fc_h[i] = 0;
        fc_num[i] = 0xFFFF;
    }
}

/* LOGFONT fuer Schrift num der Hilfedatei, Hoehe fuer d Punkte/Zoll */
static void font_lf(WORD num, LOGFONT *lf, short d)
{
    const struct hlpfont __far *f = hlp_font(num);
    short hp;
    {
        char *p = (char *)lf;
        WORD k;
        for (k = 0; k < sizeof(*lf); k++)
            p[k] = 0;
    }
    hp = f->hp ? f->hp : 20;
    lf->lfHeight = (short)muldiv((unsigned)(hp < 0 ? -hp : hp), d, 144);
    if (hp > 0)
        lf->lfHeight = -lf->lfHeight;
    lf->lfWeight = (f->attr & 1) ? 700 : 400;
    lf->lfItalic = (f->attr & 2) != 0;
    lf->lfUnderline = (f->attr & 0x14) != 0;
    lf->lfStrikeOut = (f->attr & 8) != 0;
    lf->lfPitchAndFamily = f->family == 1 ? 0x30 : f->family == 2 ? 0x10 :
                           f->family == 4 ? 0x40 : f->family == 5 ? 0x50 : 0x20;
    fcopy(lf->lfFaceName, hlp_face(f->face), sizeof(lf->lfFaceName));
    if (same(lf->lfFaceName, "Symbol"))
        lf->lfCharSet = 2;
}

static short fslot(WORD num)
{
    short i, best = 0;
    LOGFONT lf;
    HDC dc;
    HGDIOBJ old;
    TEXTMETRIC tm;
    BYTE __far *w;
    for (i = 0; i < NFC; i++)
        if (fc_num[i] == num && fc_h[i]) {
            fc_age[i] = ++fcage;
            return i;
        }
    for (i = 1; i < NFC; i++)
        if (fc_age[i] < fc_age[best])
            best = i;
    i = best;
    if (fc_h[i])
        GuiDeleteObject(fc_h[i]);
    font_lf(num, &lf, dpi);
    fc_h[i] = GuiCreateFontIndirect(&lf);
    fc_num[i] = num;
    fc_age[i] = ++fcage;
    dc = GuiGetDC(hmain);
    old = GuiSelectObject(dc, fc_h[i]);
    GuiGetTextMetrics(dc, &tm);
    GuiGetCharWidth(dc, 0, 255, cw);
    GuiSelectObject(dc, old);
    GuiReleaseDC(hmain, dc);
    fc_asc[i] = tm.tmAscent;
    fc_hgt[i] = tm.tmHeight + tm.tmExternalLeading;
    w = FPB(wsel, i << 8);
    {
        short k;
        for (k = 0; k < 256; k++)
            w[k] = cw[k] > 255 ? 255 : (BYTE)cw[k];
    }
    return i;
}

static short twidth(short slot, const char __far *s, WORD n)
{
    BYTE __far *w = FPB(wsel, slot << 8);
    short x = 0;
    while (n--)
        x += w[(BYTE)*s++];
    return x;
}

/* ---- Bilder (|bmN: DIB/DDB, RLE/LZ77) --------------------------------------- */
#define NPIC 16
struct pic { WORD num, w, h, stride, hdr, age, nhs; HS sel, hsel; };
/* Hotspot (SHG) im Segment hsel: Art, x, y, b, h, Hash bzw. Makro-Offset */
#define HS_SIZE 14
static struct pic pics[NPIC];
static WORD picage;

static void pics_reset(void)
{
    short i;
    for (i = 0; i < NPIC; i++) {
        if (pics[i].sel)
            DosFreeSeg(pics[i].sel);
        if (pics[i].hsel)
            DosFreeSeg(pics[i].hsel);
        pics[i].sel = pics[i].hsel = pics[i].nhs = 0;
        pics[i].num = 0xFFFF;
    }
}

/* RLE: Byte n, Bit 7 = n & 7Fh Bytes uebernehmen, sonst n-mal das naechste */
static WORD unrle(const BYTE __far *s, WORD n, BYTE __far *d, WORD max)
{
    WORD i = 0, o = 0;
    while (i < n && o < max) {
        BYTE c = s[i++];
        if (c & 0x80) {
            c &= 0x7F;
            while (c-- && i < n && o < max)
                d[o++] = s[i++];
        } else {
            BYTE v = i < n ? s[i++] : 0;
            while (c-- && o < max)
                d[o++] = v;
        }
    }
    return o;
}

static void wdw(BYTE __far *p, WORD o, DWORD v)
{
    *(DWORD __far *)(p + o) = v;
}

/* ---- Eingebettete Fenster der Office-Hilfen ------------------------------------
   {ewl SHARERES, T3EWCLASS, [$[-][!makro$]]dllres:DATEI.DLL:NAME[:x:y:b:h]}
   zeigt eine Bitmap-Ressource der DLL (Ausschnitt x,y,b,h; 0 = ganz). Wir lesen
   die Ressource selbst aus der NE-Datei, die DLL wird nicht geladen. */
#define NEW 24
static char ewn[NEW][48];
static BYTE ewcnt;

static int pfx(const char __far *s, const char *p)    /* ohne Gross/klein */
{
    for (; *p; s++, p++) {
        char a = *s;
        if (a >= 'A' && a <= 'Z') a += 32;
        if (a != *p)
            return 0;
    }
    return 1;
}

static WORD ew_num(const char __far *spec, WORD n)
{
    WORD i, k;
    if (n >= sizeof(ewn[0]))
        return 0xFFFF;
    for (i = 0; i < ewcnt; i++) {
        for (k = 0; k < n && ewn[i][k] == spec[k]; k++)
            ;
        if (k == n && !ewn[i][n])
            return 0x8000u | i;
    }
    if (ewcnt >= NEW)
        return 0xFFFF;
    for (k = 0; k < n; k++)
        ewn[ewcnt][k] = spec[k];
    ewn[ewcnt][n] = 0;
    return 0x8000u | ewcnt++;
}

static int exists_ansi(const char *ansi);
static HS ew_open(const char *dll)
{
    static char p[160];
    HS h;
    short i;
    for (i = 0; i < 3; i++) {
        if (i == 0) {                           /* neben der Hilfedatei */
            scopy(p, cur_file, sizeof(p));
            *base_name(p) = 0;
        } else {
            GuiGetWindowsDirectory(p, sizeof(p) - 20);
            scat(p, i == 1 ? "\\" : "\\SYSTEM\\", sizeof(p));
        }
        scat(p, dll, sizeof(p));
        GuiAnsiToOem(p, tmp);
        h = DosOpen(tmp);
        if (!FAPI_FAILED(h))
            return h;
    }
    return 0xFFFF;
}

static int ew_read(HS h, DWORD pos, void *buf, WORD n)
{
    DWORD p = pos;
    if (FAPI_FAILED(DosSeek(h, &p)))
        return 0;
    return DosRead(h, buf, n) == n;
}

static int ew_num_arg(const char **s, WORD *v)
{
    WORD x = 0;
    if (**s != ':')
        return 0;
    (*s)++;
    while (**s >= '0' && **s <= '9')
        x = x * 10 + (*(*s)++ - '0');
    *v = x;
    return 1;
}

static short ew_load(WORD num, struct pic *pc)
{
    static BYTE rt[2048];
    static char dll[64], res[40];
    const char *s = ewn[num & 0x7FFF], *q;
    HS h, dsel = 0, out;
    HW ne;
    WORD rto, rtlen, shift, i, n, k, cx = 0, cy = 0, cw = 0, ch = 0;
    WORD bpp, ncol, hdr, sw, dw, stride, size, y;
    DWORD roff = 0, rlen = 0, bw, bh;
    BYTE __far *b;
    BYTE __far *o;
    if (!pfx(s, "dllres:"))
        return 0;
    s += 7;
    for (q = s, k = 0; *q && *q != ':' && k < sizeof(dll) - 1; q++)
        dll[k++] = *q;
    dll[k] = 0;
    if (*q++ != ':')
        return 0;
    for (k = 0; *q && *q != ':' && k < sizeof(res) - 1; q++)
        res[k++] = *q;
    res[k] = 0;
    ew_num_arg(&q, &cx); ew_num_arg(&q, &cy); ew_num_arg(&q, &cw); ew_num_arg(&q, &ch);
    h = ew_open(dll);
    if (h == 0xFFFF)
        return 0;
    if (!ew_read(h, 0x3C, &ne, 2) || !ew_read(h, ne, rt, 0x28) || rt[0] != 'N' || rt[1] != 'E')
        goto fail;
    rto = rt[0x24] | (rt[0x25] << 8);
    rtlen = (rt[0x26] | (rt[0x27] << 8)) - rto;
    if (rtlen > sizeof(rt))
        rtlen = sizeof(rt);
    if (!ew_read(h, (DWORD)ne + rto, rt, rtlen))
        goto fail;
    shift = rt[0] | (rt[1] << 8);
    for (i = 2; i + 8 <= rtlen;) {               /* Typen: RT_BITMAP = 8002h */
        WORD t = rt[i] | (rt[i + 1] << 8);
        n = rt[i + 2] | (rt[i + 3] << 8);
        if (!t)
            break;
        i += 8;
        for (k = 0; k < n && i + 12 <= rtlen; k++, i += 12) {
            WORD id = rt[i + 6] | (rt[i + 7] << 8), j, l;
            if (t != 0x8002 || (id & 0x8000) || id >= rtlen)
                continue;
            l = rt[id];
            for (j = 0; j < l && id + 1 + j < rtlen && res[j]; j++) {
                char a = rt[id + 1 + j], c = res[j];
                if (a >= 'a' && a <= 'z') a -= 32;
                if (c >= 'a' && c <= 'z') c -= 32;
                if (a != c)
                    break;
            }
            if (j == l && !res[j]) {
                roff = (DWORD)(rt[i] | (rt[i + 1] << 8)) << shift;
                rlen = (DWORD)(rt[i + 2] | (rt[i + 3] << 8)) << shift;
            }
        }
    }
    if (!roff || rlen < 40 || rlen > 0xFFF0u)
        goto fail;
    dsel = DosAllocSeg((WORD)rlen);
    if (FAPI_FAILED(dsel)) {
        dsel = 0;
        goto fail;
    }
    b = FPB(dsel, 0);
    {                                           /* in Stuecken lesen   */
        DWORD p = roff;
        WORD got = 0;
        if (FAPI_FAILED(DosSeek(h, &p)))
            goto fail;
        while (got < (WORD)rlen) {
            WORD m = (WORD)rlen - got > 2048 ? 2048 : (WORD)rlen - got;
            HS r;
            r = DosRead(h, rt, m);
            if (FAPI_FAILED(r) || !r)
                break;
            fcpy(b + got, rt, r);
            got += r;
        }
    }
    DosClose(h);
    h = 0xFFFF;
    if (*(DWORD __far *)b != 40)
        goto fail;
    bw = *(DWORD __far *)(b + 4);
    bh = *(DWORD __far *)(b + 8);
    bpp = b[14];
    if (b[16] || !bw || !bh || bw > 2000 || bh > 2000 || !(bpp == 1 || bpp == 4 || bpp == 8))
        goto fail;
    ncol = *(W16 __far *)(b + 32);
    if (!ncol || ncol > 256)
        ncol = 1 << bpp;
    hdr = 40 + ncol * 4;
    sw = (((WORD)bw * bpp + 31) >> 5) << 2;
    if (!cw || cx + cw > (WORD)bw) { cx = 0; cw = (WORD)bw; }
    if (!ch || cy + ch > (WORD)bh) { cy = 0; ch = (WORD)bh; }
    if ((cx * bpp) & 7) { cx = 0; cw = (WORD)bw; }   /* nur ganze Bytes   */
    stride = ((cw * bpp + 31) >> 5) << 2;
    if (hdr >= (WORD)rlen || (WORD)bh > ((WORD)rlen - hdr) / sw || ch > (0xFFF0u - hdr) / stride)
        goto fail;
    size = stride * ch;
    out = DosAllocSeg(hdr + size + 16);
    if (FAPI_FAILED(out))
        goto fail;
    o = FPB(out, 0);
    fcpy(o, b, hdr);
    *(DWORD __far *)(o + 4) = cw;
    *(DWORD __far *)(o + 8) = ch;
    *(DWORD __far *)(o + 20) = 0;
    *(DWORD __far *)(o + 32) = ncol;
    for (i = 0; i < ncol; i++) {                /* Magenta = durchsichtig */
        BYTE __far *c = o + 40 + (i << 2);
        if (c[0] == 0xFF && c[1] == 0 && c[2] == 0xFF)
            c[1] = 0xFF;                        /* -> Weiss (Hintergrund) */
    }
    dw = (cw * bpp + 7) >> 3;
    for (y = 0; y < ch; y++)                    /* Zeilen unten zuerst */
        fcpy(o + hdr + y * stride, b + hdr + ((WORD)bh - cy - ch + y) * sw + ((cx * bpp) >> 3), dw);
    DosFreeSeg(dsel);
    pc->num = num;
    pc->sel = out;
    pc->w = cw;
    pc->h = ch;
    pc->stride = stride;
    pc->hdr = hdr;
    return 1;
fail:
    if (dsel)
        DosFreeSeg(dsel);
    if (h != 0xFFFF)
        DosClose(h);
    return 0;
}

/* Hotspots eines SHG-Bildes: Byte 1, Wort n, Doppelwort Makrogroesse,
   n * 15 Byte (Art[3], x, y, b, h, Hash), Makrodaten, dann je Hotspot
   Name und Kontext bzw. Makro als Zeichenketten */
static void shg_load(struct pic *pc, const BYTE __far *h, WORD n)
{
    WORD cnt = h[1] | (h[2] << 8), i, k, so;
    HS sel;
    DWORD md = *(const DWORD __far *)(h + 3);
    const BYTE __far *e = h + 7;
    const BYTE __far *str;
    const BYTE __far *end = h + n;
    BYTE __far *o;
    if (!cnt || cnt > 200 || 7 + cnt * 15 > n || md > n - 7 - cnt * 15)
        return;
    str = e + cnt * 15 + (WORD)md;
    sel = DosAllocSeg(cnt * HS_SIZE + (WORD)(end - str) + 16);
    if (FAPI_FAILED(sel))
        return;
    o = FPB(sel, 0);
    so = cnt * HS_SIZE;
    for (i = 0; i < cnt; i++, e += 15) {
        BYTE __far *d = o + i * HS_SIZE;
        const BYTE __far *nm;
        d[0] = e[0];
        d[1] = 0;
        for (k = 0; k < 8; k++)
            d[2 + k] = e[3 + k];
        *(DWORD __far *)(d + 10) = *(const DWORD __far *)(e + 11);
        while (str < end && *str) str++;        /* Name                */
        if (str < end) str++;
        nm = str;                               /* Kontext oder Makro  */
        while (str < end && *str) str++;
        if ((e[0] & 0xF0) == 0xC0) {            /* Makro: Text merken  */
            *(DWORD __far *)(d + 10) = so;
            for (; nm < str; nm++)
                o[so++] = *nm;
            o[so++] = 0;
        }
        if (str < end) str++;
    }
    pc->hsel = sel;
    pc->nhs = cnt;
}

static short pic_load(WORD num, struct pic *pc)
{
    static char nm[12];
    DWORD len, w, h, cu, csz, coff, hsz, hoff, pstart;
    HS fs, out, tsel = 0;
    WORD ww, hh, bpp, planes, stride, ncol, hdr, size, i, k;
    BYTE __far *f;
    BYTE __far *q;
    BYTE __far *o;
    BYTE type, pack;
    {                                           /* "|bm" + Nummer     */
        char d[6];
        short j = 0;
        WORD v = num;
        do { d[j++] = (char)('0' + v % 10); v /= 10; } while (v && j < 5);
        nm[0] = '|'; nm[1] = 'b'; nm[2] = 'm';
        for (k = 0; k < (WORD)j; k++)
            nm[3 + k] = d[j - 1 - k];
        nm[3 + j] = 0;
    }
    if (num & 0x8000u)
        return ew_load(num, pc);
    fs = hlp_readfile(nm, &len);
    if (!fs)                                    /* 3.0: "bm" + Nummer  */
        fs = hlp_readfile(nm + 1, &len);
    if (!fs)
        return 0;
    f = FPB(fs, 0);
    if (len < 16 || (f[0] != 'l') || (f[1] != 'p' && f[1] != 'P'))
        goto bad;
    coff = *(DWORD __far *)(f + 4);
    if (coff >= len)
        goto bad;
    pstart = coff;
    q = f + (WORD)coff;
    type = q[0];
    pack = q[1];
    q += 2;
    if (type != 5 && type != 6)
        goto bad;
    hlp_ulong(&q); hlp_ulong(&q);               /* dpi                 */
    planes = hlp_uword(&q);
    bpp = hlp_uword(&q);
    w = hlp_ulong(&q);
    h = hlp_ulong(&q);
    cu = hlp_ulong(&q);
    hlp_ulong(&q);
    csz = hlp_ulong(&q);
    hsz = hlp_ulong(&q);                        /* Hotspots (SHG)      */
    {
        DWORD d0 = *(DWORD __far *)q;
        hoff = *(DWORD __far *)(q + 4);
        q += 8;
        coff += d0;                             /* Daten ab Bildanfang */
    }
    if (planes != 1 || !(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24) ||
        !w || !h || w > 2000 || h > 2000 || coff + csz > len)
        goto bad;
    ww = (WORD)w;
    hh = (WORD)h;
    ncol = bpp <= 8 ? (cu && cu <= 256 ? (WORD)cu : 1 << bpp) : 0;
    stride = ((ww * bpp + 31) >> 5) << 2;
    if (stride > PICMAX / hh)
        goto bad;
    size = stride * hh;
    hdr = 40 + ncol * 4;
    out = DosAllocSeg(hdr + size + 16);
    if (FAPI_FAILED(out))
        goto bad;
    o = FPB(out, 0);
    for (i = 0; i < hdr; i++)
        o[i] = 0;
    wdw(o, 0, 40);
    wdw(o, 4, w);
    wdw(o, 8, h);
    o[12] = 1;
    o[14] = (BYTE)bpp;
    wdw(o, 32, ncol);
    if (type == 6)                              /* DIB: Palette folgt  */
        fcpy(o + 40, q, ncol * 4);
    else if (ncol >= 2) {                       /* DDB einfarbig       */
        o[44] = o[45] = o[46] = 0xFF;
    }
    /* entpacken in einen Zwischenpuffer */
    {
        WORD rawmax = type == 5 ? (((ww * bpp + 15) >> 4) << 1) * hh : size;
        BYTE __far *src = f + (WORD)coff;
        BYTE __far *t;
        WORD got;
        WORD tmax = size + 16 > 0xFFF0u ? size + 16 : 0xFFF0u;
        tsel = DosAllocSeg(tmax);
        if (FAPI_FAILED(tsel)) {
            tsel = 0;
            DosFreeSeg(out);
            goto bad;
        }
        t = FPB(tsel, 0);
        if (pack == 0) {
            got = (WORD)csz < rawmax ? (WORD)csz : rawmax;
            fcpy(t, src, got);
        } else if (pack == 1)
            got = unrle(src, (WORD)csz, t, rawmax);
        else if (pack == 2)
            got = hlp_lz77(src, (WORD)csz, t, rawmax);
        else {                                  /* LZ77, dann RLE      */
            BYTE __far *u = FPB(out, hdr);      /* Ausgabe als Zwischenpuffer */
            WORD m = hlp_lz77(src, (WORD)csz, t, tmax);
            fcpy(u, t, m < size ? m : size);
            got = unrle(u, m < size ? m : size, t, rawmax);
        }
        if (type == 6)
            fcpy(o + hdr, t, got);
        else {                                  /* DDB: oben zuerst, Wortzeilen */
            WORD s2 = ((ww * bpp + 15) >> 4) << 1, y;
            for (y = 0; y < hh; y++)
                fcpy(o + hdr + (hh - 1 - y) * stride, t + y * s2, s2);
        }
        DosFreeSeg(tsel);
    }
    pc->hsel = pc->nhs = 0;
    if (hsz >= 7 && pstart + hoff + hsz <= len)
        shg_load(pc, f + (WORD)(pstart + hoff), (WORD)hsz);
    DosFreeSeg(fs);
    pc->num = num;
    pc->sel = out;
    pc->w = ww;
    pc->h = hh;
    pc->stride = stride;
    pc->hdr = hdr;
    return 1;
bad:
    DosFreeSeg(fs);
    return 0;
}

static struct pic *pic_get(WORD num)
{
    short i, best = 0;
    for (i = 0; i < NPIC; i++)
        if (pics[i].num == num && pics[i].sel) {
            pics[i].age = ++picage;
            return &pics[i];
        }
    for (i = 1; i < NPIC; i++)
        if (pics[i].age < pics[best].age)
            best = i;
    if (pics[best].sel)
        DosFreeSeg(pics[best].sel);
    if (pics[best].hsel)
        DosFreeSeg(pics[best].hsel);
    pics[best].sel = pics[best].hsel = pics[best].nhs = 0;
    pics[best].num = 0xFFFF;
    if (!pic_load(num, &pics[best]))
        return 0;
    pics[best].age = ++picage;
    return &pics[best];
}

static void pic_draw(HDC dc, struct pic *pc, short x, short y)
{
    WORD per = 12000u / pc->stride, start = 0;
    BYTE __far *b = FPB(pc->sel, 0);
    if (!per) per = 1;
    while (start < pc->h) {
        WORD n = pc->h - start < per ? pc->h - start : per;
        GuiSetDIBitsToDevice(dc, x, y, pc->w, pc->h, 0, 0, start, n,
                             b + pc->hdr + start * pc->stride, n * pc->stride, b, pc->hdr);
        start += n;
    }
}

/* ---- Satzbau (Layout) ---------------------------------------------------------- */
static struct view *V;
static short lx, ltop, lleft, lright, lfirst, slmin, lspw, lbase, lsa;
static WORD lstart, curfont, curlink = NOLINK;
static BYTE lhas, align, lnew;
static short tabs[32];
static BYTE tabk[32], ntab;
static BYTE overflow;

static void v_clear(struct view *v)
{
    v->ni = v->nl = 0;
    v->nt = 0;
    v->height = 0;
    v->scroll = 0;
    v->ypara = -1;
    v->focus = -1;
}

static WORD put_str(const char __far *s, WORD n)  /* Text ins Segment   */
{
    WORD o = V->nt;
    if ((DWORD)o + n + 1 > MAXT) {
        overflow = 1;
        return 0xFFFF;
    }
    fcpy((BYTE __far *)TXT(V, o), (const BYTE __far *)s, n);
    *TXT(V, o + n) = 0;
    V->nt = o + n + 1;
    return o;
}

static void flush_line(int force)
{
    short ma = 0, md = 0, h, dx = 0, i, s, end = lleft;
    struct item __far *it;
    if (!lhas && !force)
        return;
    for (i = lstart; i < (short)V->ni; i++) {
        it = ITEM(V, i);
        if (it->fl & 2)                         /* Hotspot: zaehlt nicht */
            continue;
        if (it->fl & 1) {                       /* Bild: Hoehe in font */
            if ((short)it->font > ma) ma = it->font;
        } else {
            s = fslot(it->font);
            if (fc_asc[s] > ma) ma = fc_asc[s];
            if (fc_hgt[s] - fc_asc[s] > md) md = fc_hgt[s] - fc_asc[s];
        }
        if (it->x + it->w > end) end = it->x + it->w;
    }
    if (lstart == V->ni) {
        s = fslot(curfont);
        ma = fc_asc[s];
        md = fc_hgt[s] - fc_asc[s];
    }
    h = ma + md;
    if (slmin > h) {
        ma += slmin - h;
        h = slmin;
    }
    end -= lspw;
    if (align == 1)
        dx = (lright - end) / 2;
    else if (align == 2)
        dx = lright - end;
    if (dx < 0)
        dx = 0;
    for (i = lstart; i < (short)V->ni; i++) {
        it = ITEM(V, i);
        if (it->fl & 2)                         /* Hotspot im Bild     */
            it->y = ltop + ma - it->len + it->txt;
        else if (it->fl & 1)
            it->y = ltop + ma - it->font;
        else {
            s = fslot(it->font);
            it->y = ltop + ma - fc_asc[s];
        }
        it->x += dx;
    }
    ltop += h;
    lstart = V->ni;
    lx = lleft;
    lhas = 0;
    lspw = 0;
    lnew = 0;
}

static void add_item(const char __far *s, WORD n, short w)
{
    struct item __far *it;
    if (V->ni > lstart) {               /* anhaengen, wenn es passt    */
        it = ITEM(V, V->ni - 1);
        if (it->font == curfont && it->link == curlink && it->x + it->w == lx &&
            it->len + n < 250 && it->txt + it->len + 1 == V->nt) {
            V->nt--;                    /* 0 am Ende ueberschreiben    */
            if (put_str(s, n) == 0xFFFF)
                return;
            it->len += (BYTE)n;
            it->w += w;
            lx += w;
            lhas = 1;
            return;
        }
    }
    if (V->ni >= MAXI) {
        overflow = 1;
        return;
    }
    it = ITEM(V, V->ni);
    it->txt = put_str(s, n);
    if (it->txt == 0xFFFF)
        return;
    it->x = lx;
    it->y = ltop;
    it->w = w;
    it->font = curfont;
    it->link = curlink;
    it->len = (BYTE)n;
    it->fl = 0;
    V->ni++;
    lx += w;
    lhas = 1;
}

/* Text mit Zeilenumbruch an Leerzeichen */
static void put_text(const char __far *s)
{
    short slot = fslot(curfont);
    while (*s) {
        WORD a = 0, b;
        short ww, sw;
        while (s[a] && s[a] != ' ')
            a++;
        b = a;
        while (s[b] == ' ')
            b++;
        ww = twidth(slot, s, a);
        sw = twidth(slot, s + a, b - a);
        if (lhas && lx + ww > lright)
            flush_line(0);
        if (!lhas && lx == lleft && a == 0 && !lnew) {  /* Leerzeichen am Zeilenanfang */
            s += b;
            continue;
        }
        while (a > 250) {                       /* sehr lange Woerter  */
            add_item(s, 250, twidth(slot, s, 250));
            s += 250;
            a -= 250;
            b -= 250;
        }
        add_item(s, b, ww + sw);
        lspw = sw;
        s += b;
    }
}

static void do_tab(void)
{
    short i, rel = lx - lbase, stop = 0;
    for (i = 0; i < ntab; i++)              /* Stopps ab dem Rand      */
        if (tabs[i] > rel) {
            stop = tabs[i];
            break;
        }
    if (!stop && lfirst < 0 && lx < lleft)  /* haengender Einzug       */
        stop = lleft - lbase;
    if (!stop) {
        short step = hp2px(72);                 /* alle 0,5 Zoll       */
        if (step < 8) step = 8;
        stop = (rel / step + 1) * step;
    }
    lx = lbase + stop;
    lhas = 1;
    lspw = 0;
}

/* Absatzformat lesen -> Zeiger hinter dem Format */
static BYTE d30;                        /* Satz von Windows 3.0  */
static HB __far *para_fmt(HB __far *p, short width)
{
    WORD bits;
    short sb = 0, sa = 0, li = 0, ri = 0, fi = 0, i, t;
    p += d30 ? 6 : 4;
    bits = (WORD)(p[0] | ((WORD)p[1] << 8));
    p += 2;
    if (bits & 0x0001) hlp_slong(&p);
    if (bits & 0x0002) sb = hlp_sword(&p);
    if (bits & 0x0004) sa = hlp_sword(&p);
    if (bits & 0x0008) slmin = hp2px(hlp_sword(&p)); else slmin = 0;
    if (bits & 0x0010) li = hlp_sword(&p);
    if (bits & 0x0020) ri = hlp_sword(&p);
    if (bits & 0x0040) fi = hlp_sword(&p);
    if (bits & 0x0100) p += 3;                  /* Rahmen              */
    ntab = 0;
    if (bits & 0x0200) {
        short n = hlp_sword(&p);
        for (i = 0; i < n; i++) {
            WORD tb = hlp_uword(&p), k = 0;
            if (tb & 0x4000)
                k = hlp_uword(&p);
            if (ntab < 32) {
                tabs[ntab] = hp2px(tb & 0x3FFF);
                tabk[ntab++] = (BYTE)k;
            }
        }
    }
    align = (bits & 0x0400) ? 2 : (bits & 0x0800) ? 1 : 0;
    if (slmin < 0)
        slmin = -slmin;
    t = width;
    lbase = lleft + 4;
    lleft = lbase + hp2px(li);
    lright = t - hp2px(ri) - 4;
    if (lright < lleft + 20)
        lright = lleft + 20;
    lfirst = hp2px(fi);
    ltop += hp2px(sb);
    lsa = hp2px(sa);
    return p;
}

static WORD new_link(BYTE kind, BYTE clr, DWORD hash, const char __far *file, WORD flen,
                     const char __far *mac, WORD mlen)
{
    struct link __far *l;
    if (V->nl >= MAXL)
        return NOLINK;
    l = LINK(V, V->nl);
    l->kind = kind;
    l->clr = clr;
    l->hash = hash;
    l->file = file && flen ? put_str(file, flen) : 0xFFFF;
    l->mac = mac && mlen ? put_str(mac, mlen) : 0xFFFF;
    return V->nl++;
}

/* Bild an der Schreibstelle; ohne Bild ein Platzhalter */
static void put_pict(WORD num, int ok)
{
    static const char box[] = "[Bild]";
    struct pic *pc = ok ? pic_get(num) : 0;
    struct item __far *it;
    if (!pc) {
        add_item((const char __far *)box, 6, twidth(fslot(curfont), (const char __far *)box, 6));
        return;
    }
    if (lhas && lx + (short)pc->w > lright)
        flush_line(0);
    if (V->ni >= MAXI) {
        overflow = 1;
        return;
    }
    it = ITEM(V, V->ni++);
    it->x = lx;
    it->y = ltop;
    it->w = pc->w;
    it->font = pc->h;
    it->link = curlink;
    it->txt = num;
    it->len = 0;
    it->fl = 1;
    {                                           /* Hotspots (SHG)      */
        WORD i;
        for (i = 0; i < pc->nhs && V->ni < MAXI; i++) {
            BYTE __far *d = FPB(pc->hsel, i * HS_SIZE);
            BYTE t = d[0];
            WORD lk;
            DWORD v = *(DWORD __far *)(d + 10);
            if ((t & 0xF0) == 0xC0) {
                const char __far *m = (const char __far *)FPB(pc->hsel, (WORD)v);
                WORD ml = 0;
                while (m[ml]) ml++;
                lk = new_link(LK_MACRO, 0, 0, 0, 0, m, ml);
            } else if (t >= 0xE2 && t <= 0xE7)
                lk = new_link((t & 1) ? LK_JUMP : LK_POPUP, 0, v, 0, 0, 0, 0);
            else
                continue;
            if (lk == NOLINK)
                continue;
            it = ITEM(V, V->ni++);
            it->x = lx + *(short __far *)(d + 2);
            it->txt = *(W16 __far *)(d + 4);   /* y im Bild           */
            it->w = *(short __far *)(d + 6);
            it->font = *(W16 __far *)(d + 8);  /* Hoehe               */
            it->len = pc->h;
            it->y = ltop;
            it->link = lk;
            it->fl = 2;
        }
    }
    lx += pc->w;
    lhas = 1;
    lspw = 0;
}

/* eingebettetes Fenster: "SHARERES, T3EWCLASS, [$[-][!makro$]]dllres:..." */
static void put_ew(const char __far *s, WORD n)
{
    const char __far *e = s + n;
    const char __far *mac = 0;
    WORD ml = 0, c = 0, save = curlink;
    while (s < e && *s && c < 2) {              /* DLL, Klasse ueberspringen */
        if (*s++ == ',')
            c++;
    }
    while (s < e && *s == ' ')
        s++;
    if (s < e && *s == '$') {
        s++;
        if (*s == '$')                          /* $$button: Knopf aus
                                                   FDefineButton (DLL) */
            return;
        if (*s == '-')
            s++;
        if (*s == '!') {
            mac = ++s;
            while (s < e && *s && *s != '$')
                s++;
            ml = (WORD)(s - mac);
        }
        if (s < e && *s == '$')
            s++;
    }
    if (!pfx(s, "dllres:")) {                   /* sysbmp, Cursor: nichts */
        return;
    }
    for (n = 0; s + n < e && s[n]; n++)
        ;
    if (mac && ml) {                            /* %c = Trennzeichen   */
        static char mb[200];
        WORD i, k = 0;
        for (i = 0; i < ml && k < sizeof(mb) - 1; i++) {
            if (mac[i] == '%' && i + 1 < ml && mac[i + 1] == 'c') {
                mb[k++] = ',';
                i++;
            } else
                mb[k++] = mac[i];
        }
        curlink = new_link(LK_MACRO, 0, 0, 0, 0, (const char __far *)mb, k);
    }
    put_pict(ew_num(s, n), 1);
    curlink = save;
}

/* Absatzsatz (TL_DISPLAY/TL_TABLE) setzen */
static void lay_para(HB __far *l, short width)
{
    struct hlplink __far *h = (struct hlplink __far *)l;
    char __far *text;
    char __far *tend;
    HB __far *p = l + 21;
    HB __far *fend = l + (WORD)h->len1;
    WORD n, ncol = 1;
    short colx[32], colw[32], coly[32], rowtop = ltop, rowbot = ltop, col = 0;
    BYTE table = l[20] == TL_TABLE;
    n = hlp_text(l, &text);
    tend = text + n;
    d30 = l[20] == TL_DISPLAY30;                /* 3.0: ohne Groessen    */
    if (!d30) {
        hlp_slong(&p);
        hlp_uword(&p);
    }
    if (table) {
        short i, acc = 0, typ;
        ncol = *p++;
        typ = *p++;
        if (typ == 0 || typ == 2)
            p += 2;
        for (i = 0; i < (short)ncol; i++) {
            short cwid = (short)((WORD)(p[i * 4] | ((WORD)p[i * 4 + 1] << 8)));
            short gap = (short)((WORD)(p[i * 4 + 2] | ((WORD)p[i * 4 + 3] << 8)));
            if (i < 32) {
                colx[i] = hp2px(acc + gap / 2);
                colw[i] = hp2px(cwid);
                coly[i] = rowtop;
            }
            acc += cwid + gap;
        }
        p += ncol * 4;
    }
    for (;;) {
        short sbase = 0, y0;
        BYTE seen = 0;
        if (table) {
            col = (short)((WORD)(p[0] | ((WORD)p[1] << 8)));
            if (col == -1 || p >= fend)
                break;
            p += 5;
            if (col >= 0 && col < 32 && col < (short)ncol) {
                sbase = colx[col];      /* Absaetze einer Zelle untereinander */
                ltop = coly[col];
            }
        }
        lleft = sbase;
        y0 = ltop;
        {
            short wdt = table && col >= 0 && col < 32 ? sbase + colw[col] : width;
            p = para_fmt(p, wdt);
        }
        {
            /* para_fmt hat sb aufaddiert; sa hier nachlesen ist nicht
               noetig: Abstand danach = halbe Zeile wie Windows */
        }
        lstart = V->ni;
        lx = lleft + lfirst;
        lhas = 0;
        lnew = 1;
        while (text < tend && p < fend) {
            WORD k = 0;
            while (text + k < tend && text[k])
                k++;
            if (k) {
                put_text(text);
                seen = 1;
            }
            text += k + 1;
            if (*p == 0xFF) {
                p++;
                break;
            }
            seen = 1;
            switch (*p) {
            case 0x20: p += 5; break;
            case 0x21: p += 3; break;
            case 0x80:
                curfont = (WORD)(p[1] | ((WORD)p[2] << 8));
                p += 3;
                break;
            case 0x81:                          /* Zeilenumbruch       */
                flush_line(1);
                p++;
                break;
            case 0x82:                          /* Absatzende          */
                flush_line(1);
                lx = lleft + lfirst;
                lnew = 1;
                ltop += lsa;
                p++;
                break;
            case 0x83:
                do_tab();
                p++;
                break;
            case 0x86: case 0x87: case 0x88: {
                long sz;
                BYTE typ = p[1];
                p += 2;
                sz = hlp_slong(&p);
                if (typ == 0x22)                /* Zahl der Hotspots   */
                    hlp_uword(&p);
                if ((typ == 0x22 || typ == 0x03) && sz >= 4)
                    put_pict((WORD)(p[2] | ((WORD)p[3] << 8)), (p[0] | p[1]) == 0);  /* |bmN */
                else if (typ == 5 && sz > 6 && sz < 512)
                    put_ew((const char __far *)p + 6, (WORD)sz - 6);
                else
                    put_pict(0, 0);
                if (sz > 0 && sz < 0x8000L)
                    p += (WORD)sz;
                break;
            }
            case 0x89:
                curlink = NOLINK;
                p++;
                break;
            case 0x8B:
                add_item((const char __far *)" ", 1, twidth(fslot(curfont), (const char __far *)" ", 1));
                p++;
                break;
            case 0x8C:
                add_item((const char __far *)"-", 1, twidth(fslot(curfont), (const char __far *)"-", 1));
                p++;
                break;
            case 0xC8: case 0xCC: {
                WORD ml = (WORD)(p[1] | ((WORD)p[2] << 8));
                curlink = new_link(LK_MACRO, !(*p & 4), 0, 0, 0, (const char __far *)p + 3, ml);
                p += 3 + ml;
                break;
            }
            case 0xE0: case 0xE1:               /* 3.0: Themennummer   */
            case 0xE2: case 0xE3: case 0xE6: case 0xE7:
                curlink = new_link((*p & 1) ? LK_JUMP : LK_POPUP, !(*p & 4),
                                   *(DWORD __far *)(p + 1), 0, 0, 0, 0);
                p += 5;
                break;
            case 0xEA: case 0xEB: case 0xEE: case 0xEF: {
                WORD ln = (WORD)(p[1] | ((WORD)p[2] << 8));
                BYTE typ = p[3];
                const char __far *nm = (const char __far *)p + 8;
                WORD fl = 0;
                if (typ == 4 || typ == 6) {
                    if (typ == 6)               /* Fenstername davor   */
                        while (*nm) nm++, ln--;
                    if (typ == 6) nm++;
                    while (nm[fl] && fl < 127)
                        fl++;
                }
                curlink = new_link((*p & 1) ? LK_JUMP : LK_POPUP, !(*p & 4),
                                   *(DWORD __far *)(p + 4), fl ? nm : 0, fl, 0, 0);
                p += 3 + ((WORD)(p[1] | ((WORD)p[2] << 8)));
                break;
            }
            default:
                p++;
                break;
            }
        }
        flush_line(0);
        if (table && !seen)                     /* leerer Eintrag (nur FFh):
                                                   kein Abstand davor */
            ltop = y0;
        if (table) {
            if (ltop > rowbot)
                rowbot = ltop;
            if (col >= 0 && col < 32 && col < (short)ncol)
                coly[col] = ltop;
        }
        if (!table)
            break;
    }
    if (table)
        ltop = rowbot;
    curlink = NOLINK;
}

/* Thema ab Kopf tpos setzen; part 0 = alles in V, 1 = ohne Bildlauf,
   2 = mit Bildlauf; para: Satz, dessen y in ypara kommt */
static void layout(struct view *v, DWORD tpos, short width, int part, DWORD para)
{
    HB __far *l;
    DWORD ns, sc, pos;
    short k;
    V = v;
    v_clear(v);
    v->width = width;
    overflow = 0;
    curfont = 0;
    curlink = NOLINK;
    ltop = 4;
    l = hlp_link(tpos);
    if (!l || l[20] != TL_TOPICHDR)
        return;
    ns = *(DWORD __far *)(l + 0x25);
    sc = *(DWORD __far *)(l + 0x29);
    if (hlp.minor <= 16)                        /* 3.0: kein Kopfbereich */
        ns = sc = HLP_NONE;
    if (v == &vw[V_TXT] || v == &vw[V_NS]) {
        prev_off = *(DWORD __far *)(l + 0x19);
        next_off = *(DWORD __far *)(l + 0x1D);
    }
    pos = *(DWORD __far *)(l + 12);
    for (k = 0; k < 2000 && pos != HLP_NONE; k++) {
        int in_ns;
        BYTE t;
        l = hlp_link(pos);
        if (!l)
            break;
        t = l[20];
        if (t == TL_TOPICHDR)
            break;
        in_ns = ns != HLP_NONE && (sc == HLP_NONE || pos < sc);
        if ((part == 1 && !in_ns) || (part == 2 && in_ns)) {
            pos = *(DWORD __far *)(l + 12);
            continue;
        }
        if (pos == para)
            v->ypara = ltop;
        if (t == TL_DISPLAY || t == TL_TABLE || t == TL_DISPLAY30) {
            DWORD nx = *(DWORD __far *)(l + 12);
            lay_para(l, width);
            pos = nx;
        } else
            pos = *(DWORD __far *)(l + 12);
        if (overflow)
            break;
    }
    if (v->ni || part != 1)
        ltop += 6;
    v->height = v->ni ? ltop : 0;
}

/* ---- Zeichnen -------------------------------------------------------------- */
static void paint(struct view *v, HDC dc, short top, short bot)
{
    WORD i;
    short s;
    DWORD col;
    HPEN pen = 0, dpen = 0;
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < v->ni; i++) {
        struct item __far *it = ITEM(v, i);
        short y = it->y - v->scroll;
        if (y > bot || it->w <= 0)
            continue;
        if (it->fl & 2) {                       /* Hotspot: nur Fokus  */
            if (v->focus >= 0 && it->link == (WORD)v->focus) {
                RECT r;
                r.left = it->x;
                r.top = y;
                r.right = it->x + it->w;
                r.bottom = y + (short)it->font;
                GuiDrawFocusRect(dc, &r);
            }
            continue;
        }
        if (it->fl & 1) {                       /* Bild                */
            struct pic *pc;
            if (y + (short)it->font >= top && (pc = pic_get(it->txt)) != 0)
                pic_draw(dc, pc, it->x, y);
            continue;
        }
        s = fslot(it->font);
        if (y + fc_hgt[s] < top)
            continue;
        GuiSelectObjectB(dc, fc_h[s]);
        {
            const struct hlpfont __far *f = hlp_font(it->font);
            col = RGB(f->fg[0], f->fg[1], f->fg[2]);
        }
        if (it->link != NOLINK && LINK(v, it->link)->clr)
            col = RGB(0, 128, 0);
        GuiSetTextColor(dc, col);
        fcopy(line, TXT(v, it->txt), it->len + 1 < sizeof(line) ? it->len + 1 : sizeof(line));
        GuiTextOut(dc, it->x, y, line, it->len);
        if (it->link != NOLINK && LINK(v, it->link)->clr) {
            struct link __far *lk = LINK(v, it->link);
            short uy = y + fc_asc[s] + 1, w = it->w;
            WORD k = it->len;
            while (k && line[k - 1] == ' ')     /* ohne Leerzeichen danach */
                k--, w -= twidth(s, (const char __far *)&line[k], 1);
            if (lk->kind == LK_POPUP) {
                if (!dpen) dpen = GuiCreatePen(2, 1, RGB(0, 128, 0));
                GuiSelectObjectB(dc, dpen);
            } else {
                if (!pen) pen = GuiCreatePen(0, 1, RGB(0, 128, 0));
                GuiSelectObjectB(dc, pen);
            }
            GuiMoveTo(dc, it->x, uy);
            GuiLineTo(dc, it->x + w, uy);
        }
        if (v->focus >= 0 && it->link == (WORD)v->focus) {
            RECT r;
            r.left = it->x - 1;
            r.top = y;
            r.right = it->x + it->w + 1;
            r.bottom = y + fc_hgt[s];
            GuiDrawFocusRect(dc, &r);
        }
    }
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    if (pen) GuiDeleteObject(pen);
    if (dpen) GuiDeleteObject(dpen);
}

static short hit(struct view *v, short x, short y)
{
    WORD i;
    y += v->scroll;
    for (i = 0; i < v->ni; i++) {               /* Hotspots in Bildern zuerst */
        struct item __far *it = ITEM(v, i);
        if ((it->fl & 2) && it->link != NOLINK && x >= it->x && x < it->x + it->w &&
            y >= it->y && y < it->y + (short)it->font)
            return it->link;
    }
    for (i = 0; i < v->ni; i++) {
        struct item __far *it = ITEM(v, i);
        short s;
        if (it->link == NOLINK || x < it->x || x >= it->x + it->w || y < it->y)
            continue;
        if (it->fl & 3) {
            if (y < it->y + (short)it->font)
                return it->link;
            continue;
        }
        s = fslot(it->font);
        if (y < it->y + fc_hgt[s])
            return it->link;
    }
    return -1;
}


/* ---- Verlauf ------------------------------------------------------------------ */
#define NBACK 24
#define NHIST 24
struct back { char file[96]; DWORD tpos; short scroll; };
static struct back bk[NBACK];
static short nbk;
struct hist { char file[96]; DWORD tpos; char title[60]; };
static struct hist hs[NHIST];
static short nhs;
static char cur_title[80];

static void bcpy(void *d, const void *q, WORD n)    /* statt Struct-Zuweisung */
{
    char *a = d;
    const char *b = q;
    while (n--)
        *a++ = *b++;
}

static void push_pos(const char *file, DWORD tpos, short scroll)
{
    if (tpos == HLP_NONE)
        return;
    if (nbk == NBACK) {
        short i;
        for (i = 1; i < NBACK; i++)
            bcpy(&bk[i - 1], &bk[i], sizeof(bk[0]));
        nbk--;
    }
    scopy(bk[nbk].file, file, sizeof(bk[0].file));
    bk[nbk].tpos = tpos;
    bk[nbk].scroll = scroll;
    nbk++;
}
static void push_back(void)
{
    push_pos(cur_file, cur_topic, vw[V_TXT].scroll);
}

static void add_hist(void)
{
    short i;
    if (nhs && hs[0].tpos == cur_topic && same_full(hs[0].file, cur_file))
        return;
    if (nhs == NHIST)
        nhs--;
    for (i = nhs; i > 0; i--)
        bcpy(&hs[i], &hs[i - 1], sizeof(hs[0]));
    scopy(hs[0].file, cur_file, sizeof(hs[0].file));
    hs[0].tpos = cur_topic;
    scopy(hs[0].title, cur_title, sizeof(hs[0].title));
    nhs++;
}

/* ---- Anzeige ------------------------------------------------------------------- */
static void update_buttons(void)
{
    GuiEnableWindow(hbtn[ID_ZURUECK - ID_INHALT], nbk > 0);
    GuiEnableWindow(hbtn[ID_BISHER - ID_INHALT], nhs > 0);
    GuiEnableWindow(hbtn[ID_SUCHEN - ID_INHALT], hlp.has_kw);
    GuiEnableWindow(hbtn[ID_PREV - ID_INHALT], prev_off != HLP_NONE && prev_off != 0xFFFF);
    GuiEnableWindow(hbtn[ID_NEXT - ID_INHALT], next_off != HLP_NONE && next_off != 0xFFFF);
}

static void relayout(void)              /* Bildlauf, Auswahl bleiben  */
{
    RECT r;
    short nsh, w, sb, os = vw[V_TXT].scroll, oh = vw[V_TXT].height, of = vw[V_TXT].focus;
    GuiGetClientRect(hmain, &r);
    w = r.right - GuiGetSystemMetrics(2);           /* SM_CXVSCROLL      */
    if (w < 100) w = 100;
    if (cur_topic == HLP_NONE) {
        v_clear(&vw[V_NS]);
        v_clear(&vw[V_TXT]);
    } else {
        HB __far *l = hlp_link(cur_topic);
        if (l) {
            layout(&vw[V_NS], cur_topic, r.right, 1, HLP_NONE);
            layout(&vw[V_TXT], cur_topic, w, 2, HLP_NONE);
            if (os > 0 && oh > 0 && vw[V_TXT].height > 0)
                vw[V_TXT].scroll = (short)muldiv(os, vw[V_TXT].height, os > oh ? os : oh);
            if (of < (short)vw[V_TXT].nl)
                vw[V_TXT].focus = of;
        }
    }
    nsh = vw[V_NS].height;
    if (nsh > (r.bottom - BARH) / 2)
        nsh = (r.bottom - BARH) / 2;
    GuiMoveWindow(vw[V_NS].h, 0, BARH, r.right, nsh, 1);
    GuiMoveWindow(vw[V_TXT].h, 0, BARH + nsh, r.right, r.bottom - BARH - nsh, 1);
    GuiGetClientRect(vw[V_TXT].h, &r);
    sb = vw[V_TXT].height - r.bottom;
    if (sb < 0) sb = 0;
    if (vw[V_TXT].scroll > sb) vw[V_TXT].scroll = sb;
    GuiSetScrollRange(vw[V_TXT].h, SB_VERT, 0, sb, 0);
    GuiSetScrollPos(vw[V_TXT].h, SB_VERT, vw[V_TXT].scroll, 1);
    GuiInvalidateRect(vw[V_NS].h, 0, 1);
    GuiInvalidateRect(vw[V_TXT].h, 0, 1);
}

static void set_scroll(short y)
{
    RECT r;
    short sb;
    GuiGetClientRect(vw[V_TXT].h, &r);
    sb = vw[V_TXT].height - r.bottom;
    if (sb < 0) sb = 0;
    if (y > sb) y = sb;
    if (y < 0) y = 0;
    if (y == vw[V_TXT].scroll)
        return;
    vw[V_TXT].scroll = y;
    GuiSetScrollPos(vw[V_TXT].h, SB_VERT, y, 1);
    GuiInvalidateRect(vw[V_TXT].h, 0, 1);
}

static void caption(void)
{
    scopy(line, hlp.title[0] ? hlp.title : "Hilfe", sizeof(line));
    if (!hlp.title[0] && cur_file[0]) {
        scat(line, " - ", sizeof(line));
        scat(line, base_name(cur_file), sizeof(line));
    }
    GuiSetWindowText(hmain, line);
}

/* Makros aus einem Thema oder Argument ausfuehren: Kopie je Stufe, weil ein
   Sprung darin das naechste Thema mit eigenen Makros zeigt */
#define NMAC   4
#define MACSZ  512
static void run_macros(const char __far *m);
static HS mac_sel;
static WORD mac_n;
static WORD nshow;                  /* gezeigte Themen                    */
static BYTE entry;                  /* Makros des Themas selbst laufen    */

static char __far *mac_slot(void)
{
    if (!mac_sel) {
        mac_sel = DosAllocSeg(NMAC * MACSZ);
        if (FAPI_FAILED(mac_sel))
            mac_sel = 0;
    }
    return mac_sel && mac_n < NMAC ? (char __far *)FPB(mac_sel, mac_n * MACSZ) : 0;
}
static void run_slot(char __far *d)
{
    mac_n++;
    run_macros((const char __far *)d);
    mac_n--;
}

/* Thema mit Kopf tpos zeigen (scroll: -1 = an den Satz para) */
static void show_pos(DWORD tpos, DWORD para, short scroll, int hist)
{
    HB __far *l = hlp_link(tpos);
    char __far *t;
    char __far *em;
    WORD n, i, k = 0;
    if (!l || l[20] != TL_TOPICHDR) {
        GuiMessageBeep(0);
        return;
    }
    if (hist)
        push_back();
    cur_topic = tpos;
    n = hlp_text(l, &t);
    fcopy(cur_title, t, n + 1 < sizeof(cur_title) ? n + 1 : sizeof(cur_title));
    /* hinter dem Titel stehen die Makros des Themas, je mit 0 am Ende */
    for (i = 0; i < n && t[i]; i++)
        ;
    em = i + 1 < n ? mac_slot() : 0;
    if (em) {
        for (i++; i < n && k < MACSZ - 1; i++)
            em[k++] = t[i] ? t[i] : ';';
        em[k] = 0;
    }
    nshow++;
    vw[V_TXT].scroll = 0;
    vw[V_TXT].focus = -1;
    relayout();
    if (para != HLP_NONE && para != tpos) {
        RECT r;
        short sb;
        layout(&vw[V_TXT], cur_topic, vw[V_TXT].width, 2, para);
        GuiGetClientRect(vw[V_TXT].h, &r);
        sb = vw[V_TXT].height - r.bottom;
        if (sb < 0) sb = 0;
        GuiSetScrollRange(vw[V_TXT].h, SB_VERT, 0, sb, 0);
        if (vw[V_TXT].ypara > 0)
            set_scroll(vw[V_TXT].ypara - 4);
    } else if (scroll > 0)
        set_scroll(scroll);
    if (k) {
        BYTE old = entry;
        WORD was = nshow;
        entry = 1;                  /* Sprung ersetzt dieses Thema        */
        run_slot(em);
        entry = old;
        if (nshow != was)
            return;
    }
    add_hist();
    update_buttons();
}

static int show_off(DWORD off, int hist)
{
    DWORD tp, pp;
    if (off == HLP_NONE || !hlp_find(off, &tp, &pp)) {
        GuiMessageBox(hmain, "Das Thema gibt es in dieser Hilfedatei nicht.", "Hilfe",
                      MB_OK | MB_ICONEXCLAMATION);
        if (cur_topic == HLP_NONE && hlp.contents != HLP_NONE &&    /* andere Datei: */
            hlp_find(hlp.contents, &tp, &pp))                       /* deren Inhalt  */
            show_pos(tp, HLP_NONE, 0, 0);
        return 0;
    }
    show_pos(tp, pp, 0, hist && !entry);
    return 1;
}

static void show_contents(int hist)
{
    show_off(contents_off != HLP_NONE ? contents_off : hlp.contents, hist);
}

/* ---- Dateien ------------------------------------------------------------------- */

static int exists_ansi(const char *ansi)
{
    HS h;
    GuiAnsiToOem(ansi, tmp);
    h = DosOpen(tmp);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

/* Name einer Hilfedatei aufloesen: wie angegeben, neben der aktuellen,
   im Windows-Verzeichnis der Oberflaeche */
static int find_hlp(const char *name, char *out, WORD n)
{
    char *b;
    if (exists_ansi(name)) {
        GuiAnsiToOem(name, tmp);
        if (abs_path(tmp, line) == 0)
            GuiOemToAnsi(line, out);
        else
            scopy(out, name, n);
        return 1;
    }
    b = base_name((char *)name);
    if (cur_file[0]) {
        scopy(out, cur_file, n);
        *base_name(out) = 0;
        scat(out, b, n);
        if (exists_ansi(out))
            return 1;
    }
    GuiGetWindowsDirectory(out, n);
    scat(out, "\\", n);
    scat(out, b, n);
    if (exists_ansi(out))
        return 1;
    return 0;
}

static void lay_bar(void);
static void ubtn_clear(void);

static int open_file(const char *ansi, int quiet)
{
    const char *e;
    static char path[128];
    if (cur_file[0] && same_full(ansi, cur_file) && hlp_isopen())
        return 1;
    if (!find_hlp(ansi, path, sizeof(path))) {
        if (!quiet) {
            scopy(line, "Die Hilfedatei ", sizeof(line));
            scat(line, ansi, sizeof(line));
            scat(line, " wurde nicht gefunden.", sizeof(line));
            GuiMessageBox(hmain, line, "Hilfe", MB_OK | MB_ICONEXCLAMATION);
        }
        return 0;
    }
    if (cur_file[0] && same_full(path, cur_file) && hlp_isopen())
        return 1;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    GuiAnsiToOem(path, tmp);
    fonts_reset();
    pics_reset();
    ewcnt = 0;
    e = hlp_open(tmp);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    cur_topic = HLP_NONE;
    contents_off = HLP_NONE;
    if (e) {
        cur_file[0] = 0;
        GuiMessageBox(hmain, e, "Hilfe", MB_OK | MB_ICONEXCLAMATION);
        relayout();
        caption();
        return 0;
    }
    scopy(cur_file, path, sizeof(cur_file));
    if (pop_mode)                       /* Knoepfe, Titel bleiben      */
        return 1;
    browse = 0;
    ubtn_clear();
    if (hlp.macro_sel) {                /* ein Makro darf eine andere Datei oeffnen */
        WORD ms = hlp.macro_sel;
        hlp.macro_sel = 0;
        run_macros((const char __far *)FPB(ms, 0));
        DosFreeSeg(ms);
    }
    GuiShowWindow(hbtn[ID_PREV - ID_INHALT], browse ? SW_SHOW : SW_HIDE);
    GuiShowWindow(hbtn[ID_NEXT - ID_INHALT], browse ? SW_SHOW : SW_HIDE);
    lay_bar();                          /* sonst liegen << und >> bei 0,0 */
    caption();
    return 1;
}

/* ---- Sprung, Popup ---------------------------------------------------------------- */
static void popup(DWORD off, short x, short y);
static char main_file[128];             /* Datei des Hauptfensters     */
static DWORD main_topic, main_cont;     /* und ihr Thema, ihr Inhalt   */
static BYTE pop_other, pop_open;        /* Popup aus anderer Datei     */

/* Popup schliessen; kam es aus einer anderen Datei, die des Hauptfensters
   wieder oeffnen (Schriften und Bilder gehoeren zur Datei) */
static void main_back(void)
{
    pop_other = 0;
    pop_mode = 1;
    open_file(main_file, 1);
    pop_mode = 0;
    if (hlp_isopen()) {
        cur_topic = main_topic;
        contents_off = main_cont;
    }
}
static void pop_close(void)
{
    if (!pop_open)
        return;
    pop_open = 0;
    GuiReleaseCapture();
    GuiShowWindow(vw[V_POP].h, SW_HIDE);
    if (pop_other) {
        main_back();
        GuiInvalidateRect(vw[V_NS].h, 0, 1);
        GuiInvalidateRect(vw[V_TXT].h, 0, 1);
    }
}

/* Datei fuer ein Popup oeffnen, die des Hauptfensters merken */
static int open_other(const char *fn)
{
    int r;
    if (!pop_other) {
        scopy(main_file, cur_file, sizeof(main_file));
        main_topic = cur_topic;
        main_cont = contents_off;
    }
    pop_mode = 1;
    r = open_file(fn, 0);
    pop_mode = 0;
    if (!r) {
        if (main_file[0] && !same_full(cur_file, main_file)) {       /* beschaedigt */
            main_back();
            relayout();
        }
        return 0;
    }
    if (!same_full(cur_file, main_file))
        pop_other = 1;
    return 1;
}

static void follow(struct view *v, short k, short x, short y)
{
    struct link __far *l = LINK(v, k);
    BYTE kind = l->kind;
    DWORD hash = l->hash;
    static char fn[128], mac[300];
    char *w;
    fn[0] = mac[0] = 0;
    if (l->mac != 0xFFFF)
        fcopy(mac, TXT(v, l->mac), sizeof(mac));
    if (l->file != 0xFFFF)
        fcopy(fn, TXT(v, l->file), sizeof(fn));
    else if (v == &vw[V_POP] && pop_other)  /* Ziel in der Datei des Popups */
        scopy(fn, cur_file, sizeof(fn));
    for (w = fn; *w; w++)
        if (*w == '>') {                        /* ohne Fensternamen    */
            *w = 0;
            break;
        }
    if (v == &vw[V_POP])
        pop_close();
    if (kind == LK_MACRO) {
        run_macros((const char __far *)mac);
        return;
    }
    if (kind == LK_POPUP) {
        if (fn[0] && !open_other(fn))
            return;
        popup(hlp_ctx(hash), x, y);
        return;
    }
    {
        short was = nbk;
        DWORD t = cur_topic;
        push_back();
        if ((fn[0] && !open_file(fn, 0)) || !show_off(hlp_ctx(hash), 0))
            if (cur_topic == t && nbk > was)    /* noch da, wo wir waren */
                nbk--;
    }
}

static void popup(DWORD off, short x, short y)
{
    DWORD tp, pp;
    RECT r;
    short w, h, sw, sh;
    if (off == HLP_NONE || !hlp_find(off, &tp, &pp)) {
        GuiMessageBeep(0);
        if (pop_other) {                        /* Datei zurueck        */
            pop_open = 1;
            pop_close();
        }
        return;
    }
    GuiGetClientRect(hmain, &r);
    w = r.right * 2 / 3;
    if (w < 240) w = 240;
    if (w > 480) w = 480;
    layout(&vw[V_POP], tp, w, 0, HLP_NONE);
    /* schmaler, wenn der Text kuerzer ist */
    {
        WORD i;
        short mx = 0;
        for (i = 0; i < vw[V_POP].ni; i++) {
            struct item __far *it = ITEM(&vw[V_POP], i);
            if (it->x + it->w > mx) mx = it->x + it->w;
        }
        if (mx + 8 < w)
            w = mx + 8;
    }
    h = vw[V_POP].height + 2;
    sw = GuiGetSystemMetrics(0);
    sh = GuiGetSystemMetrics(1);
    if (x + w + 2 > sw) x = sw - w - 2;
    if (y + h + 2 > sh) y = y - h - 24;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    GuiSetWindowPos(vw[V_POP].h, 0, x, y, w + 2, h + 2, 0);
    GuiShowWindow(vw[V_POP].h, SW_SHOW);
    GuiInvalidateRect(vw[V_POP].h, 0, 1);
    pop_open = 1;
    GuiSetCapture(vw[V_POP].h);
    GuiSetFocus(vw[V_POP].h);
}

/* ---- Makros ---------------------------------------------------------------------- */
/* Hilfedateien der Office-Programme, wie OHELP.DLL (IsWinWordHelp(),
   GetWinWordHelp() ... in den Office-Hilfen): neben dem Programm aus
   [Extensions] der WIN.INI, sonst im Office-Verzeichnis */
static const struct { const char *nm, *ext, *dir, *hlp; } offh[4] = {
    { "WINWORDHELP()", "doc", "WINWORD", "WINWORD.HLP" },
    { "EXCELHELP()", "xls", "EXCEL", "MAINXL.HLP" },
    { "POWERHELP()", "ppt", "POWERPNT", "POWERPNT.HLP" },
    { "ACCESSHELP()", "mdb", "ACCESS", "MSACC20.HLP" }
};

/* s = Is...Help() bzw. Get...Help() (pre) -> Pfad in out */
static int office_help(const char *s, const char *pre, char *out, WORD n)
{
    short i, k;
    char *b;
    for (k = 0; pre[k]; k++)
        if (up(s[k]) != pre[k])
            return 0;
    for (i = 0; i < 4 && !same(s + k, offh[i].nm); i++)
        ;
    if (i == 4)
        return 0;
    GuiGetProfile("WIN.INI", "Extensions", offh[i].ext, "", out, n);
    for (b = out; *b && *b != ' '; b++)
        ;
    *b = 0;
    b = base_name(out);
    if (b != out) {
        *b = 0;
        scat(out, offh[i].hlp, n);
        if (exists_ansi(out))
            return 1;
    }
    scopy(out, cur_file, n);                    /* daneben, dann Unter-  */
    *base_name(out) = 0;                        /* und Nachbarverzeichnis */
    scat(out, offh[i].hlp, n);
    if (exists_ansi(out))
        return 1;
    for (k = 0; k < 2; k++) {
        scopy(out, cur_file, n);
        b = base_name(out);
        *b = 0;
        if (k) {
            if (b == out)
                break;
            b[-1] = 0;
            *base_name(out) = 0;
        }
        scat(out, offh[i].dir, n);
        scat(out, "\\", n);
        scat(out, offh[i].hlp, n);
        if (exists_ansi(out))
            return 1;
    }
    return 0;
}

/* Argumente: `text', "text" oder bis , bzw. ) */
#define NARG 4
static char marg[NARG][160];

static const char __far *parse_args(const char __far *p, short *na)
{
    short n = 0, k;
    while (*p == ' ') p++;
    if (*p != '(') {
        *na = 0;
        return p;
    }
    p++;
    for (;;) {
        while (*p == ' ') p++;
        if (*p == ')' || !*p)
            break;
        k = 0;
        if (*p == '`' || *p == '"') {
            char endc = *p == '`' ? '\'' : '"';
            short depth = 0;
            p++;
            while (*p && !(*p == endc && depth == 0)) {
                if (*p == '`') depth++;
                if (*p == '\'' && depth) depth--;
                if (n < NARG && k < 159) marg[n][k++] = *p;
                p++;
            }
            if (*p) p++;
        } else {
            short depth = 0;
            while (*p && !((*p == ',' || *p == ')') && depth == 0)) {
                if (*p == '(') depth++;
                if (*p == ')') depth--;
                if (n < NARG && k < 159) marg[n][k++] = *p;
                p++;
            }
            while (k && n < NARG && marg[n][k - 1] == ' ') k--;
            if (n < NARG) {                     /* Variable der Hilfe  */
                marg[n][k] = 0;
                if (same(marg[n], "qchPath")) {
                    scopy(marg[n], cur_file, sizeof(marg[0]));
                    k = slen(marg[n]);
                } else {
                    static char f[128];
                    if (office_help(marg[n], "GET", f, sizeof(f))) {
                        scopy(marg[n], f, sizeof(marg[0]));
                        k = slen(marg[n]);
                    }
                }
            }
        }
        if (n < NARG) marg[n][k] = 0;
        n++;
        while (*p == ' ') p++;
        if (*p == ',') p++;
    }
    if (*p == ')') p++;
    *na = n > NARG ? NARG : n;
    return p;
}

static DWORD num_arg(const char *s)
{
    DWORD v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        for (s += 2; *s; s++) {
            char c = up(*s);
            if (c >= '0' && c <= '9') v = (v << 4) | (c - '0');
            else if (c >= 'A' && c <= 'F') v = (v << 4) | (c - 'A' + 10);
            else break;
        }
        return v;
    }
    for (; *s >= '0' && *s <= '9'; s++)
        v = (v << 3) + (v << 1) + (*s - '0');
    return v;
}

static int mfile(const char *f, int pop)        /* Datei des Makros     */
{
    static char fn[128];
    char *w;
    if (!f[0])
        return hlp_isopen();
    scopy(fn, f, sizeof(fn));
    for (w = fn; *w; w++)
        if (*w == '>') { *w = 0; break; }
    if (!fn[0])
        return hlp_isopen();
    if (pop)
        return open_other(fn);
    {
        static char of[128];
        DWORD tpos = cur_topic;
        short sc = vw[V_TXT].scroll;
        int ok;
        scopy(of, cur_file, sizeof(of));
        ok = open_file(fn, 0);
        if (ok && cur_topic == HLP_NONE && !entry)
            push_pos(of, tpos, sc);             /* andere Datei: Zurueck */
        return ok;
    }
}

static void search_dlg(const char *key);
static void hist_dlg(void);
static void go_back(void);

static void ubtn_clear(void)
{
    short i;
    for (i = 0; i < NUBTN; i++)
        GuiShowWindow(hbtn[ID_BTN - ID_INHALT + i], SW_HIDE);
    nubtn = 0;
}

static void macro1(const char *nm, short na, POINT *pt)
{
    static char u[24], kw[160];
    DWORD id = na >= 2 ? hlp_hash((const char __far *)marg[1]) : 0;
    DWORD no = na >= 2 ? num_arg(marg[1]) : 0;
    BYTE pop = up(nm[0]) == 'P';
    short i;
    for (i = 0; i < 23 && nm[i]; i++)
        u[i] = up(nm[i]);
    u[i] = 0;
    if (same(u, "JI") || same(u, "JUMPID") || same(u, "PI") || same(u, "POPUPID")) {
        if (na >= 2 && mfile(marg[0], pop)) {   /* aendert marg und u  */
            DWORD off = hlp_ctx(id);
            if (pop) popup(off, pt->x, pt->y); else show_off(off, 1);
        }
    } else if (same(u, "JC") || same(u, "JUMPCONTEXT") || same(u, "PC") || same(u, "POPUPCONTEXT")) {
        if (na >= 2 && mfile(marg[0], pop)) {
            DWORD off = hlp_map(no);
            if (pop) popup(off, pt->x, pt->y); else show_off(off, 1);
        }
    } else if (same(u, "JK") || same(u, "JUMPKEYWORD")) {
        scopy(kw, na >= 2 ? marg[1] : "", sizeof(kw));
        if (na >= 2 && mfile(marg[0], 0)) {
            DWORD d;
            if (hlp_kw_find(kw, 0, &d) == 1)
                show_off(hlp_kw_topic(d, 0), 1);
            else
                search_dlg(kw);
        }
    } else if (same(u, "JUMPCONTENTS")) {
        if (na >= 1 && mfile(marg[0], 0))
            show_contents(1);
    } else if (same(u, "CONTENTS")) {
        show_contents(1);
    } else if (same(u, "SETCONTENTS")) {
        if (na >= 2 && mfile(marg[0], 0))
            contents_off = hlp_map(no);
    } else if (same(u, "BACK")) {
        go_back();
    } else if (same(u, "HISTORY")) {
        hist_dlg();
    } else if (same(u, "SEARCH")) {
        search_dlg("");
    } else if (same(u, "NEXT")) {
        GuiPostMessage(hmain, WM_COMMAND, ID_NEXT, 0);
    } else if (same(u, "PREV")) {
        GuiPostMessage(hmain, WM_COMMAND, ID_PREV, 0);
    } else if (same(u, "EXIT")) {
        GuiPostMessage(hmain, WM_CLOSE, 0, 0);
    } else if (same(u, "BROWSEBUTTONS")) {
        browse = 1;
    } else if (same(u, "CB") || same(u, "CREATEBUTTON")) {
        if (na >= 3 && nubtn < NUBTN) {
            HWND b = hbtn[ID_BTN - ID_INHALT + nubtn];
            scopy(ubtn_id[nubtn], marg[0], sizeof(ubtn_id[0]));
            scopy(ubtn_mac[nubtn], marg[2], sizeof(ubtn_mac[0]));
            GuiSetWindowText(b, marg[1]);
            GuiShowWindow(b, SW_SHOW);
            nubtn++;
            lay_bar();
        }
    } else if (same(u, "DB") || same(u, "DISABLEBUTTON") || same(u, "EB") || same(u, "ENABLEBUTTON")) {
        for (i = 0; na >= 1 && i < nubtn; i++)
            if (same(ubtn_id[i], marg[0]))
                GuiEnableWindow(hbtn[ID_BTN - ID_INHALT + i], u[0] == 'E');
    } else if (same(u, "CBB") || same(u, "CHANGEBUTTONBINDING")) {
        for (i = 0; na >= 2 && i < nubtn; i++)
            if (same(ubtn_id[i], marg[0]))
                scopy(ubtn_mac[i], marg[1], sizeof(ubtn_mac[0]));
    } else if (same(u, "IF") || same(u, "IFTHEN")) {
        static char f[128];
        char __far *d;
        if (na >= 2 && office_help(marg[0], "IS", f, sizeof(f)) && (d = mac_slot()) != 0) {
            for (i = 0; marg[1][i]; i++)
                d[i] = marg[1][i];
            d[i] = 0;
            run_slot(d);
        }
    } else if (same(u, "EP") || same(u, "EXECPROGRAM")) {
        if (na >= 1)
            GuiWinExec(marg[0], na >= 2 ? (WORD)num_arg(marg[1]) : SW_SHOWNORMAL);
    } else if (same(u, "HELPON") || same(u, "JUMPHELPON")) {
        GuiPostMessage(hmain, WM_COMMAND, ID_HHILFE, 0);
    }
    /* andere (RegisterRoutine, Menues, Lesezeichen ...) werden uebergangen */
}

static void run_macros(const char __far *m)
{
    static char nm[32];
    short na, k;
    POINT pt;
    GuiGetCursorPos(&pt);
    while (*m) {
        while (*m == ' ' || *m == ':' || *m == ';')
            m++;
        if (!*m)
            break;
        k = 0;
        while (*m && *m != '(' && *m != ':' && *m != ';' && *m != ' ') {
            if (k < 31) nm[k++] = *m;
            m++;
        }
        nm[k] = 0;
        m = parse_args(m, &na);
        if (nm[0])
            macro1(nm, na, &pt);
    }
}

/* ---- Suchen, Bisher --------------------------------------------------------------- */
#define DS_KW   11
#ifndef DM_SETDEFID
#define DM_SETDEFID (WM_USER + 1)
#endif
#define DS_EDIT 10
#define DS_SHOW 12
#define DS_TOP  13
#define DS_GO   14
static BYTE dlgbuf[1024];
static DWORD sel_off;
static char search_init[160];

/* Listenfelder fassen 500 Eintraege, Word/Excel haben bis 4000 Stichwoerter:
   die Liste zeigt ein Fenster um die Fundstelle und wird beim Tippen und
   am Rand nachgeladen */
#define KWWIN 440
#ifndef LB_FINDSTRINGEXACT
#define LB_FINDSTRINGEXACT (WM_USER + 35)
#endif
static WORD kw_n;
static BYTE kw_more, kw_start;
static char kw_first[80];

static int kw_add(const char __far *key, HW cnt, DWORD data, void *arg)
{
    HWND lb = *(HWND *)arg;
    short i;
    (void)cnt;
    if (kw_n >= KWWIN) {
        kw_more = 1;
        return 1;
    }
    fcopy(line, key, sizeof(line));
    if (!kw_n)
        kw_start = !kw_first[0] || same(line, kw_first);
    if (!kw_first[0])
        scopy(kw_first, line, sizeof(kw_first));
    i = (short)GuiSendMessageStr(lb, LB_ADDSTRING, 0, line);
    if (i >= 0) {
        GuiSendMessage(lb, LB_SETITEMDATA, i, data);
        kw_n++;
    }
    return 0;
}

/* Liste neu fuellen: ab Anfang (key 0) oder um key herum */
static void kw_fill(HWND lb, const char *key)
{
    GuiSendMessage(lb, LB_RESETCONTENT, 0, 0);
    kw_n = 0;
    kw_more = 0;
    if (key)
        hlp_kw_enum_at(key, 2, kw_add, &lb);
    else
        hlp_kw_enum(kw_add, &lb);
}

/* Eintrag zu key waehlen, Fenster bei Bedarf verschieben */
static short kw_seek(HWND lb, const char *key, int exact)
{
    short i = (short)GuiSendMessageStr(lb, exact ? LB_FINDSTRINGEXACT : LB_FINDSTRING,
                                       0xFFFF, key);
    if (i < 0 || (i < 20 && !kw_start) || (kw_more && i > (short)kw_n - 20)) {
        kw_fill(lb, key);
        i = (short)GuiSendMessageStr(lb, exact ? LB_FINDSTRINGEXACT : LB_FINDSTRING,
                                     0xFFFF, key);
    }
    return i;
}

static void ds_topics(HWND h)
{
    short i = (short)GuiSendDlgItemMessage(h, DS_KW, LB_GETCURSEL, 0, 0), k;
    HWND lb = GuiGetDlgItem(h, DS_TOP);
    DWORD data, off;
    WORD cnt;
    GuiSendMessage(lb, LB_RESETCONTENT, 0, 0);
    if (i < 0)
        return;
    GuiSendMessageBuf(GuiGetDlgItem(h, DS_KW), LB_GETTEXT, i, line, sizeof(line), 1);
    cnt = hlp_kw_find(line, 0, &data);
    if (!cnt)
        return;
    for (k = 0; k < (short)cnt && k < 200; k++) {
        short j;
        off = hlp_kw_topic(data, k);
        hlp_title(off, tmp, 100);
        if (!tmp[0]) scopy(tmp, "(ohne Titel)", sizeof(tmp));
        j = (short)GuiSendMessageStr(lb, LB_ADDSTRING, 0, tmp);
        if (j >= 0)
            GuiSendMessage(lb, LB_SETITEMDATA, j, off);
    }
    GuiSendMessage(lb, LB_SETCURSEL, 0, 0);
    GuiEnableWindow(GuiGetDlgItem(h, DS_GO), cnt > 0);
}

static long d_search(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_INITDIALOG) {
        HWND lb = GuiGetDlgItem(h, DS_KW);
        GuiSetCursor(GuiLoadCursor(IDC_WAIT));
        kw_first[0] = 0;
        kw_fill(lb, 0);
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        GuiSetDlgItemText(h, DS_EDIT, search_init);
        GuiEnableWindow(GuiGetDlgItem(h, DS_GO), 0);
        if (search_init[0]) {
            short i = kw_seek(lb, search_init, 0);
            GuiSendMessage(lb, LB_SETCURSEL, i >= 0 ? i : 0, 0);
            if (i >= 0) ds_topics(h);
        } else
            GuiSendMessage(lb, LB_SETCURSEL, 0, 0);
        return 1;
    }
    if (m == WM_COMMAND) {
        if (wp == DS_EDIT && HIWORD(lp) == EN_CHANGE) {
            short i;
            GuiGetDlgItemText(h, DS_EDIT, tmp, 100);
            GuiSendMessage(h, DM_SETDEFID, DS_SHOW, 0);
            if (!tmp[0])
                return 1;
            i = kw_seek(GuiGetDlgItem(h, DS_KW), tmp, 0);
            if (i >= 0) {
                GuiSendDlgItemMessage(h, DS_KW, LB_SETCURSEL, i, 0);
                GuiSendDlgItemMessage(h, DS_KW, LB_SETTOPINDEX, i, 0);
            }
            return 1;
        }
        if (wp == DS_KW && HIWORD(lp) == LBN_SELCHANGE) {   /* am Rand nachladen */
            HWND lb = GuiGetDlgItem(h, DS_KW);
            short i = (short)GuiSendMessage(lb, LB_GETCURSEL, 0, 0);
            GuiSendMessage(h, DM_SETDEFID, DS_SHOW, 0);
            if (i >= 0 && ((i < 3 && !kw_start) || (kw_more && i > (short)kw_n - 4))) {
                GuiSendMessageBuf(lb, LB_GETTEXT, i, tmp, 100, 1);
                i = kw_seek(lb, tmp, 1);
                if (i >= 0) {
                    GuiSendMessage(lb, LB_SETCURSEL, i, 0);
                    GuiSendMessage(lb, LB_SETTOPINDEX, i > 3 ? i - 3 : 0, 0);
                }
            }
            return 1;
        }
        if ((wp == DS_KW && HIWORD(lp) == LBN_DBLCLK) || wp == DS_SHOW) {
            ds_topics(h);
            if (GuiIsWindowEnabled(GuiGetDlgItem(h, DS_GO))) {  /* Eingabe: Gehe zu */
                GuiSendMessage(h, DM_SETDEFID, DS_GO, 0);
                GuiSetFocus(GuiGetDlgItem(h, DS_TOP));
            }
            return 1;
        }
        if (wp == IDOK) {                       /* Eingabe: je nach Fokus */
            HWND f = GuiGetFocus();
            if (f == GuiGetDlgItem(h, DS_TOP) || f == GuiGetDlgItem(h, DS_GO))
                wp = DS_GO;
            else {
                ds_topics(h);
                return 1;
            }
        }
        if ((wp == DS_TOP && HIWORD(lp) == LBN_DBLCLK) || wp == DS_GO) {
            short i = (short)GuiSendDlgItemMessage(h, DS_TOP, LB_GETCURSEL, 0, 0);
            if (i < 0)
                return 1;
            sel_off = GuiSendDlgItemMessage(h, DS_TOP, LB_GETITEMDATA, i, 0);
            GuiEndDialog(h, IDOK);
            return 1;
        }
        if (wp == IDCANCEL) {
            GuiEndDialog(h, IDCANCEL);
            return 1;
        }
    }
    return 0;
}

static void search_dlg(const char *key)
{
    struct dlgb d;
    if (!hlp.has_kw) {
        GuiMessageBox(hmain, "Diese Hilfedatei hat keine Stichw\xF6rter.", "Suchen",
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    scopy(search_init, key, sizeof(search_init));
    DlgBegin(&d, dlgbuf, sizeof(dlgbuf), WS_POPUP | WS_CAPTION | WS_SYSMENU, 30, 16, 250, 166,
             "Suchen");
    DlgItem(&d, 6, 4, 180, 18, 0xFFFF, SS_LEFT, "STATIC",
            "Geben Sie ein Wort ein, oder w\xE4hlen Sie eines aus der Liste.");
    DlgItem(&d, 6, 24, 180, 12, DS_EDIT, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, "EDIT", "");
    DlgItem(&d, 6, 38, 180, 56, DS_KW, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 192, 4, 52, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    DlgItem(&d, 192, 24, 52, 14, DS_SHOW, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Themen &anz.");
    DlgItem(&d, 6, 98, 180, 10, 0xFFFF, SS_LEFT, "STATIC", "&Themen:");
    DlgItem(&d, 6, 110, 180, 50, DS_TOP, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 192, 110, 52, 14, DS_GO, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Gehe zu");
    if (GuiDialogBox(dlgbuf, d.n, hmain, d_search, 0) == IDOK)
        show_off(sel_off, 1);
}

static short hist_sel;
static long d_hist(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < nhs; i++) {
            scopy(line, hs[i].title[0] ? hs[i].title : "(ohne Titel)", sizeof(line));
            if (!same_full(hs[i].file, cur_file)) {
                scat(line, "  (", sizeof(line));
                scat(line, base_name(hs[i].file), sizeof(line));
                scat(line, ")", sizeof(line));
            }
            GuiSendMessageStr(GuiGetDlgItem(h, DS_KW), LB_ADDSTRING, 0, line);
        }
        GuiSendDlgItemMessage(h, DS_KW, LB_SETCURSEL, nhs > 1 ? 1 : 0, 0);
        return 1;
    }
    if (m == WM_COMMAND && ((wp == DS_KW && HIWORD(lp) == LBN_DBLCLK) || wp == IDOK)) {
        hist_sel = (short)GuiSendDlgItemMessage(h, DS_KW, LB_GETCURSEL, 0, 0);
        GuiEndDialog(h, IDOK);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) {
        GuiEndDialog(h, IDCANCEL);
        return 1;
    }
    return 0;
}

static void hist_dlg(void)
{
    struct dlgb d;
    static struct hist e;
    if (!nhs)
        return;
    DlgBegin(&d, dlgbuf, sizeof(dlgbuf), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 30, 220, 140,
             "Bisher");
    DlgItem(&d, 6, 6, 208, 108, DS_KW, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 50, 120, 56, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Gehe zu");
    DlgItem(&d, 114, 120, 56, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(dlgbuf, d.n, hmain, d_hist, 0) != IDOK || hist_sel < 0 || hist_sel >= nhs)
        return;
    bcpy(&e, &hs[hist_sel], sizeof(e));
    push_back();
    if (open_file(e.file, 0))
        show_pos(e.tpos, HLP_NONE, 0, 0);
}

static void go_back(void)
{
    static struct back b;
    pop_close();
    if (!nbk)
        return;
    nbk--;
    bcpy(&b, &bk[nbk], sizeof(b));
    if (open_file(b.file, 0))
        show_pos(b.tpos, HLP_NONE, b.scroll, 0);
}

/* ---- Auftraege von WinHelp() ------------------------------------------------------ */
static void do_req(struct hlpreq *r)
{
    DWORD d;
    WORD n;
    pop_close();
    if (r->file[0] && !open_file(r->file, 0))
        return;
    if (!hlp_isopen()) {
        GuiPostMessage(hmain, WM_COMMAND, ID_OEFFNEN, 0);
        return;
    }
    switch (r->cmd) {
    case 1:                                     /* HELP_CONTEXT         */
        show_off(hlp_map(r->data), 1);
        break;
    case 5:                                     /* HELP_SETCONTENTS     */
        contents_off = hlp_map(r->data);
        if (cur_topic == HLP_NONE)
            show_contents(0);
        break;
    case 8: {                                   /* HELP_CONTEXTPOPUP    */
        POINT pt;
        if (cur_topic == HLP_NONE)
            show_contents(0);
        GuiGetCursorPos(&pt);
        popup(hlp_map(r->data), pt.x, pt.y);
        break;
    }
    case 4:                                     /* HELP_HELPONHELP      */
        GuiPostMessage(hmain, WM_COMMAND, ID_HHILFE, 0);
        break;
    case 0x101: case 0x105: case 0x201:         /* KEY, PARTIALKEY, MULTIKEY */
        if (cur_topic == HLP_NONE)
            show_contents(0);
        if (r->key[0] && (n = hlp_kw_find(r->key, r->cmd == 0x105, &d)) == 1)
            show_off(hlp_kw_topic(d, 0), 1);
        else
            search_dlg(r->key);
        break;
    case 0x102:                                 /* HELP_COMMAND         */
        if (cur_topic == HLP_NONE)
            show_contents(0);
        run_macros((const char __far *)r->key);
        break;
    default:                                    /* CONTENTS, INDEX, FORCEFILE */
        if (r->cmd != 9 || cur_topic == HLP_NONE)
            show_contents(r->cmd == 9 ? 0 : 1);
        break;
    }
}

static void get_reqs(void)
{
    static struct hlpreq r;
    while (GuiHelpReq(&r, sizeof(r))) {
        if (GuiIsIconic(hmain))
            GuiShowWindow(hmain, SW_RESTORE);
        GuiBringWindowToTop(hmain);
        do_req(&r);
    }
}

/* ---- Fenster --------------------------------------------------------------------- */
static void lay_bar(void)
{
    short i, x = 4;
    for (i = 0; i < NBTN; i++) {
        short w;
        if (!GuiIsWindowVisible(hbtn[i]))
            continue;
        w = (i == ID_PREV - ID_INHALT || i == ID_NEXT - ID_INHALT) ? 36 : 70;
        GuiMoveWindow(hbtn[i], x, 2, w, BARH - 4, 1);
        x += w + 2;
    }
}

static void key_nav(struct view *v, WORD vk)
{
    RECT r;
    short page;
    GuiGetClientRect(v->h, &r);
    page = r.bottom - 16;
    if (page < 16) page = 16;
    switch (vk) {
    case VK_UP: set_scroll(vw[V_TXT].scroll - 16); break;
    case VK_DOWN: set_scroll(vw[V_TXT].scroll + 16); break;
    case VK_PRIOR: set_scroll(vw[V_TXT].scroll - page); break;
    case VK_NEXT: set_scroll(vw[V_TXT].scroll + page); break;
    case VK_HOME: set_scroll(0); break;
    case VK_END: set_scroll(32000); break;
    case VK_TAB: {                              /* naechster Verweis    */
        struct view *t = &vw[V_TXT];
        short n = (short)t->nl;
        if (!n) break;
        if (GuiGetKeyState(VK_SHIFT) < 0)
            t->focus = t->focus <= 0 ? n - 1 : t->focus - 1;
        else
            t->focus = t->focus + 1 >= n ? 0 : t->focus + 1;
        {
            WORD i;
            for (i = 0; i < t->ni; i++) {
                struct item __far *it = ITEM(t, i);
                if (it->link == (WORD)t->focus) {
                    if (it->y < t->scroll || it->y > t->scroll + r.bottom - 20)
                        set_scroll(it->y - 8);
                    break;
                }
            }
        }
        GuiInvalidateRect(t->h, 0, 1);
        break;
    }
    case VK_RETURN:
        if (vw[V_TXT].focus >= 0 && vw[V_TXT].focus < (short)vw[V_TXT].nl) {
            struct view *t = &vw[V_TXT];
            POINT pt;
            WORD i;
            pt.x = 20;
            pt.y = 20;
            for (i = 0; i < t->ni; i++) {           /* unter dem Verweis  */
                struct item __far *it = ITEM(t, i);
                if (it->link == (WORD)t->focus) {
                    pt.x = it->x;
                    pt.y = it->y - t->scroll + ((it->fl & 3) ? (short)it->font : fc_hgt[fslot(it->font)]);
                    break;
                }
            }
            GuiClientToScreen(t->h, &pt);
            follow(t, t->focus, pt.x, pt.y);
        }
        break;
    }
}

static struct view *vof(HWND h)
{
    short i;
    for (i = 0; i < 3; i++)
        if (vw[i].h == h)
            return &vw[i];
    return &vw[V_TXT];
}

static HMENU hctx;                      /* rechte Taste                   */
static long viewproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct view *v = vof(h);
    PAINTSTRUCT ps;
    switch (m) {
    case WM_PAINT: {
        HDC dc = GuiBeginPaint(h, &ps);
        if (hlp_isopen())
            paint(v, dc, ps.rcPaint.top, ps.rcPaint.bottom);
        if (v == &vw[V_NS] && v->ni) {
            RECT r;
            GuiGetClientRect(h, &r);
            GuiMoveTo(dc, 0, r.bottom - 1);
            GuiLineTo(dc, r.right, r.bottom - 1);
        }
        if (v == &vw[V_POP]) {
            RECT r;
            GuiGetClientRect(h, &r);
            GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
        }
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        RECT r;
        short page;
        GuiGetClientRect(h, &r);
        page = r.bottom - 16;
        switch (wp) {
        case SB_LINEUP: set_scroll(v->scroll - 16); break;
        case SB_LINEDOWN: set_scroll(v->scroll + 16); break;
        case SB_PAGEUP: set_scroll(v->scroll - page); break;
        case SB_PAGEDOWN: set_scroll(v->scroll + page); break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: set_scroll((short)LOWORD(lp)); break;
        case SB_TOP: set_scroll(0); break;
        case SB_BOTTOM: set_scroll(32000); break;
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        short x = (short)LOWORD(lp), y = (short)HIWORD(lp), k;
        POINT pt;
        if (v == &vw[V_POP]) {
            RECT r;
            GuiGetClientRect(h, &r);
            k = (x >= 0 && y >= 0 && x < r.right && y < r.bottom) ? hit(v, x, y) : -1;
            if (k < 0)
                pop_close();
            else {
                pt.x = x; pt.y = y;
                GuiClientToScreen(h, &pt);
                follow(v, k, pt.x, pt.y);
            }
            return 0;
        }
        GuiSetFocus(vw[V_TXT].h);
        k = hit(v, x, y);
        if (k >= 0) {
            pt.x = x; pt.y = y + 8;
            GuiClientToScreen(h, &pt);
            follow(v, k, pt.x, pt.y);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (v == &vw[V_POP]) {
            pop_close();
            return 0;
        }
        key_nav(v, wp);
        return 0;
    case WM_CONTEXTMENU:
        if (v != &vw[V_POP]) {
            GuiEnableMenuItem(hctx, ID_ZURUECK, GuiIsWindowEnabled(hbtn[2]) ? MF_ENABLED : MF_GRAYED);
            GuiTrackPopupMenu(hctx, 2, LOWORD(lp), HIWORD(lp), hmain);
        }
        return 0;
    case WM_KILLFOCUS:
        if (v == &vw[V_POP])
            pop_close();
        break;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* ---- Kopieren: Text des Themas (beide Bereiche) in die Zwischenablage -------- */
static void copy_view(struct view *v, BYTE __far *o, WORD *n, WORD max)
{
    WORD i, k;
    short ly = -32000, lend = 0;
    for (i = 0; i < v->ni; i++) {
        struct item __far *it = ITEM(v, i);
        if (it->fl & 3)
            continue;
        if (*n && it->y != ly) {                /* neue Zeile          */
            if (*n + 2 < max) { o[(*n)++] = '\r'; o[(*n)++] = '\n'; }
        } else if (*n && it->x > lend + 1 && *n + 1 < max)
            o[(*n)++] = '\t';                  /* Tabulator-Luecke    */
        ly = it->y;
        lend = it->x + it->w;
        fcopy(line, TXT(v, it->txt), it->len + 1 < sizeof(line) ? it->len + 1 : sizeof(line));
        GuiAnsiToOem(line, tmp);                /* Ablage ist Codepage */
        for (k = 0; tmp[k] && *n + 1 < max; k++)
            o[(*n)++] = tmp[k];
    }
}

static void copy_topic(void)
{
    HS s;
    WORD n = 0;
    BYTE __far *o;
    if (cur_topic == HLP_NONE)
        return;
    s = DosAllocSeg(16384);
    if (FAPI_FAILED(s))
        return;
    o = FPB(s, 0);
    copy_view(&vw[V_NS], o, &n, 16000);
    if (n && n + 4 < 16000) { o[n++] = '\r'; o[n++] = '\n'; o[n++] = '\r'; o[n++] = '\n'; }
    copy_view(&vw[V_TXT], o, &n, 16000);
    if (n + 2 < 16000) { o[n++] = '\r'; o[n++] = '\n'; }
#ifdef FAPI32                           /* dort ein Zeiger            */
    DosClipPut(0, (char *)o, n);
#else
    DosClipPut(s, 0, n);
#endif
    DosFreeSeg(s);
}

/* ---- Drucken des Themas ----------------------------------------------------
   Das Thema wird fuer die Breite der Druckseite neu gesetzt (in Bildpunkten
   des Bildschirms), dann je Seite mit pdpi/dpi gestreckt ausgegeben: Schriften
   in Druckergroesse, Bilder ueber StretchDIBits. Umbruch vor der ersten
   Zeile, die nicht mehr ganz auf die Seite passt. */
static short pdpi, pmg, pmono;
#define NPF 8
static WORD pf_num[NPF];
static HFONT pf_h[NPF];
static BYTE pf_next;

static short psc(short v)                       /* Bildschirm -> Drucker */
{
    if (v <= 0)
        return 0;
    if (v > 10000)
        v = 10000;
    return (short)muldiv((unsigned)v, pdpi, dpi);
}

static HFONT pfont(HDC dc, WORD num)
{
    short i;
    LOGFONT lf;
    for (i = 0; i < NPF; i++)
        if (pf_h[i] && pf_num[i] == num)
            return pf_h[i];
    i = pf_next;
    pf_next = (BYTE)((pf_next + 1) % NPF);
    if (pf_h[i]) {
        GuiSelectObjectB(dc, GuiGetStockObject(SYSTEM_FONT));
        GuiDeleteObject(pf_h[i]);
    }
    font_lf(num, &lf, pdpi);
    pf_h[i] = GuiCreateFontIndirect(&lf);
    pf_num[i] = num;
    return pf_h[i];
}

static short it_h(struct item __far *it)        /* Hoehe am Bildschirm   */
{
    if (it->fl & 2)
        return 0;
    if (it->fl & 1)
        return (short)it->font;
    return fc_hgt[fslot(it->font)];
}

static void prt_pic(HDC dc, struct pic *pc, short x, short y)
{
    WORD per = 12000u / pc->stride, start = 0;
    BYTE __far *b = FPB(pc->sel, 0);
    DWORD __far *bh = (DWORD __far *)(b + 8);
    short pw = psc(pc->w);
    if (!per) per = 1;
    while (start < pc->h) {                     /* Baender, unten zuerst */
        WORD n = pc->h - start < per ? pc->h - start : per;
        short y0 = psc(pc->h - start - n), y1 = psc(pc->h - start);
        *bh = n;
        GuiStretchDIBits(dc, x, y + y0, pw, y1 - y0, 0, 0, pc->w, n,
                         b + pc->hdr + start * pc->stride, n * pc->stride, b, pc->hdr,
                         0x00CC0020UL);         /* SRCCOPY              */
        start += n;
    }
    *bh = pc->h;
}

/* Eintraege von v mit Versatz off, deren Oberkante in [pt, pb) liegt */
static void prt_view(HDC dc, struct view *v, short off, short pt, short pb)
{
    WORD i;
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < v->ni; i++) {
        struct item __far *it = ITEM(v, i);
        short y = it->y + off, py, px;
        if (y < pt || y >= pb || it->w <= 0 || (it->fl & 2))
            continue;
        py = pmg + psc(y - pt);
        px = pmg + psc(it->x);
        if (it->fl & 1) {
            struct pic *pc = pic_get(it->txt);
            if (pc)
                prt_pic(dc, pc, px, py);
            continue;
        }
        GuiSelectObjectB(dc, pfont(dc, it->font));
        if (pmono)
            GuiSetTextColor(dc, RGB(0, 0, 0));
        else {
            const struct hlpfont __far *f = hlp_font(it->font);
            GuiSetTextColor(dc, RGB(f->fg[0], f->fg[1], f->fg[2]));
        }
        fcopy(line, TXT(v, it->txt), it->len + 1 < sizeof(line) ? it->len + 1 : sizeof(line));
        GuiTextOut(dc, px, py, line, it->len);
    }
}

/* naechster Seitenanfang: Oberkante der ersten Zeile, die ueber pt+ph reicht */
static short prt_brk(struct view *v, short off, short pt, short nb)
{
    WORD i;
    for (i = 0; i < v->ni; i++) {
        struct item __far *it = ITEM(v, i);
        short y = it->y + off;
        if (y > pt && y < nb && y + it_h(it) > nb)
            nb = y;
    }
    return nb;
}

static void print_topic(void)
{
    HDC dc;
    short wpx, ph, pt, nb, nsh, total, i, err = 0;
    short sc = vw[V_TXT].scroll, fo = vw[V_TXT].focus;
    if (cur_topic == HLP_NONE)
        return;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    dc = GuiCreateDC(0, "", 0);
    if (!dc) {
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        GuiMessageBox(hmain, "Es ist kein Drucker eingerichtet.", "Thema drucken",
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    pdpi = GuiGetDeviceCaps(dc, 90);            /* LOGPIXELSY           */
    if (pdpi < 50) pdpi = 300;
    pmono = GuiGetDeviceCaps(dc, 24) <= 2;      /* NUMCOLORS            */
    pmg = pdpi / 2;                             /* Rand 1/2 Zoll        */
    wpx = (short)muldiv((unsigned)(GuiGetDeviceCaps(dc, 8) - 2 * pmg), dpi, pdpi);
    ph = (short)muldiv((unsigned)(GuiGetDeviceCaps(dc, 10) - 2 * pmg), dpi, pdpi);
    if (wpx < 100 || ph < 100) {
        GuiDeleteDC(dc);
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        return;
    }
    layout(&vw[V_NS], cur_topic, wpx, 1, HLP_NONE);
    layout(&vw[V_TXT], cur_topic, wpx, 2, HLP_NONE);
    nsh = vw[V_NS].height;
    total = vw[V_TXT].height;                   /* > 32767: uebergelaufen */
    total = total < 0 || total > 32000 - nsh ? 32000 : nsh + total;
    if (total <= 0) {                           /* leeres Thema          */
        GuiDeleteDC(dc);
        vw[V_TXT].height = 0;
        relayout();
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        return;
    }
    if (GuiStartDoc(dc, cur_title[0] ? cur_title : "Hilfe") <= 0)
        err = 1;
    for (pt = 0; !err && pt < total; pt = nb) {
        nb = pt > total - ph ? total : pt + ph;   /* kein Ueberlauf    */
        nb = prt_brk(&vw[V_NS], 0, pt, nb);
        nb = prt_brk(&vw[V_TXT], nsh, pt, nb);
        if (nb <= pt)
            nb = pt > total - ph ? total : pt + ph;
        if (GuiStartPage(dc) <= 0) {
            err = 1;
            break;
        }
        prt_view(dc, &vw[V_NS], 0, pt, nb);
        prt_view(dc, &vw[V_TXT], nsh, pt, nb);
        if (GuiEndPage(dc) <= 0)
            err = 1;
    }
    if (!err)
        GuiEndDoc(dc);
    GuiSelectObjectB(dc, GuiGetStockObject(SYSTEM_FONT));
    for (i = 0; i < NPF; i++)
        if (pf_h[i]) {
            GuiDeleteObject(pf_h[i]);
            pf_h[i] = 0;
        }
    GuiDeleteDC(dc);
    vw[V_TXT].scroll = 0;                       /* wieder fuers Fenster  */
    relayout();
    vw[V_TXT].focus = fo;
    set_scroll(sc);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (err)
        GuiMessageBox(hmain, "Das Thema lie\xDF sich nicht drucken.", "Thema drucken",
                      MB_OK | MB_ICONEXCLAMATION);
}

static void open_dlg(void)
{
    line[0] = 0;
    if (GuiFileDialog(hmain, 0, "Hilfedatei \xF6" "ffnen", FILTER, line, sizeof(cur_file)) &&
        line[0]) {
        static char f[128];
        scopy(f, line, sizeof(f));
        nbk = 0;
        if (open_file(f, 0))
            show_contents(0);
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_SIZE:
        if (vw[V_TXT].h) {
            lay_bar();
            relayout();
        }
        return 0;
    case WM_SETFOCUS:
        if (vw[V_TXT].h)
            GuiSetFocus(vw[V_TXT].h);
        return 0;
    case WM_HLPREQ:
        get_reqs();
        return 0;
    case WM_COMMAND:
        if (wp >= ID_INHALT && LOWORD(lp))
            GuiSetFocus(vw[V_TXT].h);           /* Knopf: Tasten blaettern */
        switch (wp) {
        case ID_OEFFNEN: open_dlg(); return 0;
        case ID_ENDE: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_KOPIEREN: copy_topic(); return 0;
        case ID_DRUCKEN: print_topic(); return 0;
        case ID_INHALT: if (hlp_isopen()) show_contents(1); return 0;
        case ID_SUCHEN: if (hlp_isopen()) search_dlg(""); return 0;
        case ID_ZURUECK: go_back(); return 0;
        case ID_BISHER: hist_dlg(); return 0;
        case ID_PREV:
            if (prev_off != HLP_NONE && prev_off != 0xFFFF) show_off(prev_off, 1);
            return 0;
        case ID_NEXT:
            if (next_off != HLP_NONE && next_off != 0xFFFF) show_off(next_off, 1);
            return 0;
        case ID_HHILFE:                         /* unsere eigene, F1      */
            if (hlp_isopen())
                push_back();
            GuiHelp(h, HLP_WINHELP);
            return 0;
        case ID_INFO:
            GuiMessageBox(h, "Hilfe - zeigt Hilfedateien von Windows 3.x (.HLP)\n\n"
                          "Teil der AT-DOS-Oberfl\xE4" "che.",
                          "Info", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (wp >= ID_BTN && wp < ID_BTN + NUBTN && wp - ID_BTN < nubtn) {
            static char mac[160];
            scopy(mac, ubtn_mac[wp - ID_BTN], sizeof(mac));
            run_macros((const char __far *)mac);
            return 0;
        }
        break;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* Buchstabe allein = Knopf (wie Windows 3.1: I, S, Z, B, <, >) */
static BOOL hotkey(WORD c)
{
    static char t[24];
    short i, k;
    if (c <= ' ' || c > 0xFF)
        return 0;
    for (i = 0; i < NBTN; i++) {
        if (!GuiIsWindowVisible(hbtn[i]) || !GuiIsWindowEnabled(hbtn[i]))
            continue;
        GuiGetWindowText(hbtn[i], t, sizeof(t));
        for (k = 0; t[k] && t[k] != '&'; k++)
            ;
        if (t[k] ? up(t[k + 1]) == up((char)c) : (t[0] == '<' || t[0] == '>') && t[0] == (char)c) {
            GuiPostMessage(hmain, WM_COMMAND, ID_INHALT + i, 0);
            return 1;
        }
    }
    return 0;
}

void main(void)
{
    HMENU mb, m1, m2, m4;
    MSG msg;
    static char args[FAPI_ARGLEN];
    static const char *const bt[NBTN] = { "&Inhalt", "&Suchen", "&Zur\xFC" "ck", "&Bisher",
                                          "<<", ">>", "", "", "", "", "", "" };
    static struct hlpreq rq;
    char *a;
    short i;
    BYTE have_req;
    if (!GuiInit("WINHELP")) {
        puts("WINHELP l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    wsel = DosAllocSeg(NFC * 256);
    for (i = 0; i < 3; i++) {
        vw[i].isel = DosAllocSeg((WORD)MAXI * IT_SIZE);
        vw[i].tsel = DosAllocSeg((WORD)MAXT);
        vw[i].lsel = DosAllocSeg((WORD)MAXL * LK_SIZE);
        if (FAPI_FAILED(vw[i].isel) || FAPI_FAILED(vw[i].tsel) || FAPI_FAILED(vw[i].lsel) ||
            FAPI_FAILED(wsel)) {
            GuiMessageBox(0, "Zu wenig Speicher f\xFCr die Hilfe.", "Hilfe", MB_OK | MB_ICONHAND);
            GuiTerm();
            DosExit(1);
        }
        v_clear(&vw[i]);
    }
    for (i = 0; i < NFC; i++)
        fc_num[i] = 0xFFFF;
    for (i = 0; i < NPIC; i++)
        pics[i].num = 0xFFFF;
    GuiRegisterClass("MS_WINHELP", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("HlpView", viewproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&" "ffnen...");
    GuiAppendMenu(m1, MF_STRING, ID_DRUCKEN, "Thema &drucken");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_KOPIEREN, "&Kopieren\tStrg+C");
    hctx = GuiCreatePopupMenu();
    GuiAppendMenu(hctx, MF_STRING, ID_ZURUECK, "&Zur\xFC" "ck");
    GuiAppendMenu(hctx, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hctx, MF_STRING, ID_KOPIEREN, "&Kopieren\tStrg+C");
    GuiAppendMenu(hctx, MF_STRING, ID_DRUCKEN, "Thema &drucken");
    m4 = GuiCreatePopupMenu();
    GuiAppendMenu(m4, MF_STRING, ID_HHILFE, "Hilfe &benutzen");
    GuiAppendMenu(m4, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m4, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, m4, "&Hilfe");
    hmain = GuiCreateWindow(0, "MS_WINHELP", "Hilfe", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 520, 420, 0, mb, 0);
    {
        HDC dc = GuiGetDC(hmain);
        dpi = GuiGetDeviceCaps(dc, 90);         /* LOGPIXELSY           */
        if (dpi < 48 || dpi > 200) dpi = 96;
        GuiReleaseDC(hmain, dc);
    }
    for (i = 0; i < NBTN; i++) {
        DWORD st = WS_CHILD | BS_PUSHBUTTON;
        if (i < 4) st |= WS_VISIBLE;
        hbtn[i] = GuiCreateWindow(0, "BUTTON", bt[i], st, 0, 0, 10, 10, hmain, ID_INHALT + i, 0);
    }
    vw[V_NS].h = GuiCreateWindow(0, "HlpView", "", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                 hmain, 1, 0);
    vw[V_TXT].h = GuiCreateWindow(0, "HlpView", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL,
                                  0, 0, 10, 10, hmain, 2, 0);
    vw[V_POP].h = GuiCreateWindow(0, "HlpView", "", WS_POPUP, 0, 0, 10, 10, hmain, 0, 0);
    lay_bar();
    relayout();
    update_buttons();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    have_req = 0;
    DosGetArgs(args);
    a = skip(args);
    if (*a) {                                   /* datei [-i n | -k wort] */
        static char f[FAPI_PATHLEN], opt[160];
        char *p = a;
        if (*a == '"')
            p = word(a, tmp, sizeof(tmp));
        else {                                  /* Name mit Leerzeichen  */
            for (i = 0; *p; p++) {
                if (*p == ' ' && (p[1] == '-' || p[1] == '/') &&
                    (up(p[2]) == 'I' || up(p[2]) == 'K'))
                    break;
                tmp[i++] = *p;
            }
            tmp[i] = 0;
        }
        GuiOemToAnsi(tmp, f);
        p = skip(p);
        for (i = 0; i < (short)sizeof(rq); i++)
            ((char *)&rq)[i] = 0;
        scopy(rq.file, f, sizeof(rq.file));
        rq.cmd = 3;
        if ((p[0] == '-' || p[0] == '/') && (up(p[1]) == 'I' || up(p[1]) == 'K')) {
            char o = up(p[1]);
            p = skip(p + 2);
            GuiOemToAnsi(p, opt);
            if (o == 'I') {
                rq.cmd = 1;
                rq.data = num_arg(opt);
            } else {
                rq.cmd = 0x101;
                scopy(rq.key, opt, sizeof(rq.key));
            }
        }
        do_req(&rq);
        have_req = 1;
    }
    if (GuiHelpReq(&rq, sizeof(rq))) {
        do_req(&rq);
        have_req = 1;
        get_reqs();
    }
    if (!have_req)
        open_dlg();
    GuiSetFocus(vw[V_TXT].h);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1) {
            GuiPostMessage(hmain, WM_COMMAND, ID_HHILFE, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_BACK) {
            go_back();
            continue;
        }
        if (msg.message == WM_KEYDOWN && (msg.wParam == 'C' || msg.wParam == 0x2D) &&
            (GuiGetKeyState(VK_CONTROL) & 0x8000)) {        /* Strg+C, Strg+Einfg */
            copy_topic();
            continue;
        }
        if (msg.message == WM_CHAR && hotkey(msg.wParam))
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    hlp_close();
    GuiTerm();
    DosExit(0);
}
