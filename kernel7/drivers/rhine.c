/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VIA Rhine I bis III: Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/rhine.h) */
#include "../../drivers/chip/rhine.h"

#define CARD        struct rhi
#define X(f)        rhi_##f
#define NC_BUFSZ    NR_BUFSZ
#include "netcard.h"

static int up(struct card *k)           /* danach ist die Adresse neu geladen */
{
    unsigned i;
    rhi_reset(&k->c);
    for (i = 0; !rhi_ready(&k->c); i++) {
        if (i == 20)
            rhi_force(&k->c);
        if (i > 500)
            return -1;
        thread_sleep(1);
    }
    if (k->c.dev == 0x3043)             /* braucht Ruhe vor dem EEPROM */
        thread_sleep(10);
    rhi_eeload(&k->c);
    for (i = 0; i < 500 && !rhi_eeready(&k->c); i++)
        thread_sleep(1);
    return 0;
}

void rhine_probe(uint32_t loc)
{
    unsigned line, i;
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    k->c.dev = (uint16_t)(pci_read(loc, PCI_ID) >> 16);
    if (up(k)) {
        kprintf("VIA Rhine: antwortet nicht\n");
        return;
    }
    for (i = 0; i < 6; i++)
        k->n.mac[i] = rhi_mac(&k->c, i);
    card_add(k, "VIA Rhine", "RHINE", line);
}
