/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Windows Sound System und Karten mit dem Wandler
 * AD1848/CS4248/CS4231, fuer 6.x und 7.x. Aufruf: isasnd.h, Regeln: hw.h.
 *
 * Der Wandler (io + 4) kann 8/16 Bit, mono/stereo mit 14 festen Raten von 5512
 * bis 48000 Hz (wss_rate statt div). Er bleibt immer in Betriebsart 1
 * (AD1848), auch beim CS4231: ein DMA-Kanal, Aufnahme mit den Registern der
 * Wiedergabe.
 *
 * Registerwerte nach dem Datenblatt AD1848 und nach Linux
 * sound/isa/wss/wss_lib.c (GPL-2.0-or-later), Code eigen.
 */
#ifndef WSS_H
#define WSS_H
#include "isasnd.h"

#define WSS_INIT    0x80                /* Wandler noch nicht bereit      */
#define WSS_MCE     0x40                /* Format aenderbar               */

struct wss {
    struct isnd s;                      /* irq 7, 9-11; dma 0, 1, 3       */
    uint8_t  id;                        /* I12, Bit 7: CS4248/CS4231      */
};

static void wss_sel(struct wss *c, uint8_t reg)
{
    uint16_t n;
    for (n = 0; n < 60000U && hw_rd8(c->s.io, 4) & WSS_INIT; n++)
        ;
    hw_wr8(c->s.io, 4, reg);
}

static void wss_w(struct wss *c, uint8_t reg, uint8_t v)
{
    wss_sel(c, reg);
    hw_wr8(c->s.io, 5, v);
}

static uint8_t wss_r(struct wss *c, uint8_t reg)
{
    wss_sel(c, reg);
    return hw_rd8(c->s.io, 5);
}

/* Raten aufsteigend mit den Taktbits von I8 (Bit 0 Quarz, 1-3 Teiler) */
static const uint16_t wss_rates[14] = {
    5512, 6615, 8000, 9600, 11025, 16000, 18900,
    22050, 27429, 32000, 33075, 37800, 44100U, 48000U
};
static const uint8_t wss_bits[14] = {
    0x01, 0x0F, 0x00, 0x0E, 0x03, 0x02, 0x05,
    0x07, 0x04, 0x06, 0x0D, 0x09, 0x0B, 0x0C
};

/* bis 1,5 % darueber gilt als dieselbe Rate */
static uint8_t wss_ix(uint16_t r)
{
    uint8_t i;
    for (i = 0; i < 13 && r > wss_rates[i] + (wss_rates[i] >> 6); i++)
        ;
    return i;
}

/* die Rate, mit der er statt r laeuft */
static uint16_t wss_rate(uint16_t r) { return wss_rates[wss_ix(r)]; }

static void wss_start(struct wss *c)
{
    uint16_t n = (c->s.seg >> (c->s.ch - 1 + c->s.b16));        /* Rahmen - 1 */

    isadma_go(c->s.dma, c->s.phys, c->s.len, c->s.rec ? IDMA_REC : IDMA_PLAY);
    wss_w(c, WSS_MCE | 8, wss_bits[wss_ix(c->s.rate)] |         /* nur mit MCE */
          (c->s.ch == 2 ? 0x10 : 0) | (c->s.b16 ? 0x40 : 0));
    wss_sel(c, 8);                      /* MCE aus, Wandler stellt um     */
    wss_w(c, 15, (uint8_t)n);
    wss_w(c, 14, (uint8_t)(n >> 8));
    hw_wr8(c->s.io, 6, 0);              /* alten Interrupt loeschen       */
    wss_w(c, 10, 0x02);                 /* Interruptleitung an            */
    wss_w(c, 9, c->s.rec ? 0x06 : 0x05);
}

static void wss_stop(struct wss *c)
{
    wss_w(c, 9, 0x04);
    isadma_stop(c->s.dma);
    wss_w(c, 10, 0);
    hw_wr8(c->s.io, 6, 0);
}

/* der Status hat einen eigenen Port, ein halb gewaehltes Register stoert nicht */
static uint8_t wss_irq(struct wss *c)
{
    if (!(hw_rd8(c->s.io, 6) & 1))
        return 0;
    hw_wr8(c->s.io, 6, 0);
    return 1;
}

