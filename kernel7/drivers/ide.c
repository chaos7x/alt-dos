/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE-Platten und CD-Laufwerke an den beiden ueblichen Kanaelen
 *
 * PIO mit Interrupt: waehrend die Platte sucht, laufen andere Threads. Nach
 * jedem Wecken zaehlt trotzdem der Status; bleibt der Interrupt dreimal aus,
 * obwohl das Geraet fertig ist, fragt der Kanal nur noch ab. Verfahren und
 * Erkennung wie IDE.SYS der 6.x (drivers/ide.c), neu geschrieben. LBA oder
 * CHS mit der Geometrie, die das BIOS eingestellt hat; Nummern mit 48 Bit nur
 * fuer Sektoren hinter 128 GB, davor genuegen die kuerzeren Befehle. DMA kommt
 * spaeter. */
#include "dma.h"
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
    uint8_t lba;                        /* 2: auch mit 48 Bit */
    uint8_t multi;                      /* Sektoren je Interrupt */
    uint8_t noflush;                    /* kennt FLUSH CACHE nicht */
    uint16_t cyls, heads, spt;
};

struct cdunit {
    struct cdrom cd;                    /* muss vorn stehen */
    struct unit u;                      /* nur c und sel */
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
                if (!(s & ST_BSY) && (!want || s & (want | ST_ERR)) &&
                    ++c->miss == 3) {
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

/* Der letzte Sektor, den 28 Bit erreichen, zaehlt schon zu den hohen: manche
 * Platten lehnen ihn mit den alten Befehlen ab */
#define FAR_LBA 0x0FFFFFFFUL

static int issue(struct unit *u, uint64_t at, uint32_t n, int write)
{
    uint16_t p = u->c->base;
    uint32_t head, sect, cyl, lba = (uint32_t)at;
    int far = u->lba > 1 && at + n > FAR_LBA;
    uint8_t cmd = write ? (u->multi > 1 ? 0xC5 : 0x30)
                        : (u->multi > 1 ? 0xC4 : 0x20);

    if (far) {
        cmd = write ? (u->multi > 1 ? 0x39 : 0x34) : (u->multi > 1 ? 0x29 : 0x24);
        sect = lba & 255;
        cyl = lba >> 8 & 0xFFFF;
        head = 0x40;
    } else if (u->lba) {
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
    if (far) {                          /* jedes Register zweimal, oben zuerst */
        outb((uint16_t)(p + R_COUNT), (uint8_t)(n >> 8));
        outb((uint16_t)(p + R_SECT), (uint8_t)(lba >> 24));
        outb((uint16_t)(p + R_CYL_LO), (uint8_t)(at >> 32));
        outb((uint16_t)(p + R_CYL_HI), (uint8_t)(at >> 40));
    }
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

static int ide_read(struct blkdev *b, uint64_t lba, uint32_t n,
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
        int s = issue(u, lba, want, 0);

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
            kprintf("%s: ab Sektor %llu nicht lesbar (Status %02x, Fehler %02x)\n",
                    b->name, lba, inb(c->ctl),
                    inb((uint16_t)(c->base + R_ERROR)));
            r = NK_E_IO;
        }
    }
    mutex_unlock(&c->lock);
    return r;
}

static int ide_write(struct blkdev *b, uint64_t lba, uint32_t n,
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
        int s = issue(u, lba, want, 1);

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
            kprintf("%s: ab Sektor %llu nicht beschreibbar (Status %02x, "
                    "Fehler %02x)\n", b->name, lba, inb(c->ctl),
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
        outb((uint16_t)(c->base + R_CMD), u->lba > 1 ? 0xEA : 0xE7);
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

/* --- CD-Laufwerke (ATAPI) ----------------------------------------------- */

/* Ein Paket schicken. Das Laufwerk sagt je Stueck, wie viele Byte es gerade
 * liefert. cdrom.c haelt die Sperre des Kanals. */
static int ide_packet(struct cdrom *cd, const uint8_t *cdb,
                      const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct unit *u = &((struct cdunit *)cd)->u;
    struct chan *c = u->c;
    uint16_t p = c->base;
    uint32_t at = 0, n, k;
    int st;

    if (pick(u, 0) < 0)
        goto weg;
    outb((uint16_t)(p + R_ERROR), 0);   /* ohne DMA */
    outb((uint16_t)(p + R_CYL_LO), 0);
    outb((uint16_t)(p + R_CYL_HI), 0x80);       /* hoechstens 32 KB je Stueck */
    outb((uint16_t)(p + R_CMD), 0xA0);
    settle(c);
    st = wait_status(c, ST_DRQ, 5000, 0);       /* oft ohne Interrupt */
    if (st < 0)
        goto weg;
    if (!(st & ST_DRQ)) {
        cd->sense = 1;
        return 1;
    }
    event_reset(&c->ev);
    outsw(p, cdb, 6);
    settle(c);
    for (;;) {
        st = wait_status(c, 0, ms, 1);
        if (st < 0)
            goto weg;
        if (!(st & ST_DRQ))
            break;
        n = inb((uint16_t)(p + R_CYL_LO)) |
            (uint32_t)inb((uint16_t)(p + R_CYL_HI)) << 8;
        event_reset(&c->ev);
        n = (n + 1) & ~1UL;
        while (n && ns) {
            k = s->len - at < n ? s->len - at : n;
            insw(p, (char *)hal_p2v(s->phys) + at, k >> 1);
            n -= k;
            at += k;
            if (at == s->len) {
                at = 0;
                s++;
                ns--;
            }
        }
        for (; n; n -= 2)               /* mehr als bestellt */
            inw(p);
        settle(c);
    }
    if (st & (ST_ERR | ST_DF)) {
        cd->sense = 1;
        return 1;
    }
    return 0;
weg:
    reset(u);
    return -1;
}

/* Bezeichnung aus IDENTIFY nach m[41] */
static void model_of(char *m, const uint16_t *id)
{
    uint32_t i;
    for (i = 0; i < 40; i += 2) {
        m[i] = (char)(id[27 + i / 2] >> 8);
        m[i + 1] = (char)id[27 + i / 2];
    }
    for (i = 40; i && (m[i - 1] == ' ' || !m[i - 1]); i--)
        ;
    m[i] = 0;
}

/* Nicht jedes ATAPI-Laufwerk zeigt noch seine Signatur: das BIOS hat mit der
 * Platte daneben gearbeitet. Also fragen; wo nichts ist, bleibt Status 0. */
static void probe_cd(struct chan *c, unsigned dev, uint16_t *id)
{
    struct cdunit *d;
    char model[41];
    int s;

    outb((uint16_t)(c->base + R_CMD), 0xA1);    /* IDENTIFY PACKET DEVICE */
    settle(c);
    if (!inb(c->ctl))
        return;
    s = wait_status(c, ST_DRQ, 3000, 0);
    if (s < 0 || !(s & ST_DRQ))
        return;
    insw(c->base, id, 256);
    /* Paketgeraet, CD, 12 Byte je Paket */
    if ((id[0] & 0xDF03) != 0x8500 || !(d = kmalloc(sizeof *d)))
        return;
    memset(d, 0, sizeof *d);
    d->u.c = c;
    d->u.sel = (uint8_t)(0xA0 | dev << 4);
    d->cd.m.lock = &c->lock;
    d->cd.m.maxsec = 128;
    d->cd.m.maxseg = DMA_SEGS;
    d->cd.packet = ide_packet;
    ksnprintf(d->cd.m.b.name, sizeof d->cd.m.b.name, "CD IDE %u",
              (c == chan + 1) * 2 + dev);
    model_of(model, id);
    cd_add(&d->cd, model);
}

static void probe(struct chan *c, unsigned dev, uint16_t *id)
{
    struct unit *u;
    uint16_t p = c->base;
    char model[41];
    uint64_t n;
    int s;

    outb((uint16_t)(p + R_DRIVE), (uint8_t)(0xA0 | dev << 4));
    settle(c);
    s = inb(c->ctl);
    if (!s) {                           /* nach dem Reset so bei ATAPI */
        probe_cd(c, dev, id);
        return;
    }
    if (s == 0xFF || s == 0x7F || wait_status(c, 0, 5000, 0) < 0)
        return;
    outb((uint16_t)(p + R_CMD), 0xEC);  /* IDENTIFY DEVICE */
    settle(c);
    if (!inb(c->ctl))
        return;
    s = wait_status(c, ST_DRQ, 5000, 0);
    if (s < 0)
        return;
    if (!(s & ST_DRQ)) {                /* CD-Laufwerk oder WD1003 */
        probe_cd(c, dev, id);
        return;
    }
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
        /* 83: gilt (14/15 = 01) und kann Nummern mit 48 Bit */
        if ((id[83] & 0xC400) == 0x4400) {
            uint64_t m = id[100] | (uint32_t)id[101] << 16 |
                         (uint64_t)id[102] << 32 | (uint64_t)id[103] << 48;
            if (m >= n) {
                n = m;
                u->lba = 2;
            }
        }
        /* 106: Sektoren groesser als 512 Byte */
        if ((id[106] & 0xD000) == 0x5000)
            n = 0;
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
    model_of(model, id);
    kprintf("%s: %s, %u MB, %s, %u Sektoren je Interrupt\n", u->b.name, model,
            (unsigned)(n >> 11), u->lba > 1 ? "LBA48" : u->lba ? "LBA" : "CHS", u->multi);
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
