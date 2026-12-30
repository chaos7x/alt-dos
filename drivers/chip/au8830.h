/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Aureal Vortex 2 (AU8830, PCI 12EB:0002; Diamond
 * Monster Sound MX300, Aureal SQ2500), fuer 6.x und 7.x. Regeln und
 * Zugriffsnamen: hw.h.
 *
 * Im Chip verbindet ein Umlaufbus (ADB) DMA-Kanaele, Wandler, Mischer und
 * Codec; welcher Ausgang wohin geht, steht als verkettete Liste in einer
 * Tabelle, das Ziel ist zugleich der Platz darin. Hier fuehrt Kanal 0 ohne
 * Umweg zum Codec und der Codec in Kanal 1, beides mit 48000 Hz, 16 Bit
 * stereo; Mischer, Abtastratenwandler und 3D-Klang bleiben unbenutzt.
 * Jeder Kanal hat vier Seiten zu hoechstens 4 KB und meldet jedes Ende.
 *
 * Die FM (388h) merkt sich nur die Register, den Klang rechnet bei Aureal
 * der Treiber: hier gibt es deshalb keine.
 *
 * Registeradressen und Ablauf des Einrichtens nach Linux sound/pci/au88x0
 * (Manuel Jander u. a.; Ablauf GPL-2.0-or-later, die Adressen nur
 * nachgelesen), Verhalten der DMA nachgelesen in 86Box. Code eigen.
 *
 * Ablauf der Huelle:
 *   fifo = BAR 0 + 14000h (16 KB), reg = BAR 0 + 27000h (16 KB) setzen
 *   av_reset; 10 ms warten; av_link(0..AV_LINKS-1), dazwischen je 10 ms;
 *   bis zu einer Sekunde auf av_ready warten; av_init
 *   Start:     phys (auf 4 KB), seg (Byte je Abschnitt, bis 4096), av_start
 *   Interrupt: av_irq: 1 = Abschnitt fertig
 */
#ifndef AU8830_H
#define AU8830_H
#include "hw.h"

struct au8830 {
    HWREGS   fifo;                      /* zwei Zeilen: HWREGS ist ein Makro */
    HWREGS   reg;
    uint32_t phys;                      /* vier Abschnitte hintereinander */
    uint16_t seg;
    uint8_t  uart;                      /* 1 = MPU-401 an 330h            */
};

/* ab fifo */
enum { AVF_DATA = 0, AVF_CTRL = 0x2100, AVF_WTCTRL = 0x2000, AVF_TRIG = 0x3000 };
/* ab reg */
enum { AV_BASE = 0x400, AV_CFG = 0x800, AV_CTRL = 0xA00, AV_ENGINE = 0xAE8, AV_START = 0xC00,
       AV_STAT = 0xE00, AV_ROUTE = 0x1000, AV_CHAIN = 0x12B4, AV_CHAINS = 0x1400,
       AV_ACCHN = 0x2080, AV_ACCTRL = 0x2184, AV_ACIO = 0x2188, AV_ACEN = 0x2190,
       AV_IRQ = 0x3000, AV_IRQEN = 0x3004, AV_CHIP = 0x300C };
#define AVF_VALID   0x10UL
#define AVF_IDLE    0x42000UL
#define AV_IPAGE    0x20UL
#define AV_IMIDI    0x2000UL
#define AV_IRQON    0x4000UL
#define AV_DMA      0x23000UL           /* 16 Bit, Speicher -> Karte, Interrupt */
#define AV_ADC      0x21000UL
/* Anschluesse am Bus */
enum { AVB_CODECIN = 0x70, AVB_CODEC = 0x88, AVB_RIGHT = 0x20, AVB_END = 0xFF };
#define AV_LINKS    6

/* --- Codec (AC'97) ------------------------------------------------------- */
static uint8_t av_ready(struct au8830 *c)
{
    return (uint8_t)(hm_rd32(c->reg, AV_ACCTRL) >> 8) & 1;
}

static void av_acw(struct au8830 *c, uint8_t reg, uint16_t v)
{
    uint16_t n;
    for (n = 0; n < 2000 && !av_ready(c); n++)
        ;
    hm_wr32(c->reg, AV_ACIO, 0x800000UL | (uint32_t)reg << 16 | v);
    (void)av_ready(c);
}

