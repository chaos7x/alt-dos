/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsame Huelle der Netzkarten, deren Kern in drivers/chip/ dem
 * Muster von netring.h (Busmaster) oder ne2000.h (NC_FIFO: der Rechner holt und
 * bringt jeden Rahmen selbst) folgt. In der 6.x: drivers/nethull.h, nethullp.h.
 *
 * Eine Treiberdatei setzt CARD (Typ), X(f) (Name im Kern) und NC_BUFSZ (Puffer der
 * Ringe), bindet die Datei ein und schreibt
 *   static int up(struct card *k)      zuruecksetzen und bis vor X(start), 0 = laeuft
 * danach card_new(), Karte fuellen, card_add(). NC_START(k): statt X(start), 0 = laeuft.
 * NC_CORK: der Kern sammelt Gesendetes (cork, X(push)). NC_ERR(c): die Karte steht und
 * muss neu anlaufen. */
#ifndef NETCARD_H
#define NETCARD_H
#include "pci.h"
#include "../net/net.h"
#include "hal_io.h"

struct card {
    struct netif n;                     /* muss vorn stehen */
    CARD c;
    uint8_t full;                       /* jemand wartet auf einen Puffer */
    struct irqh h;
#ifdef NC_FIFO
    uint8_t *rxb, *txb;                 /* halbe Seite je Richtung */
#endif
};

static int up(struct card *k);

#ifndef NC_START
#define NC_START(k) (X(start)(&(k)->c), 0)
#endif

static void irq(void *arg)
{
    struct card *k = arg;
    if (X(irq)(&k->c))
        net_kick(&k->n);
}

#ifdef NC_FIFO

#ifndef NC_TXFREE
#define NC_TXFREE(c) X(txfree)(c)
#endif
#define NC_SKIP 2                       /* IP-Kopf auf 4 Byte */

/* Datenport und Registerseiten gibt es nur einmal: solange wir daran arbeiten, ist
 * die Karte stumm */
static void mute(struct card *k)
{
    uint32_t f = hal_irq_save();
    X(mute)(&k->c);
    hal_irq_restore(f);
}

static void poll(struct netif *n)
{
    struct card *k = (struct card *)n;
    if (!n->irq)
        X(irq)(&k->c);
    /* jede Runde neu: geweckt wird poll nicht nur vom Interrupt, und eth_in kann
     * antworten, danach laesst send ihn wieder zu */
    while (mute(k), X(rx)(&k->c)) {
        X(copy)(&k->c, k->rxb + NC_SKIP);
        X(rxdone)(&k->c);               /* erst frei, dann verarbeiten */
        eth_in(n, k->rxb + NC_SKIP, k->c.len);
    }
    X(unmask)(&k->c, k->full);
}

static uint8_t *txbuf(struct netif *n)
{
    struct card *k = (struct card *)n;
    mute(k);
    k->full = !NC_TXFREE(&k->c);
    X(unmask)(&k->c, k->full);
    return k->full ? 0 : k->txb + NC_SKIP;
}

static void send(struct netif *n, uint32_t len)
{
    struct card *k = (struct card *)n;
    mute(k);
    X(send)(&k->c, k->txb + NC_SKIP, (uint16_t)len);
    X(unmask)(&k->c, k->full);
}

#define NC_CNT  k->c

#else

static void unmask(struct card *k)
{
    if (k->n.irq)
        X(unmask)(&k->c, k->full);
}

#ifdef NC_ERR
static void restart(struct netif *n);
#endif

#ifdef NC_CORK
static void push(struct netif *n) { X(push)(&((struct card *)n)->c); }
#endif

static void poll(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint8_t *f;
    unsigned left = POLL_MAX;
    if (!n->irq)
        X(irq)(&k->c);
    for (; left && (f = X(rx)(&k->c)) != 0; left--) {
        eth_in(n, f, k->c.r.len);
        X(rxdone)(&k->c);
    }
    if (!left)
        net_work();
#ifdef NC_ERR
    if (NC_ERR(&k->c)) {
        restart(n);
        return;
    }
#endif
    X(more)(&k->c);
    unmask(k);
}

static uint8_t *txbuf(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint8_t *b = X(txbuf)(&k->c);
    if (!b && !k->full) {
        k->full = 1;
        unmask(k);
    } else if (b)
        k->full = 0;
    return b;
}

static void send(struct netif *n, uint32_t len)
{
    X(send)(&((struct card *)n)->c, (uint16_t)len);
}

#define NC_CNT  k->c.r

#endif

static void restart(struct netif *n)
{
    struct card *k = (struct card *)n;
    X(stop)(&k->c);
    k->full = 0;
    if (up(k) || NC_START(k))
        return;
#ifndef NC_FIFO
    if (n->irq)
#endif
        X(unmask)(&k->c, 0);
}

