/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PCI fuer Treiber. Ort eines Geraets: Bus << 8 | Geraet << 3 |
 * Funktion. Gesucht wird einmal beim Start; wer sich zustaendig fuehlt,
 * steht in der Tabelle in pci.c. */
#ifndef PCI_H
#define PCI_H

#include "fs.h"
#include "dev.h"

#define PCI_ID      0x00
#define PCI_CMD     0x04                /* oben der Status */
#define PCI_CLASS   0x08
#define PCI_BAR(n)  (0x10 + (n) * 4)
#define PCI_SUBSYS  0x2C
#define PCI_CAPS    0x34
#define PCI_IRQ     0x3C

extern uint32_t ecc_loc;                /* cpu.c: Bruecke, die Speicherfehler meldet */
int      pci_there(void);               /* 0 = ISA-Rechner */
uint32_t pci_read(uint32_t loc, unsigned reg);
void     pci_write(uint32_t loc, unsigned reg, uint32_t v);
/* naechster Eintrag der Faehigkeiten hinter at (0 = erster), 0 = Ende */
unsigned pci_cap(uint32_t loc, unsigned at);
/* Adresse aus BAR n; *io = 1: Port. 0 = nicht belegt */
uint64_t pci_bar(uint32_t loc, unsigned n, int *io);
/* Speicher, Ports, Busmaster und INTx an, MSI aus. Leitung oder 0 */
unsigned pci_enable(uint32_t loc);

void ide_probe_pci(uint32_t loc);       /* [T] nach ide_init */
void ahci_probe(uint32_t loc);          /* [T] */
void nvme_probe(uint32_t loc);
void vblk_probe(uint32_t loc);
void vscsi_probe(uint32_t loc);
void bl_probe(uint32_t loc);
void ncr_probe(uint32_t loc);
void aic_probe(uint32_t loc);
int  aha_init(void);                    /* [T] ISA und EISA: ohne PCI-Suche, */
int  aic_eisa(void);                    /* 1 = etwas gefunden */
void vnet_probe(uint32_t loc);
void rtl_probe(uint32_t loc);
void e100_probe(uint32_t loc);
void tulip_probe(uint32_t loc);
void pcnet_probe(uint32_t loc);
void rhine_probe(uint32_t loc);
void epic_probe(uint32_t loc);
void dp83815_probe(uint32_t loc);
void e1000_probe(uint32_t loc);
void vmx_init(uint32_t loc);
void ne_pci(uint32_t loc);
int  ne_isa(void);                      /* [T] ISA, nach pci_init; 1 = laeuft */
int  el3_isa(void);
int  wd_isa(void);
int  el2_isa(void);
void uhci_probe(uint32_t loc);
void ohci_probe(uint32_t loc);
void ehci_probe(uint32_t loc);
void xhci_probe(uint32_t loc);
void disp_probe(uint32_t loc);
int  disp_init(void);                   /* nach pci_init; 1 = Karte da */
void ac97_probe(uint32_t loc);
void es_probe(uint32_t loc);
void hda_probe(uint32_t loc);
int  sb_init(int midi);                 /* [T] ISA, nach pci_init; 1 = etwas da */
void isa_ports(void);                   /* [T] serielle und parallele eintragen */
extern uint16_t pci_irqs;               /* Leitungen, die PCI-Karten haben */
extern uint8_t snd_there;               /* sound.c: eine Karte hat sich gemeldet */
void usb_start(void);                   /* [T] nach pci_init */

/* pci_init: welche Treiber gebraucht werden, der Rest wird frei */
#define PU_AHCI     1
#define PU_NET      2
#define PU_VIRTIO   4
#define PU_SCSI     8                   /* scsihost.c */
#define PU_X54X     16
#define PU_NCR      32
#define PU_AIC      64
#define PU_USB      128                 /* dazu je Controller: */
#define PU_UHCI     256
#define PU_OHCI     512
#define PU_EHCI     1024
#define PU_XHCI     2048
#define PU_DISP     4096
#define PU_NVME     8192
#define PU_SND      16384               /* sound.c, dazu je Karte: */
#define PU_SB       32768
#define PU_AC97     65536
#define PU_ES       131072
#define PU_HDA      262144
#define PU_CD       524288              /* iso9660.c, cdaudio.c */
#define PU_TUL      1048576             /* Netzkarten, dazu PU_NET */
#define PU_PCN      2097152 
#define PU_RHI      4194304 
#define PU_EPI      8388608 
#define PU_DPM      16777216
#define PU_E1K      33554432
#define PU_NE       67108864
#define PU_EL3      134217728
#define PU_WD       268435456
#define PU_ISND     1073741824          /* isasnd.c, dazu PU_SB */
#define PU_EL2      536870912
#define PU_VMX      (-2147483647 - 1)   /* Bit 31, das letzte */

#endif
