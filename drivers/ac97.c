/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AC97.SYS - Ton der Intel-Chipsaetze ab 810 (AC'97, ICH bis ICH7), in QEMU und
 * Proxmox "AC97" (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=AC97.SYS [/LINE]
 *
 * 16 Bit stereo, 8000-48000 Hz (Codecs ohne variable Rate nur 48000), alles
 * andere rechnet audlib.h um. Aufnahme vom Mikrofon, mit /LINE vom Line-Eingang.
 * Kartenkern: chip/ac97.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "AC97.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_NOFM
#define AUD_NOMPU
#define AUD_EXTRA   512                 /* Listen, hinter dem Ring       */
#include "audlib.h"
#include "chip/ac97.h"

static struct ich c;
static unsigned char lin;

static int hw_fmt(struct afmt *f, int rec)
{
    (void)rec;
    f->ch = 2;
    f->b16 = 1;
    if (!c.vra)
        f->rate = 48000U;
    else if (f->rate < 8000)
        f->rate = 8000;
    return hw_dead;
}

static void hw_start(void)
{
    unsigned fl;
    c.nseg = NSEG;
    c.phys = c.rphys = bphys;
    c.seg = c.rseg = SEG;
    c.rate = c.rrate = cur.rate;
    fl = getf_cli();
    if (recording)
        ich_recstart(&c);
    else
        ich_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    if (recording)
        ich_recstop(&c);
    else
        ich_stop(&c);
    setf(fl);
}

static int hw_ack(void)
{
    if (!playing && !recording)
        return 0;
    return ich_irq(&c);
}

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 1)
        return -1;
    *res = ich_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static void hw_setup(void)
{
    unsigned n;
    c.mem = MK_FP(bsel, BUFSZ);
    c.lphys = bphys + BUFSZ;
    ich_reset(&c);
    for (n = 0; n < 50 && !ich_ready(&c); n++)
        aud_pause(2);
    hw_dead = n == 50;
    if (hw_dead)
        return;
    ich_init(&c);
    ich_source(&c, lin);
    ich_stop(&c);
    ich_recstop(&c);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x8086, 0x2415, 0x8086, 0x2425, 0x8086, 0x2445, 0x8086, 0x2485,
        0x8086, 0x24C5, 0x8086, 0x24D5, 0x8086, 0x266E, 0x8086, 0x27DE, 0x8086, 0x25A6,
        0x8086, 0x2698, 0x8086, 0x7195, 0 };
    unsigned long v;

    if (aud_pci(ids, 256))
        return -1;
    c.nam = base;
    v = pci_rd(ploc, 0x14);
    c.bm = (unsigned)v & 0xFFFC;
    if (!(v & 1) || !c.bm || claim(RES_IO, c.bm, 64)) {
        dputs("AC97.SYS: das BIOS hat der Karte keine Ports gegeben\n");
        return -1;
    }
    c.full = (unsigned)pci_rd(ploc, 0x2C) == 0x1AF4;    /* QEMU          */
    lin = (unsigned char)has_opt(r->args, "LINE");
    scat(name, "Intel AC'97");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
