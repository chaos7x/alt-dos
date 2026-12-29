/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NE2000, NE1000 und Nachbauten (ISA und PCI): Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/ne2000.h) */
#include "../../drivers/chip/ne2000.h"

#define CARD        struct ne
#define X(f)        ne_##f
#define NC_FIFO
#include "netcard.h"

static int up(struct card *k) { (void)k; return 0; }
static void ring(struct card *k) { ne_ring(&k->c); }
static void hush(struct card *k) { ne_stop(&k->c); }

/* erst lesen; die Karte gilt nur mit der Kennung im PROM */
static int find(struct card *k, unsigned io)
{
    unsigned i;
    k->c.io = io;
    if (!ne_look(&k->c) || !ne_probe(&k->c))
        return 0;
    ne_reset(&k->c);
    for (i = 0; i < 20 && !ne_ready(&k->c); i++)
        thread_sleep(1);
    return ne_prom(&k->c);
}

static int add(struct card *k, unsigned line, const char *drv)
{
    memcpy(k->n.mac, k->c.mac, 6);
    memset(k->c.mar, 0xFF, 8);
    k->n.io = (uint16_t)k->c.io;
    k->n.win = k->c.w16 ? 8 * 1460UL : 3 * 1460UL;
    k->c.poll = !line;
    return card_add(k, k->c.w16 ? "NE2000" : "NE1000", drv, line);
}

void ne_pci(uint32_t loc)
{
    unsigned line = pci_enable(loc);
    int io;
    uint64_t bar = pci_bar(loc, 0, &io);
    struct card *k = bar && io ? card_new() : 0;
    if (k && (fifo_buf(k) || !find(k, (unsigned)bar) || add(k, line, "NE2000")))
        kprintf("NE2000: PCI-Karte geht nicht\n");
}

int ne_isa(void)
{
    static const uint16_t ports[] = { 0x300, 0x280, 0x320, 0x340, 0x360, 0x240 };
    struct card *k = card_new();
    unsigned i, line;
    if (!k)
        return 0;
    for (i = 0; i < 6; i++)
        if (find(k, ports[i]))
            break;
    if (i == 6 || fifo_buf(k)) {
        kfree(k);
        return 0;
    }
    line = find_irq(k, ring, hush);
    dev_isa(NKDC_NET, "NE2000", k->c.w16 ? "NE2000" : "NE1000", ports[i], 32, line, 0xFF);
    return !add(k, line, 0);
}
