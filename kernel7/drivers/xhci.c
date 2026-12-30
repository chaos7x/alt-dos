/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - xHCI, USB 3.x und auf neuen Rechnern alles andere auch
 *
 * Nach der xHCI-Spezifikation 1.2. Eine Seite fuer den Controller (Geraete-
 * tabelle, Befehls- und Ereignisring), eine je Geraet (Zustand, wie ihn der
 * Controller fuehrt, und vier Ringe zu 32 Eintraegen). Adressen vergibt der
 * Controller selbst. */
#include "usb.h"
#include "pci.h"

/* Operational Registers */
#define CMD     0x00
#define STS     0x04
#define CRCR    0x18
#define DCBAA   0x30
#define CONFIG  0x38
#define PORT(n) (0x400 + (n) * 16)
/* Runtime Registers */
#define IMAN    0x20
#define IMOD    0x24
#define ERSTSZ  0x28
#define ERSTBA  0x30
#define ERDP    0x38

#define P_CONN  1
#define P_ENA   2
#define P_PR    0x10
#define P_KEEP  0x0E00C200UL            /* was beim Schreiben bleiben muss */
#define P_CSC   0x20000UL
#define P_PRC   0x200000UL
#define P_CHG   0x00FE0000UL
#define P_WPR   0x80000000UL

enum { T_NORMAL = 1, T_SETUP, T_DATA, T_STATUS, T_LINK = 6, T_ENABLE = 9,
       T_DISABLE, T_ADDRESS, T_CONFIG, T_EVAL, T_RESETEP, T_STOPEP, T_SETDEQ,
       T_XFER = 32, T_CMDDONE, T_PORT };
#define TYPE(t) ((uint32_t)(t) << 10)
#define F_CYCLE 1
#define F_ISP   4                       /* melden, wenn kuerzer */
#define F_CHAIN 0x10
#define F_IOC   0x20
#define CC_OK    1
#define CC_STALL 6
#define CC_SHORT 13
#define CC_STOPPED 26                   /* 27: ohne Angabe, wie weit */

/* Seite des Controllers */
#define SLOTS   32
#define O_ERST  0x140
#define O_IN    0x200                   /* Input Context */
#define O_CMD   0xA80
#define NCMD    16
#define O_EV    0xC00
#define NEV     64
/* Seite eines Geraets */
#define O_RING  2048
#define NRING   24

struct ring {
    uint8_t *m;
    uint32_t pm;
    uint8_t at, cyc, n;
};

struct xdev {
    uint8_t *m;
    uint32_t pm;
    struct ring r[1 + USB_EPS];         /* 0 = Endpunkt 0 */
    struct usbep *in[1 + USB_EPS];      /* Dauerauftrag */
    uint8_t ready;                      /* Endpunkte sind eingerichtet */
};

struct xhci {
    struct usbhc h;                     /* muss vorn stehen */
    volatile uint8_t *op, *rt, *db;
    uint8_t *m;
    uint32_t pm;
    uint8_t ctx;                        /* 32 oder 64 Byte je Eintrag */
    uint8_t ev, evc;
    uint32_t usb3;                      /* Anschluesse mit SuperSpeed */
    struct ring cmd;
    struct xdev *dev[SLOTS + 1];
    /* laufender Auftrag bzw. Befehl; ptr = 0: keiner */
    uint8_t slot, dci, cc, ctl, res;
    volatile uint8_t fin;
    uint32_t left, ptr;
    uint32_t halt, hleft;               /* hier hat ihn STOPEP angehalten */
};

/* Eintrag anhaengen; seine Adresse. cyc = 0: noch nicht uebergeben */
static uint32_t put(struct ring *r, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                    int hold)
{
    uint8_t *t = r->m + r->at * 16U;
    uint32_t p = r->pm + r->at * 16U;
    sl(t, 0, a);
    sl(t, 4, b);
    sl(t, 8, c);
    sl(t, 12, d | (r->cyc ^ (hold ? 1 : 0)));
    if (++r->at == r->n - 1) {          /* der letzte fuehrt nach vorn */
        t += 16;
        sl(t, 0, r->pm);
        sl(t, 4, 0);
        sl(t, 8, 0);
        sl(t, 12, TYPE(T_LINK) | 2 | (d & F_CHAIN) | r->cyc);
        r->at = 0;
        r->cyc ^= 1;
    }
    return p;
}

