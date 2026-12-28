/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Intel AC'97: Huelle um den Kartenkern (drivers/chip/ac97.h) */
#include "snd.h"
#include "../../drivers/chip/ac97.h"

static struct ich c;
static struct sndcard me = { .name = "Intel AC'97", .caps = NKSC_PCM, .ch = 2, .bits = 16,
                             .minrate = 8000, .maxrate = 48000, .rch = 2, .rbits = 16 };
static struct irqh h;

static void irq(void *arg)
{
    (void)arg;
    if (ich_irq(&c))
        snd_tick();
}

static uint32_t rate(uint32_t want)
{
    return !c.vra || want > 48000 ? 48000 : want < 8000 ? 8000 : want;
}

static void start(uint32_t r, uint32_t seg)
{
    uint32_t f = hal_irq_save();
    c.phys = pmem_snd;
    c.seg = (uint16_t)seg;
    c.nseg = SND_SEGS;
    c.rate = (uint16_t)r;
    ich_start(&c);
    hal_irq_restore(f);
}

static void stop(void) { ich_stop(&c); }

static uint32_t recfmt(uint32_t want, unsigned ch) { (void)ch; return rate(want); }

static void recstart(uint32_t r, uint32_t seg)
{
    uint32_t f = hal_irq_save();
    c.rphys = pmem_rec;
    c.rseg = (uint16_t)seg;
    c.nseg = SND_SEGS;
    c.rrate = (uint16_t)r;
    ich_recstart(&c);
    hal_irq_restore(f);
}

static void recstop(void) { ich_recstop(&c); }

static unsigned recpos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = ich_recpos(&c) * c.rseg;
    ich_irq(&c);
    hal_irq_restore(f);
    return p;
}

static int source(unsigned n) { ich_source(&c, (uint8_t)n); return 1; }

static unsigned pos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = ich_pos(&c) * c.seg;
    ich_irq(&c);                        /* falls der Interrupt nicht ankommt */
    hal_irq_restore(f);
    return p;
}

static int mixer(unsigned n, int v)
{
    uint8_t r = ich_mixer(&c, (uint8_t)n, v < 0 ? 0xFF : (uint8_t)v);
    return r == 0xFF ? -1 : r;
}

void ac97_probe(uint32_t loc)
{
    unsigned line, i;
    int io0, io1;
    uint32_t b0 = (uint32_t)pci_bar(loc, 0, &io0), b1 = (uint32_t)pci_bar(loc, 1, &io1);

    if (snd_there || !pmem_snd || !io0 || !io1 || !b0 || !b1)
        return;
    line = pci_enable(loc);
    c.nam = b0;
    c.bm = b1;
    ich_reset(&c);
    for (i = 0; i < 100 && !ich_ready(&c); i++)
        thread_sleep(10);
    c.mem = i < 100 ? kmalloc(512) : 0;
    if (!c.mem) {
        kprintf("Ton: der Codec antwortet nicht\n");
        return;
    }
    c.lphys = hal_v2p(c.mem);
    ich_init(&c);
    c.full = (uint16_t)pci_read(loc, 0x2C) == 0x1AF4;   /* QEMU */
    me.rate = rate;
    me.start = start;
    me.stop = stop;
    me.pos = pos;
    me.mixer = mixer;
    if (pmem_rec) {
        me.caps |= NKSC_REC;
        me.recfmt = recfmt;
        me.recstart = recstart;
        me.recstop = recstop;
        me.recpos = recpos;
        me.source = source;
        ich_recstop(&c);
    }
    ich_stop(&c);
    if (line) {
        h.fn = irq;
        hal_irq_attach(line, &h);
    }
    dev_use("AC97");
    snd_card(&me);
}
