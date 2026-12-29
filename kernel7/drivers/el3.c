/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - 3Com EtherLink III ISA (3C509, 3C509B): Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/el3.h) */
#include "../../drivers/chip/el3.h"

#define CARD        struct el3
#define X(f)        el3_##f
#define NC_FIFO
#define NC_TXFREE(c) el3_txfree(c, ETH_MAX)
#include "netcard.h"

static int up(struct card *k) { (void)k; return 0; }
static void ring(struct card *k) { el3_ring(&k->c); }
static void hush(struct card *k) { el3_ringoff(&k->c); }

static int empty(unsigned io)           /* 16 Ports, alle FFh? */
{
    unsigned i;
    for (i = 0; i < 16; i++)
        if (inb((uint16_t)(io + i)) != 0xFF)
            return 0;
    return 1;
}

static int find(struct card *k)
{
    unsigned id;
    for (id = 0x110; id < 0x200; id += 0x10)    /* einer, an dem nichts antwortet */
        if (inb((uint16_t)id) == 0xFF) {
            k->c.idport = id;
            if (el3_find(&k->c))
                return 1;
        }
    return 0;
}

int el3_isa(void)
{
    struct card *k = card_new();
    unsigned line;
    int ok;

    if (!k)
        return 0;
    ok = find(k);
    if (!ok) {                          /* ein PnP-BIOS laesst die 3C509B im Schlaf: */
        outb(0x279, 0x02);              /* alle PnP-Karten warten wieder auf den Schluessel, */
        outb(0xA79, 0x02);              /* eingestellt bleiben sie */
        ok = find(k);
    }
    k->c.io = k->c.eio;
    if (!ok || k->c.io > 0x3E0 ||       /* 3F0h: EISA-Betrieb */
        (!empty(k->c.io) && inw((uint16_t)(k->c.io + EL3_W0MFG)) != EL3_ID) ||
        !el3_on(&k->c) || fifo_buf(k)) {
        kfree(k);
        return 0;
    }
    line = find_irq(k, ring, hush);
    if (!line)
        line = k->c.irq;                /* so sagt es das EEPROM */
    memcpy(k->n.mac, k->c.mac, 6);
    k->c.multi = 1;                     /* IPv6 */
    k->c.poll = !line;
    k->n.io = (uint16_t)k->c.io;
    k->n.win = 2 * 1460UL;              /* 2 bis 5 KB FIFO */
    dev_isa(NKDC_NET, "3C509", "3C509", k->c.io, 16, line, 0xFF);
    return !card_add(k, "3C509", 0, line);
}