static void ring_init(struct ring *r, uint8_t *m, uint32_t pm, unsigned n)
{
    memset(m, 0, n * 16);
    r->m = m;
    r->pm = pm;
    r->n = (uint8_t)n;
    r->at = 0;
    r->cyc = 1;
}

static unsigned dci(const struct usbep *e)
{
    return (e->addr & 15U) * 2 + (e->addr >> 7);
}

static void arm(struct xhci *x, unsigned slot, struct usbep *e)
{
    put(&x->dev[slot]->r[e->slot], hal_v2p(e->buf), 0, e->len,
        TYPE(T_NORMAL) | F_ISP | F_IOC, 0);
    sl(x->db, slot * 4, dci(e));
}

static void event(struct xhci *x, const uint8_t *t)
{
    uint32_t c = le(t, 8), d = le(t, 12);
    unsigned type = d >> 10 & 63, slot = d >> 24, ep = d >> 16 & 31, i, cc = c >> 24;

    if (type == T_PORT)
        usb_wake();
    else if (type == T_CMDDONE) {
        if (x->ptr && le(t, 0) == x->ptr) {
            x->cc = (uint8_t)cc;
            x->res = (uint8_t)slot;
            x->fin = 1;
        }
    } else if (type == T_XFER && slot <= SLOTS && x->dev[slot]) {
        struct xdev *v = x->dev[slot];
        for (i = 1; i <= USB_EPS; i++) {
            struct usbep *e = v->in[i];
            if (!e || dci(e) != ep)
                continue;
            if (cc != CC_OK && cc != CC_SHORT) {
                if (!e->dead && cc < 26)        /* ab 26: wir halten an */
                    usb_halted(e);
                return;
            }
            usb_report(e, e->len - (int)(c & 0xFFFFFF));
            arm(x, slot, e);
            return;
        }
        if (cc >= CC_STOPPED && slot == x->slot && ep == x->dci) {
            x->halt = le(t, 0);
            x->hleft = cc == CC_STOPPED ? c & 0xFFFFFF : ~0UL;
            return;
        }
        if (!x->ptr || slot != x->slot || ep != x->dci || x->fin)
            return;
        if (x->ctl && cc == CC_SHORT) {
            x->left = c & 0xFFFFFF;     /* die Quittung kommt noch */
            return;
        }
        x->cc = (uint8_t)cc;
        if (!x->ctl) {
            x->left = c & 0xFFFFFF;
            x->ptr = le(t, 0);
        }
        x->fin = 1;
    }
}

static int poll(struct usbhc *h)
{
    struct xhci *x = (struct xhci *)h;
    int n = 0;
    uint8_t *t = x->m + O_EV + x->ev * 16U;

    if ((le(t, 12) & 1) != x->evc && !(le(x->op, STS) & 8))
        return 0;
    sl(x->op, STS, 8);
    sl(x->rt, IMAN, 3);
    while ((le(t, 12) & 1) == x->evc) {
        event(x, t);
        if (++x->ev == NEV) {
            x->ev = 0;
            x->evc ^= 1;
        }
        t = x->m + O_EV + x->ev * 16U;
        n = 1;
    }
    sl(x->rt, ERDP, (x->pm + O_EV + x->ev * 16U) | 8);
    sl(x->rt, ERDP + 4, 0);
    return n;
}

static int done(void *arg) { return ((struct xhci *)arg)->fin; }

/* Befehl; 0 oder UE_FAIL */
static int command(struct xhci *x, uint32_t a, unsigned type, unsigned slot,
                   unsigned ep)
{
    uint32_t f = hal_irq_save();
    int r;
    x->fin = 0;
    x->ptr = put(&x->cmd, a, 0, 0, TYPE(type) | (uint32_t)slot << 24 | ep << 16, 0);
    sl(x->db, 0, 0);
    hal_irq_restore(f);
    r = usb_wait(&x->h, done, x, 5000);
    x->ptr = 0;
    return r || x->cc != CC_OK ? UE_FAIL : 0;
}

static uint8_t *ctx_in(struct xhci *x, unsigned i)      /* 0 = Steuerung */
{
    return x->m + O_IN + i * x->ctx;
}
static uint8_t *ctx_out(struct xhci *x, unsigned slot, unsigned i)
{
    return x->dev[slot]->m + i * x->ctx;
}

