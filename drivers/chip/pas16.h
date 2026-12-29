/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Media Vision Pro Audio Spectrum 16 und Plus, fuer 6.x
 * und 7.x. Aufruf: isasnd.h, Regeln: hw.h.
 *
 * Die Karte ueberdeckt den Bereich 388h-38Bh in Schritten von 400h (FM bei
 * 388h, Mixer 78Bh/B88h, Zaehler 1388h ...) und muss erst ueber 9A01h
 * eingeschaltet werden. Ihre Sound-Blaster-Nachbildung bleibt aus.
 *
 * Wandler: PAS16 8/16 Bit, PAS Plus 8 Bit, mono/stereo bis 44100 Hz. Den Takt
 * teilt ein Zaehler wie der im PC (1,193 MHz), bei Stereo doppelt so schnell:
 * die Raten sind dort grob gestuft (42614 oder 45892 statt 44100 Hz).
 *
 * Register und Ablauf nach Linux sound/oss/pas2_card.c, pas2_pcm.c und
 * pas2_mixer.c (Hannu Savolainen, GPL-2.0-only) nachgelesen, Code eigen.
 */
#ifndef PAS16_H
#define PAS16_H
#include "isasnd.h"

#define P_IO      0x0388
#define P_MIXER   0x078B                /* MVA508: Register | 80h, Wert   */
#define P_ISTAT   0x0B89                /* Interrupt: Ursache, loeschen   */
#define P_FILTER  0x0B8A                /* Filter, Stumm, Tore der Zaehler */
#define P_IMASK   0x0B8B                /* Interrupt: Maske; Kennung      */
#define P_PCM     0x0F8A                /* Wandler                        */
#define P_CNT0    0x1388                /* Zaehler 0: Rate                */
#define P_CNT1    0x1389                /* Zaehler 1: Laenge (Bytes)      */
#define P_CNTC    0x138B                /* Zaehler: Betriebsart           */
#define P_SYS2    0x8389                /* Bit 2: 16 Bit                  */
#define P_IODMA   0xF389
#define P_IOIRQ   0xF38A
#define P_COMPAT  0xF788                /* Bit 0 MPU-401, Bit 1 SB        */
#define P_CBASE   0xF789                /* deren Adressen                 */
#define P_ACTIVE  0x9A01                /* Karte waehlen, Adresse         */
#define P_PCMIRQ  0x08

struct pas {
    struct isnd s;                      /* irq 2-7, 9-12, 14, 15; dma 0-3, 5-7 */
    uint8_t  is16;                      /* PAS16 (16 Bit, MVA508)         */
    uint8_t  midi;                      /* MPU-401 der Karte an 330h      */
    uint8_t  vol[6];                    /* Mixer: nur schreibbar          */
};

#define pas_w(p, v)     hw_wr8(p, 0, v)
#define pas_r(p)        hw_rd8(p, 0)

static uint32_t pas_clock(uint8_t ch) { return ch == 2 ? 596590UL : 1193180UL; }

static void pas_start(struct pas *c)
{
    /* Filter ueber der halben Rate (Grenzfrequenz in Hz -> Bits 0-4) */
    static const uint16_t lim[6] = { 35794U, 31818, 23862, 17896, 11930, 5964 };
    static const uint8_t fbit[6] = { 0x01, 0x02, 0x09, 0x11, 0x19, 0x04 };
    uint16_t n = c->s.dma >= 4 ? (c->s.seg + 1) >> 1 : c->s.seg + 1;
    uint8_t p, i, f = 0x20;             /* Bit 5: nicht stumm             */

    for (i = 0; i < 6 && c->s.rate < lim[i]; i++)
        ;
    if (i < 6)
        f |= fbit[i];
    p = 0x89 | (c->s.rec ? 0 : 0x10) | (c->s.ch == 1 ? 0x20 : 0);
    pas_w(P_PCM, p);                    /* Wandler aus, DMA erlaubt       */
    pas_w(P_FILTER, f);                 /* Zaehler stehen                 */
    if (c->is16)
        pas_w(P_SYS2, (pas_r(P_SYS2) & ~0x0C) | (c->s.b16 ? 4 : 0));
    isadma_go(c->s.dma, c->s.phys, c->s.len, c->s.rec ? IDMA_REC : IDMA_PLAY);
    pas_w(P_CNTC, 0x34);                /* Zaehler 0: Rate                */
    pas_w(P_CNT0, (uint8_t)c->s.div);
    pas_w(P_CNT0, (uint8_t)(c->s.div >> 8));
    pas_w(P_CNTC, 0x74);                /* Zaehler 1: ein Abschnitt       */
    pas_w(P_CNT1, (uint8_t)n);
    pas_w(P_CNT1, (uint8_t)(n >> 8));
    pas_w(P_ISTAT, pas_r(P_ISTAT));
    pas_w(P_IMASK, P_PCMIRQ);
    pas_w(P_FILTER, f | 0xC0);
    pas_w(P_PCM, p | 0x40);
}

