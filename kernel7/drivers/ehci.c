/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - EHCI, USB 2.0: Huelle um den Kartenkern drivers/chip/ehci.h */
#include "../../drivers/chip/ehci.h"
#define CHIP    ehci
#define K(f)    ehci_##f
#include "usbhost.h"

static uint32_t port(struct usbhc *h, unsigned n, int op)
{
    struct ehci *c = &HOST(h)->c;
    uint16_t v = ehci_port(c, (uint8_t)n);
    unsigned i;

    if (op == PO_CLEAR)
        ehci_pclr(c, (uint8_t)n);
    if (op == PO_RESET && v & UXP_CONN) {
        if (!(v & UXP_LOW)) {
            ehci_prst(c, (uint8_t)n, 1);
            thread_sleep(50);
            ehci_prst(c, (uint8_t)n, 0);
            for (i = 0; i < 20 && ehci_port(c, (uint8_t)n) & UXP_RESET; i++)
                thread_sleep(1);
            thread_sleep(2);
        }
        if (ehci_pgive(c, (uint8_t)n))
            return 0;                   /* der Begleiter uebernimmt */
    }
    v = ehci_port(c, (uint8_t)n);
    if (v & UXP_OTHER)
        return v & UXP_CHG;
    return upstate(v | UXP_HIGH);
}

static void idle(struct usbhc *h)
{
    ehci_idle(&HOST(h)->c);
}

static const struct hc_ops ops = {
    .xfer = host_xfer, .intr = host_intr, .port = port, .poll = host_poll,
    .idle = idle,
};

/* dem BIOS abnehmen */
static void take(uint32_t loc, unsigned x)
{
    unsigned i, k;
    uint32_t v;
    for (i = 0; x >= 0x40 && i < 8; i++, x = v >> 8 & 0xFF) {
        v = pci_read(loc, x);
        if ((v & 0xFF) != 1)
            continue;
        pci_write(loc, x, v | 1UL << 24);
        for (k = 0; k < 100 && pci_read(loc, x) & 1UL << 16; k++)
            thread_sleep(10);
        pci_write(loc, x + 4, 0xE0000000UL);    /* kein SMI mehr */
        return;
    }
}

void ehci_probe(uint32_t loc)
{
    struct host *u = kmalloc(sizeof *u);
    uint32_t pg[3], i;
    struct ehci *c = &u->c;
    uint64_t bar;
    unsigned irq;
    int io = 0;

    for (i = 0; i < 3; i++)
        pg[i] = page_alloc();
    if (!u || pg[0] == NOPAGE || pg[1] == NOPAGE || pg[2] == NOPAGE)
        goto nein;
    memset(u, 0, sizeof *u);
    bar = pci_bar(loc, 0, &io);
    if (!bar || io)
        goto nein;
    irq = pci_enable(loc);
    c->r = hal_map_io(bar, 4096);
    if (!c->r)
        goto nein;
    c->pfl = pg[0];
    c->fl = hal_p2v(pg[0]);
    c->pq = pg[1];
    c->q = hal_p2v(pg[1]);
    c->pm = pg[2];
    c->m = hal_p2v(pg[2]);
    ehci_init(c);
    take(loc, EHCI_EECP(c));
    ehci_stop(c);
    for (i = 0; i < 20 && !ehci_off(c); i++)
        thread_sleep(1);
    ehci_reset(c);
    for (i = 0; i < 250 && !ehci_ready(c); i++)
        thread_sleep(1);
    if (i == 250)
        goto nein;
    ehci_start(c);
    for (i = 0; i < 20 && ehci_off(c); i++)
        thread_sleep(1);
    ehci_own(c);
    thread_sleep(c->pwr ? 20 : 5);
    u->h.ops = &ops;
    u->h.first = 1;
    u->h.root.n = c->nport;
    dev_use("EHCI");
    usb_add(&u->h, irq);
    ehci_ints(c, 1, 1);
    return;
nein:
    for (i = 0; i < 3; i++)
        if (pg[i] != NOPAGE)
            page_free(pg[i]);
    kfree(u);
}
