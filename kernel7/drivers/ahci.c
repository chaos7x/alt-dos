/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - SATA-Platten am AHCI-Controller
 *
 * Nach der AHCI-Spezifikation 1.3, Erfahrungen aus AHCI.SYS der 6.x. Je Port
 * mit Platte eine Seite (Befehlsliste, empfangene FIS, eine Befehlstabelle)
 * und ein Auftrag zur Zeit, kein NCQ; Platten an verschiedenen Ports arbeiten
 * nebeneinander. CD-Laufwerke bekommen ihre Pakete ueber dieselbe Tabelle. */
#include "pci.h"
#include "dma.h"

/* Register des Controllers und je Port (ab 100h, je 80h), immer 32 Bit */
#define GHC     0x04
#define HIS     0x08
#define PI      0x0C
#define VS      0x10
#define CAP2    0x24
#define BOHC    0x28
#define PCLB    0x00
#define PFB     0x08
#define PIS     0x10
#define PIE     0x14
#define PCMD    0x18
#define PTFD    0x20
#define PSIG    0x24
#define PSSTS   0x28
#define PSCTL   0x2C
#define PSERR   0x30
#define PCI_    0x38                    /* Auftraege, die laufen */

#define C_ST    0x0001UL
#define C_SUD   0x0002UL
#define C_POD   0x0004UL
#define C_FRE   0x0010UL
#define C_FR    0x4000UL
#define C_CR    0x8000UL
#define IS_ERR  0x78000000UL            /* TFES, HBFS, HBDS, IFS */
#define IE_ALL  (IS_ERR | 0x0F)         /* dazu D2H, PIO, DMA, SDB */

/* Lage in der Seite des Ports */
#define A_FIS   1024
#define A_TAB   1280
#define A_CDB   (A_TAB + 64)
#define A_PRD   (A_TAB + 128)

struct port {
    union {                             /* muss vorn stehen */
        struct dmadev m;
        struct cdrom cd;
    };
    struct mutex lock;
    volatile uint8_t *r;                /* Register des Ports */
    uint8_t *a;                         /* seine Seite */
    uint8_t l48;
    uint8_t dir;                        /* CD: braucht die Richtung */
    volatile uint32_t got;              /* aus dem Interrupt */
    struct irqwait w;                   /* h ungenutzt */
};

struct ahci {
    volatile uint8_t *r;
    struct irqh h;
    struct port *port[32];
};

static inline uint32_t rd(volatile uint8_t *r, unsigned o)
{
    return *(volatile uint32_t *)(r + o);
}
static inline void wr(volatile uint8_t *r, unsigned o, uint32_t v)
{
    *(volatile uint32_t *)(r + o) = v;
}

static void ahci_irq(void *arg)
{
    struct ahci *h = arg;
    uint32_t is = rd(h->r, HIS), s;
    unsigned p;

    if (!is)
        return;
    for (p = 0; p < 32; p++) {
        struct port *t = h->port[p];
        if (!(is >> p & 1) || !t)
            continue;
        s = rd(t->r, PIS);
        wr(t->r, PIS, s);
        t->got |= s;
        event_set(&t->w.ev);
    }
    wr(h->r, HIS, is);
}

/* bis die Bits weg sind; 0 oder -1 */
static int gone(volatile uint8_t *r, unsigned o, uint32_t bits, uint32_t ms)
{
    uint64_t end = hal_clock() + hal_ms(ms);
    while (rd(r, o) & bits) {
        if (hal_clock() > end)
            return -1;
        thread_yield();
    }
    return 0;
}

static void port_stop(volatile uint8_t *r)
{
    wr(r, PCMD, rd(r, PCMD) & ~C_ST);
    gone(r, PCMD, C_CR, 500);
    wr(r, PCMD, rd(r, PCMD) & ~C_FRE);
    gone(r, PCMD, C_FR, 500);
}

static void port_run(volatile uint8_t *r)
{
    wr(r, PCMD, rd(r, PCMD) | C_FRE);
    wr(r, PSERR, 0xFFFFFFFFUL);
    wr(r, PIS, 0xFFFFFFFFUL);
    gone(r, PTFD, 0x88, 2000);          /* BSY, DRQ */
    wr(r, PCMD, rd(r, PCMD) | C_ST);
}

static int done(void *arg)
{
    struct port *t = arg;
    return !(rd(t->r, PCI_) & 1) || (rd(t->r, PIS) | t->got) & IS_ERR;
}