static void pas_stop(struct pas *c)
{
    pas_w(P_PCM, pas_r(P_PCM) & ~0x40);
    pas_w(P_FILTER, pas_r(P_FILTER) & ~0xC0);
    pas_w(P_IMASK, 0);
    pas_w(P_ISTAT, pas_r(P_ISTAT));
    isadma_stop(c->s.dma);
}

static uint8_t pas_irq(struct pas *c)
{
    uint8_t s = pas_r(P_ISTAT);
    (void)c;
    pas_w(P_ISTAT, s);
    return s & P_PCMIRQ;
}

/* Mixer MVA508. Der der PAS Plus haengt an einer seriellen Leitung (B88h) und
   behaelt, was die Karte bzw. MVSOUND.SYS eingestellt hat */
static void pas_mv(uint8_t reg, uint8_t v)
{
    pas_w(P_MIXER, 0x80 | reg);
    pas_w(P_MIXER, v);
}

static void pas_mv2(uint8_t reg, uint8_t v)
{
    pas_mv(0x20 | reg, v);              /* links                          */
    pas_mv(0x40 | reg, v);              /* rechts                         */
}

static void pas_set(struct pas *c, uint8_t n)
{
    static const uint8_t reg[6] = { 0x01, 0x15, 0x10, 0x13, 0x12, 0x14 };
    /* Mikrofon: Bit 5 = Aufnahme */
    pas_mv2(reg[n], n ? isnd_to(c->vol[n], 31) | (n == 5 ? 0x20 : 0) :
                    isnd_to(c->vol[n], 63));
}

static uint8_t pas_mixer(struct pas *c, uint8_t n, uint8_t v)
{
    if (!c->is16)
        return 0xFF;
    if (v != 0xFF) {
        c->vol[n] = v;
        pas_set(c, n);
    }
    return c->vol[n];
}

static void pas_setup(struct pas *c)
{
    static const uint8_t ibit[16] = {
        0, 0, 1, 2, 3, 4, 5, 6, 0, 1, 7, 8, 9, 0, 10, 11
    };
    static const uint8_t dbit[8] = { 4, 1, 2, 3, 0, 5, 6, 7 };
    uint8_t i;

    pas_w(P_ACTIVE, 0xBC);              /* erste Karte ...                */
    pas_w(P_ACTIVE, P_IO >> 2);         /* ... an 388h                    */
    pas_w(P_IMASK, 0);
    pas_w(P_FILTER, 0x21);
    pas_w(P_PCM, 0x99);
    pas_w(P_ISTAT, pas_r(P_ISTAT));
    pas_w(P_IODMA, dbit[c->s.dma]);
    pas_w(P_IOIRQ, (pas_r(P_IOIRQ) & 0xF0) | ibit[c->s.irq]);
    pas_w(P_CBASE, 0x32);               /* MPU-401 an 330h                */
    pas_w(P_COMPAT, c->midi);
    if (c->is16) {
        pas_mv(5, 5);                   /* Klangregelung neutral, Loudness */
        pas_mv(3, 6);
        pas_mv(4, 6);
        pas_mv2(2, 15);                 /* Aufnahmepegel                  */
        for (i = 0; i < 6; i++)
            pas_set(c, i);
    }
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
/* Karte da? 9A01h liegt fuer Karten mit 10-Bit-Adressen auf dem Joystick (201h,
   Schreiben loest dort nur die Messung aus). An 388h koennte stattdessen eine
   AdLib antworten (B8Ah = 38Ah gespiegelt): der Filter muss lesbar sein, die
   Kennung in B8Bh nicht aenderbar */
static uint8_t pas_there(struct pas *c)
{
    uint8_t id, x, f, i;

    pas_w(P_ACTIVE, 0xBC);
    pas_w(P_ACTIVE, P_IO >> 2);
    id = pas_r(P_IMASK);
    if (id == 0xFF)
        return 0;
    f = pas_r(P_FILTER);
    pas_w(P_FILTER, 0x02);
    x = pas_r(P_FILTER);
    pas_w(P_FILTER, 0x11);
    x = x == 0x02 && pas_r(P_FILTER) == 0x11;
    pas_w(P_FILTER, f);
    if (!x)
        return 0;
    pas_w(P_IMASK, id ^ 0xE0);
    x = pas_r(P_IMASK);
    pas_w(P_IMASK, id);
    if (x != id || !pas_r(0xFF88) || pas_r(0xFF88) == 0xFF)
        return 0;
    c->s.io = P_IO;
    c->is16 = (pas_r(0xEF8B) & 8) != 0;
    c->midi = 0;
    c->vol[0] = 80;
    for (i = 1; i < 6; i++)
        c->vol[i] = 75;
    return 1;
}

/* MPU-401 der Karte, wenn an 330h sonst niemand sitzt */
static void pas_midi(struct pas *c)
{
    pas_w(P_COMPAT, 0);
    c->midi = c->is16 && hw_rd8(0x331, 0) == 0xFF;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
