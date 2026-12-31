/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * XHCI.SYS - Host-Treiber fuer USB 3 (alle Rechner seit etwa 2012, VMware,
 * QEMU/Proxmox, Karten mit NEC/Renesas-Chip) - AT-DOS 6.10, braucht einen 386,
 * USB-DDI 1.1 (include/usbddi.h, docs/USB.md)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=XHCI.SYS [/NOIRQ]
 *              DEVICE=USBSTOR.SYS, DEVICE=USBHID.SYS
 *
 * Bedient Geraete jeder Geschwindigkeit selbst, ohne Begleiter. Den Controller
 * kennt drivers/chip/xhci.h, den Rest teilen sich die Host-Treiber in
 * usbhost.h; hier steht, was die 6.x angeht: suchen, Speicher holen, vom BIOS
 * uebernehmen, warten, Geraete an- und abmelden.
 *
 * Speicher: 32 KB (Controller mit grossen Eintraegen 60 KB), dazu so viele
 * Seiten, wie der Controller fuer sich selbst verlangt.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/xhci.h"

/* Der Kern will ueberall gesperrte Interrupts (Ereignisring). Was die Huelle
   ohnehin so ruft, geht direkt */
static uint8_t xl_go(struct xhci *h, struct usb_xfer *x)
{
    uint8_t r;
    cli();
    r = xhci_go(h, x);
    sti();
    return r;
}

static uint8_t xl_still(struct xhci *h)
{
    uint8_t r;
    cli();
    r = xhci_still(h);
    sti();
    return r;
}

static void xl_halt(struct xhci *h)
{
    cli();
    xhci_halt(h);
    sti();
}

static uint8_t xl_end(struct xhci *h)
{
    uint8_t r;
    cli();
    r = xhci_end(h);
    sti();
    return r;
}
#define xl_irq      xhci_irq
#define xl_done     xhci_done
#define xl_ion      xhci_ion
#define xl_iarm     xhci_iarm
#define xl_inext    xhci_inext
#define xl_ioff     xhci_ioff

static void unstick(struct xhci *h);
static unsigned dev_op(struct usb_call __far *q, unsigned c);

#define CHIP        xhci
#define K(f)        xl_##f
#define DRVNAME     "XHCI.SYS"
#define HCNAME      "xHCI"
#define WHAT        "USB-3.0-Host (xHCI)"
#define HCKIND      HCK_XHCI
#define SPEEDS      (1 << USB_FULL | 1 << USB_LOW | 1 << USB_HIGH | 1 << USB_SUPER | HCS_OPEN)
#define EVBASE      0x50
#define NCTL        2
#define STUCK(h)    unstick(h)
#define HC_MORE     dev_op
#include "usbhost.h"

/* Befehl haengt: abbrechen, 20 bis 30 ms Zeit lassen */
static void unstick(struct xhci *h)
{
    unsigned t0 = ticks();
    cli();
    xhci_abort(h);
    sti();
    while (!xl_still(h) && (unsigned)(ticks() - t0) < 3)
        ;
}

/* bis der angefangene Ablauf steht (ohne Schlaf) -> 1 = gut. Ein Geraet, das
   nicht antwortet, beschaeftigt den Controller hier laenger */
static unsigned steps(struct xhci *h)
{
    unsigned t0 = ticks(), r;
    for (;;) {
        cli();
        r = xhci_step(h);
        sti();
        if (r)
            return r == 1;
        if ((unsigned)(ticks() - t0) > 50) {
            unstick(h);
            return 0;
        }
    }
}

/* HC_OPEN, HC_CLOSE, HC_HUB (USB-DDI 1.1) */
static unsigned dev_op(struct usb_call __far *q, unsigned c)
{
    struct xhci *h = &ctl[c];
    struct usb_hcdev __far *d = q->p;
    unsigned k;

    switch (q->fn) {
    case HC_OPEN:
        h->o.speed = d->speed;
        h->o.root = d->root;
        h->o.hub = d->hub;
        h->o.tt = d->tt_hub;
        h->o.ttport = d->tt_port;
        h->o.mps0 = d->mps0;
        h->o.route = d->route;
        if (d->root >= h->nport)
            return 0;
        cli();
        xhci_open(h);
        sti();
        return steps(h) ? h->res : 0;
    case HC_CLOSE:
        cli();
        for (k = 0; k < USBX_NINT; k++)     /* xhci_close gibt sie frei    */
            if (is_req[c][k] && is_req[c][k]->addr == (unsigned char)q->arg)
                is_req[c][k] = 0;
        xhci_close(h, (uint8_t)q->arg);
        sti();
        steps(h);
        return 0;
    case HC_HUB:
        cli();
        xhci_hub(h, d->addr, d->nports, d->ttt);
        sti();
        return !steps(h);
    }
    return US_BAD;
}