/* Input Context neu: Slot aus dem Stand des Controllers, noch ohne Endpunkte */
static uint8_t *ctx_new(struct xhci *x, unsigned slot)
{
    memset(ctx_in(x, 0), 0, x->ctx * 33U);
    sl(ctx_in(x, 0), 4, 1);
    memcpy(ctx_in(x, 1), ctx_out(x, slot, 0), 16);
    sl(ctx_in(x, 1), 12, 0);
    return ctx_in(x, 0);
}

static void ctx_ep(struct xhci *x, struct usbdev *d, struct usbep *e, unsigned i)
{
    uint8_t *c = ctx_in(x, 0), *p;
    struct ring *r = &x->dev[d->slot]->r[i];
    unsigned n = e ? dci(e) : 1, k = 0, mps = e ? e->mps : d->mps0;
    unsigned type = e ? e->attr + (e->addr & 0x80 ? 4U : 0) : 4;
    unsigned burst = e && d->speed == US_SUPER ? e->burst : 0;

    if (e && e->attr == UT_INTR) {
        k = e->interval ? e->interval : 1;
        if (d->speed <= US_LOW) {       /* ms -> 2^k mal 125 us */
            for (n = 3; n < 10 && 2U << (n - 3) <= k; n++)
                ;
            k = n;
            n = dci(e);
        } else
            k = k > 16 ? 15 : k - 1;
    }
    p = ctx_in(x, n + 1);
    memset(p, 0, x->ctx);
    sl(p, 0, k << 16);
    sl(p, 4, 3 << 1 | type << 3 | burst << 8 | (uint32_t)mps << 16);
    sl(p, 8, (r->pm + r->at * 16U) | r->cyc);
    sl(p, 16, !e ? 8 : e->attr == UT_INTR ?
              e->len | (uint32_t)mps * (burst + 1) << 16 : 3072);
    sl(c, 4, le(c, 4) | 1UL << n);
    if (n > le(ctx_in(x, 1), 0) >> 27)
        sl(ctx_in(x, 1), 0, (le(ctx_in(x, 1), 0) & 0x07FFFFFFUL) | (uint32_t)n << 27);
}

static int xhci_open(struct usbdev *d)
{
    static const uint8_t speeds[] = { 1, 2, 3, 4 };
    struct xhci *x = (struct xhci *)d->hc;
    struct xdev *v;
    struct usbdev *k;
    uint32_t route = 0, pg;
    unsigned s, i;
    uint8_t *c;

    if (command(x, 0, T_ENABLE, 0, 0))
        return UE_FAIL;
    s = x->res;
    if (!s || s > SLOTS || x->dev[s])
        return UE_FAIL;
    v = kmalloc(sizeof *v);
    pg = page_alloc();
    if (!v || pg == NOPAGE) {
        kfree(v);
        if (pg != NOPAGE)
            page_free(pg);
        command(x, 0, T_DISABLE, s, 0);
        return UE_FAIL;
    }
    memset(v, 0, sizeof *v);
    v->pm = pg;
    v->m = hal_p2v(pg);
    memset(v->m, 0, PAGE_SIZE);
    for (i = 0; i <= USB_EPS; i++)
        ring_init(&v->r[i], v->m + O_RING + i * NRING * 16,
                  pg + O_RING + i * NRING * 16, NRING);
    x->dev[s] = v;
    d->slot = (uint8_t)s;
    sl(x->m, s * 8, pg);
    c = ctx_new(x, s) + x->ctx;
    for (k = d; k->up; k = k->up)
        route = route << 4 | (k->port < 15 ? k->port + 1U : 15);
    sl(c, 0, route | (uint32_t)speeds[d->speed] << 20);
    sl(c, 4, (d->rootport + 1UL) << 16);
    sl(c, 8, d->tt ? d->tt->slot | (d->ttport + 1UL) << 8 : 0);
    ctx_ep(x, d, 0, 0);
    if (command(x, x->pm + O_IN, T_ADDRESS, s, 0))
        return UE_FAIL;                 /* aufraeumen: close */
    thread_sleep(3);
    return 0;
}

