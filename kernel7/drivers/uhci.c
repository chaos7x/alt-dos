/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - UHCI, die USB-1.1-Controller von Intel und VIA: Huelle um den
 * Kartenkern drivers/chip/uhci.h */
#include "../../drivers/chip/uhci.h"
#define CHIP    uhci
#define K(f)    uhci_##f
#include "usbhost.h"

static uint32_t port(struct usbhc *h, unsigned n, int op)
{
    struct uhci *c = &HOST(h)->c;
    unsigned i;

    if (op == PO_CLEAR)
        uhci_pclr(c, (uint8_t)n);
    if (op == PO_RESET) {
        uhci_prst(c, (uint8_t)n, 1);
        thread_sleep(50);
        uhci_prst(c, (uint8_t)n, 0);
        thread_sleep(1);
        for (i = 0; i < 10 && !uhci_pen(c, (uint8_t)n); i++)
            thread_sleep(5);
    }
    return upstate(uhci_port(c, (uint8_t)n));
}

static const struct hc_ops ops = {
    .xfer = host_xfer, .intr = host_intr, .port = port, .poll = host_poll,
};

void uhci_probe(uint32_t loc)
{
    struct host *u = kmalloc(sizeof *u);
    uint32_t a = page_alloc(), b = page_alloc(), i;
    struct uhci *c = &u->c;
    unsigned irq;
    int io = 0;

    if (!u || a == NOPAGE || b == NOPAGE)
        goto nein;
    memset(u, 0, sizeof *u);
    c->io = (hwreg_t)pci_bar(loc, 4, &io);
    if (!c->io || !io)
        goto nein;
    pci_write(loc, UHCI_LEGSUP, 0x8F00);        /* kein SMI mehr fuer das BIOS */
    irq = pci_enable(loc);
    c->pfl = a;
    c->fl = hal_p2v(a);
    c->pm = b;
    c->m = hal_p2v(b);
    uhci_stop(c);
    for (i = 0; i < 20 && !uhci_off(c); i++)
        thread_sleep(1);
    uhci_bus(c, 1);
    thread_sleep(12);
    uhci_bus(c, 0);
    thread_sleep(10);
    uhci_reset(c);
    for (i = 0; i < 20 && !uhci_ready(c); i++)
        thread_sleep(1);
    if (i == 20)
        goto nein;
    uhci_start(c);
    u->h.ops = &ops;
    u->h.root.n = c->nport;
    dev_use("UHCI");
    usb_add(&u->h, irq);
    pci_write(loc, UHCI_LEGSUP, 0x2000);        /* INTx an die Leitung */
    uhci_ints(c, 1);
    return;
nein:
    if (a != NOPAGE)
        page_free(a);
    if (b != NOPAGE)
        page_free(b);
    kfree(u);
}
