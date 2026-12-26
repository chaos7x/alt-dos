/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WSS.SYS - Windows Sound System (Microsoft, 1992) und Karten mit dem
 * Wandler AD1848/CS4248/CS4231 (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=WSS.SYS [/A:530] [/I:7] [/D:1]
 *
 * Ohne Angabe sucht der Treiber an 530h, 604h, E80h, F40h: Basis + 3 muss
 * die Kennung 04h zeigen, dann wird der Wandler an Basis + 4 geprueft
 * (erst lesen). Mit /A: reicht der Wandler (Karten ohne Kennung). IRQ (7,
 * 10, 9, 11) und DMA (1, 3, 0) stellt der Treiber an der Karte ein.
 *
 * Der Wandler kann 8/16 Bit, mono/stereo mit 14 festen Raten von 5512 bis
 * 48000 Hz; dazwischen nimmt der Treiber die naechsthoehere, audlib.h
 * rechnet um. Er bleibt immer in Betriebsart 1 (AD1848), auch beim
 * CS4231: ein DMA-Kanal, Aufnahme mit den Registern der Wiedergabe.
 *
 * Registerwerte nach dem Datenblatt AD1848 und nach Linux
 * sound/isa/wss/wss_lib.c (GPL-2.0-or-later), Code eigen. 286-tauglich.
 */
#define AUD_NAME "WSS.SYS"
#define AUD_MAIN
#include "audlib.h"

#define CIDX    (base + 4)              /* Wandler: Register waehlen     */
#define CDAT    (base + 5)
#define CSTAT   (base + 6)
#define C_INIT  0x80                    /* Wandler noch nicht bereit     */
#define C_MCE   0x40                    /* Format aenderbar              */

static unsigned char i9;                /* Schnittstelle (I9)            */

static void cwait(void)
{
    unsigned n;
    for (n = 0; n < 60000u && (inp(CIDX) & C_INIT); n++)
        ;
}

static void cw(unsigned char reg, unsigned char v)
{
    cwait();
    outp(CIDX, reg);
    outp(CDAT, v);
}

static unsigned char cr(unsigned char reg)
{
    cwait();
    outp(CIDX, reg);
    return (unsigned char)inp(CDAT);
}

/* Raten aufsteigend mit den Taktbits von I8 (Bit 0 Quarz, 1-3 Teiler) */
static const unsigned rates[14] = {
    5512, 6615, 8000, 9600, 11025, 16000, 18900,
    22050, 27429, 32000, 33075, 37800, 44100u, 48000u
};
static const unsigned char rbits[14] = {
    0x01, 0x0F, 0x00, 0x0E, 0x03, 0x02, 0x05,
    0x07, 0x04, 0x06, 0x0D, 0x09, 0x0B, 0x0C
};

static unsigned rate_ix(unsigned r)
{
    unsigned i;
    for (i = 0; i < 13; i++)            /* bis 1,5 % darueber gilt als   */
        if (r <= rates[i] + (rates[i] >> 6))    /* dieselbe Rate         */
            break;
    return i;
}

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned v = rates[rate_ix(f->rate)];
    if (rec && f->rate - v + (v >> 6) <= (v >> 5))
        return 0;                       /* 5510 statt 5512: gilt         */
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    unsigned n = SEG >> (cur.ch - 1 + cur.b16);         /* Rahmen        */
    unsigned char f = (unsigned char)(rbits[rate_ix(cur.rate)] |
                      (cur.ch == 2 ? 0x10 : 0) | (cur.b16 ? 0x40 : 0));

    dma_start(adma);
    cli();
    cwait();
    outp(CIDX, C_MCE | 8);              /* Format nur mit MCE            */
    outp(CDAT, f);
    cwait();
    outp(CIDX, 8);                      /* MCE aus, Wandler stellt um    */
    cwait();
    n--;
    cw(15, (unsigned char)n);
    cw(14, (unsigned char)(n >> 8));
    outp(CSTAT, 0);                     /* alten Interrupt loeschen      */
    cw(10, 0x02);                       /* Interruptleitung an           */
    if (recording) {
        cw(0, (unsigned char)(cr(0) | 0x80));   /* Mikrofon              */
        cw(1, (unsigned char)(cr(1) | 0x80));
    }
    i9 = (unsigned char)(0x04 | (recording ? 0x02 : 0x01));
    cw(9, i9);
    sti();
}

static void hw_stop(void)
{
    cw(9, 0x04);
    dma_stop();
    cw(10, 0);
    outp(CSTAT, 0);
}

