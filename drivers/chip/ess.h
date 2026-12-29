/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern ESS AudioDrive ES688, ES1688 und verwandte, fuer 6.x und
 * 7.x. Aufruf: isasnd.h, Regeln: hw.h.
 *
 * Der Chip verhaelt sich wie eine Sound Blaster Pro (die sb.h auch bedient,
 * dann mit 8 Bit); dieser Kern nutzt seine eigenen Register ("Extended
 * Mode"): 16 Bit stereo bis 48000 Hz ueber einen DMA-Kanal.
 *
 * Registerwerte nach Linux sound/isa/es1688/es1688_lib.c (Jaroslav Kysela,
 * GPL-2.0-or-later), Code eigen.
 */
#ifndef ESS_H
#define ESS_H
#include "isasnd.h"

#define ESS_FILTER  218293UL            /* 7,16 MHz / 82 / 0,4            */

struct ess {
    struct isnd s;                      /* irq 9, 5, 7, 10; dma 0, 1, 3   */
    uint8_t  filt;                      /* Huelle: 256 - ESS_FILTER / rate */
    uint16_t ver;                       /* 688xh = ES688, ab 6888h ES1688 */
    uint8_t  r40;                       /* ES1688: FM, Joystick, MPU-401  */
};

static void ess_cmd(struct ess *c, uint8_t v)
{
    uint16_t n;
    for (n = 0; n < 60000U && hw_rd8(c->s.io, 0x0C) & 0x80; n++)
        ;
    hw_wr8(c->s.io, 0x0C, v);
}

static uint8_t ess_rd(struct ess *c)
{
    uint16_t n;
    for (n = 0; n < 60000U && !(hw_rd8(c->s.io, 0x0E) & 0x80); n++)
        ;
    return hw_rd8(c->s.io, 0x0A);
}

static void ess_w(struct ess *c, uint8_t reg, uint8_t v)
{
    ess_cmd(c, reg);
    ess_cmd(c, v);
}

static uint8_t ess_r(struct ess *c, uint8_t reg)
{
    ess_cmd(c, 0xC0);
    ess_cmd(c, reg);
    return ess_rd(c);
}

static void ess_mixw(struct ess *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->s.io, 4, reg);
    hw_wr8(c->s.io, 5, v);
}

static uint8_t ess_mixr(struct ess *c, uint8_t reg)
{
    hw_wr8(c->s.io, 4, reg);
    return hw_rd8(c->s.io, 5);
}

/* 1 = da. Dauert um 100 us */
static uint8_t ess_reset(struct ess *c)
{
    uint8_t n;
    hw_wr8(c->s.io, 6, 3);              /* Bit 1: auch den FIFO           */
    for (n = 0; n < 16; n++)
        hw_rd8(c->s.io, 6);
    hw_wr8(c->s.io, 6, 0);
    if (ess_rd(c) != 0xAA)
        return 0;
    ess_cmd(c, 0xC6);                   /* eigene Register erlauben       */
    return 1;
}

/* Takt, den A1h teilt */
static uint32_t ess_clock(uint16_t rate) { return rate > 22050 ? 795444UL : 397722UL; }

static void ess_start(struct ess *c)
{
    uint16_t n = ~c->s.seg;             /* Abschnitt in Bytes, negativ    */
    uint8_t rec = c->s.rec, b16 = c->s.b16;

    ess_reset(c);
    ess_w(c, 0xA1, (uint8_t)((c->s.rate > 22050 ? 256 : 128) - c->s.div));
    ess_w(c, 0xA2, c->filt);
    if (rec)
        ess_cmd(c, 0xD3);
    ess_w(c, 0xB8, rec ? 0x0E : 0x04);  /* Auto-Init, Richtung            */
    ess_w(c, 0xA8, (ess_r(c, 0xA8) & ~3) | (3 - c->s.ch));
    ess_w(c, 0xB9, 2);                  /* je Anforderung 4 Bytes         */
    if (!rec)
        ess_w(c, 0xB6, b16 ? 0x00 : 0x80);
    ess_w(c, 0xB7, b16 ? 0x71 : 0x51);
    ess_w(c, 0xB7, c->s.ch == 1 ? (b16 ? 0xF4 : 0xD0) : (b16 ? 0xBC : 0x98));
    ess_w(c, 0xB1, (ess_r(c, 0xB1) & 0x0F) | 0x50);     /* IRQ            */
    ess_w(c, 0xB2, (ess_r(c, 0xB2) & 0x0F) | 0x50);     /* DMA            */
    if (!rec)
        ess_cmd(c, 0xD1);               /* Lautsprecher an                */
    isadma_go(c->s.dma, c->s.phys, c->s.len, rec ? IDMA_REC : IDMA_PLAY);
    ess_w(c, 0xA4, (uint8_t)n);
    ess_w(c, 0xA5, (uint8_t)(n >> 8));
    ess_w(c, 0xB8, (ess_r(c, 0xB8) & 0xF0) | (rec ? 0x0F : 0x05));
}

