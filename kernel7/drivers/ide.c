/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE-Platten an den beiden ueblichen Kanaelen
 *
 * PIO mit Interrupt: waehrend die Platte sucht, laufen andere Threads. Nach
 * jedem Wecken zaehlt trotzdem der Status; bleibt der Interrupt dreimal aus,
 * obwohl das Geraet fertig ist, fragt der Kanal nur noch ab. Verfahren und
 * Erkennung wie IDE.SYS der 6.x (drivers/ide.c), neu geschrieben. LBA28 oder
 * CHS mit der Geometrie, die das BIOS eingestellt hat. DMA kommt spaeter. */
#include "fs.h"
#include "nkapi.h"
#include "hal_io.h"

#define R_ERROR   1
#define R_COUNT   2
#define R_SECT    3
#define R_CYL_LO  4
#define R_CYL_HI  5
#define R_DRIVE   6
#define R_STATUS  7                     /* lesen quittiert den Interrupt */
#define R_CMD     7

#define ST_BSY    0x80
#define ST_DF     0x20
#define ST_DRQ    0x08
#define ST_ERR    0x01

struct chan {
    uint16_t base, ctl;                 /* ctl: Status ohne Quittung */
    uint8_t irq, poll, miss;
    struct waitobj ev;
    struct mutex lock;
    struct irqh h;
};
static struct chan chan[2] = {
    { .base = 0x1F0, .ctl = 0x3F6, .irq = 14 },
    { .base = 0x170, .ctl = 0x376, .irq = 15 },
};

struct unit {
    struct blkdev b;
    struct chan *c;
    uint8_t sel;                        /* A0h oder B0h */
    uint8_t lba;
    uint8_t multi;                      /* Sektoren je Interrupt */
    uint8_t noflush;                    /* kennt FLUSH CACHE nicht */
    uint16_t cyls, heads, spt;
};

static void ide_irq(void *arg)
{
    struct chan *c = arg;
    inb((uint16_t)(c->base + R_STATUS));
    event_set(&c->ev);
}

static void settle(struct chan *c)      /* 400 ns, bis der Status gilt */
{
    unsigned i;
    for (i = 0; i < 4; i++)
        inb(c->ctl);
}

/* Bis BSY weg ist und (want) DRQ oder ein Fehler da. Status oder -1 */
static int wait_status(struct chan *c, uint8_t want, uint32_t ms, int irq)
{
    uint64_t end = hal_clock() + hal_ms(ms);
    unsigned spin = 0;

    for (;;) {
        uint8_t s = inb(c->ctl);
        if (!(s & ST_BSY) && (!want || s & (want | ST_ERR | ST_DF)))
            return s;
        if (hal_clock() > end)
            return -1;
        if (irq && !c->poll) {
            if (wait_one(&c->ev, 20) != WAIT_TIMEOUT)
                c->miss = 0;
            else {
                s = inb(c->ctl);
                if (!(s & ST_BSY) && s & (want | ST_ERR) && ++c->miss == 3) {
                    c->poll = 1;
                    kprintf("IDE: IRQ %u bleibt aus, Abfrage statt "
                            "Interrupt\n", c->irq);
                }
            }
        } else if (++spin > 100)
            thread_sleep(1);
    }
}

static int pick(struct unit *u, uint8_t head)
{
    struct chan *c = u->c;
    if (wait_status(c, 0, 5000, 0) < 0)
        return -1;
    outb((uint16_t)(c->base + R_DRIVE), (uint8_t)(u->sel | head));
    settle(c);
    return wait_status(c, 0, 5000, 0);
}

static void set_multi(struct unit *u)
{
    if (u->multi < 2)
        return;
    outb((uint16_t)(u->c->base + R_COUNT), u->multi);
    outb((uint16_t)(u->c->base + R_CMD), 0xC6);
    settle(u->c);
    if (wait_status(u->c, 0, 1000, 0) & (ST_ERR | ST_DF))
        u->multi = 1;                   /* -1 trifft hier ebenso zu */
}

