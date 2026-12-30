/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CMI8X38.SYS - C-Media CMI8338 und CMI8738 (PCI) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=CMI8X38.SYS [/LINE] [/NOFM] [/NOMPU]
 *
 * 16 Bit stereo mit acht festen Raten von 5512 bis 48000 Hz, alles andere
 * rechnet audlib.h um. Dazu FM (OPL3 an 388h) und MIDI (MPU-401 an 330h).
 * Aufnahme vom Mikrofon, mit /LINE vom Line-Eingang.
 * Kartenkern: chip/cmi8x38.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "CMI8X38.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#include "audlib.h"
#include "chip/cmi8x38.h"

static struct cmi c;
static unsigned char lin, fm, uart;

/* die naechste Rate, im Zweifel die hoehere */
static int hw_fmt(struct afmt *f, int rec)
{
    unsigned i, best = 0xFFFF;
    (void)rec;
    f->ch = 2;
    f->b16 = 1;
    for (i = 0; i < 8; i++)
        if (cm_rates[i] >= f->rate && cm_rates[i] < best)
            best = cm_rates[i];
    f->rate = best == 0xFFFF ? 48000U : best;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    for (c.rate = 0; c.rate < 7 && cm_rates[c.rate] != cur.rate; c.rate++)
        ;
    c.phys = bphys;
    c.len = NSEG * SEG;
    c.seg = SEG >> 2;
    fl = getf_cli();
    cm_start(&c, recording);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    cm_stop(&c, recording);
    setf(fl);
}

static int hw_ack(void) { return cm_irq(&c) & 3; }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 5)
        return -1;
    *res = cm_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static void hw_setup(void)
{
    cm_init(&c, fm, uart);
    if (lin)
        cm_source(&c, 1);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x13F6, 0x0111, 0x13F6, 0x0100, 0x13F6, 0x0101, 0 };

    if (aud_pci(ids, 256))
        return -1;
    c.io = base;
    lin = (unsigned char)has_opt(r->args, "LINE");
    /* erst lesen: sitzt dort schon eine andere Karte, bleibt unsere aus */
    fm = (unsigned char)(!has_opt(r->args, "NOFM") && inp(0x388) == 0xFF);
    uart = (unsigned char)(!has_opt(r->args, "NOMPU") && !arg(r->args, 'M') && inp(0x331) == 0xFF);
    scat(name, pdev == 0x0111 ? "C-Media CMI8738" : "C-Media CMI8338");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
