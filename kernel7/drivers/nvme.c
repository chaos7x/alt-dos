/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten am PCI-Express-Bus (NVMe)
 *
 * Nach der NVM-Express-Spezifikation 1.4, neu geschrieben. Auftraege stehen in
 * einer Schlange im Speicher, Antworten in einer zweiten; ein Schreiben ins
 * Register ("Klingel") sagt der Karte, wie weit beide sind. Ein Paar
 * Schlangen fuer die Verwaltung, eins fuer Daten, ein Auftrag zur Zeit: vier
 * Seiten je Karte. Jeder Namensraum mit Sektoren zu 512 Byte ist eine Platte.
 * Interrupt ueber die Leitung, wie bei allen (MSI verlangt den APIC). */
#include "pci.h"
#include "dma.h"

/* Register */
#define CAP     0x00
#define VS      0x08
#define INTMS   0x0C                    /* Interrupts sperren */
#define INTMC   0x10                    /* ... und freigeben */
#define CC      0x14
#define CSTS    0x1C
#define AQA     0x24
#define ASQ     0x28
#define ACQ     0x30
#define BELL    0x1000

#define CC_EN   (1UL | 6UL << 16 | 4UL << 20)   /* Eintraege 64 und 16 Byte */
#define CC_BYE  (1UL << 14)
#define ST_RDY  1
#define ST_FAIL 2
#define ST_BYE  0x0C
#define ST_GONE 0x08                    /* ... steht dann auf 2 */

#define NENT    8                       /* Eintraege je Schlange */
#define O_LIST  2048                    /* Seitenliste, hinter Schlange 0 */

struct ring {
    uint8_t *sq;
    volatile uint32_t *cq;
    volatile uint32_t *sb, *cb;         /* Klingeln */
    uint8_t tail, head, phase;
    volatile uint8_t done;              /* Antwort auf den Auftrag ist da */
    uint16_t id;
    uint16_t st;                        /* daraus, ohne das Phasenbit */
};

struct nvme {
    volatile uint8_t *r;
    struct nvme *next;
    struct mutex lock;
    struct irqwait w;                   /* h ungenutzt */
    struct irqh h;
    struct ring q[2];                   /* Verwaltung, Daten */
    uint8_t *page[4];
    uint32_t to;                        /* ms, bis sie bereit sein muss */
    uint8_t dead, cached;
    uint8_t slow;                       /* nach dem Abschalten 2,3 s Ruhe */
    uint8_t shift;                      /* Abstand der Klingeln */
};

struct ns {                             /* ein Namensraum */
    struct dmadev m;                    /* muss vorn stehen */
    struct nvme *n;
    uint32_t id;
};

static struct nvme *all;

static inline uint32_t rd(struct nvme *n, unsigned o)
{
    return *(volatile uint32_t *)(n->r + o);
}
static inline void wr(struct nvme *n, unsigned o, uint32_t v)
{
    *(volatile uint32_t *)(n->r + o) = v;
}

/* Antworten abholen, Interrupts aus. 1 = es war eine da */
static int reap(struct nvme *n)
{
    int k, any = 0;
    for (k = 0; k < 2; k++) {
        struct ring *q = &n->q[k];
        uint32_t s, got = 0;
        while (q->cb && ((s = q->cq[q->head * 4 + 3]) >> 16 & 1) == q->phase) {
            if ((uint16_t)s == q->id && !q->done) {
                q->st = (uint16_t)(s >> 17);
                q->done = 1;
            }
            if (++q->head == NENT) {
                q->head = 0;
                q->phase ^= 1;
            }
            got = 1;
        }
        if (got)                        /* nimmt auch den Interrupt weg */
            *q->cb = q->head;
        any |= (int)got;
    }
    return any;
}

static void nvme_irq(void *arg)
{
    struct nvme *n = arg;
    if (reap(n))
        event_set(&n->w.ev);
}

struct look { struct nvme *n; struct ring *q; };

static int done(void *arg)
{
    struct look *l = arg;
    uint32_t f;
    if (l->q->done)
        return 1;
    f = hal_irq_save();
    reap(l->n);
    hal_irq_restore(f);
    return l->q->done || rd(l->n, CSTS) & ST_FAIL;
}

/* Auftrag c (16 Worte) in Schlange k. 0, Fehler der Karte oder -1: sie
 * antwortet nicht mehr */
static int command(struct nvme *n, int k, uint32_t *c, uint32_t ms)
{
    struct ring *q = &n->q[k];
    struct look l = { n, q };
    int r;

    q->id++;
    c[0] |= (uint32_t)q->id << 16;
    memcpy(q->sq + q->tail * 64, c, 64);
    if (++q->tail == NENT)
        q->tail = 0;
    event_reset(&n->w.ev);
    q->done = 0;
    __asm__ volatile("" : : : "memory");
    *q->sb = q->tail;
    r = irqwait(&n->w, done, &l, ms);
    return r || !q->done ? -1 : q->st & 0x7FF;
}

