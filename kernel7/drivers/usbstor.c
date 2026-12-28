/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Sticks, -Platten, -CD-Laufwerke und Kartenleser (Mass
 * Storage Class, Bulk-Only Transport 1.0)
 *
 * Darin steckt SCSI: Platten und CDs meldet scsihost.c an wie an jedem
 * anderen Controller, hier geht nur der einzelne Befehl ueber die Leitung.
 * Je Geraet ein Thread: das Anlaufen einer Platte haelt so nicht die Tastatur
 * auf, und er sieht nach, ob im Kartenleser etwas steckt. */
#include "usb.h"
#include "scsihost.h"

#define LUNS    8

struct stick {
    struct shost h;                     /* muss vorn stehen */
    struct usbdev *d;                   /* 0 = abgezogen; unter h.lock */
    struct usbif *f;
    struct usbep *in, *out;
    uint8_t *mem;                       /* CBW bei 0, CSW bei 32 */
    uint32_t tag;
    struct waitobj ev;
    struct thread *t;
    struct blkdev *lun[LUNS];
};

/* Nach einem Fehler ist offen, was das Geraet erwartet (BOT 5.3.4) */
static void recover(struct stick *k)
{
    if (usb_ctl(k->d, 0x21, 0xFF, 0, k->f->num, 0, 0) < 0) {
        usb_wake();                     /* abgezogen? Gleich wissen wir es */
        thread_sleep(600);
        return;
    }
    usb_clear_halt(k->d, k->in);
    usb_clear_halt(k->d, k->out);
}

static int run(struct sdev *s, const struct dmaseg *seg, unsigned ns, int dir,
               uint32_t ms)
{
    struct stick *k = (struct stick *)s->h;
    struct dmaseg one = { hal_v2p(k->mem), 31 };
    struct usbep *e = dir == S_IN ? k->in : k->out;
    uint8_t *w = k->mem, *c = k->mem + 32;
    uint32_t len = 0;
    unsigned i;
    int r, got = 0;

    if (ms > 15000)                     /* wer hinter einem Hub mittendrin */
        ms = 15000;                     /* abgezogen wird, meldet sich erst so */
    if (!k->d || k->d->gone) {
        k->h.dead = 1;
        return -1;
    }
    for (i = 0; i < ns; i++)
        len += seg[i].len;
    memset(w, 0, 64);
    sl(w, 0, 0x43425355UL);
    sl(w, 4, ++k->tag);
    sl(w, 8, len);
    w[12] = ns && dir == S_IN ? 0x80 : 0;
    w[13] = s->l;
    w[14] = (uint8_t)scsi_len(s->cdb[0]);
    memcpy(w + 15, s->cdb, w[14]);
    if (usb_bulk(k->d, k->out, &one, 1, 5000) != 31)
        goto fehler;
    if (ns) {
        got = usb_bulk(k->d, e, seg, ns, ms);
        if (got == UE_STALL)
            usb_clear_halt(k->d, e);
        else if (got < 0)
            goto fehler;
    }
    one.phys += 32;
    one.len = 13;
    r = usb_bulk(k->d, k->in, &one, 1, ms);
    if (r == UE_STALL && usb_clear_halt(k->d, k->in) >= 0)
        r = usb_bulk(k->d, k->in, &one, 1, ms);
    if (r != 13 || le(c, 0) != 0x53425355UL || le(c, 4) != k->tag || c[12] > 1)
        goto fehler;
    if (c[12])
        return 2;
    /* INQUIRY und dergleichen darf kuerzer ausfallen, Sektoren nicht */
    /* READ und WRITE, (10) und (16) */
    return ((s->cdb[0] & 0xFD) == 0x28 || (s->cdb[0] & 0xFD) == 0x88) &&
           got != (int)len ? -1 : 0;
fehler:
    if (!k->d->gone)
        recover(k);
    if (k->d->gone)
        k->h.dead = 1;
    return -1;
}

