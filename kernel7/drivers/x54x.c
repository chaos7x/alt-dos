/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - BusLogic MultiMaster am PCI-Bus (BT-948, BT-958 ...) und
 * Adaptec AHA-1540/1542 samt BusLogic im 154x-Modus: Huelle um die
 * Kartenkerne, die sich 5.x, 6.x und 7.x teilen (drivers/chip/buslogic.h,
 * aha154x.h)
 *
 * Der AHA-154x erreicht nur die unteren 16 MB. Liegt ein Auftrag darueber,
 * geht er ueber einen Zwischenpuffer; den gibt es nur auf Rechnern mit mehr
 * Speicher. */
#include "pci.h"
#define SCSI_SEGS 16                    /* mehr als 17 nimmt der AHA nicht */
#include "../../drivers/chip/buslogic.h"
#include "../../drivers/chip/aha154x.h"
#include "scsihost.h"

#define ISA_TOP     0x1000000UL
#define BOUNCE      64                  /* Sektoren */

struct card {
    struct shost h;                     /* muss vorn stehen */
    union {
        struct x54 p;                   /* der gemeinsame Anfang */
        struct bl b;
        struct aha a;
    };
    uint8_t adaptec, fin;
    uint32_t bounce;                    /* 0: nicht noetig */
    struct scsi_req q;
    struct irqwait w;
};

static void irq(void *arg)
{
    struct card *k = arg;
    if (x5_irq(&k->p))
        event_set(&k->w.ev);
}

/* der Kern meldet einen Auftrag nur einmal fertig, irqwait fragt oefter */
static int done(void *arg)
{
    struct card *k = arg;
    if (!k->fin)
        k->fin = k->adaptec ? ah_done(&k->a, &k->q) : bl_done(&k->b, &k->q);
    return k->fin;
}

/* 0 = bereit, Mailboxen noch nicht angemeldet. Setzt auch den Bus zurueck */
static int reset(struct card *k)
{
    unsigned i, r = 0;
    x5_reset(&k->p);
    for (i = 0; i < 500 && !(r = x5_ready(&k->p)); i++)
        thread_sleep(10);
    return r != 1;
}

static int setup(struct card *k)        /* 1 = ok */
{
    return k->adaptec ? ah_setup(&k->a) : bl_setup(&k->b);
}

static void copy(const struct dmaseg *s, unsigned ns, uint8_t *b, int in)
{
    for (; ns; ns--, b += s->len, s++)
        if (in)
            memcpy(hal_p2v(s->phys), b, s->len);
        else
            memcpy(b, hal_p2v(s->phys), s->len);
}

static int run(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms)
{
    struct card *k = (struct card *)d->h;
    struct dmaseg low = { k->bounce, 0 };
    const struct dmaseg *u = s;
    unsigned i, n = ns;

    if (k->bounce) {
        for (i = 0; i < ns && s[i].phys + s[i].len <= ISA_TOP; i++)
            ;
        if (i < ns) {
            for (i = 0; i < ns; i++)
                low.len += s[i].len;
            u = &low;
            n = 1;
            if (dir == S_OUT)
                copy(s, ns, hal_p2v(low.phys), 0);
        }
    }
    scsi_fill(&k->q, d, u, n, dir);
    k->fin = 0;
    event_reset(&k->w.ev);
    if (k->adaptec)
        ah_go(&k->a, &k->q);
    else
        bl_go(&k->b, &k->q);
    if (irqwait(&k->w, done, k, ms)) {
        /* sonst schriebe sie spaeter in den naechsten Auftrag */
        if (reset(k) || !setup(k))
            kprintf("SCSI: Controller an %xh antwortet nicht mehr\n",
                    (unsigned)k->p.io);
        thread_sleep(500);
        return -1;
    }
    if (k->w.poll)
        x5_irq(&k->p);
    if (u == &low && dir == S_IN)
        copy(s, ns, hal_p2v(low.phys), 1);
    return scsi_result(&k->q, d);
}

