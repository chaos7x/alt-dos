/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten und CD-Laufwerke an SCSI, gleich an welchem Controller
 * (scsihost.h) */
#include "scsihost.h"

struct sdisk {
    struct dmadev m;                    /* muss vorn stehen */
    struct sdev d;
};

struct scd {
    struct cdrom cd;                    /* muss vorn stehen */
    struct sdev d;
};

void shost_init(struct shost *h)
{
    mutex_init(&h->lock);
}

void scsi_cdb(struct sdev *d, uint8_t op)
{
    memset(d->cdb, 0, sizeof d->cdb);
    d->cdb[0] = op;
}

static int cmd(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms)
{
    struct dmaseg a = { hal_v2p(d->buf), 18 };
    uint8_t old[sizeof d->cdb];
    uint64_t end = hal_clock() + hal_ms(30000);
    int r;

    d->key = d->asc = 0;
    /* BUSY ist kein Fehler: das Geraet will nur spaeter gefragt werden */
    while ((r = d->h->run(d, s, ns, dir, ms)) == 3) {
        if (hal_clock() > end)
            return -1;
        thread_sleep(100);
    }
    if (r != 2)
        return r;
    memcpy(old, d->cdb, sizeof old);    /* der Rufer wiederholt vielleicht */
    scsi_cdb(d, 0x03);                  /* REQUEST SENSE */
    d->cdb[4] = 18;
    memset(d->buf, 0, sizeof d->buf);
    r = d->h->run(d, &a, 1, S_IN, 3000);
    memcpy(d->cdb, old, sizeof old);
    if (r)
        return -1;
    d->key = d->buf[2] & 15;
    d->asc = d->buf[12];
    return 1;
}

int scsi_cmd(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
             uint32_t ms)
{
    int r;
    if (!d->h->put)                     /* wer hier ist, hat die Sperre schon */
        return cmd(d, s, ns, dir, ms);
    mutex_lock(&d->h->lock);
    r = cmd(d, s, ns, dir, ms);
    mutex_unlock(&d->h->lock);
    return r;
}

/* Der Stick ist abgezogen und niemand kennt ihn mehr */
static void release(struct blkdev *b)
{
    struct shost *h = b->kind == BK_CD ? ((struct scd *)b)->d.h
                                       : ((struct sdisk *)b)->d.h;
    kfree(b);
    h->put(h);
}

/* Ein Fehler stoert nicht: geschrieben ist alles, und viele Sticks kennen die
 * Befehle nicht. Danach fasst niemand mehr die Platte an. */
static void eject(struct blkdev *b)
{
    struct sdev *d = &((struct sdisk *)b)->d;
    mutex_lock(d->lock);
    scsi_cdb(d, 0x1E);                  /* herausnehmen erlauben */
    scsi_cmd(d, 0, 0, S_NONE, 5000);
    scsi_cdb(d, 0x1B);                  /* START STOP UNIT: anhalten, auswerfen */
    d->cdb[4] = 2;
    scsi_cmd(d, 0, 0, S_NONE, 15000);
    __sync_fetch_and_or(&d->h->out, (uint8_t)(1 << d->l));
    b->changed = 1;
    mutex_unlock(d->lock);
    d->h->lost(d->h);
}

/* USB: vor dem Anmelden */
static void hot(struct shost *h, struct blkdev *b)
{
    if (!h->put)
        return;
    h->refs++;
    b->release = release;
    if (!b->kind)
        b->eject = eject;
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
           p[3];
}

