/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DEC Tulip 21040 bis 21143: Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/tulip.h) */
#include "../../drivers/chip/tulip.h"

#define CARD        struct tul
#define X(f)        tul_##f
#define NC_BUFSZ    NR_BUFSZ
#define NC_START(k) go(k)
struct card;
static int go(struct card *k);
#include "netcard.h"

static int up(struct card *k)
{
    tul_reset(&k->c);
    thread_sleep(10);
    tul_setup(&k->c);
    return 0;
}

static int go(struct card *k)           /* wartet auf den Adressfilter */
{
    unsigned i;
    tul_start(&k->c);
    for (i = 0; i < 500 && !tul_ready(&k->c); i++)
        thread_sleep(1);
    return i == 500;
}

void tulip_probe(uint32_t loc)
{
    unsigned line;
    uint32_t v = pci_read(loc, 0x40);
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    k->c.dev = (uint16_t)(pci_read(loc, PCI_ID) >> 16);
    if (k->c.dev != 0x0002 && v >> 30)  /* CFDD: aufwecken */
        pci_write(loc, 0x40, v & 0x3FFFFFFFUL);
    up(k);
    tul_mac(&k->c);
    memcpy(k->n.mac, k->c.mac, 6);
    card_add(k, "Tulip", "TULIP", line);
}
