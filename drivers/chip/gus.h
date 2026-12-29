/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Gravis Ultrasound, Ultrasound MAX und ACE (GF1), fuer 6.x
 * und 7.x. Aufruf: isasnd.h, Regeln: hw.h.
 *
 * Die Karte spielt nur aus ihrem eigenen Speicher (256 KB bis 1 MB): der Ring
 * liegt dort noch einmal, die Huelle schickt jeden vollen Abschnitt mit gus_up
 * hinueber (auch ueber einen, der laeuft: sie stehen an). Zwei Stimmen laufen
 * im Kreis ueber den ganzen Ring. Stereo liegt darin verschachtelt (links,
 * rechts, ...): bei 44100 Hz macht eine Stimme genau zwei Schritte je
 * Ausgabewert und trifft so nur ihre Seite. Stereo spielt die Karte deshalb
 * immer mit 44100 Hz, Mono mit jeder Rate bis dahin (beide Stimmen spielen
 * dasselbe). Eine dritte, stumme Stimme laeuft im Takt eines Viertelabschnitts
 * und meldet sich je Durchlauf mit einem Interrupt; dabei wird die Stelle der
 * ersten Stimme gelesen (kein Auseinanderlaufen moeglich).
 *
 * div: Wiedergabe gerundet (rate << 10) / 44100, Aufnahme gerundet
 *   GUS_RCLOCK / rate. Aufnahme: 8 Bit, mono/stereo.
 * Interrupt: gus_irq wiederholen, bis es 0 liefert (hoechstens 20-mal); Bit 0:
 *   ein Abschnitt ist fertig, Bit 1: MIDI-Eingang, erst gus_mr leeren.
 * MIDI: die eigene Schnittstelle der Karte (6850), gus_mr, gus_mw. FM hat sie
 *   nicht: an 388h antwortet sie nur mit den Zeitgebern der AdLib-Nachbildung.
 *
 * Register und Ablauf nach Linux sound/isa/gus (Jaroslav Kysela,
 * GPL-2.0-or-later), Code eigen.
 */
#ifndef GUS_H
#define GUS_H
#include "isasnd.h"

#define GUS_RCLOCK  617400UL
#define GUS_TICK    2                   /* stumme Stimme fuer den Takt    */

/* ab io */
#define GU_IRQST    0x006               /* Ursache des Interrupts         */
#define GU_LATCH    0x00B               /* IRQ/DMA (Bit 6 von io)         */
#define GU_MIDIC    0x100               /* MIDI: Steuerung/Status         */
#define GU_MIDID    0x101
#define GU_VOICE    0x102               /* Stimme waehlen                 */
#define GU_REG      0x103               /* Register waehlen               */
#define GU_DLO      0x104               /* Daten 16 Bit                   */
#define GU_DHI      0x105               /* Daten 8 Bit                    */
#define GU_DRAM     0x107
#define GU_REV      0x506               /* Ausfuehrung                    */

struct gus {
    struct isnd s;                      /* irq 3, 5, 7, 9, 11, 12, 15; dma 1, 3 */
    uint16_t kb;                        /* gus_there: Speicher            */
    uint8_t  rev;                       /* 5-9: ICS2101, 10, 11: MAX      */
    /* intern */
    uint8_t  vol, on;
    uint8_t  mix;                       /* io: Eingaenge, Ausgang         */
    uint8_t  last;                      /* zuletzt gemeldeter Abschnitt   */
    uint8_t  rseg;
    volatile uint8_t q[16], qr, qw, busy;       /* noch in die Karte      */
};

/* Immer mit gesperrten Interrupts: Stimm- und Registerwahl teilt sich der
   Interrupt */
static void gus_w8(struct gus *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->s.io, GU_REG, reg);
    hw_wr8(c->s.io, GU_DHI, v);
}

static void gus_w16(struct gus *c, uint8_t reg, uint16_t v)
{
    hw_wr8(c->s.io, GU_REG, reg);
    hw_wr16(c->s.io, GU_DLO, v);
}

static uint8_t gus_r8(struct gus *c, uint8_t reg)
{
    hw_wr8(c->s.io, GU_REG, reg);
    return hw_rd8(c->s.io, GU_DHI);
}

static uint16_t gus_r16(struct gus *c, uint8_t reg)
{
    hw_wr8(c->s.io, GU_REG, reg);
    return hw_rd16(c->s.io, GU_DLO);
}

static void gus_voice(struct gus *c, uint8_t v) { hw_wr8(c->s.io, GU_VOICE, v); }

static void gus_gap(struct gus *c)      /* ein paar Zyklen des GF1        */
{
    uint8_t k;
    for (k = 0; k < 8; k++)
        hw_rd8(c->s.io, GU_DRAM);
}

