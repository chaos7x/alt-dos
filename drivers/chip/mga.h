/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Matrox Millennium, Mystique und Millennium II
 * (MGA-2064W, 1064SG/1164SG, 2164W): Modus einstellen und zurueck zum
 * Textmodus, Fuellen, Kopieren, Text und Farbbilder, Mauszeiger.
 * Regeln fuer Kerne: hw.h.
 *
 * Alles geht ueber das Registerfenster (16 KB im Speicher), auch die Register
 * der VGA (1F00h + Port & FFh) und der DAC (3C00h): Ports und das BIOS braucht
 * er nicht, darf also ausserhalb des Kernels laufen.
 *
 * Nachgelesen, eigene Umsetzung: Unterlagen von Matrox (MGA-2064W, 1064SG,
 * 2164W) und TI (TVP3026), Moduseinstellung und Formeln der Takte im
 * X.Org-Treiber mga (MIT: mga_dac3026.c, mga_dacG.c); die 2D-Einheit kommt
 * aus MGA.SYS (6.6).
 *
 * Zwei Wege zum Bild: der Kern stellt den Modus selbst ein (7.x: mga_begin,
 * mga_set), oder er uebernimmt den, den das BIOS der Karte eingestellt hat
 * (6.x: mga_adopt, mga_state).
 *
 * Ablauf der Huelle, "warten" heisst: mit Frist wiederholen
 *   mga_id, regs eintragen, mga_begin
 *   mga_save; mga_set(0), warten auf mga_locked(0), mga_set(1),
 *   warten auf mga_locked(1), mga_set(2)      ... und am Ende mga_text
 *   je Auftrag: warten, bis mga_room() >= MGA_ROOM, dann mga_fill ...
 *   vor eigenen Zugriffen auf den Bildspeicher warten auf !mga_busy()
 * oder statt mga_begin bis mga_set
 *   mga_adopt, warten auf !mga_busy(), mga_state, mga_window
 */
#ifndef MGA_H
#define MGA_H
#include "hw.h"
#include "line.h"

#define MGA_REGS    0x4000              /* Groesse des Registerfensters   */
#define MGA_ROOM    16                  /* reicht fuer jeden Auftrag      */

#define MG_DWGCTL   0x1C00
#define MG_MACCESS  0x1C04
#define MG_PLNWT    0x1C1C
#define MG_BCOL     0x1C20
#define MG_FCOL     0x1C24
#define MG_SGN      0x1C58
#define MG_AR0      0x1C60
#define MG_AR1      0x1C64
#define MG_AR2      0x1C68
#define MG_AR3      0x1C6C
#define MG_AR5      0x1C74
#define MG_CXBNDRY  0x1C80
#define MG_FXBNDRY  0x1C84
#define MG_YDSTLEN  0x1C88
#define MG_PITCH    0x1C8C
#define MG_YDSTORG  0x1C94
#define MG_YTOP     0x1C98
#define MG_YBOT     0x1C9C
#define MG_XDST     0x1CB0
#define MG_GO       0x0100              /* + dies: Auftrag starten        */
#define MG_FIFO     0x1E10
#define MG_STATUS   0x1E14
#define MG_OPMODE   0x1E54

/* DWGCTL */
#define MG_LINE     0x00000002UL        /* mit letztem Punkt              */
#define MG_TRAP     0x00000004UL
#define MG_BITBLT   0x00000008UL
#define MG_ILOAD    0x00000009UL
#define MG_RSTR     0x00000010UL        /* Bild lesen und verknuepfen     */
#define MG_SOLID    0x00000800UL
#define MG_ARZERO   0x00001000UL
#define MG_SGNZERO  0x00002000UL
#define MG_SHFTZERO 0x00004000UL
#define MG_NOT      0x00050000UL        /* nicht Bild                     */
#define MG_XOR      0x00060000UL
#define MG_COPY     0x000C0000UL
#define MG_MIX(r)   (MG_RSTR | (uint32_t)(r) << 16)     /* s. mix       */
#define MG_BFCOL    0x04000000UL
#define MG_BMONOWF  0x08000000UL
#define MG_TRANSC   0x40000000UL

struct mga {
    HWREGS regs;
    uint16_t dev;                       /* PCI-Kennung der Karte          */
    uint8_t rev;
    uint8_t tvp;                        /* TVP3026, sonst eigener DAC     */
    uint8_t ilv;                        /* Bildspeicher verschraenkt      */
    uint8_t bar_fb;                     /* in welcher BAR der Bildspeicher
                                           liegt, Register in der anderen */
    uint8_t mode;                       /* Zeile in mga_modes             */
    uint8_t deep;                       /* 0 = 15/16 Bit je Punkt, 1 = 32,
                                           2 = 8 (nur mga_adopt)          */
    uint16_t w, h;
    uint16_t pitch;                     /* Punkte je Zeile                */
    uint32_t ybot, cx;                  /* Grenzen des ganzen Bilds       */
    uint32_t ctl;                       /* zuletzt gesetztes DWGCTL       */
    uint8_t clip;                       /* Ausschnitt ist eingeengt       */
    uint32_t mix;                       /* 0 = setzen, sonst MG_MIX(r): so
                                           verknuepfen mga_fill, _bres, _copy,
                                           _mono, _image ihre Farbe S mit dem
                                           Bild D: Bit (S << 1 | D) von r  */
    uint8_t saved;
    uint8_t s_misc, s_ext[6], s_clk[6], s_dac[21];
    uint32_t macc;                      /* MACCESS (nur mga_adopt)        */
};