static uint32_t link(struct netif *n)
{
    struct card *k = (struct card *)n;
    uint16_t l;
#ifdef NC_TICK
    if (NC_TICK(&k->c))
        restart(n);
#endif
#ifdef NC_FIFO
    mute(k);
#endif
    l = X(link)(&k->c);
    X(count)(&k->c);
#ifdef NC_FIFO
    X(unmask)(&k->c, k->full);
#endif
    n->tx_ok = NC_CNT.tx_ok;
    n->tx_err = NC_CNT.tx_err;
    n->rx_err = NC_CNT.rx_err;
    return (l >> 8) * 10UL << 8 | (l & 3);
}

static struct card *card_new(void)
{
    struct card *k = kmalloc(sizeof *k);
    if (k)
        memset(k, 0, sizeof *k);
    return k;
}

/* Die Adresse steht in n.mac, die Karte ist bis auf X(start) fertig. Puffer bleiben
 * auch im Fehlerfall: DMA ungewiss */
static int card_add(struct card *k, const char *name, const char *drv, unsigned line)
{
    unsigned i, o = 0;
    for (i = 0; i < 6; i++)
        o |= k->n.mac[i];
    if (!o || k->n.mac[0] & 1 || NC_START(k)) {
        kprintf("%s: %s\n", name, !o || k->n.mac[0] & 1 ? "keine Adresse im EEPROM"
                                                       : "antwortet nicht");
        X(stop)(&k->c);
        return -1;
    }
    ksnprintf(k->n.name, sizeof k->n.name, "%s", name);
    k->n.irq = (uint8_t)line;
    k->n.poll = poll;
    k->n.txbuf = txbuf;
    k->n.send = send;
    k->n.link = link;
    k->n.restart = restart;
#ifdef NC_CORK
    k->n.push = push;
    k->c.cork = 1;
#endif
    if (line) {
        k->h.fn = irq;
        k->h.arg = k;
        pci_irqs |= (uint16_t)(1U << line);     /* auch fuer Tonkarten vergeben */
        hal_irq_attach(line, &k->h);
    }
    if (drv)
        dev_use(drv);
    if (netif_add(&k->n)) {
        X(stop)(&k->c);
        return -1;
    }
    net_kick(&k->n);                    /* poll laesst den Interrupt zu */
    return 0;
}

#ifdef NC_FIFO

/* gesteckte Leitung finden: die Karte zieht, beide Steuerungen zeigen es */
static unsigned pending(void)
{
    outb(0x20, 0x0A);
    outb(0xA0, 0x0A);
    return inb(0x20) | (unsigned)inb(0xA0) << 8;
}
static unsigned find_irq(struct card *k, void (*on)(struct card *), void (*off)(struct card *))
{
    uint32_t f = hal_irq_save();
    unsigned i, was = 0, now = 0, n = 0;
    for (i = 0; i < 200; i++)
        was |= pending();
    on(k);
    for (i = 0; i < 20000 && !now; i++)
        now = pending() & ~was & ~0x0107u;
    off(k);
    hal_irq_restore(f);
    for (i = 3; i < 16; i++)
        if (now >> i & 1)
            n = n ? 99 : i;
    return n == 99 ? 0 : n;
}

static int fifo_buf(struct card *k)
{
    uint32_t p = page_alloc();
    if (p == NOPAGE)
        return -1;
    k->rxb = hal_p2v(p);
    k->txb = k->rxb + PAGE_SIZE / 2;
    return 0;
}

#else

/* weiteres Stueck fuer die Ringe; 0 = kein Speicher am Stueck */
static inline uint8_t *card_more(uint32_t n, uint32_t *phys)
{
    uint32_t p = page_alloc_run((n + PAGE_SIZE - 1) >> PAGE_SHIFT);
    if (p == NOPAGE)
        return 0;
    *phys = p;
    return hal_p2v(p);
}

/* PCI-Karte: Ports aus BAR 0, Puffer holen, card.io setzen. 0 = geht nicht */
static struct card *card_pci(uint32_t loc, unsigned *line)
{
    struct card *k;
    uint32_t p;
    int io;
    uint64_t bar;
    *line = pci_enable(loc);
    bar = pci_bar(loc, 0, &io);
#ifdef NC_MEM                           /* Register nur im Speicher */
#ifndef NC_REG
#define NC_REG  reg
#endif
    if (!bar || io || !(k = card_new()))
        return 0;
    k->c.NC_REG = hal_map_io(bar, NC_MEM);
    p = k->c.NC_REG ? page_alloc_run((NC_BUFSZ + PAGE_SIZE - 1) >> PAGE_SHIFT) : NOPAGE;
#else
    if (!bar || !io || !(k = card_new()))
        return 0;
    k->c.io = (hwreg_t)bar;
    k->n.io = (uint16_t)bar;
    p = page_alloc_run((NC_BUFSZ + PAGE_SIZE - 1) >> PAGE_SHIFT);
#endif
    if (p == NOPAGE) {
        kfree(k);
        return 0;
    }
    k->c.r.mem = hal_p2v(p);
    k->c.r.phys = p;
#ifndef NC_WIN
#define NC_WIN  (NR_RX * 1460UL)
#endif
    k->n.win = NC_WIN;
    return k;
}

#endif
#endif