/* Wandler (I6/I7): 1,5 dB je Stufe abwaerts; AUX 1 und 2 (I2-I5): FM und CD, je
   nach Karte an dem einen oder dem anderen Eingang. Einen eigenen Gesamtregler
   hat der AD1848 nicht */
static uint8_t wss_mixer(struct wss *c, uint8_t n, uint8_t v)
{
    uint8_t x, r;
    if (n <= 1) {
        if (v != 0xFF) {
            x = v ? (100 - v) / 3 : 0x80;
            wss_w(c, 6, x);
            wss_w(c, 7, x);
        }
        x = wss_r(c, 6);
        r = (x & 0x3F) > 33 ? 1 : 100 - (x & 0x3F) * 3; /* unter -49 dB   */
        return x & 0x80 ? 0 : r;
    }
    if (n <= 3) {
        if (v != 0xFF) {                /* 8 = 0 dB                       */
            x = v ? 8 + (100 - v) / 5 : 0x80;
            for (r = 2; r <= 5; r++)
                wss_w(c, r, x);
        }
        x = wss_r(c, 2);
        r = x & 0x1F;
        return x & 0x80 ? 0 : r <= 8 ? 100 : r >= 28 ? 0 : 100 - (r - 8) * 5;
    }
    if (n == 5) {                       /* Verstaerkung der Aufnahme      */
        if (v != 0xFF) {
            x = (uint8_t)(v * 3U / 20);     /* Eingang bleibt (wss_source) */
            wss_w(c, 0, (wss_r(c, 0) & 0xC0) | x);
            wss_w(c, 1, (wss_r(c, 1) & 0xC0) | x);
        }
        return (uint8_t)(((wss_r(c, 0) & 15) * 20U + 2) / 3);
    }
    return 0xFF;
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static uint8_t wss_source(struct wss *c, uint8_t n)
{
    wss_w(c, 0, (wss_r(c, 0) & 0x3F) | (n ? 0 : 0x80));
    wss_w(c, 1, (wss_r(c, 1) & 0x3F) | (n ? 0 : 0x80));
    return 1;
}

static void wss_setup(struct wss *c)
{
    uint8_t r, d = c->s.dma;

    hw_wr8(c->s.io, 0, (c->s.irq == 7 ? 0x08 : (c->s.irq - 7) << 3) |
                       (d == 0 ? 1 : d == 1 ? 2 : 3));
    wss_w(c, WSS_MCE | 9, 0x04);        /* ein DMA-Kanal, alles aus       */
    hw_wr8(c->s.io, 4, 9);
    wss_w(c, 10, 0);
    for (r = 2; r <= 5; r++)            /* FM und CD hoerbar, 0 dB        */
        wss_w(c, r, 0x08);
    wss_w(c, 6, 0);
    wss_w(c, 7, 0);
    wss_w(c, 13, 0);                    /* kein Mithoeren                 */
    wss_source(c, 0);
    hw_wr8(c->s.io, 6, 0);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
/* Kennung der Karte an io + 3 (04h); andere Karten haben nur den Wandler */
static uint8_t wss_board(struct wss *c) { return (hw_rd8(c->s.io, 3) & 0x3F) == 0x04; }

/* 1 = Wandler an io + 4. Erst lesen, dann I0/I1 schreiben und lesen */
static uint8_t wss_there(struct wss *c)
{
    uint8_t a, b, ok;
    if (hw_rd8(c->s.io, 4) == 0xFF && hw_rd8(c->s.io, 5) == 0xFF)
        return 0;
    if (hw_rd8(c->s.io, 4) & WSS_INIT)
        return 0;
    a = wss_r(c, 0);
    b = wss_r(c, 1);
    wss_w(c, 0, 0x8A);
    wss_w(c, 1, 0x45);
    ok = (wss_r(c, 0) & 0xCF) == 0x8A && (wss_r(c, 1) & 0xCF) == 0x45;
    wss_w(c, 0, a);
    wss_w(c, 1, b);
    if (ok)
        c->id = wss_r(c, 12);
    return ok;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
