/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern C-Media CMI8338 und CMI8738 (PCI), fuer 6.x und 7.x.
 * Regeln und Zugriffsnamen: hw.h.
 *
 * Gespielt wird ueber Kanal 0, aufgenommen ueber Kanal 1, beide mit 16 Bit
 * stereo aus einem Ring am Stueck; die Karte kennt acht feste Raten. Dazu FM
 * (OPL3 an 388h) und eine MPU-401 an 330h. Der Mischer ist der des SB16.
 *
 * Registernamen und -werte nach Linux sound/pci/cmipci.c (Takashi Iwai,
 * GPL-2.0-or-later), Code eigen.
 *
 * Ablauf der Huelle:
 *   io setzen, cm_init
 *   Start:     phys, len, seg, rate setzen, cm_start (Aufnahme: rec = 1)
 *   Interrupt: cm_irq: Bit 0 gespielt, Bit 1 aufgenommen, Bit 2 MPU-401
 */
#ifndef CMI8X38_H
#define CMI8X38_H
#include "hw.h"

struct cmi {
    /* von der Huelle */
    hwreg_t  io;
    uint32_t phys, len;                 /* Ring (Byte, durch 4)           */
    uint16_t seg;                       /* Abschnitt in Rahmen            */
    uint8_t  rate;                      /* cm_rates[]                     */
    /* intern */
    uint32_t fc0, fc1, fmt;             /* was in 00h, 04h, 08h steht     */
    uint8_t  ien;                       /* Interrupt je Kanal             */
};

static const uint16_t cm_rates[8] = { 5512, 11025, 22050, 44100U, 8000, 16000, 32000, 48000U };

enum { CM_FUNC0 = 0, CM_FUNC1 = 4, CM_FMT = 8, CM_INTEN = 0x0C, CM_STAT = 0x10,
       CM_LEGACY = 0x14, CM_MISC = 0x18, CM_SBDAT = 0x22, CM_SBIDX = 0x23, CM_MIX1 = 0x24,
       CM_MIX2 = 0x25, CM_AUX = 0x26, CM_CH = 0x80 };
#define CMF_REC1    0x00000002UL        /* Kanal 1 nimmt auf              */
#define CMF_EN      0x00010000UL        /* << Kanal                       */
#define CMF_RST     0x00040000UL
#define CM1_UART    0x00000004UL
#define CM1_BREQ    0x00000010UL        /* Busmaster                      */
#define CMM_FM      0x00080000UL
#define CMM_DAC     0x00800000UL        /* Wiedergabe ueber Kanal 0       */

static void cm_mixw(struct cmi *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->io, CM_SBIDX, reg);
    hw_wr8(c->io, CM_SBDAT, v);
}

static uint8_t cm_mixr(struct cmi *c, uint8_t reg)
{
    hw_wr8(c->io, CM_SBIDX, reg);
    return hw_rd8(c->io, CM_SBDAT);
}