static int issue(struct unit *u, uint32_t lba, uint32_t n, uint8_t cmd)
{
    uint16_t p = u->c->base;
    uint32_t head, sect, cyl;

    if (u->lba) {
        sect = lba & 255;
        cyl = lba >> 8 & 0xFFFF;
        head = 0x40 | (lba >> 24 & 15);
    } else {
        uint32_t t = lba / u->spt;
        sect = lba % u->spt + 1;
        cyl = t / u->heads;
        head = t % u->heads;
    }
    if (pick(u, (uint8_t)head) < 0)
        return -1;
    event_reset(&u->c->ev);
    outb((uint16_t)(p + R_COUNT), (uint8_t)n);
    outb((uint16_t)(p + R_SECT), (uint8_t)sect);
    outb((uint16_t)(p + R_CYL_LO), (uint8_t)cyl);
    outb((uint16_t)(p + R_CYL_HI), (uint8_t)(cyl >> 8));
    outb((uint16_t)(p + R_CMD), cmd);
    settle(u->c);
    return 0;
}

static void reset(struct unit *u)       /* beide Laufwerke des Kanals */
{
    struct chan *c = u->c;
    outb(c->ctl, 4);
    thread_sleep(2);
    outb(c->ctl, 0);
    thread_sleep(5);
    wait_status(c, 0, 10000, 0);
}

static int ide_read(struct blkdev *b, uint32_t lba, uint32_t n,
                    void *const *pg, uint32_t sec)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    unsigned tries = 0;
    int r = 0;

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(&c->lock);
    while (n && !r) {
        uint32_t want = n < 256 ? n : 256, done = 0;
        int s = issue(u, lba, want, u->multi > 1 ? 0xC4 : 0x20);

        while (s >= 0 && done < want) {
            uint32_t k = want - done < u->multi ? want - done : u->multi;
            s = wait_status(c, ST_DRQ, 10000, 1);
            if (s < 0 || s & (ST_ERR | ST_DF) || !(s & ST_DRQ)) {
                s = -1;
                break;
            }
            event_reset(&c->ev);        /* der naechste kommt erst, wenn */
            for (; k; k--, done++, sec++)       /* alles abgeholt ist */
                insw(c->base, (char *)pg[sec >> 3] + (sec & 7) * 512, 256);
            settle(c);
        }
        lba += done;
        n -= done;
        if (s >= 0)
            tries = 0;
        else if (++tries < 4) {         /* ab dem kaputten Sektor nochmal */
            reset(u);
            pick(u, 0);
            set_multi(u);
        } else {
            kprintf("%s: ab Sektor %u nicht lesbar (Status %02x, Fehler %02x)\n",
                    b->name, (unsigned)lba, inb(c->ctl),
                    inb((uint16_t)(c->base + R_ERROR)));
            r = NK_E_IO;
        }
    }
    mutex_unlock(&c->lock);
    return r;
}

static int ide_write(struct blkdev *b, uint32_t lba, uint32_t n,
                     void *const *pg, uint32_t sec)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    unsigned tries = 0;
    int r = 0;

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(&c->lock);
    while (n && !r) {
        uint32_t want = n < 256 ? n : 256, done = 0, i, k;
        int s = issue(u, lba, want, u->multi > 1 ? 0xC5 : 0x30);

        /* fuer den ersten Block meldet sich die Platte ohne Interrupt */
        if (s >= 0)
            s = wait_status(c, ST_DRQ, 10000, 0);
        while (s >= 0 && done < want) {
            if (s & (ST_ERR | ST_DF) || !(s & ST_DRQ)) {
                s = -1;
                break;
            }
            k = want - done < u->multi ? want - done : u->multi;
            event_reset(&c->ev);
            for (i = sec + done; i < sec + done + k; i++)
                outsw(c->base, (char *)pg[i >> 3] + (i & 7) * 512, 256);
            settle(c);
            /* erst mit diesem Status ist der Block angekommen */
            s = wait_status(c, done + k < want ? ST_DRQ : 0, 10000, 1);
            if (s < 0 || s & (ST_ERR | ST_DF))
                s = -1;
            else
                done += k;
        }
        lba += done;
        sec += done;
        n -= done;
        if (s >= 0)
            tries = 0;
        else if (++tries < 4) {
            reset(u);
            pick(u, 0);
            set_multi(u);
        } else {
            kprintf("%s: ab Sektor %u nicht beschreibbar (Status %02x, "
                    "Fehler %02x)\n", b->name, (unsigned)lba, inb(c->ctl),
                    inb((uint16_t)(c->base + R_ERROR)));
            r = NK_E_IO;
        }
    }
    mutex_unlock(&c->lock);
    return r;
}

/* Schreibpuffer der Platte leeren. Alte Platten kennen den Befehl nicht und
 * lehnen ihn ab; die haben auch keinen Puffer, der laenger wartet. */