static int ready(struct nvme *n, uint32_t want, uint32_t ms)
{
    uint64_t end = hal_clock() + hal_ms(ms);
    uint32_t s;
    while (((s = rd(n, CSTS)) & ST_RDY) != want) {
        if (s == 0xFFFFFFFFUL || (want && s & ST_FAIL) || hal_clock() > end)
            return -1;
        thread_sleep(1);
    }
    return 0;
}

static void ring(struct nvme *n, int k)
{
    struct ring *q = &n->q[k];
    volatile uint8_t *b = n->r + BELL + ((unsigned)k * 2 << n->shift);
    q->sq = n->page[k * 2];
    q->cq = (volatile uint32_t *)n->page[k * 2 + 1];
    memset(n->page[k * 2 + 1], 0, NENT * 16);
    q->tail = q->head = 0;
    q->phase = 1;
    q->done = 1;
    q->sb = (volatile uint32_t *)b;
    q->cb = (volatile uint32_t *)(b + (1UL << n->shift));
}

/* Aus und wieder an, mit leeren Schlangen: beim Start und nach einem Auftrag,
 * auf den keine Antwort kam. 0 oder -1 */
static int bring_up(struct nvme *n)
{
    uint32_t c[16], f = hal_irq_save();

    n->q[0].cb = n->q[1].cb = 0;        /* reap laesst die Finger davon */
    hal_irq_restore(f);
    if (rd(n, CC) & 1 && !(rd(n, CSTS) & ST_FAIL))
        ready(n, ST_RDY, n->to);        /* sonst darf man sie nicht abschalten */
    wr(n, CC, rd(n, CC) & ~1UL);
    if (n->slow)                        /* vorher nicht einmal nachsehen */
        thread_sleep(2300);
    if (ready(n, 0, n->to))
        return -1;
    f = hal_irq_save();
    ring(n, 0);
    hal_irq_restore(f);
    wr(n, AQA, (NENT - 1) << 16 | (NENT - 1));
    wr(n, ASQ, hal_v2p(n->page[0]));
    wr(n, ASQ + 4, 0);
    wr(n, ACQ, hal_v2p(n->page[1]));
    wr(n, ACQ + 4, 0);
    wr(n, CC, CC_EN);
    if (ready(n, ST_RDY, n->to))
        return -1;
    wr(n, INTMC, 0xFFFFFFFFUL);
    f = hal_irq_save();
    ring(n, 1);
    hal_irq_restore(f);
    memset(c, 0, sizeof c);             /* erst die Antworten ... */
    c[0] = 5;
    c[6] = hal_v2p(n->page[3]);
    c[10] = (NENT - 1) << 16 | 1;
    c[11] = 3;                          /* am Stueck, mit Interrupt 0 */
    if (command(n, 0, c, 5000))
        return -1;
    memset(c, 0, sizeof c);             /* ... dann die Auftraege */
    c[0] = 1;
    c[6] = hal_v2p(n->page[2]);
    c[10] = (NENT - 1) << 16 | 1;
    c[11] = 1 << 16 | 1;
    return command(n, 0, c, 5000) ? -1 : 0;
}

/* Identify: Seite id fuellen. what: 0 Namensraum, 1 Karte, 2 Liste */
static int identify(struct nvme *n, uint32_t what, uint32_t ns, void *id)
{
    uint32_t c[16];
    memset(c, 0, sizeof c);
    memset(id, 0, PAGE_SIZE);
    c[0] = 6;
    c[1] = ns;
    c[6] = hal_v2p(id);
    c[10] = what;
    return command(n, 0, c, 10000);
}

