/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten an virtio-scsi (Spezifikation 1.0, Abschnitt 5.6), in
 * Proxmox die Vorgabe fuer neue VMs
 *
 * Eine Schlange je Controller, ein Auftrag zur Zeit; "VirtIO SCSI single" hat
 * einen Controller je Platte, dort arbeiten Platten nebeneinander. Proxmox
 * haengt Platten als LUNs an Ziel 0, QEMU von Hand als Ziele mit LUN 0:
 * gesucht wird beides. */
#include "virtio.h"
#include "scsihost.h"

#define MAXT    16                      /* Ziele */
#define MAXL    32                      /* LUNs je Ziel */

struct ctl {
    struct shost h;                     /* muss vorn stehen */
    struct vdev d;
    struct vq q;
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

/* die Frist setzt virtio_run */
static int run(struct sdev *d, const struct dmaseg *s, unsigned ns, int dir,
               uint32_t ms)
{
    struct ctl *c = (struct ctl *)d->h;
    struct req *q = (struct req *)c->q.extra;
    struct resp *a = (struct resp *)(c->q.extra + 64);
    struct vbuf b[DMA_SEGS + 2];
    unsigned i, n = 1;
    int in = dir == S_IN;
    (void)ms;

    memset(q, 0, sizeof *q);
    q->lun[0] = 1;
    q->lun[1] = d->t;
    q->lun[2] = 0x40;
    q->lun[3] = d->l;
    memcpy(q->cdb, d->cdb, sizeof d->cdb);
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
    if (virtio_run(&c->q, b, n) || *(volatile uint8_t *)&a->response)
        return -1;
    if (!a->status)
        return 0;
    if (a->status != 2)
        return -1;
    if ((a->sense[0] & 0x7E) == 0x72) { /* neue Form */
        d->key = a->sense[1] & 15;
        d->asc = a->sense[2];
    } else {
        d->key = a->sense[2] & 15;
        d->asc = a->sense[12];
    }
    return 1;
}

void vscsi_probe(uint32_t loc)
{
    struct ctl *c = kmalloc(sizeof *c);
    uint32_t f = 0, page, i, n, nl, maxt, seg;
    struct dmaseg s;
    uint8_t *buf, lun[MAXL];
    struct sdev *d;
    int r;

    if (!c)
        return;
    memset(c, 0, sizeof *c);            /* bleibt: der IRQ zeigt darauf */
    c->h.maxseg = DMA_SEGS;
    c->h.maxsec = 128;
    c->h.cdb16 = 1;
    c->h.run = run;
    shost_init(&c->h);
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
    d = (struct sdev *)(buf + PAGE_SIZE / 2);
    memset(d, 0, sizeof *d);
    d->h = &c->h;
    dev_use("VIOSCSI");
    kprintf("VirtIO-SCSI (PCI %02x:%02x)%s\n", (unsigned)(loc >> 8),
            (unsigned)(loc >> 3 & 31), c->d.com ? ", 1.0" : "");
    for (n = 0; n <= maxt && n < MAXT; n++) {
        s.phys = page;
        s.len = 8 + 8 * MAXL;
        d->t = (uint8_t)n;
        scsi_cdb(d, 0xA0);              /* REPORT LUNS */
        d->cdb[8] = (uint8_t)(s.len >> 8);
        d->cdb[9] = (uint8_t)s.len;
        r = scsi_cmd(d, &s, 1, S_IN, 0);
        if (r < 0)
            continue;                   /* kein Ziel */
        nl = 0;
        if (r)
            lun[nl++] = 0;
        else
            for (i = 0; i < ((uint32_t)buf[2] << 8 | buf[3]) / 8 && i < MAXL; i++)
                if (!(buf[8 + i * 8] & 0x3F))   /* LUN bis 255 */
                    lun[nl++] = buf[9 + i * 8];
        for (i = 0; i < nl; i++)
            scsi_look(&c->h, n, lun[i], page);
    }
    page_free(page);
}
