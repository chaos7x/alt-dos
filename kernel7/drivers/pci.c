/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PCI: Geraete finden und einrichten
 *
 * Konfigurationsmechanismus 1 (CF8h/CFCh); den zweiten, nur auf den
 * ersten PCI-Boards von 1992/93, braucht keins der Geraete hier. Erkennung
 * wie in der 6.x (kernel/bus.c), neu geschrieben. Diese Datei gibt es nur beim
 * Start (kernel.ld, .late): danach darf niemand mehr hinein. */
#include "pci.h"
#include "hal_io.h"

uint16_t pci_irqs;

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

static int pro100(uint32_t dev)
{
    static const uint16_t ids[] = {
        0x1229, 0x1209, 0x1029, 0x1030, 0x1031, 0x1032, 0x1033, 0x1034,
        0x1038, 0x1039, 0x103A, 0x103B, 0x103C, 0x103D, 0x103E, 0x1050,
        0x1051, 0x1059, 0x1064, 0x1065, 0x1066, 0x1067, 0x1068, 0x1069,
        0x106A, 0x106B, 0x1091, 0x1092, 0x1093, 0x1094, 0x1095, 0x2449,
        0x2459, 0x245D, 0x27DC
    };
    unsigned i;
    for (i = 0; i < sizeof ids / sizeof *ids; i++)
        if (ids[i] == dev)
            return 1;
    return 0;
}

/* SCSI: die Controller, deren Kartenkern in drivers/chip liegt */
static int scsi(uint32_t loc, uint32_t id)
{
    static const uint8_t ncr[] = {      /* 810, 820, 825, 815, 860, 896, 895, */
        0x01, 0x02, 0x03, 0x04, 0x06, 0x0B, 0x0C, 0x0F, 0x12, 0x8F
    };                                  /* 875, 895A, 875J */
    static const uint32_t aic[] = {
        0x71789004, 0x70789004, 0x72789004, 0x74789004, 0x81789004, 0x80789004,
        0x82789004, 0x84789004, 0x00109005, 0x00119005, 0x001F9005, 0x00509005,
        0x00519005, 0x005F9005
    };
    unsigned i;
    if (id == 0x1040104B || id == 0x0140104B) {
        bl_probe(loc);
        return PU_SCSI | PU_X54X;
    }
    for (i = 0; i < sizeof ncr; i++)
        if (id == ((uint32_t)ncr[i] << 16 | 0x1000)) {
            ncr_probe(loc);
            return PU_SCSI | PU_NCR;
        }
    for (i = 0; i < sizeof aic / sizeof *aic; i++)
        if (id == aic[i]) {
            aic_probe(loc);
            return PU_SCSI | PU_AIC;
        }
    return 0;
}

/* Soundkarten: AC'97 von Intel (ICH bis ICH7, 440MX), Ensoniq/Creative, HD Audio */
static int sound(uint32_t loc, uint32_t id)
{
    static const uint16_t ich[] = {
        0x2415, 0x2425, 0x2445, 0x2485, 0x24C5, 0x24D5, 0x266E, 0x27DE, 0x7195
    };
    unsigned i;
    if (id == 0x50001274 || id == 0x13711274 || id == 0x58801274 || id == 0x89381102) {
        es_probe(loc);
        return PU_SND | PU_ES;
    }
    for (i = 0; i < sizeof ich / sizeof *ich; i++)
        if (id == ((uint32_t)ich[i] << 16 | 0x8086)) {
            ac97_probe(loc);
            return PU_SND | PU_AC97;
        }
    if (pci_read(loc, PCI_CLASS) >> 16 == 0x0403) {
        hda_probe(loc);
        return PU_SND | PU_HDA;
    }
    return 0;
}

/* Eintrag im Verzeichnis (dev.c); nur gelesen, die Laenge der Bereiche bleibt offen */
static struct dev *note(uint32_t loc, uint32_t id, unsigned head)
{
    static const uint8_t cls[] = {
        NKDC_OTHER, NKDC_DISK, NKDC_NET, NKDC_DISPLAY, NKDC_SOUND, NKDC_OTHER,
        NKDC_BRIDGE, NKDC_OTHER
    };
    uint32_t c = pci_read(loc, PCI_CLASS), irq = pci_read(loc, PCI_IRQ) & 0xFFFF;
    struct dev d;
    unsigned i;

