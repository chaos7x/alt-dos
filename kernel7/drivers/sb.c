/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Sound Blaster 1.0 bis AWE64, AdLib und MPU-401: Huelle um den
 * Kartenkern (drivers/chip/sb.h). Gesucht wird beim Start wie in der 6.x: erst
 * lesen, dann den DSP zuruecksetzen. Gibt es schon eine Karte am PCI-Bus, bleibt es
 * bei der. Die Wellentabelle (AWE) fehlt. */
#include "snd.h"
#include "hal_io.h"
#include "../../drivers/chip/sb.h"

static struct sb sb;
static struct sndcard me;
static struct irqh h;
static uint16_t mpu;
static uint8_t opl;
static const char *isa;                 /* isasnd.c hat die Karte */

static int reset(void)
{
    unsigned i;
    sb_reset(&sb, 1);
    for (i = 0; i < 16; i++)            /* mindestens 3 us */
        inb((uint16_t)(sb.io + SB_RESET));
    sb_reset(&sb, 0);
    for (i = 0; i < 1000; i++)          /* nach 100 us ist es so weit */
        if (sb_ready(&sb))
            return 1;
    return 0;
}

static void midi_rx(void)
{
    uint8_t b;
    unsigned i;
    for (i = 0; i < 256 && mpu_r(mpu, &b); i++)
        snd_midi(b);
}

static void irq(void *arg)
{
    uint8_t s = sb_irq(&sb);
    (void)arg;
    if (s & 3)
        snd_tick();
    if (s & 4 && mpu)
        midi_rx();
}

/* vor dem SB16 zaehlt die Karte ganze Mikrosekunden: 11025 sind dort 10989 */
static uint32_t real(uint32_t want)
{
    uint32_t n = want * me.ch;
    return sb.ver >= 0x400 ? want : 1000000 / ((1000000 + n / 2) / n) / me.ch;
}

static void go(uint32_t rate, uint32_t seg, uint8_t ch, uint8_t bits, uint8_t rec)
{
    uint32_t n = rate * ch, f = hal_irq_save();
    sb.rate = (uint16_t)rate;
    sb.ch = ch;
    sb.b16 = bits == 16;
    sb.rec = rec;
    sb.phys = rec ? pmem_rec : pmem_snd;
    sb.len = (uint16_t)(seg * SND_SEGS - 1);
    sb.seg = (uint16_t)(seg - 1);
    sb.tc = (uint8_t)(256 - (1000000 + n / 2) / n);
    sb_start(&sb);
    hal_irq_restore(f);
}
static void start(uint32_t rate, uint32_t seg) { go(rate, seg, me.ch, me.bits, 0); }
static void recstart(uint32_t rate, uint32_t seg) { go(rate, seg, me.rch, me.rbits, 1); }

static uint32_t recfmt(uint32_t want, unsigned ch)
{
    uint32_t max;
    me.rch = (uint8_t)(sb.ver >= 0x300 ? ch : 1);
    max = sb_maxrec(&sb, me.rch);
    want = want < 5000 ? 5000 : want > max ? max : want;
    return sb.ver >= 0x400 ? want : 1000000 / ((1000000 + want * me.rch / 2) / (want * me.rch)) / me.rch;
}

static int source(unsigned n)
{
    uint32_t f = hal_irq_save();
    uint8_t r = sb_source(&sb, (uint8_t)n);
    hal_irq_restore(f);
    return r;
}

static void stop(void)
{
    uint32_t f = hal_irq_save();
    uint8_t again = sb_stop(&sb);
    hal_irq_restore(f);
    if (again)
        reset();
}

static unsigned pos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = sb_pos(&sb);
    hal_irq_restore(f);
    return p;
}

static int mixer(unsigned n, int v)
{
    uint32_t f = hal_irq_save();        /* Adresse und Wert gehoeren zusammen */
    uint8_t r = me.caps & NKSC_PCM ? sb_mixer(&sb, (uint8_t)n, v < 0 ? 0xFF : (uint8_t)v) : 0xFF;
    hal_irq_restore(f);
    return r == 0xFF ? -1 : r;
}

static void fm(unsigned reg, uint8_t v) { opl_w((uint16_t)reg, v, opl == 3); }
static void fm_reset(void) { opl_reset(opl == 3); }
static int midi(uint8_t b)
{
    uint32_t f = hal_irq_save();        /* sonst haelt ein wartendes Byte die MPU an */
    midi_rx();
    hal_irq_restore(f);
    return mpu_w(mpu, b);
}

/* Karten vor dem SB16 haben den Interrupt gesteckt: der DSP loest ihn mit F2h aus,
 * beide Steuerungen zeigen, welche Leitung dazukommt. 0 = keine eindeutige */
