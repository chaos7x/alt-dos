/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern ESS Solo-1 (ES1938, ES1946, PCI), fuer 6.x und 7.x.
 * Regeln und Zugriffsnamen: hw.h.
 *
 * Der Chip ist ein AudioDrive wie der ES1869 mit eigener DMA: gespielt wird
 * ueber "Audio 2" (Register im Mischer, DMA in BAR 0), aufgenommen ueber
 * "Audio 1" (Befehle ueber den DSP wie in ess.h, DMA nach Art des 8237 in
 * BAR 2). Beides 16 Bit stereo aus einem Ring am Stueck.
 *
 * Registerwerte nach Linux sound/pci/es1938.c (Jaromir Koutek und andere,
 * GPL-2.0-or-later), Code eigen.
 *
 * Aufnahme: die Karte legt jedes Byte eine Stelle zu weit ab, das letzte des
 * Rings an dessen Anfang. Die Huelle rueckt einen fertigen Abschnitt zurecht.
 *
 * Ablauf der Huelle:
 *   PCI: 40h = SO_LEGACY (FM an 388h, sonst nichts Altes), 50h = 0,
 *        60h = BAR 2 | 1
 *   io (BAR 0), sb (BAR 1), dd (BAR 2) setzen, so_reset, so_init
 *   Start:     phys, len, seg, div, filt setzen, so_start (Aufnahme: so_recstart)
 *   Interrupt: so_irq: Bit 0 gespielt, Bit 1 aufgenommen
 */
#ifndef SOLO1_H
#define SOLO1_H
#include "hw.h"

#define SO_LEGACY   0x0002              /* PCI 40h: FM an, SB aus         */
#define SO_FILTER   218293UL            /* 7,16 MHz * 20 / 8 / 82         */
#define SO_CLK48    768000UL            /* zwei Takte: 48000 und 44100 Hz */
#define SO_CLK44    793800UL

struct solo {
    /* von der Huelle */
    hwreg_t  io, sb, dd;
    uint32_t phys;                      /* Ring, durch 16                 */
    uint16_t len, seg;                  /* Byte                           */
    uint8_t  div;                       /* 128 - Takt / Rate, Bit 7 = SO_CLK48 */
    uint8_t  filt;                      /* 256 - SO_FILTER / Rate         */
};

static void so_mixw(struct solo *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->sb, 4, reg);
    hw_wr8(c->sb, 5, v);
}

static uint8_t so_mixr(struct solo *c, uint8_t reg)
{
    hw_wr8(c->sb, 4, reg);
    return hw_rd8(c->sb, 5);
}

static void so_cmd(struct solo *c, uint8_t v)
{
    uint16_t n;
    for (n = 0; n < 60000U && hw_rd8(c->sb, 0x0C) & 0x80; n++)
        ;
    hw_wr8(c->sb, 0x0C, v);
}

static uint8_t so_rd(struct solo *c)
{
    uint16_t n;
    for (n = 0; n < 60000U && !(hw_rd8(c->sb, 0x0E) & 0x80); n++)
        ;
    return hw_rd8(c->sb, 0x0A);
}

static void so_w(struct solo *c, uint8_t reg, uint8_t v)
{
    so_cmd(c, reg);
    so_cmd(c, v);
}

static uint8_t so_r(struct solo *c, uint8_t reg)
{
    so_cmd(c, 0xC0);
    so_cmd(c, reg);
    return so_rd(c);
}

static void so_fifo(struct solo *c)     /* beide FIFOs leeren             */
{
    hw_wr8(c->sb, 6, 2);
    hw_wr8(c->sb, 6, 0);
}

/* 1 = da. Dauert um 100 us */
static uint8_t so_reset(struct solo *c)
{
    uint8_t n;
    hw_wr8(c->sb, 6, 3);
    for (n = 0; n < 16; n++)
        hw_rd8(c->sb, 6);
    hw_wr8(c->sb, 6, 0);
    if (so_rd(c) != 0xAA)
        return 0;
    so_cmd(c, 0xC6);                    /* eigene Register erlauben       */
    return 1;
}

