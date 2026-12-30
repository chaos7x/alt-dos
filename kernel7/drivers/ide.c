/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE-Platten und CD-Laufwerke an den beiden ueblichen Kanaelen
 *
 * Am PCI holt sich der Controller die Daten selbst (DMA, Einrichtung in
 * idepci.c), sonst PIO mit Interrupt: waehrend die Platte sucht, laufen andere Threads. Nach
 * jedem Wecken zaehlt trotzdem der Status; bleibt der Interrupt dreimal aus,
 * obwohl das Geraet fertig ist, fragt der Kanal nur noch ab. Register, Befehle,
 * IDENTIFY und Busmaster stehen im Kartenkern drivers/chip/ata.h, gemeinsam mit
 * IDE.SYS der 6.9.
 *
 * Scheitert ein Auftrag mit DMA, laeuft er mit PIO noch einmal; das findet auch
 * den kaputten Sektor. Geht es mit PIO und haeuft sich, bleibt das Laufwerk
 * dabei. */
#include "ide.h"
#include "hal_io.h"

struct chan ide_chan[2] = {
    { .a = { .base = 0x1F0, .ctl = 0x3F6 }, .irq = 14 },
    { .a = { .base = 0x170, .ctl = 0x376 }, .irq = 15 },
};

struct cdunit {
    struct cdrom cd;                    /* muss vorn stehen */
    struct unit u;                      /* nur c und sel */
};

static void ide_irq(void *arg)
{
    struct chan *c = arg;
    ata_ack(&c->a, 0);
    event_set(&c->ev);
}

#define W_DMA 0xFF                      /* Auftrag mit DMA ist zu Ende */

/* Status, wenn das Erwartete da ist, sonst -1. Bei DMA zaehlt der Merker des
 * Controllers: der kommt erst, wenn auch das letzte Byte im Speicher ist */
