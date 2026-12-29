/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NatSemi DP83815 und DP83816: Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/dp83815.h) */
#include "../../drivers/chip/dp83815.h"

#define CARD        struct dpm
#define X(f)        dpm_##f
#define NC_BUFSZ    NR_BUFSZ
#define NC_TICK(c)  dpm_tick(c)         /* haengender Empfang, kurze Kabel */
#include "netcard.h"

static int up(struct card *k)
{
    unsigned i;
    dpm_reset(&k->c);
    for (i = 0; i < 100 && !dpm_ready(&k->c); i++)
        thread_sleep(1);
    if (i == 100)
        return -1;
    if (k->c.mac[0] | k->c.mac[1] | k->c.mac[2])
        dpm_phy(&k->c);
    return 0;
}

void dp83815_probe(uint32_t loc)
{
    unsigned line, i;
    uint32_t v = pci_read(loc, 0x44);
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    if (v & 3)                          /* Energie: D0 */
        pci_write(loc, 0x44, v & ~3UL);
    if (up(k)) {
        kprintf("DP83815: antwortet nicht\n");
        return;
    }
    for (i = 0; i < 6; i++)
        k->c.mac[i] = k->n.mac[i] = dpm_mac(&k->c, i);
    dpm_phy(&k->c);
    card_add(k, "DP83815", "DP83815", line);
}
