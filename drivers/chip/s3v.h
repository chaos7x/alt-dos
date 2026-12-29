/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern S3 ViRGE, ViRGE/DX, /GX, /VX, /GX2 und Trio3D/2X:
 * Modus einstellen und zurueck zum Textmodus, Fuellen, Umkehren, Kopieren,
 * Text und Farbbilder, Mauszeiger. Regeln fuer Kerne: hw.h.
 *
 * Die gemeinsamen Teile (CRTC, Sichern, Zeiger) benutzt auch der Kern der
 * aelteren Trio-Karten, s3t.h; dort laufen die Register der VGA ueber Ports.
 *
 * Alles geht ueber das Registerfenster (64 KB im Speicher, 16 MB hinter dem
 * Bildspeicher in BAR 0), auch die Register der VGA (8000h + Port): Ports und
 * das BIOS braucht er nicht, darf also ausserhalb des Kernels laufen.
 *
 * Nachgelesen, eigene Umsetzung: Moduseinstellung im X.Org-Treiber s3virge
 * (MIT: s3v_driver.c, s3v_hwcurs.c); die 2D-Einheit wie in S3VIRGE.SYS
 * (drivers/s3virge.c).
 *
 * Die 2D-Einheit kennt hoechstens 16 Bit je Punkt (24 nutzt der Kern nicht).
 * 32 Bit laufen beim Fuellen, Umkehren und Kopieren als doppelt so viele
 * Punkte zu 16 Bit; Text und Farbbilder schreibt dann die Huelle selbst in den
 * Bildspeicher. Ist eine Zeile laenger als S3V_STRIDE Byte (1024 x 32 Bit),
 * steht k->lines, und jeder Auftrag darf nur eine Zeile hoch sein.
 *
 * 6.x: den Modus stellt dort das BIOS ein. Statt s3v_begin bis s3v_set ruft
 * die Huelle s3v_adopt und vor dem Zeichnen s3v_state; dazu kommen 8 Bit je
 * Punkt, s3v_xor und fuer k->lines die Auftraege je Zeile (s3v_op, s3v_span,
 * s3v_dset, s3v_dline). Der Zeiger bleibt dort im Treiber (Ring 0).
 *
 * Ablauf der Huelle, "warten" heisst: mit Frist wiederholen
 *   s3v_id, regs eintragen, s3v_begin, s3v_alive
 *   s3v_save; s3v_set(0), 10 ms Pause, s3v_set(1)   ... am Ende s3v_text
 *   je Auftrag: warten, bis s3v_room() >= S3V_ROOM, dann s3v_fill ...
 *   vor eigenen Zugriffen auf den Bildspeicher warten auf !s3v_busy()
 */
#ifndef S3V_H
#define S3V_H
#include "hw.h"
#include "line.h"

#define S3V_BASE    0x01000000UL        /* Registerfenster ab dort in BAR 0 */
#define S3V_REGS    0x10000UL
#define S3V_ROOM    8                   /* reicht fuer jeden Auftrag      */
#define S3V_DATA    0x8000              /* Bilddaten: regs + 0 bis hier   */
#define S3V_STRIDE  4088

#define S3_SUBSYS   0x8504
#define S3_ADVFUNC  0x850C
#define S3_FIFO     0x8200
#define S3_SRCBASE  0xA4D4
#define S3_DSTBASE  0xA4D8
#define S3_CLIPLR   0xA4DC
#define S3_CLIPTB   0xA4E0
#define S3_STRIDES  0xA4E4
#define S3_MONO0    0xA4E8
#define S3_MONO1    0xA4EC
#define S3_PATBG    0xA4F0
#define S3_PATFG    0xA4F4
#define S3_SRCBG    0xA4F8
#define S3_SRCFG    0xA4FC
#define S3_CMD      0xA500
#define S3_WH       0xA504
#define S3_SRCXY    0xA508
#define S3_DSTXY    0xA50C              /* startet den Auftrag            */

/* Linie: eigener Satz, je Register + 400h */
#define S3_LDSTBASE 0xA8D8
#define S3_LSTRIDES 0xA8E4
#define S3_LPATFG   0xA8F4
#define S3_LCMD     0xA900
#define S3_LXEND    0xA96C              /* x des ersten << 16 | letzten Punkts */
#define S3_LDX      0xA970              /* x je Zeile, 12.20              */
#define S3_LXSTART  0xA974
#define S3_LYSTART  0xA978              /* unterste Zeile                 */
#define S3_LYCNT    0xA97C              /* Bit 31 nach rechts, Zeilen; startet */

/* CMD */
#define SC_AUTO     0x00000001UL
#define SC_CLIP     0x00000002UL
#define SC_16       0x00000004UL
#define SC_DRAW     0x00000020UL
#define SC_MONO     0x00000040UL        /* Quelle: 1 Bit je Punkt         */
#define SC_CPU      0x00000080UL        /* Quelle: Daten vom Prozessor    */
#define SC_MONOPAT  0x00000100UL
#define SC_TRANS    0x00000200UL        /* Bits 0 bleiben stehen          */
#define SC_DW       0x00000800UL        /* Zeilen zu ganzen Doppelworten  */
#define SC_NOT      (0x55UL << 17)      /* Verknuepfung: nicht Ziel       */
#define SC_COPY     (0xCCUL << 17)
#define SC_PAT      (0xF0UL << 17)
#define SC_XOR      (0x5AUL << 17)
#define SC_ROPS(r)  ((uint32_t)((r) * 0x11U) << 17)    /* rop mit Quelle */
#define SC_ROPP(r)  ((uint32_t)(((r) & 3) * 5U | ((r) >> 2) * 0x50U) << 17) /* Muster */
#define SC_KEEP     (0xAAUL << 17)      /* Ziel bleibt                    */
#define SC_XP       0x02000000UL        /* nach rechts                    */
#define SC_YP       0x04000000UL        /* nach unten                     */
#define SC_RECT     0x10000000UL        /* Rechteck, sonst BitBLT         */
#define SC_LINE     0x18000000UL
#define SC_ALL      (SC_AUTO | SC_16 | SC_DRAW)