static int go(struct dmadev *m, int op, uint64_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns)
{
    struct sdev *d = &((struct sdisk *)m)->d;
    uint64_t end = hal_clock() + hal_ms(30000);
    int r, dir = op == D_READ ? S_IN : op == D_WRITE ? S_OUT : S_NONE;

    if (op == D_FLUSH && d->noflush)
        return 0;
    scsi_cdb(d, op == D_READ ? 0x28 : op == D_WRITE ? 0x2A : 0x35);
    if ((lba + n) >> 32) {              /* dieselben mit 16 Byte */
        d->cdb[0] = op == D_READ ? 0x88 : 0x8A;
        be32(d->cdb + 2, (uint32_t)(lba >> 32));
        be32(d->cdb + 6, (uint32_t)lba);
        d->cdb[13] = (uint8_t)n;
    } else {
        be32(d->cdb + 2, (uint32_t)lba);
        d->cdb[8] = (uint8_t)n;         /* maxsec 128 */
    }
    r = scsi_cmd(d, s, ns, dir, 30000);
    if (d->h->dead || (r == 1 && d->h->put &&
                       (d->asc == 0x28 || d->asc == 0x3A))) {
        m->b.changed = 1;               /* andere oder keine Karte im Leser */
        d->h->lost(d->h);
    } else
        /* 6: Rueckmeldung nach einem Reset, 2/04h: laeuft erst noch an */
        while (r == 1 && (d->key == 6 || (d->key == 2 && d->asc == 4)) &&
               hal_clock() < end) {
            if (d->key == 2)
                thread_sleep(100);
            r = scsi_cmd(d, s, ns, dir, 30000);
        }
    if (r == 1 && d->key == 1)          /* hat das Geraet selbst berichtigt */
        r = 0;
    if (op == D_FLUSH && r == 1 && d->key == 5) {
        d->noflush = 1;                 /* kennt den Befehl nicht */
        r = 0;
    }
    m->err = r < 0 ? 0xFF : (uint8_t)(d->key << 4);
    return r ? -1 : 0;
}

static int cd_packet(struct cdrom *cd, const uint8_t *p,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct sdev *d = &((struct scd *)cd)->d;
    int r;
    memset(d->cdb, 0, sizeof d->cdb);
    memcpy(d->cdb, p, 12);
    r = scsi_cmd(d, s, ns, ns ? S_IN : S_NONE, ms);
    cd->key = d->key;
    cd->asc = d->asc;
    return r;
}

/* Geraet mit eigenem Speicher: seine Sperre */
static void own(struct sdev *d, const struct sdev *from)
{
    d->h = from->h;
    d->t = from->t;
    d->l = from->l;
    mutex_init(&d->own);
    d->lock = d->h->parallel ? &d->own : &d->h->lock;
}

static struct blkdev *add_cd(const struct sdev *d, const char *what)
{
    static uint8_t count;
    struct scd *k = kmalloc(sizeof *k);
    if (!k)
        return 0;
    memset(k, 0, sizeof *k);
    own(&k->d, d);
    k->cd.m.lock = k->d.lock;
    k->cd.m.maxsec = d->h->maxsec;
    k->cd.m.maxseg = d->h->maxseg;
    k->cd.packet = cd_packet;
    ksnprintf(k->cd.m.b.name, sizeof k->cd.m.b.name, "CD %s %u",
              d->h->put ? "USB" : "SCSI", count++);
    hot(d->h, &k->cd.m.b);
    cd_add(&k->cd, what);
    return &k->cd.m.b;
}

static struct blkdev *add_disk(struct sdev *d, uint8_t *buf, const char *what)
{
    static uint8_t count, usb;
    struct dmaseg s = { hal_v2p(buf), 8 };
    uint64_t n, end = hal_clock() + hal_ms(20000);
    struct sdisk *k;
    uint32_t bs;
    unsigned i;
    int r;

