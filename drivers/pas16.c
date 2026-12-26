/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PAS16.SYS - Media Vision Pro Audio Spectrum 16 und Plus (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=PAS16.SYS [/I:7] [/D:1]
 *
 * Die Karte ueberdeckt den Bereich 388h-38Bh in Schritten von 400h (FM
 * bei 388h, Mixer 78Bh/B88h, Zaehler 1388h ...) und muss erst ueber 9A01h
 * eingeschaltet werden. IRQ (7, 5, 10, 11, 12, 15, 9) und DMA (1, 3, 5-7,
 * 0) stellt der Treiber ein; die Sound-Blaster-Nachbildung der Karte
 * schaltet er ab.
 *
 * Wandler: PAS16 8/16 Bit, PAS Plus 8 Bit, mono/stereo bis 44100 Hz. Den
 * Takt teilt ein Zaehler wie der im PC (1,193 MHz): bei Stereo laeuft er
 * doppelt so schnell, die Raten sind dort grob gestuft (42614 oder 45892
 * statt 44100 Hz) - audlib.h rechnet auf die wirkliche Rate um. Aufnahme
 * nur mit Raten, die die Karte auf 1,5 % trifft.
 *
 * Register und Ablauf nach Linux sound/oss/pas2_card.c, pas2_pcm.c und
 * pas2_mixer.c (Hannu Savolainen, GPL-2.0-only) nachgelesen, Code eigen.
 * 286-tauglich.
 */
#define AUD_NAME "PAS16.SYS"
#define AUD_MAIN
#include "audlib.h"

#define P_MIXER   0x078B                /* MVA508: Register | 80h, Wert  */
#define P_ISTAT   0x0B89                /* Interrupt: Ursache, loeschen  */
#define P_FILTER  0x0B8A                /* Filter, Stumm, Tore der Zaehler */
#define P_IMASK   0x0B8B                /* Interrupt: Maske; Kennung     */
#define P_PCM     0x0F8A                /* Wandler                       */
#define P_CNT0    0x1388                /* Zaehler 0: Rate               */
#define P_CNT1    0x1389                /* Zaehler 1: Laenge (Bytes)     */
#define P_CNTC    0x138B                /* Zaehler: Betriebsart          */
#define P_SYS2    0x8389                /* Bit 2: 16 Bit                 */
#define P_IODMA   0xF389
#define P_IOIRQ   0xF38A
#define P_COMPAT  0xF788                /* Bit 0 MPU-401, Bit 1 SB       */
#define P_CBASE   0xF789                /* deren Adressen                */
#define P_ACTIVE  0x9A01                /* Karte waehlen, Adresse        */

#define PCM_IRQ   0x08

static unsigned char is16;              /* PAS16 (16 Bit, MVA508)        */
static unsigned char use_midi;          /* MPU-401 der Karte einschalten */
static unsigned char vol[6];            /* Mixer: nur schreibbar         */

/* Teiler fuer Rate f (Stereo: doppelter Takt) */
static unsigned divisor(const struct afmt *f)
{
    unsigned long clk = f->ch == 2 ? 596590UL : 1193180UL;
    return div32(clk + (f->rate >> 1), f->rate);
}

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned v, d;
    if (!is16)
        f->b16 = 0;
    if (f->rate > 44100u)
        f->rate = 44100u;
    d = divisor(f);
    v = div32((f->ch == 2 ? 596590UL : 1193180UL) + (d >> 1), d);
    if (rec) {                          /* nah genug? dann gilt f        */
        d = v > f->rate ? v - f->rate : f->rate - v;
        return d > (v >> 6);
    }
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    /* Filter ueber der halben Rate (Grenzfrequenz in Hz -> Bits 0-4) */
    static const unsigned lim[6] = { 35794u, 31818, 23862, 17896, 11930, 5964 };
    static const unsigned char fbit[6] = { 0x01, 0x02, 0x09, 0x11, 0x19, 0x04 };
    unsigned d = divisor(&cur), n = adma >= 4 ? SEG / 2 : SEG, i;
    unsigned char p, f = 0x20;          /* Bit 5: nicht stumm            */

    for (i = 0; i < 6 && cur.rate < lim[i]; i++)
        ;
    if (i < 6)
        f |= fbit[i];
    p = (unsigned char)(0x89 | (recording ? 0 : 0x10) | (cur.ch == 1 ? 0x20 : 0));
    cli();
    outp(P_PCM, p);                     /* Wandler aus, DMA erlaubt      */
    outp(P_FILTER, f);                  /* Zaehler stehen                */
    if (is16)
        outp(P_SYS2, (unsigned char)((inp(P_SYS2) & ~0x0C) | (cur.b16 ? 4 : 0)));
    dma_start(adma);
    outp(P_CNTC, 0x34);                 /* Zaehler 0: Rate               */
    outp(P_CNT0, (unsigned char)d);
    outp(P_CNT0, (unsigned char)(d >> 8));
    outp(P_CNTC, 0x74);                 /* Zaehler 1: ein Abschnitt      */
    outp(P_CNT1, (unsigned char)n);
    outp(P_CNT1, (unsigned char)(n >> 8));
    outp(P_ISTAT, inp(P_ISTAT));
    outp(P_IMASK, PCM_IRQ);
    outp(P_FILTER, (unsigned char)(f | 0xC0));
    outp(P_PCM, (unsigned char)(p | 0x40));
    sti();
}