/* Bauarten */
#define S3V_VIRGE   1
#define S3V_DX      2                   /* auch GX                        */
#define S3V_VX      4
#define S3V_GX2     8                   /* und Trio3D/2X                  */
#define S3V_TRIO    16                  /* Trio32/64, 64V+, 64V2: s3t.h   */

#define S3T_V2      0x8901              /* Trio64V2                       */

struct s3v {
    HWREGS regs;
    uint16_t dev;                       /* PCI-Kennung der Karte          */
    uint8_t kind;                       /* S3V_*                          */
    uint8_t mode;                       /* Zeile in s3v_modes             */
    uint8_t deep;                       /* 0 = 16 Bit je Punkt, 1 = 32,
                                           2 = 8 (nur s3v_adopt)          */
    uint8_t lines;                      /* nur einzeilige Auftraege       */
    uint8_t cur;                        /* Zeiger ist an                  */
    uint8_t rop;                        /* 0 = setzen, sonst verknuepfen
                                           s3v_fill, _bres, _copy, _mono, _image,
                                           _dset ihre Farbe S mit dem Bild D:
                                           Bit (S << 1 | D) von rop       */
    uint16_t w, h;
    uint16_t pitch;                     /* Byte je Zeile                  */
    uint32_t cmd, sbase, dbase;         /* zuletzt gesetzt                */
    uint8_t saved;
    uint8_t s_misc, s_38, s_39, s_08, s_seq[6], s_cr[33];
    uint8_t s_fifo[4];
};

/* Zeitgebung nach VESA wie in mga.h; Takte ausgerechnet, denn Kerne teilen
   nicht: 14,318 MHz * (M + 2) / (N + 2) / 2^R, vor dem Teilen durch 2^R
   135-270 MHz (ViRGE, DX), 170-340 (GX2, Trio3D/2X), 220-440 (VX) */
struct s3v_mode {
    uint16_t w, hs, he, ht, h, vs, ve, vt;
    uint8_t pos;                        /* Sync positiv                   */
    uint8_t mhz;
    uint8_t m[3], n[3];                 /* SR13, SR12: ViRGE/DX, GX2, VX  */
};
static const struct s3v_mode s3v_modes[] = {
    { 1024, 1040, 1136, 1312,  768,  769,  772,  800, 1,  79,
      { 0x1F, 0x40, 0x40 }, { 0x21, 0x81, 0x41 } },
    {  800,  816,  896, 1056,  600,  601,  604,  625, 1,  50,
      { 0x51, 0x51, 0x51 }, { 0x44, 0x84, 0x61 } },
    {  640,  656,  720,  840,  480,  481,  484,  500, 0,  32,
      { 0x56, 0x56, 0x56 }, { 0x63, 0xC3, 0x63 } },
    { 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, 1, 108,
      { 0x77, 0x77, 0x77 }, { 0x26, 0x46, 0x42 } }
};
#define S3V_MODES (sizeof s3v_modes / sizeof *s3v_modes)

/* PCI-Kennung (Geraet) -> 1 = diese Karten; danach regs setzen. Die Trio3D
   ohne 2X (8904h) fehlt: sie fuellt laut X.Org fehlerhaft */
static int s3v_id(struct s3v *k, uint16_t dev)
{
    k->kind = dev == 0x5631 ? S3V_VIRGE : dev == 0x8A01 ? S3V_DX :
              dev == 0x883D ? S3V_VX : dev == 0x8A10 || dev == 0x8A13 ? S3V_GX2 : 0;
    k->dev = dev;
    return k->kind != 0;
}

/* Modus nr vormerken -> 1, 0 = kann die Karte nicht */
static int s3v_begin(struct s3v *k, uint8_t nr, uint8_t deep)
{
    if (nr >= S3V_MODES)
        return 0;
    /* 32 Bit: 2560 Punkte je Zeile kennt die Einheit nicht. Die aelteren
       Karten holen das Bild nur bis 57 MHz schnell genug, und ihr "Streams
       Processor" kennt keine Zeilen zu 4096 Byte. 16 Bit: bei der ersten
       ViRGE bis 95 MHz */
    if (deep ? s3v_modes[nr].mhz > (k->kind == S3V_GX2 ? 95 : 57)
             : k->kind == S3V_VIRGE && s3v_modes[nr].mhz > 95)
        return 0;
    k->mode = nr;
    k->deep = deep;
    k->w = s3v_modes[nr].w;
    k->h = s3v_modes[nr].h;
    k->pitch = k->w << (deep ? 2 : 1);
    k->lines = k->pitch > S3V_STRIDE;
    return 1;
}

/* ---- Register -------------------------------------------------------- */

static uint8_t s3v_in(struct s3v *k, uint16_t port)
{
    return k->kind == S3V_TRIO ? hw_rd8(port, 0) : hm_rd8(k->regs, 0x8000U + port);
}
static void s3v_out(struct s3v *k, uint16_t port, uint8_t v)
{
    if (k->kind == S3V_TRIO)
        hw_wr8(port, 0, v);
    else
        hm_wr8(k->regs, 0x8000U + port, v);
}
static uint8_t s3v_rd(struct s3v *k, uint16_t port, uint8_t i)
{
    s3v_out(k, port, i);
    return s3v_in(k, port + 1);
}
static void s3v_wr(struct s3v *k, uint16_t port, uint8_t i, uint8_t v)
{
    s3v_out(k, port, i);
    s3v_out(k, port + 1, v);
}
#define S3V_SEQ     0x3C4
#define S3V_GC      0x3CE
#define S3V_CRT     0x3D4
static void s3v_or(struct s3v *k, uint8_t i, uint8_t v)
{
    s3v_wr(k, S3V_CRT, i, s3v_rd(k, S3V_CRT, i) | v);
}

/* 1 = die Karte antwortet im Registerfenster. Gelesen wird nur Harmloses:
   die Kennung in CR2D/CR2E, dafuer CR38 kurz aufgeschlossen */