    for (i = 0; i < 4;) {               /* TEST UNIT READY: Meldungen holen */
        scsi_cdb(d, 0x00);
        if (scsi_cmd(d, 0, 0, S_NONE, 5000) != 1)
            break;
        if (d->key == 2 && d->asc == 4 && hal_clock() < end)
            thread_sleep(100);          /* laeuft noch an */
        else if (d->h->put && d->asc == 0x3A) {
            d->h->empty = 1;
            return 0;
        } else
            i++;
    }
    scsi_cdb(d, 0x25);                  /* READ CAPACITY(10) */
    if (scsi_cmd(d, &s, 1, S_IN, 5000)) {
        kprintf("SCSI %u:%u: %s, nicht bereit\n", d->t, d->l, what);
        return 0;
    }
    n = (uint64_t)get32(buf) + 1;
    bs = get32(buf + 4);
    if (n >> 32) {                      /* 2 TB oder mehr */
        scsi_cdb(d, 0x9E);              /* READ CAPACITY(16) */
        d->cdb[1] = 0x10;
        d->cdb[13] = 32;
        s.len = 32;
        if (d->h->cdb16 && !scsi_cmd(d, &s, 1, S_IN, 5000)) {
            n = ((uint64_t)get32(buf) << 32 | get32(buf + 4)) + 1;
            bs = get32(buf + 8);
        } else
            n--;                        /* so weit reichen 10 Byte */
    }
    if (!(k = kmalloc(sizeof *k)))
        return 0;
    memset(k, 0, sizeof *k);
    if (dma_ssize(&k->m, bs)) {
        kprintf("SCSI %u:%u: %s, %u Byte je Sektor gehen nicht\n", d->t,
                d->l, what, (unsigned)bs);
        kfree(k);
        return 0;
    }
    scsi_cdb(d, 0x1A);                  /* MODE SENSE(6): schreibgeschuetzt? */
    d->cdb[2] = 0x3F;                   /* Der Kopf genuegt. Genau so viel */
    d->cdb[4] = 4;                      /* wie angefordert: der AHA-1542 */
    if (d->h->put)                      /* haelt weniger fuer einen Fehler. */
        d->cdb[4] = 192;                /* USB: manche Bruecken haengen bei 4, */
    s.len = d->cdb[4];                  /* 192 fragen auch Windows und Linux */
    memset(buf, 0, s.len);
    r = scsi_cmd(d, &s, 1, S_IN, 5000);
    k->m.b.ro = !r && buf[2] & 0x80;
    own(&k->d, d);
    k->m.lock = k->d.lock;
    k->m.maxsec = d->h->maxsec;
    k->m.maxseg = d->h->maxseg;
    k->m.go = go;
    ksnprintf(k->m.b.name, sizeof k->m.b.name, "%s %u",
              d->h->put ? "USB" : "SCSI", d->h->put ? usb++ : count++);
    hot(d->h, &k->m.b);
    dma_add(&k->m, n, what);
    return &k->m.b;
}

int scsi_ready(struct shost *h, unsigned l)
{
    struct sdev *d = kmalloc(sizeof *d);
    int i, r = -1;
    if (!d)
        return -1;
    memset(d, 0, sizeof *d);
    d->h = h;
    d->l = (uint8_t)l;
    for (i = 0; i < 3 && r; i++) {
        r = scsi_cmd(d, 0, 0, S_NONE, 5000);
        if (r < 0 || d->asc == 0x3A || d->asc == 0x28)
            break;
    }
    if (r == 1 && d->asc == 0x3A)
        r = 2;
    kfree(d);
    return r;
}

struct blkdev *scsi_look(struct shost *h, unsigned t, unsigned l, uint32_t page)
{
    struct blkdev *b = 0;
    uint8_t *buf = hal_p2v(page);
    struct dmaseg s = { page, 36 };
    struct sdev *d = kmalloc(sizeof *d);
    char what[40];
    unsigned i;

    if (!d)
        return 0;
    h->empty = 0;
    memset(d, 0, sizeof *d);
    d->h = h;
    d->t = (uint8_t)t;
    d->l = (uint8_t)l;
    memset(buf, 0, 36);
    scsi_cdb(d, 0x12);                  /* INQUIRY */
    d->cdb[4] = 36;
    if (!scsi_cmd(d, &s, 1, S_IN, 5000) && (!buf[0] || buf[0] == 5)) {
        memcpy(what, buf + 8, 24);
        for (i = 0; i < 24; i++)
            if (what[i] < ' ' || what[i] > '~')
                what[i] = ' ';
        for (; i && what[i - 1] == ' '; i--)
            ;
        what[i] = 0;
        if (buf[0])
            b = add_cd(d, what);
        else if (buf[1] & 0x80 && !h->put)
            kprintf("SCSI %u:%u: %s, Wechselplatten gehen noch nicht\n", t, l,
                    what);
        else
            b = add_disk(d, buf, what);
    }
    kfree(d);
    return b;
}

void scsi_scan(struct shost *h, unsigned n, unsigned self)
{
    uint32_t page = page_alloc();
    unsigned t;
    if (page == NOPAGE)
        return;
    for (t = 0; t < n; t++)
        if (t != self)
            scsi_look(h, t, 0, page);
    page_free(page);
}