/* cdb: Paket fuer ein CD-Laufwerk, sonst 0 */
static int command(struct port *t, uint8_t cmd, uint64_t lba, uint32_t n,
                   const struct dmaseg *s, unsigned ns, int write, uint32_t ms,
                   const uint8_t *cdb)
{
    uint32_t *head = (uint32_t *)t->a, *prd = (uint32_t *)(t->a + A_PRD);
    uint8_t *f = t->a + A_TAB;
    unsigned i;
    int r;

    memset(f, 0, 64);                   /* FIS: Register, Host -> Platte */
    f[0] = 0x27;
    f[1] = 0x80;
    f[2] = cmd;
    f[4] = (uint8_t)lba;
    f[5] = (uint8_t)(lba >> 8);
    f[6] = (uint8_t)(lba >> 16);
    f[7] = 0x40;
    if (t->l48) {
        f[8] = (uint8_t)(lba >> 24);
        f[9] = (uint8_t)(lba >> 32);
        f[10] = (uint8_t)(lba >> 40);
    } else
        f[7] |= lba >> 24 & 15;
    f[12] = (uint8_t)n;
    f[13] = (uint8_t)(n >> 8);
    if (cdb) {
        f[3] = (uint8_t)(ns ? 1 | t->dir : 0);  /* Daten per DMA */
        f[7] = 0;
        memcpy(t->a + A_CDB, cdb, 12);
        memset(t->a + A_CDB + 12, 0, 4);
    }
    for (i = 0; i < ns; i++, prd += 4) {
        prd[0] = s[i].phys;
        prd[1] = prd[2] = 0;
        prd[3] = s[i].len - 1;
    }
    head[0] = 5 | (cdb ? 0x20UL : 0) | (write ? 0x40UL : 0) | (uint32_t)ns << 16;
    head[1] = 0;
    head[2] = hal_v2p(f);
    head[3] = 0;
    wr(t->r, PIS, 0xFFFFFFFFUL);
    t->got = 0;
    event_reset(&t->w.ev);
    __asm__ volatile("" : : : "memory");
    wr(t->r, PCI_, 1);
    r = irqwait(&t->w, done, t, ms);
    t->m.err = r ? 0xFF : (uint8_t)(rd(t->r, PTFD) >> 8);
    if (!r && !((rd(t->r, PIS) | t->got) & IS_ERR) && !(rd(t->r, PTFD) & 0x21))
        return 0;
    port_stop(t->r);                    /* beendet auch ein haengendes DMA */
    if (r || rd(t->r, PCMD) & (C_CR | C_FR) || rd(t->r, PTFD) & 0x88) {
        /* reicht nicht: Leitung neu aufbauen, wie Aus- und Einstecken */
        uint32_t c = rd(t->r, PSCTL) & ~15UL;
        wr(t->r, PSCTL, c | 1);         /* COMRESET, mindestens 1 ms */
        thread_sleep(5);
        wr(t->r, PSCTL, c);
        for (i = 0; i < 100 && (rd(t->r, PSSTS) & 15) != 3; i++)
            thread_sleep(10);
        wr(t->r, PSERR, 0xFFFFFFFFUL);
        for (i = 0; i < 1000 && rd(t->r, PTFD) & 0x80; i++)
            thread_sleep(10);           /* die Platte faengt von vorn an */
    }
    port_run(t->r);
    return -1;
}

static int go(struct dmadev *m, int op, uint64_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns)
{
    struct port *t = (struct port *)m;
    static const uint8_t cmd[2][3] = { { 0xC8, 0xCA, 0xE7 },
                                       { 0x25, 0x35, 0xEA } };
    return command(t, cmd[t->l48][op], lba, n, s, ns, op == D_WRITE,
                   30000, 0);
}

static int ahci_packet(struct cdrom *c, const uint8_t *cdb,
                       const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct port *t = (struct port *)c;
    if (!command(t, 0xA0, 0, 0, s, ns, 0, ms, cdb))
        return 0;
    c->sense = 1;
    return t->m.err == 0xFF ? -1 : 1;
}

/* Platte am Port? id: eine Seite */
static int identify(struct port *t, unsigned nr, uint16_t *id)
{
    struct dmaseg s = { hal_v2p(id), 512 };
    char model[41];
    uint64_t n;
    unsigned i;

    i = rd(t->r, PSIG) == 0xEB140101UL;
    if ((!i && rd(t->r, PSIG) != 0x101) ||
        command(t, i ? 0xA1 : 0xEC, 0, 0, &s, 1, 0, 5000, 0) ||
        (i && (id[0] & 0xDF03) != 0x8500))
        return -1;
    if (i) {
        t->dir = id[62] & 0x8000 ? 4 : 0;
        t->cd.packet = ahci_packet;
    }
    n = id[60] | (uint32_t)id[61] << 16;
    if (id[83] & 0x400) {
        t->l48 = 1;
        n = id[100] | (uint32_t)id[101] << 16 | (uint64_t)id[102] << 32 |
            (uint64_t)id[103] << 48;
    }
    for (i = 0; i < 40; i += 2) {
        model[i] = (char)(id[27 + i / 2] >> 8);
        model[i + 1] = (char)id[27 + i / 2];
    }
    for (i = 40; i && (model[i - 1] == ' ' || !model[i - 1]); i--)
        ;
    model[i] = 0;
    t->m.lock = &t->lock;
    t->m.maxsec = 128;
    t->m.maxseg = DMA_SEGS;
    if (t->cd.packet) {
        t->l48 = 0;
        ksnprintf(t->m.b.name, sizeof t->m.b.name, "CD SATA %u", nr);
        cd_add(&t->cd, model);
        return 0;
    }
    /* Wort 106: Sektoren groesser als 512 Byte */
    if (!n || ((id[106] & 0xD000) == 0x5000 &&
               dma_ssize(&t->m, (id[117] | (uint32_t)id[118] << 16) * 2))) {
        kprintf("SATA %u: %s, Sektorgröße geht nicht\n", nr, model);
        return -1;
    }
    t->m.go = go;
    ksnprintf(t->m.b.name, sizeof t->m.b.name, "SATA %u", nr);
    dma_add(&t->m, n, model);
    return 0;
}