/* Zeitgebung nach VESA; Takte ausgerechnet, denn Kerne teilen nicht:
   TVP3026 8 * 14,318 MHz * (65 - M) / (65 - N) / 2^P, Mystique
   14,318 MHz * (N + 1) / (M + 1) / (P + 1). z = 44000 / MHz fuer die
   Loop-PLL des TVP3026 */
struct mga_mode {
    uint16_t w, hs, he, ht, h, vs, ve, vt;
    uint8_t pos;                        /* Sync positiv                   */
    uint8_t tn, tm, tp;
    uint16_t z;
    uint8_t mm, mn, mp;
};
static const struct mga_mode mga_modes[] = {
    { 1024, 1040, 1136, 1312,  768,  769,  772,  800, 1, 57, 54, 1,  559, 19, 109, 0 },
    {  800,  816,  896, 1056,  600,  601,  604,  625, 1, 54, 46, 2,  890, 14, 103, 1 },
    {  640,  656,  720,  840,  480,  481,  484,  500, 0, 55, 54, 2, 1397, 24, 109, 1 },
    { 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, 1, 56, 48, 1,  407, 14, 112, 8 }
};
#define MGA_MODES (sizeof mga_modes / sizeof *mga_modes)

/* PCI-Kennung (Geraet) -> 1 = diese Karten; danach regs setzen */
static int mga_id(struct mga *k, uint16_t dev, uint8_t rev)
{
    if (dev != 0x0519 && dev != 0x051A && dev != 0x051B && dev != 0x051F)
        return 0;
    k->dev = dev;
    k->rev = rev;
    k->tvp = dev != 0x051A;
    k->bar_fb = dev == 0x0519 || (dev == 0x051A && rev < 3);
    k->saved = 0;
    return 1;
}

/* option: PCI-Register 40h, so eingestellt vom BIOS der Karte. Den Modus nr
   vormerken -> 1, 0 = gibt es nicht */
static int mga_begin(struct mga *k, uint32_t option, uint8_t nr, uint8_t deep)
{
    if (nr >= MGA_MODES || (nr == 3 && k->dev == 0x0519 && deep))
        return 0;                       /* 175 MHz, aber zu viele Daten   */
    k->ilv = k->tvp && (option >> 12 & 1);
    k->mode = nr;
    k->deep = deep;
    k->w = mga_modes[nr].w;
    k->h = mga_modes[nr].h;
    k->pitch = k->w == 800 ? 832 : k->w;    /* PITCH: Vielfaches von 32,
                                               Zeile: von 128 Byte        */
    k->ybot = hw_mul16(k->h - 1, k->pitch);
    k->cx = (uint32_t)(k->w - 1) << 16;
    return 1;
}

/* ---- Register -------------------------------------------------------- */

static void mga_dw(struct mga *k, uint8_t i, uint8_t v)
{
    hm_wr8(k->regs, 0x3C00, i);
    hm_wr8(k->regs, 0x3C0A, v);
}
static uint8_t mga_dr(struct mga *k, uint8_t i)
{
    hm_wr8(k->regs, 0x3C00, i);
    return hm_rd8(k->regs, 0x3C0A);
}
/* Paare aus Index und Wert: 1FC4h SEQ, 1FCEh GC, 1FD4h CRTC, 1FDEh CRTCEXT */
static void mga_vw(struct mga *k, uint16_t r, uint8_t i, uint8_t v)
{
    hm_wr8(k->regs, r, i);
    hm_wr8(k->regs, r + 1, v);
}

static const uint8_t mga_tvpreg[21] = { /* X.Org, die Reihenfolge zaehlt  */
    0x0F, 0x18, 0x19, 0x1A, 0x1C, 0x1D, 0x1E, 0x2A, 0x2B, 0x30, 0x31,
    0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x06
};
static const uint8_t mga_mysreg[9] = {
    0x19, 0x1A, 0x1D, 0x1E, 0x4C, 0x4D, 0x4E, 0x06, 0x18
};

/* Textmodus merken. Die Register der VGA selbst, Palette und Zeichensatz
   sichert die Huelle, denn das geht bei jeder Karte gleich */
