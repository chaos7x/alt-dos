/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - EHCI, USB 2.0
 *
 * Nach EHCI 1.0, Erfahrungen aus EHCI.SYS der 6.x. Er bedient nur Geraete mit
 * 480 MBit/s; langsamere an seinen Anschluessen bekommt der Begleiter (UHCI
 * oder OHCI), hinter einem USB-2.0-Hub gehen sie ueber dessen Umsetzer.
 *
 * Je Endpunkt eine Warteschlange (QH), die bleibt, bis das Geraet geht. Die
 * Liste laeuft nur, solange Auftraege kommen: sonst liest der Controller
 * ununterbrochen den Speicher. */
#include "usb.h"
#include "pci.h"

#define CMD     0x00
#define STS     0x04
#define INTR    0x08
#define FRINDEX 0x0C
#define SEG     0x10
#define PLIST   0x14
#define ALIST   0x18
#define CONFIG  0x40
#define PORT(n) (0x44 + (n) * 4)

#define C_RUN   1
#define C_RESET 2
#define C_PSE   0x10
#define C_ASE   0x20
#define C_ITC   0x10000UL               /* Interrupt nach 125 us */
#define S_HALT  0x1000
#define S_PSS   0x4000
#define S_ASS   0x8000

#define P_CHG   0x2A                    /* Merker, loeschen durch 1 */
#define P_RESET 0x100
#define P_POWER 0x1000
#define P_OWNER 0x2000

#define T_ACT   0x80
#define T_HALT  0x40
#define T_ERRS  0x38                    /* Puffer, Babble, Uebertragung */
#define T_IOC   0x8000UL
#define T_CERR  0x0C00UL
#define T_OUT   0UL
#define T_IN    0x100UL
#define T_SETUP 0x200UL
#define T_DATA1 0x80000000UL

/* eine Seite QHs (0 = Anker), eine mit allem anderen */
#define QHSIZE  96                      /* 68 mit 64-Bit-Adressen, je 32 */
#define NQH     42
#define NINT    8
#define NTD     24
#define O_TD    0x000
#define O_ITD   0x600
#define O_STOP  0x800                   /* nie aktiv: hier endet ein Auftrag */
#define O_SETUP 0x840

struct ehci {
    struct usbhc h;                     /* muss vorn stehen */
    volatile uint8_t *r;                /* Operational Registers */
    uint32_t cmd;                       /* was in CMD stehen soll */
    uint8_t *q, *m;
    uint32_t pq, pm;
    uint32_t *fl;                       /* Rahmenliste */
    struct usbdev *owner[NQH];
    struct usbep *in[NINT];
    uint8_t iqh[NINT];
    unsigned n;                         /* laufender Auftrag: TDs */
    uint8_t ctl;
};
#define QH(e, i)    ((e)->q + (i) * QHSIZE)
#define TD(e, i)    ((e)->m + O_TD + (i) * 64)

static int wait_sts(struct ehci *e, uint32_t mask, uint32_t want)
{
    unsigned i;
    for (i = 0; i < 2000; i++)
        if ((le(e->r, STS) & mask) == want)
            return 0;
        else if (i > 200)
            thread_sleep(1);
    return -1;
}

static void sched(struct ehci *e, uint32_t bit, int on)
{
    uint32_t s = bit == C_ASE ? S_ASS : S_PSS;
    if (!(e->cmd & bit) == !on)
        return;
    e->cmd = on ? e->cmd | bit : e->cmd & ~bit;
    sl(e->r, CMD, e->cmd);
    wait_sts(e, s, on ? s : 0);
}

/* QH i (0 = noch keine) fuer den Endpunkt; ihre Nummer oder 0 */
static unsigned queue(struct ehci *e, struct usbdev *d, const struct usbep *ep,
                      unsigned i, int intr)
{
    uint32_t a, b = 1UL << 30, prev;
    uint8_t *q;

    a = d->addr | (ep ? (uint32_t)(ep->addr & 15) << 8 : 1UL << 14) |
        (d->speed == US_HIGH ? 2UL : d->speed == US_LOW ? 1UL : 0) << 12 |
        (uint32_t)(ep ? ep->mps : d->mps0) << 16;
    if (d->speed == US_HIGH)
        a |= intr ? 0 : 4UL << 28;      /* NAKs zaehlen, sonst keine Ruhe */
    else {
        a |= ep ? 0 : 1UL << 27;
        if (d->tt)
            b |= (uint32_t)d->tt->addr << 16 | (d->ttport + 1UL) << 23;
    }
    if (intr)
        b |= d->speed == US_HIGH ? 1 : 0x1C01;
    if (i && le(QH(e, i), 4) == a)
        return i;
    if (!intr)
        sched(e, C_ASE, 0);
    if (!i) {
        for (i = 1; i < NQH && e->owner[i]; i++)
            ;
        if (i == NQH)
            return 0;
        e->owner[i] = d;
        q = QH(e, i);
        memset(q, 0, QHSIZE);
        sl(q, 16, 1);
        sl(q, 20, 1);
        prev = le(QH(e, 0), 0);
        sl(q, 0, intr ? 1 : prev);
        if (!intr)
            sl(QH(e, 0), 0, (e->pq + i * QHSIZE) | 2);
    }
    q = QH(e, i);
    sl(q, 4, a);
    sl(q, 8, b);
    return i;
}

