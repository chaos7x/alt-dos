/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Realtek RTL8139: Huelle um den Kartenkern, den sich 6.x und
 * 7.x teilen (drivers/chip/rtl8139.h) */
#include "pci.h"
#include "../net/net.h"
#include "../../drivers/chip/rtl8139.h"

struct card {
    struct netif n;                     /* muss vorn stehen */
    struct rtl c;
    uint8_t full;                       /* jemand wartet auf einen Puffer */
    struct irqh h;
};

static void irq(void *arg)
{
    struct card *k = arg;
    if (rtl_irq(&k->c))
        net_kick(&k->n);
}

static void unmask(struct card *k)
{
    if (k->n.irq)
        rtl_unmask(&k->c, k->full);
}

static void poll(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint8_t *f;
    unsigned left = POLL_MAX;
    if (!n->irq)
        rtl_irq(&k->c);
    for (; left && (f = rtl_rx(&k->c)) != 0; left--) {
        eth_in(n, f, k->c.len);
        rtl_rxdone(&k->c);
    }
    if (!left)
        net_work();
    unmask(k);
}

static uint8_t *txbuf(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint8_t *b = rtl_txbuf(&k->c);
    if (!b && !k->full) {
        k->full = 1;
        unmask(k);
    } else if (b)
        k->full = 0;
    return b;
}

static void send(struct netif *n, uint32_t len)
{
    rtl_send(&((struct card *)n)->c, (uint16_t)len);
}

static uint32_t link(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint16_t l = rtl_link(&k->c);
    rtl_count(&k->c);
    n->tx_ok = k->c.tx_ok;
    n->tx_err = k->c.tx_err;
    n->rx_err = k->c.rx_err;
    return (l >> 8) * 10UL << 8 | (l & 3);
}

/* Karte und Ringe von vorn. 0 = laeuft */
static int up(struct card *k)
{
    unsigned i;
    rtl_reset(&k->c);
    for (i = 0; i < 100 && !rtl_ready(&k->c); i++)
        thread_sleep(1);
    if (i == 100)
        return -1;
    rtl_start(&k->c);
    return 0;
}

static void restart(struct netif *n)
{
    struct card *k = (struct card *)n;
    rtl_stop(&k->c);
    k->full = 0;
    if (!up(k))
        unmask(k);
}

void rtl_probe(uint32_t loc)
{
    unsigned line = pci_enable(loc), i;
    uint32_t p;
    int io;
    uint64_t bar = pci_bar(loc, 0, &io);
    struct card *k = kmalloc(sizeof *k);

    if (!k)
        return;
    memset(k, 0, sizeof *k);
    k->c.io = io ? (hwreg_t)bar : bar ? (hwreg_t)hal_map_io(bar, 256) : 0;
    k->c.rxk = pmem_total_pages() >= 4000 ? 32 : 16;
    p = k->c.io ? page_alloc_run((RTL_BUFSZ(k->c.rxk) + PAGE_SIZE - 1) >> PAGE_SHIFT)
                : NOPAGE;
    if (p == NOPAGE) {
        kfree(k);
        return;
    }
    k->c.mem = hal_p2v(p);
    k->c.phys = p;
    memset(k->c.mar, 0xFF, 8);
    if (up(k)) {
        kprintf("RTL8139: antwortet nicht\n");
        return;                         /* Puffer bleiben: DMA ungewiss */
    }
    for (i = 0; i < 6; i++)
        k->n.mac[i] = rtl_mac(&k->c, i);
    k->n.restart = restart;
    memcpy(k->n.name, "RTL8139", 8);
    k->n.irq = (uint8_t)line;
    k->n.io = io ? (uint16_t)bar : 0;
    k->n.win = k->c.rxk * 896UL;        /* 7/8: Koepfe */
    k->n.poll = poll;
    k->n.txbuf = txbuf;
    k->n.send = send;
    k->n.link = link;
    if (line) {
        k->h.fn = irq;
        k->h.arg = k;
        hal_irq_attach(line, &k->h);
    }
    dev_use("RTL8139");
    if (netif_add(&k->n))
        rtl_stop(&k->c);
}