static void ess_stop(struct ess *c)
{
    ess_w(c, 0xB8, ess_r(c, 0xB8) & 0xF0);
    isadma_stop(c->s.dma);
    ess_reset(c);
    hw_rd8(c->s.io, 0x0E);
}

/* 0 = nur die MPU-401: sie teilt beim ES1688 den Interrupt (r40 Bit 6). Bit 0-2
   des Status sagen, ob der Ton dabei war */
static uint8_t ess_irq(struct ess *c)
{
    uint8_t s = hw_rd8(c->s.io, 0x0C);
    hw_rd8(c->s.io, 0x0E);
    return !(c->r40 & 0x40) || s & 7;
}

static uint8_t ess_mixer(struct ess *c, uint8_t n, uint8_t v)
{
    static const uint8_t reg[6] = { 0x32, 0x14, 0x36, 0x38, 0x3E, 0x1A };
    if (v != 0xFF) {
        v = isnd_to(v, 15);
        ess_mixw(c, reg[n], (uint8_t)(v << 4 | v));
    }
    return isnd_of(ess_mixr(c, reg[n]) >> 4, 15);
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static uint8_t ess_source(struct ess *c, uint8_t n)
{
    ess_mixw(c, 0x1C, n ? 6 : 0);
    return 1;
}

static void ess_setup(struct ess *c)
{
    uint8_t i = c->s.irq;
    ess_reset(c);
    i = i == 5 ? 1 : i == 7 ? 2 : i == 10 ? 3 : 0;
    ess_w(c, 0xB1, (uint8_t)(0x10 | i << 2));
    ess_w(c, 0xB2, (uint8_t)((c->s.dma == 3 ? 3 : c->s.dma + 1) << 2));
    ess_source(c, 0);
    if (c->r40)
        ess_mixw(c, 0x40, c->r40);
    ess_reset(c);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
/* 1 = ein ESS an io, ver steht fest. Erst lesen: nur FFh = nichts da */
static uint8_t ess_there(struct ess *c)
{
    uint16_t n;
    uint8_t k = 0;

    if (hw_rd8(c->s.io, 0x0A) == 0xFF && hw_rd8(c->s.io, 0x0C) == 0xFF &&
        hw_rd8(c->s.io, 0x0E) == 0xFF)
        return 0;
    if (!ess_reset(c))
        return 0;
    ess_cmd(c, 0xE7);                   /* Kennung: nur ESS antwortet     */
    c->ver = 0;
    for (n = 0; n < 20000 && k < 2; n++)
        if (hw_rd8(c->s.io, 0x0E) & 0x80) {
            c->ver = (uint16_t)(c->ver << 8 | hw_rd8(c->s.io, 0x0A));
            k++;
        }
    c->r40 = 0;
    return k == 2 && (c->ver & 0xFFF0) == 0x6880;
}

/* ES1688: FM und Joystick an; mpu und 330h ist frei: die MPU-401 dort, mit dem
   Interrupt des Tons */
static void ess_extras(struct ess *c, uint8_t mpu)
{
    if (c->ver < 0x6888)
        return;
    c->r40 = 0x03;
    ess_mixw(c, 0x40, c->r40);
    if (mpu && hw_rd8(0x331, 0) == 0xFF)
        c->r40 = 0x5B;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