static void mga_save(struct mga *k)
{
    uint8_t i;
    k->s_misc = hm_rd8(k->regs, 0x1FCC);
    for (i = 0; i < 6; i++) {
        hm_wr8(k->regs, 0x1FDE, i);
        k->s_ext[i] = hm_rd8(k->regs, 0x1FDF);
    }
    if (k->tvp) {
        mga_dw(k, 0x2C, 0x00);          /* Zaehler gehen beim Schreiben   */
        for (i = 0; i < 3; i++) {       /* weiter                         */
            k->s_clk[i] = mga_dr(k, 0x2D);
            mga_dw(k, 0x2D, k->s_clk[i]);
        }
        mga_dw(k, 0x2C, 0x00);
        for (i = 3; i < 6; i++) {
            k->s_clk[i] = mga_dr(k, 0x2F);
            mga_dw(k, 0x2F, k->s_clk[i]);
        }
        for (i = 0; i < 21; i++)
            k->s_dac[i] = mga_dr(k, mga_tvpreg[i]);
    } else
        for (i = 0; i < 9; i++)
            k->s_dac[i] = mga_dr(k, mga_mysreg[i]);
    k->saved = 1;
}

/* wieder im Text: hoechstens das Bild fehlt noch, das macht die Huelle mit
   den Registern der VGA. Bei Bild an Bild wartet hier nichts: der Takt des
   Textmodus kommt nicht aus der PLL */
static void mga_text(struct mga *k)
{
    uint8_t i;
    if (!k->saved)
        return;
    if (k->tvp)
        hm_wr8(k->regs, 0x3C09, 0);     /* Zeiger aus                     */
    else
        mga_dw(k, 0x06, 0);
    hm_wr16(k->regs, MG_OPMODE, 0);
    mga_vw(k, 0x1FC4, 1, 0x21);         /* dunkel                         */
    for (i = 0; i < 6; i++)
        mga_vw(k, 0x1FDE, i, k->s_ext[i]);
    hm_wr8(k->regs, 0x1FC2, k->s_misc);
    if (k->tvp) {
        mga_dw(k, 0x1A, k->s_dac[3]);
        mga_dw(k, 0x2C, 0x2A);
        mga_dw(k, 0x2F, 0);
        mga_dw(k, 0x2D, 0);
        mga_dw(k, 0x2C, 0x00);
        for (i = 0; i < 3; i++)
            mga_dw(k, 0x2D, k->s_clk[i]);
        mga_dw(k, 0x39, k->s_dac[18]);
        mga_dw(k, 0x2C, 0x00);
        for (i = 3; i < 6; i++)
            mga_dw(k, 0x2F, k->s_clk[i]);
        for (i = 0; i < 21; i++)
            mga_dw(k, mga_tvpreg[i], k->s_dac[i]);
    } else
        for (i = 0; i < 9; i++)
            mga_dw(k, mga_mysreg[i], k->s_dac[i]);
}

