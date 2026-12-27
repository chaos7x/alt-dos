/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VirtIO ueber PCI: Anmelden, Warteschlangen, Auftraege
 *
 * Nach der VirtIO-Spezifikation 1.0 (4.1), Erfahrungen aus drivers/virtio.h
 * der 6.x. Bevorzugt wird die Schnittstelle 1.0: Dort darf eine Schlange
 * klein sein und passt samt Koepfen in eine Seite. Die alte (Ports, BAR 0)
 * dient Geraeten ohne 1.0 und solchen, deren Register ausser Reichweite
 * liegen; ihre Schlange kostet zwei oder drei Seiten am Stueck. */
#include "virtio.h"
#include "hal_io.h"

#define VS_ACK      1
#define VS_DRIVER   2
#define VS_OK       4
#define VS_FEATURES 8
#define VS_FAILED   128

/* Ports der alten Fassung */
#define L_HF        0x00
#define L_GF        0x04
#define L_QPAGE     0x08
#define L_QSIZE     0x0C
#define L_QSEL      0x0E
#define L_KICK      0x10
#define L_STATUS    0x12
#define L_ISR       0x13
#define L_CFG       0x14                /* ohne MSI-X */

/* gemeinsame Register, 1.0 */
#define C_HFSEL     0x00
#define C_HF        0x04
#define C_GFSEL     0x08
#define C_GF        0x0C
#define C_STATUS    0x14
#define C_QSEL      0x16
#define C_QSIZE     0x18
#define C_QON       0x1C
#define C_QNFY      0x1E
#define C_QDESC     0x20
#define C_QAVAIL    0x28
#define C_QUSED     0x30

#define M8(p)   (*(volatile uint8_t *)(p))
#define M16(p)  (*(volatile uint16_t *)(p))
#define M32(p)  (*(volatile uint32_t *)(p))

static void set_status(struct vdev *d, uint8_t s)
{
    if (d->com)
        M8(d->com + C_STATUS) = s;
    else
        outb((uint16_t)(d->io + L_STATUS), s);
}

static uint8_t get_status(struct vdev *d)
{
    return d->com ? M8(d->com + C_STATUS) : inb((uint16_t)(d->io + L_STATUS));
}

static void virtio_irq(void *arg)
{
    struct vdev *d = arg;               /* Lesen quittiert */
    if ((d->isr ? M8(d->isr) : inb((uint16_t)(d->io + L_ISR))) & 1) {
        if (d->note)
            d->note(d->arg);
        else
            event_set(&d->w.ev);
    }
}

uint32_t virtio_cfg(struct vdev *d, unsigned off, unsigned size)
{
    uint16_t p = (uint16_t)(d->io + L_CFG + off);
    if (!d->com)
        return size == 4 ? inl(p) : size == 2 ? inw(p) : inb(p);
    return size == 4 ? M32(d->cfg + off) : size == 2 ? M16(d->cfg + off)
                                                     : M8(d->cfg + off);
}

/* 1.0: die Bereiche stehen in den Faehigkeiten (Kennung 09h) */
static void find_modern(struct vdev *d, uint32_t loc)
{
    volatile uint8_t *at[5] = { 0, 0, 0, 0, 0 };
    unsigned c, n, typ, bar;
    int io;

    for (n = 0, c = pci_cap(loc, 0); c && n < 48; n++, c = pci_cap(loc, c)) {
        uint32_t v = pci_read(loc, c), len;
        uint64_t base;
        typ = v >> 24;
        bar = pci_read(loc, c + 4) & 0xFF;
        if ((v & 0xFF) != 9 || !typ || typ > 4 || bar > 5 || at[typ] ||
            (typ == 2 && d->nfy))
            continue;
        base = pci_bar(loc, bar, &io);
        if (io || !base)
            continue;
        base += pci_read(loc, c + 8);
        len = pci_read(loc, c + 12);
        if (typ == 2) {                 /* eingeblendet je Schlange */
            d->nfy = base;
            d->mul = pci_read(loc, c + 16);
        } else if (len)
            at[typ] = hal_map_io(base, len < 4096 ? len : 4096);
    }
    if (at[1] && d->nfy && at[3] && at[4]) {
        d->com = at[1];
        d->isr = at[3];
        d->cfg = at[4];
    }
}

void virtio_stop(struct vdev *d)
{
    unsigned i;
    set_status(d, 0);
    for (i = 0; i < 100 && get_status(d); i++)
        thread_sleep(1);
}

int virtio_open(struct vdev *d, uint32_t loc, uint32_t *want)
{
    unsigned irq = pci_enable(loc);
    uint64_t p;
    int io;

    find_modern(d, loc);
    if (!d->com) {
        p = pci_bar(loc, 0, &io);
        if (!io || !p) {
            kprintf("VirtIO (PCI %02x:%02x): Register nicht erreichbar\n",
                    (unsigned)(loc >> 8), (unsigned)(loc >> 3 & 31));
            return -1;
        }
        d->io = (uint16_t)p;
    }
    virtio_stop(d);
    irqwait_init(&d->w, irq, virtio_irq, d);
    set_status(d, VS_ACK);
    set_status(d, VS_ACK | VS_DRIVER);
    if (!d->com) {
        *want &= inl((uint16_t)(d->io + L_HF));
        outl((uint16_t)(d->io + L_GF), *want);
        return 0;
    }
    M32(d->com + C_HFSEL) = 0;
    *want &= M32(d->com + C_HF);
    M32(d->com + C_GFSEL) = 0;
    M32(d->com + C_GF) = *want;
    M32(d->com + C_GFSEL) = 1;
    M32(d->com + C_GF) = 1;             /* VIRTIO_F_VERSION_1 */
    set_status(d, VS_ACK | VS_DRIVER | VS_FEATURES);
    if (get_status(d) & VS_FEATURES)
        return 0;
    set_status(d, VS_FAILED);
    return -1;
}