/* Regler wie sb_mixer: Gesamt, Digital, FM, CD, Line, Mikrofon */
static uint8_t so_mixer(struct solo *c, uint8_t n, uint8_t v)
{
    static const uint8_t reg[6] = { 0x32, 0x7C, 0x36, 0x38, 0x3E, 0x1A };
    if (n > 5)
        return 0xFF;
    if (v != 0xFF) {
        v = (uint8_t)((v * 15U + 50) / 100);
        so_mixw(c, reg[n], (uint8_t)(v << 4 | v));
    }
    return (uint8_t)(((so_mixr(c, reg[n]) >> 4) * 100U + 7) / 15);
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static void so_source(struct solo *c, uint8_t n)
{
    so_mixw(c, 0x1C, n ? 6 : 0);
    so_w(c, 0xB4, 0x44);                /* Line 0 dB, Mikrofon +6 dB      */
}

/* nach so_reset */
static void so_init(struct solo *c)
{
    hw_wr8(c->io, 6, 0);
    hw_wr8(c->dd, 0x0D, 0);             /* DMA zuruecksetzen              */
    so_mixw(c, 0, 0);
    so_mixw(c, 0x78, 0);
    so_mixw(c, 0x71, 0x32);             /* Audio 2 mit eigenem Takt, A1h zaehlt wie 70h */
    so_w(c, 0xB9, 2);                   /* je Anforderung 4 Bytes         */
    so_w(c, 0xB1, (so_r(c, 0xB1) & 0x0F) | 0x50);
    so_w(c, 0xB2, (so_r(c, 0xB2) & 0x0F) | 0x50);
    so_cmd(c, 0xD1);
    so_source(c, 0);
    so_mixer(c, 0, 80);
    so_mixer(c, 1, 80);
    so_mixer(c, 2, 80);
    hw_rd8(c->sb, 0x0E);
    hw_wr8(c->io, 7, 0xB0);             /* Interrupts: Audio 1, 2, MPU-401 */
}

/* --- Wiedergabe ---------------------------------------------------------- */

static void so_stop(struct solo *c)
{
    so_mixw(c, 0x78, 0);
    hw_wr8(c->io, 6, 0);
    so_mixw(c, 0x7A, 0x07);             /* Interrupt aus und weg          */
}

static void so_start(struct solo *c)
{
    uint16_t n = (uint16_t)-(int16_t)(c->seg >> 1);     /* zaehlt Worte   */
    so_stop(c);
    so_fifo(c);
    so_mixw(c, 0x70, c->div);
    so_mixw(c, 0x72, c->filt);
    so_mixw(c, 0x74, (uint8_t)n);
    so_mixw(c, 0x76, (uint8_t)(n >> 8));
    so_mixw(c, 0x7A, 0x47);             /* Interrupt, 16 Bit stereo mit Vorzeichen */
    hw_wr32(c->io, 0, c->phys);
    hw_wr16(c->io, 4, c->len);
    hw_wr8(c->io, 6, 0x0A);             /* im Kreis, los                  */
    so_mixw(c, 0x78, 0x92);             /* erst den FIFO verbinden, dann ...  */
    hw_rd8(c->sb, 6);
    so_mixw(c, 0x78, 0x93);
}

/* Stelle im Ring (Byte) */
static uint16_t so_pos(struct solo *c)
{
    uint16_t n = hw_rd16(c->io, 4);
    return n && n <= c->len ? c->len - n : 0;
}

/* --- Aufnahme ------------------------------------------------------------ */

static void so_recstop(struct solo *c)
{
    so_w(c, 0xB8, 0);
    hw_wr8(c->dd, 0x0F, 1);
    hw_rd8(c->sb, 0x0E);
}

static void so_recstart(struct solo *c)
{
    uint16_t n = (uint16_t)-(int16_t)c->seg;
    so_recstop(c);
    so_fifo(c);
    so_w(c, 0xA1, c->div);
    so_w(c, 0xA2, c->filt);
    so_w(c, 0xA4, (uint8_t)n);
    so_w(c, 0xA5, (uint8_t)(n >> 8));
    so_w(c, 0xA8, (so_r(c, 0xA8) & ~3) | 1);    /* stereo                 */
    so_w(c, 0xB7, 0x71);
    so_w(c, 0xB7, 0xBC);
    hw_wr8(c->dd, 0x0D, 0);
    hw_wr8(c->dd, 0x0F, 1);
    hw_wr8(c->dd, 0x0B, 0x14);          /* in den Speicher, im Kreis      */
    hw_wr32(c->dd, 0, c->phys);
    hw_wr16(c->dd, 4, c->len - 1);
    hw_wr8(c->dd, 0x0F, 0);
    so_w(c, 0xB8, 0x0F);
}

static uint16_t so_recpos(struct solo *c)
{
    uint16_t n = hw_rd16(c->dd, 4);
    return n < c->len ? c->len - 1 - n : 0;
}

static uint8_t so_irq(struct solo *c)
{
    uint8_t s = hw_rd8(c->io, 7), r = 0;
    if (s & 0x20) {
        so_mixw(c, 0x7A, so_mixr(c, 0x7A) & 0x7F);
        r = 1;
    }
    if (s & 0x10) {
        hw_rd8(c->sb, 0x0E);
        r |= 2;
    }
    return r;
}

#endif
