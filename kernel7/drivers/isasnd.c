/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Soundkarten am ISA-Bus, die keine Sound Blaster sind: ESS AudioDrive,
 * Pro Audio Spectrum, Windows Sound System, Gravis Ultrasound. Huelle um die
 * Kartenkerne, die sich 6.x und 7.x teilen (drivers/chip/isasnd.h). sb.c fragt hier
 * zuerst nach (die ESS gibt sich auch als Sound Blaster aus) und legt FM und MPU-401
 * dazu. IRQ und DMA stellt der Kern an der Karte ein. */
#include "snd.h"
#include "hal_io.h"
#include "../../drivers/chip/ess.h"
#include "../../drivers/chip/pas16.h"
#include "../../drivers/chip/wss.h"
#include "../../drivers/chip/gus.h"

static union {
    struct isnd s;                      /* bei allen vorn */
    struct ess ess;
    struct pas pas;
    struct wss wss;
    struct gus gus;
} c;
static const struct ops *op;
static struct sndcard *me;
static struct irqh h;

/* irqs, dmas: was die Karte kann, das Beste zuerst, 0 bzw. 0xFF am Ende */
struct ops {
    const char *drv;
    uint8_t irqs[8], dmas[7];
    int (*find)(void);
    void (*setup)(void), (*start)(void), (*stop)(void);
    int (*irq)(void);
    int (*mixer)(unsigned n, uint8_t v);
    int (*source)(unsigned n);
    uint16_t (*pos)(void);
    /* Teiler fuer want in c.s.div (rec, ch in c.s), Ergebnis: die wirkliche Rate */
    uint32_t (*rate)(uint32_t want);
};

static uint32_t near(uint32_t clk, uint32_t r)
{
    uint32_t d = (clk + r / 2) / r;
    c.s.div = (uint16_t)d;
    return (clk + d / 2) / d;
}
static uint16_t dmapos(void) { return isadma_pos(c.s.dma, c.s.len); }

#define SHELL(x, m) \
static void x##_setup_(void) { x##_setup(&c.m); } \
static void x##_start_(void) { x##_start(&c.m); } \
static void x##_stop_(void) { x##_stop(&c.m); } \
static int x##_mixer_(unsigned n, uint8_t v) { return x##_mixer(&c.m, (uint8_t)n, v); }
SHELL(ess, ess)
SHELL(pas, pas)
SHELL(wss, wss)
SHELL(gus, gus)
static int ess_irq_(void) { return ess_irq(&c.ess); }
static int pas_irq_(void) { return pas_irq(&c.pas); }
static int wss_irq_(void) { return wss_irq(&c.wss); }

/* --- ESS AudioDrive ------------------------------------------------------- */

static int ess_find(void)
{
    for (c.s.io = 0x220; c.s.io <= 0x280; c.s.io += 0x20)
        if (ess_there(&c.ess)) {
            ess_extras(&c.ess, 1);
            ksnprintf(me->name, sizeof me->name, "ESS AudioDrive %s",
                      c.ess.ver >= 0x6888 ? "ES1688" : "ES688");
            return 1;
        }
    return 0;
}
static uint32_t ess_rate(uint32_t r)
{
    uint32_t v = near(ess_clock((uint16_t)r), r);
    c.ess.filt = (uint8_t)(256 - ESS_FILTER / v);
    return v;
}
static int ess_src(unsigned n) { return ess_source(&c.ess, (uint8_t)n); }

/* --- Pro Audio Spectrum --------------------------------------------------- */

static int pas_find(void)
{
    if (!pas_there(&c.pas))
        return 0;
    c.s.io = P_IO;
    pas_midi(&c.pas);
    ksnprintf(me->name, sizeof me->name, "Pro Audio Spectrum %s", c.pas.is16 ? "16" : "Plus");
    if (!c.pas.is16)
        me->bits = 8;
    me->maxrate = 44100;
    return 1;
}
static uint32_t pas_rate(uint32_t r) { return near(pas_clock(c.s.ch), r); }

/* --- Windows Sound System ------------------------------------------------- */

