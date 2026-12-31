/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ES137X.SYS - Ensoniq AudioPCI (ES1370, ES1371, ES1373) und Sound Blaster
 * PCI 64/128/4.1 (auch CT5880), PCI (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=ES137X.SYS [/LINE]
 *
 * 16 Bit stereo bis 48000 Hz, alles andere rechnet audlib.h um. Aufnahme vom
 * Mikrofon, mit /LINE vom Line-Eingang. Keine FM-Synthese und kein MIDI: die
 * Karten haben dafuer nur Programme der Hersteller.
 * 5.x (seit 5.9): dieselbe Quelle als 286-Code, 32-Bit-Zugriffe aus hw386.h.
 * Kartenkern: chip/es137x.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "ES137X.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_NOFM
#define AUD_NOMPU
#ifndef CPU386                          /* 5.x: Zugriffe mit 32 Bit        */
#include "hw386.h"
#endif
#include "audlib.h"
#include "chip/es137x.h"

static struct es c;
static unsigned char lin;

/* Der ES1370 teilt 1411200 Hz durch ganze Zahlen und hat fuer beide
   Richtungen nur einen Takt; 44100 trifft er genau */
static int hw_fmt(struct afmt *f, int rec)
{
    f->ch = 2;
    f->b16 = 1;
    if (f->rate < 6000)
        f->rate = 6000;
    if (c.old)
        f->rate = rec ? 44100U : divisor(1411200UL, divisor(1411200UL, f->rate));
    return 0;
}

static void hw_start(void)
{
    unsigned fl, n;
    c.step = c.old ? (unsigned long)divisor(1411200UL, cur.rate) - 2 :
                     aud_div(((unsigned long)cur.rate << 15) + 1500, 3000);
    if (recording) {
        c.rphys = bphys;
        c.rlen = NSEG * SEG;
        c.rseg = SEG >> 2;
        n = cur.rate / 3000;
        if (n > 7)
            n &= ~1;
        c.rn = (unsigned char)n;
        c.rfreq = 0;
        while (n--)
            c.rfreq += aud_div(1572864000UL, cur.rate);
    } else {
        c.phys = bphys;
        c.len = NSEG * SEG;
        c.seg = SEG >> 2;
    }
    fl = getf_cli();
    if (recording)
        es_recstart(&c);
    else
        es_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    if (recording)
        es_recstop(&c);
    else
        es_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return es_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 1)
        return -1;
    *res = es_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static void hw_setup(void)
{
    es_reset(&c, 1);
    aud_pause(2);
    es_reset(&c, 0);
    aud_pause(2);
    es_init(&c);
    es_source(&c, lin);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x1274, 0x1371, 0x1274, 0x5880, 0x1274, 0x5000, 0 };

    if (aud_pci(ids, 64))
        return -1;
    c.io = base;
    c.old = pdev == 0x5000;
    c.ct5880 = pdev == 0x5880 || (pdev == 0x1371 && ((unsigned)pci_rd(ploc, 8) & 0xFF) >= 7);
    lin = (unsigned char)has_opt(r->args, "LINE");
    scat(name, c.old ? "Ensoniq AudioPCI (ES1370)" : c.ct5880 ? "Sound Blaster PCI (CT5880)" :
               "Ensoniq AudioPCI (ES1371)");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
