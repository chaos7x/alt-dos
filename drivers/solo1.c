/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SOLO1.SYS - ESS Solo-1 (ES1938, ES1946, PCI) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=SOLO1.SYS [/LINE] [/NOFM] [/NOMPU]
 *
 * 16 Bit stereo bis 48000 Hz, alles andere rechnet audlib.h um. Dazu FM
 * (an 388h) und MIDI (MPU-401 an einem Port, den das BIOS vergibt).
 * Aufnahme vom Mikrofon, mit /LINE vom Line-Eingang.
 * Kartenkern: chip/solo1.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "SOLO1.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#include "audlib.h"
#include "chip/solo1.h"

static struct solo c;
static unsigned char lin, at;

/* 1 = der Takt fuer 48000 Hz liegt naeher */
static int clk48(unsigned r)
{
    unsigned a = divisor(SO_CLK48, divisor(SO_CLK48, r)), b = divisor(SO_CLK44, divisor(SO_CLK44, r));
    return (a > r ? a - r : r - a) < (b > r ? b - r : r - b);
}

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned long k;
    (void)rec;
    f->ch = 2;
    f->b16 = 1;
    if (f->rate < 6300)                 /* Teiler hoechstens 127          */
        f->rate = 6300;
    k = clk48(f->rate) ? SO_CLK48 : SO_CLK44;
    f->rate = divisor(k, divisor(k, f->rate));
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    c.phys = bphys;
    c.len = NSEG * SEG;
    c.seg = SEG;
    c.div = clk48(cur.rate) ? (unsigned char)(0x80 | (128 - divisor(SO_CLK48, cur.rate))) :
                              (unsigned char)(128 - divisor(SO_CLK44, cur.rate));
    c.filt = (unsigned char)(256 - div32(SO_FILTER, cur.rate));
    at = 0;
    fl = getf_cli();
    if (recording)
        so_recstart(&c);
    else
        so_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    if (recording)
        so_recstop(&c);
    else
        so_stop(&c);
    setf(fl);
}

static int hw_ack(void)
{
    unsigned char k = so_irq(&c), __far *p;
    if (k & 2 && recording) {           /* Abschnitt um ein Byte zurueck  */
        p = MK_FP(bsel, at * SEG);
        far_cpy(p, p + 1, SEG - 1);
        p[SEG - 1] = at == NSEG - 1 ? *(unsigned char __far *)MK_FP(bsel, 0) : p[SEG];
        at = (unsigned char)((at + 1) & (NSEG - 1));
    }
    return k;
}

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 5)
        return -1;
    *res = so_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static unsigned char fm;
static void hw_setup(void)
{
    pci_wr(ploc, 0x40, fm ? SO_LEGACY : 0x8000, 2);
    pci_wr(ploc, 0x50, 0, 4);
    pci_wr(ploc, 0x60, c.dd | 1, 2);
    if (!so_reset(&c)) {
        hw_dead = 1;
        return;
    }
    so_init(&c);
    so_source(&c, lin);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x125D, 0x1969, 0 };

    if (aud_pci(ids, 64))
        return -1;
    c.io = base;
    c.sb = (unsigned)pci_rd(ploc, 0x14) & 0xFFF0;
    c.dd = (unsigned)pci_rd(ploc, 0x18) & 0xFFF0;
    mpu = (unsigned)pci_rd(ploc, 0x1C) & 0xFFFC;
    if (!c.sb || !c.dd || claim(RES_IO, c.sb, 16) || claim(RES_IO, c.dd, 16)) {
        dputs(AUD_NAME ": das BIOS hat der Karte keine Ports gegeben\n");
        return -1;
    }
    lin = (unsigned char)has_opt(r->args, "LINE");
    fm = (unsigned char)(!has_opt(r->args, "NOFM") && inp(0x388) == 0xFF);
    scat(name, "ESS Solo-1");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
