/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Cirrus Logic GD5430/40, GD5434, GD5436, GD5446 (auch
 * die Cirrus-Karte von QEMU) und GD5480: Modus einstellen und zurueck zum
 * Textmodus, 2D-Einheit, Mauszeiger. Regeln fuer Kerne: hw.h.
 *
 * Alle Register sind Ports der VGA (3C0h-3DFh), das BIOS braucht er nicht.
 * Den Bildspeicher sieht er linear in BAR 0.
 *
 * Die 6.x laesst den Modus dem VESA-BIOS, zeichnet in 8 bis 32 Bit und auch
 * auf GD5426-GD5429 (ISA/VLB). Dafuer der Teil "ohne eigenen Modus" am Ende:
 * cl_adopt statt cl_begin/cl_set, dann cl_col und cl_run. Ab dem GD5429 gehen
 * diese Auftraege auch ohne Ports, ueber die Register im Speicher (k->mm,
 * vorher cl_mmio) - so darf die Einheit benutzen, wer keine Ports hat.
 *
 * Nachgelesen, eigene Umsetzung: X.Org-Treiber cirrus (MIT: alp_driver.c,
 * alp_hwcurs.c, CirrusClk.c) und CIRRUS.SYS der 6.x (drivers/cirrus.c).
 *
 * Der Teil mit eigenem Modus kann nur 16 Bit je Punkt.
 *
 * Ablauf der Huelle, "warten" heisst: mit Frist wiederholen
 *   cl_id, cl_alive, cl_begin, cl_save; cl_set           ... am Ende cl_text
 *   In die letzten 4 KB des Bildspeichers gehoeren ab CL_PAT acht Byte FFh
 *   (Muster zum Fuellen) und ab CL_CUR das Bild des Zeigers
 *   Die Einheit nimmt immer nur einen Auftrag: vor jedem Aufruf und vor
 *   eigenen Zugriffen auf den Bildspeicher warten auf !cl_busy()
 */
#ifndef CL_H
#define CL_H
#include "hw.h"

#define CL_SEQ      0x3C4
#define CL_GC       0x3CE
#define CL_CRT      0x3D4
#define CL_PAT      0x0000              /* in den letzten 4 KB            */
#define CL_BITS     0x0100              /* bis CL_CUR frei                */
#define CL_CUR      0x0F00

#define CL_5430     1                   /* und 5440                       */
#define CL_5434     2
#define CL_5434S    4                   /* langsamer Speicher             */
#define CL_5436     8
#define CL_5446     16
#define CL_5480     32
#define CL_5426     64                  /* und 5428, nur 6.x             */
#define CL_5429     128                 /* nur 6.x                        */

struct cl {
    uint8_t kind, mode;
    uint16_t w, h, pitch, kb;           /* Punkte, Byte je Zeile, Speicher */
    uint16_t fg, bg, key;               /* zuletzt gesetzt                */
    uint8_t sx, sy, cur;                /* Zeiger: geladene Verschiebung  */
    uint8_t c_and[128], c_xor[128];
    uint8_t saved;
    uint8_t s_misc, s_06, s_hdr, s_seq[6], s_cr[3], s_gc[5];
    /* nur "ohne eigenen Modus" */
    HWREGS mm;                          /* Register im Speicher, 0 = Ports */
    uint16_t maxw, maxh;                /* Byte und Zeilen je Auftrag     */
    uint8_t bsh, wide;                  /* Byte je Punkt = 1 << bsh; Farben
                                           mit 32 Bit                     */
};

