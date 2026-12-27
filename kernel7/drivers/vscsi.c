/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten an virtio-scsi (Spezifikation 1.0, Abschnitt 5.6), in
 * Proxmox die Vorgabe fuer neue VMs
 *
 * Eine Schlange je Controller, ein Auftrag zur Zeit; "VirtIO SCSI single" hat
 * einen Controller je Platte, dort arbeiten Platten nebeneinander. Proxmox
 * haengt Platten als LUNs an Ziel 0, QEMU von Hand als Ziele mit LUN 0:
 * gesucht wird beides. */
#include "virtio.h"

#define MAXT    16                      /* Ziele */
#define MAXL    32                      /* LUNs je Ziel */

struct ctl {
    struct mutex lock;
    struct vdev d;
    struct vq q;
    uint8_t cdb[16];
    uint8_t key, asc;                   /* aus dem Sense */
};

struct sdisk {
    struct dmadev m;                    /* muss vorn stehen */
    struct ctl *c;
    uint8_t t, l;
    uint8_t noflush;
};

struct scd {
    struct cdrom cd;                    /* muss vorn stehen */
    struct ctl *c;
    uint8_t t, l;
};

struct req {
    uint8_t lun[8];
    uint8_t tag[8];
    uint8_t attr, prio, crn;
    uint8_t cdb[32];
};
struct resp {
    uint32_t sense_len, rest;
    uint16_t qual;
    uint8_t status, response;
    uint8_t sense[96];
};
_Static_assert(sizeof(struct req) == 51 && sizeof(struct resp) == 108, "scsi");

/* cdb aus c->cdb. 0, sonst 1 = CHECK CONDITION (key, asc), -1 = kein Ziel
 * oder anderer Fehler */
static int run(struct ctl *c, unsigned t, unsigned l, const struct dmaseg *s,
               unsigned ns, int in)
{
    struct req *q = (struct req *)c->q.extra;
    struct resp *a = (struct resp *)(c->q.extra + 64);
    struct vbuf b[DMA_SEGS + 2];
    unsigned i, n = 1;

    memset(q, 0, sizeof *q);
    q->lun[0] = 1;
    q->lun[1] = (uint8_t)t;
    q->lun[2] = (uint8_t)(0x40 | l >> 8);
    q->lun[3] = (uint8_t)l;
    memcpy(q->cdb, c->cdb, sizeof c->cdb);
    memset(a, 0, sizeof *a);
    a->response = 0xFF;
    b[0].phys = c->q.extra_phys;
    b[0].len = sizeof *q;
    b[0].in = 0;
    if (in) {                           /* lesbare vor schreibbaren */
        b[n].phys = c->q.extra_phys + 64;
        b[n].len = sizeof *a;
        b[n++].in = 1;
    }
    for (i = 0; i < ns; i++, n++) {
        b[n].phys = s[i].phys;
        b[n].len = s[i].len;
        b[n].in = in;
    }
    if (!in) {
        b[n].phys = c->q.extra_phys + 64;
        b[n].len = sizeof *a;
        b[n++].in = 1;
    }
    c->key = c->asc = 0;
    if (virtio_run(&c->q, b, n) || *(volatile uint8_t *)&a->response)
        return -1;
    if (!a->status)
        return 0;
    if (a->status != 2)
        return -1;
    if ((a->sense[0] & 0x7E) == 0x72) { /* neue Form */
        c->key = a->sense[1] & 15;
        c->asc = a->sense[2];
    } else {
        c->key = a->sense[2] & 15;
        c->asc = a->sense[12];
    }
    return 1;
}