static int wss_find(void)
{
    static const uint16_t ports[] = { 0x530, 0x604, 0xE80, 0xF40 };
    unsigned i;
    for (i = 0; i < 4; i++) {
        c.s.io = ports[i];
        if (wss_board(&c.wss) && wss_there(&c.wss)) {
            ksnprintf(me->name, sizeof me->name, "Windows Sound System, %s",
                      c.wss.id & 0x80 ? "CS4231/CS4248" : "AD1848");
            return 1;
        }
    }
    return 0;
}
static uint32_t wss_rate_(uint32_t r) { return wss_rate((uint16_t)r); }
static int wss_src(unsigned n) { return wss_source(&c.wss, (uint8_t)n); }

/* --- Gravis Ultrasound ---------------------------------------------------- */

static int gus_find(void)
{
    static const uint16_t ports[] = { 0x220, 0x240, 0x260, 0x210, 0x230, 0x250 };
    unsigned i;
    for (i = 0; i < 6; i++) {
        c.s.io = ports[i];
        if (gus_there(&c.gus)) {
            ksnprintf(me->name, sizeof me->name, "Gravis Ultrasound%s, %u KB",
                      c.gus.rev == 10 || c.gus.rev == 11 ? " MAX" : "", c.gus.kb);
            me->minrate = me->maxrate = 44100;  /* Stereo geht nur so */
            return 1;
        }
    }
    return 0;
}
static uint32_t gus_rate(uint32_t r)
{
    if (c.s.rec) {
        r = near(GUS_RCLOCK, r > 44100 ? 44100 : r);
        return r;
    }
    c.s.div = 1024;
    return 44100;
}
static int gus_irq_(void)
{
    unsigned n, r = 0, s;
    uint8_t b;
    for (n = 0; n < 20 && (s = gus_irq(&c.gus)) != 0; n++) {
        if (s & 2)
            while (gus_mr(&c.gus, &b))
                snd_midi(b);
        r |= s;
    }
    return r & 1;
}
static uint16_t gus_pos_(void) { return gus_pos(&c.gus); }
static void gus_full(unsigned k)        /* der Abschnitt muss in die Karte */
{
    uint32_t f = hal_irq_save();
    gus_up(&c.gus, (uint8_t)k);
    hal_irq_restore(f);
}
static void gus_midi_rx(void)
{
    uint8_t b;
    unsigned i;
    for (i = 0; i < 64 && gus_mr(&c.gus, &b); i++)
        snd_midi(b);
}
static int gus_midi(uint8_t b)
{
    uint32_t f = hal_irq_save();
    int r = gus_mw(&c.gus, b);
    hal_irq_restore(f);
    return r;
}

static const struct ops cards[] = {
    { "ESS", { 5, 7, 10, 9 }, { 1, 3, 0, 0xFF }, ess_find, ess_setup_, ess_start_, ess_stop_,
      ess_irq_, ess_mixer_, ess_src, dmapos, ess_rate },
    { "PAS16", { 7, 5, 10, 11, 12, 15, 9 }, { 1, 3, 5, 6, 7, 0, 0xFF }, pas_find, pas_setup_,
      pas_start_, pas_stop_, pas_irq_, pas_mixer_, 0, dmapos, pas_rate },
    { "WSS", { 7, 10, 9, 11 }, { 1, 3, 0, 0xFF }, wss_find, wss_setup_, wss_start_, wss_stop_,
      wss_irq_, wss_mixer_, wss_src, dmapos, wss_rate_ },
    { "GUS", { 7, 5, 11, 12, 15, 9, 3 }, { 1, 3, 0xFF }, gus_find, gus_setup_, gus_start_,
      gus_stop_, gus_irq_, gus_mixer_, 0, gus_pos_, gus_rate }
};

/* --- gemeinsam ------------------------------------------------------------ */

static void irq(void *arg)
{
    (void)arg;
    if (op->irq())
        snd_tick();
}

static uint32_t rate(uint32_t want)
{
    uint32_t f = hal_irq_save();        /* c.s.div kann gerade gelten */
    uint16_t d = c.s.div;
    uint8_t ch = c.s.ch, rec = c.s.rec, k = op->drv[0] == 'E' ? c.ess.filt : 0;
    c.s.ch = me->ch;
    c.s.rec = 0;
    want = op->rate(want);
    c.s.div = d;
    c.s.ch = ch;
    c.s.rec = rec;
    if (op->drv[0] == 'E')
        c.ess.filt = k;
    hal_irq_restore(f);
    return want;
}