    memset(&d, 0, sizeof d);
    d.bus = NKDB_PCI;
    d.loc = (uint16_t)loc;
    d.vendor = (uint16_t)id;
    d.device = (uint16_t)(id >> 16);
    for (i = 0; i < 4; i++)
        d.type[i] = (uint8_t)(c >> (24 - i * 8));
    d.cls = c >> 16 == 0x0C03 ? NKDC_USB : d.type[0] < sizeof cls ? cls[d.type[0]] : NKDC_OTHER;
    d.irq = irq >> 8 && (irq & 0xFF) < 16 ? (uint8_t)irq : 0;
    d.dma = 0xFF;
    for (i = 0; !head && i < 6; i++) {
        int io;
        uint64_t a = pci_bar(loc, i, &io);
        d.ports |= (uint8_t)(io << i);
        d.res[i] = a >> 32 ? 0 : (uint32_t)a;
        if ((pci_read(loc, PCI_BAR(i)) & 7) == 4)       /* 64 Bit: zwei Plaetze */
            i++;
    }
    return dev_add(&d, "");
}

void isa_ports(void)
{
    static const uint16_t com[4] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    unsigned i;
    char n[8];
    /* Wo welche sitzen, hat das BIOS gesucht. Ohne eines nur an den ersten Plaetzen:
     * an 2E8h sitzen auch Grafikkarten */
    for (i = 0; i < 2 && !boot_bios; i++)
        if (serial_there(com[i]))
            bios_port[i] = com[i];
    if (!boot_bios && parport_there(0x378))
        bios_port[4] = 0x378;
    for (i = 0; i < 4; i++) {
        ksnprintf(n, sizeof n, "COM%u", i + 1);
        if (bios_port[i])
            dev_isa(NKDC_SERIAL, bios_port[i] == com[i] ? "SERIAL" : 0, n, bios_port[i], 8,
                    i & 1 ? 3 : 4, 0xFF);
    }
    for (i = 0; i < 3; i++) {
        ksnprintf(n, sizeof n, "LPT%u", i + 1);
        if (bios_port[4 + i])
            dev_isa(NKDC_PARALLEL, "PARPORT", n, bios_port[4 + i], 3, 0, 0xFF);
    }
}

/* ein Geraet: gibt es einen Treiber dafuer? */
static int offer(uint32_t loc, uint32_t id)
{
    int used;
    switch (id) {
    case 0x10011AF4: case 0x10421AF4:   /* alte und neue Schnittstelle */
        vblk_probe(loc);
        return PU_VIRTIO;
    case 0x10041AF4: case 0x10481AF4:
        vscsi_probe(loc);
        return PU_SCSI | PU_VIRTIO;
    case 0x10001AF4: case 0x10411AF4:
        vnet_probe(loc);
        return PU_NET | PU_VIRTIO;
    case 0x813910EC:
        rtl_probe(loc);
        return PU_NET;
    }
    if ((id & 0xFFFF) == 0x8086 && pro100(id >> 16)) {
        e100_probe(loc);
        return PU_NET;
    }
    used = scsi(loc, id);
    if (!used)
        used = sound(loc, id);
    if (used)
        return used;
    if (pci_read(loc, PCI_CLASS) >> 16 == 0x0101) {
        ide_probe_pci(loc);
        return 0;                       /* ide.c bleibt immer */
    }
    switch (pci_read(loc, PCI_CLASS) >> 8) {
    case 0x030000:
        disp_probe(loc);
        return 0;                       /* disp_init fragt nach */
    case 0x010601:
        ahci_probe(loc);
        return PU_AHCI;
    case 0x010802:
        nvme_probe(loc);
        return PU_NVME;
    case 0x0C0300:
        uhci_probe(loc);
        return PU_USB | PU_SCSI | PU_UHCI;
    case 0x0C0310:
        ohci_probe(loc);
        return PU_USB | PU_SCSI | PU_OHCI;
    case 0x0C0320:
        ehci_probe(loc);
        return PU_USB | PU_SCSI | PU_EHCI;
    case 0x0C0330:
        xhci_probe(loc);
        return PU_USB | PU_SCSI | PU_XHCI;
    }
    return 0;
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
                current->dev = note(loc, id, v & 0x7F);
                if ((v & 0x7F) == 1) {
                    uint32_t b = pci_read(loc, 0x18) >> 8 & 0xFF;
                    if (b > bus)
                        todo[b >> 5] |= 1UL << (b & 31);
                } else if (!(v & 0x7F)) {
                    used |= offer(loc, id);
                    v = v << 16 | (pci_read(loc, PCI_IRQ) & 0xFFFF);
                    if (v & 0xFF00 && (v & 0xFF) < 16)
                        pci_irqs |= (uint16_t)(1U << (v & 0xFF));
                    v >>= 16;
                }
                current->dev = 0;
                if (!fn && !(v & 0x80))
                    break;
            }
    }
    return used;
}
