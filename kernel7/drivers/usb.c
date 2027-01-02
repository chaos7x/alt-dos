/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Kern: Anschluesse beobachten, Geraete anmelden, Hubs
 *
 * Ein Thread fuer alles, was mit An- und Abstecken zu tun hat. Er schlaeft,
 * bis ein Controller etwas meldet, und sieht zweimal in der Sekunde selbst
 * nach: UHCI meldet das Stecken nicht. */
#include "usb.h"
#include "pci.h"

#define TICK    500                     /* ms */

static struct usbhc *hcs;
static struct waitobj ev = { .type = WO_AUTO, .waiters = { &ev.waiters, &ev.waiters } };
static uint8_t early;                   /* erste Durchgaenge */

static const struct usbclass usb_hub;
static const struct usbclass *const classes[] = {
    &usb_hub, &usb_kbd, &usb_stor, &usb_mouse, &usb_prn
};

/* --- Auftraege ---------------------------------------------------------- */

static void irq(void *arg)
{
    struct usbhc *h = arg;
    if (h->ops->poll(h))
        event_set(&h->w.ev);
}

static void poll(struct usbhc *h)
{
    uint32_t f = hal_irq_save();
    h->ops->poll(h);
    hal_irq_restore(f);
}

struct waiting { struct usbhc *h; int (*done)(void *); void *arg; };

static int look(void *arg)
{
    struct waiting *w = arg;
    if (w->done(w->arg))
        return 1;
    poll(w->h);
    return w->done(w->arg);
}

int usb_wait(struct usbhc *h, int (*done)(void *), void *arg, uint32_t ms)
{
    struct waiting w = { h, done, arg };
    return irqwait(&h->w, look, &w, ms);
}

static int xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct usbhc *h = d->hc;
    int r = UE_FAIL;
    mutex_lock(&h->lock);
    if (!d->gone) {
        h->used = 1;
        event_reset(&h->w.ev);
        r = h->ops->xfer(d, ep, setup, s, ns, ms);
    }
    mutex_unlock(&h->lock);
    return r;
}

int usb_ctl(struct usbdev *d, uint8_t type, uint8_t req, uint16_t val,
            uint16_t idx, void *buf, uint16_t len)
{
    uint8_t s[8] = { type, req, (uint8_t)val, (uint8_t)(val >> 8), (uint8_t)idx,
                     (uint8_t)(idx >> 8), (uint8_t)len, (uint8_t)(len >> 8) };
    struct dmaseg seg = { len ? hal_v2p(buf) : 0, len };
    return xfer(d, 0, s, &seg, len != 0, 2000);
}

int usb_bulk(struct usbdev *d, struct usbep *ep, const struct dmaseg *s,
             unsigned ns, uint32_t ms)
{
    return xfer(d, ep, 0, s, ns, ms);
}

int usb_clear_halt(struct usbdev *d, struct usbep *ep)
{
    int r = usb_ctl(d, 2, 1, 0, ep->addr, 0, 0);    /* ENDPOINT_HALT */
    ep->toggle = 0;
    if (r >= 0 && d->hc->ops->fresh) {
        mutex_lock(&d->hc->lock);
        r = d->hc->ops->fresh(d, ep);
        mutex_unlock(&d->hc->lock);
    }
    return r;
}

int usb_intr(struct usbdev *d, struct usbep *ep, int on)
{
    int r;
    mutex_lock(&d->hc->lock);
    r = d->hc->ops->intr(d, ep, on);
    mutex_unlock(&d->hc->lock);
    return r;
}

/* fn(d) des Controllers unter seiner Sperre */
static int under(struct usbdev *d, int (*fn)(struct usbdev *))
{
    int r = 0;
    if (fn) {
        mutex_lock(&d->hc->lock);
        event_reset(&d->hc->w.ev);
        r = fn(d);
        mutex_unlock(&d->hc->lock);
    }
    return r;
}

/* --- Geraete ------------------------------------------------------------ */

static void hub_drop(struct usbhub *b, unsigned n);

static void detach(struct usbdev *d)
{
    struct usbhc *h = d->hc;
    unsigned i;
    d->gone = 1;
    for (i = 0; i < d->nif; i++)
        if (d->iface[i].c)
            d->iface[i].c->detach(d, &d->iface[i]);
    mutex_lock(&h->lock);
    if (h->ops->close)
        h->ops->close(d);
    h->addrs[d->addr >> 5] &= ~(1UL << (d->addr & 31));
    mutex_unlock(&h->lock);
    dev_drop(d->dev);
    kfree(d);
}

