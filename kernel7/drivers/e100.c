/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Intel PRO/100: Huelle um den Kartenkern, den sich 6.x und
 * 7.x teilen (drivers/chip/e100.h) */
#include "pci.h"
#include "../net/net.h"
#include "../../drivers/chip/e100.h"

struct card {
    struct netif n;                     /* muss vorn stehen */
    struct e100 c;
    uint8_t old;                        /* Empfaenger kann sich festfahren */
    struct irqh h;
};

static void irq(void *arg)
{
    struct card *k = arg;
    if (e100_irq(&k->c))
        net_kick(&k->n);
}

static void poll(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint8_t *f;
    unsigned left = POLL_MAX;
    if (!n->irq)
        e100_irq(&k->c);
    for (; left && (f = e100_rx(&k->c)) != 0; left--) {
        eth_in(n, f, k->c.len);
        e100_rxdone(&k->c);
    }
    if (!left)
        net_work();
    if (n->irq)
        e100_unmask(&k->c);
    else
        e100_poll(&k->c);
}

static uint8_t *txbuf(struct netif *n)
{
    return e100_txbuf(&((struct card *)n)->c);
}

static void send(struct netif *n, uint32_t len)
{
    e100_send(&((struct card *)n)->c, (uint16_t)len);
}

static uint32_t link(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint16_t l = e100_link(&k->c);
    e1_reap(&k->c);
    if (k->old)
        e100_mcast(&k->c);
    n->tx_ok = k->c.tx_ok;
    n->tx_err = k->c.tx_err;
    n->rx_err = k->c.rx_err;
    return (l >> 8) * 10UL << 8 | (l & 3);
}

static uint8_t up(struct card *k)       /* Karte und Ringe von vorn */
{
    unsigned i;
    uint8_t r;
    e100_reset(&k->c);
    thread_sleep(1);
    for (i = 0; (r = e100_step(&k->c)) == E100_WAIT && i < 1000; i++)
        thread_sleep(1);
    return r;
}

static void restart(struct netif *n)
{
    struct card *k = (struct card *)n;
    e100_stop(&k->c);
    if (up(k) == E100_OK && n->irq)
        e100_unmask(&k->c);
}

void e100_probe(uint32_t loc)
{
    unsigned line = pci_enable(loc);
    uint32_t p;
    int io;
    uint64_t bar = pci_bar(loc, 1, &io);        /* 1: Ports, 0: Speicher */
    struct card *k = kmalloc(sizeof *k);
    uint8_t r;

    if (!k)
        return;
    memset(k, 0, sizeof *k);
    if (io && bar)
        k->c.io = (hwreg_t)bar;
    else if ((bar = pci_bar(loc, 0, &io)) != 0 && !io)
        k->c.io = (hwreg_t)hal_map_io(bar, 64);
    k->c.nrx = pmem_total_pages() >= 4000 ? 32 : 16;
    p = k->c.io ? page_alloc_run((E100_BUFSZ(k->c.nrx) + PAGE_SIZE - 1) >> PAGE_SHIFT)
                : NOPAGE;
    if (p == NOPAGE) {
        kfree(k);
        return;
    }
    k->c.mem = hal_p2v(p);
    k->c.phys = p;
    r = up(k);
    if (r != E100_OK) {
        kprintf("PRO/100: %s\n", r == E100_NOMAC ? "keine Adresse im EEPROM"
                                                 : "nimmt keine Befehle an");
        e100_stop(&k->c);
        return;
    }
    memcpy(k->n.mac, k->c.mac, 6);
    memcpy(k->n.name, "PRO/100", 8);
    k->n.irq = (uint8_t)line;
    k->n.io = k->c.io < 0x10000 ? (uint16_t)k->c.io : 0;
    k->n.win = k->c.nrx * 1460UL;
    k->n.poll = poll;
    k->n.txbuf = txbuf;
    k->n.send = send;
    k->n.link = link;
    k->n.restart = restart;
    k->old = (pci_read(loc, PCI_CLASS) & 0xFF) < 4;     /* 82557 */
    if (line) {
        k->h.fn = irq;
        k->h.arg = k;
        hal_irq_attach(line, &k->h);
    }
    dev_use("E100");
    if (netif_add(&k->n))
        e100_stop(&k->c);
}
