/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Yamaha DS-1 (YMF724, 740, 744, 754; PCI), fuer 6.x und
 * 7.x. Regeln und Zugriffsnamen: hw.h.
 *
 * Der Chip geht alle 256 Rahmen (48000 Hz) eine Liste von Stimmen im
 * Hauptspeicher durch, schreibt ihre Stelle zurueck und meldet sich. Links und
 * rechts sind je eine Stimme ueber demselben Ring (16 Bit stereo). Jede hat
 * zwei gleiche Bloecke: einen liest der Chip, in den anderen schreibt er.
 *
 * WICHTIG: das Programm fuer die beiden Prozessoren im Chip (Mikrocode)
 * gehoert Yamaha und liegt nicht bei. 86Box braucht es nicht; auf einer
 * echten Karte bleibt der Kern ohne es stumm - wer es hat, laedt es zwischen
 * ds_reset und ds_init (80h Byte nach DS_DSPRAM, 3000h nach DS_CTLRAM).
 *
 * Registernamen und -werte nach Linux sound/pci/ymfpci (Jaroslav Kysela,
 * GPL-2.0-or-later), Code eigen.
 *
 * Ablauf der Huelle:
 *   reg, mem/mphys (4 KB, auf 256 Byte) setzen; PCI 48h: Bit 0-1 kurz an;
 *   bis zu einer Sekunde auf ds_ready warten; ds_reset, ds_init
 *   Start:     phys, len (Rahmen), seg (Rahmen) setzen, ds_start
 *   Interrupt: ds_irq: 1 = Abschnitt fertig
 */
#ifndef DS1_H
#define DS1_H
#include "hw.h"

struct ds1 {
    HWREGS   reg;
    HWMEM    mem;
    uint32_t mphys;
    uint32_t phys;                      /* Ring, 16 Bit stereo, 48000 Hz  */
    uint16_t len, seg;
    uint16_t sb;                        /* Ports des SB-Pro-Teils oder 0  */
    /* intern */
    uint16_t psize, csize;              /* Bloecke von Stimme und Aufnahme */
    uint8_t  on, rec;
    uint16_t next;                      /* hier endet der Abschnitt       */
};

enum { DS_INTFLAG = 4, DS_GLOBAL = 8, DS_SPDOUT = 0x18, DS_SPDIN = 0x34, DS_ACCMD = 0x60,
       DS_ACADR = 0x62, DS_ACSTAT = 0x64, DS_LEGVOL = 0x80, DS_DACVOL = 0x84, DS_ADCLOOP = 0xA4,
       DS_ADCIN = 0xA8, DS_ADCRATE = 0xC0, DS_ADCFMT = 0xC8, DS_STATUS = 0x100, DS_SELECT = 0x104,
       DS_MODE = 0x108, DS_CONFIG = 0x114, DS_PSIZE = 0x140, DS_CSIZE = 0x144, DS_WSIZE = 0x14C,
       DS_MAPREC = 0x150, DS_MAPEFF = 0x154, DS_PBASE = 0x158, DS_CBASE = 0x15C, DS_EBASE = 0x160,
       DS_WBASE = 0x164, DS_DSPRAM = 0x1000, DS_CTLRAM = 0x4000 };
/* Speicher: Liste, Bloecke der Stimmen, der Aufnahme, der Effekte, Arbeitsspeicher */
enum { DSM_LIST = 0, DSM_VOICE = 0x200, DSM_CAP = 0x600, DSM_EFF = 0x700, DSM_WORK = 0x800 };
/* Block einer Stimme, je 32 Bit */
enum { DSV_FORMAT = 0, DSV_BASE = 2, DSV_END = 4, DSV_DELTAE = 6, DSV_KE, DSV_EGE, DSV_LEFTE,
       DSV_RIGHTE, DSV_Q = 14, DSV_START = 18, DSV_DELTA = 20, DSV_K, DSV_EG, DSV_LEFT, DSV_RIGHT };
#define DS_FULL     0x3FFF3FFFUL
#define DS_FRAME    0x80000000UL

static uint32_t HWPTR ds_m(struct ds1 *c, uint16_t at)
{
    return (uint32_t HWPTR)(c->mem + at);
}

/* --- Codec (AC'97) ------------------------------------------------------- */
static uint8_t ds_ready(struct ds1 *c)
{
    return !(hm_rd32(c->reg, DS_ACSTAT) & 0x80000000UL);
}

static void ds_acwait(struct ds1 *c)
{
    uint16_t n;
    for (n = 0; n < 2000 && !ds_ready(c); n++)
        ;
}

static void ds_acw(struct ds1 *c, uint8_t reg, uint16_t v)
{
    ds_acwait(c);
    hm_wr32(c->reg, DS_ACCMD, (uint32_t)reg << 16 | v);
    ds_acwait(c);
}