/* Konfiguration p: was die Klassen brauchen, nach d->iface und d->ep */
static void parse(struct usbdev *d, const uint8_t *p, unsigned len)
{
    struct usbif *i = 0;
    struct usbep *e = 0;
    unsigned o, k;

    for (o = 0; o + 2 <= len && p[o] >= 2 && o + p[o] <= len; o += p[o]) {
        const uint8_t *b = p + o;
        if (b[1] == 4 && b[0] >= 9) {   /* Schnittstelle, nur Alternative 0 */
            if (i && i->nep < i->c->nep)
                d->nif--;               /* der vorigen fehlt etwas */
            i = 0;
            e = 0;
            if (b[3] && d->nif && d->iface[d->nif - 1].num == b[2])
                d->iface[d->nif - 1].alts = 1;
            for (k = 0; !b[3] && k < sizeof classes / sizeof *classes; k++) {
                const struct usbclass *c = classes[k];
                if (c->cls != b[5] || (c->sub != 0xFF && c->sub != b[6]) ||
                    (c->proto != 0xFF && c->proto != b[7]) ||
                    (c->id && c->id != d->id) ||
                    d->nif == USB_IFS || d->nep + c->nep > USB_EPS)
                    continue;
                i = &d->iface[d->nif++];
                memset(i, 0, sizeof *i);
                i->c = c;
                i->num = b[2];
                i->sub = b[6];
                i->proto = b[7];
                i->ep = d->nep;
                break;
            }
        } else if (b[1] == 5 && b[0] >= 7) {    /* Endpunkt */
            e = 0;
            if (!i || (b[3] & 3) != i->c->want || i->nep == i->c->nep ||
                (i->c->want == UT_INTR && !(b[2] & 0x80)) ||
                (i->c->out && b[2] & 0x80))
                continue;
            e = &d->ep[i->ep + i->nep++];
            memset(e, 0, sizeof *e);
            e->addr = b[2] & 0x8F;
            e->attr = b[3] & 3;
            e->mps = (uint16_t)((b[4] | b[5] << 8) & 0x7FF);
            e->interval = b[6];
            if (!e->mps)
                i->nep--;
            d->nep = (uint8_t)(i->ep + i->nep);
        } else if (b[1] == 0x21 && b[0] >= 9 && i && b[6] == 0x22) {
            i->hidlen = (uint16_t)(b[7] | b[8] << 8);
        } else if (b[1] == 0x30 && b[0] >= 6 && e)
            e->burst = b[2] & 15;       /* SuperSpeed */
    }
    if (i && i->nep < i->c->nep)
        d->nif--;
}

static int describe(struct usbdev *d, uint8_t type, uint8_t *b, unsigned len)
{
    int r = usb_ctl(d, 0x80, 6, (uint16_t)(type << 8), 0, b, (uint16_t)len);
    return r < 0 ? r : r >= 2 && b[1] == type ? r : UE_FAIL;
}

/* Eintrag im Verzeichnis, noch ohne Treiber. b: Geraetebeschreibung */
static void note(struct usbdev *d, const uint8_t *b)
{
    struct dev t;
    uint8_t *q = kmalloc(255);
    char name[48];
    unsigned i, n = 0;
    int r = 0;

    memset(&t, 0, sizeof t);
    t.up = d->up ? d->up->dev : d->hc->dev;
    t.bus = NKDB_USB;
    t.dma = 0xFF;
    t.loc = (uint16_t)((d->port + 1) << 8 | d->speed);
    t.vendor = (uint16_t)d->id;
    t.device = (uint16_t)(d->id >> 16);
    memcpy(t.type, b + 4, 3);
    /* wie es sich nennt, in seiner ersten Sprache */
    if (q && b[15] && usb_ctl(d, 0x80, 6, 0x300, 0, q, 4) >= 4)
        r = usb_ctl(d, 0x80, 6, (uint16_t)(0x300 | b[15]), (uint16_t)(q[2] | q[3] << 8), q, 255);
    if (r > 2 && q[1] == 3)
        for (i = 2; i + 1 < (unsigned)r && i + 1 < q[0] && n < sizeof name - 4; i += 2) {
            unsigned c = q[i] | (unsigned)q[i + 1] << 8;
            if (c >= ' ' && (c < 0xD800 || c > 0xDFFF))
                n += utf8_put(name + n, c);
        }
    while (n && name[n - 1] == ' ')
        n--;
    name[n] = 0;
    kfree(q);
    d->dev = dev_add(&t, name);
}

