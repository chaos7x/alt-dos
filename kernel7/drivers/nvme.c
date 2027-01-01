/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten am PCI-Express-Bus (NVMe): Huelle um den Kartenkern
 * (drivers/chip/nvme.h, gemeinsam mit NVME.SYS der 6.x)
 *
 * Jeder Namensraum mit brauchbarer Sektorgroesse ist eine Platte, je Karte ein
 * Auftrag zur Zeit. Interrupt ueber die Leitung, wie bei allen (MSI verlangt den
 * APIC). */
#include "pci.h"
#include "dma.h"
#define NV_SEGS DMA_SEGS
#include "../../drivers/chip/nvme.h"

struct nvme {
    struct nv c;                        /* Kern */
    struct nv_req q;                    /* der Auftrag, geschuetzt durch lock */
    struct nvme *next;
    struct mutex lock;
    struct irqwait w;                   /* h ungenutzt */
    struct irqh h;
    uint8_t dead, cached;
};

struct ns {                             /* ein Namensraum */
    struct dmadev m;                    /* muss vorn stehen */
    struct nvme *n;
    uint32_t id;
};

static struct nvme *all;

/* Antworten abholen. 1 = es war eine da */
static int reap(struct nvme *n)
{
    uint32_t f = hal_irq_save();
    int r = nv_irq(&n->c);
    hal_irq_restore(f);
    return r;
}

static void nvme_irq(void *arg)
{
    struct nvme *n = arg;
    if (nv_irq(&n->c))
        event_set(&n->w.ev);
}

static int done(void *arg)
{
    struct nvme *n = arg;
    if (!n->c.fin)
        reap(n);
    return n->c.fin || nv_dead(&n->c);
}

/* Auftrag n->q. 0, Fehler der Karte oder -1: sie antwortet nicht mehr */
static int command(struct nvme *n, uint32_t ms)
{
    uint32_t f;
    int r;

    event_reset(&n->w.ev);
    __asm__ volatile("" : : : "memory");        /* Daten vor der Klingel */
    f = hal_irq_save();
    nv_go(&n->c, &n->q);
    hal_irq_restore(f);
    r = irqwait(&n->w, done, n, ms);
    __asm__ volatile("" : : : "memory");
    return r || !nv_done(&n->c, &n->q) ? -1 : n->q.st;
}

/* Aus und wieder an, mit leeren Schlangen: beim Start und nach einem Auftrag,
 * auf den keine Antwort kam. Jeder Schritt hat seine Frist. 0 oder -1 */
static int bring_up(struct nvme *n)
{
    uint32_t f = hal_irq_save();
    uint64_t end = 0;
    unsigned was = ~0U;
    int r;

    nv_start(&n->c);
    hal_irq_restore(f);
    for (;;) {
        if (n->c.pause) {               /* vorher nicht einmal nachsehen */
            thread_sleep(n->c.pause);
            n->c.pause = 0;
        }
        if (n->c.state != was) {
            was = n->c.state;
            end = hal_clock() + hal_ms(n->c.to + 5000);
        }
        f = hal_irq_save();
        nv_irq(&n->c);
        r = nv_step(&n->c);
        hal_irq_restore(f);
        if (r)
            return r == 1 ? 0 : -1;
        if (n->c.state == was) {
            if (hal_clock() > end)
                return -1;
            thread_sleep(1);
        }
    }
}

/* Abschalten, danach schreibt sie nicht mehr in den Speicher. 0 oder -1 */
static int halt(struct nvme *n)
{
    uint64_t end;
    uint32_t f = hal_irq_save();
    nv_start(&n->c);                    /* der Interrupt laesst sie in Ruhe */
    nv_stop(&n->c);
    hal_irq_restore(f);
    if (n->c.pause)
        thread_sleep(n->c.pause);
    n->c.pause = 0;
    end = hal_clock() + hal_ms(n->c.to);
    while (!nv_stopped(&n->c)) {
        if (hal_clock() > end)
            return -1;
        thread_sleep(1);
    }
    return 0;
}

/* Auskunft: Seite id fuellen, what = NVI_* */
static int identify(struct nvme *n, uint32_t what, uint32_t ns, void *id)
{
    memset(id, 0, PAGE_SIZE);
    n->q.op = NV_IDENT;
    n->q.nsid = ns;
    n->q.lba = what;
    n->q.lbahi = 0;
    n->q.ns = 1;
    n->q.seg[0].phys = hal_v2p(id);
    n->q.seg[0].len = PAGE_SIZE;
    return command(n, 10000);
}

static int go(struct dmadev *m, int op, uint64_t lba, uint32_t cnt,
              const struct dmaseg *s, unsigned ns)
{
    struct ns *d = (struct ns *)m;
    struct nvme *n = d->n;
    unsigned i;
    int r;

    m->err = 0xFF;
    if (n->dead)
        return -1;
    if (op == D_FLUSH && !n->cached)
        return 0;
    n->q.op = op == D_READ ? NV_READ : op == D_WRITE ? NV_WRITE : NV_FLUSH;
    n->q.nsid = d->id;
    n->q.lba = (uint32_t)lba;
    n->q.lbahi = (uint32_t)(lba >> 32);
    n->q.cnt = (uint16_t)cnt;
    n->q.ns = (uint8_t)ns;              /* dma.c liefert die Stuecke, wie der */
    for (i = 0; i < ns; i++) {          /* Kern sie verlangt */
        n->q.seg[i].phys = s[i].phys;
        n->q.seg[i].len = s[i].len;
    }
    r = command(n, 30000);
    if (r < 0) {
        kprintf("%s: antwortet nicht, wird neu gestartet\n", m->b.name);
        if (bring_up(n)) {
            n->dead = 1;
            halt(n);
            kprintf("%s: abgemeldet\n", m->b.name);
        }
        return -1;
    }
    m->err = (uint8_t)r;
    return r ? -1 : 0;
}