static void mga_crtc(struct mga *k, const struct mga_mode *m)
{
    uint16_t hd = (m->w >> 3) - 1, hs = (m->hs >> 3) - 1, he = (m->he >> 3) - 1;
    uint16_t ht = (m->ht >> 3) - 1, vd = m->h - 1, vs = m->vs - 1;
    uint16_t ve = m->ve - 1, vt = m->vt - 2, wd;
    uint8_t sh = k->deep ? 2 : 1, i;    /* Teiler: Punkte je Zugriff      */
    static const uint8_t gc[9] = { 0, 0, 0, 0, 0, 0x40, 0x05, 0x0F, 0xFF };

    if (!k->ilv && k->tvp)              /* 64 statt 128 Bit breit         */
        sh++;
    if ((ht & 7) == 6 || (ht & 7) == 4)
        ht++;                           /* sonst senkrechte Streifen      */
    wd = k->pitch >> (4 - sh);

    mga_vw(k, 0x1FDE, 0, (uint8_t)((wd & 0x300) >> 4));
    mga_vw(k, 0x1FDE, 1, (uint8_t)((((ht - 4) & 0x100) >> 8) | ((hd & 0x100) >> 7) |
                                   ((hs & 0x100) >> 6) | (ht & 0x40)));
    mga_vw(k, 0x1FDE, 2, (uint8_t)(((vt & 0xC00) >> 10) | ((vd & 0x400) >> 8) |
                                   ((vd & 0xC00) >> 7) | ((vs & 0xC00) >> 5) | 0x80));
    mga_vw(k, 0x1FDE, 3, (uint8_t)(((1 << sh) - 1) | 0x80 |
                                   (k->tvp ? k->s_ext[3] & 0x18 : 0)));
    mga_vw(k, 0x1FDE, 4, 0);
    mga_vw(k, 0x1FDE, 5, 0);

    mga_vw(k, 0x1FC4, 0, 0x03);
    mga_vw(k, 0x1FC4, 1, 0x21);         /* noch dunkel                    */
    mga_vw(k, 0x1FC4, 2, 0x0F);
    mga_vw(k, 0x1FC4, 3, 0x00);
    mga_vw(k, 0x1FC4, 4, 0x0E);
    for (i = 0; i < 9; i++)
        mga_vw(k, 0x1FCE, i, gc[i]);

    mga_vw(k, 0x1FD4, 0x11, (uint8_t)((ve & 0x0F) | 0x20));  /* Sperre auf */
    mga_vw(k, 0x1FD4, 0x00, (uint8_t)(ht - 4));
    mga_vw(k, 0x1FD4, 0x01, (uint8_t)hd);
    mga_vw(k, 0x1FD4, 0x02, (uint8_t)hd);
    mga_vw(k, 0x1FD4, 0x03, (uint8_t)((ht & 0x1F) | 0x80));
    mga_vw(k, 0x1FD4, 0x04, (uint8_t)hs);
    mga_vw(k, 0x1FD4, 0x05, (uint8_t)(((ht & 0x20) << 2) | (he & 0x1F)));
    mga_vw(k, 0x1FD4, 0x06, (uint8_t)vt);
    mga_vw(k, 0x1FD4, 0x07, (uint8_t)(((vt & 0x100) >> 8) | ((vd & 0x100) >> 7) |
                             ((vs & 0x100) >> 6) | ((vd & 0x100) >> 5) | 0x10 |
                             ((vt & 0x200) >> 4) | ((vd & 0x200) >> 3) |
                             ((vs & 0x200) >> 2)));
    mga_vw(k, 0x1FD4, 0x08, 0);
    mga_vw(k, 0x1FD4, 0x09, (uint8_t)(((vd & 0x200) >> 4) | 0x40));
    for (i = 0x0A; i < 0x10; i++)
        mga_vw(k, 0x1FD4, i, i == 0x0A ? 0x20 : 0);
    mga_vw(k, 0x1FD4, 0x10, (uint8_t)vs);
    mga_vw(k, 0x1FD4, 0x12, (uint8_t)vd);
    mga_vw(k, 0x1FD4, 0x13, (uint8_t)wd);
    mga_vw(k, 0x1FD4, 0x14, 0);
    mga_vw(k, 0x1FD4, 0x15, (uint8_t)vd);
    mga_vw(k, 0x1FD4, 0x16, (uint8_t)(vt + 1));
    mga_vw(k, 0x1FD4, 0x17, 0xC3);
    mga_vw(k, 0x1FD4, 0x18, 0xFF);

    (void)hm_rd8(k->regs, 0x1FDA);      /* Attribute: Index zuerst        */
    for (i = 0; i < 0x15; i++) {
        hm_wr8(k->regs, 0x1FC0, i);
        hm_wr8(k->regs, 0x1FC0, i < 0x10 ? i : i == 0x10 ? 0x41 : i == 0x12 ? 0x0F : 0);
    }
    hm_wr8(k->regs, 0x1FC0, 0x20);
}

static void mga_ramp(struct mga *k)     /* Helligkeit geradlinig          */
{
    uint16_t i;
    hm_wr8(k->regs, 0x3C02, 0xFF);
    hm_wr8(k->regs, 0x3C00, 0);
    for (i = 0; i < 256; i++) {
        uint16_t r = i, g = i;
        if (!k->deep && k->tvp) {       /* 5 bzw. 6 Bit stehen oben ...   */
            r = i | (i >> 5);
            g = i | (i >> 6);
        } else if (!k->deep) {            /* ... bei der Mystique unten     */
            r = (i << 3) | (i >> 2 & 7);
            g = (i << 2) | (i >> 4 & 3);
        }
        hm_wr8(k->regs, 0x3C01, r);
        hm_wr8(k->regs, 0x3C01, g);
        hm_wr8(k->regs, 0x3C01, r);
    }
}