/* Frisch zurueckgesetztes Geraet in Betrieb nehmen; 0 oder -1 */
static int enumerate(struct usbdev *d, uint8_t *b)
{
    struct usbhc *h = d->hc;
    unsigned a, len, i;
    int r, n = 0;

    if (under(d, h->ops->open))
        return -1;
    /* Bei Full-Speed weiss erst das achte Byte, wie gross Pakete sind */
    if (describe(d, 1, b, 8) < 8)
        return -1;
    a = d->speed == US_SUPER ? 1U << (b[7] & 15) : b[7];
    if (a != d->mps0) {
        if (a != 8 && a != 16 && a != 32 && a != 64 && a != 512)
            return -1;
        d->mps0 = (uint16_t)a;
        if (under(d, h->ops->setup))
            return -1;
    }
    if (!h->ops->open) {
        for (a = 1; a < 127 && h->addrs[a >> 5] >> (a & 31) & 1; a++)
            ;
        if (usb_ctl(d, 0, 5, (uint16_t)a, 0, 0, 0) < 0)
            return -1;
        d->addr = (uint8_t)a;
        h->addrs[a >> 5] |= 1UL << (a & 31);
        thread_sleep(3);
    }
    if (describe(d, 1, b, 18) < 18)
        return -1;
    d->id = b[8] | (uint32_t)b[9] << 8 | (uint32_t)b[10] << 16 |
            (uint32_t)b[11] << 24;
    note(d, b);
    if (describe(d, 2, b, 9) < 9)
        return -1;
    len = b[2] | (unsigned)b[3] << 8;
    if (len > 1016)
        len = 1016;
    r = describe(d, 2, b, len);
    if (r < 9)
        return -1;
    parse(d, b, (unsigned)r);
    a = b[5];
    if (!d->nif)                        /* nichts fuer uns: nicht einschalten */
        return 0;
    if (d->nep && under(d, h->ops->setup))
        return -1;
    if (usb_ctl(d, 0, 9, (uint16_t)a, 0, 0, 0) < 0)
        return -1;
    /* Mehrere Fassungen: 0 ausdruecklich waehlen, der Wirt einer VM hat ein
       UAS-Laufwerk vielleicht schon auf 1 gestellt (docs/USB.md) */
    for (i = 0; i < d->nif; i++)
        if (d->iface[i].alts)
            usb_ctl(d, 1, 11, 0, d->iface[i].num, 0, 0);
    for (i = 0; i < d->nif; i++) {
        const struct usbclass *c = d->iface[i].c;
        struct dev *k = d->dev;
        if (k && !k->type[0]) {         /* sagt nur die Schnittstelle */
            k->type[0] = c->cls;
            k->type[1] = d->iface[i].sub;
            k->type[2] = d->iface[i].proto;
        }
        r = c->attach(d, &d->iface[i]);
        if (r)
            d->iface[i].c = 0;
        else if (k && !k->drv[0]) {
            k->cls = c->dev;
            ksnprintf(k->drv, sizeof k->drv, "%s", c->drv);
        }
        n += r >= 0;
    }
    return n ? 0 : -1;
}

/* --- Anschluesse -------------------------------------------------------- */

/* Merker eines Hubs: SET/CLEAR_FEATURE */
static int feature(struct usbdev *d, int set, unsigned what, unsigned n)
{
    return usb_ctl(d, 0x23, set ? 3 : 1, (uint16_t)what, (uint16_t)(n + 1), 0, 0);
}

static uint32_t hub_port(struct usbhub *b, unsigned n, int op)
{
    struct usbdev *d = b->d;
    uint32_t s = 0, r = 0;
    uint8_t *q;
    unsigned i;

    q = kmalloc(8);
    if (!q)
        return 0;
    if (op == PO_RESET)
        feature(d, 1, 4, n);
    for (i = 0; i < 50; i++) {
        if (op == PO_RESET)
            thread_sleep(10);
        if (usb_ctl(d, 0xA3, 0, 0, (uint16_t)(n + 1), q, 4) < 4) {
            kfree(q);
            return 0;
        }
        s = q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 |
            (uint32_t)q[3] << 24;
        if (op != PO_RESET || !(s & 0x10))
            break;
    }
    kfree(q);
    if (op != PO_GET) {
        /* alle Merker, sonst meldet sich der Hub bei jeder Abfrage wieder */
        static const uint8_t c2[] = { 16, 17, 18, 19, 20 },
                             c3[] = { 16, 0, 0, 19, 20, 29, 25, 26 };
        const uint8_t *c = d->speed == US_SUPER ? c3 : c2;
        for (i = 0; i < (d->speed == US_SUPER ? sizeof c3 : sizeof c2); i++)
            if (s >> (16 + i) & 1 && c[i])
                feature(d, 0, c[i], n);
    }
    if (s & 1)
        r |= UP_CONN;
    if (s & 2)
        r |= UP_ENABLE;
    if (s >> 16 & 1)
        r |= UP_CHG;
    if (s >> 17)
        r |= UP_MISC;
    r |= UP_OF(d->speed == US_SUPER ? US_SUPER : s & 0x200 ? US_LOW :
               s & 0x400 ? US_HIGH : US_FULL);
    return r;
}

