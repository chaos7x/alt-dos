/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - SMC EPIC/100: Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/epic.h) */
#include "../../drivers/chip/epic.h"

#define CARD        struct epi
#define X(f)        epi_##f
#define NC_BUFSZ    NR_BUFSZ
#include "netcard.h"

static int up(struct card *k)
{
    epi_reset(&k->c);
    thread_sleep(1);
    epi_wake(&k->c);
    return 0;
}

void epic_probe(uint32_t loc)
{
    unsigned line, i;
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    up(k);
    for (i = 0; i < 6; i++)
        k->c.mac[i] = k->n.mac[i] = epi_mac(&k->c, i);
    epi_phy(&k->c);
    card_add(k, "EPIC/100", "EPIC", line);
}
