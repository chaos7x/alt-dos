/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Sound Blaster (DSP 1.xx bis 4.xx) samt 8237, OPL2/OPL3
 * und MPU-401, fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h.
 * Ausgegliedert aus SB16.SYS (drivers/sb16.c, drivers/audlib.h) der 6.x.
 *
 * Der Ring liegt unter 16 MB und in einem 64-KB-Stueck; er laeuft von selbst um,
 * nach jedem Abschnitt kommt ein Interrupt.
 *
 * Ablauf der Huelle:
 *   io; sb_there (liest nur); sb_reset(c, 1), 4 us warten, sb_reset(c, 0), bis zu
 *   einer Millisekunde auf sb_ready warten; sb_ident
 *   Start:     phys, len, seg, rate, ch, b16, tc setzen (siehe dort), sb_start
 *   Interrupt: sb_irq != 0: ein Abschnitt ist fertig
 *   Ende:      sb_stop; liefert es 1, die Karte zuruecksetzen wie oben
 *   Aufnahme:  ebenso mit rec = 1, vorher sb_source. Die Karte kann nur eins von
 *              beiden zugleich
 *   MIDI:      mpu_r vor jedem mpu_w: was hereinkommt, haelt den Interrupt fest
 */
#ifndef SB_H
#define SB_H
#include "hw.h"

struct sb {
    /* von der Huelle */
    hwreg_t  io;
    uint32_t phys;                      /* Ring                           */
    uint16_t len, seg;                  /* Ring - 1, Abschnitt - 1 (Byte) */
    uint16_t rate;                      /* Rahmen je Sekunde              */
    uint8_t  ch, b16;
    uint8_t  rec;                       /* 1 = aufnehmen                 */
    uint8_t  tc;                        /* vor dem SB16: 256 - 1000000 /
                                           (rate * ch), gerundet          */
    uint8_t  irq, dma8, dma16;          /* sb_ident: 0 = nicht bekannt    */
    /* Ergebnisse */
    uint16_t ver;                       /* DSP, 405h = 4.05               */
    /* intern */
    uint8_t  hs, on;                    /* High-Speed; laeuft             */
};

enum { SB_MIXA = 4, SB_MIXD, SB_RESET, SB_READ = 10, SB_WRITE = 12, SB_ACK8 = 14, SB_ACK16 };

/* --- DSP und Mixer ------------------------------------------------------- */

static uint8_t sb_w(struct sb *c, uint8_t v)
{
    uint16_t n;
    for (n = 0; n < 60000U; n++)
        if (!(hw_rd8(c->io, SB_WRITE) & 0x80)) {
            hw_wr8(c->io, SB_WRITE, v);
            return 1;
        }
    return 0;
}

static uint8_t sb_r(struct sb *c)
{
    uint16_t n;
    for (n = 0; n < 60000U; n++)
        if (hw_rd8(c->io, SB_ACK8) & 0x80)
            return hw_rd8(c->io, SB_READ);
    return 0;
}

static void sb_mixw(struct sb *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->io, SB_MIXA, reg);
    hw_wr8(c->io, SB_MIXD, v);
}

static uint8_t sb_mixr(struct sb *c, uint8_t reg)
{
    hw_wr8(c->io, SB_MIXA, reg);
    return hw_rd8(c->io, SB_MIXD);
}

/* --- Suchen -------------------------------------------------------------- */
#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* nur lesen: FFh an allen Leseports = hier sitzt nichts */
static uint8_t sb_there(struct sb *c)
{
    return hw_rd8(c->io, SB_READ) != 0xFF || hw_rd8(c->io, SB_WRITE) != 0xFF ||
           hw_rd8(c->io, SB_ACK8) != 0xFF;
}