struct cl_mode {
    uint8_t mhz, pos;                   /* pos: Sync positiv              */
    uint8_t num, den;                   /* 28,636 MHz * num / (den & 3Eh),
                                           Bit 0: noch einmal halbiert    */
    uint16_t w, h;
    uint8_t cr[25];
};
/* Zeitgebung wie in s3v.h (VESA, 75 Hz) */
#define CL_CR(w, hs, he, ht, h, vs, ve, vt) { \
    ((ht) >> 3) - 5, ((w) >> 3) - 1, ((w) >> 3) - 1, \
    ((((ht) >> 3) - 1) & 0x1F) | 0x80, (hs) >> 3, \
    ((((ht) >> 3) - 1) & 0x20) << 2 | (((he) >> 3) & 0x1F), ((vt) - 2) & 0xFF, \
    (((vt) - 2) >> 8 & 1) | (((h) - 1) >> 8 & 1) << 1 | (((vs) - 1) >> 8 & 1) << 2 | \
    (((h) - 1) >> 8 & 1) << 3 | 0x10 | (((vt) - 2) >> 9 & 1) << 5 | \
    (((h) - 1) >> 9 & 1) << 6 | (((vs) - 1) >> 9 & 1) << 7, \
    0, (((h) - 1) >> 9 & 1) << 5 | 0x40, 0x20, 0, 0, 0, 0, 0, \
    ((vs) - 1) & 0xFF, (((ve) - 1) & 0x0F) | 0x20, ((h) - 1) & 0xFF, \
    ((w) >> 2) & 0xFF, 0, ((h) - 1) & 0xFF, ((vt) - 1) & 0xFF, 0xC3, 0xFF }
static const struct cl_mode cl_modes[] = {
    { 79, 1, 0x6E, 0x28, 1024, 768,
      CL_CR(1024, 1040, 1136, 1312, 768, 769, 772, 800) },
    { 50, 1, 0x65, 0x3A, 800, 600,
      CL_CR(800, 816, 896, 1056, 600, 601, 604, 625) },
    { 32, 0, 0x42, 0x1F, 640, 480,
      CL_CR(640, 656, 720, 840, 480, 481, 484, 500) }
};
#define CL_MODES (sizeof cl_modes / sizeof *cl_modes)

static uint8_t cl_rd(uint16_t port, uint8_t i)
{
    hw_wr8(port, 0, i);
    return hw_rd8(port, 1);
}
static void cl_wr(uint16_t port, uint8_t i, uint8_t v)
{
    hw_wr8(port, 0, i);
    hw_wr8(port, 1, v);
}
static void cl_wr2(uint8_t i, uint16_t v)
{
    cl_wr(CL_GC, i, (uint8_t)v);
    cl_wr(CL_GC, i + 1, (uint8_t)(v >> 8));
}

/* PCI-Kennung (Geraet) -> 1 = diese Karten */
static int cl_id(struct cl *k, uint16_t dev)
{
    k->kind = dev == 0xA0 ? CL_5430 : dev == 0xA8 ? CL_5434 :
              dev == 0xA4 ? CL_5434S : dev == 0xAC ? CL_5436 :
              dev == 0xB8 ? CL_5446 : dev == 0xBC ? CL_5480 : 0;
    return k->kind != 0;
}

/* Antwortet sie an den Ports der VGA? Schaltet nichts um */
static int cl_alive(void)
{
    uint8_t o, ok;
    if (!(hw_rd8(0x3CC, 0) & 1))
        return 0;                       /* einfarbig, oder niemand da     */
    o = cl_rd(CL_SEQ, 0x06);
    cl_wr(CL_SEQ, 0x06, 0x12);          /* Erweiterungen frei             */
    ok = cl_rd(CL_SEQ, 0x06) == 0x12 && cl_rd(CL_CRT, 0x27) >= 0xA0;
    if (o != 0x12)
        cl_wr(CL_SEQ, 0x06, 0);
    return ok;
}

/* Modus nr vormerken -> 1, 0 = kann die Karte nicht. Mehr als 50 MHz holt
   der halb so breite Speicher der kleineren Karten nicht */