static int s3v_alive(struct s3v *k)
{
    uint8_t lock, ok;
    if (!(s3v_in(k, 0x3CC) & 1))
        return 0;                       /* einfarbig, oder niemand da     */
    lock = s3v_rd(k, S3V_CRT, 0x38);
    if (s3v_in(k, 0x3D4) != 0x38)
        return 0;
    s3v_wr(k, S3V_CRT, 0x38, 0x48);
    ok = s3v_rd(k, S3V_CRT, 0x2D) == k->dev >> 8 &&
         s3v_rd(k, S3V_CRT, 0x2E) == (k->dev & 0xFF);
    s3v_wr(k, S3V_CRT, 0x38, lock);
    return ok;
}

/* Was der Kern an der Karte aendert; dahinter, welche Bauart es hat */
static const uint8_t s3v_crs[][2] = {
    { 0x31, 31 }, { 0x33, 31 }, { 0x34, 31 }, { 0x3A, 31 }, { 0x3B, 31 },
    { 0x3C, 31 }, { 0x42, 31 }, { 0x43, 31 }, { 0x45, 31 }, { 0x51, 31 },
    { 0x55, 31 }, { 0x58, 31 }, { 0x5D, 31 }, { 0x5E, 31 }, { 0x63, 15 },
    { 0x66, 31 }, { 0x67, 31 }, { 0x69, 15 }, { 0x85, S3V_GX2 },
    { 0x86, S3V_DX }, { 0x90, S3V_DX | S3V_GX2 }, { 0x91, S3V_DX | S3V_GX2 },
    { 0x32, S3V_TRIO }, { 0x40, S3V_TRIO }, { 0x44, S3V_TRIO },
    { 0x50, S3V_TRIO }, { 0x53, S3V_TRIO }, { 0x54, S3V_TRIO },
    { 0x60, S3V_TRIO }, { 0x61, S3V_TRIO }, { 0x62, S3V_TRIO }
};
#define S3V_CRS (sizeof s3v_crs / sizeof *s3v_crs)
static const uint8_t s3v_seqs[6] = { 0x12, 0x13, 0x15, 0x18, 0x1B, 0x29 };

static void s3v_unlock(struct s3v *k)
{
    s3v_wr(k, S3V_SEQ, 0x08, 0x06);
    s3v_wr(k, S3V_CRT, 0x38, 0x48);
    s3v_wr(k, S3V_CRT, 0x39, 0xA5);
}

/* Textmodus merken. Die Register der VGA selbst, Palette und Zeichensatz
   sichert die Huelle, denn das geht bei jeder Karte gleich */
static void s3v_save(struct s3v *k)
{
    uint8_t i;
    uint32_t v;
    k->s_misc = s3v_in(k, 0x3CC);
    k->s_08 = s3v_rd(k, S3V_SEQ, 0x08);
    k->s_38 = s3v_rd(k, S3V_CRT, 0x38);
    k->s_39 = s3v_rd(k, S3V_CRT, 0x39);
    s3v_unlock(k);
    for (i = 0; i < 6; i++)
        k->s_seq[i] = s3v_rd(k, S3V_SEQ, s3v_seqs[i]);
    for (i = 0; i < S3V_CRS; i++)
        if (s3v_crs[i][1] & k->kind)
            k->s_cr[i] = s3v_rd(k, S3V_CRT, s3v_crs[i][0]);
    if (k->kind & (S3V_VIRGE | S3V_DX | S3V_VX)) {
        v = hm_rd32(k->regs, S3_FIFO);
        for (i = 0; i < 4; i++, v >>= 8)
            k->s_fifo[i] = (uint8_t)v;
    }
    k->saved = 1;
}

/* PLL laden: Bit 5 kurz setzen */
static void s3v_load(struct s3v *k, uint8_t v)
{
    s3v_wr(k, S3V_SEQ, 0x15, (v & ~0x21) | 0x03);
    s3v_wr(k, S3V_SEQ, 0x15, (v & ~0x21) | 0x23);
    s3v_wr(k, S3V_SEQ, 0x15, (v & ~0x21) | 0x03);
}

/* wieder im Text: hoechstens das Bild fehlt noch, das macht die Huelle mit
   den Registern der VGA */
static void s3v_text(struct s3v *k)
{
    uint8_t i;
    if (!k->saved)
        return;
    s3v_unlock(k);
    s3v_wr(k, S3V_SEQ, 1, 0x21);        /* dunkel                         */
    s3v_wr(k, S3V_CRT, 0x45, 0);        /* Zeiger aus                     */
    s3v_wr(k, S3V_CRT, 0x67, s3v_rd(k, S3V_CRT, 0x67) & ~0x0C);
    if (k->kind & (S3V_VIRGE | S3V_DX | S3V_VX))
        hm_wr32(k->regs, S3_FIFO, (uint32_t)k->s_fifo[3] << 24 | (uint32_t)k->s_fifo[2] << 16 |
                                  (uint16_t)k->s_fifo[1] << 8 | k->s_fifo[0]);
    for (i = 0; i < S3V_CRS; i++)
        if (s3v_crs[i][1] & k->kind)
            s3v_wr(k, S3V_CRT, s3v_crs[i][0], k->s_cr[i]);
    for (i = 0; i < 6; i++)
        if (s3v_seqs[i] != 0x15 && (s3v_seqs[i] < 0x1B || k->kind == S3V_GX2))
            s3v_wr(k, S3V_SEQ, s3v_seqs[i], k->s_seq[i]);
    s3v_load(k, k->s_seq[2]);
    s3v_wr(k, S3V_SEQ, 0x15, k->s_seq[2]);
    s3v_out(k, 0x3C2, k->s_misc);
    s3v_wr(k, S3V_CRT, 0x39, k->s_39);
    s3v_wr(k, S3V_CRT, 0x38, k->s_38);
    s3v_wr(k, S3V_SEQ, 0x08, k->s_08);
}