static uint32_t port(struct usbhc *h, struct usbhub *b, unsigned n, int op)
{
    return b->d ? hub_port(b, n, op) : h->ops->port(h, n, op);
}

/* Am Anschluss n steckt etwas Neues */
static void attach(struct usbhc *h, struct usbhub *b, unsigned n)
{
    uint8_t *buf = kmalloc(1016);
    struct usbdev *d = kmalloc(sizeof *d);
    uint32_t s;

    if (!buf || !d)
        goto raus;
    s = port(h, b, n, PO_RESET);
    if (!(s & UP_CONN) || !(s & UP_ENABLE)) {
        /* EHCI hat es an den Begleiter abgegeben, oder es ist wieder weg */
        if (s & UP_CONN)
            b->bad[n]++;
        else
            usb_wake();
        goto raus;
    }
    thread_sleep(10);
    memset(d, 0, sizeof *d);
    d->hc = h;
    d->up = b->d;
    d->port = (uint8_t)n;
    d->speed = (uint8_t)UP_SPEED(s);
    d->level = b->d ? (uint8_t)(b->d->level + 1) : 1;
    d->rootport = b->d ? b->d->rootport : (uint8_t)n;
    d->mps0 = d->speed == US_SUPER ? 512 : d->speed == US_HIGH ? 64 : 8;
    if (b->d && d->speed <= US_LOW) {
        if (b->d->speed == US_HIGH) {
            d->tt = b->d;
            d->ttport = (uint8_t)n;
        } else {
            d->tt = b->d->tt;
            d->ttport = b->d->ttport;
        }
    }
    if (enumerate(d, buf)) {
        detach(d);
        d = 0;
        b->bad[n]++;
        goto raus;
    }
    b->bad[n] = 0;
    b->kid[n] = d;
    d = 0;
raus:
    if (b->bad[n] == 3)
        if (!quiet)
            kprintf("USB: Gerät an Anschluß %u antwortet nicht\n", n + 1);
    kfree(d);
    kfree(buf);
}

static void hub_drop(struct usbhub *b, unsigned n)
{
    struct usbdev *d = b->kid[n];
    b->kid[n] = 0;
    if (d)
        detach(d);
}

static struct usbhub *is_hub(struct usbdev *d)
{
    unsigned i;
    for (i = 0; d && i < d->nif; i++)
        if (d->iface[i].c == &usb_hub)
            return d->iface[i].data;
    return 0;
}

/* Angehaltene Dauerauftraege wieder in Gang setzen, aber nicht ewig */
static void revive(struct usbdev *d)
{
    unsigned i;
    for (i = 0; i < d->nep; i++) {
        struct usbep *e = &d->ep[i];
        if (!e->dead || e->tries == 5)
            continue;
        e->dead = 0;
        e->tries++;
        usb_intr(d, e, 0);
        usb_clear_halt(d, e);
        usb_intr(d, e, 1);
    }
}

static void scan(struct usbhc *h, struct usbhub *b)
{
    uint32_t f = hal_irq_save(), chg = b->d ? b->chg : ~0UL, s;
    unsigned n;

    b->chg = 0;
    hal_irq_restore(f);
    for (n = 0; n < b->n; n++) {
        struct usbhub *k;
        if (b->d && b->d->gone)
            return;
        if (chg >> (n + 1) & 1) {
            s = port(h, b, n, PO_GET);
            if (s & (UP_CHG | UP_MISC))
                port(h, b, n, PO_CLEAR);
            if (s & UP_CHG) {
                hub_drop(b, n);
                b->bad[n] = 0;
            } else if (b->kid[n] && (s & (UP_CONN | UP_ENABLE)) !=
                                    (UP_CONN | UP_ENABLE))
                hub_drop(b, n);
            if (!(s & UP_CONN))
                b->bad[n] = 0;
            while (s & UP_CONN && !b->kid[n] && b->bad[n] < 3) {
                if (!early || b->bad[n])
                    thread_sleep(100);  /* Kontakte prellen */
                s = port(h, b, n, PO_GET);
                if (s & UP_CONN)
                    attach(h, b, n);
                port(h, b, n, PO_CLEAR);
                s = b->kid[n] ? 0 : port(h, b, n, PO_GET);
            }
        }
        if (b->kid[n])
            revive(b->kid[n]);
        k = is_hub(b->kid[n]);
        if (k)
            scan(h, k);
    }
}