/* wie sb_mixer: Gesamt, Digital, FM, CD, Line, Mikrofon */
static uint8_t cm_mixer(struct cmi *c, uint8_t n, uint8_t v)
{
    uint8_t r = (uint8_t)(0x30 + n * 2), x;
    if (n > 5)
        return 0xFF;
    if (v != 0xFF) {
        x = (uint8_t)((uint8_t)((v * 31U + 50) / 100) << 3);
        cm_mixw(c, r, x);
        if (n != 5)
            cm_mixw(c, r + 1, x);
    }
    return (uint8_t)(((cm_mixr(c, r) >> 3) * 100U + 15) / 31);
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static void cm_source(struct cmi *c, uint8_t n)
{
    cm_mixw(c, 0x3D, n ? 0x10 : 1);
    cm_mixw(c, 0x3E, n ? 0x08 : 1);
}

/* fm, mpu: 388h und 330h einschalten (die Huelle hat gesehen, dass dort
   nichts anderes antwortet) */
static void cm_init(struct cmi *c, uint8_t fm, uint8_t mpu)
{
    hw_wr32(c->io, CM_INTEN, 0);
    c->ien = 0;
    c->fc0 = CMF_REC1;
    hw_wr32(c->io, CM_FUNC0, c->fc0 | CMF_RST | CMF_RST << 1);
    hw_rd32(c->io, CM_FUNC0);
    hw_wr32(c->io, CM_FUNC0, c->fc0);
    c->fc1 = CM1_BREQ | (mpu ? CM1_UART : 0);
    hw_wr32(c->io, CM_FUNC1, c->fc1);
    c->fmt = 0x0F;                      /* beide Kanaele 16 Bit stereo    */
    hw_wr32(c->io, CM_FMT, c->fmt);
    hw_wr32(c->io, CM_LEGACY, 0);       /* MPU-401 an 330h, FM an 388h    */
    hw_wr32(c->io, CM_MISC, CMM_DAC | (fm ? CMM_FM : 0));
    hw_wr8(c->io, CM_MIX1, 0);          /* nichts stumm                   */
    hw_wr8(c->io, CM_MIX2, 0);
    hw_wr8(c->io, CM_AUX, 0);
    cm_mixw(c, 0, 0);
    cm_mixw(c, 0x3C, 0x1E);             /* CD und Line hoeren, Mikrofon nicht */
    cm_source(c, 0);
    cm_mixer(c, 0, 80);
    cm_mixer(c, 1, 80);
    cm_mixer(c, 2, 80);
    cm_mixer(c, 5, 80);
}

static void cm_stop(struct cmi *c, uint8_t rec)
{
    c->ien &= ~(1 << rec);
    hw_wr32(c->io, CM_INTEN, (uint32_t)c->ien << 16);
    c->fc0 &= ~(CMF_EN << rec);
    hw_wr32(c->io, CM_FUNC0, c->fc0 | CMF_RST << rec);
    hw_rd32(c->io, CM_FUNC0);
    hw_wr32(c->io, CM_FUNC0, c->fc0);
}

static void cm_start(struct cmi *c, uint8_t rec)
{
    uint8_t r = (uint8_t)(CM_CH + rec * 8), s = rec ? 13 : 10;
    cm_stop(c, rec);
    hw_wr32(c->io, r, c->phys);
    hw_wr32(c->io, r + 4, (uint32_t)(c->seg - 1) << 16 | (uint16_t)((uint16_t)(c->len >> 2) - 1));
    c->fc1 = (c->fc1 & ~(7UL << s)) | (uint32_t)c->rate << s;
    hw_wr32(c->io, CM_FUNC1, c->fc1);
    hw_wr32(c->io, CM_FMT, c->fmt);
    c->ien |= 1 << rec;
    hw_wr32(c->io, CM_INTEN, (uint32_t)c->ien << 16);
    c->fc0 |= CMF_EN << rec;
    hw_wr32(c->io, CM_FUNC0, c->fc0);
}

/* Stelle im Ring (Byte): die Karte zaehlt die restlichen Rahmen */
static uint32_t cm_pos(struct cmi *c, uint8_t rec)
{
    uint16_t n = hw_rd16(c->io, CM_CH + rec * 8 + 4), all = (uint16_t)(c->len >> 2);
    return n < all ? (uint32_t)(all - 1 - n) << 2 : 0;
}

static uint8_t cm_irq(struct cmi *c)
{
    uint32_t s = hw_rd32(c->io, CM_STAT);
    uint8_t k = (uint8_t)s & 3 & c->ien;
    if (!(s & 0x80000000UL))
        return 0;
    if (k) {                            /* quittieren                     */
        hw_wr32(c->io, CM_INTEN, (uint32_t)(c->ien & ~k) << 16);
        hw_wr32(c->io, CM_INTEN, (uint32_t)c->ien << 16);
    }
    return (uint8_t)(k | (s & 0x10000UL ? 4 : 0));
}

#endif