/* Der Interrupt trifft auch mitten in hw_mixer (dort CLI) nie auf ein
   halb gewaehltes Register: der Status hat einen eigenen Port */
static int hw_ack(void)
{
    if (!(inp(CSTAT) & 1))
        return 0;
    outp(CSTAT, 0);
    return 1;
}

/* Wandler (I6/I7): 1,5 dB je Stufe abwaerts; AUX 1 und 2 (I2-I5): FM und
   CD, je nach Karte an dem einen oder dem anderen Eingang. Einen eigenen
   Gesamtregler hat der AD1848 nicht. */
static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x, r;
    if (v != 0xFFFF && v > 100)
        v = 100;
    if (ch == AUDMIX_MASTER || ch == AUDMIX_WAVE) {
        if (v != 0xFFFF) {
            x = (unsigned char)(v ? (100 - v) / 3 : 0x80);
            cw(6, x);
            cw(7, x);
        }
        x = cr(6);
        *res = (x & 0x80) ? 0 : 100 - (x & 0x3F) * 3;
        if (*res > 100)                 /* unter -49 dB                  */
            *res = 1;
        return 0;
    }
    if (ch == AUDMIX_FM || ch == AUDMIX_CD) {
        if (v != 0xFFFF) {              /* 8 = 0 dB                      */
            x = (unsigned char)(v ? 8 + (100 - v) / 5 : 0x80);
            for (r = 2; r <= 5; r++)
                cw(r, x);
        }
        x = cr(2);
        r = (unsigned char)(x & 0x1F);
        *res = (x & 0x80) ? 0 : r <= 8 ? 100 : 100 - (r - 8) * 5;
        return 0;
    }
    if (ch == AUDMIX_MIC) {             /* Verstaerkung der Aufnahme     */
        if (v != 0xFFFF) {
            x = (unsigned char)(0x80 | (v * 3 / 20));
            cw(0, x);
            cw(1, x);
        }
        *res = ((cr(0) & 15) * 20 + 2) / 3;
        return 0;
    }
    return -1;
}

static void hw_setup(void)
{
    static const unsigned char ibit[4] = { 0x08, 0x10, 0x18, 0x20 };
    static const unsigned char dbit[4] = { 1, 2, 0, 3 };
    unsigned char r;

    outp(base, (unsigned char)(ibit[irq == 7 ? 0 : irq - 8] | dbit[adma]));
    cwait();
    outp(CIDX, C_MCE | 9);
    outp(CDAT, 0x04);                   /* ein DMA-Kanal, alles aus      */
    outp(CIDX, 9);
    cw(10, 0);
    for (r = 2; r <= 5; r++)            /* FM und CD hoerbar, 0 dB       */
        cw(r, 0x08);
    cw(6, 0);
    cw(7, 0);
    cw(13, 0);                          /* kein Mithoeren                */
    outp(CSTAT, 0);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Wandler an base + 4? Erst lesen, dann I0/I1 schreiben und lesen */
static int codec(void)
{
    unsigned char a, b, ok;
    if (inp(CIDX) == 0xFF && inp(CDAT) == 0xFF)
        return 0;
    if (inp(CIDX) & C_INIT)
        return 0;
    a = cr(0);
    b = cr(1);
    cw(0, 0x8A);
    cw(1, 0x45);
    ok = (unsigned char)((cr(0) & 0xCF) == 0x8A && (cr(1) & 0xCF) == 0x45);
    cw(0, a);
    cw(1, b);
    return ok;
}

static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ports[4] = { 0x530, 0x604, 0xE80, 0xF40 };
    static const unsigned char irqs[] = { 7, 10, 9, 11, 0 };
    static const unsigned char dmas[] = { 2, 4, 1, 0 };
    const char __far *a;
    unsigned i;
    unsigned char id;

    if ((a = arg(r->args, 'A')) != 0) {
        base = hexval(a);
        if (!codec())
            base = 0;
    } else {
        for (i = 0; i < 4; i++) {
            base = ports[i];
            if ((inp(base + 3) & 0x3F) == 0x04 && codec())
                break;
        }
        if (i == 4)
            base = 0;
    }
    if (!base) {
        dputs("WSS.SYS: kein Windows Sound System gefunden\n");
        return -1;
    }
    if (claim(RES_IO, base, 8) || aud_res(r, irqs, dmas))
        return -1;
    id = (unsigned char)(cr(12) & 0x8F);        /* Bit 7: CS4248/CS4231  */
    scat(scat(name, "Windows Sound System, "), (id & 0x80) ? "CS4231/CS4248" : "AD1848");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