static void s3v_crtc(struct s3v *k, const struct s3v_mode *m)
{
    /* 16 Bit: Trio, ViRGE und DX zaehlen zwei Takte je Punkt */
    uint8_t x2 = !k->deep && k->kind & (S3V_VIRGE | S3V_DX | S3V_TRIO) ? 1 : 0, i, ex;
    uint16_t hd = (m->w << x2 >> 3) - 1, hs = m->hs << x2 >> 3, he = m->he << x2 >> 3;
    uint16_t ht = (m->ht << x2 >> 3) - 5, vd = m->h - 1, vs = m->vs - 1;
    uint16_t ve = m->ve - 1, vt = m->vt - 2, wd = k->pitch >> 3, j;
    static const uint8_t gc[9] = { 0, 0, 0, 0, 0, 0x40, 0x05, 0x0F, 0xFF };

    s3v_wr(k, S3V_SEQ, 0, 0x03);
    s3v_wr(k, S3V_SEQ, 1, 0x21);        /* noch dunkel                    */
    s3v_wr(k, S3V_SEQ, 2, 0x0F);
    s3v_wr(k, S3V_SEQ, 3, 0x00);
    s3v_wr(k, S3V_SEQ, 4, 0x0E);
    for (i = 0; i < 9; i++)
        s3v_wr(k, S3V_GC, i, gc[i]);

    s3v_wr(k, S3V_CRT, 0x11, (uint8_t)((ve & 0x0F) | 0x20));  /* Sperre auf */
    s3v_wr(k, S3V_CRT, 0x00, (uint8_t)ht);
    s3v_wr(k, S3V_CRT, 0x01, (uint8_t)hd);
    s3v_wr(k, S3V_CRT, 0x02, (uint8_t)(hd + (k->dev == S3T_V2)));
    s3v_wr(k, S3V_CRT, 0x03, (uint8_t)(((ht + 4) & 0x1F) | 0x80));
    s3v_wr(k, S3V_CRT, 0x04, (uint8_t)hs);
    s3v_wr(k, S3V_CRT, 0x05, (uint8_t)((((ht + 4) & 0x20) << 2) | (he & 0x1F)));
    s3v_wr(k, S3V_CRT, 0x06, (uint8_t)vt);
    s3v_wr(k, S3V_CRT, 0x07, (uint8_t)(((vt & 0x100) >> 8) | ((vd & 0x100) >> 7) |
                             ((vs & 0x100) >> 6) | ((vd & 0x100) >> 5) | 0x10 |
                             ((vt & 0x200) >> 4) | ((vd & 0x200) >> 3) |
                             ((vs & 0x200) >> 2)));
    s3v_wr(k, S3V_CRT, 0x08, 0);
    s3v_wr(k, S3V_CRT, 0x09, (uint8_t)(((vd & 0x200) >> 4) | 0x40));
    for (i = 0x0A; i < 0x10; i++)
        s3v_wr(k, S3V_CRT, i, i == 0x0A ? 0x20 : 0);
    s3v_wr(k, S3V_CRT, 0x10, (uint8_t)vs);
    s3v_wr(k, S3V_CRT, 0x12, (uint8_t)vd);
    s3v_wr(k, S3V_CRT, 0x13, (uint8_t)wd);
    s3v_wr(k, S3V_CRT, 0x14, 0);
    s3v_wr(k, S3V_CRT, 0x15, (uint8_t)vd);
    s3v_wr(k, S3V_CRT, 0x16, (uint8_t)(vt + 1));
    s3v_wr(k, S3V_CRT, 0x17, 0xC3);
    s3v_wr(k, S3V_CRT, 0x18, 0xFF);

    /* neunte und elfte Bits; Dunkel laenger als 64 Zeichen */
    ex = (uint8_t)(((ht & 0x100) >> 8) | ((hd & 0x100) >> 7) | ((hd & 0x100) >> 6) |
                   (ht + 4 - hd > 64 ? 0x08 : 0) | ((hs & 0x100) >> 4) |
                   (he - hs > 32 ? 0x20 : 0));
    j = (ht + hs + 1) >> 1;             /* Bild nachladen: im Dunkeln     */
    if (j < hs + 4)
        j = hs + 4 <= ht ? hs + 4 : ht + 1;
    s3v_wr(k, S3V_CRT, 0x3B, (uint8_t)j);
    s3v_wr(k, S3V_CRT, 0x3C, (uint8_t)(ht >> 1));
    s3v_wr(k, S3V_CRT, 0x5D, ex | (uint8_t)((j & 0x100) >> 2));
    s3v_wr(k, S3V_CRT, 0x5E, (uint8_t)(((vt & 0x400) >> 10) | ((vd & 0x400) >> 9) |
                                       ((vd & 0x400) >> 8) | ((vs & 0x400) >> 6) | 0x40));
    s3v_wr(k, S3V_CRT, 0x51, (uint8_t)((wd & 0x300) >> 4));

    (void)s3v_in(k, 0x3DA);      /* Attribute: Index zuerst        */
    for (i = 0; i < 0x15; i++) {
        s3v_out(k, 0x3C0, i);
        s3v_out(k, 0x3C0, i < 0x10 ? i : i == 0x10 ? 0x41 : i == 0x12 ? 0x0F : 0);
    }
    s3v_out(k, 0x3C0, 0x20);
}

/* 32 Bit bei ViRGE, DX und VX: das Bild kommt durch den "Streams Processor",
   hier ohne zweites Bild */
static void s3v_stream(struct s3v *k)
{
    uint8_t i;
    static const uint16_t zero[12] = {
        0x8184, 0x8194, 0x8198, 0x81C0, 0x81C4, 0x81CC,
        0x81D0, 0x81D4, 0x81E0, 0x81E4, 0x81E8, 0x8190
    };
    hm_wr32(k->regs, 0x8180, 0x07000000UL);     /* X.8.8.8                */
    for (i = 0; i < 12; i++)
        hm_wr32(k->regs, zero[i], i == 11 ? 0x03000000UL : 0);
    hm_wr32(k->regs, 0x81A0, 0x01000000UL);     /* erstes Bild oben       */
    hm_wr32(k->regs, 0x81C8, k->pitch);
    hm_wr32(k->regs, 0x81D8, 1);
    hm_wr32(k->regs, 0x81DC, 0x40000000UL);
    hm_wr32(k->regs, 0x81F0, 0x00010001UL);
    hm_wr32(k->regs, 0x81F4, (uint32_t)(k->w - 1) << 16 | k->h);
    hm_wr32(k->regs, 0x81F8, 0x07FF07FFUL);
    hm_wr32(k->regs, 0x81FC, 0x00010001UL);
}

