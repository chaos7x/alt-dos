/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - WD8003, WD8013 (SMC Elite, ISA): Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/wd8003.h) */
#include "../../drivers/chip/wd8003.h"

#define CARD        struct ne
#define X(f)        ne_##f
#define NC_FIFO
#include "netcard.h"

static int up(struct card *k) { (void)k; return 0; }
static void ring(struct card *k) { ne_ring(&k->c); }
static void hush(struct card *k) { ne_stop(&k->c); }

int wd_isa(void)
{
    static const uint16_t ports[] = { 0x280, 0x300, 0x240, 0x260, 0x2A0, 0x2C0, 0x340, 0x380 };
    struct card *k = card_new();
    unsigned i, line;

    if (!k)
        return 0;
    for (i = 0; i < 8; i++)
        if (wd_probe(&k->c, ports[i]))
            break;
    if (i == 8) {
        kfree(k);
        return 0;
    }
    wd_reset(&k->c);
    thread_sleep(10);
    wd_map(&k->c);
    k->c.shm = (uint8_t *)hal_map_io(k->c.mphys, k->c.msize);
    if (!k->c.shm || !wd_empty(&k->c)) {
        kprintf("WD8003: Speicher bei %xh belegt\n", (unsigned)k->c.mphys);
        return 0;
    }
    wd_on(&k->c);
    ne_stop(&k->c);
    if (!wd_test(&k->c) || fifo_buf(k)) {
        wd_off(&k->c);
        kprintf("WD8003: Speicher der Karte antwortet nicht\n");
        return 0;
    }
    line = find_irq(k, ring, hush);
    memcpy(k->n.mac, k->c.mac, 6);
    memset(k->c.mar, 0xFF, 8);
    k->c.poll = !line;
    k->n.io = ports[i];
    k->n.win = k->c.w16 ? 8 * 1460UL : 3 * 1460UL;
    dev_isa(NKDC_NET, "WD8003", k->c.w16 ? "WD8013" : "WD8003", ports[i], 32, line, 0xFF);
    return !card_add(k, k->c.w16 ? "WD8013" : "WD8003", 0, line);
}