/* Kette ab TD t an eine ruhende QH haengen */
static void start(uint8_t *q, uint32_t t, unsigned toggle)
{
    sl(q, 16, 1);
    sl(q, 24, toggle ? T_DATA1 : 0);
    sl(q, 20, 1);
    sl(q, 16, t);
}

static void arm(struct ehci *e, unsigned i)
{
    struct usbep *ep = e->in[i];
    uint8_t *t = e->m + O_ITD + i * 64;
    sl(t, 0, 1);
    sl(t, 4, 1);
    sl(t, 12, hal_v2p(ep->buf));
    sl(t, 8, (uint32_t)ep->len << 16 | T_IOC | T_CERR | T_IN | T_ACT);
    start(QH(e, e->iqh[i]), e->pm + O_ITD + i * 64, ep->toggle);
}

static int poll(struct usbhc *h)
{
    struct ehci *e = (struct ehci *)h;
    uint32_t s = le(e->r, STS) & 0x3F, c;
    unsigned i;
    if (!(s & 0x17))
        return 0;
    sl(e->r, STS, s);
    if (s & 4)
        usb_wake();
    for (i = 0; i < NINT; i++) {
        struct usbep *ep = e->in[i];
        if (!ep || ep->dead)
            continue;
        c = le(e->m + O_ITD + i * 64, 8);
        if (c & T_ACT)
            continue;
        if (c & T_HALT && !(c & T_ERRS)) {
            usb_halted(ep);
            continue;
        }
        if (!(c & T_HALT)) {
            ep->toggle = le(QH(e, e->iqh[i]), 24) >> 31;
            usb_report(ep, ep->len - (int)(c >> 16 & 0x7FFF));
        }
        arm(e, i);
    }
    return 1;
}

static int done(void *arg)
{
    struct ehci *e = arg;
    unsigned i;
    for (i = 0; i < e->n; i++) {
        uint32_t c = le(TD(e, i), 8);
        if (c & T_ACT)
            return 0;
        if (c & T_HALT || (!e->ctl && c >> 16 & 0x7FFF))
            return 1;
    }
    return 1;
}

static int ehci_xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct ehci *e = (struct ehci *)d->hc;
    uint32_t dir, len = 0, off = 0, all = 0, alt = 1, a, k, c, size[NTD];
    unsigned i = 0, n = 0, p, qi;
    uint8_t *t, *q;
    int r;

    qi = queue(e, d, ep, ep ? ep->slot : d->slot, 0);
    if (!qi)
        return UE_FAIL;
    *(ep ? &ep->slot : &d->slot) = (uint8_t)qi;
    dir = (ep ? ep->addr : setup[0]) & 0x80 ? T_IN : T_OUT;
    if (ep)
        alt = e->pm + O_STOP;
#define NEXT(w, l) do { \
        size[n] = (l); \
        sl(t, 0, e->pm + O_TD + (n + 1) * 64); \
        sl(t, 4, alt); \
        sl(t, 8, (uint32_t)(l) << 16 | T_CERR | T_ACT | (w)); \
        n++; \
    } while (0)
    if (!ep) {
        memcpy(e->m + O_SETUP, setup, 8);
        t = TD(e, 0);
        sl(t, 12, e->pm + O_SETUP);
        NEXT(T_SETUP, 8);
    }
    while (i < ns) {
        if (n > NTD - 2)
            return UE_FAIL;
        t = TD(e, n);
        /* bis fuenf Seiten; nur die erste darf mittendrin anfangen und nur
         * die letzte vorher aufhoeren */
        for (len = p = 0; p < 5 && i < ns; p++) {
            a = s[i].phys + off;
            if (p && a & 0xFFF)
                break;
            k = 0x1000 - (a & 0xFFF);
            if (k > s[i].len - off)
                k = s[i].len - off;
            sl(t, 12 + p * 4, a);
            len += k;
            off += k;
            if (off == s[i].len) {
                off = 0;
                i++;
            }
            if ((a + k) & 0xFFF)
                break;
        }
        all += len;
        NEXT(dir | (ep ? 0 : T_DATA1), len);
    }
    if (!ep) {
        t = TD(e, n);
        NEXT((ns && dir == T_IN ? T_OUT : T_IN) | T_DATA1, 0);
    }