static void s3v_put(struct s3v *k, uint16_t r, uint32_t v)
{
    hm_wr32(k->regs, r, v);
}

/* Ausgangszustand der 2D-Einheit fuer alle Auftraege */
static void s3v_state(struct s3v *k)
{
    s3v_put(k, S3_SRCBASE, 0);
    s3v_put(k, S3_DSTBASE, 0);
    s3v_put(k, S3_STRIDES, k->lines ? 0 : (uint32_t)k->pitch << 16 | k->pitch);
    s3v_put(k, S3_MONO0, k->deep == 1 ? 0xAAAAAAAAUL : 0xFFFFFFFFUL);
    s3v_put(k, S3_MONO1, k->deep == 1 ? 0xAAAAAAAAUL : 0xFFFFFFFFUL);
    k->sbase = k->dbase = 0;
    k->cmd = 0;
}

/* Den Modus hat schon jemand eingestellt (6.x: das BIOS) -> 1, 0 = kann die
   Einheit nicht. Fasst die Karte nicht an, danach s3v_state */
static int s3v_adopt(struct s3v *k, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp)
{
    uint8_t sh = bpp == 8 ? 0 : bpp == 32 ? 2 : 1;
    if ((bpp != 8 && bpp != 15 && bpp != 16 && bpp != 32) || !w || !h ||
        (pitch & ((1 << sh) - 1)) || w > pitch >> sh || w > 4096 || h > 2048)
        return 0;
    k->deep = bpp == 8 ? 2 : bpp == 32;
    k->w = w;
    k->h = h;
    k->pitch = pitch;
    k->lines = pitch > S3V_STRIDE || (pitch & 7) || (w << (k->deep & 1)) > 2048;
    return 1;
}

/* Grafikmodus in zwei Schritten, dazwischen rastet die PLL ein */
static void s3v_set(struct s3v *k, uint8_t step)
{
    const struct s3v_mode *m = &s3v_modes[k->mode];
    uint8_t c = k->kind == S3V_GX2 ? 1 : k->kind == S3V_VX ? 2 : 0;
    uint8_t rst = k->kind == S3V_VX ? 0x63 : 0x66;      /* Einheit        */

    if (step == 0) {
        s3v_unlock(k);
        s3v_wr(k, S3V_SEQ, 1, 0x21);
        s3v_wr(k, S3V_CRT, 0x67, s3v_rd(k, S3V_CRT, 0x67) & ~0x0C);
        s3v_or(k, 0x53, 0x08);          /* dieses Fenster bleibt          */
        s3v_wr(k, S3V_CRT, 0x63, k->kind == S3V_VX ? 0x09 : k->kind == S3V_GX2 ? 0x10 : 0);
        s3v_wr(k, S3V_CRT, 0x66, k->kind == S3V_VX ? 0x90 : 0x89);
        s3v_or(k, rst, 0x02);
        s3v_wr(k, S3V_CRT, 0x3A, (s3v_rd(k, S3V_CRT, 0x3A) & 0x7F) |
                                 (k->kind == S3V_GX2 ? 0x10 : 0x15));
        s3v_wr(k, S3V_CRT, 0x31, 0x8C);
        s3v_wr(k, S3V_CRT, 0x58, (s3v_rd(k, S3V_CRT, 0x58) & 0x80) | 0x13 |
                                 (k->kind == S3V_VX ? 0x40 : 0));
        s3v_wr(k, S3V_CRT, 0x55, s3v_rd(k, S3V_CRT, 0x55) & ~0x10);
        s3v_wr(k, S3V_CRT, 0x33, 0x20);
        s3v_wr(k, S3V_CRT, 0x34, k->kind == S3V_GX2 ? 0 : 0x10);
        s3v_wr(k, S3V_CRT, 0x42, 0);
        s3v_wr(k, S3V_CRT, 0x43, 0);
        s3v_wr(k, S3V_CRT, 0x45, 0);
        s3v_wr(k, S3V_CRT, 0x69, 0);
        if (k->kind == S3V_GX2)
            s3v_wr(k, S3V_CRT, 0x85, 0x1F);
        if (k->kind == S3V_DX)
            s3v_wr(k, S3V_CRT, 0x86, 0x80);
        if (k->kind & (S3V_DX | S3V_GX2)) {
            s3v_wr(k, S3V_CRT, 0x91, (uint8_t)(k->pitch >> 3));
            s3v_wr(k, S3V_CRT, 0x90, (uint8_t)(k->pitch >> 11) | 0x80);
        }
        /* Farbe, Takt aus der PLL */
        s3v_out(k, 0x3C2, m->pos ? 0x2F : 0xEF);
        s3v_crtc(k, m);
        s3v_wr(k, S3V_SEQ, 0x12, m->n[c]);
        s3v_wr(k, S3V_SEQ, 0x13, m->m[c]);
        s3v_wr(k, S3V_SEQ, 0x18, 0);
        if (k->kind == S3V_GX2) {
            s3v_wr(k, S3V_SEQ, 0x29, 0);
            s3v_wr(k, S3V_SEQ, 0x1B, s3v_rd(k, S3V_SEQ, 0x1B) & ~0x08);
        }
        s3v_load(k, s3v_rd(k, S3V_SEQ, 0x15));
        s3v_wr(k, S3V_CRT, 0x67, 0x50);
        return;
    }
    s3v_wr(k, S3V_CRT, rst, s3v_rd(k, S3V_CRT, rst) & ~0x02);
    s3v_wr(k, S3V_CRT, 0x67, !k->deep ? k->kind == S3V_VX ? 0x40 : 0x50 :
                             k->kind == S3V_GX2 ? 0xD0 : 0xDC);
    if (k->deep && k->kind != S3V_GX2) {
        s3v_stream(k);
        s3v_put(k, S3_FIFO, 0x10000UL);
    }
    s3v_state(k);
    k->cur = 0;
    s3v_wr(k, S3V_SEQ, 1, 0x01);        /* hell                           */
}

