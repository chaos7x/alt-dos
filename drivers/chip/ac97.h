/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Intel AC'97 (82801AA/ICH und Verwandte; in QEMU und Proxmox
 * "AC97"), fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h.
 * Nachschlagewerk: Intel "I/O Controller Hub AC '97" und "Audio Codec '97 2.1".
 *
 * Die Karte arbeitet eine Liste von 32 Stuecken ab; der Ring liegt darin mehrfach
 * hintereinander, die Liste wird mit jedem Interrupt verlaengert.
 *
 * Ablauf der Huelle:
 *   nam, bm; ich_reset, dann bis zu einer Sekunde auf ich_ready warten; ich_init
 *   Start:     mem/lphys (256 Byte, auf 8), phys, seg, nseg, rate, ich_start
 *   Interrupt: ich_irq != 0: ein Abschnitt ist fertig
 *   Aufnahme:  rphys, rseg, rrate, ich_recstart, ich_recpos; dieselbe Liste, zweite
 *              Haelfte (mem hat dafuer 512 Byte)
 */
#ifndef AC97_H
#define AC97_H
#include "hw.h"

struct ich {
    /* von der Huelle */
    hwreg_t  nam, bm;                   /* Codec, Busmaster (BAR 0, 1)    */
    uint32_t HWPTR mem;                 /* Liste                          */
    uint32_t lphys;
    uint32_t phys;                      /* Ring aus nseg Stuecken (Zwei-  */
    uint16_t seg, nseg;                 /* erpotenz bis 32) zu seg Byte   */
    uint16_t rate;                      /* 16 Bit stereo                  */
    uint32_t rphys;                     /* Aufnahme: ebenso, nseg gilt fuer beide */
    uint16_t rseg, rrate;
    uint8_t  full;
    /* Ergebnisse */
    uint8_t  vra;                       /* jede Rate, sonst nur 48000     */
};

/* Codec */
enum { AC_RESET = 0, AC_MASTER = 2, AC_PCM = 0x18, AC_EXTID = 0x28, AC_EXT = 0x2A,
       AC_RATE = 0x2C, AC_MIC = 0x0E, AC_RECSEL = 0x1A, AC_RECGAIN = 0x1C, AC_RECRATE = 0x32 };
/* Busmaster: Kanal (Aufnahme, Wiedergabe) + Register; Gemeinsames */
enum { IC_IN = 0, IC_OUT = 0x10, IC_LIST = 0, IC_CIV = 4, IC_LVI, IC_SR, IC_CR = 0x0B,
       IC_GC = 0x2C, IC_GS = 0x30 };

static void ich_reset(struct ich *c)
{
    hw_wr32(c->bm, IC_GC, 0);
    hw_wr32(c->bm, IC_GC, 2);           /* Verbindung zum Codec aufbauen  */
}

static uint8_t ich_ready(struct ich *c)
{
    return (hw_rd32(c->bm, IC_GS) & 0x100) != 0;
}

static void ich_init(struct ich *c)
{
    hw_wr16(c->nam, AC_RESET, 0);
    hw_wr16(c->nam, AC_MASTER, 0);
    hw_wr16(c->nam, AC_PCM, 0x0808);    /* 0 dB                           */
    hw_wr16(c->nam, AC_MIC, 0x8008);    /* nicht mithoeren                */
    c->vra = hw_rd16(c->nam, AC_EXTID) & 1;
    if (c->vra)
        hw_wr16(c->nam, AC_EXT, hw_rd16(c->nam, AC_EXT) | 1);
}

static void ich_halt(struct ich *c, uint8_t ch)
{
    hw_wr8(c->bm, ch + IC_CR, 0);
    hw_wr8(c->bm, ch + IC_CR, 2);       /* Register zuruecksetzen         */
    hw_wr16(c->bm, ch + IC_SR, 0x1C);
}

static void ich_go(struct ich *c, uint8_t ch, uint32_t phys, uint16_t seg)
{
    uint16_t i, k;
    uint8_t at = ch == IC_IN ? 64 : 0;
    uint32_t a = phys;
    ich_halt(c, ch);
    for (i = k = 0; i < 32; i++) {
        c->mem[at + i * 2] = a;
        c->mem[at + i * 2 + 1] = 0x80000000UL | (seg >> 1);     /* Werte, Interrupt */
        a += seg;
        if (++k == c->nseg) {
            k = 0;
            a = phys;
        }
    }
    hw_wr32(c->bm, ch + IC_LIST, c->lphys + at * 4);
    hw_wr8(c->bm, ch + IC_LVI, 31);
    hw_wr8(c->bm, ch + IC_CR, 0x19);    /* laufen, Interrupt je Stueck    */
}

static void ich_stop(struct ich *c) { ich_halt(c, IC_OUT); }
static void ich_start(struct ich *c)
{
    if (c->vra)
        hw_wr16(c->nam, AC_RATE, c->rate);
    ich_go(c, IC_OUT, c->phys, c->seg);
}

static void ich_recstop(struct ich *c) { ich_halt(c, IC_IN); }
static void ich_recstart(struct ich *c)
{
    if (c->vra)
        hw_wr16(c->nam, AC_RECRATE, c->rrate);
    ich_go(c, IC_IN, c->rphys, c->rseg);
}

/* Quelle: 0 Mikrofon, 1 Line. full: auch Line ganz auf, fuer QEMU (dort ist 0 stumm) */
static void ich_source(struct ich *c, uint8_t n)
{
    hw_wr16(c->nam, AC_RECSEL, n ? 0x0404 : 0);
    hw_wr16(c->nam, AC_RECGAIN, n && !c->full ? 0 : 0x0F0F);    /* +22,5 dB */
}

/* Nummer des Abschnitts, an dem die Karte gerade ist */
static uint16_t ich_pos(struct ich *c)
{
    return hw_rd8(c->bm, IC_OUT + IC_CIV) & (c->nseg - 1);
}
static uint16_t ich_recpos(struct ich *c)
{
    return hw_rd8(c->bm, IC_IN + IC_CIV) & (c->nseg - 1);
}

/* auch ohne Interrupt aufrufen: verlaengert die Listen */
static uint8_t ich_irq(struct ich *c)
{
    uint8_t ch, r = 0;
    uint16_t s;
    for (ch = IC_IN; ch <= IC_OUT; ch += IC_OUT) {
        s = hw_rd16(c->bm, ch + IC_SR) & 0x1C;
        hw_wr8(c->bm, ch + IC_LVI, (hw_rd8(c->bm, ch + IC_CIV) - 1) & 31);
        if (s) {
            hw_wr16(c->bm, ch + IC_SR, s);
            r = 1;
        }
    }
    return r;
}

/* wie sb_mixer. Die Register zaehlen 1,5 dB Daempfung, Bit 15 ist stumm */
static uint8_t ich_mixer(struct ich *c, uint8_t n, uint8_t v)
{
    uint16_t x;
    uint8_t r = n == 0 ? AC_MASTER : n == 1 ? AC_PCM : 0, null = n ? 8 : 0;
    if (!r)
        return 0xFF;
    if (v != 0xFF) {
        x = ((100 - v) * 31U + 50) / 100 * (31 - null) / 31 + null;
        hw_wr16(c->nam, r, v ? (uint16_t)(x << 8 | x) : 0x8000U);
    }
    x = hw_rd16(c->nam, r);
    if (x & 0x8000U)
        return 0;
    x &= 31;
    return (uint8_t)(x <= null ? 100 : 100 - ((x - null) * 100U + (31 - null) / 2) / (31 - null));
}

#endif
