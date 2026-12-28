/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - OHCI, die USB-1.1-Controller von Compaq, OPTi, ALi, SiS, NEC
 *
 * Nach OpenHCI 1.0a, Erfahrungen aus OHCI.SYS der 6.x. Alles in einer Seite.
 * Auftraege erkennt der Treiber am Kopf des Endpunkts (ED) als fertig, die
 * Liste der erledigten Eintraege (TD) sieht er nicht an. */
#include "usb.h"
#include "pci.h"

#define CONTROL 0x04
#define CMDSTS  0x08
#define ISTAT   0x0C
#define IEN     0x10
#define IDIS    0x14
#define HCCA    0x18
#define CHEAD   0x20
#define CCUR    0x24
#define BHEAD   0x28
#define BCUR    0x2C
#define FMINT   0x34
#define PSTART  0x40
#define RHA     0x48
#define RHS     0x50
#define PORT(n) (0x54 + (n) * 4)

#define I_WDH   2
#define I_RHSC  0x40
#define I_MIE   0x80000000UL

#define E_SKIP  0x4000UL
#define T_R     0x00040000UL            /* kuerzer ist kein Fehler */
#define T_OUT   0x00080000UL
#define T_IN    0x00100000UL
#define T_QUIET 0x00E00000UL            /* kein Interrupt */
#define T_DATA0 0x02000000UL
#define T_DATA1 0x03000000UL
#define T_NEW   0xF0000000UL

/* die Seite; vorn die HCCA */
#define NINT    8
#define O_CED   0x100
#define O_BED   0x110
#define O_IED   0x120
#define O_ITD   0x1A0                   /* je Dauerauftrag zwei */
#define O_SETUP 0x2A0
#define O_TD    0x2B0
#define NTD     64

struct ohci {
    struct usbhc h;                     /* muss vorn stehen */
    volatile uint8_t *r;
    uint8_t *m;
    uint32_t pm;
    struct usbep *in[NINT];
    uint8_t which[NINT];                /* der wartende der beiden TDs */
    uint8_t *ed;                        /* laufender Auftrag */
};

static uint32_t edword(const struct usbdev *d, const struct usbep *e)
{
    return d->addr | (e ? (uint32_t)(e->addr & 15) << 7 : 0) |
           (d->speed == US_LOW ? 0x2000UL : 0) |
           (uint32_t)(e ? e->mps : d->mps0) << 16;
}

/* Was von einem TD offen blieb */
static uint32_t rest(const uint8_t *t)
{
    uint32_t p = le(t, 4), e = le(t, 12);
    if (!p)
        return 0;
    return (p ^ e) & ~0xFFFUL ? 0x1000 - (p & 0xFFF) + (e & 0xFFF) + 1
                              : e - p + 1;
}

static void arm(struct ohci *o, unsigned i)
{
    struct usbep *e = o->in[i];
    uint8_t *ed = o->m + O_IED + i * 16;
    uint32_t t = o->pm + O_ITD + i * 32, k = o->which[i] * 16U;
    uint8_t *v = o->m + O_ITD + i * 32 + k;
    sl(v, 0, T_NEW | T_IN | T_R);
    sl(v, 4, hal_v2p(e->buf));
    sl(v, 8, t + (k ^ 16));
    sl(v, 12, hal_v2p(e->buf) + e->len - 1);
    sl(ed, 4, t + (k ^ 16));            /* ab jetzt gilt er */
    if (le(ed, 8) & 1)                  /* nach einem Fehler */
        sl(ed, 8, (t + k) | (le(ed, 8) & 2));
}

static int poll(struct usbhc *h)
{
    struct ohci *o = (struct ohci *)h;
    uint32_t s = le(o->r, ISTAT) & le(o->r, IEN);
    unsigned i;
    if (!(s & ~I_MIE))
        return 0;
    if (s & I_RHSC) {                   /* bis wieder jemand nachsieht */
        sl(o->r, IDIS, I_RHSC);
        usb_wake();
    }
    for (i = 0; i < NINT; i++) {
        struct usbep *e = o->in[i];
        uint8_t *ed = o->m + O_IED + i * 16, *t;
        uint32_t cc;
        if (!e || e->dead)
            continue;
        t = o->m + O_ITD + i * 32 + o->which[i] * 16;
        if (!(le(ed, 8) & 1) && (le(ed, 8) & ~15UL) != le(ed, 4))
            continue;
        cc = le(t, 0) >> 28;
        o->which[i] ^= 1;
        if (cc == 4) {
            usb_halted(e);
            continue;
        }
        if (!cc)
            usb_report(e, e->len - (int)rest(t));
        arm(o, i);
    }
    sl(o->r, ISTAT, s);
    return 1;
}