/* ---- 2D-Einheit ------------------------------------------------------ */

static uint8_t s3v_room(struct s3v *k)
{
    if (k->kind == S3V_GX2)             /* sagt nur "leer" zuverlaessig   */
        return ((uint16_t)hm_rd32(k->regs, S3_ADVFUNC) >> 6 & 0x1F) == 16 ? 16 : 0;
    return (uint16_t)hm_rd32(k->regs, S3_SUBSYS) >> 8 & 0x1F;
}
static int s3v_busy(struct s3v *k)
{
    return ((uint16_t)hm_rd32(k->regs, S3_SUBSYS) & 0x3F00) < 0x3000;
}

static void s3v_cmd(struct s3v *k, uint32_t c)
{
    if (k->deep == 2)
        c &= ~SC_16;
    if (c != k->cmd) {
        k->cmd = c;
        s3v_put(k, S3_CMD, c);
    }
}
static uint32_t s3v_src(struct s3v *k)
{
    return k->rop ? SC_ROPS(k->rop) : SC_COPY;
}
static uint32_t s3v_pat(struct s3v *k)
{
    return k->rop ? SC_ROPP(k->rop) : SC_PAT;
}
/* Zeile y als Anfang der Rechnung -> was als y uebrig bleibt */
static uint16_t s3v_line(struct s3v *k, uint16_t y, uint8_t src)
{
    uint32_t b;
    if (!k->lines)
        return y;
    b = hw_mul16(y, k->pitch);
    if (src && b != k->sbase)
        s3v_put(k, S3_SRCBASE, k->sbase = b);
    if (!src && b != k->dbase)
        s3v_put(k, S3_DSTBASE, k->dbase = b);
    return 0;
}

/* Rechtecke liegen immer ganz im Bild und sind nie leer */
static void s3v_rect(struct s3v *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    y = s3v_line(k, y, 0);
    s3v_put(k, S3_WH, (uint32_t)((w << (k->deep & 1)) - 1) << 16 | h);
    s3v_put(k, S3_DSTXY, (uint32_t)(x << (k->deep & 1)) << 16 | y);
}
/* Muster einer Farbe: rop = SC_PAT oder SC_XOR. Verknuepft nie als Rechteck,
   sondern als BitBLT: sonst bleibt die Karte bei 16 Bit je Punkt haengen
   (XFree86 3.3.6 s3v) */
static void s3v_op(struct s3v *k, uint32_t c, uint32_t rop)
{
    /* 32 Bit: Muster aus Streifen, gerade Spalten das untere Wort */
    s3v_cmd(k, SC_ALL | SC_XP | SC_YP | SC_MONOPAT | rop |
               (k->deep == 1 || rop != SC_PAT ? 0 : SC_RECT));
    if (k->deep == 2)
        c = (uint8_t)c | (uint16_t)c << 8;
    s3v_put(k, S3_PATFG, c & 0xFFFFUL);
    s3v_put(k, S3_PATBG, k->deep == 1 ? c >> 16 : c & 0xFFFFUL);
}
static void s3v_fill(struct s3v *k, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint32_t c)
{
    s3v_op(k, c, s3v_pat(k));
    s3v_rect(k, x, y, w, h);
}
static void s3v_xor(struct s3v *k, uint16_t x, uint16_t y, uint16_t w,
                    uint16_t h, uint32_t c)
{
    s3v_op(k, c, SC_XOR);
    s3v_rect(k, x, y, w, h);
}
/* jeder Punkt wird sein Gegenteil, zweimal gibt das alte Bild */
static void s3v_invert(struct s3v *k, uint16_t x, uint16_t y, uint16_t w,
                       uint16_t h)
{
    s3v_cmd(k, SC_ALL | SC_XP | SC_YP | SC_MONOPAT | SC_NOT);
    s3v_rect(k, x, y, w, h);
}

/* ---- Macken der ersten Karten (ViRGE, VX), nachgelesen in XFree86 3.3.6 s3v
   (MIT). n = Breite in Punkten der Einheit, nur bei Auftraegen, die das Bild
   lesen und verknuepfen */

/* Kopie dieser Breite zeichnet falsch: in zwei Teilen machen */
static int s3v_badw(struct s3v *k, uint16_t n)
{
    if (!k->rop || k->rop == 0x0C || !(k->kind & (S3V_VIRGE | S3V_VX)))
        return 0;
    return k->deep == 2 ? n > 50 && n < 65 : n > 25 && n < 33;
}
/* Bilddaten: hoechstens 16 Byte ueber eine Grenze von 64 hinaus geht auch nicht.
   -> groessere Breite; der Ausschnitt haelt das Zuviel vom Bild fern, seine
   Daten muessen aber kommen */
static uint16_t s3v_datw(struct s3v *k, uint16_t n)
{
    uint8_t sh = k->deep != 2, r = (uint8_t)(n << sh) & 63;
    if (!k->rop || k->rop == 0x0C || !(k->kind & (S3V_VIRGE | S3V_VX)))
        return n;
    if (r <= 8)
        n += 16 >> sh;
    else if (r <= 16)
        n += 8 >> sh;
    return s3v_badw(k, n) ? 65 >> sh | 1 : n;
}
/* Nach einer Linie vor dem naechsten Muster: 1 Punkt kopieren, der bleibt, wie
   er ist, und warten. 4 Plaetze */
static void s3v_unline(struct s3v *k)
{
    s3v_cmd(k, SC_ALL | SC_KEEP);
    s3v_put(k, S3_WH, 1UL);
    s3v_put(k, S3_SRCXY, 0);
    s3v_put(k, S3_DSTXY, 0);
}

/* Schraege Linie ganz im Bild (line.h, nach line_end); 9 Plaetze -> 0 = geht
   nicht: 32 Bit je Punkt, Rechnen ab Basisadressen, zu lang.
   Die Karte zeichnet von unten nach oben und rechnet nicht wie andere mit einer
   Abweichung, sondern mit dem x jeder Zeile als Bruch 12.20; je Zeile gehen die
   Punkte bis zu diesem x, die naechste schliesst daran an. Punktgleich wird das,
   wenn die Fehler des Bruchs nie bis zur naechsten Grenze reichen: alle Werte
   sind Vielfache von 1/ad bzw. 1/ai mit gleichem Rest modulo 2, mit "| 1" liegen
   sie also mindestens 1/ad neben einer ganzen Zahl. Nach j Zeilen ist der Bruch
   hoechstens (j + 1) / 2^21 daneben - das ist die Pruefung am Anfang */
