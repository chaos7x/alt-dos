/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Intel PRO/1000 (8254x, 82574L): Huelle um den Kartenkern, den
 * sich 6.x und 7.x teilen (drivers/chip/e1000.h) */
#include "../../drivers/chip/e1000.h"

#define CARD        struct e1k
#define X(f)        e1k_##f
#define NC_BUFSZ    E1K_BUFSZ
#define NC_MEM      E1K_REGS
#define NC_WIN      (E1K_NR * 1460UL)     /* dazu, was card_more bringt */
#define NC_CORK
#include "netcard.h"

static int up(struct card *k)
{
    unsigned i;
    e1k_stop(&k->c);
    if (k->c.pcie) {
        e1k_hold(&k->c);
        for (i = 0; i < 100 && !e1k_held(&k->c); i++)
            thread_sleep(1);
    }
    e1k_reset(&k->c);
    thread_sleep(20);
    for (i = 0; i < 1000 && !e1k_ready(&k->c); i++)
        thread_sleep(1);
    if (i == 1000)
        return -1;
    if (k->c.pcie) {
        for (i = 0; i < 100 && !e1k_nvm(&k->c); i++)
            thread_sleep(1);
        thread_sleep(40);               /* PHY-Einstellung aus dem NVM */
    }
    e1k_setup(&k->c);
    return 0;
}

void e1000_probe(uint32_t loc)
{
    unsigned line, i, n, d = pci_read(loc, PCI_ID) >> 16;
    struct card *k = card_pci(loc, &line);
    if (!k)
        return;
    k->c.pcie = d == 0x10D3 || d == 0x10F6;
    if (k->c.pcie)                      /* ASPM aus, der Chip kann haengen */
        for (n = 0, i = pci_cap(loc, 0); i && n < 48; n++, i = pci_cap(loc, i))
            if ((pci_read(loc, i) & 0xFF) == 0x10)      /* oben 0: Status bleibt */
                pci_write(loc, i + 0x10, pci_read(loc, i + 0x10) & 0xFFFC);
    if (up(k)) {
        kprintf("PRO/1000: antwortet nicht\n");
        return;
    }
    if (!e1k_getmac(&k->c))
        for (i = 0; i < 3; i++) {
            e1k_eeread(&k->c, (uint8_t)i);
            for (n = 0; n < 100 && !e1k_eedone(&k->c); n++)
                thread_sleep(1);
            e1k_eeword(&k->c, (uint8_t)i);
        }
    /* mehr Puffer, je nach Speicher: 24, 48 oder 120 fuer den Empfang, 64 statt 8
     * fuer das Senden */
    for (n = pmem_total_pages() < 4000 ? 0 : pmem_total_pages() < 15000 ? 1 : E1K_NX;
         k->c.nx < n; k->c.nx++)
        if (!(k->c.memx[k->c.nx] = card_more(E1K_BUFSZ2, &k->c.physx[k->c.nx])))
            break;
    for (i = 0; n == E1K_NX && i < E1K_NT; i++) {
        if (!(k->c.memt[i] = card_more(E1K_BUFSZT, &k->c.physt[i])))
            break;
        k->c.tx = i == E1K_NT - 1;
    }
    k->n.win = (1UL + k->c.nx) * E1K_NR * 1460;
    memcpy(k->n.mac, k->c.mac, 6);
    card_add(k, "PRO/1000", "E1000", line);
}