static void cdb(struct ctl *c, uint8_t op)
{
    memset(c->cdb, 0, sizeof c->cdb);
    c->cdb[0] = op;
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

static int go(struct dmadev *m, int op, uint32_t lba, uint32_t n,
              const struct dmaseg *s, unsigned ns)
{
    struct sdisk *k = (struct sdisk *)m;
    struct ctl *c = k->c;
    int r;

    if (op == D_FLUSH && k->noflush)
        return 0;
    cdb(c, op == D_READ ? 0x28 : op == D_WRITE ? 0x2A : 0x35);
    be32(c->cdb + 2, lba);
    c->cdb[8] = (uint8_t)n;             /* maxsec 128 */
    r = run(c, k->t, k->l, s, ns, op == D_READ);
    if (r == 1 && c->key == 6)          /* Rueckmeldung nach einem Reset */
        r = run(c, k->t, k->l, s, ns, op == D_READ);
    if (op == D_FLUSH && r == 1 && c->key == 5) {
        k->noflush = 1;                 /* kennt den Befehl nicht */
        r = 0;
    }
    m->err = r < 0 ? 0xFF : (uint8_t)(c->key << 4);
    return r ? -1 : 0;
}

static int cd_packet(struct cdrom *cd, const uint8_t *p,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct scd *k = (struct scd *)cd;
    int r;
    (void)ms;
    memset(k->c->cdb, 0, sizeof k->c->cdb);
    memcpy(k->c->cdb, p, 12);
    r = run(k->c, k->t, k->l, s, ns, 1);
    cd->key = k->c->key;
    cd->asc = k->c->asc;
    return r;
}

static void add_cd(struct ctl *c, unsigned t, unsigned l, const char *what)
{
    static uint8_t count;
    struct scd *k = kmalloc(sizeof *k);
    if (!k)
        return;
    memset(k, 0, sizeof *k);
    k->c = c;
    k->t = (uint8_t)t;
    k->l = (uint8_t)l;
    k->cd.m.lock = &c->lock;
    k->cd.m.maxsec = 128;
    k->cd.m.maxseg = DMA_SEGS;
    k->cd.packet = cd_packet;
    ksnprintf(k->cd.m.b.name, sizeof k->cd.m.b.name, "CD SCSI %u", count++);
    cd_add(&k->cd, what);
}

/* buf: eine Seite, phys ihre Adresse */
static void disk(struct ctl *c, unsigned t, unsigned l, uint8_t *buf)
{
    static uint8_t count;
    struct dmaseg s = { hal_v2p(buf), 36 };
    struct sdisk *k;
    char what[40];
    uint32_t bs;
    uint64_t n;
    unsigned i;

    cdb(c, 0x12);                       /* INQUIRY */
    c->cdb[4] = 36;
    if (run(c, t, l, &s, 1, 1) || (buf[0] && buf[0] != 5) ||
        (!buf[0] && buf[1] & 0x80))
        return;                         /* fehlt, wechselbar oder anderes */
    memcpy(what, buf + 8, 24);
    for (i = 24; i && (what[i - 1] == ' ' || !what[i - 1]); i--)
        ;
    what[i] = 0;
    if (buf[0]) {
        add_cd(c, t, l, what);
        return;
    }
    for (i = 0; i < 4; i++) {           /* TEST UNIT READY: Meldungen holen */
        cdb(c, 0x00);
        if (run(c, t, l, 0, 0, 0) != 1)
            break;
    }
    cdb(c, 0x25);                       /* READ CAPACITY(10) */
    s.len = 8;
    if (run(c, t, l, &s, 1, 1))
        return;
    n = (uint64_t)get32(buf) + 1;       /* ab 2 TB genau dies */
    bs = get32(buf + 4);
    if (bs != 512) {
        kprintf("SCSI %u:%u: %s, %u Byte je Sektor gehen noch nicht\n", t, l,
                what, (unsigned)bs);
        return;
    }
    if (!(k = kmalloc(sizeof *k)))
        return;
    memset(k, 0, sizeof *k);
    cdb(c, 0x1A);                       /* MODE SENSE(6): schreibgeschuetzt? */
    c->cdb[2] = 0x3F;
    c->cdb[4] = s.len = 192;
    k->m.b.ro = !run(c, t, l, &s, 1, 1) && buf[2] & 0x80;
    k->c = c;
    k->t = (uint8_t)t;
    k->l = (uint8_t)l;
    k->m.lock = &c->lock;
    k->m.maxsec = 128;
    k->m.maxseg = DMA_SEGS;
    k->m.go = go;
    ksnprintf(k->m.b.name, sizeof k->m.b.name, "SCSI %u", count++);
    dma_add(&k->m, n, what);
}

void vscsi_probe(uint32_t loc)
{
    struct ctl *c = kmalloc(sizeof *c);
    uint32_t f = 0, page, i, n, nl, maxt, seg;
    struct dmaseg s;
    uint8_t *buf, lun[MAXL];
    int r;

    if (!c)
        return;
    memset(c, 0, sizeof *c);            /* bleibt: der IRQ zeigt darauf */
    mutex_init(&c->lock);
    if (virtio_open(&c->d, loc, &f))
        return;
    seg = virtio_cfg(&c->d, 4, 4);      /* seg_max */
    maxt = virtio_cfg(&c->d, 30, 2);
    page = page_alloc();
    /* Schlange 0 steuert, 1 meldet Ereignisse, ab 2 Auftraege */
    if (page == NOPAGE || seg < DMA_SEGS || virtio_queue(&c->d, 2, &c->q)) {
        kprintf("VirtIO-SCSI: Controller nicht nutzbar\n");
        if (page != NOPAGE)
            page_free(page);
        virtio_stop(&c->d);
        return;
    }
    virtio_start(&c->d);
    buf = hal_p2v(page);
    kprintf("VirtIO-SCSI (PCI %02x:%02x)%s\n", (unsigned)(loc >> 8),
            (unsigned)(loc >> 3 & 31), c->d.com ? ", 1.0" : "");
    for (n = 0; n <= maxt && n < MAXT; n++) {
        s.phys = page;
        s.len = 8 + 8 * MAXL;
        cdb(c, 0xA0);                   /* REPORT LUNS */
        be32(c->cdb + 6, s.len);
        r = run(c, n, 0, &s, 1, 1);
        if (r < 0)
            continue;                   /* kein Ziel */
        nl = 0;
        if (r)
            lun[nl++] = 0;
        else
            for (i = 0; i < get32(buf) / 8 && i < MAXL; i++)
                if (!(buf[8 + i * 8] & 0x3F))   /* LUN bis 255 */
                    lun[nl++] = buf[9 + i * 8];
        for (i = 0; i < nl; i++)
            disk(c, n, lun[i], buf);
    }
    page_free(page);
}