static int done(void *arg)
{
    const uint8_t *ed = ((struct ohci *)arg)->ed;
    uint32_t h = le(ed, 8);
    return h & 1 || (h & ~15UL) == le(ed, 4);
}

static int ohci_xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct ohci *o = (struct ohci *)d->hc;
    uint8_t *ed = o->m + (ep ? O_BED : O_CED), *t = o->m + O_TD;
    uint32_t pt = o->pm + O_TD, dir, off, k, len = 0, cc = 0;
    unsigned n = 0, i;
    int r;

#define PUT(w, a, l) do { \
        sl(t, n * 16, T_NEW | (w)); \
        sl(t, n * 16 + 4, (l) ? (a) : 0); \
        sl(t, n * 16 + 8, pt + (n + 1) * 16); \
        sl(t, n * 16 + 12, (l) ? (a) + (l) - 1 : 0); \
        n++; \
    } while (0)
    dir = (ep ? ep->addr : setup[0]) & 0x80 ? T_IN : T_OUT;
    if (!ep) {
        memcpy(o->m + O_SETUP, setup, 8);
        PUT(T_QUIET | T_DATA0, o->pm + O_SETUP, 8);
    }
    for (i = 0; i < ns; i++)
        for (off = 0; off < s[i].len; off += k) {
            k = 0x2000 - ((s[i].phys + off) & 0xFFF);   /* zwei Seiten */
            if (k > s[i].len - off)
                k = s[i].len - off;
            else
                k -= k % (ep ? ep->mps : d->mps0);
            if (n > NTD - 3)
                return UE_FAIL;
            PUT(T_QUIET | dir | (ep ? 0 : T_DATA1 | T_R), s[i].phys + off, k);
            len += k;
        }
    if (!ep)
        PUT((ns && dir == T_IN ? T_OUT : T_IN) | T_DATA1, 0, 0);
    sl(t, (n - 1) * 16, le(t, (n - 1) * 16) & ~T_QUIET);
    o->ed = ed;
    sl(ed, 0, E_SKIP);
    sl(ed, 8, pt | (ep && ep->toggle ? 2 : 0));
    sl(ed, 4, pt + n * 16);
    sl(ed, 0, edword(d, ep));
    sl(o->r, CMDSTS, ep ? 4 : 2);
    r = usb_wait(&o->h, done, o, ms);
    sl(ed, 0, E_SKIP);
    if (r)
        thread_sleep(3);
    if (ep)
        ep->toggle = le(ed, 8) >> 1 & 1;
    if (r)
        return UE_FAIL;
    for (i = 0; i < n; i++) {
        cc = le(t, i * 16) >> 28;
        if (!ep && (!i || i == n - 1)) {        /* Setup und Quittung */
            if (cc)
                break;
            continue;
        }
        if (cc && cc != 9) {
            if (cc < 14)
                break;
            /* nie drangekommen: hinter einer kurzen Antwort */
            len -= le(t, i * 16 + 12) - le(t, i * 16 + 4) + 1;
            cc = 0;
            continue;
        }
        len -= rest(t + i * 16);
        cc = 0;
    }
#undef PUT
    return cc ? cc == 4 ? UE_STALL : UE_FAIL : (int)len;
}

static int ohci_intr(struct usbdev *d, struct usbep *ep, int on)
{
    struct ohci *o = (struct ohci *)d->hc;
    uint8_t *ed;
    uint32_t f, t;
    unsigned i;

    for (i = 0; i < NINT && o->in[i] != (on ? 0 : ep); i++)
        ;
    if (i == NINT)
        return UE_FAIL;
    ed = o->m + O_IED + i * 16;
    f = hal_irq_save();
    sl(ed, 0, E_SKIP);
    o->in[i] = on ? ep : 0;
    if (on) {
        t = o->pm + O_ITD + i * 32;
        o->which[i] = 0;
        sl(ed, 4, t);
        sl(ed, 8, t | (ep->toggle ? 2 : 0));
        arm(o, i);
        sl(ed, 0, edword(d, ep));
    }
    hal_irq_restore(f);
    if (!on) {
        thread_sleep(2);
        ep->toggle = le(ed, 8) >> 1 & 1;
    }
    return 0;
}