static int cl_begin(struct cl *k, uint8_t nr)
{
    uint8_t o, f;
    o = cl_rd(CL_SEQ, 0x06);
    cl_wr(CL_SEQ, 0x06, 0x12);
    f = cl_rd(CL_SEQ, 0x0F);
    k->kb = (f & 0x18) == 0x18 ? 2048 : (f & 0x18) == 0x08 ? 512 : 1024;
    if ((f & 0x98) == 0x98 && k->kind != CL_5430)
        k->kb = 4096;
    if (o != 0x12)
        cl_wr(CL_SEQ, 0x06, 0);
    if (nr >= CL_MODES ||
        (cl_modes[nr].mhz > 50 && (k->kind & (CL_5430 | CL_5434S) || k->kb < 2048)))
        return 0;
    k->mode = nr;
    k->w = cl_modes[nr].w;
    k->h = cl_modes[nr].h;
    k->pitch = k->w << 1;
    return (uint16_t)(hw_mul16(k->pitch, k->h) >> 10) + 5 <= k->kb;
}

/* ---- Modus ----------------------------------------------------------- */

static const uint8_t cl_seqs[6] = { 0x07, 0x0E, 0x12, 0x13, 0x17, 0x1E };
static const uint8_t cl_crs[3] = { 0x1A, 0x1B, 0x1D };
static const uint8_t cl_gcs[5] = { 0x09, 0x0A, 0x0B, 0x17, 0x18 };

/* Das versteckte Register des DAC: nach vier Mal Lesen der Maske */
static void cl_dac(void)
{
    uint8_t i;
    (void)hw_rd8(0x3C8, 0);             /* zaehlt wieder von vorn         */
    for (i = 0; i < 4; i++)
        (void)hw_rd8(0x3C6, 0);
}

static void cl_save(struct cl *k)
{
    uint8_t i;
    k->s_misc = hw_rd8(0x3CC, 0);
    k->s_06 = cl_rd(CL_SEQ, 0x06);
    cl_wr(CL_SEQ, 0x06, 0x12);
    for (i = 0; i < 6; i++)
        k->s_seq[i] = cl_rd(CL_SEQ, cl_seqs[i]);
    for (i = 0; i < 3; i++)
        k->s_cr[i] = cl_rd(CL_CRT, cl_crs[i]);
    for (i = 0; i < 5; i++)
        k->s_gc[i] = cl_rd(CL_GC, cl_gcs[i]);
    cl_dac();
    k->s_hdr = hw_rd8(0x3C6, 0);
    (void)hw_rd8(0x3C8, 0);
    k->saved = 1;
}

/* Zurueck; die Register der VGA selbst setzt danach die Huelle */
static void cl_text(struct cl *k)
{
    uint8_t i;
    if (!k->saved)
        return;
    cl_wr(CL_SEQ, 0x06, 0x12);
    cl_wr(CL_SEQ, 1, 0x21);             /* dunkel                         */
    cl_wr(CL_GC, 0x31, 0x04);           /* Einheit zuruecksetzen          */
    for (i = 0; i < 6; i++)
        cl_wr(CL_SEQ, cl_seqs[i], k->s_seq[i]);
    for (i = 0; i < 3; i++)
        cl_wr(CL_CRT, cl_crs[i], k->s_cr[i]);
    for (i = 0; i < 5; i++)
        cl_wr(CL_GC, cl_gcs[i], k->s_gc[i]);
    cl_wr(CL_GC, 0x31, 0);
    cl_dac();
    hw_wr8(0x3C6, 0, k->s_hdr);
    hw_wr8(0x3C2, 0, k->s_misc);
    cl_wr(CL_SEQ, 0x06, k->s_06 == 0x12 ? 0x12 : 0);
}