/* Anschluss; wie lange ein Reset dauert, bestimmt der Controller */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    struct xhci *h = &ctl[c];
    unsigned s;

    if (op == PO_RESET)
        xhci_prst(h, (uint8_t)n, 1);
    else if (op == PO_DISABLE)
        xhci_poff(h, (uint8_t)n);
    else if (op == PO_CLRCHG)
        xhci_pclr(h, (uint8_t)n);
    s = xhci_port(h, (uint8_t)n);
    if ((s & UXP_MISC) && !(s & UXP_RESET))
        xhci_pack(h, (uint8_t)n, XP_CHG & ~XP_CSC);
    return UPSTATE(s) | (s & UXP_SUPER ? UP_SUPER : 0);
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    struct xhci *h = &ctl[c];
    unsigned k;

    xhci_stop(h);
    for (k = 0; k < 5 && !xhci_off(h); k++)
        delay(1);
    xhci_reset(h);
    delay(1);
    for (k = 0; k < 100 && !xhci_ready(h); k++)
        delay(1);
    xhci_start(h);
    for (k = 0; k < 5 && xhci_off(h); k++)
        delay(1);
    delay(3);                           /* Strom an den Anschluessen       */
    cli();
    xhci_ints(h, irq_on);
    sti();
}

static void hc_stop(unsigned c)
{
    xhci_stop(&ctl[c]);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned long mphys, pgv[3];
static uint16_t xnext;

/* eine Seite der Register bei off ab BAR einblenden, 0 = kein Platz */
static HWREGS page_at(unsigned long off)
{
    unsigned long p = bar + off;
    unsigned s = devhlp(DH_PHYSMAP, (unsigned)(p >> 16), 0x1000, (unsigned)p & 0xF000);
    return s ? (HWREGS)MK_FP(s, (unsigned)p & 0xFFF) : 0;
}

/* erweiterte Faehigkeiten: BIOS abloesen, welche Anschluesse USB 3 sind
   -> 1 = das BIOS gab ihn nicht her */
static int caps(struct xhci *h)
{
    unsigned long at = h->xcap;
    unsigned n, k;
    int bad = 0;
    HWREGS e;

    for (n = 0; at && n < 64; n++) {
        e = page_at(at);
        if (!e)
            break;
        for (k = 0; xhci_xcap(h, e, k >= 100, &xnext); k++) {
            bad = k == 99;
            delay(1);
        }
        devhlp(DH_PHYSFREE, 0, FP_SEG(e), 0);
        if (!xnext)
            break;
        at += xnext;
    }
    return bad;
}

/* Arbeitsspeicher, den der Controller fuer sich will -> 0 = nicht zu haben */
static int scratch(struct xhci *h)
{
    unsigned s, k;
    unsigned char __far *l;

    if (!h->nsp)
        return 1;
    s = devhlp(DH_DMABUF, 0, h->nsp << 3, (unsigned)&mphys);
    if (!s)
        return 0;
    l = MK_FP(s, 0);
    h->psp = mphys;
    for (k = 0; k < h->nsp; k++) {
        if (devhlp(DH_PAGES, (unsigned)&pgv[0], 0, 0))
            return 0;
        um_wr(l, k << 3, pgv[0] << 12);
        um_wr(l, (k << 3) + 4, 0UL);
        pgv[1] = 4096UL << 16;          /* nullen: h->m ist noch leer     */
        pgv[2] = (unsigned long)(void __far *)h->m;
        devhlp(DH_PAGES, (unsigned)&pgv[0], 3, 0);
    }
    return 1;
}

static void find(void)
{
    unsigned loc, i, k, sel, sz;
    struct xhci *h;
    int bad;

    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x30)
            continue;                   /* nicht xHCI                     */
        h = &ctl[nctl];
        h->r = map_regs(loc);
        if (!h->r) {
            if (bar)
                break;
            continue;
        }
        xhci_init(h);
        h->rt = page_at(h->rtoff);
        h->db = page_at(h->dboff);
        if (!h->rt || !h->db) {
            dputs("  XHCI.SYS: kein Platz zum Einblenden der Register\n");
            break;
        }
        bad = caps(h);
        sz = xhci_devsz(h);
        sel = devhlp(DH_DMABUF, 0, sz == 2048 ? 0x8000 : 0xF000, (unsigned)&mphys);
        if (sel) {
            h->m = MK_FP(sel, 0);
            h->pm = mphys;
            for (k = 1; k <= XHCI_NDEV; k++) {
                h->d[k].m = h->m + XHCI_PAGE + (k - 1) * sz;
                h->d[k].pm = mphys + XHCI_PAGE + (k - 1) * sz;
            }
            for (k = 0; k < XHCI_PAGE; k += 4)
                um_wr(h->m, k, 0UL);
        }
        if (!sel || !scratch(h)) {
            dputs("  XHCI.SYS: kein Speicher\n");
            break;
        }
        ctl_pci[nctl] = loc;
        ctl_irq[nctl] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        announce(nctl, bar, bad ? " (BIOS gibt ihn nicht frei)" : "");
        nctl++;
    }
}
#pragma code_seg("_TEXT", "CODE")
