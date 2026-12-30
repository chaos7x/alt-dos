/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * YMF7XX.SYS - Yamaha YMF724, YMF740, YMF744, YMF754 (PCI, DS-1) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=YMF7XX.SYS [/LINE] [/NOFM] [/NOMPU]
 *
 * Gespielt und aufgenommen wird mit 48000 Hz, 16 Bit stereo, alles andere
 * rechnet audlib.h um. Dazu FM (OPL3 an 388h) und MIDI (MPU-401 an 330h).
 * Eine echte Karte braucht Yamahas Mikrocode, den wir nicht beilegen
 * duerfen (chip/ds1.h); in 86Box geht es ohne.
 * Kartenkern: chip/ds1.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "YMF7XX.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_EXTRA 4096
#include "audlib.h"
#include "chip/ds1.h"

static struct ds1 c;
static unsigned char lin, fm, uart;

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
    c.seg = SEG >> 2;
    c.len = c.seg * NSEG;
    fl = getf_cli();
    ds_start(&c, recording);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    ds_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return ds_irq(&c); }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch > 5)
        return -1;
    *res = ds_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    return 0;
}

static void hw_setup(void)
{
    unsigned n = (unsigned)pci_rd(ploc, 0x48) & 0xFC;

    /* Interrupts des FM-/MIDI-Teils ueber INTA#; ab YMF744 stehen seine
       Adressen in 60h-67h, davor waehlt sie 42h */
    pci_wr(ploc, 0x40, 0x8000, 2);
    if (pdev >= 0x10) {
        pci_wr(ploc, 0x60, 0x388, 2);
        pci_wr(ploc, 0x62, c.sb, 2);
        pci_wr(ploc, 0x64, 0x330, 2);
    }
    pci_wr(ploc, 0x42, 0x8100 | (c.sb ? (c.sb - 0x220) >> 3 : 0), 2);
    pci_wr(ploc, 0x40, !fm && !uart ? 0x8000 : (c.sb ? 1 : 0) | (fm ? 2 : 0) | (uart ? 0x18 : 0), 2);

    pci_wr(ploc, 0x48, n, 1);           /* Verbindung zum Codec neu aufbauen */
    pci_wr(ploc, 0x48, n | 3, 1);
    aud_pause(1);
    pci_wr(ploc, 0x48, n, 1);
    pci_wr(ploc, 0x4A, 0, 2);           /* nichts abgeschaltet            */
    pci_wr(ploc, 0x4E, 0, 2);
    for (n = 0; n < 50 && !ds_ready(&c); n++)
        aud_pause(2);
    hw_dead = n == 50;
    if (hw_dead)
        return;
    c.mem = MK_FP(bsel, BUFSZ);
    c.mphys = bphys + BUFSZ;
    ds_reset(&c);
    ds_init(&c);
    ds_source(&c, lin);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x1073, 0x0004, 0x1073, 0x000D, 0x1073, 0x000A, 0x1073, 0x000C,
        0x1073, 0x0010, 0x1073, 0x0012, 0 };
    unsigned sel, i;

    if (aud_pci(ids, 0))
        return -1;
    pbar &= ~15UL;
    sel = devhlp(DH_PHYSMAP, (unsigned)(pbar >> 16), 0x1000, (unsigned)pbar);
    if (!sel) {
        dputs(AUD_NAME ": kein Platz zum Einblenden der Register\n");
        return -1;
    }
    c.reg = MK_FP(sel, 0);
    lin = (unsigned char)has_opt(r->args, "LINE");
    /* erst abschalten, dann lesen: antwortet dort eine andere Karte? */
    pci_wr(ploc, 0x40, 0x8000, 2);
    fm = (unsigned char)(!has_opt(r->args, "NOFM") && inp(0x388) == 0xFF);
    uart = (unsigned char)(!has_opt(r->args, "NOMPU") && inp(0x331) == 0xFF);
    if (fm)                             /* sein Mischer regelt die FM     */
        for (i = 0x220; i <= 0x280; i += 0x20)
            if (inp(i + 4) == 0xFF && inp(i + 0x0A) == 0xFF && inp(i + 0x0E) == 0xFF &&
                inp(i) == 0xFF && !claim(RES_IO, i, 16)) {
                c.sb = i;
                break;
            }
    scat(name, pdev == 0x0012 ? "Yamaha YMF754" : pdev == 0x0010 ? "Yamaha YMF744" :
               pdev == 0x000A || pdev == 0x000C ? "Yamaha YMF740" : "Yamaha YMF724");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
