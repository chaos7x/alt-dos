/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VirtIO ueber PCI (virtio.c) */
#ifndef VIRTIO_H
#define VIRTIO_H

#include "pci.h"
#include "dma.h"

struct vdesc {                          /* so liest sie das Geraet */
    uint32_t addr, addr_hi, len;
    uint16_t flags, next;
};
#define VD_NEXT     1
#define VD_WRITE    2

struct vdev {
    volatile uint8_t *com, *isr, *cfg;  /* 1.0, com = 0: alte Fassung */
    uint64_t nfy;
    uint32_t mul;
    uint16_t io;                        /* alte Fassung: Ports */
    uint8_t dead;                       /* antwortete nicht mehr */
    struct irqwait w;
    void (*note)(void *arg);            /* [I] statt w.ev setzen */
    void *arg;
};

struct vbuf { uint32_t phys, len; int in; };    /* in: Geraet schreibt */

struct vq {
    struct vdev *d;
    volatile struct vdesc *desc;
    volatile uint16_t *avail, *used;
    volatile uint16_t *kick;            /* 1.0 */
    uint16_t n, qn, seen;
    uint8_t *extra;                     /* 192 Byte fuer Koepfe, */
    uint32_t extra_phys;                /* auf 64 ausgerichtet */
};

/* Reihenfolge: open, Queues anlegen, start. want: gewuenschte Merkmale 0-31,
 * danach die, die das Geraet auch kennt. 0 oder -1 */
int  virtio_open(struct vdev *d, uint32_t loc, uint32_t *want);
int  virtio_queue(struct vdev *d, unsigned qn, struct vq *q);
void virtio_start(struct vdev *d);
void virtio_stop(struct vdev *d);       /* zuruecksetzen: kein DMA mehr */
uint32_t virtio_cfg(struct vdev *d, unsigned off, unsigned size);
/* [T] Auftrag aus n Stuecken (erst die lesbaren) ausfuehren; einer zur
 * Zeit. 0 oder -1: keine Antwort, das Geraet ist abgemeldet */
int  virtio_run(struct vq *q, const struct vbuf *b, unsigned n);

/* Fuer Geraete mit vielen Auftraegen zugleich (vnet.c): die Kette ab head
 * uebergeben, danach einmal anklopfen */
void virtio_give(struct vq *q, unsigned head);
void virtio_kick(struct vq *q);
/* fertige Kette: head oder -1 */
int  virtio_done(struct vq *q, uint32_t *len);
static inline void virtio_quiet(struct vq *q, int on)   /* Interrupts nur */
{                                                       /* wenn on = 0 */
    q->avail[0] = (uint16_t)on;
    /* erst sichtbar machen, dann wird used gelesen */
    __asm__ volatile("lock; addl $0, (%%esp)" : : : "memory", "cc");
}

#endif
