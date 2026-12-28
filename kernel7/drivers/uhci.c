/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - UHCI, die USB-1.1-Controller von Intel und VIA
 *
 * Nach dem UHCI Design Guide 1.1, Erfahrungen aus UHCI.SYS der 6.x. Eine Seite
 * Rahmenliste (1 ms je Eintrag), eine mit allem anderen: acht Ketten fuer
 * Dauerauftraege, jede in jedem achten Rahmen, dahinter die eine fuer
 * Steuer- und Massenauftraege. Je Paket ein Eintrag (TD), 14 KB am Stueck. */
#include "usb.h"
#include "pci.h"
#include "hal_io.h"

#define CMD     0
#define STS     2
#define INTR    4
#define FRNUM   6
#define FRBASE  8
#define SOFMOD  12
#define PORT(n) (16 + (n) * 2)

#define T_ACT   0x00800000UL
#define T_STALL 0x00400000UL
#define T_ERR   0x00760000UL
#define T_IOC   0x01000000UL
#define T_LS    0x04000000UL
#define T_CERR  0x18000000UL
#define T_SPD   0x20000000UL
#define IN      0x69
#define OUT     0xE1
#define SETUP   0x2D

/* zweite Seite */
#define NINT    8
#define O_QH    0x000                   /* Steuer- und Massenauftraege */
#define O_IQH   0x010
#define O_ITD   0x090
#define O_SETUP 0x110
#define O_TD    0x120
#define NTD     228
#define MAXPORT 8

struct uhci {
    struct usbhc h;                     /* muss vorn stehen */
    uint16_t io;
    uint8_t *m;
    uint32_t pm;
    struct usbep *in[NINT];
    struct usbdev *idev[NINT];
    unsigned at, n;                     /* laufender Auftrag: TDs */
    uint8_t ctl;
};
#define TD(u, i)    ((u)->m + O_TD + (i) * 16)

static uint32_t token(const struct usbdev *d, unsigned pid, unsigned ep,
                      unsigned tog, uint32_t len)
{
    return ((len - 1) & 0x7FF) << 21 | (uint32_t)tog << 19 |
           (uint32_t)(ep & 15) << 15 | (uint32_t)d->addr << 8 | pid;
}

static uint32_t actual(uint32_t ctl) { return (ctl + 1) & 0x7FF; }
static uint32_t wanted(uint32_t tok) { return ((tok >> 21) + 1) & 0x7FF; }

static void arm(struct uhci *u, unsigned i)     /* Dauerauftrag i */
{
    struct usbep *e = u->in[i];
    uint8_t *t = u->m + O_ITD + i * 16;
    sl(t, 0, 1);
    sl(t, 8, token(u->idev[i], IN, e->addr, e->toggle, e->len));
    sl(t, 12, hal_v2p(e->buf));
    sl(t, 4, T_ACT | T_CERR | T_IOC | (u->idev[i]->speed == US_LOW ? T_LS : 0));
    sl(u->m, O_IQH + i * 16 + 4, u->pm + O_ITD + i * 16);
}

static int poll(struct usbhc *h)
{
    struct uhci *u = (struct uhci *)h;
    uint16_t s = inw(u->io + STS) & 0x3F;
    unsigned i;
    if (!(s & 0x1F))
        return 0;
    outw(u->io + STS, s);
    for (i = 0; i < NINT; i++) {
        struct usbep *e = u->in[i];
        uint32_t c = le(u->m + O_ITD + i * 16, 4);
        if (!e || c & T_ACT || e->dead)
            continue;
        if (c & T_STALL) {
            usb_halted(e);
            continue;
        }
        if (!(c & T_ERR)) {
            e->toggle ^= 1;
            usb_report(e, (int)actual(c));
        }
        arm(u, i);
    }
    return 1;
}

