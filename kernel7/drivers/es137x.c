/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ensoniq AudioPCI, Sound Blaster PCI 64/128 (ES1370, ES1371, ES1373,
 * CT5880): Huelle um den Kartenkern (drivers/chip/es137x.h) */
#include "snd.h"
#include "../../drivers/chip/es137x.h"

static struct es c;
static struct sndcard me = { .caps = NKSC_PCM, .ch = 2, .bits = 16,
                             .minrate = 5000, .maxrate = 48000, .rch = 2, .rbits = 16 };
static struct irqh h;

static void irq(void *arg)
{
    (void)arg;
    if (es_irq(&c))
        snd_tick();
}

/* Der ES1370 teilt 1411200 Hz durch ganze Zahlen: sagen, was er wirklich spielt, den
 * Rest gleicht der Mischer aus (48000 sind sonst 48662, hoerbar zu hoch) */
static uint32_t rate(uint32_t want)
{
    want = want < 5000 ? 5000 : want > 48000 ? 48000 : want;
    return c.old ? 1411200 / ((1411200 + want / 2) / want) : want;
}

static void start(uint32_t r, uint32_t seg)
{
    uint32_t f = hal_irq_save();
    c.phys = pmem_snd;
    c.len = seg * SND_SEGS;
    c.seg = (uint16_t)(seg / 4);
    c.step = c.old ? (1411200 + r / 2) / r - 2 : ((r << 15) + 1500) / 3000;
    es_start(&c);
    hal_irq_restore(f);
}

static void stop(void)
{
    uint32_t f = hal_irq_save();
    es_stop(&c);
    hal_irq_restore(f);
}

static unsigned pos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = es_pos(&c);
    es_irq(&c);
    hal_irq_restore(f);
    return p;
}

/* Der ES1370 hat nur einen Takt: beide Richtungen mit 44100, das trifft er genau */
static uint32_t recfmt(uint32_t want, unsigned ch)
{
    (void)ch;
    return c.old ? 44100 : want < 6000 ? 6000 : want > 48000 ? 48000 : want;
}

static void recstart(uint32_t r, uint32_t seg)
{
    uint32_t f, n = r / 3000;
    if (n > 7 && n & 1)
        n--;
    f = hal_irq_save();
    c.rphys = pmem_rec;
    c.rlen = seg * SND_SEGS;
    c.rseg = (uint16_t)(seg / 4);
    c.rn = (uint8_t)n;
    c.rfreq = 1572864000UL / r * n;
    if (c.old)
        c.step = (1411200 + r / 2) / r - 2;
    es_recstart(&c);
    hal_irq_restore(f);
}

static void recstop(void)
{
    uint32_t f = hal_irq_save();
    es_recstop(&c);
    hal_irq_restore(f);
}

static unsigned recpos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = es_recpos(&c);
    es_irq(&c);
    hal_irq_restore(f);
    return p;
}

static int source(unsigned n) { es_source(&c, (uint8_t)n); return 1; }

static int mixer(unsigned n, int v)
{
    uint8_t r = es_mixer(&c, (uint8_t)n, v < 0 ? 0xFF : (uint8_t)v);
    return r == 0xFF ? -1 : r;
}

void es_probe(uint32_t loc)
{
    unsigned line;
    int io;
    uint32_t id = pci_read(loc, PCI_ID), b = (uint32_t)pci_bar(loc, 0, &io);

    if (snd_there || !pmem_snd || !io || !b)
        return;
    line = pci_enable(loc);
    c.io = b;
    c.old = id >> 16 == 0x5000;
    c.ct5880 = id >> 16 == 0x5880 || (id >> 16 == 0x1371 && (pci_read(loc, PCI_CLASS) & 0xFF) >= 7);
    es_reset(&c, 1);
    thread_sleep(20);
    es_reset(&c, 0);
    thread_sleep(20);
    es_init(&c);
    ksnprintf(me.name, sizeof me.name, "Ensoniq AudioPCI (%s)",
              c.old ? "ES1370" : c.ct5880 ? "CT5880" : "ES1371");
    me.rate = rate;
    me.start = start;
    me.stop = stop;
    me.pos = pos;
    me.mixer = mixer;
    if (pmem_rec) {
        me.caps |= NKSC_REC;
        me.same = c.old;
        me.recfmt = recfmt;
        me.recstart = recstart;
        me.recstop = recstop;
        me.recpos = recpos;
        me.source = source;
    }
    if (line) {
        h.fn = irq;
        hal_irq_attach(line, &h);
    }
    dev_use("ES137X");
    snd_card(&me);
}
