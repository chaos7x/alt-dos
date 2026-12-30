/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Teil der Platten mit DMA (dma.h) und die
 * CD-Laufwerke darauf */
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

static int send(struct dmadev *d, int op, uint64_t lba, uint32_t n,
                const struct dmaseg *s, unsigned ns)
{
    struct blkdev *b = &d->b;
    int r, tries = 0;

    while ((r = b->changed ? -1 : d->go(d, op, lba >> b->ss, n >> b->ss, s, ns)) != 0 &&
           !b->changed && ++tries < 3)
        ;
    if (!r)
        return 0;
    if (!b->changed && (op != D_READ || !b->quiet))     /* sonst: anderer oder kein */
        kprintf("%s: ab Sektor %llu nicht %s (Fehler %02x)\n", b->name,    /* Datentraeger */
                lba >> b->ss, op == D_READ ? "lesbar" : "beschreibbar", d->err);
    return NK_E_IO;
}

/* Ein Stueck eines groesseren Sektors: ganz lesen, zum Schreiben aendern und
 * zurueck. *n: so weit kommt es */
static int edge(struct dmadev *d, int op, uint64_t lba, uint32_t *n,
                void *const *pg, uint32_t sec)
{
    uint32_t all = 1UL << d->b.ss, o = (uint32_t)lba & (all - 1), i;
    struct dmaseg s = { hal_v2p(d->edge), all * 512 };
    int r;

    if (*n > all - o)
        *n = all - o;
    r = send(d, D_READ, lba - o, all, &s, 1);
    if (r)
        return r;
    for (i = 0; i < *n; i++) {
        uint8_t *p = (uint8_t *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512;
        uint8_t *q = (uint8_t *)d->edge + (o + i) * 512;
        memcpy(op == D_READ ? p : q, op == D_READ ? q : p, 512);
    }
    return op == D_READ ? 0 : send(d, D_WRITE, lba - o, all, &s, 1);
}

static int xfer(struct blkdev *b, int op, uint64_t lba, uint32_t n,
                void *const *pg, uint32_t sec)
{
    struct dmadev *d = (struct dmadev *)b;
    struct dmaseg s[DMA_SEGS];
    uint32_t part = (1UL << b->ss) - 1;
    int r = 0;

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(d->lock);
    while (n && !r) {
        uint32_t k = 0, ns = 0, m, p, end = n & ~part;
        if (part && (!end || (lba | sec) & part)) {
            k = n;
            r = edge(d, op, lba, &k, pg, sec);
            end = 0;                    /* mehr nicht in dieser Runde */
        }
        while (k < end && k < d->maxsec) {
            uint32_t at = sec + k, o = at & 7;
            m = 8 - o;
            if (m > end - k)
                m = end - k;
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
        if (ns)
            r = send(d, op, lba, k, s, ns);
        lba += k;
        sec += k;
        n -= k;
    }
    mutex_unlock(d->lock);
    return r;
}

static int dma_read(struct blkdev *b, uint64_t lba, uint32_t n,
                    void *const *pg, uint32_t sec)
{
    return xfer(b, D_READ, lba, n, pg, sec);
}

static int dma_write(struct blkdev *b, uint64_t lba, uint32_t n,
                     void *const *pg, uint32_t sec)
{
    return xfer(b, D_WRITE, lba, n, pg, sec);
}

static int dma_flush(struct blkdev *b)
{
    struct dmadev *d = (struct dmadev *)b;
    int r, tries = 0;
    mutex_lock(d->lock);
    /* Keine Antwort: noch einmal. Meldet die Platte selbst einen Fehler, ist
     * etwas verloren, und ein zweites Mal hiesse es vielleicht "gut" */
    while ((r = d->go(d, D_FLUSH, 0, 0, 0, 0)) != 0 && d->err == 0xFF &&
           !b->changed && ++tries < 3)
        ;
    mutex_unlock(d->lock);
    return r ? NK_E_IO : 0;
}

static void setup(struct dmadev *d)
{
    d->b.read = dma_read;
    d->b.write = dma_write;
    d->b.flush = dma_flush;
}

/* --- CD-Laufwerke ------------------------------------------------------- */

/* Paket schicken, notfalls nach dem Grund eines Fehlers fragen. Laufwerk
 * gesperrt; n Byte Antwort in c->buf */
static int packet(struct cdrom *c, const uint8_t *cdb, const struct dmaseg *s,
                  unsigned ns, uint32_t ms)
{
    static const uint8_t ask[12] = { 3, 0, 0, 0, 18 };  /* REQUEST SENSE */
    struct dmaseg a = { hal_v2p(c->buf), 18 };
    int r;

    c->sense = 0;
    r = c->packet(c, cdb, s, ns, ms);
    if (r == 1 && c->sense) {
        if (c->packet(c, ask, &a, 1, 5000))
            return -1;
        c->key = c->buf[2] & 15;
        c->asc = c->buf[12];
    }
    if (r)
        c->m.err = r < 0 ? 0xFF : (uint8_t)(c->key << 4);
    /* 28h: neue CD, 3Ah: keine mehr */
    if (r == 1 && ((c->key == 6 && c->asc == 0x28) || c->asc == 0x3A))
        c->m.b.changed = 1;
    return r;
}

static int cd_go(struct dmadev *d, int op, uint64_t lba, uint32_t n,
                 const struct dmaseg *s, unsigned ns)
{
    uint32_t at = (uint32_t)(lba >> 2);
    uint8_t cdb[12] = { 0x28, 0, (uint8_t)(at >> 24), (uint8_t)(at >> 16),
                        (uint8_t)(at >> 8), (uint8_t)at, 0, 0, (uint8_t)(n >> 2) };
    if (op != D_READ)
        return op == D_FLUSH ? 0 : -1;
    if ((lba | n) & 3)
        return -1;
    return packet((struct cdrom *)d, cdb, s, ns, 15000) ? -1 : 0;
}

static int locked_cmd(struct cdrom *c, const uint8_t *cdb, const struct dmaseg *s, unsigned ns,
                      uint32_t ms)
{
    int r = packet(c, cdb, s, ns, ms);
    if (r == 1 && c->key == 6 && c->asc != 0x28)        /* Meldung nach einem Reset */
        r = packet(c, cdb, s, ns, ms);
    return r > 0 ? 0x10000 | c->key << 8 | c->asc : r;
}

int cd_cmd(struct cdrom *c, const uint8_t *cdb, const struct dmaseg *s, unsigned ns,
           uint32_t ms)
{
    int r;
    mutex_lock(c->m.lock);
    r = locked_cmd(c, cdb, s, ns, ms);
    mutex_unlock(c->m.lock);
    return r;
}

int cd_answer(struct cdrom *c, const uint8_t *cdb, void *out, uint32_t n)
{
    struct dmaseg a = { hal_v2p(c->buf), n };
    int r;
    mutex_lock(c->m.lock);
    r = locked_cmd(c, cdb, &a, 1, 5000);
    memcpy(out, c->buf, n);
    mutex_unlock(c->m.lock);
    return r;
}

int cd_media(struct blkdev *b)
{
    static const uint8_t test[12] = { 0 }, size[12] = { 0x25 };
    struct cdrom *c = (struct cdrom *)b;
    struct dmaseg a = { hal_v2p(c->buf), 8 };
    uint64_t end = hal_clock() + hal_ms(20000);
    int r, leer = 0;

    if (!b->changed && hal_clock() - c->seen < hal_ms(1000))
        return 0;
    for (;;) {
        mutex_lock(c->m.lock);
        r = packet(c, test, 0, 0, 15000);
        mutex_unlock(c->m.lock);
        if (!r || r < 0 || hal_clock() > end)
            break;
        if (c->asc == 0x3A) {           /* leer; nach einem Wechsel sagen */
            if (leer++)                 /* das manche erst einmal auch    */
                break;                  /* mit neuer CD (QEMU)            */
        } else if (c->key == 2)         /* laeuft noch an                    */
            thread_sleep(100);
        else if (c->key != 6)
            break;
    }
    c->seen = hal_clock();
    if (r) {
        b->changed = 1;
        return r < 0 ? NK_E_IO : NK_E_NOMEDIA;
    }
    if (!b->changed)
        return 0;
    mutex_lock(c->m.lock);
    r = packet(c, size, &a, 1, 15000);
    mutex_unlock(c->m.lock);
    b->changed = 1;
    if (r)
        return NK_E_FORMAT;
    b->sectors = (((uint32_t)c->buf[0] << 24 | (uint32_t)c->buf[1] << 16 |
                   (uint32_t)c->buf[2] << 8 | c->buf[3]) + 1) << 2;
    return 0;
}

void cd_add(struct cdrom *c, const char *what)
{
    setup(&c->m);
    c->m.go = cd_go;
    c->m.b.media = cd_media;
    c->m.b.kind = BK_CD;                /* vor dev_disk: dort zaehlt es */
    c->m.b.dev = dev_disk(&c->m.b, what);
    c->m.b.ro = 1;
    c->m.b.changed = 1;
    if (c->m.b.release)
        blk_plug(&c->m.b, what);
    else {
        kprintf("%s: %s\n", c->m.b.name, what);
        blk_add(&c->m.b);
    }
}

int dma_ssize(struct dmadev *d, uint32_t bytes)
{
    for (d->b.ss = 0; d->b.ss < 4; d->b.ss++)
        if (bytes == 512UL << d->b.ss)
            return 0;
    return -1;
}

void dma_add(struct dmadev *d, uint64_t sectors, const char *what)
{
    setup(d);
    if (d->b.ss) {
        uint32_t p = page_alloc();
        if (p == NOPAGE)
            return;
        d->edge = hal_p2v(p);
    }
    d->b.sectors = sectors <<= d->b.ss;
    d->b.dev = dev_disk(&d->b, what);
    if (d->b.release) {
        blk_plug(&d->b, what);
        return;
    }
    kprintf("%s: %s, %u MB%s%s\n", d->b.name, what, (unsigned)(sectors >> 11),
            d->b.ss == 3 ? ", Sektoren zu 4 KB" : "", d->b.ro ? ", nur lesbar" : "");
    blk_add(&d->b);
}
