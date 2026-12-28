/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Ensoniq AudioPCI: ES1370 (QEMU, Proxmox), ES1371/ES1373 und
 * CT5880 (Sound Blaster PCI 64/128; 86Box, VMware), fuer 6.x und 7.x. Regeln und
 * Zugriffsnamen: hw.h. Nachschlagewerke: Datenblaetter ES1370 und ES1371; die
 * Reihenfolge beim Einrichten des Ratenwandlers nachgelesen in Linux (es1371).
 *
 * Gespielt wird ueber DAC2 aus einem Ring am Stueck.
 *
 * Ablauf der Huelle:
 *   io, old, ct5880; es_reset(c, 1), 20 ms, es_reset(c, 0), 20 ms, es_init
 *   Start:     phys, len, seg, step setzen, es_start
 *   Interrupt: es_irq != 0: ein Abschnitt ist fertig
 */
#ifndef ES137X_H
#define ES137X_H
#include "hw.h"

struct es {
    /* von der Huelle */
    hwreg_t  io;
    uint8_t  old;                       /* 1 = ES1370                     */
    uint8_t  ct5880;
    uint32_t phys, len;                 /* Ring (Byte, durch 4)           */
    uint16_t seg;                       /* Abschnitt in Rahmen            */
    uint32_t step;                      /* ES1370: 1411200 / Rate - 2;
                                           sonst (Rate * 32768 + 1500) / 3000 */
    /* intern */
    uint32_t ctrl, sctl;
    uint8_t  vol[2];
};

enum { ES_CTRL = 0, ES_STAT = 4, ES_PAGE = 0x0C, ES_CODEC = 0x10, ES_SRC = 0x10,
       ES_CODEC71 = 0x14, ES_SCTL = 0x20, ES_CNT2 = 0x28, ES_ADR2 = 0x38, ES_LEN2 = 0x3C };
#define ESC_DAC2    0x20UL
#define ESC_CODEC   0x02UL              /* ES1370: Wandler an             */
#define ESS_P2INT   0x200UL
#define ESS_P2FMT   (0x0CUL | 2UL << 19)        /* 16 Bit stereo, Schritt 2 */

/* --- Codec und Ratenwandler ---------------------------------------------- */

static uint32_t es_srcwait(struct es *c)
{
    uint32_t v = 0;
    uint16_t n;
    for (n = 0; n < 10000; n++) {
        v = hw_rd32(c->io, ES_SRC);
        if (!(v & 0x800000UL))
            break;
    }
    return v;
}

static void es_srcw(struct es *c, uint8_t reg, uint16_t v)
{
    uint32_t r = es_srcwait(c) & 0x780000UL;    /* Sperren bleiben        */
    hw_wr32(c->io, ES_SRC, r | (uint32_t)reg << 25 | 0x1000000UL | v);
}

static uint16_t es_srcr(struct es *c, uint8_t reg)
{
    uint32_t r = es_srcwait(c) & 0x780000UL;
    hw_wr32(c->io, ES_SRC, r | (uint32_t)reg << 25);
    return (uint16_t)es_srcwait(c);
}

static void es_codec(struct es *c, uint8_t reg, uint16_t v)
{
    uint16_t n;
    if (c->old) {                       /* AK4531                         */
        for (n = 0; n < 10000 && hw_rd32(c->io, ES_STAT) & 0x100; n++)
            ;
        hw_wr16(c->io, ES_CODEC, (uint16_t)((uint16_t)reg << 8 | v));
        return;
    }
    for (n = 0; n < 10000 && hw_rd32(c->io, ES_CODEC71) & 0x40000000UL; n++)
        ;
    hw_wr32(c->io, ES_CODEC71, (uint32_t)reg << 16 | v);
}

/* wie sb_mixer. Beide Codecs zaehlen Daempfung, Bit 7 bzw. 15 ist stumm */
static uint8_t es_mixer(struct es *c, uint8_t n, uint8_t v)
{
    uint8_t x, nul = n ? c->old ? 6 : 8 : 0;
    if (n > 1)
        return 0xFF;
    if (v != 0xFF) {
        c->vol[n] = v;
        x = (uint8_t)(((100 - v) * (31U - nul) + 50) / 100 + nul);
        if (!c->old)
            es_codec(c, n ? 0x18 : 2, v ? (uint16_t)((uint16_t)x << 8 | x) : 0x8000U);
        else {
            if (!v)
                x = 0x80;
            es_codec(c, n * 2, x);
            es_codec(c, n * 2 + 1, x);
        }
    }
    return c->vol[n];
}

