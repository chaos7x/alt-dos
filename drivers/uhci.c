/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHCI.SYS - Host-Treiber fuer UHCI-Controller (Intel PIIX3/PIIX4, VIA)
 * - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0 (include/usbddi.h)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=UHCI.SYS [/NOIRQ]
 *              DEVICE=USBSTOR.SYS      (Sticks), DEVICE=USBHID.SYS (Tastatur, Maus)
 *
 * Bis 6.6 war UHCI.SYS Host und Massenspeicher in einem; seit 6.7 kennt
 * er nur noch den Controller (wie USBUHCD.SYS bei OS/2): Uebertragungen
 * und die beiden Anschluesse des Root-Hubs. Geraete meldet USBD.SYS an,
 * Sticks bedient USBSTOR.SYS (docs/USB.md).
 *
 * Seit 6.9 steht hier nur, was die 6.x angeht: suchen, Speicher holen,
 * warten. Den Controller selbst kennt drivers/chip/uhci.h, den Rest teilen
 * sich die drei Host-Treiber in usbhost.h.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/uhci.h"

#define CHIP        uhci
#define K(f)        uhci_##f
#define DRVNAME     "UHCI.SYS"
#define HCNAME      "UHCI"
#define WHAT        "USB-Host (UHCI)"
#define HCKIND      HCK_UHCI
#define SPEEDS      ((1 << USB_FULL) | (1 << USB_LOW))
#define EVBASE      0x40
#include "usbhost.h"

static unsigned char rst_on[NCTL][8];
static unsigned rst_t[NCTL][8];

/* Anschluss: Reset nach 50-60 ms beenden und einschalten */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    struct uhci *h = &ctl[c];
    unsigned k, j;

    if (op == PO_RESET) {
        uhci_prst(h, (uint8_t)n, 1);
        rst_on[c][n] = 1;
        rst_t[c][n] = ticks();
    } else if (op == PO_DISABLE)
        uhci_poff(h, (uint8_t)n);
    else if (op == PO_CLRCHG)
        uhci_pclr(h, (uint8_t)n);
    if (rst_on[c][n] && (unsigned)(ticks() - rst_t[c][n]) >= 6) {
        uhci_prst(h, (uint8_t)n, 0);
        for (k = 0; k < 10; k++) {
            for (j = 0; j < 200; j++)   /* gut 100 Mikrosekunden          */
                uhci_port(h, (uint8_t)n);
            if (uhci_pen(h, (uint8_t)n))
                break;
        }
        rst_on[c][n] = 0;
    }
    return UPSTATE(uhci_port(h, (uint8_t)n)) | (rst_on[c][n] ? UP_RESET : 0);
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    struct uhci *h = &ctl[c];
    unsigned k;

    uhci_stop(h);
    for (k = 0; k < 20 && !uhci_off(h); k++)
        delay(1);
    uhci_bus(h, 1);
    delay(2);
    uhci_bus(h, 0);
    delay(1);
    uhci_reset(h);
    for (k = 0; k < 20 && !uhci_ready(h); k++)
        delay(1);
    for (k = 0; k < 8; k++)
        rst_on[c][k] = 0;
    uhci_start(h);
    if (h->nport > 2)
        h->nport = 2;                   /* UHCI: zwei Anschluesse         */
    uhci_ints(h, irq_on);
    pci_wr(ctl_pci[c], UHCI_LEGSUP, 0x2000, 2);     /* INTx an die Leitung */
}

static void hc_stop(unsigned c)
{
    uhci_stop(&ctl[c]);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned long mphys;

static void find(void)
{
    unsigned loc, i, k, io, sel;
    unsigned long v;
    struct uhci *h;

    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x00)
            continue;                   /* nicht UHCI (OHCI/EHCI)         */
        io = (unsigned)pci_rd(loc, 0x20) & 0xFFE0;
        if (!io || claim(RES_IO, io, 32))
            continue;
        sel = devhlp(DH_DMABUF, 0, 2 * UHCI_PAGE, (unsigned)&mphys);
        if (!sel) {
            dputs("  UHCI.SYS: kein Speicher\n");
            break;
        }
        h = &ctl[nctl];
        h->fl = MK_FP(sel, 0);
        h->pfl = mphys;
        h->m = MK_FP(sel, UHCI_PAGE);
        h->pm = mphys + UHCI_PAGE;
        h->io = io;
        v = pci_rd(loc, 4);
        pci_wr(loc, 4, (v & 0xFFFF) | 5, 2);    /* E/A und Busmaster an  */
        v = pci_rd(loc, UHCI_LEGSUP) & 0xFFFF;
        pci_wr(loc, UHCI_LEGSUP, 0x8F00, 2);    /* BIOS-Nachbildung aus  */
        ctl_io[nctl] = io;
        ctl_pci[nctl] = loc;
        ctl_irq[nctl] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        k = uhci_ports(h);
        h->nport = (uint8_t)(k > 2 ? 2 : k);    /* UHCI: zwei Anschluesse */
        announce(nctl, io, v & 0x1F ? " (BIOS-Nachbildung abgeschaltet)" : "");
        nctl++;
    }
}
#pragma code_seg("_TEXT", "CODE")