#undef NEXT
    t = TD(e, n - 1);
    sl(t, 0, 1);
    sl(t, 8, le(t, 8) | T_IOC);
    e->n = n;
    e->ctl = !ep;
    q = QH(e, qi);
    start(q, e->pm + O_TD, ep ? ep->toggle : 0);
    sched(e, C_ASE, 1);
    r = usb_wait(&e->h, done, e, ms);
    if (r)
        sched(e, C_ASE, 0);
    if (ep)
        ep->toggle = le(q, 24) >> 31;
    sl(q, 16, 1);
    if (r) {
        sl(q, 24, 0);
        return UE_FAIL;
    }
    for (i = 0; i < n; i++) {
        c = le(TD(e, i), 8);
        if (c & T_HALT)
            return c & T_ERRS ? UE_FAIL : UE_STALL;
        if (c & T_ACT) {                /* hinter einer kurzen Antwort */
            all -= size[i];
            sl(TD(e, i), 8, 0);
        } else
            all -= c >> 16 & 0x7FFF;
    }
    return (int)all;
}

static int ehci_intr(struct usbdev *d, struct usbep *ep, int on)
{
    struct ehci *e = (struct ehci *)d->hc;
    uint32_t f;
    unsigned i, k, q;

    for (i = 0; i < NINT && e->in[i] != (on ? 0 : ep); i++)
        ;
    if (i == NINT || (on && !(q = queue(e, d, ep, ep->slot, 1))))
        return UE_FAIL;
    if (on) {
        ep->slot = e->iqh[i] = (uint8_t)q;
        sl(e->m, O_ITD + i * 64 + 8, T_ACT);
        f = hal_irq_save();
        e->in[i] = ep;
        arm(e, i);
        hal_irq_restore(f);
        for (k = i; k < 1024; k += NINT)
            e->fl[k] = (e->pq + q * QHSIZE) | 2;
        sched(e, C_PSE, 1);
        return 0;
    }
    f = hal_irq_save();
    e->in[i] = 0;
    hal_irq_restore(f);
    for (k = i; k < 1024; k += NINT)
        e->fl[k] = 1;
    thread_sleep(3);                    /* der Rahmen laeuft noch */
    for (k = 0; k < NINT && !e->in[k]; k++)
        ;
    if (k == NINT)
        sched(e, C_PSE, 0);
    return 0;
}

static void ehci_close(struct usbdev *d)
{
    struct ehci *e = (struct ehci *)d->hc;
    uint8_t *p = QH(e, 0);
    unsigned i;

    sched(e, C_ASE, 0);
    while ((le(p, 0) & ~31UL) != e->pq) {
        uint8_t *q = e->q + ((le(p, 0) & ~31UL) - e->pq);
        if (e->owner[(unsigned)(q - e->q) / QHSIZE] == d)
            sl(p, 0, le(q, 0));
        else
            p = q;
    }
    for (i = 1; i < NQH; i++)
        if (e->owner[i] == d)
            e->owner[i] = 0;
}

static void ehci_idle(struct usbhc *h)
{
    sched((struct ehci *)h, C_ASE, 0);
}

static uint32_t ehci_port(struct usbhc *h, unsigned n, int op)
{
    struct ehci *e = (struct ehci *)h;
    unsigned p = PORT(n), i;
    uint32_t v = le(e->r, p);

    if (op == PO_CLEAR)
        sl(e->r, p, v | P_CHG);
    if (op == PO_RESET && v & 1 && (v & 0xC00) != 0x400) {
        v &= ~(uint32_t)(P_CHG | 4);
        sl(e->r, p, v | P_RESET);
        thread_sleep(50);
        sl(e->r, p, v);
        for (i = 0; i < 20 && le(e->r, p) & P_RESET; i++)
            thread_sleep(1);
        thread_sleep(2);
        v = le(e->r, p);
    }
    if (op == PO_RESET && (v & 5) == 1) {
        sl(e->r, p, (v & ~(uint32_t)P_CHG) | P_OWNER);
        return 0;                       /* der Begleiter uebernimmt */
    }
    v = le(e->r, p);
    if (v & P_OWNER)
        return v & 2 ? UP_CHG : 0;
    return (v & 1 ? UP_CONN : 0) | (v & 4 ? UP_ENABLE : 0) |
           (v & 2 ? UP_CHG : 0) | (v & 0x28 ? UP_MISC : 0) | UP_OF(US_HIGH);
}

