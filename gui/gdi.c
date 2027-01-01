/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - GDI-Kern fuer VGA 640x480x16 (docs/GUI-WIN16.md, Stufe 2).
 *
 * Gezeichnet wird in ein Schattenbild im Speicher (vier Ebenen wie die
 * Karte, je 80 Byte x 480 Zeilen = 38.400 Byte). gdi_flush bringt den
 * geaenderten Bereich ueber VioSetPlane/VioGetPhysBuf auf die Karte - so
 * braucht der GUI-Prozess keine Ports, Lesen fuer XOR geht ohne Latches,
 * und nach einem Sitzungswechsel ist das Bild sofort wieder da. Den
 * Mauszeiger zeichnet der Kernel.
 *
 * Farben: Palette wie die 16 Grundfarben von Windows (Nummern wie dort),
 * RGB-Werte gehen auf die naechste davon. Mit 256 Farben (VIO_SVGA8,
 * 640x480 ueber das 64-KB-Fenster; 5.6: ET4000 und Cirrus) ein Punkt je
 * Byte: 0-15 dieselben Grundfarben (feste Farbnummern im Code bleiben
 * gueltig), 16-231 ein 6x6x6-Wuerfel, 232-250 Graustufen, 251-254 die
 * Zusatzfarben von Windows (C0DCC0, A6CAF0, FFFBF0, A0A0A4), 255 Weiss
 * (UND-Masken: Weiss = alle Bits). Nach aussen gelten die Plaetze von
 * Windows 3.1 (pal.c pal_w2h/pal_h2w). Das Schattenbild liegt dann in acht
 * Segmenten zu 64 Zeilen. Schrift: 8x16 aus der Codepage-
 * Datei CP850.FNT (FreeDOS cpidos, GPL; \DOS\SYSTEM), Texte von Win16-
 * Programmen sind ANSI (1252) und werden auf 850 umgesetzt.
 *
 * 6.6: Mit 16 Farben zeichnet die GUI direkt in den Bildspeicher, wenn der
 * Kernel es erlaubt (VioDirect, fapi_abi.h): ohne Schattenbild, wie der
 * VGA-Treiber von Windows. Grundform: vor jedem Zugriff auf Ebene p stehen
 * Read Map und Map Mask auf p (plsel) - dann verhaelt sich der Bildspeicher
 * wie eine Ebene im Speicher, und die Ebenen-Routinen laufen unveraendert.
 * Den Zeiger zeichnet die GUI mit gesichertem Hintergrund (dcur_*).
 */
#include "gui.h"

static WORD pl[4];                      /* Schattenbild, Ebenen         */
static BYTE b8;                         /* 256 Farben (VIO_SVGA8)       */
static WORD rb_sel;                     /* Zeilenpuffer fast_row (4 x 84) */
#define NS8 150                         /* 1200 Zeilen zu je 8 */
static WORD __far s8[NS8];              /* ... Schattenbild, 2^s8sh Zeilen je Segment (fern) */
static BYTE s8sh = 6;                   /* ... log2 der Zeilen je Segment */
static WORD vpitch = 640;               /* Byte je Zeile auf der Karte  */
short scr_w = 640, scr_h = 480;
DWORD mulw(WORD a, WORD b);
#pragma aux mulw = "mul dx" parm [ax] [dx] value [dx ax];
static BYTE inv8[256], i16[256];        /* Gegenfarbe, naechste Grundfarbe */
/* High Color (6.6): 16 Bit je Punkt (RGB 5-6-5, VESA). Dann gilt auch b8
   (lineares Schattenbild), aber je Punkt zwei Byte (bpx) und Punktwerte
   sind Farben statt Nummern. Innen fuehrt gdi.c jeden Punktwert als PIX
   (Nummer bzw. 5-6-5); nach aussen (gfx_fill, dc_rawfill, ..., rgb2c)
   bleiben es Palettennummern, XC() rechnet sie um. */
typedef DWORD PIX;
/* True Color (6.6): 32 Bit je Punkt (x-R-G-B wie VESA), Punktwert 00RRGGBBh;
   gilt zusammen mit hc und b8, erkennbar an bpx == 4 (DGROUP ist voll) */
static BYTE hc;                         /* High Color                   */
static BYTE f555;                       /* ... im Format 5-5-5 (15 Bit) */
static BYTE bpx = 1;                    /* Byte je Punkt im Schatten    */
static WORD rowb = 640;                 /* Byte je Zeile im Schatten    */
static PIX FAR *pal565;                 /* Nummer -> Punktwert (rbx_sel) */
static PIX FAR *dmap16;                 /* DIB-Farbtabelle als Punktwerte */
static const BYTE FAR *dm16for;         /* ... fuer diese map (gdi_dibhdr) */
#define TC   (bpx == 4)                 /* True Color                   */
#define BPPV ((WORD)(TC ? 32 : hc ? 16 : b8 ? 8 : 4))   /* Bit je Punkt */
#define NPC  ((BYTE)(TC ? 32 : hc ? 16 : b8 ? 8 : 4))  /* Ebenen bzw. Bit einer Farb-Bitmap */
#define PWHITE ((PIX)(TC ? 0xFFFFFFUL : hc ? (f555 ? 0x7FFFu : 0xFFFFu) : 15))
/* Punkt x einer Zeile p mit np Bit (16 oder 32) lesen/schreiben */
#define DGET(np, p, x) ((np) == 32 ? ((DWORD FAR *)(p))[x] : (PIX)((WORD FAR *)(p))[x])
#define DPUT(np, p, x, v) ((np) == 32 ? (void)(((DWORD FAR *)(p))[x] = (v)) : \
                                        (void)(((WORD FAR *)(p))[x] = (WORD)(v)))
#define XC(c) ((PIX)(hc ? pal565[(BYTE)(c)] : (BYTE)(c)))
#define SR8(y) ((BYTE FAR *)MKFP(s8[(y) >> s8sh], (WORD)((y) & ((1 << s8sh) - 1)) * rowb))
static WORD phys;                       /* Bildspeicher (VioGetPhysBuf) */
static PIX FAR *rbs;                    /* Zeilen fuer StretchBlt/ROP,  */
static PIX FAR *rbd;                    /* je SCR_WMAX (rbx_sel)        */

/* 6.6: Direktzeichnen (VioDirect). Registerwerte merkt sich die GUI
   selbst; nach jedem Zurueckholen der Sitzung (gd.gen) gelten sie nicht
   mehr. vdef = Grundeinstellung (Schreibmodus 0, ohne Set/Reset, Maske
   FFh) steht, cpl = Ebene in Read Map/Map Mask */
static BYTE gdir, vdef;                 /* vdef 2: Fuellen (dfill), 3:   */
static WORD __far dfk;                  /* mode3, mit dieser Farbe (rop) */
static signed char cpl = -1;
static struct fapi_gdir gd;
static WORD ogen;
void vga_out(WORD port, WORD v);
#pragma aux vga_out = "out dx,ax" parm [dx] [ax];
#define GCW(i, v) vga_out(0x3CE, (WORD)(i) | ((WORD)(BYTE)(v) << 8))
#define SQW(i, v) vga_out(0x3C4, (WORD)(i) | ((WORD)(BYTE)(v) << 8))
static void plsel(BYTE p)
{
    if (vdef != 1) {
        GCW(1, 0);                      /* kein Set/Reset               */
        GCW(3, 0);                      /* ersetzen, nicht drehen       */
        GCW(5, 0);                      /* Schreib-/Lesemodus 0         */
        GCW(8, 0xFF);                   /* alle Bits                    */
        vdef = 1;
        cpl = -1;
    }
    if (cpl != (signed char)p) {
        cpl = p;
        GCW(4, p);                      /* Ebene p lesen ...            */
        SQW(2, 1 << p);                 /* ... und schreiben            */
    }
}
/* Schreibmodus 3 in Farbe c (Bits waehlen Farbe oder Latch); steht er
   schon so, bleibt es dabei (jede Glyphe eines Textes) */
static void mode3(BYTE c)
{
    if (vdef == 3 && dfk == c)
        return;
    GCW(3, 0);
    GCW(5, 3);
    GCW(0, c);
    GCW(8, 0xFF);
    SQW(2, 0x0F);
    vdef = 3;
    dfk = c;
    cpl = -1;
}
static short dx0 = 32767, dy0, dx1, dy1;   /* geaenderter Bereich       */
/* ... als Liste bis NDR Rechtecke (6.6, fuer die 2D-Einheit: eine von
   ihr gefuellte Flaeche soll nicht in der Huelle anderer Aenderungen
   doch wieder kopiert werden); ndr = DR_ALL: nur die Huelle gilt */
#define NDR 24                          /* 8 reichten Excel nicht: Gitterlinien */
#define DR_ALL 0xFF
static short __far drl[NDR * 4];
static BYTE __far ndr;
static WORD fsel;                       /* Schrift 8x16, 256 Zeichen    */

/* Zielflaeche aller Zeichenroutinen: der Bildschirm (Schattenbild) oder
   eine Bitmap im selben Ebenenformat (1 Ebene = einfarbig, 4 = 16 Farben),
   gesetzt von tgt() am Anfang jeder DC-Operation */
static BYTE FAR *tb[4];
static WORD tpitch = 80;
static short tw = 640, th = 480;
static BYTE tnp = 4, tscr = 1;
/* einfarbig wie Windows 3.1: weiss sind die Grundfarben 7 (Hellgrau),
   10, 11, 13, 14, 15 - jede Farbe ueber die naechste der 16 (R_GDI) */
#define MONO16(i) ((BYTE)((0xEC80u >> (i)) & 1))
static BYTE monob[256];                 /* Farbe -> Bit einfarbig (hell = 1) */

/* Windows-16: Nummer -> RGB (0x00BBGGRR wie COLORREF) */
DWORD vga_rgb[16] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL,
    0x800000UL, 0x800080UL, 0x808000UL, 0xC0C0C0UL,
    0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL,
    0xFF0000UL, 0xFF00FFUL, 0xFFFF00UL, 0xFFFFFFUL
};

/* ANSI 1252 -> CP850 (80h-FFh); 80h (Euro) auf D5h wie in CP858, das
   Bild dafuer setzt font_load ein. Umwandeln: ansi2oem (misc.c) */
const BYTE a2o[128] = {
    0xD5,0x3F,0x27,0x9F,0x22,0x2E,0xC5,0xCE,0x5E,0x25,0x53,0x3C,0x4F,0x3F,0x5A,0x3F,
    0x3F,0x60,0x27,0x22,0x22,0x07,0x2D,0x2D,0x7E,0x54,0x73,0x3E,0x6F,0x3F,0x7A,0x59,
    0xFF,0xAD,0xBD,0x9C,0xCF,0xBE,0xDD,0xF5,0xF9,0xB8,0xA6,0xAE,0xAA,0xF0,0xA9,0xEE,
    0xF8,0xF1,0xFD,0xFC,0xEF,0xE6,0xF4,0xFA,0xF7,0xFB,0xA7,0xAF,0xAC,0xAB,0xF3,0xA8,
    0xB7,0xB5,0xB6,0xC7,0x8E,0x8F,0x92,0x80,0xD4,0x90,0xD2,0xD3,0xDE,0xD6,0xD7,0xD8,
    0xD1,0xA5,0xE3,0xE0,0xE2,0xE5,0x99,0x9E,0x9D,0xEB,0xE9,0xEA,0x9A,0xED,0xE8,0xE1,
    0x85,0xA0,0x83,0xC6,0x84,0x86,0x91,0x87,0x8A,0x82,0x88,0x89,0x8D,0xA1,0x8C,0x8B,
    0xD0,0xA4,0x95,0xA2,0x93,0xE4,0x94,0xF6,0x9B,0x97,0xA3,0x96,0x81,0xEC,0xE7,0x98
};

/* Farbe einer Palettennummer (256 Farben: Aufbau siehe oben) */
static BYTE lv6(WORD k) { return (BYTE)(k * 51); }
static BYTE lvg(WORD k) { return (BYTE)((k + 1) * 255 / 20); }
/* Grundpalette; mit realisierter Palette (pal.c) gilt die Systempalette */
DWORD pal_rgb(BYTE i)
{
    return pal_live ? sysp[i] : pal_def(i);
}
static const DWORD __far xtra[4] = {
    0xC0DCC0UL, 0xF0CAA6UL, 0xF0FBFFUL, 0xA4A0A0UL
};
/* High/True Color: die Nummern 251-253 braucht dort niemand, sie stehen
   fuer die Farben des Schemas "Redmond" (Flaeche, Desktop, Titel),
   damit auch dc_rawfill/gfx_fill sie genau treffen (30.12.2026) */
#define C2K_FACE 0xC8D0D4UL
#define C2K_DESK 0xA56E3AUL             /* auch Vorgabe des Desktops    */
static const DWORD __far c2k[3] = { C2K_FACE, C2K_DESK, 0x6A240AUL };
DWORD pal_def(BYTE i)
{
    BYTE v;
    if (i < 16)
        return vga_rgb[i];
    if (i == 255)
        return 0xFFFFFFUL;
    if (hc && i >= 251 && i < 254)
        return c2k[i - 251];
    if (i >= 251)                       /* feste Zusatzfarben von Windows */
        return xtra[i - 251];
    if (i >= 232) {
        v = lvg(i - 232);
        return (DWORD)v | ((DWORD)v << 8) | ((DWORD)v << 16);
    }
    i -= 16;
    return (DWORD)lv6(i / 36) | ((DWORD)lv6((i / 6) % 6) << 8) | ((DWORD)lv6(i % 6) << 16);
}
/* Quadrate 0..255 (6.6): cdist ohne die drei 32-Bit-Multiplikationen
   (bei -2 je ein Aufruf von __I4M) */
static WORD __far sqt[256];
static BYTE __far sqt_ok;
static long cdist(DWORD a, DWORD b)
{
    int dr = (int)(a & 0xFF) - (int)(b & 0xFF);
    int dg = (int)((a >> 8) & 0xFF) - (int)((b >> 8) & 0xFF);
    int db = (int)((a >> 16) & 0xFF) - (int)((b >> 16) & 0xFF);
    if (dr < 0) dr = -dr;
    if (dg < 0) dg = -dg;
    if (db < 0) db = -db;
    return (long)sqt[dr] + sqt[dg] + sqt[db];
}

static BYTE rgb2c_calc(DWORD rgb);
/* zuletzt umgerechnete Farben (1024 Plaetze, fern; vorher 32 in
   DGROUP - spart dort 192 Byte; 256 reichten fuer Cinepak-Filme mit
   24 Bit nicht, 18.12.2026) */
#define RCN 1024
static DWORD __far rc_key[RCN];
static BYTE __far rc_val[RCN], __far rc_ok[RCN];
BYTE scr_mode(void) { return (BYTE)(b8 + hc * 2); }
BYTE rgb2c(DWORD rgb)
{
    WORD h, l = (WORD)rgb, b;
    rgb &= 0xFFFFFFUL;
    b = (WORD)(rgb >> 16);
    /* rgb ^ rgb >> 7 ^ rgb >> 13 ^ rgb >> 19 in Worten: 32 Bit zu
       schieben ist auf dem 286 eine Schleife je Bit */
    h = (l ^ (l >> 7) ^ (b << 9) ^ (l >> 13) ^ (b << 3) ^ (b >> 3)) & (RCN - 1);
    if (rc_ok[h] != (BYTE)(b8 + 1 + hc * 2) || rc_key[h] != rgb) {
        rc_key[h] = rgb;
        rc_val[h] = rgb2c_calc(rgb);
        rc_ok[h] = (BYTE)(b8 + 1 + hc * 2);
    }
    return rc_val[h];
}
/* letzte Farbtabelle und ihre Abbildung (fern: DGROUP ist voll); dh_gen
   zaehlt Aenderungen der Systempalette (gdi_dac) */
static BYTE __far dh_tab[1024], __far dh_map[256], __far dh_core;
static PIX __far dh_m16[256];
static WORD __far dh_n, __far dh_ok, __far dh_gen;
static int fmemdiff(const BYTE FAR *a, const BYTE FAR *b, WORD n)
{
    while (n--)
        if (*a++ != *b++)
            return 1;
    return 0;
}
/* Systempalette geaendert (pal.c): Farbspeicher verwerfen, DAC laden */
static BYTE dacb[256 * 3];
void gdi_dac(WORD f, WORD n)
{
    WORD i;
    for (i = 0; i < RCN; i++)
        rc_ok[i] = 0;
    dh_gen++;                           /* Abbildung der DIB-Farben neu  */
    for (i = 0; i < n; i++) {
        DWORD c = pal_rgb((BYTE)(f + i));
        dacb[i * 3] = (BYTE)((c & 0xFF) >> 2);
        dacb[i * 3 + 1] = (BYTE)(((c >> 8) & 0xFF) >> 2);
        dacb[i * 3 + 2] = (BYTE)(((c >> 16) & 0xFF) >> 2);
    }
    if (n && b8 && !hc)
        VioSetPal(f, n, dacb);
}

/* Naechste der 16 Farben wie der VGA-Treiber von Windows 3.1
   (GetNearestColor, Stifte, Text): keine Abstandsregel, sondern nach
   Helligkeit und Farbton gestuft - etwa (96,160,255) -> Weiss, aber
   (96,224,255) -> Tuerkis. Gemessen auf einem Gitter 0, 32, ..., 224, 255
   je Kanal (R_GDI GDI.Farbtab, 729 Werte, Nibble je Farbe, Index
   (r * 9 + g) * 9 + b); Zwischenwerte nehmen den naechsten Gitterpunkt */
static const BYTE __far ntab[365] = {
    0x00, 0x40, 0x44, 0xCC, 0x0C, 0x00, 0x44, 0xC4, 0xCC, 0x00, 0x60, 0x44, 0xCC, 0x2C, 0x62, 0x66,
    0xC6, 0xCC, 0x22, 0x62, 0x66, 0xEE, 0x2E, 0x22, 0x66, 0xE6, 0xEE, 0xAA, 0xAA, 0xEE, 0xEE, 0xAE,
    0xAA, 0xEA, 0xEE, 0xEE, 0xAA, 0xAA, 0xEE, 0xEE, 0x0E, 0x00, 0x44, 0xC4, 0xCC, 0x00, 0x40, 0x44,
    0xCC, 0x0C, 0x00, 0x44, 0xC4, 0xCC, 0x22, 0x62, 0x46, 0xCC, 0x2C, 0x22, 0x66, 0xE6, 0xCC, 0x22,
    0x22, 0x66, 0xEE, 0xAE, 0xAA, 0xEA, 0xEE, 0xEE, 0xAA, 0xAA, 0xEA, 0xEE, 0xAE, 0xAA, 0xAA, 0xEE,
    0xEE, 0x00, 0x50, 0x44, 0xCC, 0x0C, 0x00, 0x44, 0xC4, 0xCC, 0x00, 0x80, 0x44, 0xCC, 0x3C, 0x82,
    0x88, 0xC4, 0xCC, 0x22, 0x82, 0x88, 0xCC, 0x2C, 0x22, 0x82, 0xE6, 0xEE, 0xAA, 0xAA, 0xEA, 0xEE,
    0xAE, 0xAA, 0xAA, 0xEE, 0xEE, 0xAA, 0xAA, 0xEA, 0xEE, 0x1E, 0x51, 0x55, 0xC5, 0xCC, 0x11, 0x51,
    0x45, 0xCC, 0x3C, 0x81, 0x88, 0xC4, 0xCC, 0x33, 0x88, 0x88, 0xCC, 0x3C, 0x83, 0x88, 0x78, 0xCC,
    0x23, 0x82, 0x88, 0xF7, 0xAF, 0xAA, 0x7A, 0x77, 0xFF, 0xAA, 0xAA, 0xFA, 0xEF, 0xAE, 0xAA, 0xAA,
    0xFF, 0xEE, 0x11, 0x51, 0x55, 0xDD, 0x1D, 0x11, 0x55, 0xD5, 0xCC, 0x11, 0x81, 0x88, 0xCC, 0x3C,
    0x83, 0x88, 0x78, 0xCC, 0x33, 0x88, 0x88, 0xF7, 0x3F, 0x83, 0x88, 0x78, 0xFF, 0xBB, 0x7A, 0x77,
    0xF7, 0xBF, 0xAA, 0xFA, 0xFF, 0xFF, 0xAB, 0xAA, 0xFF, 0xFF, 0x1F, 0x11, 0x55, 0xD5, 0xDD, 0x11,
    0x11, 0x55, 0xDD, 0x1D, 0x11, 0x81, 0xD5, 0xDD, 0x13, 0x81, 0x88, 0xF7, 0x3F, 0x83, 0x88, 0x78,
    0xFF, 0x33, 0x83, 0x88, 0xF7, 0xBF, 0xBB, 0x77, 0x77, 0xFF, 0xBB, 0xFB, 0xFF, 0xFF, 0xBF, 0xBB,
    0xFF, 0xFF, 0xFF, 0x99, 0x99, 0xDD, 0xDD, 0x9D, 0x99, 0xD9, 0xDD, 0xDD, 0x99, 0x99, 0xD9, 0xDD,
    0x9D, 0x99, 0x79, 0x77, 0xFF, 0xBB, 0x79, 0x77, 0xF7, 0xBF, 0xBB, 0x77, 0x77, 0xFF, 0xBB, 0x7B,
    0x77, 0xF7, 0xBF, 0xBB, 0xFF, 0xFF, 0xFF, 0xBB, 0xFB, 0xFF, 0xFF, 0x9F, 0x99, 0xD9, 0xDD, 0xDD,
    0x99, 0x99, 0xD9, 0xDD, 0x9D, 0x99, 0x99, 0xDD, 0xDD, 0x99, 0x99, 0xF9, 0xDF, 0xBD, 0x99, 0xF9,
    0xFF, 0xFF, 0xBB, 0xFB, 0xFF, 0xFF, 0xBF, 0xBB, 0xFF, 0xFF, 0xFF, 0xBB, 0xBB, 0xFF, 0xFF, 0xBF,
    0xBB, 0xFB, 0xFF, 0xFF, 0x99, 0x99, 0xDD, 0xDD, 0x9D, 0x99, 0x99, 0xDD, 0xDD, 0x99, 0x99, 0xD9,
    0xDD, 0x9D, 0x99, 0x99, 0xFF, 0xDD, 0x9B, 0x99, 0xFF, 0xFF, 0xBF, 0xBB, 0xFF, 0xFF, 0xFF, 0xBB,
    0xFB, 0xFF, 0xFF, 0xBF, 0xBB, 0xFB, 0xFF, 0xFF, 0xBB, 0xBB, 0xFF, 0xFF, 0x0F,
};
static BYTE rgb2c_calc(DWORD rgb)
{
    int i, best = 0;
    long bd = 0x7FFFFFFFL;
    if (b8 && pal_live)                 /* realisierte Palette (pal.c)  */
        return pal_near(rgb);
    if (!sqt_ok) {
        for (i = 0; i < 256; i++)
            sqt[i] = (WORD)i * (WORD)i;
        sqt_ok = 1;
    }
    for (i = 0; i < 16; i++)            /* Grundfarbe genau: ohne die      */
        if (vga_rgb[i] == rgb)          /* 32-Bit-Multiplikationen         */
            return (BYTE)i;
    if (!b8 && rgb == C2K_FACE)         /* sonst Weiss: Knoepfe unsichtbar */
        return 7;
    if (!b8 && rgb == C2K_DESK)         /* glatt Tuerkis statt Dunkelblau */
        return 6;                       /* (Raster waere unruhig, langsam) */
    for (i = 0; i < 3 && b8 && hc; i++)
        if (c2k[i] == rgb)
            return (BYTE)(251 + i);
    if (b8) {                           /* Grundfarbe, Wuerfel, Grau    */
        WORD r = (WORD)(rgb & 0xFF), g = (WORD)((rgb >> 8) & 0xFF), b = (WORD)(rgb >> 16);
        WORD k = (WORD)(r + g + b) / 3, gi = (k * 20 + 127) / 255;
        BYTE c;
        long d;
        for (i = 0; i < 16; i++) {
            d = cdist(rgb, vga_rgb[i]);
            if (d < bd) { bd = d; best = i; }
        }
        if (!bd)
            return (BYTE)best;
        c = (BYTE)(16 + ((r + 25) / 51) * 36 + ((g + 25) / 51) * 6 + (b + 25) / 51);
        d = cdist(rgb, pal_rgb(c));
        if (d < bd) { bd = d; best = c; }
        if (gi >= 1 && gi <= 19) {
            c = (BYTE)(232 + gi - 1);
            d = cdist(rgb, pal_rgb(c));
            if (d < bd) { bd = d; best = c; }
        }
        for (i = 0; i < 4 && !hc; i++) {    /* Zusatzfarben von Windows,   */
            d = cdist(rgb, xtra[i]);        /* sonst wird Creme zu Weiss   */
            if (d < bd) { bd = d; best = 251 + i; }
        }
        return (BYTE)best;
    }
    i = ((WORD)(BYTE)rgb + 16) >> 5;
    i = i * 9 + (((WORD)(BYTE)(rgb >> 8) + 16) >> 5);
    i = i * 9 + (((WORD)(BYTE)(rgb >> 16) + 16) >> 5);
    return (BYTE)((ntab[i >> 1] >> ((i & 1) << 2)) & 15);
}

/* Punktwerte: RGB -> Punkt, Punkt -> RGB, Punkt -> einfarbig (hell = 1) */
static PIX to565(DWORD rgb)            /* bzw. 5-5-5 (f555), 8-8-8 (TC) */
{
    if (TC)
        return ((rgb & 0xFF) << 16) | (rgb & 0xFF00UL) | ((rgb >> 16) & 0xFF);
    if (f555)
        return (PIX)(((WORD)(rgb & 0xF8) << 7) | ((WORD)((rgb >> 8) & 0xF8) << 2) |
                     (WORD)((rgb >> 19) & 0x1F));
    return (PIX)(((WORD)(rgb & 0xF8) << 8) | ((WORD)((rgb >> 8) & 0xFC) << 3) |
                 (WORD)((rgb >> 19) & 0x1F));
}
static long dc_palrgb(HDC h, WORD k);
static int dc_palj(HDC h);
static WORD dc_palcnt(HDC h);
WORD API GetNearestPaletteIndex(WORD hp, DWORD c);
/* PALETTEINDEX(k): Eintrag k der Palette des DC (pal_cur, tgt) - mit
   realisierter Palette ihr Platz in der Systempalette */
#define PB_MONO 0x40000000UL           /* Musterpinsel, s. CreatePatternBrush */
static PIX rp(DWORD rgb)
{
    if (!(BYTE)(rgb >> 24))                     /* einfache Farbe: meist     */
        return hc ? to565(rgb) : rgb2c(rgb);
    if ((BYTE)(rgb >> 24) == 0x40)              /* einfarbiges Muster (bfill) */
        rgb = 0x808080UL;
    if ((BYTE)(rgb >> 24) == 0xFF && b8 && !hc) /* Platz der Systempalette */
        return (PIX)pal_w2h((BYTE)rgb);         /* (Monopoly: -1 = Weiss)  */
    if ((BYTE)(rgb >> 24) == 2 && b8 && !hc) {  /* PALETTERGB: naechster  */
        int j = dc_palj(pal_cur);               /* Eintrag der Palette   */
        WORD s = j >= 0 ? pal_map((WORD)j, GetNearestPaletteIndex(
                     (WORD)(0x5800u + (j << 2)), rgb & 0xFFFFFFUL)) : 0xFFFF;
        if (s < 256)                            /* (R_PAL8 SetPixel)     */
            return (PIX)s;
    }
    if ((BYTE)(rgb >> 24) == 1) {
        int j = dc_palj(pal_cur);
        WORD s;
        long c;
        if (j >= 0 && ((WORD)rgb & 0xFF) >= dc_palcnt(pal_cur))
            rgb &= 0xFFFFFF00UL;        /* hinter dem Ende: Eintrag 0   */
        s = j >= 0 && b8 && !hc ? pal_map((WORD)j, (WORD)rgb & 0xFF) : 0xFFFF;
        if (s < 256)
            return (PIX)s;
        c = dc_palrgb(pal_cur, (WORD)rgb & 0xFF);
        if (c < 0)                      /* hinter dem Ende: Eintrag 0   */
            c = dc_palrgb(pal_cur, 0);  /* (Windows 3.1, R_PAL Index99)  */
        rgb = c >= 0 ? (DWORD)c : 0;
    }
    return hc ? to565(rgb) : rgb2c(rgb);
}
static DWORD px_rgb16(PIX c)
{
    WORD r, g, b;
    if (TC)
        return ((c & 0xFF) << 16) | (c & 0xFF00UL) | ((c >> 16) & 0xFF);
    if (f555) {
        r = (c >> 10) & 31; g = (c >> 5) & 31; b = c & 31;
        g = (g << 3) | (g >> 2);
    } else {
        r = (c >> 11) & 31; g = (c >> 5) & 63; b = c & 31;
        g = (g << 2) | (g >> 4);
    }
    r = (r << 3) | (r >> 2); b = (b << 3) | (b >> 2);
    return (DWORD)r | ((DWORD)g << 8) | ((DWORD)b << 16);
}
static DWORD px_rgb(PIX c)
{
    return hc ? px_rgb16(c) : pal_rgb((BYTE)c);
}
static BYTE pmono(PIX c)
{
    DWORD v;
    if (!hc)
        return monob[(BYTE)c];
    v = px_rgb16(c);
    return MONO16(rgb2c(v));
}
/* Punktwert aus einem anderen Format (alte Bitmap nach Moduswechsel) */
static PIX px_conv(PIX v, BYTE from, BYTE to)
{
    DWORD c;
    if (from >= 16 && to >= 16 && from != to) {     /* 16 <-> 32 Bit    */
        if (from == 32)
            c = ((v & 0xFF) << 16) | (v & 0xFF00UL) | ((v >> 16) & 0xFF);
        else {
            WORD r = (WORD)(v >> 11) & 31, g = (WORD)(v >> 5) & 63, b = (WORD)v & 31;
            c = (DWORD)((r << 3) | (r >> 2)) | ((DWORD)((g << 2) | (g >> 4)) << 8) |
                ((DWORD)((b << 3) | (b >> 2)) << 16);
        }
        return to565(c);
    }
    if (from >= 16 && to < 16) {
        v = rgb2c(px_rgb16(v));
        return to == 4 && v > 15 ? i16[(BYTE)v] : v;
    }
    if (from < 16 && to >= 16)
        return pal565[(BYTE)v];
    return v;
}

#include "acq.h"
#include "gdr.h"
/* Die Karte zeichnet selbst (acq.c): massgeblich ist ihr Bild, das
   Schattenbild nur ein Arbeitsblatt. Was die CPU zeichnet, holt sie sich
   mit cpu_on in den Schatten (gueltig ist dort nur das Rechteck vx0..vy1),
   gdi_dirty bringt es zurueck. cwin: die CPU ist gerade dran.
   Speicher belegen nur benutzte Seiten: s8a..s8b sind die Segmente seit
   dem letzten s8_idle, nach 3 s Ruhe gehen sie zurueck (SEG_FRESH). */
#define ACQ (tscr && acq_on && !cwin)
static BYTE cwin;
static BYTE __far s8a = 0xFF, __far s8b;
static WORD __far s8_t;
static short __far svrows;              /* Zeilen hinter dem Bild (Karte) */
static short vx0, vy0, vx1, vy1;
static BYTE iqn;                        /* gesammeltes Umkehren, iq_run  */
static void iq_run(void);
static void s8_idle(void);
static void cpu_on(short x0, short y0, short x1, short y1, BYTE rd);
#define cpu_off() (cwin = 0)
static void card_on(short x0, short y0, short x1, short y1);
static void acq_rect(short x0, short y0, short x1, short y1, PIX c, BYTE rop);
static short ax0 = 32767, ay0, ax1, ay1;   /* 2D-Einheit (acc_fill) */
/* CS_SAVEBITS (user.c sb_*): solange ein Hintergrund gesichert ist,
   Ausgabe auf den Bildschirm je DC als umfassendes Rechteck sammeln -
   wie die Grenzen (Bounds) von Windows 3.1: zeichnet ein Fenster darunter
   in den Bereich, verwirft user.c die Sicherung (R_MSG Expose.sb) */
BYTE gdi_sbon;
HDC gdi_sbdc;
RECT gdi_sbr;
void sb_chk(HDC dc, const RECT FAR *r);
static void sb_out(short x0, short y0, short x1, short y1)
{
    if (pal_cur != gdi_sbdc) {
        if (gdi_sbdc)
            sb_chk(gdi_sbdc, &gdi_sbr);
        if (!gdi_sbon)                  /* sb_chk hat verworfen         */
            return;
        gdi_sbdc = pal_cur;
        gdi_sbr.left = x0; gdi_sbr.top = y0; gdi_sbr.right = x1; gdi_sbr.bottom = y1;
        return;
    }
    if (x0 < gdi_sbr.left) gdi_sbr.left = x0;
    if (y0 < gdi_sbr.top) gdi_sbr.top = y0;
    if (x1 > gdi_sbr.right) gdi_sbr.right = x1;
    if (y1 > gdi_sbr.bottom) gdi_sbr.bottom = y1;
}
void gdi_dirty(short x0, short y0, short x1, short y1)
{
    if (!tscr)
        return;
    if (gdi_sbon)
        sb_out(x0, y0, x1, y1);
    if (ax0 <= x0 && ay0 <= y0 && ax1 >= x1 && ay1 >= y1) {
        ax0 = 32767;                    /* von der 2D-Einheit gefuellt   */
        return;
    }
    ax0 = 32767;
    if (gdir) {                         /* steht schon auf der Karte    */
        gd.busy = 0;
        return;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1)
        return;
#ifdef ACQDBG                           /* Bereich nie hergerichtet: Fehler */
    if (acq_on && !(x0 >= vx0 && x1 <= vx1 && y0 >= vy0 && y1 <= vy1)) {
        acc_run = 1;
        acq_fill(x0, y0, x1 - x0, y1 - y0, XC(13), 0);
        return;
    }
#endif
    if (dx0 > dx1) {                    /* leer                         */
        dx0 = x0; dy0 = y0; dx1 = x1; dy1 = y1;
        drl[0] = x0; drl[1] = y0; drl[2] = x1; drl[3] = y1;
        ndr = 1;
        return;
    }
    if (ndr != DR_ALL) {
        /* zusammenlegen, wo die Huelle wenig mehr kostet als beide
           einzeln (sonst ergaeben die vier Rahmenkanten eines Fensters
           wieder das ganze Fenster); volle Liste: wo es am wenigsten
           kostet */
        static short last;              /* zuletzt getroffen: meist wieder */
        short FAR *r, i, bi = -1;
        DWORD an, best = 0xFFFFFFFFUL;
        if (last < ndr) {
            r = drl + last * 4;
            if (x0 >= r[0] && y0 >= r[1] && x1 <= r[2] && y1 <= r[3])
                return;
        }
        for (r = drl, i = 0; i < ndr; i++, r += 4)      /* steht schon drin */
            if (x0 >= r[0] && y0 >= r[1] && x1 <= r[2] && y1 <= r[3]) {
                last = i;
                return;
            }
        r = drl;
        an = mulw(x1 - x0, y1 - y0);
        for (i = 0; i < ndr; i++, r += 4) {
            DWORD ar = mulw(r[2] - r[0], r[3] - r[1]);
            DWORD au = mulw((x1 > r[2] ? x1 : r[2]) - (x0 < r[0] ? x0 : r[0]),
                            (y1 > r[3] ? y1 : r[3]) - (y0 < r[1] ? y0 : r[1]));
            DWORD g = au > ar + an ? au - ar - an : 0;
            if (g < best) {
                best = g; bi = i;
                if (!g)                 /* besser geht es nicht          */
                    break;
            }
        }
        if (bi >= 0 && (best <= 2048 || ndr >= NDR)) {
            last = bi;
            r = drl + bi * 4;
            if (x0 < r[0]) r[0] = x0;
            if (y0 < r[1]) r[1] = y0;
            if (x1 > r[2]) r[2] = x1;
            if (y1 > r[3]) r[3] = y1;
        } else {
            r = drl + ndr * 4;
            r[0] = x0; r[1] = y0; r[2] = x1; r[3] = y1;
            ndr++;
        }
    }
    if (x0 < dx0) dx0 = x0;
    if (y0 < dy0) dy0 = y0;
    if (x1 > dx1) dx1 = x1;
    if (y1 > dy1) dy1 = y1;
}

/* Geaendert ist nur, was der Text bedeckt (x0..y1), im Clip-Rechteck -
   nicht das ganze Clip-Rechteck (sonst kopiert die Oberflaeche bei jeder
   Beschriftung das ganze Fenster, auch was die 2D-Einheit gefuellt hat) */
static void dirty_in(short cl, short ct, short cr, short cb,
                     short x0, short y0, short x1, short y1)
{
    gdi_dirty(x0 > cl ? x0 : cl, y0 > ct ? y0 : ct, x1 < cr ? x1 : cr, y1 < cb ? y1 : cb);
}

/* Mauszeiger: Form bis 32x32 mit Hotspot (gdi_setshape, Zeigerformen in
   user.c), vom GUI-Prozess selbst gezeichnet - auf die Karte nach dem
   Schattenbild, beim Bewegen oder Neuzeichnen kommt der Bereich aus dem
   Schatten zurueck. Ohne Puffersegment nur der eingebaute Pfeil. */
static const WORD cur_and[16] = {
    0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
    0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC7F
};
static const WORD cur_xor[16] = {
    0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
    0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000
};
static void cu_hit(short x0, short y0, short x1, short y1);
static void blitpx(short y0, short y1, short x0, short x1);
static short cux = -1, cuy, cnx, cny;   /* gezeichnet (Ecke) / Maus      */
static short cpx, cpy;                  /* Mausstelle beim Zeichnen      */
static BYTE cun, cur_new;               /* Zeilen gezeichnet, neue Form  */
static BYTE cur_on;
static BYTE crm[5], crv[5];             /* Masken einer Zeile (cur_row)  */

/* Puffer hinter den Symbolen: Form (Hotspot, Zeilen, je Zeile 4 Byte
   UND- und XOR-Maske, links = hoechstes Bit) und gesicherter Hintergrund
   beim Direktzeichnen (5 Byte x 32 Zeilen je Ebene) */
#define IC_OFF (4 * 84 + 4 * 48)
#define IC_ROWS 32
#define IC_BUF(k, r) ((BYTE FAR *)MKFP(rb_sel, IC_OFF + ((k) * IC_ROWS + (r)) * 12))
#define CS_OFF (IC_OFF + 5 * IC_ROWS * 12)
#define CS_W(i) (((short FAR *)MKFP(rb_sel, CS_OFF))[i])    /* -, hx, hy, Zeilen */
#define CS_AND(r) ((BYTE FAR *)MKFP(rb_sel, CS_OFF + 8 + (r) * 4))
#define CS_XOR(r) ((BYTE FAR *)MKFP(rb_sel, CS_OFF + 136 + (r) * 4))
#define CUS(p, i) (((BYTE FAR *)MKFP(rb_sel, CS_OFF + 264))[(p) * 160 + (i)])
#define CS_SIZE (264 + 4 * 160)
#define W78_OFF (CS_OFF + CS_SIZE)      /* fast_row78: Zielebenen 4 x 84 */

static short cs_hx(void) { return rb_sel ? CS_W(1) : 0; }
static short cs_hy(void) { return rb_sel ? CS_W(2) : 0; }
static short cs_h(void) { return rb_sel ? CS_W(3) : 16; }
static DWORD cs_row(const BYTE FAR *p)
{
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((WORD)p[2] << 8) | p[3];
}
/* Zeile r als 32 Bit: cs_a = deckend (UND-Maske 0), Rueckgabe XOR
   (Ergebnisse statisch: SS ist nicht DS) */
static DWORD cs_a;
static short co_lx, co_ty, co_y;
static DWORD cs_bits(short r)
{
    if (!rb_sel) {
        cs_a = r < 16 ? ~((DWORD)cur_and[r] << 16 | 0xFFFF) : 0;
        return r < 16 ? (DWORD)cur_xor[r] << 16 : 0;
    }
    cs_a = ~cs_row(CS_AND(r));
    return cs_row(CS_XOR(r));
}
/* Masken der Zeile r nach crm/crv (5 Byte): lx Spalten links abgeschnitten,
   um sh nach rechts verschoben */
static void cur_row(short r, short lx, short sh)
{
    DWORD v = cs_bits(r), m, x;
    m = cs_a << lx; x = v << lx;
    crm[0] = (BYTE)(m >> (24 + sh)); crv[0] = (BYTE)(x >> (24 + sh));
    crm[1] = (BYTE)(m >> (16 + sh)); crv[1] = (BYTE)(x >> (16 + sh));
    crm[2] = (BYTE)(m >> (8 + sh));  crv[2] = (BYTE)(x >> (8 + sh));
    crm[3] = (BYTE)(m >> sh);        crv[3] = (BYTE)(x >> sh);
    crm[4] = sh ? (BYTE)(m << (8 - sh)) : 0;
    crv[4] = sh ? (BYTE)(x << (8 - sh)) : 0;
}
/* Ursprung der Form fuer die Mausstelle: Ecke x (geclippt, Rueckgabe),
   co_y, abgeschnittene Spalten co_lx/Zeilen co_ty, Zahl der Zeilen cun */
static short cur_org(void)
{
    short x = cnx - cs_hx(), h = cs_h();
    co_y = cny - cs_hy();
    co_lx = x < 0 ? -x : 0;
    co_ty = co_y < 0 ? -co_y : 0;
    if (co_lx >= 32) co_ty = h;         /* ganz links draussen           */
    co_y += co_ty;
    h -= co_ty;
    if (h > SCR_H - co_y) h = SCR_H - co_y;
    cun = (BYTE)(h > 0 ? h : 0);
    return x + co_lx;
}

/* Direktzeichnen: Zeiger mit gesichertem Hintergrund */
static void dcur_hide(void)
{
    short r, p, b, bx = cux >> 3;
    for (p = 0; p < 4; p++) {
        plsel((BYTE)p);
        for (r = 0; r < cun; r++)
            for (b = 0; b < 5 && bx + b < 80; b++)
                *(BYTE FAR *)MKFP(phys, (WORD)(cuy + r) * 80 + bx + b) = CUS(p, r * 5 + b);
    }
    cux = -1;
}
static void dcur_draw(void)
{
    short r, p, b, x = cur_org(), lx = co_lx, ty = co_ty, y = co_y, sh = x & 7, bx = x >> 3, nb;
    nb = 80 - bx < 5 ? 80 - bx : 5;
    cpx = cnx; cpy = cny;
    cur_new = 0;
    cux = x;
    cuy = y;
    for (r = 0; r < cun; r++) {
        cur_row(ty + r, lx, sh);
        for (p = 0; p < 4; p++) {
            BYTE FAR *q = (BYTE FAR *)MKFP(phys, (WORD)(y + r) * 80 + bx);
            plsel((BYTE)p);
            for (b = 0; b < nb; b++) {
                BYTE m = crm[b], v = crv[b], d = q[b];
                CUS(p, r * 5 + b) = d;
                if (m | v)
                    q[b] = (BYTE)((d & ~m) ^ v);
            }
        }
    }
}

/* vor jedem Zugriff auf den Bildschirm (Bereich x0..x1, y0..y1): mitten
   im Zeichnen (busy, fuer den Kernel), Register nach einem Wechsel neu,
   Zeiger weg, wenn er im Weg ist (kommt mit gdi_flush zurueck) */
static void dbeg(short x0, short y0, short x1, short y1)
{
    gd.busy = 1;
    if (gd.gen != ogen) {
        ogen = gd.gen;
        vdef = 0;
        cpl = -1;
    }
    if (cux >= 0 && x0 < (cux & ~7) + 40 && x1 > (cux & ~7) && y0 < cuy + cun && y1 > cuy)
        dcur_hide();
}
static void dfill(short x0, short y0, short x1, short y1, BYTE c, BYTE rop);
#define DB(x0, y0, x1, y1) do { if (tscr && gdir) dbeg((x0), (y0), (x1), (y1)); } while (0)
#define PL(p) do { if (tscr && gdir) plsel((BYTE)(p)); } while (0)

/* Bildschirmbereich x0..x1, y0..y1 um dx Punkte (Vielfaches von 8) bzw.
   dy Zeilen verschieben - eines von beiden (Inhalt wandert mit, was
   hinausfaellt, ist weg; der frei werdende Streifen bleibt stehen - der
   Aufrufer zeichnet ihn neu). Nur beim Direktzeichnen (16 Farben) -> 1,
   sonst 0 (Aufrufer zeichnet alles neu). Volle Bytes ueber die Latches
   (Schreibmodus 1: Lesen laedt alle vier Ebenen, Schreiben legt sie ab -
   ein Befehl je Byte fuer alle Ebenen), Randbytes Ebene fuer Ebene. Wie
   der VGA-Treiber von Windows 3.1. */
#pragma aux vmovs = "push ds" "mov ds,dx" "rep movsb" "pop ds" \
    parm [dx si] [es di] [cx] modify [si di cx];
void vmovs(const BYTE FAR *s, BYTE FAR *d, WORD n);
#pragma aux vmovsb = "push ds" "mov ds,dx" "std" "rep movsb" "cld" "pop ds" \
    parm [dx si] [es di] [cx] modify [si di cx];
void vmovsb(const BYTE FAR *s, BYTE FAR *d, WORD n);    /* rueckwaerts */
#pragma aux sc_col = "push ds" "mov ds,dx" \
    "l: mov al,[si]" "xchg es:[di],al" "add si,bx" "add di,bx" "loop l" "pop ds" \
    parm [dx si] [es di] [cx] [bx] modify exact [ax si di cx];
void sc_col(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD st);
/* Randbyte b in allen Zeilen ya..ye (Schritt st) aus Byte b - sb der
   Zeile y - dy, Maske m, Ebene fuer Ebene */
static void sc_edge(short ya, short ye, short st, short dy, short b, short sb, BYTE m)
{
    short p, n = st > 0 ? ye - ya : ya - ye;
    WORD o = (WORD)ya * 80 + b, s = (WORD)(ya - dy) * 80 + b - sb;
    if (n <= 0)
        return;
    for (p = 0; p < 4; p++) {
        plsel((BYTE)p);
        if (!p)
            GCW(8, m);                  /* Maske: die Karte mischt       */
        sc_col(MKFP(phys, s), MKFP(phys, o), n, st > 0 ? 80 : (WORD)-80);
    }
    GCW(8, 0xFF);                       /* wie plsel es erwartet         */
}
int gdi_scroll(short x0, short y0, short x1, short y1, short dx, short dy)
{
    short y, ya, ye, st, b0, b1, bm0, bm1, sb = 0;
    BYTE mf, ml;
    if (!gdir)                          /* Direktzeichnen = 16 Farben */
        return 0;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1 || (dx && dy) || (!dx && !dy) || (dx & 7) ||
        (dy < 0 ? -dy : dy) >= y1 - y0 || (dx < 0 ? -dx : dx) >= x1 - x0)
        return 0;
    dbeg(x0, y0, x1, y1);
    if (dx) {                           /* Ziel innerhalb der Zeile      */
        sb = dx / 8;
        if (dx > 0) x0 += dx; else x1 += dx;
    }
    b0 = x0 >> 3; b1 = (x1 - 1) >> 3;
    mf = (BYTE)(0xFF >> (x0 & 7));
    ml = (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
    if (b0 == b1) { mf &= ml; ml = 0; }
    bm0 = mf == 0xFF ? b0 : b0 + 1;         /* volle Bytes bm0..bm1-1     */
    bm1 = (b0 != b1 && ml == 0xFF) ? b1 + 1 : b1;
    if (dy < 0) { ya = y0; ye = y1 + dy; st = 1; }      /* nach oben    */
    else if (dy > 0) { ya = y1 - 1; ye = y0 + dy - 1; st = -1; }
    else { ya = y0; ye = y1; st = 1; }                   /* waagerecht   */
    /* Reihenfolge bei Ueberlappung in der Zeile: nach rechts erst das
       rechte Randbyte, dann die Mitte von rechts, zuletzt links; nach
       links umgekehrt - so liest keiner ein schon geschriebenes Byte */
    if (sb > 0 && ml && ml != 0xFF)
        sc_edge(ya, ye, st, dy, b1, sb, ml);
    if (sb < 0 && mf != 0xFF)
        sc_edge(ya, ye, st, dy, b0, sb, mf);
    if (bm1 > bm0) {
        WORD n = (WORD)(bm1 - bm0);
        GCW(5, 1);                          /* Schreibmodus 1            */
        SQW(2, 0x0F);
        for (y = ya; y != ye; y += st)
            if (sb > 0)
                vmovsb((const BYTE FAR *)MKFP(phys, (WORD)(y - dy) * 80 + bm1 - 1 - sb),
                       (BYTE FAR *)MKFP(phys, (WORD)y * 80 + bm1 - 1), n);
            else
                vmovs((const BYTE FAR *)MKFP(phys, (WORD)(y - dy) * 80 + bm0 - sb),
                      (BYTE FAR *)MKFP(phys, (WORD)y * 80 + bm0), n);
        vdef = 0;                           /* plsel stellt neu ein      */
        cpl = -1;
    }
    if (sb >= 0 && mf != 0xFF)
        sc_edge(ya, ye, st, dy, b0, sb, mf);
    if (sb <= 0 && ml && ml != 0xFF)
        sc_edge(ya, ye, st, dy, b1, sb, ml);
    gd.busy = 0;
    return 1;
}

/* 6.6 Stufe 2: Bildschirmbereich x0..x1, y0..y1 nach (x0 + dx, y0 + dy)
   kopieren (Fenster verschieben, wie die Bitkopie von SetWindowPos unter
   Windows). Quelle und Ziel muessen ganz auf dem Bildschirm liegen und
   duerfen sich ueberlappen. Gleiche Lage im Byte (dx & 7 == 0): volle
   Bytes ueber die Latches; sonst je Ebene eine Zeile in den Puffer,
   verschoben zurueck. Nur beim Direktzeichnen -> 1, sonst 0. */
static BYTE acc;
static int acc_move(short x0, short y0, short x1, short y1, short dx, short dy);
static BYTE __far mvb[84], __far mvo[84];
/* n Bytes, jedes aus zwei Quellbytes um cl nach links geschoben */
void shlrow_n(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD rsh);     /* gcrt.asm */
#pragma aux shlrow_n "shlrow_" far parm [dx si] [es di] [bx] [cx] modify exact [ax bx cx dx si di];
#define shlrow(s, d, n, sh) shlrow_n(s, d, n, (WORD)(8 - (sh)))
/* Randspalten: n Bytes im Abstand z lesen bzw. mit XCHG schreiben (laedt
   die Latches, die Bitmaske mischt) */
#pragma aux ev_rd = "push ds" "mov ds,dx" "l1: mov al,[si]" "stosb" "add si,bx" "loop l1" "pop ds" \
    parm [dx si] [es di] [cx] [bx] modify exact [al si di cx];
void ev_rd(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD z);
#pragma aux ev_wr = "push ds" "mov ds,dx" "l1: lodsb" "xchg es:[di],al" "add di,bx" "loop l1" "pop ds" \
    parm [dx si] [es di] [cx] [bx] modify exact [al si di cx];
void ev_wr(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD z);
static BYTE __far mve[256];             /* 32 Zeilen, 4 Ebenen, 2 Raender */
int gdi_move(short x0, short y0, short x1, short y1, short dx, short dy)
{
    short y, ya, ye, st, p, o, db0, db1, sb0, nb, i, k;
    BYTE mf, ml;
    if (x0 >= x1 || y0 >= y1 || x0 < 0 || y0 < 0 || x1 > SCR_W || y1 > SCR_H ||
        x0 + dx < 0 || y0 + dy < 0 || x1 + dx > SCR_W || y1 + dy > SCR_H)
        return 0;
    if (!gdir)
        return b8 ? acc_move(x0, y0, x1, y1, dx, dy) : 0;
    dbeg(dx < 0 ? x0 + dx : x0, dy < 0 ? y0 + dy : y0,
         dx > 0 ? x1 + dx : x1, dy > 0 ? y1 + dy : y1);
    if (dy > 0) { ya = y1 - 1; ye = y0 - 1; st = -1; }   /* von unten  */
    else { ya = y0; ye = y1; st = 1; }
    db0 = (x0 + dx) >> 3; db1 = (x1 + dx - 1) >> 3;     /* Zielbytes  */
    mf = (BYTE)(0xFF >> ((x0 + dx) & 7));
    ml = (BYTE)(0xFF << (7 - ((x1 + dx - 1) & 7)));
    if (db0 == db1) { mf &= ml; ml = mf; }
    if (!(dx & 7)) {
        /* gleiche Bitlage: Zeile fuer Zeile erst die Randbytes je Ebene
           lesen, dann die Mitte ueber die Latches (Schreibmodus 1), dann
           die Raender schreiben - so liest nichts ein schon geschriebenes
           Byte, auch wenn Quelle und Ziel in derselben Zeile liegen */
        WORD n = db1 - db0 > 1 ? (WORD)(db1 - db0 - 1) : 0;
        k = dx >> 3;                    /* Byteversatz                   */
        /* ... je 32 Zeilen (bis 22.12.2026 jede Zeile einzeln: 21 Port-
           zugriffe je Zeile fuer die Umschalterei) */
        for (y = ya; y != ye; y += o) {
            WORD ss = (WORD)y * 80 - k, ds = (WORD)(y + dy) * 80, zs = st > 0 ? 80 : (WORD)-80;
            short r = st > 0 ? ye - y : y - ye;
            if (r > 32) r = 32;
            o = st > 0 ? r : -r;
            for (p = 0; p < 4; p++) {
                plsel((BYTE)p);
                ev_rd(MKFP(phys, ss + db0), mve + p * 32, r, zs);
                if (db1 != db0)
                    ev_rd(MKFP(phys, ss + db1), mve + 128 + p * 32, r, zs);
            }
            if (n) {
                GCW(5, 1);
                SQW(2, 0x0F);
                for (i = 0; i < r; i++, ss += zs, ds += zs)
                    if (dx > 0)         /* nach rechts: von hinten       */
                        vmovsb(MKFP(phys, ss + db1 - 1), MKFP(phys, ds + db1 - 1), n);
                    else
                        vmovs(MKFP(phys, ss + db0 + 1), MKFP(phys, ds + db0 + 1), n);
                ds = (WORD)(y + dy) * 80;
                vdef = 0;
                cpl = -1;
            }
            for (i = 0; i < (db1 != db0 ? 2 : 1); i++)
                for (p = 0; p < 4; p++) {
                    plsel((BYTE)p);
                    if (!p)
                        GCW(8, i ? ml : mf);
                    ev_wr(mve + i * 128 + p * 32, MKFP(phys, ds + (i ? db1 : db0)), r, zs);
                }
            GCW(8, 0xFF);               /* wie plsel es erwartet         */
        }
        gd.busy = 0;
        return 1;
    }
    /* verschoben: je Ebene die Quellzeile in den Puffer (ab dem Byte vor
       x0, Rand mit 0), dann jedes Zielbyte aus zwei Pufferbytes */
    sb0 = (x0 >> 3) - 1;
    nb = ((x1 - 1) >> 3) - sb0 + 2;
    o = 8 * db0 - dx - 8 * sb0;         /* Bitlage des ersten Zielbytes, >= 1 */
    i = sb0 < 0 ? -sb0 : 0;             /* Spalten neben dem Schirm: 0   */
    k = (sb0 + nb > 80 ? 80 - sb0 : nb) - i;
    fmemset(mvb, 0, sizeof mvb);
    for (p = 0; p < 4; p++) {
        plsel((BYTE)p);
        for (y = ya; y != ye; y += st) {
            const BYTE FAR *sr = (const BYTE FAR *)MKFP(phys, (WORD)y * 80);
            BYTE FAR *dr = (BYTE FAR *)MKFP(phys, (WORD)(y + dy) * 80);
            vmovs(sr + sb0 + i, mvb + i, k);
            shlrow(mvb + (o >> 3), mvo, db1 - db0 + 1, (BYTE)(o & 7));
            dr[db0] = (BYTE)((dr[db0] & ~mf) | (mvo[0] & mf));
            if (db1 != db0) {
                if (db1 - db0 > 1)
                    vmovs(mvo + 1, dr + db0 + 1, db1 - db0 - 1);
                dr[db1] = (BYTE)((dr[db1] & ~ml) | (mvo[db1 - db0] & ml));
            }
        }
    }
    gd.busy = 0;
    return 1;
}

extern BYTE ptr_busy;
/* nach einer Ausnahme mitten im Zeichnen (krnl.c gui_xcpt): nicht mehr
   busy, Register beim naechsten Zugriff neu */
void gdi_xreset(void)
{
    ptr_busy = 0;
    gd.busy = 0;
    vdef = 0;
    cpl = -1;
}

void gdi_cursor(short x, short y)
{
    cnx = x;
    cny = y;
    cur_on = 1;
}

/* Zeilen y0..y1-1, Bytes b0..b1-1 aus dem Schatten auf die Karte */
static void blit(short y0, short y1, short b0, short b1)
{
    short y, p;
    if (y0 < 0) y0 = 0;
    if (y1 > SCR_H) y1 = SCR_H;
    if (b0 < 0) b0 = 0;
    if (b1 > 80) b1 = 80;
    if (y0 >= y1 || b0 >= b1)
        return;
    /* in Streifen zu 16 Zeilen, je Streifen alle Ebenen: auf langsamen
       ISA-Karten sah man sonst lange ein Bild mit halb kopierten Ebenen
       (falsche Farben ueber dem ganzen Bereich) */
    for (; y0 < y1; y0 += 16) {
        short ye = y0 + 16 < y1 ? y0 + 16 : y1;
        for (p = 0; p < 4; p++) {
            VioSetPlane(p);
            for (y = y0; y < ye; y++)
                fmemcpy(MKFP(phys, y * 80 + b0), MKFP(pl[p], y * 80 + b0), b1 - b0);
        }
    }
}

/* 256 Farben: Zeilen y0..y1-1, Punkte x0..x1-1 auf die Karte, Abschnitt
   fuer Abschnitt (VioSetPlane); im Hintergrund scheitert das, das erste
   VioSetPlane danach liefert 1 -> alles neu */
static WORD cbank = 0xFFFF;
static BYTE b8_all;
static BYTE acc_run;                    /* 2D-Einheit arbeitet noch       */
static void acc_sync(void);
static int b8_bank(WORD b)
{
    WORD r;
    if (acc_run)                        /* jeder Zugriff auf die Karte    */
        acc_sync();                     /* kommt hier vorbei              */
    if (b == cbank)
        return 0;
    r = VioSetPlane(b);
    if (NK_FAILED(r)) {
        cbank = 0xFFFF;
        b8_all = 1;                     /* hinten: spaeter alles        */
        return -1;
    }
    cbank = b;
    if (r == 1) {
        b8_all = 1;
        if (gdr_on && gdr_arm())        /* Register wieder einblenden     */
            cur_new = 1;
    }
    return 0;
}
/* g8b[1] Zeilen zu n Byte kopieren; dadd/g8b[0]: vom Zeilenende zur
   naechsten Zeile in Ziel bzw. Quelle (gcrt.asm) */
extern WORD g8b[2];
void blk_rows(BYTE FAR *d, const BYTE FAR *s, WORD n, WORD dadd);
#pragma aux blk_rows "blk_rows_" far parm [es di] [dx si] [ax] [bx] modify exact [cx dx si di];
void rd_rows(BYTE FAR *d, const BYTE FAR *s, WORD n, WORD dadd);
#pragma aux rd_rows "rd_rows_" far parm [es di] [dx si] [ax] [bx] modify exact [cx dx si di];
static void blit8r(short y0, short y1, short x0, short x1, BYTE rd)
{
    short y;
    WORD m, n, xb, lb = 0xFFFF;            /* lb: Bank dieses Aufrufs - die
                                           erste immer ueber b8_bank    */
    DWORD lin;
    if (y0 < 0) y0 = 0;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 < 0) x0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (x0 >= x1)
        return;
    if (cux >= 0)
        cu_hit(x0, y0, x1, y1);
    n = (x1 - x0) * bpx; xb = x0 * bpx;
    lin = mulw(y0, vpitch) + xb;
    for (y = y0; y < y1; y += m, lin += mulw(m, vpitch)) {
        WORD off = (WORD)lin, b = (WORD)(lin >> 16), k, r;
        BYTE FAR *src = SR8(y) + xb;
        if (b != lb && b8_bank(b))
            return;
        lb = b;
        k = (WORD)(0 - off);            /* Rest des Fensters (0 = 64 KB) */
        if (!off || k >= n) {           /* so viele Zeilen, wie in Bank  */
            m = (1 << s8sh) - ((WORD)y & ((1 << s8sh) - 1));    /* und   */
            if (m > (WORD)(y1 - y))     /* Schattensegment passen        */
                m = y1 - y;
            r = (k - n) / vpitch;       /* weitere ganze Zeilen          */
            if (r < m)
                m = r + 1;
            g8b[1] = m;
            if (rd) {                   /* Karte -> Schatten             */
                g8b[0] = vpitch - n;
                rd_rows(src, MKFP(phys, off), n, rowb - n);
                continue;
            }
            g8b[0] = rowb - n;
            blk_rows(MKFP(phys, off), src, n, vpitch - n);
            continue;
        }
        m = 1;
        if (rd)
            fmemcpy(src, MKFP(phys, off), k);
        else
            fmemcpy(MKFP(phys, off), src, k);
        if (b8_bank(++lb))
            return;
        if (rd)
            fmemcpy(src + k, MKFP(phys, 0), n - k);
        else
            fmemcpy(MKFP(phys, 0), src + k, n - k);
    }
}
#define blit8(y0, y1, x0, x1) blit8r(y0, y1, x0, x1, 0)
#pragma code_seg("acq_TEXT")
/* Bereich ueber die Auftragsliste statt durch das Fenster auf die Karte:
   haelt die Reihenfolge ein, ohne auf die Einheit zu warten. Quelle ist
   der Schatten (sy < 0) oder ab Zeile sy, Byte sb die Quelle eines BitBlt.
   -> 0: zu gross, wie bisher */
static BYTE FAR *fsb[4];                /* Quelle: Ebenen, Zeile, Groesse */
static WORD fsp;
static short fsw, fsh;
static BYTE fsnp, fsscr;
static BYTE FAR *srow8(short y);
#define ACQ_MAX  8192                   /* Byte je Bereich                */
#define ACQ_STR  1920                   /* ... je Auftrag                 */
static BYTE __far img_fl;               /* DDL_ROP fuer acq_img           */
static BYTE acq_img(short x, short y, short w, short h, short sy, WORD sb)
{
    WORD n = (WORD)w * bpx, st = (n + 3) & ~3u;
    if ((mulw(st, h) > ACQ_MAX && !img_fl) || st > ACQ_STR)
        return 0;
    if (cux >= 0)
        cu_hit(x, y, x + w, y + h);
    acc_run = 1;
    while (h > 0) {
        short k = ACQ_STR / st, i;
        BYTE *q;
        if (k > h)
            k = h;
        q = acq_bits(x, y, w, k, st);
        ((struct ddi_lcolor *)q - 1)->fl = img_fl;
        if (sy >= 0 && !fsscr && SELOF(fsb[0])) {       /* am Stueck      */
            const BYTE FAR *s = fsb[0] + (WORD)sy * fsp + sb;
            for (i = 0; i < k; i++, q += st, s += fsp)
                fmemcpy((BYTE FAR *)q, s, n);
        } else for (i = 0; i < k; i++, q += st)
            fmemcpy((BYTE FAR *)q, sy < 0 ? SR8(y + i) + (WORD)x * bpx : srow8(sy + i) + sb, n);
        if (sy >= 0)
            sy += k;
        y += k;
        h -= k;
    }
    return 1;
}
/* n Byte an Punkt x der Zeile y: ab s direkt auf die Karte, rd = 1
   von dort nach s */
#define card_row(x, y, s, n) card_rw(x, y, (BYTE FAR *)(s), n, 0)
static void card_rw(short x, short y, BYTE FAR *s, WORD n, BYTE rd)
{
    DWORD lin = mulw(y, vpitch) + (WORD)x * bpx;
    WORD off = (WORD)lin, k = (WORD)(0x10000UL - off) < n && off ? (WORD)(0x10000UL - off) : n;
    if (b8_bank((WORD)(lin >> 16)))
        return;
    if (rd)
        fmemcpy(s, MKFP(phys, off), k);
    else
        fmemcpy(MKFP(phys, off), s, k);
    if (k < n && !b8_bank((WORD)(lin >> 16) + 1)) {
        if (rd)
            fmemcpy(s + k, MKFP(phys, 0), n - k);
        else
            fmemcpy(MKFP(phys, 0), s + k, n - k);
    }
}
/* Gezeichneter Zeiger ohne Schattenbild (Treiber ohne Zeiger in dieser
   Farbtiefe, W32.SYS in High und True Color): was darunter steht, sichert
   cu_sel. Wer auf der Karte zeichnet oder liest, ruft vorher cu_hit */
static WORD cu_sel;
static short cu_w;
static void cu_hide(void)
{
    short r, x = cux;
    cux = -1;
    for (r = 0; r < cun; r++)
        card_rw(x, cuy + r, (BYTE FAR *)MKFP(cu_sel, r * 128), cu_w * bpx, 0);
}
static void cu_hit(short x0, short y0, short x1, short y1)
{
    if (cux >= 0 && acq_on && x0 < cux + cu_w && x1 > cux && y0 < cuy + cun && y1 > cuy)
        cu_hide();
}
static void cu_draw(void)
{
    static BYTE __far l[128];
    short r, b, x = cur_org(), lx = co_lx, ty = co_ty;
    cpx = cnx; cpy = cny;
    cur_new = 0;
    cu_w = 32 - lx;
    if (cu_w > SCR_W - x)
        cu_w = SCR_W - x;
    if (cu_w <= 0)
        cu_w = cun = 0;
    cuy = co_y;
    for (r = 0; r < cun; r++) {
        DWORD v = cs_bits(ty + r) << lx, a = cs_a << lx;
        card_rw(x, cuy + r, l, cu_w * bpx, 1);
        fmemcpy(MKFP(cu_sel, r * 128), l, cu_w * bpx);
        for (b = 0; b < cu_w; b++, a <<= 1, v <<= 1) {
            PIX c = (long)a < 0 ? 0 : TC ? ((DWORD FAR *)l)[b] : hc ? ((WORD FAR *)l)[b] : l[b];
            if ((long)v < 0)
                c ^= PWHITE;
            if (TC)
                ((DWORD FAR *)l)[b] = c;
            else if (hc)
                ((WORD FAR *)l)[b] = (WORD)c;
            else
                l[b] = (BYTE)c;
        }
        card_rw(x, cuy + r, l, cu_w * bpx, 0);
    }
    cux = x;
}
/* gezeichneten Zeiger von der Karte nehmen */
static void cur_away(void)
{
    if (acq_on)
        cu_hide();
    else
        blitpx(cuy, cuy + cun, cux & ~7, (cux & ~7) + 40);
    cux = -1;
}
#pragma code_seg("gdi_TEXT")
static void blitpx(short y0, short y1, short x0, short x1)
{
    if (acq_on && y0 >= 0 && x0 >= 0 && y1 <= SCR_H && x1 <= SCR_W &&
        x0 < x1 && y0 < y1 && acq_img(x0, y0, x1 - x0, y1 - y0, -1, 0))
        return;
    if (b8)
        blit8(y0, y1, x0, x1);
    else
        blit(y0, y1, x0 >> 3, (x1 + 7) >> 3);
}

/* Zeiger bei cnx/cny auf die Karte (Schatten bleibt unberuehrt) */
static BYTE hwc;                        /* Zeiger in Hardware (MGA.SYS)   */
static void hwc_upd(void);
static void cur_draw(void)
{
    short r, p, b, x, lx, ty, y, sh;
    if (hwc) {                          /* Zeiger in Hardware (MGA.SYS)   */
        hwc_upd();
        return;
    }
    if (acq_on) {
        cu_draw();
        return;
    }
    x = cur_org(); lx = co_lx; ty = co_ty; y = co_y; sh = x & 7;
    cpx = cnx; cpy = cny;
    cur_new = 0;
    cux = x;
    cuy = y;
    if (b8) {
        for (r = 0; r < cun; r++) {
            DWORD lin = mulw(y + r, vpitch) + (WORD)x * bpx;
            BYTE FAR *src = SR8(y + r) + x * bpx;
            DWORD v = cs_bits(ty + r), a = cs_a << lx;
            v <<= lx;
            for (b = 0; b < 32 - lx && x + b < SCR_W; b++, lin += bpx) {
                DWORD bit = 0x80000000UL >> b;
                PIX c;
                if (!(a & bit) && !(v & bit))
                    continue;
                c = TC ? ((DWORD FAR *)src)[b] : hc ? ((WORD FAR *)src)[b] : src[b];
                if (a & bit) c = 0;             /* Umriss schwarz  */
                if (v & bit) c ^= PWHITE;       /* Fuellung weiss  */
                if (b8_bank((WORD)(lin >> 16)))
                    return;
                if (TC)
                    *(DWORD FAR *)MKFP(phys, (WORD)lin) = c;
                else if (hc)
                    *(WORD FAR *)MKFP(phys, (WORD)lin) = (WORD)c;
                else
                    *(BYTE FAR *)MKFP(phys, (WORD)lin) = (BYTE)c;
            }
        }
        return;
    }
    for (r = 0; r < cun; r++) {
        WORD o = (y + r) * 80 + (x >> 3);
        cur_row(ty + r, lx, sh);
        for (p = 0; p < 4; p++) {
            VioSetPlane(p);
            for (b = 0; b < 5; b++) {
                BYTE m = crm[b], v = crv[b], d;
                if ((x >> 3) + b >= 80)
                    break;
                if (!m && !v)
                    continue;
                d = *(BYTE FAR *)MKFP(pl[p], o + b);
                d &= ~m;                        /* Umriss schwarz      */
                d ^= v;                         /* Fuellung weiss (15) */
                *(BYTE FAR *)MKFP(phys, o + b) = d;
            }
        }
    }
}

/* neue Zeigerform aus einem Formsegment (cursor.c: CURSORICONINFO, je 32
   Zeilen UND/XOR zu 4 Byte ab 12, belegte Zeilen bei 270), 0 = kein Zeiger */
void gdi_setshape(WORD sel)
{
    if (!rb_sel)
        return;
    if (sel) {
        /* hier wie bisher: Wort 1/2 Hotspot, 3 Zeilen, Masken ab 8 */
        fmemcpy(MKFP(rb_sel, CS_OFF + 2), MKFP(sel, 0), 4);
        fmemcpy(MKFP(rb_sel, CS_OFF + 8), MKFP(sel, 12), 256);
        CS_W(3) = *(WORD FAR *)MKFP(sel, 270);
    } else
        CS_W(3) = 0;
    cur_new = 1;
}

/* Ausstehendes auf die Karte (Liste oder Huelle), danach leer */
static void dr_blit(void)
{
    short FAR *r = drl, i;
    if (dx0 < dx1) {
        if (ndr == DR_ALL)
            blitpx(dy0, dy1, dx0, dx1);
        else
            for (i = 0; i < ndr; i++, r += 4)
                blitpx(r[1], r[3], r[0], r[2]);
    }
    dx0 = 32767;
    dx1 = -1;
    ndr = 0;
}

BYTE __far flush_now;                   /* gdi_flush: nicht zurueckhalten */
extern void gdi_flush(void)
{
    static BYTE poll, held;
    static WORD hold_t;
    int moved = cur_on && (cnx != cpx || cny != cpy || cur_new), hold = 0;
    if (gdir) {                         /* Direktzeichnen: nur der Zeiger */
        gd.busy = 0;
        if (gd.lost) {                  /* beim Wechsel mitten im Zeichnen */
            gd.lost = 0;
            user_repaint_all();
        }
        if (gd.gen != ogen) {
            ogen = gd.gen;
            vdef = 0;
            cpl = -1;
        }
        if (cux >= 0 && moved)
            dcur_hide();
        if (cur_on && cux < 0)
            dcur_draw();
        gd.busy = 0;
        return;
    }
    if (hwc)                            /* Zeiger in Hardware: Stelle,    */
        hwc_upd();                      /* Form, an/aus                   */
    if (dx0 < dx1 && !flush_now && user_busy()) {   /* erst das fertige Bild zeigen, */
        WORD now = (WORD)DosQTicks();   /* hoechstens 0,5 s; der Zeiger  */
        if (!held) {                    /* bewegt sich weiter            */
            held = 1;
            hold_t = now;
        }
        hold = (WORD)(now - hold_t) < 50;
    } else
        held = 0;
    if (hold) {
        if (moved && cux >= 0) {
            cur_away();
        }
        if (moved)
            cur_draw();
        return;
    }
    held = 0;
    if (iqn)
        iq_run();
    if (acq_n)
        acq_send();
    if (acq_on && !hwc && cur_on && cux < 0)
        moved = 1;                      /* Zeiger war im Weg              */
    if (b8) {                           /* Rueckkehr aus dem Hintergrund */
        cbank = 0xFFFF;
        if (dx0 >= dx1 && !moved && !b8_all && ++poll < 10)
            return;
        poll = 0;
        if (acq_on)
            s8_idle();
        b8_bank(0);
        if (b8_all) {
            if (cbank == 0xFFFF)
                return;                 /* noch hinten                  */
            b8_all = 0;
            dx0 = 0; dy0 = 0; dx1 = SCR_W; dy1 = SCR_H;
            ndr = DR_ALL;
            cux = -1;
            if (acq_on) {               /* kein Schatten: Fenster zeichnen */
                dx0 = 32767; dx1 = -1; ndr = 0;
                vx1 = vx0;
                iqn = 0;
                user_repaint_all();
            }
        }
    }
    if (dx0 >= dx1 && !moved)
        return;
    if (cux >= 0 && (moved || (dx0 < dx1 && cux < dx1 + 8 && cux + 40 > dx0 &&
                               cuy < dy1 && cuy + cun > dy0))) {
        cur_away();                     /* alter Zeiger weg              */
    }
    dr_blit();
    if (cur_on && cux < 0)
        cur_draw();
}

/* Zeiger nachziehen, waehrend ein Win16-Programm rechnet oder Dateien
   liest und schreibt (vom Nutzer gemeldet: er stand beim Office-Setup).
   Windows bewegt ihn im Mausinterrupt; hier ruft der Takt des Kernels
   gcrt.asm ptr_entry (SEG_PTRHND), dazu f_rw, dos_int und der Lader.
   Nur zwischen zwei Aufrufen, nie mitten im Zeichnen. Die Ereignisse
   bleiben in der Schlange, Klicks holt user_input wie bisher. */
BYTE ptr_busy;
void FAR gdi_ptrpoll(void)
{
    static struct fapi_mouevtime ev;
    BYTE b;
    if (!cur_on || MouReadEvent(&ev, MOU_XY | MOU_TIME | MOU_PEEK) ||
        (ev.e.x == cpx && ev.e.y == cpy))
        return;
    mou_clip((short FAR *)&ev.e.x, (short FAR *)&ev.e.y);
    gdi_cursor(ev.e.x, ev.e.y);
    if (gdir) {
        if (gd.lost || gd.gen != ogen)
            return;                     /* Sitzungswechsel: gdi_flush     */
        b = gd.busy;
        gd.busy = 1;
        if (cux >= 0)
            dcur_hide();
        dcur_draw();
        gd.busy = b;
        return;
    }
    if (b8 && !hwc) {
        cbank = 0xFFFF;
        if (b8_all || b8_bank(0) || b8_all)
            return;
    }
    if (cux >= 0) {
        cur_away();
    }
    cur_draw();
}

/* 6.6: 2D-Einheit der Karte ueber die Grafik-DDI (docs/DDI.md): der Kernel
   reicht "DISPLAY$" an den angemeldeten Grafiktreiber weiter (heute
   MGA.SYS, W32.SYS, CIRRUS.SYS) - die Oberflaeche kennt keine Namen mehr,
   nur Version und Faehigkeiten. Das Schattenbild bleibt massgeblich -
   die CPU fuellt bzw. verschiebt dort wie bisher; auf der Karte erledigt
   die Einheit dasselbe, der Bereich muss dann nicht mehr ueber den Bus
   kopiert werden (ax0..ay1, in gdi_dirty). Vor jeder Operation: Zeiger
   auf der Karte weg, wenn er im Weg ist. Hinten (Sitzung nicht vorn)
   lehnt der Treiber ab - dann wie ohne Treiber. */
static const char __far s_acc[] = "Bildschirm: 2D-Einheit (DDI), Bit (hex) ";
static const char __far s_hwc[] = "Bildschirm: Mauszeiger in Hardware ";
static struct fapi_devioctl acc_io = { DDI_DISPLAY };
static WORD acc_caps;                   /* DDIC_* des Treibers            */
static WORD acc_b[8];
static WORD vmemkb;                     /* Bildspeicher der Karte (VESA)  */
static BYTE hwc_on;                     /* ... zuletzt gemeldet: sichtbar */
/* an den Treiber in Ring 0; -> 0, sonst Fehler */
int acc_ring0(BYTE fn, WORD len, void *buf)
{
    acc_io.fn = fn;
    acc_io.len = len;
    acc_io.buf = (WORD)buf;
    return NK_FAILED(DosDevIOCtl(&acc_io)) ? -1 : 0;
}
/* zeichnet ein Modul in Ring 3 (gdr.c), dann dorthin */
static int acc_cb(BYTE fn, WORD len, void *buf)
{
    int r;
    if (!gdr_on)
        return acc_ring0(fn, len, buf);
    r = gdr_call(fn, len, buf);
    if (r > 0) {                        /* war oder ist hinten: verloren  */
        cur_new = 1;
        if (fn == DDI_CURSOR || fn == DDI_CURPOS)
            return 0;                   /* gdi_flush schickt beides neu   */
        b8_all = 1;
    }
    return r ? -1 : 0;
}
#define acc_call(fn, len) acc_cb((fn), (len), acc_b)
#pragma code_seg("acq_TEXT")
/* gesammelte Auftraege hinaus; lehnt der Treiber ab (Sitzung hinten,
   Einheit haengt), kommt alles neu aus dem Schatten */
void acq_send(void)
{
    WORD n = acq_n;
    acq_n = 0;
    if (!n || !acc_cb(DDI_LIST, n, acq_buf))
        return;
    b8_all = 1;
    if (acc_ring0(DDI_INFO, 4, acc_b)) {    /* Treiber entladen: ab jetzt */
        acc = 0;                        /* zeichnet wieder die CPU - vor  */
        hwc = 0;                        /* 6.9 blieb das Bild schwarz     */
        acq_on = 0;
        acc_caps = 0;
        iqn = 0;
        vx1 = vx0;
        user_repaint_all();
    }
}
/* Umkehren in 256 Farben: die Gegenfarbe steht in einer Tabelle, die
   Karte kann es nicht. Programme kehren oft viele schmale Raender um
   (Zellrahmen von Excel) - je einzeln hiesse jedes Mal auf die Einheit
   warten. Darum sammeln und erst rechnen, wenn etwas anderes dieselbe
   Stelle braucht oder das Bild fertig ist */
#define NIQ 24
static short __far iq[NIQ][4];
/* n Worte Punkt fuer Punkt durch die Tabelle map ersetzen */
void map8(BYTE FAR *d, const BYTE FAR *map, WORD n);
#pragma aux map8 = "push ds" "mov ds,dx" "cld" \
    "l1: mov ax,es:[di]" "xlatb" "xchg al,ah" "xlatb" "xchg al,ah" "stosw" \
    "loop l1" "pop ds" \
    parm [es di] [dx bx] [cx] modify exact [ax cx di];
static void iq_run(void)
{
    static BYTE __far b[256];
    BYTE i, m = iqn;
    iqn = 0;
    for (i = 0; i < m; i++) {
        short y, x, n;
        if (cux >= 0)
            cu_hit(iq[i][0], iq[i][1], iq[i][2], iq[i][3]);
        for (y = iq[i][1]; y < iq[i][3]; y++)
            for (x = iq[i][0]; x < iq[i][2]; x += n) {
                DWORD lin = mulw(y, vpitch) + (WORD)x;
                WORD off = (WORD)lin;
                n = iq[i][2] - x > 256 ? 256 : iq[i][2] - x;
                if (off && (WORD)(0x10000UL - off) < (WORD)n)
                    n = (short)(0x10000UL - off);
                if (b8_bank((WORD)(lin >> 16)))
                    return;             /* hinten: spaeter alles neu      */
                fmemcpy(b, MKFP(phys, off), n);
                map8(b, (const BYTE FAR *)inv8, (WORD)(n + 1) >> 1);
                fmemcpy(MKFP(phys, off), b, n);
            }
    }
}
/* gesammeltes Umkehren im Rechteck? Dann jetzt ausfuehren */
static void iq_hit(short x0, short y0, short x1, short y1)
{
    BYTE i;
    for (i = 0; i < iqn; i++)
        if (x0 < iq[i][2] && x1 > iq[i][0] && y0 < iq[i][3] && y1 > iq[i][1]) {
            iq_run();
            return;
        }
}
static void iq_add(short x0, short y0, short x1, short y1)
{
    short FAR *q;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (iqn >= NIQ)
        iq_run();
    /* Schatten dort alt; das Umkehren selbst darf sich ueberlappen */
    if (x0 < vx1 && x1 > vx0 && y0 < vy1 && y1 > vy0) {
        if (dx0 < dx1) {
            dr_blit();
            acc_run = 1;
        }
        vx1 = vx0;
    }
    q = iq[iqn++];
    q[0] = x0; q[1] = y0; q[2] = x1; q[3] = y1;
}
/* Karte zeichnet gleich in das Rechteck: was dort im Schatten steht, ist
   danach alt - Ausstehendes vorher hinaus */
static void card_on(short x0, short y0, short x1, short y1)
{
    if (iqn)
        iq_hit(x0, y0, x1, y1);
    if (cux >= 0)
        cu_hit(x0, y0, x1, y1);
    acc_run = 1;
    if (x0 < vx1 && x1 > vx0 && y0 < vy1 && y1 > vy0) {
        if (dx0 < dx1) {
            dr_blit();
            acc_run = 1;
        }
        vx1 = vx0;
    }
}
/* CPU zeichnet gleich in das Rechteck (rd: liest dort auch oder laesst
   Punkte stehen): Schatten dafuer herrichten */
static void cpu_on(short x0, short y0, short x1, short y1, BYTE rd)
{
    if (!acq_on)
        return;
    cwin = 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1 || (x0 >= vx0 && x1 <= vx1 && y0 >= vy0 && y1 <= vy1))
        return;
    if (dx0 < dx1)
        dr_blit();
    if (iqn)
        iq_hit(x0, y0, x1, y1);
    if ((y0 >> s8sh) < s8a) s8a = (BYTE)(y0 >> s8sh);
    if (((y1 - 1) >> s8sh) > s8b) s8b = (BYTE)((y1 - 1) >> s8sh);
    s8_t = (WORD)DosQTicks();
    if (rd)
        blit8r(y0, y1, x0, x1, 1);
    vx0 = x0; vy0 = y0; vx1 = x1; vy1 = y1;
}
/* Arbeitsblatt lange nicht gebraucht und alles auf der Karte: frei */
static void s8_idle(void)
{
    if (s8a > s8b || dx0 < dx1 || (WORD)((WORD)DosQTicks() - s8_t) < 300)
        return;
    vx1 = vx0;
    for (; s8a <= s8b; s8a++)
        fapi_call(NK_SEGCTL, SEG_FRESH, s8[s8a], 0);
    s8a = 0xFF; s8b = 0;
}
static void acq_rect(short x0, short y0, short x1, short y1, PIX c, BYTE rop)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1)
        return;
    card_on(x0, y0, x1, y1);
    acq_fill(x0, y0, x1 - x0, y1 - y0, c, rop);
}
/* Verknuepfungen auf der Karte (DDIC_ROP). n = Zahl wie in DDL_ROP: Bit
   (Farbe << 1 | Bild) des Ergebnisses. Bits, die kein Punkt hat (True Color
   oben, Bit 15 bei 555), muessen 0 bleiben wie bei der CPU: das geht, wenn
   sie sich in der Farbe passend waehlen lassen (rop_pad) */
#define PADM ((PIX)(TC ? 0xFF000000UL : hc && f555 ? 0x8000u : 0))
#define ROP_CARD (acc_caps & DDIC_ROP)
#define ROP_P(r3) ((BYTE)(((r3) & 3) | (((r3) >> 4 & 3) << 2)))  /* ohne Quelle */
static BYTE rop_ok(BYTE n)
{
    return (BYTE)(!PADM || (n & 5) != 5);
}
static PIX rop_pad(BYTE n, PIX c)
{
    return n & 1 ? c | PADM : c & ~PADM;
}
/* Flaeche mit Farbe c und Verknuepfung n -> 0 = zeichnet die CPU */
static BYTE rop_rect(short x0, short y0, short x1, short y1, PIX c, BYTE n)
{
    BYTE fl = DDL_ROP(n);
    if (!ROP_CARD)
        return 0;
    if (n == 0 || n == 15) {
        c = n ? tnp == 32 ? 0xFFFFFFUL : tnp == 16 ? 0xFFFFUL : 15 : 0;
        fl = 0;
    } else if (n == 5) {
        if (tnp == 8)
            return 0;
        c = tnp == 32 ? 0xFFFFFFUL : 0xFFFFUL;
        fl = 1;
    } else if (!rop_ok(n) || (n == 3 && tnp == 8))
        return 0;                       /* Gegenfarbe, keine Bits         */
    else
        c = rop_pad(n, c);
    acq_rect(x0, y0, x1, y1, c, fl);
    ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
    return 1;
}
#pragma code_seg("gdi_TEXT")
/* DDI_SYNC: Fuellen, Kopieren und DDI_ROWS kehren sofort zurueck, die CPU
   arbeitet derweil im Schattenbild weiter; gewartet wird erst, bevor sie
   selbst in den Bildspeicher schreibt. Haengt die Einheit: alles neu */
static void acc_sync(void)
{
    if (acq_n)
        acq_send();
    acc_run = 0;
    if ((acc_caps & DDIC_SYNC) && acc_call(DDI_SYNC, 2))
        b8_all = 1;
}
#pragma code_seg("acq_TEXT")
/* Zeigerform an den Treiber (struct mga_cursor in fbuf aus krnl.c - DGROUP
   ist knapp, die Form wechselt selten) */
extern char fbuf[264];
static int hwc_shape(void)
{
    short r, h = cs_h();
    DWORD v;
    ((short *)fbuf)[0] = cs_hx();
    ((short *)fbuf)[1] = cs_hy();
    for (r = 0; r < 32; r++) {
        BYTE *a = (BYTE *)fbuf + 4 + r * 4, *x = a + 128;
        v = r < h ? cs_bits(r) : 0;
        if (r >= h)
            cs_a = 0;
        a[0] = (BYTE)~(cs_a >> 24); a[1] = (BYTE)~(cs_a >> 16);
        a[2] = (BYTE)~(cs_a >> 8);  a[3] = (BYTE)~cs_a;
        x[0] = (BYTE)(v >> 24); x[1] = (BYTE)(v >> 16);
        x[2] = (BYTE)(v >> 8);  x[3] = (BYTE)v;
    }
    return acc_cb(DDI_CURSOR, 260, fbuf);
}
/* Zeiger in Hardware nachfuehren (gdi_flush): neue Form, Stelle, an/aus */
static void hwc_upd(void)
{
    BYTE on = (BYTE)(cur_on && cs_h() > 0);
    if (cur_new) {
        cur_new = 0;
        if (hwc_shape()) {
            hwc = 0;                    /* Treiber weg: wieder selbst     */
            if (acq_on) {
                acq_on = 0;
                user_repaint_all();
            }
            return;
        }
        hwc_on = 2;                     /* Stelle neu melden              */
    }
    if (on == hwc_on && (!on || (cnx == cpx && cny == cpy)))
        return;
    cpx = cnx; cpy = cny;
    hwc_on = on;
    acc_b[0] = on ? cnx : 0x8000;
    acc_b[1] = cny;
    if (acc_call(DDI_CURPOS, 4))
        hwc = 0;
}
static void acc_setup(void)
{
    struct ddi_info *inf = (struct ddi_info *)fbuf;
    acc = 0;
    hwc = 0;
    acq_on = 0;
    acq_n = 0;
    cwin = 0;
    vx1 = vx0;
    iqn = 0;
    acc_run = 0;
    gdr_on = 0;
    if (!b8)
        return;
    acc_b[0] = scr_w; acc_b[1] = scr_h; acc_b[2] = vpitch;
    acc_b[3] = TC ? 32 : hc ? (f555 ? 15 : 16) : 8;
    acc_b[4] = vmemkb;
    /* Bildspeicher hinter dem Bild fuer gdi_save: der Treiber bekommt ein
       hoeheres Bild genannt; 16 KB am Ende bleiben ihm (Zeiger, Muster) */
    svrows = (short)((((DWORD)(vmemkb > 4096 ? 4096 : vmemkb) << 10) - 16384) / vpitch > 2047 ? 2047 :
                     (((DWORD)(vmemkb > 4096 ? 4096 : vmemkb) << 10) - 16384) / vpitch) - scr_h;
    if (svrows < 32 || vmemkb < 64)
        svrows = 0;
    acc_b[1] += svrows;
    if (acc_call(DDI_SETUP, 10)) {
        svrows = 0;
        acc_b[1] = scr_h;
        if (acc_call(DDI_SETUP, 10))
            return;
    }
    /* nach SETUP: Faehigkeiten fuer diesen Modus; Treiber vor der DDI
       liefern nur 4 Byte - die koennen Fuellen und Kopieren */
    if (acc_cb(DDI_INFO, sizeof(struct ddi_info), inf))
        return;
    if (acc_io.len < 10)
        acc_caps = DDIC_FILL | DDIC_COPY | DDIC_CURSOR;
    else if ((inf->ver >> 8) != DDI_VER_MAJ)
        return;                         /* nicht vertraeglich            */
    else
        acc_caps = inf->caps;
    if (!(acc_caps & (DDIC_FILL | DDIC_COPY)))
        return;
    acc = 1;
    if (acc_io.len >= sizeof(struct ddi_info)) {
        inf->name[11] = 0;
        glogs("DDI: ", inf->name);
    }
    glogfn(s_acc, acc_caps);
    if (acc_caps & DDIC_MAP)            /* zeichnen in Ring 3             */
        gdr_open(acc_b);
    if ((acc_caps & DDIC_SYNC) && acc_call(DDI_SYNC, 2))
        acc_caps &= ~DDIC_SYNC;
    if ((acc_caps & DDIC_CURSOR) && !hwc_shape()) {  /* Zeiger in Hardware */
        hwc = 1;
        hwc_on = 2;
        cur_new = 0;
        if (cux >= 0)                   /* gezeichneten Zeiger weg        */
            cur_away();
        glogfn(s_hwc, 1);
    }
    {                                   /* SET GUIKARTE=0: wie bisher     */
        static char tv[4];              /* SS != DS: nicht lokal          */
        if ((acc_caps & DDIC_LIST) &&
            (NK_FAILED(DosGetEnv("GUIKARTE", tv, sizeof(tv))) || tv[0] != '0') &&
            (hwc || cu_sel || (cu_sel = seg_new(32 * 128)) != 0)) {
            if (cux >= 0)
                cur_away();
            acq_on = 1;
        }
    }
}
#pragma code_seg("gdi_TEXT")
/* Zeiger weg, wenn er den Bereich beruehrt (kommt mit gdi_flush zurueck) */
static void acc_pre(short x0, short y0, short x1, short y1)
{
    if (cux >= 0 && x0 < (cux & ~7) + 40 && x1 > (cux & ~7) && y0 < cuy + cun && y1 > cuy) {
        cur_away();
    }
}
#define ACC_RUN() (acc_run = (BYTE)((acc_caps & DDIC_SYNC) != 0))
/* Rechteck auf der Karte fuellen (den Schatten fuellt der Aufrufer) */
static void acc_fill(short x0, short y0, short x1, short y1, PIX c)
{
    acc_pre(x0, y0, x1, y1);
    acc_b[0] = x0; acc_b[1] = y0; acc_b[2] = x1 - x0; acc_b[3] = y1 - y0;
    acc_b[4] = (WORD)c; acc_b[5] = (WORD)((DWORD)c >> 16);
    if (!(acc_caps & DDIC_FILL) || acc_call(DDI_FILL, 12))
        return;
    ACC_RUN();
    ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
}
/* Bereich verschieben (gdi_move ohne Direktzeichnen): Schatten Zeile fuer
   Zeile, Karte ueber die Einheit; Ausstehendes in der Quelle vorher auf
   die Karte. Lehnt der Treiber ab oder gibt es keinen, wird das Ziel aus
   dem Schatten kopiert (22.12.2026: vorher zeichnete ohne 2D-Einheit der
   Aufrufer bei jedem Bildlauf alles neu). */
static int acc_move(short x0, short y0, short x1, short y1, short dx, short dy)
{
    short y, ya, ye, st, ok;
    WORD n = (WORD)(x1 - x0) * bpx;
    if (acq_n)
        acq_send();
    if (acc) {
        if (dx0 < dx1 && dx0 < x1 && dx1 > x0 && dy0 < y1 && dy1 > y0)
            dr_blit();                  /* Quelle auf der Karte aktuell  */
        acc_pre(x0, y0, x1, y1);
        acc_pre(x0 + dx, y0 + dy, x1 + dx, y1 + dy);
    }
    /* erst die Karte, dann der Schatten: mit DDI_SYNC laeuft beides
       nebeneinander */
    acc_b[0] = x0; acc_b[1] = y0; acc_b[2] = x0 + dx; acc_b[3] = y0 + dy;
    acc_b[4] = x1 - x0; acc_b[5] = y1 - y0;
    if (acq_on) {                       /* nur auf der Karte              */
        if (dx0 < dx1)
            dr_blit();
        if (iqn)
            iq_run();
        card_on(x0 + dx, y0 + dy, x1 + dx, y1 + dy);
        if (acc_caps & DDIC_ROP)        /* der Reihe nach mit der Liste   */
            acq_copy(x0, y0, x0 + dx, y0 + dy, x1 - x0, y1 - y0, 0);
        else {
            if (acq_n)                  /* dr_blit usw. zuerst: sonst     */
                acq_send();             /* kaeme Aelteres nach der Kopie  */
            acc_b[0] = x0; acc_b[1] = y0; acc_b[2] = x0 + dx; acc_b[3] = y0 + dy;
            acc_b[4] = x1 - x0; acc_b[5] = y1 - y0;
            if (acc_call(DDI_COPY, 12))
                b8_all = 1;
        }
        acc_run = 1;
        if (gdi_sbon)
            sb_out(x0 + dx, y0 + dy, x1 + dx, y1 + dy);
        return 1;
    }
    ok = acc && (acc_caps & DDIC_COPY) && !acc_call(DDI_COPY, 12);
    if (ok)
        ACC_RUN();
    if (dy > 0) { ya = y1 - 1; ye = y0 - 1; st = -1; }
    else { ya = y0; ye = y1; st = 1; }
    for (y = ya; y != ye; y += st) {
        BYTE FAR *s = SR8(y) + x0 * bpx;
        BYTE FAR *d = SR8(y + dy) + (x0 + dx) * bpx;
        if (!dy && dx > 0)              /* in der Zeile nach rechts      */
            vmovsb(s + n - 1, d + n - 1, n);
        else
            fmemcpy(d, s, n);
    }
    if (!ok)
        gdi_dirty(x0 + dx, y0 + dy, x1 + dx, y1 + dy);
    else if (gdi_sbon)
        sb_out(x0 + dx, y0 + dy, x1 + dx, y1 + dy);
    return 1;
}

/* waagerechte Strecke x0..x1-1 in Zeile y, Farbe c (rop: 0 setzen,
   1 XOR, 2 NOT Ziel) - ohne Clipping */
static BYTE FAR *bandrow(const BYTE FAR *t, WORD y, WORD pitch);
static BYTE FAR *row8(short y)
{
    if (tscr)
        return SR8(y);
    return SELOF(tb[0]) ? tb[0] + (WORD)y * tpitch : bandrow(tb[1], y, tpitch);
}
/* Zeile y der Ebene p: einfarbige Bitmaps ueber 64 KB liegen in Streifen
   wie 256 Farben (Druckseite, print.c) - dort tb[0] = 0, nur Ebene 0 */
#define TBR(p, y) (SELOF(tb[0]) ? tb[p] + (WORD)(y) * tpitch : row8(y))
#define TBAND (!tscr && !SELOF(tb[0]))

/* Bildbereich sichern und zurueckkopieren (Aufklappmenues, wie
   CS_SAVEBITS bei Windows): beim Schliessen kopiert die Oberflaeche den
   gesicherten Hintergrund zurueck, statt alles darunter neu zu zeichnen.
   r in Bildschirmkoordinaten; 0 = nicht gesichert (zu gross, kein Platz).
   Zeilen immer ueber SR8, nie row8: das nimmt das Ziel der letzten
   Ausgabe, und das kann noch eine Bitmap sein (Word zeichnet seine Leisten
   dort) - Schutzverletzung beim Aufklappen (25.12.2026) */
/* 6.6 Stufe 2: beim Direktzeichnen liegt die Sicherung im freien
   Bildspeicher hinter dem Bild (ab SCR_H * 80, ~26 KB je Ebene) und wird
   ueber die Latches kopiert - ein Lese- und ein Schreibzugriff je Byte
   fuer alle vier Ebenen, wie der VGA-Treiber von Windows 3.1 seine
   SaveBits. Kennung SV_VRAM statt eines Selektors; nach einem Wechsel
   der Sitzung (gd.gen) ist der Bereich weg -> 0, der Aufrufer zeichnet
   neu. Immer nur eine Sicherung (das offene Aufklappmenue). */
#define SV_VRAM 1
static WORD sv_gen;
static int sv_vram(short x0, short y0, short x1, short y1, int back)
{
    WORD bw = ((x1 + 7) >> 3) - (x0 >> 3), o = (WORD)SCR_H * 80;
    short y;
    if (back && gd.gen != sv_gen)
        return 0;
    if (!back && (DWORD)bw * (y1 - y0) > 0x10000UL - o)
        return 0;
    dbeg(x0, y0, x1, y1);
    if (!back)
        sv_gen = gd.gen;
    GCW(5, 1);                          /* Schreibmodus 1               */
    SQW(2, 0x0F);
    for (y = y0; y < y1; y++, o += bw) {
        BYTE FAR *v = (BYTE FAR *)MKFP(phys, (WORD)y * 80 + (x0 >> 3));
        if (back)
            vmovs((const BYTE FAR *)MKFP(phys, o), v, bw);
        else
            vmovs(v, (BYTE FAR *)MKFP(phys, o), bw);
    }
    vdef = 0;                           /* plsel stellt neu ein          */
    cpl = -1;
    gd.busy = 0;
    return 1;
}
void gdi_unsave(WORD sel)
{
    if (sel != SV_VRAM)
        seg_del(sel);
}
#pragma code_seg("acq_TEXT")
/* Dasselbe mit der 2D-Einheit (6.9): Kopie in die svrows Zeilen hinter dem
   Bild und zurueck, ohne dass ein Punkt ueber den Bus geht. Breite Fenster
   liegen dort so breit wie auf dem Bildschirm, hohe in Spalten nebeneinander */
static int sv_card(short x0, short y0, short x1, short y1, int back)
{
    short w = x1 - x0, h, k, x = 0;
    if (back && gd.gen != sv_gen)
        return 0;
    if ((DWORD)((y1 - y0 + svrows - 1) / svrows) * w > SCR_W)
        return 0;
    if (dx0 < dx1)
        dr_blit();
    if (iqn)
        iq_run();
    if (back)
        card_on(x0, y0, x1, y1);
    else {
        sv_gen = gd.gen;
        if (cux >= 0)
            cu_hit(x0, y0, x1, y1);
    }
    for (h = y0; h < y1; h += k, x += w) {
        k = y1 - h < svrows ? y1 - h : svrows;
        if (back)
            acq_copy(x, SCR_H, x0, h, w, k, 0);
        else
            acq_copy(x0, h, x, SCR_H, w, k, 0);
    }
    acc_run = 1;
    if (back) {
        short ot = tscr;
        tscr = 1;
        ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
        gdi_dirty(x0, y0, x1, y1);
        tscr = ot;
    }
    return 1;
}
WORD gdi_save(const RECT FAR *r, int back, WORD sel)
{
    short x0 = r->left < 0 ? 0 : r->left, x1 = r->right > SCR_W ? SCR_W : r->right;
    short y0 = r->top < 0 ? 0 : r->top, y1 = r->bottom > SCR_H ? SCR_H : r->bottom;
    WORD bw, n, o = 0, p, np;
    short y;
    if (x0 >= x1 || y0 >= y1)
        return 0;
    if (gdir && (back ? sel == SV_VRAM : SCR_W == 640)) {
        if (sv_vram(x0, y0, x1, y1, back))
            return SV_VRAM;
        if (back)
            return 0;
    }
    if (b8 && (back ? sel == SV_VRAM : acq_on && svrows && ROP_CARD))
        if (sv_card(x0, y0, x1, y1, back))
            return SV_VRAM;
        else if (back)
            return 0;
    if (b8) {
        x0 &= ~1; x1 = (x1 + 1) & ~1;
        bw = (x1 - x0) * bpx; np = 1;
    } else {
        bw = ((x1 + 7) >> 3) - (x0 >> 3); np = 4;
    }
    n = bw * np;
    if ((DWORD)n * (y1 - y0) > 0xFFF0UL)
        return 0;
    if (!back && (sel = seg_new(n * (y1 - y0))) == 0)
        return 0;
    if (gdir)
        dbeg(x0, y0, x1, y1);
    if (b8)
        cpu_on(x0, y0, x1, y1, (BYTE)!back);
    for (y = y0; y < y1; y++)
        for (p = 0; p < np; p++, o += bw) {
            BYTE FAR *d = b8 ? SR8(y) + x0 * bpx : (BYTE FAR *)MKFP(gdir ? phys : pl[p], (WORD)y * 80 + (x0 >> 3));
            if (gdir)
                plsel((BYTE)p);
            if (back)
                fmemcpy(d, MKFP(sel, o), bw);
            else
                fmemcpy(MKFP(sel, o), d, bw);
        }
    cpu_off();
    if (back) {
        short ot = tscr;
        seg_del(sel);
        tscr = 1;
        gdi_dirty(x0, y0, x1, y1);
        tscr = ot;
    }
    return sel;
}
#pragma code_seg("gdi_TEXT")
void wset(WORD FAR *d, WORD v, WORD n);
#pragma aux wset = "rep stosw" parm [es di] [ax] [cx] modify [di cx];
#ifdef CPU386                           /* REP STOSD, obere Haelfte von EAX frei */
static void dset(DWORD FAR *d, DWORD v, WORD n);
#pragma aux dset = "push ax" "mov ax,dx" 0x66 0xC1 0xE0 0x10 "pop ax" 0xF3 0x66 0xAB \
    parm [es di] [dx ax] [cx] modify [ax di cx];
#else
static void dset(DWORD FAR *d, DWORD v, WORD n)
{
    while (n--)
        *d++ = v;
}
#endif
static void span(short x0, short x1, short y, PIX c, BYTE rop)
{
    WORD o, b0, b1, b, p;
    BYTE m0, m1, m;
    /* Aufrufer schneiden zu; als letzte Sicherung (falsche Glyphmasse
       einer kaputten Schrift trafen sonst einen leeren Selektor - #GP
       beim Start auf dem P3B-F) */
    if (y < 0 || y >= th)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 > tw)
        x1 = tw;
    if (x0 >= x1)
        return;
    o = y * tpitch; b0 = x0 >> 3; b1 = (x1 - 1) >> 3;
    m0 = 0xFF >> (x0 & 7); m1 = 0xFF << (7 - ((x1 - 1) & 7));
    if (tnp == 32) {
        DWORD FAR *d = (DWORD FAR *)row8(y) + x0;
        WORD n = x1 - x0;
        if (rop == 0)
            dset(d, c, n);
        else if (rop == 1)
            while (n--) *d++ ^= c;
        else
            for (; n; n--, d++) *d = ~*d & 0xFFFFFFUL;
        return;
    }
    if (tnp == 16) {
        WORD FAR *d = (WORD FAR *)row8(y) + x0;
        WORD n = x1 - x0;
        if (rop == 0)
            wset(d, (WORD)c, n);
        else if (rop == 1)
            while (n--) *d++ ^= (WORD)c;
        else
            for (; n; n--, d++) *d = (WORD)~*d;
        return;
    }
    if (tnp == 8) {
        BYTE FAR *d = row8(y) + x0;
        WORD n = x1 - x0;
        if (rop == 0)
            fmemset(d, (BYTE)c, n);
        else if (rop == 1)
            while (n--) *d++ ^= (BYTE)c;
        else
            for (; n; n--, d++) *d = inv8[*d];
        return;
    }
    if (tnp == 4 && c > 15)
        c = i16[(BYTE)c];
    if (tscr && gdir) {
        dfill(x0, y, x1, y + 1, (BYTE)c, rop);
        return;
    }
    if (rop == 0 && b1 > b0 + 1) {      /* Mitte je Ebene am Stueck     */
        for (p = 0; p < tnp; p++) {
            BYTE FAR *d = TBR(p, y);
            BYTE on = tnp == 1 ? pmono(c) : (c >> p) & 1;
            PL(p);
            if (on) {
                d[b0] |= m0;
                d[b1] |= m1;
            } else {
                d[b0] &= ~m0;
                d[b1] &= ~m1;
            }
            fmemset(d + b0 + 1, on ? 0xFF : 0, b1 - b0 - 1);
        }
        return;
    }
    for (p = 0; p < tnp; p++) {
        BYTE FAR *d = TBR(p, y);
        BYTE on = tnp == 1 ? pmono(c) : (c >> p) & 1;
        PL(p);
        for (b = b0; b <= b1; b++) {
            m = 0xFF;
            if (b == b0) m &= m0;
            if (b == b1) m &= m1;
            if (rop == 1) {
                if (on) d[b] ^= m;
            } else if (rop == 2)
                d[b] ^= m;
            else if (on)
                d[b] |= m;
            else
                d[b] &= ~m;
        }
    }
}

static void tgt_scr(void)
{
    if (b8 || gdir)                     /* laeuft vor jedem Zeichnen     */
        tb[0] = tb[1] = tb[2] = tb[3] = MKFP(b8 ? s8[0] : phys, 0);
    else {
        short p;
        for (p = 0; p < 4; p++)
            tb[p] = MKFP(pl[p], 0);
    }
    tpitch = b8 ? rowb : 80; tw = SCR_W; th = SCR_H; tnp = NPC; tscr = 1;
}

/* Rechteck x0..x1-1, y0..y1-1 fuellen (schon beschnitten). Maske und
   Ebene einmal, dann nur die Zeilen: die meisten Aufrufe sind Rahmen und
   3D-Kanten, 1-8 Punkte breit und Hunderte Zeilen hoch - Zeile fuer Zeile
   ueber span kosteten sie auf dem 386 den Grossteil der Zeit */
/* Spalte: n Zeilen ab d (Abstand pitch) mit m verodern bzw. verunden;
   Rechteck: n Zeilen zu w Byte auf v setzen (n, w > 0) - die innersten
   Schleifen von rfill als Maschinencode (Rahmen, Kanten, Knoepfe) */
void col_or(BYTE FAR *d, WORD n, WORD pitch, BYTE m);
#pragma aux col_or = "or es:[di],al" "add di,dx" 0xE2 0xF9 \
    parm [es di] [cx] [dx] [al] modify [di cx];
void col_and(BYTE FAR *d, WORD n, WORD pitch, BYTE m);
#pragma aux col_and = "and es:[di],al" "add di,dx" 0xE2 0xF9 \
    parm [es di] [cx] [dx] [al] modify [di cx];
void rect_set(BYTE FAR *d, WORD n, WORD w, WORD pitch, BYTE v);
#pragma aux rect_set = "mov cx,si" "push di" "rep stosb" "pop di" "add di,dx" \
    "dec bx" 0x75 0xF5 \
    parm [es di] [bx] [si] [dx] [al] modify [cx di bx];

/* Rechteck x0..x1-1, y0..y1-1 fuellen (schon beschnitten). Maske und
   Ebene einmal, dann nur die Zeilen: die meisten Aufrufe sind Rahmen und
   3D-Kanten, 1-8 Punkte breit und Hunderte Zeilen hoch - Zeile fuer Zeile
   ueber span kosteten sie auf dem 386 den Grossteil der Zeit */
/* Direktzeichnen: Rechteck einfarbig ueber Set/Reset - ein Schreib-
   zugriff fuer alle vier Ebenen. Randbytes (Bitmaske) und XOR brauchen
   die Latches: XCHG liest (laedt sie) und schreibt in einem Befehl.
   rop wie span: 0 setzen, 1 XOR c, 2 Ziel umkehren */
void col_xchg(BYTE FAR *d, WORD n, WORD pitch);
#pragma aux col_xchg = "xchg es:[di],al" "add di,dx" 0xE2 0xF9 \
    parm [es di] [cx] [dx] modify [di cx al];
static void dfill(short x0, short y0, short x1, short y1, BYTE c, BYTE rop)
{
    WORD b0 = x0 >> 3, b1 = (x1 - 1) >> 3, n = y1 - y0, b;
    BYTE m0 = 0xFF >> (x0 & 7), m1 = 0xFF << (7 - ((x1 - 1) & 7));
    BYTE FAR *d = (BYTE FAR *)MKFP(phys, (WORD)y0 * 80 + b0);
    if (!n || x0 >= x1)
        return;
    dbeg(x0, y0, x1, y1);
    b = c | (WORD)rop << 8;
    if (vdef != 2) {                    /* Portzugriffe sind auf dem ISA- */
        SQW(2, 0x0F);                   /* Bus so teuer wie das Fuellen   */
        GCW(5, 0);                      /* kleiner Flaechen selbst        */
        GCW(1, 0x0F);
    }
    if (vdef != 2 || dfk != b) {
        GCW(3, rop ? 0x18 : 0);         /* 18h: mit den Latches XOR     */
        GCW(0, rop == 2 ? 15 : c);
        dfk = b;
        vdef = 2;
        cpl = -1;
    }
    if (b0 == b1)
        m0 &= m1;
    GCW(8, m0);
    col_xchg(d, n, 80);
    if (b1 == b0)
        return;
    GCW(8, m1);
    col_xchg(d + (b1 - b0), n, 80);
    if (b1 == b0 + 1)
        return;
    GCW(8, 0xFF);
    if (!rop)                           /* ohne Latches: Zeilen am Stueck */
        rect_set(d + 1, n, b1 - b0 - 1, 80, 0);
    else
        for (b = 1; b < b1 - b0; b++)
            col_xchg(d + b, n, 80);
}

static int fillpx(short x0, short y0, short x1, short y1, PIX c);
static void rfill(short x0, short y0, short x1, short y1, PIX c, BYTE rop)
{
    WORD b0, b1, p, n;
    BYTE m0, m1;
    short y;
    if (tscr && gdir) {
        dfill(x0, y0, x1, y1, c > 15 ? i16[(BYTE)c] : (BYTE)c, rop);
        return;
    }
    if (tnp >= 8 || rop != 0 || TBAND) {
        /* Karte zuerst: sie fuellt, waehrend die CPU den Schatten fuellt */
        if (ACQ && rop < 2 && tnp >= 8) {
            acq_rect(x0, y0, x1, y1, c, rop);
            ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
            return;
        }
        if (ACQ && rop == 2 && tnp >= 16) {     /* umkehren: XOR mit Weiss */
            acq_rect(x0, y0, x1, y1, tnp == 16 ? 0xFFFFUL : 0xFFFFFFUL, 1);
            ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
            return;
        }
        if (ACQ && rop == 2 && tnp == 8 &&
            !(x0 >= vx0 && x1 <= vx1 && y0 >= vy0 && y1 <= vy1)) {
            iq_add(x0, y0, x1, y1);
            ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
            return;
        }
        if (ACQ) {
            cpu_on(x0, y0, x1, y1, (BYTE)(rop != 0));
            rfill(x0, y0, x1, y1, c, rop);
            cpu_off();
            return;
        }
        if (acq_on)
            ;
        else if (tscr && acc && !rop && (DWORD)(WORD)(x1 - x0) * (WORD)(y1 - y0) >= 512)
            acc_fill(x0, y0, x1, y1, c);    /* Karte gleich mit         */
        if (rop || TBAND || !fillpx(x0, y0, x1, y1, c))
            for (y = y0; y < y1; y++)
                span(x0, x1, y, c, rop);
        return;
    }
    if ((n = y1 - y0) == 0)
        return;
    b0 = x0 >> 3; b1 = (x1 - 1) >> 3;
    m0 = 0xFF >> (x0 & 7); m1 = 0xFF << (7 - ((x1 - 1) & 7));
    if (tnp == 4 && c > 15)
        c = i16[(BYTE)c];
    if (b0 == b1)
        m0 &= m1;
    DB(x0, y0, x1, y1);
    for (p = 0; p < tnp; p++) {
        BYTE FAR *d = tb[p] + (WORD)y0 * tpitch + b0;
        BYTE on = tnp == 1 ? pmono(c) : (c >> p) & 1;
        PL(p);
        if (on)
            col_or(d, n, tpitch, m0);
        else
            col_and(d, n, tpitch, (BYTE)~m0);
        if (b1 > b0) {
            if (on)
                col_or(d + (b1 - b0), n, tpitch, m1);
            else
                col_and(d + (b1 - b0), n, tpitch, (BYTE)~m1);
            if (b1 > b0 + 1)
                rect_set(d + 1, n, b1 - b0 - 1, tpitch, on ? 0xFF : 0);
        }
    }
}

void gfx_fill(short x0, short y0, short x1, short y1, BYTE c)
{
    tgt_scr();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    if (x0 >= x1 || y0 >= y1)
        return;
    rfill(x0, y0, x1, y1, XC(c), 0);
    gdi_dirty(x0, y0, x1, y1);
}

static PIX getpx(short x, short y)
{
    BYTE c = 0, p, m = 0x80 >> (x & 7);
    WORD o = y * tpitch + (x >> 3);
    if (tnp >= 16)
        return DGET(tnp, row8(y), x);
    if (tnp == 8)
        return row8(y)[x];
    if (tnp == 1)
        return (TBR(0, y)[x >> 3] & m) ? PWHITE : 0;
    DB(x, y, x + 1, y + 1);
    for (p = 0; p < 4; p++) {
        PL(p);
        if (tb[p][o] & m)
            c |= 1 << p;
    }
    return c;
}

/* gdi_TEXT ist voll: Zeichen und Text im zweiten Codesegment */
#pragma code_seg("GDI2_TEXT")
/* n Zeilen zu je w Byte mit dem Muster hi:lo fuellen (256 Farben: Byte
   viermal, High Color: Wort zweimal, True Color: Punkt), pitch Byte bis
   zur naechsten Zeile. Ueber span kostete jede Zeile auf dem 286 mehr als
   das Schreiben selbst (Programmstart mit 256 Farben: 10-13 %). Ohne
   CPU386 zaehlt nur lo. */
void rect_pat(BYTE FAR *d, WORD n, WORD w, WORD pitch, WORD lo, WORD hi);
#ifdef CPU386
#pragma aux rect_pat = "push ax" "mov ax,cx" 0x66 0xC1 0xE0 0x10 "pop ax" \
    "mov cx,si" 0xC1 0xE9 0x02 "push di" 0xF3 0x66 0xAB "mov cx,si" \
    0x83 0xE1 0x03 "shr cx,1" "rep stosw" "adc cx,cx" "rep stosb" \
    "pop di" "add di,dx" "dec bx" 0x75 0xE4 \
    parm [es di] [bx] [si] [dx] [ax] [cx] modify [ax bx cx di];
#else
#pragma aux rect_pat = "mov cx,si" "shr cx,1" "push di" "rep stosw" \
    "adc cx,cx" "rep stosb" "pop di" "add di,dx" "dec bx" 0x75 0xEF \
    parm [es di] [bx] [si] [dx] [ax] [cx] modify [bx cx di];
#endif
/* Rechteck ab 8 Bit je Punkt setzen (rfill, ohne Streifen-Bitmaps), auf
   dem Schirm je Segment des Schattenbilds ein Stueck. -> 0: nicht hier */
static int fillpx(short x0, short y0, short x1, short y1, PIX c)
{
    WORD k, w, lo = (WORD)c, hi = lo, pit = tscr ? rowb : tpitch;
    BYTE sh = tnp == 8 ? 0 : tnp == 16 ? 1 : 2;
    if (y0 < 0) y0 = 0;                 /* letzte Sicherung wie in span  */
    if (x0 < 0) x0 = 0;
    if (y1 > th) y1 = th;
    if (x1 > tw) x1 = tw;
    if (x0 >= x1 || y0 >= y1)
        return 1;
    if (sh == 0)
        lo = hi = (WORD)((lo & 0xFF) | (lo << 8));
    else if (sh == 2) {
#ifdef CPU386
        hi = (WORD)(c >> 16);
#else
        return 0;
#endif
    }
    w = (WORD)(x1 - x0) << sh;
    for (; y0 < y1; y0 += k) {
        k = y1 - y0;
        if (tscr) {
            WORD m = (1 << s8sh) - (y0 & ((1 << s8sh) - 1));
            if (m < k)
                k = m;
        }
        rect_pat(row8(y0) + ((WORD)x0 << sh), k, w, pit, lo, hi);
    }
    return 1;
}
/* 256 Farben: vier Punkte (halbes Byte einer Zeichenzeile) -> zwei Worte in
   den Farben fg/bg; vorher Punkt fuer Punkt, auf dem 286 64-82 % der Zeit
   beim Oeffnen, Verschieben und Rollen von Fenstern (22.12.2026,
   docs/OPTIMIERUNG.md). Mit fg 0, bg FFh ist es die Maske fuer
   durchsichtigen Text. */
static WORD g8t[32], g8k;
static BYTE g8ok;
static void g8_tab(BYTE fg, BYTE bg)
{
    WORD i, k = (WORD)(fg | ((WORD)bg << 8));
    BYTE *t = (BYTE *)g8t;
    if (g8ok && g8k == k)
        return;
    g8ok = 1;
    g8k = k;
    for (i = 0; i < 16; i++) {
        *t++ = i & 8 ? fg : bg;
        *t++ = i & 4 ? fg : bg;
        *t++ = i & 2 ? fg : bg;
        *t++ = i & 1 ? fg : bg;
    }
}
void g8_rows(const WORD *tab, const BYTE *g, BYTE FAR *d, WORD n, WORD rest);   /* gcrt.asm */
#pragma aux g8_rows "g8_rows_" far parm [bx] [si] [es di] [cx] [dx] modify exact [ax cx si di];
void bd_col(const BYTE FAR *src, BYTE FAR *d, WORD pitch, WORD n, WORD shm);
#pragma aux bd_col "bd_col_" far parm [dx si] [es di] [bx] [ax] [cx] modify exact [ax dx si di];
static BYTE g8g[16];                    /* ein Zeichen fuer g8_rows      */
#define G8H(b)  (g8t + (((b) & 0xF0) >> 3))     /* linke vier Punkte     */
#define G8L(b)  (g8t + (((b) & 0x0F) << 1))     /* rechte vier Punkte    */
/* acht Punkte bei w: gesetzte Bits in Farbe c (cc = c | c << 8), der Rest
   bleibt (Tabelle mit g8_tab(0, 0xFF)) */
#define G8PUT(w, b, cc) do { const WORD *t_ = G8H(b); \
        (w)[0] = ((w)[0] & t_[0]) | ((cc) & ~t_[0]); \
        (w)[1] = ((w)[1] & t_[1]) | ((cc) & ~t_[1]); \
        t_ = G8L(b); \
        (w)[2] = ((w)[2] & t_[0]) | ((cc) & ~t_[0]); \
        (w)[3] = ((w)[3] & t_[1]) | ((cc) & ~t_[1]); } while (0)

/* Direktzeichnen: Zeichen ueber Set/Reset bzw. Schreibmodus 3. Deckend:
   Ebenen, in denen Vorder- und Hintergrund gleich sind, kommen aus
   Set/Reset; die mit Vordergrund 1 bekommen die Zeichenbits, die mit
   Hintergrund 1 die umgekehrten - meist ein Schreibzugriff je Zeile fuer
   alle Ebenen (schwarz auf grau/weiss). Durchsichtig: Modus 3, die
   Zeichenbits waehlen zwischen Vordergrund und Latch (Bildschirm). Nur
   Teilbytes (Zeichen nicht auf 8 ausgerichtet, beschnitten) lesen vorher
   das Byte (Latches). */
void latch(BYTE FAR *d);                /* Byte lesen: laedt die Latches */
#pragma aux latch = "mov al,es:[di]" parm [es di] modify [al];
static void dg_pass(BYTE FAR *d, short r0, short r1, const WORD FAR *gw, BYTE hi,
                    BYTE cell, BYTE inv)
{
    short r;
    for (r = r0; r < r1; r++, d += 80) {
        BYTE g = (BYTE)(hi ? gw[r] >> 8 : gw[r]);
        if (cell != 0xFF)
            latch(d);
        *d = inv ? (BYTE)~g : g;
    }
}
static void dglyph(short x, short y, short r0, short r1, const WORD FAR *gw,
                   const BYTE FAR *cellk, const short FAR *bxk, BYTE nk,
                   BYTE fg, BYTE bg, BYTE opaque)
{
    BYTE j, A = 0, B = 0, C = 0, m1 = 0, m2 = 0, inv1 = 0;
    short r;
    vdef = 0;
    cpl = -1;
    GCW(3, 0);
    GCW(0, fg);
    if (opaque) {
        A = (BYTE)(fg & ~bg & 15);
        B = (BYTE)(~fg & bg & 15);
        C = (BYTE)(~(fg ^ bg) & 15);
        GCW(5, 0);
        GCW(1, C);
        m1 = A ? (BYTE)(A | C) : (BYTE)(B | C);
        inv1 = !A;
        m2 = A ? B : 0;
    } else {
        GCW(5, 3);
        SQW(2, 0x0F);
    }
    for (j = 0; j < nk; j++) {
        BYTE cell = cellk[j], hi = !bxk[j];
        BYTE FAR *d = (BYTE FAR *)MKFP(phys, (WORD)(y + r0) * 80 + (x >> 3) + bxk[j]);
        GCW(8, cell);
        if (!opaque) {
            for (r = r0; r < r1; r++, d += 80) {
                BYTE g = (BYTE)(hi ? gw[r] >> 8 : gw[r]);
                if (g & cell) {
                    latch(d);
                    *d = g;
                }
            }
            continue;
        }
        SQW(2, m1);
        dg_pass(d, r0, r1, gw, hi, cell, inv1);
        if (m2) {
            SQW(2, m2);
            dg_pass(d, r0, r1, gw, hi, cell, 1);
        }
    }
}

/* ein Zeichen (8 Punkte breit) bei x/y, nur innerhalb cx0..cx1/cy0..cy1 */
static void glyph(short x, short y, BYTE ch, PIX fg, PIX bg, BYTE opaque,
                  short cx0, short cy0, short cx1, short cy1)
{
    short r, r0 = 0, r1 = FONT_H, k, sh = x & 7;
    BYTE FAR *g;
    WORD p;
    if (x >= cx1 || x + 8 <= cx0 || y >= cy1 || y + FONT_H <= cy0)
        return;
    if (y < cy0) r0 = cy0 - y;
    if (y + FONT_H > cy1) r1 = cy1 - y;
    g = fsel ? MKFP(fsel, ch * 16) : 0;
    if (acq_o)                          /* ohne Zeichensatz: aus dem Schatten */
    {
        acq_put(x, y, g, 8, g ? FONT_H : 999, 1);
        return;
    }
    if (tnp >= 16) {
        short a = x < cx0 ? cx0 - x : 0, e = x + 8 > cx1 ? cx1 - x : 8;
        for (r = r0; r < r1; r++) {
            BYTE bits = g ? g[r] : (BYTE)((r == 0 || r == 15) ? 0xFF : 0x81);
            BYTE FAR *d = row8(y + r);
            for (k = a; k < e; k++)
                if (bits & (0x80 >> k))
                    DPUT(tnp, d, x + k, fg);
                else if (opaque)
                    DPUT(tnp, d, x + k, bg);
        }
        return;
    }
    if (tnp == 8) {
        short a = x < cx0 ? cx0 - x : 0, e = x + 8 > cx1 ? cx1 - x : 8;
        if (g && a == 0 && e == 8) {    /* ganz sichtbar: Worte          */
            BYTE FAR *q = row8(y + r0) + x;
            BYTE eins = SELOF(row8(y + r1 - 1)) == SELOF(q);    /* ein Segment */
            WORD cc = (WORD)((BYTE)fg | ((WORD)(BYTE)fg << 8));
            if (opaque)
                g8_tab((BYTE)fg, (BYTE)bg);
            else
                g8_tab(0, 0xFF);
            if (opaque && eins) {
                fmemcpy(g8g, g, 16);
                g8_rows(g8t, g8g + r0, q, r1 - r0, tpitch - 8);
                return;
            }
            for (r = r0;;) {
                WORD FAR *w = (WORD FAR *)q;
                BYTE b = g[r];
                if (opaque) {
                    const WORD *t = G8H(b);
                    w[0] = t[0];
                    w[1] = t[1];
                    t = G8L(b);
                    w[2] = t[0];
                    w[3] = t[1];
                } else if (b)
                    G8PUT(w, b, cc);
                if (++r >= r1)
                    break;
                if (eins)
                    q += tpitch;
                else
                    q = row8(y + r) + x;
            }
            return;
        }
        for (r = r0; r < r1; r++) {
            BYTE bits = g ? g[r] : (BYTE)((r == 0 || r == 15) ? 0xFF : 0x81);
            BYTE FAR *d = row8(y + r) + x;
            for (k = a; k < e; k++)
                if (bits & (0x80 >> k))
                    d[k] = (BYTE)fg;
                else if (opaque)
                    d[k] = (BYTE)bg;
        }
        return;
    }
    if (fg > 15 && tnp != 1) fg = i16[(BYTE)fg];
    if (bg > 15 && tnp != 1) bg = i16[(BYTE)bg];
    /* Zellen, Beschnitt und Ebenenwerte haengen nicht von der Zeile ab;
       die verschobenen Zeilen einmal je Zeichen, dann Ebene fuer Ebene */
    {
        BYTE cellk[2], nk = 0, j;
        short bxk[2];
        WORD gw[FONT_H];
        for (k = 0; k < 2; k++) {
            short bx = (x >> 3) + k, px0 = bx * 8, px1 = px0 + 8, a, e;
            if (k == 1 && !sh)
                break;
            if (bx < 0 || bx >= (short)tpitch)
                continue;
            a = px0 < cx0 ? cx0 : px0;
            e = px1 > cx1 ? cx1 : px1;
            if (a >= e)
                continue;
            cellk[nk] = (BYTE)((k ? (BYTE)(0xFF << (8 - sh)) : (BYTE)(0xFF >> sh)) &
                               (0xFF >> (a - px0)) & (0xFF << (px1 - e)));
            bxk[nk] = k;
            nk++;
        }
        for (r = r0; r < r1; r++)       /* Zeile: Byte 1 links, Byte 0 rechts */
            gw[r] = (WORD)(g ? g[r] : (BYTE)((r == 0 || r == 15) ? 0xFF : 0x81)) << (8 - sh);
        if (tscr && gdir) {
            dbeg(x, y + r0, x + 8, y + r1);
            dglyph(x, y, r0, r1, (WORD FAR *)gw, (BYTE FAR *)cellk, (short FAR *)bxk,
                   nk, (BYTE)fg, (BYTE)bg, opaque);
            return;
        }
        for (p = 0; p < tnp; p++) {
            BYTE fon = tnp == 1 ? pmono(fg) : (fg >> p) & 1;
            BYTE bon = tnp == 1 ? pmono(bg) : (bg >> p) & 1;
            PL(p);
            for (j = 0; j < nk; j++) {
                BYTE cell = cellk[j], hi = !bxk[j];
                BYTE FAR *d = TBR(p, y + r0) + (x >> 3) + bxk[j];
                WORD pt = tpitch;
                if (TBAND) {                    /* Streifen: Zeile fuer Zeile */
                    for (r = r0; r < r1; r++) {
                        BYTE fm = (BYTE)(hi ? gw[r] >> 8 : gw[r]) & cell;
                        d = TBR(0, y + r) + (x >> 3) + bxk[j];
                        if (opaque)
                            *d = (BYTE)((*d & ~cell) | (fon ? fm : (BYTE)(cell & ~fm)));
                        else if (fm)
                            *d = fon ? (BYTE)(*d | fm) : (BYTE)(*d & ~fm);
                    }
                    continue;
                }
                if (opaque && fon == bon) {     /* ganze Zelle eine Farbe */
                    for (r = r0; r < r1; r++, d += pt)
                        *d = fon ? (BYTE)(*d | cell) : (BYTE)(*d & ~cell);
                } else if (opaque) {
                    for (r = r0; r < r1; r++, d += pt) {
                        BYTE fm = (BYTE)(hi ? gw[r] >> 8 : gw[r]) & cell;
                        *d = (BYTE)((*d & ~cell) | (fon ? fm : (BYTE)(cell & ~fm)));
                    }
                } else if (fon) {
                    for (r = r0; r < r1; r++, d += pt)
                        *d |= (BYTE)(hi ? gw[r] >> 8 : gw[r]) & cell;
                } else {
                    for (r = r0; r < r1; r++, d += pt)
                        *d &= (BYTE)~((BYTE)(hi ? gw[r] >> 8 : gw[r]) & cell);
                }
            }
        }
    }
}

/* 1-Bit-Bitmap (w x h, pitch Bytes je Zeile) bei x/y in Farbe fg,
   nur innerhalb cx0..cx1/cy0..cy1 (TrueType-Zeichen) */
WORD g8b[2];                            /* fuer g8_bits: Bytes je Zeile |
                                           Maske des letzten << 8, Sprung */
void g8_bits(const BYTE FAR *src, BYTE FAR *d, WORD n, WORD cc);        /* gcrt.asm */
#pragma aux g8_bits "g8_bits_" far parm [dx si] [es di] [cx] [ax] modify exact [ax bx cx dx si di];
static void bits_draw(short x, short y, const BYTE FAR *src, WORD w, WORD h, WORD pitch,
                      PIX fg, short cx0, short cy0, short cx1, short cy1)
{
    short r, k, p, sh = x & 7;
    if (acq_o) {
        acq_put(x, y, src, w, h, pitch);
        return;
    }
    if (tnp >= 16) {
        for (r = 0; r < (short)h; r++) {
            short yy = y + r, px;
            BYTE FAR *d;
            const BYTE FAR *q;
            BYTE b = 0;
            if (yy < cy0 || yy >= cy1)
                continue;
            d = row8(yy);
            q = src + r * pitch;
            for (k = 0; k < (short)w; k++, b <<= 1) {
                if (!(k & 7) && (b = *q++) == 0) {
                    k += 7;             /* leeres Byte                   */
                    continue;
                }
                px = x + k;
                if ((b & 0x80) && px >= cx0 && px < cx1)
                    DPUT(tnp, d, px, fg);
            }
        }
        return;
    }
    if (tnp == 8) {                     /* Worte je halbes Byte          */
        WORD cc = (WORD)((BYTE)fg | ((WORD)(BYTE)fg << 8));
        short r1 = y + (short)h > cy1 ? cy1 - y : (short)h, a, e, k1;
        r = y < cy0 ? cy0 - y : 0;
        a = x < cx0 ? cx0 - x : 0;      /* sichtbare Spalten a..e-1      */
        e = x + (short)w > cx1 ? cx1 - x : (short)w;
        if (r >= r1 || a >= e)
            return;
        src += r * pitch;
        if (!a && e == (short)w && pitch == (WORD)((w + 7) >> 3)) {     /* Glyphen */
            BYTE lm = (BYTE)(0xFF00u >> (w & 7));   /* Bits im letzten Byte */
            g8b[0] = pitch | (lm ? (WORD)lm << 8 : 0xFF00u);
            g8b[1] = (tscr ? rowb : tpitch) - pitch * 8;
            for (; r < r1; r += k) {    /* bis zum Ende des Streifens     */
                k = r1 - r;
                if (tscr) {
                    WORD m = (1 << s8sh) - ((WORD)(y + r) & ((1 << s8sh) - 1));
                    if (m < (WORD)k)
                        k = m;
                } else if (TBAND)
                    k = 1;
                g8_bits(src, row8(y + r) + x, k, cc);
                src += k * pitch;
            }
            return;
        }
        g8_tab(0, 0xFF);                /* angeschnitten: Randbytes mit   */
        k1 = (e - 1) >> 3;              /* Maske, bis 24.12.2026 ging das */
        for (; r < r1; r++, src += pitch) {     /* Punkt fuer Punkt        */
            BYTE FAR *d = row8(y + r) + x + (a & ~7);
            for (k = a >> 3; k <= k1; k++, d += 8) {
                BYTE b = src[k];
                if (!b)
                    continue;
                if (k == a >> 3)
                    b &= (BYTE)(0xFF >> (a & 7));
                if (k == k1)
                    b &= (BYTE)(0xFF00u >> (((e - 1) & 7) + 1));
                if ((k << 3) >= a && (k << 3) + 8 <= e) {
                    WORD FAR *q = (WORD FAR *)d;
                    G8PUT(q, b, cc);
                } else {
                    BYTE FAR *q = d;
                    for (; b; b <<= 1, q++)     /* nie ueber den Rand    */
                        if (b & 0x80)
                            *q = (BYTE)fg;
                }
            }
        }
        return;
    }
    if (fg > 15 && tnp != 1) fg = i16[(BYTE)fg];
    if (tscr && gdir) {                 /* Schreibmodus 3: Bits waehlen  */
        dbeg(x, y, x + (short)w, y + (short)h);    /* Vordergrund/Latch */
        mode3((BYTE)fg);
    }
    if (tscr && gdir && x >= 0 && x >= cx0 && x + (short)w <= cx1 && x + (short)w <= SCR_W) {
        short r1 = y + (short)h > cy1 ? cy1 - y : (short)h, nb = (short)((w + 7) >> 3);
        BYTE lm = (BYTE)(w & 7 ? 0xFF << (8 - (w & 7)) : 0xFF);
        r = y < cy0 ? cy0 - y : 0;
        src += r * pitch;
        if (r < r1)                     /* kein Beschnitt: Spalte fuer   */
            for (k = 0; k < nb; k++)    /* Spalte, je zwei Zielbytes     */
                bd_col(src + k, tb[0] + (y + r) * tpitch + (x >> 3) + k, pitch, r1 - r,
                       (WORD)(8 - sh) | (k == nb - 1 ? (WORD)lm << 8 : 0xFF00U));
        return;
    }
    for (r = 0; r < (short)h; r++) {
        short yy = y + r;
        WORD o;
        if (yy < cy0 || yy >= cy1)
            continue;
        o = yy * tpitch;
        for (k = 0; k < (short)pitch; k++) {
            BYTE bits = src[r * pitch + k], half;
            short bx0 = ((x + k * 8) >> 3);
            if (!bits)
                continue;
            if (k == (short)pitch - 1 && (w & 7))
                bits &= (BYTE)(0xFF << (8 - (w & 7)));
            for (half = 0; half < 2; half++) {
                short bx = bx0 + half, px0 = bx * 8, px1 = px0 + 8, a, e;
                BYTE fm, cm;
                if (half && !sh)
                    break;
                if (bx < 0 || bx >= (short)tpitch)
                    continue;
                fm = half ? (BYTE)(bits << (8 - sh)) : (BYTE)(bits >> sh);
                a = px0 < cx0 ? cx0 : px0;
                e = px1 > cx1 ? cx1 : px1;
                if (a >= e)
                    continue;
                cm = (BYTE)((0xFF >> (a - px0)) & (0xFF << (px1 - e)));
                fm &= cm;
                if (!fm)
                    continue;
                if (tscr && gdir) {
                    BYTE FAR *d = tb[0] + o + bx;
                    latch(d);
                    *d = fm;
                    continue;
                }
                for (p = 0; p < tnp; p++) {
                    BYTE FAR *d = TBR(p, yy) + bx;
                    BYTE on = tnp == 1 ? pmono(fg) : (fg >> p) & 1;
                    PL(p);
                    *d = on ? (BYTE)(*d | fm) : (BYTE)(*d & ~fm);
                }
            }
        }
    }
}

/* n Zeichen ab x/y innerhalb *c. art: TX_ANSI, TX_OEM (feste Breite) oder
   TX_PROP (dc_ptext, nur durchsichtig) -> x hinter dem letzten Zeichen.
   Beim Direktzeichnen (16 Farben) entsteht der ganze Text erst im
   Speicher (tx_*), dann Zeile fuer Zeile auf die Karte - Zeichen fuer
   Zeichen kostete je Zeichen das volle Umstellen der Register und jedes
   Byte einen Lesezugriff (auf dem 286 siebenmal so lange wie Windows) */
#define TX_ANSI 0
#define TX_OEM  1
#define TX_PROP 2
#define TX_OFF  (W78_OFF + 4 * 84)      /* Zeilenpuffer 16 x 84 in rb_sel */
static BYTE pwt[256], pch(BYTE ch), padv(BYTE v);
void cp16(const BYTE FAR *g, BYTE FAR *d);
#pragma aux cp16 = "push ds" "mov ds,dx" "mov cx,8" "rep movsw" "pop ds" \
    parm [dx si] [es di] modify exact [cx si di];
static short tx_c0, tx_nb;              /* erste Bytespalte, Spalten     */
/* 16 Zeilen eines Zeichens einodern, um cl verschoben (Wort) bzw. ohne
   Verschiebung (Byte) - die innerste Schleife der Textausgabe */
void tx_or16(const BYTE FAR *g, BYTE FAR *q, WORD sh);
#pragma aux tx_or16 "tx_or16_" far parm [dx si] [es di] [cx] modify exact [ax si];
void tx_or8(const BYTE FAR *g, BYTE FAR *q);
#pragma aux tx_or8 "tx_or8_" far parm [dx si] [es di] modify exact [ax si];
/* setzen statt einodern */
void tx_set8(const BYTE FAR *g, BYTE FAR *q);
#pragma aux tx_set8 "tx_set8_" far parm [dx si] [es di] modify exact [ax si];
static void tx_put(short x, BYTE ch)    /* Zeichen in den Zeilenpuffer   */
{
    const BYTE FAR *g = (const BYTE FAR *)MKFP(fsel, (WORD)ch << 4);
    short j = (x >> 3) - tx_c0;
    BYTE sh = (BYTE)(x & 7), r;
    BYTE FAR *q = (BYTE FAR *)MKFP(rb_sel, TX_OFF + j);
    if (j < -1 || j >= tx_nb)
        return;
    if (j >= 0) {                       /* Zeilen sind 84 breit, tx_nb   */
        if (sh)                         /* hoechstens 80: Byte j + 1 darf */
            tx_or16(g, q, 8 - sh);      /* ueberstehen                   */
        else
            tx_or8(g, q);
    } else if (sh)                      /* nur die rechte Haelfte        */
        for (r = 0, q++; r < FONT_H; r++, q += 84)
            *q |= (BYTE)(g[r] << (8 - sh));
}
void vnots(const BYTE FAR *s, BYTE FAR *d, WORD n);     /* umgekehrte Bits */
#pragma aux vnots = "push ds" "mov ds,dx" "l1: lodsb" "not al" "stosb" "loop l1" "pop ds" \
    parm [dx si] [es di] [cx] modify [ax si di cx];
/* Zeilen r0..r1-1 des Puffers auf die Karte (Register stehen): Randbytes
   mit Maske (Latches), Mitte am Stueck */
/* Randbyte in n Zeilen (ah = FFh: umgekehrt), XCHG laedt die Latches */
#pragma aux tx_edge = "push ds" "mov ds,dx" \
    "l1: mov al,[si]" "xor al,ah" "xchg es:[di],al" "add si,84" "add di,80" "loop l1" \
    "pop ds" parm [dx si] [es di] [cx] [ax] modify exact [ax cx si di];
void tx_edge(const BYTE FAR *q, BYTE FAR *d, WORD n, WORD inv);
/* ganze Bytes der Zeilen, bx je Zeile; ah = Zeilen, al = 84 - bx */
#pragma aux tx_mid = "push ds" "mov ds,dx" "mov dx,ax" "xor ah,ah" \
    "l1: mov cx,bx" "shr cx,1" "rep movsw" "adc cx,cx" "rep movsb" \
    "add si,ax" "add di,ax" "sub di,4" "dec dh" "jnz l1" \
    "pop ds" parm [dx si] [es di] [bx] [ax] modify exact [ax cx dx si di];
void tx_mid(const BYTE FAR *q, BYTE FAR *d, WORD n, WORD k);
static void tx_pass(short y, short r0, short r1, BYTE mf, BYTE ml, BYTE inv)
{
    short r, a = 0, e = tx_nb, k;
    for (k = 0; k < 2; k++) {
        BYTE m = k ? ml : mf;
        short j = k ? tx_nb - 1 : 0;
        if (m == 0xFF || (k && tx_nb == 1))
            continue;
        if (k) e--; else a++;
        GCW(8, m);
        tx_edge((const BYTE FAR *)MKFP(rb_sel, TX_OFF + r0 * 84 + j),
                (BYTE FAR *)MKFP(phys, (WORD)(y + r0) * 80 + tx_c0 + j),
                r1 - r0, inv ? 0xFF00u : 0);
    }
    if (a >= e)
        return;
    GCW(8, 0xFF);
    if (!inv) {
        tx_mid((const BYTE FAR *)MKFP(rb_sel, TX_OFF + r0 * 84 + a),
               (BYTE FAR *)MKFP(phys, (WORD)(y + r0) * 80 + tx_c0 + a), e - a,
               ((WORD)(r1 - r0) << 8) | (BYTE)(84 - (e - a)));
        return;
    }
    for (r = r0; r < r1; r++) {
        BYTE FAR *d = (BYTE FAR *)MKFP(phys, (WORD)(y + r) * 80 + tx_c0 + a);
        const BYTE FAR *q = (const BYTE FAR *)MKFP(rb_sel, TX_OFF + r * 84 + a);
        vnots(q, d, e - a);
    }
}
static void tx_out(short x0, short x1, short y, short r0, short r1, BYTE fg, BYTE bg, BYTE opaque)
{
    BYTE mf = (BYTE)(0xFF >> (x0 & 7)), ml = (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
    if (tx_nb == 1)
        mf &= ml;
    dbeg(x0, y + r0, x1, y + r1);
    vdef = 0;
    cpl = -1;
    GCW(3, 0);
    GCW(0, fg);
    if (opaque) {                       /* Ebenen wie dglyph             */
        BYTE A = (BYTE)(fg & ~bg & 15), B = (BYTE)(~fg & bg & 15), C = (BYTE)(~(fg ^ bg) & 15);
        GCW(5, 0);
        GCW(1, C);
        SQW(2, A ? A | C : B | C);
        tx_pass(y, r0, r1, mf, ml, (BYTE)!A);
        if (A && B) {
            SQW(2, B);
            tx_pass(y, r0, r1, mf, ml, 1);
        }
    } else {                            /* Schreibmodus 3: nur gesetzte  */
        short r, j;
        GCW(5, 3);
        GCW(8, 0xFF);
        SQW(2, 0x0F);
        for (r = r0; r < r1; r++) {
            BYTE FAR *d = (BYTE FAR *)MKFP(phys, (WORD)(y + r) * 80 + tx_c0);
            const BYTE FAR *q = (const BYTE FAR *)MKFP(rb_sel, TX_OFF + r * 84);
            for (j = 0; j < tx_nb; j++) {
                BYTE v = q[j];
                if (!v)
                    continue;
                if (j == 0) v &= mf;
                if (j == tx_nb - 1) v &= ml;
                latch(d + j);
                d[j] = v;
            }
        }
    }
}
static short text_run(short x, short y, LPCSTR s, short n, BYTE art, PIX fg, PIX bg,
                      BYTE opaque, const RECT FAR *c)
{
    short i, r0 = 0, r1 = FONT_H, x0 = x, x1;
    BYTE puf = (BYTE)(tscr && gdir && rb_sel && fsel), vs = 0;
    BYTE f8 = (BYTE)(tnp == 8 && fsel);
    BYTE FAR *q8 = 0, FAR *q9 = 0;
    short rm = 0;                       /* ab Zeile rm naechstes Segment  */
    WORD cc = 0;
    if (art != TX_PROP) {               /* nur Zeichen im Beschnitt      */
        short e = x + n * FONT_W;
        x1 = e;
        if (c->right < e)
            n = c->right <= x ? 0 : (c->right - x + FONT_W - 1) / FONT_W;
        if (c->left > x) {
            i = (c->left - x) / FONT_W;
            if (i > n) i = n;
            s += i; n -= i; x += i * FONT_W;
        }
        if (n <= 0)
            return e;
    } else {
        for (i = 0, x1 = x; i < n; i++)
            x1 += padv(pwt[pch(s[i])]);
        x0 -= 8;
        x1 += 8;
    }
    if (puf) {
        BYTE FAR *q;
        if (x0 < c->left) x0 = c->left;
        if (x0 < 0) x0 = 0;
        if (x1 > c->right) x1 = c->right;
        if (x1 > SCR_W) x1 = SCR_W;
        if (y < c->top) r0 = c->top - y;
        if (y + r0 < 0) r0 = -y;
        if (y + FONT_H > c->bottom) r1 = c->bottom - y;
        if (y + r1 > SCR_H) r1 = SCR_H - y;
        if (x0 >= x1 || r0 >= r1)
            puf = 2;                    /* nichts zu sehen               */
        else {
            tx_c0 = x0 >> 3;
            tx_nb = ((x1 - 1) >> 3) - tx_c0 + 1;
            q = (BYTE FAR *)MKFP(rb_sel, TX_OFF);
            /* feste Breite: alle Zeichen liegen gleich im Byte - erst
               unverschoben ablegen, dann die Zeilen schieben */
            if (art != TX_PROP && x >= 0 && (x >> 3) >= tx_c0 && (x >> 3) + n <= tx_c0 + 82)
                vs = 1;
            for (i = 0; i < FONT_H; i++, q += 84)
                fmemset(q, 0, tx_nb + 2);
        }
    }
    if (f8) {                           /* 256 Farben: einmal je Lauf     */
        if (y < c->top) r0 = c->top - y;
        if (y + FONT_H > c->bottom) r1 = c->bottom - y;
        if (r0 >= r1)
            f8 = 2;                     /* nichts zu sehen               */
        else {
            q8 = row8(y + r0);
            rm = r1;
            if (SELOF(row8(y + r1 - 1)) != SELOF(q8)) {
                while (SELOF(row8(y + --rm - 1)) != SELOF(q8))
                    ;
                q9 = row8(y + rm);
                if (SELOF(row8(y + r1 - 1)) != SELOF(q9))
                    f8 = 0;             /* mehr als zwei Segmente        */
            }
            if (opaque)
                g8_tab((BYTE)fg, (BYTE)bg);
            else {
                cc = (WORD)((BYTE)fg | ((WORD)(BYTE)fg << 8));
                g8b[0] = 0xFF01u;
                g8b[1] = tpitch - 8;
            }
        }
    }
    if (vs) {
        BYTE FAR *q = (BYTE FAR *)MKFP(rb_sel, TX_OFF + (x >> 3) - tx_c0 + ((x & 7) != 0));
        for (i = 0; i < n; i++, q++) {
            BYTE ch = s[i];
            if (art != TX_OEM && ch >= 0x80)
                ch = a2o[ch - 0x80];
            tx_set8((const BYTE FAR *)MKFP(fsel, (WORD)ch << 4), q);
        }
        if (x & 7) {                    /* nach rechts: Zeile fuer Zeile  */
            q = (BYTE FAR *)MKFP(rb_sel, TX_OFF + r0 * 84);
            for (i = r0; i < r1; i++, q += 84)      /* (lag ein Byte rechts) */
                shlrow(q, q, tx_nb, 8 - (x & 7));
        }
        tx_out(x0, x1, y, r0, r1, (BYTE)(fg > 15 ? i16[(BYTE)fg] : fg),
               (BYTE)(bg > 15 ? i16[(BYTE)bg] : bg), opaque);
        return x1;
    }
    for (i = 0; i < n; i++) {
        BYTE ch = s[i], v = 0;
        if (art != TX_OEM && ch >= 0x80)
            ch = a2o[ch - 0x80];
        if (art == TX_PROP)
            v = pwt[ch];
        if (puf == 1)
            tx_put(x - (v >> 4), ch);
        else if (f8 && !puf && x - (v >> 4) >= c->left && x - (v >> 4) + 8 <= c->right) {
            const BYTE FAR *g = (const BYTE FAR *)MKFP(fsel, ((WORD)ch << 4) + r0);
            if (acq_o)
                acq_put(x - (v >> 4), y, (const BYTE FAR *)MKFP(fsel, (WORD)ch << 4), 8, FONT_H, 1);
            else if (f8 == 1) {
                if (opaque) {
                    cp16(g, g8g);
                    g8_rows(g8t, g8g, q8 + x - (v >> 4), rm - r0, tpitch - 8);
                    if (rm < r1)
                        g8_rows(g8t, g8g + (rm - r0), q9 + x - (v >> 4), r1 - rm, tpitch - 8);
                } else {
                    g8_bits(g, q8 + x - (v >> 4), rm - r0, cc);
                    if (rm < r1)
                        g8_bits(g + (rm - r0), q9 + x - (v >> 4), r1 - rm, cc);
                }
            }
        }
        else if (!puf)
            glyph(x - (v >> 4), y, ch, fg, bg, opaque, c->left, c->top, c->right, c->bottom);
        x += art == TX_PROP ? padv(v) : FONT_W;
    }
    if (puf == 1) {
        if (fg > 15) fg = i16[(BYTE)fg];
        if (bg > 15) bg = i16[(BYTE)bg];
        tx_out(x0, x1, y, r0, r1, (BYTE)fg, (BYTE)bg, opaque);
    }
    return art == TX_PROP ? x : x1;
}
#pragma code_seg("gdi_TEXT")

void gfx_text(short x, short y, LPCSTR s, WORD n, BYTE fg, BYTE bg, BYTE opaque)
{
    RECT c;
    tgt_scr();
    c.left = c.top = 0; c.right = SCR_W; c.bottom = SCR_H;
    cpu_on(x, y, x + n * 8, y + FONT_H, 1);
    text_run(x, y, s, (short)n, TX_ANSI, XC(fg), XC(bg), opaque, &c);
    cpu_off();
    gdi_dirty(x, y, x + n * 8, y + FONT_H);
}
WORD gfx_textw(LPCSTR s, WORD n) { (void)s; return n * FONT_W; }

/* ---- Objekte ---------------------------------------------------- */
#define OB_PEN   1
#define OB_BRUSH 2
#define OB_FONT  3
#define OB_BITMAP 4                     /* color = Platz in bm[]         */
#define OB_RGN   5                      /* color = Platz in rg[]         */
/* 1024 Plaetze in eigenem Segment (Kennungen 6000h-6FFCh). Vorher 192
   in DGROUP: Word 6 mit eingebetteter Excel-Tabelle (beide offen)
   brauchte mehr, CreateFontIndirect gab 0 und Excel meldete "Nicht
   genuegend Arbeitsspeicher" (15.12.2026) */
#define NOBJ     1024
static struct gobj { BYTE type, stock, style, width; DWORD color; } FAR * __far ob;
#define HO(i)   ((HGDIOBJ)(0x6000u + ((i) << 2)))
#define OI(h)   ((((WORD)(h)) - 0x6000u) >> 2)
static DWORD __far bm_dim[NOBJ];        /* SetBitmapDimension            */
static int __far ob_lo = 17;            /* darunter ist kein Platz frei   */
static struct gobj FAR *optr(HGDIOBJ h)
{
    WORD i = OI(h);
    if (h < 0x6000u || i >= NOBJ || !ob[i].type)
        return 0;
    return &ob[i];
}
static HGDIOBJ onew(BYTE type, BYTE style, BYTE width, DWORD color)
{
    int i;
    for (i = ob_lo; i < NOBJ; i++)
        if (!ob[i].type) {
            ob_lo = i + 1;
            ob[i].type = type; ob[i].stock = 0; ob[i].style = style;
            ob[i].width = width; ob[i].color = color;
            return HO(i);
        }
    return 0;
}

/* ---- Schriften: LOGFONT je Objekt (50 Byte) in einem eigenen Segment,
   TrueType ueber gui/ttf.c, sonst die eingebaute Systemschrift ---- */
#include "ttf.h"
static WORD lf_sel;
#define LF(i)   ((BYTE FAR *)MKFP(lf_sel, (i) * 50))
#define LFH(i)  (*(short FAR *)LF(i))
/* TrueType-Schrift fuer einen Font-Griff, -1 = eingebaute */
/* Groessen zwischen logischen und Geraeteeinheiten (Abbildungsmodus,
   nur Massstab, Betrag): v * a / b */
static short scl(short v, short a, short b)
{
    long r;
    if (!a || !b)
        return v;
    r = (long)v * (a < 0 ? -a : a) / (b < 0 ? -b : b);
    return (short)r;
}
#define LSX(d, v) ((d)->mm != 1 ? scl(v, (d)->vex, (d)->wex) : (v))   /* logisch -> Geraet */
#define LSY(d, v) ((d)->mm != 1 ? scl(v, (d)->vey, (d)->wey) : (v))
#define DSX(d, v) ((d)->mm != 1 ? scl(v, (d)->wex, (d)->vex) : (v))   /* Geraet -> logisch */
#define DSY(d, v) ((d)->mm != 1 ? scl(v, (d)->wey, (d)->vey) : (v))
/* Schrift des DC als TrueType-Gesicht. Die Hoehe im LOGFONT ist wie
   unter Windows logisch - mit Abbildungsmodus in Geraetepunkte umgerechnet
   (PowerPoint 4 zeichnet die Folie in MM_ANISOTROPIC; der Titel kam sonst
   dreimal zu gross, nur "Tit" passte, und es meldete "Unzureichende
   Systemressourcen. Einige Elemente wurden nicht korrekt gezeichnet") */
struct dcs;
static short dc_lsy(struct dcs FAR *d, short v);
static WORD dc_fkey(struct dcs FAR *d, short FAR *a, short FAR *b);
static int font_tt_(HGDIOBJ f, BYTE FAR * FAR *lfo, struct dcs FAR *d);
static HGDIOBJ dc_pfont(struct dcs FAR *d, HGDIOBJ f);
static int dc_pface(struct dcs FAR *d, int fc, BYTE pf);
static short dc_pht(struct dcs FAR *d, short ht, LPCSTR nm);
#define font_tt(f, lfo) font_tt_(f, lfo, d)
static int font_tt_(HGDIOBJ f, BYTE FAR * FAR *lfo, struct dcs FAR *d)
{
    WORD i;
    BYTE FAR *l;
    int fc;
    short ht, ka, kb;
    WORD kp;
    if (d)                              /* Drucker: Grundschrift (print.c) */
        f = dc_pfont(d, f);
    i = OI(f);
    if (!lf_sel || f < 0x6000u || i >= NOBJ || ob[i].type != OB_FONT || (ob[i].stock && i != 12))
        return -1;
    l = LF(i);
    if (lfo)
        *lfo = l;
    if (!l[18])
        return -1;
    if (d) {
        kp = dc_fkey(d, &ka, &kb);
        if ((fc = tt_memo(f, ka, kb, kp)) >= 0) {
            tt_rqwt = *(short FAR *)(l + 8) ? *(short FAR *)(l + 8) : 400;
            return fc;
        }
    }
    fc = tt_find((LPCSTR)(l + 18), (BYTE)((*(short FAR *)(l + 8) >= 600) | (l[10] ? 2 : 0)));
    tt_rqras = tt_lras;
    if (d)                              /* Drucker: keine Rasterschriften */
        fc = dc_pface(d, fc, l[17]);
    if (fc < 0)
        return -1;
    ht = *(short FAR *)l;
    if (d && ht) {
        short a = ht < 0 ? -ht : ht;
        a = dc_lsy(d, a);
        if (!a)
            a = 1;
        ht = ht < 0 ? -a : a;
    }
    if (d)
        ht = dc_pht(d, ht, (LPCSTR)(l + 18));
    tt_rqwt = *(short FAR *)(l + 8) ? *(short FAR *)(l + 8) : 400;
    fc = tt_realize(fc, ht,                     /* Bit 0 fett, 1 kursiv nachbilden */
                    (BYTE)((*(short FAR *)(l + 8) >= 600 && !(tt_facestyle(fc) & 1)) |
                           (l[10] && !(tt_facestyle(fc) & 2) ? 2 : 0)));
    if (d && fc >= 0)
        tt_memo_set(f, ka, kb, kp, fc);
    return fc;
}

/* ---- Regionen: Listen von Rechtecken wie die Beschneidung des DC
   (struct clip, bis NCLIP; was darueber hinaus geht, faellt weg). Fern
   abgelegt (DGROUP voll). Vorher war jede Region ein Rechteck (Differenz
   blieb das ganze Rechteck) - Excel baut den Rahmen der aktiven Zelle als
   "aussen minus innen" und fuellte damit die ganze Zelle schwarz ---- */
void clip_and(struct clip FAR *c, const RECT FAR *r);
/* Regionen: Windows 3.1 kennt keine feste Grenze, Excel 5 haelt nach dem
   Start 24 dauerhaft und braucht fuer jeden Dialog eine weitere (vorher
   NRGN 24: CreateRectRgn scheiterte, Strg+O zeigte keinen Dialog). Die
   Tabelle liegt in einem eigenen Segment, angelegt beim ersten Bedarf
   (als statisches fernes Feld wuchs GUI.EXE um 14 KB). */
#define NRGN 96
static WORD rg_sel;
#define RG(i)   ((struct clip FAR *)MKFP(rg_sel, (i) * sizeof(struct clip)))
static BYTE __far rgu[NRGN];
static struct clip __far rgt1, __far rgt2;      /* Zwischenergebnisse    */
static struct clip FAR *rptr(WORD h)
{
    struct gobj FAR *g = optr(h);
    return g && g->type == OB_RGN ? RG((WORD)g->color) : 0;
}
static short rkind(const struct clip FAR *c)
{
    return c->n ? (c->n > 1 ? 3 : 2) : 1;      /* COMPLEX/SIMPLE/NULL   */
}
static void rcset(struct clip FAR *c, short l, short t, short rr, short b)
{
    c->n = 0;
    if (l < rr && t < b) {
        c->n = 1;
        c->r[0].left = l; c->r[0].top = t; c->r[0].right = rr; c->r[0].bottom = b;
    }
}
static void rbox(const struct clip FAR *c, RECT FAR *r)
{
    short i;
    r->left = r->top = r->right = r->bottom = 0;
    for (i = 0; i < c->n; i++) {
        if (!i || c->r[i].left < r->left) r->left = c->r[i].left;
        if (!i || c->r[i].top < r->top) r->top = c->r[i].top;
        if (!i || c->r[i].right > r->right) r->right = c->r[i].right;
        if (!i || c->r[i].bottom > r->bottom) r->bottom = c->r[i].bottom;
    }
}
static void rcpy(struct clip FAR *d, const struct clip FAR *s)
{
    fmemcpy(d, s, 2 + s->n * sizeof(RECT));
}
/* Rechtecke zusammenfassen, die nebeneinander (gleiche Zeilen) oder
   uebereinander (gleiche Spalten) aneinanderstossen - zwei Haelften
   ergeben wieder SIMPLEREGION wie bei Windows (R_GDI Rgn.OR.nebenan) */
/* naechstes von n Rechtecken ab b, dessen linker Rand r oder oberer Rand u
   ist -> uebrige Plaetze (0 = keins) */
WORD rn_scan(const RECT FAR *b, WORD n, short r, short u);
#pragma aux rn_scan = "jcxz e" \
    "l: cmp es:[bx],ax" "je e" "cmp es:[bx+2],dx" "je e" "add bx,8" "dec cx" "jnz l" "e:" \
    parm [es bx] [cx] [ax] [dx] value [cx] modify exact [bx cx];
static void rnorm(struct clip FAR *c)
{
    short i, j, done = 0;
    while (!done) {
        done = 1;
        for (i = 0; i < c->n; i++) {
            RECT FAR *a = &c->r[i], FAR *b;
            short ar = a->right, ab = a->bottom;
            for (j = 0; ; j++) {        /* nur, was hier anstoesst (6.9)  */
                WORD m = rn_scan(&c->r[j], c->n - j, ar, ab);
                if (!m)
                    break;
                j = c->n - m;
                b = &c->r[j];
                if (i == j)
                    continue;
                if ((a->top == b->top && a->bottom == b->bottom && a->right == b->left) ||
                    (a->left == b->left && a->right == b->right && a->bottom == b->top)) {
                    if (a->right == b->left && a->top == b->top) a->right = b->right;
                    else a->bottom = b->bottom;
                    *b = c->r[--c->n];
                    done = 0;
                    i = c->n;           /* neu beginnen                  */
                    break;
                }
            }
        }
    }
}
/* d += s (Rechtecke anhaengen, soweit Platz) */
static void radd(struct clip FAR *d, const struct clip FAR *s)
{
    short i;
    for (i = 0; i < s->n && d->n < NCLIP; i++)
        d->r[d->n++] = s->r[i];
}
/* d -= s */
static void rsub(struct clip FAR *d, const struct clip FAR *s)
{
    short i;
    for (i = 0; i < s->n && d->n; i++)
        clip_sub(d, &s->r[i]);
}
/* c = c geschnitten mit s (verschoben um dx, dy) */
void clip_isect(struct clip FAR *c, const struct clip FAR *s, short dx, short dy)
{
    short i, k;
    rcpy(&rgt2, c);
    c->n = 0;
    for (k = 0; k < s->n; k++) {
        RECT q = s->r[k];
        q.left += dx; q.right += dx; q.top += dy; q.bottom += dy;
        for (i = 0; i < rgt2.n && c->n < NCLIP; i++) {
            RECT t = rgt2.r[i];
            if (q.left > t.left) t.left = q.left;
            if (q.top > t.top) t.top = q.top;
            if (q.right < t.right) t.right = q.right;
            if (q.bottom < t.bottom) t.bottom = q.bottom;
            if (t.left < t.right && t.top < t.bottom)
                c->r[c->n++] = t;
        }
    }
}
WORD API CreateRectRgn(short l, short t, short r, short b)
{
    WORD i;
    HGDIOBJ o;
    if (!rg_sel && !(rg_sel = seg_new(NRGN * sizeof(struct clip))))
        return 0;
    for (i = 0; i < NRGN && rgu[i]; i++)
        ;
    if (i == NRGN || !(o = onew(OB_RGN, 0, 0, i)))
        return 0;
    rgu[i] = 1;
    rcset(RG(i), l, t, r, b);
    return o;
}
WORD API CreateRectRgnIndirect(const RECT FAR *r)
{
    return CreateRectRgn(r->left, r->top, r->right, r->bottom);
}
void API SetRectRgn(WORD h, short l, short t, short r, short b)
{
    struct clip FAR *p = rptr(h);
    if (p)
        rcset(p, l, t, r, b);
}
/* RGN_AND 1, OR 2, XOR 3, DIFF 4, COPY 5 */
/* Palettengeraet (256 Farben mit Palette, RC_PALETTE) - USER schickt
   dann beim Aktivieren WM_QUERYNEWPALETTE wie Windows */
int gdi_paldev(void) { return b8 && !hc; }

short API CombineRgn(WORD d, WORD a, WORD b, short mode)
{
    struct clip FAR *pd = rptr(d), FAR *pa = rptr(a), FAR *pb = rptr(b);
    if (!pd || !pa || (mode != 5 && !pb))
        return 0;
    rcpy(&rgt1, pa);
    if (mode == 1)
        clip_isect(&rgt1, pb, 0, 0);
    else if (mode == 2) {                       /* a + (b - a)           */
        static struct clip __far x;
        rcpy(&x, pb);
        rsub(&x, pa);
        radd(&rgt1, &x);
    } else if (mode == 3) {                     /* (a - b) + (b - a)     */
        static struct clip __far x;
        rcpy(&x, pb);
        rsub(&x, pa);
        rsub(&rgt1, pb);
        radd(&rgt1, &x);
    } else if (mode == 4)
        rsub(&rgt1, pb);
    rnorm(&rgt1);
    rcpy(pd, &rgt1);
    return rkind(pd);
}
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
extern BYTE gx_hook;
int  gx_ismf(HDC h);
int  gx_isemf(HDC h);
short pal_count(WORD hp);
#define GXMF(h)  (gx_hook && gx_ismf(h))
int  gx_delobj(HGDIOBJ o);
HGDIOBJ gx_lastsel(void);
int  gx_rgnop(HDC h, WORD fn, WORD rgn, HBRUSH b);
int  gx_polypoly(HDC h, const POINT FAR *p, const short FAR *c, short n);
int  gx_textout(HDC h, short x, short y, LPCSTR s, short n);
int  gx_blt(HDC hd, short x, short y, short w, short hh, HDC hs, short sx, short sy,
            short sw, short sh, DWORD rop, int st);
BOOL API FillRgn(HDC dc, WORD rgn, HBRUSH b)
{
    struct clip FAR *p = rptr(rgn);
    short i;
    if (GXMF(dc))
        return gx_rgnop(dc, 0x0228, rgn, b);
    if (!p)
        return 0;
    for (i = 0; i < p->n; i++)
        FillRect(dc, &p->r[i], b);
    return 1;
}

/* Schriften: .FOT/.TTF/.OTF und Rasterschriften (.FON) nimmt ttf.c auf;
   anderes gilt als geladen. Rueckgabe: Zahl der Schriften (0 = Fehler) */
short API AddFontResource(LPCSTR f)
{
    WORD l;
    if (!SELOF(f))                              /* Modulhandle (geladen) */
        return 1;
    l = fstrlen(f);
    if (l > 4 && (!fstricmp(f + l - 4, ".FOT") || !fstricmp(f + l - 4, ".TTF") ||
                  !fstricmp(f + l - 4, ".OTF") || !fstricmp(f + l - 4, ".FON")))
    {
        int k = tt_addres(f);                   /* .FON: Zahl der Groessen */
        return k > 0 ? k : 0;
    }
    tt_addres(f);                               /* .FOT unter anderem Namen */
    return 1;                                   /* (Setup von Access)       */
}
BOOL API RemoveFontResource(LPCSTR f)
{
    return !SELOF(f) || tt_remres(f) >= 0;      /* unbekannt: 0 (R_PR2)  */
}
BOOL API CreateScalableFontResource(WORD hid, LPCSTR fot, LPCSTR ttf, LPCSTR path)
{
    (void)hid;
    return fot && ttf && !tt_mkfot(fot, ttf, SELOF(path) ? path : 0);
}
BOOL API GetRasterizerCaps(WORD FAR *rs, short n)
{
    if (n >= 6) {
        rs[0] = 6;                              /* nSize                */
        rs[1] = tt_nface() ? 3 : 0;             /* TT_AVAILABLE|TT_ENABLED */
        rs[2] = 0;                              /* nLanguageID          */
    }
    return 1;
}
short API GetSpoolJob(short fn, long lp) { (void)fn; (void)lp; return 0; }

short API GetRgnBox(WORD h, LPRECT r)
{
    struct clip FAR *p = rptr(h);
    if (!p)
        return 0;
    rbox(p, r);
    return rkind(p);
}
short API OffsetRgn(WORD h, short x, short y)
{
    struct clip FAR *p = rptr(h);
    short i;
    if (!p)
        return 0;
    for (i = 0; i < p->n; i++) {
        p->r[i].left += x; p->r[i].right += x;
        p->r[i].top += y; p->r[i].bottom += y;
    }
    return rkind(p);
}
BOOL API PtInRegion(WORD h, short x, short y)
{
    struct clip FAR *p = rptr(h);
    short i;
    if (p)
        for (i = 0; i < p->n; i++)
            if (x >= p->r[i].left && x < p->r[i].right &&
                y >= p->r[i].top && y < p->r[i].bottom)
                return 1;
    return 0;
}
/* Rechteck i der Region (fuer user.c/g16x.c), 0 = keins mehr */
int gdi_rgnrect(WORD h, short i, RECT FAR *r)
{
    struct clip FAR *p = rptr(h);
    if (!p || i >= p->n)
        return 0;
    *r = p->r[i];
    return 1;
}
int gdi_rgnbox(WORD h, RECT FAR *r)
{
    struct clip FAR *p = rptr(h);
    if (!p || !p->n)
        return 0;
    rbox(p, r);
    return 1;
}

/* ---- Bitmaps -------------------------------------------------------- */
/* Ebenen hintereinander in einem Segment (Ebene p ab p * pitch * h),
   Zeilen oben zuerst, Zeile = pitch Byte (gerade wie bei Windows) */
#define NBM 512                         /* 128 reichte nicht fuer Word +
                                           WordArt 2 (Office 4.3c, 15.12.2026) */
static HGDIOBJ bm_stock;
static struct bmp { BYTE used, np; WORD w, h, pitch, sel; } FAR * __far bm;   /* NBM, gdi_init */
/* used: 1 ein Segment, 2 vier Ebenen je ein Segment, BM_BAND | sh:
   256 Farben/High Color ueber 64 KB in Streifen zu 2^sh Zeilen (sel =
   Segment mit den Streifen-Selektoren; Anlass: die Uhr blieb bei
   1024x768x16 schwarz, ihr Bild hat ~93 KB) */
#define BM_BAND  0x10
#define ISBAND(b) ((b)->used & BM_BAND)
/* Zeile y einer Streifen-Bitmap: t = Tabelle:sh, Breite pitch */
static BYTE FAR *bandrow(const BYTE FAR *t, WORD y, WORD pitch)
{
    WORD sh = OFFOF(t);
    WORD FAR *v = (WORD FAR *)MKFP(SELOF(t), 0);
    return (BYTE FAR *)MKFP(v[y >> sh], (y & ((1u << sh) - 1)) * pitch);
}
static WORD bmgen;                      /* zaehlt jedes Beschreiben einer Bitmap */
static struct bmp FAR *bptr(HGDIOBJ o)
{
    struct gobj FAR *g = optr(o);
    if (!g || g->type != OB_BITMAP)
        return 0;
    return &bm[(WORD)g->color];
}
/* grosse Bitmaps (ueber 64 KB, z. B. ein Puffer in Bildschirmgroesse wie
   bei Word 6): je Ebene ein eigenes Segment, used = 2, Selektoren in
   bps_sel (4 Worte je Bitmap); sel = Ebene 0 */
static WORD bps_sel;
#define BPS(i)  ((WORD FAR *)MKFP(bps_sel, (WORD)(i) * 8))
static BYTE FAR *bmrow(struct bmp FAR *b, WORD y)
{
    if (ISBAND(b))
        return bandrow((BYTE FAR *)MKFP(b->sel, b->used & 15), y, b->pitch);
    return (BYTE FAR *)MKFP(b->sel, y * b->pitch);
}
static BYTE FAR *bpl(struct bmp FAR *b, WORD p)
{
    if (ISBAND(b))
        return bmrow(b, 0);
    if (b->used == 2)
        return MKFP(BPS(b - bm)[p], 0);
    return MKFP(b->sel, p ? p * b->pitch * b->h : 0);
}
/* wie Windows 3.1: eine neue kompatible Bitmap gleicher Groesse
   bekommt den Speicher der zuletzt geloeschten samt Inhalt (WfW und
   W3.11 gemessen, R_MSG GDI.NeuBitmap; Access 2.0 zeichnet seine
   Symbolleiste ohne fErase in eine neue Bitmap ohne Grund - sonst
   schwarz). Nur Bitmaps in einem Segment. Vier Plaetze: Access legt
   zwischen zwei Leistenbildern kleine Bitmaps an und gibt sie frei
   (Symbole 16x16, zweite Leiste) - mit einem Platz verdraengten die
   das Leistenbild, die Leiste wurde wieder schwarz. */
#define NKEEP 4
static WORD bm_keep[NKEEP], bm_keepsz[NKEEP];   /* [NKEEP-1] = juengste */
static BYTE bm_reuse;                   /* CreateCompatibleBitmap ruft    */
/* dasselbe fuer Streifen-Bitmaps (High/True Color ueber 64 KB): die
   Symbolleiste von Access ist bei 1024x768x32 rund 112 KB gross und
   wurde dort weiter schwarz (vom Nutzer in 86Box gemeldet, Build 2118).
   Zwei Plaetze, Schluessel Zeilen, Zeilenlaenge und Streifenhoehe */
#define NKEEPB 2
static struct { WORD sel, h, pitch; BYTE used; } __far bk_band[NKEEPB];
static void band_del(WORD sel, BYTE used, WORD h)
{
    WORD FAR *v = (WORD FAR *)MKFP(sel, 0);
    WORD p, n = (h + (1u << (used & 15)) - 1) >> (used & 15);
    for (p = 0; p < n; p++)
        seg_del(v[p]);
    seg_del(sel);
}
/* alle frei: Speicher knapp oder ein Programm zu Ende (task_reap) */
void bm_keepfree(void)
{
    WORD k;
    for (k = 0; k < NKEEP; k++)
        if (bm_keep[k]) {
            seg_del(bm_keep[k]);
            bm_keep[k] = 0;
        }
    for (k = 0; k < NKEEPB; k++)
        if (bk_band[k].sel) {
            band_del(bk_band[k].sel, bk_band[k].used, bk_band[k].h);
            bk_band[k].sel = 0;
        }
}
static void bm_segfree(struct bmp FAR *b)
{
    WORD p;
    if (ISBAND(b) && (DWORD)b->pitch * b->h > 0x40000UL)
        band_del(b->sel, b->used, b->h);        /* zu gross zum Behalten: Word
                                                   liess so 1,9 MB liegen */
    else if (ISBAND(b)) {
        if (bk_band[0].sel)
            band_del(bk_band[0].sel, bk_band[0].used, bk_band[0].h);
        for (p = 0; p < NKEEPB - 1; p++) {
            bk_band[p].sel = bk_band[p + 1].sel;
            bk_band[p].h = bk_band[p + 1].h;
            bk_band[p].pitch = bk_band[p + 1].pitch;
            bk_band[p].used = bk_band[p + 1].used;
        }
        bk_band[NKEEPB - 1].sel = b->sel;
        bk_band[NKEEPB - 1].h = b->h;
        bk_band[NKEEPB - 1].pitch = b->pitch;
        bk_band[NKEEPB - 1].used = b->used;
    } else if (b->used == 2)
        for (p = 0; p < 4; p++)
            seg_del(BPS(b - bm)[p]);
    else {
        if (bm_keep[0])
            seg_del(bm_keep[0]);
        for (p = 0; p < NKEEP - 1; p++) {
            bm_keep[p] = bm_keep[p + 1];
            bm_keepsz[p] = bm_keepsz[p + 1];
        }
        bm_keep[NKEEP - 1] = b->sel;
        bm_keepsz[NKEEP - 1] = b->pitch * b->h * (b->np >= 8 ? 1 : b->np);
    }
}
/* Neue Segmente sind genullt, mit Paging erst beim ersten Zugriff: die
   Seite eines Druckers (1 MB bei 300 dpi) kostet so nichts, solange nur
   nach Massen gefragt wird (6.9, docs/OPTIMIERUNG.md B31) */
#ifdef CPU386
#define BM_ZERO(s, n)
#else
#define BM_ZERO(s, n) fmemset(MKFP(s, 0), 0, n)
#endif
static HGDIOBJ bm_new(WORD w, WORD h, BYTE np)
{
    WORD i, pitch;
    unsigned long sz;
    HGDIOBJ o;
    BYTE again = 0;
    if (!w) w = 1;
    if (!h) h = 1;
    if (np == 4)                        /* Farbe: wie der Bildschirm    */
        np = NPC;
    if ((DWORD)w * (np >= 8 ? np >> 3 : 1) > 0xFFF0UL)
        return 0;                       /* eine Zeile ueber 64 KB        */
    pitch = np == 32 ? w * 4 : np == 16 ? w * 2 : np == 8 ? (w + 1) & ~1 : ((w + 15) >> 4) << 1;
    sz = (unsigned long)pitch * h * (np >= 8 ? 1 : np);
    if (sz > 0xFFF0UL && np != 4 && ((np > 1 && np < 8) || (DWORD)pitch * 2 > 0xFFF0UL))
        return 0;
    if (sz > 0xFFF0UL && np == 4 && sz / 4 > 0xFFF0UL)
        return 0;
    for (i = 0; i < NBM && bm[i].used; i++)
        ;
    if (i == NBM) {
        static const char __far t[] = "Bitmap-Tabelle voll ";
        glogfn(t, NBM);
        return 0;
    }
    bmgen++;
nochmal:
    bm[i].used = 1;
    if (sz > 0xFFF0UL && (np >= 8 || np == 1)) {    /* Streifen (auch Druckseite) */
        WORD sh = 0, n, k, r;
        WORD FAR *v;
        while (((DWORD)pitch << (sh + 1)) <= 0xFFF0UL && sh < 14)
            sh++;
        n = (h + (1u << sh) - 1) >> sh;
        for (k = bm_reuse ? NKEEPB : 0; k; k--)  /* juengste passende */
            if (bk_band[k - 1].sel && bk_band[k - 1].h == h &&
                bk_band[k - 1].pitch == pitch &&
                bk_band[k - 1].used == (BYTE)(BM_BAND | sh))
                break;
        if (k) {
            bm[i].sel = bk_band[--k].sel;       /* alter Inhalt bleibt  */
            for (; k; k--) {
                bk_band[k].sel = bk_band[k - 1].sel;
                bk_band[k].h = bk_band[k - 1].h;
                bk_band[k].pitch = bk_band[k - 1].pitch;
                bk_band[k].used = bk_band[k - 1].used;
            }
            bk_band[0].sel = 0;
            bm[i].used = (BYTE)(BM_BAND | sh);
            goto made;
        }
        if (!(bm[i].sel = seg_new(n * 2))) {
            bm_keepfree();
            if (!(bm[i].sel = seg_new(n * 2)))
                goto fail;
        }
        v = (WORD FAR *)MKFP(bm[i].sel, 0);
        for (k = 0; k < n; k++) {
            r = h - (k << sh);
            if (r > (1u << sh))
                r = 1u << sh;
            if (!(v[k] = seg_new(r * pitch))) {
                while (k)
                    seg_del(v[--k]);
                seg_del(bm[i].sel);
                goto fail;
            }
            BM_ZERO(v[k], r * pitch);
        }
        bm[i].used = (BYTE)(BM_BAND | sh);
    } else if (sz > 0xFFF0UL) {                 /* Ebenen einzeln       */
        WORD p, k;
        if (!bps_sel && !(bps_sel = seg_new(NBM * 8)))
            goto fail;
        sz /= 4;
        for (p = 0; p < 4; p++) {
            BPS(i)[p] = seg_new((WORD)sz);
            if (!BPS(i)[p]) {
                for (k = 0; k < p; k++)
                    seg_del(BPS(i)[k]);
                goto fail;
            }
            BM_ZERO(BPS(i)[p], (WORD)sz);
        }
        bm[i].used = 2;
        bm[i].sel = BPS(i)[0];
    } else {
        WORD k = bm_reuse ? NKEEP : 0;          /* juengste passende    */
        while (k && !(bm_keep[k - 1] && bm_keepsz[k - 1] == (WORD)sz))
            k--;
        if (k) {
            bm[i].sel = bm_keep[--k];           /* alter Inhalt bleibt  */
            for (; k; k--) {
                bm_keep[k] = bm_keep[k - 1];
                bm_keepsz[k] = bm_keepsz[k - 1];
            }
            bm_keep[0] = 0;
            goto made;
        }
        bm[i].sel = seg_new((WORD)sz);
        if (!bm[i].sel) {
            bm_keepfree();
            bm[i].sel = seg_new((WORD)sz);
        }
        if (!bm[i].sel)
            goto fail;
        BM_ZERO(bm[i].sel, (WORD)sz);
    }
made:
    bm[i].np = np; bm[i].w = w; bm[i].h = h; bm[i].pitch = pitch;
    o = onew(OB_BITMAP, 0, 0, i);
    if (o)
        bm_dim[OI(o)] = 0;
    if (!o) {
        bm_segfree(&bm[i]);
        goto fail;
    }
    return o;
fail:
    bm[i].used = 0;
    if (!again) {                       /* Zurueckgelegtes freigeben     */
        again = 1;
        bm_keepfree();
        goto nochmal;
    }
    return 0;
}

/* ---- Geraetekontexte ---------------------------------------------- */
/* 64 Plaetze (mehr laesst die Kennung 7xxxh nicht zu: Platz * 4 im
   unteren Byte). Vorher 24 - Word 6 mit eingebetteter Excel-Tabelle
   haelt mit Excel 14 eigene DCs (CS_OWNDC) und 10 Speicher-DCs, dann
   schlug BeginPaint fehl und Word meldete "Der Arbeitsspeicher reicht
   nicht aus, um die Grafik anzuzeigen" (15.12.2026) */
#define NDC 64
struct dcs {
    BYTE  used, paint, ropx, mem;
    BYTE  client;                       /* Ursprung/Clip: Arbeitsbereich */
    WORD  gen;                          /* win_gen bei der letzten Rechnung */
    BYTE  hasp;                         /* prc gilt (BeginPaint)         */
    RECT  prc;                          /* Neuzeichnen, zum Ursprung     */
    HGDIOBJ bmo;                        /* Speicher-DC: gewaehlte Bitmap */
    HWND  hwnd;
    WORD  ccls;                         /* CS_CLASSDC: Klasse + 1        */
    short ox, oy;                       /* Ursprung (Bildschirm)        */
    short wox, woy;                     /* SetWindowOrg                  */
    short vox, voy;                     /* SetViewportOrg                */
    short wex, wey, vex, vey;           /* Ausdehnungen                  */
    BYTE  mm;                           /* Abbildungsmodus               */
    struct clip c;
    HGDIOBJ pen, brush, font;
    DWORD tcol, bcol;
    BYTE  bkmode, rop2;
    short cx, cy;                       /* MoveTo                        */
    WORD  talign;
    short bx, by;                       /* SetBrushOrg                   */
    short jx, jn, je;                   /* SetTextJustification, Fehler  */
    struct dcs FAR *saved;
    HDC   hdl;                          /* eigener Griff (dptr, tgt)     */
};
static struct dcs FAR * __far dcv;     /* NDC Plaetze in eigenem Segment */
/* Druckerkontext = Speicher-DC mit der Seitenbitmap von print.c */
static HGDIOBJ dc_pfont(struct dcs FAR *d, HGDIOBJ f)
{
    return d->mem ? prn_font(d->bmo, f, (BYTE)(f < 0x6000u || OI(f) >= NOBJ || ob[OI(f)].stock)) : f;
}
static int dc_pface(struct dcs FAR *d, int fc, BYTE pf)
{
    return d->mem ? prn_face(d->bmo, fc, pf) : fc;
}
static short dc_pht(struct dcs FAR *d, short ht, LPCSTR nm)
{
    return d->mem ? prn_ht(d->bmo, ht, nm) : ht;
}
static short dc_lsy(struct dcs FAR *d, short v) { return LSY(d, v); }
/* Woran die verwirklichte Schrift ausser am Griff haengt (tt_memo):
   Massstab und Druckerseite (neuer Drucker = neue Schrift, tm_gen) */
static WORD dc_fkey(struct dcs FAR *d, short FAR *a, short FAR *b)
{
    *a = *b = 0;
    if (d->mm != 1) {
        *a = d->vey; *b = d->wey;
    }
    return d->mem && prn_isbm(d->bmo) ? d->bmo : 0;
}
/* Mit SelectClipRgn gewaehlte Region je DC (Geraetepunkte zum Ursprung,
   fern: DGROUP ist voll). Wie Windows gilt sie weiter, wenn der sichtbare
   Bereich neu gerechnet wird - PowerPoint 4 waehlt sie fuer den eigenen
   DC (CS_OWNDC) der Folienansicht schon in WM_CREATE, noch unsichtbar;
   ohne die Kopie blieb der Bereich leer und die Folie ungezeichnet
   ("Unzureichende Systemressourcen") */
static WORD dcrg_sel;                   /* Regionen je DC, bei Bedarf */
#define DCRG(i) ((struct clip FAR *)MKFP(dcrg_sel, (WORD)(i) * sizeof(struct clip)))
static BYTE __far dcrh[NDC];
static void dsv_drop(WORD slot, short from);
void clip_and(struct clip FAR *c, const RECT FAR *r);
/* Kennung mit Generation (Bits 8-11): ein FX-Programm schickt EndPaint/
   ReleaseDC gebuendelt, also spaet - war sein DC inzwischen frei und an
   ein anderes Programm vergeben, traf die alte Kennung dessen DC (Rechner
   aus der Shell gestartet: sein Hintergrund wurde nie geloescht) */
static BYTE __far dgen[NDC];
#define HDCV(i)  ((HDC)(0x7000u + ((WORD)dgen[i] << 8) + ((i) << 2)))
/* Sichtbarer Bereich je Fenster gemerkt, solange kein Fenster Lage, Rang,
   Sichtbarkeit (win_gen) oder Art (cw_gen) aendert: Word und Excel holen
   je Tastendruck mehrere DCs derselben Fenster */
#define NCWC 16
#define CWCR 6                          /* mehr Rechtecke: nicht gemerkt */
WORD __far cw_gen;
static struct cwc { HWND h; WORD gen, sgen; short cl, n; RECT r[CWCR]; } __far cwc[NCWC];
#pragma code_seg("acq_TEXT")            /* gdi_TEXT ist voll            */
static void clip_win(HWND h, int client, struct clip FAR *c)
{
    struct cwc FAR *e = &cwc[((h >> 2) ^ (client ? 8 : 0)) & (NCWC - 1)];
    /* 0 = Bildschirm, wird nie gemerkt (und heisst in e->h: leer): sonst kam
       der Bereich des Fensters, das den Platz zuletzt hatte - der Rahmen beim
       Ziehen war darauf beschnitten und liess Striche stehen */
    if (!h || e->h != h || e->gen != win_gen || e->sgen != cw_gen || e->cl != client) {
        clip_window(h, client, c);
        if (!h)
            return;
        e->h = 0;
        if (c->n > CWCR || !wptr(h))
            return;
        e->gen = win_gen; e->sgen = cw_gen; e->cl = client;
        fmemcpy(&e->n, c, 2 + c->n * sizeof(RECT));
        e->h = h;
        return;
    }
    fmemcpy(c, &e->n, 2 + e->n * sizeof(RECT));
}
#pragma code_seg("gdi_TEXT")
static struct dcs FAR *dptr1(struct dcs FAR *d, WORD i);
static WORD __far dcvo[NDC];            /* Lage jedes DC in dcv           */
/* laeuft in fast jedem GDI-Aufruf: ohne Multiplikation, der seltene Teil
   in dptr1 (6.9) */
static struct dcs FAR *dptr(HDC h)
{
    struct dcs FAR *d;
    if ((h & 0xF003u) != 0x7000u)       /* unteres Byte / 4 < NDC        */
        return 0;
    d = (struct dcs FAR *)MKFP(SELOF(dcv), *(WORD FAR *)((BYTE FAR *)dcvo + ((BYTE)h >> 1)));
    if (d->hdl != h || d->used != 1)    /* Griff samt Generation         */
        return 0;
    if (d->gen == win_gen)
        return d;
    return dptr1(d, (BYTE)h >> 2);
}
static struct dcs FAR *dptr1(struct dcs FAR *d, WORD i)
{
    /* ein gehaltener DC (Write holt ihn einmal beim Start, CS_OWNDC):
       haben sich Fenster bewegt oder gezeigt, Ursprung und Clip neu.
       Ebenso der DC von BeginPaint (dann wieder auf das Neuzeichnen
       beschnitten): ein FX-Programm zeichnet ueber viele Aufrufe, in der
       Zeit kann ein anderes ein Fenster darueber oeffnen - sonst malte es
       hinein (Rechner aus der Shell gestartet) */
    if (d->gen != win_gen && d->hwnd && !d->mem) {
        struct wnd FAR *w = wptr(d->hwnd);
        d->gen = win_gen;
        if (w) {
            d->ox = d->client ? w->cr.left : w->wr.left;
            d->oy = d->client ? w->cr.top : w->wr.top;
            clip_win(d->hwnd, d->client, &d->c);
            if (d->paint && d->hasp) {
                RECT r = d->prc;
                r.left += d->ox; r.right += d->ox;
                r.top += d->oy; r.bottom += d->oy;
                clip_and(&d->c, &r);
            }
            if (dcrh[i])
                clip_isect(&d->c, DCRG(i), d->ox, d->oy);
        }
    }
    return d;
}

void rect_and(RECT FAR *a, const RECT FAR *b);  /* acq.c */

void clip_and(struct clip FAR *c, const RECT FAR *r)
{
    short i, k = 0;
    for (i = 0; i < c->n; i++) {
        RECT t = c->r[i];
        rect_and(&t, r);
        if (t.left < t.right && t.top < t.bottom)
            c->r[k++] = t;
    }
    c->n = k;
}

/* rp() vor tgt(d): PALETTEINDEX und PALETTERGB meinen die Palette
   dieses DC, nicht die des zuletzt bezeichneten (Borland C++ 4.52) */
static PIX rpd(struct dcs FAR *d, DWORD rgb)
{
    pal_cur = d->hdl;
    return rp(rgb);
}
/* Zielflaeche des DC setzen */
/* DIB-Abschnitte (CreateDIBSection, unten) */
static BYTE dsn;                        /* Zahl der DIB-Abschnitte      */
static struct dcs FAR *blt_src;             /* Quelle des laufenden BitBlt  */
static void ds_dst(HGDIOBJ o);
static void ds_src(HGDIOBJ o, short y0, short y1);
static void ds_drop(HGDIOBJ o);
static DWORD ds_bits(HGDIOBJ o);
/* Zeilen, in die nach dem naechsten tgt() gezeichnet wird: nur sie gleicht
   ds_dst ab. Ohne Angabe (0, 0) alle; DS_KEEP: nichts Neues dazu       */
static short __far ds_y0, __far ds_y1;
#define DS_ROWS(a, b) (ds_y0 = (a) - 1, ds_y1 = (b) + 1)
#define DS_KEEP() (ds_y0 = 1, ds_y1 = 0)
static void tgt(struct dcs FAR *d)
{
    struct bmp FAR *b;
    short p;
    pal_cur = d->hdl;                   /* statt HDCV(d - dcv): Division */
    if (dsn && d->mem && d != blt_src)
        ds_dst(d->bmo);
    ds_y0 = ds_y1 = 0;
    if (!d->mem) {
        tgt_scr();
        return;
    }
    if (!(b = bptr(d->bmo)))            /* geloeschte Bitmap: nicht auf  */
        b = bptr(d->bmo = bm_stock);    /* den Bildschirm zeichnen       */
    bmgen++;                            /* Bitmap wird Ziel: Symbolspeicher alt */
    if (b->np >= 8)                     /* keine Ebenen: einmal genuegt  */
        tb[0] = tb[1] = tb[2] = tb[3] = bpl(b, 0);
    else for (p = 0; p < 4; p++)
        tb[p] = bpl(b, p < b->np ? p : 0);
    if (ISBAND(b)) {                    /* row8: tb[0] = 0, tb[1] = Tabelle */
        tb[0] = 0;
        tb[1] = (BYTE FAR *)MKFP(b->sel, b->used & 15);
    }
    tpitch = b->pitch; tw = b->w; th = b->h; tnp = b->np; tscr = 0;
}
static void dc_memclip(struct dcs FAR *d)
{
    struct bmp FAR *b = bptr(d->bmo);
    d->c.n = 1;
    d->c.r[0].left = 0; d->c.r[0].top = 0;
    d->c.r[0].right = b ? b->w : 1; d->c.r[0].bottom = b ? b->h : 1;
}

/* n * m / q gerundet (halbe weg von 0) - wie Windows 3.1 beim Abbilden
   (R_GDI GDI.Map.aniso: 99 * -48 / 100 = -47,52 -> -48) */
DWORD um16(WORD a, WORD b);
#pragma aux um16 = "mul dx" parm [ax] [dx] value [dx ax] modify exact [ax dx];
WORD ud16(DWORD a, WORD b);             /* nur wenn HIWORD(a) < b        */
#pragma aux ud16 = "div bx" parm [dx ax] [bx] value [ax] modify exact [ax dx];
static long mdr(long n, short m, short q)
{
    long p, h;
    if (m == q)                         /* 1:1 - der haeufigste Fall     */
        return n;
    h = q < 0 ? -(long)q : q;
    /* Windows 3.1 rundet mit q >> 1, bei negativem ungeradem Teiler also
       1 mehr: Faktor 1 : -1 trifft den Nachbarpunkt (R_GD2 GDI.Faktor) */
    if (q < 0 && (q & 1)) {
        n *= m;
        return n < 0 ? (((h + 1) >> 1) - n) / h : -(n + ((h + 1) >> 1)) / h;
    }
    if (n == (short)n) {                /* passt in 16 Bit: MUL und DIV, */
        WORD a = n < 0 ? (WORD)-n : (WORD)n;    /* 286 ohne Hilfsroutine */
        DWORD u = um16(a, m < 0 ? (WORD)-m : (WORD)m) + ((WORD)h >> 1);
        if (HIWORD(u) < (WORD)h) {
            a = ud16(u, (WORD)h);
            return ((n < 0) != (m < 0) && n && m) != (q < 0) ? -(long)a : (long)a;
        }
    }
    p = n * m;
    if ((p < 0) != (q < 0))
        return -((p < 0 ? -p : p) + h / 2) / h;
    return ((p < 0 ? -p : p) + h / 2) / h;
}
/* logisch -> Geraet (Bildschirm bzw. Bitmap) */
static short LX(struct dcs FAR *d, short x)
{
    long v;
    if (d->mm == 1 || !d->wex)
        return x - d->wox + d->vox + d->ox;
    v = mdr((long)x - d->wox, d->vex, d->wex);
    return (short)(v + d->vox + d->ox);
}
static short LY(struct dcs FAR *d, short y)
{
    long v;
    if (d->mm == 1 || !d->wey)
        return y - d->woy + d->voy + d->oy;
    v = mdr((long)y - d->woy, d->vey, d->wey);
    return (short)(v + d->voy + d->oy);
}
/* Rechteck logisch -> Geraet, am Rand von 16 Bit festgehalten: StarOffice
   4.0 beschneidet Text auf (x, y, 32765, 32765); mit dem Fensterursprung
   lief das ueber, das Rechteck war leer und der Text fehlte */
short ladd(short a, short b);
#pragma aux ladd = "mov cx,ax" "add ax,dx" "jno l1" "mov ax,7FFFh" "test cx,cx" \
    "jns l2" "neg ax" "jmp l2" "l1: cmp ax,8000h" "jne l2" "inc ax" "l2:" \
    parm [ax] [dx] value [ax] modify exact [ax cx];
static void dev_rect(struct dcs FAR *d, const RECT FAR *r, RECT FAR *q)
{
    if (d->mm == 1 || !d->wex || !d->wey) {
        short x = d->vox + d->ox - d->wox, y = d->voy + d->oy - d->woy;
        q->left = ladd(r->left, x); q->right = ladd(r->right, x);
        q->top = ladd(r->top, y); q->bottom = ladd(r->bottom, y);
        return;
    }
    q->left = LX(d, r->left); q->top = LY(d, r->top);
    q->right = LX(d, r->right); q->bottom = LY(d, r->bottom);
}
static short DX_(struct dcs FAR *d, short x)
{
    long v;
    if (d->mm == 1 || !d->vex)
        return x - d->ox - d->vox + d->wox;
    v = mdr((long)x - d->ox - d->vox, d->wex, d->vex);
    return (short)(v + d->wox);
}
static short DY_(struct dcs FAR *d, short y)
{
    long v;
    if (d->mm == 1 || !d->vey)
        return y - d->oy - d->voy + d->woy;
    v = mdr((long)y - d->oy - d->voy, d->wey, d->vey);
    return (short)(v + d->woy);
}
/* MM_ISOTROPIC: gleicher Massstab in beiden Richtungen (die kleinere
   Viewport-Ausdehnung gilt, Vorzeichen bleiben) */
#pragma code_seg("acq_TEXT")
static void iso_fix(struct dcs FAR *d)
{
    DWORD ax, ay;
    WORD wx, wy, vx, vy;                /* Betraege                      */
    if (d->mm != 7 || !d->wex || !d->wey)
        return;
    wx = d->wex < 0 ? -d->wex : d->wex;  wy = d->wey < 0 ? -d->wey : d->wey;
    vx = d->vex < 0 ? -d->vex : d->vex;  vy = d->vey < 0 ? -d->vey : d->vey;
    ax = um16(vx, wy); ay = um16(vy, wx);   /* vx/wx gegen vy/wy          */
    if (ax < ay) {                      /* Ergebnis < vy: DIV reicht     */
        vy = ud16(ax, wx);
        d->vey = (short)(d->vey < 0 ? -(short)vy : (short)vy);
    } else if (ay < ax) {
        vx = ud16(ay, wy);
        d->vex = (short)(d->vex < 0 ? -(short)vx : (short)vx);
    }
}
#pragma code_seg("gdi_TEXT")

HDC dc_get(HWND h, int client, int paint)
{
    int i;
    struct dcs FAR *d;
    struct wnd FAR *w = wptr(h);
    for (i = 0; i < NDC && dcv[i].used; i++)
        ;
    if (i == NDC)
        return 0;
    d = &dcv[i];
    fmemset((void FAR *)d, 0, sizeof(*d));
    dcrh[i] = 0;
    dsv_drop(i, 0);
    dgen[i] = (BYTE)((dgen[i] + 1) & 15);
    d->used = 1;
    d->hdl = HDCV(i);
    d->hwnd = h;
    d->paint = (BYTE)paint;
    d->client = (BYTE)client;
    d->gen = win_gen;
    if (w) {
        d->ox = client ? w->cr.left : w->wr.left;
        d->oy = client ? w->cr.top : w->wr.top;
    }
    clip_win(h, client, &d->c);
    d->pen = HO(7);                     /* BLACK_PEN                    */
    d->brush = HO(0);                   /* WHITE_BRUSH                  */
    d->font = HO(13);                   /* SYSTEM_FONT                  */
    d->tcol = 0;
    d->bcol = 0xFFFFFFUL;
    d->bkmode = 2;                      /* OPAQUE                       */
    d->rop2 = 13;                       /* R2_COPYPEN                   */
    d->mm = 1;                          /* MM_TEXT                      */
    d->wex = d->wey = d->vex = d->vey = 1;
    return HDCV(i);
}

void gdi_dcpal_drop(HDC h);
static long dc_palrgb(HDC h, WORD k);
void dc_release(HDC h)
{
    struct dcs FAR *d = dptr(h);
    if (gdi_sbdc == h) {                /* CS_SAVEBITS: Grenzen pruefen */
        gdi_sbdc = 0;
        sb_chk(h, &gdi_sbr);
    }
    if (d && (d->client & 2)) {         /* eigener DC: nur Neuzeichnen aus */
        d->paint = 0;
        d->hasp = 0;
        d->gen = win_gen - 1;           /* Beschneidung neu (dptr)      */
        return;
    }
    if (d) {
        d->used = 0;
        dsv_drop((((WORD)h) & 0xFF) >> 2, 0);
        gdi_dcpal_drop(h);
    }
}

/* CS_CLASSDC (cc = Klasse + 1): ein DC fuer alle Fenster der Klasse, wie
   unter Windows. Borland C++ 3.1 waehlt Schrift und Hintergrundfarbe nur
   einmal ueber das erste Textfeld seines Statusfensters.
   Eigener DC eines Fensters (Klassenstil CS_OWNDC/CS_CLASSDC): angelegt
   beim ersten GetDC/BeginPaint, danach immer derselbe mit allen
   Einstellungen; BeginPaint beschneidet ihn auf das Neuzuzeichnende,
   EndPaint/ReleaseDC heben das wieder auf (dc_release). Merker: Bit 1
   in client (DGROUP hat keinen Platz fuer ein Feld). Vorher bekam ein
   solches Fenster bei BeginPaint einen fremden DC - Excel zeichnet aber
   mit seinem gehaltenen DC, ohne Beschneidung: jedes Neuzeichnen einer
   Zelle loeschte die ganze Tabelle */
HDC dc_own(HWND h, int paint, WORD cc)
{
    struct dcs FAR *d;
    WORD i;
    HDC r;
    for (i = 0; i < NDC; i++)
        if (dcv[i].used && (dcv[i].client & 2) &&
            (cc ? dcv[i].ccls == cc : dcv[i].hwnd == h && !dcv[i].ccls))
            break;
    if (i < NDC) {
        r = HDCV(i);
        if (dcv[i].hwnd != h) {         /* CS_CLASSDC: anderes Fenster   */
            dcv[i].hwnd = h;
            dcrh[i] = 0;
        }
    } else {
        if (!(r = dc_get(h, 1, 0)))
            return 0;
        dptr(r)->client |= 2;
        dptr(r)->ccls = cc;
    }
    d = dptr(r);
    d->paint = (BYTE)paint;
    d->hasp = 0;
    d->gen = win_gen - 1;
    dptr(r);                            /* Ursprung und Beschneidung neu */
    return r;
}
void dc_own_drop(HWND h)
{
    WORD i;
    for (i = 0; i < NDC; i++)
        if (dcv[i].used && (dcv[i].client & 2) && dcv[i].hwnd == h) {
            if (dcv[i].ccls) {          /* bleibt der Klasse erhalten    */
                dcv[i].hwnd = 0;
                continue;
            }
            dcv[i].used = 0;
            dsv_drop(i, 0);
        }
}
/* Klasse cc (Nummer + 1) ist weg oder wird neu belegt */
void dc_cls_drop(WORD cc)
{
    WORD i;
    for (i = 0; i < NDC; i++)
        if (dcv[i].used && dcv[i].ccls == cc) {
            dcv[i].used = 0;
            dsv_drop(i, 0);
        }
}

void dc_clip_update(HDC h, const RECT FAR *r)  /* r in Bildschirmkoordinaten */
{
    struct dcs FAR *d = dptr(h);
    if (d) {
        clip_and(&d->c, r);
        if (d->paint && !d->hasp) {         /* zum Ursprung merken (dptr) */
            d->hasp = 1;
            d->prc = *r;
            d->prc.left -= d->ox; d->prc.right -= d->ox;
            d->prc.top -= d->oy; d->prc.bottom -= d->oy;
        }
    }
}

/* Gerasterte Pinsel (16 Farben): wie der VGA-Treiber von Windows 3.1
   mischt ein Pinsel, dessen Farbe keine der 16 Grundfarben ist, zwei
   Grundfarben in einem 4x4-Raster (Bayer) - sonst wird jeder Farbverlauf
   (Setup-Hintergrund von Office, Word) zu wenigen breiten Streifen.
   Gewaehlt wird das Paar, auf dessen Verbindungslinie die Farbe am
   naechsten liegt, k/16 = Anteil der zweiten Farbe - gewichtet (R 3,
   G 4, B 2) und mit einem Aufschlag fuer weit auseinanderliegende Paare
   (Abstand x k(16-k)/10, wie Yliluomas Musterrasterung): ohne ihn nahm
   ein Verlauf Schwarz/Weiss fuer Grau oder Dunkelblau/Dunkeltuerkis fuer
   Blautoene - unruhig und gr�nstichig. Offline mit Python verglichen. */
static const BYTE __far bayer[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
static DWORD __far dk_key[16];
static BYTE __far dk_v[16][4];          /* a, b, k, gueltig             */
static BYTE dpick(DWORD rgb, BYTE FAR *pa, BYTE FAR *pb)
{
    WORD h = (WORD)(rgb ^ (rgb >> 7) ^ (rgb >> 17)) & 15;
    int i, j, ba = 0, bb = 0, bk = 0;
    long bd = 0x7FFFFFFFL;
    if (dk_v[h][3] && dk_key[h] == rgb) {
        *pa = dk_v[h][0]; *pb = dk_v[h][1];
        return dk_v[h][2];
    }
    for (i = 0; i < 16; i++)
        for (j = i; j < 16; j++) {
            DWORD a = vga_rgb[i], b = vga_rgb[j];
            long dr = (int)(b & 0xFF) - (int)(a & 0xFF);
            long dg = (int)((b >> 8) & 0xFF) - (int)((a >> 8) & 0xFF);
            long db = (int)((b >> 16) & 0xFF) - (int)((a >> 16) & 0xFF);
            long er = (int)(rgb & 0xFF) - (int)(a & 0xFF);
            long eg = (int)((rgb >> 8) & 0xFF) - (int)((a >> 8) & 0xFF);
            long eb = (int)((rgb >> 16) & 0xFF) - (int)((a >> 16) & 0xFF);
            long nn = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            long dt = 3 * dr * er + 4 * dg * eg + 2 * db * eb;
            int k = 0;
            long d;
            if (nn) {
                k = (int)((dt * 16 + nn / 2) / nn);
                if (k < 0) k = 0;
                if (k > 16) k = 16;
            }
            er = er * 16 - dr * k; eg = eg * 16 - dg * k; eb = eb * 16 - db * k;
            d = 3 * er * er + 4 * eg * eg + 2 * eb * eb
                + nn * (long)(k * (16 - k)) / 10;
            if (d < bd) { bd = d; ba = i; bb = j; bk = k; }
        }
    if (bk == 16) { ba = bb; bk = 0; }
    dk_key[h] = rgb;
    dk_v[h][0] = (BYTE)ba; dk_v[h][1] = (BYTE)bb; dk_v[h][2] = (BYTE)bk;
    dk_v[h][3] = 1;
    *pa = (BYTE)ba; *pb = (BYTE)bb;
    return (BYTE)bk;
}
static void cfill(struct dcs FAR *d, short x0, short y0, short x1, short y1, PIX c, BYTE rop);
static PIX rop2px(BYTE r2, PIX P, PIX D);
static PIX sw78(PIX v);
static BYTE ropof(struct dcs FAR *d);
/* Drucker (einfarbige Seite): Pinselfarben als 8x8-Raster (geordnet,
   Bayer) statt der Schwelle hell/dunkel - wie die Druckertreiber von
   Windows; graue und farbige Flaechen bleiben unterscheidbar. Das Muster
   haengt an der Seite (x, y absolut), aneinanderstossende Flaechen passen */
static const BYTE __far bayer8[64] = {
     0, 32,  8, 40,  2, 34, 10, 42,  48, 16, 56, 24, 50, 18, 58, 26,
    12, 44,  4, 36, 14, 46,  6, 38,  60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,  51, 19, 59, 27, 49, 17, 57, 25,
    15, 47,  7, 39, 13, 45,  5, 37,  63, 31, 55, 23, 61, 29, 53, 21 };
/* Punkt x, y der Druckerseite in Farbe rgb: weiss? */
static BYTE __far pdith;
static BYTE pdot(DWORD rgb, short x, short y)
{
    WORD L = ((WORD)(BYTE)rgb * 77u + (WORD)(BYTE)(rgb >> 8) * 150u +
              (WORD)(BYTE)(rgb >> 16) * 29u) >> 8;
    return (BYTE)(bayer8[((y & 7) << 3) | (x & 7)] < ((L * 65u) >> 8));
}
static int prfill(struct dcs FAR *d, short x0, short y0, short x1, short y1, DWORD rgb)
{
    WORD L, lvl, b, b0, b1;
    BYTE pat[8], m0, m1, m;
    short i, j, y;
    RECT r;
    if (!d->mem || (rgb >> 24) || !prn_isbm(d->bmo))
        return 0;
    if (tnp == 8 && NPC == 4) {         /* Farbseite: Nummern der 16 Farben */
        BYTE a, bb, k;
        if ((k = dpick(rgb & 0xFFFFFFUL, &a, &bb)) == 0)
            return 0;
        for (i = 0; i < d->c.n; i++) {
            r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
            rect_and(&r, &d->c.r[i]);
            if (r.left < 0) r.left = 0;
            if (r.top < 0) r.top = 0;
            if (r.right > tw) r.right = tw;
            if (r.bottom > th) r.bottom = th;
            for (y = r.top; y < r.bottom; y++) {
                BYTE FAR *q = TBR(0, y);
                for (j = r.left; j < r.right; j++)
                    q[j] = bayer[y & 3][j & 3] < k ? bb : a;
            }
        }
        return 1;
    }
    if (tnp != 1)
        return 0;
    L = ((WORD)(BYTE)rgb * 77u + (WORD)(BYTE)(rgb >> 8) * 150u +
         (WORD)(BYTE)(rgb >> 16) * 29u) >> 8;
    if (L == 0 || L >= 255)
        return 0;                       /* schwarz/weiss wie bisher      */
    lvl = (L * 65u) >> 8;               /* weisse Punkte je 64            */
    for (j = 0; j < 8; j++) {
        pat[j] = 0;
        for (i = 0; i < 8; i++)
            if (bayer8[j * 8 + i] < lvl)
                pat[j] |= (BYTE)(0x80 >> i);
    }
    for (i = 0; i < d->c.n; i++) {
        r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
        rect_and(&r, &d->c.r[i]);
        if (r.left < 0) r.left = 0;
        if (r.top < 0) r.top = 0;
        if (r.right > tw) r.right = tw;
        if (r.bottom > th) r.bottom = th;
        if (r.left >= r.right || r.top >= r.bottom)
            continue;
        b0 = r.left >> 3; b1 = (r.right - 1) >> 3;
        m0 = (BYTE)(0xFF >> (r.left & 7)); m1 = (BYTE)(0xFF << (7 - ((r.right - 1) & 7)));
        for (y = r.top; y < r.bottom; y++) {
            BYTE FAR *q = TBR(0, y);
            BYTE v = pat[y & 7];
            for (b = b0; b <= b1; b++) {
                m = 0xFF;
                if (b == b0) m &= m0;
                if (b == b1) m &= m1;
                q[b] = (BYTE)((q[b] & ~m) | (v & m));
            }
        }
    }
    return 1;
}
static PIX __far pbc[64];               /* Punkte im Zielformat          */
static BYTE __far pbm[8];               /* Maske je Zeile                */
static void pat_core(struct dcs FAR *d, short x0, short y0, short x1, short y1,
                     BYTE r3, short ox, short oy);
/* Gerasterte Vollpinsel wie der VGA-Treiber von Windows 3.1, aus den
   Bildern von R_GDI (GDI.Bild.Raster.*, 432 Farben, 16 Farben und
   einfarbig) abgeleitet und punktgenau nachgeprueft. Schwelle je Punkt
   n = 63 - bayer8 (8x8, am Pinselursprung), m = n / 2.
   16 Farben: Farbe genau eine der 16 -> voll. Sonst Anteil heller
   Punkte wl = (max - 127) / 4 (0 bei max <= 128); Punkt hell, wenn
   n < 2 wl: Kanal an, wenn n < (r + 1) / 4 mit r = v - 4 min((v + 1) / 4,
   32 - wl), begrenzt auf 0..2 wl -> Farben 9..15 (keiner: Schwarz);
   sonst dunkel: Kanal an, wenn m < min(32, wl + (v + 1) / 4) -> Farben
   1..6, alle drei 8 (Grau). Einfarbig: w = (R + 2 G + B + 4) / 16 weisse
   Punkte (bayer8 < w), w = 16 und 48 haben ein eigenes Muster.
   Ergebnis in pbc/pbm (fuer pat_core); 0 = Vollfarbe */
static BYTE wd_pat(DWORD rgb, BYTE mono)
{
    BYTE c[3], mx, wl, i, j, ch, t, n, bits, lx[3], ld[3];
    WORD w;
    for (i = 0; i < 3; i++)
        c[i] = (BYTE)(rgb >> (i * 8));
    if (mono) {
        w = ((WORD)c[0] + 2 * (WORD)c[1] + c[2] + 4) >> 4;
        for (j = 0; j < 8; j++)
            for (i = 0; i < 8; i++) {
                if (w == 16) t = (BYTE)((i & 3) == ((j & 1) ? 2 : 0));
                else if (w == 48) t = (BYTE)((i & 3) != ((j & 1) ? 0 : 2));
                else t = (BYTE)(bayer8[j * 8 + i] < w);
                pbc[j * 8 + i] = t ? PWHITE : 0;
            }
    } else {
        static DWORD __far solid = 0xFFFFFFFFUL;    /* zuletzt: Vollfarbe */
        if (rgb == solid)
            return 0;
        for (i = 0; i < 16; i++)
            if (vga_rgb[i] == (rgb & 0xFFFFFFUL)) {
                solid = rgb;
                return 0;
            }
        mx = c[0] > c[1] ? c[0] : c[1];
        if (c[2] > mx) mx = c[2];
        wl = mx > 128 ? (BYTE)((mx - 127) >> 2) : 0;
        for (ch = 0; ch < 3; ch++) {
            WORD q = ((WORD)c[ch] + 1) >> 2;
            short r = (short)c[ch] - 4 * (short)(q < 32 - wl ? q : 32 - wl);
            r = (r + 1) >> 2;
            if (r < 0) r = 0;
            if (r > 2 * wl) r = 2 * wl;
            lx[ch] = (BYTE)r;
            ld[ch] = (BYTE)(wl + q > 32 ? 32 : wl + q);
        }
        for (j = 0; j < 8; j++)
            for (i = 0; i < 8; i++) {
                n = (BYTE)(63 - bayer8[j * 8 + i]);
                bits = 0;
                if (n < 2 * wl) {
                    for (ch = 0; ch < 3; ch++)
                        if (n < lx[ch]) bits |= (BYTE)(1 << ch);
                    if (bits) bits += 8;
                } else {
                    for (ch = 0; ch < 3; ch++)
                        if ((n >> 1) < ld[ch]) bits |= (BYTE)(1 << ch);
                    if (bits == 7) bits = 8;
                }
                pbc[j * 8 + i] = bits;
            }
    }
    for (j = 0; j < 8; j++)
        pbm[j] = 0xFF;
    return 1;
}
/* Pinselfuellung: im 16-Farben-Betrieb und einfarbig gerastert wie
   Windows 3.1, sonst einfarbig */
static void bfill(struct dcs FAR *d, short x0, short y0, short x1, short y1, DWORD rgb)
{
    if ((rgb >> 24) == (PB_MONO >> 24)) {      /* einfarbiges Muster    */
        WORD n = (BYTE)rgb, one = (BYTE)(rgb >> 8), z = n - one, j;
        DWORD t = d->tcol, g = d->bcol, m = 0;
        if (!n || (t >> 24) || (g >> 24))
            rgb = one * 2 > n ? g : t;
        else {
            for (j = 0; j < 24; j += 8)
                m |= (DWORD)(((BYTE)(t >> j) * z + (BYTE)(g >> j) * one) / n) << j;
            rgb = m;
        }
    }
    tgt(d);
    if (prfill(d, x0, y0, x1, y1, rgb))
        return;
    if (tnp == 4 && rgb == C2K_FACE)            /* wie rgb2c: glatt grau */
        rgb = 0xC0C0C0UL;
    if (tnp == 4 && rgb == C2K_DESK)
        rgb = 0x808000UL;
    if ((tnp != 4 && tnp != 1) || (tnp == 4 && (hc || b8)) || (BYTE)(rgb >> 24) == 1
        || !wd_pat(rgb, tnp == 1)) {
        cfill(d, x0, y0, x1, y1, rp(rgb), 0);
        return;
    }
    pat_core(d, x0, y0, x1, y1, 0xF0, d->ox + d->bx, d->oy + d->by);
}

/* Musterpinsel (8x8): CreatePatternBrush, CreateDIBPatternBrush und
   Schraffuren. Die Punkte liegen je Pinsel in einem fernen Segment
   (NPB Plaetze zu 64 COLORREF, angelegt beim ersten Bedarf), der Platz
   + 1 steht in gobj.width; gobj.color bleibt die Mischfarbe fuer Wege,
   die (noch) einfarbig fuellen. Art je Platz (pbk): 1 Farbe, 2 einfarbige
   Bitmap (0 = Text-, 1 = Hintergrundfarbe des DC, wie Windows), 3..8
   Schraffur HS_* (0 = Pinselfarbe, 1 = Hintergrund, bei TRANSPARENT
   bleibt er stehen). Das Muster haengt am Ursprung des DC plus
   SetBrushOrg - aneinanderstossende Flaechen passen (PowerPoint 4:
   gepunktete Platzhalterrahmen, gerasterte Folienfarben) */
#define NPB 48
static WORD __far pb_sel;
static BYTE __far pbk[NPB];
#define PB(s)   ((DWORD FAR *)MKFP(pb_sel, (WORD)(s) * 256))
static BYTE __far pbv[4][8];            /* je Ebene und Zeile            */
static BYTE __far pba[8];
static BYTE pb_new(BYTE kind, const DWORD FAR *px)
{
    BYTE s;
    if (!pb_sel && !(pb_sel = seg_new(NPB * 256)))
        return 0;
    for (s = 0; s < NPB; s++)
        if (!pbk[s]) {
            pbk[s] = kind;
            fmemcpy(PB(s), px, 256);
            return (BYTE)(s + 1);
        }
    return 0;
}
/* Musterpinsel fuer Metadateien (g16x.c): 64 Punkte, Art 1 farbig,
   2 einfarbig (1 = Hintergrund); 0 = kein Muster */
int gdi_patbits(HGDIOBJ o, DWORD FAR *px)
{
    struct gobj FAR *g = optr(o);
    BYTE k;
    if (!g || g->type != OB_BRUSH || !g->width || (k = pbk[g->width - 1]) == 0 || k > 2)
        return 0;
    fmemcpy(px, PB(g->width - 1), 256);
    return k;
}
static BYTE mint[8], nmint;             /* s. ropb                       */
static DWORD ropb(BYTE r3, DWORD P, DWORD S, DWORD D);
static BOOL blt_i(HDC hd, short x, short y, short w, short h,
                  HDC hs, short sx, short sy, short sw, short sh, DWORD rop);
/* r3: Rasteroperation ohne Quelle (F0h = PATCOPY, A0h DPa, FAh DPo ...) */
static void patfill(struct dcs FAR *d, short x0, short y0, short x1, short y1,
                    struct gobj FAR *br, BYTE r3)
{
    BYTE s = (BYTE)(br->width - 1), k = pbk[s];
    DWORD FAR *src = PB(s);
    short i, j, ox, oy;
    DS_ROWS(y0, y1);
    tgt(d);
    ox = d->ox + d->bx; oy = d->oy + d->by;
    for (j = 0; j < 8; j++) {
        pbm[j] = 0;
        for (i = 0; i < 8; i++) {
            DWORD c = src[j * 8 + i];
            PIX q;
            if (k >= 2) {
                if (c && k >= 3 && d->bkmode == 1)
                    continue;           /* Schraffur durchsichtig        */
                c = c ? d->bcol : k == 2 ? d->tcol : br->color;
            }
            q = rp(c);
            if (tnp == 4 && q > 15)
                q = i16[(BYTE)q];
            pbc[j * 8 + i] = q;
            pbm[j] |= (BYTE)(0x80 >> i);
        }
    }
    pat_core(d, x0, y0, x1, y1, r3, ox, oy);
}
/* Fuellen mit dem Muster in pbc/pbm (Punkte im Zielformat, Maske je
   Zeile), am Ursprung ox, oy ausgerichtet */
/* Muster (pbc/pbm aus wd_pat) fuer Ebenen ausrichten: pbv[Ebene][Zeile]
   am Bildschirm-x, Maske pbm danach ebenso */
static void pat_prep(short ox)
{
    BYTE p, v, m;
    short i, j;
    for (p = 0; p < tnp; p++)
        for (j = 0; j < 8; j++) {
            v = m = 0;
            for (i = 0; i < 8; i++) {
                BYTE c = (BYTE)((i - ox) & 7), on;
                if (!(pbm[j] & (0x80 >> c)))
                    continue;
                m |= (BYTE)(0x80 >> i);
                on = tnp == 1 ? pmono(pbc[j * 8 + c]) : (BYTE)((pbc[j * 8 + c] >> p) & 1);
                if (on)
                    v |= (BYTE)(0x80 >> i);
            }
            pbv[p][j] = v;
            pba[j] = m;
        }
    fmemcpy(pbm, pba, 8);
}
/* Deckendes Muster (pbc) ganz auf der Karte: eine Kachel hinschicken und
   mit DDI_COPY verdoppeln, erst nach rechts, dann nach unten. Die CPU
   brauchte rund 76 Takte je Punkt (Excel: Blatt mit Mustern, B28).
   -> 0: zu klein, das lohnt den Treiberaufruf nicht */
#pragma code_seg("acq_TEXT")
static int pat_card(const RECT FAR *r, short ox, short oy)
{
    short l = r->left, t = r->top, w = r->right - l, h = r->bottom - t;
    short kw = w < 32 ? w : 32, kh = h < 8 ? h : 8, x, y, k;
    WORD st = ((WORD)kw * bpx + 3) & ~3u;
    BYTE *b;
    if (mulw(w, h) < 1024 || !(acc_caps & DDIC_COPY))
        return 0;
    card_on(l, t, r->right, r->bottom);
    b = acq_bits(l, t, kw, kh, st);
    for (y = 0; y < kh; y++, b += st) {
        const PIX FAR *p = pbc + (((t + y - oy) & 7) << 3);
        for (x = 0; x < kw; x++) {
            PIX c = p[(l + x - ox) & 7];
            if (bpx == 1)
                b[x] = (BYTE)c;
            else if (bpx == 2)
                ((WORD *)b)[x] = (WORD)c;
            else
                ((DWORD *)b)[x] = c;
        }
    }
    for (; kw < w; kw += k) {
        k = w - kw < kw ? w - kw : kw;
        acc_move(l, t, l + k, t + kh, kw, 0);
    }
    for (; kh < h; kh += k) {
        k = h - kh < kh ? h - kh : kh;
        acc_move(l, t, r->right, t + k, 0, kh);
    }
    ax0 = l; ay0 = t; ax1 = r->right; ay1 = r->bottom;
    gdi_dirty(l, t, r->right, r->bottom);
    return 1;
}
/* Muster (pbc, pbm) in r mit Verknuepfung n: hoechstens zwei Farben gehen als
   Bits hinaus, deckende bunte als Farbbild. Loecher laesst die Karte aus.
   -> 0 = zeichnet die CPU */
static BYTE __far prb[2][8];
static int pat_rop(const RECT FAR *r, short ox, short oy, BYTE n)
{
    short l = r->left, t = r->top, w = r->right - l, h = r->bottom - t, i, j, y, k, s;
    PIX c[2];
    BYTE nc = 0, tr = 0, fl = n == 12 ? 0 : DDL_ROP(n), m, z;
    BYTE *b;
    WORD st;
    if (!ROP_CARD || !n || !rop_ok(n))
        return 0;
    for (j = 0; j < 8; j++) {
        prb[0][j] = prb[1][j] = 0;
        for (i = 0; i < 8; i++) {
            PIX v;
            m = (BYTE)(0x80 >> ((l + i - ox) & 7));
            if (!(pbm[j] & m)) {
                tr = 1;
                continue;
            }
            v = pbc[(j << 3) + ((l + i - ox) & 7)];
            for (z = 0; z < nc && c[z] != v; z++)
                ;
            if (z == nc) {
                if (nc == 2) {
                    nc = 3;
                    continue;
                }
                if (nc < 2)
                    c[nc++] = v;
            }
            if (z < 2)
                prb[z][j] |= (BYTE)(0x80 >> i);
        }
    }
    if (nc == 3 && tr)
        return 0;
    if (!nc)
        return 1;                       /* lauter Loecher                 */
    if (n == 12 && nc < 3 ? !tr && mulw(w, h) >= 8192 : nc == 3 && mulw(w, h) >= 1024 && n == 12)
        return 0;                       /* pat_card                       */
    card_on(l, t, r->right, r->bottom);
    if (nc == 3) {
        for (y = 0; y < h; y += k)
            for (s = 0; s < w; s += i) {
                short px, py;
                i = w - s < 64 ? w - s : 64;
                k = h - y < 7 ? h - y : 7;
                st = ((WORD)i * bpx + 3) & ~3u;
                b = acq_bits(l + s, t + y, i, k, st);
                ((struct ddi_lcolor *)b - 1)->fl = fl;
                for (py = 0; py < k; py++, b += st) {
                    const PIX FAR *p = pbc + (((t + y + py - oy) & 7) << 3);
                    for (px = 0; px < i; px++) {
                        PIX v = p[(l + s + px - ox) & 7];
                        if (bpx == 1)
                            b[px] = (BYTE)v;
                        else if (bpx == 2)
                            ((WORD *)b)[px] = (WORD)rop_pad(n, v);
                        else
                            ((DWORD *)b)[px] = rop_pad(n, v);
                    }
                }
            }
    } else {
        st = ((WORD)(w + 31) >> 5) << 2;
        s = 1920 / st < 128 ? 1920 / st : 128;
        for (z = 0; z < (tr ? nc : 1); z++)
            for (y = 0; y < h; y += k) {
                k = h - y < s ? h - y : s;
                b = acq_mono(l, t + y, w, k, rop_pad(n, c[z]), nc == 2 && !tr ? rop_pad(n, c[1]) : 0,
                             (BYTE)(fl | tr));
                for (i = 0; i < k; i++, b += st)
                    fmemset((BYTE FAR *)b, prb[z][(t + y + i - oy) & 7], st);
            }
    }
    ax0 = l; ay0 = t; ax1 = r->right; ay1 = r->bottom;
    gdi_dirty(l, t, r->right, r->bottom);
    return 1;
}
#pragma code_seg("gdi_TEXT")
static void pat_core(struct dcs FAR *d, short x0, short y0, short x1, short y1,
                     BYTE r3, short ox, short oy)
{
    BYTE p, py, v, m, m0, m1;
    short i, y, x;
    WORD b, b0, b1;
    RECT r;
    if (r3 != 0xF0)
        for (nmint = 0, i = 0; i < 8; i++)
            if (r3 & (1 << i))
                mint[nmint++] = (BYTE)i;
    if (tnp <= 4)
        pat_prep(ox);
    for (i = 0; i < d->c.n; i++) {
        r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
        rect_and(&r, &d->c.r[i]);
        if (r.left < 0) r.left = 0;
        if (r.top < 0) r.top = 0;
        if (r.right > tw) r.right = tw;
        if (r.bottom > th) r.bottom = th;
        if (r.left >= r.right || r.top >= r.bottom)
            continue;
        if (tnp >= 8) {
            if (ACQ) {                  /* deckendes Muster ohne Lesen    */
                BYTE rd = (BYTE)(r3 != 0xF0);
                for (y = 0; y < 8; y++)
                    if (pbm[y] != 0xFF)
                        rd = 1;
                if (pat_rop(&r, ox, oy, ROP_P(r3)) || (!rd && pat_card(&r, ox, oy)))
                    continue;
                cpu_on(r.left, r.top, r.right, r.bottom, rd);
            }
            for (y = r.top; y < r.bottom; y++) {
                BYTE FAR *q = row8(y);
                const PIX FAR *pr = pbc + (((y - oy) & 7) << 3);
                BYTE pm = pbm[(y - oy) & 7];
                for (x = r.left; x < r.right; x++) {
                    BYTE c = (BYTE)((x - ox) & 7);
                    if (!(pm & (0x80 >> c)))
                        continue;
                    if (tnp == 8)
                        q[x] = r3 == 0xF0 ? (BYTE)pr[c] : (BYTE)ropb(r3, pr[c], 0, q[x]);
                    else if (tnp == 16)
                        ((WORD FAR *)q)[x] = r3 == 0xF0 ? (WORD)pr[c] :
                            (WORD)ropb(r3, pr[c], 0, ((WORD FAR *)q)[x]);
                    else
                        ((DWORD FAR *)q)[x] = r3 == 0xF0 ? (DWORD)pr[c] :
                            ropb(r3, pr[c], 0, ((DWORD FAR *)q)[x]) & 0xFFFFFFUL;
                }
            }
        } else {
            b0 = r.left >> 3; b1 = (r.right - 1) >> 3;
            m0 = (BYTE)(0xFF >> (r.left & 7));
            m1 = (BYTE)(0xFF << (7 - ((r.right - 1) & 7)));
            DB(r.left, r.top, r.right, r.bottom);
            /* Rasteroperation ohne Quelle je Byte ohne ropb: Ergebnis
               fuer Ziel-Bit 0 (Minterme 0/4) bzw. 1 (1/5), S = 0 - so
               rechnet auch ropb; ist beides gleich (PATCOPY, ...), haengt
               das Ergebnis nicht vom Ziel ab und volle Bytes werden nur
               geschrieben (im Bildspeicher kein Lesen) */
            for (p = 0; p < tnp; p++) {
                PL(p);
                for (y = r.top; y < r.bottom; y++) {
                    BYTE FAR *q = TBR(p, y);
                    BYTE o0, o1, d;
                    py = (BYTE)((y - oy) & 7);
                    v = pbv[p][py];
                    o0 = (BYTE)((r3 & 0x01 ? ~v : 0) | (r3 & 0x10 ? v : 0));
                    o1 = (BYTE)((r3 & 0x02 ? ~v : 0) | (r3 & 0x20 ? v : 0));
                    for (b = b0; b <= b1; b++) {
                        m = pbm[py];
                        if (b == b0) m &= m0;
                        if (b == b1) m &= m1;
                        if (m == 0xFF && o0 == o1)
                            q[b] = o0;
                        else {
                            d = q[b];
                            q[b] = (BYTE)((d & ~m) | (((d & o1) | (~d & o0)) & m));
                        }
                    }
                }
            }
        }
        cpu_off();
        gdi_dirty(r.left, r.top, r.right, r.bottom);
    }
}
/* ROP2 (1..16) als ROP3 ohne Quelle: Bit (P << 2 | S << 1 | D) */
static BYTE r2to3(BYTE n)
{
    BYTE i, o = 0;
    if (n == 13)                        /* R2_COPYPEN: fast immer         */
        return 0xF0;
    for (i = 0; i < 8; i++)
        if (((n - 1) >> ((((i >> 2) & 1) << 1) | (i & 1))) & 1)
            o |= (BYTE)(1 << i);
    return o;
}
/* Pinsel fuellen: Muster oder Farbe; die ROP2 des DC gilt auch fuer
   die Fuellung (Windows 3.1, R_GDI ROP2.*: Rectangle mit R2_XORPEN) */
static void gfill(struct dcs FAR *d, short x0, short y0, short x1, short y1, struct gobj FAR *br)
{
    BYTE r3 = d->rop2 >= 1 && d->rop2 <= 16 ? r2to3(d->rop2) : 0xF0;
    if (br->width && pbk[br->width - 1])
        patfill(d, x0, y0, x1, y1, br, r3);
    else if (r3 == 0xF0) {
        if (!d->mem && b8 && !(BYTE)(br->color >> 24))  /* Bildschirm, ab */
            cfill(d, x0, y0, x1, y1, rp(br->color), 0); /* 256 Farben     */
        else
            bfill(d, x0, y0, x1, y1, br->color);
    } else {
        DS_ROWS(y0, y1);
        tgt(d);
        if (((tnp == 4 && !hc && !b8) || tnp == 1) && !(br->color >> 24)
            && wd_pat(br->color, tnp == 1))
            pat_core(d, x0, y0, x1, y1, r3, d->ox + d->bx, d->oy + d->by);
        else
            cfill(d, x0, y0, x1, y1, rp(br->color), ropof(d));
    }
}

/* Rechteck (Bildschirm) mit Clipping fuellen */
static void cfill(struct dcs FAR *d, short x0, short y0, short x1, short y1, PIX c, BYTE rop)
{
    short i;
    RECT r;
    DS_ROWS(y0, y1);
    tgt(d);
    for (i = 0; i < d->c.n; i++) {
        r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
        rect_and(&r, &d->c.r[i]);
        if (r.left >= r.right || r.top >= r.bottom)
            continue;
        if ((rop & 0x80) || (rop == 1 && tnp == 4 && !hc && !b8)) {
            /* seltene ROP2 und XOR mit 16 Farben: Punkt fuer Punkt; bei
               16 Farben in der Nummerierung von Windows (7 = 808080,
               8 = C0C0C0, R_GDI ROP2.rot.f) */
            short x, y;
            BYTE r2 = rop == 1 ? 7 : rop & 0x1F;
            PIX P = c, M = PWHITE, v;
            if (tnp == 4) { if (P > 15) P = i16[(BYTE)P]; M = 15; P = sw78(P); }
            else if (tnp == 1) P = pmono(c) ? PWHITE : 0;
            if (r.left < 0) r.left = 0;
            if (r.top < 0) r.top = 0;
            if (r.right > tw) r.right = tw;
            if (r.bottom > th) r.bottom = th;
            if (ACQ) {
                if (tnp >= 16 && !(tnp == 16 && f555) &&
                    rop_rect(r.left, r.top, r.right, r.bottom, P, (BYTE)(r2 - 1))) {
                    gdi_dirty(r.left, r.top, r.right, r.bottom);
                    continue;
                }
                cpu_on(r.left, r.top, r.right, r.bottom, 1);
            }
            for (y = r.top; y < r.bottom; y++)
                for (x = r.left; x < r.right; x++) {
                    v = getpx(x, y);
                    if (tnp == 4) v = sw78(v);
                    v = rop2px(r2, P, v) & M;
                    if (tnp == 4) v = sw78(v);
                    rfill(x, y, x + 1, y + 1, v, 0);
                }
            cpu_off();
        } else
            rfill(r.left, r.top, r.right, r.bottom, c, rop);
        gdi_dirty(r.left, r.top, r.right, r.bottom);
    }
}

static void cpixel(struct dcs FAR *d, short x, short y, PIX c, BYTE rop)
{
    cfill(d, x, y, x + 1, y + 1, c, rop);
}

static BYTE ropof(struct dcs FAR *d)
{
    if (d->rop2 == 13 || d->rop2 < 1 || d->rop2 > 16)
        return 0;                       /* COPYPEN                      */
    return d->rop2 == 7 ? 1 : d->rop2 == 6 ? 2 : (BYTE)(0x80 | d->rop2);
}
/* allgemeine ROP2 (R2_BLACK .. R2_WHITE, R_GDI ROP2.*): Ergebnisbit
   = Bit ((P << 1) | D) von rop2 - 1, je Bit des Punktwerts */
static PIX rop2px(BYTE r2, PIX P, PIX D)
{
    PIX v = 0;
    r2--;
    if (r2 & 1) v |= ~P & ~D;
    if (r2 & 2) v |= ~P & D;
    if (r2 & 4) v |= P & ~D;
    if (r2 & 8) v |= P & D;
    return v;
}


/* Schritt einer Linie: Hauptachse je Punkt, Nebenachse erst, wenn die
   genaue Lage die Mitte ueberschritten hat. Gleichstand wie Windows 3.1
   (R_GDI GDI.Linie.*): als waere die Linie von oben nach unten gezogen
   und bliebe dort stehen - nach unten kein Schritt, nach oben ein
   Schritt (e startet ungerade, die Werte sind sonst gerade) */
#define LSTEP_INIT \
    dx = x1 > x0 ? (long)x1 - x0 : (long)x0 - x1; \
    dy = y1 > y0 ? (long)y1 - y0 : (long)y0 - y1; \
    sx = x0 < x1 ? 1 : -1; sy = y0 < y1 ? 1 : -1; e = y1 < y0; \
    e2 = dx >= dy
#define LSTEP \
    if (e2) { x0 += sx; e += 2 * dy; if (e > dx) { y0 += sy; e -= 2 * dx; } } \
    else { y0 += sy; e += 2 * dx; if (e > dy) { x0 += sx; e -= 2 * dy; } }
/* Stiftbreite in Geraetepunkten (Breite 0 und 1 = duenn) */
static short pwid(struct dcs FAR *d, struct gobj FAR *p)
{
    long w;
    if (!p || p->width <= 1)            /* Breite selbst in bm_dim       */
        return 1;
    w = (short)bm_dim[p - ob];
    if (d->mm != 1 && d->wex)
        w = mdr(w, d->vex, d->wex);
    if (w < 0) w = -w;
    return w < 1 ? 1 : w > 16383 ? 16383 : (short)w;
}
static void wline(struct dcs FAR *d, short x0, short y0, short x1, short y1, short w, PIX c); /* acq_TEXT */
/* Linienstile wie der VGA-Treiber von Windows 3.1 (R_GDI GDI.Stil.*,
   Stift.Stile): Muster aus 8 Bit (Bit 0 zuerst), ein Bit = 12 Einheiten.
   Flache Linien (4 dy <= 3 dx) zaehlen 3 je
   Schritt in x, steile 4 je Schritt in y und beginnen bei -4 (das erste
   Bit ist dort einen Punkt laenger). Jede Linie beginnt neu; Luecken bei
   OPAQUE in der Hintergrundfarbe. Nur Breite <= 1 (breiter: voll) */
static const BYTE __far stmask[5] = { 0, 0xE7, 0x55, 0x27, 0x57 };
/* Farbe der Luecken: einfarbig nimmt Windows 3.1 das Rot-Bit der
   naechsten der 16 Farben in seiner Nummerierung (C0C0C0 schwarz,
   808080 weiss; R_GDI GDI.Stil.Mono.Luecke) */
static PIX sty_bk(struct dcs FAR *d)
{
    struct bmp FAR *t;
    BYTE b;
    if (d->mem && (t = bptr(d->bmo)) != 0 && t->np == 1) {
        b = rgb2c(d->bcol);
        return rp((b == 7 ? 0 : b == 8 ? 1 : b & 1) ? 0xFFFFFFUL : 0);
    }
    return rp(d->bcol);
}
/* Zaehler des Linienstils; Rechteck, Linienzug, Sehne und Keilkanten
   zaehlen ueber die Ecken weiter: der erste Punkt gilt noch mit dem alten
   Stand, vor einer steilen Linie geht er 1 zurueck (R_ELL /S,
   R_GDI Kanten) */
static short __far sl_c;
static void sline(struct dcs FAR *d, short x0, short y0, short x1, short y1, PIX c, BYTE st)
{
    long dx, dy, e, e2;
    short sx, sy, py, cnt;
    BYTE ro = ropof(d), m = stmask[st], yt, b;
    PIX bk = sty_bk(d);
    short wq = 0;
    LSTEP_INIT;
    yt = (BYTE)(dy * 4 > dx * 3);
    /* steil, aber breiter als hoch: die Schritte ohne neue Zeile zaehlt
       Windows nach links am Anfang, nach rechts am Ende (Kanten.4) */
    if (yt && dx > dy)
        wq = (short)((dx - dy) & 0x1FFF) % 24 * 4;
    cnt = sl_c;
    if (sx < 0) {
        cnt += wq;
        wq = 0;
    }
    if (cnt >= 96)
        cnt -= 96;
    for (;;) {
        if (x0 == x1 && y0 == y1)
            break;                      /* letzter Punkt nicht (Windows) */
        b = (BYTE)((cnt < 0 ? 0 : cnt / 12) & 7);
        if (m & (1 << b))
            cpixel(d, x0, y0, c, ro);
        else if (d->bkmode == 2)
            cpixel(d, x0, y0, bk, ro);
        py = y0;
        LSTEP;
        if (!yt)
            cnt += 3;
        else if (y0 != py)
            cnt += 4;
        if (yt == 1) {
            cnt--;
            yt = 2;
        }
        if (cnt >= 96)
            cnt -= 96;
    }
    sl_c = cnt + wq;
    if (sl_c >= 96)
        sl_c -= 96;
}
#pragma code_seg("GDI2_TEXT")
/* Schraege duenne Linie direkt in den Schatten (256 Farben) bzw. auf die
   Karte (16 Farben, nur COPYPEN) -> 1; 0: Punkt fuer Punkt ueber cfill
   (je Punkt Beschnitt und Meldung, 35-50mal so lange wie Windows). Die
   geaenderten Bereiche in Stuecken zu 32 Schritten melden, sonst ginge
   bei einer Diagonale das ganze umschliessende Rechteck auf die Karte. */
#define FL_MAX 4096                     /* darunter reicht short         */
/* Schritte in der Hauptrichtung, bis die Nebenrichtung k Schritte gemacht
   hat (e = Start der Abweichung, -ad < e <= 0; je Schritt + ai, ueber 0
   ein Nebenschritt und - ad) */
static long fl_st(short k, short e, short ai, short ad)
{
    if (k <= 0)
        return 0;
    if (!ai)
        return 0x7FFFFFFFL;
    return ((long)(k - 1) * ad - e) / ai + 1;
}
/* n Punkte auf die Karte (Schreibmodus 3, Farbe im Set/Reset): Byte und
   Maske laufen mit, Punkte eines Bytes mit einem Zugriff (gcrt.asm).
   fl_a: Hauptrichtung y, x nach links, Zeilenschritt, ai, ad */
WORD fl_a[5];
void fl_vga(BYTE FAR *p, WORD n, short e, WORD mask);
#pragma aux fl_vga "fl_vga_" far parm [es di] [cx] [bx] [dx] modify exact [ax bx cx dx di];
static int fline(struct dcs FAR *d, short ax, short ay, short x1, short y1, PIX c, BYTE rop)
{
    short k, dx, dy, sx, sy, x0, y0, n, mx, my, ai, ad, dm, e0, e;
    BYTE dir, xh, px, card;
    if (ax <= -FL_MAX || ay <= -FL_MAX || x1 <= -FL_MAX || y1 <= -FL_MAX ||
        ax >= FL_MAX || ay >= FL_MAX || x1 >= FL_MAX || y1 >= FL_MAX)
        return 0;
    tgt(d);
    card = ACQ;
    dir = (BYTE)(tscr && gdir);
    if (card) {                         /* ohne DDIC_LINE Punkte einzeln  */
        if (!(acc_caps & DDIC_LINE) || (rop == 2 && tnp < 16))
            return 0;
        if (rop > 2) {                  /* seltene ROP2                   */
            BYTE n = (BYTE)((rop & 0x1F) - 1);
            if (!ROP_CARD || tnp < 16 || (tnp == 16 && f555) || !n || n == 15 || !rop_ok(n))
                return 0;
            c = rop_pad(n, c);
            rop = DDL_ROP(n);
        }
        if (rop == 2) {                 /* umkehren: XOR mit Weiss        */
            rop = 1;
            c = tnp == 16 ? 0xFFFFUL : 0xFFFFFFUL;
        }
    } else if (dir ? rop != 0 : (tnp != 8 || rop > 2))
        return 0;
    if (dir && c > 15)
        c = i16[(BYTE)c];
    dx = x1 > ax ? x1 - ax : ax - x1;
    dy = y1 > ay ? y1 - ay : ay - y1;
    sx = ax < x1 ? 1 : -1; sy = ay < y1 ? 1 : -1;
    xh = (BYTE)(dx >= dy);
    dm = xh ? dx : dy;                  /* letzter Punkt nicht (Windows) */
    ai = 2 * (xh ? dy : dx);
    ad = 2 * dm;
    e0 = (y1 < ay) - dm;
    for (k = 0; k < d->c.n; k++) {
        RECT r = d->c.r[k];
        short xi, xo, yi, yo;
        long s, t, u;
        if (r.left < 0) r.left = 0;
        if (r.top < 0) r.top = 0;
        if (r.right > tw) r.right = tw;
        if (r.bottom > th) r.bottom = th;
        if (r.left >= r.right || r.top >= r.bottom)
            continue;
        /* Schritte je Achse bis hinein bzw. wieder hinaus */
        if (sx > 0) { xi = r.left - ax; xo = r.right - ax; }
        else { xi = ax - r.right + 1; xo = ax - r.left + 1; }
        if (sy > 0) { yi = r.top - ay; yo = r.bottom - ay; }
        else { yi = ay - r.bottom + 1; yo = ay - r.top + 1; }
        if (xo <= 0 || yo <= 0)
            continue;
        if (xh) { s = xi; u = xo; t = fl_st(yi, e0, ai, ad); }
        else { s = yi; u = yo; t = fl_st(xi, e0, ai, ad); }
        if (s < t) s = t;               /* erster sichtbarer Punkt       */
        if (s < 0) s = 0;
        t = fl_st(xh ? yo : xo, e0, ai, ad);
        if (u > t) u = t;               /* erster dahinter               */
        if (u > dm) u = dm;
        if (s >= u)
            continue;
        n = (short)(u - s);
        e = e0;
        mx = 0;
        if (s) {                        /* Lage nach s Schritten         */
            t = e0 + s * ai;
            if (t > 0) mx = (short)((t - 1) / ad + 1);
            e = (short)(t - (long)mx * ad);
        }
        if (xh) { x0 = ax + (sx > 0 ? (short)s : -(short)s); y0 = ay + (sy > 0 ? mx : -mx); }
        else { y0 = ay + (sy > 0 ? (short)s : -(short)s); x0 = ax + (sx > 0 ? mx : -mx); }
        if (dir || card) {
            t = e + (long)(n - 1) * ai; /* letzter Punkt: fuer dbeg      */
            my = t > 0 ? (short)((t - 1) / ad + 1) : 0;
            if (xh) { mx = x0 + (sx > 0 ? n - 1 : 1 - n); my = y0 + (sy > 0 ? my : -my); }
            else { mx = x0 + (sx > 0 ? my : -my); my = y0 + (sy > 0 ? n - 1 : 1 - n); }
            r.left = x0 < mx ? x0 : mx; r.right = (x0 < mx ? mx : x0) + 1;
            r.top = y0 < my ? y0 : my; r.bottom = (y0 < my ? my : y0) + 1;
            if (card) {                 /* die Karte zeichnet sie         */
                static struct ddi_lline __far ln;
                card_on(r.left, r.top, r.right, r.bottom);
                ln.fl = (BYTE)(rop | (xh ? 0 : DDLF_YMAJ) | (sx < 0 ? DDLF_LEFT : 0) |
                               (sy < 0 ? DDLF_UP : 0));
                ln.x = x0; ln.y = y0; ln.n = n;
                ln.e = e; ln.ai = ai; ln.ad = ad;
                ln.c = c;
                acq_line(&ln);
                continue;
            }
            dbeg(r.left, r.top, r.right, r.bottom);
            mode3((BYTE)c);
            fl_a[0] = !xh; fl_a[1] = sx < 0; fl_a[2] = sy > 0 ? 80 : (WORD)-80;
            fl_a[3] = ai; fl_a[4] = ad;
            fl_vga((BYTE FAR *)MKFP(phys, (WORD)y0 * 80 + (x0 >> 3)), n, e,
                   0x80 >> (x0 & 7));
            gdi_dirty(r.left, r.top, r.right, r.bottom);
            continue;
        }
        while (n) {                     /* Schatten: Stuecke zu 32       */
            short m = n > 32 ? 32 : n, i, lx, ly, ys = 1;
            BYTE FAR *p = row8(y0) + x0;
            WORD pit = tscr ? rowb : tpitch, bm = tscr ? (1 << s8sh) - 1 : TBAND ? 0 : 0xFFFFu,
                 be = sy > 0 ? 0 : bm;  /* Zeile, die ein neues Segment beginnt */
            if (sy < 0) { pit = (WORD)-(short)pit; ys = -1; }
            n -= m;
            mx = lx = x0; my = ly = y0;
            for (i = m; ; ) {
                if (rop == 0)
                    *p = (BYTE)c;
                else {
                    px = *p;
                    *p = rop == 1 ? (BYTE)(px ^ (BYTE)c) : inv8[px];
                }
                lx = x0; ly = y0;
                i--;
                e += ai;
                if (xh) {
                    x0 += sx;
                    if (e > 0) {
                        e -= ad;
                        y0 += ys;
                        if (((WORD)y0 & bm) != be)
                            p += pit;
                        else if (i)
                            p = row8(y0) + x0 - sx;
                    }
                    p += sx;
                } else {
                    y0 += sy;
                    if (e > 0) {
                        e -= ad;
                        x0 += sx;
                        p += sx;
                    }
                    if (((WORD)y0 & bm) != be)
                        p += pit;
                    else if (i)
                        p = row8(y0) + x0;
                }
                if (!i)
                    break;
            }
            if (tscr)
                gdi_dirty(mx < lx ? mx : lx, my < ly ? my : ly,
                          (mx > lx ? mx : lx) + 1, (my > ly ? my : ly) + 1);
        }
    }
    return 1;
}
#pragma code_seg("gdi_TEXT")
static void cline(struct dcs FAR *d, short x0, short y0, short x1, short y1)
{
    struct gobj FAR *p = optr(d->pen);
    long dx, dy, e, e2;
    short sx, sy, w;
    PIX c;
    if (!p || p->style == 5)            /* PS_NULL                      */
        return;
    c = rpd(d, p->color);
    if ((w = pwid(d, p)) > 1) {
        wline(d, x0, y0, x1, y1, w, c);
        return;
    }
    if (p->style >= 1 && p->style <= 4) {
        sline(d, x0, y0, x1, y1, c, (BYTE)p->style);
        return;
    }
    if (y0 == y1) {
        if (x1 < x0) { e = x0; x0 = x1 + 1; x1 = e + 1; }
        cfill(d, x0, y0, x1, y0 + 1, c, ropof(d));
        return;
    }
    if (x0 == x1) {
        if (y1 < y0) { e = y0; y0 = y1 + 1; y1 = e + 1; }
        cfill(d, x0, y0, x0 + 1, y1, c, ropof(d));
        return;
    }
    /* long: bei Koordinaten ueber 16.383 lief short ueber (Schleife ohne
       Ende, R_GDI "Linien.Clip") */
    if (fline(d, x0, y0, x1, y1, c, ropof(d)))
        return;
    LSTEP_INIT;
    for (;;) {
        if (x0 == x1 && y0 == y1)
            break;                      /* letzter Punkt nicht (Windows) */
        cpixel(d, x0, y0, c, ropof(d));
        LSTEP;
    }
}

/* ---- Exporte GDI ---------------------------------------------------- */
HGDIOBJ API GetStockObject(short i)
{
    if (i < 0 || i > 16 || !ob[i].type)
        return 0;
    return HO(i);
}
/* Metadateien und Pfade (g16x.c): gx_hook != 0, solange ein Metadatei-DC
   offen ist oder ein Pfad aufgezeichnet wird. gx_rec bekommt die Werte in
   der Reihenfolge der Schnittstelle; 1 = verbraucht (Pfad: nicht zeichnen) */
BYTE gx_hook;
int gx_rec(HDC h, WORD fn, WORD n, const short FAR *p);
int gx_text(HDC h, short x, short y, WORD opt, const RECT FAR *r, LPCSTR s, WORD n, const short FAR *dx);
#define GXR(h, fn, n, a)  (gx_hook && gx_rec(h, fn, n, (const short FAR *)(a)))
/* Metadatei-DC (g16x.c): Windows 3.1 zeichnet dort nichts, Set-Aufrufe
   liefern 1, Abfragen 0 (R_MF) - dptr kennt solche DCs nicht (used 2) */
void dc_mfmark(HDC h, int on)
{
    WORD i = (((WORD)h) & 0xFF) >> 2;
    if (i < NDC && dcv[i].used)
        dcv[i].used = (BYTE)(on ? 2 : 1);
}
/* Bitmap eines Speicher-DC (Metadatei: BitBlt als DIB) */
HGDIOBJ dc_bitmap(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d && d->mem ? d->bmo : 0;
}

short API SelectClipRgn(HDC h, WORD rgn);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *g = optr(o);
    HGDIOBJ old = 0;
    if (g && g->type == OB_RGN)         /* wie SelectClipRgn, liefert die */
        return SelectClipRgn(h, o);     /* Art der Region (R_GD2 Wahl)   */
    if (gx_hook && (g || pal_count(o) >= 0)) {
        short a[1];
        a[0] = o;
        if (gx_rec(h, 0x012D, 1, a) == 2)
            return gx_lastsel();
    }
    if (!d || !g)
        return 0;
    switch (g->type) {
    case OB_PEN: old = d->pen; d->pen = o; break;
    case OB_BRUSH: old = d->brush; d->brush = o; break;
    case OB_FONT: old = d->font; d->font = o; break;
    case OB_BITMAP:                     /* nur in Speicher-DCs          */
        if (!d->mem)
            return 0;
        old = d->bmo; d->bmo = o;
        g->width = (BYTE)((BYTE)h >> 2);        /* wo gewaehlt (unten)    */
        dc_memclip(d);
        break;
    }
    return old;
}
/* Fassung fuer Win16-Programme: eine Bitmap, die schon in einem anderen
   DC gewaehlt ist, nimmt Windows nicht (0). Unsere eigenen Aufrufe
   duerfen das weiter */
HGDIOBJ API SelectObject16(HDC h, HGDIOBJ o)
{
    struct gobj FAR *g = optr(o);
    if (g && g->type == OB_BITMAP && !g->stock) {
        struct dcs FAR *e = &dcv[g->width & (NDC - 1)];
        if (e->used && e->mem && e->bmo == o && e->hdl != h)
            return 0;
    }
    return SelectObject(h, o);
}
int pal_delete(WORD hp);
BOOL API DeleteObject(HGDIOBJ o)
{
    struct gobj FAR *g = optr(o);
    if (gx_hook)                        /* Metadatei: DeleteObject-Satz */
        gx_delobj(o);
    if (pal_delete(o) || o == GetStockObject(15))   /* DEFAULT_PALETTE:  */
        return 1;                       /* TRUE wie Windows 3.1 (R_PAL)  */
    if (!g)
        return 0;
    if (g->stock)                       /* feste Objekte: TRUE, bleiben  */
        return 1;
    if (g->type == OB_BITMAP) {
        struct bmp FAR *b = &bm[(WORD)g->color];
        if (dsn)
            ds_drop(o);
        bm_segfree(b);
        b->used = 0;
    }
    if (g->type == OB_RGN)
        rgu[(WORD)g->color] = 0;
    if (g->type == OB_BRUSH && g->width)
        pbk[g->width - 1] = 0;
    g->type = 0;
    if ((int)OI(o) < ob_lo && OI(o) >= 17)
        ob_lo = OI(o);
    return 1;
}
BOOL API UnrealizeObject(HGDIOBJ o) { (void)o; return 1; }
HPEN API CreatePen(short style, short width, DWORD color)
{
    HGDIOBJ o = onew(OB_PEN, (BYTE)style, (BYTE)(width > 1 || width < -1 ? 2 : 0), color);
    if (o)
        bm_dim[OI(o)] = (WORD)width;    /* logisch, ganzes Wort (R_GD2)  */
    return o;
}
HPEN API CreatePenIndirect(void FAR *lp)
{
    WORD FAR *w = lp;
    return CreatePen(w[0], w[1], *(DWORD FAR *)(w + 3));
}
HBRUSH API CreateSolidBrush(DWORD color) { return onew(OB_BRUSH, 0, 0, color); }
/* Schraffur HS_HORIZONTAL .. HS_DIAGCROSS (0..5) als 8x8-Muster; waag-
   und senkrechte Linien in Zeile/Spalte 4 wie Windows 3.1 (R_GDI) */
static DWORD __far pb_px[64];           /* Muster beim Anlegen           */
HBRUSH API CreateHatchBrush(short st, DWORD color)
{
    BYTE x, y, on, s = 0;
    if (st >= 0 && st <= 5) {
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                on = st == 0 ? y == 4 : st == 1 ? x == 4 : st == 2 ? x == y
                   : st == 3 ? x == 7 - y : st == 4 ? x == 4 || y == 4
                   : x == y || x == 7 - y;
                pb_px[y * 8 + x] = on ? 0 : 1;
            }
        s = pb_new((BYTE)(3 + st), pb_px);
    }
    return onew(OB_BRUSH, s ? 2 : 0, s, color);
}
/* Musterpinsel: gemalt wird die Mischfarbe des Musters (8x8) - unsere
   Rasterung (16 Farben) bzw. die volle Farbe zeigen sie; Programme wie
   PowerPoint 4 legen ihre Verlaeufe als gerasterte 8x8-Muster an. Bei
   einfarbigen Mustern mischt das Zeichnen Text- und Hintergrundfarbe
   des DC (wie Windows: 0 = Text, 1 = Hintergrund): Farbe = PB_MONO |
   Einsen << 8 | Punkte. Seit 09.12.2026 zeichnen die Fuellwege das
   Muster selbst (patfill), die Mischfarbe bleibt fuer die uebrigen */
static DWORD pb_avg(WORD r, WORD g, WORD b, WORD n)
{
    if (!n)
        return 0xC0C0C0UL;
    return (DWORD)(r / n) | ((DWORD)(g / n) << 8) | ((DWORD)(b / n) << 16);
}
HDC API CreateCompatibleDC(HDC h);
BOOL API DeleteDC(HDC h);
DWORD API GetPixel(HDC h, short x, short y);
static struct bmp FAR *bptr(HGDIOBJ o);
HBRUSH API CreatePatternBrush(HBITMAP hb)
{
    struct bmp FAR *b = bptr(hb);
    HDC dc;
    HGDIOBJ o;
    WORD x, y, n = 0, one = 0, r = 0, g = 0, bl = 0, w, h;
    DWORD c;
    if (!b)
        return 0;
    w = b->w < 8 ? b->w : 8;
    h = b->h < 8 ? b->h : 8;
    if (!(dc = CreateCompatibleDC(0)))
        return onew(OB_BRUSH, 0, 0, 0xC0C0C0UL);
    o = SelectObject(dc, hb);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            c = GetPixel(dc, x % w, y % h) & 0xFFFFFFUL;
            if (b->np == 1)
                c = c == 0xFFFFFFUL;    /* 1 = Hintergrundfarbe          */
            pb_px[y * 8 + x] = c;
            if (x >= w || y >= h)
                continue;
            r += (BYTE)c; g += (BYTE)(c >> 8); bl += (BYTE)(c >> 16);
            if (b->np == 1 ? c != 0 : c == 0xFFFFFFUL)
                one++;
            n++;
        }
    SelectObject(dc, o);
    DeleteDC(dc);
    x = pb_new(b->np == 1 ? 2 : 1, pb_px);
    if (b->np == 1)
        return onew(OB_BRUSH, 3, (BYTE)x, PB_MONO | ((DWORD)one << 8) | n);
    return onew(OB_BRUSH, 3, (BYTE)x, pb_avg(r, g, bl, n));
}
/* Ursprung der Muster (Geraetepunkte zum DC), alter Wert x | y << 16 */
DWORD API SetBrushOrg(HDC dc, short x, short y)
{
    struct dcs FAR *d = dptr(dc);
    DWORD o;
    if (!d)
        return 0;
    o = (WORD)d->bx | ((DWORD)(WORD)d->by << 16);
    d->bx = x; d->by = y;
    return o;
}
HBRUSH API CreateDIBPatternBrush(WORD hg, WORD use);
HBRUSH API CreateBrushIndirect(void FAR *lp)
{
    WORD FAR *w = lp;
    if (w[0] == 2)                      /* BS_HATCHED                    */
        return CreateHatchBrush((short)w[3], *(DWORD FAR *)(w + 1));
    if (w[0] == 3)                      /* BS_PATTERN: lbHatch = Bitmap  */
        return CreatePatternBrush(w[3]);
    if (w[0] == 5)                      /* BS_DIBPATTERN: Block, Art     */
        return CreateDIBPatternBrush(w[3], w[1]);
    return onew(OB_BRUSH, (BYTE)w[0], 0, *(DWORD FAR *)(w + 1));
}
HFONT API CreateFontIndirect(void FAR *lf)
{
    HGDIOBJ o;
    if (!SELOF(lf))                             /* wie Windows: kein Font */
        return 0;
    o = onew(OB_FONT, 0, 0, 0);
    tm_gen++;
    if (o && lf_sel)
        fmemcpy(LF(OI(o)), lf, 50);
    return o;
}
/* CreateFont steht am Ende (GDI2_TEXT, gdi_TEXT voll) */
short pal_count(WORD hp);
short API GetObject(HGDIOBJ o, short n, void FAR *buf)
{
    struct gobj FAR *g;
    if (((o & 0xFF00u) == 0x5800u || o == GetStockObject(15)) && buf && n >= 2) {
        short c = pal_count(o);
        if (c < 0)
            return 0;
        *(WORD FAR *)buf = c;
        return 2;
    }
    g = optr(o);
    if (!g || !buf)
        return 0;
    fmemset(buf, 0, n);
    if (g->type == OB_BRUSH && n >= 8) {
        *(WORD FAR *)buf = g->style;
        *(DWORD FAR *)((char FAR *)buf + 2) = g->color;
        if (g->style == 2 && g->width)  /* lbHatch = HS_*                */
            ((WORD FAR *)buf)[3] = pbk[g->width - 1] - 3;
        return 8;
    }
    if (g->type == OB_PEN && n >= 10) {
        WORD FAR *w = buf;
        w[0] = g->style; w[1] = (WORD)bm_dim[OI(o)];
        *(DWORD FAR *)(w + 3) = g->color;
        return 10;
    }
    if (g->type == OB_BITMAP && n >= 14) {   /* BITMAP                */
        struct bmp FAR *b = &bm[(WORD)g->color];
        WORD FAR *w = buf;
        w[0] = 0; w[1] = b->w; w[2] = b->h; w[3] = b->pitch;
        ((BYTE FAR *)buf)[8] = b->np >= 8 ? 1 : b->np;
        ((BYTE FAR *)buf)[9] = b->np >= 8 ? b->np : 1;
        if (dsn)                        /* DIB-Abschnitt: bmBits         */
            *(DWORD FAR *)(w + 5) = ds_bits(o);
        return 14;
    }
    if (g->type == OB_FONT && n >= 2) {
        if ((!g->stock || OI(o) == 12) && lf_sel) {
            fmemcpy(buf, LF(OI(o)), n > 50 ? 50 : n);
            return n > 50 ? 50 : n;
        }
        *(WORD FAR *)buf = FONT_H;
        if (n >= 50)
            fstrncpy((LPSTR)buf + 18, "System", 32);
        return n > 50 ? 50 : n;
    }
    return 0;
}

DWORD API SetTextColor(HDC h, DWORD c)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = (short)c;
        gxa[1] = (short)(c >> 16);
        if (gx_rec(h, 0x0209, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = d->tcol; d->tcol = c;
    return o;
}
DWORD API SetBkColor(HDC h, DWORD c)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = (short)c;
        gxa[1] = (short)(c >> 16);
        if (gx_rec(h, 0x0201, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = d->bcol; d->bcol = c;
    return o;
}
DWORD API GetTextColor(HDC h) { struct dcs FAR *d = dptr(h); return d ? d->tcol : 0; }
DWORD API GetBkColor(HDC h) { struct dcs FAR *d = dptr(h); return d ? d->bcol : 0; }
short API SetBkMode(HDC h, short m)
{
    struct dcs FAR *d = dptr(h);
    short o;
    if (gx_hook) {
        short gxa[1];
        gxa[0] = m;
        if (gx_rec(h, 0x0102, 1, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = d->bkmode; d->bkmode = (BYTE)m;
    return o;
}
short API GetBkMode(HDC h) { struct dcs FAR *d = dptr(h); return d ? d->bkmode : 0; }
short API SetROP2(HDC h, short r)
{
    struct dcs FAR *d = dptr(h);
    short o;
    if (gx_hook) {
        short gxa[1];
        gxa[0] = r;
        if (gx_rec(h, 0x0104, 1, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = d->rop2; d->rop2 = (BYTE)r;
    return o;
}
WORD API GetTextAlign(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d ? d->talign : 0;
}
WORD API SetTextAlign(HDC h, WORD a)
{
    struct dcs FAR *d = dptr(h);
    WORD o;
    if (gx_hook) {
        short gxa[1];
        gxa[0] = a;
        if (gx_rec(h, 0x012E, 1, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = d->talign; d->talign = a;
    return o;
}
short API GetDeviceCaps(HDC h, short i);
short API SetMapMode(HDC h, short m)
{
    struct dcs FAR *d = dptr(h);
    short o;
    if (gx_hook) {
        short gxa[1];
        gxa[0] = m;
        if (gx_rec(h, 0x0103, 1, gxa) == 2)
            return 1;
    }
    if (!d || m < 1 || m > 8)           /* wie Windows: bleibt (R_GD2)   */
        return 0;
    o = d->mm;
    d->mm = (BYTE)m;
    if (m == 1) {                       /* MM_TEXT                      */
        d->wex = d->wey = d->vex = d->vey = 1;
    } else if (m >= 2 && m <= 6) {      /* feste Einheiten: 96 dpi bzw.
                                           Aufloesung des Druckers      */
        static const short per_in[7] = { 0, 0, 254, 2540, 100, 1000, 1440 };
        short dpi = prn_caps(h, 88);
        if (dpi == (short)0x8000)
            dpi = 96;
        d->wex = per_in[m]; d->wey = per_in[m];
        d->vex = dpi; d->vey = -dpi;    /* y nach oben                  */
    } else if (m == 7) {                /* MM_ISOTROPIC beginnt mit 0,1 mm */
        d->wex = GetDeviceCaps(h, 4) * 10; d->wey = GetDeviceCaps(h, 6) * 10;
        d->vex = GetDeviceCaps(h, 8); d->vey = -GetDeviceCaps(h, 10);
    }
    return o;
}
short API GetMapMode(HDC h) { struct dcs FAR *d = dptr(h); return d ? d->mm : 0; }
DWORD API SetWindowExt(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x020C, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->wex, d->wey);
    if (d->mm == 7 || d->mm == 8) {     /* nur ISO-/ANISOTROPIC          */
        if (x) d->wex = x;
        if (y) d->wey = y;
        iso_fix(d);
    }
    return o;
}
DWORD API SetViewportExt(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x020E, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->vex, d->vey);
    if (d->mm == 7 || d->mm == 8) {
        if (x) d->vex = x;
        if (y) d->vey = y;
        iso_fix(d);
    }
    return o;
}
DWORD API GetWindowExt(HDC h) { struct dcs FAR *d = dptr(h); return d ? MAKELONG(d->wex, d->wey) : 0; }
DWORD API GetViewportExt(HDC h) { struct dcs FAR *d = dptr(h); return d ? MAKELONG(d->vex, d->vey) : 0; }
DWORD API GetWindowOrg(HDC h) { struct dcs FAR *d = dptr(h); return d ? MAKELONG(d->wox, d->woy) : 0; }
DWORD API GetViewportOrg(HDC h) { struct dcs FAR *d = dptr(h); return d ? MAKELONG(d->vox, d->voy) : 0; }
DWORD API OffsetViewportOrg(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x0211, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->vox, d->voy);
    d->vox += x; d->voy += y;
    return o;
}
DWORD API OffsetWindowOrg(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x020F, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->wox, d->woy);
    d->wox += x; d->woy += y;
    return o;
}
DWORD API SetWindowOrg(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x020B, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->wox, d->woy);
    d->wox = x; d->woy = y;
    return o;
}
DWORD API SetViewportOrg(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x020D, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->vox, d->voy);
    d->vox = x; d->voy = y;
    return o;
}
/* Punkte des Programms: Geraet = Client-Koordinaten (ohne ox/oy) */
BOOL API DPtoLP(HDC h, POINT FAR *p, short n)
{
    struct dcs FAR *d = dptr(h);
    short i;
    if (!d) return 0;
    for (i = 0; i < n; i++) {
        p[i].x = DX_(d, p[i].x + d->ox);
        p[i].y = DY_(d, p[i].y + d->oy);
    }
    return 1;
}
BOOL API LPtoDP(HDC h, POINT FAR *p, short n)
{
    struct dcs FAR *d = dptr(h);
    short i;
    if (!d) return 0;
    for (i = 0; i < n; i++) {
        p[i].x = LX(d, p[i].x) - d->ox;
        p[i].y = LY(d, p[i].y) - d->oy;
    }
    return 1;
}
DWORD API GetNearestColor(HDC h, DWORD c)
{
    struct dcs FAR *d = dptr(h);
    struct bmp FAR *b;
    if (d && d->mem && (b = bptr(d->bmo)) != 0 && b->np == 1 && prn_isbm(d->bmo)) {
        /* Drucker rastert Grau: Helligkeit (5R + 9G + 2B) / 16 wie
           HPPCL.DRV (gemessen, R_PRN Zustand.NearestColor.*) */
        WORD g = (WORD)(5 * (WORD)(BYTE)c + 9 * (WORD)(BYTE)(c >> 8) +
                        2 * (WORD)(BYTE)(c >> 16)) >> 4;
        return ((DWORD)g << 16) | (g << 8) | g;
    }
    if (d && d->mem && (b = bptr(d->bmo)) != 0 && b->np == 1)
        return MONO16(rgb2c(c)) ? 0xFFFFFFUL : 0;   /* einfarbige Bitmap */
    if ((BYTE)(c >> 24) == 1 || (BYTE)(c >> 24) == 2) {     /* Palette des DC */
        HDC sv = pal_cur;               /* (R_PAL NearestColor.Index*)   */
        DWORD r;
        pal_cur = h;
        r = px_rgb(rp(c));
        pal_cur = sv;
        return r;
    }
    return px_rgb(rp(c));
}

short API GetDeviceCaps(HDC h, short i)
{
    short v;
    if (GXMF(h) && !gx_isemf(h))        /* Metadatei: nur DT_METAFILE   */
        return i == 2 ? 5 : 0;
    v = prn_caps(h, i);                 /* Drucker (print.c)            */
    if (v != (short)0x8000)
        return v;
    switch (i) {
    case 8: return SCR_W;               /* HORZRES */
    case 10: return SCR_H;              /* VERTRES */
    case 4: return 208;                 /* HORZSIZE mm */
    case 6: return 156;
    case 12: return TC ? 32 : hc ? 16 : b8 ? 8 : 1;   /* BITSPIXEL */
    case 14: return b8 ? 1 : 4;         /* PLANES */
    case 24: return hc ? -1 : b8 ? 20 : 16;     /* NUMCOLORS (256: die statischen) */
    case 88: case 90: return 96;        /* LOGPIXELSX/Y */
    case 0: return 0x030A;              /* DRIVERVERSION */
    case 2: return 1;                   /* TECHNOLOGY: Rasterbild */
    case 16: return -1;                 /* NUMBRUSHES */
    case 18: return 16;                 /* NUMPENS */
    case 26: return 0x23;               /* PDEVICESIZE */
    case 30: return 0x0022;             /* LINECAPS: Polylinie, breit */
    case 32: return 0x0008;             /* POLYGONALCAPS: Rechteck */
    case 34: return 0x0004;             /* TEXTCAPS: Strich-genau */
    case 36: return 1;                  /* CLIPCAPS: Rechteck */
    case 38: return 0x0001 | 0x0008 | 0x0080 | 0x0400 | (b8 && !hc ? 0x0100 : 0);
                                        /* RASTERCAPS (+ RC_PALETTE)    */
    case 104: return b8 && !hc ? 256 : 0;   /* SIZEPALETTE */
    case 106: return b8 && !hc ? 20 : 0;    /* NUMRESERVED */
    case 108: return b8 && !hc ? 18 : 0;    /* COLORRES */
    case 40: case 42: return 36;        /* ASPECTX/Y (quadratische Punkte) */
    case 44: return 51;                 /* ASPECTXY */
    default: return 0;
    }
}

/* Breite eines Textes in einer TrueType-Schrift (dx: eigene Abstaende) */
static short tt_width(int t, LPCSTR s, WORD n, short FAR *dx)
{
    short w = 0;
    WORD i;
    if (!dx)
        return t < 0 ? n * FONT_W : (short)tt_sum(t, s, n);
    for (i = 0; i < n; i++)
        w += dx[i];
    return w;
}
/* Zusatz hinter Zeichen i (Geraetepunkte): Zeichenabstand - negativ
   nicht hinter dem letzten Zeichen - und Blocksatz an Leerzeichen
   (Fehlerterm *err) wie Windows 3.1 (R_TXT Ausmass2.*) */
static short tx_add(struct dcs FAR *d, short ex, LPCSTR s, WORD i, WORD n, short FAR *err)
{
    short a = (ex < 0 && i + 1 == n) ? 0 : ex;
    if (d->jn && s[i] == ' ') {
        short r = d->jx % d->jn;
        a += LSX(d, d->jx / d->jn);
        *err -= r < 0 ? -r : r;
        if (*err <= 0) {
            *err += d->jn;
            a += r < 0 ? -1 : 1;
        }
    }
    return a;
}
/* Breite wie GetTextExtent: Vorschuebe, Zeichenabstand, Blocksatz
   (Geraetepunkte, ohne Ueberhang) */
static short tx_width(struct dcs FAR *d, HDC h, int t, LPCSTR s, WORD n)
{
    short w = tt_width(t, s, n, 0), ex = LSX(d, GetTextCharacterExtra(h)), err = d->je;
    WORD i;
    if (ex || d->jn)
        for (i = 0; i < n; i++)
            w += tx_add(d, ex, s, i, n, &err);
    return w;
}
static BOOL tt_text(struct dcs FAR *d, HDC h, int t, BYTE FAR *l, short X, short Y, WORD opt,
                    LPRECT r, LPCSTR s, WORD n, short FAR *dx)
{
    const struct ttm FAR *m = tt_metrics(t);
    short w, base, top, k, px, acc, ex = 0, err = d->je, ov = tt_overhang(t), dk;
    BYTE syn = tt_synth(t), aok = 0;
    WORD i;
    PIX fg = rpd(d, d->tcol), bg = rp(d->bcol);
    const struct ttg FAR *tab;
    if (dx) {                           /* Abstaende logisch; Breite wie */
        w = n ? LSX(d, tt_width(t, s, n - 1, dx)) + (short)tt_adv(t, (BYTE)s[n - 1]) : 0;
    } else {                            /* Windows: letztes Zeichen voll */
        w = tx_width(d, h, t, s, n);
        ex = LSX(d, GetTextCharacterExtra(h));
    }
    if ((d->talign & 6) == 2)           /* TA_RIGHT: mit Ueberhang (R_MF */
        X -= w + ov;                    /* Text, kuenstlich fett)        */
    else if ((d->talign & 6) == 6)      /* TA_CENTER                    */
        X -= w / 2;
    if ((d->talign & 24) == 8)          /* TA_BOTTOM                    */
        base = Y - m->desc;
    else if ((d->talign & 24) == 24)    /* TA_BASELINE                  */
        base = Y;
    else
        base = Y + m->asc;
    top = base - m->asc;
    if ((r && (opt & 2)) || d->bkmode == 2) {   /* erst rastern, dann fuellen: */
        const struct ttg FAR *g;        /* sonst stand die Flaeche leer,  */
        const struct ttg FAR *q = tt_tab(t);    /* bis jede Glyphe        */
        for (i = 0; i < n; i++)         /* gerastert war (Office-Setup)   */
            if (!q || !q[TT_IX((BYTE)s[i])].ok)
                tt_glyph(t, (BYTE)s[i], &g);
    }
    if (r && (opt & 2))                 /* ETO_OPAQUE                   */
        cfill(d, LX(d, r->left), LY(d, r->top), LX(d, r->right), LY(d, r->bottom), bg, 0);
    if (d->bkmode == 2) {               /* Zelle auch bei ETO_OPAQUE     */
        RECT q;                         /* (Windows 3.1, R_TXT Bild.ExtTextOut) */
        q.left = X; q.top = top; q.right = X + w + ov; q.bottom = top + m->height;
        if (r && (opt & 4)) {
            RECT e;
            dev_rect(d, r, &e);
            rect_and(&q, &e);
        }
        if (q.left < q.right && q.top < q.bottom)
            cfill(d, q.left, q.top, q.right, q.bottom, bg, 0);
    }
    DS_ROWS(top - m->height / 4 - 2, top + m->height + m->height / 4 + 2);
    tgt(d);
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k];
        if (r && (opt & 4)) {           /* ETO_CLIPPED                  */
            RECT q;
            dev_rect(d, r, &q);
            rect_and(&c, &q);
        }
        if (c.left >= c.right || c.top >= c.bottom)
            continue;
noch:
        tab = tt_tab(t);
        px = X;
        acc = 0;
        err = d->je;
        if (ACQ) {
            card_on(c.left, top, c.right, top + m->height);
            acq_open(X - m->height / 4 - 2, top, X + w + ov + m->height / 4 + 2,
                     top + m->height, &c, fg);
        }
        i = 0;
        if (acq_o && tab && (dx ? d->mm == 1 : !ex && !d->jn)) {
            i = acq_str(tab, s, n, dx, &px, base);      /* meist: fertige */
            acc = px - X;                       /* Zeichen am Stueck      */
        }
        for (; i < n; i++) {
            const struct ttg FAR *g;
            const BYTE FAR *b;
            if (tab && (g = tab + TT_IX((BYTE)s[i]))->ok)   /* fertig     */
                b = (const BYTE FAR *)MKFP(SELOF(g), g->off);
            else {
                b = tt_glyph(t, (BYTE)s[i], &g);
                tab = tt_tab(t);
            }
            if (b && g->w) {            /* ganz ausserhalb: kein Aufruf  */
                short gx = px + g->xo, gy = base + g->yo;
                if (gx < c.right && gx + (short)g->w > c.left &&
                    gy < c.bottom && gy + (short)g->h > c.top)
                    bits_draw(gx, gy, b, g->w, g->h, (g->w + 7) >> 3, fg,
                              c.left, c.top, c.right, c.bottom);
            }
            if (dx) {
                acc += dx[i];
                px = X + LSX(d, acc);
            } else
                px += (short)g->adv + ((ex || d->jn) ? tx_add(d, ex, s, i, n, &err) : 0);
        }
        aok = 0;
        if (acq_o && (aok = acq_close()) == 0) {        /* zu gross: CPU  */
            short mg = m->height / 4 + 2, xr = px > X + w ? px : X + w;
            cpu_on(X - mg > c.left ? X - mg : c.left, top - mg > c.top ? top - mg : c.top,
                   xr + mg < c.right ? xr + mg : c.right,
                   top + m->height + mg < c.bottom ? top + m->height + mg : c.bottom, 1);
            goto noch;
        }
        for (dk = 11; dk <= 12; dk++) { /* unterstrichen, durchgestrichen; */
            short th = m->height / 16 + 1, ly, sh = 0;  /* Raster wie Windows: */
            RECT q;                     /* Laenge mit fettem Ueberhang,   */
            if (!l[dk])                 /* kursiv mitgeschert             */
                continue;
            ly = dk == 11 ? base + 1 + th / 2 : base - m->asc / 3;
            if (syn & 2)
                sh = (m->height - 1 - (ly - top)) / 2;
            q.left = X + sh; q.right = X + sh + w + (syn & 1); q.top = ly; q.bottom = ly + th;
            rect_and(&q, &c);
            if (q.left < q.right && q.top < q.bottom) {
                short yy;
                for (yy = q.top; yy < q.bottom; yy++)
                    if (!ACQ)
                        span(q.left, q.right, yy, fg, 0);
                if (ACQ)
                    rfill(q.left, q.top, q.right, q.bottom, fg, 0);
            }
        }
        {
            short mg = m->height / 4 + 2;
            ax0 = 32767;
            cpu_off();
            if (aok && ACQ) {
                ax0 = c.left; ay0 = c.top; ax1 = c.right; ay1 = c.bottom;
            }
            dirty_in(c.left, c.top, c.right, c.bottom, X - mg, top - mg,
                     (px > X + w ? px : X + w) + mg, top + m->height + mg);
        }
    }
    if (d->jn && !dx)                   /* Blocksatz: Fehler fortfuehren */
        d->je = err;
    if (d->talign & 1)                  /* TA_UPDATECP: rechts buendig   */
        d->cx += (d->talign & 6) == 2 ? -DSX(d, w) : (d->talign & 6) == 6 ? 0 : DSX(d, w);
    return 1;
}

/* OEM_FIXED_FONT (10): Zeichen ohne ANSI->OEM-Umsetzung mit dem 8x16-
   Zeichensatz der Codepage vom Kernel (NKD_VIOWIN VW_FONT) - fuer CONHOST
   (Textsitzung im Fenster: Rahmenzeichen wie im Textmodus) */
static WORD osel;
static WORD oem_font(void)
{
    if (!osel && (osel = seg_new(4096)) != 0 &&
        NK_FAILED(fapi_sel(NKD_VIOWIN, osel, VW_FONT, 0, 0))) {
        seg_del(osel);
        osel = 0;
    }
    return osel;
}

#pragma code_seg("acq_TEXT")
/* n Zeichen der Systemschrift ab X, Y (Geraet), op: mit Hintergrund */
static void sys_out(struct dcs FAR *d, short X, short Y, WORD opt, LPRECT r, LPCSTR s,
                    WORD n, BYTE op, BYTE oem, PIX fg, PIX bg)
{
    short k;
    tgt(d);
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k];
        if (r && (opt & 4)) {           /* ETO_CLIPPED                  */
            RECT q;
            dev_rect(d, r, &q);
            rect_and(&c, &q);
        }
        if (c.left >= c.right || c.top >= c.bottom ||
            Y >= c.bottom || Y + FONT_H <= c.top)
            continue;
        {                               /* nur Zeichen im Beschnitt (das   */
            short i0 = 0, i1 = (short)n;    /* Rechteck ist oft ein Teil) */
            if (c.left > X) i0 = (c.left - X) / FONT_W;
            if (c.right < X + (short)n * FONT_W) i1 = (c.right - X + FONT_W - 1) / FONT_W;
            if (ACQ && i0 < i1) {
                if (op) {
                    RECT q;
                    q.left = X + i0 * FONT_W; q.right = X + i1 * FONT_W;
                    q.top = Y; q.bottom = Y + FONT_H;
                    rect_and(&q, &c);
                    acq_rect(q.left, q.top, q.right, q.bottom, bg, 0);
                }
                card_on(c.left, Y, c.right, Y + FONT_H);
                acq_open(X + i0 * FONT_W, Y, X + i1 * FONT_W, Y + FONT_H, &c, fg);
            }
            text_run(X, Y, s, (short)n, oem ? TX_OEM : TX_ANSI, fg, bg, op, &c);
            ax0 = 32767;
            if (acq_o) {
                if (acq_close()) {
                    ax0 = c.left; ay0 = c.top; ax1 = c.right; ay1 = c.bottom;
                } else {
                    cpu_on(c.left, Y > c.top ? Y : c.top, c.right,
                           Y + FONT_H < c.bottom ? Y + FONT_H : c.bottom, 1);
                    text_run(X, Y, s, (short)n, oem ? TX_OEM : TX_ANSI, fg, bg, op, &c);
                    cpu_off();
                }
            }
            dirty_in(c.left, c.top, c.right, c.bottom, X + i0 * FONT_W, Y,
                     X + i1 * FONT_W, Y + FONT_H);
        }
    }
}
/* dasselbe mit Abstaenden (lpDx, Zeichenabstand, Blocksatz): Grund am
   Stueck, dann Zeichen fuer Zeichen; w = Breite des Ganzen */
static void sys_gap(struct dcs FAR *d, HDC h, short X, short Y, WORD opt, LPRECT r, LPCSTR s,
                    WORD n, short FAR *dx, short w, BYTE op, BYTE oem, PIX fg, PIX bg)
{
    short ex = LSX(d, GetTextCharacterExtra(h)), px = X, acc = 0;
    WORD i;
    if (op) {
        RECT q;
        q.left = X; q.right = X + w; q.top = Y; q.bottom = Y + FONT_H;
        if (r && (opt & 4)) {
            RECT e;
            dev_rect(d, r, &e);
            rect_and(&q, &e);
        }
        if (q.left < q.right && q.top < q.bottom)
            cfill(d, q.left, q.top, q.right, q.bottom, bg, 0);
    }
    for (i = 0; i < n; i++) {
        sys_out(d, px, Y, opt, r, s + i, 1, 0, oem, fg, bg);
        if (dx) {
            acc += dx[i];
            px = X + LSX(d, acc);
        } else
            px += FONT_W + tx_add(d, ex, s, i, n, &d->je);
    }
}
#pragma code_seg("gdi_TEXT")
BOOL API ExtTextOut(HDC h, short x, short y, WORD opt, LPRECT r, LPCSTR s, WORD n, short FAR *dx)
{
    struct dcs FAR *d = dptr(h);
    short k, X, Y, w;
    PIX fg, bg;
    BYTE op, oem;
    WORD fsv = fsel;
    RECT rn;
    if (gx_hook && gx_text(h, x, y, opt, r, s, n, dx))
        return 1;
    (void)dx;
    if (!d)
        return 0;
    if (d->talign & 1) {                /* TA_UPDATECP                  */
        x = d->cx; y = d->cy;
    }
    /* verkehrtes Rechteck: Windows dreht es um. MFC zeichnet so die rechte
       und untere Kante (Draw3dRect: FillSolidRect mit Breite bzw. Hoehe -1) */
    if (r) {
        dev_rect(d, r, &rn);                    /* gesaettigt: 32765 bleibt rechts */
        if (rn.left > rn.right || rn.top > rn.bottom) {
            RECT v;
            v = *r;
            if (rn.left > rn.right) { k = v.left; v.left = v.right; v.right = k; }
            if (rn.top > rn.bottom) { k = v.top; v.top = v.bottom; v.bottom = k; }
            rn = v;
            r = &rn;
        }
    }
    X = LX(d, x);
    Y = LY(d, y);
    {
        BYTE FAR *l;
        int t = font_tt(d->font, &l);
        if (t >= 0)
            return tt_text(d, h, t, l, X, Y, opt, r, s, n, dx);
    }
    if (dx)                             /* logische Abstaende (R_GD2)    */
        w = n ? LSX(d, tt_width(-1, s, n - 1, dx)) + FONT_W : 0;
    else
        w = tx_width(d, h, -1, s, n);
    if ((d->talign & 6) == 2)           /* TA_RIGHT                     */
        X -= w;
    else if ((d->talign & 6) == 6)      /* TA_CENTER                    */
        X -= w / 2;
    if ((d->talign & 24) == 8)          /* TA_BOTTOM                    */
        Y -= FONT_H;
    else if ((d->talign & 24) == 24)    /* TA_BASELINE                  */
        Y -= 12;
    fg = rpd(d, d->tcol);
    bg = rp(d->bcol);
    op = d->bkmode == 2;
    oem = d->font == HO(10);
    if (oem && oem_font())
        fsel = osel;
    DS_ROWS(Y, Y + FONT_H);
    tgt(d);
    if (r && (opt & 2))                 /* ETO_OPAQUE                   */
        cfill(d, LX(d, r->left), LY(d, r->top), LX(d, r->right), LY(d, r->bottom), bg, 0);
    if (dx || w != (short)n * FONT_W || d->jn)
        sys_gap(d, h, X, Y, opt, r, s, n, dx, w, op, oem, fg, bg);
    else
        sys_out(d, X, Y, opt, r, s, n, op, oem, fg, bg);
    fsel = fsv;
    if (d->talign & 1)
        d->cx += (d->talign & 6) == 2 ? -DSX(d, w) : (d->talign & 6) == 6 ? 0 : DSX(d, w);
    return 1;
}
BOOL API TextOut(HDC h, short x, short y, LPCSTR s, short n)
{
    if (GXMF(h))
        return gx_textout(h, x, y, s, n);
    return ExtTextOut(h, x, y, 0, 0, s, n, 0);
}
DWORD API GetTextExtent(HDC h, LPCSTR s, short n)
{
    struct dcs FAR *d = dptr(h);
    int t = d ? font_tt(d->font, 0) : -1;
    if (!d && GXMF(h))
        return 0;
    if (n <= 0)                         /* leer: 0/0 wie Windows 3.1,    */
        return 0;                       /* jede Schrift (R_TXT leer.*)   */
    if (t >= 0)
        return MAKELONG(DSX(d, tx_width(d, h, t, s, n) + tt_overhang(t)),
                                     DSY(d, tt_metrics(t)->height));
    if (!d)
        return MAKELONG(n * FONT_W, FONT_H);
    return MAKELONG(DSX(d, tx_width(d, h, -1, s, n)), DSY(d, FONT_H));
}
short API GetTextFace(HDC h, short n, LPSTR buf)
{
    struct dcs FAR *d = dptr(h);
    BYTE FAR *l;
    int t = d ? font_tt(d->font, &l) : -1;
    static BYTE __far tm[31];
    LPCSTR fn;
    if (t >= 0 && tt_rsinfo(t, tm, &fn))       /* Raster: echter Name   */
        fstrncpy(buf, fn, n);
    else if (t >= 0)
        fstrncpy(buf, (LPCSTR)(l + 18), n);
    else
        fstrncpy(buf, "System", n);
    return fstrlen(buf);
}
/* TEXTMETRIC (Win16, 31 Byte): 7 Worte Masse, tmWeight(14), Bytes
   tmItalic(16) .. tmCharSet(24), tmOverhang(25), tmDigitizedAspectX/Y(27/29) */
void tm_fill(BYTE FAR *tm)
{
    short FAR *t = (short FAR *)tm;
    fmemset(tm, 0, 31);
    t[0] = FONT_H;      /* tmHeight */
    t[1] = 12;          /* tmAscent */
    t[2] = 4;           /* tmDescent */
    t[3] = 0;           /* tmInternalLeading */
    t[4] = 2;           /* tmExternalLeading */
    t[5] = FONT_W;      /* tmAveCharWidth */
    t[6] = FONT_W;      /* tmMaxCharWidth */
    t[7] = 400;         /* tmWeight */
    tm[19] = 0x20;      /* tmFirstChar */
    tm[20] = 0xFF;      /* tmLastChar */
    tm[21] = 0x80;      /* tmDefaultChar */
    tm[22] = 0x20;      /* tmBreakChar */
    tm[23] = 0x30;      /* tmPitchAndFamily: FF_MODERN, feste Breite */
    tm[24] = 0;         /* tmCharSet: ANSI */
    *(short FAR *)(tm + 27) = 96;   /* tmDigitizedAspectX */
    *(short FAR *)(tm + 29) = 96;
}
/* TEXTMETRIC einer TrueType- oder Rasterschrift (ttf.c) */
void tt_tmfill(int t, BYTE FAR *l, BYTE FAR *tm)
{
    const struct ttm FAR *m = tt_metrics(t);
    short FAR *v = (short FAR *)tm;
    int fc = tt_find((LPCSTR)(l + 18), 0);
    BYTE st = fc >= 0 ? tt_facestyle(fc) : 0;
    tm_fill(tm);
    v[0] = m->height; v[1] = m->asc; v[2] = m->desc;
    v[3] = m->intlead; v[4] = m->extlead;
    v[5] = m->avgw; v[6] = m->maxw;
    v[7] = *(short FAR *)(l + 8) ? *(short FAR *)(l + 8) : 400;
    tm[16] = l[10]; tm[17] = l[11]; tm[18] = l[12];
    /* Bit 0 = variable Breite, 2 = Vektor, 4 = TrueType; Familie oben */
    tm[23] = (BYTE)((l[17] & 0xF0) | ((st & 0x10) ? 0 : 1) | ((st & 0x40) ? 0 : (st & 0x80) ? 2 : 2 | 4));
    tm[24] = (st & 0x20) ? 2 : 0;
    if (tt_ismas(t))                    /* ersetzt eine Rasterschrift    */
        tm[23] &= 0xF9;
    {
        LPCSTR fn;                              /* Rasterschrift: Kopf   */
        tt_rsinfo(t, tm, &fn);
    }
}
BOOL API GetTextMetrics(HDC h, void FAR *tm)
{
    struct dcs FAR *d = dptr(h);
    BYTE FAR *l;
    int t = d ? font_tt(d->font, &l) : -1;
    if (t >= 0)
        tt_tmfill(t, l, tm);
    else
        tm_fill(tm);
    if (d && d->mm != 1) {
        short FAR *v = (short FAR *)tm;
        short k;
        for (k = 0; k < 5; k++)         /* Hoehen und Breiten logisch   */
            v[k] = DSY(d, v[k]);
        v[5] = DSX(d, v[5]);
        v[6] = DSX(d, v[6]);
    }
    return 1;
}

DWORD API MoveTo(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x0214, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    o = MAKELONG(d->cx, d->cy);
    d->cx = x; d->cy = y;
    return o;
}
BOOL API MoveToEx(HDC h, short x, short y, POINT FAR *p)
{
    DWORD o = MoveTo(h, x, y);
    if (p) { p->x = LOWORD(o); p->y = HIWORD(o); }
    return 1;
}
DWORD API GetCurrentPosition(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d ? MAKELONG(d->cx, d->cy) : 0;
}
BOOL API LineTo(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x0213, 2, gxa))
            return 1;
    }
    if (!d) return 0;
    sl_c = 0;
    cline(d, LX(d, d->cx), LY(d, d->cy), LX(d, x), LY(d, y));
    d->cx = x; d->cy = y;
    return 1;
}
BOOL API Polyline(HDC h, POINT FAR *p, short n)
{
    short i;
    struct dcs FAR *d = dptr(h);
    if (GXR(h, 0x0325, n, p))
        return 1;
    if (!d || n < 2) return 0;
    sl_c = 0;
    for (i = 1; i < n; i++)
        cline(d, LX(d, p[i - 1].x), LY(d, p[i - 1].y), LX(d, p[i].x), LY(d, p[i].y));
    return 1;
}
/* gefuelltes Vieleck (Pinsel), Gerade-Ungerade-Regel; Punkte in
   Geraetekoordinaten: bis PMAX Ecken in festen Feldern, mehr in einem
   Segment fuer die Dauer des Aufrufs (pf_want/pf_done, 7 Byte je Ecke;
   vorher blieben groessere Vielecke leer, R_GD2 Vieleck) */
#define PMAX 256
#define PBIG 9000
static short __far pf_a[3 * PMAX];      /* fern: DGROUP ist voll         */
static signed char __far pf_b[PMAX];
static short FAR * __far pfx, FAR * __far pfy;
static short FAR * __far pxs_;
static signed char FAR * __far pxd_;    /* Richtung der Kante (WINDING) */
static WORD __far pf_sel;
static BYTE __far pf_wind;              /* 1: WINDING (Polygon setzt es) */
static const short FAR * __far pf_rc;   /* PolyPolygon: Punkte je Ring   */
static struct clip FAR * __far pf_out;  /* statt zu zeichnen: Region     */
#pragma code_seg("acq_TEXT")
static int pf_want(WORD n)
{
    if (n <= PMAX) {
        pfx = pf_a; pfy = pf_a + PMAX; pxs_ = pf_a + 2 * PMAX; pxd_ = pf_b;
        return 1;
    }
    if (n > PBIG || !(pf_sel = seg_new(n * 7)))
        return 0;
    pfx = (short FAR *)MKFP(pf_sel, 0); pfy = pfx + n; pxs_ = pfy + n;
    pxd_ = (signed char FAR *)(pxs_ + n);
    return 1;
}
static void pf_done(void)
{
    if (pf_sel)
        seg_del(pf_sel);
    pf_sel = 0;
}
#pragma code_seg("gdi_TEXT")
static short __far pf_nr;               /* 0: ein Ring aus n Punkten     */
static void pfill(struct dcs FAR *d, short n, PIX c, struct gobj FAR *br); /* GDI2_TEXT */
BOOL API Polygon(HDC h, POINT FAR *p, short n)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *br;
    short i;
    if (GXR(h, 0x0324, n, p))
        return 1;
    if (!d || n < 2)
        return 0;
    br = optr(d->brush);
    if (br && br->style != 1 && pf_want(n)) {
        for (i = 0; i < n; i++) {
            pfx[i] = LX(d, p[i].x);
            pfy[i] = LY(d, p[i].y);
        }
        pf_wind = GetPolyFillMode(h) == 2;
        pfill(d, n, rpd(d, br->color), br);
        pf_wind = 0;
        pf_done();
    }
    sl_c = 0;
    for (i = 1; i < n; i++)
        cline(d, LX(d, p[i - 1].x), LY(d, p[i - 1].y), LX(d, p[i].x), LY(d, p[i].y));
    cline(d, LX(d, p[n - 1].x), LY(d, p[n - 1].y), LX(d, p[0].x), LY(d, p[0].y));
    return 1;
}
/* PolyPolygon: alle Ringe in einem Durchgang fuellen (die Fuellart gilt
   ueber alle Ringe), danach die Raender. Windows 3.1 schliesst die Ringe
   nicht selbst (R_GDI Polyline.PolyPolygon: ein Viereck aus 4 Punkten
   bleibt links offen, gefuellt wird bis zur naechsten Kante) */
BOOL API PolyPolygon(HDC h, POINT FAR *p, short FAR *c, short n)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *br;
    short i, k, o;
    WORD t = 0;
    if (GXMF(h))
        return gx_polypoly(h, p, c, n);
    k = n > 0 && gx_hook && gx_rec(h, 0x0324, c[0], (const short FAR *)p);
    if (k || !d || n <= 0) {          /* Pfad: je Ring         */
        for (i = 0; i < n; i++) {
            if (i || !k)
                Polygon(h, p, c[i]);
            p += c[i];
        }
        return 1;
    }
    for (i = 0; i < n; i++)
        t = c[i] < 0 || t > PBIG ? PBIG + 1 : t + c[i];
    br = optr(d->brush);
    if (br && br->style != 1 && pf_want(t)) {
        for (i = 0; i < (short)t; i++) {
            pfx[i] = LX(d, p[i].x);
            pfy[i] = LY(d, p[i].y);
        }
        pf_rc = c;
        pf_nr = n;
        pf_wind = GetPolyFillMode(h) == 2;
        pfill(d, t, rpd(d, br->color), br);
        pf_wind = 0;
        pf_nr = 0;
        pf_done();
    }
    for (o = 0, k = 0; k < n; o += c[k++]) {
        POINT FAR *q = p + o;
        if (c[k] < 2)
            continue;
        sl_c = 0;
        for (i = 1; i < c[k]; i++)
            cline(d, LX(d, q[i - 1].x), LY(d, q[i - 1].y), LX(d, q[i].x), LY(d, q[i].y));
    }
    return 1;
}
BOOL API Rectangle(HDC h, short l, short t, short r, short b)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *br, FAR *pn;
    if (gx_hook) {
        short gxa[4];
        gxa[0] = l;
        gxa[1] = t;
        gxa[2] = r;
        gxa[3] = b;
        if (gx_rec(h, 0x041B, 4, gxa))
            return 1;
    }
    if (!d) return 0;
    br = optr(d->brush);
    pn = optr(d->pen);
    l = LX(d, l); r = LX(d, r); t = LY(d, t); b = LY(d, b);
    if (l > r) { short x = l; l = r; r = x; }   /* gespiegelte Abbildung */
    if (t > b) { short x = t; t = b; b = x; }
    if (r - l < 2 || b - t < 2)         /* Windows zeichnet nichts (R_GDI */
        return 1;                       /* Rectangle 1x1)                */
    if (br && br->style != 1) {         /* BS_NULL/BS_HOLLOW            */
        if (pn && pn->style != 5)
            gfill(d, l + 1, t + 1, r - 1, b - 1, br);
        else                            /* wie Windows: ohne Stift nur  */
            gfill(d, l, t, r - 1, b - 1, br);   /* rechts/unten 1 kleiner */
    }
    if (pn && pn->style != 5 && pwid(d, pn) > 1) {
        /* breiter Stift: Rahmen mittig auf dem Rand (R_GDI Stift.5),
           PS_INSIDEFRAME ganz innen */
        short w = pwid(d, pn), xl = l, xr = r - 1, yt = t, yb = b - 1;
        PIX c = rpd(d, pn->color);
        if (pn->style == 6) {
            xl += w / 2; yt += w / 2;
            xr = r - (w - w / 2); yb = b - (w - w / 2);
        }
        /* Ecken immer eckig, auch mit runden Stiften ab Breite 6 */
        xl -= w / 2; yt -= w / 2;
        xr += w - w / 2; yb += w - w / 2;
        cfill(d, xl, yt, xr, yt + w, c, ropof(d));
        cfill(d, xl, yb - w > yt + w ? yb - w : yt + w, xr, yb, c, ropof(d));
        if (yb - w > yt + w) {
            cfill(d, xl, yt + w, xl + w, yb - w, c, ropof(d));
            cfill(d, xr - w > xl + w ? xr - w : xl + w, yt + w, xr, yb - w, c, ropof(d));
        }
    } else if (pn && pn->style != 5) {
        PIX c = rpd(d, pn->color);
        BYTE ro = ropof(d);
        if (pn->style >= 1 && pn->style <= 4 && r - l > 1 && b - t > 1) {
            sl_c = 0;                   /* ab links oben im Uhrzeigersinn */
            sline(d, l, t, r - 1, t, c, (BYTE)pn->style);
            sline(d, r - 1, t, r - 1, b - 1, c, (BYTE)pn->style);
            sline(d, r - 1, b - 1, l, b - 1, c, (BYTE)pn->style);
            sline(d, l, b - 1, l, t, c, (BYTE)pn->style);
            return 1;
        }
        cfill(d, l, t, r, t + 1, c, ro);
        cfill(d, l, b - 1, r, b, c, ro);
        cfill(d, l, t + 1, l + 1, b - 1, c, ro);
        cfill(d, r - 1, t + 1, r, b - 1, c, ro);
    }
    return 1;
}
/* a * b <= c * e fuer vorzeichenlose 32-Bit-Werte (64-Bit-Produkt aus
   16-Bit-Haelften, ohne long long) */
static void m64(DWORD a, DWORD b, DWORD FAR *hi, DWORD FAR *lo)
{
    DWORD al = a & 0xFFFFU, ah = a >> 16, bl = b & 0xFFFFU, bh = b >> 16;
    DWORD ll = al * bl, lh = al * bh, hl = ah * bl, mid;
    mid = (ll >> 16) + (lh & 0xFFFFU) + (hl & 0xFFFFU);
    *lo = (ll & 0xFFFFU) | (mid << 16);
    *hi = ah * bh + (lh >> 16) + (hl >> 16) + (mid >> 16);
}
static int mle(DWORD a, DWORD b, DWORD c, DWORD e)
{
    DWORD h1, l1, h2, l2;
    m64(a, b, &h1, &l1);
    m64(c, e, &h2, &l2);
    return h1 < h2 || (h1 == h2 && l1 <= l2);
}
/* Punkt in der Ellipse wie Windows 3.1 (aus R_GDI Ellipse abgeleitet,
   fuer mittlere und grosse Ellipsen punktgenau): Halbachsen (w - 1/2)/2,
   Mitte des Rechtecks; drin, wenn |dy| <= yk(dx) + 0,4 (Spalte) oder
   |dx| <= xk(dy) + 0,4 (Zeile). Doppelte Koordinaten DX, DY (Abstand
   zur Mitte x 2), A4 = 4 Halbachse = 2 w - 1 */
static int ell_c(long D, long E, long A4, long B4)
{
    long s = 10 * E - 8, q;
    if (s <= 0)
        return 1;
    if (2 * D >= A4)
        return 0;
    q = A4 * A4 - 4 * D * D;
    return mle((DWORD)(4 * s * s), (DWORD)(A4 * A4), (DWORD)(100 * B4 * B4), (DWORD)q);
}
static int ell_in(long DX, long DY, long A4, long B4)
{
    if (DX < 0) DX = -DX;
    if (DY < 0) DY = -DY;
    return ell_c(DX, DY, A4, B4) || ell_c(DY, DX, B4, A4);
}
/* alte Naeherung (nur noch fuer Ellipsen ueber 1023 Punkte) */
static short ell_lo(short l, short t, short r, short b, short y)
{
    long A4 = 2L * (r - l) - 1, B4 = 2L * (b - t) - 1, DY = 2L * y - (t + b - 1);
    short lo = l, hi = (short)((l + r - 1) / 2);
    if (y < t || y >= b || !ell_in(2L * hi - (l + r - 1), DY, A4, B4))
        return r;
    while (lo < hi) {                   /* erster Punkt drin            */
        short m = (short)((lo + hi) / 2);
        if (ell_in(2L * m - (l + r - 1), DY, A4, B4)) hi = m; else lo = m + 1;
    }
    return lo;
}
/* Ellipse wie Windows 3.1 (R_GDI Ellipse, Map.Org, Boegen: punktgleich
   von 3x3 bis 32x44): Mittelpunktverfahren mit ganzen Halbachsen
   a = (w' - 1)/2, b = (h' - 1)/2 fuer die ungerade Groesse w' = w bzw.
   w - 1; bei gerader Breite/Hoehe wird die Mittelspalte/-zeile doppelt
   gezeichnet. ex_tab[dy] = halbe Breite der Zeile im Abstand dy. */
#define EXT_MAX 512
static short __far ex_t2[2][EXT_MAX];           /* zwei Plaetze: Ring =    */
static short __far ex_a[2] = { -1, -1 };        /* aussen und innen        */
static short __far ex_b[2] = { -1, -1 };
static short FAR * __far ex_tab;                /* Platz in Arbeit         */
static void ex_fix(short a, short b);           /* GDI2_TEXT */
static void ex_build(short a, short b)
{
    long a2 = (long)a * a, b2 = (long)b * b, d, x = 0, y = b;
    short i;
    for (i = 0; i <= b; i++)
        ex_tab[i] = -1;
    if (!b) {                                   /* flach: ganze Zeile  */
        ex_tab[0] = a;                          /* (R_GDI Ellipse 15x2) */
        return;
    }
    if (!a) {                                   /* eine Spalte (R_ELL  */
        for (i = 0; i <= b; i++)                /* ELL.2.h: ganze Hoehe */
            ex_tab[i] = 0;                      /* 2 breit)            */
        return;
    }
    if (b == 1 && a > 0) {                      /* drei Zeilen: aussen  */
        ex_tab[0] = a;                          /* je 1 kuerzer (R_GDI  */
        ex_tab[1] = a - 1;                      /* EllFlach w.3/w.4)    */
        return;
    }
    d = 4 * b2 - 4 * a2 * b + a2;               /* 4 F(x+1, y-1/2)    */
    while (y > 0 && b2 * (2 * x - 1) < a2 * (2 * y - 1)) { /* R_GDI EllSize */
        if (ex_tab[(short)y] < x) ex_tab[(short)y] = (short)x;
        if (d < 0)
            d += 4 * b2 * (2 * x + 3);
        else {
            d += 4 * b2 * (2 * x + 3) + 4 * a2 * (2 - 2 * y);
            y--;
        }
        x++;
    }
    d += -b2 * (4 * x + 3) + a2 * (3 - 4 * y);  /* 4 F(x+1/2, y-1)   */
    while (y >= 0) {
        if (ex_tab[(short)y] < x) ex_tab[(short)y] = (short)x;
        if (d > 0)
            d += 4 * a2 * (3 - 2 * y);
        else {
            d += 4 * b2 * (2 * x + 2) + 4 * a2 * (3 - 2 * y);
            x++;
        }
        y--;
    }
    if (a <= 35 && b <= 31)
        ex_fix(a, b);
}
#pragma code_seg("acq_TEXT")            /* gdi_TEXT ist voll            */
/* Zeile y einer Ellipse bzw. eines Rechtecks mit runden Ecken der Groesse
   w x h (ab 0, 0) -> 1 und *L..*R, 0 = leer. a, b = Halbachsen der Ecken
   (werden auf die Form begrenzt; Ellipse = ganze Form). k = Art:
     0 duenner Rand: Mittelspalte/-zeile bei gerader Groesse doppelt,
       a hoechstens (w - 1)/2
     1 Region, NULL-Stift, breiter PS_SOLID-Stift (aussen und Loch): bei
       gerader Groesse fehlt die Mittelspalte/-zeile, a hoechstens w/2;
       untere Haelfte je Seite 1 mehr, nie mehr als die Zeile darueber
     2 breiter PS_INSIDEFRAME-Stift: wie 0, nur rechts unten endet der
       Rand anders (ungerade Hoehe: in der letzten Zeile mit mindestens
       zwei Punkten Stufe nur bis zu deren Anfang; schmale Ellipsen mit
       Spitze: 1 Punkt nach innen)
   Gemessen mit R_ELL in Windows 3.11, docs/WIN16-TEST.md "Ringe". */
#define SH_RAND  0
#define SH_RGN   1
#define SH_INNEN 2
static int shp_lr(BYTE k, short w, short h, short a, short b, short y,
                  short FAR *L, short FAR *R)
{
    short am, bm, d, v, u, i, n, un;
    BYTE q = (BYTE)(k & 16 ? 1 : 0);            /* Platz der Tabelle      */
    k &= 3;
    if (w < 1 || h < 1 || y < 0 || y >= h || (k == SH_INNEN && (w < 2 || h < 2)))
        return 0;
    *L = 0;
    *R = w - 1;
    am = (k == SH_RGN ? w : w - 1) / 2;
    bm = (k == SH_RGN ? h : h - 1) / 2;
    if (a > am) a = am;
    if (b > bm) b = bm;
    if (a < 1 || b < 1)
        return 1;                               /* gerade Seiten          */
    un = y > (h - 1) / 2;                       /* untere Haelfte         */
    d = un ? y - (h - 1 - b) : b - y;
    if (d <= 0)
        return 1;
    if (a >= EXT_MAX || b >= EXT_MAX) {         /* sehr gross: Naeherung  */
        v = a - ell_lo(0, 0, 2 * a + 1, 2 * b + 1, b - d);
        if (v < 0)
            return 0;
        *L = a - v;
        *R = w - 1 - a + v;
        return 1;
    }
    ex_tab = ex_t2[q];
    if (a != ex_a[q] || b != ex_b[q]) {
        ex_build(a, b);
        ex_a[q] = a;
        ex_b[q] = b;
    }
    v = ex_tab[d];
    if (v < 0)
        return 0;
    if (k == SH_RGN && un) {
        v++;
        if (v > ex_tab[d - 1]) v = ex_tab[d - 1];
    }
    u = v;                                      /* rechts                 */
    if (k == SH_INNEN && a == am && b == bm) {
        if (!ex_tab[b]) {                       /* oben/unten Spitze      */
            if (w & 1) {
                if (d == b)
                    return 0;
                if (un) {
                    n = 0;
                    if (!(h & 1))
                        for (i = 1; i <= b; i++)
                            n += ex_tab[i] == a;
                    if (v < a || (!(h & 1) && d > n / 2))
                        u--;
                    if (w == 5 && h == 9 && d == 3) {   /* Einzelfall    */
                        v = 0;
                        u = 1;
                    }
                }
            } else if (un && d == b && (h & 1))
                return 0;
        } else if (un && (h & 1)) {
            for (i = 1; i < b && ex_tab[i] - ex_tab[i + 1] < 2; i++)
                ;
            if (i == d)
                u = d < b ? ex_tab[d + 1] + 1 : 0;
        }
    }
    *L = a - v;
    *R = w - 1 - a + u;
    return *L <= *R;
}
/* linker Rand der Zeile y der duennen Ellipse (l..r-1, t..b-1), r = leer */
static short ell_l(short l, short t, short r, short b, short y)
{
    short L, R;
    return shp_lr(SH_RAND, r - l, b - t, r - l, b - t, y - t, &L, &R) ? l + L : r;
}
/* dasselbe fuer runde Ecken mit den Halbachsen ea, eb (k = Art 0/1) */
static short rr_l(BYTE k, short l, short t, short r, short b, short ea, short eb, short y)
{
    short L, R;
    return shp_lr(k, r - l, b - t, ea, eb, y - t, &L, &R) ? l + L : r;
}
/* Ellipse/RoundRect mit breitem Stift (Breite e, Ecken cw x ch): Form
   aussen minus Loch, im Loch der Pinsel. PS_SOLID mittig auf dem Rand mit
   den Formen der Regionen, PS_INSIDEFRAME im Rechteck */
static void shp_ring(struct dcs FAR *d, short l, short t, short r, short b,
                     short cw, short ch, short e, int innen, struct gobj FAR *br, PIX c)
{
    short w = r - l, h = b - t, y, L, R, Li, Ri, iw, ih;
    short oa, ob, ia, ib;
    BYTE ro = ropof(d), k;
    if (innen) {
        k = SH_INNEN;
        oa = cw / 2; ob = ch / 2;
        iw = w - 2 * e; ih = h - 2 * e;
        ia = (cw - 2 * e) / 2; ib = (ch - 2 * e) / 2;
    } else {
        k = SH_RGN;
        l -= e / 2; t -= e / 2;
        iw = w - e - 1; ih = h - e - 1;
        w += e - 1; h += e - 1;
        oa = (cw + e) / 2; ob = (ch + e) / 2;
        ia = (cw - e) / 2; ib = (ch - e) / 2;
        if (cw < e || ch < e) {                 /* Loch mit geraden Ecken */
            ia = 0;                             /* 1 groesser             */
            iw++; ih++;
        }
    }
    for (y = 0; y < h; y++) {
        if (!shp_lr(k, w, h, oa, ob, y, &L, &R))
            L = 0, R = -1;
        if (!shp_lr(k | 16, iw, ih, ia, ib, y - e, &Li, &Ri)) {
            if (L <= R)
                cfill(d, l + L, t + y, l + R + 1, t + y + 1, c, ro);
            continue;
        }
        Li += e; Ri += e;
        if (L < Li && L <= R)
            cfill(d, l + L, t + y, l + (Li <= R ? Li : R + 1), t + y + 1, c, ro);
        if (br && br->style != 1)
            gfill(d, l + Li, t + y, l + Ri + 1, t + y + 1, br);
        if (Ri < R)
            cfill(d, l + (Ri + 1 > L ? Ri + 1 : L), t + y, l + R + 1, t + y + 1, c, ro);
    }
}
#pragma code_seg("gdi_TEXT")
/* Ellipse und RoundRect (Geraetekoordinaten, r/b ausschliesslich):
   Zeilen nach rr_l, Rand = Punkte mit einem Nachbarn oben/unten
   draussen (Windows 3.1, R_GDI Ellipse/RoundRect) */
static void ell_sty(struct dcs FAR *d, short l, short t, short r, short b,
                    short sx, short sy, short ex, short ey, short art, PIX c, BYTE st);
/* Pinsel deckend in einer reinen Farbe (kein Muster, kein Raster, R2_
   COPYPEN, nicht Druckseite) -> Punktwert in *c; Ziel ist gesetzt (tgt) */
static int br_solid(struct dcs FAR *d, struct gobj FAR *br, PIX FAR *c)
{
    if ((d->rop2 != 13 && d->rop2 >= 1 && d->rop2 <= 16) || br->width || (br->color >> 24) ||
        tnp == 1 || (d->mem && prn_isbm(d->bmo)) ||
        (tnp == 4 && !hc && !b8 && wd_pat(br->color, 0)))
        return 0;
    *c = rp(br->color);
    return 1;
}
/* ew, eh = Ecken (RoundRect w, h; Ellipse: Breite - 1, Hoehe - 1) */
static void shp_draw(struct dcs FAR *d, short l, short t, short r, short b, short ew, short eh)
{
    struct gobj FAR *br = optr(d->brush), FAR *pn = optr(d->pen);
    short y, y2, L, Lu, Ld, R, e, np, m, sty, ea, eb;
    BYTE ro, frei, fv, k;
    PIX c = 0, bc = 0;
    if (l > r) { y = l; l = r; r = y; }
    if (t > b) { y = t; t = b; b = y; }
    np = !pn || pn->style == 5;
    if (np) { r--; b--; }               /* ohne Stift 1 kleiner (Windows) */
    if (r - l < 2 - np || b - t < 2 - np)
        return;                         /* Windows zeichnet nichts       */
    if (ew < 0) ew = -ew;
    if (eh < 0) eh = -eh;
    if (!np) c = rpd(d, pn->color);
    ro = ropof(d);
    if (!np && (e = pwid(d, pn)) > 1) {
        shp_ring(d, l, t, r, b, ew, eh, e, pn->style == 6, br, c);
        return;
    }
    k = (BYTE)(np ? SH_RGN : SH_RAND);
    ea = ew / 2; eb = eh / 2;
    m = (r - l - !np) / 2;
    y = (b - t - !np) / 2;
    sty = ea >= m && eb >= y;           /* ganze Ellipse                 */
    if (eb > y) eb = y;
    if (!ea) eb = 0;
    /* reine Farben: Pinsel nicht je Zeile neu bestimmen; liegt die Form
       ganz in einem Rechteck des Beschnitts, ohne ihn zeichnen */
    fv = (BYTE)(br && br->style != 1 ? (br_solid(d, br, &bc) ? 1 : 2) : 0);
    frei = (BYTE)(d->c.n == 1 && !ro && l >= d->c.r[0].left && t >= d->c.r[0].top &&
                  r <= d->c.r[0].right && b <= d->c.r[0].bottom &&
                  l >= 0 && t >= 0 && r <= tw && b <= th);
    /* ax0: rfill liess gerade die 2D-Einheit fuellen, die Meldung gehoert
       dazu; sonst reicht eine fuer die ganze Form am Schluss */
#define SHF(x0, y0, x1, y1, q) do { \
        if (frei) { rfill(x0, y0, x1, y1, q, 0); if (ax0 != 32767) gdi_dirty(x0, y0, x1, y1); } \
        else cfill(d, x0, y0, x1, y1, q, ro); } while (0)
    sty = !np && pn->style >= 1 && pn->style <= 4;
    tgt(d);
    if (tscr && !gdir && !gdi_sbon && !acq_on && ax0 == 32767 && b - t > 2)
        for (y = 0; y < d->c.n; y++)    /* einmal ganz statt je Zeile    */
            dirty_in(d->c.r[y].left, d->c.r[y].top, d->c.r[y].right, d->c.r[y].bottom,
                     l, t, r, b);
    Lu = r;
    L = rr_l(k, l, t, r, b, ea, eb, t);
    for (y = t; y < b; y = y2) {
        y2 = y + 1;
        Ld = rr_l(k, l, t, r, b, ea, eb, y + 1);
        if (L < r) {
            R = r - 1 - (L - l);
            m = l + r - 1;              /* Spiegel: x -> m - x           */
            e = Lu > Ld ? Lu : Ld;         /* Nachbar oben/unten draussen */
            if (e > R) e = R + 1;
            if (e <= L) e = L + 1;
            /* gerader Teil zwischen den Ecken: alle Zeilen am Stueck
               (die Knoepfe des Rechners sind fast nur das) */
            if (Lu == l && L == l && Ld == l && y > t + eb)
                for (; y2 < b - 1 && y2 + 1 < b - eb - 1; y2++)
                    ;
            if (np) {
                if (fv == 1)
                    SHF(L, y, R + 1, y2, bc);
                else if (fv)
                    gfill(d, L, y, R + 1, y2, br);
            } else {
                if (fv && e <= m - e) {
                    if (fv == 1)
                        SHF(e, y, m - e + 1, y2, bc);
                    else
                        gfill(d, e, y, m - e + 1, y2, br);
                }
                if (!sty) {             /* gestrichelt: danach ell_sty */
                    SHF(L, y, e, y2, c);
                    m = m - e + 1 > e ? m - e + 1 : e;
                    if (m <= R)
                        SHF(m, y, R + 1, y2, c);
                }
            }
        }
        Lu = L;
        L = Ld;
    }
    if (frei && !ACQ)
        gdi_dirty(l, t, r, b);
#undef SHF
    if (sty)
        ell_sty(d, l, t, r, b, ea, eb, 0, 0, 3, c, pn->style);
}
BOOL API Ellipse(HDC h, short l, short t, short r, short b)
{
    struct dcs FAR *d = dptr(h);
    if (gx_hook) {
        short gxa[4];
        gxa[0] = l;
        gxa[1] = t;
        gxa[2] = r;
        gxa[3] = b;
        if (gx_rec(h, 0x0418, 4, gxa))
            return 1;
    }
    if (!d) return 0;
    l = LX(d, l); r = LX(d, r); t = LY(d, t); b = LY(d, b);
    shp_draw(d, l, t, r, b, (r > l ? r - l : l - r) - 1, (b > t ? b - t : t - b) - 1);
    return 1;
}
BOOL API RoundRect(HDC h, short l, short t, short r, short b, short w, short hh)
{
    struct dcs FAR *d = dptr(h);
    short ew, eh;
    if (gx_hook) {
        short gxa[6];
        gxa[0] = l; gxa[1] = t; gxa[2] = r; gxa[3] = b;
        gxa[4] = w; gxa[5] = hh;
        if (gx_rec(h, 0x061C, 6, gxa))
            return 1;
    }
    if (!d) return 0;
    ew = LX(d, l + w) - LX(d, l);
    eh = LY(d, t + hh) - LY(d, t);
    l = LX(d, l); r = LX(d, r); t = LY(d, t); b = LY(d, b);
    shp_draw(d, l, t, r, b, ew, eh);
    return 1;
}
/* Boegen wie Windows 3.1 (gemessen mit R_ELL /B, docs/WIN16-TEST.md
   "Boegen"): Rand der Ellipse als Punktfolge gegen den Uhrzeigersinn.
   Von den beiden Randpunkten, zwischen denen der Strahl von der
   (ganzzahligen) Mitte zum Zielpunkt durchgeht, zaehlt der, der dem
   Zielpunkt naeher liegt, bei Gleichstand am Anfang der hintere, am Ende
   der vordere. Duenne Arcs und Chords lassen den Endpunkt weg. Breiter
   Stift: der Stift an jedem Punkt (pen_dot), dazu die geraden Kanten als
   breite Linien; PS_INSIDEFRAME: dasselbe in der um Breite/2 kleineren
   Ellipse. */
#pragma code_seg("acq_TEXT")            /* gdi_TEXT ist voll            */
static void apx(struct dcs FAR *d, short x, short y, PIX c, BYTE ro)
{
    cfill(d, x, y, x + 1, y + 1, c, ro);
}
/* duenne Linie wie LineTo; om: Bit 0 ohne Anfangs-, Bit 1 ohne Endpunkt */
static void aline(struct dcs FAR *d, short x0, short y0, short x1, short y1, BYTE om, PIX c, BYTE ro)
{
    long dx, dy, e, e2;
    short sx, sy;
    int zu;
    LSTEP_INIT;
    for (;;) {
        zu = x0 == x1 && y0 == y1;
        if (!(om & 1) && !(zu && (om & 2)))
            apx(d, x0, y0, c, ro);
        om &= 2;
        if (zu)
            break;
        LSTEP;
    }
}
/* Runde Stifte 6-24 (Breite ab 6 ist bei Windows rund, darunter ein
   Quadrat): je Zeile Punkte links und rechts der Mitte (links * 16 +
   rechts), erste Zeile (p + 1) / 2 ueber der Mitte; gemessen in
   Windows 3.11 */
static const BYTE __far pn_tab[] = {
    0x10, 0x21, 0x32, 0x32, 0x32, 0x21, 0x10, 0x21, 0x32, 0x42, 0x42,
    0x42, 0x32, 0x10, 0x21, 0x32, 0x43, 0x43, 0x43, 0x32, 0x21, 0x10,
    0x32, 0x43, 0x43, 0x53, 0x53, 0x53, 0x43, 0x43, 0x10, 0x32, 0x43,
    0x44, 0x54, 0x54, 0x54, 0x44, 0x43, 0x32, 0x10, 0x32, 0x43, 0x54,
    0x54, 0x64, 0x64, 0x64, 0x54, 0x54, 0x43, 0x10, 0x32, 0x43, 0x54,
    0x55, 0x65, 0x65, 0x65, 0x55, 0x54, 0x43, 0x32, 0x10, 0x32, 0x43,
    0x54, 0x64, 0x65, 0x75, 0x75, 0x75, 0x65, 0x64, 0x54, 0x43, 0x10,
    0x43, 0x54, 0x65, 0x65, 0x76, 0x76, 0x76, 0x76, 0x76, 0x65, 0x65,
    0x54, 0x43, 0x10, 0x32, 0x43, 0x54, 0x65, 0x75, 0x76, 0x86, 0x86,
    0x86, 0x76, 0x75, 0x65, 0x54, 0x43, 0x21, 0x43, 0x54, 0x65, 0x76,
    0x77, 0x87, 0x87, 0x87, 0x87, 0x87, 0x77, 0x76, 0x65, 0x54, 0x43,
    0x21, 0x43, 0x54, 0x65, 0x76, 0x86, 0x87, 0x97, 0x97, 0x97, 0x97,
    0x97, 0x87, 0x86, 0x76, 0x65, 0x54, 0x21, 0x43, 0x54, 0x65, 0x76,
    0x87, 0x87, 0x98, 0x98, 0x98, 0x98, 0x98, 0x87, 0x87, 0x76, 0x65,
    0x54, 0x32, 0x21, 0x43, 0x54, 0x65, 0x76, 0x87, 0x97, 0x98, 0xA8,
    0xA8, 0xA8, 0xA8, 0xA8, 0x98, 0x97, 0x87, 0x76, 0x65, 0x54, 0x21,
    0x43, 0x65, 0x76, 0x87, 0x88, 0x98, 0x99, 0xA9, 0xA9, 0xA9, 0xA9,
    0xA9, 0x99, 0x98, 0x88, 0x87, 0x76, 0x65, 0x43, 0x21, 0x43, 0x65,
    0x76, 0x87, 0x98, 0x98, 0xA9, 0xA9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9,
    0xA9, 0xA9, 0x98, 0x98, 0x87, 0x76, 0x65, 0x21, 0x43, 0x65, 0x76,
    0x87, 0x98, 0x99, 0xA9, 0xAA, 0xBA, 0xBA, 0xBA, 0xBA, 0xBA, 0xAA,
    0xA9, 0x99, 0x98, 0x87, 0x76, 0x65, 0x43, 0x21, 0x43, 0x65, 0x76,
    0x87, 0x98, 0xA9, 0xA9, 0xBA, 0xBA, 0xCA, 0xCA, 0xCA, 0xCA, 0xCA,
    0xBA, 0xBA, 0xA9, 0xA9, 0x98, 0x87, 0x76, 0x65, 0x21, 0x54, 0x76,
    0x87, 0x98, 0xA9, 0xA9, 0xBA, 0xBA, 0xCB, 0xCB, 0xCB, 0xCB, 0xCB,
    0xCB, 0xCB, 0xBA, 0xBA, 0xA9, 0xA9, 0x98, 0x87, 0x76, 0x43
};
#define PN_MAX 128
static short __far pn_w = 0;            /* Breite in pn_l/pn_r, 0 = keine */
static short __far pn_o;                /* Zeilen ueber der Mitte         */
static BYTE __far pn_l[PN_MAX], __far pn_r[PN_MAX];
/* Maske fuer die Vereinigung aller Stiftpunkte (jeder Bildpunkt nur
   einmal: ROP2, Tempo); 0 = gleich zeichnen */
static WORD __far mk_sel = 0;
static short __far mk_x, __far mk_y, __far mk_bw, __far mk_h;

static void pen_set(short w)
{
    short y, L, R, p, q;
    const BYTE __far *t = pn_tab;
    if (w == pn_w || w < 6 || w >= PN_MAX)
        return;
    pn_w = w;
    pn_o = (w + 1) / 2;
    if (w <= 24) {
        for (p = 6; p < w; p++)
            t += p;
        for (y = 0; y < w; y++) {
            pn_l[y] = t[y] >> 4;
            pn_r[y] = t[y] & 15;
        }
        return;
    }
    q = 2 * pn_o;                       /* groesser: wie eine Region      */
    for (y = 0; y < w; y++) {
        if (!shp_lr(SH_RGN | 16, q, q, pn_o, pn_o, y, &L, &R))
            L = R = pn_o;
        if (R >= w) R = w - 1;
        pn_l[y] = (BYTE)(pn_o - L);
        pn_r[y] = (BYTE)(R > pn_o ? R - pn_o : 0);
    }
}
static void pen_box(struct dcs FAR *d, short x0, short y0, short x1, short y1, PIX c)
{
    BYTE FAR *p;
    short x;
    if (!mk_sel) {
        cfill(d, x0, y0, x1, y1, c, ropof(d));
        return;
    }
    x0 -= mk_x; x1 -= mk_x; y0 -= mk_y; y1 -= mk_y;
    if (x0 < 0) x0 = 0;
    if (x1 > mk_bw * 8) x1 = mk_bw * 8;
    if (y0 < 0) y0 = 0;
    if (y1 > mk_h) y1 = mk_h;
    for (; y0 < y1; y0++) {
        p = (BYTE FAR *)MKFP(mk_sel, (WORD)y0 * (WORD)mk_bw);
        for (x = x0; x < x1; )
            if (!(x & 7) && x + 8 <= x1) {
                p[x >> 3] = 0xFF;
                x += 8;
            } else {
                p[x >> 3] |= (BYTE)(0x80 >> (x & 7));
                x++;
            }
    }
}
static void pen_dot(struct dcs FAR *d, short x, short y, short w, PIX c)
{
    short i;
    if (w < 6 || w >= PN_MAX) {
        pen_box(d, x - w / 2, y - w / 2, x + w - w / 2, y + w - w / 2, c);
        return;
    }
    for (i = 0; i < w; i++)
        pen_box(d, x - pn_l[i], y - pn_o + i, x + pn_r[i] + 1, y - pn_o + i + 1, c);
}
/* Schraeger Schritt zwischen zwei Punkten: eckige Stifte sind an der
   unteren Stelle zum oberen Punkt hin 1 Punkt breiter */
static void pen_diag(struct dcs FAR *d, short x0, short y0, short x1, short y1, short w, PIX c)
{
    short t;
    if (w >= 6 || x0 == x1 || y0 == y1)
        return;
    if (y0 > y1) { t = x0; x0 = x1; x1 = t; y1 = y0; }
    x1 = x0 > x1 ? x1 + w - w / 2 : x1 - w / 2 - 1;
    pen_box(d, x1, y1 - w / 2, x1 + 1, y1 + w - w / 2, c);
}
/* Schraege Linie mit rundem Stift: Umriss = Stift an beiden Enden und
   dazwischen links und rechts je die duenne Linie, verschoben um den
   Beruehrpunkt des Stifts. Der haengt nur von der Steigung |dx| : dy ab
   (bis 1/2, bis 1, unter 2, ab 2). Je Stift 6-24 vier Punkte oben und
   vier unten, Zeile * 16 + Abstand nach links (nach rechts 1 weniger,
   bei ungerader Breite hoechstens w/2 - 1); gemessen in Windows 3.11 */
static const BYTE __far ln_tab[19][8] = {
    { 0x13, 0x22, 0x22, 0x31, 0x13, 0x22, 0x13, 0x22 },
    { 0x14, 0x23, 0x32, 0x41, 0x14, 0x23, 0x23, 0x22 },
    { 0x14, 0x23, 0x32, 0x41, 0x14, 0x23, 0x23, 0x32 },
    { 0x15, 0x34, 0x43, 0x51, 0x15, 0x34, 0x34, 0x32 },
    { 0x15, 0x34, 0x43, 0x51, 0x15, 0x34, 0x34, 0x42 },
    { 0x16, 0x35, 0x53, 0x61, 0x16, 0x35, 0x44, 0x42 },
    { 0x16, 0x35, 0x53, 0x61, 0x16, 0x35, 0x44, 0x52 },
    { 0x17, 0x45, 0x54, 0x71, 0x17, 0x45, 0x45, 0x52 },
    { 0x17, 0x46, 0x64, 0x71, 0x17, 0x46, 0x55, 0x62 },
    { 0x18, 0x46, 0x64, 0x81, 0x18, 0x46, 0x55, 0x62 },
    { 0x28, 0x47, 0x74, 0x82, 0x28, 0x47, 0x65, 0x73 },
    { 0x29, 0x57, 0x75, 0x92, 0x29, 0x57, 0x66, 0x73 },
    { 0x29, 0x57, 0x75, 0x92, 0x29, 0x57, 0x66, 0x83 },
    { 0x2A, 0x58, 0x85, 0xA2, 0x2A, 0x58, 0x76, 0x83 },
    { 0x2A, 0x68, 0x86, 0xA2, 0x2A, 0x68, 0x77, 0x93 },
    { 0x2B, 0x69, 0x96, 0xB2, 0x2B, 0x69, 0x87, 0x93 },
    { 0x2B, 0x69, 0x96, 0xB2, 0x2B, 0x69, 0x87, 0xA3 },
    { 0x2C, 0x6A, 0xA6, 0xC2, 0x2C, 0x6A, 0x97, 0xA3 },
    { 0x2C, 0x7A, 0xA7, 0xC2, 0x2C, 0x7A, 0x98, 0xB3 }
};
/* Punkte der duennen Linie zeilenweise: flache Linien machen den ersten
   Schritt nach unten sofort, Gleichstand mit Schritt; steile nur nach
   rechts */
struct lwalk { long dx, dy, e; short x, y, sx, x1, y1, fl; };
static struct lwalk __far lw[2];
static void lw_init(struct lwalk FAR *a, short x0, short y0, short x1, short y1)
{
    a->sx = x1 > x0 ? 1 : -1;
    a->dx = x1 > x0 ? (long)x1 - x0 : (long)x0 - x1;
    a->dy = (long)y1 - y0;
    a->fl = a->dx >= a->dy;
    a->e = a->fl ? 1 - a->dx : (x1 > x0) - a->dy;
    a->x = x0; a->y = y0; a->x1 = x1; a->y1 = y1;
}
static int lw_step(struct lwalk FAR *a)         /* 0 = am Ende           */
{
    if (a->x == a->x1 && a->y == a->y1)
        return 0;
    if (a->fl) {
        a->x += a->sx;
        a->e += 2 * a->dy;
        if (a->e > 0) { a->y++; a->e -= 2 * a->dx; }
    } else {
        a->y++;
        a->e += 2 * a->dx;
        if (a->e > 0) { a->x += a->sx; a->e -= 2 * a->dy; }
    }
    return 1;
}
static void rline(struct dcs FAR *d, short x0, short y0, short x1, short y1, short w, PIX c)
{
    short vy[2], vx[2], y, i, k, n, L, R, lo, hi, m = w & 1 ? w / 2 - 1 : w, dy = y1 - y0;
    long ax = x1 > x0 ? (long)x1 - x0 : (long)x0 - x1;
    k = 2 * ax <= dy ? 0 : ax <= dy ? 1 : ax < 2L * dy ? 2 : 3;
    for (i = 0; i < 2; i++) {                   /* 0 oben, 1 unten       */
        BYTE v = ln_tab[(w > 24 ? 24 : w) - 6][4 * i + k];
        n = w > 24 ? w + (w & 1) : 24;
        vy[i] = (short)(((v >> 4) * n + 12) / 24);
        vx[i] = (short)(((v & 15) * n + 12) / 24);
        if (!i) vy[i] = -vy[i];
        if (!ax) { vy[i] = 0; vx[i] = pn_l[pn_o]; }
        if ((i == 0) == (x1 >= x0)) {           /* rechte Kante          */
            vx[i] = vx[i] - 1 > m ? m : vx[i] - 1;
            if (!ax) vx[i] = pn_r[pn_o];
        } else
            vx[i] = -vx[i];
        lw_init(&lw[i], x0, y0, x1, y1);
    }
    for (y = -pn_o; y < dy - pn_o + w; y++) {
        L = 32767; R = -32767;
        n = y + pn_o;
        if (n < w) { L = x0 - pn_l[n]; R = x0 + pn_r[n]; }
        n = y + pn_o - dy;
        if (n >= 0 && n < w) {
            if (x1 - pn_l[n] < L) L = x1 - pn_l[n];
            if (x1 + pn_r[n] > R) R = x1 + pn_r[n];
        }
        for (i = 0; dy && i < 2; i++) {
            struct lwalk FAR *a = &lw[i];
            n = y - vy[i];
            if (n < 0 || n > dy)
                continue;
            lo = hi = a->x;
            while (lw_step(a)) {
                if ((a->fl && a->y == y0 ? 1 : a->y - y0) != n)
                    break;
                if (a->x < lo) lo = a->x;
                if (a->x > hi) hi = a->x;
            }
            if (lo + vx[i] < L && (i == 0) != (x1 >= x0)) L = lo + vx[i];
            if (hi + vx[i] > R && (i == 0) == (x1 >= x0)) R = hi + vx[i];
        }
        if (L <= R)
            pen_box(d, L, y0 + y, R + 1, y0 + y + 1, c);
    }
}
/* Breite Linie wie Windows 3.1 (R_GDI Stift.3/.5, R_ELL /B): bis Breite
   5 der eckige Stift an jedem Punkt der von oben nach unten gezogenen
   duennen Linie, beide Enden eingeschlossen; ab 6 rund (rline) */
static void wline(struct dcs FAR *d, short x0, short y0, short x1, short y1, short w, PIX c)
{
    short x, y, px, py, t;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (w >= 6 && w < PN_MAX) {
        pen_set(w);
        rline(d, x0, y0, x1, y1, w, c);
        return;
    }
    if (y0 == y1 || x0 == x1) {
        if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
        pen_box(d, x0 - w / 2, y0 - w / 2, x1 + w - w / 2, y1 + w - w / 2, c);
        return;
    }
    lw_init(&lw[0], x0, y0, x1, y1);
    px = x0; py = y0;
    pen_dot(d, px, py, w, c);
    while (lw_step(&lw[0])) {
        x = lw[0].x;
        y = lw[0].fl && lw[0].y == y0 ? y0 + 1 : lw[0].y;
        pen_dot(d, x, y, w, c);
        pen_diag(d, px, py, x, y, w, c);
        px = x; py = y;
    }
}
/* Rand der Ellipse in Zeile y: L..e-1 und max(m-e+1,e)..R, m = l+r-1 */
static short __far ew_a, __far ew_e;    /* Halbachsen der Ecken          */
static short ell_row(short l, short t, short r, short b, short y, short FAR *pe)
{
    short L = rr_l(SH_RAND, l, t, r, b, ew_a, ew_e, y), Lu, Ld, R, e;
    if (L >= r)
        return r;
    Lu = rr_l(SH_RAND, l, t, r, b, ew_a, ew_e, y - 1);
    Ld = rr_l(SH_RAND, l, t, r, b, ew_a, ew_e, y + 1);
    R = r - 1 - (L - l);
    e = Lu > Ld ? Lu : Ld;         /* Nachbar oben/unten draussen */
    if (e > R) e = R + 1;
    if (e <= L) e = L + 1;
    *pe = e;
    return L;
}
/* Rand als Punktfolge gegen den Uhrzeigersinn, endlos im Kreis; ab
   rechts auf der Mittelzeile (gerade Hoehe: der oberen). Viertel: rechts
   oben, links oben, links unten, rechts unten */
static short __far ew_l, __far ew_t, __far ew_r, __far ew_b;
static short __far ew_q, __far ew_yn, __far ew_ye, __far ew_n, __far ew_d;
static short __far ew_x, __far ew_y;
static void ew_start(short l, short t, short r, short b)
{
    ew_l = l; ew_t = t; ew_r = r; ew_b = b;
    ew_a = r - l; ew_e = b - t;
    ew_q = 3;
    ew_yn = ew_ye = ew_n = 0;
}
static int ew_next(void)
{
    short L, e, x0, x1, n = 0, m = ew_l + ew_r - 1, h0 = (m + 1) >> 1;
    short cyh = (short)(((long)ew_t + ew_b - 1) >> 1);
    if (ew_t + ew_e < cyh)
        cyh = ew_t + ew_e;                      /* RoundRect: Eckenende  */
    if (ew_n > 0) {
        ew_n--;
        ew_x += ew_d;
        return 1;
    }
    for (;;) {
        if (ew_yn == ew_ye) {
            ew_q = (ew_q + 1) & 3;
            if (++n > 5)
                return 0;                       /* leer                  */
            if (ew_q == 0) { ew_yn = cyh; ew_ye = ew_t - 1; }
            else if (ew_q == 1) { ew_yn = ew_t; ew_ye = cyh + 1; }
            else if (ew_q == 2) { ew_yn = cyh + 1; ew_ye = ew_b; }
            else { ew_yn = ew_b - 1; ew_ye = cyh; }
            continue;
        }
        ew_y = ew_yn;
        ew_yn += ew_q == 0 || ew_q == 3 ? -1 : 1;
        L = ell_row(ew_l, ew_t, ew_r, ew_b, ew_y, &e);
        if (L >= ew_r)
            continue;
        if (ew_q == 0 || ew_q == 3) {
            x0 = 2 * e > m ? h0 : m - e + 1;
            x1 = m - L;
        } else {
            x0 = L;
            x1 = 2 * e > m ? h0 - 1 : e - 1;
        }
        if (x0 > x1)
            continue;
        ew_d = ew_q < 2 ? -1 : 1;
        ew_x = ew_q < 2 ? x1 : x0;
        ew_n = x1 - x0;
        return 1;
    }
}
/* bis zum Punkt (x, y) vorgehen */
static int ew_to(short l, short t, short r, short b, short x, short y)
{
    long n = 4L * ((long)r - l) + 4L * ((long)b - t) + 8;
    ew_start(l, t, r, b);
    while (n-- > 0 && ew_next())
        if (ew_x == x && ew_y == y)
            return 1;
    return 0;
}
static short __far an_x[2], __far an_y[2];
/* Anfangs- und Endpunkt zu den Strahlen (u[i], v[i]) von (ox, oy) */
static void arc_ends(short l, short t, short r, short b, short ox, short oy,
                     const long FAR *u, const long FAR *v)
{
    short fx, fy, px, py, x, y, i, first = 1, ok[2];
    long a, e, da, db;
    ok[0] = ok[1] = 0;
    ew_start(l, t, r, b);
    if (!ew_next()) {
        an_x[0] = an_x[1] = l;
        an_y[0] = an_y[1] = t;
        return;
    }
    fx = px = ew_x; fy = py = ew_y;
    an_x[0] = an_x[1] = fx;
    an_y[0] = an_y[1] = fy;
    while (first || px != fx || py != fy) {
        first = 0;
        ew_next();
        x = ew_x; y = ew_y;
        for (i = 0; i < 2; i++) {
            long ax = (long)px - ox, ay = (long)py - oy, bx = (long)x - ox, by = (long)y - oy;
            if (ok[i])
                continue;
            /* Strahl zwischen (px, py) einschliesslich und (x, y)? */
            if (u[i] * ay - v[i] * ax < 0 || u[i] * by - v[i] * bx >= 0)
                continue;
            da = u[i] * ax + v[i] * ay;
            db = u[i] * bx + v[i] * by;
            if (da < 0 || db < 0 || (!da && !db))
                continue;
            ok[i] = 1;
            ax -= u[i]; ay -= v[i]; bx -= u[i]; by -= v[i];
            a = ax * ax + ay * ay;
            e = bx * bx + by * by;
            if (a < e || (a == e && i)) {
                an_x[i] = px; an_y[i] = py;
            } else {
                an_x[i] = x; an_y[i] = y;
            }
        }
        px = x; py = y;
    }
}
/* Ellipsenrand mit Linienstil (R_ELL STY.*, in WfW 3.11 gemessen): der
   Rand zaehlt als Punktfolge ab dem Anfangspunkt, dort -1, je Schritt
   +3, wenn die Zeile bleibt, sonst +4; ein Bit des Musters = 12 wie bei
   sline. art: 0/1 Bogen ohne, 2 mit Endpunkt, 3 ganz (ab rechts), 4 ganz
   ab (sx, sy) */
static void ell_sty(struct dcs FAR *d, short l, short t, short r, short b,
                    short sx, short sy, short ex, short ey, short art, PIX c, BYTE st)
{
    short cnt = -1, py;
    BYTE ro = ropof(d), msk = stmask[st];
    PIX bk = sty_bk(d);
    if (art == 3) {                             /* Ecken sx, sy          */
        ew_start(l, t, r, b);
        ew_a = sx; ew_e = sy;
        if (!ew_next())
            return;
        sx = ew_x; sy = ew_y;
    } else if (!ew_to(l, t, r, b, sx, sy))
        return;
    for (;;) {
        if (art < 2 && ew_x == ex && ew_y == ey)
            break;
        if (msk & (1 << ((cnt < 0 ? 0 : cnt / 12) & 7)))
            apx(d, ew_x, ew_y, c, ro);
        else if (d->bkmode == 2)
            apx(d, ew_x, ew_y, bk, ro);
        if (art == 2 && ew_x == ex && ew_y == ey)
            break;
        py = ew_y;
        ew_next();
        if (ew_x == sx && ew_y == sy)
            break;
        cnt += ew_y == py ? 3 : 4;
        if (cnt >= 96)
            cnt -= 96;
    }
    sl_c = cnt;                                 /* fuer Sehne, Keil      */
}
/* Flaeche von Chord/Pie: Vieleck aus den Randpunkten (nur die Ecken),
   Pie dazu die Mitte. 0 = zu viele Ecken */
static int arc_poly(struct dcs FAR *d, short k, short l, short t, short r, short b,
                    short ox, short oy, int fu, struct gobj FAR *br)
{
    short n = 0, dx, dy, ax = 2, ay = 2;
    pf_want(PMAX);
    if (!ew_to(l, t, r, b, an_x[0], an_y[0]))
        return 0;
    for (;;) {
        if (n) {
            dx = ew_x - pfx[n - 1];
            dy = ew_y - pfy[n - 1];
            if (n > 1 && (dx > 0) - (dx < 0) == ax && (dy > 0) - (dy < 0) == ay
                && (!dx || !dy || dx == dy || dx == -dy))
                n--;                            /* gleiche Richtung      */
            else {
                ax = (dx > 0) - (dx < 0);
                ay = (dy > 0) - (dy < 0);
            }
        }
        if (n >= PMAX - 2)
            return 0;
        pfx[n] = ew_x;
        pfy[n++] = ew_y;
        if (!fu && ew_x == an_x[1] && ew_y == an_y[1])
            break;
        ew_next();
        if (ew_x == an_x[0] && ew_y == an_y[0])
            break;
    }
    if (k == 2) {
        if (fu) {                               /* Rand schliessen       */
            pfx[n] = an_x[0];
            pfy[n++] = an_y[0];
        }
        pfx[n] = ox;
        pfy[n++] = oy;
    }
    pf_nr = 0;
    pf_wind = 0;
    if (n > 2)
        pfill(d, n, 0, br);
    return 1;
}
/* breiter Stift: Bogen und gerade Kanten in eine Maske, dann ausgeben */
static void arc_wide(struct dcs FAR *d, short k, short l, short t, short r, short b,
                     short ox, short oy, short w, int fu, PIX c)
{
    short sx = an_x[0], sy = an_y[0], ex = an_x[1], ey = an_y[1], px, py, x, x0, y;
    long bw = ((long)r - l + 2L * w + 11) / 8, hh = (long)b - t + 2L * w + 4;
    pen_set(w);
    mk_sel = 0;
    if (bw * hh <= 0xFF00L && (mk_sel = seg_new((WORD)(bw * hh))) != 0) {
        fmemset(MKFP(mk_sel, 0), 0, (WORD)(bw * hh));
        mk_x = l - w - 1;
        mk_y = t - w - 1;
        mk_bw = (short)bw;
        mk_h = (short)hh;
    }
    if (ew_to(l, t, r, b, sx, sy)) {
        pen_dot(d, sx, sy, w, c);
        while (fu || ew_x != ex || ew_y != ey) {
            px = ew_x; py = ew_y;
            ew_next();
            pen_dot(d, ew_x, ew_y, w, c);
            pen_diag(d, px, py, ew_x, ew_y, w, c);
            if (ew_x == sx && ew_y == sy)
                break;
        }
    }
    if (k == 1)
        wline(d, ex, ey, sx, sy, w, c);
    else if (k == 2) {
        wline(d, sx, sy, ox, oy, w, c);
        wline(d, ox, oy, ex, ey, w, c);
    }
    if (!mk_sel)
        return;
    for (y = 0; y < mk_h; y++) {
        const BYTE FAR *p = (const BYTE FAR *)MKFP(mk_sel, (WORD)y * (WORD)mk_bw);
        x0 = -1;
        for (x = 0; x < mk_bw * 8; ) {
            BYTE v = p[x >> 3];
            if (!(x & 7) && v == (BYTE)(x0 < 0 ? 0 : 0xFF)) {
                x += 8;
                continue;
            }
            if (v & (0x80 >> (x & 7))) {
                if (x0 < 0) x0 = x;
            } else if (x0 >= 0) {
                cfill(d, mk_x + x0, mk_y + y, mk_x + x, mk_y + y + 1, c, ropof(d));
                x0 = -1;
            }
            x++;
        }
        if (x0 >= 0)
            cfill(d, mk_x + x0, mk_y + y, mk_x + mk_bw * 8, mk_y + y + 1, c, ropof(d));
    }
    seg_del(mk_sel);
    mk_sel = 0;
}
/* k: 0 Arc, 1 Chord, 2 Pie (Geraetekoordinaten) */
static void arc_draw(struct dcs FAR *d, short k, short l, short t, short r, short b,
                     short x1, short y1, short x2, short y2)
{
    struct gobj FAR *br = optr(d->brush), FAR *pn = optr(d->pen);
    short y, x, L, R, m, ox, oy, sx, sy, ex, ey, np, x0, w, i;
    long u[2], v[2], vx, vy, ax, ay, bx = 0, by = 0;
    BYTE ro = ropof(d);
    PIX c = 0;
    int in, wide, fu;
    if (l > r) { y = l; l = r; r = y; }
    if (t > b) { y = t; t = b; b = y; }
    np = !pn || pn->style == 5;
    w = np ? 1 : pwid(d, pn);
    if ((np && !k) || r == l || b == t
        || ((r - l < 3 || b - t < 3) && (w == 1 || pn->style != 6)))
        return;                                 /* bis 2 Punkte: nichts  */
    ox = (short)(((long)l + r - 1) >> 1);
    oy = (short)(((long)t + b - 1) >> 1);
    u[0] = (long)x1 - ox; v[0] = (long)y1 - oy;
    u[1] = (long)x2 - ox; v[1] = (long)y2 - oy;
    for (i = 0; i < 2; i++)
        while (u[i] > 16383 || u[i] < -16383 || v[i] > 16383 || v[i] < -16383) {
            u[i] /= 2;
            v[i] /= 2;
        }
    if ((!u[0] && !v[0]) || (!u[1] && !v[1]))
        return;                                 /* Ziel = Mitte: nichts  */
    fu = u[0] * v[1] - v[0] * u[1] == 0 && u[0] * u[1] + v[0] * v[1] > 0;
    if (w > 1 && pn->style == 6) {              /* Mitte bleibt          */
        y = w / 2;
        l += y; r -= y; t += y; b -= y;
        if (r - l == 1 || r - l == 2 || b - t == 1 || b - t == 2)
            return;
        if (r <= l) { y = l + 1; l = r - 1; r = y; }    /* umgestuelpt   */
        if (b <= t) { y = t + 1; t = b - 1; b = y; }
    }
    if (!np) c = rpd(d, pn->color);
    m = l + r - 1;
    arc_ends(l, t, r, b, ox, oy, u, v);
    sx = an_x[0]; sy = an_y[0];
    ex = an_x[1]; ey = an_y[1];
    if (!ew_to(l, t, r, b, sx, sy))
        return;                                 /* kein Rand             */
    /* Strahlen dicht beieinander: ueber fast ganz herum oder fast nichts
       entscheiden die Strahlen, nicht die Randpunkte */
    if (!fu && u[0] * u[1] + v[0] * v[1] > 0) {
        long n = 0, na = 0;
        do {
            if (ew_x == ex && ew_y == ey)
                na = n;
            n++;
            ew_next();
        } while (ew_x != sx || ew_y != sy);
        if (u[0] * v[1] - v[0] * u[1] > 0)
            fu = 2 * na < n;
        else if (2 * na > n || (!na && w == 1)) {
            if (k < 2)
                return;
            ex = an_x[1] = sx;                  /* Pie: nur der Strahl   */
            ey = an_y[1] = sy;
        }
    }
    /* Fuellung: als Vieleck; mit zu vielen Ecken Punkt fuer Punkt */
    if (k && br && br->style != 1 && !arc_poly(d, k, l, t, r, b, ox, oy, fu, br)) {
        if (k == 1) { ax = (long)sx - ex; ay = (long)sy - ey; }
        else { ax = (long)sx - ox; ay = (long)sy - oy; bx = (long)ex - ox; by = (long)ey - oy; }
        wide = k == 2 && ax * by - ay * bx > 0;     /* Keil > 180 Grad */
        for (y = t; y < b; y++) {
            L = ell_l(l, t, r, b, y);
            if (L >= r)
                continue;
            R = m - L;
            x0 = -32767;
            for (x = L; x <= R + 1; x++) {
                in = 0;
                if (x <= R) {
                    if (fu)
                        in = 1;
                    else if (k == 1) {
                        vx = (long)x - ex; vy = (long)y - ey;
                        in = ax * vy - ay * vx < 0;
                    } else {
                        int i1, i2;
                        vx = (long)x - ox; vy = (long)y - oy;
                        i1 = ax * vy - ay * vx < 0;
                        i2 = vx * by - vy * bx < 0;
                        in = wide ? i1 || i2 : i1 && i2;
                    }
                }
                if (in && x0 == -32767)
                    x0 = x;
                else if (!in && x0 != -32767) {
                    gfill(d, x0, y, x, y + 1, br);
                    x0 = -32767;
                }
            }
        }
    }
    if (np)
        return;
    if (w > 1) {
        arc_wide(d, k, l, t, r, b, ox, oy, w, fu, c);
        return;
    }
    if (pn->style >= 1 && pn->style <= 4) {     /* reihum weitergezaehlt */
        BYTE st = (BYTE)pn->style;
        sl_c = 0;
        ell_sty(d, l, t, r, b, sx, sy, ex, ey, fu ? 4 : k == 2 ? 0 : k, c, st);
        if (k == 1)
            sline(d, ex, ey, sx, sy, c, st);
        else if (k == 2) {
            sline(d, ex, ey, ox, oy, c, st);
            sline(d, ox, oy, sx, sy, c, st);
        }
        return;
    }
    if (ew_to(l, t, r, b, sx, sy))
        while (fu || ew_x != ex || ew_y != ey) {
            apx(d, ew_x, ew_y, c, ro);
            ew_next();
            if (ew_x == sx && ew_y == sy)
                break;
        }
    if (k == 1)
        aline(d, ex, ey, sx, sy, (BYTE)(fu ? 3 : 2), c, ro);
    else if (k == 2) {                          /* jeder Punkt einmal    */
        aline(d, sx, sy, ox, oy, 1, c, ro);
        aline(d, ox, oy, ex, ey, 1, c, ro);
    }
}
#pragma code_seg("gdi_TEXT")
static BOOL arc_api(HDC h, short k, short l, short t, short r, short b,
                    short x1, short y1, short x2, short y2)
{
    static const WORD __far fn[3] = { 0x0817, 0x0830, 0x081A };
    struct dcs FAR *d = dptr(h);
    if (gx_hook) {
        short gxa[8];
        gxa[0] = l; gxa[1] = t; gxa[2] = r; gxa[3] = b;
        gxa[4] = x1; gxa[5] = y1; gxa[6] = x2; gxa[7] = y2;
        if (gx_rec(h, fn[k], 8, gxa))
            return 1;
    }
    if (!d) return 0;
    arc_draw(d, k, LX(d, l), LY(d, t), LX(d, r), LY(d, b),
             LX(d, x1), LY(d, y1), LX(d, x2), LY(d, y2));
    return 1;
}
BOOL API Arc(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    return arc_api(h, 0, l, t, r, b, x1, y1, x2, y2);
}
BOOL API Chord(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    return arc_api(h, 1, l, t, r, b, x1, y1, x2, y2);
}
BOOL API Pie(HDC h, short l, short t, short r, short b, short x1, short y1, short x2, short y2)
{
    return arc_api(h, 2, l, t, r, b, x1, y1, x2, y2);
}
BOOL API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *br;
    PIX c = 0;
    BYTE ro = 0;
    if (gx_hook) {
        short gxa[6];
        gxa[0] = x;
        gxa[1] = y;
        gxa[2] = w;
        gxa[3] = hh;
        gxa[4] = (short)rop;
        gxa[5] = (short)(rop >> 16);
        if (gx_rec(h, 0x061D, 6, gxa))
            return 1;
    }
    if (!d) return 0;
    br = optr(d->brush);
    if (rop == 0x005A0049UL && (!br || br->style == 1))  /* PATINVERT mit
                                           NULL_BRUSH: unveraendert (R_MF) */
        return 1;
    if (rop == 0x00F00021UL && br && br->style != 1) {  /* PATCOPY  */
        short x0 = LX(d, x), y0 = LY(d, y), x1, y1, t;
        if (d->mm == 1) {
            x1 = x0 + w; y1 = y0 + hh;
        } else {
            x1 = LX(d, x + w); y1 = LY(d, y + hh);
        }
        if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
        if (y1 < y0) { t = y0; y0 = y1; y1 = t; }
        gfill(d, x0, y0, x1, y1, br);
        return 1;
    } else if (rop == 0x00F00021UL)
        c = PWHITE;
    else if (rop == 0x00000042UL)       /* BLACKNESS                    */
        c = 0;
    else if (rop == 0x00FF0062UL)       /* WHITENESS                    */
        c = PWHITE;
    else if (rop == 0x00550009UL)       /* DSTINVERT                    */
        ro = 2;
    else                              /* sonst allgemein (PATINVERT, DPa ...) */
        return blt_i(h, x, y, w, hh, 0, 0, 0, 0, 0, rop);
    /* wie Windows: negative Ausdehnung zaehlt vom anderen Rand */
    {
        short x0 = LX(d, x), y0 = LY(d, y), x1 = LX(d, x + w), y1 = LY(d, y + hh), t;
        if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
        if (y1 < y0) { t = y0; y0 = y1; y1 = t; }
        cfill(d, x0, y0, x1, y1, c, ro);
    }
    return 1;
}
DWORD API SetPixel(HDC h, short x, short y, DWORD c)
{
    struct dcs FAR *d = dptr(h);
    if (gx_hook) {
        short gxa[4];
        gxa[0] = x;
        gxa[1] = y;
        gxa[2] = (short)c;
        gxa[3] = (short)(c >> 16);
        if (gx_rec(h, 0x041F, 4, gxa))
            return 1;
    }
    if (!d) return 0;
    {
        short X = LX(d, x), Y = LY(d, y), i;
        cpixel(d, X, Y, rpd(d, c), 0);
        tgt(d);
        /* Windows 3.1 (R_GDI SetPixel): ausserhalb -1, sonst die Farbe,
           die der Punkt jetzt hat (einfarbig: schwarz oder weiss) */
        if (X < 0 || Y < 0 || X >= tw || Y >= th)
            return 0xFFFFFFFFUL;
        for (i = 0; i < d->c.n; i++)
            if (X >= d->c.r[i].left && X < d->c.r[i].right &&
                Y >= d->c.r[i].top && Y < d->c.r[i].bottom) {
                /* 256 Farben mit PALETTEINDEX/PALETTERGB: Windows 3.1
                   liefert FF000000h + Platz der Systempalette (R_PAL8) */
                PIX v = ACQ ? rp(c) : getpx(X, Y);      /* nicht zuruecklesen */
                if (b8 && !hc && ((BYTE)(c >> 24) == 1 || (BYTE)(c >> 24) == 2))
                    return 0xFF000000UL | pal_h2w((BYTE)v);
                return px_rgb(v);
            }
        return 0xFFFFFFFFUL;
    }
}
DWORD API GetPixel(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    short X, Y;
    if (!d) return 0;
    X = LX(d, x); Y = LY(d, y);
    tgt(d);
    if (X < 0 || Y < 0 || X >= tw || Y >= th)
        return 0xFFFFFFFFUL;
    if (ACQ) {
        cpu_on(X & ~15, Y & ~7, (X & ~15) + 16, (Y & ~7) + 8, 1);
        cpu_off();                      /* oft folgen die Nachbarn       */
    }
    return px_rgb(getpx(X, Y));
}
#pragma code_seg("acq_TEXT")
/* FloodFill (g16x.c): n Punkte ab x, y am Stueck lesen; Bit gesetzt = dort
   nicht fuellen (type 0: Randfarbe c, 1: andere Farbe als c). Je Punkt ein
   GetPixel kostete auf dem 386 Minuten */
void gdi_ffrow(HDC h, short x, short y, short n, DWORD c, WORD type, BYTE FAR *bits)
{
    struct dcs FAR *d = dptr(h);
    short X, Y, i;
    PIX lp = 0;
    BYTE wand = 1, erst = 1;
    if (!d) return;
    X = LX(d, x); Y = LY(d, y);
    tgt(d);
    if (ACQ && Y >= 0 && Y < th) {
        cpu_on(X, Y, X + n, Y + 1, 1);
        cpu_off();
    }
    for (i = 0; i < n; i++, X++) {
        PIX v;
        if (!(i & 7))
            bits[i >> 3] = 0;
        if (X < 0 || Y < 0 || X >= tw || Y >= th) {
            bits[i >> 3] |= (BYTE)(1 << (i & 7));
            continue;
        }
        v = getpx(X, Y);
        if (erst || v != lp) {          /* Farbe nur bei Wechsel rechnen */
            DWORD k = px_rgb(v);
            erst = 0; lp = v;
            wand = type ? k != c : k == c;
        }
        if (wand)
            bits[i >> 3] |= (BYTE)(1 << (i & 7));
    }
}
#pragma code_seg("gdi_TEXT")
/* SaveDC/RestoreDC: Zustand des DC (Ursprung, Abbildung, Clipping,
   Objekte, Farben) in einem fernen Stapel, Stufen je DC ab 1 */
#define NSAVE 128                       /* zusammen fuer alle DCs        */
#define NSV_B 8                         /* je Segment                    */
struct dcsv { struct dcs d; struct clip rg; BYTE rh; BYTE x[6]; };
static WORD __far dsv_sel[NSAVE / NSV_B];       /* bei Bedarf angelegt   */
#define DSV(k) ((struct dcsv FAR *)MKFP(dsv_sel[(k) / NSV_B], ((k) % NSV_B) * sizeof(struct dcsv)))
static BYTE __far dsv_dc[NSAVE];        /* DC-Platz + 1, 0 = frei        */
static BYTE __far dsv_lv[NSAVE], __far dsv_hi;  /* belegt: unter dsv_hi */
static void dsv_drop(WORD slot, short from)
{
    short k;
    for (k = 0; k < dsv_hi; k++)        /* laeuft bei jedem GetDC        */
        if (dsv_dc[k] == slot + 1 && dsv_lv[k] >= from)
            dsv_dc[k] = 0;
    while (dsv_hi && !dsv_dc[dsv_hi - 1])
        dsv_hi--;
}
#pragma code_seg("acq_TEXT")
/* Vorgaben eines DC, solange WIN16.DLL fehlt (g16x.c da(), dca_get) */
static void dca_def(BYTE FAR *x)
{
    x[0] = x[1] = x[2] = x[3] = 1;
    x[4] = x[5] = 0;
}
short API SaveDC(HDC h)
{
    struct dcs FAR *d = dptr(h);
    struct dcsv FAR *v;
    WORD slot = (((WORD)h) & 0xFF) >> 2;
    short k, f = -1, lv = 0;
    if (gx_hook && gx_rec(h, 0x001E, 0, 0) == 2)
        return 1;
    if (!d)
        return 0;
    for (k = 0; k < dsv_hi; k++) {
        if (dsv_dc[k] == slot + 1 && dsv_lv[k] > lv)
            lv = dsv_lv[k];
        if (!dsv_dc[k] && f < 0)
            f = k;
    }
    if (f < 0)
        f = dsv_hi;
    if (f >= NSAVE || (!dsv_sel[f / NSV_B] &&
                       !(dsv_sel[f / NSV_B] = seg_new(NSV_B * sizeof(struct dcsv)))))
        return 0;
    v = DSV(f);
    fmemcpy((void FAR *)&v->d, (void FAR *)d, sizeof(*d));
    v->rh = dcrh[slot];                 /* mit SelectClipRgn gewaehlt    */
    if (v->rh)
        rcpy(&v->rg, DCRG(slot));
    dca_get(h, v->x);
    dsv_dc[f] = (BYTE)(slot + 1);
    if (f >= dsv_hi)
        dsv_hi = (BYTE)(f + 1);
    dsv_lv[f] = (BYTE)(lv + 1);
    return lv + 1;
}
BOOL API RestoreDC(HDC h, short n)
{
    struct dcs FAR *d = dptr(h);
    struct dcsv FAR *v;
    WORD slot = (((WORD)h) & 0xFF) >> 2;
    short k, top = 0;
    BYTE used, paint, mem, client;
    HWND hw;
    HGDIOBJ bmo;
    if (gx_hook) {
        short a[1];
        a[0] = n;
        if (gx_rec(h, 0x0127, 1, a) == 2)
            return 1;
    }
    if (!d)
        return 0;
    for (k = 0; k < dsv_hi; k++)
        if (dsv_dc[k] == slot + 1 && dsv_lv[k] > top)
            top = dsv_lv[k];
    if (n < 0)
        n = top + 1 + n;
    if (n < 1)                          /* 0 und zu weit zurueck: die    */
        n = 1;                          /* unterste (R_GD2 DC.Stufe)     */
    for (k = 0; k < dsv_hi; k++)
        if (dsv_dc[k] == slot + 1 && dsv_lv[k] == n)
            break;
    if (k >= dsv_hi)
        return 0;
    v = DSV(k);
    used = d->used; paint = d->paint; mem = d->mem; client = d->client;
    hw = d->hwnd; bmo = d->bmo;
    fmemcpy((void FAR *)d, (void FAR *)&v->d, sizeof(*d));
    d->used = used; d->paint = paint; d->mem = mem; d->client = client;
    d->hwnd = hw;
    if (!bptr(d->bmo) || prn_isbm(bmo)) /* sonst auch die Bitmap zurueck */
        d->bmo = bmo;
    if (v->rh || dcrh[slot]) {
        dcrh[slot] = v->rh;
        if (v->rh)
            rcpy(DCRG(slot), &v->rg);
    }
    dca_set(h, v->x);
    dsv_drop(slot, n);
    return n;                           /* Windows 3.1: die Stufe (R_GDI) */
}
#pragma code_seg("gdi_TEXT")
/* GetDCState/SetDCState (GDI.179/180, nicht dokumentiert, von USER
   benutzt): GetDCState legt einen neuen DC mit dem Zustand von h an
   (freigeben mit DeleteDC), SetDCState uebertraegt den Zustand von src
   nach dst - wie RestoreDC ohne Stapel; Fenster, Art und Bitmap von dst
   bleiben. */
HDC API GetDCState(HDC h)
{
    struct dcs FAR *d = dptr(h), FAR *n;
    HDC r;
    if (!d || !(r = dc_get(0, 0, 0)))
        return 0;
    n = dptr(r);
    fmemcpy((void FAR *)n, (void FAR *)d, sizeof(*d));
    n->hdl = r;
    n->paint = 0;
    n->saved = 0;
    n->client &= 1;                     /* Kopie ist kein eigener DC    */
    return r;
}
void API SetDCState(HDC dst, HDC src)
{
    struct dcs FAR *d = dptr(dst), FAR *s = dptr(src);
    BYTE used, paint, mem, client;
    HWND hw;
    HGDIOBJ bmo;
    struct dcs FAR *sv;
    if (!d || !s || d == s)
        return;
    used = d->used; paint = d->paint; mem = d->mem; client = d->client;
    hw = d->hwnd; bmo = d->bmo; sv = d->saved;
    fmemcpy((void FAR *)d, (void FAR *)s, sizeof(*d));
    d->used = used; d->paint = paint; d->mem = mem; d->client = client;
    d->hwnd = hw; d->bmo = bmo; d->saved = sv; d->hdl = dst;
    d->gen = win_gen - 1;               /* Ursprung/Clip neu (dptr)     */
    if (mem) {
        d->ox = d->oy = 0;
        dc_memclip(d);
    }
}
short API ExcludeClipRect(HDC h, short l, short t, short r, short b)
{
    struct dcs FAR *d = dptr(h);
    RECT q;
    if (gx_hook) {
        short gxa[4];
        gxa[0] = l;
        gxa[1] = t;
        gxa[2] = r;
        gxa[3] = b;
        if (gx_rec(h, 0x0415, 4, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    q.left = LX(d, l); q.top = LY(d, t); q.right = LX(d, r); q.bottom = LY(d, b);
    if (q.left < q.right && q.top < q.bottom)   /* verkehrt = leer        */
        clip_sub(&d->c, &q);
    /* Reste zusammenfassen: der Multimedia Viewer malt seinen Verlauf mit
       64 wachsenden Rechtecken von oben links und schliesst jedes aus.
       Uebrig bleibt jedes Mal ein Winkel, der sonst je Aufruf um ein
       Rechteck wuchs - ab NCLIP fielen Stuecke weg (Treppe rechts oben) */
    if (d->c.n > 2)
        rnorm(&d->c);
    return rkind(&d->c);
}
short API IntersectClipRect(HDC h, short l, short t, short r, short b)
{
    struct dcs FAR *d = dptr(h);
    RECT q;
    if (gx_hook) {
        short gxa[4];
        gxa[0] = l;
        gxa[1] = t;
        gxa[2] = r;
        gxa[3] = b;
        if (gx_rec(h, 0x0416, 4, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    dev_rect(d, &q, &q);
    clip_and(&d->c, &q);
    return d->c.n ? 2 : 1;
}

/* ---- Ergaenzungen nach Wine (docs/GUI-WIN16.md "Win16 nach Wine") ---- */
short API GetROP2(HDC h) { struct dcs FAR *d = dptr(h); return d ? d->rop2 : 0; }
/* Ursprung des DC in Bildschirmkoordinaten (USER-intern) */
DWORD API SetDCOrg(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    DWORD o;
    if (!d) return 0;
    o = MAKELONG(d->ox, d->oy);
    d->ox = x; d->oy = y;
    return o;
}
/* Clipping verschieben (Geraeteeinheiten), danach auf das Fenster begrenzt */
short API OffsetClipRgn(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    struct wnd FAR *w;
    short i;
    RECT q;
    if (gx_hook) {
        short gxa[2];
        gxa[0] = x;
        gxa[1] = y;
        if (gx_rec(h, 0x0220, 2, gxa) == 2)
            return 1;
    }
    if (!d) return 0;
    for (i = 0; i < d->c.n; i++) {
        d->c.r[i].left += x; d->c.r[i].right += x;
        d->c.r[i].top += y; d->c.r[i].bottom += y;
    }
    if (!d->mem && (w = wptr(d->hwnd)) != 0) {
        q = d->client ? w->cr : w->wr;
        clip_and(&d->c, &q);
    }
    if (d->mem) {                       /* hoechstens die Bitmap         */
        struct bmp FAR *b = bptr(d->bmo);
        q.left = q.top = 0;
        q.right = b ? b->w : 1; q.bottom = b ? b->h : 1;
        clip_and(&d->c, &q);
    }
    return d->c.n ? (d->c.n > 1 ? 3 : 2) : 1;
}
/* Art eines Griffs wie Windows (1 Stift, 2 Pinsel, 3 Schrift, 4 Palette,
   5 Bitmap, 6 Region, 7 DC), 0 = keiner */
WORD API IsGDIObject(WORD h)
{
    static const BYTE ty[] = { 0, 1, 2, 3, 5, 6 };
    struct gobj FAR *g;
    if ((h & 0xF000u) == 0x7000u)
        return dptr(h) ? 7 : 0;
    if ((h & 0xF800u) == 0x5800u)
        return 4;
    g = optr(h);
    return g && g->type <= OB_RGN ? ty[g->type] : 0;
}
/* Farbe eines eigenen festen Pinsels aendern (USER, Systemfarben) */
BOOL API SetSolidBrush(HBRUSH h, DWORD c)
{
    struct gobj FAR *g = optr(h);
    if (!g || g->type != OB_BRUSH || g->stock == 1)
        return 0;
    g->color = c;
    return 1;
}
/* Pinsel der Systemfarben: DeleteObject laesst ihn stehen, die Farbe
   aendert nur SetSolidBrush */
void gdi_brkeep(HBRUSH h)
{
    struct gobj FAR *g = optr(h);
    if (g)
        g->stock = 2;
}

/* USER-Seite: Rechteck mit Pinsel fuellen (FillRect) und Rahmen */
void dc_fillrect(HDC h, const RECT FAR *r, HBRUSH b)
{
    struct dcs FAR *d = dptr(h);
    struct gobj FAR *g;
    RECT q;
    if (!d) return;
    dev_rect(d, r, &q);
    if (q.left > q.right) { short t = q.left; q.left = q.right; q.right = t; }
    if (q.top > q.bottom) { short t = q.top; q.top = q.bottom; q.bottom = t; }
    if (b > 0 && b <= 31) {             /* COLOR_xxx + 1                */
        bfill(d, q.left, q.top, q.right, q.bottom, GetSysColor_c(b - 1));
        return;
    }
    if ((g = optr(b)) != 0)
        gfill(d, q.left, q.top, q.right, q.bottom, g);
}
void dc_invert(HDC h, const RECT FAR *r)
{
    struct dcs FAR *d = dptr(h);
    short x0, y0, x1, y1, t;
    if (!d) return;
    x0 = LX(d, r->left); y0 = LY(d, r->top); x1 = LX(d, r->right); y1 = LY(d, r->bottom);
    if (x1 < x0) { t = x0; x0 = x1; x1 = t; }   /* Windows 3.1: gekippte */
    if (y1 < y0) { t = y0; y0 = y1; y1 = t; }   /* Rechtecke auch        */
    cfill(d, x0, y0, x1, y1, PWHITE, 2);
}
/* direkt in Bildschirmkoordinaten mit dem Clipping des DC (Rahmen) */
void dc_rawfill(HDC h, short x0, short y0, short x1, short y1, BYTE c)
{
    struct dcs FAR *d = dptr(h);
    if (d)
        cfill(d, x0, y0, x1, y1, XC(c), 0);
}
/* Text in der Systemschrift, durchsichtig, Zeichen von x bis x1, im
   Beschnitt c: auf der Karte oder mit der CPU */
#pragma code_seg("acq_TEXT")
static void sys_text(short x, short y, LPCSTR s, short n, BYTE art, PIX fg,
                     short x1, const RECT FAR *c)
{
    if (y >= c->bottom || y + FONT_H <= c->top)
        return;
    x1 += 8;
    ax0 = 32767;
    if (ACQ) {
        card_on(c->left, y, c->right, y + FONT_H);
        acq_open(x - 8, y, x1, y + FONT_H, c, fg);
    }
    text_run(x, y, s, n, art, fg, 0, 0, c);
    if (acq_o) {
        if (acq_close()) {
            ax0 = c->left; ay0 = c->top; ax1 = c->right; ay1 = c->bottom;
        } else {
            cpu_on(x - 8 > c->left ? x - 8 : c->left, y > c->top ? y : c->top,
                   x1 < c->right ? x1 : c->right,
                   y + FONT_H < c->bottom ? y + FONT_H : c->bottom, 1);
            text_run(x, y, s, n, art, fg, 0, 0, c);
            cpu_off();
        }
    }
    dirty_in(c->left, c->top, c->right, c->bottom, x - 8, y, x1, y + FONT_H);
}
#pragma code_seg("gdi_TEXT")
void dc_rawtext(HDC h, short x, short y, LPCSTR s, WORD n, BYTE fg)
{
    struct dcs FAR *d = dptr(h);
    short k;
    if (!d) return;
    tgt(d);
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k];
        sys_text(x, y, s, (short)n, TX_ANSI, XC(fg), x + (short)n * FONT_W, &c);
    }
}

/* ---- proportionale Beschriftung (Dialogelemente) ------------------------
   Die Systemschrift von Windows ist proportional, Dialogvorlagen sind auf
   sie bemessen; mit fest 8 Punkten je Zeichen wurden Beschriftungen
   abgeschnitten. Breite je Zeichen aus der Glyphe: belegte Spalten + 1
   Punkt Abstand (Leerzeichen 4); Bits 4-7 = leere Spalten links. */
static BYTE pwt[256];
static void pw_calc(void)
{
    WORD c, r, l, e;
    for (c = 0; c < 256; c++) {
        BYTE o = 0;
        if (fsel)
            for (r = 0; r < FONT_H; r++)
                o |= *(BYTE FAR *)MKFP(fsel, c * 16 + r);
        if (!fsel)
            pwt[c] = FONT_W;
        else if (!o)
            pwt[c] = 4;
        else {
            for (l = 0; !(o & (0x80 >> l)); l++)
                ;
            for (e = 7; !(o & (0x80 >> e)); e--)
                ;
            pwt[c] = (BYTE)((e - l + 2) | (l << 4));
        }
    }
}
static BYTE pch(BYTE ch) { return ch >= 0x80 ? a2o[ch - 0x80] : ch; }
static BYTE ptight;                     /* eng: breite Zeichen 1 Punkt weniger */
void gfx_ptight(int on) { ptight = (BYTE)on; }
static BYTE padv(BYTE v)
{
    v &= 15;
    return ptight && v >= 6 ? v - 1 : v;
}
WORD gfx_ptextw(LPCSTR s, WORD n)
{
    WORD i, w = 0;
    for (i = 0; i < n; i++)
        w += padv(pwt[pch(s[i])]);
    return w;
}
void dc_ptext(HDC h, short x, short y, LPCSTR s, WORD n, BYTE fg)
{
    struct dcs FAR *d = dptr(h);
    short k, px = x + (short)gfx_ptextw(s, n);
    if (!d) return;
    tgt(d);
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k];
        sys_text(x, y, s, (short)n, TX_PROP, XC(fg), px, &c);
    }
}

/* ---- Beschriftung in der Schrift eines Steuerelements (WM_SETFONT) -----
   Wie Windows: ein Dialog mit DS_SETFONT gibt seine Schrift allen
   Elementen, Programme setzen eigene. f = 0 oder keine TrueType-/Raster-
   schrift: die eingebaute proportionale (dc_ptext). */
static int ctl_tt(HGDIOBJ f)
{
    return f ? font_tt_(f, 0, 0) : -1;
}
WORD gfx_ftextw(HGDIOBJ f, LPCSTR s, WORD n)
{
    int t = ctl_tt(f);
    return t < 0 ? gfx_ptextw(s, n) : (WORD)tt_width(t, s, n, 0);
}
short gfx_fh(HGDIOBJ f)                 /* Zeilenhoehe                   */
{
    int t = ctl_tt(f);
    return t < 0 ? FONT_H : tt_metrics(t)->height;
}
/* Dialog-Basiseinheiten (x, y). Wie Windows 3.1 (KB Q125681, so auch
   Wine GdiGetCharDimensions): x aus der Breite von "A..Za..z" / 52,
   gerundet, y = Zeilenhoehe. Vorher tmAveCharWidth - bei TrueType der
   Wert aus der OS/2-Tabelle, oft kleiner als der Text wirklich ist:
   Dialoge mit DS_SETFONT wurden zu schmal fuer ihre Beschriftungen
   (Systeminformation aus Word 6, vom Nutzer gemeldet, 17.12.2026) */
static const char __far abc52[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
DWORD gfx_fbase(HGDIOBJ f)
{
    int t = ctl_tt(f);
    const struct ttm FAR *m;
    WORD w, a, h;
    if (t < 0)                                  /* nicht verwirklicht    */
        return 0;
    m = tt_metrics(t);
    a = m->avgw;
    h = m->height;
    w = (WORD)tt_width(t, abc52, 52, 0);
    return MAKELONG(w ? (w / 26 + 1) / 2 : a, h);
}
void dc_ftext(HDC h, HGDIOBJ f, short x, short y, LPCSTR s, WORD n, BYTE fg)
{
    struct dcs FAR *d;
    const struct ttm FAR *m;
    short k, px, base;
    WORD i;
    int t = ctl_tt(f);
    if (t < 0) {
        dc_ptext(h, x, y, s, n, fg);
        return;
    }
    if ((d = dptr(h)) == 0)
        return;
    m = tt_metrics(t);
    base = y + m->asc;
    tgt(d);
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k];
        if (y >= c.bottom || y + m->height <= c.top)
            continue;
        if (ACQ) {
            card_on(c.left, y, c.right, y + m->height);
            acq_open(x - m->height / 4 - 2, y, x + tt_width(t, s, n, 0) + m->height / 4 + 2,
                     y + m->height, &c, XC(fg));
        }
        for (i = 0, px = x; i < n; i++) {
            const struct ttg FAR *g;
            const BYTE FAR *b = tt_glyph(t, (BYTE)s[i], &g);
            if (b && g->w)
                bits_draw(px + g->xo, base + g->yo, b, g->w, g->h, (g->w + 7) >> 3, XC(fg),
                          c.left, c.top, c.right, c.bottom);
            if (g)
                px += (short)g->adv;
        }
        ax0 = 32767;
        if (acq_o && !acq_close()) {    /* zu gross: noch einmal, CPU     */
            cpu_on(c.left, y > c.top ? y : c.top, c.right,
                   y + m->height + 2 < c.bottom ? y + m->height + 2 : c.bottom, 1);
            k--;
            continue;
        }
        if (ACQ) {
            ax0 = c.left; ay0 = c.top; ax1 = c.right; ay1 = c.bottom;
        }
        dirty_in(c.left, c.top, c.right, c.bottom, x - m->height / 4 - 2, y,
                 px + m->height / 4 + 2, y + m->height + 2);
        cpu_off();
    }
}

/* ---- Start/Ende ------------------------------------------------------ */
static char fpath[80];

static void font_load(void)
{
    WORD h, r;
    fstrncpy(fpath, "C:\\DOS\\SYSTEM\\CP850.FNT", sizeof(fpath));
    fpath[0] = gui_drive();
    h = DosOpen(fpath);
    if (NK_FAILED(h)) {
        glogs("Schrift fehlt: ", fpath);
        return;
    }
    fsel = seg_new(4096);
    if (fsel) {
        r = fapi_sel(NK_READ, fsel, h, 0, 4096);
        if (r != 4096) {
            seg_del(fsel);
            fsel = 0;
        } else {                        /* Euro statt des i ohne Punkt    */
            static const BYTE __far euro[16] = {
                0, 0, 0x1E, 0x33, 0x60, 0xFC, 0x60, 0x60,
                0xF8, 0x60, 0x33, 0x1E, 0, 0, 0, 0 };
            fmemcpy(MKFP(fsel, 0xD5 * 16), euro, 16);
        }
    }
    DosClose(h);
    pw_calc();
}

/* 256 Farben ueber VESA: Modus w x h x 8 suchen und ohne Sicherung beim
   Sitzungswechsel einstellen (VESA_SETNS - die GUI zeichnet danach neu) */
static const char __far k_dsp[] = "display";
static const char __far k_sys[] = "SYSTEM.INI";
static const char __far k_reg[] = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VESA\\Device0";
static const char __far k_bpp[] = "DefaultSettings.BitsPerPel";
static const char __far k_xr[] = "DefaultSettings.XResolution";
static const char __far k_yr[] = "DefaultSettings.YResolution";
LONG API RegSetDword(LPCSTR path, LPCSTR name, DWORD v);
DWORD API RegGetDword(LPCSTR path, LPCSTR name, DWORD def);
static WORD rbx_sel;
WORD API GetPrivateProfileInt(LPCSTR sec, LPCSTR key, short def, LPCSTR f);
/* gibt es irgendeinen 15-Bit-Modus? */
static int vesa_any15(void)
{
    static struct fapi_vesamode v;
    WORD i;
    for (i = 0; i < 128 && !NK_FAILED(VioVesa(VESA_MODE, i, &v)); i++)
        if (v.bpp == 15)
            return 1;
    return 0;
}
/* High Color: 16 Bit (5-6-5) zuerst, sonst 15 Bit (5-5-5). Ab VBE 1.2
   meldet die Karte die Feldgroessen (der Kernel macht aus "16 Bit" mit 5 Bit
   Gruen 15); aeltere BIOS nicht - kennt die Karte dann gar keinen 15-Bit-
   Modus, ist ihr "16 Bit" meist 5-5-5 (ET4000/W32i mit ATT-DAC in 86Box) */
static const char __far s_vsf[] = "Bildschirm: Modus abgelehnt (Kernel), Nummer (hex) ";
static const char __far s_s8f[] = "Bildschirm: kein Speicher fuer das Schattenbild, Segment (hex) ";
static struct fapi_vesamode vm;
static WORD vmem0;                      /* Bildspeicher bei der 1. Wahl  */
static const char __far s_vmem[] = "Bildschirm: BIOS meldet jetzt mehr Bildspeicher, neue Wahl, KB (hex) ";
/* Spur fuer den Wechsel zur Laufzeit (vom Nutzer gemeldet: Matrox
   Millennium II lehnt 1024x768 mit 32 Bit ab, ohne Meldung im GUI.LOG,
   17.12.2026): jeder Modus der gesuchten Groesse mit Bit und Art */
static BYTE vm_diag;
static const char __far s_vmc[] = "Bildschirm:  Kandidat Nr./Modus/Bit/Art/Zeile (hex) ";
static void vm_log(WORD i)
{
    glogfn(s_vmc, i);
    glogfn(s_vmc, vm.mode);
    glogfn(s_vmc, vm.bpp);
    glogfn(s_vmc, vm.model);
    glogfn(s_vmc, vm.pitch);
}
static int vesa_pick(WORD w, WORD h, BYTE bits)
{
    WORD i, k, has15 = 0, ver = 0;
    BYTE b;
    if (w > SCR_WMAX || h > SCR_HMAX || w < 640 || h < 480)
        return 0;
    for (k = 0; k < (bits == 16 ? 2 : 1); k++) {
        b = (BYTE)(bits == 16 && k ? 15 : bits);
        for (i = 0; i < 128; i++) {
            if (NK_FAILED(VioVesa(VESA_MODE, i, &vm)))
                break;
            ver = vm.version;
            if (!vmem0)
                vmem0 = vm.mem_kb;
            if (vm.bpp == 15)
                has15 = 1;
            if (vm.width == w && vm.height == h && bits == 32 && vm_diag)
                vm_log(i);              /* Wechsel zur Laufzeit: Kandidaten */
            if (vm.width == w && vm.height == h && vm.bpp == b &&
                (vm.model & 0x7F) == (bits == 8 ? 4 : 6)) {
                if (NK_FAILED(VioVesa(VESA_SETNS, vm.mode, &vm))) {
                    glogfn(s_vsf, vm.mode);
                    return 0;
                }
                scr_w = w; scr_h = h; vpitch = vm.pitch; vmemkb = vm.mem_kb;
                f555 = (BYTE)(b == 15 || (bits == 16 && ver < 0x102 && !has15 &&
                                          !vesa_any15()));
                return 1;
            }
        }
    }
    return 0;
}
/* Schattenbild (256 Farben, High Color): Segmente zu 2^s8sh Zeilen, je
   Segment hoechstens 64 KB; 0 = ok */
static void s8_free(void)
{
    int p;
    for (p = 0; p < NS8; p++)
        if (s8[p]) { seg_del(s8[p]); s8[p] = 0; }
}
static int s8_alloc(void)
{
    WORD y, n, sz;
    int p;
    rowb = (WORD)scr_w * bpx;
    s8sh = (BYTE)(rowb < 1024 ? 6 : rowb < 2048 ? 5 : rowb < 4096 ? 4 : 3);
    for (p = 0, y = 0; y < (WORD)scr_h; p++, y += n) {
        n = 1 << s8sh;
        if (y + n > (WORD)scr_h)
            n = scr_h - y;
        sz = n * rowb;
        if (p >= NS8 || (s8[p] = seg_new(sz)) == 0) {
            glogfn(s_s8f, p);
            return -1;
        }
    }                                   /* der Kernel nullt, 6.x erst beim Zugriff */
    return 0;
}

/* Platz fuer das Schattenbild? Nach ihm muessen noch GUI_ROOM_KB frei
   bleiben (frei + was der Platten-Cache abgibt; die Auslagerungsdatei
   zaehlt nicht - mit ihr pendelten auf dem 286 mit 4 MB und
   PROTECTONLY=NO die Segmente, die Oberflaeche war kaum bedienbar,
   22.12.2026). Sonst 16 Farben direkt, ohne Schattenbild. 1 = Platz */
#ifndef CPU386  /* nur 5.x, siehe gdi_setup (gdi.c ist auf 6.x voll) */
#define GUI_ROOM_KB 768
static struct fapi_meminfo rm_mi;
static struct fapi_cacheinfo rm_ci;
static int gdi_room(DWORD bytes)
{
    static const char __far s_rm[] = "Speicher: frei + Cache (KB) / Schattenbild (KB) ";
    DWORD kb, need = (bytes + 1023) >> 10;
    fmemset(&rm_mi, 0, sizeof rm_mi);
    if (NK_FAILED(DosMemInfo(&rm_mi)))
        return 1;
    kb = rm_mi.free_kb32;
    if (!NK_FAILED(DosCacheInfo(&rm_ci)) && rm_ci.kb > rm_ci.min_kb)
        kb += rm_ci.kb - rm_ci.min_kb;
    glogfn(s_rm, (WORD)kb);
    glogfn(s_rm, (WORD)need);
    return kb >= need + GUI_ROOM_KB;
}
void gdi_logmem(void) { gdi_room(0); }    /* main.c: nach dem Start ins GUI.LOG */
#endif

/* Grafikmodus einstellen: want = Bit je Punkt (4 = 16 Farben, 8 = 256,
   16 = High Color) oder 0 (wie bisher: 256 ueber VIO_SVGA8, sonst 16),
   ww x hh; Schattenbild bzw. Direktzeichnen, Palette. 0 = ok */
static const char __far s_tc[] = "Bildschirm: True Color, Breite (hex) ";
static int gdi_setup(WORD want, WORD ww, WORD hh)
{
    int p;
    WORD i, n;
    static char tv[8];
    b8 = 0; hc = 0; bpx = 1; f555 = 0;
    pal_clear();
    if (want == 32 && vesa_pick(ww, hh, 32)) {  /* True Color      */
        b8 = 1; hc = 1; bpx = 4;
        for (i = 0; i < 256; i++)
            pal565[i] = to565(pal_rgb((BYTE)i));
    }
    if (!b8 && want >= 16 && vesa_pick(ww, hh, 16)) {
        b8 = 1; hc = 1; bpx = 2;
        for (i = 0; i < 256; i++)       /* Nummern im Format der Karte  */
            pal565[i] = to565(pal_rgb((BYTE)i));
    }
    if (!b8 && want != 4 && (want >= 8 || ww != 640 || hh != 480))
        b8 = vesa_pick(ww, hh, 8);
    if (!b8 && want != 4 && !NK_FAILED(VioSetGfx(VIO_SVGA8))) {
        b8 = 1;                         /* 640x480 ueber das Fenster    */
        scr_w = 640; scr_h = 480; vpitch = 640;
        if (!vmemkb)                    /* Chipweg: 640x480 braucht 512 KB */
            vmemkb = 512;               /* (2D-Einheit: Muster dahinter) */
    }
#ifndef CPU386  /* 5.x: Segmente pendeln; 6.x lagert seitenweise aus  */
    if (b8 && !gdi_room((DWORD)scr_h * scr_w * bpx)) {   /* zu knapp */
        VioSetGfx(0);
        b8 = 0; hc = 0; bpx = 1;
        lm_note = 1;                    /* main.c zeigt den Hinweis     */
    }
#endif
    if (b8 && s8_alloc()) {             /* zu wenig Speicher: 16 Farben */
        s8_free();
        VioSetGfx(0);
        b8 = 0; hc = 0; bpx = 1;
    }
    if (!b8) {
        scr_w = 640; scr_h = 480; vpitch = 640;
    }
    rowb = (WORD)scr_w * bpx;
    if (!b8 && NK_FAILED(VioSetGfx(0x12)))
        return -1;
    phys = VioGetPhysBuf();
    if (NK_FAILED(phys)) {
        static const char __far s_pbf[] = "Bildschirm: VioGetPhysBuf abgelehnt, Breite (hex) ";
        glogfn(s_pbf, scr_w);
        VioSetGfx(0);
        return -1;
    }
    /* 16 Farben: direkt in den Bildspeicher (6.6), sonst Schattenbild */
    gdir = 0;
    if (!b8 && (NK_FAILED(DosGetEnv("GUIDIRECT", tv, sizeof(tv))) || tv[0] != '0') &&
        rb_sel && !NK_FAILED(VioDirect(&gd))) {
        gdir = 1;
        ogen = gd.gen;
    }
    if (!b8 && !gdir)
        for (p = 0; p < 4; p++)
            if ((pl[p] = seg_new(38400U)) == 0) {
                VioSetGfx(0);
                return -1;
            }
    n = b8 ? 256 : 16;
    for (i = 0; i < n && !hc; i++) {
        DWORD c = pal_rgb((BYTE)i);
        dacb[i * 3] = (BYTE)((c & 0xFF) >> 2);
        dacb[i * 3 + 1] = (BYTE)(((c >> 8) & 0xFF) >> 2);
        dacb[i * 3 + 2] = (BYTE)(((c >> 16) & 0xFF) >> 2);
    }
    if (!hc)
        VioSetPal(0, n, dacb);
    if (b8)
        glogn("Bildschirm: Hoehe (hex) ", scr_h);
    if (TC)                             /* fern: DGROUP ist voll         */
        glogfn(s_tc, scr_w);
    else if (b8) {
        glogn(hc ? (f555 ? "Bildschirm: High Color 5-5-5, Breite (hex) " :
                    "Bildschirm: High Color, Breite (hex) ") :
              "Bildschirm: 256 Farben, Breite (hex) ", scr_w);
    } else
    glog(gdir ?
         "Bildschirm: 640x480, 16 Farben (VGA), direkt" : "Bildschirm: 640x480, 16 Farben (VGA)");
    acc_setup();
    return 0;
}

WORD gdi_bpp(void) { return BPPV; }    /* main.c: Rueckfall auf 16 Farben */

/* Systemsteuerung "Anzeige" (ChangeDisplay): Modus zur Laufzeit wechseln
   (bits 4/8/16). Altes Schattenbild weg, neu einstellen; geht der Wunsch
   nicht, der alte Modus, zuletzt 640x480 mit 16 Farben. 0 = wie gewuenscht */
int gdi_mode(WORD want, WORD ww, WORD hh)
{
    WORD ow = scr_w, oh = scr_h, oc = BPPV;
    int p, r = 0;
    static const char __far s_cd[] = "Bildschirm: Wechsel auf Bit/Breite/Hoehe (hex) ";
    glogfn(s_cd, want);
    glogfn(s_cd, ww);
    glogfn(s_cd, hh);
    vm_diag = 1;
    s8_free();
    for (p = 0; p < 4; p++)
        if (pl[p]) { seg_del(pl[p]); pl[p] = 0; }
    VioSetGfx(0);
    if (gdi_setup(want, ww, hh) || want != (WORD)BPPV ||
        (b8 && (scr_w != (short)ww || scr_h != (short)hh))) {
        static const char __far s_cdf[] = "Bildschirm: Wechsel nicht moeglich, zurueck auf Bit (hex) ";
        glogfn(s_cdf, oc);
        vm_diag = 0;
        r = 1;
        s8_free();
        for (p = 0; p < 4; p++)
            if (pl[p]) { seg_del(pl[p]); pl[p] = 0; }
        VioSetGfx(0);
        if (gdi_setup(oc, ow, oh) && gdi_setup(4, 640, 480))
            return -1;
    }
    vm_diag = 0;
    lm_note = 0;                        /* Hinweis nur beim Start       */
    bmgen++;                            /* Symbolspeicher: anderes Format */
    dh_gen++;                           /* DIB-Farbtabelle ebenso: alte Punkt-
                                           werte faerbten Symbole falsch  */
    for (p = 0; p < RCN; p++)
        rc_ok[p] = 0;
    cbank = 0xFFFF;
    b8_all = 0;
    vdef = 0;
    cpl = -1;
    cux = -1;
    tgt_scr();
    MouOpen();
    MouShowPtr(0);
    gdi_cursor(SCR_W / 2, SCR_H / 2);
    dx0 = 0; dy0 = 0; dx1 = SCR_W; dy1 = SCR_H;
    ndr = DR_ALL;
    if (acq_on) {                       /* die Karte zeichnet: der leere  */
        dx0 = 32767; dx1 = -1; ndr = 0; /* Schatten darf nicht darueber   */
    }
    return r;
}

/* 0 = ok; -1 = kein Speicher fuer Schattenbild oder Grafik (vorher lief
   die GUI dann mit FFFFh als Selektor weiter und brach mit #GP ab) */
int gdi_init(void)
{
    int p;
    WORD i;
    static char tv[8];
    BYTE sv;
    WORD want, ww, hh;
    if (!(i = seg_new(NDC * sizeof(struct dcs))))
        return -1;
    dcv = (struct dcs FAR *)MKFP(i, 0);
    for (i = 0; i < NDC; i++)
        dcvo[i] = i * sizeof(struct dcs);
    fmemset((void FAR *)dcv, 0, NDC * sizeof(struct dcs));
    if (!(i = seg_new(NOBJ * sizeof(struct gobj))))
        return -1;
    ob = (struct gobj FAR *)MKFP(i, 0);
    fmemset((void FAR *)ob, 0, NOBJ * sizeof(struct gobj));
    if (!(i = seg_new(NBM * sizeof(struct bmp))))
        return -1;
    bm = (struct bmp FAR *)MKFP(i, 0);
    fmemset((void FAR *)bm, 0, NBM * sizeof(struct bmp));
    font_load();
    rb_sel = seg_new(W78_OFF + (4 + 16) * 84);  /* + Symbole, Zeiger, 78, Text */
    if (rb_sel) {                               /* Vorgabe: Pfeil        */
        for (p = 0; p < 32; p++) {
            WORD a = p < 16 ? cur_and[p] : 0xFFFF, v = p < 16 ? cur_xor[p] : 0;
            CS_AND(p)[0] = (BYTE)(a >> 8); CS_AND(p)[1] = (BYTE)a;
            CS_AND(p)[2] = CS_AND(p)[3] = 0xFF;
            CS_XOR(p)[0] = (BYTE)(v >> 8); CS_XOR(p)[1] = (BYTE)v;
            CS_XOR(p)[2] = CS_XOR(p)[3] = 0;
        }
        CS_W(1) = CS_W(2) = 0;
        CS_W(3) = 16;
    }
    if (!rbx_sel && (rbx_sel = seg_new(8 * SCR_WMAX + 2048)) == 0)
        return -1;
    rbs = (PIX FAR *)MKFP(rbx_sel, 0);
    rbd = (PIX FAR *)MKFP(rbx_sel, 4 * SCR_WMAX);
    pal565 = (PIX FAR *)MKFP(rbx_sel, 8 * SCR_WMAX);
    dmap16 = (PIX FAR *)MKFP(rbx_sel, 8 * SCR_WMAX + 1024);
    for (i = 0; i < 256; i++)
        pal565[i] = to565(pal_rgb((BYTE)i));
    /* Bildschirm aus SYSTEM.INI [display] (Systemsteuerung "Anzeige"):
       BitsPerPixel = 4 (16 Farben), 8 (256), 16 (High Color), width,
       height (aeltere Fassung: colors = 16/256); ohne Angabe wie bisher (256
       Farben ueber VIO_SVGA8, wo der Kernel es kann, sonst 16) */
    /* zuerst die Registry wie NT (DefaultSettings.* unter dem Dienst des
       Grafiktreibers); fehlt dort etwas, SYSTEM.INI (erste Fassung) und
       einmal in die Registry uebernehmen */
    want = (WORD)RegGetDword(k_reg, k_bpp, 0);
    ww = (WORD)RegGetDword(k_reg, k_xr, 0);
    hh = (WORD)RegGetDword(k_reg, k_yr, 0);
    if (!want || !ww || !hh) {
        want = GetPrivateProfileInt(k_dsp, "BitsPerPixel", 0, k_sys);
        if (!want) {
            want = GetPrivateProfileInt(k_dsp, "colors", 0, k_sys);
            want = want == 16 ? 4 : want == 256 ? 8 : 0;
        }
        ww = GetPrivateProfileInt(k_dsp, "width", 640, k_sys);
        hh = GetPrivateProfileInt(k_dsp, "height", 480, k_sys);
        if (want) {
            RegSetDword(k_reg, k_bpp, want);
            RegSetDword(k_reg, k_xr, ww);
            RegSetDword(k_reg, k_yr, hh);
        }
    }
    if (!NK_FAILED(DosGetEnv("GUICOLORS", tv, sizeof(tv))) && tv[0] == '1')
        want = 4;
    /* Liste der Modi schon jetzt vom BIOS holen, solange vorn Text steht;
       der Kernel merkt sie. Bei 16 Farben fragte sonst erst "Anzeige" in
       der Systemsteuerung - die Matrox zeigt dabei ein schwarzes Bild */
    VioVesa(VESA_MODE, 0, &vm);
    if (gdi_setup(want, ww, hh))
        return -1;
    /* Matrox: das BIOS meldet vor dem ersten VESA-Modus nur 2 MB (vom
       Nutzer gemeldet, 16 MB erst beim zweiten Start) - fehlte der Modus
       deshalb, nach dem Einschalten noch einmal waehlen */
    if (want >= 8 && (want != (WORD)BPPV || scr_w != (short)ww || scr_h != (short)hh) &&
        vmem0 && !NK_FAILED(VioVesa(VESA_MODE, 0, &vm)) && vm.mem_kb > vmem0) {
        glogfn(s_vmem, vm.mem_kb);
        vmem0 = vm.mem_kb;
        gdi_mode(want, ww, hh);
    }
    sv = b8;                            /* naechste Grundfarbe je Nummer */
    b8 = 0;
    for (i = 0; i < 256; i++) {
        DWORD c = pal_rgb((BYTE)i);
        i16[i] = rgb2c(c);
        monob[i] = MONO16(i16[i]);
        if (i < 16)
            inv8[i] = (BYTE)(15 - i);
        else if (i < 232) {             /* Gegenfarbe im Wuerfel        */
            WORD k = i - 16;
            inv8[i] = (BYTE)(16 + (5 - k / 36) * 36 + (5 - (k / 6) % 6) * 6 + (5 - k % 6));
        } else if (i < 251)
            inv8[i] = (BYTE)(232 + 250 - i);
        else if (i < 255)               /* wie XOR FFh bei Windows:     */
            inv8[i] = (BYTE)(251 + 254 - i);    /* C0DCC0<->A0A0A4 ...  */
        else
            inv8[i] = 0;
    }
    b8 = sv;
    /* Bestand der Objekte (GetStockObject) */
    ob[0].type = OB_BRUSH; ob[0].color = 0xFFFFFFUL;
    ob[1].type = OB_BRUSH; ob[1].color = 0xC0C0C0UL;
    ob[2].type = OB_BRUSH; ob[2].color = 0x808080UL;
    ob[3].type = OB_BRUSH; ob[3].color = 0x404040UL;
    ob[4].type = OB_BRUSH; ob[4].color = 0;
    ob[5].type = OB_BRUSH; ob[5].style = 1;
    ob[6].type = OB_PEN; ob[6].color = 0xFFFFFFUL;
    ob[7].type = OB_PEN; ob[7].color = 0;
    ob[8].type = OB_PEN; ob[8].style = 5;
    for (p = 10; p <= 16; p++)
        ob[p].type = OB_FONT;
    for (p = 0; p <= 16; p++)
        ob[p].stock = 1;
    lf_sel = seg_new(NOBJ * 50);
    if (lf_sel) {
        BYTE FAR *l = LF(12);           /* ANSI_VAR_FONT: Helv, 13 Punkte */
        fmemset(MKFP(lf_sel, 0), 0, NOBJ * 50);     /* hoch wie Windows   */
        l[0] = 13;                      /* (Leisten von WordPerfect 6.0); */
        l[17] = 0x22;                   /* ohne TrueType die Systemschrift */
        fstrncpy((LPSTR)l + 18, "Helv", 32);
    }
    bm_stock = bm_new(1, 1, 1);
    if (bm_stock)
        ob[OI(bm_stock)].stock = 1;
    tgt_scr();
    MouOpen();
    MouShowPtr(0);
    gdi_cursor(SCR_W / 2, SCR_H / 2);
    dx1 = -1;
    ndr = 0;
    return 0;
}

void gdi_done(void)
{
    int p;
    cur_on = 0;
    VioSetGfx(0);
    for (p = 0; p < 4; p++)
        if (pl[p]) seg_del(pl[p]);
    s8_free();
}
BOOL API GetTextExtentPoint(HDC h, LPCSTR s, short n, POINT FAR *sz)
{
    DWORD e = GetTextExtent(h, s, n);
    if (sz) { sz->x = LOWORD(e); sz->y = HIWORD(e); }
    return 1;
}

/* ---- Bitmaps und Speicher-DCs (Stufe 2 fuer die osFree-Programme) ---- */

HDC API CreateCompatibleDC(HDC h)
{
    HDC n = dc_get(0, 0, 0);
    struct dcs FAR *d = dptr(n);
    (void)h;
    if (!d)
        return 0;
    d->mem = 1;
    d->bmo = bm_stock;
    d->ox = d->oy = 0;
    dc_memclip(d);
    return n;
}
BOOL API DeleteDC(HDC h)
{
    struct dcs FAR *d = dptr(h);
    if (!d)
        return 0;
    prn_del(h);                         /* Drucker: Seite, Anschluss    */
    dc_release(h);
    return 1;
}
/* Zeile y einer Bitmap (Druckseite, print.c): Breite in Byte nach *pitch */
/* zweites Codesegment: gdi_TEXT war voll (True Color, 08.12.2026) */
#pragma code_seg("GDI2_TEXT")
BYTE FAR *gdi_bmrow(HGDIOBJ o, WORD y, WORD FAR *pitch)
{
    struct bmp FAR *b = bptr(o);
    if (!b || y >= b->h)
        return 0;
    *pitch = b->pitch;
    return bmrow(b, y);
}
/* Farbdrucker (Stufe 2b): Seite als Bitmap mit einem Byte bzw. Wort je
   Punkt in Streifen - im 16-Farben-Betrieb waeren vier Ebenen je ueber
   64 KB; dort stehen die Nummern der 16 Grundfarben darin */
HGDIOBJ gdi_pagebm(WORD w, WORD h)
{
    return bm_new(w, h, (BYTE)(NPC == 4 ? 8 : NPC));
}
void gdi_bmwhite(HGDIOBJ o)
{
    struct bmp FAR *b = bptr(o);
    WORD y, x;
    if (!b)
        return;
    for (y = 0; y < b->h; y++) {
        BYTE FAR *r = bmrow(b, y);
        if (b->np == 8 && NPC == 4)
            fmemset(r, 15, b->w);
        else if (b->np == 8 || b->np == 1)
            fmemset(r, b->np == 1 ? 0xFF : (BYTE)PWHITE, b->pitch);
        else if (b->np == 16)
            for (x = 0; x < b->w; x++)
                ((WORD FAR *)r)[x] = (WORD)PWHITE;
        else
            fmemset(r, 0xFF, b->pitch);
    }
}
/* Zeile y -> drei Ebenen Cyan, Magenta, Gelb (1 = Farbe drucken), je
   Grundfarbe gerastert wie die einfarbige Seite (bayer8) */
void gdi_rowcmy(HGDIOBJ o, WORD y, WORD x0, WORD w, BYTE FAR *c, BYTE FAR *m, BYTE FAR *ye)
{
    struct bmp FAR *b = bptr(o);
    BYTE FAR *r;
    WORD x, n = (w + 7) >> 3;
    BYTE bit, t, i;
    DWORD v;
    fmemset(c, 0, n); fmemset(m, 0, n); fmemset(ye, 0, n);
    if (!b || y >= b->h)
        return;
    r = bmrow(b, y);
    for (x = x0; x < w && x < b->w; x++) {
        if (b->np == 8)
            v = px_rgb(NPC == 4 ? (PIX)(r[x] & 15) : (PIX)r[x]);
        else
            v = px_rgb(DGET(b->np, r, x));
        if ((v & 0xFFFFFFUL) == 0xFFFFFFUL)
            continue;
        t = bayer8[((y & 7) << 3) | (x & 7)];
        bit = (BYTE)(0x80 >> (x & 7));
        i = (BYTE)(x >> 3);
        if (t >= (((WORD)(BYTE)v * 65u) >> 8)) c[i] |= bit;
        if (t >= (((WORD)(BYTE)(v >> 8) * 65u) >> 8)) m[i] |= bit;
        if (t >= (((WORD)(BYTE)(v >> 16) * 65u) >> 8)) ye[i] |= bit;
    }
}
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh)
{
    struct dcs FAR *d = dptr(h);
    struct bmp FAR *b = d && d->mem ? bptr(d->bmo) : 0;
    HGDIOBJ o;
    bm_reuse = 1;
    o = bm_new(w, hh, (BYTE)(b && b->np == 1 ? 1 : NPC));
    bm_reuse = 0;
    return o;
}
HBITMAP API CreateDiscardableBitmap(HDC h, short w, short hh)
{
    return CreateCompatibleBitmap(h, w, hh);
}

/* Bits im Format von Windows (Zeilen oben zuerst, je Zeile gerade
   Byteanzahl): einfarbig = 1 Ebene wie bei uns, 4 Bit = gepackt */
static void bm_setbits(struct bmp FAR *b, BYTE bpp, const BYTE FAR *bits)
{
    WORD y, x, p;
    bmgen++;
    if ((bpp == 4 || bpp == 8) && b->np <= 4) { /* Ebenen: 8 Punkte je Byte */
        WORD lp = bpp == 8 ? (b->w + 1) & ~1 : ((b->w * 4 + 15) >> 4) << 1;
        BYTE FAR *q[4];                 /* (PowerPoint auf dem 386: 7 % der
                                           Zeit, vorher je Punkt und Ebene
                                           bpl() und eine Multiplikation) */
        BYTE a[4], m, k;
        for (y = 0; y < b->h; y++) {
            const BYTE FAR *s = bits + y * lp;
            for (p = 0; p < b->np; p++)
                q[p] = bpl(b, p) + y * b->pitch;
            for (x = 0; x < b->w; x += 8) {
                a[0] = a[1] = a[2] = a[3] = 0;
                m = 0;
                for (k = 0; k < 8 && x + k < b->w; k++) {
                    BYTE v = s[bpp == 8 ? x + k : (x + k) >> 1];
                    BYTE c = bpp == 8 ? (b8 ? v : i16[v]) : (k & 1) ? (v & 15) : (v >> 4);
                    BYTE bit = (BYTE)(0x80 >> k);
                    m |= bit;
                    if (b->np == 1) {
                        if (monob[c]) a[0] |= bit;
                    } else
                        for (p = 0; p < b->np; p++)
                            if ((c >> p) & 1) a[p] |= bit;
                }
                for (p = 0; p < b->np; p++)
                    q[p][x >> 3] = (BYTE)((q[p][x >> 3] & ~m) | a[p]);
            }
        }
        return;
    }
    if (bpp == 4 || bpp == 8) {         /* 8/16/32 Bit je Punkt: Zeile
                                           einmal suchen, nicht je Punkt */
        WORD lp = bpp == 8 ? (b->w + 1) & ~1 : ((b->w * 4 + 15) >> 4) << 1;
        for (y = 0; y < b->h; y++) {
            const BYTE FAR *s = bits + y * lp;
            BYTE FAR *r = bmrow(b, y);
            for (x = 0; x < b->w; x++) {
                BYTE v = s[bpp == 8 ? x : x >> 1];
                BYTE c = bpp == 8 ? (b8 ? v : i16[v]) : (x & 1) ? (v & 15) : (v >> 4);
                if (b->np >= 16)
                    DPUT(b->np, r, x, pal565[c]);
                else
                    r[x] = c;
            }
        }
    }
}
/* Stelle j eines Puffers ueber 64 KB: Kacheln im Abstand 8 */
#define HPJ(p, j) ((BYTE FAR *)MKFP(SELOF(p) + (WORD)(((DWORD)OFFOF(p) + (j)) >> 16) * 8, \
                                    (WORD)(OFFOF(p) + (WORD)(j))))
/* Get/SetBitmapBits mit 256 Farben, High und True Color: Zeilen wie im
   Speicher, bei 256 Farben die Nummern der Plaetze von Windows. Seit 6.8;
   vorher 0 - der Ablage-Betrachter speicherte ein schwarzes Bild */
#pragma code_seg("acq_TEXT")
static DWORD __far bm_bits8(struct bmp FAR *b, DWORD n, BYTE FAR *d, int put)
{
    DWORD k = (DWORD)b->pitch * b->h, i = 0;
    WORD x, y, m;
    if (n < k)
        k = n;
    for (y = 0; y < b->h && i < k; y++, i += b->pitch) {
        WORD sh = b->used & 15;
        BYTE FAR *r = ISBAND(b) ?
            (BYTE FAR *)MKFP(((WORD FAR *)MKFP(b->sel, 0))[y >> sh], (y & ((1u << sh) - 1)) * b->pitch) :
            (BYTE FAR *)MKFP(b->sel, y * b->pitch);
        BYTE FAR *q = HPJ(d, i);
        m = k - i < b->pitch ? (WORD)(k - i) : b->pitch;
        for (x = 0; x < m; x++) {
            if (put)
                r[x] = b->np == 8 ? pal_w2h(*q) : *q;
            else
                *q = b->np == 8 ? pal_h2w(r[x]) : r[x];
            if (OFFOF(q) == 0xFFFF)
                q = MKFP(SELOF(q) + 8, 0);
            else
                q++;
        }
    }
    return k;
}
#pragma code_seg("GDI2_TEXT")
static DWORD bm_bits4(struct bmp FAR *b, DWORD n, BYTE FAR *d, int put);
#pragma code_seg("acq_TEXT")
/* einfarbig: n Byte lesen oder schreiben, nie mehr als der Aufrufer
   angibt (vorher schrieb SetBitmapBits immer die ganze Bitmap und las
   hinter dem Puffer weiter; R_GD2 Bits) */
static DWORD __far bm_bits1(struct bmp FAR *b, DWORD n, BYTE FAR *d, int put)
{
    DWORD k = (DWORD)b->pitch * b->h, i;
    WORD y, m, t;
    BYTE FAR *q, FAR *z;
    if (n < k)
        k = n;
    bmgen += put;
    for (y = 0, i = 0; i < k; y++, i += b->pitch) {
        WORD sh = b->used & 15;
        z = ISBAND(b) ?
            (BYTE FAR *)MKFP(((WORD FAR *)MKFP(b->sel, 0))[y >> sh], (y & ((1u << sh) - 1)) * b->pitch) :
            (BYTE FAR *)MKFP(b->sel, y * b->pitch);
        m = k - i < b->pitch ? (WORD)(k - i) : b->pitch;
        q = HPJ(d, i);
        t = 0 - OFFOF(q);               /* bis zum Ende der Kachel       */
        if (t && t < m) {
            if (put) fmemcpy(z, q, t); else fmemcpy(q, z, t);
            q = MKFP(SELOF(q) + 8, 0);
            z += t;
            m -= t;
        }
        if (put) fmemcpy(z, q, m); else fmemcpy(q, z, m);
    }
    return k;
}
#pragma code_seg("GDI2_TEXT")
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits)
{
    BYTE np = (BYTE)(planes * bpp == 1 ? 1 : NPC);
    HBITMAP o = bm_new(w, h, np);
    struct bmp FAR *b = bptr(o);
    if (b && bits) {
        if (planes == 1 && bpp >= 8 && bpp == np) {     /* wie der Schirm */
            bmgen++;
            bm_bits8(b, 0x7FFFFFFFUL, (BYTE FAR *)bits, 1);
        } else if (planes == 4 && bpp == 1 && np == 4 && !ISBAND(b))
            bm_bits4(b, 0x7FFFFFFFUL, (BYTE FAR *)bits, 1);     /* Ebenen,
                       wie GetBitmapBits sie liefert (R_GDI BmBits.neu):
                       Visual Basic 4.0 macht so aus Bildern Symbole    */
        else if (np == 1)
            bm_bits1(b, 0x7FFFFFFFUL, (BYTE FAR *)bits, 1);
        else
            bm_setbits(b, (BYTE)(planes * bpp), bits);
    }
    return o;
}
HBITMAP API CreateBitmapIndirect(const void FAR *lp)
{
    const WORD FAR *w = lp;
    const BYTE FAR *c = lp;
    return CreateBitmap(w[1], w[2], c[8], c[9], *(void FAR * FAR *)(c + 10));
}
/* Get/SetBitmapBits farbig (16 Farben) wie der VGA-Treiber von Windows
   3.1 (R_GDI GDI.BmBits): je Zeile die vier Ebenen Rot, Gruen, Blau, Hell
   nacheinander, je bmWidthBytes. Die Ebenen entsprechen unseren Bits
   0-3, nur 7 (C0C0C0) und 8 (808080) sind vertauscht - an diesen Stellen
   kippen alle vier Bits. DTA (DDK) rechnet ROP3 auf diesen Bytes nach. */
static DWORD bm_bits4(struct bmp FAR *b, DWORD n, BYTE FAR *d, int put)
{
    DWORD k = (DWORD)b->pitch * b->h * 4, i = 0;
    WORD x, y, p;
    if (n < k)
        k = n;
    bmgen += put;
    for (y = 0; y < b->h && i < k; y++) {
        BYTE FAR *q[4];
        for (p = 0; p < 4; p++)
            q[p] = bpl(b, p) + y * b->pitch;
        for (x = 0; x < b->pitch; x++) {
            BYTE a[4], m;
            for (p = 0; p < 4; p++)
                a[p] = q[p][x];
            if (put) {
                for (p = 0; p < 4; p++) {
                    DWORD j = i + (DWORD)p * b->pitch + x;
                    a[p] = j < k ? *HPJ(d, j) : a[p];
                }
            }
            m = (a[0] & a[1] & a[2] & ~a[3]) | (~a[0] & ~a[1] & ~a[2] & a[3]);
            for (p = 0; p < 4; p++) {
                DWORD j = i + (DWORD)p * b->pitch + x;
                if (put)
                    q[p][x] = a[p] ^ m;
                else if (j < k)
                    *HPJ(d, j) = a[p] ^ m;
            }
        }
        i += (DWORD)b->pitch * 4;
    }
    return k;
}
DWORD API SetBitmapBits(HBITMAP o, DWORD n, const void FAR *bits)
{
    struct bmp FAR *b = bptr(o);
    if (b && b->np == 4 && !ISBAND(b))
        return bm_bits4(b, n, (BYTE FAR *)bits, 1);
    if (b && b->np >= 8) {
        bmgen++;
        return bm_bits8(b, n, (BYTE FAR *)bits, 1);
    }
    if (!b || b->np != 1)
        return 0;
    return bm_bits1(b, n, (BYTE FAR *)bits, 1);
}
/* Farbteil eines Symbols: Bitmap -> 4 Bit gepackt (Zeile lp Byte) */
/* vier Bits einer Ebene -> Bit 0 in vier gepackten Punkten (2 Byte) */
static const WORD nib4[16] = {
    0x0000, 0x0100, 0x1000, 0x1100, 0x0001, 0x0101, 0x1001, 0x1101,
    0x0010, 0x0110, 0x1010, 0x1110, 0x0011, 0x0111, 0x1011, 0x1111 };
void gdi_bm4(HBITMAP o, BYTE FAR *dst, WORD lp)
{
    struct bmp FAR *b = bptr(o);
    WORD x, y, p;
    if (!b)
        return;
    if (b->np <= 4 && !ISBAND(b)) {     /* Ebenen: je Zeile die Zeiger   */
        const BYTE FAR *r[4];
        for (y = 0; y < b->h; y++) {
            BYTE FAR *q = dst + y * lp;
            BYTE v[4], m = 0;
            for (p = 0; p < 4; p++) {
                r[p] = p < b->np ? bpl(b, p) + y * b->pitch : 0;
                v[p] = 0;
            }
            x = 0;
            if (b->np == 4)             /* acht Punkte je Schritt        */
                for (; x + 8 <= b->w; x += 8, q += 4) {
                    BYTE a0 = *r[0]++, a1 = *r[1]++, a2 = *r[2]++, a3 = *r[3]++;
                    WORD t = nib4[a3 >> 4];
                    t += t; t |= nib4[a2 >> 4];
                    t += t; t |= nib4[a1 >> 4];
                    t += t; t |= nib4[a0 >> 4];
                    *(WORD FAR *)q = t;
                    t = nib4[a3 & 15];
                    t += t; t |= nib4[a2 & 15];
                    t += t; t |= nib4[a1 & 15];
                    t += t; t |= nib4[a0 & 15];
                    *(WORD FAR *)(q + 2) = t;
                }
            for (; x < b->w; x++, m >>= 1) {
                BYTE c = 0;
                if (!m) {               /* naechste acht Punkte          */
                    m = 0x80;
                    for (p = 0; p < b->np; p++)
                        v[p] = *r[p]++;
                }
                if (v[0] & m) c = b->np == 1 ? 15 : 1;
                if (v[1] & m) c |= 2;
                if (v[2] & m) c |= 4;
                if (v[3] & m) c |= 8;
                if (x & 1) {
                    *q = (BYTE)((*q & 0xF0) | c);
                    q++;
                } else
                    *q = (BYTE)((*q & 0x0F) | (c << 4));
            }
        }
        return;
    }
    for (y = 0; y < b->h; y++)
        for (x = 0; x < b->w; x++) {
            BYTE c = 0, FAR *q = dst + y * lp + (x >> 1);
            if (b->np >= 16)
                c = i16[rgb2c(px_rgb16(DGET(b->np, bmrow(b, y), x)))];
            else if (b->np == 8)
                c = i16[bmrow(b, y)[x]];
            else
            for (p = 0; p < b->np; p++)
                if (*(BYTE FAR *)(bpl(b, p) + y * b->pitch + (x >> 3))
                    & (0x80 >> (x & 7)))
                    c |= 1 << p;
            if (b->np == 1 && c)
                c = 15;
            if (x & 1) *q = (*q & 0xF0) | c; else *q = (*q & 0x0F) | (c << 4);
        }
}
DWORD API GetBitmapBits(HBITMAP o, DWORD n, void FAR *bits)
{
    struct bmp FAR *b = bptr(o);
    if (dsn)
        ds_src(o, 0, 0x7FFF);
    if (b && b->np == 4 && !ISBAND(b))
        return bm_bits4(b, n, (BYTE FAR *)bits, 0);
    if (b && b->np >= 8)
        return bm_bits8(b, n, (BYTE FAR *)bits, 0);
    if (!b || b->np != 1)
        return 0;
    return bm_bits1(b, n, (BYTE FAR *)bits, 0);
}

/* Zeilen der aktuellen Flaeche als Farbnummern lesen/schreiben */
static void rowget(short x, short y, short n, PIX FAR *o)
{
    short i;
    for (i = 0; i < n; i++, x++)
        o[i] = (x < 0 || y < 0 || x >= tw || y >= th) ? 0 : getpx(x, y);
}
static void rowput(short x, short y, short n, const PIX FAR *v)
{
    short i, p;
    if (tnp == 32) {
        fmemcpy((DWORD FAR *)row8(y) + x, (const void FAR *)v, n * 4);
        return;
    }
    if (tnp == 16) {
        WORD FAR *d = (WORD FAR *)row8(y) + x;
        for (i = 0; i < n; i++)
            d[i] = (WORD)v[i];
        return;
    }
    if (tnp == 8) {
        BYTE FAR *d = row8(y) + x;
        for (i = 0; i < n; i++)
            d[i] = (BYTE)v[i];
        return;
    }
    DB(x, y, x + n, y + 1);
    for (i = 0; i < n; i++, x++) {
        BYTE m = 0x80 >> (x & 7);
        PIX c = tnp == 4 && v[i] > 15 ? i16[(BYTE)v[i]] : v[i];
        for (p = 0; p < tnp; p++) {
            BYTE on = tnp == 1 ? pmono(c) : (c >> p) & 1;
            PL(p);
            if (on) TBR(p, y)[x >> 3] |= m; else TBR(p, y)[x >> 3] &= ~m;
        }
    }
}

/* Schneller Weg fuer BitBlt ohne Streckung (Anlass: Symbole wurden auf dem
   386 sichtbar einzeln gezeichnet - der allgemeine Weg rechnet je Punkt
   jedes Farbbit): Ebenen byteweise, 256 Farben je Punkt ohne Umwege. */
static BYTE mint[8], nmint;             /* gesetzte Minterme der Operation */
#define BR_PAT(br) ((br) && (br)->style != 1 && (br)->width && pbk[(br)->width - 1])

static BYTE FAR *srow8(short y)          /* Quellzeile (8/16 Bit)  */
{
    if (fsscr)
        return SR8(y);
    return SELOF(fsb[0]) ? fsb[0] + (WORD)y * fsp : bandrow(fsb[1], y, fsp);
}

static DWORD ropb(BYTE r3, DWORD P, DWORD S, DWORD D)
{
    DWORD r = 0;
    BYTE i, k;
    switch (r3) {
    case 0xCC: return S;
    case 0x88: return S & D;
    case 0x66: return S ^ D;
    case 0xEE: return S | D;
    case 0xF0: return P;
    case 0x5A: return P ^ D;
    case 0x22: return ~S & D;
    case 0xBB: return ~S | D;
    case 0x00: return 0;
    }
    for (i = 0; i < nmint; i++) {
        k = mint[i];
        r |= (k & 4 ? P : ~P) & (k & 2 ? S : ~S) & (k & 1 ? D : ~D);
    }
    return r;
}

/* 8 Quellbits ab Bitstelle pos (auch ausserhalb: 0) */
static BYTE sget(const BYTE FAR *row, short pos)
{
    short i = pos >> 3, sh = pos & 7;
    BYTE a = (i >= 0 && i < (short)fsp) ? row[i] : 0;
    BYTE b = (i + 1 >= 0 && i + 1 < (short)fsp) ? row[i + 1] : 0;
    return sh ? (BYTE)((a << sh) | (b >> (8 - sh))) : a;
}

/* alter Weg (ohne Zeilenpuffer): je Byte und Ebene ausrichten */
static void slow_row(BYTE r3, short useS, short yy, short b0, short b1, short x0, short x1,
                     short sx, short sy, PIX P, PIX dtx, PIX dbk)
{
    short b, p;
    for (b = b0; b <= b1; b++) {
        BYTE m = 0xFF;
        short pos = sx + (b * 8 - x0);
        BYTE sb = 0;
        if (b == b0) m &= (BYTE)(0xFF >> (x0 & 7));
        if (b == b1) m &= (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
        if (useS && fsnp == 1)
            sb = sget(srow8(sy), pos);
        for (p = 0; p < tnp; p++) {
            BYTE FAR *d = TBR(p, yy) + b;
            BYTE S = 0, Pb = (BYTE)((P >> p) & 1 ? 0xFF : 0), r;
            if ((tscr || fsscr) && gdir)
                plsel((BYTE)p);
            if (useS) {
                if (fsnp == 1)
                    S = tnp == 1 ? sb : (BYTE)(((dbk >> p) & 1 ? sb : 0) | ((dtx >> p) & 1 ? ~sb : 0));
                else
                    S = sget(fsb[p] + (WORD)sy * fsp, pos);
            }
            r = (BYTE)ropb(r3, Pb, S, *d);
            *d = (BYTE)((*d & ~m) | (r & m));
        }
    }
}

/* Quellzeile ab Bildpunkt pos auf das Bytegitter des Ziels: o[i] = die 8
   Punkte ab pos + 8 * i, ausserhalb der Zeile (0..np Byte) 0. Nur die
   Raender mit Pruefung je Byte, die Mitte ohne (ausgerichtet am Stueck) -
   in PowerPoint der heisseste Teil von fast_row (PROFILE, 86Box; Symbole
   ab ihrem Ursprung an beliebiger Stelle: pos < 0). */
#define SRC_R(k) ((k) >= 0 && (k) < np ? row[k] : 0)
static void src_align(const BYTE FAR *row, short np, short pos, BYTE FAR *o, short nb)
{
    short j = pos >> 3, sh = pos & 7, i, k, e;
    if (!sh) {
        for (i = 0; i < nb && j + i < 0; i++)
            o[i] = 0;
        e = np - j < nb ? np - j : nb;
        if (e > i) {
            fmemcpy(o + i, row + j + i, e - i);
            i = e;
        }
        for (; i < nb; i++)
            o[i] = 0;
        return;
    }
    for (i = 0; i < nb; i++) {          /* linker Rand                   */
        k = j + i;
        if (k >= 0 && k + 1 < np)
            break;
        o[i] = (BYTE)((SRC_R(k) << sh) | (SRC_R(k + 1) >> (8 - sh)));
    }
    e = np - 1 - j < nb ? np - 1 - j : nb;
    if (i < e) {                        /* Mitte: row[j+i] und row[j+i+1] */
        shlrow(row + j + i, o + i, e - i, (BYTE)sh);
        i = e;
    }
    for (; i < nb; i++) {               /* rechter Rand                  */
        k = j + i;
        o[i] = (BYTE)((SRC_R(k) << sh) | (SRC_R(k + 1) >> (8 - sh)));
    }
}
#undef SRC_R

/* SRCCOPY einer Bitmap mit vier Ebenen (fsb/fsp) direkt auf die Karte:
   in Streifen zu 16 Zeilen je Ebene (sonst sieht man halb kopierte
   Farben), die Raender mit Maske, die Mitte am Stueck */
static void blt_card(short x0, short y0, short x1, short y1, short sx, short sy)
{
    short b0 = x0 >> 3, n = ((x1 - 1) >> 3) - b0 + 1, pos = sx - (x0 & 7);
    short j = pos >> 3, y, ye, p;
    BYTE sh = (BYTE)(pos & 7), v;
    BYTE mf = (BYTE)(0xFF >> (x0 & 7)), ml = (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
    /* Quelle samt Nachbarbyte in der Zeile; links darf ein Byte fehlen
       (Bitmap ab Spalte 0), das deckt die Maske mf ab */
    BYTE innen = (BYTE)(j >= (n > 1 && sh ? -1 : 0) && j + n <= (short)fsp);
    BYTE rand = (BYTE)(j + n == (short)fsp);    /* rechts kein Nachbar   */
    if (n == 1)
        mf &= ml;
    dbeg(x0, y0, x1, y1);
    for (; y0 < y1; y0 = ye, sy += 16) {
        ye = y1 - y0 > 16 ? y0 + 16 : y1;
        for (p = 0; p < 4; p++) {
            const BYTE FAR *s = fsb[p] + (WORD)sy * fsp;
            BYTE FAR *d = TBR(p, y0) + b0;
            PL(p);
            for (y = y0; y < ye; y++, s += fsp, d += tpitch) {
                const BYTE FAR *q = s + j;
                BYTE o = sh;
                if (!innen) {                   /* Rand: erst ausrichten */
                    src_align(s, (short)fsp, pos, mvb, n);
                    q = mvb;
                    o = 0;
                }
                v = !o ? q[0] : n == 1 && rand ? (BYTE)(q[0] << o) :
                    (BYTE)(((j < 0 ? 0 : (WORD)q[0] << 8) | q[1]) >> (8 - o));
                d[0] = (BYTE)((d[0] & ~mf) | (v & mf));
                if (n == 1)
                    continue;
                if (n > 2) {
                    if (o)
                        shlrow(q + 1, d + 1, n - 2, o);
                    else
                        fmemcpy(d + 1, q + 1, n - 2);
                }
                q += n - 1;
                v = !o ? q[0] : rand ? (BYTE)(q[0] << o) :
                    (BYTE)((((WORD)q[0] << 8) | q[1]) >> (8 - o));
                d[n - 1] = (BYTE)((d[n - 1] & ~ml) | (v & ml));
            }
        }
    }
}
static BYTE __far blt_pd;               /* fast_row: Pinsel gerastert    */
static short __far blt_poy;
/* Punktschleifen in Assembler (286-Befehle): Startbild und Symbolleisten
   von Word liefen hier je Punkt 60 bis 100 Takte, jetzt 12 bis 30 */
/* acht Punkte ab q mit key vergleichen -> Bits (gleich = 1) */
BYTE mono8(const BYTE FAR *q, BYTE key);
#pragma aux mono8 = \
    "mov cx,8" \
    "l1: mov al,es:[bx]" "inc bx" "xor al,dl" "cmp al,1" "rcl ah,1" \
    "loop l1" "mov al,ah" parm [es bx] [dl] value [al] modify exact [ax bx cx];
/* n Worte verknuepfen; ab dem 386 je zwei auf einmal (LODSD, STOSD), das
   letzte einzeln */
#ifdef CPU386
#define ROP32(nt, op) "shr cx,1" "pushf" "jcxz l4" "l3: " 0x66 "lodsw" nt 0x66 0x26 op 0x05 \
    0x66 "stosw" "loop l3" "l4: popf" "adc cx,cx"
#define ROPNOT 0x66 0xF7 0xD0
#else
#define ROP32(nt, op)
#endif
void rop_and(WORD FAR *d, const WORD FAR *s, WORD n);
#pragma aux rop_and = "push ds" "mov ds,dx" "cld" ROP32(, 0x23) \
    "jcxz l2" "l1: lodsw" "and es:[di],ax" "add di,2" "loop l1" "l2: pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_andn(WORD FAR *d, const WORD FAR *s, WORD n);
#pragma aux rop_andn = "push ds" "mov ds,dx" "cld" ROP32(ROPNOT, 0x23) \
    "jcxz l2" "l1: lodsw" "not ax" "and es:[di],ax" "add di,2" "loop l1" "l2: pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_or(WORD FAR *d, const WORD FAR *s, WORD n);
#pragma aux rop_or = "push ds" "mov ds,dx" "cld" ROP32(, 0x0B) \
    "jcxz l2" "l1: lodsw" "or es:[di],ax" "add di,2" "loop l1" "l2: pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_xor(WORD FAR *d, const WORD FAR *s, WORD n);
#pragma aux rop_xor = "push ds" "mov ds,dx" "cld" ROP32(, 0x33) \
    "jcxz l2" "l1: lodsw" "xor es:[di],ax" "add di,2" "loop l1" "l2: pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
/* n Bytes zu zwei Punkten (4 Bit) in 2 * n Bytes zerlegen */
void nib8(BYTE FAR *d, const BYTE FAR *s, WORD n);
#pragma aux nib8 = "push ds" "mov ds,dx" "cld" \
    "l1: lodsb" "mov ah,al" "shr al,4" "and ah,15" "stosw" "loop l1" "pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];

/* 256 Farben: ganzes Rechteck mit einer der haeufigen Rasteroperationen,
   Quelle farbig oder einfarbig. Symbole und Knoepfe sind 16 Punkte breit -
   da kostete der Vorspann von fast_row je Zeile mehr als das Zeichnen
   (Neuzeichnen in Word auf dem 286, 24.12.2026). -> 0: fast_row nehmen */
static int fast8(BYTE r3, short y0, short y1, short x0, short x1, short sx, short sy,
                 PIX dtx, PIX dbk)
{
    short n = x1 - x0, hw = n >> 1, i;
    WORD dk = 0, sk = 0, dp = tscr ? rowb : tpitch, sp = fsscr ? rowb : fsp;
    BYTE FAR *d = 0;
    const BYTE FAR *s = 0;
    if (r3 != 0xCC && r3 != 0x88 && r3 != 0x66 && r3 != 0xEE && r3 != 0x22)
        return 0;
    if (fsnp != 8) {
        if (fsnp != 1 || n > 4 * SCR_WMAX - 16)
            return 0;
        g8_tab((BYTE)dbk, (BYTE)dtx);
    }
    for (; y0 < y1; y0++, sy++) {
        const BYTE FAR *sr;
        if (dk)                         /* dk/sk: Zeilen, bis der Zeiger */
            d += dp;                    /* neu zu holen ist              */
        else {
            d = row8(y0) + x0;
            dk = tscr ? (1 << s8sh) - ((WORD)y0 & ((1 << s8sh) - 1)) :
                 SELOF(tb[0]) ? 0xFFFF : 1;
        }
        dk--;
        if (sk)
            s += sp;
        else {
            s = srow8(sy) + (fsnp == 8 ? sx : sx >> 3);
            sk = fsscr ? (1 << s8sh) - ((WORD)sy & ((1 << s8sh) - 1)) :
                 SELOF(fsb[0]) ? 0xFFFF : 1;
        }
        sk--;
        sr = s;
        if (fsnp != 8 && r3 != 0xCC && r3 != 0x22 && !((sx | n) & 7)) {
            const BYTE FAR *q = s;      /* Maske, ganze Bytes (Symbole):  */
            WORD FAR *w = (WORD FAR *)d;        /* gleich ins Ziel (6.9)  */
            for (i = n >> 3; i; i--, w += 4) {
                BYTE b = *q++;
                const WORD *t = G8H(b), *u = G8L(b);
                if (r3 == 0x88) {
                    w[0] &= t[0]; w[1] &= t[1]; w[2] &= u[0]; w[3] &= u[1];
                } else if (r3 == 0xEE) {
                    w[0] |= t[0]; w[1] |= t[1]; w[2] |= u[0]; w[3] |= u[1];
                } else {
                    w[0] ^= t[0]; w[1] ^= t[1]; w[2] ^= u[0]; w[3] ^= u[1];
                }
            }
            continue;
        }
        if (fsnp != 8) {                /* Zeile in rbs in Farben        */
            const BYTE FAR *q = s;
            WORD FAR *w = (WORD FAR *)rbs;
            for (i = ((sx & 7) + n + 7) >> 3; i; i--, w += 4) {
                BYTE b = *q++;
                const WORD *t = G8H(b);
                w[0] = t[0];
                w[1] = t[1];
                t = G8L(b);
                w[2] = t[0];
                w[3] = t[1];
            }
            sr = (const BYTE FAR *)rbs + (sx & 7);
        }
        if (r3 == 0xCC) {
            fmemcpy(d, sr, n);
            continue;
        }
        if (hw) {
            WORD FAR *w = (WORD FAR *)d;
            const WORD FAR *q = (const WORD FAR *)sr;
            if (r3 == 0x88) rop_and(w, q, hw);
            else if (r3 == 0x66) rop_xor(w, q, hw);
            else if (r3 == 0x22) rop_andn(w, q, hw);
            else rop_or(w, q, hw);
        }
        if (n & 1) {
            BYTE b = sr[n - 1];
            BYTE FAR *e = d + n - 1;
            if (r3 == 0x88) *e &= b;
            else if (r3 == 0x66) *e ^= b;
            else if (r3 == 0x22) *e &= (BYTE)~b;
            else *e |= b;
        }
    }
    return 1;
}

/* High/True Color: eine Zeile zu n Punkten mit einer der haeufigen Raster-
   operationen, s = Quellzeile in Farbe (0: einfarbig, Zeile sy ab Punkt sx,
   wird erst in rbs in Farben zerlegt). Punkt fuer Punkt ueber ropb kostete
   auf dem 486 DX-33 je Punkt 200 Takte, ein Viertel vom Neuzeichnen in Word
   bei 1024x768 True Color (25.12.2026). -> 0: nicht hier */
#pragma code_seg("acq_TEXT")
#ifdef CPU386                           /* je Punkt, viertes Byte 0      */
void rop_and4(BYTE FAR *d, const BYTE FAR *s, WORD n);
#pragma aux rop_and4 = "push ds" "mov ds,dx" "cld" 0x66 "lodsw" 0x66 0x26 0x23 0x05 \
    0x66 0x25 0xFF 0xFF 0xFF 0x00 0x66 "stosw" 0xE2 0xF0 "pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_andn4(BYTE FAR *d, const BYTE FAR *s, WORD n);
#pragma aux rop_andn4 = "push ds" "mov ds,dx" "cld" 0x66 "lodsw" 0x66 0xF7 0xD0 0x66 0x26 0x23 0x05 \
    0x66 0x25 0xFF 0xFF 0xFF 0x00 0x66 "stosw" 0xE2 0xED "pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_or4(BYTE FAR *d, const BYTE FAR *s, WORD n);
#pragma aux rop_or4 = "push ds" "mov ds,dx" "cld" 0x66 "lodsw" 0x66 0x26 0x0B 0x05 \
    0x66 0x25 0xFF 0xFF 0xFF 0x00 0x66 "stosw" 0xE2 0xF0 "pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
void rop_xor4(BYTE FAR *d, const BYTE FAR *s, WORD n);
#pragma aux rop_xor4 = "push ds" "mov ds,dx" "cld" 0x66 "lodsw" 0x66 0x26 0x33 0x05 \
    0x66 0x25 0xFF 0xFF 0xFF 0x00 0x66 "stosw" 0xE2 0xF0 "pop ds" \
    parm [es di] [dx si] [cx] modify exact [ax cx si di];
#endif
static int hi_row(BYTE r3, BYTE FAR *d, const BYTE FAR *s, short sx, short sy, short n,
                  PIX dtx, PIX dbk)
{
    if (r3 != 0xCC && r3 != 0x88 && r3 != 0x66 && r3 != 0xEE && r3 != 0x22)
        return 0;
#ifndef CPU386
    if (tnp == 32)
        return 0;
#endif
    if (!s) {
        const BYTE FAR *q = srow8(sy) + (sx >> 3);
        short i = ((sx & 7) + n + 7) >> 3, k;
        if (i > SCR_WMAX / 8)
            return 0;
        s = (const BYTE FAR *)rbs + ((sx & 7) << (tnp == 32 ? 2 : 1));
        if (tnp == 32) {
            DWORD FAR *w = (DWORD FAR *)rbs;
            dtx &= 0xFFFFFFUL;
            dbk &= 0xFFFFFFUL;
            for (; i; i--, w += 8) {
                BYTE b = *q++;
                if (b == 0 || b == 0xFF)        /* Masken: meist am Stueck */
                    dset(w, b ? dbk : dtx, 8);
                else
                    for (k = 0; k < 8; k++, b <<= 1)
                        w[k] = b & 0x80 ? dbk : dtx;
            }
        } else {
            WORD FAR *w = (WORD FAR *)rbs;
            WORD v1 = (WORD)dbk, v0 = (WORD)dtx;
            for (; i; i--, w += 8) {
                BYTE b = *q++;
                if (b == 0 || b == 0xFF)
                    wset(w, b ? v1 : v0, 8);
                else
                    for (k = 0; k < 8; k++, b <<= 1)
                        w[k] = b & 0x80 ? v1 : v0;
            }
        }
    }
#ifdef CPU386
    if (tnp == 32) {
        if (r3 == 0xCC) fmemcpy(d, s, (WORD)n * 4);
        else if (r3 == 0x88) rop_and4(d, s, n);
        else if (r3 == 0x66) rop_xor4(d, s, n);
        else if (r3 == 0x22) rop_andn4(d, s, n);
        else rop_or4(d, s, n);
        return 1;
    }
#endif
    if (r3 == 0xCC) fmemcpy(d, s, (WORD)n * 2);
    else if (r3 == 0x88) rop_and((WORD FAR *)d, (const WORD FAR *)s, n);
    else if (r3 == 0x66) rop_xor((WORD FAR *)d, (const WORD FAR *)s, n);
    else if (r3 == 0x22) rop_andn((WORD FAR *)d, (const WORD FAR *)s, n);
    else rop_or((WORD FAR *)d, (const WORD FAR *)s, n);
    return 1;
}
/* Bildschirm ab sx, sy in den Ausschnitt c einer Bitmap derselben Farbtiefe:
   gleich von der Karte statt erst in den Schatten (6.9) -> 0 = steht schon im
   Schatten */
static int blt_read(const RECT FAR *c, short sx, short sy)
{
    short y, w = c->right - c->left, h = c->bottom - c->top;
    WORD n = (WORD)w * bpx, off, k, m, r;
    DWORD lin = mulw(sy, vpitch) + (WORD)sx * bpx;
    BYTE FAR *d;
    if (!acq_on || cwin || (sx >= vx0 && sx + w <= vx1 && sy >= vy0 && sy + h <= vy1))
        return 0;
    if (dx0 < dx1)
        dr_blit();
    if (iqn)
        iq_hit(sx, sy, sx + w, sy + h);
    if (cux >= 0)
        cu_hit(sx, sy, sx + w, sy + h);
    for (y = c->top; h; y += m, h -= m, sy += m, lin += mulw(m, vpitch)) {
        d = row8(y) + (WORD)c->left * bpx;
        off = (WORD)lin;
        k = (WORD)(0 - off);            /* Rest des Fensters (0 = 64 KB) */
        m = 1;
        if (off && k < n) {             /* Zeile ueber zwei Baenke       */
            card_rw(sx, sy, d, n, 1);
            continue;
        }
        if (b8_bank((WORD)(lin >> 16)))
            break;
        if (SELOF(tb[0])) {             /* am Stueck: so viele Zeilen,   */
            r = (k - n) / vpitch;       /* wie in die Bank passen        */
            m = r < (WORD)h ? r + 1 : h;
        }
        g8b[0] = vpitch - n;
        g8b[1] = m;
        rd_rows(d, MKFP(phys, off), n, tpitch - n);
    }
    return 1;
}
/* BitBlt mit Verknuepfung n in das sichtbare Rechteck c auf der Karte: Quelle
   ist der Bildschirm, ein Bild derselben Farbtiefe oder ein einfarbiges
   -> 0 = zeichnet die CPU */
static int blt_rop(const RECT FAR *c, short sx, short sy, BYTE n, PIX dtx, PIX dbk)
{
    short l = c->left, t = c->top, w = c->right - l, h = c->bottom - t, k, i, s;
    BYTE fl = n == 12 ? 0 : DDL_ROP(n);
    WORD st;
    BYTE *b;
    if (!ROP_CARD || !n || (tnp == 8 && (n == 3 || n == 5 || n == 15)) ||
        (fsnp == 1 ? !rop_ok(n) : PADM && (n & 1)))
        return 0;
    if (fsscr) {
        if (dx0 < dx1)
            dr_blit();
        if (iqn)
            iq_run();
        if (cux >= 0)
            cu_hit(sx, sy, sx + w, sy + h);
        card_on(l, t, c->right, c->bottom);
        acq_copy(sx, sy, l, t, w, h, fl);
    } else if (fsnp == 1) {
        card_on(l, t, c->right, c->bottom);
        st = ((WORD)(w + 31) >> 5) << 2;
        s = 1920 / st < 128 ? 1920 / st : 128;
        for (; h; h -= k, t += k) {
            k = h < s ? h : s;
            b = acq_mono(l, t, w, k, rop_pad(n, dbk), rop_pad(n, dtx), fl);
            for (i = 0; i < k; i++, b += st, sy++)
                src_align(srow8(sy), (short)fsp, sx, (BYTE FAR *)b, (w + 7) >> 3);
        }
    } else {
        card_on(l, t, c->right, c->bottom);
        img_fl = fl;
        for (s = 0; s < w; s += k) {
            k = w - s < ACQ_STR / bpx ? w - s : ACQ_STR / bpx;
            acq_img(l + s, t, k, h, sy, (WORD)(sx + s) * bpx);
        }
        img_fl = 0;
    }
    ax0 = l; ay0 = c->top; ax1 = c->right; ay1 = c->bottom;
    return 1;
}
#pragma code_seg("GDI2_TEXT")
static void fast_row(BYTE r3, short useS, short yy, short x0, short x1, short sx, short sy,
                     PIX P, PIX dtx, PIX dbk)
{
    short b0 = x0 >> 3, b1 = (x1 - 1) >> 3, p;
    BYTE useD = (BYTE)(((r3 >> 1) ^ r3) & 0x55);    /* Ziel gelesen?   */
    if (tnp == 32) {                    /* True Color: je Punkt 4 Byte   */
        DWORD FAR *d = (DWORD FAR *)row8(yy) + x0;
        const DWORD FAR *sr = 0;
        short n = x1 - x0, i;
        if (useS && fsnp == 32)
            sr = (const DWORD FAR *)srow8(sy) + sx;
        if (r3 == 0xCC && sr) {
            fmemcpy(d, sr, n * 4);
            return;
        }
        if (useS && hi_row(r3, (BYTE FAR *)d, (const BYTE FAR *)sr, sx, sy, n, dtx, dbk))
            return;
        for (i = 0; i < n; i++) {
            DWORD S = 0, D = d[i], r;
            if (useS) {
                if (sr)
                    S = sr[i];
                else {
                    short q = sx + i;
                    S = (srow8(sy)[q >> 3] & (0x80 >> (q & 7))) ? dbk : dtx;
                }
            }
            if (r3 == 0x33) r = ~S;
            else if (r3 == 0x55) r = ~D;
            else if (r3 == 0x0F) r = ~P;
            else if (r3 == 0xFF) r = 0xFFFFFFUL;
            else r = ropb(r3, P, S, D);
            d[i] = r & 0xFFFFFFUL;
        }
        return;
    }
    if (tnp == 16) {                    /* High Color: je Punkt ein Wort */
        WORD FAR *d = (WORD FAR *)row8(yy) + x0;
        const WORD FAR *sr = 0;
        short n = x1 - x0, i;
        if (useS && fsnp == 16)
            sr = (const WORD FAR *)srow8(sy) + sx;   /* sonst einfarbig */
        if (r3 == 0xCC && sr) {         /* SRCCOPY: Zeile am Stueck      */
            fmemcpy(d, sr, n * 2);
            return;
        }
        if (useS && hi_row(r3, (BYTE FAR *)d, (const BYTE FAR *)sr, sx, sy, n, dtx, dbk))
            return;
        for (i = 0; i < n; i++) {
            WORD S = 0, D = d[i], r;
            if (useS) {
                if (sr)
                    S = sr[i];
                else {
                    short q = sx + i;
                    S = (WORD)((srow8(sy)[q >> 3] & (0x80 >> (q & 7))) ? dbk : dtx);
                }
            }
            if (r3 == 0x33) r = ~S;
            else if (r3 == 0x55) r = ~D;
            else if (r3 == 0x0F) r = (WORD)~P;
            else if (r3 == 0xFF) r = 0xFFFF;
            else r = (WORD)ropb(r3, P, S, D);
            d[i] = r;
        }
        return;
    }
    if (tnp == 8) {                     /* 256 Farben: je Punkt          */
        BYTE FAR *d = row8(yy) + x0;
        const BYTE FAR *sr = 0;
        short n = x1 - x0, i;
        if (useS && fsnp == 8)
            sr = srow8(sy) + sx;
        else if (useS && n <= 4 * SCR_WMAX - 16) {
            /* einfarbige Quelle: Zeile in rbs in Farben umsetzen        */
            const BYTE FAR *q = srow8(sy) + (sx >> 3);
            WORD FAR *w = (WORD FAR *)rbs;
            g8_tab((BYTE)dbk, (BYTE)dtx);
            for (i = ((sx & 7) + n + 7) >> 3; i; i--, w += 4) {
                const WORD *t = G8H(*q);
                w[0] = t[0];
                w[1] = t[1];
                t = G8L(*q);
                q++;
                w[2] = t[0];
                w[3] = t[1];
            }
            sr = (const BYTE FAR *)rbs + (sx & 7);
        }
        if (sr && (r3 == 0xCC || r3 == 0x88 || r3 == 0x66 || r3 == 0xEE || r3 == 0x22)) {
            WORD FAR *w = (WORD FAR *)d;    /* die haeufigen am Stueck   */
            const WORD FAR *q = (const WORD FAR *)sr;
            if (r3 == 0xCC) {
                fmemcpy(d, sr, n);
                return;
            }
            i = n >> 1;
            if (!i)
                ;
            else if (r3 == 0x88)
                rop_and(w, q, i);
            else if (r3 == 0x66)
                rop_xor(w, q, i);
            else if (r3 == 0x22)            /* DSna: Bild ausstanzen     */
                rop_andn(w, q, i);
            else
                rop_or(w, q, i);
            if (n & 1) {
                i = n - 1;
                d[i] = (BYTE)ropb(r3, 0, sr[i], d[i]);
            }
            return;
        }
        for (i = 0; i < n; i++) {
            BYTE S = 0, D = d[i], r;
            if (useS) {
                if (sr)
                    S = sr[i];
                else {
                    short q = sx + i;
                    S = (BYTE)((srow8(sy)[q >> 3] & (0x80 >> (q & 7))) ? dbk : dtx);
                }
            }
            if (r3 == 0x33) r = inv8[S];
            else if (r3 == 0x55) r = inv8[D];
            else if (r3 == 0x0F) r = inv8[(BYTE)P];
            else if (r3 == 0xFF) r = 15;
            else r = (BYTE)ropb(r3, P, S, D);
            d[i] = r;
        }
        return;
    }
    if (gdir && (tscr || (useS && fsscr))) {
        if (tscr)
            dbeg(x0, yy, x1, yy + 1);
        if (useS && fsscr)
            dbeg(sx - 8, sy, sx + (x1 - x0) + 8, sy + 1);
    }
    {                                   /* Ebenen byteweise              */
        short nb = b1 - b0 + 1, i, q, nq;
        BYTE mf = (BYTE)(0xFF >> (x0 & 7)), ml = (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
        BYTE FAR *sv[4];
        if (!rb_sel || nb > 84) {       /* ohne Puffer: der alte Weg     */
            slow_row(r3, useS, yy, b0, b1, x0, x1, sx, sy, P, dtx, dbk);
            return;
        }
        if (nb == 1)
            mf &= ml;
        /* Quellzeile(n) einmal ausrichten: Byte i gehoert zu Ziel b0 + i */
        nq = !useS ? 0 : fsnp == 1 ? 1 : tnp;
        for (q = 0; q < nq; q++) {
            const BYTE FAR *row = fsnp != 1 ? fsb[q] + (WORD)sy * fsp : srow8(sy);
            if (fsscr && gdir)
                plsel((BYTE)q);
            src_align(row, (short)fsp, sx - (x0 & 7), (BYTE FAR *)MKFP(rb_sel, q * 84), nb);
        }
        for (q = 0; q < 4; q++)
            sv[q] = (BYTE FAR *)MKFP(rb_sel, (fsnp == 1 ? 0 : q) * 84);
        for (p = 0; p < tnp; p++) {
            BYTE FAR *d = TBR(p, yy) + b0;
            BYTE FAR *S = sv[p];
            BYTE Pb = (BYTE)((P >> p) & 1 ? 0xFF : 0), sxr = 0, sor = 0;
            if (blt_pd)                 /* gerasterter Pinsel (pat_prep)  */
                Pb = pbv[p][(yy - blt_poy) & 7];
            PL(p);
            if (useS && fsnp == 1 && tnp != 1) {    /* einfarbig -> Ebene */
                BYTE kb = (dbk >> p) & 1, kt = (dtx >> p) & 1;
                if (kb && kt) sor = 0xFF;           /* immer 1             */
                else if (!kb && kt) sxr = 0xFF;     /* invertiert          */
                else if (!kb) sor = 0, S = 0;       /* immer 0             */
            }
            /* Mittelbytes (volle Maske) in engen Schleifen je Rasteroperation
               (6.6, PROFILE: diese Schleife war in PowerPoint auf dem 386
               der groesste Posten der GDI), Randbytes mit Maske einzeln */
            i = 0;
            if (nb > 2 && (!useS || !S || (!sxr && !sor))) {
                BYTE FAR *dm = d + 1;
                const BYTE FAR *sm = S ? S + 1 : 0;
                WORD n = (WORD)(nb - 2), k;
                BYTE c = !useS ? 0 : sor;        /* Quelle ohne Zeile: fest */
                i = -1;                          /* erledigt                */
                if (r3 == 0xCC) {
                    if (sm) fmemcpy(dm, sm, n);
                    else fmemset(dm, c, n);
                } else if (r3 == 0x88 && sm) {
                    for (k = 0; k < n; k++) dm[k] &= sm[k];
                } else if (r3 == 0x66 && sm) {
                    for (k = 0; k < n; k++) dm[k] ^= sm[k];
                } else if (r3 == 0xEE && sm) {
                    for (k = 0; k < n; k++) dm[k] |= sm[k];
                } else
                    i = 0;
            }
            for (q = 0; q < nb; q++) {
                BYTE m, Sb, Db, r;
                if (i < 0 && q == 1)
                    q = nb - 1;                  /* Mitte schon geschrieben */
                m = q == 0 ? mf : q == nb - 1 ? ml : 0xFF;
                Sb = !useS ? 0 : S ? (BYTE)((S[q] ^ sxr) | sor) : sor;
                Db = m != 0xFF || useD ? d[q] : 0;
                switch (r3) {
                case 0xCC: r = Sb; break;
                case 0x88: r = (BYTE)(Sb & Db); break;
                case 0x66: r = (BYTE)(Sb ^ Db); break;
                case 0xEE: r = (BYTE)(Sb | Db); break;
                default:   r = (BYTE)ropb(r3, Pb, Sb, Db); break;
                }
                d[q] = (BYTE)((Db & ~m) | (r & m));
            }
        }
    }
}

/* 16 Farben mit zwei echten Operanden (blt_i: nu >= 2): Windows rechnet
   die Rasteroperation auf Ebenenbits, in denen 808080 = 0111 und C0C0C0 =
   1000 ist, bei uns sind 7 und 8 vertauscht. Bis 15.12.2026 ging das nur
   Punkt fuer Punkt ueber den allgemeinen Weg - in PowerPoint (SRCPAINT
   der Symbole) der groesste Posten der Rechenzeit (PROFILE, 86Box
   386DX/40). Hier byteweise ueber alle vier Ebenen: ein Punkt ist 7 oder
   8 genau dann, wenn m78 sein Bit setzt; 7 <-> 8 heisst alle vier Bits
   kippen. Also Quelle, Ziel und Pinsel mit ihrer Maske kippen, die
   Operation je Ebene rechnen, das Ergebnis mit seiner Maske zurueck.
   -> 0, wenn es nicht geht (allgemeiner Weg). */
static BYTE m78(BYTE b0, BYTE b1, BYTE b2, BYTE b3)
{
    return (BYTE)((~b3 & b2 & b1 & b0) | (b3 & ~b2 & ~b1 & ~b0));
}
static BYTE rop8(BYTE r3, BYTE P, BYTE S, BYTE D)
{
    switch (r3) {
    case 0xCC: return S;
    case 0x88: return (BYTE)(S & D);
    case 0x66: return (BYTE)(S ^ D);
    case 0xEE: return (BYTE)(S | D);
    case 0x22: return (BYTE)(~S & D);
    case 0xBB: return (BYTE)(~S | D);
    }
    return (BYTE)ropb(r3, P, S, D);
}
static BYTE fast_row78(BYTE r3, short useS, short yy, short x0, short x1, short sx, short sy,
                       PIX P, PIX dtx, PIX dbk)
{
    short b0 = x0 >> 3, b1 = (x1 - 1) >> 3, nb = b1 - b0 + 1, i, q, p, nq;
    BYTE mf = (BYTE)(0xFF >> (x0 & 7)), ml = (BYTE)(0xFF << (7 - ((x1 - 1) & 7)));
    BYTE FAR *dv[4];
    BYTE FAR *sv[4];
    if (!rb_sel || nb > 84 || tnp != 4)
        return 0;
    if (nb == 1)
        mf &= ml;
    if (gdir && (tscr || (useS && fsscr))) {
        if (tscr)
            dbeg(x0, yy, x1, yy + 1);
        if (useS && fsscr)
            dbeg(sx - 8, sy, sx + (x1 - x0) + 8, sy + 1);
    }
    /* Quellzeile(n) ausrichten wie fast_row: Byte i gehoert zu Ziel b0 + i */
    nq = !useS ? 0 : fsnp == 1 ? 1 : 4;
    for (q = 0; q < nq; q++) {
        const BYTE FAR *row = fsnp != 1 ? fsb[q] + (WORD)sy * fsp : srow8(sy);
        if (fsscr && gdir)
            plsel((BYTE)q);
        src_align(row, (short)fsp, sx - (x0 & 7), (BYTE FAR *)MKFP(rb_sel, q * 84), nb);
    }
    for (p = 0; p < 4; p++) {           /* Ziel einmal je Ebene lesen    */
        sv[p] = (BYTE FAR *)MKFP(rb_sel, (fsnp == 1 ? 0 : p) * 84);
        dv[p] = (BYTE FAR *)MKFP(rb_sel, W78_OFF + p * 84);
        PL(p);
        fmemcpy(dv[p], TBR(p, yy) + b0, nb);
    }
    for (i = 0; i < nb; i++) {
        BYTE s4[4], d4[4], p4[4], r4[4], m, ms, md, mp, mr;
        for (p = 0; p < 4; p++) {
            BYTE sb = 0;
            if (useS) {
                sb = sv[p][i];
                if (fsnp == 1)          /* einfarbig: 1 = Hintergrund    */
                    sb = (BYTE)(((dbk >> p) & 1 ? sb : 0) | ((dtx >> p) & 1 ? ~sb : 0));
            }
            s4[p] = sb;
            d4[p] = dv[p][i];
            p4[p] = blt_pd ? pbv[p][(yy - blt_poy) & 7] : (BYTE)((P >> p) & 1 ? 0xFF : 0);
        }
        ms = m78(s4[0], s4[1], s4[2], s4[3]);
        md = m78(d4[0], d4[1], d4[2], d4[3]);
        mp = m78(p4[0], p4[1], p4[2], p4[3]);
        for (p = 0; p < 4; p++)
            r4[p] = rop8(r3, (BYTE)(p4[p] ^ mp), (BYTE)(s4[p] ^ ms), (BYTE)(d4[p] ^ md));
        mr = m78(r4[0], r4[1], r4[2], r4[3]);
        m = i == 0 ? mf : i == nb - 1 ? ml : 0xFF;
        for (p = 0; p < 4; p++)
            dv[p][i] = (BYTE)((d4[p] & ~m) | ((r4[p] ^ mr) & m));
    }
    for (p = 0; p < 4; p++) {           /* und zurueck                   */
        PL(p);
        fmemcpy(TBR(p, yy) + b0, dv[p], nb);
    }
    return 1;
}

/* BitBlt/StretchBlt: Rasteroperation (Ternaercode von Windows) Bit fuer
   Bit auf den Farbnummern; einfarbig <-> Farbe wie Windows: Quelle
   einfarbig: 1 = Hintergrund-, 0 = Textfarbe des Ziels; Ziel einfarbig:
   Quellfarbe = Hintergrundfarbe der Quelle -> 1 */
static BOOL blt_i(HDC hd, short x, short y, short w, short h,
                  HDC hs, short sx, short sy, short sw, short sh, DWORD rop);

/* ---- Strecken wie Windows 3.1 (R_GDI GDI.Stretch.*, gemessen in WfW
   3.11, 1.900 Zuordnungen): Zielpunkt d (0..D-1) nimmt Quellpunkt
   floor((d S + e) / D). Farbig -> farbig: Strecken e = S/2 - 1 (+1
   senkrecht), Stauchen e = S - D/2 (-1 senkrecht) = letzter Quellpunkt
   der Gruppe. Einfarbig beteiligt: Strecken e = D mod S (senkrecht
   (S-1)/2), Stauchen erster Quellpunkt der Gruppe, e = D - 1 - f mit
   f = S mod D (senkrecht (D-1)/2). D = S + 1: e = S - 1, D = S - 1:
   e = 0. Gespiegelt immer die farbige Regel ohne Sonderfaelle, Quelle
   von rechts. */
static short sm_e(short S, short D, BYTE mono, BYTE v, BYTE mir)
{
    if (D == S)
        return 0;
    if (!mir) {
        if (D == S + 1)
            return S - 1;
        if (D == S - 1)
            return 0;
    }
    if (mir || !mono)
        return D > S ? S / 2 - 1 + v : S - D / 2 - v;
    if (D > S)
        return v ? (S - 1) / 2 : D % S;
    return D - 1 - (v ? (D - 1) / 2 : S % D);
}
static short sm_at(short d, short S, short D, short e)
{
    long t = ((long)d * S + e) / D;
    return t < 0 ? 0 : t >= S ? S - 1 : (short)t;
}
/* Gruppe g0..g1 der Quellpunkte fuer Zielpunkt d (Strecken: ein Punkt);
   Zusammenfassen: farbig bis zum gewaehlten (letzten), einfarbig ab dem
   gewaehlten (ersten) Punkt der Gruppe */
static short sm_grp(short d, short S, short D, short e, BYTE mir, BYTE mono,
                    short FAR *g0, short FAR *g1)
{
    short a = sm_at(d, S, D, e), b;
    *g0 = *g1 = a;
    if (D < S) {
        if (mir || !mono) {
            b = d ? sm_at(d - 1, S, D, e) + 1 : 0;
            *g0 = b > a ? a : b;
        } else {
            b = d + 1 < D ? sm_at(d + 1, S, D, e) - 1 : S - 1;
            *g1 = b < a ? a : b;
        }
    }
    if (mir) {
        b = S - 1 - *g1;
        *g1 = S - 1 - *g0;
        *g0 = b;
        a = S - 1 - a;
    }
    return a;                           /* gewaehlter Punkt              */
}
/* Windows nummeriert 16 Farben 7 = 808080, 8 = C0C0C0 (bei uns
   umgekehrt) - fuer UND/ODER der Bits tauschen */
static PIX sw78(PIX v)
{
    return v == 7 ? 8 : v == 8 ? 7 : v;
}

/* BitBlt mit der CPU: Ziel c und, liegt sie auch auf dem Schirm, die Quelle
   in den Schatten holen */
static void blt_cpu(const RECT FAR *c, short sx, short sy, short w, short h, short useS, short useD)
{
    short l = c->left, t = c->top, r = c->right, b = c->bottom;
    if (!acq_on)
        return;
    if (useS && fsscr) {
        if (!tscr) {
            l = sx; t = sy; r = sx + w; b = sy + h;
        } else {
            if (sx < l) l = sx;
            if (sy < t) t = sy;
            if (sx + w > r) r = sx + w;
            if (sy + h > b) b = sy + h;
        }
        cpu_on(l, t, r, b, 1);
    } else if (tscr)
        cpu_on(l, t, r, b, (BYTE)(useD != 0));
}
/* Quellpunkt lesen und ins Zielformat bringen (Quelle per tgt gewaehlt) */
static PIX sm_conv(short rx, short ry, BYTE smono, BYTE dmono, PIX sbk,
                   PIX dtx, PIX dbk, short x, short y)
{
    PIX v = (rx < 0 || ry < 0 || rx >= tw || ry >= th) ? 0 : getpx(rx, ry);
    if (smono && !dmono)
        v = v ? dbk : dtx;
    else if (!smono && dmono && pdith)
        v = pdot(px_rgb(v), x, y) ? PWHITE : 0;
    else if (!smono && dmono)
        v = v == sbk ? PWHITE : 0;
    else if (!smono && fsnp != NPC && (fsnp >= 16 || NPC >= 16))
        v = px_conv(v, fsnp, NPC);      /* Bitmap aus anderem Modus */
    return v;
}

#pragma code_seg("acq_TEXT")
/* ---- Strecken zeilenweise (6.9): Quellversatz je Zielpunkt einmal in
   rbs, dann je Zeile rbs/Quelle -> rbd (dasselbe Segment) und am Stueck
   zur Karte bzw. in die Bitmap; gleiche Zeilen kopiert die Karte selbst.
   Vorher rechnete blt_i jeden Punkt einzeln (sm_grp mit zwei langen
   Divisionen, sm_conv, getpx) */
static void st_row8(BYTE FAR *s, WORD map, WORD d, short n);
#pragma aux st_row8 = "push ds" "push bp" "mov ds,rbx_sel" "mov bp,ax" \
    "l1: mov bx,[di]" "add di,2" "mov al,es:[bx+si]" "mov ds:[bp],al" "inc bp" "loop l1" \
    "pop bp" "pop ds" parm [es si] [di] [ax] [cx] modify exact [ax bx cx di];
static void st_row16(BYTE FAR *s, WORD map, WORD d, short n);
#pragma aux st_row16 = "push ds" "push bp" "mov ds,rbx_sel" "mov bp,ax" \
    "l1: mov bx,[di]" "add di,2" "mov ax,es:[bx+si]" "mov ds:[bp],ax" "add bp,2" "loop l1" \
    "pop bp" "pop ds" parm [es si] [di] [ax] [cx] modify exact [ax bx cx di];
static void st_row32(BYTE FAR *s, WORD map, WORD d, short n);
#pragma aux st_row32 = "push ds" "push bp" "mov ds,rbx_sel" "mov bp,ax" \
    "l1: mov bx,[di]" "add di,2" "mov ax,es:[bx+si]" "mov ds:[bp],ax" \
    "mov ax,es:[bx+si+2]" "mov ds:[bp+2],ax" "add bp,4" "loop l1" \
    "pop bp" "pop ds" parm [es si] [di] [ax] [cx] modify exact [ax bx cx di];

/* Ausschnitt c des Ziels bei X, Y (W x H) aus der Quelle SX, SY (SW x SH);
   e, m: sm_e und gespiegelt je Achse. n: Verknuepfung (12 = kopieren).
   0 = nicht moeglich, dann rechnet blt_i weiter */
static int blt_str(const RECT FAR *c, short X, short Y, short W, short H,
                   short SX, short SY, short SW, short SH, short ex, short ey,
                   BYTE mx, BYTE my, BYTE n, PIX dtx, PIX dbk)
{
    WORD FAR *map = (WORD FAR *)rbs;
    BYTE FAR *o = (BYTE FAR *)rbd, FAR *q;
    short w = c->right - c->left, yy, i, k, py, last = -1, g0, g1;
    WORD sb;
    BYTE card = ACQ, fl = n == 12 ? 0 : DDL_ROP(n);
    if (tnp < 8 || tnp != NPC || (fsnp != tnp && fsnp != 1) || fsscr || w > SCR_W ||
        SX < 0 || SY < 0 || SX + SW > fsw || SY + SH > fsh)
        return 0;
    if (n != 12 && (!card || !ROP_CARD || !n || (n & 1)))
        return 0;
    {                                   /* wie sm_grp, ohne Division      */
        long t = (long)(c->left - X) * SW + ex;
        short a = (short)(t / W), r = (short)(t % W), sq = SW / W, sr = SW % W, v;
        if (r < 0) { r += W; a--; }
        for (i = 0; i < w; i++) {
            v = a < 0 ? 0 : a >= SW ? SW - 1 : a;
            if (mx)
                v = SW - 1 - v;
            map[i] = fsnp == 1 ? (WORD)(SX + v) : (WORD)v * bpx;
            a += sq;
            if ((WORD)(r += sr) >= (WORD)W) { r -= W; a++; }
        }
    }
    sb = fsnp == 1 ? 0 : (WORD)SX * bpx;
    if (card)
        card_on(c->left, c->top, c->right, c->bottom);
    else
        blt_cpu(c, SX, SY, SW, SH, 1, 0);
    for (yy = c->top; yy < c->bottom; yy++) {
        py = sm_grp(yy - Y, SH, H, ey, my, 0, &g0, &g1);
        if (py != last) {
            q = srow8(SY + py) + sb;
            if (fsnp == 1) {
                for (i = 0; i < w; i++) {
                    WORD b = map[i];
                    PIX v = q[b >> 3] & (BYTE)(0x80 >> (b & 7)) ? dbk : dtx;
                    if (tnp == 8) o[i] = (BYTE)v;
                    else DPUT(tnp, o, i, v);
                }
            } else if (tnp == 8)
                st_row8(q, OFFOF(map), OFFOF(o), w);
            else if (tnp == 16)
                st_row16(q, OFFOF(map), OFFOF(o), w);
            else
                st_row32(q, OFFOF(map), OFFOF(o), w);
        } else if (card && !fl && (acc_caps & DDIC_ROP)) {
            acq_copy(c->left, yy - 1, c->left, yy, w, 1, 0);
            continue;
        }
        last = py;
        if (!card) {
            fmemcpy(row8(yy) + (WORD)c->left * bpx, o, (WORD)w * bpx);
            continue;
        }
        for (i = 0; i < w; i += k) {
            BYTE *b;
            k = w - i < ACQ_STR / bpx ? w - i : ACQ_STR / bpx;
            b = acq_bits(c->left + i, yy, k, 1, ((WORD)k * bpx + 3) & ~3u);
            ((struct ddi_lcolor *)b - 1)->fl = fl;
            fmemcpy((BYTE FAR *)b, o + (WORD)i * bpx, (WORD)k * bpx);
        }
    }
    if (card) {
        ax0 = c->left; ay0 = c->top; ax1 = c->right; ay1 = c->bottom;
    } else
        cpu_off();
    return 1;
}
#pragma code_seg("GDI2_TEXT")
/* Zeile einer Bitmap mit 8, 16 oder 32 Bit je Punkt in ein Schwarzweissbild:
   Punkte in der Farbe key -> 1, alle anderen -> 0 */
static void mono_row(short yy, short x0, short x1, short sx, short sy, PIX key)
{
    BYTE FAR *d = TBR(0, yy) + (x0 >> 3);
    const BYTE FAR *q = srow8(sy);
    BYTE m, v, w = (BYTE)(fsnp >> 3);   /* Byte je Punkt */
    short n = x1 - x0;
    q += (WORD)sx * w;
    m = (BYTE)(0x80 >> (x0 & 7));
    while (n > 0) {
        BYTE a = 0;                     /* Bits dieses Zielbytes         */
        if (w == 1 && m == 0x80 && n >= 8) {
            *d++ = mono8(q, (BYTE)key);
            q += 8;
            n -= 8;
            continue;
        }
        v = 0;
        for (; m && n > 0; m >>= 1, n--) {
            a |= m;
            if (w == 1) {
                if (*q == (BYTE)key) v |= m;
            } else if (w == 2) {
                if (*(const WORD FAR *)q == (WORD)key) v |= m;
            } else if (*(const DWORD FAR *)q == (DWORD)key)
                v |= m;
            q += w;
        }
        *d = (BYTE)((*d & ~a) | v);
        d++;
        m = 0x80;
    }
}

static BOOL blt(HDC hd, short x, short y, short w, short h,
                HDC hs, short sx, short sy, short sw, short sh, DWORD rop)
{
    struct dcs FAR *d = dptr(hd), FAR *s = hs ? dptr(hs) : 0;
    BOOL r;
    if (!dsn || !s || !s->mem || s == d)
        return blt_i(hd, x, y, w, h, hs, sx, sy, sw, sh, rop);
    {                                   /* Quelle: Bits -> Bitmap, nur   */
        short y0 = LY(s, sy), y1 = LY(s, sy + sh);      /* diese Zeilen  */
        ds_src(s->bmo, (y0 < y1 ? y0 : y1) - 1, (y0 < y1 ? y1 : y0) + 1);
    }
    blt_src = s;
    r = blt_i(hd, x, y, w, h, hs, sx, sy, sw, sh, rop);
    blt_src = 0;
    return r;
}
static BOOL blt_i(HDC hd, short x, short y, short w, short h,
                  HDC hs, short sx, short sy, short sw, short sh, DWORD rop)
{
    struct dcs FAR *d = dptr(hd), FAR *s = hs ? dptr(hs) : 0;
    struct gobj FAR *br;
    BYTE r3 = (BYTE)(rop >> 16), useS, useD, smono, dmono;
    BYTE wn, hn, mx = 0, my = 0, comb = 0, mono, w78, nu;
    PIX P, sbk, dtx, dbk;
    short X, Y, W, H, SX, SY, SW, SH, k, yy, i, ex = 0, ey = 0;
    if (!d)
        return 0;
    useS = (BYTE)(((r3 >> 2) ^ r3) & 0x33);
    useD = (BYTE)(((r3 >> 1) ^ r3) & 0x55);
    if (useS && !s)
        return 0;
    X = LX(d, x); Y = LY(d, y);
    if (d->mm == 1) {
        W = w; H = h;
    } else {
        W = LX(d, x + w) - X; H = LY(d, y + h) - Y;
    }
    wn = W < 0; hn = H < 0;
    if (W < 0) { X += W; W = -W; }
    if (H < 0) { Y += H; H = -H; }
    if (!W || !H)
        return 1;
    if (rop == 0x00F00021UL) {          /* PATCOPY: Pinsel (gerastert)  */
        br = optr(d->brush);
        if (br && br->style != 1) {
            gfill(d, X, Y, X + W, Y + H, br);
            return 1;
        }
    }
    if (!useS) {                        /* Musterpinsel mit dem Ziel     */
        br = optr(d->brush);
        if (BR_PAT(br)) {
            patfill(d, X, Y, X + W, Y + H, br, r3);
            return 1;
        }
        /* Vollpinsel gerastert wie bei PATCOPY (R_GDI PatBlt: PATINVERT,
           DPa, DPo, DPna mit GRAY_BRUSH) */
        if (br && br->style != 1 && !(br->color >> 24)) {
            DS_ROWS(Y, Y + H);
            tgt(d);
            if (((tnp == 4 && !hc && !b8) || tnp == 1) && wd_pat(br->color, tnp == 1)) {
                pat_core(d, X, Y, X + W, Y + H, r3, d->ox + d->bx, d->oy + d->by);
                return 1;
            }
        }
    }
    if (s) {
        SX = LX(s, sx); SY = LY(s, sy);
        if (s->mm == 1) {
            SW = sw; SH = sh;
        } else {
            SW = LX(s, sx + sw) - SX; SH = LY(s, sy + sh) - SY;
        }
        /* gespiegelt (Vorzeichen von Ziel und Quelle verschieden): Windows
           3.1 deckt x + w + 1 .. x (R_GDI StretchBlt, GDI.Stretch.M) */
        mx = (BYTE)(wn != (SW < 0));
        my = (BYTE)(hn != (SH < 0));
        if (mx) { if (wn) X++; else SX++; }
        if (my) { if (hn) Y++; else SY++; }
        if (SW < 0) { SX += SW; SW = -SW; }
        if (SH < 0) { SY += SH; SH = -SH; }
        if (!SW || !SH)
            return 1;
        tgt(s);
        smono = tnp == 1;
        sbk = rp(s->bcol);
        for (k = 0; k < 4; k++)
            fsb[k] = tb[k];
        fsp = tpitch; fsw = tw; fsh = th; fsnp = tnp; fsscr = tscr;
    } else {
        SX = SY = 0; SW = W; SH = H; smono = 0; sbk = 0;
    }
    br = optr(d->brush);
    P = br && br->style != 1 ? rpd(d, br->color) : PWHITE;
    dtx = rpd(d, d->tcol); dbk = rp(d->bcol);
    DS_ROWS(Y, Y + H);
    tgt(d);
    dmono = tnp == 1;
    if (tnp == 8) {                     /* Weiss = alle Bits (UND-Masken) */
        if (dtx == 15) dtx = 255;
        if (dbk == 15) dbk = 255;
    }
    if (dmono)
        P = pmono(P) ? PWHITE : 0;
    /* Quelle und Vollpinsel: Pinsel gerastert wie Windows (R_GDI
       BitBlt.ROPs: MERGECOPY, PATPAINT, B8074Ah mit GRAY_BRUSH) */
    blt_pd = 0;
    if (useS && (((r3 >> 4) ^ r3) & 0x0F) && br && br->style != 1 && !BR_PAT(br)
        && !(br->color >> 24) && ((tnp == 4 && !hc && !b8) || tnp == 1)
        && wd_pat(br->color, tnp == 1)) {
        pat_prep(d->ox + d->bx);
        blt_pd = 1;
        blt_poy = d->oy + d->by;
        DS_KEEP();
        tgt(d);
    }
    /* Bild auf die Druckerseite (SRCCOPY aus Farbe): gerastert nach
       Helligkeit statt Hintergrundfarbe -> weiss, Rest schwarz */
    pdith = dmono && useS && !smono && r3 == 0xCC && d->mem && prn_isbm(d->bmo);
    /* 16 Farben: Windows rechnet die Rasteroperation auf den Ebenenbits,
       in denen 808080 = 0111 und C0C0C0 = 1000 ist (bei uns 7/8
       umgekehrt, DDK-DTA ROP3-Test, R_GDI GDI.Rop3.Grau). Mit nur einem
       Operanden ausser Schwarz/Weiss ist das gleich; sonst je Punkt mit
       Tausch (allgemeiner Weg) */
    w78 = (BYTE)(tnp == 4 && !hc && !b8);
    nu = 0;
    if (w78) {
        if (useD) nu++;
        if (useS && !(fsnp == 1 && (dtx == 0 || dtx == 15) && (dbk == 0 || dbk == 15)))
            nu++;
        if ((((r3 >> 4) ^ r3) & 0x0F) && (blt_pd || (P != 0 && P != 15)))
            nu++;
    }
    /* schneller Weg: ohne Streckung, Quelle ganz innen, Formate passen */
    if (nu < 2 && SW == W && SH == H && !mx && !my &&
        (!useS || (SX >= 0 && SY >= 0 && SX + W <= fsw && SY + H <= fsh &&
                   (fsnp == tnp || (fsnp == 1 && tnp != 1))))) {
        nmint = 0;
        for (k = 0; k < 8; k++)
            if (r3 & (1 << k))
                mint[nmint++] = (BYTE)k;
        if (r3 == 0xCC && useS && fsnp == 4 && tnp == 4 && tscr && gdir && !fsscr && !hc && !b8) {
            for (k = 0; k < d->c.n; k++) {  /* Bitmap -> Karte, 16 Farben */
                RECT c = d->c.r[k], q;
                q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
                rect_and(&c, &q);
                if (c.left >= c.right || c.top >= c.bottom)
                    continue;
                blt_card(c.left, c.top, c.right, c.bottom, SX + (c.left - X), SY + (c.top - Y));
                gdi_dirty(c.left, c.top, c.right, c.bottom);
            }
            return 1;
        }
        /* Bildschirm -> Bildschirm mit SRCCOPY (6.6 Stufe 2): ueber
           gdi_move (Latches), in der richtigen Reihenfolge bei
           Ueberlappung. Mehrere Clip-Rechtecke nur, wenn Quelle und Ziel
           getrennt liegen - sonst laese ein spaeteres Rechteck, was ein
           frueheres schon ueberschrieben hat */
        if (r3 == 0xCC && fsscr && tscr && (gdir || b8) &&
            (d->c.n == 1 || SX + W <= X || X + W <= SX || SY + H <= Y || Y + H <= SY)) {
            for (k = 0; k < d->c.n; k++) {
                RECT c = d->c.r[k], q;
                q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
                rect_and(&c, &q);
                if (c.left >= c.right || c.top >= c.bottom)
                    continue;
                if (!gdi_move(c.left + SX - X, c.top + SY - Y, c.right + SX - X,
                              c.bottom + SY - Y, X - SX, Y - SY)) {
                    for (yy = c.top; yy < c.bottom; yy++)
                        fast_row(r3, useS, yy, c.left, c.right, SX + (c.left - X),
                                 SY + (yy - Y), P, dtx, dbk);
                    gdi_dirty(c.left, c.top, c.right, c.bottom);
                }
            }
            return 1;
        }
        for (k = 0; k < d->c.n; k++) {
            RECT c = d->c.r[k], q;
            q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
            rect_and(&c, &q);
            if (c.left >= c.right || c.top >= c.bottom)
                continue;
            if (ACQ && r3 == 0xCC && !fsscr && fsnp == tnp) {   /* gleich hin */
                card_on(c.left, c.top, c.right, c.bottom);
                if (!acq_img(c.left, c.top, c.right - c.left, c.bottom - c.top,
                             SY + (c.top - Y), (SX + (c.left - X)) * bpx))
                  for (yy = c.top; yy < c.bottom; yy++)
                    card_row(c.left, yy, srow8(SY + (yy - Y)) + (SX + (c.left - X)) * bpx,
                             (c.right - c.left) * bpx);
                ax0 = c.left; ay0 = c.top; ax1 = c.right; ay1 = c.bottom;
                gdi_dirty(c.left, c.top, c.right, c.bottom);
                continue;
            }
            if (r3 == 0xCC && fsscr && !tscr && fsnp == tnp && tnp >= 8 &&
                blt_read(&c, SX + (c.left - X), SY + (c.top - Y))) {
                gdi_dirty(c.left, c.top, c.right, c.bottom);
                continue;
            }
            if (ACQ && (!useS ? rop_rect(c.left, c.top, c.right, c.bottom, P, ROP_P(r3)) :
                        (r3 & 15) == r3 >> 4 && (!fsscr || d->c.n == 1 || SX + W <= X ||
                                                 X + W <= SX || SY + H <= Y || Y + H <= SY) &&
                        blt_rop(&c, SX + (c.left - X), SY + (c.top - Y), (BYTE)(r3 & 15), dtx, dbk))) {
                gdi_dirty(c.left, c.top, c.right, c.bottom);
                continue;
            }
            blt_cpu(&c, SX + (c.left - X), SY + (c.top - Y), c.right - c.left, c.bottom - c.top, useS, useD);
            if (tnp != 8 || !useS || !fast8(r3, c.top, c.bottom, c.left, c.right,
                                            SX + (c.left - X), SY + (c.top - Y), dtx, dbk))
                for (yy = c.top; yy < c.bottom; yy++)
                    fast_row(r3, useS, yy, c.left, c.right, SX + (c.left - X),
                             SY + (yy - Y), P, dtx, dbk);
            cpu_off();
            gdi_dirty(c.left, c.top, c.right, c.bottom);
        }
        return 1;
    }
    /* Farbbild -> Schwarzweissbild mit SRCCOPY (Maske, Hintergrundfarbe
       des Quell-DC -> 1): zeilenweise statt Punkt fuer Punkt - Word 6
       rechnet so beim Start die Maske seines Startbilds aus (B24) */
    if (r3 == 0xCC && useS && dmono && !pdith && !fsscr && !tscr &&
        fsnp >= 8 && SW == W && SH == H && !mx && !my &&
        SX >= 0 && SY >= 0 && SX + W <= fsw && SY + H <= fsh) {
        for (k = 0; k < d->c.n; k++) {
            RECT c = d->c.r[k], q;
            q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
            rect_and(&c, &q);
            if (c.left >= c.right || c.top >= c.bottom)
                continue;
            for (yy = c.top; yy < c.bottom; yy++)
                mono_row(yy, c.left, c.right, SX + (c.left - X), SY + (yy - Y), sbk);
            gdi_dirty(c.left, c.top, c.right, c.bottom);
        }
        return 1;
    }
    /* 16 Farben, zwei echte Operanden, sonst wie oben: byteweise ueber
       alle Ebenen (fast_row78) statt Punkt fuer Punkt */
    if (nu >= 2 && SW == W && SH == H && !mx && !my && rb_sel && tnp == 4 &&
        (!useS || (SX >= 0 && SY >= 0 && SX + W <= fsw && SY + H <= fsh &&
                   (fsnp == 4 || fsnp == 1)))) {
        for (k = 0; k < d->c.n; k++) {
            RECT c = d->c.r[k], q;
            q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
            rect_and(&c, &q);
            if (c.left >= c.right || c.top >= c.bottom || c.right - c.left > 84 * 8 - 16)
                break;
        }
        if (k == d->c.n) {
            nmint = 0;                  /* ropb: gesetzte Minterme       */
            for (k = 0; k < 8; k++)
                if (r3 & (1 << k))
                    mint[nmint++] = (BYTE)k;
            for (k = 0; k < d->c.n; k++) {
                RECT c = d->c.r[k], q;
                q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
                rect_and(&c, &q);
                if (c.left >= c.right || c.top >= c.bottom)
                    continue;
                for (yy = c.top; yy < c.bottom; yy++)
                    fast_row78(r3, useS, yy, c.left, c.right, SX + (c.left - X), SY + (yy - Y),
                               P, dtx, dbk);
                gdi_dirty(c.left, c.top, c.right, c.bottom);
            }
            return 1;
        }
    }
    /* Strecken/Stauchen wie Windows 3.1 (R_GDI GDI.Stretch.*): Quellpunkt
       je Zielpunkt aus sm_e; BLACKONWHITE/WHITEONBLACK fassen beim
       Stauchen die Gruppe mit UND bzw. ODER zusammen */
    /* gespiegelt (auch nur eine Achse): beide Achsen nach der farbigen
       Regel ohne Sonderfaelle (R_GDI StretchBlt.m) */
    nmint = 0;                          /* ropb (vorher von der letzten Kopie) */
    for (k = 0; k < 8; k++)
        if (r3 & (1 << k))
            mint[nmint++] = (BYTE)k;
    mono = (BYTE)((smono || dmono) && !mx && !my);
    if (s) {
        WORD md = GetStretchBltMode(hd);
        ex = sm_e(SW, W, mono, 0, (BYTE)(mx | my));
        ey = sm_e(SH, H, mono, 1, (BYTE)(mx | my));
        if ((md == 1 || md == 2) && (W < SW || H < SH))
            comb = (BYTE)(md | (tnp == 4 && !hc && !b8 ? 4 : 0));
    }
    for (k = 0; k < d->c.n; k++) {
        RECT c = d->c.r[k], q;
        q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
        rect_and(&c, &q);
        if (c.left >= c.right || c.top >= c.bottom)
            continue;
        if (useS && !comb && (r3 & 15) == r3 >> 4 && d->bmo != s->bmo &&
            blt_str(&c, X, Y, W, H, SX, SY, SW, SH, ex, ey, mx, my, (BYTE)(r3 & 15), dtx, dbk)) {
            gdi_dirty(c.left, c.top, c.right, c.bottom);
            continue;
        }
        blt_cpu(&c, SX, SY, SW, SH, useS, useD);
        for (yy = c.top; yy < c.bottom; yy++) {
          short cx0;
          /* Puffer fassen SCR_W Punkte: breitere Zeilen (Druckerseite,
             2380 Punkte) stueckweise - vorher wurde dort abgeschnitten */
          for (cx0 = c.left; cx0 < c.right; cx0 += SCR_W) {
            short n = c.right - cx0 > SCR_W ? SCR_W : c.right - cx0;
            if (useS) {
                short gy0, gy1, gx0, gx1, ry, rx, py, px;
                py = sm_grp(yy - Y, SH, H, ey, my, mono, &gy0, &gy1);
                tgt(s);
                for (i = 0; i < n; i++) {
                    PIX v;
                    px = sm_grp(cx0 + i - X, SW, W, ex, mx, mono, &gx0, &gx1);
                    if (!comb) {                /* COLORONCOLOR, Strecken */
                        v = sm_conv(SX + px, SY + py, smono, dmono, sbk, dtx, dbk, cx0 + i, yy);
                    } else {                    /* Stauchen: UND/ODER    */
                        v = sm_conv(SX + gx0, SY + gy0, smono, dmono, sbk, dtx, dbk, cx0 + i, yy);
                        if (comb & 4) v = sw78(v);
                        for (ry = gy0; ry <= gy1; ry++)
                            for (rx = gx0; rx <= gx1; rx++) {
                                PIX u = sm_conv(SX + rx, SY + ry, smono, dmono, sbk, dtx, dbk, cx0 + i, yy);
                                if (comb & 4) u = sw78(u);
                                v = (comb & 1) ? v & u : v | u;
                            }
                        if (comb & 4) v = sw78(v);
                    }
                    rbs[i] = v;
                }
                DS_KEEP();
                tgt(d);
            }
            if (useD)
                rowget(cx0, yy, n, rbd);
            for (i = 0; i < n; i++) {
                PIX S = useS ? rbs[i] : 0, D = useD ? rbd[i] : 0, rv = 0;
                BYTE b;
                if (r3 == 0xCC) { rbd[i] = S; continue; }       /* SRCCOPY */
                if (blt_pd) {           /* gerasterter Pinsel je Punkt   */
                    BYTE pm = (BYTE)(0x80 >> ((cx0 + i) & 7)), pr = (BYTE)((yy - blt_poy) & 7);
                    P = 0;
                    for (b = 0; b < tnp && b < 4; b++)
                        if (pbv[b][pr] & pm)
                            P |= (PIX)1 << b;
                    if (tnp == 1 && P) P = PWHITE;
                }
                if (r3 == 0xF0) { rbd[i] = P; continue; }       /* PATCOPY */
                if (nu > 1) {           /* Bits wie Windows (s. o.)      */
                    S = sw78(S); D = sw78(D);
                    for (b = 0; b < 4; b++) {
                        BYTE ix = (BYTE)((((sw78(P) >> b) & 1) << 2) | (((S >> b) & 1) << 1) | ((D >> b) & 1));
                        rv |= (PIX)(((r3 >> ix) & 1) << b);
                    }
                    rbd[i] = sw78(rv);
                    continue;
                }
                if (tnp == 8) {         /* Umkehren ueber die Gegenfarbe */
                    if (r3 == 0x33) { rbd[i] = inv8[(BYTE)S]; continue; }
                    if (r3 == 0x55) { rbd[i] = inv8[(BYTE)D]; continue; }
                    if (r3 == 0x0F) { rbd[i] = inv8[(BYTE)P]; continue; }
                    if (r3 == 0xFF) { rbd[i] = 15; continue; }
                }
                if (tnp >= 16)          /* Direktfarbe: bitweise in einem */
                    rv = ropb(r3, P, S, D) & (tnp == 32 ? 0xFFFFFFUL : 0xFFFFUL);
                else
                for (b = 0; b < (tnp == 8 ? 8 : 4); b++) {
                    BYTE ix = (BYTE)((((P >> b) & 1) << 2) | (((S >> b) & 1) << 1) | ((D >> b) & 1));
                    rv |= (PIX)(((r3 >> ix) & 1) << b);
                }
                rbd[i] = rv;
            }
            rowput(cx0, yy, n, rbd);
          }
        }
        cpu_off();
        gdi_dirty(c.left, c.top, c.right, c.bottom);
    }
    return 1;
}
/* n Byte ab q um sh Bit nach links ausrichten (liest q[0..n]) */
#pragma aux ic_sh = "push ds" "mov ds,dx" "mov ah,[si]" "inc si" \
    "mov al,[si]" "inc si" "mov dx,ax" "shl dx,cl" "mov es:[di],dh" \
    "inc di" "mov ah,al" "dec bh" 0x75 0xEF "pop ds" \
    parm [dx si] [es di] [bh] [cl] modify [ax dx si di bh];
void ic_sh(const BYTE FAR *q, BYTE FAR *o, BYTE n, BYTE sh);

/* Quellzeile ab Bitstelle pos ausrichten: o[i] = 8 Bit ab pos + 8 i */
static void ic_align(const BYTE FAR *row, WORD pitch, short pos, BYTE FAR *o, short nb)
{
    short j = pos >> 3, sh = pos & 7, i;
    if (j >= 0 && j + nb <= (short)pitch) { /* ganz innen: ohne Pruefungen */
        const BYTE FAR *q = row + j;
        if (!sh) {
            for (i = 0; i < nb; i++)
                o[i] = q[i];
            return;
        }
        i = nb - 1;
        if (i)
            ic_sh(q, o, (BYTE)i, (BYTE)sh);
        o[i] = (BYTE)((q[i] << sh) | (j + nb < (short)pitch ? q[i + 1] >> (8 - sh) : 0));
        return;
    }
    {                                   /* Rand: gepolstert, dann wie innen */
        BYTE t[16];
        for (i = 0; i <= nb; i++, j++)
            t[i] = (j >= 0 && j < (short)pitch) ? row[j] : 0;
        if (!sh) {
            for (i = 0; i < nb; i++)
                o[i] = t[i];
            return;
        }
        ic_sh((const BYTE FAR *)t, o, (BYTE)nb, (BYTE)sh);
    }
}

/* Zwischenspeicher fuer ausgerichtete Symbole: je Eintrag Maske und vier
   Farbebenen, ausgerichtet auf das Bytegitter des Ziels (Versatz s = x & 7).
   Beim Neuzeichnen nach dem Schliessen eines Programms kommen dieselben
   Symbole an dieselben Stellen - vorher war das Ausrichten der groesste
   Posten. Gilt, bis irgendeine Bitmap beschrieben wird (bmgen). Unter
   6 MB nur 8 statt 24 Eintraege (15 statt 46 KB, docs/OPTIMIERUNG.md A5) -
   dort zaehlt jede Seite, die nicht ausgelagert werden muss. */
#define NICC 24
#define NICC_KLEIN 8
#define ICC_SZ (5 * IC_ROWS * 12)
#define ICC_DAT 256
struct icch { WORD a, c, gen; BYTE s, ok; };
static WORD icc_sel;
static BYTE icc_next, icc_fail, icc_n;
DWORD API GetFreeMemInfo(void);         /* k16x.c: HIWORD alle Seiten    */
static BYTE FAR *icc_get(struct bmp FAR *a, struct bmp FAR *c, short s)
{
    struct icch FAR *h;
    BYTE FAR *base;
    short k, sy, p, nbf = ((a->w + 7) >> 3) + 1;
    if (a->h > IC_ROWS || nbf > 12 || icc_fail)
        return 0;
    if (!icc_sel) {
        icc_n = HIWORD(GetFreeMemInfo()) < 1536 ? NICC_KLEIN : NICC;
        icc_sel = seg_new(ICC_DAT + icc_n * ICC_SZ);
        if (!icc_sel) {
            icc_fail = 1;
            return 0;
        }
        fmemset(MKFP(icc_sel, 0), 0, ICC_DAT);
    }
    h = (struct icch FAR *)MKFP(icc_sel, 0);
    for (k = 0; k < icc_n; k++)
        if (h[k].ok && h[k].a == a->sel && h[k].c == c->sel && h[k].gen == bmgen && h[k].s == (BYTE)s)
            return (BYTE FAR *)MKFP(icc_sel, ICC_DAT + k * ICC_SZ);
    k = icc_next;
    icc_next = (BYTE)((icc_next + 1) % icc_n);
    base = (BYTE FAR *)MKFP(icc_sel, ICC_DAT + k * ICC_SZ);
    for (sy = 0; sy < (short)a->h; sy++) {
        ic_align((const BYTE FAR *)MKFP(a->sel, sy * a->pitch), a->pitch, -s,
                 base + sy * 12, nbf);
        for (p = 0; p < 4; p++)
            ic_align((const BYTE FAR *)(bpl(c, p) + sy * c->pitch),
                     c->pitch, -s, base + ((p + 1) * IC_ROWS + sy) * 12, nbf);
    }
    h[k].a = a->sel; h[k].c = c->sel; h[k].gen = bmgen; h[k].s = (BYTE)s; h[k].ok = 1;
    return base;
}

#pragma code_seg("acq_TEXT")
/* DrawIcon, wenn die Karte selbst zeichnet: nur die deckenden Stuecke als
   Bitmaps an die 2D-Einheit. Der Weg ueber zwei BitBlt las den Untergrund
   von der Karte und holte fuer das Arbeitsblatt je Zeile eine frische
   Seite - auf dem 486DX-33 in True Color 6 bis 18 ms je Symbol, im
   Programm-Manager sah man sie einzeln erscheinen (25.12.2026).
   -> 0: umkehrende Punkte, zu gross oder zu viele Stuecke, wie bisher */
#define IK_MAX  64                      /* Punkte je Seite                */
#define IK_RUN  8                       /* Stuecke je Zeile               */
static BYTE __far ik_n[IK_MAX];                         /* Stuecke        */
static BYTE __far ik_x[IK_MAX][IK_RUN * 2];             /* von, bis       */
static void ik_put(short x, short y, short w, short h, const BYTE FAR *s, WORD pitch)
{
    WORD n = (WORD)w * bpx, st = (n + 3) & ~3u;
    while (h > 0) {
        short k = ACQ_STR / st;
        BYTE *q;
        if (k > h)
            k = h;
        q = acq_bits(x, y, w, k, st);
        h -= k;
        y += k;
        for (; k; k--, q += st, s += pitch)
            fmemcpy((BYTE FAR *)q, s, n);
    }
}
static int icon_card(struct dcs FAR *d, struct bmp FAR *a, struct bmp FAR *c, short X, short Y)
{
    const BYTE FAR *cb = bpl(c, 0);
    short W = a->w, H = a->h, x, y, k, i;
    WORD cp = c->pitch;
    if (W > IK_MAX || H > IK_MAX || ISBAND(c) || ISBAND(a))
        return 0;
    for (y = 0; y < H; y++) {           /* Maske 0 = deckend              */
        const BYTE FAR *m = (const BYTE FAR *)MKFP(a->sel, y * a->pitch);
        const BYTE FAR *z = cb + (WORD)y * cp;
        BYTE FAR *e = ik_x[y];
        BYTE n = 0, b = 0, in = 0;
        for (x = 0; x < W; ) {
            if (!(x & 7)) {
                b = m[x >> 3];
                if (x + 8 <= W && b == (in ? 0 : 0xFF)) {
                    x += 8;
                    continue;
                }
            }
            if (!(b & (0x80 >> (x & 7))) != in) {       /* Wechsel        */
                if (!in && n == IK_RUN)
                    return 0;
                if (!in)
                    e[n * 2] = (BYTE)x;
                else
                    e[n++ * 2 + 1] = (BYTE)x;
                in = (BYTE)!in;
            }
            x++;
        }
        if (in)
            e[n++ * 2 + 1] = (BYTE)W;
        ik_n[y] = n;
        for (i = 0, x = 0; i <= n; i++) {       /* durchsichtig: Farbe 0  */
            short q = i < n ? e[i * 2] : W;
            for (; x < q; x++)
                if (TC ? ((const DWORD FAR *)z)[x] & 0xFFFFFFUL :
                    hc ? ((const WORD FAR *)z)[x] : z[x])
                    return 0;
            if (i < n)
                x = e[i * 2 + 1];
        }
    }
    for (k = 0; k < d->c.n; k++) {
        RECT q;
        q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
        rect_and(&q, &d->c.r[k]);
        if (q.left >= q.right || q.top >= q.bottom)
            continue;
        card_on(q.left, q.top, q.right, q.bottom);
        for (y = q.top - Y; y < q.bottom - Y; y = x) {
            const BYTE FAR *z = cb + (WORD)y * cp;
            /* gleiche Zeilen darunter in einem Auftrag */
            for (x = y + 1; x < q.bottom - Y && ik_n[x] == ik_n[y]; x++) {
                for (i = 0; i < ik_n[y] * 2 && ik_x[x][i] == ik_x[y][i]; i++)
                    ;
                if (i < ik_n[y] * 2)
                    break;
            }
            for (i = 0; i < ik_n[y]; i++) {
                short l = X + ik_x[y][i * 2], r = X + ik_x[y][i * 2 + 1];
                if (l < q.left) l = q.left;
                if (r > q.right) r = q.right;
                if (l < r)
                    ik_put(l, Y + y, r - l, x - y, z + (l - X) * bpx, cp);
            }
        }
        ax0 = q.left; ay0 = q.top; ax1 = q.right; ay1 = q.bottom;
        gdi_dirty(q.left, q.top, q.right, q.bottom);
    }
    return 1;
}
#pragma code_seg("GDI2_TEXT")

/* DrawIcon in einem Durchgang je Zeile und Ebene: Ziel = (Ziel UND Maske)
   XOR Farbe (vorher zwei BitBlt mit je eigener Ausrichtung - beim
   Neuzeichnen nach dem Schliessen eines Programms der groesste Posten).
   Nur 16 Farben ohne Streckung, sonst 0: der Aufrufer nimmt BitBlt.
   Ausgerichtet aus dem Zwischenspeicher (icc_get), sonst Stueck fuer
   Stueck in IC_BUF; dann Ebene fuer Ebene schreiben - auf der Karte nur
   4 Ebenenwechsel je Stueck. */
int gdi_icon(HDC hd, short x, short y, HGDIOBJ abm, HGDIOBJ xbm)
{
    struct dcs FAR *d = dptr(hd);
    struct bmp FAR *a = bptr(abm), FAR *c = bptr(xbm);
    short X, Y, W, H, k, yy, y0, y1, p, i;
    BYTE FAR *cb;
    if (!d || !a || !c || a->np != 1 || c->np == 1 || a->w != c->w || a->h != c->h || !rb_sel)
        return 0;
    W = a->w; H = a->h;
    X = LX(d, x); Y = LY(d, y);
    if (LX(d, x + W) - X != W || LY(d, y + H) - Y != H || W > 80)
        return 0;
    tgt(d);
    if (c->np != tnp)
        return 0;
    if (tnp != 4)
        return ACQ && icon_card(d, a, c, X, Y);
    cb = icc_get(a, c, X & 7);
    for (k = 0; k < d->c.n; k++) {
        RECT r = d->c.r[k], q;
        short b0, b1, nb, pos, off;
        BYTE mf, ml;
        q.left = X; q.top = Y; q.right = X + W; q.bottom = Y + H;
        rect_and(&r, &q);
        if (r.left >= r.right || r.top >= r.bottom)
            continue;
        b0 = r.left >> 3; b1 = (r.right - 1) >> 3; nb = b1 - b0 + 1;
        mf = (BYTE)(0xFF >> (r.left & 7));
        ml = (BYTE)(0xFF << (7 - ((r.right - 1) & 7)));
        if (nb == 1)
            mf &= ml;
        pos = (r.left - X) - (r.left & 7);
        off = b0 - (X >> 3);
        DB(r.left, r.top, r.right, r.bottom);
        for (y0 = r.top; y0 < r.bottom; y0 = y1) {
            y1 = y0 + IC_ROWS < r.bottom ? y0 + IC_ROWS : r.bottom;
            if (!cb)
                for (yy = y0; yy < y1; yy++) {
                    WORD sy = (WORD)(yy - Y);
                    ic_align((const BYTE FAR *)MKFP(a->sel, sy * a->pitch), a->pitch, pos,
                             IC_BUF(0, yy - y0), nb);
                    for (p = 0; p < 4; p++)
                        ic_align((const BYTE FAR *)(bpl(c, p) + sy * c->pitch),
                                 c->pitch, pos, IC_BUF(p + 1, yy - y0), nb);
                }
            for (p = 0; p < 4; p++) {
                PL(p);
                for (yy = y0; yy < y1; yy++) {
                    BYTE FAR *dp = tb[p] + (WORD)yy * tpitch + b0;
                    BYTE FAR *cp;
                    BYTE FAR *am;
                    BYTE v;
                    if (cb) {
                        cp = cb + ((p + 1) * IC_ROWS + (yy - Y)) * 12 + off;
                        am = cb + (yy - Y) * 12 + off;
                    } else {
                        cp = IC_BUF(p + 1, yy - y0);
                        am = IC_BUF(0, yy - y0);
                    }
                    v = dp[0];
                    dp[0] = (BYTE)((v & ~mf) | (((v & am[0]) ^ cp[0]) & mf));
                    if (nb > 1) {
                        for (i = 1; i < nb - 1; i++)
                            dp[i] = (BYTE)((dp[i] & am[i]) ^ cp[i]);
                        v = dp[i];
                        dp[i] = (BYTE)((v & ~ml) | (((v & am[i]) ^ cp[i]) & ml));
                    }
                }
            }
        }
        gdi_dirty(r.left, r.top, r.right, r.bottom);
    }
    return 1;
}

BOOL API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop)
{
    /* Wie Windows: aus einer Speicher-DC nur, was die Bitmap hat -
       ausserhalb bleibt das Ziel unveraendert (Cue Cards von Access). */
    struct dcs FAR *q = hs ? dptr(hs) : 0, FAR *z = dptr(hd);
    BYTE r3 = (BYTE)(rop >> 16);
    struct bmp FAR *bb = q && q->mem && q->mm == 1 && (((r3 >> 2) ^ r3) & 0x33) && z && z->mm == 1
                     ? bptr(q->bmo) : 0;
    if (!z && GXMF(hd))                 /* Metadatei: DIBBITBLT          */
        return gx_blt(hd, x, y, w, h, hs, sx, sy, w, h, rop, 0);
    if (bb) {
        short px = LX(q, sx), py = LY(q, sy), k;
        if (px < 0) { k = -px; x += k; sx += k; w -= k; px = 0; }
        if (py < 0) { k = -py; y += k; sy += k; h -= k; py = 0; }
        if (px + w > (short)bb->w) w = (short)bb->w - px;
        if (py + h > (short)bb->h) h = (short)bb->h - py;
        if (w <= 0 || h <= 0)
            return 1;
    }
    return blt(hd, x, y, w, h, hs, sx, sy, w, h, rop);
}
/* ScrollDC mit Bits (6.6 Stufe 2): Bildschirm-DC eines Fensters in
   MM_TEXT mit einem sichtbaren Rechteck als Clip. s = Quelle (scr),
   a = Ziel (scr und clip geschnitten), beide logisch und ganz sichtbar.
   Verschiebt, was aus s nach a faellt (ueber gdi_move), und setzt a auf
   die Huelle des Rests -> 1; sonst 0 (Aufrufer meldet alles). Excel und
   Word blaettern mit ScrollDC und zeichnen dann nur den gemeldeten
   Bereich. Bis B23 nur mit 16 Farben direkt - ab 256 Farben zeichneten
   sie bei jeder Zeile das ganze Dokument neu. */
int gdi_dcscroll(HDC h, short dx, short dy, const RECT FAR *s, RECT FAR *a)
{
    struct dcs FAR *d = dptr(h);
    RECT S, A, M, v;
    short kx, ky;
    if (!d || d->mem || !d->hwnd || d->mm != 1 || d->c.n != 1 || !(gdir || b8) || (!dx && !dy))
        return 0;
    kx = LX(d, 0); ky = LY(d, 0);
    v = d->c.r[0];
    S.left = s->left + kx; S.right = s->right + kx;
    S.top = s->top + ky; S.bottom = s->bottom + ky;
    A.left = a->left + kx; A.right = a->right + kx;
    A.top = a->top + ky; A.bottom = a->bottom + ky;
    if (S.left >= S.right || S.top >= S.bottom || A.left >= A.right || A.top >= A.bottom ||
        S.left < v.left || S.top < v.top || S.right > v.right || S.bottom > v.bottom ||
        A.left < v.left || A.top < v.top || A.right > v.right || A.bottom > v.bottom)
        return 0;
    M.left = S.left + dx; M.right = S.right + dx;
    M.top = S.top + dy; M.bottom = S.bottom + dy;
    rect_and(&M, &A);
    if (M.left >= M.right || M.top >= M.bottom)
        return 1;                       /* nichts faellt hinein: alles neu */
    if (!gdi_move(M.left - dx, M.top - dy, M.right - dx, M.bottom - dy, dx, dy))
        return 0;
    if (M.left <= A.left && M.right >= A.right) {       /* volle Breite */
        if (M.top > A.top && M.bottom < A.bottom)
            ;                           /* oben und unten: Huelle = A    */
        else if (M.top > A.top)
            A.bottom = M.top;
        else if (M.bottom < A.bottom)
            A.top = M.bottom;
        else
            A.right = A.left;           /* ganz bedeckt: leer            */
    } else if (M.top <= A.top && M.bottom >= A.bottom) {    /* volle Hoehe */
        if (M.left > A.left && M.right < A.right)
            ;
        else if (M.left > A.left)
            A.right = M.left;
        else if (M.right < A.right)
            A.left = M.right;
        else
            A.right = A.left;
    }
    if (A.left >= A.right || A.top >= A.bottom) {
        a->left = a->top = a->right = a->bottom = 0;
        return 1;
    }
    a->left = A.left - kx; a->right = A.right - kx;
    a->top = A.top - ky; a->bottom = A.bottom - ky;
    return 1;
}
/* ScrollDC in einem Speicher-DC (WNeko schiebt so seinen gesicherten
   Hintergrund mit): Quelle s, Ziel s + (dx, dy) im Clip c; ueber eine
   Zwischenbitmap, weil Quelle und Ziel sich ueberlappen -> 1 */
int gdi_memscroll(HDC h, short dx, short dy, const RECT FAR *s, const RECT FAR *c)
{
    struct dcs FAR *d = dptr(h);
    RECT M;
    HDC t;
    HBITMAP b;
    HGDIOBJ o;
    short w, hh;
    if (!d || !d->mem || GXMF(h) || (!dx && !dy))
        return 0;
    M.left = s->left + dx; M.right = s->right + dx;
    M.top = s->top + dy; M.bottom = s->bottom + dy;
    rect_and(&M, c);
    w = M.right - M.left; hh = M.bottom - M.top;
    if (w <= 0 || hh <= 0)
        return 1;
    if ((t = CreateCompatibleDC(h)) == 0)
        return 0;
    if ((b = CreateCompatibleBitmap(h, w, hh)) == 0) {
        DeleteDC(t);
        return 0;
    }
    o = SelectObject(t, b);
    BitBlt(t, 0, 0, w, hh, h, M.left - dx, M.top - dy, 0x00CC0020UL);
    BitBlt(h, M.left, M.top, w, hh, t, 0, 0, 0x00CC0020UL);
    SelectObject(t, o);
    DeleteDC(t);
    DeleteObject(b);
    return 1;
}
BOOL API StretchBlt(HDC hd, short x, short y, short w, short h, HDC hs,
                    short sx, short sy, short sw, short sh, DWORD rop)
{
    if (GXMF(hd))                       /* Metadatei: DIBSTRETCHBLT      */
        return gx_blt(hd, x, y, w, h, hs, sx, sy, sw, sh, rop, 1);
    /* ungestreckt wie BitBlt: aus einer Speicher-DC nur, was die Bitmap
       hat (WNeko loescht so mit einem Rechteck, das weit ueber seine
       64x64-Bitmap hinausreicht - der Rest wurde schwarz) */
    if (sw == w && sh == h && w > 0 && h > 0)
        return BitBlt(hd, x, y, w, h, hs, sx, sy, rop);
    return blt(hd, x, y, w, h, hs, sx, sy, sw, sh, rop);
}

/* DIB-Bits (Zeilen unten zuerst, je 4 Byte ausgerichtet) -> Bitmap mit
   np Ebenen; map: Nummer im DIB -> Grundfarbe (bei 24 Bit nicht benutzt) */
/* RLE-gepackte DIB (BI_RLE8/BI_RLE4, Excel 5 hat solche Ressourcen):
   Format wie in der Windows-3.x-SDK beschrieben: Paare Anzahl/Wert, 00 00
   Zeilenende, 00 01 Bildende, 00 02 dx dy Sprung, 00 n n Werte roh (auf
   Worte aufgefuellt). Gelesen wird nur bis zur Segmentgrenze der Quelle
   (grosse Bloecke: weiter in der naechsten Kachel) - vorher las gdi_dib
   gepackte Daten als ungepackte und lief ueber das Ende (QEMU prueft die
   Grenze nicht, 86Box brach mit #GP ab). Entpackt wird zeilenweise direkt
   in die Bitmap (dib_rlebm), nicht mehr in ein Segment bis 64 KB -
   StretchDIBits mit 640x480 in 256 Farben scheiterte daran */
BYTE dib_rle;
static unsigned g_lsl(unsigned sel);
#pragma aux g_lsl = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
static void rle_put(BYTE FAR *d, WORD bpp, WORD x, BYTE v)
{
    BYTE FAR *q = d + (bpp == 4 ? x >> 1 : x);
    if (bpp == 8)
        *q = v;
    else if (x & 1)
        *q = (BYTE)((*q & 0xF0) | (v & 15));
    else
        *q = (BYTE)((*q & 0x0F) | (v << 4));
}
/* DIB-Bits in eine vorhandene Bitmap gleicher Groesse (td: Zeilen oben
   zuerst, DIB mit negativer Hoehe) */
/* DIB-Zeilen r0..r0+nr-1 (Reihenfolge der Datei) aus bits in die Bitmap;
   dib_fill = alle. Streifen fuer Bitmaps ueber 64 KB (LoadBitmap) */
static void dib_rows(struct bmp FAR *b, WORD w, WORD h, WORD bpp, const BYTE FAR *map,
                     const BYTE FAR *bits, BYTE td, WORD r0, WORD nr);
static BYTE __far dr_rb[6144];          /* Zeile ueber eine Kachelgrenze */
/* Nummer des Punkts x einer DIB-Zeile mit 1/4/8 Bit */
#define DIBK(row, x, bpp) ((bpp) == 8 ? (row)[x] : (bpp) == 4 ? \
    (((x) & 1) ? (row)[(x) >> 1] & 15 : (row)[(x) >> 1] >> 4) : \
    ((row)[(x) >> 3] >> (7 - ((x) & 7))) & 1)
/* eine Zeile eines DIB mit 1/4/8 Bit in die Bitmap (nicht einfarbig):
   ohne Fallunterscheidung je Punkt, Ebenen 8 Punkte je Byte. Vorher lief
   jeder Punkt durch alle Faelle und setzte im 16-Farben-Betrieb jedes Bit
   einzeln - WinGStretchBlt baut die Bitmap bei jedem Aufruf neu */
/* 24 Bit: Farbe des Punkts x (BGR) ueber den Farbspeicher von rgb2c */
#define DIB24(row, x) rgb2c((DWORD)(row)[(x) * 3 + 2] | \
    ((DWORD)(row)[(x) * 3 + 1] << 8) | ((DWORD)(row)[(x) * 3] << 16))
/* Farbnummer -> ihre vier Bits, je eins in jedem Byte (Ebene 0/1, 2/3);
   dr_*: dasselbe schon ueber die Farbtabelle des DIB (dib_rows) */
static const WORD sp_lo[16] = { 0, 1, 0x100, 0x101, 0, 1, 0x100, 0x101,
                                0, 1, 0x100, 0x101, 0, 1, 0x100, 0x101 };
static const WORD sp_hi[16] = { 0, 0, 0, 0, 1, 1, 1, 1,
                                0x100, 0x100, 0x100, 0x100, 0x101, 0x101, 0x101, 0x101 };
static WORD dr_lo[16], dr_hi[16];
static void dib_rowfast(struct bmp FAR *b, WORD w, WORD bpp, const BYTE FAR *map,
                        const BYTE FAR *row, WORD y)
{
    WORD x, p, k;
    if (bpp == 24) {                    /* 16/256 Farben: Filme (Cinepak,
                                           MS Video 1 mit 16 Bit), 18.12. */
        if (b->np == 8) {
            BYTE FAR *d = bmrow(b, y);
            for (x = 0; x < w; x++)
                d[x] = DIB24(row, x);
            return;
        }
        for (x = 0; x < w; x += 8) {
            BYTE pl[4], m = 0x80, keep;
            WORD n = w - x < 8 ? w - x : 8, i;
            pl[0] = pl[1] = pl[2] = pl[3] = 0;
            for (i = 0; i < n; i++, m >>= 1) {
                BYTE c = DIB24(row, x + i);
                if (c > 15)
                    c = i16[c];
                if (c & 1) pl[0] |= m;
                if (c & 2) pl[1] |= m;
                if (c & 4) pl[2] |= m;
                if (c & 8) pl[3] |= m;
            }
            keep = (BYTE)(n == 8 ? 0 : 0xFF >> n);
            for (p = 0; p < 4; p++) {
                BYTE FAR *q = bpl(b, p) + y * b->pitch + (x >> 3);
                *q = (BYTE)((*q & keep) | pl[p]);
            }
        }
        return;
    }
    if (b->np == 8) {
        BYTE FAR *d = bmrow(b, y);
        x = 0;
        if ((bpp == 8 || bpp == 4) && w > 1) {  /* erst die Nummern, dann
                                                   alle auf einmal umsetzen */
            x = w & ~1;
            if (bpp == 8)
                fmemcpy(d, row, x);
            else
                nib8(d, row, x >> 1);
            map8(d, map, x >> 1);
        }
        for (; x < w; x++)
            d[x] = map[DIBK(row, x, bpp)];
        return;
    }
    if (b->np >= 16) {                  /* High/True Color               */
        BYTE FAR *d = bmrow(b, y);
        BYTE dm = map == dm16for;
        for (x = 0; x < w; x++) {
            k = DIBK(row, x, bpp);
            DPUT(b->np, d, x, dm ? dmap16[k] : pal565[map[k]]);
        }
        return;
    }
    {                                   /* 16 Farben in vier Ebenen: je
                                           Punkt vier Bits auf einmal     */
        BYTE FAR *q = bpl(b, 0) + y * b->pitch;
        BYTE FAR *q1 = bpl(b, 1) + y * b->pitch;
        BYTE FAR *q2 = bpl(b, 2) + y * b->pitch;
        BYTE FAR *q3 = bpl(b, 3) + y * b->pitch;
        for (x = 0; x < w; x += 8, q++, q1++, q2++, q3++) {
            WORD lo = 0, hi = 0, n = w - x < 8 ? w - x : 8;
            BYTE keep;
            if (bpp == 4 && n == 8) {
                const BYTE FAR *e = row + (x >> 1);
                for (k = 0; k < 4; k++) {
                    WORD t = *e++;
                    p = t >> 4; t &= 15;
                    lo += lo; lo |= dr_lo[p]; lo += lo; lo |= dr_lo[t];
                    hi += hi; hi |= dr_hi[p]; hi += hi; hi |= dr_hi[t];
                }
            } else {
                for (p = 0; p < n; p++) {
                    k = DIBK(row, x + p, bpp);
                    if (bpp == 8) {
                        k = map[k];
                        if (k > 15)
                            k = i16[k];
                        lo += lo; lo |= sp_lo[k];
                        hi += hi; hi |= sp_hi[k];
                    } else {
                        lo += lo; lo |= dr_lo[k];
                        hi += hi; hi |= dr_hi[k];
                    }
                }
                lo <<= 8 - n; hi <<= 8 - n;
            }
            keep = (BYTE)(n == 8 ? 0 : 0xFF >> n);
            *q = (BYTE)((*q & keep) | (BYTE)lo);
            *q1 = (BYTE)((*q1 & keep) | (BYTE)(lo >> 8));
            *q2 = (BYTE)((*q2 & keep) | (BYTE)hi);
            *q3 = (BYTE)((*q3 & keep) | (BYTE)(hi >> 8));
        }
    }
}
/* AND-Maske eines Symbols: 1 Bit nach einfarbig, ganze Bytes */
static void dib_row1(struct bmp FAR *b, WORD w, const BYTE FAR *map,
                     const BYTE FAR *row, WORD y)
{
    BYTE FAR *q = bpl(b, 0) + y * b->pitch;
    BYTE a = monob[map[0]] ? 0xFF : 0, o = monob[map[1]] ? 0xFF : 0, v, keep;
    for (;; w -= 8) {
        v = *row++;
        v = (BYTE)((v & o) | (~v & a));
        if (w <= 8) {
            keep = (BYTE)(w == 8 ? 0 : 0xFF >> w);
            *q = (BYTE)((*q & keep) | (v & ~keep));
            return;
        }
        *q++ = v;
    }
}
static void dib_fill(struct bmp FAR *b, WORD w, WORD h, WORD bpp, const BYTE FAR *map,
                     const BYTE FAR *bits, BYTE td)
{
    dib_rows(b, w, h, bpp, map, bits, td, 0, h);
}
static void dib_rows(struct bmp FAR *b, WORD w, WORD h, WORD bpp, const BYTE FAR *map,
                     const BYTE FAR *bits, BYTE td, WORD r0, WORD nr)
{
    WORD lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2), x, y, p, r;
    if (!w)
        return;
    if (b->np == 4 && bpp <= 4)
        for (x = 0; x < (1u << bpp); x++) {
            BYTE c = map[x];
            if (c > 15)
                c = i16[c];
            dr_lo[x] = sp_lo[c];
            dr_hi[x] = sp_hi[c];
        }
    for (r = r0; r < r0 + nr && r < h; r++) {
        /* grosser Zeiger (Bits ueber 64 KB: Kacheln im Abstand 8) */
        DWORD l = (DWORD)OFFOF(bits) + mulw(r - r0, lp);
        const BYTE FAR *row = MKFP(SELOF(bits) + (WORD)(l >> 16) * 8, (WORD)l);
        if ((WORD)l + (DWORD)lp > 0x10000UL && lp <= sizeof dr_rb) {
            WORD a = (WORD)(0x10000UL - (WORD)l);
            fmemcpy(dr_rb, row, a);
            fmemcpy(dr_rb + a, MKFP(SELOF(row) + 8, 0), lp - a);
            row = dr_rb;
        }
        y = td ? r : h - 1 - r;
        if ((bpp <= 8 && (b->np == 4 || b->np >= 8)) ||   /* schnelle Wege (6.6) */
            (bpp == 24 && (b->np == 4 || b->np == 8))) {
            dib_rowfast(b, w, bpp, map, row, y);
            continue;
        }
        if (bpp == 1 && b->np == 1) {
            dib_row1(b, w, map, row, y);
            continue;
        }
        for (x = 0; x < w; x++) {
            BYTE c;
            if (bpp == 1) c = map[(row[x >> 3] >> (7 - (x & 7))) & 1];
            else if (bpp == 4) c = map[(x & 1) ? row[x >> 1] & 15 : row[x >> 1] >> 4];
            else if (bpp == 8) c = map[row[x]];
            else if (bpp == 24) {
                const BYTE FAR *e = row + x * 3;
                c = rgb2c((DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16));
            } else c = 0;
            if (b->np >= 16) {          /* High/True Color: genaue Farbe */
                PIX v;
                if (bpp == 24) {
                    const BYTE FAR *e = row + x * 3;
                    v = to565((DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16));
                } else if (map == dm16for && bpp <= 8) {
                    WORD k = bpp == 1 ? (row[x >> 3] >> (7 - (x & 7))) & 1 :
                             bpp == 4 ? ((x & 1) ? row[x >> 1] & 15 : row[x >> 1] >> 4) : row[x];
                    v = dmap16[k];
                } else
                    v = pal565[c];
                DPUT(b->np, bmrow(b, y), x, v);
                continue;
            }
            if (b->np == 8) {
                bmrow(b, y)[x] = c;
                continue;
            }
            if (b->np == 4 && c > 15)
                c = i16[c];
            for (p = 0; p < b->np; p++) {
                BYTE FAR *q = (bpl(b, p) + y * b->pitch + (x >> 3));
                BYTE on = b->np == 1 ? monob[c] : (c >> p) & 1;
                if (on) *q |= 0x80 >> (x & 7); else *q &= ~(0x80 >> (x & 7));
            }
        }
    }
}
/* StretchDIBits auf die Druckerseite: jeder Zielpunkt aus der Farbe des
   DIB (Farbtabelle bzw. 24 Bit) gerastert - ueber eine Bitmap im
   16-Farben-Betrieb blieben von einem Verlauf nur drei Stufen. Nur
   unverdichtet, DIB_RGB_COLORS, SRCCOPY, ohne Spiegelung; sonst 0 */
/* Ecken des Farbwuerfels (Bit 2 R, 1 G, 0 B) -> Nummer der 16 Grundfarben */
static const BYTE __far ecke[8] = { 0, 12, 10, 14, 9, 13, 11, 15 };
static int prn_sdib(HDC hd, short x, short y, short w, short h, short xs, short ys,
                    short ws, short hs, const BYTE FAR *bits, const BYTE FAR *bi,
                    WORD use, DWORD rop)
{
    struct dcs FAR *d = dptr(hd);
    const BYTE FAR *ct;
    WORD bpp, lp, i, xx;
    long bw, bh;
    short X0, X1, Y0, Y1, DW, DH, yy, top;
    BYTE td;
    if (!d || !d->mem || !prn_isbm(d->bmo) || rop != 0x00CC0020UL || use ||
        *(const DWORD FAR *)bi != 40 || *(const DWORD FAR *)(bi + 16))
        return 0;
    bpp = bi[14];
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24)
        return 0;
    bw = *(const long FAR *)(bi + 4);
    bh = *(const long FAR *)(bi + 8);
    td = bh < 0;
    if (td) bh = -bh;
    if (bw <= 0 || bw > 0x7FFF || bh > 0x7FFF || ws <= 0 || hs <= 0)
        return 0;
    X0 = LX(d, x); X1 = LX(d, x + w); Y0 = LY(d, y); Y1 = LY(d, y + h);
    if (X1 <= X0 || Y1 <= Y0)
        return 0;
    DW = X1 - X0; DH = Y1 - Y0;
    ct = bi + 40;
    lp = (WORD)((((DWORD)bw * bpp + 31) >> 5) << 2);
    if (lp > sizeof dr_rb)
        return 0;
    top = (short)bh - ys - hs;                  /* obere Quellzeile      */
    tgt(d);
    if (tnp != 1 && !(tnp == 8 && NPC == 4))    /* Drucker einfarbig, Farbe */
        return 0;
    for (i = 0; i < d->c.n; i++) {
        RECT c = d->c.r[i];
        if (c.left < X0) c.left = X0;
        if (c.top < Y0) c.top = Y0;
        if (c.right > X1) c.right = X1;
        if (c.bottom > Y1) c.bottom = Y1;
        if (c.left < 0) c.left = 0;
        if (c.top < 0) c.top = 0;
        if (c.right > tw) c.right = tw;
        if (c.bottom > th) c.bottom = th;
        if (c.left >= c.right || c.top >= c.bottom)
            continue;
        for (yy = c.top; yy < c.bottom; yy++) {
            short t = top + (short)((long)(yy - Y0) * hs / DH), sx;
            WORD r, e;
            DWORD l;
            const BYTE FAR *row;
            BYTE FAR *q = TBR(0, yy);
            if (t < 0 || t >= (short)bh)
                continue;
            r = td ? (WORD)t : (WORD)(bh - 1 - t);
            l = (DWORD)OFFOF(bits) + mulw(r, lp);
            row = MKFP(SELOF(bits) + (WORD)(l >> 16) * 8, (WORD)l);
            if ((WORD)l + (DWORD)lp > 0x10000UL) {
                WORD a = (WORD)(0x10000UL - (WORD)l);
                fmemcpy(dr_rb, row, a);
                fmemcpy(dr_rb + a, MKFP(SELOF(row) + 8, 0), lp - a);
                row = dr_rb;
            }
            /* Quellspalte schrittweise statt einer Division je Punkt */
            l = (DWORD)(c.left - X0) * (WORD)ws;
            sx = xs + (short)(l / (WORD)DW);
            e = (WORD)(l % (WORD)DW);
            for (xx = c.left; xx < (WORD)c.right; xx++) {
                DWORD rgb = 0xFFFFFFUL;
                BYTE m = (BYTE)(0x80 >> (xx & 7));
                if (sx >= 0 && sx < (short)bw) {
                    WORD k;
                    const BYTE FAR *e3;
                    if (bpp == 24) {
                        e3 = row + sx * 3;
                        rgb = (DWORD)e3[2] | ((DWORD)e3[1] << 8) | ((DWORD)e3[0] << 16);
                    } else {
                        k = bpp == 1 ? (row[sx >> 3] >> (7 - (sx & 7))) & 1 :
                            bpp == 4 ? ((sx & 1) ? row[sx >> 1] & 15 : row[sx >> 1] >> 4) :
                            row[sx];
                        e3 = ct + k * 4;
                        rgb = (DWORD)e3[2] | ((DWORD)e3[1] << 8) | ((DWORD)e3[0] << 16);
                    }
                }
                if (tnp == 8) {         /* Farbseite: je Kanal gerastert */
                    BYTE t = bayer8[((yy & 7) << 3) | (xx & 7)], v = 0;
                    if (t < (((WORD)(BYTE)rgb * 65u) >> 8)) v |= 4;
                    if (t < (((WORD)(BYTE)(rgb >> 8) * 65u) >> 8)) v |= 2;
                    if (t < (((WORD)(BYTE)(rgb >> 16) * 65u) >> 8)) v |= 1;
                    q[xx] = ecke[v];
                } else if (pdot(rgb, xx, yy)) q[xx >> 3] |= m; else q[xx >> 3] &= ~m;
                e += ws;
                while (e >= (WORD)DW) { e -= DW; sx++; }
            }
        }
    }
    return 1;
}
static WORD __far rr_sel, __far rr_off, __far rr_lim;
static BYTE __far rr_eof;
static BYTE rle_rb(void)
{
    BYTE v;
    if (rr_eof)
        return 0;
    v = *(const BYTE FAR *)MKFP(rr_sel, rr_off);
    if (rr_off != rr_lim)
        rr_off++;
    else if (rr_lim == 0xFFFFu && (rr_lim = g_lsl(rr_sel + 8)) != 0) {
        rr_sel += 8;                            /* naechste Kachel       */
        rr_off = 0;
    } else
        rr_eof = 1;
    return v;
}
/* RLE-DIB zeilenweise in die Bitmap b (w x h); Zeilen, die die Daten
   ueberspringen, bleiben Farbe 0 wie unter Windows. 0 = geht nicht */
static int dib_rlebm(struct bmp FAR *b, const BYTE FAR *src, WORD w, WORD h,
                     WORD bpp, const BYTE FAR *map, WORD lp)
{
    WORD rs, x = 0, y = 0, i, n, ny;
    BYTE FAR *d;
    if ((bpp != 4 && bpp != 8) || !(rs = seg_new(lp ? lp : 1)))
        return 0;
    d = MKFP(rs, 0);
    fmemset(d, 0, lp);
    rr_sel = SELOF(src);
    rr_off = OFFOF(src);
    rr_lim = g_lsl(rr_sel);
    rr_eof = !rr_lim || rr_off > rr_lim;
    while (!rr_eof && y < h) {
        BYTE c = rle_rb(), v = rle_rb();
        ny = y;
        if (c) {
            n = w - x < c ? w - x : c;          /* Lauf am Stueck (B31)  */
            if (bpp == 8) {
                fmemset(d + x, v, n);
                x += n;
            } else {
                if ((x & 1) && n) {
                    rle_put(d, 4, x++, (BYTE)(v >> 4));
                    v = (BYTE)((v << 4) | (v >> 4));
                    n--;
                }
                fmemset(d + (x >> 1), v, n >> 1);
                x += n & ~1u;
                if (n & 1)
                    rle_put(d, 4, x++, (BYTE)(v >> 4));
            }
        } else if (v == 0) {
            x = 0;
            ny = y + 1;
        } else if (v == 1)
            break;
        else if (v == 2) {
            x += rle_rb();
            if (x > w)                          /* nicht hinter die Zeile */
                x = w;
            ny = y + rle_rb();
        } else {
            BYTE t = 0;
            i = 0;
            n = bpp == 8 ? v : v >> 1;          /* ganze Bytes roh: am   */
            if ((bpp == 8 || !(x & 1)) && x + v <= w &&     /* Stueck    */
                rr_lim - rr_off > n) {
                fmemcpy(d + (bpp == 8 ? x : x >> 1), MKFP(rr_sel, rr_off), n);
                rr_off += n;
                i = bpp == 8 ? n : n << 1;
                x += i;
            }
            for (; i < v; i++) {
                BYTE e;
                if (bpp == 8)
                    e = rle_rb();
                else if (!(i & 1))
                    e = (BYTE)((t = rle_rb()) >> 4);
                else
                    e = (BYTE)(t & 15);
                if (x < w)
                    rle_put(d, bpp, x++, e);
            }
            n = bpp == 8 ? v : (v + 1) >> 1;    /* auf Worte             */
            if (n & 1)
                rle_rb();
        }
        for (; y < ny && y < h; y++) {          /* fertige Zeilen        */
            dib_rows(b, w, h, bpp, map, d, 0, y, 1);
            fmemset(d, 0, lp);
        }
    }
    for (; y < h; y++) {                        /* Rest (Bildende)       */
        dib_rows(b, w, h, bpp, map, d, 0, y, 1);
        fmemset(d, 0, lp);
    }
    seg_del(rs);
    return 1;
}
HBITMAP gdi_dib(WORD w, WORD h, WORD bpp, const BYTE FAR *map,
                const BYTE FAR *bits, BYTE np)
{
    WORD lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2);
    BYTE rle = dib_rle;
    HBITMAP o;
    struct bmp FAR *b;
    dib_rle = 0;
    o = bm_new(w, h, np);
    b = bptr(o);
    if (b && rle && !dib_rlebm(b, bits, w, h, bpp, map, lp)) {
        DeleteObject(o);
        return 0;
    }
    if (b && !rle)
        dib_fill(b, w, h, bpp, map, bits, 0);
    return o;
}

/* Kopf eines DIB lesen (BITMAPINFOHEADER oder -COREHEADER): Masse, Bits
   je Punkt, Farbtabelle -> map, -> Stelle der Bits */
static BYTE __far dib_pal;             /* naechster Kopf: DIB_PAL_COLORS */
const BYTE FAR *gdi_dibhdr(const BYTE FAR *bi, WORD FAR *w, WORD FAR *h, WORD FAR *bpp, BYTE FAR *map)
{
    WORD hs = *(const WORD FAR *)bi, ncol, i, k;
    BYTE core = hs == 12;
    *w = *(const WORD FAR *)(bi + 4);
    *h = core ? *(const WORD FAR *)(bi + 6) : *(const WORD FAR *)(bi + 8);
    *bpp = core ? *(const WORD FAR *)(bi + 10) : *(const WORD FAR *)(bi + 14);
    ncol = *bpp <= 8 ? (WORD)(1 << *bpp) : 0;
    if (!core && *(const WORD FAR *)(bi + 32) && *bpp <= 8)
        ncol = *(const WORD FAR *)(bi + 32);
    if (ncol > 256)
        ncol = 256;
    if (dib_pal) {                      /* DIB_PAL_COLORS: Worte, die    */
        dib_pal = 0;                    /* Farben bestimmt pal_dmap      */
        dm16for = 0;
        dib_rle = core ? 0 : *(const BYTE FAR *)(bi + 16);
        return bi + hs + ncol * 2;
    }
    /* dieselbe Farbtabelle wie beim letzten Mal (WinGStretchBlt,
       StretchDIBits in Schleifen): Abbildung aus dem Speicher - jede der
       256 Farben kostete eine Suche ueber die ganze Palette */
    k = ncol * (core ? 3 : 4);
    if (ncol && dh_ok == dh_gen + 1 && dh_n == ncol && dh_core == core &&
        !fmemdiff(dh_tab, bi + hs, k)) {
        fmemcpy(map, dh_map, ncol);
        if (dmap16)
            fmemcpy(dmap16, dh_m16, ncol * sizeof(PIX));
    } else {
        for (i = 0; i < ncol; i++) {
            const BYTE FAR *e = bi + hs + i * (core ? 3 : 4);
            map[i] = rgb2c((DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16));
            if (dmap16)
                dmap16[i] = to565((DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16));
        }
        if (ncol) {
            fmemcpy(dh_tab, bi + hs, k);
            fmemcpy(dh_map, map, ncol);
            if (dmap16)
                fmemcpy(dh_m16, dmap16, ncol * sizeof(PIX));
            dh_n = ncol;
            dh_core = core;
            dh_ok = dh_gen + 1;
        }
    }
    dm16for = map;
    dib_rle = core ? 0 : *(const BYTE FAR *)(bi + 16);  /* BI_RLE8 1, RLE4 2 */
    return bi + hs + ncol * (core ? 3 : 4);
}

/* 1-Bit-DIB mit Farbtabelle genau Schwarz, dann Weiss? Nur dann legt
   Windows eine einfarbige Bitmap an, sonst eine farbige (Solitaer hat
   Karo/Herz als 1-Bit-DIB mit Rot/Weiss - einfarbig wurde Rot schwarz).
   Regel wie Wine user32 is_dib_monochrome (LGPL, nur gelesen). */
static BYTE dib_bw(const BYTE FAR *bi)
{
    WORD hs = *(const WORD FAR *)bi, n = hs == 12 ? 3 : 4;
    const BYTE FAR *e = bi + hs;
    return (BYTE)(!e[0] && !e[1] && !e[2] && e[n] == 0xFF && e[n + 1] == 0xFF && e[n + 2] == 0xFF);
}

/* LoadBitmap: DIB-Ressource (RT_BITMAP) 1/4/8/24 Bit -> Bitmap; 1 Bit mit
   Schwarz/Weiss bleibt einfarbig, sonst Farben des Bildschirms */
/* Bitmap-Ressource ueber 64 KB: Kopf und Farbtabelle, dann die Zeilen in
   Streifen unter 60 KB direkt aus der Datei (ungepackt) */
static HBITMAP big_bitmap(DWORD r)
{
    static BYTE __far map[256];
    DWORD sz = w16_res_size(r), boff;
    WORD hs, bs, w, h, bpp, lp, nr, r0;
    HBITMAP o = 0;
    struct bmp FAR *b;
    hs = seg_new(1064);
    if (!hs)
        return 0;
    if (!w16_res_read(r, 0, hs, sz < 1064 ? (WORD)sz : 1064)) {
        boff = OFFOF(gdi_dibhdr(MKFP(hs, 0), &w, &h, &bpp, map));
        lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2);
        nr = lp ? (WORD)(0xF000u / lp) : 0;
        if (dib_rle || !nr || !(bs = seg_new(nr * lp)))
            dib_rle = 0;
        else {
            o = bm_new(w, h, (BYTE)(bpp == 1 && dib_bw(MKFP(hs, 0)) ? 1 : NPC));
            b = bptr(o);
            for (r0 = 0; b && r0 < h; r0 += nr) {
                WORD k = h - r0 < nr ? h - r0 : nr;
                if (w16_res_read(r, boff + (DWORD)r0 * lp, bs, k * lp))
                    break;
                dib_rows(b, w, h, bpp, map, MKFP(bs, 0), 0, r0, k);
            }
            seg_del(bs);
        }
    }
    seg_del(hs);
    return o;
}
HBITMAP API LoadBitmap(WORD hinst, LPCSTR name)
{
    int m = mod_of_inst(hinst);
    DWORD r;
    WORD sel, w, h, bpp;
    static BYTE map[256];
    const BYTE FAR *bits;
    HBITMAP o;
    if (IS_HMOD(hinst))
        m = hinst - HM1;
    if (m < 0) {
        if (!SELOF(name) && (o = sys_bitmap(OFFOF(name))) != 0)
            return o;
        glogn("LoadBitmap: Systembitmap fehlt ", OFFOF(name));
        return 0;
    }
    r = w16_res_find(m, MKFP(0, 2), name);
    if (r && w16_res_size(r) > 0xFFF0u)
        return big_bitmap(r);
    if (!r || !(sel = w16_res_load(m, r)))
        return 0;
    bits = gdi_dibhdr(MKFP(sel, 0), &w, &h, &bpp, map);
    o = gdi_dib(w, h, bpp, map, bits,
                (BYTE)(bpp == 1 && dib_bw(MKFP(sel, 0)) ? 1 : NPC));
    seg_del(sel);
    return o;
}

/* ---- Metadateien: noch ohne Aufzeichnung. CreateMetaFile liefert einen
   Speicher-DC (Zeichnen ohne Wirkung), CloseMetaFile eine leere, gueltige
   Metadatei im Speicher (Kopf 9 Worte + Endsatz 3 Worte) - genug fuer
   Programme, die sie nur erzeugen und weiterreichen (Zwischenablage). */
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
WORD API DeleteMetaFile(WORD m) { if (m) GlobalFree(m); return 1; }

/* ---- fuer Write & Co.: Kleinkram ohne eigene Wirkung ---- */
/* Blocksatz: extra Punkte (logisch) auf n Trennzeichen verteilt, Rest
   wie Windows 3.1 ueber einen Fehlerterm ab n / 2 + 1 (R_TXT
   Ausmass.just*, Bild.Abstand.Blocksatz); TextOut fuehrt ihn ueber den
   Aufruf hinaus fort, GetTextExtent nicht */
short API SetTextJustification(HDC h, short extra, short n)
{
    struct dcs FAR *d = dptr(h);
    if (gx_hook) {
        short gxa[2];
        gxa[0] = extra;
        gxa[1] = n;
        if (gx_rec(h, 0x020A, 2, gxa) == 2)
            return 1;
    }
    if (!d)
        return 0;
    d->jx = n > 0 ? extra : 0;
    d->jn = n > 0 ? n : 0;
    d->je = d->jn / 2 + 1;
    return 1;
}
/* NULL = Beschneidung zuruecksetzen (Regionen gibt es nicht) */
short API SelectClipRgn(HDC h, WORD rgn)
{
    struct dcs FAR *d = dptr(h);
    struct wnd FAR *w;
    if (GXMF(h))                        /* Metadatei: Region waehlen    */
        return gx_rgnop(h, 0x012D, rgn, 0);
    if (!d)
        return 0;
    /* erst der sichtbare Bereich (Fenster, bei BeginPaint nur das Neu-
       zuzeichnende), dann die Region in Geraetepunkten zum Ursprung des DC.
       Vorher wirkte eine Region gar nicht - GetClipBox meldete dann das
       ganze Fenster, und Excel (zeichnet nach Regionen) malte zu viel bzw.
       nach seiner Rechnung an falsche Stellen */
    if (d->mem)
        dc_memclip(d);
    else {
        w = wptr(d->hwnd);
        clip_win(d->hwnd, w && d->ox == w->cr.left && d->oy == w->cr.top, &d->c);
        if (d->paint && d->hasp) {
            RECT q = d->prc;
            q.left += d->ox; q.right += d->ox;
            q.top += d->oy; q.bottom += d->oy;
            clip_and(&d->c, &q);
        }
    }
    dcrh[d - dcv] = 0;
    if (rgn) {
        struct clip FAR *p = rptr(rgn);
        if (!p)
            return 0;
        clip_isect(&d->c, p, d->ox, d->oy);
        if (!d->mem && (dcrg_sel || (dcrg_sel = seg_new(NDC * sizeof(struct clip))) != 0)) {
            fmemcpy(DCRG(d - dcv), p, sizeof(struct clip));
            dcrh[d - dcv] = 1;
        }
    }
    return d->c.n ? (d->c.n > 1 ? 3 : 2) : 1;
}
/* sichtbar = schneidet eines der Clip-Rechtecke (logisch -> Geraet grob
   ueber den Ursprung; Abbildungsmodi spielen hier keine Rolle) */
BOOL API RectVisible(HDC h, const RECT FAR *r)
{
    struct dcs FAR *d = dptr(h);
    short i, l, t, rr, b;
    if (!d)
        return 0;
    if (gx_hook && gx_isemf(h))
        return 1;
    /* wie Windows: logische Koordinaten ueber die Abbildung (PowerPoint
       zeichnet Folienhintergruende in MM_ANISOTROPIC als Baender und
       uebergeht jedes, das hier nicht sichtbar ist) */
    l = LX(d, r->left); t = LY(d, r->top); rr = LX(d, r->right); b = LY(d, r->bottom);
    if (l > rr) { i = l; l = rr; rr = i; }
    if (t > b) { i = t; t = b; b = i; }
    for (i = 0; i < d->c.n; i++)
        if (l < d->c.r[i].right && rr > d->c.r[i].left &&
            t < d->c.r[i].bottom && b > d->c.r[i].top)
            return 1;
    return 0;
}
/* Punkt sichtbar (Solitaer) - wie RectVisible, Punkt ueber die Abbildung */
BOOL API PtVisible(HDC h, short x, short y)
{
    struct dcs FAR *d = dptr(h);
    short i, px, py;
    if (!d)
        return 0;
    if (gx_hook && gx_isemf(h))
        return 1;
    px = LX(d, x);
    py = LY(d, y);
    for (i = 0; i < d->c.n; i++)
        if (px >= d->c.r[i].left && px < d->c.r[i].right &&
            py >= d->c.r[i].top && py < d->c.r[i].bottom)
            return 1;
    return 0;
}
/* Ursprung der Zeichenflaeche in Bildschirmpunkten (Speicher-DC: 0) */
DWORD API GetDCOrg(HDC h)
{
    struct dcs FAR *d = dptr(h);
    if (!d || d->mem)
        return 0;
    return MAKELONG(d->ox, d->oy);
}
/* Punkte einer Linie an einen Rueckruf (Bresenham, Endpunkt ausgenommen
   wie Windows): void FAR PASCAL f(short x, short y, LPARAM data) */
static WORD ld_w[4];
void API LineDDA(short x1, short y1, short x2, short y2, void FAR *f, DWORD data)
{
    short dx = x2 - x1, dy = y2 - y1, sx = 1, sy = 1, e, n;
    WORD ds = cur_task >= 0 ? wt[cur_task].hinst : 0;
    if (!f)
        return;
    if (dx < 0) { dx = -dx; sx = -1; }
    if (dy < 0) { dy = -dy; sy = -1; }
    if (dx >= dy) {
        e = dx / 2;
        for (n = 0; n < dx; n++) {
            ld_w[0] = x1; ld_w[1] = y1; ld_w[2] = HIWORD(data); ld_w[3] = LOWORD(data);
            call16(f, ds, 4, ld_w);
            x1 += sx;
            if ((e -= dy) < 0) { e += dx; y1 += sy; }
        }
    } else {
        e = dy / 2;
        for (n = 0; n < dy; n++) {
            ld_w[0] = x1; ld_w[1] = y1; ld_w[2] = HIWORD(data); ld_w[3] = LOWORD(data);
            call16(f, ds, 4, ld_w);
            y1 += sy;
            if ((e -= dx) < 0) { e += dy; x1 += sx; }
        }
    }
}
short API MulDiv(short a, short b, short c)
{
    long p;
    /* wie Windows 3.1 (Win16-Vergleichstest R_KRNL): Ueberlauf und
       Division durch 0 saettigen nach dem Vorzeichen auf 32767/-32768 */
    p = (long)a * b;
    if (!c)
        return p >= 0 ? 32767 : -32768;
    p = p >= 0 ? (p + (c > 0 ? c : -c) / 2) / c : (p - (c > 0 ? c : -c) / 2) / c;
    if (p > 32767)
        return 32767;
    if (p < -32768)
        return -32768;
    return (short)p;
}
BOOL API GetCharWidth(HDC h, WORD first, WORD last, short FAR *buf)
{
    struct dcs FAR *d = dptr(h);
    int t = d ? font_tt(d->font, 0) : -1;
    WORD c;
    for (c = first; c <= last && c < 256; c++)
        *buf++ = t >= 0 ? DSX(d, (short)tt_adv(t, (BYTE)c) + tt_overhang(t))
                       : d ? DSX(d, FONT_W) : FONT_W;
    return 1;
}

/* CreateDIBitmap: Bitmap wie der Bildschirm, mit CBM_INIT aus DIB-Bits */
static HBITMAP cdib(HDC dc, const BYTE FAR *bih, DWORD init,
                    const BYTE FAR *bits, const BYTE FAR *bi, WORD use, BYTE np);
/* DIB_PAL_COLORS: statt der Farben Worte (Nummern in der Palette des
   DC); nicht hinter das Ende des Blocks lesen */
static void pal_dmap(HDC dc, const BYTE FAR *bi, WORD bpp, BYTE FAR *map)
{
    WORD i, k, o = OFFOF(bi) + *(const WORD FAR *)bi, lim = g_lsl(SELOF(bi));
    for (i = 0; bpp <= 8 && i < (1u << bpp) && o < lim; i++, o += 2) {
        long c;
        k = *(const WORD FAR *)MKFP(SELOF(bi), o);
        c = dc_palrgb(dc, k);
        map[i] = c >= 0 ? rgb2c((DWORD)c) : (BYTE)(b8 ? k : k & 15);
    }
    dm16for = 0;                        /* Nummern, kein RGB             */
}
HBITMAP API CreateDIBitmap(HDC dc, const BYTE FAR *bih, DWORD init,
                           const BYTE FAR *bits, const BYTE FAR *bi, WORD use)
{
    return cdib(dc, bih, init, bits, bi, use, NPC);
}
/* np = 1: einfarbig nach der Farbe der Tabelle (monob, wie Windows 3.1
   StretchDIBits auf eine einfarbige Bitmap, R_GDI DIB.4.m) */
static HBITMAP cdib(HDC dc, const BYTE FAR *bih, DWORD init,
                    const BYTE FAR *bits, const BYTE FAR *bi, WORD use, BYTE np)
{
    static BYTE map[256];
    WORD w, h, bpp;
    if (!bih)
        return 0;
    /* nur die Masse: hinter bih steht keine Farbtabelle (CalcIt reicht den
       Kopf allein vom Stapelende - #GP auf dem 386, 26.12.2026)          */
    w = *(const WORD FAR *)(bih + 4);
    h = *(const WORD FAR *)(bih + (*(const WORD FAR *)bih == 12 ? 6 : 8));
    if (!(init & 4) || !bits || !bi)
        return bm_new(w, h, NPC);
    dib_pal = use == 1;
    gdi_dibhdr(bi, &w, &h, &bpp, map);
    if (use == 1)                                   /* DIB_PAL_COLORS */
        pal_dmap(dc, bi, bpp, map);
    return gdi_dib(w, h, bpp, map, bits, np);
}

/* ---- fuer Excel/Word (Office 4.x) ---------------------------------- */
/* Begrenzung der Beschneidung in logischen Koordinaten */
short API GetClipBox(HDC h, LPRECT r)
{
    struct dcs FAR *d = dptr(h);
    short i, l = 32767, t = 32767, rr = -32768, b = -32768;
    if (!d)
        return 0;
    if (gx_hook && gx_isemf(h)) {               /* EMF: das ganze Geraet  */
        r->left = DX_(d, 0); r->top = DY_(d, 0);
        r->right = DX_(d, SCR_W); r->bottom = DY_(d, SCR_H);
        return 2;
    }
    for (i = 0; i < d->c.n; i++) {
        if (d->c.r[i].left < l) l = d->c.r[i].left;
        if (d->c.r[i].top < t) t = d->c.r[i].top;
        if (d->c.r[i].right > rr) rr = d->c.r[i].right;
        if (d->c.r[i].bottom > b) b = d->c.r[i].bottom;
    }
    if (!d->c.n) {
        r->left = r->top = r->right = r->bottom = 0;
        return 1;                               /* NULLREGION          */
    }
    r->left = DX_(d, l); r->top = DY_(d, t);
    r->right = DX_(d, rr); r->bottom = DY_(d, b);
    return d->c.n > 1 ? 3 : 2;
}
BOOL API SetWindowExtEx(HDC h, short x, short y, SIZE FAR *o)
{
    DWORD v = SetWindowExt(h, x, y);
    if (o) { o->cx = LOWORD(v); o->cy = HIWORD(v); }
    return dptr(h) != 0;
}
BOOL API SetWindowOrgEx(HDC h, short x, short y, POINT FAR *o)
{
    DWORD v = SetWindowOrg(h, x, y);
    if (o) { o->x = LOWORD(v); o->y = HIWORD(v); }
    return dptr(h) != 0;
}
/* Ex-Fassungen fuer Word 6 (Windows 3.1: altes Ergebnis in den Zeiger) */
DWORD API ScaleViewportExt(HDC h, short xn, short xd, short yn, short yd);
BOOL API GetWindowExtEx(HDC h, SIZE FAR *o)
{
    DWORD v = GetWindowExt(h);
    o->cx = LOWORD(v); o->cy = HIWORD(v);
    return dptr(h) != 0;
}
BOOL API GetWindowOrgEx(HDC h, POINT FAR *o)
{
    DWORD v = GetWindowOrg(h);
    o->x = LOWORD(v); o->y = HIWORD(v);
    return dptr(h) != 0;
}
BOOL API SetViewportExtEx(HDC h, short x, short y, SIZE FAR *o)
{
    DWORD v = SetViewportExt(h, x, y);
    if (o) { o->cx = LOWORD(v); o->cy = HIWORD(v); }
    return dptr(h) != 0;
}
BOOL API SetViewportOrgEx(HDC h, short x, short y, POINT FAR *o)
{
    DWORD v = SetViewportOrg(h, x, y);
    if (o) { o->x = LOWORD(v); o->y = HIWORD(v); }
    return dptr(h) != 0;
}
BOOL API ScaleViewportExtEx(HDC h, short xn, short xd, short yn, short yd, SIZE FAR *o)
{
    DWORD v = ScaleViewportExt(h, xn, xd, yn, yd);
    if (o) { o->cx = LOWORD(v); o->cy = HIWORD(v); }
    return dptr(h) != 0;
}
BOOL API GetBrushOrgEx(HDC h, POINT FAR *o)
{
    struct dcs FAR *d = dptr(h);
    o->x = d ? d->bx : 0;
    o->y = d ? d->by : 0;
    return d != 0;
}
/* ABC-Breiten (TrueType); Struktur je Zeichen 3 short */
BOOL API GetCharABCWidths(HDC h, WORD first, WORD last, short FAR *abc)
{
    struct dcs FAR *d = dptr(h);
    int t = d ? font_tt(d->font, 0) : -1;
    WORD c;
    if (t < 0)
        return 0;                       /* wie Windows: nur TrueType    */
    for (c = first; c <= last && c < 256; c++, abc += 3) {
        tt_abc(t, (BYTE)c, abc);
        abc[0] = DSX(d, abc[0]);
        abc[1] = DSX(d, abc[1]);
        abc[2] = DSX(d, abc[2]);
    }
    return 1;
}
/* fuer g16y.c: Schrift des DC (-1 = eingebaute), Geraet -> logisch */
int dc_tt(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d ? font_tt(d->font, 0) : -1;
}
short dc_log(HDC h, short v, int senkrecht)
{
    struct dcs FAR *d = dptr(h);
    return !d ? v : senkrecht ? DSY(d, v) : DSX(d, v);
}
/* Pfade fuer Win32 (g16x.c): Text s als Angaben fuer w32gdi.dll. o: Punkt auf
   der Grundlinie (x, y), Pixelgroesse, Schnitt, Dateiname (80 Byte), n
   Vorschuebe, alles in Geraetepunkten. 0 = keine TrueType-Schrift */
int tt_quelle(int i, WORD FAR *o);
int dc_pathtext(HDC h, short x, short y, LPCSTR s, WORD n, const short FAR *dx, WORD FAR *o)
{
    struct dcs FAR *d = dptr(h);
    int t = d ? font_tt(d->font, 0) : -1;
    short w = 0, k;
    WORD i;
    if (t < 0 || !tt_quelle(t, o + 2))
        return 0;
    if (d->talign & 1) {
        x = d->cx; y = d->cy;
    }
    for (i = 0; i < n; i++) {
        k = dx ? LX(d, x + dx[i]) - LX(d, x) : (short)tt_adv(t, (BYTE)s[i]);
        o[44 + i] = k;
        w += k;
    }
    k = LX(d, x);
    if ((d->talign & 6) == 2)
        k -= w;
    else if ((d->talign & 6) == 6)
        k -= w / 2;
    o[0] = k;
    k = LY(d, y);
    if ((d->talign & 24) == 0)
        k += tt_metrics(t)->asc;
    else if ((d->talign & 24) == 8)
        k -= tt_metrics(t)->height - tt_metrics(t)->asc;
    o[1] = k;
    if (d->talign & 1)
        d->cx += (d->talign & 6) == 2 ? -DSX(d, w) : (d->talign & 6) == 6 ? 0 : DSX(d, w);
    return 1;
}
/* Umrisse, Unterschneidung, Schriftdaten: g16y.c */
/* Masse, die ein Programm an einer Bitmap ablegt (0,1 mm) */
BOOL API GetBitmapDimensionEx(HBITMAP b, SIZE FAR *s)
{
    WORD i = OI(b);
    if (b < 0x6000u || i >= NOBJ || ob[i].type != OB_BITMAP)
        return 0;
    s->cx = LOWORD(bm_dim[i]);
    s->cy = HIWORD(bm_dim[i]);
    return 1;
}
BOOL API SetBitmapDimensionEx(HBITMAP b, short x, short y, SIZE FAR *s)
{
    SIZE o;
    if (!GetBitmapDimensionEx(b, &o))
        return 0;
    bm_dim[OI(b)] = MAKELONG(x, y);
    if (s) *s = o;
    return 1;
}
DWORD API SetBitmapDimension(HBITMAP b, short x, short y)
{
    SIZE o;
    return SetBitmapDimensionEx(b, x, y, &o) ? MAKELONG(o.cx, o.cy) : 0;
}

/* Paletten: eine Palette merkt sich ihre Eintraege; mit 256 Farben bildet
   RealizePalette sie auf die Systempalette ab (pal.c), sonst ohne Wirkung */
#define NPAL 64                         /* auch in pal.c; 5800h + i * 4  */
#define HPAL(i) ((WORD)(0x5800u + ((i) << 2)))
static WORD __far pal_sel[NPAL];
static BYTE __far pal_rz[NPAL];         /* schon einmal realisiert       */
/* DEFAULT_PALETTE von Windows 3.1: 20 Eintraege (RGB, R_PAL) */
static const DWORD __far def_pal[20] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL, 0x800000UL, 0x800080UL,
    0x808000UL, 0xC0C0C0UL, 0xC0DCC0UL, 0xF0CAA6UL, 0xF0FBFFUL, 0xA4A0A0UL,
    0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL, 0xFF0000UL, 0xFF00FFUL,
    0xFFFF00UL, 0xFFFFFFUL
};
WORD API CreatePalette(const void FAR *lp)
{
    WORD i, n = ((const WORD FAR *)lp)[1];
    if (*(const WORD FAR *)lp != 0x300 || !n)   /* Windows 3.1: nur 300h, */
        return 0;                               /* mind. 1 Eintrag (R_PAL) */
    for (i = 0; i < NPAL && pal_sel[i]; i++)
        ;
    if (i == NPAL || n > 256 || (pal_sel[i] = seg_new(4 + n * 4)) == 0)
        return 0;
    fmemcpy(MKFP(pal_sel[i], 0), lp, 4 + n * 4);
    pal_touch();
    pal_rz[i] = 0;
    return HPAL(i);
}
WORD API GetPaletteEntries(WORD hp, WORD start, WORD n, void FAR *out)
{
    WORD i = (hp - 0x5800u) >> 2, cnt;
    BYTE FAR *o = out;
    if (hp == GetStockObject(15) || i >= NPAL || !pal_sel[i]) {
        for (i = 0; i < n && start + i < 20; i++) {     /* DEFAULT_PALETTE */
            DWORD c = def_pal[start + i];               /* (R_PAL)        */
            o[i * 4] = (BYTE)c; o[i * 4 + 1] = (BYTE)(c >> 8);
            o[i * 4 + 2] = (BYTE)(c >> 16); o[i * 4 + 3] = 0;
        }
        return i;
    }
    cnt = *(WORD FAR *)MKFP(pal_sel[i], 2);
    if (start >= cnt)
        return 0;
    if (n > cnt - start)
        n = cnt - start;
    fmemcpy(out, MKFP(pal_sel[i], 4 + start * 4), n * 4);
    return n;
}
/* GetObject auf eine Palette: Zahl der Eintraege (-1 = keine Palette) */
short pal_count(WORD hp)
{
    WORD i = (hp - 0x5800u) >> 2;
    if (hp == GetStockObject(15))
        return 20;
    if (i >= NPAL || !pal_sel[i])
        return -1;
    return *(WORD FAR *)MKFP(pal_sel[i], 2);
}
/* aus DeleteObject: Paletten gehoeren nicht zu den GDI-Objekten */
int pal_delete(WORD hp)
{
    WORD i = (hp - 0x5800u) >> 2;
    if ((hp & 0xFF00u) != 0x5800u || i >= NPAL || !pal_sel[i])
        return 0;
    seg_del(pal_sel[i]);
    pal_sel[i] = 0;
    if (pal_drop(i))                    /* war im Vordergrund realisiert */
        user_palchg(0);
    return 1;
}
/* gewaehlte Palette je DC (fern: DGROUP ist voll) - nur fuer
   DIB_PAL_COLORS (StretchDIBits/CreateDIBitmap, WinG TIMEWING) */
#define NDCP NDC                        /* Platz = Platz des DC          */
static struct { HDC dc; WORD hp; BYTE bg; } __far dcp[NDCP];
static BYTE __far dcp_on;               /* einer belegt                  */
WORD API SelectPalette(HDC h, WORD hp, BOOL bg)
{
    WORD i = (BYTE)h >> 2, o = GetStockObject(15);
    if (GXMF(h))                        /* Metadatei: CREATEPALETTE +
                                           SELECTPALETTE                 */
        return gx_rgnop(h, 0x0234, hp, 0);
    if ((h & 0xF003u) != 0x7000u)
        return 0;
    if (dcp[i].dc == h)
        o = dcp[i].hp;
    dcp[i].dc = h;
    dcp_on = 1;
    dcp[i].hp = hp;
    dcp[i].bg = (BYTE)(bg != 0);
    return o;
}
/* Nummer der in DC h gewaehlten eigenen Palette, oder -1 */
static int dc_palj(HDC h)
{
    WORD i = (BYTE)h >> 2, j;
    if (!h || dcp[i].dc != h)
        return -1;
    j = (dcp[i].hp - 0x5800u) >> 2;
    if ((dcp[i].hp & 0xFF00u) != 0x5800u || j >= NPAL || !pal_sel[j])
        return -1;
    return (int)j;
}
/* Zahl der Eintraege der in DC h gewaehlten Palette (0 = keine) */
static WORD dc_palcnt(HDC h)
{
    int j = dc_palj(h);
    return j < 0 ? 0 : *(WORD FAR *)MKFP(pal_sel[j], 2);
}
/* Farbe des Paletteneintrags k der in DC h gewaehlten Palette, oder -1 */
/* Systempalette mit 16 Farben in der Reihenfolge von Windows 3.1 */
static const DWORD __far sys16[16] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL, 0x800000UL, 0x800080UL,
    0x808000UL, 0xC0C0C0UL, 0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL,
    0xFF0000UL, 0xFF00FFUL, 0xFFFF00UL, 0xFFFFFFUL
};
static long dc_palrgb(HDC h, WORD k)
{
    int j = dc_palj(h);
    DWORD e;
    if (j < 0)                          /* keine eigene: DEFAULT_PALETTE */
        return k < 20 ? (long)def_pal[k] : -1;
    if (k >= *(WORD FAR *)MKFP(pal_sel[j], 2))
        return -1;
    e = *(DWORD FAR *)MKFP(pal_sel[j], 4 + k * 4);
    if ((e & 0x02000000UL) && !b8 && !hc)  /* PC_EXPLICIT: Platz der     */
        return sys16[(WORD)e & 15];        /* Systempalette (R_PAL Explizit,
                                              SDK-Beispiele PALETTE/MYPAL) */
    return e & 0xFFFFFFUL;
}
void gdi_dcpal_drop(HDC h)
{
    if (dcp_on && dcp[(BYTE)h >> 2].dc == h)
        dcp[(BYTE)h >> 2].dc = 0;
}
/* Vordergrund: Eintraege belegen freie Plaetze der Systempalette (Hardware-
   DAC), Hintergrund (SelectPalette bg): naechste vorhandene Farbe. Danach
   WM_PALETTECHANGED an die obersten Fenster (user_palchg) */
WORD API RealizePalette(HDC h)
{
    int j;
    WORD i, r;
    struct dcs FAR *d = dptr(h);
    if (gx_hook && gx_rec(h, 0x0035, 0, 0) == 2)
        return 1;
    j = dc_palj(h);
    if (j >= 0)
        pal_rz[j] = 1;                  /* erst danach wirkt AnimatePalette */
    if (j < 0 || !b8 || hc || !d)
        return 0;
    i = (BYTE)h >> 2;
    r = pal_realize((WORD)j, (BYTE FAR *)MKFP(pal_sel[j], 4),
                    *(WORD FAR *)MKFP(pal_sel[j], 2),
                    (BYTE)(dcp[i].bg || !user_palfg(d->hwnd)));
    if (pal_syschg)                     /* Systempalette geaendert      */
        user_palchg(d->hwnd);
    return r;
}

/* PowerPoint 4: Paletten aendern (im 16-Farben-Bild ohne Wirkung auf die
   Anzeige - nur die gemerkten Eintraege) */
static BYTE FAR *pal_rd(WORD hp, WORD FAR * FAR *cnt)     /* nur lesen */
{
    WORD i = (hp - 0x5800u) >> 2;
    if ((hp & 0xFF00u) != 0x5800u || i >= NPAL || !pal_sel[i])
        return 0;
    *cnt = MKFP(pal_sel[i], 2);
    return MKFP(pal_sel[i], 4);
}
static BYTE FAR *pal_ent(WORD hp, WORD FAR * FAR *cnt)
{
    pal_touch();                        /* der Aufrufer aendert sie wohl */
    return pal_rd(hp, cnt);
}
WORD API SetPaletteEntries(WORD hp, WORD start, WORD n, const void FAR *in)
{
    WORD FAR *cnt;
    BYTE FAR *e = pal_ent(hp, &cnt);
    if (!e || start >= *cnt)
        return 0;
    if (n > *cnt - start)
        n = *cnt - start;
    fmemcpy(e + start * 4, in, n * 4);
    return n;
}
/* nur Eintraege mit PC_RESERVED; realisiert: sofort im DAC (pal.c) */
void API AnimatePalette(WORD hp, WORD start, WORD n, const void FAR *in)
{
    WORD FAR *cnt;
    BYTE FAR *e = pal_ent(hp, &cnt);
    if (!e || start >= *cnt || !pal_rz[(hp - 0x5800u) >> 2])
        return;                         /* nie realisiert: nichts (R_PAL) */
    if (n > *cnt - start)
        n = *cnt - start;
    pal_anim((hp - 0x5800u) >> 2, e, start, n, in, (BYTE)(b8 && !hc));
}
BOOL API ResizePalette(WORD hp, WORD n)
{
    WORD i = (hp - 0x5800u) >> 2, s, o;
    WORD FAR *cnt;
    if (!pal_ent(hp, &cnt) || n > 256)
        return 0;
    o = *cnt;
    if ((s = seg_new(4 + n * 4)) == 0)
        return 0;
    fmemcpy(MKFP(s, 0), MKFP(pal_sel[i], 0), 4 + (o < n ? o : n) * 4);
    *(WORD FAR *)MKFP(s, 2) = n;
    seg_del(pal_sel[i]);
    pal_sel[i] = s;
    return 1;
}
/* die letzten Antworten, solange sich keine Palette aendert (pal_gen):
   PowerPoint nennt jede Farbe als PALETTERGB, rp() sucht sie je Pinsel und
   Textfarbe ueber alle 256 Eintraege (B23) */
extern WORD __far pal_gen;
static struct { DWORD c; WORD hp, gen, v; } __far np_c[16];
WORD API GetNearestPaletteIndex(WORD hp, DWORD c)
{
    WORD FAR *cnt;
    BYTE FAR *e = pal_rd(hp, &cnt);
    WORD i, n, best = 0, m;
    DWORD bd = 0xFFFFFFFFUL;
    if ((BYTE)(c >> 24) == 1)           /* PALETTEINDEX(k): k (R_PAL)    */
        return (WORD)c;
    c &= 0xFFFFFFUL;                    /* nur die Farbe zaehlt          */
    m = ((BYTE)c ^ (BYTE)(c >> 8) ^ (BYTE)(c >> 15)) & 15;
    if (e && np_c[m].gen == pal_gen && np_c[m].c == c && np_c[m].hp == hp)
        return np_c[m].v;
    n = e ? *cnt : 16;
    for (i = 0; i < n; i++) {
        DWORD p = e ? MAKELONG(e[i * 4] | (WORD)e[i * 4 + 1] << 8, e[i * 4 + 2])
                    : pal_rgb((BYTE)i);
        short dr = (short)(BYTE)p - (short)(BYTE)c;
        short dg = (short)(BYTE)(p >> 8) - (short)(BYTE)(c >> 8);
        short db = (short)(BYTE)(p >> 16) - (short)(BYTE)(c >> 16);
        /* Quadrate bis 65025 passen in 16 Bit ohne Vorzeichen; PowerPoint
           fragt je Folie Dutzende Farben ab, jede ueber 256 Eintraege  */
        DWORD d = (DWORD)(WORD)(dr * dr) + (WORD)(dg * dg) + (WORD)(db * db);
        if (d < bd) {
            bd = d; best = i;
            if (!d)
                break;
        }
    }
    if (e) {
        np_c[m].c = c; np_c[m].hp = hp; np_c[m].gen = pal_gen; np_c[m].v = best;
    }
    return best;
}
short API UpdateColors(HDC h) { (void)h; return 0; }

static int vid_dib(HDC hd, short x, short y, short w, short h, short xs, short ys,
                   const BYTE FAR *bits, const BYTE FAR *bi, WORD use);
/* DIB auf ein Ziel strecken: ueber eine Bitmap und StretchBlt (die Zeilen
   des DIB stehen von unten nach oben) */
short API StretchDIBits(HDC hd, short x, short y, short w, short h,
                        short xs, short ys, short ws, short hs,
                        const void FAR *bits, const void FAR *bi, WORD use, DWORD rop)
{
    HBITMAP b;
    HDC m;
    HGDIOBJ o;
    short bh;
    if (!bi || !bits)
        return 0;
    if (prn_sdib(hd, x, y, w, h, xs, ys, ws, hs, bits, bi, use, rop))
        return hs;
    if (rop == 0x00CC0020UL && w == ws && h == hs && vid_dib(hd, x, y, w, h, xs, ys, bits, bi, use))
        return hs;
    bh = ((const short FAR *)bi)[*(const WORD FAR *)bi == 12 ? 3 : 4];
    if (bh < 0) bh = -bh;
    {
        struct dcs FAR *d = dptr(hd);
        struct bmp FAR *t;
        b = cdib(hd, bi, 4, bits, bi, use,
                 (BYTE)(d && d->mem && (t = bptr(d->bmo)) != 0 && t->np == 1 ? 1 : NPC));
    }
    if (!b)
        return 0;
    m = CreateCompatibleDC(hd);
    o = SelectObject(m, b);
    StretchBlt(hd, x, y, w, h, m, xs, bh - ys - hs, ws, hs, rop);
    SelectObject(m, o);
    DeleteDC(m);
    DeleteObject(b);
    return hs;
}
/* DIB 1:1 aufs Ziel (PowerPoint 4); in Baendern: die Daten enthalten
   nur die Zeilen start..start+n-1 (von unten gezaehlt) - Kopf mit dieser
   Hoehe kopieren, Quelle um start verschieben */
short API SetDIBitsToDevice(HDC hd, short x, short y, short w, short h,
                            short xs, short ys, WORD start, WORD n,
                            const void FAR *bits, const void FAR *bi, WORD use)
{
    const BYTE FAR *b = bi;
    DWORD sz, hgt;
    WORD hs, nc, k;
    BYTE FAR *c;
    if (!bi || !bits || !n)
        return 0;
    sz = *(const DWORD FAR *)b;
    if (sz < 40) {                              /* BITMAPCOREHEADER: ganz */
        StretchDIBits(hd, x, y, w, h, xs, ys, w, h, bits, bi, use, 0x00CC0020UL);
        return n;
    }
    hgt = *(const DWORD FAR *)(b + 8);
    /* RLE kennt keine Baender: immer das ganze Bild */
    if ((long)hgt < 0 || b[16] || (start == 0 && n >= (WORD)hgt)) {
        StretchDIBits(hd, x, y, w, h, xs, ys, w, h, bits, bi, use, 0x00CC0020UL);
        return n;
    }
    nc = *(const WORD FAR *)(b + 32);
    if (!nc && b[14] <= 8)
        nc = 1 << b[14];
    k = (WORD)sz + nc * (use == 1 ? 2 : 4);
    if ((hs = seg_new(k)) == 0)
        return 0;
    c = MKFP(hs, 0);
    fmemcpy(c, bi, k);
    *(DWORD FAR *)(c + 8) = n;
    *(DWORD FAR *)(c + 20) = 0;                 /* biSizeImage           */
    StretchDIBits(hd, x, y, w, h, xs, ys - (short)start, w, h, bits, c, use, 0x00CC0020UL);
    seg_del(hs);
    return n;
}
/* ---- GetDIBits und DIB-Abschnitte ------------------------------------
   Punkt einer Bitmap als PIX (wie getpx, aber ohne Ziel umzustellen) */
static PIX bm_px(struct bmp FAR *b, WORD x, WORD y)
{
    BYTE m = 0x80 >> (x & 7), c = 0, p;
    WORD o = y * b->pitch + (x >> 3);
    if (b->np >= 16)
        return DGET(b->np, bmrow(b, y), x);
    if (b->np == 8)
        return bmrow(b, y)[x];
    if (b->np == 1)
        return (bpl(b, 0)[o] & m) ? PWHITE : 0;
    for (p = 0; p < 4; p++)
        if (bpl(b, p)[o] & m)
            c |= 1 << p;
    return c;
}
/* Punktwert -> Nummer der Farbtabelle, die GetDIBits schreibt (1 Bit:
   schwarz/weiss, 4 Bit: die 16 Grundfarben, 8 Bit: Palette pal_rgb) */
static BYTE px_idx(struct bmp FAR *b, PIX v, WORD bpp)
{
    BYTE c;
    if (b->np == 1)
        c = v ? 15 : 0;
    else if (b->np >= 16)
        c = rgb2c(px_rgb16(v));
    else
        c = (BYTE)v;
    if (bpp == 1)
        return b->np == 1 ? (BYTE)(v != 0) : pmono(XC(c));
    if (bpp == 4 && c > 15)
        c = i16[c];
    if ((bpp == 4 || (bpp == 8 && b->np == 4)) && (c == 7 || c == 8))
        c ^= 15;                        /* 7 <-> 8, s. GetDIBits         */
    if (bpp == 8 && b->np == 8)         /* Windows-Platz (pal.c)         */
        c = pal_h2w(c);
    return c;
}
static DWORD bm_rgb(struct bmp FAR *b, PIX v)
{
    if (b->np == 1)
        return v ? 0xFFFFFFUL : 0;
    if (b->np >= 16)
        return px_rgb16(v);
    return pal_rgb((BYTE)v);
}
static void dib_put(BYTE FAR *row, WORD x, WORD bpp, BYTE k)
{
    if (bpp == 1) {
        BYTE m = 0x80 >> (x & 7);
        if (k) row[x >> 3] |= m; else row[x >> 3] &= ~m;
    } else if (bpp == 4) {
        BYTE FAR *q = row + (x >> 1);
        *q = (x & 1) ? (BYTE)((*q & 0xF0) | (k & 15)) : (BYTE)((*q & 15) | (k << 4));
    } else
        row[x] = k;
}
static BYTE dib_get(const BYTE FAR *row, WORD x, WORD bpp)
{
    if (bpp == 1) return (BYTE)((row[x >> 3] >> (7 - (x & 7))) & 1);
    if (bpp == 4) return (BYTE)((x & 1) ? row[x >> 1] & 15 : row[x >> 1] >> 4);
    return row[x];
}

/* Bitmap -> DIB (1/4/8/24 Bit). bits = 0: nur den Kopf fuellen. Zeilen
   start..start+n-1 von unten (bzw. von oben bei negativer Hoehe). */
short API GetDIBits(HDC hd, HBITMAP hb, WORD start, WORD n, void FAR *bits,
                    void FAR *bi, WORD use)
{
    struct bmp FAR *b = bptr(hb);
    BYTE FAR *h = bi;
    BYTE core;
    WORD bpp, lp, y, x, i, ncol, td = 0;
    long hh;
    BYTE tab = 1;                       /* Farbtabelle schreiben         */
    if (!b || !h)
        return 0;
    if (dsn)
        ds_src(hb, 0, 0x7FFF);
    core = *(WORD FAR *)h == 12;
    bpp = core ? *(WORD FAR *)(h + 10) : *(WORD FAR *)(h + 14);
    if (core) {
        *(WORD FAR *)(h + 4) = b->w;
        *(WORD FAR *)(h + 6) = b->h;
        *(WORD FAR *)(h + 8) = 1;
    } else {
        hh = *(long FAR *)(h + 8);
        td = hh < 0;
        *(long FAR *)(h + 4) = b->w;
        *(long FAR *)(h + 8) = td ? -(long)b->h : (long)b->h;
        *(WORD FAR *)(h + 12) = 1;
    }
    if (!bpp) {                         /* Format der Bitmap erfragen:   */
        bpp = b->np == 1 ? 1 : b->np == 4 ? 4 : b->np == 8 ? 8 : 24;
        if (!core) *(WORD FAR *)(h + 14) = bpp; else *(WORD FAR *)(h + 10) = bpp;
        if (!bits)                      /* nur der Kopf (Puffer oft ohne */
            tab = 0;                    /* Platz fuer die Farbtabelle)   */
    }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24)
        return 0;
    lp = (WORD)((((DWORD)b->w * bpp + 31) >> 5) << 2);
    if (!core) {
        *(DWORD FAR *)(h + 16) = 0;     /* BI_RGB                        */
        *(DWORD FAR *)(h + 20) = mulw(lp, b->h);
        *(DWORD FAR *)(h + 32) = 0;
        *(DWORD FAR *)(h + 36) = 0;
    }
    ncol = bpp <= 8 && tab ? 1u << bpp : 0;
    for (i = 0; i < ncol; i++) {        /* Farbtabelle                   */
        BYTE FAR *e = h + (core ? 12 : *(WORD FAR *)h);
        /* 4 Bit: Reihenfolge der DIB-Farbtabelle von Windows 3.1 (7 =
           Dunkelgrau 808080h, 8 = Hellgrau C0C0C0h, R_GDI) - umgekehrt
           als bei den Bildschirmfarben */
        BYTE sw = (bpp == 4 || (bpp == 8 && b->np == 4)) && (i == 7 || i == 8);
        BYTE w8 = bpp == 8 && b->np == 8;   /* Windows-Plaetze (pal.c)   */
        DWORD c = bpp == 1 ? (i ? 0xFFFFFFUL : 0) :
                  pal_rgb((BYTE)(sw ? i ^ 15 : w8 ? pal_w2h((BYTE)i) : i));
        if (use == 1) {                 /* DIB_PAL_COLORS (R_PAL):       */
            int j = dc_palj(hd);
            WORD k = i, n;
            if (j >= 0 && b->np == 4 && i < 16)     /* naechster Eintrag */
                k = GetNearestPaletteIndex(HPAL(j), c);
            else if (j >= 0 && w8) {    /* Eintrag auf diesem Platz, sonst 0 */
                n = *(WORD FAR *)MKFP(pal_sel[j], 2);
                for (k = 0; k < n && pal_map((WORD)j, k) != pal_w2h((BYTE)i); k++)
                    ;
                if (k == n)
                    k = 0;
            }
            ((WORD FAR *)e)[i] = k;
            continue;
        }
        e += i * (core ? 3 : 4);
        e[0] = (BYTE)(c >> 16); e[1] = (BYTE)(c >> 8); e[2] = (BYTE)c;
        if (!core) e[3] = 0;
    }
    if (!bits)
        return (short)b->h;
    if (start >= b->h)
        return 0;
    if (n > b->h - start)
        n = b->h - start;
    for (i = 0; i < n; i++) {
        /* Puffer ueber 64 KB: Kacheln im Abstand 8, eine Zeile ueber die
           Kachelgrenze geht ueber ein eigenes Segment (6.8; vorher lief
           alles ab 64 KB wieder an den Anfang) */
        DWORD l = (DWORD)OFFOF(bits) + mulw(i, lp);
        BYTE FAR *ziel = MKFP(SELOF(bits) + (WORD)(l >> 16) * 8, (WORD)l);
        BYTE FAR *row = ziel;
        WORD a = (WORD)l + (DWORD)lp > 0x10000UL ? (WORD)(0x10000UL - (WORD)l) : 0, ts = 0;
        if (a) {
            if (!(ts = seg_new(lp)))
                return (short)i;
            row = MKFP(ts, 0);
            fmemset(row, 0, lp);
        }
        y = td ? start + i : b->h - 1 - (start + i);
        for (x = 0; x < b->w; x++) {
            PIX v = bm_px(b, x, y);
            if (bpp == 24) {
                DWORD c = bm_rgb(b, v);
                row[x * 3] = (BYTE)(c >> 16);
                row[x * 3 + 1] = (BYTE)(c >> 8);
                row[x * 3 + 2] = (BYTE)c;
            } else
                dib_put(row, x, bpp, px_idx(b, v, bpp));
        }
        if (a) {
            fmemcpy(ziel, row, a);
            fmemcpy(MKFP(SELOF(ziel) + 8, 0), row + a, lp - a);
            seg_del(ts);
        }
    }
    return (short)n;
}

/* CreateDIBSection (GDI.489, nur Windows 95; WinG hat eigene WING.DLL): das
   Programm schreibt die Bits selbst, GDI zeichnet in die Bitmap. Bei uns
   liegt jede Bitmap im Format des Bildschirms (Ebenen bzw. Nummern) -
   daher bekommt der Abschnitt ein eigenes Segment im DIB-Format (Kopf +
   Farbtabelle + Bits, bis 64 KB), abgeglichen an festen Stellen:
   - vor dem Zeichnen in die Bitmap (tgt) und vor jedem BitBlt aus ihr:
     Bits -> Bitmap, solange die Bitmap nicht neuer ist (ds_in);
   - gezeichnet: Bitmap neuer (dirty), zurueck in die Bits bei GetMessage,
     PeekMessage, Yield und GetDIBits (gdi_dsflush). Dort bleibt jeder
     Punkt unveraendert, dessen Bitmap-Wert noch zu seinem DIB-Wert passt
     - so gehen Farben, die die 16 Grundfarben nicht kennen, nicht
     verloren, nur wirklich Gezeichnetes wird ersetzt (naechste Farbe der
     Tabelle). Wie bei Win32 (GdiFlush) sieht das Programm Gezeichnetes
     erst nach dem Abgleich;
   - was das Programm seit dem letzten GDI-Aufruf selbst geschrieben hat,
     gilt (ds_sync vergleicht mit dem Abzug ssel);
   - abgeglichen werden nur die Zeilen, die der Aufruf beruehrt (DS_ROWS,
     y0/y1): ein TextOut kostete sonst das ganze Bild. */
#pragma code_seg("acq_TEXT")            /* GDI2_TEXT ist voll           */
#define NDS 16
static struct dsec {
    HGDIOBJ bm;
    WORD sel, bsel, ssel, w, h, bpp, ncol, lp; /* Kopf, Bits, Abzug der Bits */
    BYTE td, use, dirty, tiled;          /* tiled: Bits in Kacheln (g_huge) */
    short y0, y1;                        /* dirty: diese Zeilen der Bitmap  */
    DWORD flat;                          /* Win32: Bits im Fenster des Pro- */
    WORD fsel;                           /* gramms (dessen Datenselektor)   */
} __far dsv[NDS];
/* gui/w32thk.asm, gui/w32.c; nur fuer Abschnitte eines Win32-Programms */
void __cdecl __far w32_cpy(WORD sel, DWORD off, void FAR *p, WORD n, WORD out);
void w32_dsfree(WORD sel, DWORD p);
/* Bits ueber 64 KB (WinG-Puffer in Fenstergroesse) liegen wie GlobalAlloc
   in Kacheln im Abstand __AHINCR (8); eine Zeile ueber die Kachelgrenze
   geht ueber ds_rb (ds_rowput schreibt sie zurueck) */
static BYTE __far ds_rb[4096], __far ds_rs[4096];
static BYTE FAR *ds_rowx(struct dsec FAR *q, WORD sel, BYTE FAR *buf, WORD r)
{
    DWORD l = mulw(r, q->lp);
    WORD sl = sel + (WORD)(l >> 16) * 8, o = (WORD)l, a;
    if (!sel) {                         /* Win32: Zeile aus dem Fenster  */
        w32_cpy(q->fsel, q->flat + l, buf, q->lp, 0);
        return buf;
    }
    if ((DWORD)o + q->lp <= 0x10000UL)
        return (BYTE FAR *)MKFP(sl, o);
    a = (WORD)(0x10000UL - o);
    fmemcpy(buf, MKFP(sl, o), a);
    fmemcpy(buf + a, MKFP(sl + 8, 0), q->lp - a);
    return buf;
}
#define ds_row(q, r) ds_rowx(q, (q)->bsel, ds_rb, r)  /* r: Zeile der Datei */
static void ds_rowput(struct dsec FAR *q, WORD r, BYTE FAR *p)
{
    DWORD l = mulw(r, q->lp);
    WORD sl = q->bsel + (WORD)(l >> 16) * 8, o = (WORD)l, a;
    if (p != ds_rb)
        return;
    if (q->flat) {
        w32_cpy(q->fsel, q->flat + l, p, q->lp, 1);
        return;
    }
    a = (WORD)(0x10000UL - o);
    fmemcpy(MKFP(sl, o), ds_rb, a);
    fmemcpy(MKFP(sl + 8, 0), ds_rb + a, q->lp - a);
}
/* Bits kopieren bzw. nullen (Kachel fuer Kachel; src 0 = nullen) */
static void ds_copy(WORD dst, WORD src, DWORD n)
{
    WORD k;
    for (k = 0; n; k++) {
        WORD c = n > 0x8000UL ? 0x8000 : (WORD)n;
        WORD o = (k & 1) ? 0x8000 : 0;
        if (src)
            fmemcpy(MKFP(dst + (k >> 1) * 8, o), MKFP(src + (k >> 1) * 8, o), c);
        else
            fmemset(MKFP(dst + (k >> 1) * 8, o), 0, c);
        n -= c;
    }
}
static BYTE __far ds_map[256];
static PIX __far ds_ex[256];            /* DIB-Nummer -> Punktwert       */
static int ds_find(HGDIOBJ o)
{
    int i;
    for (i = 0; i < NDS; i++)
        if (dsv[i].sel && dsv[i].bm == o)
            return i;
    return -1;
}
/* Abzug der Bits (ssel) */
static void ds_snap(struct dsec FAR *q)
{
    DWORD l, n = mulw(q->lp, q->h);
    WORD k;
    if (!q->flat) {
        ds_copy(q->ssel, q->bsel, n);
        return;
    }
    for (l = 0; l < n; l += k) {
        k = n - l > 0x8000UL ? 0x8000 : (WORD)(n - l);
        w32_cpy(q->fsel, q->flat + l, MKFP(q->ssel + (WORD)(l >> 16) * 8, (WORD)l), k, 0);
    }
}
/* Kopf lesen: Abbildung Nummer -> Farbe der Bitmap (wie CreateDIBitmap) */
static void ds_hdr(struct dsec FAR *q)
{
    WORD w, h, bpp, i;
    const BYTE FAR *hd = MKFP(q->sel, 0);
    dib_pal = q->use == 1;
    gdi_dibhdr(hd, &w, &h, &bpp, ds_map);
    dib_rle = 0;
    if (q->use == 1) {                  /* DIB_PAL_COLORS                */
        for (i = 0; i < q->ncol; i++) {
            WORD k = *(const WORD FAR *)(hd + *(const WORD FAR *)hd + i * 2);
            ds_map[i] = (BYTE)(b8 ? k : k & 15);
        }
        dm16for = 0;
    }
}
/* Bits -> Bitmap, Zeilen y0..y1 (von oben, hier schon beschnitten)      */
static void ds_inr(int i, short y0, short y1)
{
    struct dsec FAR *q = &dsv[i];
    struct bmp FAR *b = bptr(q->bm);
    WORD r, r1;
    if (!b || y0 >= y1)
        return;
    ds_hdr(q);
    r = q->td ? y0 : q->h - y1;
    r1 = r + (y1 - y0);
    if (!q->tiled && !q->flat) {
        dib_rows(b, q->w, q->h, q->bpp, ds_map, ds_row(q, r), q->td, r, r1 - r);
        return;
    }
    for (; r < r1; r++)
        dib_rows(b, q->w, q->h, q->bpp, ds_map, ds_row(q, r), q->td, r, 1);
}
static void ds_in(int i) { ds_inr(i, 0, dsv[i].h); }
/* Zeile fr der Datei in den Abzug                                       */
static void ds_snaprow(struct dsec FAR *q, WORD fr, const BYTE FAR *row)
{
    DWORD l = mulw(fr, q->lp);
    WORD sl = q->ssel + (WORD)(l >> 16) * 8, o = (WORD)l;
    WORD a = (DWORD)o + q->lp > 0x10000UL ? (WORD)(0x10000UL - o) : q->lp;
    fmemcpy(MKFP(sl, o), row, a);
    if (a < q->lp)
        fmemcpy(MKFP(sl + 8, 0), row + a, q->lp - a);
}
static void ds_sync(int i, short y0, short y1);
/* Zeilen y0..y1 zum Zeichnen vorbereiten: Bits -> Bitmap und Abzug      */
static void ds_open(int i, short y0, short y1)
{
    struct dsec FAR *q = &dsv[i];
    short y;
    ds_inr(i, y0, y1);
    if (!q->ssel)
        return;
    if (y0 == 0 && y1 == (short)q->h) {
        ds_snap(q);
        return;
    }
    for (y = y0; y < y1; y++) {
        WORD fr = q->td ? y : q->h - 1 - y;
        ds_snaprow(q, fr, ds_row(q, fr));
    }
}
/* GDI zeichnet in den Abschnitt (Zeilen ds_y0..ds_y1): vorher Bits ->
   Bitmap und ein Abzug der Bits - was das Programm danach selbst schreibt,
   erkennt ds_out daran und behaelt es (WinG: PatBlt zum Loeschen, dann
   eigene Punkte). Alle Zeilen abzugleichen kostete bei einem Puffer in
   Fenstergroesse je TextOut Sekunden (Monopoly, 486DX/33) */
static void ds_dst(HGDIOBJ o)
{
    int i = ds_find(o);
    struct dsec FAR *q;
    short y0 = ds_y0, y1 = ds_y1, all;
    if (i < 0)
        return;
    q = &dsv[i];
    all = !y0 && !y1;
    if (all)
        y1 = (short)q->h;
    if (y0 < 0)
        y0 = 0;
    if (y1 > (short)q->h)
        y1 = (short)q->h;
    if (y0 >= y1)
        return;
    if (q->dirty) {
        if (!all)
            ds_sync(i, y0 > q->y0 ? y0 : q->y0, y1 < q->y1 ? y1 : q->y1);
        if (y0 < q->y0) {
            ds_open(i, y0, q->y0);
            q->y0 = y0;
        }
        if (y1 > q->y1) {
            ds_open(i, q->y1, y1);
            q->y1 = y1;
        }
        return;
    }
    if (!q->ssel) {
        DWORD sz = mulw(q->lp, q->h);
        q->ssel = q->tiled ? g_huge(sz) : seg_new((WORD)sz);
        if (q->ssel && q->tiled)
            q->ssel |= 7;
    }
    ds_open(i, y0, y1);
    q->y0 = y0;
    q->y1 = y1;
    q->dirty = 1;
}
static void ds_out(int i);
/* Quelle eines BitBlt: Gezeichnetes erst in die Bits, dann die Bits
   (auch die des Programms) in die Bitmap */
static void ds_src(HGDIOBJ o, short y0, short y1)
{
    int i = ds_find(o);
    if (i < 0)
        return;
    if (dsv[i].dirty)
        ds_out(i);
    if (y0 < 0)
        y0 = 0;
    if (y1 > (short)dsv[i].h)
        y1 = (short)dsv[i].h;
    ds_inr(i, y0, y1);
}
/* Punktwert, den dib_fill aus Nummer k bzw. Farbe rgb macht */
static PIX ds_pix(struct bmp FAR *b, BYTE c, PIX hcv)
{
    if (b->np >= 16) return hcv;
    if (b->np == 8) return c;
    if (b->np == 1) return monob[c] ? PWHITE : 0;
    return c > 15 ? i16[c] : c;
}
/* Zeilen y0..y1 der Bitmap in die Bits; map: Abbildung neu bestimmen    */
static void ds_outr(int i, WORD y0, WORD y1, BYTE map)
{
    struct dsec FAR *q = &dsv[i];
    struct bmp FAR *b = bptr(q->bm);
    const BYTE FAR *hd = MKFP(q->sel, 0);
    const BYTE FAR *ct = hd + *(const WORD FAR *)hd;
    BYTE core = *(const WORD FAR *)hd == 12;
    WORD x, y, k, j;
    if (map) {
        ds_hdr(q);
        for (k = 0; k < q->ncol; k++)
            ds_ex[k] = ds_pix(b, ds_map[k],
                              q->use != 1 && dmap16 ? dmap16[k] : XC(ds_map[k]));
    }
    for (y = y0; y < y1; y++) {
        WORD fr = q->td ? y : q->h - 1 - y;
        BYTE FAR *row = ds_row(q, fr);
        const BYTE FAR *snap = q->ssel ? ds_rowx(q, q->ssel, ds_rs, fr) : 0;
        for (x = 0; x < q->w; x++) {
            PIX v = bm_px(b, x, y);
            if (q->bpp == 24) {
                BYTE FAR *e = row + x * 3;
                DWORD c = (DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16);
                if (snap && (e[0] != snap[x * 3] || e[1] != snap[x * 3 + 1] ||
                             e[2] != snap[x * 3 + 2]))
                    continue;           /* vom Programm geschrieben      */
                if (ds_pix(b, rgb2c(c), b->np >= 16 ? to565(c) : 0) == v)
                    continue;
                c = bm_rgb(b, v);
                e[0] = (BYTE)(c >> 16); e[1] = (BYTE)(c >> 8); e[2] = (BYTE)c;
                continue;
            }
            k = dib_get(row, x, q->bpp);
            if (k < q->ncol && ds_ex[k] == v)
                continue;
            if (snap && k != dib_get(snap, x, q->bpp))
                continue;               /* vom Programm geschrieben      */
            /* zuerst derselbe Platz wie in der Systempalette: bewegt das
               Programm seine Farben (AnimatePalette, Monopoly), war ein
               anderer mit gerade gleicher Farbe gleich darauf falsch */
            j = q->bpp == 8 && b->np == 8 ? pal_h2w((BYTE)v) : 0;
            if (j >= q->ncol || ds_ex[j] != v)
                for (j = 0; j < q->ncol && ds_ex[j] != v; j++)
                    ;
            if (j == q->ncol) {         /* naechste Farbe der Tabelle    */
                DWORD c = bm_rgb(b, v);
                long bd = 0x7FFFFFFFL, dd;
                WORD t;
                j = 0;
                for (t = 0; t < q->ncol; t++) {
                    const BYTE FAR *e = ct + t * (core ? 3 : 4);
                    DWORD f = q->use == 1 ? pal_rgb(ds_map[t]) :
                              (DWORD)e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16);
                    short dr = (short)(f & 0xFF) - (short)(c & 0xFF);
                    short dg = (short)((f >> 8) & 0xFF) - (short)((c >> 8) & 0xFF);
                    short db = (short)((f >> 16) & 0xFF) - (short)((c >> 16) & 0xFF);
                    dd = (long)dr * dr + (long)dg * dg + (long)db * db;
                    if (dd < bd) { bd = dd; j = t; }
                }
            }
            dib_put(row, x, q->bpp, (BYTE)j);
        }
        ds_rowput(q, fr, row);
    }
}
static void ds_out(int i)
{
    dsv[i].dirty = 0;
    if (bptr(dsv[i].bm))
        ds_outr(i, dsv[i].y0, dsv[i].y1, 1);
}
/* 1, wenn n Woerter verschieden sind */
BYTE ds_ne(const void FAR *a, const void FAR *b, WORD n);
#pragma aux ds_ne = "push ds" "mov ds, dx" "repe cmpsw" "pop ds" \
    "mov al, 0" "je gleich" "inc ax" "gleich:" \
    parm [dx si] [es di] [cx] value [al] modify exact [ax cx si di];
/* GDI zeichnet in die Zeilen y0..y1 eines Abschnitts, in dem schon etwas
   Gezeichnetes steht. Hat das Programm dort seitdem selbst geschrieben,
   gilt jetzt dessen Stand: erst Gezeichnetes in die Bits, dann die Bits in
   die Bitmap und den Abzug. Sonst hielt ds_out am Ende auch das neu
   Gezeichnete fuer aelter (Monopoly fuellt die Zeile eines Spielers selbst
   und schreibt den Namen mit TextOut: der Name fehlte) */
static void ds_sync(int i, short y0, short y1)
{
    struct dsec FAR *q = &dsv[i];
    struct bmp FAR *b = bptr(q->bm);
    BYTE map = 1;
    short y;
    if (!b || !q->ssel)
        return;
    for (y = y0; y < y1; y++) {
        WORD fr = q->td ? y : q->h - 1 - y;
        BYTE FAR *row = ds_row(q, fr);
        if (!ds_ne(row, ds_rowx(q, q->ssel, ds_rs, fr), q->lp >> 1))
            continue;
        ds_outr(i, y, y + 1, map);
        map = 0;
        row = ds_row(q, fr);
        dib_rows(b, q->w, q->h, q->bpp, ds_map, row, q->td, fr, 1);
        ds_snaprow(q, fr, row);
    }
}
void gdi_dsflush(void)
{
    int i;
    if (!dsn)
        return;
    for (i = 0; i < NDS; i++)
        if (dsv[i].sel && dsv[i].dirty)
            ds_out(i);
}
static void ds_drop(HGDIOBJ o)
{
    int i = ds_find(o);
    if (i < 0)
        return;
    seg_del(dsv[i].sel);
    if (dsv[i].flat)
        w32_dsfree(dsv[i].fsel, dsv[i].flat);
    else if (dsv[i].bsel && (!dsv[i].tiled || !g_hfree(dsv[i].bsel)))
        seg_del(dsv[i].bsel);
    if (dsv[i].ssel && (!dsv[i].tiled || !g_hfree(dsv[i].ssel)))
        seg_del(dsv[i].ssel);
    dsv[i].sel = 0;
    dsn--;
}
static DWORD ds_bits(HGDIOBJ o)
{
    int i = ds_find(o);
    return i < 0 ? 0 : (DWORD)dsv[i].bsel << 16;
}
/* Texte fern: DGROUP von GUI.EXE ist voll */
static const char __far ds_m1[] = "CreateDIBSection: Dateiabbildung nicht unterstuetzt, section ";
static const char __far ds_m2[] = "CreateDIBSection: Format nicht unterstuetzt, Bit ";
static const char __far ds_m3[] = "CreateDIBSection: Kopf zu gross oder Zeile ueber 4 KB, Kopf ";
static HBITMAP ds_new(const BYTE FAR *bi, WORD use, DWORD FAR *pbits, WORD fsel, DWORD flat);
HBITMAP API CreateDIBSection(HDC hd, const BYTE FAR *bi, WORD use,
                             DWORD FAR *pbits, WORD sec, DWORD off)
{
    (void)hd; (void)off;
    if (sec)
        glogfn(ds_m1, sec);
    return ds_new(bi, use, pbits, 0, 0);
}
/* Abschnitt eines Win32-Programms (gui/w32gdi.c): die Bits liegen genullt
   bei flat in seinem Fenster (Selektor fsel) */
HBITMAP gdi_dsnew(const BYTE FAR *bi, WORD use, WORD fsel, DWORD flat)
{
    return ds_new(bi, use, 0, fsel, flat);
}
/* Bits (flach) und BITMAPINFOHEADER dazu, 0: kein Abschnitt von Win32 */
DWORD gdi_dsflat(HGDIOBJ o, BYTE FAR *hd)
{
    int i = dsn ? ds_find(o) : -1;
    if (i < 0 || !dsv[i].flat)
        return 0;
    fmemcpy(hd, MKFP(dsv[i].sel, 0), *(const WORD FAR *)MKFP(dsv[i].sel, 0) == 12 ? 12 : 40);
    return dsv[i].flat;
}
/* Das Fenster fsel geht zu: seine Abschnitte haben keine Bits mehr */
void gdi_dsend(WORD fsel)
{
    int i;
    for (i = 0; dsn && i < NDS; i++)
        if (dsv[i].sel && dsv[i].flat && dsv[i].fsel == fsel) {
            dsv[i].flat = 0;
            ds_drop(dsv[i].bm);
        }
}
static HBITMAP ds_new(const BYTE FAR *bi, WORD use, DWORD FAR *pbits, WORD fsel, DWORD flat)
{
    struct dsec FAR *q;
    WORD hs, bpp, ncol, lp, w, hdr, i;
    long hh;
    BYTE core;
    DWORD sz;
    HBITMAP o;
    if (pbits)
        *pbits = 0;
    if (!bi)
        return 0;
    hs = *(const WORD FAR *)bi;
    core = hs == 12;
    w = *(const WORD FAR *)(bi + 4);
    hh = core ? *(const short FAR *)(bi + 6) : *(const long FAR *)(bi + 8);
    bpp = core ? *(const WORD FAR *)(bi + 10) : *(const WORD FAR *)(bi + 14);
    if ((bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24) ||
        (!core && *(const DWORD FAR *)(bi + 16)) || !w || !hh ||
        hh > 32767L || hh < -32767L) {
        glogfn(ds_m2, bpp);
        return 0;
    }
    for (i = 0; i < NDS && dsv[i].sel; i++)
        ;
    if (i == NDS)
        return 0;
    q = &dsv[i];
    ncol = bpp <= 8 ? 1u << bpp : 0;
    if (!core && bpp <= 8 && *(const WORD FAR *)(bi + 32) &&
        *(const WORD FAR *)(bi + 32) < ncol)
        ncol = *(const WORD FAR *)(bi + 32);
    hdr = hs + ncol * (use == 1 ? 2 : core ? 3 : 4);
    lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2);
    q->h = (WORD)(hh < 0 ? -hh : hh);
    sz = mulw(lp, q->h);
    if (hdr > 2048 || ((flat || sz > 0xFFF0UL) && lp > sizeof ds_rb)) {
        glogfn(ds_m3, hdr);
        return 0;
    }
    o = bm_new(w, q->h, NPC);
    if (!o)
        return 0;
    q->tiled = (BYTE)(sz > 0xFFF0UL);
    q->sel = seg_new(hdr);
    q->flat = flat;
    q->fsel = fsel;
    q->bsel = !q->sel || flat ? 0 : q->tiled ? g_huge(sz) : seg_new((WORD)sz);
    if (q->tiled && q->bsel)
        q->bsel |= 7;
    if (!q->sel || (!flat && !q->bsel)) {
        seg_del(q->sel);
        q->sel = 0;
        DeleteObject(o);
        return 0;
    }
    if (!flat)
        ds_copy(q->bsel, 0, sz);        /* Bits nullen                   */
    q->ssel = 0;
    fmemcpy(MKFP(q->sel, 0), bi, hdr);
    q->bm = o;
    q->w = w; q->bpp = bpp; q->ncol = ncol; q->lp = lp;
    q->td = (BYTE)(hh < 0);
    q->use = (BYTE)(use == 1);
    q->dirty = 0;
    dsn++;
    ds_in(i);
    if (pbits)
        *pbits = (DWORD)q->bsel << 16;
    return o;
}

/* Farbtabelle des DIB-Abschnitts in der DC (Win95, WinG): Gezeichnetes
   erst in die Bits, dann die Tabelle aendern; die Bitmap folgt, sobald
   jemand sie braucht (ds_dst, ds_src) */
static int ds_ofdc(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d && d->mem ? ds_find(d->bmo) : -1;
}
WORD API SetDIBColorTable(HDC h, WORD st, WORD n, const BYTE FAR *c)
{
    int i = ds_ofdc(h);
    struct dsec FAR *q;
    BYTE FAR *hd;
    WORD k, es;
    if (i < 0)
        return 0;
    q = &dsv[i];
    if (q->use || st >= q->ncol)
        return 0;
    if (q->dirty)
        ds_out(i);
    hd = MKFP(q->sel, 0);
    es = *(WORD FAR *)hd == 12 ? 3 : 4;
    if (n > q->ncol - st)
        n = q->ncol - st;
    for (k = 0; k < n; k++)
        fmemcpy(hd + *(WORD FAR *)hd + (st + k) * es, c + k * 4, 3);
    return n;
}
WORD API GetDIBColorTable(HDC h, WORD st, WORD n, BYTE FAR *c)
{
    int i = ds_ofdc(h);
    struct dsec FAR *q;
    const BYTE FAR *hd;
    WORD k, es;
    if (i < 0)
        return 0;
    q = &dsv[i];
    if (q->use || st >= q->ncol)
        return 0;
    hd = MKFP(q->sel, 0);
    es = *(const WORD FAR *)hd == 12 ? 3 : 4;
    if (n > q->ncol - st)
        n = q->ncol - st;
    for (k = 0; k < n; k++) {
        fmemcpy(c + k * 4, hd + *(const WORD FAR *)hd + (st + k) * es, 3);
        c[k * 4 + 3] = 0;
    }
    return n;
}
/* WinGGetDIBPointer: Bits und Kopf (BITMAPINFOHEADER + Farbtabelle) */
DWORD gdi_dsinfo(HGDIOBJ o, BYTE FAR *bi)
{
    int i = ds_find(o);
    const BYTE FAR *hd;
    if (i < 0)
        return 0;
    hd = MKFP(dsv[i].sel, 0);
    if (bi)
        fmemcpy(bi, hd, *(const WORD FAR *)hd + dsv[i].ncol * 4);
    return (DWORD)dsv[i].bsel << 16;
}

#pragma code_seg("GDI2_TEXT")
/* Metadateien: Bytes im Speicherblock (Handle = Block) */
DWORD API GlobalSize(WORD h);
WORD API GetMetaFileBits(WORD mf) { return mf; }
WORD API SetMetaFileBits(WORD m) { return m; }
WORD API SetMetaFileBitsBetter(WORD m) { return m; }

DWORD API ScaleViewportExt(HDC h, short xn, short xd, short yn, short yd)
{
    DWORD o;
    if (gx_hook) {
        short gxa[4];
        gxa[0] = xn; gxa[1] = xd; gxa[2] = yn; gxa[3] = yd;
        if (gx_rec(h, 0x0412, 4, gxa) == 2)
            return 1;
    }
    o = GetViewportExt(h);
    if (xd && yd)
        SetViewportExt(h, (short)((long)(short)LOWORD(o) * xn / xd),
                       (short)((long)(short)HIWORD(o) * yn / yd));
    return o;
}
/* Boegen/Tortenstuecke: noch nicht gezeichnet */
/* Ellipse/Vieleck/runde Ecken: als umschliessendes Rechteck */
/* Elliptische Region: Zeilen der Ellipse wie Ellipse ohne Stift (1
   kleiner, Windows 3.1: CreateEllipticRgn(0,0,21,15) -> Box 0,0,20,14),
   gleiche Nachbarzeilen zusammengefasst. Passt sie nicht in NCLIP
   Rechtecke, verschmelzen die aehnlichsten Nachbarn (schmalere Zeile) */
/* Zeilen einer Ellipse bzw. eines Rechtecks mit runden Ecken (Ecken
   mit den Halbachsen ea x eb, rr_l) als Region; gleiche Nachbarzeilen zusammengefasst.
   Passt sie nicht in NCLIP Rechtecke, verschmelzen die aehnlichsten
   Nachbarn (schmalere Zeile) */
static void rrg_build(struct clip FAR *c, short l, short t, short r, short b, short ea, short eb)
{
    short y, L;
    for (y = t; y < b; y++) {
        L = rr_l(SH_RGN, l, t, r, b, ea, eb, y);
        if (L >= r)
            continue;
        if (c->n && c->r[c->n - 1].bottom == y && c->r[c->n - 1].left == L) {
            c->r[c->n - 1].bottom = y + 1;
            continue;
        }
        if (c->n == NCLIP) {            /* aehnlichste Nachbarn vereinen */
            short i, k = 0, bd = 32767;
            for (i = 0; i + 1 < c->n; i++) {
                short dd = c->r[i + 1].left - c->r[i].left;
                if (dd < 0) dd = -dd;
                if (dd < bd) { bd = dd; k = i; }
            }
            if (c->r[k + 1].left > c->r[k].left) {
                c->r[k].left = c->r[k + 1].left; c->r[k].right = c->r[k + 1].right;
            }
            c->r[k].bottom = c->r[k + 1].bottom;
            for (i = k + 1; i + 1 < c->n; i++)
                c->r[i] = c->r[i + 1];
            c->n--;
        }
        c->r[c->n].left = L; c->r[c->n].right = l + r - L;
        c->r[c->n].top = y; c->r[c->n].bottom = y + 1;
        c->n++;
    }
}
WORD API CreateEllipticRgnIndirect(const RECT FAR *q)
{
    short l = q->left, t = q->top, r = q->right - 1, b = q->bottom - 1;
    WORD h = CreateRectRgn(0, 0, 0, 0);
    struct clip FAR *c = rptr(h);
    if (c && r - l >= 1 && b - t >= 1)
        rrg_build(c, l, t, r, b, r - l, b - t);
    return h;
}
/* Windows 3.1: wie Ellipse-Region, Halbachsen der Ecken w/2 x h/2 */
WORD API CreateRoundRectRgn(short l, short t, short r, short b, short w, short h)
{
    WORD g = CreateRectRgn(0, 0, 0, 0);
    struct clip FAR *c = rptr(g);
    short x;
    if (l > r) { x = l; l = r; r = x; }
    if (t > b) { x = t; t = b; b = x; }
    r--; b--;
    if (c && r - l >= 1 && b - t >= 1)
        rrg_build(c, l, t, r, b, (w < 0 ? -w : w) / 2, (h < 0 ? -h : h) / 2);
    return g;
}
WORD gdi_prgn(const POINT FAR *p, WORD n, const short FAR *c, short nr, short mode);
WORD API CreatePolygonRgn(const POINT FAR *p, short n, short mode)
{
    return gdi_prgn(p, n < 0 ? 0 : n, 0, 0, mode);
}
BOOL API RectInRegion(WORD rgn, const RECT FAR *q)
{
    struct clip FAR *p = rptr(rgn);
    short i;
    if (p)
        for (i = 0; i < p->n; i++)
            if (q->left < p->r[i].right && q->right > p->r[i].left &&
                q->top < p->r[i].bottom && q->bottom > p->r[i].top)
                return 1;
    return 0;
}
/* UnicodeToAnsi (GDI.467, nicht dokumentiert): MAIN.CPL wandelt damit
   die Namen aus der name-Tabelle von TrueType-Dateien (Plattform 3,
   UCS-2) für die Liste in "Schriftarten hinzufügen". Bis zur Null, ein
   Wort zur Zeit; die Tabelle ist big-endian, ein Aufrufer kann aber auch
   schon gedrehte Wörter geben - erkannt am ersten Zeichen (oberes Byte 0).
   Zeichen über 255 aus Windows-1252 (80h-9Fh), sonst '?'. Rückgabe: Länge. */
int API UnicodeToAnsi(const BYTE FAR *src, char FAR *dst)
{
    static const WORD w1252[] = {
        0x20AC, 0x80, 0x201A, 0x82, 0x0192, 0x83, 0x201E, 0x84, 0x2026, 0x85,
        0x2020, 0x86, 0x2021, 0x87, 0x02C6, 0x88, 0x2030, 0x89, 0x0160, 0x8A,
        0x2039, 0x8B, 0x0152, 0x8C, 0x017D, 0x8E, 0x2018, 0x91, 0x2019, 0x92,
        0x201C, 0x93, 0x201D, 0x94, 0x2022, 0x95, 0x2013, 0x96, 0x2014, 0x97,
        0x02DC, 0x98, 0x2122, 0x99, 0x0161, 0x9A, 0x203A, 0x9B, 0x0153, 0x9C,
        0x017E, 0x9E, 0x0178, 0x9F, 0
    };
    int be = src[0] == 0 && src[1] != 0, n = 0, k;
    WORD c;
    for (;; src += 2) {
        c = be ? (src[0] << 8) | src[1] : src[0] | (src[1] << 8);
        if (!c || n >= 255)
            break;
        if (c > 0xFF) {
            for (k = 0; w1252[k] && w1252[k] != c; k += 2)
                ;
            c = w1252[k] ? w1252[k + 1] : '?';
        }
        dst[n++] = (char)c;
    }
    dst[n] = 0;
    return n;
}
BOOL API PaintRgn(HDC h, WORD rgn)
{
    struct dcs FAR *d = dptr(h);
    if (GXMF(h))
        return gx_rgnop(h, 0x012B, rgn, 0);
    return d ? FillRgn(h, rgn, d->brush) : 0;
}
BOOL API InvertRgn(HDC h, WORD rgn)
{
    struct clip FAR *p = rptr(rgn);
    short i;
    void dc_invert(HDC dc, const RECT FAR *r);
    if (GXMF(h))
        return gx_rgnop(h, 0x012A, rgn, 0);
    if (!p)
        return 0;
    for (i = 0; i < p->n; i++)
        dc_invert(h, &p->r[i]);
    return 1;
}
/* EnumObjects wie der VGA-Treiber von Windows 3.1 (R_GDI GDI.EnumObj,
   DDK PRNTTEST): Stifte = Stile 0-4 je 16 Farben; Pinsel = 125
   Vollfarben (Stufen FF C0 80 40 00, Blau innen, Rot aussen), dann
   Schraffuren 5..0 je 16 Farben. Drucker: nur Schwarz und Weiss */
static const DWORD __far eo_c16[16] = {
    0xFFFFFFUL, 0xFFFF00UL, 0xFF00FFUL, 0xFF0000UL, 0x00FFFFUL, 0x00FF00UL,
    0x0000FFUL, 0xC0C0C0UL, 0x808080UL, 0x808000UL, 0x800080UL, 0x800000UL,
    0x008080UL, 0x008000UL, 0x000080UL, 0x000000UL };
static const BYTE __far eo_lv[5] = { 0xFF, 0xC0, 0x80, 0x40, 0x00 };
static WORD __far eo_b[5];
static WORD eo_w[4];
short API EnumObjects(HDC h, short type, DWORD proc, DWORD lp)
{
    WORD ds = cur_task >= 0 ? wt[cur_task].hinst : 0;
    short r = 1, i, n, nc, prn;
    DWORD c;
    if (!dptr(h) || !proc || (type != 1 && type != 2))
        return 0;
    prn = GetDeviceCaps(h, 2) == 2;
    nc = prn ? 2 : 16;
    n = type == 1 ? 5 * nc : (prn ? 2 : 125) + 6 * nc;
    for (i = 0; i < n && r; i++) {
        fmemset((void FAR *)eo_b, 0, sizeof(eo_b));
        if (type == 1) {                /* LOGPEN: Stil, Breite, Farbe   */
            c = prn ? (i % 2 ? 0 : 0xFFFFFFUL) : eo_c16[i % 16];
            eo_b[0] = i / nc;
            eo_b[3] = LOWORD(c); eo_b[4] = HIWORD(c);
        } else {                        /* LOGBRUSH: Stil, Farbe, Schraffur */
            short v = prn ? 2 : 125;
            if (i < v) {
                c = prn ? (i ? 0 : 0xFFFFFFUL) :
                    ((DWORD)eo_lv[i % 5] << 16) | ((DWORD)eo_lv[(i / 5) % 5] << 8) | eo_lv[i / 25];
                eo_b[0] = 0;
            } else {
                c = prn ? ((i - v) % 2 ? 0 : 0xFFFFFFUL) : eo_c16[(i - v) % 16];
                eo_b[0] = 2;
                eo_b[3] = 5 - (i - v) / nc;
            }
            eo_b[1] = LOWORD(c); eo_b[2] = HIWORD(c);
        }
        eo_w[0] = SELOF((void FAR *)eo_b); eo_w[1] = OFFOF((void FAR *)eo_b);
        eo_w[2] = HIWORD(lp); eo_w[3] = LOWORD(lp);
        r = (short)call16((void FAR *)proc, ds, 4, eo_w);
    }
    return r;
}
WORD API GetSystemPaletteEntries(HDC h, WORD start, WORD n, void FAR *out)
{
    BYTE FAR *o = out;
    WORD i;
    WORD m = b8 && !hc ? 256 : 16;
    (void)h;
    for (i = 0; i < n && start + i < m; i++) {
        WORD k = start + i;             /* 16 Farben: 7 = 808080h, 8 =   */
        DWORD c;                        /* C0C0C0h wie Windows (R_PAL)   */
        if (m == 16 && (k == 7 || k == 8))
            k ^= 15;
        if (m == 256)                   /* Windows-Platz -> Karte       */
            k = pal_w2h((BYTE)k);
        c = pal_rgb((BYTE)k);
        o[i * 4] = (BYTE)c; o[i * 4 + 1] = (BYTE)(c >> 8);
        o[i * 4 + 2] = (BYTE)(c >> 16); o[i * 4 + 3] = 0;
    }
    return i;
}
BOOL API GetCurrentPositionEx(HDC h, POINT FAR *p)
{
    DWORD c = GetCurrentPosition(h);
    p->x = LOWORD(c);
    p->y = HIWORD(c);
    return dptr(h) != 0;
}
/* DIB in eine vorhandene Bitmap: ueber eine neue Bitmap und BitBlt.
   Baender wie SetDIBitsToDevice: die Daten enthalten nur die Zeilen
   start..start+n-1 (von unten) - vorher las CreateDIBitmap die volle
   Hoehe aus dem Puffer und lief ueber sein Ende. RLE: immer ganz */
short API SetDIBits(HDC hd, HBITMAP b, WORD start, WORD n, const void FAR *bits,
                    const void FAR *bi, WORD use)
{
    const BYTE FAR *hb = bi;
    HBITMAP t;
    HDC m1, m2;
    HGDIOBJ o1, o2;
    struct bmp FAR *p = bptr(b);
    WORD hs = 0, k, nc, rows, dy = 0;
    BYTE FAR *c;
    if (!p || !bi || !bits)
        return 0;
    rows = p->h;
    if (*(const DWORD FAR *)hb >= 40 && !hb[16] && (long)*(const DWORD FAR *)(hb + 8) > 0 &&
        (start || n < (WORD)*(const DWORD FAR *)(hb + 8))) {
        if (!n || start >= p->h)
            return 0;
        if (n > p->h - start)
            n = p->h - start;
        nc = *(const WORD FAR *)(hb + 32);
        if (!nc && hb[14] <= 8)
            nc = 1 << hb[14];
        k = (WORD)*(const DWORD FAR *)hb + nc * (use == 1 ? 2 : 4);
        if ((hs = seg_new(k)) == 0)
            return 0;
        c = MKFP(hs, 0);
        fmemcpy(c, bi, k);
        *(DWORD FAR *)(c + 8) = n;
        *(DWORD FAR *)(c + 20) = 0;             /* biSizeImage           */
        bi = c;
        rows = n;
        dy = p->h - start - n;                  /* von oben gezaehlt     */
    }
    t = CreateDIBitmap(hd, bi, 4, bits, bi, use);
    seg_del(hs);
    if (!t)
        return 0;
    m1 = CreateCompatibleDC(hd);
    m2 = CreateCompatibleDC(hd);
    o1 = SelectObject(m1, b);
    o2 = SelectObject(m2, t);
    BitBlt(m1, 0, dy, p->w, rows, m2, 0, 0, 0x00CC0020UL);
    SelectObject(m1, o1);
    SelectObject(m2, o2);
    DeleteDC(m1);
    DeleteDC(m2);
    DeleteObject(t);
    return n;
}
/* DIB-Musterpinsel: gepackte DIB im globalen Block hg; use 0 = Farbtabelle
   RGB, 1 = Woerter (Eintraege der Palette des DC). Muster = die oberen
   8x8 Punkte (DIB-Zeilen von unten), kleinere wiederholt; Mischfarbe
   wie oben */
HBRUSH API CreateDIBPatternBrush(WORD hg, WORD use)
{
    const BYTE FAR *bi = MKFP(hg, 0), FAR *bits, FAR *e;
    WORD hs, w, h, bpp, ncol, lp, x, y, n = 0, r = 0, g = 0, b = 0, k;
    BYTE core;
    if (!hg)
        return 0;
    hs = *(const WORD FAR *)bi;
    core = hs == 12;
    w = *(const WORD FAR *)(bi + 4);
    h = core ? *(const WORD FAR *)(bi + 6) : *(const WORD FAR *)(bi + 8);
    bpp = core ? *(const WORD FAR *)(bi + 10) : *(const WORD FAR *)(bi + 14);
    ncol = bpp <= 8 ? (WORD)(1 << bpp) : 0;
    if (!core && *(const WORD FAR *)(bi + 32) && bpp <= 8)
        ncol = *(const WORD FAR *)(bi + 32);
    bits = bi + hs + ncol * (use ? 2 : core ? 3 : 4);
    lp = (WORD)((((DWORD)w * bpp + 31) >> 5) << 2);
    if (!w || !h || (bpp != 24 && bpp > 8))
        return onew(OB_BRUSH, 0, 0, 0xC0C0C0UL);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            WORD sx = x % w, sy = h - 1 - y % h;
            const BYTE FAR *q = bits + (DWORD)sy * lp;
            DWORD c;
            if (bpp == 24) {
                e = q + sx * 3;
                c = e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16);
            } else {
                k = bpp == 8 ? q[sx] : bpp == 4 ? (q[sx >> 1] >> ((sx & 1) ? 0 : 4)) & 15
                  : bpp == 1 ? (q[sx >> 3] >> (7 - (sx & 7))) & 1 : 0;
                if (use) {
                    long l = dc_palrgb(pal_cur, ((const WORD FAR *)(bi + hs))[k]);
                    c = l < 0 ? 0 : (DWORD)l;
                } else {
                    e = bi + hs + k * (core ? 3 : 4);
                    c = e[2] | ((DWORD)e[1] << 8) | ((DWORD)e[0] << 16);
                }
            }
            pb_px[y * 8 + x] = c & 0xFFFFFFUL;
            if (x >= w || y >= h)
                continue;
            r += (BYTE)c; g += (BYTE)(c >> 8); b += (BYTE)(c >> 16);
            n++;
        }
    k = pb_new(1, pb_px);
    return onew(OB_BRUSH, 5, (BYTE)k, pb_avg(r, g, b, n));
}

/* WindowFromDC: Fenster eines DC (0 = Speicher-DC/Bildschirm) */
HWND API WindowFromDC(HDC h)
{
    struct dcs FAR *d = dptr(h);
    return d ? d->hwnd : 0;
}
/* freier Anteil der knappsten GDI-Tabelle in Prozent (about.c): Objekte,
   Bitmaps, Regionen, Geraetekontexte */
WORD gdi_freep(void)
{
    WORD i, no = 0, nb = 0, nr = 0, nd = 0, p, q;
    for (i = 17; i < NOBJ; i++)                 /* wie onew()            */
        if (ob[i].type) {
            no++;
            if (ob[i].type == OB_BITMAP) nb++;
            if (ob[i].type == OB_RGN) nr++;
        }
    for (i = 0; i < NDC; i++)
        if (dcv[i].used)
            nd++;
    p = (NOBJ - 17 - no) / ((NOBJ - 17) / 100);
    q = (NBM - nb) * 25 / (NBM / 4);
    if (q < p) p = q;
    q = (NRGN - nr) * 100 / NRGN;
    if (q < p) p = q;
    q = (NDC - nd) * 100 / NDC;
    if (q < p) p = q;
    return p > 100 ? 100 : p;
}

#pragma code_seg("acq_TEXT")
/* Zeilenstueck an die Region haengen: setzt ein Rechteck darueber fort
   oder kommt neu dazu; 0 = Region voll */
static int pf_add(short l, short t, short r, short b)
{
    struct clip FAR *c = pf_out;
    short i;
    for (i = c->n - 1; i >= 0 && c->r[i].bottom >= t; i--)
        if (c->r[i].bottom == t && c->r[i].left == l && c->r[i].right == r) {
            c->r[i].bottom = b;
            return 1;
        }
    if (c->n == NCLIP)
        return 0;
    i = c->n++;
    c->r[i].left = l; c->r[i].top = t; c->r[i].right = r; c->r[i].bottom = b;
    return 1;
}
/* Vieleck bzw. nr Ringe (c Punkte je Ring) als Region wie Windows 3.1
   (R_GD2 Region; vorher nur das umschliessende Rechteck). Hoechstens
   NCLIP Rechtecke: hat die Form mehr, gelten 2, 4, ... Zeilen je Stufe */
static void pfill(struct dcs FAR *d, short n, PIX c, struct gobj FAR *br);
WORD gdi_prgn(const POINT FAR *p, WORD n, const short FAR *c, short nr, short mode)
{
    WORD h = CreateRectRgn(0, 0, 0, 0), i;
    struct clip FAR *o = rptr(h);
    if (!o || !n || !pf_want(n))
        return h;
    for (i = 0; i < n; i++) {
        pfx[i] = p[i].x;
        pfy[i] = p[i].y;
    }
    pf_rc = c;
    pf_nr = nr;
    pf_wind = mode == 2;
    pf_out = o;
    pfill(0, n, 0, 0);
    pf_out = 0;
    pf_nr = 0;
    pf_wind = 0;
    pf_done();
    return h;
}
#pragma code_seg("GDI2_TEXT")
/* Vieleck fuellen (Zeilen, ALTERNATE/WINDING); in GDI2_TEXT, gdi_TEXT voll */
static void pfill(struct dcs FAR *d, short n, PIX c, struct gobj FAR *br)
{
    short y0 = 32767, y1 = -32767, y, i, j, k, m, hh = 1, yy;
    const short FAR *X = pfx, FAR *Y = pfy;
    short FAR *pxs = pxs_;
    signed char FAR *pxd = pxd_;
    for (i = 0; i < n; i++) {
        if (Y[i] < y0) y0 = Y[i];
        if (Y[i] > y1) y1 = Y[i];
    }
    if (d) {                            /* nur Zeilen im Beschnitt       */
        short t = 32767, u = -32767;
        for (i = 0; i < d->c.n; i++) {
            if (d->c.r[i].top < t) t = d->c.r[i].top;
            if (d->c.r[i].bottom > u) u = d->c.r[i].bottom;
        }
        if (y0 < t) y0 = t;
        if (y1 > u) y1 = u;
    }
nochmal:
    for (yy = y0; yy < y1; yy += hh) {
        short rs = 0, re = pf_nr ? pf_rc[0] : n, ri = 0;
        y = yy + (hh >> 1);             /* grob: Mitte der Stufe         */
        if (y >= y1)
            y = y1 - 1;
        m = 0;
        for (i = rs, j = re - 1; i < n; j = i++) {
            short ya, yb;
            if (i == re) {                      /* naechster Ring        */
                rs = re;
                re = ++ri < pf_nr ? rs + pf_rc[ri] : n;
                j = re - 1;
            }
            if (pf_nr && i == rs)               /* Ringe offen (s. u.)   */
                continue;
            ya = Y[j]; yb = Y[i];
            if ((ya <= y && yb > y) || (yb <= y && ya > y)) {
                /* Kante von oben: steil x gerundet, halbe Punkte nach
                   rechts (floor(x + 1/2); R_MF Flaechen, R_GDI Stern);
                   flach bis zum Ende der Punkte dieser Zeile, die erste
                   Zeile nur der Eckpunkt (R_ELL BOG ohne Stift) */
                short a = ya < yb ? j : i, o = ya < yb ? i : j, dx = X[o] - X[a];
                long dn = (long)Y[o] - Y[a], ad = dx < 0 ? -(long)dx : dx, t, v;
                pxd[m] = (signed char)(yb > ya ? 1 : -1);
                v = 0;
                if (ad > dn) {
                    if (y != Y[a]) {
                        t = ad * (2L * (y - Y[a]) + 1);
                        v = t / (2 * dn);
                        if (v * 2 * dn == t) v--;
                        if (v > ad) v = ad;
                    }
                } else if (ad) {
                    t = 2 * ad * (y - Y[a]) + dn;
                    v = t / (2 * dn);
                    if (dx < 0 && v * 2 * dn == t) v--;
                }
                pxs[m++] = X[a] + (short)(dx < 0 ? -v : v);
            }
        }
        for (i = 1; i < m; i++)               /* einfuegen sortieren   */
            for (k = i; k > 0 && pxs[k - 1] > pxs[k]; k--) {
                short t = pxs[k]; signed char u = pxd[k];
                pxs[k] = pxs[k - 1]; pxs[k - 1] = t;
                pxd[k] = pxd[k - 1]; pxd[k - 1] = u;
            }
        if (pf_wind) {                        /* WINDING: Umlauf != 0  */
            short w = 0, xs = 0;
            k = 0;
            for (i = 0; i < m; i++) {
                if (!w)
                    xs = pxs[i];
                w += pxd[i];
                if (!w) {
                    pxs[k++] = xs;              /* Spanne xs..pxs[i]     */
                    pxs[k++] = pxs[i];
                }
            }
            if (w && m) {                       /* offene Ringe: Umlauf
                                                   kehrt nicht auf 0 -
                                                   bis zur letzten Kante
                                                   (R_MF Flaechen)        */
                pxs[k++] = xs;
                pxs[k++] = pxs[m - 1];
            }
            m = k;
        }
        for (i = 0; i + 1 < m; i += 2)
            if (pxs[i] < pxs[i + 1])
                if (pf_out) {
                    if (!pf_add(pxs[i], yy, pxs[i + 1], yy + hh > y1 ? y1 : yy + hh)) {
                        hh <<= 1;       /* passt nicht: groebere Zeilen  */
                        pf_out->n = 0;
                        goto nochmal;
                    }
                } else if (br)                         /* gerastert wie Rectangle */
                    gfill(d, pxs[i], y, pxs[i + 1], y + 1, br);
                else
                    cfill(d, pxs[i], y, pxs[i + 1], y + 1, c, 0);
    }
}
/* Ellipsen bis 71x63 (a <= 35, b <= 31) genau wie Windows 3.1: das
   Mittelpunktverfahren in ex_build trifft dort alle Groessen bis auf 39;
   deren abweichende Zeilen stehen hier, gemessen mit R_ELL in Windows
   for Workgroups 3.11 (ELL.w.h, alle 4.224 Groessen danach gleich,
   Entscheidung des Nutzers 18.12.2026: Tabelle statt weiterer
   Regelsuche). Je Eintrag a, b, dy, halbe Breite. */
static const BYTE __far ex_ftab[] = {
    3,2,1,3, 3,2,2,2, 3,15,13,1, 3,16,14,1, 4,4,3,2, 4,28,26,1,
    4,29,27,1, 4,30,28,1, 6,11,9,3, 6,11,10,2, 6,22,20,2, 7,5,4,5,
    7,31,29,2, 8,3,1,8, 8,3,2,7, 9,26,24,3, 9,26,25,2, 11,11,8,7,
    12,27,24,5, 12,27,25,4, 14,4,1,14, 14,4,2,13, 14,26,22,7,
    14,26,23,6, 15,3,0,15, 15,3,1,14, 15,4,1,15, 15,4,2,14, 15,7,3,14,
    15,7,4,13, 15,14,9,11, 15,14,10,10, 15,30,26,7, 15,30,27,6,
    20,8,3,19, 20,8,4,18, 22,5,1,22, 22,5,2,21, 23,5,1,23, 23,5,2,22,
    24,5,1,24, 24,5,2,23, 26,14,7,22, 28,4,0,28, 28,4,1,27, 29,4,0,29,
    29,4,1,28, 30,15,7,26, 32,2,0,32, 32,2,1,31, 32,6,1,32, 32,6,2,31,
    32,10,3,31, 32,10,4,30, 33,2,0,33, 33,2,1,32, 33,6,1,33, 33,6,2,32,
    34,2,0,34, 34,2,1,33, 34,6,1,34, 34,6,2,33, 35,2,0,35, 35,2,1,34,
    35,6,1,35, 35,6,2,34
};
static void ex_fix(short a, short b)
{
    unsigned i;
    for (i = 0; i < sizeof(ex_ftab); i += 4)
        if (ex_ftab[i] == a && ex_ftab[i + 1] == b)
            ex_tab[ex_ftab[i + 2]] = ex_ftab[i + 3];
}

/* aus gdi_TEXT hierher (Platz, 22.12.2026) */
HFONT API CreateFont(short h, short w, short e, short o, short wt, BYTE it, BYTE ul,
                     BYTE so, BYTE cs, BYTE op, BYTE cp, BYTE q, BYTE pf, LPCSTR face)
{
    static BYTE l[50];
    short *v = (short *)l;
    fmemset((void FAR *)l, 0, 50);
    v[0] = h; v[1] = w; v[2] = e; v[3] = o; v[4] = wt;
    l[10] = it; l[11] = ul; l[12] = so; l[13] = cs; l[14] = op; l[15] = cp;
    l[16] = q; l[17] = pf;
    if (face)
        fstrncpy((LPSTR)(l + 18), face, 32);
    return CreateFontIndirect((void FAR *)l);
}

/* ---- Bilder ohne Umweg (6.7/5.7, docs/MULTIMEDIA.md "Schnellere Ausgabe")
   StretchDIBits legte bisher fuer jedes Bild eine Bitmap an und kopierte
   sie dann ins Schattenbild; Filme strecken dazu selbst. Hier gehen die
   Zeilen des Bildes direkt an ihren Platz: Schattenbild ab 256 Farben,
   mit 16 Farben gleich die vier Ebenen der Karte. Je Quellzeile einmal:
   in Punktwerte umrechnen (vr_map, vr_24), strecken (vr_sc), mit 16
   Farben in Ebenen (vr_pl) - gleiche Zielzeilen kosten nur das Kopieren. */
struct vr_s { const BYTE FAR *s; BYTE FAR *d; WORD n, si, sf, sa, px; };
void vr_map(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD px);           /* gcrt.asm */
#pragma aux vr_map "vr_map_" far parm [dx si] [es di] [cx] [ax] modify exact [ax bx cx si di];
void vr_24(const BYTE FAR *s, BYTE FAR *d, WORD n, WORD fmt);
#pragma aux vr_24 "vr_24_" far parm [dx si] [es di] [cx] [ax] modify exact [ax bx cx dx si di];
void vr_sc(const struct vr_s FAR *p);
#pragma aux vr_sc "vr_sc_" far parm [dx bx] modify exact [ax bx cx dx];
void vr_pl(WORD seg, WORD s, WORD d, WORD nb);
#pragma aux vr_pl "vr_pl_" far parm [dx] [si] [di] [cx] modify exact [ax bx cx dx si di];
#define VR_PB 84                        /* Byte je Ebene (gcrt.asm)      */
#define VR_TAB 2048                     /* Tabellen fuer vr_pl: 4 x 512 Worte */

/* Format der Punktwerte: untere 3 Bit = Byte je Punkt, sonst nur eine
   Kennung - aendert sie sich (Palette, Aufloesung), gelten gemerkte
   Punktwerte nicht mehr */
WORD gdi_vfmt(void)
{
    return hc ? (TC ? 4 : f555 ? 0x12 : 2) : b8 ? (dh_gen << 8) | 0x21 : 0x11;
}
/* n Punkte B-G-R in Punktwerte des Geraets */
void gdi_vpx(const BYTE FAR *bgr, BYTE FAR *o, WORD n)
{
    WORD x;
    if (!n)
        return;
    if (hc)
        vr_24(bgr, o, n, gdi_vfmt());
    else
        for (x = 0; x < n; x++)
            o[x] = DIB24(bgr, x);
}
/* und zurueck (Ziel ohne schnellen Weg: Drucker, einfarbige Bitmap) */
void gdi_vrgb(const BYTE FAR *p, BYTE FAR *bgr, WORD n)
{
    WORD x;
    for (x = 0; x < n; x++, bgr += 3) {
        DWORD c = px_rgb(hc ? DGET(NPC, p, x) : p[x]);
        bgr[0] = (BYTE)(c >> 16); bgr[1] = (BYTE)(c >> 8); bgr[2] = (BYTE)c;
    }
}

/* Arbeitssegment: 0 Tabelle fuer vr_map (256 Eintraege), dahinter die
   Zeile in Punktwerten, die gestreckte Zeile, vier Ebenen; mit 16 Farben
   liegen bei VR_TAB die Tabellen fuer vr_pl (Zeile und Ebenen dahinter) */
static WORD __far vj_sel, __far vj_sz;
static BYTE __far vj_tab;               /* Tabellen fuer vr_pl stehen    */
static struct {
    short x, y, w, h;                   /* Ziel in Geraetepunkten        */
    WORD sx, sy, sw, sh;                /* Ausschnitt der Quelle (sy von
                                           unten)                        */
    WORD k;                             /* Bit je Punkt, 0 = Punktwerte  */
    BYTE FAR * FAR *rows;               /* Zeiger je Zeile (0 unten) ... */
    const BYTE FAR *bits;               /* ... oder DIB am Stueck        */
    WORD lp;
} __far vj;
#define VJ_ROWS (b8 ? 1024 : VR_TAB + 4096)
static BYTE FAR *vj_seg(void)
{
    WORD n = VJ_ROWS + 2 * (SCR_W * (b8 ? bpx : 1) + 16) + 4 * VR_PB, i, k;
    if (vj_sel && vj_sz < n) {
        seg_del(vj_sel);
        vj_sel = 0;
    }
    if (!vj_sel) {
        if ((vj_sel = seg_new(n)) == 0)
            return 0;
        vj_sz = n;
        vj_tab = 0;
    }
    if (!b8 && !vj_tab) {               /* Punktpaar -> Bits der Ebenen  */
        WORD FAR *t = (WORD FAR *)MKFP(vj_sel, VR_TAB);
        for (k = 0; k < 4; k++, t += 512)
            for (i = 0; i < 256; i++) {
                BYTE b[4], p;
                for (p = 0; p < 4; p++)
                    b[p] = (BYTE)((((i >> (4 + p)) & 1) << 1 | ((i >> p) & 1)) << (6 - 2 * k));
                t[i] = b[0] | (WORD)b[1] << 8;
                t[i + 256] = b[2] | (WORD)b[3] << 8;
            }
    }
    vj_tab = !b8;                       /* ab 256 Farben ueberschrieben  */
    return MKFP(vj_sel, 0);
}
/* Farbtabelle (gdi_dibhdr) als Punktwerte nach t */
static void vj_map(BYTE FAR *t, const BYTE FAR *map, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++) {
        PIX c = !hc ? map[i] : map == dm16for ? dmap16[i] : pal565[map[i]];
        if (TC)
            ((DWORD FAR *)t)[i] = c;
        else if (hc)
            ((WORD FAR *)t)[i] = (WORD)c;
        else
            t[i] = !b8 && c > 15 ? i16[(BYTE)c] : (BYTE)c;
    }
}
/* n Punkte ab x0 der Zeile r (vj.k Bit je Punkt) nach o; o liegt im
   Segment der Tabelle */
static void vj_conv(const BYTE FAR *r, WORD x0, WORD n, BYTE FAR *o)
{
    WORD px = b8 ? bpx : 1, i;
    if (vj.k == 24)
        gdi_vpx(r + x0 * 3, o, n);
    else if (vj.k == 8)
        vr_map(r + x0, o, n, px);
    else {                              /* 1/4 Bit: Nummern ans Ende der
                                           Zeile, dann umrechnen         */
        BYTE FAR *q = o + n * (px - 1);
        for (i = 0; i < n; i++)
            q[i] = DIBK(r, x0 + i, vj.k);
        vr_map(q, o, n, px);
    }
}
/* Bereich r eines gestreckten Bildes auf die Karte: nur die Zeilen, die
   sich von der darueber unterscheiden, gehen ueber den Bus, die gleichen
   (dup, Bit je Zeile ab y0) kopiert die 2D-Einheit (DDI_ROWS). 0 = nein */
static BYTE __far vj_dup[SCR_HMAX / 8];
static BYTE __far vj_nd;                /* 1: Bild ueber den Schatten     */
static int vid_rows(const RECT FAR *r, short y0, BYTE dk)
{
    struct ddi_rows *p = (struct ddi_rows *)fbuf;
    short y, h = r->bottom - r->top, i, a;
    if (!dk) {
        acc_pre(r->left, r->top, r->right, r->bottom);
        cbank = 0xFFFF;
    }
    p->x = r->left; p->y = r->top; p->w = r->right - r->left; p->h = h;
    fmemset(p->bits, 0, (h + 7) >> 3);
    for (a = r->top, y = a + 1; y < r->bottom; y++) {
        i = y - y0;
        if (!(vj_dup[i >> 3] & (1 << (i & 7))))
            continue;
        i = y - r->top;
        p->bits[i >> 3] |= (BYTE)(1 << (i & 7));
        if (a < y && !dk)
            blitpx(a, y, r->left, r->right);
        a = y + 1;
    }
    if (a < r->bottom && !dk)
        blitpx(a, r->bottom, r->left, r->right);
    if (acc_cb(DDI_ROWS, 8 + ((h + 7) >> 3), fbuf))
        return 0;
    ACC_RUN();
    ax0 = r->left; ay0 = r->top; ax1 = r->right; ay1 = r->bottom;
    return 1;
}
/* vj zeichnen, d = Ziel (Clip); 0 = geht hier nicht. Ist die Karte
   massgeblich und das Bild hoeher gestreckt (dk), gehen die Zeilen gleich
   auf die Karte statt erst alle in den Schatten (6.10, Vollbild) */
static int vid_out(struct dcs FAR *d)
{
    BYTE FAR *t, FAR *la, FAR *lb, FAR *pl4;
    WORD px = b8 ? bpx : 1, n, lx, a0, an, last = 0xFFFF, b0, nb, nd = 0;
    short i, yy, c0 = 32767, c1 = -32768, y0 = 32767, y1 = -32768;
    DWORD st = 0x10000UL, p0;
    BYTE sc = (BYTE)(vj.w != (short)vj.sw), dk = 0;
    struct vr_s v;
    const BYTE FAR *s = 0;
    RECT q;
    tgt(d);
    if (tnp != NPC || TBAND && !b8)
        return 0;
    q.left = vj.x; q.top = vj.y; q.right = vj.x + vj.w; q.bottom = vj.y + vj.h;
    for (i = 0; i < d->c.n; i++) {      /* Huelle des Sichtbaren         */
        RECT c = d->c.r[i];
        rect_and(&c, &q);
        if (c.left >= c.right || c.top >= c.bottom)
            continue;
        if (c.left < c0) c0 = c.left;
        if (c.right > c1) c1 = c.right;
        if (c.top < y0) y0 = c.top;
        if (c.bottom > y1) y1 = c.bottom;
    }
    if (c0 >= c1)
        return 1;
    n = c1 - c0;
    if (n > SCR_W || (t = vj_seg()) == 0)
        return 0;
    la = t + VJ_ROWS;
    lb = la + SCR_W * px + 16;
    pl4 = lb + SCR_W * px + 16;
    lx = b8 ? 0 : c0 & 7;
    b0 = c0 >> 3;
    nb = ((c1 - 1) >> 3) - b0 + 1;
    if (sc)                             /* aufgerundet: genaue Vielfache
                                           treffen ihren Punkt           */
        st = (((DWORD)vj.sw << 16) + vj.w - 1) / vj.w;
    p0 = (DWORD)(c0 - vj.x) * st;
    a0 = (WORD)(p0 >> 16);              /* gebrauchte Quellpunkte        */
    an = (WORD)((p0 + (n - 1) * st) >> 16) - a0 + 1;
    if (vj.k && an > SCR_W)
        return 0;
    v.si = (WORD)(st >> 16);
    v.sf = (WORD)st;
    v.sa = (WORD)p0;
    v.n = n;
    v.px = px;
    v.d = lb + lx;
    if (ACQ && b8 && acc && (acc_caps & DDIC_ROWS) && !vj_nd &&
        n * px >= 128 && (WORD)vj.h - ((WORD)vj.h >> 2) >= vj.sh) {
        dk = 1;
        card_on(c0, y0, c1, y1);
        cbank = 0xFFFF;
    } else if (ACQ)                     /* mehrere Rechtecke: Luecken lesen */
        cpu_on(c0, y0, c1, y1, (BYTE)(d->c.n > 1));
    cpu_off();
    DB(c0, y0, c1, y1);
    fmemset(vj_dup, 0, sizeof vj_dup);
    for (yy = y0; yy < y1; yy++) {
        WORD r = vj.y + vj.h - 1 - yy;
        if (vj.sh != (WORD)vj.h)
            r = (WORD)((DWORD)r * vj.sh / (WORD)vj.h);
        if (r != last) {
            last = r;
            r += vj.sy;
            if (vj.rows)
                s = vj.rows[r];
            else {                      /* Kacheln im Abstand 8          */
                DWORD l = (DWORD)OFFOF(vj.bits) + mulw(r, vj.lp);
                s = MKFP(SELOF(vj.bits) + (WORD)(l >> 16) * 8, (WORD)l);
                if ((WORD)l + (DWORD)vj.lp > 0x10000UL) {
                    WORD a = (WORD)(0x10000UL - (WORD)l);
                    fmemcpy(dr_rb, s, a);
                    fmemcpy(dr_rb + a, MKFP(SELOF(s) + 8, 0), vj.lp - a);
                    s = dr_rb;
                }
            }
            if (!vj.k)
                s += (vj.sx + a0) * px;
            else {
                BYTE FAR *o = sc ? la : lb + lx;
                vj_conv(s, vj.sx + a0, an, o);
                s = o;
            }
            if (sc) {
                v.s = s;
                vr_sc(&v);
                s = lb + lx;
            }
            if (!b8) {
                if (s != lb + lx)
                    fmemcpy(lb + lx, s, n);
                vr_pl(vj_sel, OFFOF(lb), OFFOF(pl4), nb);
            }
        } else if (b8 && tscr) {        /* wie die Zeile darueber        */
            vj_dup[(yy - y0) >> 3] |= (BYTE)(1 << ((yy - y0) & 7));
            nd++;
        }
        if (b8) {
            BYTE FAR *o = dk ? 0 : row8(yy);
            BYTE du = (BYTE)(vj_dup[(yy - y0) >> 3] & (1 << ((yy - y0) & 7)));
            for (i = 0; i < d->c.n; i++) {
                const RECT FAR *c = &d->c.r[i];
                short l = c->left > c0 ? c->left : c0, e = c->right < c1 ? c->right : c1;
                if (yy < c->top || yy >= c->bottom || l >= e)
                    continue;
                if (!dk)
                    fmemcpy(o + l * px, s + (l - c0) * px, (e - l) * px);
                else if (!du || yy == c->top || yy == y0)
                    card_row(l, yy, s + (l - c0) * px, (e - l) * px);
            }
        } else
            for (i = 0; i < d->c.n; i++) {
                const RECT FAR *c = &d->c.r[i];
                short l = c->left > c0 ? c->left : c0, e = c->right < c1 ? c->right : c1;
                WORD k, m, p;
                BYTE mf, ml;
                if (yy < c->top || yy >= c->bottom || l >= e)
                    continue;
                k = l >> 3;
                m = ((e - 1) >> 3) - k;
                mf = (BYTE)(0xFF >> (l & 7));
                ml = (BYTE)(0xFF << (7 - ((e - 1) & 7)));
                if (!m)
                    mf &= ml;
                for (p = 0; p < 4; p++) {
                    const BYTE FAR *f = pl4 + p * VR_PB + (k - b0);
                    BYTE FAR *o = tb[p] + (WORD)yy * tpitch + k;
                    PL(p);
                    o[0] = (BYTE)((o[0] & ~mf) | (f[0] & mf));
                    if (!m)
                        continue;
                    if (m > 1)
                        fmemcpy(o + 1, f + 1, m - 1);
                    o[m] = (BYTE)((o[m] & ~ml) | (f[m] & ml));
                }
            }
    }
    /* lohnt die 2D-Einheit? ab einem Viertel gleicher Zeilen, nicht fuer
       schmale Bilder (ein Auftrag je Zeile) */
    if (!dk && (!tscr || !b8 || !acc || !(acc_caps & DDIC_ROWS) || nd < (WORD)(y1 - y0) >> 2 || n * px < 128))
        nd = 0;
    for (i = 0; i < d->c.n; i++) {
        RECT c = d->c.r[i];
        rect_and(&c, &q);
        if (c.left < c.right && c.top < c.bottom) {
            if ((nd || dk) && !vid_rows(&c, y0, dk) && dk) {
                vj_nd = 1;              /* Karte lehnt ab: wie bisher     */
                i = vid_out(d);
                vj_nd = 0;
                return i;
            }
            gdi_dirty(c.left, c.top, c.right, c.bottom);
        }
    }
    return 1;
}
/* DC fuer den schnellen Weg? Abbildung 1:1, keine Metadatei */
static struct dcs FAR *vid_dc(HDC hd)
{
    struct dcs FAR *d;
    struct bmp FAR *b;
    if (GXMF(hd) || (d = dptr(hd)) == 0 || d->mm != 1)
        return 0;
    if (d->mem && (dsn || (b = bptr(d->bmo)) == 0 || b->np != NPC))
        return 0;
    return d;
}
/* StretchDIBits ohne Strecken mit SRCCOPY */
static int vid_dib(HDC hd, short x, short y, short w, short h, short xs, short ys,
                   const BYTE FAR *bits, const BYTE FAR *bi, WORD use)
{
    static BYTE __far map[256];
    struct dcs FAR *d = vid_dc(hd);
    WORD bw, bh, bpp;
    BYTE FAR *t;
    if (!d || w <= 0 || h <= 0 || xs < 0 || ys < 0 || !SELOF(bits))
        return 0;
    if (*(const WORD FAR *)bi != 12 && (*(const DWORD FAR *)(bi + 16) || (long)*(const DWORD FAR *)(bi + 8) <= 0))
        return 0;                       /* gepackt oder von oben         */
    bpp = *(const WORD FAR *)(bi + (*(const WORD FAR *)bi == 12 ? 10 : 14));
    if (bpp != 8 && bpp != 24 && bpp != 4 && bpp != 1 || (t = vj_seg()) == 0)
        return 0;
    dib_pal = use == 1;
    gdi_dibhdr(bi, &bw, &bh, &bpp, map);
    if ((WORD)xs + (WORD)w > bw || (WORD)ys + (WORD)h > bh)
        return 0;
    if (bpp <= 8) {
        if (use == 1)                   /* DIB_PAL_COLORS wie cdib       */
            pal_dmap(hd, bi, bpp, map);
        vj_map(t, map, 1 << bpp);
    }
    vj.lp = (WORD)((((DWORD)bw * bpp + 31) >> 5) << 2);
    if (vj.lp > sizeof dr_rb)
        return 0;
    vj.x = LX(d, x); vj.y = LY(d, y);
    vj.w = vj.sw = w; vj.h = vj.sh = h;
    vj.sx = xs; vj.sy = ys;
    vj.k = bpp;
    vj.rows = 0;
    vj.bits = bits;
    return vid_out(d);
}
/* Filmbild w x hh ins Rechteck r (x, y, Breite, Hoehe) strecken (naechster
   Punkt). rows: Zeiger je Zeile, 0 unten; mit bi 8 Bit und Farbtabelle,
   sonst Punktwerte (gdi_vfmt). 0 = dieses Ziel nur ueber StretchDIBits */
int gdi_video(HDC hd, const RECT FAR *r, WORD w, WORD hh, BYTE FAR * FAR *rows,
              const BYTE FAR *bi)
{
    static BYTE __far map[256];
    struct dcs FAR *d = vid_dc(hd);
    WORD bw, bh, bpp;
    BYTE FAR *t;
    if (!d || (t = vj_seg()) == 0)
        return 0;
    if (r->right <= 0 || r->bottom <= 0)
        return 1;
    if ((WORD)r->right >> 5 >= w)       /* vid_out: Rundung des Schritts */
        return 0;
    vj.k = 0;
    if (bi) {
        fmemset(map, 0, 256);
        gdi_dibhdr(bi, &bw, &bh, &bpp, map);
        vj_map(t, map, 256);
        vj.k = (BYTE)bpp;               /* 8; GVF_PAL auch 1 und 4        */
    }
    vj.x = LX(d, r->left); vj.y = LY(d, r->top);
    vj.w = r->right; vj.h = r->bottom;
    vj.sx = vj.sy = 0;
    vj.sw = w; vj.sh = hh;
    vj.rows = rows;
    return vid_out(d);
}