static void put(struct shost *h)        /* disk_lock oder der USB-Thread */
{
    struct stick *k = (struct stick *)h;
    uint32_t f = hal_irq_save();
    unsigned n = --h->refs;
    hal_irq_restore(f);
    if (n)
        return;
    kfree(k->mem);
    kfree(k);
}

static void wake(struct shost *h)
{
    event_set(&((struct stick *)h)->ev);
}

static void stick_thread(void *arg)
{
    struct stick *k = arg;
    struct usbdev *d = k->d;            /* detach wartet auf diesen Thread */
    uint32_t page = page_alloc();
    unsigned n = 1, i, leer, first = 1;

    current->dev = d->dev;              /* daran haengen seine Laufwerke */
    if (page == NOPAGE) {
        blk_pending(-1);
        return;
    }
    if (usb_ctl(d, 0xA1, 0xFE, 0, k->f->num, k->mem, 1) == 1)
        n = (k->mem[0] < LUNS ? k->mem[0] : LUNS - 1) + 1U;
    for (; !d->gone; first = 0) {
        leer = 0;
        for (i = 0; i < n && !d->gone; i++) {
            struct blkdev *b = k->lun[i];
            if (b && b->kind)
                continue;               /* CDs wechselt cdrom.c */
            if (b && !b->changed && n > 1 && scsi_ready(&k->h, i))
                b->changed = 1;         /* Karte herausgenommen */
            if (b && b->changed) {
                blk_unplug(b);
                b = k->lun[i] = 0;
            }
            if (!b && (first || !scsi_ready(&k->h, i)))
                b = k->lun[i] = scsi_look(&k->h, 0, i, page);
            leer |= !b;
        }
        if (first)
            blk_pending(-1);
        wait_one(&k->ev, n > 1 || (leer && k->h.empty) ? 2000 : WAIT_FOREVER);
    }
    for (i = 0; i < n; i++)
        if (k->lun[i]) {
            k->lun[i]->changed = 1;
            blk_unplug(k->lun[i]);
        }
    page_free(page);
}

static int stor_attach(struct usbdev *d, struct usbif *f)
{
    struct stick *k;
    struct usbep *a = &d->ep[f->ep], *b = a + 1;

    if (f->sub != 6 && f->sub != 5 && f->sub != 2)
        return -1;
    if (!((a->addr ^ b->addr) & 0x80) || !(k = kmalloc(sizeof *k)))
        return -1;
    memset(k, 0, sizeof *k);
    k->d = d;
    k->f = f;
    k->in = a->addr & 0x80 ? a : b;
    k->out = a->addr & 0x80 ? b : a;
    k->mem = kmalloc(64);
    k->h.maxseg = DMA_SEGS;
    k->h.parallel = 1;                  /* Sperren macht scsi_cmd */
    k->h.maxsec = 128;
    k->h.cdb16 = 1;
    k->h.run = run;
    k->h.put = put;
    k->h.lost = wake;
    k->h.refs = 1;
    shost_init(&k->h);
    event_init(&k->ev, WO_AUTO, 0);
    k->t = k->mem ? thread_create(stick_thread, k, PRIO_NORMAL, "USB-Platte") : 0;
    if (!k->t) {
        put(&k->h);
        return -1;
    }
    f->data = k;
    blk_pending(1);
    return 0;
}

static void stor_detach(struct usbdev *d, struct usbif *f)
{
    struct stick *k = f->data;
    (void)d;
    event_set(&k->ev);
    wait_one(&k->t->done, WAIT_FOREVER);
    thread_put(k->t);
    mutex_lock(&k->h.lock);
    k->d = 0;
    mutex_unlock(&k->h.lock);
    put(&k->h);
}

const struct usbclass usb_stor = {
    8, 0xFF, 0x50, UT_BULK, 2, NKDC_DISK, 0, "USBSTOR", stor_attach, stor_detach
};