static int xhci_setup(struct usbdev *d)
{
    struct xhci *x = (struct xhci *)d->hc;
    struct xdev *v = x->dev[d->slot];
    uint8_t *c = ctx_new(x, d->slot);
    unsigned i;

    if (d->hubports) {
        c += x->ctx;
        sl(c, 0, le(c, 0) | 1UL << 26);
        sl(c, 4, (le(c, 4) & 0x00FFFFFFUL) | (uint32_t)d->hubports << 24);
        sl(c, 8, le(c, 8) | (d->speed == US_HIGH ? (uint32_t)d->ttt << 16 : 0));
    } else if (d->nep) {
        for (i = 0; i < d->nep; i++) {
            d->ep[i].slot = (uint8_t)(i + 1);
            ctx_ep(x, d, &d->ep[i], i + 1);
        }
        v->ready = 1;
    } else {
        ctx_ep(x, d, 0, 0);
        sl(ctx_in(x, 0), 4, 2);
        return command(x, x->pm + O_IN, T_EVAL, d->slot, 0);
    }
    return command(x, x->pm + O_IN, T_CONFIG, d->slot, 0);
}

static void xhci_close(struct usbdev *d)
{
    struct xhci *x = (struct xhci *)d->hc;
    struct xdev *v = d->slot ? x->dev[d->slot] : 0;
    uint32_t f;
    if (!v)
        return;
    command(x, 0, T_DISABLE, d->slot, 0);
    f = hal_irq_save();
    x->dev[d->slot] = 0;
    hal_irq_restore(f);
    sl(x->m, d->slot * 8, 0);
    page_free(v->pm);
    kfree(v);
}

/* Endpunkt anhalten und an der naechsten freien Stelle weitermachen lassen */
static void restart(struct xhci *x, unsigned slot, unsigned n, struct ring *r)
{
    unsigned st = le(ctx_out(x, slot, n), 0) & 7;
    if (st == 1)
        command(x, 0, T_STOPEP, slot, n);
    else if (st == 2)
        command(x, 0, T_RESETEP, slot, n);
    command(x, (r->pm + r->at * 16U) | r->cyc, T_SETDEQ, slot, n);
}

/* Der Zaehler im Controller geht nur mit dem ganzen Endpunkt zurueck */
static int xhci_fresh(struct usbdev *d, struct usbep *e)
{
    struct xhci *x = (struct xhci *)d->hc;
    uint8_t *c;
    if ((le(ctx_out(x, d->slot, dci(e)), 0) & 7) == 1)
        command(x, 0, T_STOPEP, d->slot, dci(e));
    c = ctx_new(x, d->slot);
    ctx_ep(x, d, e, e->slot);
    sl(c, 0, 1UL << dci(e));
    return command(x, x->pm + O_IN, T_CONFIG, d->slot, 0);
}

static int xhci_xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct xhci *x = (struct xhci *)d->hc;
    struct xdev *v = d->slot ? x->dev[d->slot] : 0;
    struct ring *r;
    struct { uint32_t p, end; } trb[NRING];
    uint32_t off, k, len = 0, all = 0, f, td, first = 0;
    unsigned i, n = 0, in, mps = ep ? ep->mps : d->mps0;
    uint8_t *start, cyc;

    if (!v)
        return UE_FAIL;
    r = &v->r[ep ? ep->slot : 0];
    in = (ep ? ep->addr : setup[0]) >> 7;
    start = r->m + r->at * 16U;
    cyc = r->cyc;
    for (i = 0; i < ns; i++)
        all += s[i].len;
    if (!ep)
        put(r, le(setup, 0), le(setup, 4), 8,
            TYPE(T_SETUP) | 0x40 | (ns ? 2UL + in : 0) << 16, 1);
    for (i = 0; i < ns; i++)
        for (off = 0; off < s[i].len; off += k) {
            int last;
            k = 0x10000 - ((s[i].phys + off) & 0xFFFF);
            if (k > s[i].len - off)
                k = s[i].len - off;
            if (n == NRING - 4)
                return UE_FAIL;         /* kommt bei maxseg nicht vor */
            len += k;
            last = len == all;
            td = (all - len + mps - 1) / mps;
            f = (ep ? TYPE(T_NORMAL) | (last ? F_IOC : F_CHAIN)
                    : TYPE(T_DATA) | (uint32_t)in << 16) | (in ? F_ISP : 0);
            trb[n].p = put(r, s[i].phys + off, 0,
                           k | (td > 31 ? 31 : td) << 17, f, ep && !n);
            trb[n++].end = len;
        }
    if (!ep)
        put(r, 0, 0, 0, TYPE(T_STATUS) | F_IOC | (ns && in ? 0 : 1UL << 16), 0);
    x->slot = d->slot;
    x->dci = (uint8_t)(ep ? dci(ep) : 1);
    x->ctl = !ep;
    x->left = 0;
    x->fin = 0;
    x->halt = 0;
    x->ptr = 1;
    /* erst jetzt gilt der erste Eintrag und damit alles */
    sl(start, 12, (le(start, 12) & ~1UL) | cyc);
    sl(x->db, d->slot * 4U, x->dci);
    i = (unsigned)usb_wait(&x->h, done, x, ms);
    f = x->ptr;
    x->ptr = 0;
    if (i || (x->cc != CC_OK && x->cc != CC_SHORT)) {
        first = i ? 0 : x->cc;
        restart(x, d->slot, x->dci, r);
        if (ep) {                       /* wie viel war schon draussen? Angehalten und
                                         * doch alles kann nicht sein, dann waere er
                                         * fertig: QEMU zaehlt Abgebrochenes als gesendet */
            for (ep->sent = 0, i = 0; i < n; i++)
                if (trb[i].p == x->halt && x->hleft)
                    ep->sent = (uint16_t)(x->hleft != ~0UL ? trb[i].end - x->hleft :
                                          i ? trb[i - 1].end : 0);
        }
        return first == CC_STALL ? UE_STALL : UE_FAIL;
    }
    if (ep)                             /* wie weit ist er gekommen? */
        for (i = 0; i < n; i++)
            if (trb[i].p == f)
                all = trb[i].end;
    return (int)(all - x->left);
}