static uint16_t av_acr(struct au8830 *c, uint8_t reg)
{
    uint16_t n;
    uint32_t v = 0;
    for (n = 0; n < 2000 && !av_ready(c); n++)
        ;
    hm_wr32(c->reg, AV_ACIO, (uint32_t)reg << 16);
    for (n = 0; n < 2000; n++) {        /* Bit 23: die Antwort ist da     */
        v = hm_rd32(c->reg, AV_ACIO);
        if ((uint8_t)(v >> 16) == (uint8_t)(reg | 0x80))
            break;
    }
    return (uint16_t)v;
}

/* wie sb_mixer; FFh = Regler gibt es nicht */
static uint8_t av_mixer(struct au8830 *c, uint8_t n, uint8_t v)
{
    static const uint8_t regs[6] = { 0x02, 0x18, 0, 0x12, 0x10, 0x0E };
    uint8_t null = n ? 8 : 0;
    uint16_t x;
    if (n > 5 || n == 2)
        return 0xFF;
    if (v != 0xFF) {
        x = ((100 - v) * 31U + 50) / 100 * (31 - null) / 31 + null;
        av_acw(c, regs[n], v ? (uint16_t)(x << 8 | x) : 0x8000U);
    }
    x = av_acr(c, regs[n]);
    if (x & 0x8000U)
        return 0;
    x &= 31;
    return (uint8_t)(x <= null ? 100 : 100 - ((x - null) * 100U + (31 - null) / 2) / (31 - null));
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static void av_source(struct au8830 *c, uint8_t n)
{
    av_acw(c, 0x1A, n ? 0x0404 : 0);
    av_acw(c, 0x1C, n ? 0 : 0x0606);    /* +9 dB                          */
}

/* --- Einrichten ---------------------------------------------------------- */
static void av_reset(struct au8830 *c)
{
    hm_wr32(c->reg, AV_IRQEN, 0);
    hm_wr32(c->reg, AV_CHIP, 0xFFFFFFFFUL);
}

/* Verbindung zum Codec aufbauen, n = 0 bis AV_LINKS - 1 */
static void av_link(struct au8830 *c, uint8_t n)
{
    static const uint16_t step[AV_LINKS] = { 0x00A8, 0x80A8U, 0x80E8U, 0x80A8U, 0x00A8, 0x00E8 };
    uint8_t i;
    if (!n) {
        /* FM, Sound Blaster und Gameport aus, MPU-401 nach Wunsch an 330h */
        hm_wr32(c->reg, AV_CHIP, (hm_rd32(c->reg, AV_CHIP) & 0xFFDFBFF0UL) | 0x60 | c->uart);
        hm_wr32(c->reg, AV_IRQ, 0xFFFFFFFFUL);
    }
    if (!n || n == AV_LINKS - 1)
        for (i = 0; i < 32; i++)
            hm_wr32(c->reg, AV_ACCHN + i * 4, 0UL - i);
    hm_wr32(c->reg, AV_ACCTRL, step[n]);
}

/* Kanal anhalten und leeren */
static void av_halt(struct au8830 *c, uint8_t ch)
{
    uint16_t r = AVF_CTRL + ch * 4, n;
    for (n = 0; n < 3000 && hm_rd32(c->fifo, r) & 1; n++)
        ;
    hm_wr32(c->fifo, r, (hm_rd32(c->fifo, r) & 0xFFFEFUL) | 0x1C400000UL);
    (void)hm_rd32(c->fifo, r);
    for (n = 0; n < 64; n++)
        hm_wr32(c->fifo, AVF_DATA + ch * 256 + n * 4, 0);
}

static void av_stop(struct au8830 *c)
{
    av_halt(c, 0);
    av_halt(c, 1);
    hm_wr32(c->reg, AV_IRQ, AV_IPAGE);
}

static void av_route(struct au8830 *c, uint8_t at, uint8_t from, uint8_t to)
{
    hm_wr32(c->reg, AV_ROUTE + at * 4, to == AVB_END ? 0xFFFFUL : (uint32_t)from << 8 | to);
}

static void av_init(struct au8830 *c)
{
    uint16_t i;
    hm_wr32(c->reg, AV_ACEN, hm_rd32(c->reg, AV_ACEN) | 0x3300UL);
    hm_wr32(c->reg, AV_CHIP, hm_rd32(c->reg, AV_CHIP) | 0x1000000UL);
    hm_wr32(c->reg, AV_ENGINE, 0);
    hm_wr32(c->reg, AV_CHAINS, 0);
    for (i = 0; i < 173; i++)
        hm_wr32(c->reg, AV_ROUTE + i * 4, 0xFFFFUL);
    for (i = 0; i < 24; i++)
        hm_wr32(c->reg, AV_CHAIN + i * 4, 0xFFFFUL);
    for (i = 0; i < 32; i++)
        hm_wr32(c->fifo, AVF_CTRL + i * 4, AVF_IDLE);
    for (i = 0; i < 64; i++)
        hm_wr32(c->fifo, AVF_WTCTRL + i * 4, 0x2000);
    for (i = 0; i < 12; i += 4)
        hm_wr32(c->fifo, AVF_TRIG + i, 0x61);
    av_stop(c);
    /* Kette 11h (Takt des Codecs): Kanal 0 -> links, rechts; Codec links,
       rechts -> Kanal 1. Der Platz der naechsten Verbindung ist das Ziel */
    av_route(c, AVB_CODEC, 0, AVB_CODEC + 1);
    av_route(c, AVB_CODEC + 1, AVB_CODECIN, 1);
    av_route(c, 1, AVB_CODECIN + 1, AVB_RIGHT + 1);
    av_route(c, AVB_RIGHT + 1, 0, AVB_END);
    hm_wr32(c->reg, AV_CHAIN + 0x11 * 4, AVB_CODEC);
    hm_wr32(c->reg, AV_CHAINS, 1UL << 0x11);
    av_acw(c, 0x02, 0);                 /* Gesamt                         */
    av_acw(c, 0x18, 0x0808);            /* 0 dB                           */
    av_acw(c, 0x0C, 0x8008U);
    av_acw(c, 0x0E, 0x8008U);           /* Mikrofon nicht mithoeren       */
    av_acw(c, 0x10, 0x0808);
    av_acw(c, 0x12, 0x0808);
    hm_wr32(c->reg, AV_IRQ, 0xFFFFFFFFUL);
    hm_wr32(c->reg, AV_IRQEN, AV_IPAGE | (c->uart ? AV_IMIDI : 0));
    hm_wr32(c->reg, AV_CHIP, hm_rd32(c->reg, AV_CHIP) | AV_IRQON);
}

/* --- Ablauf -------------------------------------------------------------- */
static void av_start(struct au8830 *c, uint8_t rec)
{
    uint8_t ch = rec ? 1 : 0, i;
    uint32_t n = c->seg - 1, a = c->phys;
    av_stop(c);
    for (i = 0; i < 4; i++) {
        hm_wr32(c->reg, AV_BASE + ch * 16 + i * 4, a);
        a += c->seg;
    }
    /* je Seite: Groesse - 1, dazu Bit 3, Bit 2 = weiter, Bit 0-1 = wohin */
    n |= n << 12;
    hm_wr32(c->reg, AV_CFG + ch * 8, 0xDE000000UL | n);
    hm_wr32(c->reg, AV_CFG + ch * 8 + 4, 0xFC000000UL | n);
    hm_wr32(c->reg, AV_START + ch * 4, 0);
    hm_wr32(c->reg, AV_CTRL + ch * 4, rec ? AV_ADC : AV_DMA);
    (void)hm_rd32(c->reg, AV_CTRL + ch * 4);
    hm_wr32(c->fifo, AVF_CTRL + ch * 4, AVF_IDLE | 0x22 | AVF_VALID);
}

static uint8_t av_irq(struct au8830 *c)
{
    uint32_t s = hm_rd32(c->reg, AV_IRQ) & (AV_IPAGE | AV_IMIDI);
    if (!s)
        return 0;
    hm_wr32(c->reg, AV_IRQ, s);
    (void)hm_rd32(c->reg, AV_IRQ);
    return s & AV_IPAGE ? 1 : 0;
}

#endif
