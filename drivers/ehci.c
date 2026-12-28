/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EHCI.SYS - Host-Treiber fuer USB 2.0 (Intel ICH4 aufwaerts, NEC, VIA,
 * QEMU) - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0 (include/usbddi.h,
 * docs/USB.md)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=EHCI.SYS [/NOIRQ]     (vor UHCI.SYS/OHCI.SYS)
 *              DEVICE=UHCI.SYS bzw. OHCI.SYS (die Begleiter)
 *              DEVICE=USBSTOR.SYS, DEVICE=USBHID.SYS
 *
 * An den eigenen Anschluessen bedient er nur High-Speed-Geraete; Full- und
 * Low-Speed gibt er an den Begleiter ab (Port Owner). Hinter einem
 * USB-2.0-Hub gehen sie seit 6.9 ueber dessen Umsetzer (Split).
 *
 * Seit 6.9 nur, was die 6.x angeht: suchen, Speicher holen, vom BIOS
 * uebernehmen, warten. Den Controller selbst kennt drivers/chip/ehci.h, den
 * Rest teilen sich die drei Host-Treiber in usbhost.h.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/ehci.h"

#define CHIP        ehci
#define K(f)        ehci_##f
#define DRVNAME     "EHCI.SYS"
#define HCNAME      "EHCI"
#define WHAT        "USB-2.0-Host (EHCI)"
#define HCKIND      HCK_EHCI
#define SPEEDS      (1 << USB_HIGH)
#define EVBASE      0x48
#include "usbhost.h"

static unsigned char rst_on[NCTL][15];
static unsigned rst_t[NCTL][15];

/* Anschluss. Reset 50 ms; Full/Low-Speed geht an den Begleiter (UP_OTHER) */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    struct ehci *h = &ctl[c];
    unsigned s, k;

    /* seit 500 ms kein Auftrag: Speicher in Ruhe lassen */
    if (!ctl_busy[c] && (unsigned)(ticks() - ctl_used[c]) > 50)
        ehci_idle(h);
    s = ehci_port(h, (uint8_t)n);
    if (s & UXP_OTHER)
        return UP_OTHER;                /* gehoert dem Begleiter          */
    if (op == PO_RESET) {
        if (s & UXP_LOW) {
            ehci_pgive(h, (uint8_t)n);
            return UP_OTHER;
        }
        ehci_prst(h, (uint8_t)n, 1);
        rst_on[c][n] = 1;
        rst_t[c][n] = ticks();
    } else if (op == PO_DISABLE)
        ehci_poff(h, (uint8_t)n);
    else if (op == PO_CLRCHG)
        ehci_pclr(h, (uint8_t)n);
    if (rst_on[c][n] && (unsigned)(ticks() - rst_t[c][n]) >= 6) {
        ehci_prst(h, (uint8_t)n, 0);
        for (k = 0; k < 2000 && (ehci_port(h, (uint8_t)n) & UXP_RESET); k++)
            inw(0x80);                  /* gut 1 us                       */
        rst_on[c][n] = 0;
        if (ehci_pgive(h, (uint8_t)n))
            return UP_OTHER;
    }
    s = UPSTATE(ehci_port(h, (uint8_t)n)) & ~UP_LOW;
    return s | (rst_on[c][n] ? UP_RESET : 0);
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    struct ehci *h = &ctl[c];
    unsigned k;

    ehci_stop(h);
    for (k = 0; k < 20 && !ehci_off(h); k++)
        delay(1);
    ehci_reset(h);
    for (k = 0; k < 50 && !ehci_ready(h); k++)
        delay(1);
    for (k = 0; k < 15; k++)
        rst_on[c][k] = 0;
    ehci_start(h);
    for (k = 0; k < 5 && ehci_off(h); k++)
        delay(1);
    ehci_ints(h, irq_on, 0);            /* Anschluesse fragt USBD ab      */
    ehci_own(h);
    delay(h->pwr ? 4 : 1);
}

static void hc_stop(unsigned c)
{
    ehci_leave(&ctl[c]);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned long mphys;

/* Controller vom BIOS holen (USBLEGSUP) -> 1 = BIOS gab ihn nicht her */
static int handoff(unsigned loc, unsigned e)
{
    unsigned k, n;
    unsigned long v;

    for (n = 0; e >= 0x40 && n < 8; n++) {
        v = pci_rd(loc, e);
        if ((v & 0xFF) == 1) {
            if (!(v & 0x10000UL))
                return 0;
            pci_wr(loc, e + 3, 1UL, 1);
            for (k = 0; k < 100 && (pci_rd(loc, e) & 0x10000UL); k++)
                delay(1);
            pci_wr(loc, e + 4, 0xE0000000UL, 4);    /* SMI aus, Merker weg */
            return (pci_rd(loc, e) & 0x10000UL) != 0;
        }
        e = (unsigned)(v >> 8) & 0xFF;
    }
    return 0;
}

static void find(void)
{
    unsigned loc, i, sel;
    struct ehci *h;

    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x20)
            continue;                   /* nicht EHCI                     */
        h = &ctl[nctl];
        h->r = map_regs(loc);
        if (!h->r) {
            if (bar)
                break;
            continue;
        }
        sel = devhlp(DH_DMABUF, 0, 3 * EHCI_PAGE, (unsigned)&mphys);
        if (!sel) {
            dputs("  EHCI.SYS: kein Speicher\n");
            break;
        }
        h->fl = MK_FP(sel, 0);
        h->pfl = mphys;
        h->q = MK_FP(sel, EHCI_PAGE);
        h->pq = mphys + EHCI_PAGE;
        h->m = MK_FP(sel, 2 * EHCI_PAGE);
        h->pm = mphys + 2 * EHCI_PAGE;
        ehci_init(h);
        ctl_pci[nctl] = loc;
        ctl_irq[nctl] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        announce(nctl, bar,
                 handoff(loc, EHCI_EECP(h)) ? " (BIOS gibt ihn nicht frei)" : "");
        nctl++;
    }
}
#pragma code_seg("_TEXT", "CODE")
