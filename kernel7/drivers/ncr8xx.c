/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NCR/Symbios 53C8xx (810 bis 896, in QEMU und Proxmox der LSI
 * 53C895A): Huelle um den Kartenkern, den sich 6.x und 7.x teilen
 * (drivers/chip/ncr8xx.h) */
#include "pci.h"
#define SCSI_SEGS DMA_SEGS
#include "dma.h"
#include "../../drivers/chip/ncr8xx.h"
#include "scsihost.h"

struct card {
    struct shost h;                     /* muss vorn stehen */
    struct ncr c;
    uint8_t fin;
    struct scsi_req q;
    struct irqwait w;
};

static void irq(void *arg)
{
    struct card *k = arg;
    if (nc_irq(&k->c))
        event_set(&k->w.ev);
}

static int done(void *arg)
{
    struct card *k = arg;
    uint32_t f;
    if (!k->fin) {
        f = hal_irq_save();
        k->fin = nc_done(&k->c, &k->q);
        hal_irq_restore(f);
    }
    return k->fin;
}

/* Nach einem Reset des Busses brauchen die Geraete eine Sekunde */
static void settle(struct card *k)
{
    if (!k->c.brst)
        return;
    k->c.brst = 0;
    thread_sleep(1000);
}

static int run(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms)
{
    struct card *k = (struct card *)d->h;
    uint32_t f;

    scsi_fill(&k->q, d, s, ns, dir);
    k->fin = 0;
    event_reset(&k->w.ev);
    nc_go(&k->c, &k->q);
    if (irqwait(&k->w, done, k, ms)) {
        f = hal_irq_save();
        nc_busreset(&k->c);             /* das Ziel haengt vielleicht noch dran */
        hal_irq_restore(f);
        settle(k);
        return -1;
    }
    settle(k);
    return scsi_result(&k->q, d);
}

void ncr_probe(uint32_t loc)
{
    unsigned line = pci_enable(loc);
    int io;
    uint32_t bar = (uint32_t)pci_bar(loc, 0, &io);
    struct card *k = kmalloc(sizeof *k);
    struct nc_mem *m = kmalloc(sizeof *m);

    if (!k || !m || !io || !bar) {
        kfree(k);
        kfree(m);
        return;
    }
    memset(k, 0, sizeof *k);
    k->c.io = bar;
    k->c.mem = m;
    k->c.phys = hal_v2p(m);
    k->c.host = 7;
    nc_reset(&k->c);
    k->h.maxseg = DMA_SEGS;
    k->h.maxsec = 128;
    k->h.run = run;
    shost_init(&k->h);
    irqwait_init(&k->w, line, irq, k);  /* bleibt fuer immer */
    dev_use("NCR8XX");
    kprintf("NCR 53C8xx (PCI %02x:%02x), Port %xh, IRQ %u\n",
            (unsigned)(loc >> 8), (unsigned)(loc >> 3 & 31), (unsigned)bar,
            line);
    scsi_scan(&k->h, 8, k->c.host);
}