static int s3v_bres(struct s3v *k, const struct hw_line HWPTR l, uint32_t c, uint8_t xor)
{
    uint8_t up = l->fl & LN_UP ? 1 : 0, left = l->fl & LN_LEFT ? 1 : 0, ymaj = l->fl & LN_YMAJ;
    uint16_t rows = ymaj ? l->n : l->m + 1, d = ymaj ? l->ad : l->ai, w = ymaj ? l->m : l->n - 1;
    uint16_t xe = left ? l->x - w : l->x + w;   /* x des letzten Punkts   */
    uint16_t z, i, x0 = up ? l->x : xe, x1 = up ? xe : l->x;
    uint32_t t, xs, dx;
    if (k->deep == 1 || k->lines || rows > 2047 || hw_mul16(rows + 1, d) >> 21)
        return 0;
    if (ymaj) {
        z = up ? (uint16_t)(l->e + (int16_t)(l->ad - 1)) : l->r;
        i = up ? 0 : l->m;              /* ganze Schritte bei der untersten */
        dx = l->ai == l->ad ? 0x100000UL : (line_frac(l->ai, d) + 0x800) >> 12;
    } else {                            /* letzter Punkt dieser Zeile     */
        t = (uint16_t)-l->e;
        if (!up && l->m)
            t += hw_mul16(l->m - 1, l->ad);
        t = hw_div16(t, d);
        z = (uint16_t)(t >> 16);
        i = (uint16_t)t + !up;
        t = hw_div16(l->ad, d);
        dx = ((uint32_t)(uint16_t)t << 20) + ((line_frac((uint16_t)(t >> 16), d) + 0x800) >> 12);
    }
    t = (line_frac(z | 1, d) + 0x800) >> 12;
    xs = left ? ((uint32_t)(uint16_t)(l->x + 1 - i) << 20) - t : ((uint32_t)(uint16_t)(l->x + i) << 20) + t;
    if (left == up)
        dx = 0UL - dx;
    if (rows == 1)
        dx = 0;
    else if (rows == 2)                 /* kann ueber 12 Bit gehen        */
        dx = ((uint32_t)x1 << 20) - (xs & 0xFFF00000UL);
    s3v_put(k, S3_LDSTBASE, 0);
    s3v_put(k, S3_LSTRIDES, (uint32_t)k->pitch << 16 | k->pitch);
    if (k->deep == 2)
        c = (uint8_t)c | (uint16_t)c << 8;
    s3v_put(k, S3_LPATFG, c & 0xFFFFUL);
    s3v_put(k, S3_LCMD, SC_AUTO | SC_DRAW | (k->deep ? 0 : SC_16) | SC_MONOPAT | SC_LINE |
                        (xor ? SC_XOR : s3v_pat(k)));
    k->cmd = 0;
    s3v_put(k, S3_LXEND, (uint32_t)x0 << 16 | x1);
    s3v_put(k, S3_LDX, dx);
    s3v_put(k, S3_LXSTART, xs);
    s3v_put(k, S3_LYSTART, up ? l->y : l->y + rows - 1);
    s3v_put(k, S3_LYCNT, (left == up ? 0UL : 0x80000000UL) | rows);
    return 1;
}

/* Eine Zeile oder ein Stueck davon ueber die Basisadressen: n Punkte der
   Einheit (hoechstens 2040) ab Byte d, bei Kopien ab Byte s; back = von rechts.
   Davor s3v_op oder s3v_cmd. 5 Plaetze */
static void s3v_span(struct s3v *k, uint32_t s, uint32_t d, uint16_t n, uint8_t back)
{
    uint8_t sh = k->deep != 2;
    uint16_t so = ((uint16_t)s & 7) >> sh, dd = ((uint16_t)d & 7) >> sh;
    s &= ~7UL;
    d &= ~7UL;
    if (s != k->sbase)
        s3v_put(k, S3_SRCBASE, k->sbase = s);
    if (d != k->dbase)
        s3v_put(k, S3_DSTBASE, k->dbase = d);
    n--;
    if (back) {
        so += n;
        dd += n;
    }
    s3v_put(k, S3_WH, (uint32_t)n << 16 | 1);
    s3v_put(k, S3_SRCXY, (uint32_t)so << 16);
    s3v_put(k, S3_DSTXY, (uint32_t)dd << 16);
}

static void s3v_copy(struct s3v *k, uint16_t sx, uint16_t sy, uint16_t dx,
                     uint16_t dy, uint16_t w, uint16_t h)
{
    uint8_t up = sy < dy, back = sy == dy && sx < dx;
    s3v_cmd(k, SC_ALL | s3v_src(k) | (back ? 0 : SC_XP) | (up ? 0 : SC_YP));
    if (up) {                           /* nach unten: von unten          */
        sy += h - 1;
        dy += h - 1;
    }
    sx <<= k->deep & 1;
    dx <<= k->deep & 1;
    w = (w << (k->deep & 1)) - 1;
    if (back) {                         /* nach rechts: von rechts        */
        sx += w;
        dx += w;
    }
    sy = s3v_line(k, sy, 1);
    dy = s3v_line(k, dy, 0);
    s3v_put(k, S3_WH, (uint32_t)w << 16 | h);
    s3v_put(k, S3_SRCXY, (uint32_t)sx << 16 | sy);
    s3v_put(k, S3_DSTXY, (uint32_t)dx << 16 | dy);
}

/* Einfarbiges Bild (1 = fg, 0 = bg oder durchsichtig), gezeichnet wird nur
   im Ausschnitt [cx0, cx1) x [cy0, cy1). Danach schreibt die Huelle je Zeile
   (w + 31) / 32 Doppelworte ab regs + 0, Punkt 0 im Bit 7 des ersten Bytes.
   Nur bei 16 Bit je Punkt */
