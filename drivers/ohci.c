/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OHCI.SYS - Host-Treiber fuer OHCI-Controller (SiS, ALi, OPTi, NEC,
 * Apple, QEMU pci-ohci) - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0
 * (include/usbddi.h, docs/USB.md)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=OHCI.SYS [/NOIRQ]
 *              DEVICE=USBSTOR.SYS, DEVICE=USBHID.SYS
 *
 * Seit 6.9 nur, was die 6.x angeht: suchen, Speicher holen, warten. Den
 * Controller selbst kennt drivers/chip/ohci.h, den Rest teilen sich die
 * drei Host-Treiber in usbhost.h.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/ohci.h"

#define CHIP        ohci
#define K(f)        ohci_##f
#define DRVNAME     "OHCI.SYS"
#define HCNAME      "OHCI"
#define WHAT        "USB-Host (OHCI)"
#define HCKIND      HCK_OHCI
#define SPEEDS      ((1 << USB_FULL) | (1 << USB_LOW))
#define EVBASE      0x40
#include "usbhost.h"

static unsigned char rst_n[NCTL][15];

/* Anschluss. Ein Reset dauert im Controller 10 ms, der Root-Hub braucht
   fuenf davon (USB 1.1, 7.1.7.3) */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    struct ohci *h = &ctl[c];
    unsigned s;

    if (op == PO_RESET) {
        ohci_prst(h, (uint8_t)n);
        rst_n[c][n] = 5;
    } else if (op == PO_DISABLE)
        ohci_poff(h, (uint8_t)n);
    else if (op == PO_CLRCHG)
        ohci_pclr(h, (uint8_t)n);
    s = ohci_port(h, (uint8_t)n);
    if (rst_n[c][n] && !(s & UXP_RESET)) {
        if (s & UXP_CONN && --rst_n[c][n])
            ohci_prst(h, (uint8_t)n);
        else
            rst_n[c][n] = 0;
    }
    return UPSTATE(s) | (rst_n[c][n] ? UP_RESET : 0);
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    struct ohci *h = &ctl[c];
    unsigned k;

    if (ohci_take(h))                   /* BIOS (SMM) hat ihn             */
        for (k = 0; k < 100 && !ohci_ours(h); k++)
            delay(1);
    ohci_stop(h);
    delay(6);
    for (k = 0; k < 15; k++)
        rst_n[c][k] = 0;
    ohci_reset(h);
    for (k = 0; k < 1000 && !ohci_ready(h); k++)
        ;
    k = ohci_start(h);
    ohci_ints(h, irq_on, 0);            /* Anschluesse fragt USBD ab      */
    delay(k / 10 + 2);
}

static void hc_stop(unsigned c)
{
    ohci_stop(&ctl[c]);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned long mphys;

static void find(void)
{
    unsigned loc, i, sel;
    struct ohci *h;

    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x10)
            continue;                   /* nicht OHCI                     */
        h = &ctl[nctl];
        h->r = map_regs(loc);
        if (!h->r) {
            if (bar)
                break;
            continue;
        }
        if (!ohci_there(h))
            continue;
        sel = devhlp(DH_DMABUF, 0, OHCI_PAGE, (unsigned)&mphys);
        if (!sel) {
            dputs("  OHCI.SYS: kein Speicher\n");
            break;
        }
        h->m = MK_FP(sel, 0);
        h->pm = mphys;
        ctl_pci[nctl] = loc;
        ctl_irq[nctl] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        h->nport = ohci_ports(h);
        announce(nctl, bar, ohci_ours(h) ? "" : " (vom BIOS \x81" "bernommen)");
        nctl++;
    }
}
#pragma code_seg("_TEXT", "CODE")