static void cl_set(struct cl *k)
{
    const struct cl_mode *m = &cl_modes[k->mode];
    uint8_t i;
    static const uint8_t gc[9] = { 0, 0, 0, 0, 0, 0x40, 0x05, 0x0F, 0xFF };

    cl_wr(CL_SEQ, 0x06, 0x12);
    cl_wr(CL_SEQ, 0, 0x03);
    cl_wr(CL_SEQ, 1, 0x21);             /* noch dunkel                    */
    cl_wr(CL_SEQ, 2, 0x0F);
    cl_wr(CL_SEQ, 3, 0);
    cl_wr(CL_SEQ, 4, 0x0E);
    cl_wr(CL_GC, 0x31, 0x04);           /* Einheit zuruecksetzen          */
    cl_wr(CL_GC, 0x31, 0);
    /* linear, 16 Bit; die oberen Bits gehoeren ISA-Karten */
    cl_wr(CL_SEQ, 0x07, (cl_rd(CL_SEQ, 0x07) & 0xE0) | 0x17);
    cl_wr(CL_SEQ, 0x12, 0);
    /* Register nicht im Speicher zeigen: sie laegen ueber dem Zeiger */
    cl_wr(CL_SEQ, 0x17, cl_rd(CL_SEQ, 0x17) & ~0x04);
    cl_wr(CL_GC, 0x09, 0);
    cl_wr(CL_GC, 0x0A, 0);
    cl_wr(CL_GC, 0x0B, 0x20);
    for (i = 0; i < 9; i++)
        cl_wr(CL_GC, i, gc[i]);
    cl_wr(CL_GC, 0x17, (cl_rd(CL_GC, 0x17) & ~0x04) | 0x08);
    cl_wr(CL_GC, 0x18, cl_rd(CL_GC, 0x18) & ~0x20);

    cl_wr(CL_SEQ, 0x0E, m->num);        /* Takt 3                         */
    cl_wr(CL_SEQ, 0x1E, m->den);
    hw_wr8(0x3C2, 0, m->pos ? 0x2F : 0xEF);
    cl_wr(CL_CRT, 0x11, 0x20);          /* Sperre auf                     */
    for (i = 0; i < 25; i++)
        cl_wr(CL_CRT, i, m->cr[i]);
    cl_wr(CL_CRT, 0x1A, 0);
    cl_wr(CL_CRT, 0x1B, (cl_rd(CL_CRT, 0x1B) & 0xA2) | 0x22 |
                        (uint8_t)(k->pitch >> 7 & 0x10));
    cl_wr(CL_CRT, 0x1D, cl_rd(CL_CRT, 0x1D) & 0x7F);
    cl_dac();
    hw_wr8(0x3C6, 0, 0xC1);             /* 5-6-5                          */
    (void)hw_rd8(0x3C8, 0);
    hw_wr8(0x3C6, 0, 0xFF);

    (void)hw_rd8(0x3DA, 0);             /* Attribute: Index zuerst        */
    for (i = 0; i < 0x15; i++) {
        hw_wr8(0x3C0, 0, i);
        hw_wr8(0x3C0, 0, i < 0x10 ? i : i == 0x10 ? 0x41 : i == 0x12 ? 0x0F : 0);
    }
    hw_wr8(0x3C0, 0, 0x20);

    cl_wr(CL_SEQ, 0x12, 0x02);          /* Farben des Zeigers: 0 und 15   */
    hw_wr8(0x3C8, 0, 0x00);
    for (i = 0; i < 3; i++)
        hw_wr8(0x3C9, 0, 0x00);
    hw_wr8(0x3C8, 0, 0x0F);
    for (i = 0; i < 3; i++)
        hw_wr8(0x3C9, 0, 0x3F);
    cl_wr(CL_SEQ, 0x12, 0);
    cl_wr(CL_SEQ, 0x13, 0x3F);          /* die letzten 256 Byte           */
    k->cur = 0;

    /* was bei jedem Auftrag gleich ist */
    cl_wr2(0x24, k->pitch);
    cl_wr2(0x26, k->pitch);
    cl_wr(CL_GC, 0x2F, 0);
    if (k->kind & (CL_5436 | CL_5446 | CL_5480))
        cl_wr(CL_GC, 0x33, 0);
    cl_wr2(0x38, 0);
    k->fg = k->bg = k->key = 0;
    cl_wr(CL_GC, 0x10, 0);
    cl_wr(CL_GC, 0x11, 0);
    cl_wr2(0x34, 0);
    cl_wr(CL_SEQ, 1, 0x01);             /* hell                           */
}

/* ---- 2D-Einheit ------------------------------------------------------ */

static int cl_busy(void)
{
    return cl_rd(CL_GC, 0x31) & 0x09;
}