/* --- Einrichten ---------------------------------------------------------- */

static void es_reset(struct es *c, uint8_t on)
{
    if (on) {
        hw_wr32(c->io, ES_SCTL, 0);
        c->sctl = 0;
        c->ctrl = c->old ? ESC_CODEC : 0;
        hw_wr32(c->io, ES_CTRL, c->ctrl);
        if (c->ct5880)                  /* Codec aus dem Reset holen      */
            hw_wr32(c->io, ES_STAT, hw_rd32(c->io, ES_STAT) | 0x20000000UL);
    }
    if (c->old)
        es_codec(c, 0x16, on ? 2 : 3);  /* AK4531: Strom an, Reset weg    */
    else
        hw_wr32(c->io, ES_CTRL, on ? c->ctrl | 0x4000 : c->ctrl);
}

static void es_init(struct es *c)
{
    uint8_t i;
    if (c->old) {
        es_codec(c, 0x17, 0);           /* Takt: DAC2 ueber PLL2          */
        es_codec(c, 0x10, 0);           /* Ausgang: nur der DAC           */
        es_codec(c, 0x11, 0x0C);
    } else {
        es_srcwait(c);
        hw_wr32(c->io, ES_SRC, 0x400000UL);
        for (i = 0; i < 0x80; i++)
            es_srcw(c, i, 0);
        for (i = 0x70; i <= 0x74; i += 4) {     /* DAC1, DAC2             */
            es_srcw(c, i, 16 << 4);
            es_srcw(c, i + 1, 16 << 10);
        }
        es_srcw(c, 0x6C, 1 << 12);              /* Lautstaerken: 1,0      */
        es_srcw(c, 0x6D, 1 << 12);
        for (i = 0x7C; i <= 0x7F; i++)
            es_srcw(c, i, 1 << 12);
        es_srcwait(c);
        hw_wr32(c->io, ES_SRC, 0);
        es_codec(c, 0x26, 0);           /* alles unter Strom              */
        es_codec(c, 4, 0);              /* Kopfhoerer                     */
    }
    es_mixer(c, 0, 100);
    es_mixer(c, 1, 100);
}

/* --- Wiedergabe ---------------------------------------------------------- */

static void es_rate(struct es *c)
{
    uint32_t r;
    if (c->old) {
        c->ctrl = (c->ctrl & 0xE000FFFFUL) | c->step << 16;
        return;
    }
    r = es_srcwait(c) & 0x680000UL;             /* alle Sperren ausser DAC2 */
    hw_wr32(c->io, ES_SRC, r | 0x100000UL);
    es_srcw(c, 0x75, (es_srcr(c, 0x75) & 0xFF) | ((uint16_t)(c->step >> 5) & 0xFC00U));
    es_srcw(c, 0x77, (uint16_t)c->step & 0x7FFF);
    r = es_srcwait(c) & 0x680000UL;
    hw_wr32(c->io, ES_SRC, r);
}

static void es_stop(struct es *c)
{
    c->ctrl &= ~ESC_DAC2;
    hw_wr32(c->io, ES_CTRL, c->ctrl);
    c->sctl = 0;
    hw_wr32(c->io, ES_SCTL, 0);
}

static void es_start(struct es *c)
{
    es_stop(c);
    es_rate(c);
    hw_wr32(c->io, ES_PAGE, 0x0C);
    hw_wr32(c->io, ES_ADR2, c->phys);
    hw_wr32(c->io, ES_LEN2, (c->len >> 2) - 1);
    hw_wr32(c->io, ES_CNT2, c->seg - 1);
    c->sctl = ESS_P2INT | ESS_P2FMT;
    hw_wr32(c->io, ES_SCTL, c->sctl);
    c->ctrl |= ESC_DAC2;
    hw_wr32(c->io, ES_CTRL, c->ctrl);
}

/* Interrupts aus (PAGE). Stelle im Ring (Byte) */
static uint32_t es_pos(struct es *c)
{
    uint32_t n;
    hw_wr32(c->io, ES_PAGE, 0x0C);
    n = (hw_rd32(c->io, ES_LEN2) >> 16) << 2;
    return n < c->len ? n : 0;
}

static uint8_t es_irq(struct es *c)
{
    if (!(hw_rd32(c->io, ES_STAT) & 2))
        return 0;
    hw_wr32(c->io, ES_SCTL, c->sctl & ~ESS_P2INT);      /* quittieren */
    hw_wr32(c->io, ES_SCTL, c->sctl);
    return 1;
}

#endif
