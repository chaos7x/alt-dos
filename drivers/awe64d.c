/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AWE64D.SYS - Creative Sound Blaster AWE64D (PCI, EMU8008) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=AWE64D.SYS [/LINE] [/NOFM] [/NOMPU]
 *
 * Gespielt und aufgenommen wird mit 48000 Hz, 16 Bit stereo, alles andere
 * rechnet audlib.h um. Dazu FM (OPL3 an 388h) und MIDI (MPU-401). Aufnahme
 * vom Mikrofon, mit /LINE vom Line-Eingang.
 * Kartenkern: chip/emu8008.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "AWE64D.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
static void split(unsigned k);
#define AUD_SEGFULL(k)  split(k)
#include "audlib.h"
#include "chip/emu8008.h"

#define TABSZ   32768U                  /* Seitentabelle, dahinter links, */
#define RSZ     (EW_RING * 2)           /* rechts                         */

static struct emu8008 c;
static unsigned char lin;
static unsigned tsel;
static unsigned long tphys;

/* einen Abschnitt in die Ringe fuer links und rechts legen */
static void split(unsigned k)
{
    int __far *s = MK_FP(bsel, k * (EW_SEG * 4));
    int __far *d = MK_FP(tsel, TABSZ + k * (EW_SEG * 2));
    unsigned n;
    for (n = 0; n < EW_SEG; n++) {
        d[n] = s[0];
        d[n + EW_RING] = s[1];
        s += 2;
    }
}

/* 48000 Hz: damit ist SEG immer EW_SEG Rahmen, auch bei AUD_SMALL */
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
    unsigned fl = getf_cli();
    if (recording)
        ew_recstart(&c, bphys);
    else
        ew_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    ew_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return ew_irq(&c) & 1; }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x = ew_mixer(&c, (unsigned char)(ch > 5 ? 6 : ch),
                               (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    if (x == 0xFF)
        return -1;
    *res = x;
    return 0;
}

static void hw_setup(void)
{
    pci_wr(ploc, 0x40, c.sb ? EW_LEGFM((c.sb - 0x220) >> 5) : EW_LEGOFF, 4);
    if (!tsel)
        tsel = devhlp(DH_DMABUF, 0, TABSZ + 2 * RSZ, (unsigned)&tphys);
    if (!tsel) {
        hw_dead = 1;
        return;
    }
    c.tab = MK_FP(tsel, 0);
    c.tphys = tphys;
    c.lphys = tphys + TABSZ;
    c.rphys = c.lphys + RSZ;
    ew_init(&c);
    ew_source(&c, lin);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x1102, 0x0003, 0 };
    unsigned i;

    if (aud_pci(ids, 32))
        return -1;
    c.io = base;
    mpu = base + EW_MPU;
    lin = (unsigned char)has_opt(r->args, "LINE");
    /* erst abschalten, dann lesen: antwortet dort eine andere Karte? */
    pci_wr(ploc, 0x40, EW_LEGOFF, 4);
    if (!has_opt(r->args, "NOFM") && inp(0x388) == 0xFF)
        for (i = 0x220; i <= 0x280; i += 0x20)
            if (inp(i + 4) == 0xFF && inp(i + 0x0A) == 0xFF && inp(i + 0x0E) == 0xFF &&
                inp(i) == 0xFF && !claim(RES_IO, i, 16)) {
                c.sb = i;
                break;
            }
    scat(name, "Creative AWE64D");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