static void gus_pause(void)             /* mindestens 160 us              */
{
    uint16_t k;
    for (k = 0; k < 400; k++)
        hw_rd8(0x61, 0);
}

/* Register, die der GF1 selbst aendert, zweimal schreiben (Handbuch) */
static void gus_w8s(struct gus *c, uint8_t reg, uint8_t v)
{
    gus_w8(c, reg, v);
    gus_gap(c);
    gus_w8(c, reg, v);
}

static void gus_addr(struct gus *c, uint8_t reg, uint16_t a)    /* a in Werten */
{
    gus_w16(c, reg, a >> 7);
    gus_w16(c, reg + 1, (uint16_t)(a << 9));
}

static void gus_off(struct gus *c, uint8_t v)
{
    gus_voice(c, v);
    gus_w8s(c, 0x00, 0x03);
    gus_w8s(c, 0x0D, 0x03);
    gus_w16(c, 0x09, 0);
    gus_gap(c);
    gus_w16(c, 0x09, 0);
}

/* 0-100 -> 4 Bit Exponent, 8 Bit Mantisse */
static uint16_t gus_level(struct gus *c)
{
    uint16_t a = c->vol * 655U, e = 15;
    if (!a)
        return 0;
    for (; !(a & 0x8000U); a <<= 1)
        e--;
    return (uint16_t)(e << 12) | ((a >> 3) & 0x0FF0);
}

static void gus_setvol(struct gus *c)
{
    uint16_t l = gus_level(c);
    uint8_t v;
    for (v = 0; v < 2; v++) {
        gus_voice(c, v);
        gus_w16(c, 0x09, l);
        gus_gap(c);
        gus_w16(c, 0x09, l);
    }
}

/* --- Uebertragung: ein Abschnitt, ohne Auto-Init --------------------------- */

static void gus_dma(struct gus *c, uint8_t k)
{
    isadma_go(c->s.dma, c->s.phys + (uint16_t)(k * (c->s.seg + 1)), c->s.seg,
              c->s.rec ? IDMA_REC1 : IDMA_PLAY1);
}

static void gus_upnext(struct gus *c)
{
    uint8_t k;
    if (c->busy || c->qr == c->qw)
        return;
    k = c->q[c->qr];
    c->qr = (c->qr + 1) & 15;
    c->busy = 1;
    gus_w8(c, 0x41, 0);
    gus_r8(c, 0x41);
    gus_dma(c, k);
    gus_w16(c, 0x42, (uint16_t)(k * (c->s.seg + 1)) >> 4);
    gus_w8(c, 0x41, 0x21 | (c->s.b16 ? 0x40 : 0x80));   /* 8 Bit: Vorzeichen */
}

static void gus_up(struct gus *c, uint8_t k)
{
    if (((c->qw + 1) & 15) != c->qr) {
        c->q[c->qw] = k;
        c->qw = (c->qw + 1) & 15;
    }
    gus_upnext(c);
}

/* abbrechen: Aufnahme und Wiedergabe teilen sich den DMA-Kanal, ein halber
   Abschnitt liesse busy stehen */
static void gus_upkill(struct gus *c)
{
    gus_w8(c, 0x41, 0);
    gus_r8(c, 0x41);
    isadma_stop(c->s.dma);
    c->qr = c->qw = c->busy = 0;
}

static void gus_recnext(struct gus *c)
{
    gus_w8(c, 0x49, 0);
    gus_r8(c, 0x49);
    gus_dma(c, c->rseg);
    gus_w8(c, 0x49, 0xA1 | (c->s.ch == 2 ? 2 : 0));
}

/* --- Ablauf --------------------------------------------------------------- */

/* Wiedergabe: die ersten Abschnitte sind mit gus_up schon unterwegs */
static void gus_start(struct gus *c)
{
    uint16_t len, step, q, o;
    uint8_t v, k, m;

    c->on = 1;
    if (c->s.rec) {
        gus_upkill(c);
        hw_wr8(c->s.io, 0, (c->mix & ~1) | 4);          /* Eingaenge an   */
        gus_w8(c, 0x48, (uint8_t)(c->s.div - 2));
        c->rseg = 0;
        gus_recnext(c);
        return;
    }
    len = c->s.len;
    if (c->s.b16)
        len >>= 1;
    len++;
    /* Schritt in 1/1024 je Ausgabewert (14 Stimmen: 44100 Hz) */
    step = c->s.ch == 2 ? 0x800 : c->s.div & ~1;
    m = 0x08 | (c->s.b16 ? 4 : 0);      /* im Kreis                       */
    c->last = 0;
    for (v = 0; v < 3; v++) {
        gus_off(c, v);
        q = len;
        if (v == GUS_TICK)
            for (k = c->s.nseg; k; k >>= 1)     /* / (nseg * 4)           */
                q >>= k == 1 ? 2 : 1;
        o = v == 1 && c->s.ch == 2;     /* rechts: ein Wert weiter        */
        gus_w16(c, 0x01, step);
        gus_w8(c, 0x0C, v ? 15 : 0);
        gus_addr(c, 0x02, o);
        gus_addr(c, 0x04, o + q);
        gus_addr(c, 0x0A, o);
    }
    gus_setvol(c);
    for (k = 0; k < 2; k++) {
        for (v = 0; v < 3; v++) {
            gus_voice(c, v);
            gus_w8(c, 0x00, v == GUS_TICK ? m | 0x20 : m);
        }
        gus_gap(c);
    }
}