/* Grafikmodus in drei Schritten, dazwischen rastet eine PLL ein */
static void mga_set(struct mga *k, uint8_t step)
{
    const struct mga_mode *m = &mga_modes[k->mode];
    uint16_t z;
    uint8_t i, b, lp;

    if (step == 0) {
        mga_vw(k, 0x1FC4, 1, 0x21);
        if (k->tvp) {
            mga_dw(k, 0x1A, k->deep ? 0x05 : 0x15);
            mga_dw(k, 0x2C, 0x2A);      /* beide PLLs aus                 */
            mga_dw(k, 0x2F, 0);
            mga_dw(k, 0x2D, 0);
        } else {
            i = mga_dr(k, 0x1A);
            mga_dw(k, 0x1A, i | 4);     /* Takt aus, PLL laeuft           */
            mga_dw(k, 0x1A, (i & 0xF0) | 0x0D);
        }
        /* Farbe, Takt aus der PLL, kein Fenster bei A0000h; die Richtung der
           Sync macht beim TVP3026 der DAC */
        hm_wr8(k->regs, 0x1FC2, k->tvp || !m->pos ? 0xED : 0x2D);
        mga_crtc(k, m);
        if (k->tvp) {
            mga_dw(k, 0x2C, 0x00);
            mga_dw(k, 0x2D, m->tn | 0xC0);
            mga_dw(k, 0x2D, m->tm);
            mga_dw(k, 0x2D, m->tp | 0xB0);
        } else {
            mga_dw(k, 0x4C, m->mm);
            mga_dw(k, 0x4D, m->mn);
            mga_dw(k, 0x4E, m->mp);
        }
        return;
    }
    if (step == 1) {
        if (!k->tvp)
            return;
        /* Loop-PLL: N:M = Punkte je Zugriff : 4, P so, dass sie zwischen
           110 und 220 MHz schwingt */
        b = (k->deep ? 1 : 0) + (k->ilv ? 1 : 2);       /* 2^b Teile      */
        z = m->z >> (b - 1);
        lp = z <= 200 ? 0 : z <= 400 ? 1 : z <= 800 ? 2 : 3;
        mga_dw(k, 0x39, 0x38);
        mga_dw(k, 0x2C, 0x00);
        mga_dw(k, 0x2F, (uint8_t)(65 - (32 >> b)) | 0xC0);
        mga_dw(k, 0x2F, 61);
        mga_dw(k, 0x2F, lp | 0xF0);
        return;
    }
    if (k->tvp) {
        mga_dw(k, 0x0F, 0x07);
        mga_dw(k, 0x18, k->deep ? 0x46 : 0x45);
        mga_dw(k, 0x19, (k->deep ? 0x5B : 0x53) + k->ilv);
        mga_dw(k, 0x1C, 0x00);
        mga_dw(k, 0x1D, m->pos ? 0x03 : 0x00);
        mga_dw(k, 0x1E, 0x2C);
        mga_dw(k, 0x2A, 0x00);
        mga_dw(k, 0x2B, 0x1E);
        for (i = 0x30; i < 0x37; i++)   /* Farbschluessel: keine          */
            mga_dw(k, i, 0xFF);
        mga_dw(k, 0x37, 0x00);
        mga_dw(k, 0x38, 0x10);
        mga_dw(k, 0x3A, 0x00);
        mga_dw(k, 0x06, 0x00);
    } else {
        mga_dw(k, 0x19, k->deep ? 0x07 : 0x02);
        mga_dw(k, 0x1D, 0x20);
        mga_dw(k, 0x1E, 0x1F);
        mga_dw(k, 0x06, 0x00);
        mga_dw(k, 0x1A, (mga_dr(k, 0x1A) & 0xF0) | 0x09);
    }
    mga_ramp(k);
    /* Bildanfang uebernimmt sie mit CRTCEXT0 */
    mga_vw(k, 0x1FDE, 0, (uint8_t)(((k->pitch >> (4 - (k->deep ? 2 : 1) -
                                   (k->tvp && !k->ilv))) & 0x300) >> 4));
    hm_wr32(k->regs, MG_MACCESS, (k->deep ? 2UL : 1UL) | 0x40000000UL);
    hm_wr32(k->regs, MG_PITCH, k->pitch);
    hm_wr32(k->regs, MG_YDSTORG, 0);
    hm_wr32(k->regs, MG_PLNWT, 0xFFFFFFFFUL);
    hm_wr32(k->regs, MG_CXBNDRY, k->cx);
    hm_wr32(k->regs, MG_YTOP, 0);
    hm_wr32(k->regs, MG_YBOT, k->ybot);
    hm_wr16(k->regs, MG_OPMODE, 4);     /* Fenster 0-1BFFh nimmt Bilder   */
    k->ctl = 0;
    k->clip = 0;
    mga_vw(k, 0x1FC4, 1, 0x01);         /* hell                           */
}

/* 1 = die PLL aus Schritt step ist eingerastet */
static int mga_locked(struct mga *k, uint8_t step)
{
    if (!k->tvp)
        return step || (mga_dr(k, 0x4F) & 0x40);
    mga_dw(k, 0x2C, 0x3F);
    return mga_dr(k, step ? 0x2F : 0x2D) & 0x40;
}

/* ---- Modus, den das BIOS der Karte eingestellt hat ------------------- */

/* Bild w x h, pitch Byte je Zeile, bpp 8, 15, 16 oder 32 vormerken -> 1,
   0 = kann die 2D-Einheit nicht */
static int mga_adopt(struct mga *k, uint16_t w, uint16_t h, uint16_t pitch,
                     uint8_t bpp)
{
    uint8_t sh = bpp == 8 ? 0 : bpp == 32 ? 2 : 1;
    if ((bpp != 8 && bpp != 15 && bpp != 16 && bpp != 32) || !w || !h ||
        (pitch & ((1 << sh) - 1)))
        return 0;
    pitch >>= sh;
    if ((pitch & 31) || pitch > 4096 || w > pitch || w > 4096 || h > 4096)
        return 0;                       /* PITCH: Vielfaches von 32       */
    k->deep = sh == 1 ? 0 : sh ? 1 : 2;
    k->macc = (uint32_t)sh | 0x40000000UL;      /* nicht rastern          */
    if (bpp == 15)
        k->macc |= 0x80000000UL;
    k->w = w;
    k->h = h;
    k->pitch = pitch;
    k->ybot = hw_mul16(h - 1, pitch);
    k->cx = (uint32_t)(w - 1) << 16;
    return 1;
}
/* Einheit auf diesen Modus einstellen - nach jedem Moduswechsel, denn das
   BIOS verstellt sie */