/* Verbindungen: 0 = keine, 1 = im Aufbau, 3 = steht. Nach der Firmware
 * stehen sie schon; nur wer gerade erst eingeschaltet wird, braucht Zeit */
static void link_up(volatile uint8_t *r, uint32_t pi)
{
    unsigned p, i, cold = 0;

    for (p = 0; p < 32; p++)
        if (pi >> p & 1) {
            volatile uint8_t *q = r + 0x100 + p * 0x80;
            port_stop(q);               /* die Firmware liess ihn laufen */
            wr(q, PIE, 0);
            if (~rd(q, PCMD) & (C_SUD | C_POD)) {
                cold = 1;
                wr(q, PCMD, rd(q, PCMD) | C_SUD | C_POD);
            }
        }
    if (cold)
        thread_sleep(30);
    for (i = 0; i < 100; i++) {
        for (p = 0; p < 32; p++)
            if (pi >> p & 1 && (rd(r + 0x100 + p * 0x80, PSSTS) & 15) == 1)
                break;
        if (p == 32)
            break;
        thread_sleep(10);
    }
}

void ahci_probe(uint32_t loc)
{
    static uint8_t count;
    struct ahci *h;
    volatile uint8_t *r;
    uint32_t pi, page, id, i;
    unsigned irq, p;
    int io;
    uint64_t bar = pci_bar(loc, 5, &io);

    if (io || !bar || !(h = kmalloc(sizeof *h)))
        return;
    memset(h, 0, sizeof *h);
    irq = pci_enable(loc);
    h->r = r = hal_map_io(bar, 0x1100);
    id = page_alloc();
    if (!r || id == NOPAGE) {
        kprintf("AHCI: Register nicht erreichbar\n");
        if (id != NOPAGE)
            page_free(id);
        kfree(h);
        return;
    }
    if (rd(r, VS) >= 0x10200 && rd(r, CAP2) & 1) {      /* BIOS gibt ab */
        wr(r, BOHC, rd(r, BOHC) | 2);
        for (i = 0; i < 200 && rd(r, BOHC) & 1; i++)
            thread_sleep(10);
    }
    wr(r, GHC, rd(r, GHC) | 0x80000000UL);
    wr(r, GHC, rd(r, GHC) & ~2UL);
    pi = rd(r, PI);
    link_up(r, pi);
    wr(r, HIS, 0xFFFFFFFFUL);
    if (irq) {
        h->h.fn = ahci_irq;
        h->h.arg = h;
        hal_irq_attach(irq, &h->h);
        wr(r, GHC, rd(r, GHC) | 2);
    }
    dev_use("AHCI");
    kprintf("AHCI %u.%u (PCI %02x:%02x)\n", (unsigned)(rd(r, VS) >> 16),
            (unsigned)(rd(r, VS) >> 8 & 255), (unsigned)(loc >> 8),
            (unsigned)(loc >> 3 & 31));
    for (p = 0; p < 32; p++) {
        volatile uint8_t *q = r + 0x100 + p * 0x80;
        struct port *t;
        if (!(pi >> p & 1) || (rd(q, PSSTS) & 15) != 3)
            continue;
        t = kmalloc(sizeof *t);
        page = page_alloc();
        if (!t || page == NOPAGE) {
            if (page != NOPAGE)
                page_free(page);
            kfree(t);
            break;
        }
        memset(t, 0, sizeof *t);
        mutex_init(&t->lock);
        t->r = q;
        t->a = hal_p2v(page);
        memset(t->a, 0, PAGE_SIZE);
        irqwait_init(&t->w, 0, 0, 0);
        t->w.poll = !irq;
        wr(q, PCLB, page);
        wr(q, PCLB + 4, 0);
        wr(q, PFB, page + A_FIS);
        wr(q, PFB + 4, 0);
        h->port[p] = t;
        port_run(q);
        wr(q, PIE, irq ? IE_ALL : 0);
        if (!identify(t, count, hal_p2v(id))) {
            count++;
            continue;
        }
        wr(q, PIE, 0);                  /* nichts Brauchbares */
        port_stop(q);
        h->port[p] = 0;
        page_free(page);
        kfree(t);
    }
    page_free(id);
}
