/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HDA.SYS - Intel High Definition Audio: Rechner ab 2004, VMware, QEMU und
 * Proxmox (intel-hda, ich9-intel-hda) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=HDA.SYS [/LINE]
 *
 * 16 Bit stereo mit 48000 oder 44100 Hz, alles andere rechnet audlib.h um.
 * Aufnahme vom Mikrofon, mit /LINE vom Line-Eingang.
 * Kartenkern: chip/hda.h (6.x und 7.x), Rest: audlib.h. Nur ab dem 386.
 */
#define AUD_NAME "HDA.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_NOFM
#define AUD_NOMPU
#define AUD_EXTRA   512                 /* Listen, hinter dem Ring       */
#include "audlib.h"
#include "chip/hda.h"

static struct hda c;
static unsigned char lin;

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned long can = rec ? c.rrates : c.rates;
    f->ch = 2;
    f->b16 = 1;
    f->rate = can & 0x20 && (f->rate == 44100U || f->rate == 22050 || f->rate == 11025) ?
              44100U : 48000U;
    return hw_dead;
}

static void hw_start(void)
{
    unsigned fl, i, w = hda_fmt((unsigned char)(cur.rate == 44100U));
    c.nseg = NSEG;
    c.phys = c.rphys = bphys;
    c.seg = c.rseg = SEG;
    if (recording)
        c.rfmt = w;
    else if (c.fmt != w) {
        c.fmt = w;
        for (i = 0; i < 15; i++)
            if (c.there >> i & 1)
                hda_tell(&c, (unsigned char)i);
    }
    fl = getf_cli();
    if (recording)
        hda_recstart(&c);
    else
        hda_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    if (recording)
        hda_recstop(&c);
    else
        hda_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return hda_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x;
    if (ch != 1 || !c.namp)
        return -1;
    x = hda_mixer(&c, 1, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    *res = x == 0xFF ? 100 : x;
    return 0;
}

static int up(unsigned char what)
{
    unsigned n;
    for (n = 0; n < 20; n++) {
        if (hda_up(&c) >= what)
            return 1;
        aud_pause(1);
    }
    return 0;
}

static void hw_setup(void)
{
    unsigned char i;
    hw_dead = 1;
    c.fmt = 0;
    c.mem = MK_FP(bsel, BUFSZ);
    c.lphys = bphys + BUFSZ;
    hda_reset(&c, 0);
    aud_pause(1);
    hda_reset(&c, 1);
    if (!up(2))
        return;
    aud_pause(1);
    hda_init(&c);
    for (i = 0; i < 15; i++)
        if (c.there >> i & 1 && !hda_codec(&c, i, 0)) {
            aud_pause(1);
            hda_codec(&c, i, 1);
        }
    hw_dead = (unsigned char)!c.pins;
    if (!hw_dead && !hda_source(&c, lin) && !hda_source(&c, (unsigned char)!lin))
        caps &= ~AUDCAP_REC;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    /* Intel ICH6 bis Serie 7, VIA, nVidia, ATI/AMD, VMware */
    static const unsigned ids[] = { 0x8086, 0x2668, 0x8086, 0x27D8, 0x8086, 0x269A, 0x8086, 0x284B,
        0x8086, 0x293E, 0x8086, 0x293F, 0x8086, 0x3A3E, 0x8086, 0x3A6E, 0x8086, 0x3B56, 0x8086, 0x3B57,
        0x8086, 0x1C20, 0x8086, 0x1E20, 0x1106, 0x3288, 0x1002, 0x437B, 0x1002, 0x4383,
        0x15AD, 0x1977, 0 };
    unsigned sel;

    if (aud_pci(ids, 0))
        return -1;
    if (pbar & 1 || ((pbar & 6) == 4 && pci_rd(ploc, 0x14))) {
        dputs("HDA.SYS: Register liegen \x81" "ber 4 GB\n");
        return -1;
    }
    pbar &= ~15UL;
    sel = devhlp(DH_PHYSMAP, (unsigned)(pbar >> 16), 0x4000, (unsigned)pbar);
    if (!sel) {
        dputs("HDA.SYS: kein Platz zum Einblenden der Register\n");
        return -1;
    }
    c.reg = MK_FP(sel, 0);
    lin = (unsigned char)has_opt(r->args, "LINE");
    scat(name, "HD Audio");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
