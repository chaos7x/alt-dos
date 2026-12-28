/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Adaptec AIC-7xxx (AHA-2940, 2944, 3940, 2940U2W ..., EISA:
 * AHA-274x): Huelle um den Kartenkern, den sich 6.x und 7.x teilen
 * (drivers/chip/aic7xxx.h)
 *
 * Jedes Geraet darf einen Befehl haben, waehrend ein anderes sucht. Im Kern
 * laeuft immer nur ein Thread (core); abgegeben wird er nur beim Warten. */
#include "pci.h"
#include "dma.h"
#include "hal_io.h"

#define SCSI_SEGS DMA_SEGS

struct aic;
static void aic_sleep(struct aic *a, unsigned ticks);
static void aic_wake(struct aic *a);
/* 1/100 s, laeuft ueber wie der Kern es braucht */
#define AIC_TICKS()     ((uint16_t)(hal_clock() / (HAL_CLOCK_HZ / 100)))
#define AIC_LOCK()      ((void)hal_irq_save())
#define AIC_UNLOCK()    hal_irq_enable()
#define AIC_SLEEP(a, n) aic_sleep(a, n)
#define AIC_WAKE(a)     aic_wake(a)
#include "../../drivers/chip/aic7xxx.h"
#include "scsihost.h"

struct card {
    struct aic a;                       /* muss vorn stehen */
    struct shost h;
    struct mutex core;
    struct waitobj ev;
    struct irqh irq;
};
_Static_assert(sizeof(struct card) <= PAGE_SIZE, "aic");

static void aic_wake(struct aic *a)
{
    event_set(&((struct card *)a)->ev); /* weckt alle */
}

/* Interrupts sind aus. Wer zwischen Abgeben und Warten ein Wecken verpasst,
 * weil ein anderer Thread das Ereignis zuruecknimmt, wartet nur die Frist */
static void aic_sleep(struct aic *a, unsigned ticks)
{
    struct card *k = (struct card *)a;
    event_reset(&k->ev);
    hal_irq_enable();
    mutex_unlock(&k->core);
    wait_one(&k->ev, ticks * 10);
    mutex_lock(&k->core);
}

static void irq(void *arg)
{
    aic_irq(arg);
}

static int run(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms)
{
    struct card *k = (struct card *)((char *)d->h - offsetof(struct card, h));
    struct scsi_req q;

    scsi_fill(&q, d, s, ns, dir);
    q.sensed = 0;
    mutex_lock(&k->core);
    q.rc = aic_run(&k->a, &q, (uint16_t)(ms / 10));
    mutex_unlock(&k->core);
    return scsi_result(&q, d);
}

static struct card *card(uint32_t io)
{
    uint32_t p = io ? page_alloc() : NOPAGE;
    struct card *k = hal_p2v(p);
    if (p == NOPAGE)
        return 0;
    memset(k, 0, PAGE_SIZE);
    aic_preset(&k->a);
    k->a.io = io;
    k->a.host = 7;
    k->a.wide = 1;                      /* aic_chip_reset sieht nach */
    return k;
}

static void begin(struct card *k, unsigned line, const char *what)
{
    aic_chip_reset(&k->a);
    aic_set_id(&k->a, k->a.host);
    k->h.maxseg = DMA_SEGS;
    k->h.maxsec = 128;
    k->h.parallel = 1;
    k->h.run = run;
    shost_init(&k->h);
    mutex_init(&k->core);
    event_init(&k->ev, WO_MANUAL, 0);
    if (line) {
        k->irq.fn = irq;
        k->irq.arg = k;
        hal_irq_attach(line, &k->irq);
        k->a.irq_on = 1;
    }
    dev_use("AIC7XXX");
    kprintf("Adaptec AIC-%s%s, Port %xh, IRQ %u\n", what,
            k->a.wide ? ", Wide" : "", (unsigned)k->a.io, line);
    scsi_scan(&k->h, k->a.wide ? 16 : 8, k->a.host);
    k->a.discon = k->a.irq_on;          /* ohne Interrupt zu langsam */
}

void aic_probe(uint32_t loc)
{
    unsigned line = pci_enable(loc);
    int io;
    uint32_t bar = (uint32_t)pci_bar(loc, 0, &io);
    struct card *k = card(io ? bar : 0);
    if (!k)
        return;
    k->a.u2 = (pci_read(loc, PCI_ID) & 0xFFFF) == 0x9005;
    begin(k, line, k->a.u2 ? "789x" : "78xx");
}

/* EISA: Karten nennen sich bei zC80h, z = Steckplatz. Auf ISA-Rechnern
 * laegen dort Spiegel anderer Ports, daher erst das BIOS fragen. IRQ, ID und
 * Abschluss hat das EISA-BIOS in die Karte geladen. 1 = mindestens eine */
int aic_eisa(void)
{
    unsigned z, i, line, used = 0;
    uint32_t p;
    struct card *k;

    if (memcmp(hal_p2v(0xFFFD9), "EISA", 4))
        return 0;
    for (z = 1; z < 16; z++) {
        p = z << 12 | 0xC80;
        outb((uint16_t)p, 0xFF);        /* so antwortet ein leerer Platz */
        if (inb((uint16_t)p) != 0x04 || inb((uint16_t)(p + 1)) != 0x90 ||
            inb((uint16_t)(p + 2)) != 0x77 ||
            (inb((uint16_t)(p + 3)) & 0xF0) != 0x70)
            continue;                   /* ADP7770, ADP7771 */
        if (!(k = card(z << 12 | 0xC00)))
            break;
        k->a.eisa = 1;
        ax_wr(&k->a, AX_HCNTRL, AX_PAUSE);
        for (i = 0; i < 1000 && !(ax_rd(&k->a, AX_HCNTRL) & AX_PAUSE); i++)
            ;
        line = ax_rd(&k->a, AX_INTDEF) & 15;
        i = ax_rd(&k->a, AX_SCSICONF);
        k->a.host = i & 7;
        if (ax_rd(&k->a, AX_SBLKCTL) & AX_SELWIDE &&
            ax_rd(&k->a, AX_SCSICONF + 1) & 15)
            k->a.host = ax_rd(&k->a, AX_SCSICONF + 1) & 15;
        if (!(i & 0x80))
            k->a.sx1 &= (uint8_t)~AX_STPWEN;    /* Abschluss aus */
        if (line && inb(line < 8 ? 0x4D0 : 0x4D1) >> (line & 7) & 1)
            k->a.hcb |= AX_IRQMS;       /* Leitung nach Pegel */
        used = 1;
        current->dev = dev_isa(NKDC_DISK, 0, "Adaptec AIC-7770 (EISA)", k->a.io, 256, line, 0xFF);
        begin(k, line, "7770 (EISA)");
        current->dev = 0;
    }
    return (int)used;
}
