/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ESS.SYS - ESS AudioDrive ES688, ES1688 und verwandte (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=ESS.SYS [/A:220] [/I:5] [/D:1]
 *
 * Der Chip verhaelt sich wie eine Sound Blaster Pro (die SB16.SYS auch
 * bedient, dann mit 8 Bit); dieser Treiber nutzt seine eigenen Register
 * ("Extended Mode"): 16 Bit stereo bis 48000 Hz ueber einen DMA-Kanal.
 * Gesucht wird an 220h, 240h, 260h, 280h, IRQ (5, 7, 10, 9) und DMA
 * (1, 0, 3) stellt der Treiber am Chip ein.
 * Kartenkern: chip/ess.h (6.x und 7.x), Rest: audlib.h. 286-tauglich.
 */
#define AUD_NAME "ESS.SYS"
#define AUD_MAIN
#include "audlib.h"
#include "chip/ess.h"

static struct ess c;

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned long clk = ess_clock(f->rate);
    unsigned v = divisor(clk, divisor(clk, f->rate));
    if (rec)
        return near_rate(f->rate, v, 5);        /* bis 3 %: gilt         */
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    AUD_RUN(&c.s);
    c.s.div = divisor(ess_clock(cur.rate), cur.rate);
    c.filt = (unsigned char)(256 - div32(ESS_FILTER, cur.rate));
    fl = getf_cli();
    ess_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    ess_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return ess_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 5)
        return -1;
    *res = ess_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static void hw_setup(void)
{
    c.s.irq = (unsigned char)irq;
    c.s.dma = (unsigned char)adma;
    ess_setup(&c);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned char irqs[] = { 5, 7, 10, 9, 0 };
    static const unsigned char dmas[] = { 2, 1, 4, 0 };
    const char __far *a;
    unsigned i;

    if ((a = arg(r->args, 'A')) != 0) {
        c.s.io = hexval(a);
        i = ess_there(&c);
    } else
        for (i = 0, c.s.io = 0x200; c.s.io < 0x280 && !i; ) {
            c.s.io += 0x20;
            i = ess_there(&c);
        }
    if (!i) {
        dputs("ESS.SYS: kein ESS AudioDrive gefunden\n");
        return -1;
    }
    base = c.s.io;
    if (claim(RES_IO, base, 16) || aud_res(r, irqs, dmas))
        return -1;
    ess_extras(&c, (unsigned char)(!has_opt(r->args, "NOMPU") && !arg(r->args, 'M')));
    scat(name, c.ver >= 0x6888 ? "ESS AudioDrive ES1688" : "ESS AudioDrive ES688");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
