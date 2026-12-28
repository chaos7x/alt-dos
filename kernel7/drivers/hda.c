/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - HD Audio: Huelle um den Kartenkern (drivers/chip/hda.h) */
#include "snd.h"
#include "../../drivers/chip/hda.h"

static struct hda c;
static struct sndcard me = { .name = "HD Audio", .caps = NKSC_PCM, .ch = 2, .bits = 16,
                             .minrate = 44100, .maxrate = 48000, .rch = 2, .rbits = 16 };
static struct irqh h;

static void irq(void *arg)
{
    (void)arg;
    if (hda_irq(&c))
        snd_tick();
}

/* 48000 kann jeder Codec; 44100 nur, was genau dazu passt */
static uint32_t pick(uint32_t rates, uint32_t want)
{
    return rates & 0x20 && (want == 44100 || want == 22050 || want == 11025) ? 44100 : 48000;
}
static uint32_t rate(uint32_t want) { return pick(c.rates, want); }
static uint32_t recfmt(uint32_t want, unsigned ch) { (void)ch; return pick(c.rrates, want); }

static void recstart(uint32_t r, uint32_t seg)
{
    c.rphys = pmem_rec;
    c.rseg = seg;
    c.nseg = SND_SEGS;
    c.rfmt = hda_fmt(r == 44100);
    hda_recstart(&c);
}

static void recstop(void) { hda_recstop(&c); }

static unsigned recpos(void)
{
    hda_irq(&c);
    return hda_recpos(&c) % (c.rseg * SND_SEGS);
}

static int source(unsigned n) { return hda_source(&c, (uint8_t)n); }

static void start(uint32_t r, uint32_t seg)
{
    unsigned i;
    c.phys = pmem_snd;
    c.seg = seg;
    c.nseg = SND_SEGS;
    if (c.fmt != hda_fmt(r == 44100)) {
        c.fmt = hda_fmt(r == 44100);
        for (i = 0; i < 15; i++)
            if (c.there >> i & 1)
                hda_tell(&c, (uint8_t)i);
    }
    hda_start(&c);
}

static void stop(void) { hda_stop(&c); }

static unsigned pos(void)
{
    hda_irq(&c);
    return hda_pos(&c) % (c.seg * SND_SEGS);
}

static int mixer(unsigned n, int v)
{
    uint8_t r = hda_mixer(&c, (uint8_t)n, v < 0 ? 0xFF : (uint8_t)v);
    return r == 0xFF ? n == 1 && c.namp ? 100 : -1 : r;
}

static int up(int what)
{
    unsigned i;
    for (i = 0; i < 100; i++) {
        if (hda_up(&c) >= what)
            return 1;
        thread_sleep(1);
    }
    return 0;
}

void hda_probe(uint32_t loc)
{
    unsigned line, i;
    int io;
    uint64_t b = pci_bar(loc, 0, &io);
    void *p;

    if (snd_there || !pmem_snd || io || !b)
        return;
    line = pci_enable(loc);
    c.reg = hal_map_io(b, 0x4000);
    if (!c.reg)
        return;
    hda_reset(&c, 0);
    thread_sleep(2);
    hda_reset(&c, 1);
    if (!up(1) || !up(2)) {
        kprintf("Ton: HD Audio ohne Codec\n");
        return;
    }
    thread_sleep(2);
    hda_init(&c);
    for (i = 0; i < 15; i++)
        if (c.there >> i & 1 && !hda_codec(&c, (uint8_t)i, 0)) {
            thread_sleep(10);
            hda_codec(&c, (uint8_t)i, 1);
        }
    p = c.pins ? kmalloc(512 + 127) : 0;
    if (!p) {
        kprintf("Ton: HD Audio ohne Ausgang\n");
        return;
    }
    c.mem = (uint32_t *)(((uintptr_t)p + 127) & ~127UL);
    c.lphys = hal_v2p(c.mem);
    me.rate = rate;
    me.start = start;
    me.stop = stop;
    me.pos = pos;
    me.mixer = mixer;
    if (pmem_rec && (hda_source(&c, 0) || hda_source(&c, 1))) {
        me.caps |= NKSC_REC;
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
    dev_use("HDA");
    snd_card(&me);
}