static int xhci_intr(struct usbdev *d, struct usbep *ep, int on)
{
    struct xhci *x = (struct xhci *)d->hc;
    struct xdev *v = x->dev[d->slot];
    uint32_t f;

    if (!v || !v->ready)
        return UE_FAIL;
    f = hal_irq_save();
    v->in[ep->slot] = on ? ep : 0;
    if (on)
        arm(x, d->slot, ep);
    hal_irq_restore(f);
    if (!on)
        restart(x, d->slot, dci(ep), &v->r[ep->slot]);
    return 0;
}

static uint32_t xhci_port(struct usbhc *h, unsigned n, int op)
{
    struct xhci *x = (struct xhci *)h;
    unsigned p = PORT(n), i, s3 = x->usb3 >> n & 1, sp;
    uint32_t v = le(x->op, p);

    if (op == PO_CLEAR)
        sl(x->op, p, (v & P_KEEP) | P_CHG);
    if (op == PO_RESET && !(s3 && v & P_ENA)) {
        sl(x->op, p, (v & P_KEEP) | (s3 ? P_WPR : P_PR));
        for (i = 0; i < 100 && !(le(x->op, p) & P_PRC); i++)
            thread_sleep(5);
        sl(x->op, p, (v & P_KEEP) | (P_CHG & ~P_CSC));
    }
    v = le(x->op, p);
    sp = v >> 10 & 15;
    return (v & P_CONN ? UP_CONN : 0) | (v & P_ENA ? UP_ENABLE : 0) |
           (v & P_CSC ? UP_CHG : 0) | (v & P_CHG & ~P_CSC ? UP_MISC : 0) |
           UP_OF(sp == 1 ? US_FULL : sp == 2 ? US_LOW : sp == 3 ? US_HIGH : US_SUPER);
}

static const struct hc_ops ops = {
    .xfer = xhci_xfer, .intr = xhci_intr, .port = xhci_port, .poll = poll,
    .open = xhci_open, .setup = xhci_setup, .close = xhci_close,
    .fresh = xhci_fresh,
};

static int until(volatile uint8_t *r, unsigned o, uint32_t mask, uint32_t want)
{
    unsigned i;
    for (i = 0; i < 1000 && (le(r, o) & mask) != want; i++)
        thread_sleep(1);
    return i < 1000 ? 0 : -1;
}

