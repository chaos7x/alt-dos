/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gemeinsame Huelle der USB-Host-Treiber UHCI.SYS, OHCI.SYS,
 * EHCI.SYS und XHCI.SYS (USB-DDI 1.0, include/usbddi.h). Der Kartenkern steht in
 * drivers/chip/ (usb.h, docs/TREIBERKERN.md); der Treiber setzt davor
 *
 *   CHIP            Struktur des Kerns (struct uhci)
 *   K(f)            Name seiner Funktion f (uhci_##f)
 *   DRVNAME, HCNAME, WHAT   "UHCI.SYS", "UHCI", "USB-Host (UHCI)"
 *   HCKIND, SPEEDS  fuer struct usb_hcreg
 *   EVBASE          Ereignisnummer des ersten Controllers
 *
 * und liefert find(), hc_start(c), hc_stop(c), port_op(c, n, op). Alles
 * andere steht hier: Auftraege, Fristen, Schlafen, Interrupt, Anmelden.
 * Dazu, wer es braucht (xHCI): STUCK(h) nach zu langem Warten auf K(go) oder
 * K(ion), HC_MORE(q, c) fuer weitere Aufrufe von USBD, NCTL.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#ifndef USBHOST_H
#define USBHOST_H

#ifndef NCTL
#define NCTL        4
#endif
#ifndef STUCK
#define STUCK(h)
#endif
#define EV(c)       (EVBASE + (c))

static struct CHIP ctl[NCTL];
static unsigned ctl_irq[NCTL], ctl_pci[NCTL], ctl_io[NCTL], ctl_used[NCTL];
static unsigned char ctl_bus[NCTL], ctl_busy[NCTL];
static struct usb_req __far *is_req[NCTL][USBX_NINT];
static struct usb_xfer xr[NCTL], xi;
static struct usb_seg sg[NCTL], si;
static unsigned nctl;
static volatile unsigned char irq_on;
static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_hcreg hr;
static char line[100];

static void find(void);
static void hc_start(unsigned c);
static void hc_stop(unsigned c);
static unsigned port_op(unsigned c, unsigned n, unsigned op);

/* fertige Dauerauftraege von Controller c melden und neu stellen (IF aus) */
static void intr_done(unsigned c)
{
    struct CHIP *h = &ctl[c];
    struct usb_req __far *r;
    unsigned k, ip, cs, ds;

    while ((k = K(inext)(h)) < USBX_NINT) {
        r = is_req[c][k];
        r->status = h->ist;
        r->actual = h->ilen;
        r->toggle = h->in[k].tog;
        if (h->ist) {                   /* Fehler: Auftrag endet          */
            K(ioff)(h, (uint8_t)k);
            is_req[c][k] = 0;
        }
        ip = r->done.ip;
        cs = r->done.cs;
        ds = r->done.ds;
        if (cs)
            idc_call(cs, ip, ds, FP_SEG(r), FP_OFF(r));
        if (h->in[k].st == 2)           /* nicht abgebrochen: neu stellen */
            K(iarm)(h, (uint8_t)k);
    }
}

static void h_irq(unsigned n)
{
    unsigned c;
    for (c = 0; c < nctl; c++)
        if (ctl_irq[c] == n && (K(irq)(&ctl[c]) & UI_DONE)) {
            intr_done(c);
            proc_run(EV(c));
        }
}

/* bis der Controller nichts mehr davon anfasst; ein toter nie: 20 ms */
static void settle(unsigned c)
{
    unsigned t0 = ticks();
    sti();
    while (!K(still)(&ctl[c]) && (unsigned)(ticks() - t0) < 3)
        ;
}

/* Steuer- oder Massenauftrag; ctl_busy[c] gehoert dem Rufer */
static unsigned xfer(unsigned c, struct usb_req __far *r)
{
    struct CHIP *h = &ctl[c];
    struct usb_xfer *x = &xr[c];
    unsigned slp = irq_on && !(r->flags & UF_NOSLEEP), t0, lim;
    uint32_t p0;

    usbx_begin(x);
    x->addr = r->addr;
    x->speed = r->speed;
    x->mps = r->mps;
    x->tt = r->tt_hub;
    x->ttport = r->tt_port;
    x->burst = r->burst;
    if (r->type == UT_CTRL) {
        x->setup = r->setup;
        lim = 100;
    } else {
        x->ep = r->ep;
        x->toggle = r->toggle;
        lim = 500;
        if (!r->len)
            return US_OK;
    }
    if (r->timeout)
        lim = r->timeout;
    sg[c].phys = r->buf;
    sg[c].len = r->len;
    x->seg = &sg[c];
    x->nseg = r->len != 0;
    sti();
    for (t0 = ticks(); K(go)(h, x); )
        if ((unsigned)(ticks() - t0) > 3) {
            STUCK(h);
            return US_ERR;
        }
    do {
        t0 = ticks();
        p0 = h->prog;
        for (;;) {
            cli();
            if (K(done)(h)) {
                sti();
                break;
            }
            if (slp)
                proc_block(EV(c), 2);   /* kehrt mit STI zurueck          */
            else {
                if (!irq_on)
                    intr_done(c);       /* Dauerauftraege nebenher        */
                sti();
            }
            if (h->prog != p0) {        /* die Frist gilt ab dem letzten  */
                p0 = h->prog;           /* Paket: langsame Drucker        */
                t0 = ticks();
            } else if ((unsigned)(ticks() - t0) > lim) {
                /* anhalten, das laufende Paket ausklingen lassen und erst
                   dann zaehlen: es kann noch angekommen sein, und der Rufer
                   schickt den Rest spaeter noch einmal */
                K(halt)(h);
                settle(c);
                break;
            }
        }
    } while (K(end)(h));
    r->actual = (unsigned)x->actual;
    if (r->type != UT_CTRL)
        r->toggle = x->toggle;
    return x->status;                   /* UX_* = US_*                    */
}

static unsigned intr_start(unsigned c, struct usb_req __far *r)
{
    unsigned k, t0 = ticks();

    if (!r->len || !(r->ep & 0x80))
        return US_BAD;                  /* nur IN                         */
    for (;;) {
        cli();
        usbx_begin(&xi);
        xi.addr = r->addr;
        xi.speed = r->speed;
        xi.ep = r->ep;
        xi.mps = r->mps;
        xi.toggle = r->toggle;
        xi.tt = r->tt_hub;
        xi.ttport = r->tt_port;
        xi.fast = r->interval == 1;
        xi.intr = 1;
        xi.interval = r->interval;
        si.phys = r->buf;
        si.len = r->len;
        xi.seg = &si;
        xi.nseg = 1;
        k = K(ion)(&ctl[c], &xi);
        if (k < USBX_NINT)
            is_req[c][k] = r;
        sti();
        if (k < USBX_NINT)
            return US_PENDING;
        if (k == USBX_FULL)
            return US_NOMEM;
        if ((unsigned)(ticks() - t0) > 3) {
            STUCK(&ctl[c]);
            return US_NOMEM;
        }
    }
}

static void intr_stop(unsigned c, struct usb_req __far *r)
{
    unsigned k;
    cli();
    for (k = 0; k < USBX_NINT; k++)
        if (is_req[c][k] == r) {
            r->toggle = K(ioff)(&ctl[c], (uint8_t)k);
            is_req[c][k] = 0;
        }
    sti();
    settle(c);
}

/* IDC-Einsprung (USBD -> Host-Treiber) */
static unsigned hc(void __far *p)
{
    struct usb_call __far *q = p;
    struct usb_req __far *r;
    unsigned c = q->hc, st, k;

    if (c >= nctl)
        return US_BAD;
    switch (q->fn) {
    case HC_XFER:
        r = q->p;
        if (r->type == UT_INTR)
            return intr_start(c, r);
        if (ctl_busy[c]) {
            if (r->flags & UF_NOSLEEP)
                return US_BUSY;
            for (k = 0; k < 500 && ctl_busy[c]; k++)
                delay(1);
            if (ctl_busy[c])
                return US_BUSY;
        }
        ctl_busy[c] = 1;
        st = xfer(c, r);
        ctl_used[c] = ticks();
        ctl_busy[c] = 0;
        return st;
    case HC_CANCEL:
        intr_stop(c, q->p);
        return US_OK;
    case HC_PORT:
        return q->port < ctl[c].nport ? port_op(c, q->port, q->arg) : 0;
    case HC_POLL:
        cli();
        intr_done(c);
        sti();
        return 0;
#ifdef HC_MORE
    default:
        return HC_MORE(q, c);
#endif
    }
    return US_BAD;
}

/* Zustand fuer USBD: die ersten acht Bits heissen dort genauso */
#define UPSTATE(v)  ((v) & 0xFF)

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* gefundenen Controller ankuendigen; at: Port oder Adresse, extra: Zusatz */
static void announce(unsigned c, unsigned long at, const char *extra)
{
    char *p = scat(line, "  USB-Host " HCNAME " (PCI ");
    unsigned loc = ctl_pci[c];
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = scat(p, ") an ");
    if (at > 0xFFFF)
        p = hex(p, (unsigned)(at >> 16), 4);
    p = hex(p, (unsigned)at, 4);
    p = scat(p, "h, IRQ ");
    p = udec(p, ctl_irq[c]);
    p = scat(p, ", ");
    p = udec(p, ctl[c].nport);
    p = scat(p, " Anschl\x81sse");
    p = scat(p, extra);
    scat(p, "\n");
    dputs(line);
}

/* Register im Speicher einblenden -> 0 = geht nicht (BAR in *bar) */
static unsigned long bar;
static HWREGS map_regs(unsigned loc)
{
    unsigned long v = pci_rd(loc, 0x10);
    unsigned s;
    bar = 0;
    if ((v & 1) || ((v & 6) == 4 && pci_rd(loc, 0x14)) || !(v & ~0xFFUL))
        return 0;                       /* E/A oder ueber 4 GB            */
    s = devhlp(DH_PHYSMAP, (unsigned)(v >> 16), 0x1000, (unsigned)v & 0xF000);
    bar = v & ~0xFFUL;
    if (!s) {
        dputs("  " DRVNAME ": kein Platz zum Einblenden der Register\n");
        return 0;
    }
    v = pci_rd(loc, 4);
    pci_wr(loc, 4, ((unsigned)v & 0xFBFF) | 6, 2);      /* Speicher, Busmaster, INTx */
    return (HWREGS)MK_FP(s, (unsigned)bar & 0xF00);
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned k, c, firq = 0;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  " DRVNAME ": USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    find();
    if (!nctl) {
        dputs("  " DRVNAME ": kein " HCNAME "-Controller gefunden\n");
        return;
    }
    if (!has_opt(r->args, "/NOIRQ")) {
        for (c = 0; c < nctl; c++) {
            if (!ctl_irq[c] || ctl_irq[c] >= 16) {
                firq = 1;
                break;
            }
            for (k = 0; k < c && ctl_irq[k] != ctl_irq[c]; k++)
                ;
            if (k == c && set_irq(ctl_irq[c] | IRQ_SHARE, h_irq)) {
                firq = 1;
                for (k = 0; k < c; k++)
                    unset_irq(ctl_irq[k]);
                break;
            }
        }
        if (firq)
            dputs("  " DRVNAME ": IRQ belegt, Abfragebetrieb\n");
        else
            irq_on = 1;
    }
    for (c = 0; c < nctl; c++)
        hc_start(c);
    r->status = DRV_OK;                 /* auch wenn USBD einen nicht nimmt */
    for (c = 0; c < nctl; c++) {
        hr.version = USB_DDI_VER;
        hr.size = sizeof(hr);
        idc_self(&hr.ent, 0, hc);
        hr.hc = (unsigned char)c;
        hr.nports = ctl[c].nport;
        hr.kind = HCKIND;
        hr.speeds = SPEEDS;
        hr.irq = irq_on ? ctl_irq[c] : 0;
        hr.io = ctl_io[c];
        hr.pci = ctl_pci[c];
        uc.fn = UD_HCREG;
        uc.p = &hr;
        ctl_bus[c] = (unsigned char)IDC(&usbd, &uc);
    }
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned n, k;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_SUSPEND, WHAT, ctl_io[0],
                     irq_on ? ctl_irq[0] : 0, 0xFF, nctl ? ctl_pci[0] : 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:
        for (n = 0; n < nctl; n++)
            hc_stop(n);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* alles neu anmelden             */
        for (n = 0; n < nctl; n++) {
            hc_start(n);
            for (k = 0; k < USBX_NINT; k++)
                is_req[n][k] = 0;
            uc.fn = UD_HCRESET;
            uc.arg = ctl_bus[n];
            IDC(&usbd, &uc);
        }
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}

#endif