static int ide_flush(struct blkdev *b)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    int s, r = 0;

    if (u->noflush)
        return 0;
    mutex_lock(&c->lock);
    if (pick(u, 0) < 0)
        r = NK_E_IO;
    else {
        event_reset(&c->ev);
        outb((uint16_t)(c->base + R_CMD), 0xE7);
        settle(c);
        s = wait_status(c, 0, 30000, 1);
        if (s < 0) {
            reset(u);
            r = NK_E_IO;
        } else if (s & (ST_ERR | ST_DF)) {
            if (inb((uint16_t)(c->base + R_ERROR)) & 4)
                u->noflush = 1;         /* ABRT */
            else
                r = NK_E_IO;
        }
    }
    mutex_unlock(&c->lock);
    return r;
}

static void probe(struct chan *c, unsigned dev, uint16_t *id)
{
    struct unit *u;
    uint16_t p = c->base;
    char model[41];
    uint32_t n, i;
    int s;

    outb((uint16_t)(p + R_DRIVE), (uint8_t)(0xA0 | dev << 4));
    settle(c);
    s = inb(c->ctl);
    if (s == 0xFF || s == 0x7F || !s || wait_status(c, 0, 5000, 0) < 0)
        return;
    outb((uint16_t)(p + R_CMD), 0xEC);  /* IDENTIFY DEVICE */
    settle(c);
    if (!inb(c->ctl))
        return;
    s = wait_status(c, ST_DRQ, 5000, 0);
    if (s < 0 || !(s & ST_DRQ))
        return;                         /* CD-ROM (ATAPI) oder WD1003 */
    insw(p, id, 256);
    if (id[0] & 0x8000 || !(u = kmalloc(sizeof *u)))
        return;
    memset(u, 0, sizeof *u);
    u->c = c;
    u->sel = (uint8_t)(0xA0 | dev << 4);
    if (id[53] & 1 && id[54] && id[55] && id[56]) {
        u->cyls = id[54];               /* gerade eingestellt */
        u->heads = id[55];
        u->spt = id[56];
    } else {
        u->cyls = id[1];
        u->heads = id[3];
        u->spt = id[6];
    }
    if (id[49] & 0x200) {
        u->lba = 1;
        n = id[60] | (uint32_t)id[61] << 16;
    } else {
        n = (uint32_t)u->cyls * u->heads * u->spt;
        if (!n || u->heads > 16)
            n = 0;
    }
    if (!n) {
        kfree(u);
        return;
    }
    u->multi = (uint8_t)(id[47] & 0xFF);
    if (u->multi > 16)
        u->multi = 16;
    if (!u->multi || u->multi & (u->multi - 1))
        u->multi = 1;
    set_multi(u);
    u->b.read = ide_read;
    u->b.write = ide_write;
    u->b.flush = ide_flush;
    u->b.sectors = n;
    ksnprintf(u->b.name, sizeof u->b.name, "IDE %u", (c == chan + 1) * 2 + dev);
    for (i = 0; i < 40; i += 2) {
        model[i] = (char)(id[27 + i / 2] >> 8);
        model[i + 1] = (char)id[27 + i / 2];
    }
    for (i = 40; i && (model[i - 1] == ' ' || !model[i - 1]); i--)
        ;
    model[i] = 0;
    kprintf("%s: %s, %u MB, %s, %u Sektoren je Interrupt\n", u->b.name, model,
            (unsigned)(n >> 11), u->lba ? "LBA" : "CHS", u->multi);
    blk_add(&u->b);
}

void ide_init(void)
{
    uint32_t page = page_alloc();
    unsigned i;

    if (page == NOPAGE)
        return;
    for (i = 0; i < 2; i++) {
        struct chan *c = &chan[i];
        uint8_t s = inb(c->ctl);        /* erst lesen */
        event_init(&c->ev, WO_AUTO, 0);
        mutex_init(&c->lock);
        if (s == 0xFF || s == 0x7F)
            continue;
        outb(c->ctl, 2);                /* bei der Suche ohne Interrupt */
        probe(c, 0, hal_p2v(page));
        probe(c, 1, hal_p2v(page));
        inb((uint16_t)(c->base + R_STATUS));
        c->h.fn = ide_irq;
        c->h.arg = c;
        hal_irq_attach(c->irq, &c->h);
        outb(c->ctl, 0);
    }
    page_free(page);
}
