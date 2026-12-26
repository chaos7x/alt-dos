/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Teil der Platten mit DMA (dma.h) */
#include "dma.h"

void irqwait_init(struct irqwait *w, unsigned irq, void (*fn)(void *),
                  void *arg)
{
    event_init(&w->ev, WO_AUTO, 0);
    w->poll = !irq;
    w->miss = 0;
    if (irq) {
        w->h.fn = fn;
        w->h.arg = arg;
        hal_irq_attach(irq, &w->h);
    }
}

int irqwait(struct irqwait *w, int (*done)(void *), void *arg, uint32_t ms)
{
    uint64_t end = hal_clock() + hal_ms(ms);
    unsigned spin = 0;

    while (!done(arg)) {
        if (hal_clock() > end)
            return -1;
        if (w->poll) {                  /* die meisten sind gleich fertig */
            if (++spin < 200)
                thread_yield();
            else
                thread_sleep(1);
        } else if (wait_one(&w->ev, 20) != WAIT_TIMEOUT)
            w->miss = 0;
        else if (done(arg) && ++w->miss == 3) {
            w->poll = 1;
            kprintf("PCI: Interrupt bleibt aus, Abfrage statt Interrupt\n");
        }
    }
    return 0;
}

static int xfer(struct blkdev *b, int op, uint32_t lba, uint32_t n,
                void *const *pg, uint32_t sec)
{
    struct dmadev *d = (struct dmadev *)b;
    struct dmaseg s[DMA_SEGS];
    int r = 0;

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(d->lock);
    while (n && !r) {
        uint32_t k = 0, ns = 0, m, p, tries = 0;
        while (k < n && k < d->maxsec) {
            uint32_t at = sec + k, o = at & 7;
            m = 8 - o;
            if (m > n - k)
                m = n - k;
            if (m > d->maxsec - k)
                m = d->maxsec - k;
            p = hal_v2p(pg[at >> 3]) + o * 512;
            if (ns && s[ns - 1].phys + s[ns - 1].len == p)
                s[ns - 1].len += m * 512;
            else if (ns == d->maxseg)
                break;
            else {
                s[ns].phys = p;
                s[ns++].len = m * 512;
            }
            k += m;
        }
        while ((r = d->go(d, op, lba, k, s, ns)) != 0 && ++tries < 3)
            ;
        if (r) {
            kprintf("%s: ab Sektor %u nicht %s (Fehler %02x)\n", b->name,
                    (unsigned)lba, op == D_READ ? "lesbar" : "beschreibbar",
                    d->err);
            r = NK_E_IO;
        }
        lba += k;
        sec += k;
        n -= k;
    }
    mutex_unlock(d->lock);
    return r;
}

static int dma_read(struct blkdev *b, uint32_t lba, uint32_t n,
                    void *const *pg, uint32_t sec)
{
    return xfer(b, D_READ, lba, n, pg, sec);
}

static int dma_write(struct blkdev *b, uint32_t lba, uint32_t n,
                     void *const *pg, uint32_t sec)
{
    return xfer(b, D_WRITE, lba, n, pg, sec);
}

static int dma_flush(struct blkdev *b)
{
    struct dmadev *d = (struct dmadev *)b;
    int r;
    mutex_lock(d->lock);
    r = d->go(d, D_FLUSH, 0, 0, 0, 0);
    mutex_unlock(d->lock);
    return r ? NK_E_IO : 0;
}

void dma_add(struct dmadev *d, uint64_t sectors, const char *what)
{
    d->b.read = dma_read;
    d->b.write = dma_write;
    d->b.flush = dma_flush;
    d->b.sectors = sectors >> 32 ? 0xFFFFFFFFUL : (uint32_t)sectors;
    kprintf("%s: %s, %u MB%s%s\n", d->b.name, what,
            (unsigned)(sectors >> 11), d->b.ro ? ", nur lesbar" : "",
            sectors >> 32 ? ", davon 2 TB nutzbar" : "");
    blk_add(&d->b);
}