/* Namensraum id anmelden, wenn er belegt und brauchbar ist */
static void add(struct nvme *n, uint32_t id, uint8_t *b, unsigned maxsec,
                const char *model)
{
    static uint8_t count;
    uint64_t size;
    uint32_t f;
    struct ns *d;

    if (identify(n, NVI_NS, id, b))
        return;
    memcpy(&size, b, sizeof size);
    if (!size)
        return;
    memcpy(&f, b + 128 + (b[26] & 15) * 4, sizeof f);   /* Format: Extras, */
    if (!(d = kmalloc(sizeof *d)))                      /* Zweierpotenz */
        return;
    memset(d, 0, sizeof *d);
    if (f & 0xFFFF || (f >> 16 & 0xFF) > 12 || dma_ssize(&d->m, 1UL << (f >> 16 & 0xFF))) {
        kprintf("NVMe %u: %s, Sektorgröße geht nicht\n", count++, model);
        kfree(d);
        return;
    }
    d->n = n;
    d->id = id;
    d->m.lock = &n->lock;
    d->m.maxsec = (uint16_t)maxsec;
    d->m.maxseg = DMA_SEGS;
    d->m.go = go;
    d->m.b.ro = b[99] & 1;              /* seit 1.4: schreibgeschuetzt */
    ksnprintf(d->m.b.name, sizeof d->m.b.name, "NVMe %u", count++);
    dma_add(&d->m, size, model);
}

/* Vor dem Ausschalten: die Karte will gefragt werden (nv_bye) */
static void bye(void)
{
    uint64_t end = hal_clock() + hal_ms(5000);
    struct nvme *n;
    for (n = all; n; n = n->next)
        if (!n->dead)
            nv_bye(&n->c);
    for (n = all; n; n = n->next)
        while (!n->dead && !nv_gone(&n->c) && hal_clock() < end)
            thread_sleep(1);
}

void nvme_probe(uint32_t loc)
{
    struct nvme *n;
    uint32_t i, id, k, mem, num, vs;
    uint8_t *b;
    char model[41];
    unsigned irq, maxsec;
    int io;
    uint64_t bar = pci_bar(loc, 0, &io);

    if (io || !bar || !(n = kmalloc(sizeof *n)))
        return;
    memset(n, 0, sizeof *n);            /* bleibt: der IRQ zeigt darauf */
    irq = pci_enable(loc);
    n->c.reg = hal_map_io(bar, NV_REGS);
    if (!n->c.reg) {
        kprintf("NVMe: Register nicht erreichbar\n");
        kfree(n);
        return;
    }
    if (nv_init(&n->c)) {
        kprintf("NVMe: Controller nicht nutzbar\n");
        kfree(n);
        return;
    }
    k = pci_read(loc, PCI_ID);
    n->c.slow = nv_quirk((uint16_t)k, (uint16_t)(k >> 16));
    mutex_init(&n->lock);
    irqwait_init(&n->w, 0, 0, 0);
    n->w.poll = !irq;
    id = page_alloc();
    mem = page_alloc_run(NV_BYTES / PAGE_SIZE);
    if (id == NOPAGE || mem == NOPAGE)
        goto weg;
    n->c.phys = mem;
    n->c.mem = hal_p2v(mem);
    if (irq) {
        n->h.fn = nvme_irq;
        n->h.arg = n;
        hal_irq_attach(irq, &n->h);
    }
    nv_int(&n->c, irq != 0);
    b = hal_p2v(id);
    if (bring_up(n) || identify(n, NVI_CTRL, 0, b)) {
        if (halt(n)) {                  /* schreibt vielleicht noch: behalten */
            kprintf("NVMe: Controller antwortet nicht\n");
            return;
        }
        goto weg;
    }
    memcpy(model, b + 24, 40);
    for (i = 40; i && (model[i - 1] == ' ' || !model[i - 1]); i--)
        ;
    model[i] = 0;
    n->cached = b[525] & 1;
    maxsec = b[77] && b[77] < 4 ? 8U << b[77] : 128;    /* 64 KB, eher weniger */
    memcpy(&num, b + 516, sizeof num);
    vs = hm_rd32(n->c.reg, NV_VS);
    dev_use("NVME");
    kprintf("NVMe %u.%u (PCI %02x:%02x)\n", (unsigned)(vs >> 16),
            (unsigned)(vs >> 8 & 255), (unsigned)(loc >> 8),
            (unsigned)(loc >> 3 & 31));
    /* welche es gibt, sagt eine Liste (ab 1.1); immer ab der letzten Nummer */
    if (vs >= 0x10100) {
        for (i = k = 0; k < 8 && !identify(n, NVI_LIST, i, b); k++) {
            memcpy(&i, b, sizeof i);
            if (!i)
                break;
            add(n, i, b, maxsec, model);
        }
    } else
        for (i = 1; i <= num && i <= 8; i++)
            add(n, i, b, maxsec, model);
    page_free(id);
    if (!all)
        blk_bye = bye;
    n->next = all;
    all = n;
    return;
weg:
    kprintf("NVMe: Controller nicht nutzbar\n");
    if (id != NOPAGE)
        page_free(id);
    for (i = 0; mem != NOPAGE && i < NV_BYTES; i += PAGE_SIZE)
        page_free(mem + i);
    if (!n->h.fn)                       /* sonst zeigt der IRQ darauf */
        kfree(n);
}