static void s3v_mono(struct s3v *k, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint32_t fg, uint32_t bg, uint8_t trans,
                     uint16_t cx0, uint16_t cy0, uint16_t cx1, uint16_t cy1)
{
    s3v_cmd(k, SC_ALL | s3v_src(k) | SC_XP | SC_YP | SC_CPU | SC_MONO | SC_DW |
               SC_CLIP | (trans ? SC_TRANS : 0));
    s3v_put(k, S3_SRCFG, fg);
    s3v_put(k, S3_SRCBG, bg);
    s3v_put(k, S3_CLIPLR, (uint32_t)cx0 << 16 | (cx1 - 1));
    s3v_put(k, S3_CLIPTB, (uint32_t)cy0 << 16 | (cy1 - 1));
    s3v_put(k, S3_WH, (uint32_t)(w - 1) << 16 | h);
    s3v_put(k, S3_SRCXY, 0);
    s3v_put(k, S3_DSTXY, (uint32_t)x << 16 | y);
}

/* Farbbild zu 16 Bit; danach je Zeile auf ganze Doppelworte aufgefuellt ab
   regs + 0 */
static void s3v_image(struct s3v *k, uint16_t x, uint16_t y, uint16_t w,
                      uint16_t h)
{
    s3v_cmd(k, SC_ALL | s3v_src(k) | SC_XP | SC_YP | SC_CPU | SC_DW);
    s3v_put(k, S3_WH, (uint32_t)(w - 1) << 16 | h);
    s3v_put(k, S3_SRCXY, 0);
    s3v_put(k, S3_DSTXY, (uint32_t)x << 16 | y);
}

/* Bilddaten Zeile fuer Zeile (k->lines): einmal s3v_dset, je Zeile s3v_dline
   und deren Doppelworte. x, w, l, r in Punkten der Einheit, gezeichnet wird
   nur von l bis r - 1; b = Byte des Punktes x im Bildspeicher. 7 und 4
   Plaetze */
static void s3v_dset(struct s3v *k, uint8_t mono, uint32_t fg, uint32_t bg, uint8_t trans)
{
    s3v_cmd(k, SC_ALL | s3v_src(k) | SC_XP | SC_YP | SC_CPU | SC_DW | SC_CLIP |
               (mono ? SC_MONO : 0) | (trans ? SC_TRANS : 0));
    s3v_put(k, S3_SRCFG, fg);
    s3v_put(k, S3_SRCBG, bg);
    s3v_put(k, S3_CLIPTB, 2047);
    s3v_put(k, S3_SRCXY, 0);
}
static void s3v_dline(struct s3v *k, uint32_t b, uint16_t x, uint16_t w,
                      uint16_t l, uint16_t r)
{
    uint16_t o = ((uint16_t)b & 7) >> (k->deep != 2);
    b &= ~7UL;
    if (b != k->dbase)
        s3v_put(k, S3_DSTBASE, k->dbase = b);
    s3v_put(k, S3_CLIPLR, (uint32_t)(o + l - x) << 16 | (o + r - x - 1));
    s3v_put(k, S3_WH, (uint32_t)(w - 1) << 16 | 1);
    s3v_put(k, S3_DSTXY, (uint32_t)o << 16);
}

/* ---- Mauszeiger, 32 x 32 ---------------------------------------------
   and/xor: je Zeile 4 Byte, Punkt 0 im Bit 7. UND 0: XOR waehlt schwarz oder
   weiss; UND 1: XOR 0 durchsichtig, 1 kehrt um. mem = 1 KB vom Bildspeicher an
   der Stelle at (auf 1 KB gerade, unter 4 MB) */
static void s3v_cursor(struct s3v *k, const uint8_t *andm, const uint8_t *xorm,
                       HWMEM mem, uint32_t at)
{
    uint16_t r, i;
    uint8_t b;
    for (r = 0; r < 64; r++)            /* 64 x 64: je zwei Byte UND, XOR */
        for (b = 0; b < 8; b++) {
            i = r * 16 + (b & 6) * 2 + (b & 1);
            mem[i] = r < 32 && b < 4 ? andm[r * 4 + b] : 0xFF;
            mem[i + 2] = r < 32 && b < 4 ? xorm[r * 4 + b] : 0;
        }
    s3v_wr(k, S3V_CRT, 0x4C, (uint8_t)(at >> 18));
    s3v_wr(k, S3V_CRT, 0x4D, (uint8_t)(at >> 10));
    (void)s3v_rd(k, S3V_CRT, 0x45);     /* Farben von vorn                */
    for (b = 0; b < 4; b++)
        s3v_wr(k, S3V_CRT, 0x4A, 0xFF);
    (void)s3v_rd(k, S3V_CRT, 0x45);
    for (b = 0; b < 4; b++)
        s3v_wr(k, S3V_CRT, 0x4B, 0x00);
}
/* linke obere Ecke; on = 0: aus */
static void s3v_curpos(struct s3v *k, int16_t x, int16_t y, uint8_t on)
{
    uint8_t xo = 0, yo = 0;
    if (x <= -32 || y <= -32)
        on = 0;
    if (on) {
        if (x < 0) {                    /* am Rand die ersten Spalten     */
            xo = (uint8_t)(-x & 0x3E);  /* weglassen, nur gerade Zahlen   */
            x = 0;
        }
        if (y < 0) {
            yo = (uint8_t)(-y & 0x3E);
            y = 0;
        }
        s3v_wr(k, S3V_CRT, 0x46, (uint8_t)(x >> 8));
        s3v_wr(k, S3V_CRT, 0x47, (uint8_t)x);
        s3v_wr(k, S3V_CRT, 0x49, (uint8_t)y);
        s3v_wr(k, S3V_CRT, 0x4E, xo);
        s3v_wr(k, S3V_CRT, 0x4F, yo);
        s3v_wr(k, S3V_CRT, 0x48, (uint8_t)(y >> 8));    /* uebernimmt    */
    }
    if (on != k->cur) {
        k->cur = on;
        s3v_wr(k, S3V_CRT, 0x45, on ? 1 : 0);
    }
}

#endif