static uint32_t ohci_port(struct usbhc *h, unsigned n, int op)
{
    struct ohci *o = (struct ohci *)h;
    unsigned p = PORT(n), i, k;
    uint32_t v;

    if (op == PO_CLEAR)
        sl(o->r, p, 0x1F0000);
    for (k = 0; op == PO_RESET && k < 4; k++) {     /* je 10 ms */
        sl(o->r, p, 0x10);
        for (i = 0; i < 50 && !(le(o->r, p) & 0x100000); i++)
            thread_sleep(2);
        sl(o->r, p, 0x100000);
    }
    if (op == PO_GET && !n)
        sl(o->r, IEN, I_RHSC);
    v = le(o->r, p);
    return (v & 1 ? UP_CONN : 0) | (v & 2 ? UP_ENABLE : 0) |
           (v & 0x10000 ? UP_CHG : 0) | (v & 0x1E0000 ? UP_MISC : 0) |
           UP_OF(v & 0x200 ? US_LOW : US_FULL);
}

static const struct hc_ops ops = {
    .xfer = ohci_xfer, .intr = ohci_intr, .port = ohci_port, .poll = poll,
};

void ohci_probe(uint32_t loc)
{
    struct ohci *o = kmalloc(sizeof *o);
    uint32_t pg = page_alloc(), i, fi;
    uint64_t bar;
    unsigned irq, n;
    int io = 0;

    if (!o || pg == NOPAGE)
        goto nein;
    memset(o, 0, sizeof *o);
    bar = pci_bar(loc, 0, &io);
    if (!bar || io)
        goto nein;
    irq = pci_enable(loc);
    o->r = hal_map_io(bar, 4096);
    if (!o->r || (le(o->r, 0) & 0xFF) != 0x10)
        goto nein;
    if (le(o->r, CONTROL) & 0x100) {    /* das BIOS bedient ihn im SMM */
        sl(o->r, IEN, 0x40000000UL);    /* Besitzwechsel melden */
        sl(o->r, CMDSTS, 8);
        for (i = 0; i < 100 && le(o->r, CONTROL) & 0x100; i++)
            thread_sleep(10);
    }
    sl(o->r, IDIS, 0xFFFFFFFFUL);
    fi = le(o->r, FMINT) & 0x3FFF;
    if (fi < 0x2E00 || fi > 0x2FFF)
        fi = 0x2EDF;
    sl(o->r, CONTROL, 0);               /* Reset auf der Leitung */
    thread_sleep(50);
    sl(o->r, CMDSTS, 1);
    for (i = 0; i < 100000 && le(o->r, CMDSTS) & 1; i++)
        ;
    if (i == 100000)
        goto nein;
    o->pm = pg;
    o->m = hal_p2v(pg);
    memset(o->m, 0, PAGE_SIZE);
    sl(o->m, O_CED, E_SKIP);
    sl(o->m, O_BED, E_SKIP);
    for (i = 0; i < NINT; i++)
        sl(o->m, O_IED + i * 16, E_SKIP);
    for (i = 0; i < 32; i++)
        sl(o->m, i * 4, pg + O_IED + (i % NINT) * 16);
    sl(o->r, HCCA, pg);
    sl(o->r, CHEAD, pg + O_CED);
    sl(o->r, CCUR, 0);
    sl(o->r, BHEAD, pg + O_BED);
    sl(o->r, BCUR, 0);
    sl(o->r, CONTROL, 0xB7);            /* laeuft, alle Listen, 4:1 */
    sl(o->r, FMINT, (~le(o->r, FMINT) & 0x80000000UL) |
                    ((fi - 210) * 6 / 7) << 16 | fi);
    sl(o->r, PSTART, fi * 9 / 10);
    sl(o->r, ISTAT, 0x7FFFFFFFUL);
    i = le(o->r, RHA);
    n = i & 15;
    sl(o->r, RHS, 0x10000);             /* Strom an alle */
    for (fi = 0; fi < n; fi++)
        sl(o->r, PORT(fi), 0x100);
    thread_sleep((i >> 24) * 2);
    o->h.ops = &ops;
    o->h.root.n = (uint8_t)n;
    dev_use("OHCI");
    usb_add(&o->h, irq);
    sl(o->r, IEN, I_MIE | I_WDH | I_RHSC);
    return;
nein:
    if (pg != NOPAGE)
        page_free(pg);
    kfree(o);
}