void xhci_probe(uint32_t loc)
{
    struct xhci *x = kmalloc(sizeof *x);
    uint32_t pg = page_alloc(), sp = NOPAGE, i, k, v, hcs2, *list;
    volatile uint8_t *r, *e;
    uint64_t bar;
    unsigned irq, n;
    int io = 0;

    if (!x || pg == NOPAGE)
        goto nein;
    memset(x, 0, sizeof *x);
    bar = pci_bar(loc, 0, &io);
    if (!bar || io)
        goto nein;
    irq = pci_enable(loc);
    r = hal_map_io(bar, 0x10000);
    if (!r) {
        kprintf("xHCI: Register nicht erreichbar\n");
        goto nein;
    }
    x->op = r + (le(r, 0) & 0xFF);
    x->rt = r + (le(r, 0x18) & 0xFFE0);
    x->db = r + (le(r, 0x14) & 0xFFFC);
    v = le(r, 0x10);
    x->ctx = v & 4 ? 64 : 32;
    n = le(r, 4) >> 24;
    for (e = r + (v >> 16) * 4, i = 0; v >> 16 && i < 64 && e < r + 0xFFF0; i++) {
        v = le(e, 0);
        if ((v & 0xFF) == 1) {          /* dem BIOS abnehmen */
            sl(e, 0, v | 1UL << 24);
            until(e, 0, 1UL << 16, 0);
            sl(e, 4, (le(e, 4) & ~0x000E1FEEUL) | 0xE0000000UL);
        } else if ((v & 0xFF) == 2 && v >> 24 == 3)     /* USB-3-Anschluesse */
            for (k = le(e, 8) & 0xFF, v = le(e, 8) >> 8 & 0xFF; k && v; v--, k++)
                if (k <= 32)
                    x->usb3 |= 1UL << (k - 1);
        v = le(e, 0) >> 8 & 0xFF;
        if (!v)
            break;
        e += v * 4;
        v = 0x10000;
    }
    sl(x->op, CMD, le(x->op, CMD) & ~5UL);
    if (until(x->op, STS, 1, 1))
        goto nein;
    sl(x->op, CMD, 2);
    if (until(x->op, CMD, 2, 0) || until(x->op, STS, 0x800, 0) ||
        !(le(x->op, 8) & 1))            /* kennt 4-KB-Seiten */
        goto nein;
    x->pm = pg;
    x->m = hal_p2v(pg);
    memset(x->m, 0, PAGE_SIZE);
    /* Arbeitsspeicher, den der Controller fuer sich haben will */
    hcs2 = le(r, 8);
    k = (hcs2 >> 21 & 31) << 5 | hcs2 >> 27;
    if (k) {
        sp = page_alloc();
        if (sp == NOPAGE)
            goto nein;
        list = hal_p2v(sp);
        memset(list, 0, PAGE_SIZE);
        for (i = 0; i < k && i < 512; i++) {
            v = page_alloc();
            if (v == NOPAGE)
                goto nein;
            memset(hal_p2v(v), 0, PAGE_SIZE);
            list[i * 2] = v;
        }
        sl(x->m, 0, sp);
    }
    ring_init(&x->cmd, x->m + O_CMD, pg + O_CMD, NCMD);
    x->evc = 1;
    sl(x->m, O_ERST, pg + O_EV);
    sl(x->m, O_ERST + 8, NEV);
    v = le(r, 4) & 0xFF;
    sl(x->op, CONFIG, v < SLOTS ? v : SLOTS);
    sl(x->op, DCBAA, pg);
    sl(x->op, DCBAA + 4, 0);
    sl(x->op, CRCR, (pg + O_CMD) | 1);
    sl(x->op, CRCR + 4, 0);
    sl(x->rt, ERSTSZ, 1);
    sl(x->rt, ERDP, pg + O_EV);
    sl(x->rt, ERDP + 4, 0);
    sl(x->rt, ERSTBA, pg + O_ERST);
    sl(x->rt, ERSTBA + 4, 0);
    sl(x->rt, IMOD, 160);               /* hoechstens alle 40 us */
    sl(x->op, CMD, 1);
    if (until(x->op, STS, 1, 0))
        goto nein;
    for (i = 0; i < n && i < HUB_PORTS; i++)
        sl(x->op, PORT(i), (le(x->op, PORT(i)) & P_KEEP) | 0x200);
    x->h.ops = &ops;
    x->h.root.n = (uint8_t)(n < HUB_PORTS ? n : HUB_PORTS);
    dev_use("XHCI");
    usb_add(&x->h, irq);
    sl(x->rt, IMAN, 2);
    sl(x->op, CMD, 5);
    return;
nein:
    if (sp != NOPAGE) {
        list = hal_p2v(sp);
        for (i = 0; i < 512 && list[i * 2]; i++)
            page_free(list[i * 2]);
        page_free(sp);
    }
    if (pg != NOPAGE)
        page_free(pg);
    kfree(x);
}