static void mga_state(struct mga *k)
{
    hm_wr32(k->regs, MG_MACCESS, k->macc);
    hm_wr32(k->regs, MG_PITCH, k->pitch);
    hm_wr32(k->regs, MG_YDSTORG, 0);
    hm_wr32(k->regs, MG_PLNWT, 0xFFFFFFFFUL);
    hm_wr32(k->regs, MG_CXBNDRY, k->cx);
    hm_wr32(k->regs, MG_YTOP, 0);
    hm_wr32(k->regs, MG_YBOT, k->ybot);
    k->ctl = 0;
    k->clip = 0;
}
/* Fenster 0-1BFFh nimmt Bilder (mga_mono, mga_image); Einheit frei */
static void mga_window(struct mga *k)
{
    hm_wr16(k->regs, MG_OPMODE, 4);
}
/* steht die Karte im hohen Modus (nicht Text, nicht VGA)? Der Index bleibt,
   wie er war: eine DOS-Box kann zwischen ihren beiden Zugriffen stehen */
static int mga_hires(struct mga *k)
{
    uint8_t i = hm_rd8(k->regs, 0x1FDE), v;
    hm_wr8(k->regs, 0x1FDE, 3);
    v = hm_rd8(k->regs, 0x1FDF);
    hm_wr8(k->regs, 0x1FDE, i);
    return v & 0x80;
}

/* ---- 2D-Einheit ------------------------------------------------------ */

static uint8_t mga_room(struct mga *k)
{
    return hm_rd8(k->regs, MG_FIFO) & 0x7F;
}
static int mga_busy(struct mga *k)
{
    /* Mystique 051Ah Fassung 0 und 1: dort soll die Abfrage dieses Bits den
       Rechner anhalten (X.Org mga, MIT) - es bleibt die leere Schlange */
    if (k->dev == 0x051A && k->rev < 2)
        return hm_rd8(k->regs, MG_FIFO + 1) & 2 ? 0 : 1;
    return hm_rd8(k->regs, MG_STATUS + 2) & 1;
}
/* Einheit steht, jetzt liest die CPU den Bildspeicher: erst ein Schreiben auf
   den CRTC-Index leert den Lesepuffer der Karte, sonst kaemen veraltete Punkte
   (X.Org mga, Handbuch MGA-1064SG 5.1.6). Der Index bleibt, wie er war */
static void mga_flush(struct mga *k)
{
    hm_wr8(k->regs, 0x1FD4, hm_rd8(k->regs, 0x1FD4));
}

static uint32_t mga_col(struct mga *k, uint32_t c)
{
    if (k->deep == 1)
        return c;
    if (k->deep) {
        c &= 0xFF;
        c |= c << 8;
    }
    return (c & 0xFFFF) | (c << 16);
}
static void mga_ctl(struct mga *k, uint32_t c)
{
    if (c != k->ctl) {
        k->ctl = c;
        hm_wr32(k->regs, MG_DWGCTL, c);
    }
}
static uint32_t mga_mix(struct mga *k)
{
    return k->mix ? k->mix : MG_COPY;
}
static void mga_noclip(struct mga *k)
{
    if (!k->clip)
        return;
    k->clip = 0;
    hm_wr32(k->regs, MG_CXBNDRY, k->cx);
    hm_wr32(k->regs, MG_YTOP, 0);
    hm_wr32(k->regs, MG_YBOT, k->ybot);
}

/* Rechtecke liegen immer ganz im Bild und sind nie leer */
static void mga_fill(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint32_t c)
{
    mga_noclip(k);
    mga_ctl(k, MG_TRAP | MG_SOLID | MG_ARZERO | MG_SGNZERO | MG_SHFTZERO | mga_mix(k));
    hm_wr32(k->regs, MG_FCOL, mga_col(k, c));
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w) << 16) | x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* noch eine Flaeche gleich nach mga_fill, Verknuepfung und Schnitt stehen;
   3 Plaetze */