static int go(struct dmadev *m, int op, uint64_t lba, uint32_t cnt,
              const struct dmaseg *s, unsigned ns)
{
    struct ns *d = (struct ns *)m;
    struct nvme *n = d->n;
    uint32_t c[16], *list = (uint32_t *)(n->page[0] + O_LIST), k = 0, p;
    unsigned i;
    int r;

    m->err = 0xFF;
    if (n->dead)
        return -1;
    if (op == D_FLUSH && !n->cached)
        return 0;
    memset(c, 0, sizeof c);
    c[0] = op == D_READ ? 2 : op == D_WRITE ? 1 : 0;
    c[1] = d->id;
    if (ns) {
        /* Die Karte will die erste Adresse und dann Seite fuer Seite. dma.c
         * liefert genau das: nur das erste Stueck beginnt mitten in einer
         * Seite, nur das letzte endet so */
        for (i = 0; i < ns; i++)
            for (p = i ? s[i].phys : (s[0].phys | (PAGE_SIZE - 1)) + 1;
                 p < s[i].phys + s[i].len; p += PAGE_SIZE) {
                list[k * 2] = p;
                list[k++ * 2 + 1] = 0;
            }
        c[6] = s[0].phys;
        c[8] = k > 1 ? hal_v2p(list) : k ? list[0] : 0;
        c[10] = (uint32_t)lba;
        c[11] = (uint32_t)(lba >> 32);
        c[12] = cnt - 1;
    }
    r = command(n, 1, c, 30000);
    if (r < 0) {
        kprintf("%s: antwortet nicht, wird neu gestartet\n", m->b.name);
        if (bring_up(n)) {
            n->dead = 1;
            wr(n, CC, 0);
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

    if (identify(n, 0, id, b))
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

/* Vor dem Ausschalten: die Karte will gefragt werden, sonst zaehlt sie einen
 * Stromausfall und raeumt beim naechsten Start auf */
static void bye(void)
{
    uint64_t end = hal_clock() + hal_ms(5000);
    struct nvme *n;
    for (n = all; n; n = n->next)
        if (!n->dead)
            wr(n, CC, (rd(n, CC) & ~0xC000UL) | CC_BYE);
    for (n = all; n; n = n->next)
        while (!n->dead && (rd(n, CSTS) & ST_BYE) != ST_GONE && hal_clock() < end)
            thread_sleep(1);
}

void nvme_probe(uint32_t loc)
{
    struct nvme *n;
    uint32_t cap, hi, i, id, k, num;
    uint8_t *b;
    char model[41];
    unsigned irq, maxsec;
    int io;
    uint64_t bar = pci_bar(loc, 0, &io);

    if (io || !bar || !(n = kmalloc(sizeof *n)))
        return;
    memset(n, 0, sizeof *n);            /* bleibt: der IRQ zeigt darauf */
    k = pci_read(loc, PCI_ID);          /* diese Karten stolpern sonst (die Liste
                                         * fuehrt Linux): Seagate Nytro, HGST/WD
                                         * SN200, Memblaze, Samsung PM1725 */
    n->slow = k == 0x01001BB1 || k == 0x00031C58 || k == 0x00231C58 ||
              k == 0x05401C5F || k == 0xA821144D || k == 0xA822144D;
    irq = pci_enable(loc);
    n->r = hal_map_io(bar, 0x2000);
    if (!n->r) {
        kprintf("NVMe: Register nicht erreichbar\n");
        kfree(n);
        return;
    }
    cap = rd(n, CAP);
    hi = rd(n, CAP + 4);
    n->shift = (uint8_t)((hi & 15) + 2);
    n->to = (cap >> 24) * 500 + 500;
    /* Seiten zu 4 KB, der uebliche Befehlssatz, Klingeln in Reichweite */
    if (hi >> 16 & 15 || !(hi >> 5 & 1) || n->shift > 10 || (cap & 0xFFFF) < NENT - 1) {
        kprintf("NVMe: Controller nicht nutzbar\n");
        kfree(n);
        return;
    }
    wr(n, INTMS, 0xFFFFFFFFUL);
    mutex_init(&n->lock);
    irqwait_init(&n->w, 0, 0, 0);
    n->w.poll = !irq;
    id = page_alloc();
    for (i = 0; i < 4; i++) {
        k = page_alloc();
        n->page[i] = k == NOPAGE ? 0 : hal_p2v(k);
    }
    if (id == NOPAGE || !n->page[0] || !n->page[1] || !n->page[2] || !n->page[3])
        goto weg;
    if (irq) {
        n->h.fn = nvme_irq;
        n->h.arg = n;
        hal_irq_attach(irq, &n->h);
    }
    b = hal_p2v(id);
    if (bring_up(n) || identify(n, 1, 0, b)) {
        n->q[0].cb = n->q[1].cb = 0;    /* der Interrupt laesst sie in Ruhe */
        wr(n, INTMS, 0xFFFFFFFFUL);
        wr(n, CC, 0);
        if (ready(n, 0, n->to)) {       /* schreibt vielleicht noch: behalten */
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
    dev_use("NVME");
    kprintf("NVMe %u.%u (PCI %02x:%02x)\n", (unsigned)(rd(n, VS) >> 16),
            (unsigned)(rd(n, VS) >> 8 & 255), (unsigned)(loc >> 8),
            (unsigned)(loc >> 3 & 31));
    /* welche es gibt, sagt eine Liste (ab 1.1); immer ab der letzten Nummer */
    if (rd(n, VS) >= 0x10100) {
        for (i = k = 0; k < 8 && !identify(n, 2, i, b); k++) {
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
    for (i = 0; i < 4; i++)
        if (n->page[i])
            page_free(hal_v2p(n->page[i]));
    if (!n->h.fn)                       /* sonst zeigt der IRQ darauf */
        kfree(n);
}