static void gus_stop(struct gus *c)
{
    uint8_t v;
    c->on = 0;
    if (c->s.rec) {
        gus_w8(c, 0x49, 0);
        gus_r8(c, 0x49);
        hw_wr8(c->s.io, 0, c->mix);
        isadma_stop(c->s.dma);
        return;
    }
    gus_upkill(c);
    for (v = 0; v < 3; v++)
        gus_off(c, v);
}

/* Stelle der ersten Stimme im Ring (Byte) */
static uint16_t gus_pos(struct gus *c)
{
    uint16_t hi, lo;
    if (c->s.rec)
        return (uint16_t)(c->rseg * (c->s.seg + 1));
    gus_voice(c, 0);
    do {
        hi = gus_r16(c, 0x8A) & 0x1FFF;
        lo = gus_r16(c, 0x8B);
    } while (hi != (gus_r16(c, 0x8A) & 0x1FFF));
    return (uint16_t)((uint16_t)(hi << 7 | lo >> 9) << c->s.b16);
}

static uint8_t gus_irq(struct gus *c)
{
    uint8_t s = hw_rd8(c->s.io, GU_IRQST) & 0xE2, r, k;
    uint16_t p;

    if (!s)
        return 0;
    r = 0x80 | (s & 2);
    if (s & 0x80) {
        if (gus_r8(c, 0x41) & 0x40) {   /* Abschnitt ist in der Karte     */
            c->busy = 0;
            gus_upnext(c);
        }
        if (gus_r8(c, 0x49) & 0x40 && c->on && c->s.rec) {
            c->rseg = (c->rseg + 1) & (c->s.nseg - 1);
            gus_recnext(c);
            r |= 1;
        }
    }
    if (s & 0x60) {
        gus_r8(c, 0x8F);                /* quittiert eine Stimme          */
        if (c->on && !c->s.rec) {
            p = gus_pos(c);
            for (k = 0; p > c->s.seg && k < c->s.nseg - 1; k++)
                p -= c->s.seg + 1;
            if (k != c->last) {
                c->last = (c->last + 1) & (c->s.nseg - 1);
                r |= 1;
            }
        }
    }
    return r;
}

/* Der GF1 hat keinen Mixer: Lautstaerke der Stimmen */
static uint8_t gus_mixer(struct gus *c, uint8_t n, uint8_t v)
{
    if (n > 1)
        return 0xFF;
    if (v != 0xFF) {
        c->vol = v;
        if (c->on && !c->s.rec)
            gus_setvol(c);
    }
    return c->vol;
}

/* --- MIDI (6850) ---------------------------------------------------------- */

static uint8_t gus_mr(struct gus *c, uint8_t HWPTR v)
{
    if (!(hw_rd8(c->s.io, GU_MIDIC) & 1))
        return 0;
    *v = hw_rd8(c->s.io, GU_MIDID);
    return 1;
}

static uint8_t gus_mw(struct gus *c, uint8_t v)
{
    if (!(hw_rd8(c->s.io, GU_MIDIC) & 2))
        return 0;
    hw_wr8(c->s.io, GU_MIDID, v);
    return 1;
}

static void gus_mctl(struct gus *c, uint8_t on)         /* Interrupt beim Empfang */
{
    hw_wr8(c->s.io, GU_MIDIC, 0);       /* erst aus dem Ruecksetzen heraus */
    if (on)
        hw_wr8(c->s.io, GU_MIDIC, 0x80);
}

/* --- Einrichten ----------------------------------------------------------- */

/* Regler der ICS2101 (Ausfuehrung 3.5/3.7) */
static void gus_ics(struct gus *c, uint8_t dev, uint8_t v)
{
    uint8_t k;
    for (k = 0; k < 4; k++) {
        hw_wr8(c->s.io, GU_REV, (uint8_t)(dev << 3 | k));
        hw_wr8(c->s.io, 0x106, k >= 2 ? v : k + 1);
    }
}