static uint16_t ds_acr(struct ds1 *c, uint8_t reg)
{
    uint16_t n;
    ds_acwait(c);
    hm_wr16(c->reg, DS_ACADR, 0x8000U | reg);
    ds_acwait(c);
    for (n = 0; n < 600; n++)           /* YMF744 bis Stufe 1 braucht das */
        ds_ready(c);
    return (uint16_t)hm_rd32(c->reg, DS_ACSTAT);
}

/* --- Regler -------------------------------------------------------------- */
static void ds_sbw(struct ds1 *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->sb, 4, reg);
    hw_wr8(c->sb, 5, v);
}

/* wie sb_mixer. Digital und FM regelt der Chip, den Rest der Codec */
static uint8_t ds_mixer(struct ds1 *c, uint8_t n, uint8_t v)
{
    static const uint8_t regs[6] = { 0x02, 0, 0, 0x12, 0x10, 0x0E };
    uint8_t null = n ? 8 : 0;
    uint16_t x;
    if (n > 5)
        return 0xFF;
    if (n == 1 || n == 2) {
        if (v != 0xFF) {
            x = v == 100 ? 0x3FFF : v * 163U;
            hm_wr32(c->reg, n == 1 ? DS_DACVOL : DS_LEGVOL, (uint32_t)x << 16 | x);
        }
        x = (uint16_t)hm_rd32(c->reg, n == 1 ? DS_DACVOL : DS_LEGVOL);
        return (uint8_t)(x == 0x3FFF ? 100 : (x + 81) / 163);
    }
    if (v != 0xFF) {
        x = ((100 - v) * 31U + 50) / 100 * (31 - null) / 31 + null;
        ds_acw(c, regs[n], v ? (uint16_t)(x << 8 | x) : 0x8000U);
    }
    x = ds_acr(c, regs[n]);
    if (x & 0x8000U)
        return 0;
    x &= 31;
    return (uint8_t)(x <= null ? 100 : 100 - ((x - null) * 100U + (31 - null) / 2) / (31 - null));
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static void ds_source(struct ds1 *c, uint8_t n)
{
    ds_acw(c, 0x1A, n ? 0x0404 : 0);
    ds_acw(c, 0x1C, n ? 0 : 0x0606);    /* +9 dB                          */
}

/* --- Ablauf -------------------------------------------------------------- */
static void ds_halt(struct ds1 *c)
{
    uint16_t n;
    hm_wr32(c->reg, DS_MODE, hm_rd32(c->reg, DS_MODE) & ~3UL);
    for (n = 0; n < 1000 && hm_rd32(c->reg, DS_STATUS) & 2; n++)
        ;
    hm_wr32(c->reg, DS_STATUS, DS_FRAME);
}

static void ds_reset(struct ds1 *c)
{
    uint16_t n;
    c->on = 0;
    hm_wr32(c->reg, DS_DACVOL, 0);
    hm_wr32(c->reg, DS_CONFIG, 0);
    for (n = 0; n < 1000 && hm_rd32(c->reg, DS_STATUS) & 2; n++)
        ;
    hm_wr32(c->reg, DS_MODE, 0x10000UL);
    hm_wr32(c->reg, DS_MODE, 0);
    hm_wr32(c->reg, DS_MAPREC, 0);
    hm_wr32(c->reg, DS_MAPEFF, 0);
    hm_wr32(c->reg, DS_PBASE, 0);
    hm_wr32(c->reg, DS_CBASE, 0);
    hm_wr32(c->reg, DS_EBASE, 0);
    hm_wr16(c->reg, DS_GLOBAL, (uint16_t)hm_rd32(c->reg, DS_GLOBAL) & ~7);
}

static void ds_init(struct ds1 *c)
{
    uint16_t i;
    hm_wr32(c->reg, DS_CONFIG, 1);
    c->psize = (uint16_t)hm_rd32(c->reg, DS_PSIZE) << 2;
    c->csize = (uint16_t)hm_rd32(c->reg, DS_CSIZE) << 2;
    if (c->psize > 256)                 /* so viel Platz ist je Block     */
        c->psize = 256;
    if (c->csize > 64)
        c->csize = 64;
    for (i = 0; i < 4096; i += 4)
        *ds_m(c, i) = 0;
    *ds_m(c, DSM_LIST) = 64;            /* Plaetze in der Liste, 0 = leer */
    hm_wr32(c->reg, DS_PBASE, c->mphys + DSM_LIST);
    hm_wr32(c->reg, DS_CBASE, c->mphys + DSM_CAP);
    hm_wr32(c->reg, DS_EBASE, c->mphys + DSM_EFF);
    hm_wr32(c->reg, DS_WBASE, c->mphys + DSM_WORK);
    hm_wr32(c->reg, DS_WSIZE, 0x100);
    hm_wr32(c->reg, DS_SPDOUT, 0);
    hm_wr16(c->reg, DS_SPDIN, 0);
    for (i = 0x80; i < 0xC0; i += 4)
        hm_wr32(c->reg, i, 0);
    hm_wr32(c->reg, DS_DACVOL, DS_FULL);
    hm_wr32(c->reg, DS_LEGVOL, DS_FULL);
    hm_wr32(c->reg, DS_ADCIN, DS_FULL);
    ds_acw(c, 0x02, 0);                 /* Gesamt                         */
    ds_acw(c, 0x18, 0x0808);            /* 0 dB                           */
    ds_acw(c, 0x0C, 0x8008U);
    ds_acw(c, 0x0E, 0x8008U);           /* Mikrofon nicht mithoeren       */
    ds_acw(c, 0x10, 0x0808);
    ds_acw(c, 0x12, 0x0808);
    if (c->sb) {                        /* sein Mischer liegt vor der FM  */
        ds_sbw(c, 0x22, 0xFF);
        ds_sbw(c, 0x26, 0xFF);
    }
}

static void ds_voice(struct ds1 *c, uint8_t v)
{
    uint16_t at = DSM_VOICE + v * 2 * c->psize, i, k;
    uint32_t HWPTR b;
    for (k = 0; k < 2; k++) {
        b = ds_m(c, at + k * c->psize);
        for (i = 0; i < c->psize >> 2; i++)
            b[i] = 0;
        b[DSV_FORMAT] = 0x10000UL | v;  /* 16 Bit stereo, linker/rechter Wert */
        b[DSV_BASE] = c->phys;
        b[DSV_END] = c->len;
        b[DSV_DELTA] = b[DSV_DELTAE] = 0x10000000UL;    /* 48000 Hz       */
        b[DSV_K] = b[DSV_KE] = b[DSV_Q] = 0x40000000UL; /* Filter offen   */
        b[DSV_EG] = b[DSV_EGE] = 0x40000000UL;
        i = v ? DSV_RIGHT : DSV_LEFT;
        b[i] = 0x40000000UL;
        b[v ? DSV_RIGHTE : DSV_LEFTE] = 0x40000000UL;
    }
    *ds_m(c, DSM_LIST + 4 + v * 4) = c->mphys + at;
}

static void ds_stop(struct ds1 *c)
{
    c->on = 0;
    *ds_m(c, DSM_LIST + 4) = 0;
    *ds_m(c, DSM_LIST + 8) = 0;
    hm_wr32(c->reg, DS_MAPREC, 0);
    ds_halt(c);
}

static void ds_start(struct ds1 *c, uint8_t rec)
{
    uint16_t k;
    uint32_t HWPTR b;
    ds_stop(c);
    c->rec = rec;
    c->next = c->seg;
    if (rec) {                          /* Platz 1: vom Codec             */
        hm_wr32(c->reg, DS_ADCFMT, 2);
        hm_wr32(c->reg, DS_ADCRATE, 4095);
        for (k = 2; k < 4; k++) {
            b = ds_m(c, DSM_CAP + k * c->csize);
            b[0] = c->phys;
            b[1] = (uint32_t)c->len << 2;
            b[2] = b[3] = 0;
        }
        hm_wr32(c->reg, DS_MAPREC, 2);
    } else {
        ds_voice(c, 0);
        ds_voice(c, 1);
    }
    c->on = 1;
    hm_wr32(c->reg, DS_MODE, hm_rd32(c->reg, DS_MODE) | 3);
}

/* Stelle im Ring (Rahmen) */
static uint16_t ds_pos(struct ds1 *c)
{
    uint8_t k = (uint8_t)hm_rd32(c->reg, DS_SELECT) & 1;
    if (c->rec)
        return (uint16_t)(ds_m(c, DSM_CAP + (2 + k) * c->csize)[2] >> 2);
    return (uint16_t)ds_m(c, DSM_VOICE + k * c->psize)[DSV_START];
}

static uint8_t ds_irq(struct ds1 *c)
{
    uint16_t p, f = (uint16_t)hm_rd32(c->reg, DS_INTFLAG);
    uint8_t r = 0;
    if (hm_rd32(c->reg, DS_STATUS) & DS_FRAME) {
        if (c->on) {
            p = ds_pos(c);              /* ueber das Ende des Abschnitts? */
            p = p >= c->next ? p - c->next : p + (c->len - c->next);
            if (p < c->seg) {
                c->next += c->seg;
                if (c->next > c->len)
                    c->next = c->seg;
                r = 1;
            }
        }
        hm_wr32(c->reg, DS_STATUS, DS_FRAME);
        if (c->on)
            hm_wr32(c->reg, DS_MODE, hm_rd32(c->reg, DS_MODE) | 2);
    }
    if (f)
        hm_wr16(c->reg, DS_INTFLAG, f);
    return r;
}

#endif
