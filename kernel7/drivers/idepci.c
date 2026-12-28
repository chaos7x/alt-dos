/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - IDE am PCI: DMA einschalten (SFF-8038i)
 *
 * Takt und Betriebsart stellt das BIOS an Controller und Platte zugleich ein
 * und merkt das im Status des Busmasters je Laufwerk an. Nur dann benutzt der
 * Kernel DMA: eine Platte in UDMA an einem Controller mit altem Takt liefert
 * falsche Daten. Platten einer VM haben keinen Takt, und SeaBIOS setzt den
 * Merker nicht; dort genuegt die Platte. Diese Datei gibt es nur beim Start. */
#include "ide.h"
#include "pci.h"
#include "hal_io.h"

static unsigned top(unsigned bits)
{
    unsigned n = 0;
    while (bits >>= 1)
        n++;
    return n;
}

static uint8_t mode(const struct unit *u, int set)
{
    if (!set && !u->emu)
        return 0;
    if (u->id88 & 0x7F00)               /* oben: eingestellt, unten: moeglich */
        return (uint8_t)(0x40 | top(u->id88 >> 8 & 0x7F));
    if (u->id63 & 0x0700)
        return (uint8_t)(0x20 | top(u->id63 >> 8 & 7));
    if (u->emu && u->id63 & 7)
        return (uint8_t)(0x20 | top(u->id63 & 7));
    return 0;
}

void ide_probe_pci(uint32_t loc)
{
    uint32_t id = pci_read(loc, PCI_ID), pi = pci_read(loc, PCI_CLASS) >> 8;
    unsigned i, d;
    int io;
    uint16_t bm = (uint16_t)pci_bar(loc, 4, &io);

    if ((pi & 5) != 5 && (ide_chan[0].h.fn || ide_chan[1].h.fn))
        dev_use("IDE");                 /* an den ueblichen Ports, DMA oder nicht */
    if (!(pi & 0x80) || !(pci_read(loc, PCI_CMD) & 1) || !io || !bm)
        return;
    /* CMD 640 bis 646: DMA nur mit eigenen Zeitregistern (wie 6.x) */
    if ((id & 0xFFFF) == 0x1095 && id >> 16 < 0x648)
        return;
    pci_write(loc, PCI_CMD, (pci_read(loc, PCI_CMD) & 0xFFFF) | 4);
    for (i = 0; i < 2; i++) {
        struct chan *c = &ide_chan[i];
        uint8_t st;
        /* nur an den ueblichen Ports: Bit 0 und 2 = eigene */
        if (c->bm || pi >> (i * 2) & 1 || (!c->u[0] && !c->u[1]))
            continue;
        st = inb((uint16_t)(bm + i * 8 + BM_STATUS));
        if (st == 0xFF || (i && st & 0x80))     /* 80h: nie beide Kanaele */
            continue;
        c->prd = kmalloc(IDE_PRDS * 8);
        if (!c->prd)
            return;
        c->bm = (uint16_t)(bm + i * 8);
        for (d = 0; d < 2; d++) {
            struct unit *u = c->u[d];
            uint8_t m = u ? mode(u, st >> (5 + d) & 1) : 0;
            if (!m || !ide_setdma(u, m))
                continue;
            u->dma = m;
            kprintf("%s: DMA, %s %u\n", u->b.name,
                    m & 0x40 ? "UDMA" : "Multiword", m & 7);
        }
    }
}
