/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PCI fuer Treiber. Ort eines Geraets: Bus << 8 | Geraet << 3 |
 * Funktion. Gesucht wird einmal beim Start; wer sich zustaendig fuehlt,
 * steht in der Tabelle in pci.c. */
#ifndef PCI_H
#define PCI_H

#include "fs.h"

#define PCI_ID      0x00
#define PCI_CMD     0x04                /* oben der Status */
#define PCI_CLASS   0x08
#define PCI_BAR(n)  (0x10 + (n) * 4)
#define PCI_SUBSYS  0x2C
#define PCI_CAPS    0x34
#define PCI_IRQ     0x3C

uint32_t pci_read(uint32_t loc, unsigned reg);
void     pci_write(uint32_t loc, unsigned reg, uint32_t v);
/* naechster Eintrag der Faehigkeiten hinter at (0 = erster), 0 = Ende */
unsigned pci_cap(uint32_t loc, unsigned at);
/* Adresse aus BAR n; *io = 1: Port. 0 = nicht belegt */
uint64_t pci_bar(uint32_t loc, unsigned n, int *io);
/* Speicher, Ports, Busmaster und INTx an, MSI aus. Leitung oder 0 */
unsigned pci_enable(uint32_t loc);

void ahci_probe(uint32_t loc);          /* [T] */
void vblk_probe(uint32_t loc);
void vscsi_probe(uint32_t loc);
void vnet_probe(uint32_t loc);
void rtl_probe(uint32_t loc);
void e100_probe(uint32_t loc);

/* pci_init: welche Treiber gebraucht werden, der Rest wird frei */
#define PU_DISK     1
#define PU_NET      2
#define PU_VIRTIO   4

#endif