/* Karte steht, Interrupt line (0: keiner): der Rest des Wegs */
static void begin(struct card *k, unsigned line, const char *where)
{
    k->h.maxseg = SCSI_SEGS;
    k->h.maxsec = k->bounce ? BOUNCE : 128;
    k->h.run = run;
    shost_init(&k->h);
    irqwait_init(&k->w, line, irq, k);
    dev_use(k->p.bl ? "BUSLOGIC" : "AHA154X");
    kprintf("%s%s (%s, Firmware %c.%s), Port %xh, IRQ %u\n",
            k->p.bl ? "BusLogic BT-" : "Adaptec AHA-154x",
            !k->p.bl ? "" : k->p.model[0] ? k->p.model : "54x", where, k->p.fw[0],
            k->p.fw + 1, (unsigned)k->p.io, line);
    scsi_scan(&k->h, !k->adaptec && k->b.wide ? 16 : 8, k->p.host);
}

void bl_probe(uint32_t loc)
{
    unsigned line = pci_enable(loc);
    int io;
    uint32_t bar = (uint32_t)pci_bar(loc, 0, &io);
    struct card *k = kmalloc(sizeof *k);
    struct bl_mem *m = kmalloc(sizeof *m);
    /* Die Karte meldet jeden Befehl mit einem Interrupt, noch hoert ihr keiner
     * zu. Teilt sie die Leitung mit einem Geraet, das schon laeuft (USB), hoerte
     * er nie auf */
    int off = line ? hal_irq_mask(line, 1) : 1;

    if (k && m && io && bar) {
        memset(k, 0, sizeof *k);
        memset(m, 0, sizeof *m);
        k->p.io = bar;
        k->b.mem = m;
        k->b.phys = hal_v2p(m);
        k->b.pci = 1;
        if (!reset(k) && bl_info(&k->b) && bl_setup(&k->b)) {
            begin(k, line, "PCI");        /* gibt die Leitung frei */
            return;                     /* bleibt: der IRQ zeigt darauf */
        }
        kprintf("BusLogic an %xh antwortet nicht\n", (unsigned)bar);
        x5_reset(&k->p);
    }
    if (!off)
        hal_irq_mask(line, 0);
    kfree(k);
    kfree(m);
}

/* Die ueblichen Ports, erst nur gelesen. Nach den PCI-Karten: BusLogic zeigt
 * sich sonst auch hier. 1 = mindestens eine Karte */
int aha_init(void)
{
    static const uint16_t ports[] = { 0x330, 0x334, 0x230, 0x234, 0x130, 0x134 };
    struct card *k = 0;
    struct ah_mem *m = 0;
    uint32_t p;
    unsigned i, used = 0;

    for (i = 0; i < sizeof ports / sizeof *ports; i++) {
        struct x54 look = { .io = ports[i] };
        if (!x5_look(&look))
            continue;
        if (!k) {
            k = kmalloc(sizeof *k);
            m = kmalloc(sizeof *m);
        }
        if (!k || !m)
            break;
        memset(k, 0, sizeof *k);
        memset(m, 0, sizeof *m);
        k->p.io = ports[i];
        k->adaptec = 1;
        k->a.mem = m;
        k->a.phys = hal_v2p(m);
        if (k->a.phys + sizeof *m > ISA_TOP || reset(k))
            continue;
        x5_info(&k->p);
        if (!ah_setup(&k->a)) {
            kprintf("SCSI: Karte an %xh nimmt keine Mailbox an\n", ports[i]);
            x5_reset(&k->p);
            continue;
        }
        /* reicht der Speicher ueber 16 MB hinaus? */
        if (pmem_total_pages() >= (ISA_TOP - 0x100000) >> PAGE_SHIFT) {
            p = page_alloc_run(BOUNCE / 8);
            if (p == NOPAGE || p + BOUNCE * 512 > ISA_TOP) {
                kprintf("SCSI: kein Speicher unter 16 MB für den Adaptec\n");
                x5_reset(&k->p);
                continue;
            }
            k->bounce = p;
        }
        used = 1;
        current->dev = dev_isa(NKDC_DISK, 0, k->p.bl ? "BusLogic BT-54x" : "Adaptec AHA-154x",
                               ports[i], 4, k->p.irq,
                               k->p.dma ? (unsigned)__builtin_ctz(k->p.dma) : 0xFF);
        begin(k, k->p.irq, "ISA");
        current->dev = 0;
        k = 0;
        m = 0;
    }
    kfree(k);
    kfree(m);
    return (int)used;
}