static int ready(struct chan *c, uint8_t want)
{
    uint8_t s;

    if (want == W_DMA) {
        uint8_t b = hw_rd8(c->a.bm, ATA_BM_ST);
        s = hw_rd8(c->a.ctl, 0);
        return !(s & ATA_BSY) &&
               (b & ATA_BM_IRQ || (!(b & ATA_BM_RUN) && !(s & ATA_DRQ))) ? s : -1;
    }
    s = hw_rd8(c->a.ctl, 0);
    return !(s & ATA_BSY) && (!want || s & (want | ATA_ERR | ATA_DF)) ? s : -1;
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

static int pick(struct unit *u)
{
    if (wait_status(u->c, 0, 5000, 0) < 0)
        return -1;
    ata_pick(&u->c->a, &u->d);
    return wait_status(u->c, 0, 5000, 0);
}

static void set_multi(struct unit *u)
{
    if (u->d.multi < 2)
        return;
    ata_setmulti(&u->c->a, u->d.multi);
    if (wait_status(u->c, 0, 1000, 0) & (ATA_ERR | ATA_DF))
        u->d.multi = 1;                 /* -1 trifft hier ebenso zu */
}

static void set_geo(struct unit *u)
{
    if (u->d.addr != ATA_CHS)
        return;
    ata_setgeo(&u->c->a, &u->d);
    wait_status(u->c, 0, 1000, 0);
}

static int issue(struct unit *u, uint64_t at, uint32_t n, int write, int dma)
{
    if (pick(u) < 0)
        return -1;
    event_reset(&u->c->ev);
    return -ata_rw(&u->c->a, &u->d, (uint32_t)at, (uint16_t)(at >> 32), (uint16_t)n,
                   dma ? ATA_DMA : u->d.multi > 1 ? ATA_MULTI : ATA_PIO, (uint8_t)write);
}

int ide_setdma(struct unit *u, uint8_t mode)
{
    struct chan *c = u->c;
    int s;

    if (pick(u) < 0)
        return 0;
    ata_setmode(&c->a, mode);
    s = wait_status(c, 0, 1000, 0);
    if (s < 0 || s & (ATA_ERR | ATA_DF))
        return 0;
    u->d.mode = mode;
    return 1;
}

/* So viele der n Sektoren, wie in die Tabelle passen. Wie viele es waren, 0 =
 * mit PIO noch einmal */
static uint32_t dma_xfer(struct unit *u, uint64_t lba, uint32_t n,
                         void *const *pg, uint32_t sec, int write)
{
    struct chan *c = u->c;
    uint32_t k = 0, o, m;
    uint16_t i = 0;
    uint8_t b;
    int s;

    /* kein Stueck ist groesser als eine Seite: ein Eintrag je Stueck */
    while (k < n && i < IDE_PRDS) {
        o = (sec + k) & 7;
        m = n - k < 8 - o ? n - k : 8 - o;
        i = ata_prd(c->prd, i, hal_v2p(pg[(sec + k) >> 3]) + o * 512, m * 512);
        k += m;
    }
    ata_prd_end(c->prd, i);
    ata_dma_set(&c->a, hal_v2p(c->prd), (uint8_t)write);
    s = issue(u, lba, k, write, 1);
    if (s >= 0) {
        ata_dma_go(&c->a, (uint8_t)write);
        s = wait_status(c, W_DMA, 30000, 1);
    }
    b = ata_dma_end(&c->a, (uint8_t)write);
    if (s >= 0 && !(s & (ATA_ERR | ATA_DF | ATA_DRQ)) && !b) {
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
    ata_reset(&c->a);
    thread_sleep(150);
    wait_status(c, 0, 31000, 0);        /* so lange darf sie anlaufen */
    ata_irq(&c->a, 1);
    for (i = 0; i < 2; i++)
        if (c->u[i] && pick(c->u[i]) >= 0) {
            set_geo(c->u[i]);
            set_multi(c->u[i]);
            if (c->u[i]->dma)
                ide_setdma(c->u[i], c->u[i]->d.mode);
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
            uint32_t k = want - done < u->d.multi ? want - done : u->d.multi;
            s = wait_status(c, ATA_DRQ, 30000, 1);
            if (s < 0 || s & (ATA_ERR | ATA_DF) || !(s & ATA_DRQ)) {
                s = -1;
                break;
            }
            event_reset(&c->ev);        /* der naechste kommt erst, wenn */
            for (; k; k--, done++, sec++)       /* alles abgeholt ist */
                hw_ins16(c->a.base, (uint8_t *)pg[sec >> 3] + (sec & 7) * 512, 256);
            ata_settle(&c->a);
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
            if (!b->quiet)
                kprintf("%s: ab Sektor %llu nicht lesbar (Status %02x, Fehler %02x)\n",
                    b->name, lba, hw_rd8(c->a.ctl, 0),
                    hw_rd8(c->a.base, ATA_ERROR));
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
                s = wait_status(c, ATA_DRQ, 30000, 0);
        }
        while (s >= 0 && done < want) {
            if (s & (ATA_ERR | ATA_DF) || !(s & ATA_DRQ)) {
                s = -1;
                break;
            }
            k = want - done < u->d.multi ? want - done : u->d.multi;
            event_reset(&c->ev);
            for (i = sec + done; i < sec + done + k; i++)
                hw_outs16(c->a.base, (uint8_t *)pg[i >> 3] + (i & 7) * 512, 256);
            ata_settle(&c->a);
            /* erst mit diesem Status ist der Block angekommen */
            s = wait_status(c, done + k < want ? ATA_DRQ : 0, 30000, 1);
            if (s < 0 || s & (ATA_ERR | ATA_DF))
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
                    "Fehler %02x)\n", b->name, lba, hw_rd8(c->a.ctl, 0),
                    hw_rd8(c->a.base, ATA_ERROR));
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
        if (pick(u) >= 0) {
            event_reset(&c->ev);
            ata_flush(&c->a, &u->d);
            s = wait_status(c, 0, 30000, 1);
        }
        if (s < 0)
            reset(u);
    }
    if (s < 0)
        r = NK_E_IO;
    else if (s & (ATA_ERR | ATA_DF)) {
        if (hw_rd8(c->a.base, ATA_ERROR) & ATA_E_ABRT)
            u->noflush = 1;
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
    hwreg_t p = c->a.base;
    uint32_t at = 0, n, k;
    int st;

    if (pick(u) < 0)
        goto weg;
    ata_packet(&c->a, 0x8000);          /* hoechstens 32 KB je Stueck */
    st = wait_status(c, ATA_DRQ, 5000, 0);       /* oft ohne Interrupt */
    if (st < 0)
        goto weg;
    if (!(st & ATA_DRQ)) {
        cd->sense = 1;
        return 1;
    }
    event_reset(&c->ev);
    ata_cdb(&c->a, cdb);
    ata_settle(&c->a);
    for (;;) {
        st = wait_status(c, 0, ms, 1);
        if (st < 0)
            goto weg;
        if (!(st & ATA_DRQ))
            break;
        n = ata_bytes(&c->a);
        event_reset(&c->ev);
        n = (n + 1) & ~1UL;
        while (n && ns) {
            k = s->len - at < n ? s->len - at : n;
            hw_ins16(p, (uint8_t *)hal_p2v(s->phys) + at, (uint16_t)(k >> 1));
            n -= k;
            at += k;
            if (at == s->len) {
                at = 0;
                s++;
                ns--;
            }
        }
        for (; n; n -= 2)               /* mehr als bestellt */
            hw_rd16(p, ATA_DATA);
        ata_settle(&c->a);
    }
    if (st & (ATA_ERR | ATA_DF)) {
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
    struct ata_dev a = { .sel = (uint8_t)(0xA0 | dev << 4) };
    char model[41];
    int s;

    ata_identify_cd(&c->a);
    if (!hw_rd8(c->a.ctl, 0))
        return;
    s = wait_status(c, ATA_DRQ, 3000, 0);
    if (s < 0 || !(s & ATA_DRQ))
        return;
    hw_ins16(c->a.base, (uint8_t *)id, 256);
    if (ata_ident(&a, id) != ATA_CDROM || !(d = kmalloc(sizeof *d)))
        return;
    memset(d, 0, sizeof *d);
    d->u.c = c;
    d->u.d = a;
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
    struct ata_dev a = { .sel = (uint8_t)(0xA0 | dev << 4) };
    char model[41];
    uint64_t n;
    int s;

    ata_pick(&c->a, &a);
    s = hw_rd8(c->a.ctl, 0);
    if (!s) {                           /* nach dem Reset so bei ATAPI */
        probe_cd(c, dev, id);
        return;
    }
    if (s == 0xFF || s == 0x7F || wait_status(c, 0, 5000, 0) < 0)
        return;
    ata_identify(&c->a);
    if (!hw_rd8(c->a.ctl, 0))
        return;
    s = wait_status(c, ATA_DRQ, 5000, 0);
    if (s < 0)
        return;
    if (!(s & ATA_DRQ)) {               /* CD-Laufwerk oder WD1003 */
        probe_cd(c, dev, id);
        return;
    }
    hw_ins16(c->a.base, (uint8_t *)id, 256);
    if (ata_ident(&a, id) != ATA_DISK)
        return;
    n = a.blocks | (uint64_t)a.blocks_hi << 32;
    if (!n || !(u = kmalloc(sizeof *u)))
        return;
    memset(u, 0, sizeof *u);
    u->c = c;
    u->d = a;
    if (!a.geo)                         /* nennt keine eingestellte */
        set_geo(u);
    set_multi(u);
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
            (unsigned)(n >> 11), a.addr == ATA_LBA48 ? "LBA48" : a.addr ? "LBA" : "CHS",
            u->d.multi);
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
        uint8_t s = hw_rd8(c->a.ctl, 0);        /* erst lesen */
        event_init(&c->ev, WO_AUTO, 0);
        mutex_init(&c->own);
        c->lock = one ? &ide_chan[0].own : &c->own;
        if (s == 0xFF || s == 0x7F)
            continue;
        current->dev = dev_isa(NKDC_DISK, "IDE", "", (uint16_t)c->a.base, 8, c->irq, 0xFF);
        ata_irq(&c->a, 0);              /* bei der Suche ohne Interrupt */
        probe(c, 0, hal_p2v(page));
        probe(c, 1, hal_p2v(page));
        ata_ack(&c->a, 0);
        c->h.fn = ide_irq;
        c->h.arg = c;
        hal_irq_attach(c->irq, &c->h);
        ata_irq(&c->a, 1);
    }
    current->dev = 0;
    page_free(page);
}
