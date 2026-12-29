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
 * Kartenkern: chip/pas16.h (6.x und 7.x), Rest: audlib.h. 286-tauglich.
 */
#define AUD_NAME "PAS16.SYS"
#define AUD_MAIN
#include "audlib.h"
#include "chip/pas16.h"

static struct pas c;

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned long clk = pas_clock(f->ch);
    unsigned v;
    if (!c.is16)
        f->b16 = 0;
    if (f->rate > 44100u)
        f->rate = 44100u;
    v = divisor(clk, divisor(clk, f->rate));
    if (rec)                            /* nah genug? dann gilt f        */
        return near_rate(f->rate, v, 6);
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    AUD_RUN(&c.s);
    c.s.div = divisor(pas_clock(cur.ch), cur.rate);
    fl = getf_cli();
    pas_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    pas_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return pas_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x;
    if (ch > 5)
        return -1;
    x = pas_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    *res = x;
    return x == 0xFF ? -1 : 0;
}

static void hw_setup(void)
{
    c.s.irq = (unsigned char)irq;
    c.s.dma = (unsigned char)adma;
    pas_setup(&c);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned char irqs[] = { 7, 5, 10, 11, 12, 15, 9, 0 };
    static const unsigned char dmas[] = { 2, 4, 6, 7, 8, 1, 0 };

    if (!pas_there(&c)) {
        dputs("PAS16.SYS: keine Pro Audio Spectrum gefunden\n");
        return -1;
    }
    base = P_IO;
    if (aud_res(r, irqs, dmas))
        return -1;
    if (!has_opt(r->args, "NOMPU") && !arg(r->args, 'M'))
        pas_midi(&c);
    scat(name, c.is16 ? "Pro Audio Spectrum 16" : "Pro Audio Spectrum Plus");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