static void go(uint32_t r, uint32_t seg, uint8_t ch, uint8_t bits, uint8_t rec)
{
    uint32_t f = hal_irq_save();
    unsigned i;
    c.s.phys = rec ? pmem_rec : pmem_snd;
    c.s.len = (uint16_t)(seg * SND_SEGS - 1);
    c.s.seg = (uint16_t)(seg - 1);
    c.s.rate = (uint16_t)r;
    c.s.ch = ch;
    c.s.b16 = bits == 16;
    c.s.rec = rec;
    op->rate(r);
    if (me->full && !rec)
        for (i = 0; i < SND_SEGS; i++)
            me->full(i);
    op->start();
    hal_irq_restore(f);
}
static void start(uint32_t r, uint32_t seg) { go(r, seg, me->ch, me->bits, 0); }
static void recstart(uint32_t r, uint32_t seg) { go(r, seg, me->rch, me->rbits, 1); }

static uint32_t recfmt(uint32_t want, unsigned ch)      /* nur, waehrend nichts laeuft */
{
    me->rch = (uint8_t)ch;
    c.s.ch = (uint8_t)ch;
    c.s.rec = 1;
    return op->rate(want < 5512 ? 5512 : want > 44100 ? 44100 : want);
}

static void stop(void)
{
    uint32_t f = hal_irq_save();
    op->stop();
    hal_irq_restore(f);
}
static unsigned pos(void)
{
    uint32_t f = hal_irq_save();
    unsigned p = op->pos();
    hal_irq_restore(f);
    return p;
}
static int mixer(unsigned n, int v)
{
    uint32_t f = hal_irq_save();
    int r = n > 5 ? 0xFF : op->mixer(n, v < 0 ? 0xFF : (uint8_t)v);
    hal_irq_restore(f);
    return r == 0xFF ? -1 : r;
}
static int source(unsigned n)
{
    uint32_t f = hal_irq_save();
    int r = op->source ? op->source(n) : n == 0;
    hal_irq_restore(f);
    return r;
}

/* Name des Treibers in der 6.x oder 0; fm: die Karte darf FM haben */
const char *isasnd_find(struct sndcard *m, int *fm)
{
    unsigned i, k;
    uint32_t f;

    me = m;
    me->ch = 2;
    for (i = 0; i < sizeof cards / sizeof *cards; i++) {
        memset(&c, 0, sizeof c);
        me->bits = 16;
        me->minrate = 5512;
        me->maxrate = 48000;
        op = &cards[i];
        if (op->find())
            break;
    }
    if (i == sizeof cards / sizeof *cards) {
        me->name[0] = 0;
        return 0;
    }
    for (k = 0; op->irqs[k] && pci_irqs >> op->irqs[k] & 1; k++)
        ;                               /* nicht auf die Leitung einer anderen Karte */
    c.s.irq = op->irqs[k] ? op->irqs[k] : op->irqs[0];
    c.s.dma = op->dmas[0];
    c.s.nseg = SND_SEGS;
    c.s.ch = 2;
    f = hal_irq_save();
    op->setup();
    hal_irq_restore(f);
    me->caps = NKSC_PCM;
    me->rate = rate;
    me->start = start;
    me->stop = stop;
    me->pos = pos;
    me->mixer = mixer;
    if (pmem_rec) {
        me->caps |= NKSC_REC | NKSC_HALF;
        me->rbits = me->bits;
        me->recfmt = recfmt;
        me->recstart = recstart;
        me->recstop = stop;
        me->recpos = pos;
        me->source = source;
    }
    *fm = 1;
    if (op->irq == gus_irq_) {
        *fm = 0;                        /* an 388h sind nur die Zeitgeber */
        me->rbits = 8;
        me->full = gus_full;
        me->caps |= NKSC_MIDI | NKSC_MIDIIN;
        me->midi = gus_midi;
        me->midi_rx = gus_midi_rx;
    }
    h.fn = irq;
    hal_irq_attach(c.s.irq, &h);
    dev_isa(NKDC_SOUND, op->drv, me->name, (unsigned)c.s.io, 16, c.s.irq, c.s.dma);
    kprintf("  Port %xh, IRQ %u, DMA %u\n", (unsigned)c.s.io, c.s.irq, c.s.dma);
    return op->drv;
}
