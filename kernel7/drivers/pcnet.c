/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - AMD PCnet-PCI, FAST: Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/pcnet.h) */
#define PCN_ST0(c)  0                   /* Stil 0 brauchen nur ISA-Karten */
#include "../../drivers/chip/pcnet.h"

#define CARD        struct pcn
#define X(f)        pcn_##f
#define NC_BUFSZ    NR_BUFSZ
#define NC_START(k) go(k)
struct card;
static int go(struct card *k);
#include "netcard.h"

static int up(struct card *k)
{
    pcn_reset(&k->c);
    thread_sleep(1);
    if (!pcn_ready(&k->c))
        return -1;
    pcn_setup(&k->c);
    return 0;
}

static int go(struct card *k)
{
    unsigned i;
    pcn_init(&k->c, 0);
    for (i = 0; i < 100 && !pcn_idon(&k->c); i++)
        thread_sleep(1);
    if (i == 100) {
        pcn_stop(&k->c);
        return -1;
    }
    pcn_start(&k->c);
    return 0;
}

void pcnet_probe(uint32_t loc)
{
    unsigned line, i;
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    pcn_reset(&k->c);
    thread_sleep(1);
    if (!pcn_ready(&k->c)) {
        kprintf("PCnet: antwortet nicht\n");
        return;
    }
    (void)pcn_chip(&k->c);
    for (i = 0; i < 6; i++)
        k->c.mac[i] = k->n.mac[i] = pcn_mac(&k->c, i);
    memset(k->c.mar, 0xFF, 8);
    pcn_setup(&k->c);
    card_add(k, "PCnet", "PCNET", line);
}