static void hw_stop(void)
{
    outp(P_PCM, (unsigned char)(inp(P_PCM) & ~0x40));
    outp(P_FILTER, (unsigned char)(inp(P_FILTER) & ~0xC0));
    outp(P_IMASK, 0);
    outp(P_ISTAT, inp(P_ISTAT));
    dma_stop();
}

static int hw_ack(void)
{
    unsigned char s = (unsigned char)inp(P_ISTAT);
    outp(P_ISTAT, s);
    return s & PCM_IRQ;
}

/* ---- Mixer MVA508 (nur PAS16) ----------------------------------------
   Der Mixer der PAS Plus haengt an einer seriellen Leitung (B88h) und
   behaelt, was die Karte bzw. MVSOUND.SYS eingestellt hat. */
static void mv_w(unsigned char reg, unsigned char v)
{
    outp(P_MIXER, (unsigned char)(0x80 | reg));
    outp(P_MIXER, v);
}

static void mv_both(unsigned char reg, unsigned char v)
{
    mv_w((unsigned char)(0x20 | reg), v);       /* links                 */
    mv_w((unsigned char)(0x40 | reg), v);       /* rechts                */
}

static const unsigned char mvreg[6] = { 0x01, 0x15, 0x10, 0x13, 0x12, 0x14 };

static void mv_set(unsigned ch)
{
    unsigned v = vol[ch];
    if (ch == AUDMIX_MASTER)
        mv_both(1, (unsigned char)((v * 63 + 50) / 100));
    else                                /* Mikrofon: Bit 5 = Aufnahme    */
        mv_both(mvreg[ch], (unsigned char)((v * 31 + 50) / 100 |
                                           (ch == AUDMIX_MIC ? 0x20 : 0)));
}

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (!is16 || ch > 5)
        return -1;
    if (v != 0xFFFF) {
        vol[ch] = (unsigned char)(v > 100 ? 100 : v);
        mv_set(ch);
    }
    *res = vol[ch];
    return 0;
}

/* ---- Einrichten ------------------------------------------------------ */
static void hw_setup(void)
{
    static const unsigned char ibit[16] = {
        0, 0, 1, 2, 3, 4, 5, 6, 0, 1, 7, 8, 9, 0, 10, 11
    };
    static const unsigned char dbit[8] = { 4, 1, 2, 3, 0, 5, 6, 7 };
    unsigned i;

    outp(P_ACTIVE, 0xBC);               /* erste Karte ...               */
    outp(P_ACTIVE, 0x388 >> 2);         /* ... an 388h                   */
    outp(P_IMASK, 0);
    outp(P_FILTER, 0x21);
    outp(P_PCM, 0x99);
    outp(P_ISTAT, inp(P_ISTAT));
    outp(P_IODMA, dbit[adma]);
    outp(P_IOIRQ, (unsigned char)((inp(P_IOIRQ) & 0xF0) | ibit[irq]));
    outp(P_CBASE, 0x32);                /* MPU-401 an 330h               */
    outp(P_COMPAT, use_midi);
    if (is16) {
        mv_w(5, 5);                     /* Klangregelung neutral, Loudness */
        mv_w(3, 6);
        mv_w(4, 6);
        mv_both(2, 15);                 /* Aufnahmepegel                 */
        for (i = 0; i < 6; i++)
            mv_set(i);
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Karte da? 9A01h liegt fuer Karten mit 10-Bit-Adressen auf dem Joystick
   (201h, Schreiben loest dort nur die Messung aus). An 388h koennte
   stattdessen eine AdLib antworten (B8Ah = 38Ah gespiegelt): der Filter
   muss lesbar sein, die Kennung in B8Bh nicht aenderbar. */
static int pas_detect(void)
{
    unsigned char id, x, f;

    outp(P_ACTIVE, 0xBC);
    outp(P_ACTIVE, 0x388 >> 2);
    id = (unsigned char)inp(P_IMASK);
    if (id == 0xFF)
        return 0;
    f = (unsigned char)inp(P_FILTER);
    outp(P_FILTER, 0x02);
    x = (unsigned char)inp(P_FILTER);
    outp(P_FILTER, 0x11);
    x = (unsigned char)(x == 0x02 && inp(P_FILTER) == 0x11);
    outp(P_FILTER, f);
    if (!x)
        return 0;
    outp(P_IMASK, (unsigned char)(id ^ 0xE0));
    x = (unsigned char)inp(P_IMASK);
    outp(P_IMASK, id);
    return x == id && inp(0xFF88) && inp(0xFF88) != 0xFF;
}

static int hw_probe(struct drv_req __far *r)
{
    static const unsigned char irqs[] = { 7, 5, 10, 11, 12, 15, 9, 0 };
    static const unsigned char dmas[] = { 2, 4, 6, 7, 8, 1, 0 };

    base = 0x388;
    if (!pas_detect()) {
        dputs("PAS16.SYS: keine Pro Audio Spectrum gefunden\n");
        return -1;
    }
    is16 = (unsigned char)((inp(0xEF8B) & 8) != 0);
    if (aud_res(r, irqs, dmas))
        return -1;
    outp(P_COMPAT, 0);                  /* sitzt an 330h schon jemand?   */
    use_midi = (unsigned char)(is16 && !has_opt(r->args, "NOMPU") && !arg(r->args, 'M') &&
                               inp(0x331) == 0xFF);
    vol[AUDMIX_MASTER] = 80;
    vol[AUDMIX_WAVE] = vol[AUDMIX_FM] = vol[AUDMIX_CD] = vol[AUDMIX_LINE] = vol[AUDMIX_MIC] = 75;
    scat(name, is16 ? "Pro Audio Spectrum 16" : "Pro Audio Spectrum Plus");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