static void mga_next(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint32_t c)
{
    HWREGS r = k->regs;
    hm_wr32(r, MG_FCOL, mga_col(k, c));
    hm_wr32(r, MG_FXBNDRY, ((uint32_t)(x + w) << 16) | x);
    hm_wr32(r, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* wie mga_fill, aber jeder Punkt mit c exklusiv-oder verknuepft */
static void mga_xor(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                    uint16_t h, uint32_t c)
{
    mga_noclip(k);
    mga_ctl(k, MG_TRAP | MG_RSTR | MG_SOLID | MG_ARZERO | MG_SGNZERO | MG_SHFTZERO | MG_XOR);
    hm_wr32(k->regs, MG_FCOL, mga_col(k, c));
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w) << 16) | x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* jeder Punkt wird sein Gegenteil, zweimal gibt das alte Bild */
static void mga_invert(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                       uint16_t h)
{
    mga_noclip(k);
    mga_ctl(k, MG_TRAP | MG_RSTR | MG_SOLID | MG_ARZERO | MG_SGNZERO | MG_SHFTZERO | MG_NOT);
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w) << 16) | x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* schraege Linie ganz im Bild (line.h), auch XOR; 11 Plaetze. Die Karte geht
   weiter, wenn ihr Zaehler nicht negativ ist - daher e + ai - 1 */
static void mga_bres(struct mga *k, const struct hw_line HWPTR l, uint32_t c, uint8_t xor)
{
    mga_noclip(k);
    mga_ctl(k, MG_LINE | MG_SOLID | MG_SHFTZERO | MG_BFCOL | (xor ? MG_RSTR | MG_XOR : mga_mix(k)));
    hm_wr32(k->regs, MG_FCOL, mga_col(k, c));
    hm_wr32(k->regs, MG_SGN, (l->fl & LN_YMAJ ? 0UL : 1UL) | (l->fl & LN_LEFT ? 2 : 0) |
                             (l->fl & LN_UP ? 4 : 0));
    hm_wr32(k->regs, MG_AR0, l->ai);
    hm_wr32(k->regs, MG_AR1, (uint32_t)((int32_t)l->e + l->ai - 1));
    hm_wr32(k->regs, MG_AR2, (uint32_t)((int32_t)l->ai - l->ad));
    hm_wr32(k->regs, MG_XDST, l->x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)l->y << 16) | (l->n - 1));
}

static void mga_copy(struct mga *k, uint16_t sx, uint16_t sy, uint16_t dx,
                     uint16_t dy, uint16_t w, uint16_t h)
{
    uint32_t from, to, step = k->pitch;
    uint8_t sg = 0;
    if (sy < dy) {                      /* nach unten: von unten          */
        sg = 4;
        sy += h - 1;
        dy += h - 1;
        step = 0UL - step;
    } else if (sy == dy && sx < dx)
        sg = 1;                         /* nach rechts: von rechts        */
    w--;
    from = to = hw_mul16(sy, k->pitch) + sx;
    if (sg & 1)
        from += w;
    else
        to += w;
    mga_noclip(k);
    mga_ctl(k, MG_BITBLT | MG_SHFTZERO | MG_BFCOL | mga_mix(k));
    hm_wr32(k->regs, MG_SGN, sg);
    hm_wr32(k->regs, MG_AR5, step);
    hm_wr32(k->regs, MG_AR0, to);
    hm_wr32(k->regs, MG_AR3, from);
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(dx + w) << 16) | dx);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)dy << 16) | h);
}

/* Zeilen verdoppeln (gestreckte Bilder): einmal mga_dupset fuer die Spalten
   x bis x + w - 1, dann je Zeile y > 0 mga_dup - sie bekommt den Inhalt der
   Zeile darueber. Dazwischen kein anderer Auftrag */
static void mga_dupset(struct mga *k, uint16_t x, uint16_t w)
{
    mga_noclip(k);
    mga_ctl(k, MG_BITBLT | MG_SHFTZERO | MG_BFCOL | MG_COPY);
    hm_wr32(k->regs, MG_SGN, 0);
    hm_wr32(k->regs, MG_AR5, k->pitch);
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w - 1) << 16) | x);
}
static void mga_dup(struct mga *k, uint16_t x, uint16_t y, uint16_t w)
{
    uint32_t a = hw_mul16(y - 1, k->pitch) + x;
    hm_wr32(k->regs, MG_AR0, a + w - 1);
    hm_wr32(k->regs, MG_AR3, a);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | 1);
}

/* Einfarbiges Bild (1 = fg, 0 = bg oder durchsichtig), gezeichnet wird nur
   im Ausschnitt [cx0, cx1) x [cy0, cy1). Danach schreibt die Huelle je Zeile
   (w + 31) / 32 Doppelworte ab regs + 0, Punkt 0 im Bit 7 des ersten Bytes */
static void mga_mono(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint32_t fg, uint32_t bg, uint8_t trans,
                     uint16_t cx0, uint16_t cy0, uint16_t cx1, uint16_t cy1)
{
    mga_ctl(k, MG_ILOAD | MG_SGNZERO | MG_SHFTZERO | mga_mix(k) | MG_BMONOWF |
               (trans ? MG_TRANSC : 0));
    hm_wr32(k->regs, MG_FCOL, mga_col(k, fg));
    hm_wr32(k->regs, MG_BCOL, mga_col(k, bg));
    k->clip = 1;
    hm_wr32(k->regs, MG_CXBNDRY, ((uint32_t)(cx1 - 1) << 16) | cx0);
    hm_wr32(k->regs, MG_YTOP, hw_mul16(cy0, k->pitch));
    hm_wr32(k->regs, MG_YBOT, hw_mul16(cy1 - 1, k->pitch));
    hm_wr32(k->regs, MG_AR5, 0);
    hm_wr32(k->regs, MG_AR0, w - 1);
    hm_wr32(k->regs, MG_AR3, 0);
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w - 1) << 16) | x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* Farbbild im Format des Bildspeichers; danach je Zeile auf ganze Doppelworte
   aufgefuellt ab regs + 0 */