/* danach gus_mctl. Dauert ein paar Millisekunden */
static void gus_setup(struct gus *c)
{
    static const uint8_t ibit[16] = {
        0, 0, 0, 3, 0, 2, 0, 4, 0, 1, 0, 5, 6, 0, 0, 7
    };
    uint8_t d = (c->s.dma == 1 ? 1 : 2) | 0x40, i;
    uint16_t k;

    c->on = 0;
    c->mix = 0x01;                      /* Eingaenge aus, Ausgang an      */
    hw_wr8(c->s.io, 0x0F, 5);
    hw_wr8(c->s.io, 0, c->mix);
    hw_wr8(c->s.io, GU_LATCH, 0);
    hw_wr8(c->s.io, 0x0F, 0);
    for (i = 0; i < 2; i++) {           /* zweimal, wie im Handbuch       */
        gus_pause();
        hw_wr8(c->s.io, 0, c->mix);
        hw_wr8(c->s.io, GU_LATCH, d);
        hw_wr8(c->s.io, 0, c->mix | 0x40);
        hw_wr8(c->s.io, GU_LATCH, ibit[c->s.irq] | 0x40);
    }
    gus_gap(c);
    c->mix |= 0x08;                     /* IRQ- und DMA-Leitungen an      */
    hw_wr8(c->s.io, 0, c->mix);
    gus_voice(c, 0);

    gus_w8(c, 0x4C, 0);                 /* GF1 zuruecksetzen              */
    gus_pause();
    gus_w8(c, 0x4C, 1);
    gus_pause();
    hw_wr8(c->s.io, GU_MIDIC, 3);
    hw_rd8(c->s.io, GU_IRQST);
    gus_w8(c, 0x41, 0);
    gus_w8(c, 0x45, 0);
    gus_w8(c, 0x49, 0);
    gus_w8(c, 0x0E, 0xC0 | (14 - 1));   /* 14 Stimmen: 44100 Hz           */
    for (i = 0; i < 32; i++)
        gus_off(c, i);
    gus_r8(c, 0x41);
    gus_r8(c, 0x49);
    hw_rd8(c->s.io, GU_IRQST);
    for (i = 0; i < 40 && (gus_r8(c, 0x8F) & 0xC0) != 0xC0; i++)
        ;
    gus_pause();
    gus_w8(c, 0x4C, 7);                 /* Interrupts und Wandler an      */
    gus_pause();
    c->qr = c->qw = c->busy = 0;
    if (c->rev >= 5 && c->rev <= 9)
        for (i = 0; i < 6; i++)         /* Mikrofon 0, Leitung, CD, GF1, -, gesamt */
            gus_ics(c, i, i ? 127 : 0);
    if (c->rev == 10 || c->rev == 11) { /* MAX: der GF1 geht durch den    */
        hw_wr8(c->s.io, 0x106, 0x40 | ((c->s.io >> 4) & 15));
        for (k = 0; k < 60000U && hw_rd8(c->s.io, 0x10C) & 0x80; k++)
            ;                           /* Mischer des CS4231             */
        for (i = 2; i <= 5; i++) {      /* AUX 1 = GF1, AUX 2 = CD: 0 dB  */
            hw_wr8(c->s.io, 0x10C, i);
            hw_wr8(c->s.io, 0x10D, 0x08);
        }
    }
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static void gus_bank(struct gus *c, uint8_t n)  /* zu 256 KB              */
{
    gus_w16(c, 0x43, 0);
    gus_w8(c, 0x44, (uint8_t)(n << 2));
}

/* 1 = da, kb steht fest. Erst lesen: Interruptursache (2x6h), Stimme und Register
   (3x2h, 3x3h) antworten nur bei der Ultrasound alle drei (die Sound Blaster hat
   bei 2x6h nur einen Schreibport, eine NE2000 an 340h dort nichts). Dann das
   Reset-Register und der Speicher */
static uint8_t gus_there(struct gus *c)
{
    uint8_t n;
    if (hw_rd8(c->s.io, GU_IRQST) == 0xFF || hw_rd8(c->s.io, GU_VOICE) == 0xFF ||
        hw_rd8(c->s.io, GU_REG) == 0xFF)
        return 0;
    gus_w8(c, 0x4C, 0);
    gus_pause();
    if (gus_r8(c, 0x4C) & 7)
        return 0;
    gus_w8(c, 0x4C, 1);
    gus_pause();
    if ((gus_r8(c, 0x4C) & 7) != 1)
        return 0;
    for (n = 4; n--; ) {
        gus_bank(c, n);
        hw_wr8(c->s.io, GU_DRAM, 0xA9 + n);
    }
    for (n = 0; n < 4; n++) {
        gus_bank(c, n);
        if (hw_rd8(c->s.io, GU_DRAM) != 0xA9 + n)
            break;
    }
    c->kb = n << 8;
    c->rev = hw_rd8(c->s.io, GU_REV);
    c->vol = 100;
    return n != 0;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
