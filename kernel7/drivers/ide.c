/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE-Platten und CD-Laufwerke an den beiden ueblichen Kanaelen
 *
 * Am PCI holt sich der Controller die Daten selbst (DMA, Einrichtung in
 * idepci.c), sonst PIO mit Interrupt: waehrend die Platte sucht, laufen andere Threads. Nach
 * jedem Wecken zaehlt trotzdem der Status; bleibt der Interrupt dreimal aus,
 * obwohl das Geraet fertig ist, fragt der Kanal nur noch ab. Verfahren und
 * Erkennung wie IDE.SYS der 6.x (drivers/ide.c), neu geschrieben. LBA oder
 * CHS mit der Geometrie, die das BIOS eingestellt hat; Nummern mit 48 Bit nur
 * fuer Sektoren hinter 128 GB, davor genuegen die kuerzeren Befehle.
 *
 * Scheitert ein Auftrag mit DMA, laeuft er mit PIO noch einmal; das findet auch
 * den kaputten Sektor. Geht es mit PIO und haeuft sich, bleibt das Laufwerk
 * dabei. */
#include "ide.h"
#include "hal_io.h"

#define ST_BSY    0x80
#define ST_DF     0x20
#define ST_DRQ    0x08
#define ST_ERR    0x01

struct chan ide_chan[2] = {
    { .base = 0x1F0, .ctl = 0x3F6, .irq = 14 },
    { .base = 0x170, .ctl = 0x376, .irq = 15 },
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

#define W_DMA 0xFF                      /* Auftrag mit DMA ist zu Ende */

/* Status, wenn das Erwartete da ist, sonst -1. Bei DMA zaehlt der Merker des
 * Controllers: der kommt erst, wenn auch das letzte Byte im Speicher ist */
static int ready(struct chan *c, uint8_t want)
{
    uint8_t s;

    if (want == W_DMA) {
        uint8_t b = inb((uint16_t)(c->bm + BM_STATUS));
        s = inb(c->ctl);
        return !(s & ST_BSY) &&
               (b & BMS_IRQ || (!(b & BMS_BUSY) && !(s & ST_DRQ))) ? s : -1;
    }
    s = inb(c->ctl);
    return !(s & ST_BSY) && (!want || s & (want | ST_ERR | ST_DF)) ? s : -1;
}

/* Bis BSY weg ist und (want) DRQ oder ein Fehler da. Status oder -1 */
static int wait_status(struct chan *c, uint8_t want, uint32_t ms, int irq)
{
    uint64_t end = hal_clock() + hal_ms(ms);
    unsigned spin = 0;

    for (;;) {
        int s = ready(c, want);
        if (s >= 0)
            return s;
        if (hal_clock() > end)
            return -1;
        if (irq && !c->poll) {
            if (wait_one(&c->ev, 20) != WAIT_TIMEOUT)
                c->miss = 0;
            else if (ready(c, want) >= 0 && ++c->miss == 3) {
                c->poll = 1;
                kprintf("IDE: IRQ %u bleibt aus, Abfrage statt Interrupt\n",
                        c->irq);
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

/* Ohne LBA zaehlt die Platte nach der Geometrie, die das BIOS eingestellt hat.
 * Ein Reset kann sie vergessen: dann traefe jeder Sektor daneben. */
static void set_geo(struct unit *u)
{
    if (u->lba)
        return;
    outb((uint16_t)(u->c->base + R_DRIVE), (uint8_t)(u->sel | (u->heads - 1)));
    outb((uint16_t)(u->c->base + R_COUNT), (uint8_t)u->spt);
    outb((uint16_t)(u->c->base + R_CMD), 0x91);
    settle(u->c);
    wait_status(u->c, 0, 1000, 0);
}

/* Der letzte Sektor, den 28 Bit erreichen, zaehlt schon zu den hohen: manche
 * Platten lehnen ihn mit den alten Befehlen ab */
#define FAR_LBA 0x0FFFFFFFUL

static int issue(struct unit *u, uint64_t at, uint32_t n, int write, int dma)
{
    uint16_t p = u->c->base;
    uint32_t head, sect, cyl, lba = (uint32_t)at;
    int far = u->lba > 1 && at + n > FAR_LBA;
    /* einzeln, mehrere je Interrupt, DMA; lesen und schreiben, dann 48 Bit */
    static const uint8_t cmds[3][4] = {
        { 0x20, 0x30, 0x24, 0x34 }, { 0xC4, 0xC5, 0x29, 0x39 },
        { 0xC8, 0xCA, 0x25, 0x35 }
    };
    uint8_t cmd = cmds[dma ? 2 : u->multi > 1][far * 2 + write];

    if (far) {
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

int ide_setdma(struct unit *u, uint8_t mode)
{
    struct chan *c = u->c;
    int s;

    if (pick(u, 0) < 0)
        return 0;
    outb((uint16_t)(c->base + R_ERROR), 3);     /* SET FEATURES: Betriebsart */
    outb((uint16_t)(c->base + R_COUNT), mode);
    outb((uint16_t)(c->base + R_CMD), 0xEF);
    settle(c);
    s = wait_status(c, 0, 1000, 0);
    return s >= 0 && !(s & (ST_ERR | ST_DF));
}

/* So viele der n Sektoren, wie in die Tabelle passen. Wie viele es waren, 0 =
 * mit PIO noch einmal */
static uint32_t dma_xfer(struct unit *u, uint64_t lba, uint32_t n,
                         void *const *pg, uint32_t sec, int write)
{
    struct chan *c = u->c;
    uint16_t bm = c->bm;
    uint8_t dir = write ? 0 : 8, b;
    uint32_t i, k = 0, o, m;
    int s;

    for (i = 0; k < n && i < IDE_PRDS; i++) {
        o = (sec + k) & 7;
        m = n - k < 8 - o ? n - k : 8 - o;
        c->prd[i * 2] = hal_v2p(pg[(sec + k) >> 3]) + o * 512;
        c->prd[i * 2 + 1] = m * 512;
        k += m;
    }
    c->prd[i * 2 - 1] |= 0x80000000UL;          /* Ende */
    __asm__ volatile("" : : : "memory");
    outb((uint16_t)(bm + BM_CMD), dir);
    outl((uint16_t)(bm + BM_TABLE), hal_v2p(c->prd));
    b = inb((uint16_t)(bm + BM_STATUS)) & BMS_KEEP;
    outb((uint16_t)(bm + BM_STATUS), b | BMS_ERR | BMS_IRQ);
    s = issue(u, lba, k, write, 1);
    if (s >= 0) {
        outb((uint16_t)(bm + BM_CMD), dir | 1);
        s = wait_status(c, W_DMA, 30000, 1);
    }
    b = inb((uint16_t)(bm + BM_STATUS));        /* vor dem Anhalten: danach */
    outb((uint16_t)(bm + BM_CMD), dir);         /* ist BMS_BUSY immer weg */
    outb((uint16_t)(bm + BM_STATUS), (b & BMS_KEEP) | BMS_ERR | BMS_IRQ);
    __asm__ volatile("" : : : "memory");
    if (s >= 0 && !(s & (ST_ERR | ST_DF | ST_DRQ)) &&
        !(b & (BMS_ERR | BMS_BUSY))) {  /* BUSY: zu wenig uebertragen */
        if (u->dmabad)
            u->dmabad--;
        return k;
    }
    return 0;
}

/* Ein Auftrag ging mit DMA nicht und mit PIO schon: am Sektor liegt es nicht */
static void dma_blame(struct unit *u)
{
    u->dmabad += 64;
    if (u->dmabad < 192)
        return;
    u->dma = 0;
    kprintf("%s: DMA scheitert, weiter mit PIO\n", u->b.name);
}

static void reset(struct unit *u)       /* beide Laufwerke des Kanals */
{
    struct chan *c = u->c;
    unsigned i;
    outb(c->ctl, 4);
    thread_sleep(2);
    outb(c->ctl, 0);
    thread_sleep(5);
    wait_status(c, 0, 30000, 0);        /* so lange darf sie anlaufen */
    for (i = 0; i < 2; i++)
        if (c->u[i] && pick(c->u[i], 0) >= 0) {
            set_geo(c->u[i]);
            set_multi(c->u[i]);
            if (c->u[i]->dma)
                ide_setdma(c->u[i], c->u[i]->dma);
        }
}

static int ide_read(struct blkdev *b, uint64_t lba, uint32_t n,
                    void *const *pg, uint32_t sec)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    unsigned tries = 0;
    int r = 0, pio = 0;                 /* pio: nur fuer diesen Auftrag */

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(c->lock);
    while (n && !r) {
        uint32_t want = n < 256 ? n : 256, done = 0;
        int s;

        if (u->dma && !pio) {
            done = dma_xfer(u, lba, want, pg, sec, 0);
            sec += done;
            want = done;
            pio = !done;
            s = done ? 0 : -1;
        } else
            s = issue(u, lba, want, 0, 0);
        while (s >= 0 && done < want) {
            uint32_t k = want - done < u->multi ? want - done : u->multi;
            s = wait_status(c, ST_DRQ, 30000, 1);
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
        if (s >= 0) {
            if (pio && u->dma)
                dma_blame(u);
            tries = 0;
            pio = 0;
        } else if (++tries < 4)           /* ab dem kaputten Sektor nochmal */
            reset(u);
        else {
            kprintf("%s: ab Sektor %llu nicht lesbar (Status %02x, Fehler %02x)\n",
                    b->name, lba, inb(c->ctl),
                    inb((uint16_t)(c->base + R_ERROR)));
            r = NK_E_IO;
        }
    }
    mutex_unlock(c->lock);
    return r;
}

static int ide_write(struct blkdev *b, uint64_t lba, uint32_t n,
                     void *const *pg, uint32_t sec)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    unsigned tries = 0;
    int r = 0, pio = 0;                 /* pio: nur fuer diesen Auftrag */

    if (lba >= b->sectors || n > b->sectors - lba)
        return NK_E_IO;
    mutex_lock(c->lock);
    while (n && !r) {
        uint32_t want = n < 256 ? n : 256, done = 0, i, k;
        int s;

        if (u->dma && !pio) {
            done = want = dma_xfer(u, lba, want, pg, sec, 1);
            pio = !done;
            s = done ? 0 : -1;
        } else {
            /* fuer den ersten Block meldet sich die Platte ohne Interrupt */
            s = issue(u, lba, want, 1, 0);
            if (s >= 0)
                s = wait_status(c, ST_DRQ, 30000, 0);
        }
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
            s = wait_status(c, done + k < want ? ST_DRQ : 0, 30000, 1);
            if (s < 0 || s & (ST_ERR | ST_DF))
                s = -1;
            else
                done += k;
        }
        lba += done;
        sec += done;
        n -= done;
        if (s >= 0) {
            if (pio && u->dma)
                dma_blame(u);
            tries = 0;
            pio = 0;
        } else if (++tries < 4)
            reset(u);
        else {
            kprintf("%s: ab Sektor %llu nicht beschreibbar (Status %02x, "
                    "Fehler %02x)\n", b->name, lba, inb(c->ctl),
                    inb((uint16_t)(c->base + R_ERROR)));
            r = NK_E_IO;
        }
    }
    mutex_unlock(c->lock);
    return r;
}

/* Schreibpuffer der Platte leeren. Alte Platten kennen den Befehl nicht und
 * lehnen ihn ab; die haben auch keinen Puffer, der laenger wartet. */
static int ide_flush(struct blkdev *b)
{
    struct unit *u = (struct unit *)b;
    struct chan *c = u->c;
    int s = -1, r = 0, tries;

    if (u->noflush)
        return 0;
    mutex_lock(c->lock);
    /* antwortet sie nicht, noch einmal; einen gemeldeten Fehler nicht (dma.c) */
    for (tries = 0; s < 0 && tries < 3; tries++) {
        if (pick(u, 0) >= 0) {
            event_reset(&c->ev);
            outb((uint16_t)(c->base + R_CMD), u->lba > 1 ? 0xEA : 0xE7);
            settle(c);
            s = wait_status(c, 0, 30000, 1);
        }
        if (s < 0)
            reset(u);
    }
    if (s < 0)
        r = NK_E_IO;
    else if (s & (ST_ERR | ST_DF)) {
        if (inb((uint16_t)(c->base + R_ERROR)) & 4)
            u->noflush = 1;             /* ABRT */
        else
            r = NK_E_IO;
    }
    mutex_unlock(c->lock);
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
    d->cd.m.lock = c->lock;
    d->cd.m.maxsec = 128;
    d->cd.m.maxseg = DMA_SEGS;
    d->cd.packet = ide_packet;
    ksnprintf(d->cd.m.b.name, sizeof d->cd.m.b.name, "CD IDE %u",
              (c == ide_chan + 1) * 2 + dev);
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
    u->id63 = id[49] & 0x100 && id[53] & 2 ? id[63] : 0;
    u->id88 = id[49] & 0x100 && id[53] & 4 ? id[88] : 0;
    c->u[dev] = u;
    u->b.read = ide_read;
    u->b.write = ide_write;
    u->b.flush = ide_flush;
    u->b.sectors = n;
    ksnprintf(u->b.name, sizeof u->b.name, "IDE %u", (c == ide_chan + 1) * 2 + dev);
    model_of(model, id);
    u->emu = !memcmp(model, "QEMU ", 5) || !memcmp(model, "VBOX ", 5) ||
             !memcmp(model, "VMware ", 7);
    kprintf("%s: %s, %u MB, %s, %u Sektoren je Interrupt\n", u->b.name, model,
            (unsigned)(n >> 11), u->lba > 1 ? "LBA48" : u->lba ? "LBA" : "CHS", u->multi);
    u->b.dev = dev_disk(&u->b, model);
    blk_add(&u->b);
}

void ide_init(void)
{
    uint32_t page = page_alloc();
    unsigned i;
    int one;

    if (page == NOPAGE)
        return;
    one = ide_quirks();
    for (i = 0; i < 2; i++) {
        struct chan *c = &ide_chan[i];
        uint8_t s = inb(c->ctl);        /* erst lesen */
        event_init(&c->ev, WO_AUTO, 0);
        mutex_init(&c->own);
        c->lock = one ? &ide_chan[0].own : &c->own;
        if (s == 0xFF || s == 0x7F)
            continue;
        current->dev = dev_isa(NKDC_DISK, "IDE", "", c->base, 8, c->irq, 0xFF);
        outb(c->ctl, 2);                /* bei der Suche ohne Interrupt */
        probe(c, 0, hal_p2v(page));
        probe(c, 1, hal_p2v(page));
        inb((uint16_t)(c->base + R_STATUS));
        c->h.fn = ide_irq;
        c->h.arg = c;
        hal_irq_attach(c->irq, &c->h);
        outb(c->ctl, 0);
    }
    current->dev = 0;
    page_free(page);
}