static int done(void *arg)
{
    struct uhci *u = arg;
    while (u->at < u->n) {
        uint8_t *t = TD(u, u->at);
        uint32_t c = le(t, 4);
        if (c & T_ACT)
            return 0;
        if (c & T_ERR)
            return 1;
        if (actual(c) < wanted(le(t, 8))) {     /* kurz: dahinter kommt nichts */
            if (!u->ctl || u->at + 1 >= u->n)
                return 1;
            u->at = u->n - 1;           /* nur noch die Quittung */
            sl(u->m, O_QH + 4, u->pm + O_TD + u->at * 16);
            continue;
        }
        u->at++;
    }
    return 1;
}

/* TDs 0 bis n - 1 abarbeiten: Bytes ohne Setup oder UE_* */
static int go(struct uhci *u, unsigned n, uint32_t ms, uint8_t *tog)
{
    uint32_t c, len = 0;
    unsigned i;
    int r;

    sl(TD(u, n - 1), 0, 1);
    sl(TD(u, n - 1), 4, le(TD(u, n - 1), 4) | T_IOC);
    u->at = 0;
    u->n = n;
    sl(u->m, O_QH + 4, u->pm + O_TD);
    r = usb_wait(&u->h, done, u, ms);
    sl(u->m, O_QH + 4, 1);
    if (r) {
        thread_sleep(3);                /* der Rahmen laeuft noch */
        return UE_FAIL;
    }
    for (i = u->ctl; i < n; i++) {
        c = le(TD(u, i), 4);
        if (c & T_ACT) {                /* bei kurzer Antwort uebersprungen */
            if (u->ctl)
                continue;
            break;
        }
        if (c & T_ERR)
            return c & T_STALL ? UE_STALL : UE_FAIL;
        len += actual(c);
        *tog = !(le(TD(u, i), 8) >> 19 & 1);
    }
    return u->ctl && le(TD(u, 0), 4) & T_ERR ? UE_FAIL : (int)len;
}

static int uhci_xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct uhci *u = (struct uhci *)d->hc;
    uint32_t ls = T_ACT | T_CERR | (d->speed == US_LOW ? T_LS : 0), off = 0, k;
    unsigned n = 0, pid, mps = ep ? ep->mps : d->mps0, i = 0;
    uint8_t tog = ep ? ep->toggle : 1;
    int r = 0, all = 0;

#define PUT(p, t, a, l, x) do { \
        sl(TD(u, n), 0, (u->pm + O_TD + (n + 1) * 16) | 4); \
        sl(TD(u, n), 4, ls | (x)); \
        sl(TD(u, n), 8, token(d, p, ep ? ep->addr : 0, t, l)); \
        sl(TD(u, n), 12, a); \
        n++; \
    } while (0)
    u->ctl = !ep;
    pid = (ep ? ep->addr : setup[0]) & 0x80 ? IN : OUT;
    if (!ep) {
        memcpy(u->m + O_SETUP, setup, 8);
        PUT(SETUP, 0, u->pm + O_SETUP, 8, 0);
    }
    do {
        while (i < ns && n < NTD - 1) {
            k = s[i].len - off;
            if (k > mps)
                k = mps;
            PUT(pid, tog, s[i].phys + off, k, pid == IN ? T_SPD : 0);
            tog ^= 1;
            off += k;
            if (off == s[i].len) {
                off = 0;
                i++;
            }
        }
        k = n;
        if (!ep)
            PUT(ns && pid == IN ? OUT : IN, 1, 0, 0, 0);
        r = go(u, n, ms, &tog);
        if (ep)
            ep->toggle = tog;
        if (r < 0)
            return r;
        all += r;
        n = 0;
    } while (ep && i < ns && (uint32_t)r == k * mps);
#undef PUT
    return all;
}

static int uhci_intr(struct usbdev *d, struct usbep *ep, int on)
{
    struct uhci *u = (struct uhci *)d->hc;
    uint32_t f;
    unsigned i;

    for (i = 0; i < NINT && u->in[i] != (on ? 0 : ep); i++)
        ;
    if (i == NINT)
        return UE_FAIL;
    f = hal_irq_save();
    u->idev[i] = d;
    u->in[i] = on ? ep : 0;
    if (on)
        arm(u, i);
    else
        sl(u->m, O_IQH + i * 16 + 4, 1);
    hal_irq_restore(f);
    if (!on)
        thread_sleep(2);                /* der Rahmen laeuft noch */
    return 0;
}

