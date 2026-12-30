/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VirtIO-Platte (virtio-blk, Spezifikation 1.0, Abschnitt 5.2) */
#include "virtio.h"

#define F_SEG_MAX   (1UL << 2)
#define F_RO        (1UL << 5)
#define F_BLK_SIZE  (1UL << 6)
#define F_FLUSH     (1UL << 9)

struct vblk {
    struct dmadev m;                    /* muss vorn stehen */
    struct mutex lock;
    struct vdev d;
    struct vq q;
    uint8_t flush;
};

struct head { uint32_t type, prio, lba, lba_hi; uint8_t status; };

static int go(struct dmadev *m, int op, uint64_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns)
{
    struct vblk *k = (struct vblk *)m;
    volatile struct head *h = (volatile struct head *)k->q.extra;
    struct vbuf b[DMA_SEGS + 2];
    unsigned i;

    (void)n;
    if (op == D_FLUSH && !k->flush)
        return 0;                       /* der Wirt schreibt sofort durch */
    h->type = op == D_READ ? 0 : op == D_WRITE ? 1 : 4;
    lba <<= m->b.ss;                    /* zaehlt hier immer zu 512 */
    h->lba = (uint32_t)lba;
    h->lba_hi = (uint32_t)(lba >> 32);
    h->status = 0xFF;
    b[0].phys = k->q.extra_phys;
    b[0].len = 16;
    b[0].in = 0;
    for (i = 0; i < ns; i++) {
        b[i + 1].phys = s[i].phys;
        b[i + 1].len = s[i].len;
        b[i + 1].in = op == D_READ;
    }
    b[ns + 1].phys = k->q.extra_phys + 16;
    b[ns + 1].len = 1;
    b[ns + 1].in = 1;
    i = virtio_run(&k->q, b, ns + 2) ? 0xFF : h->status;
    m->err = (uint8_t)i;
    return i ? -1 : 0;
}

void vblk_probe(uint32_t loc)
{
    static uint8_t count;
    struct vblk *k = kmalloc(sizeof *k);
    uint32_t f = F_SEG_MAX | F_RO | F_BLK_SIZE | F_FLUSH, seg = DMA_SEGS, bs;

    if (!k)
        return;
    memset(k, 0, sizeof *k);            /* bleibt: der IRQ zeigt darauf */
    if (virtio_open(&k->d, loc, &f))
        return;
    bs = f & F_BLK_SIZE ? virtio_cfg(&k->d, 20, 4) : 512;
    if (f & F_SEG_MAX && virtio_cfg(&k->d, 12, 4) < seg)
        seg = virtio_cfg(&k->d, 12, 4);
    if (dma_ssize(&k->m, bs) || !seg || virtio_queue(&k->d, 0, &k->q)) {
        kprintf(k->m.b.ss > 3 ? "VirtIO: Platte mit %u Byte je Sektor geht "
                "nicht\n" : "VirtIO: Platte nicht nutzbar\n", (unsigned)bs);
        virtio_stop(&k->d);
        return;
    }
    virtio_start(&k->d);
    mutex_init(&k->lock);
    k->flush = (f & F_FLUSH) != 0;
    k->m.lock = &k->lock;
    k->m.maxsec = 128;
    k->m.maxseg = (uint8_t)seg;
    k->m.go = go;
    k->m.b.ro = (f & F_RO) != 0;
    ksnprintf(k->m.b.name, sizeof k->m.b.name, "VirtIO %u", count++);
    dev_use("VIOBLK");
    dma_add(&k->m, (virtio_cfg(&k->d, 0, 4) |
                    (uint64_t)virtio_cfg(&k->d, 4, 4) << 32) >> k->m.b.ss,
            k->d.com ? "virtio-blk 1.0" : "virtio-blk");
}