static void mga_image(struct mga *k, uint16_t x, uint16_t y, uint16_t w,
                      uint16_t h)
{
    mga_noclip(k);
    mga_ctl(k, MG_ILOAD | MG_SGNZERO | MG_SHFTZERO | mga_mix(k) | MG_BFCOL);
    hm_wr32(k->regs, MG_AR5, 0);
    hm_wr32(k->regs, MG_AR0, w - 1);
    hm_wr32(k->regs, MG_AR3, 0);
    hm_wr32(k->regs, MG_FXBNDRY, ((uint32_t)(x + w - 1) << 16) | x);
    hm_wr32(k->regs, MG_YDSTLEN + MG_GO, ((uint32_t)y << 16) | h);
}

/* ---- Mauszeiger, 32 x 32 ---------------------------------------------
   and/xor: je Zeile 4 Byte, Punkt 0 im Bit 7. UND 0: XOR waehlt schwarz oder
   weiss; UND 1: XOR 0 durchsichtig, 1 kehrt um. Der TVP3026 hat eigenes RAM,
   die Mystique liest aus dem Bildspeicher: mem = 1 KB davon an der Stelle at
   (auf 1 KB gerade), fuer den TVP3026 ohne Bedeutung */

static uint8_t mga_curbyte(const uint8_t *m, uint8_t rest, uint16_t r, uint8_t b)
{
    return r < 32 && b < 4 ? m[r * 4 + b] : rest;
}
static void mga_cursor(struct mga *k, const uint8_t *andm, const uint8_t *xorm,
                       HWMEM mem, uint32_t at)
{
    uint16_t i, r;
    uint8_t b;
    if (k->tvp) {
        hm_wr8(k->regs, 0x3C09, 0);
        for (i = 0; i < 1024; i++) {
            if (!(i & 255)) {
                mga_dw(k, 0x06, (uint8_t)(0x80 | i >> 6));
                hm_wr8(k->regs, 0x3C00, 0);
            }
            r = i & 511;
            hm_wr8(k->regs, 0x3C0B, i < 512 ?
                   mga_curbyte(xorm, 0, r >> 3, (uint8_t)(r & 7)) :
                   mga_curbyte(andm, 0xFF, r >> 3, (uint8_t)(r & 7)));
        }
        mga_dw(k, 0x06, 0x80);          /* gesteuert ueber Register 9     */
        hm_wr8(k->regs, 0x3C04, 1);     /* Farbe 1 schwarz, 2 weiss       */
        for (i = 0; i < 6; i++)
            hm_wr8(k->regs, 0x3C05, i < 3 ? 0 : 0xFF);
        return;
    }
    mga_dw(k, 0x06, 0);
    for (r = 0; r < 64; r++)            /* je Zeile 8 Byte XOR, 8 UND,    */
        for (b = 0; b < 8; b++) {       /* Punkt 0 = Bit 63               */
            mem[r * 16 + 7 - b] = mga_curbyte(xorm, 0, r, b);
            mem[r * 16 + 15 - b] = mga_curbyte(andm, 0xFF, r, b);
        }
    mga_dw(k, 0x04, (uint8_t)(at >> 10));
    mga_dw(k, 0x05, (uint8_t)(at >> 18));
    for (b = 0; b < 3; b++) {
        mga_dw(k, 0x08 + b, 0);
        mga_dw(k, 0x0C + b, 0xFF);
    }
}
/* linke obere Ecke; on = 0: aus */
static void mga_curpos(struct mga *k, int16_t x, int16_t y, uint8_t on)
{
    x += 64;                            /* gezaehlt wird die rechte untere */
    y += 64;
    if (x < 0 || y < 0)
        on = 0;
    if (k->tvp) {
        if (on) {
            hm_wr8(k->regs, 0x3C0C, x);
            hm_wr8(k->regs, 0x3C0D, x >> 8);
            hm_wr8(k->regs, 0x3C0E, y);
            hm_wr8(k->regs, 0x3C0F, y >> 8);
        }
        hm_wr8(k->regs, 0x3C09, on ? 2 : 0);
    } else {
        if (on)
            hm_wr32(k->regs, 0x3C0C, ((uint32_t)(uint16_t)y << 16) | (uint16_t)x);
        mga_dw(k, 0x06, on ? 2 : 0);
    }
}

#endif