static uint32_t uhci_port(struct usbhc *h, unsigned n, int op)
{
    uint16_t p = (uint16_t)(((struct uhci *)h)->io + PORT(n)), v;
    unsigned i;

    if (op == PO_CLEAR)
        outw(p, (uint16_t)((inw(p) & 0x1244) | 0x0A));
    if (op == PO_RESET) {
        outw(p, 0x0200);
        thread_sleep(50);
        outw(p, 0);
        thread_sleep(1);
        for (i = 0; i < 10; i++) {
            v = inw(p);
            if (!(v & 1) || (v & 0x0E) == 4)
                break;
            outw(p, 0x0E);              /* einschalten, Merker loeschen */
            thread_sleep(5);
        }
    }
    v = inw(p);
    return (v & 1 ? UP_CONN : 0) | (v & 4 ? UP_ENABLE : 0) |
           (v & 2 ? UP_CHG : 0) | UP_OF(v & 0x100 ? US_LOW : US_FULL);
}

static const struct hc_ops ops = {
    .xfer = uhci_xfer, .intr = uhci_intr, .port = uhci_port, .poll = poll,
};

void uhci_probe(uint32_t loc)
{
    struct uhci *u = kmalloc(sizeof *u);
    uint32_t a = page_alloc(), b = page_alloc(), i, *fl;
    unsigned irq;
    int io = 0;

    if (!u || a == NOPAGE || b == NOPAGE)
        goto nein;
    memset(u, 0, sizeof *u);
    u->io = (uint16_t)pci_bar(loc, 4, &io);
    if (!u->io || !io)
        goto nein;
    pci_write(loc, 0xC0, 0x8F00);       /* kein SMI mehr fuer das BIOS */
    irq = pci_enable(loc);
    outw(u->io + INTR, 0);
    outw(u->io + CMD, 4);               /* GRESET: alle Anschluesse */
    thread_sleep(12);
    outw(u->io + CMD, 2);               /* HCRESET */
    for (i = 0; i < 20 && inw(u->io + CMD) & 2; i++)
        thread_sleep(1);
    if (i == 20)
        goto nein;
    u->pm = b;
    u->m = hal_p2v(b);
    memset(u->m, 0, PAGE_SIZE);
    sl(u->m, O_QH, 1);
    sl(u->m, O_QH + 4, 1);
    for (i = 0; i < NINT; i++) {
        sl(u->m, O_IQH + i * 16, (b + O_QH) | 2);
        sl(u->m, O_IQH + i * 16 + 4, 1);
    }
    fl = hal_p2v(a);
    for (i = 0; i < 1024; i++)
        fl[i] = (b + O_IQH + (i % NINT) * 16) | 2;
    outw(u->io + FRNUM, 0);
    outl(u->io + FRBASE, a);
    outb(u->io + SOFMOD, 64);
    outw(u->io + STS, 0x3F);
    outw(u->io + CMD, 0xC1);            /* RS, CF, Pakete bis 64 Byte */
    for (i = 0; i < MAXPORT; i++) {
        uint16_t v = inw((uint16_t)(u->io + PORT(i)));
        if (!(v & 0x80) || v == 0xFFFF)
            break;
    }
    u->h.ops = &ops;
    u->h.root.n = (uint8_t)i;
    dev_use("UHCI");
    usb_add(&u->h, irq);
    pci_write(loc, 0xC0, 0x2000);       /* INTx an die Leitung */
    outw(u->io + INTR, 0x0D);           /* fertig, kurz, Fehler */
    return;
nein:
    if (a != NOPAGE)
        page_free(a);
    if (b != NOPAGE)
        page_free(b);
    kfree(u);
}