static void cl_fg(struct cl *k, uint16_t c)
{
    if (c != k->fg) {
        k->fg = c;
        cl_wr(CL_GC, 0x01, (uint8_t)c);
        cl_wr(CL_GC, 0x11, (uint8_t)(c >> 8));
    }
}
static void cl_bg(struct cl *k, uint16_t c)
{
    if (c != k->bg) {
        k->bg = c;
        cl_wr(CL_GC, 0x00, (uint8_t)c);
        cl_wr(CL_GC, 0x10, (uint8_t)(c >> 8));
    }
}

/* Verknuepfung r: Bit (Farbe << 1 | Bild) -> GR32h */
static const uint8_t cl_rops[16] = {
    0x00, 0x90, 0x50, 0xD0, 0x09, 0x0B, 0x59, 0xDA, 0x05, 0x95, 0x06, 0xD6, 0x0D, 0xAD, 0x6D, 0x0E
};
/* mode: 01h rueckwaerts, 04h Daten vom Prozessor, 08h Loecher lassen, 10h 16
   Bit je Punkt, 40h Muster 8 x 8, 80h aus Bits Farben machen */
static void cl_blt(uint32_t src, uint32_t dst, uint16_t w, uint16_t h,
                   uint8_t mode, uint8_t rop)
{
    cl_wr2(0x20, (w << 1) - 1);
    cl_wr2(0x22, h - 1);
    cl_wr2(0x28, (uint16_t)dst);
    cl_wr(CL_GC, 0x2A, (uint8_t)(dst >> 16));
    if (!(mode & 0x04)) {
        cl_wr2(0x2C, (uint16_t)src);
        cl_wr(CL_GC, 0x2E, (uint8_t)(src >> 16));
    }
    cl_wr(CL_GC, 0x30, mode | 0x10);
    cl_wr(CL_GC, 0x32, rop);
    cl_wr(CL_GC, 0x31, 0x02);           /* los                            */
}
static uint32_t cl_at(struct cl *k, uint16_t x, uint16_t y)
{
    return hw_mul16(y, k->pitch) + (x << 1);
}
static uint32_t cl_top(struct cl *k)
{
    return (uint32_t)(k->kb - 4) << 10;
}

/* Rechtecke liegen immer ganz im Bild und sind nie leer */
static void cl_fill(struct cl *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint16_t c)
{
    cl_fg(k, c);
    cl_blt(cl_top(k) + CL_PAT, cl_at(k, x, y), w, h, 0xC0, 0x0D);
}
static void cl_invert(struct cl *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    cl_blt(cl_top(k) + CL_PAT, cl_at(k, x, y), w, h, 0xC0, 0x0B);
}
static void cl_copy(struct cl *k, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h)
{
    uint8_t back = sy < dy || (sy == dy && sx < dx);
    uint32_t s = cl_at(k, sx, sy), d = cl_at(k, dx, dy), e;
    if (back) {                         /* vom letzten Byte an            */
        e = cl_at(k, w - 1, h - 1) + 1;
        s += e;
        d += e;
    }
    cl_blt(s, d, w, h, back, 0x0D);
}
/* Einfarbiges Bild, 1 = fg. Danach schreibt die Huelle die Bits irgendwohin in
   den Bildspeicher, in Doppelworten: je Zeile (w + 7) / 8 Byte ohne Luecke,
   Punkt 0 im Bit 7, am Ende auf vier Byte aufgefuellt. Am besten ab CL_BITS:
   was die Einheit davon nicht mehr braucht, landet im Speicher */
static void cl_mono(struct cl *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint16_t fg, uint16_t bg, uint8_t trans)
{
    cl_fg(k, fg);
    if (trans) {                        /* manche vergleichen die Farbe   */
        bg = ~fg;
        if (bg != k->key)
            cl_wr2(0x34, k->key = bg);
    }
    cl_bg(k, bg);
    cl_blt(0, cl_at(k, x, y), w, h, trans ? 0x8C : 0x84, 0x0D);
}

/* ---- Zeiger ---------------------------------------------------------- */

/* Form um sx, sy nach links oben verschoben nach mem = CL_CUR; die Karte kann
   ihn nicht ueber den Rand schieben. Vorher warten auf !cl_busy() */
