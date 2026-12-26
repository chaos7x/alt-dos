/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PCI: Geraete finden und einrichten
 *
 * Konfigurationsmechanismus 1 (CF8h/CFCh); den zweiten, nur auf den
 * ersten PCI-Boards von 1992/93, braucht keins der Geraete hier. Erkennung
 * wie in der 6.x (kernel/bus.c), neu geschrieben. Diese Datei gibt es nur beim
 * Start (kernel.ld, .late): danach darf niemand mehr hinein. */
#include "pci.h"
#include "hal_io.h"

uint32_t pci_read(uint32_t loc, unsigned reg)
{
    uint32_t f = hal_irq_save(), v;     /* Adresse und Daten gehoeren */
    outl(0xCF8, 0x80000000UL | loc << 8 | (reg & 0xFC));    /* zusammen */
    v = inl(0xCFC);
    hal_irq_restore(f);
    return v;
}

void pci_write(uint32_t loc, unsigned reg, uint32_t v)
{
    uint32_t f = hal_irq_save();
    outl(0xCF8, 0x80000000UL | loc << 8 | (reg & 0xFC));
    outl(0xCFC, v);
    hal_irq_restore(f);
}

unsigned pci_cap(uint32_t loc, unsigned at)
{
    if (!at)
        return pci_read(loc, PCI_CMD) & 0x100000UL
               ? pci_read(loc, PCI_CAPS) & 0xFC : 0;
    at = pci_read(loc, at) >> 8 & 0xFC;
    return at;
}

uint64_t pci_bar(uint32_t loc, unsigned n, int *io)
{
    uint32_t v = pci_read(loc, PCI_BAR(n));
    *io = v & 1;
    if (v & 1)
        return v & 0xFFFC;
    return (v & 0xFFFFFFF0UL) |
           ((v & 6) == 4 && n < 5 ? (uint64_t)pci_read(loc, PCI_BAR(n + 1)) << 32
                                  : 0);
}

unsigned pci_enable(uint32_t loc)
{
    unsigned c, n, irq;
    uint32_t v;

    /* oben 0: im Status loescht eine 1 */
    pci_write(loc, PCI_CMD, (pci_read(loc, PCI_CMD) & 0xFBFF) | 7);
    for (n = 0, c = pci_cap(loc, 0); c && n < 48; n++, c = pci_cap(loc, c)) {
        v = pci_read(loc, c);
        if ((v & 0xFF) == 5)            /* MSI */
            pci_write(loc, c, v & ~0x10000UL);
        else if ((v & 0xFF) == 0x11)    /* MSI-X */
            pci_write(loc, c, v & 0x7FFFFFFFUL);
    }
    irq = pci_read(loc, PCI_IRQ) & 0xFF;
    return irq > 2 && irq < 16 ? irq : 0;
}

/* ein Geraet: gibt es einen Treiber dafuer? */
static int offer(uint32_t loc, uint32_t id)
{
    switch (id) {
    case 0x10011AF4: case 0x10421AF4:   /* alte und neue Schnittstelle */
        vblk_probe(loc);
        return 1;
    case 0x10041AF4: case 0x10481AF4:
        vscsi_probe(loc);
        return 1;
    }
    if (pci_read(loc, PCI_CLASS) >> 8 != 0x010601)
        return 0;
    ahci_probe(loc);
    return 1;
}

int pci_init(void)
{
    uint32_t todo[8] = { 1 }, bus, loc, id, v;
    unsigned dev, fn;
    int used = 0;

    /* Ein ISA-Rechner liefert FFh, eine PCI-Bruecke Bits 0 und 1 immer
     * als 0. Erst danach wird geschrieben. */
    v = inl(0xCF8);
    if (v & 3)
        return 0;
    outl(0xCF8, 0x80000000UL);
    id = inl(0xCF8);
    outl(0xCF8, v);
    if (id != 0x80000000UL)
        return 0;
    /* Busse hinter einer Bruecke haben immer die hoehere Nummer */
    for (bus = 0; bus < 256; bus++) {
        if (!(todo[bus >> 5] >> (bus & 31) & 1))
            continue;
        for (dev = 0; dev < 32; dev++)
            for (fn = 0; fn < 8; fn++) {
                loc = bus << 8 | dev << 3 | fn;
                id = pci_read(loc, PCI_ID);
                if ((id & 0xFFFF) == 0xFFFF || !id) {
                    if (!fn)
                        break;
                    continue;
                }
                v = pci_read(loc, 0x0C) >> 16 & 0xFF;   /* Art des Kopfs */
                if ((v & 0x7F) == 1) {
                    uint32_t b = pci_read(loc, 0x18) >> 8 & 0xFF;
                    if (b > bus)
                        todo[b >> 5] |= 1UL << (b & 31);
                } else if (!(v & 0x7F))
                    used |= offer(loc, id);
                if (!fn && !(v & 0x80))
                    break;
            }
    }
    return used;
}
