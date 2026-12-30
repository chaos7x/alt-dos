/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AU8830.SYS - Aureal Vortex 2 (SQ2500, Monster Sound MX300, PCI) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=AU8830.SYS [/LINE] [/NOMPU]
 *
 * Gespielt und aufgenommen wird mit 48000 Hz, 16 Bit stereo, alles andere
 * rechnet audlib.h um. MIDI ueber die MPU-401 an 330h. FM kann der Chip
 * nicht selbst (chip/au8830.h).
 * Kartenkern: chip/au8830.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "AU8830.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_NOFM
#include "audlib.h"
#include "chip/au8830.h"

static struct au8830 c;
static unsigned char lin;

static int hw_fmt(struct afmt *f, int rec)
{
    (void)rec;
    f->ch = 2;
    f->b16 = 1;
    f->rate = 48000U;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    c.phys = bphys;
    c.seg = SEG;
    fl = getf_cli();
    av_start(&c, recording);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    av_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return av_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char n;
    if (ch > 5)
        return -1;
    n = av_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    if (n == 0xFF)
        return -1;
    *res = n;
    return 0;
}

static void hw_setup(void)
{
    unsigned n;

    av_reset(&c);
    aud_pause(1);
    for (n = 0; n < AV_LINKS; n++) {
        av_link(&c, (unsigned char)n);
        aud_pause(1);
    }
    for (n = 0; n < 50 && !av_ready(&c); n++)
        aud_pause(2);
    hw_dead = n == 50;
    if (hw_dead)
        return;
    av_init(&c);
    av_source(&c, lin);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x12EB, 0x0002, 0 };
    unsigned a, b;

    if (aud_pci(ids, 0))
        return -1;
    pbar &= ~15UL;
    a = devhlp(DH_PHYSMAP, (unsigned)((pbar + 0x14000UL) >> 16), 0x4000, (unsigned)(pbar + 0x14000UL));
    b = devhlp(DH_PHYSMAP, (unsigned)((pbar + 0x27000UL) >> 16), 0x4000, (unsigned)(pbar + 0x27000UL));
    if (!a || !b) {
        dputs(AUD_NAME ": kein Platz zum Einblenden der Register\n");
        return -1;
    }
    c.fifo = MK_FP(a, 0);
    c.reg = MK_FP(b, 0);
    lin = (unsigned char)has_opt(r->args, "LINE");
    c.uart = (unsigned char)!has_opt(r->args, "NOMPU");
    if (c.uart) {                       /* antwortet dort eine andere Karte? */
        hm_wr32(c.reg, AV_CHIP, hm_rd32(c.reg, AV_CHIP) & ~1UL);
        c.uart = (unsigned char)(inp(0x331) == 0xFF);
    }
    scat(name, "Aureal Vortex 2");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