static unsigned pending(void)
{
    outb(0x20, 0x0A);
    outb(0xA0, 0x0A);
    return inb(0x20) | inb(0xA0) << 8;
}
static unsigned find_irq(void)
{
    static const uint8_t cand[] = { 9, 3, 5, 7, 10 };
    uint32_t f = hal_irq_save();
    unsigned i, off = 0, on = 0, n = 0;
    for (i = 0; i < 200; i++)
        off |= pending();
    sb_w(&sb, 0xF2);
    for (i = 0; i < 2000 && !(on & 0x6A8); i++)
        on = pending() & ~off;
    inb((uint16_t)(sb.io + SB_ACK8));
    hal_irq_restore(f);
    for (i = 0; i < sizeof cand; i++)
        if (on & 1u << cand[i])
            n = n ? 99 : cand[i];
    return n == 99 ? 0 : n;
}

static void find_dsp(void)
{
    static const uint16_t ports[] = { 0x220, 0x240, 0x260, 0x280 };
    static const uint8_t cand[] = { 5, 7, 10, 9 };
    unsigned i;

    if (!pmem_snd || snd_there)         /* PCI-Karte da: nur FM und MIDI */
        return;
    for (i = 0; i < 4; i++) {
        sb.io = ports[i];
        if (sb_there(&sb) && reset())
            break;
    }
    if (i == 4)
        return;
    sb_ident(&sb);
    if (sb.ver >= 0x400) {              /* nicht auf die Leitung einer PCI-Karte */
        for (i = 0; i < 4 && (!sb.irq || pci_irqs >> sb.irq & 1); i++)
            if (!(pci_irqs >> cand[i] & 1))
                sb_setirq(&sb, cand[i]);
    } else {
        sb.irq = (uint8_t)find_irq();
        if (!sb.irq)
            sb.irq = 5;
    }
    me.caps = NKSC_PCM;
    me.ch = sb.ver >= 0x300 ? 2 : 1;
    me.bits = sb.dma16 ? 16 : 8;
    me.swap = sb.ver >> 8 == 3;
    me.minrate = 5000;
    me.maxrate = sb_maxrate(&sb, me.ch);
    me.rate = real;
    me.start = start;
    me.stop = stop;
    me.pos = pos;
    if (pmem_rec) {
        me.caps |= NKSC_REC | NKSC_HALF;
        me.rbits = me.bits;
        me.recfmt = recfmt;
        me.recstart = recstart;
        me.recstop = stop;
        me.recpos = pos;
        me.source = source;
        if (sb.ver >= 0x400)
            sb_mixer(&sb, NKSM_MIC, 100);       /* steht sonst auf 0 */
    }
    h.fn = irq;
    hal_irq_attach(sb.irq, &h);
}

int sb_init(int midi_ok)
{
    unsigned n;
    int fmok = 1;
    me.mixer = mixer;
    if (pmem_snd && !snd_there)
        isa = isasnd_find(&me, &fmok);
    if (!isa)
        find_dsp();
    opl = fmok ? opl_detect() : 0;
    if (opl) {
        me.caps |= opl == 3 ? NKSC_OPL3 : NKSC_OPL2;
        me.fm = fm;
        me.fm_reset = fm_reset;
        fm_reset();
    }
    /* an 330h sitzt oft ein SCSI-Controller: dann nicht einmal probieren */
    if (midi_ok && mpu_detect(0x330)) {
        mpu = 0x330;
        me.caps |= NKSC_MIDI | NKSC_MIDIIN;
        me.midi = midi;
        me.midi_rx = midi_rx;
        me.midi_irq = me.caps & NKSC_PCM && sb.ver >= 0x400;
    }
    if (!me.caps || snd_there)
        return 0;
    if (isa)
        n = 0;
    else if (me.caps & NKSC_PCM)
        n = ksnprintf(me.name, sizeof me.name, "%s, DSP %u.%02u",
                      sb.ver >= 0x400 ? "Sound Blaster 16" : sb.ver >= 0x300 ? "Sound Blaster Pro"
                      : "Sound Blaster", sb.ver >> 8, sb.ver & 0xFF);
    else
        n = ksnprintf(me.name, sizeof me.name, "%s", opl ? "AdLib" : "MPU-401");
    (void)n;
    snd_card(&me);
    if (me.caps & NKSC_PCM && !isa)
        dev_isa(NKDC_SOUND, "SB", me.name, sb.io, 16, sb.irq, sb.dma16 ? sb.dma16 : sb.dma8);
    if (opl)
        dev_isa(NKDC_SOUND, "SB", opl == 3 ? "OPL3" : "OPL2", 0x388, 4, 0, 0xFF);
    if (mpu)
        dev_isa(NKDC_SOUND, "SB", "MPU-401", mpu, 2, 0, 0xFF);
    if (me.caps & NKSC_PCM && !isa)
        kprintf("  Port %xh, IRQ %u, DMA %u%s\n", (unsigned)sb.io, sb.irq,
                sb.dma16 ? sb.dma16 : sb.dma8, opl == 3 ? ", OPL3" : opl ? ", OPL2" : "");
    return isa ? 2 : 1;
}