int virtio_queue(struct vdev *d, unsigned qn, struct vq *q)
{
    uint32_t phys, avail, used, extra, pages = 1, n;
    uint8_t *p;

    if (d->com) {
        M16(d->com + C_QSEL) = (uint16_t)qn;
        n = M16(d->com + C_QSIZE);
        if (n > 64)
            M16(d->com + C_QSIZE) = (uint16_t)(n = 64);
    } else {
        outw((uint16_t)(d->io + L_QSEL), (uint16_t)qn);
        n = inw((uint16_t)(d->io + L_QSIZE));
    }
    if (n < DMA_SEGS + 4 || n > 1024 || n & (n - 1))
        return -1;
    avail = n * 16;
    used = avail + 6 + n * 2 + 3;
    if (!d->com)                        /* dort liegt er auf eigener Seite */
        used += PAGE_SIZE - 4;
    used &= d->com ? ~3UL : ~(PAGE_SIZE - 1);
    extra = (used + 6 + n * 8 + 63) & ~63UL;
    pages = (extra + 192 + PAGE_SIZE - 1) >> PAGE_SHIFT;
    phys = page_alloc_run(pages);
    if (phys == NOPAGE)
        return -1;
    p = hal_p2v(phys);
    memset(p, 0, pages << PAGE_SHIFT);
    q->d = d;
    q->qn = (uint16_t)qn;
    q->n = (uint16_t)n;
    q->desc = (volatile struct vdesc *)p;
    q->avail = (volatile uint16_t *)(p + avail);
    q->used = (volatile uint16_t *)(p + used);
    q->extra = p + extra;
    q->extra_phys = phys + extra;
    if (!d->com) {
        outl((uint16_t)(d->io + L_QPAGE), phys >> PAGE_SHIFT);
        return 0;
    }
    q->kick = hal_map_io(d->nfy + M16(d->com + C_QNFY) * d->mul, 2);
    if (!q->kick)
        return -1;                      /* die Seite bleibt liegen */
    M32(d->com + C_QDESC) = phys;
    M32(d->com + C_QDESC + 4) = 0;
    M32(d->com + C_QAVAIL) = phys + avail;
    M32(d->com + C_QAVAIL + 4) = 0;
    M32(d->com + C_QUSED) = phys + used;
    M32(d->com + C_QUSED + 4) = 0;
    M16(d->com + C_QON) = 1;
    return 0;
}

void virtio_start(struct vdev *d)
{
    set_status(d, VS_ACK | VS_DRIVER | VS_OK | (d->com ? VS_FEATURES : 0));
}

void virtio_give(struct vq *q, unsigned head)
{
    /* x86 schreibt in dieser Reihenfolge */
    q->avail[2 + (q->avail[1] & (q->n - 1))] = (uint16_t)head;
    q->avail[1] = (uint16_t)(q->avail[1] + 1);
}

void virtio_kick(struct vq *q)
{
    __asm__ volatile("lock; addl $0, (%%esp)" : : : "memory", "cc");
    if (q->used[0] & 1)
        return;                         /* er sieht von selbst nach */
    if (q->kick)
        *q->kick = q->qn;
    else
        outw((uint16_t)(q->d->io + L_KICK), q->qn);
}

int virtio_done(struct vq *q, uint32_t *len)
{
    volatile uint32_t *e;
    if (q->used[1] == q->seen)
        return -1;
    e = (volatile uint32_t *)(q->used + 2) + (q->seen & (q->n - 1)) * 2;
    q->seen++;
    *len = e[1];
    return (int)(e[0] & (q->n - 1));
}

static int done(void *arg)
{
    struct vq *q = arg;
    return q->used[1] != q->seen;
}

int virtio_run(struct vq *q, const struct vbuf *b, unsigned n)
{
    struct vdev *d = q->d;
    unsigned i;

    if (d->dead)
        return -1;
    for (i = 0; i < n; i++) {
        q->desc[i].addr = b[i].phys;
        q->desc[i].len = b[i].len;
        q->desc[i].flags = (uint16_t)((b[i].in ? VD_WRITE : 0) |
                                      (i + 1 < n ? VD_NEXT : 0));
        q->desc[i].next = (uint16_t)(i + 1);
    }
    event_reset(&d->w.ev);
    virtio_give(q, 0);                  /* Kopf der Kette ist immer 0 */
    virtio_kick(q);
    /* Der Wirt meldet Fehler selbst; schweigt er, haengt sein Speicher */
    if (irqwait(&d->w, done, q, 120000)) {
        kprintf("VirtIO: Gerät antwortet nicht mehr, abgemeldet\n");
        d->dead = 1;
        virtio_stop(d);                 /* erst dann gehoeren die Seiten */
        return -1;                      /* wieder uns */
    }
    q->seen++;
    return 0;
}
