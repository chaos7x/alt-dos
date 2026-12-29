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
 * Kartenkern: chip/wss.h (6.x und 7.x), Rest: audlib.h. 286-tauglich.
 */
#define AUD_NAME "WSS.SYS"
#define AUD_MAIN
#include "audlib.h"
#include "chip/wss.h"

static struct wss c;

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned v = wss_rate(f->rate);
    if (rec && !near_rate(f->rate, v, 6))
        return 0;                       /* 5510 statt 5512: gilt         */
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    unsigned fl = getf_cli();
    AUD_RUN(&c.s);
    wss_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    wss_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return wss_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x;
    if (ch > 5)
        return -1;
    x = wss_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    *res = x;
    return x == 0xFF ? -1 : 0;
}

static void hw_setup(void)
{
    c.s.irq = (unsigned char)irq;
    c.s.dma = (unsigned char)adma;
    wss_setup(&c);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ports[4] = { 0x530, 0x604, 0xE80, 0xF40 };
    static const unsigned char irqs[] = { 7, 10, 9, 11, 0 };
    static const unsigned char dmas[] = { 2, 4, 1, 0 };
    const char __far *a;
    unsigned i;

    if ((a = arg(r->args, 'A')) != 0) {
        c.s.io = hexval(a);
        if (wss_there(&c))
            base = c.s.io;
    } else
        for (i = 0; i < 4 && !base; i++) {
            c.s.io = ports[i];
            if (wss_board(&c) && wss_there(&c))
                base = c.s.io;
        }
    if (!base) {
        dputs("WSS.SYS: kein Windows Sound System gefunden\n");
        return -1;
    }
    if (claim(RES_IO, base, 8) || aud_res(r, irqs, dmas))
        return -1;
    scat(scat(name, "Windows Sound System, "), (c.id & 0x80) ? "CS4231/CS4248" : "AD1848");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