/* nach dem Zuruecksetzen: Fassung, beim SB16 auch IRQ und DMA */
static void sb_ident(struct sb *c)
{
    uint8_t m;
    sb_w(c, 0xE1);
    m = sb_r(c);
    c->ver = (uint16_t)((uint16_t)m << 8 | sb_r(c));
    c->irq = c->dma16 = 0;
    c->dma8 = 1;
    if (c->ver >= 0x400) {
        m = sb_mixr(c, 0x80);
        c->irq = m & 1 ? 9 : m & 2 ? 5 : m & 4 ? 7 : m & 8 ? 10 : 0;
        m = sb_mixr(c, 0x81);
        c->dma8 = m & 1 ? 0 : m & 8 ? 3 : 1;
        c->dma16 = m & 0x20 ? 5 : m & 0x40 ? 6 : m & 0x80 ? 7 : 0;
    }
}

/* SB16: der Interrupt ist frei waehlbar (9, 5, 7, 10) */
static void sb_setirq(struct sb *c, uint8_t irq)
{
    sb_mixw(c, 0x80, irq == 9 ? 1 : irq == 5 ? 2 : irq == 7 ? 4 : 8);
    c->irq = irq;
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

static void sb_reset(struct sb *c, uint8_t on)
{
    hw_wr8(c->io, SB_RESET, on);
}

static uint8_t sb_ready(struct sb *c)
{
    return hw_rd8(c->io, SB_ACK8) & 0x80 && hw_rd8(c->io, SB_READ) == 0xAA;
}

/* --- DMA (8237) ---------------------------------------------------------- */

static uint8_t sb_dma(struct sb *c) { return c->b16 ? c->dma16 : c->dma8; }

static uint8_t sb_dmapage(uint8_t ch)
{
    switch (ch) {
    case 0:  return 0x87;
    case 1:  return 0x83;
    case 3:  return 0x82;
    case 5:  return 0x8B;
    case 6:  return 0x89;
    default: return 0x8A;
    }
}

/* Interrupts aus: das Flipflop teilen sich die Kanaele eines 8237 (Diskette) */
static void sb_dmastart(struct sb *c)
{
    uint8_t ch = sb_dma(c), k = ch & 3;
    uint16_t n = c->len, a = (uint16_t)c->phys;
    if (ch >= 4) {                      /* Worte, 128 KB je Seite         */
        a = (uint16_t)(c->phys >> 1);
        n >>= 1;
        hw_wr8(0xD4, 0, 4 | k);
        hw_wr8(0xD8, 0, 0);
        hw_wr8(0xD6, 0, (c->rec ? 0x54 : 0x58) | k);    /* von selbst von vorn */
        hw_wr8(0xC0, k * 4, (uint8_t)a);
        hw_wr8(0xC0, k * 4, (uint8_t)(a >> 8));
        hw_wr8(0, sb_dmapage(ch), (uint8_t)(c->phys >> 16) & 0xFE);
        hw_wr8(0xC2, k * 4, (uint8_t)n);
        hw_wr8(0xC2, k * 4, (uint8_t)(n >> 8));
        hw_wr8(0xD4, 0, k);
    } else {
        hw_wr8(0x0A, 0, 4 | k);
        hw_wr8(0x0C, 0, 0);
        hw_wr8(0x0B, 0, (c->rec ? 0x54 : 0x58) | k);
        hw_wr8(0, k * 2, (uint8_t)a);
        hw_wr8(0, k * 2, (uint8_t)(a >> 8));
        hw_wr8(0, sb_dmapage(ch), (uint8_t)(c->phys >> 16));
        hw_wr8(1, k * 2, (uint8_t)n);
        hw_wr8(1, k * 2, (uint8_t)(n >> 8));
        hw_wr8(0x0A, 0, k);
    }
}

/* Interrupts aus. Stelle im Ring (Byte). Zwischen den beiden Haelften zaehlt der
   8237 weiter: zweimal lesen, bis die obere gleich bleibt */
static uint16_t sb_pos(struct sb *c)
{
    uint8_t ch = sb_dma(c), k = ch & 3, i;
    uint16_t a, b = 0;
    for (i = 0; i < 4; i++) {
        hw_wr8(ch >= 4 ? 0xD8 : 0x0C, 0, 0);
        a = hw_rd8(ch >= 4 ? 0xC2 : 1, ch >= 4 ? k * 4 : k * 2);
        a |= (uint16_t)((uint16_t)hw_rd8(ch >= 4 ? 0xC2 : 1, ch >= 4 ? k * 4 : k * 2) << 8);
        if (i && (a >> 8) == (b >> 8))
            break;
        b = a;
    }
    if (ch >= 4)
        a = (uint16_t)(a << 1 | 1);     /* FFFFh = einmal herum: gibt 0   */
    a = (uint16_t)(c->len - a);
    return a > c->len ? 0 : a;
}

/* --- Wiedergabe und Aufnahme --------------------------------------------- */

/* DSP 1.xx (Aufnahme: bis 2.00) kennt nur einzelne Bloecke; der 8237 laeuft weiter,
   der Interrupt startet den naechsten */
static uint8_t sb_single(struct sb *c) { return c->ver < (c->rec ? 0x201 : 0x200); }

static void sb_block(struct sb *c)
{
    sb_w(c, c->rec ? 0x24 : 0x14);
    sb_w(c, (uint8_t)c->seg);
    sb_w(c, (uint8_t)(c->seg >> 8));
}

/* hoechste Rate, die die Karte so spielt */
static uint16_t sb_maxrate(struct sb *c, uint8_t ch)
{
    return c->ver >= 0x400 || (c->ver >= 0x201 && ch == 1) ? 44100U : 22050;
}

/* ebenso fuer die Aufnahme */
static uint16_t sb_maxrec(struct sb *c, uint8_t ch)
{
    return c->ver >= 0x400 || (c->ver >= 0x300 && ch == 1) ? 44100U : c->ver >= 0x300 ? 22050
           : c->ver >= 0x201 ? 15000 : 13000;
}

/* Quelle: 0 Mikrofon, 1 Line. Aeltere als der Pro haben nur das Mikrofon */
static uint8_t sb_source(struct sb *c, uint8_t n)
{
    if (c->ver >= 0x400) {
        sb_mixw(c, 0x3C, sb_mixr(c, 0x3C) & ~1);        /* Mikrofon nicht mithoeren */
        sb_mixw(c, 0x3D, n ? 0x10 : 1);
        sb_mixw(c, 0x3E, n ? 0x08 : 1);
        return 1;
    }
    if (c->ver >= 0x300)
        sb_mixw(c, 0x0C, (sb_mixr(c, 0x0C) & ~6) | (n ? 6 : 0));
    return c->ver >= 0x300 || !n;
}

/* Interrupts aus */
static void sb_start(struct sb *c)
{
    uint16_t n;
    sb_dmastart(c);
    sb_w(c, c->rec ? 0xD3 : 0xD1);      /* Lautsprecher aus, an (aeltere) */
    c->on = 1;
    if (c->ver >= 0x400) {
        n = c->b16 ? c->seg >> 1 : c->seg;
        sb_w(c, c->rec ? 0x42 : 0x41);
        sb_w(c, (uint8_t)(c->rate >> 8));
        sb_w(c, (uint8_t)c->rate);
        sb_w(c, (c->b16 ? 0xB6 : 0xC6) | (c->rec ? 8 : 0));
        sb_w(c, (c->ch == 2 ? 0x20 : 0) | (c->b16 ? 0x10 : 0));
        sb_w(c, (uint8_t)n);
        sb_w(c, (uint8_t)(n >> 8));
        return;
    }
    if (c->ver >= 0x300) {              /* Pro: Stereo Bit 1, Bit 5: Tiefpass aus */
        sb_mixw(c, 0x0E, (sb_mixr(c, 0x0E) & ~2) | (c->ch == 2 ? 0x22 : 0x20));
        if (c->rec)
            sb_w(c, c->ch == 2 ? 0xA8 : 0xA0);
    }
    sb_w(c, 0x40);
    sb_w(c, c->tc);
    if (sb_single(c)) {
        sb_block(c);
        return;
    }
    sb_w(c, 0x48);
    sb_w(c, (uint8_t)c->seg);
    sb_w(c, (uint8_t)(c->seg >> 8));
    /* ueber 23 kHz (Aufnahme mit DSP 2: 13) nur im High-Speed-Betrieb: er nimmt
       ausser dem Zuruecksetzen keine Befehle mehr an */
    c->hs = c->tc > (c->rec && c->ver < 0x300 ? 256 - 1000000UL / 13000 : 256 - 1000000UL / 23000);
    sb_w(c, c->rec ? c->hs ? 0x98 : 0x2C : c->hs ? 0x90 : 0x1C);
}

/* 1 = Karte danach zuruecksetzen: vor dem SB16 haelt nur das sicher an */
static uint8_t sb_stop(struct sb *c)
{
    uint8_t ch = sb_dma(c), old = c->ver < 0x400;
    c->on = 0;
    if (!old) {
        sb_w(c, c->b16 ? 0xD9 : 0xDA);
        sb_w(c, c->b16 ? 0xD5 : 0xD0);
    } else {
        if (!c->hs)
            sb_w(c, 0xD0);
        c->hs = 0;
        if (c->ver >= 0x300)
            sb_mixw(c, 0x0E, sb_mixr(c, 0x0E) & ~0x22);
    }
    hw_wr8(ch >= 4 ? 0xD4 : 0x0A, 0, 4 | (ch & 3));
    return old;
}

/* Bit 0, 1: ein Abschnitt ist fertig; Bit 2 (SB16): die MPU-401 hat etwas */
static uint8_t sb_irq(struct sb *c)
{
    uint8_t st;
    if (c->ver >= 0x400) {
        st = sb_mixr(c, 0x82);
        if (st & 1)
            hw_rd8(c->io, SB_ACK8);
        if (st & 2)
            hw_rd8(c->io, SB_ACK16);
        return st & 7;
    }
    hw_rd8(c->io, SB_ACK8);
    if (c->on && sb_single(c))
        sb_block(c);
    return c->on;
}

/* Regler 0-5: Gesamt, Digital, FM, CD, Line, Mikrofon. v 0-100 setzen, FFh nur
   lesen; Ergebnis der Stand, FFh = hat die Karte nicht */
static uint8_t sb_mixer(struct sb *c, uint8_t n, uint8_t v)
{
    static const uint8_t pro[6] = { 0x22, 0x04, 0x26, 0x28, 0x2E, 0 };
    uint8_t r, x;
    if (c->ver >= 0x400) {
        r = 0x30 + n * 2;
        if (v != 0xFF) {
            x = (uint8_t)((uint8_t)((v * 31U + 50) / 100) << 3);
            sb_mixw(c, r, x);
            if (n != 5)
                sb_mixw(c, r + 1, x);
        }
        return (uint8_t)(((sb_mixr(c, r) >> 3) * 100U + 15) / 31);
    }
    if (c->ver < 0x300 || !pro[n])
        return 0xFF;
    if (v != 0xFF) {
        x = (uint8_t)((v * 15U + 50) / 100);
        sb_mixw(c, pro[n], (uint8_t)(x << 4 | x));
    }
    return (uint8_t)(((sb_mixr(c, pro[n]) >> 4) * 100U + 7) / 15);
}

/* --- FM-Synthese (OPL2/OPL3) --------------------------------------------- */

/* reg ab 100h: zweite Haelfte des OPL3. Die Lesezugriffe sind die Pausen, die der
   OPL2 braucht: 3,3 us nach der Adresse, 23 us nach dem Wert */
static void opl_w(uint16_t reg, uint8_t v, uint8_t opl3)
{
    uint8_t p = reg & 0x100 ? 2 : 0, k;
    hw_wr8(0x388, p, (uint8_t)reg);
    for (k = 0; k < 6; k++)
        hw_rd8(0x388, 0);
    hw_wr8(0x388, p + 1, v);
    for (k = opl3 ? 3 : 35; k; k--)
        hw_rd8(0x388, 0);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static uint8_t opl_timer(uint16_t bank)
{
    uint8_t k, s;
    opl_w(2 | bank, 0xFF, 0);
    opl_w(4 | bank, 0x21, 0);
    for (k = 0; k < 200; k++)           /* mindestens 80 us               */
        hw_rd8(0x388, 0);
    s = hw_rd8(0x388, 0) & 0xE0;
    if (bank)
        opl_w(0x104, 0, 0);
    return s == 0xC0;
}

/* 0 = keiner, 2 = OPL2, 3 = OPL3. Zeitgeber 1 muss sich melden, wie im Handbuch
   der AdLib. Ein OPL2 dekodiert nur A0: laeuft der Zeitgeber auch ueber die zweite
   Haelfte, ist sie nur ein Spiegel (QEMU). Vorher NEW (105h) setzen, sonst leitet
   auch ein OPL3 sie auf die erste */
static uint8_t opl_detect(void)
{
    uint8_t r = 0;
    if (hw_rd8(0x388, 0) == 0xFF)       /* erst lesen */
        return 0;
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    if (hw_rd8(0x388, 0) & 0xE0)
        return 0;
    if (opl_timer(0))
        r = 2;
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    if (!r || hw_rd8(0x388, 0) & 6)
        return r;
    opl_w(0x105, 1, 0);
    if (!opl_timer(0x100))
        r = 3;
    opl_w(0x105, 0, 0);
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    return r;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

/* alles still, Register wie nach dem Einschalten */
static void opl_reset(uint8_t opl3)
{
    uint16_t b, r;
    if (opl3)
        opl_w(0x105, 1, 1);
    for (b = 0; b < (opl3 ? 0x200U : 0x100U); b += 0x100) {
        for (r = 0xB0; r <= 0xB8; r++)
            opl_w(b | r, 0, opl3);
        for (r = 0x20; r <= 0xF5; r++)
            opl_w(b | r, r >= 0x40 && r <= 0x55 ? 0x3F : 0, opl3);
    }
    if (opl3) {
        opl_w(0x104, 0, 1);
        opl_w(0x105, 0, 1);
    }
    opl_w(1, 0, opl3);
    opl_w(8, 0, opl3);
}

/* --- MIDI (MPU-401 im UART-Betrieb) -------------------------------------- */

/* ein Byte holen; 0 = keins da */
static uint8_t mpu_r(hwreg_t io, uint8_t HWPTR v)
{
    if (hw_rd8(io, 1) & 0x80)
        return 0;
    *v = hw_rd8(io, 0);
    return 1;
}

/* ein Byte senden; 0 = nimmt gerade keins */
static uint8_t mpu_w(hwreg_t io, uint8_t v)
{
    if (hw_rd8(io, 1) & 0x40)
        return 0;
    hw_wr8(io, 0, v);
    return 1;
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static uint8_t mpu_cmd(hwreg_t io, uint8_t v)
{
    uint16_t n;
    for (n = 0; n < 30000U && hw_rd8(io, 1) & 0x40; n++)
        ;
    hw_wr8(io, 1, v);
    for (n = 0; n < 30000U; n++)
        if (!(hw_rd8(io, 1) & 0x80) && hw_rd8(io, 0) == 0xFE)
            return 1;
    return 0;
}

static uint8_t mpu_detect(hwreg_t io)
{
    if (hw_rd8(io, 1) == 0xFF)          /* erst lesen */
        return 0;
    /* im UART-Betrieb bleibt das erste FFh ohne Antwort */
    if (!mpu_cmd(io, 0xFF) && !mpu_cmd(io, 0xFF))
        return 0;
    mpu_cmd(io, 0x3F);
    return 1;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