static void cl_shape(struct cl *k, HWMEM mem)
{
    uint8_t r, b, i, s = k->sx & 7, x, a;
    for (r = 0; r < 32; r++)
        for (b = 0; b < 4; b++) {
            x = 0;
            a = 0xFF;
            i = b + (k->sx >> 3);
            if (r + k->sy < 32 && i < 4) {
                i += (uint8_t)((r + k->sy) << 2);
                x = k->c_xor[i] << s;
                a = k->c_and[i] << s;
                if (s && (i & 3) < 3) {
                    x |= k->c_xor[i + 1] >> (8 - s);
                    a |= k->c_and[i + 1] >> (8 - s);
                } else if (s)
                    a |= 0xFF >> (8 - s);
            }
            mem[r * 4 + b] = x;
            mem[r * 4 + b + 128] = (uint8_t)~a;
        }
}
static void cl_cursor(struct cl *k, const uint8_t *andm, const uint8_t *xorm)
{
    uint8_t i;
    for (i = 0; i < 128; i++) {
        k->c_and[i] = andm[i];
        k->c_xor[i] = xorm[i];
    }
}
/* -> 1: vorher cl_shape rufen, die Verschiebung ist neu. Danach cl_curpos */
static int cl_curshift(struct cl *k, int16_t x, int16_t y)
{
    uint8_t sx = x >= 0 ? 0 : x > -32 ? (uint8_t)-x : 31;
    uint8_t sy = y >= 0 ? 0 : y > -32 ? (uint8_t)-y : 31;
    if (sx == k->sx && sy == k->sy)
        return 0;
    k->sx = sx;
    k->sy = sy;
    return 1;
}
static void cl_curpos(struct cl *k, int16_t x, int16_t y, uint8_t on)
{
    if (x <= -32 || y <= -32)
        on = 0;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (on) {
        cl_wr(CL_SEQ, (uint8_t)(0x10 | (x & 7) << 5), (uint8_t)(x >> 3));
        cl_wr(CL_SEQ, (uint8_t)(0x11 | (y & 7) << 5), (uint8_t)(y >> 3));
    }
    if (on != k->cur) {
        k->cur = on;
        cl_wr(CL_SEQ, 0x12, on);
    }
}

/* ---- ohne eigenen Modus (6.x) ---------------------------------------- */

#define CL_MMWIN    0x1000              /* eingeblendet ab B8000h         */

/* Kennung aus CR27h -> 1 = hat eine 2D-Einheit */
static int cl_crid(struct cl *k, uint8_t id)
{
    id &= 0xFC;
    k->kind = id == 0x90 || id == 0x98 ? CL_5426 : id == 0x9C ? CL_5429 :
              id == 0xA0 ? CL_5430 : id == 0xA4 ? CL_5434S : id == 0xA8 ? CL_5434 :
              id == 0xAC ? CL_5436 : id == 0xB8 ? CL_5446 : id >= 0xBC ? CL_5480 : 0;
    k->wide = id >= 0xA4;
    k->maxw = id >= 0xA8 ? 8192 : 2048;
    k->maxh = id >= 0xAC ? 2048 : 1024;
    return k->kind != 0;
}
/* Modus steht schon -> 1 = damit geht es */
static int cl_adopt(struct cl *k, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp)
{
    if (bpp != 8 && bpp != 15 && bpp != 16 && (bpp != 32 || k->maxw < 8192))
        return 0;
    k->bsh = bpp == 8 ? 0 : bpp == 32 ? 2 : 1;
    if (!w || !h || pitch > 8191 || pitch & ((1 << k->bsh) - 1) ||
        w > pitch >> k->bsh || w > k->maxw >> k->bsh)
        return 0;
    k->w = w;
    k->h = h;
    k->pitch = pitch;
    return 1;
}
/* Register im Speicher bei B8000h zeigen (nur im Grafikmodus) -> 1 = kann
   die Karte; index 3C4h stellt die Huelle wieder her */
