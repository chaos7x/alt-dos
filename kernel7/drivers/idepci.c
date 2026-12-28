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

static void set8(uint32_t loc, unsigned reg, uint8_t off, uint8_t on)
{
    unsigned k = (reg & 3) * 8;
    uint32_t v = pci_read(loc, reg);
    pci_write(loc, reg, (v & ~((uint32_t)off << k)) | (uint32_t)on << k);
}

/* Bekannte Fehler in Chips, vor dem ersten Lesen (wie IDE.SYS der 6.x; die
 * Stellen nennt auch Linux). Die Chips sitzen auf dem Board, also an Bus 0. */
int ide_quirks(void)
{
    uint32_t loc, id, nb = 0, sb = 0;
    unsigned dev, fn;
    int one = 0;

    if (!pci_there())
        return 0;
    for (dev = 0; dev < 32; dev++)
        for (fn = 0; fn < 8; fn++) {
            loc = dev << 3 | fn;
            id = pci_read(loc, PCI_ID);
            switch (id) {
            case 0x10001042: case 0x10011042:   /* PC-Tech RZ1000: Voraus- */
                set8(loc, 0x41, 0x20, 0);       /* lesen verfaelscht Daten */
                kprintf("IDE: RZ1000, Vorauslesen abgeschaltet\n");
                break;
            case 0x06401095:            /* ein Puffer fuer beide Kanaele */
                set8(loc, 0x51, 0, 0xC0);
                set8(loc, 0x57, 0, 0x0C);
                one = 1;
                kprintf("IDE: CMD 640, ohne Vorauslesen, ein Kanal zur Zeit\n");
                break;
            /* VIA 686A/B und 8231 verlieren Daten, wenn diese Nordbruecken
             * die CPU zu lange warten lassen */
            case 0x06861106:
                sb |= (pci_read(loc, PCI_CLASS) & 0xFF) - 0x40 < 3;
                break;
            case 0x82311106:
                sb |= (pci_read(loc, PCI_CLASS) & 0xFF) - 0x10 < 3;
                break;
            case 0x03051106: case 0x83911106: case 0x31121106:
                nb = loc + 1;
                break;
            }
            if (!fn && (id == 0xFFFFFFFFUL || !(pci_read(loc, 0x0C) >> 16 & 0x80)))
                break;
        }
    if (nb && sb) {
        set8(nb - 1, 0x76, 0x20, 0x10);
        kprintf("IDE: VIA 686/8231, Busvergabe der Nordbrücke berichtigt\n");
    }
    return one;
}
