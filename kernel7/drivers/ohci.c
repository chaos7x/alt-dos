/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - OHCI, die USB-1.1-Controller von Compaq, OPTi, ALi, SiS, NEC:
 * Huelle um den Kartenkern drivers/chip/ohci.h */
#include "../../drivers/chip/ohci.h"
#define CHIP    ohci
#define K(f)    ohci_##f
#include "usbhost.h"

static uint32_t port(struct usbhc *h, unsigned n, int op)
{
    struct ohci *c = &HOST(h)->c;
    unsigned i, k;

    if (op == PO_CLEAR)
        ohci_pclr(c, (uint8_t)n);
    for (k = 0; op == PO_RESET && k < 5; k++) {         /* je 10 ms */
        ohci_prst(c, (uint8_t)n);
        for (i = 0; i < 50 && ohci_port(c, (uint8_t)n) & UXP_RESET; i++)
            thread_sleep(2);
    }
    if (op == PO_GET && !n)
        ohci_ints(c, 1, 1);
    return upstate(ohci_port(c, (uint8_t)n));
}

static const struct hc_ops ops = {
    .xfer = host_xfer, .intr = host_intr, .port = port, .poll = host_poll,
};

void ohci_probe(uint32_t loc)
{
    struct host *u = kmalloc(sizeof *u);
    uint32_t pg = page_alloc(), i;
    struct ohci *c = &u->c;
    uint64_t bar;
    unsigned irq;
    int io = 0;

    if (!u || pg == NOPAGE)
        goto nein;
    memset(u, 0, sizeof *u);
    bar = pci_bar(loc, 0, &io);
    if (!bar || io)
        goto nein;
    irq = pci_enable(loc);
    c->r = hal_map_io(bar, 4096);
    if (!c->r || !ohci_there(c))
        goto nein;
    c->pm = pg;
    c->m = hal_p2v(pg);
    if (ohci_take(c))                   /* das BIOS bedient ihn im SMM */
        for (i = 0; i < 100 && !ohci_ours(c); i++)
            thread_sleep(10);
    ohci_stop(c);
    thread_sleep(50);
    ohci_reset(c);
    for (i = 0; i < 100000 && !ohci_ready(c); i++)
        ;
    if (i == 100000)
        goto nein;
    thread_sleep(ohci_start(c));
    u->h.ops = &ops;
    u->h.root.n = c->nport;
    dev_use("OHCI");
    usb_add(&u->h, irq);
    ohci_ints(c, 1, 1);
    return;
nein:
    if (pg != NOPAGE)
        page_free(pg);
    kfree(u);
}