static int cl_mmio(struct cl *k, uint8_t on)
{
    if (k->kind == CL_5426)
        return 0;
    cl_wr(CL_SEQ, 0x17, (cl_rd(CL_SEQ, 0x17) & ~(on ? 0x44 : 0x04)) | (on ? 0x04 : 0));
    return 1;
}
static int cl_mbusy(struct cl *k)
{
    return k->mm ? hm_rd8(k->mm, 0x40) & 0x09 : cl_busy();
}
static void cl_stat(struct cl *k, uint8_t v)
{
    if (k->mm)
        hm_wr8(k->mm, 0x40, v);
    else
        cl_wr(CL_GC, 0x31, v);
}
static void cl_reset(struct cl *k)
{
    cl_stat(k, 0x04);
    cl_stat(k, 0);
}
/* Farben; ueber Ports sind es auch Register der VGA: die Huelle stellt GR00h
   und GR01h danach zurueck */
static void cl_col(struct cl *k, uint8_t front, uint32_t c)
{
    if (k->mm) {
        if (k->wide)
            hm_wr32(k->mm, front << 2, c);
        else
            hm_wr16(k->mm, front << 2, (uint16_t)c);
        return;
    }
    cl_wr(CL_GC, front, (uint8_t)c);
    cl_wr(CL_GC, 0x10 | front, (uint8_t)((uint16_t)c >> 8));
    if (k->wide) {
        cl_wr(CL_GC, 0x12 | front, (uint8_t)(c >> 16));
        cl_wr(CL_GC, 0x14 | front, (uint8_t)(c >> 24));
    }
}
/* Farbe, die beim Loecherlassen nicht geschrieben wird (GD5426/28 vergleichen,
   die anderen sehen auf die Bits) */
static void cl_skip(struct cl *k, uint16_t c)
{
    if (!k->bsh)
        c = (c & 0xFF) | c << 8;
    if (k->mm) {
        hm_wr16(k->mm, 0x1C, c);
        hm_wr16(k->mm, 0x20, 0);
    } else {
        cl_wr2(0x34, c);
        cl_wr2(0x38, 0);
    }
}
/* Auftrag: mode wie cl_blt (ohne die Farbtiefe), bytes je Zeile bis maxw, h bis
   maxh. Rueckwaerts zeigen src und dst auf das letzte Byte */
static void cl_run(struct cl *k, uint32_t src, uint32_t dst, uint16_t bytes, uint16_t h,
                   uint8_t mode, uint8_t rop)
{
    mode |= k->bsh == 2 ? 0x30 : k->bsh << 4;
    if (k->mm) {
        hm_wr32(k->mm, 0x08, (uint32_t)(uint16_t)(h - 1) << 16 | (uint16_t)(bytes - 1));
        hm_wr32(k->mm, 0x0C, (uint32_t)k->pitch << 16 | k->pitch);
        hm_wr32(k->mm, 0x10, dst);
        hm_wr32(k->mm, 0x14, src);      /* Byte 3: Maske 0                */
        hm_wr8(k->mm, 0x18, mode);
        hm_wr8(k->mm, 0x1A, rop);
        if (k->maxh == 2048)
            hm_wr8(k->mm, 0x1B, 0);
        hm_wr8(k->mm, 0x40, 0x02);
        return;
    }
    cl_wr2(0x20, bytes - 1);
    cl_wr2(0x22, h - 1);
    cl_wr2(0x24, k->pitch);
    cl_wr2(0x26, k->pitch);
    cl_wr2(0x28, (uint16_t)dst);
    cl_wr(CL_GC, 0x2A, (uint8_t)(dst >> 16));
    cl_wr2(0x2C, (uint16_t)src);
    cl_wr(CL_GC, 0x2E, (uint8_t)(src >> 16));
    cl_wr(CL_GC, 0x2F, 0);
    cl_wr(CL_GC, 0x30, mode);
    cl_wr(CL_GC, 0x32, rop);
    if (k->maxh == 2048)
        cl_wr(CL_GC, 0x33, 0);
    cl_wr(CL_GC, 0x31, 0x02);
}

#endif
