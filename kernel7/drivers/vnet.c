/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VirtIO-Netzkarte (virtio-net)
 *
 * VirtIO 1.0, 5.1, und die alte Fassung; ohne Merkmale wie Pruefsummen durch
 * den Wirt oder grosse Rahmen. Vor jedem Rahmen steht ein Kopf, der hier immer
 * leer ist. Gesendetes meldet das Geraet nur, wenn alle Puffer unterwegs
 * waren: sonst sieht txbuf selbst nach. */
#include "virtio.h"
#include "../net/net.h"

#define NRX     16
#define NTX     8
#define BUF     2048                    /* zwei je Seite */
#define HDR     4                       /* Kopf im Puffer */
#define FRAME   18                      /* Rahmen: IP-Kopf liegt auf 32 */

#define F_MAC       (1UL << 5)
#define F_STATUS    (1UL << 16)

struct vnet {
    struct netif n;                     /* muss vorn stehen */
    struct vdev d;
    struct vq rx, tx;
    uint32_t feat;
    uint8_t held;                       /* Gesendetes noch nicht gemeldet */
    uint32_t free;                      /* Sendepuffer, 1 Bit je */
    uint8_t *rxb[NRX / 2], *txb[NTX / 2];
};

static uint8_t *buf(uint8_t *const *pg, unsigned i)
{
    return pg[i / 2] + (i & 1) * BUF;
}

static void vnet_note(void *arg)
{
    struct vnet *v = arg;
    virtio_quiet(&v->rx, 1);            /* bis poll fertig ist */
    net_kick(&v->n);
}

static void vnet_poll(struct netif *n)
{
    struct vnet *v = (struct vnet *)n;
    uint32_t len, hdr = v->d.com ? 12 : 10;
    int i, some = 0;
    unsigned left = POLL_MAX;

    for (;;) {
        while (left && (i = virtio_done(&v->rx, &len)) >= 0) {
            left--;
            some = 1;
            i /= 2;
            if (i < NRX && len > hdr && len - hdr <= BUF - FRAME)
                eth_in(n, buf(v->rxb, (unsigned)i) + FRAME, len - hdr);
            else
                n->rx_err++;
            virtio_give(&v->rx, (unsigned)i * 2);
        }
        virtio_quiet(&v->rx, 0);
        if (v->rx.used[1] == v->rx.seen)
            break;                      /* kam nichts mehr dazwischen */
        if (!left) {
            net_work();
            break;
        }
        virtio_quiet(&v->rx, 1);
    }
    if (some)
        virtio_kick(&v->rx);
}

static void vnet_push(struct netif *n)
{
    struct vnet *v = (struct vnet *)n;
    if (v->held)
        virtio_kick(&v->tx);
    v->held = 0;
}

static uint8_t *vnet_txbuf(struct netif *n)
{
    struct vnet *v = (struct vnet *)n;
    uint32_t len;
    int i, again;

    for (again = 0; !v->free && again < 2; again++) {
        virtio_quiet(&v->tx, !again);   /* beim zweiten Mal: melden */
        while ((i = virtio_done(&v->tx, &len)) >= 0)
            v->free |= 1UL << i / 2;
    }
    if (!v->free) {
        vnet_push(n);
        return 0;
    }
    if (again)
        virtio_quiet(&v->tx, 1);
    return buf(v->txb, (unsigned)__builtin_ctz(v->free)) + FRAME;
}

static void vnet_send(struct netif *n, uint32_t len)
{
    struct vnet *v = (struct vnet *)n;
    unsigned i = (unsigned)__builtin_ctz(v->free);
    v->free &= v->free - 1;
    v->tx.desc[i * 2 + 1].len = len;
    virtio_give(&v->tx, i * 2);
    v->held = 1;
    n->tx_ok++;
}

static uint32_t vnet_link(struct netif *n)
{
    struct vnet *v = (struct vnet *)n;
    if (v->feat & F_STATUS && !(virtio_cfg(&v->d, 6, 2) & 1))
        return 0;
    return 1000UL << 8 | NKNF_LINK | NKNF_FULL;
}

/* je Puffer zwei Glieder, Kopf und Rahmen: die alte Fassung will es so */
static int fill(struct vnet *v, struct vq *q, uint8_t **pg, unsigned n, int in)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        volatile struct vdesc *d = &q->desc[i * 2];
        uint32_t p;
        if (!(i & 1)) {
            p = page_alloc();
            if (p == NOPAGE)
                return -1;
            pg[i / 2] = hal_p2v(p);
            memset(pg[i / 2], 0, PAGE_SIZE);
        }
        p = hal_v2p(buf(pg, i));
        d[0].addr = p + HDR;
        d[0].len = v->d.com ? 12 : 10;
        d[0].flags = (uint16_t)(VD_NEXT | (in ? VD_WRITE : 0));
        d[0].next = (uint16_t)(i * 2 + 1);
        d[1].addr = p + FRAME;
        d[1].len = BUF - FRAME;
        d[1].flags = in ? VD_WRITE : 0;
        if (in)
            virtio_give(q, i * 2);
    }
    return 0;
}

void vnet_probe(uint32_t loc)
{
    struct vnet *v = kmalloc(sizeof *v);
    unsigned i;

    if (!v)
        return;
    memset(v, 0, sizeof *v);
    v->feat = F_MAC | F_STATUS;
    v->d.note = vnet_note;
    v->d.arg = v;
    if (virtio_open(&v->d, loc, &v->feat))
        return;
    if (virtio_queue(&v->d, 0, &v->rx) || virtio_queue(&v->d, 1, &v->tx) ||
        fill(v, &v->rx, v->rxb, NRX, 1) || fill(v, &v->tx, v->txb, NTX, 0)) {
        virtio_stop(&v->d);
        return;                         /* v bleibt: der IRQ haengt daran */
    }
    v->free = (1UL << NTX) - 1;
    virtio_quiet(&v->tx, 1);
    if (v->feat & F_MAC)
        for (i = 0; i < 6; i++)
            v->n.mac[i] = (uint8_t)virtio_cfg(&v->d, i, 1);
    else {
        rnd_get(v->n.mac, 6);           /* selbst vergeben */
        v->n.mac[0] = (uint8_t)((v->n.mac[0] & 0xFC) | 2);
    }
    memcpy(v->n.name, "VirtIO", 7);
    v->n.irq = v->d.w.poll ? 0 : (uint8_t)(pci_read(loc, PCI_IRQ));
    v->n.io = v->d.io;
    v->n.win = 0xFFFFFFFFUL;              /* der Wirt haelt zurueck, was nicht */
    v->n.poll = vnet_poll;              /* passt */
    v->n.txbuf = vnet_txbuf;
    v->n.send = vnet_send;
    v->n.push = vnet_push;
    v->n.link = vnet_link;
    virtio_start(&v->d);
    virtio_kick(&v->rx);
    dev_use("VIONET");
    if (netif_add(&v->n))
        virtio_stop(&v->d);
}
