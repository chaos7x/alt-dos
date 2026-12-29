/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - 3Com EtherLink II (3C503, ISA): Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/el2.h) */
#include "../../drivers/chip/el2.h"

#define CARD        struct ne
#define X(f)        ne_##f
#define NC_FIFO
#include "netcard.h"

static int up(struct card *k) { (void)k; return 0; }
static void ring(struct card *k)
{
    ne_ring(&k->c);
    el2_gate(&k->c, 1);
}
static void hush(struct card *k)
{
    ne_stop(&k->c);
    el2_gate(&k->c, 0);
}

int el2_isa(void)
{
    static const uint8_t irqs[] = { 3, 4, 5, 9 };
    struct card *k = card_new();
    unsigned i, line = 0;

    if (!k)
        return 0;
    for (i = 0; i < 8; i++)
        if (el2_look(&k->c, el2_ports[i])) {
            el2_reset(&k->c, 0);
            thread_sleep(10);
            if (el2_mac(&k->c))
                break;
        }
    if (i == 8 || !k->c.mphys) {        /* Speicher per Steckbruecke aus */
        kfree(k);
        return 0;
    }
    k->c.shm = (uint8_t *)hal_map_io(k->c.mphys, k->c.msize);
    if (!k->c.shm)
        return 0;
    el2_on(&k->c);
    ne_stop(&k->c);
    if (!el2_test(&k->c) || fifo_buf(k)) {
        kprintf("3C503: Speicher der Karte antwortet nicht\n");
        return 0;
    }
    for (i = 0; i < 4 && !line; i++) {  /* die Leitung waehlt der Treiber */
        el2_irqsel(&k->c, irqs[i]);
        line = find_irq(k, ring, hush);
    }
    if (line)
        el2_irqsel(&k->c, (uint8_t)line);
    memcpy(k->n.mac, k->c.mac, 6);
    memset(k->c.mar, 0xFF, 8);
    k->c.poll = !line;
    k->n.io = (uint16_t)k->c.io;
    k->n.win = 3 * 1460UL;
    el2_gate(&k->c, line != 0);
    dev_isa(NKDC_NET, "3C503", "3C503", k->c.io, 16, line, 0xFF);
    return !card_add(k, "3C503", 0, line);
}