/* --- Hubs --------------------------------------------------------------- */

static void hub_irq(struct usbep *e, int n)
{
    struct usbhub *b = e->arg;
    int i;
    for (i = 0; i < n && i < 4; i++)
        b->chg |= (uint32_t)e->buf[i] << (8 * i);
    usb_wake();
}

static int hub_attach(struct usbdev *d, struct usbif *f)
{
    struct usbhub *b;
    struct usbep *e = &d->ep[f->ep];
    int ss = d->speed == US_SUPER, r;
    unsigned i = 0;
    uint8_t *q;

    if (d->level >= 6 || !(b = kmalloc(sizeof *b)))
        return -1;
    memset(b, 0, sizeof *b);
    q = kmalloc(16);
    r = q ? usb_ctl(d, 0xA0, 6, ss ? 0x2A00 : 0x2900, 0, q, ss ? 12 : 9) : -1;
    if (r >= 7) {
        b->d = d;
        b->n = q[2] < HUB_PORTS ? q[2] : HUB_PORTS;
        d->hubports = b->n;
        d->ttt = q[3] >> 5 & 3;
        i = q[5] * 2U + 20;             /* bis der Strom steht */
        r = under(d, d->hc->ops->setup);
        if (!r && ss)                   /* SET_HUB_DEPTH */
            r = usb_ctl(d, 0x20, 12, (uint16_t)(d->level - 1), 0, 0, 0);
    }
    kfree(q);
    if (r < 0) {
        kfree(b);
        return -1;
    }
    f->data = b;
    for (r = 0; r < b->n; r++)
        feature(d, 1, 8, (unsigned)r);  /* PORT_POWER */
    thread_sleep(i < 100 ? 100 : i);
    b->chg = ~0UL;                      /* erst einmal alle ansehen */
    e->buf = b->buf;
    e->len = e->mps < 4 ? (uint8_t)e->mps : 4;
    e->fn = hub_irq;
    e->arg = b;
    usb_intr(d, e, 1);
    return 0;
}

static void hub_detach(struct usbdev *d, struct usbif *f)
{
    struct usbhub *b = f->data;
    unsigned n;
    usb_intr(d, &d->ep[f->ep], 0);
    for (n = 0; n < b->n; n++)
        hub_drop(b, n);
    kfree(b);
}

static const struct usbclass usb_hub = {
    9, 0xFF, 0xFF, UT_INTR, 1, NKDC_HUB, 0, "USBHUB", hub_attach, hub_detach, 0
};

/* --- Betrieb ------------------------------------------------------------ */

void usb_wake(void) { event_set(&ev); }

static void usb_thread(void *arg)
{
    struct usbhc *h;
    uint32_t ms;
    (void)arg;
    thread_sleep(100);                  /* Strom an den Anschluessen */
    early = 2;                          /* EHCI gibt an die anderen weiter */
    for (;;) {
        ms = TICK;
        for (h = hcs; h; h = h->next) {
            if (h->w.poll) {
                poll(h);
                ms = 10;
            }
            scan(h, &h->root);
            if (!h->used && h->ops->idle) {
                mutex_lock(&h->lock);
                h->ops->idle(h);
                mutex_unlock(&h->lock);
            }
            h->used = 0;
        }
        if (early && !--early)
            blk_pending(-1);
        usb_leds();
        blk_tidy();
        if (!early)
            wait_one(&ev, ms);
    }
}

void usb_add(struct usbhc *h, unsigned irqnr)
{
    struct usbhc **p = &hcs;
    mutex_init(&h->lock);
    h->dev = current->dev;
    if (h->root.n > HUB_PORTS)
        h->root.n = HUB_PORTS;
    irqwait_init(&h->w, irqnr, irq, h);
    while (*p && !h->first)
        p = &(*p)->next;
    h->next = *p;
    *p = h;
}

/* [T] nach der Suche: erst wenn EHCI die Anschluesse hat, sehen die Begleiter
 * nach */
void usb_start(void)
{
    struct thread *t;
    t = hcs ? thread_create(usb_thread, 0, PRIO_HIGH, "USB") : 0;
    if (!t)
        return;
    thread_put(t);
    kbd_ledhook = usb_wake;
    blk_pending(1);
}
