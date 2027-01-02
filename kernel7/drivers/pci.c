/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PCI: Geraete finden und einrichten
 *
 * Konfigurationsmechanismus 1 (CF8h/CFCh), auf den ersten PCI-Boards von
 * 1992/93 der zweite: CF8h Schluessel und Funktion, CFAh Bus, Register von
 * Geraet d bei C000h + d * 100h. Auf solchen Boards sitzt oft der RZ1000
 * (idepci.c). Erkennung wie in der 6.x (kernel/bus.c), neu geschrieben. Diese
 * Datei gibt es nur beim Start (kernel.ld, .late): danach darf niemand mehr
 * hinein. */
#include "pci.h"
#include "hal_io.h"

uint16_t pci_irqs;

static uint8_t mech;                    /* 0 = kein PCI */

/* Port der Daten; ab hier bis zum Zugriff keine Interrupts */
static uint16_t reach(uint32_t loc, unsigned reg)
{
    if (mech == 1) {
        outl(0xCF8, 0x80000000UL | loc << 8 | (reg & 0xFC));
        return 0xCFC;
    }
    outb(0xCF8, (uint8_t)(0xF0 | (loc & 7) << 1));
    outb(0xCFA, (uint8_t)(loc >> 8));
    return (uint16_t)(0xC000 | (loc >> 3 & 15) << 8 | (reg & 0xFC));
}

#define NOT_M2(loc) (mech == 2 && loc & 0x80)   /* nur 16 Geraete je Bus */

uint32_t pci_read(uint32_t loc, unsigned reg)
{
    uint32_t f, v;
    if (NOT_M2(loc))
        return 0xFFFFFFFFUL;
    f = hal_irq_save();
    v = inl(reach(loc, reg));
    if (mech == 2)
        outb(0xCF8, 0);
    hal_irq_restore(f);
    return v;
}

void pci_write(uint32_t loc, unsigned reg, uint32_t v)
{
    uint32_t f;
    if (NOT_M2(loc))
        return;
    f = hal_irq_save();
    outl(reach(loc, reg), v);
    if (mech == 2)
        outb(0xCF8, 0);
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

/* Netzkarten mit Kern in drivers/chip, die nicht in PU_NET selbst stecken */
static int netcard(uint32_t loc, uint32_t id)
{
    static const struct { uint32_t id; void (*probe)(uint32_t); int bit; } tab[] = {
        { 0x00191011, tulip_probe, PU_TUL }, { 0x00091011, tulip_probe, PU_TUL },
        { 0x00141011, tulip_probe, PU_TUL }, { 0x00021011, tulip_probe, PU_TUL },
        { 0x20001022, pcnet_probe, PU_PCN },
        { 0x30431106, rhine_probe, PU_RHI }, { 0x30651106, rhine_probe, PU_RHI },
        { 0x31061106, rhine_probe, PU_RHI }, { 0x30531106, rhine_probe, PU_RHI },
        { 0x000510B8, epic_probe, PU_EPI }, { 0x000610B8, epic_probe, PU_EPI },
        { 0x0020100B, dp83815_probe, PU_DPM }, { 0x07B015AD, vmx_init, PU_VMX },
        { 0x802910EC, ne_pci, PU_NE }, { 0x09401050, ne_pci, PU_NE },
        { 0x5A5A1050, ne_pci, PU_NE }, { 0x140111F6, ne_pci, PU_NE },
        { 0x30008E2E, ne_pci, PU_NE }, { 0x50004A14, ne_pci, PU_NE },
        { 0x09261106, ne_pci, PU_NE }, { 0x0E3410BD, ne_pci, PU_NE },
        { 0x005812C3, ne_pci, PU_NE }
    };
    static const uint16_t e1k[] = {
        0x100E, 0x100F, 0x1004, 0x1008, 0x1009, 0x100C, 0x100D, 0x1011, 0x1015, 0x1016,
        0x1017, 0x101E, 0x1026, 0x1027, 0x1028, 0x1076, 0x1079, 0x10D3, 0x10F6
    };
    unsigned i;
    for (i = 0; i < sizeof tab / sizeof *tab; i++)
        if (tab[i].id == id) {
            tab[i].probe(loc);
            return PU_NET | tab[i].bit;
        }
    for (i = 0; i < sizeof e1k / sizeof *e1k; i++)
        if (id == ((uint32_t)e1k[i] << 16 | 0x8086)) {
            e1000_probe(loc);
            return PU_NET | PU_E1K;
        }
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

/* Intel 440BX/GX mit eingeschaltetem ECC: was er nicht berichtigen kann,
 * soll er sofort als NMI melden (ERRCMD -> SERR# -> Port 61h). cpu.c haelt
 * dann an. Register: Datenblatt 82443BX, 50h Bit 8:7 Betriebsart (1 = nur
 * erkennen), 80h und 91h Merker (1 schreiben loescht), 90h ERRCMD. */
static void ecc_arm(uint32_t loc, uint32_t id)
{
    uint32_t mode = pci_read(loc, 0x50) >> 7 & 3, v;
    if ((id != 0x71908086 && id != 0x71928086 && id != 0x71A08086 && id != 0x71A28086) ||
        !mode || mech != 1)
        return;
    pci_write(loc, 0x80, pci_read(loc, 0x80) | 3);      /* Reste vom BIOS */
    v = pci_read(loc, 0x90) | 0x1100;
    pci_write(loc, 0x90, v | (mode == 1 ? 3 : 2));
    pci_write(loc, PCI_CMD, (pci_read(loc, PCI_CMD) & 0xFFFF) | 0x100);
    ecc_loc = loc;
    outb(0x61, inb(0x61) & 0x0B);       /* Bit 2 = 0: SERR# durchlassen */
    kprintf("ECC-Speicher (440BX/GX): haelt bei nicht berichtigbaren Fehlern an\n");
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
    used = netcard(loc, id);
    if (!used)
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

/* Ein ISA-Rechner liefert FFh, eine PCI-Bruecke Bits 0 und 1 immer als 0.
 * Erst danach wird geschrieben. Den zweiten Weg nur, wenn der erste nicht da
 * ist, und erst, wenn sich beide Register als 0 lesen. */
int pci_there(void)
{
    uint32_t v, id;
    if (mech)
        return 1;
    v = inl(0xCF8);
    if (!(v & 3)) {
        outl(0xCF8, 0x80000000UL);
        id = inl(0xCF8);
        outl(0xCF8, v);
        if (id == 0x80000000UL)
            return mech = 1;
    }
    if (inb(0xCF8) || inb(0xCFA))
        return 0;
    mech = 2;
    id = pci_read(0, PCI_ID);
    if (!(id & 0xFFFF) || (id & 0xFFFF) == 0xFFFF || id >> 16 == 0xFFFF)
        mech = 0;
    return mech;
}

int pci_init(void)
{
    uint32_t todo[8] = { 1 }, bus, loc, id, v;
    unsigned dev, fn;
    int used = 0;

    if (!pci_there())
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
                    if (!loc)
                        ecc_arm(loc, id);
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