static const struct hc_ops ops = {
    .xfer = ehci_xfer, .intr = ehci_intr, .port = ehci_port, .poll = poll,
    .close = ehci_close, .idle = ehci_idle,
};

void ehci_probe(uint32_t loc)
{
    struct ehci *e = kmalloc(sizeof *e);
    uint32_t a = page_alloc(), b = page_alloc(), c = page_alloc(), i, cap, v;
    volatile uint8_t *r;
    uint64_t bar;
    unsigned irq, x;
    int io = 0;

    if (!e || a == NOPAGE || b == NOPAGE || c == NOPAGE)
        goto nein;
    memset(e, 0, sizeof *e);
    bar = pci_bar(loc, 0, &io);
    if (!bar || io)
        goto nein;
    irq = pci_enable(loc);
    r = hal_map_io(bar, 4096);
    if (!r)
        goto nein;
    e->r = r + (le(r, 0) & 0xFF);
    cap = le(r, 8);
    for (x = cap >> 8 & 0xFF, i = 0; x >= 0x40 && i < 8; i++) {
        v = pci_read(loc, x);
        if ((v & 0xFF) == 1) {          /* dem BIOS abnehmen */
            pci_write(loc, x, v | 1UL << 24);
            for (i = 0; i < 100 && pci_read(loc, x) & 1UL << 16; i++)
                thread_sleep(10);
            pci_write(loc, x + 4, 0xE0000000UL);        /* kein SMI mehr */
            break;
        }
        x = v >> 8 & 0xFF;
    }
    sl(e->r, INTR, 0);
    sl(e->r, CMD, le(e->r, CMD) & ~(uint32_t)(C_RUN | C_PSE | C_ASE));
    if (wait_sts(e, S_HALT, S_HALT))
        goto nein;
    sl(e->r, CMD, C_RESET);
    for (i = 0; i < 250 && le(e->r, CMD) & C_RESET; i++)
        thread_sleep(1);
    if (i == 250)
        goto nein;
    e->fl = hal_p2v(a);
    for (i = 0; i < 1024; i++)
        e->fl[i] = 1;
    e->pq = b;
    e->q = hal_p2v(b);
    e->pm = c;
    e->m = hal_p2v(c);
    memset(e->q, 0, PAGE_SIZE);
    memset(e->m, 0, PAGE_SIZE);
    sl(e->q, 0, b | 2);                 /* der Anker zeigt auf sich */
    sl(e->q, 4, 0xA000);                /* H, 480 MBit/s */
    sl(e->q, 8, 1UL << 30);
    sl(e->q, 16, 1);
    sl(e->q, 20, 1);
    sl(e->q, 24, T_HALT);
    sl(e->m, O_STOP, 1);
    sl(e->m, O_STOP + 4, 1);
    if (cap & 1)
        sl(e->r, SEG, 0);
    sl(e->r, PLIST, a);
    sl(e->r, ALIST, b);
    e->cmd = C_ITC | C_RUN;
    sl(e->r, CMD, e->cmd);
    wait_sts(e, S_HALT, 0);
    sl(e->r, CONFIG, 1);                /* alle Anschluesse zu uns */
    thread_sleep(5);
    e->h.ops = &ops;
    e->h.first = 1;
    e->h.root.n = (uint8_t)(le(r, 4) & 15);
    if (le(r, 4) & 0x10)
        for (i = 0; i < e->h.root.n; i++)
            sl(e->r, PORT(i), le(e->r, PORT(i)) | P_POWER);
    dev_use("EHCI");
    usb_add(&e->h, irq);
    sl(e->r, STS, 0x3F);
    sl(e->r, INTR, 0x17);               /* fertig, Fehler, Anschluss */
    return;
nein:
    if (a != NOPAGE)
        page_free(a);
    if (b != NOPAGE)
        page_free(b);
    if (c != NOPAGE)
        page_free(c);
    kfree(e);
}
