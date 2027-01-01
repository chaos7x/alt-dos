/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - E1000.SYS: Intel PRO/1000 (8254x) - Karte von QEMU/Proxmox
 * ("e1000" = 82540EM), VirtualBox (82540EM, 82543GC, 82545EM) und VMware
 * ("e1000" = 82545EM). Seit 6.7 auch 82574L (PCI Express, "e1000e" in
 * QEMU, Proxmox und VMware): im Konfigurationsraum eine gewoehnliche PCI-
 * Karte, Ringe und Deskriptoren sind dieselben. Anders sind Reset (erst
 * den Busmaster anhalten, dann auf den NVM-Inhalt warten), EERD, einige
 * Vorgabebits (pcie_init) und ASPM, das bei diesem Chip haengen kann.
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/e1000.h
 * (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "chip/e1000.h"

#define NET_WATCH   "E1000"
#define HULL_NAME   "E1000"
#define HULL_CARD   struct e1k
#define X(f)        e1k_##f
#define HULL_BUFSZ  E1K_BUFSZ
#define HULL_FIND   find
#define HULL_CORK
#define HULL_OFF()  e1k_off(&card)
#define HULL_START() (e1k_start(&card), 0)
#define HULL_WHERE(p) hex(hex(p, (unsigned)(ph >> 16), 4), (unsigned)ph, 4)
struct drv_req;
static int find(struct drv_req __far *r);
static unsigned long ph;
#include "nethull.h"

static unsigned char card_up(void)
{
    unsigned k;
    e1k_stop(&card);
    if (card.pcie) {
        e1k_hold(&card);
        for (k = 0; k < 10 && !e1k_held(&card); k++)
            pause(1);                   /* Linux setzt dann auch zurueck   */
    }
    e1k_reset(&card);
    pause(2);
    for (k = 0; !e1k_ready(&card); k++) {
        if (k > 100)
            return 1;
        pause(1);
    }
    if (card.pcie) {
        for (k = 0; k < 10 && !e1k_nvm(&card); k++)
            pause(1);
        pause(4);                       /* PHY-Einstellung aus dem NVM     */
    }
    e1k_setup(&card);
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = {
    0x100E, 0x100F, 0x1004, 0x1008, 0x1009, 0x100C, 0x100D, 0x1011,
    0x1015, 0x1016, 0x1017, 0x101E, 0x1026, 0x1027, 0x1028, 0x1076, 0x1079,
    0x10D3, 0x10F6, 0                   /* 82574L, 82574LA (PCI Express)   */
};
static char name[] = "Intel PRO/1000 8086:xxxx";

/* 82574: ASPM (L0s/L1) auf der Karte abschalten, der Chip kann haengen */
static void no_aspm(void)
{
    unsigned c, h, k;
    if (!((unsigned)(pci_rd(ploc, 0x04) >> 16) & 0x10))
        return;
    c = (unsigned)pci_rd(ploc, 0x34) & 0xFC;
    for (k = 0; c && k < 48; k++) {
        h = (unsigned)pci_rd(ploc, c);
        if ((h & 0xFF) == 0x10) {       /* PCI Express: Link Control       */
            h = (unsigned)pci_rd(ploc, c + 0x10);
            if (h & 3)
                pci_wr(ploc, c + 0x10, h & ~3U, 2);
            return;
        }
        c = h >> 8 & 0xFC;
    }
}

static int find(struct drv_req __far *r)
{
    unsigned long v;
    unsigned i;
    (void)r;
    for (i = 0; ids[i]; i++)
        if ((ploc = pci_find(0x8086, ids[i], 0)) != 0xFFFF)
            break;
    dev = ids[i];
    if (!dev) {
        MSG("keine Intel PRO/1000 (8254x, 82574) gefunden\n");
        return -1;
    }
    card.pcie = dev == 0x10D3 || dev == 0x10F6;
    v = pci_rd(ploc, 0x10);             /* BAR 0: Register (Speicher)      */
    if ((v & 1) || (v & 6) == 4 && pci_rd(ploc, 0x14)) {
        MSG("Register nicht erreichbar (BAR 0)\n");
        return -1;
    }
    ph = v & ~0xFUL;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    v = pci_rd(ploc, 0x04);
    /* Speicher + Busmaster, INTx erlaubt (Bit 10 sperrt ihn ab PCI 2.3) */
    pci_wr(ploc, 0x04, (unsigned)v & ~0x0400U | 0x0006, 2);
    i = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), E1K_REGS, (unsigned)ph);
    if (!i) {
        MSG("kein Platz zum Einblenden der Register\n");
        return -1;
    }
    card.reg = MK_FP(i, 0);
    if (card.pcie)
        no_aspm();
    return 0;
}

static const char *card_first(struct drv_req __far *r)
{
    unsigned i, k, m;
    static unsigned long kb[3];
    (void)r;
    /* mehr Empfangspuffer: im WLAN kommt ein ganzes Fenster in einem Schub */
    k = devhlp(DH_PAGES, (unsigned)kb, 2, 0) || kb[2] < 16384UL ? 0 :
        kb[2] < 65536UL ? 1 : E1K_NX;
    for (; card.nx < k; card.nx++) {
        i = devhlp(DH_DMABUF, 0, E1K_BUFSZ2, (unsigned)&card.physx[card.nx]);
        if (!i)
            break;
        card.memx[card.nx] = MK_FP(i, 0);
    }
    card.inl = 1;
    /* und 64 statt 8 Sendepuffer */
    for (i = 0; k == E1K_NX && i < E1K_NT; i++) {
        m = devhlp(DH_DMABUF, 0, E1K_BUFSZT, (unsigned)&card.physt[i]);
        if (!m)
            break;
        card.memt[i] = MK_FP(m, 0);
        card.tx = i == E1K_NT - 1;
    }
    if (card_up()) {
        MSG("Karte reagiert nicht auf Reset\n");
        return 0;
    }
    if (!e1k_getmac(&card))
        for (i = 0; i < 3; i++) {
            e1k_eeread(&card, (uint8_t)i);
            for (k = 0; k < 10 && !e1k_eedone(&card); k++)
                pause(1);
            e1k_eeword(&card, (uint8_t)i);
        }
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];
    hex(name + 20, dev, 4);
    return name;
}
#pragma code_seg("_TEXT", "CODE")
