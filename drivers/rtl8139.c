/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - RTL8139.SYS: Realtek RTL8139/8139C/8139C+ (PCI 10ECh:8139h)
 *
 * Seit 6.8 nur noch die Huelle fuer 6.x: Suche, Puffer, IRQ, Anmeldung. Die
 * Karte selbst kennt chip/rtl8139.h (docs/TREIBERKERN.md).
 *
 * Klassischer Betrieb (auch der C+ kennt ihn): Empfang in einen Ring von
 * 8 KB + 16 Byte (WRAP: die Karte schreibt ueber das Ende hinaus weiter,
 * dafuer 1,5 KB Reserve dahinter), Senden ueber vier Puffer zu 1.536 Byte.
 * Beides per Busmaster aus einem DH_DMABUF-Puffer (physisch am Stueck).
 * Im IRQ wird jeder Rahmen einmal in den Platz kopiert, den der Stapel
 * ueber DH_NETRX vergibt (include/net.h). Nachschlagewerk: Datenblatt
 * RTL8139C(L); Verhalten der Nachbildungen in QEMU/86Box nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf des Kernels gibt es nicht -
 * ohne IRQ empfaengt die Karte nur, wenn gesendet wird; fuer Tests),
 * /PROMISC (alle Rahmen annehmen).
 */
#include "drvlib.h"
#define NET_WATCH "RTL8139"
#include "netlib.h"
#include "drvinfo.h"

#include "chip/rtl8139.h"

#define RXK     8                       /* Empfangsring in KB             */

static struct rtl card = { 0, 0, 0, RXK, 0,
    { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF } };
static unsigned irq, ploc, bsel;
static int ifc = -1;
static unsigned irq_on;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[128];

static void card_irq(unsigned n)
{
    uint8_t __far *f;
    (void)n;
    if (!rtl_irq(&card))
        return;
    while ((f = rtl_rx(&card)) != 0) {
        rp.ifc = ifc;
        rp.len = card.len;
        if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
            fmove(MK_FP(rp.sel, rp.off), f, rp.len);
            devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
        } else
            st.rx_drop++;
        rtl_rxdone(&card);
    }
    if (irq_on)
        rtl_unmask(&card, 0);
}

static int card_reset(void)             /* Start, DRV_RESUME -> 0 ok      */
{
    unsigned k;
    rtl_reset(&card);
    for (k = ticks(); !rtl_ready(&card); )
        if ((unsigned)(ticks() - k) > 100)
            return -1;
    return 0;
}

static int restart(void)
{
    int e = card_reset();
    rtl_start(&card);
    if (irq_on)
        rtl_unmask(&card, 0);
    return e;
}

static unsigned card_send(void __far *v)
{
    struct net_pkt __far *p = v;
    uint8_t __far *t;
    if (p->len > 1514)
        return NS_ERR;
    t = rtl_txbuf(&card);
    if (tx_stuck(!t)) {
        rtl_stop(&card);
        restart();
    }
    if (!t)
        return NS_FULL;
    fmove(t, MK_FP(p->sel, p->off), p->len);
    rtl_send(&card, p->len);
    return NS_OK;
}

static unsigned irq_off(void);
#pragma aux irq_off = "pushf" "pop ax" "cli" __value [__ax];
static void irq_restore(unsigned f);
#pragma aux irq_restore = "push ax" "popf" __parm [__ax];

static void set_mode(void)              /* card_irq liest denselben Ring  */
{
    unsigned f = irq_off();
    rtl_mode(&card);
    irq_restore(f);
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        c->result = rtl_link(&card);
        return 0;
    case NC_MCAST:
        hw_mcfilter(card.mar, MK_FP(c->sel, c->off), c->len);
        set_mode();
        return 0;
    case NC_PROMISC:
        card.promisc = c->arg ? 1 : 0;
        set_mode();
        return 0;
    case NC_POLL:
        if (!irq_on)
            card_irq(0);
        return 0;
    case NC_STATS:
        rtl_count(&card);
        st.rx_ok = card.rx_ok - st.rx_drop;
        st.tx_ok = card.tx_ok;
        st.rx_err = card.rx_err;
        st.tx_err = card.tx_err;
        st.tx_coll = card.tx_coll;
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned long v;
    unsigned i, k;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    ploc = pci_find(0x10EC, 0x8139, 0);
    if (ploc == 0xFFFF) {
        dputs("  RTL8139.SYS: keine Realtek RTL8139 gefunden\n");
        return;
    }
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  RTL8139.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    card.io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, card.io, 0x100)) {
        dputs("  RTL8139.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, RTL_BUFSZ(RXK), (unsigned)&card.phys);
    if (!bsel) {
        dputs("  RTL8139.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }
    card.mem = MK_FP(bsel, 0);
    card.promisc = has_opt(r->args, "/PROMISC") ? 1 : 0;

    if (card_reset()) {
        dputs("  RTL8139.SYS: Karte reagiert nicht auf Reset\n");
        return;
    }
    for (i = 0; i < 6; i++)
        reg.mac[i] = rtl_mac(&card, i);
    rtl_start(&card);                       /* MAR: alle, bis der Stapel eine Liste gibt */

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, card_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    if (irq_on)
        rtl_unmask(&card, 0);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_MCAST;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, "RTL8139");
    reg.irq = irq_on ? irq : 0;
    reg.io = card.io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        rtl_stop(&card);
        if (irq_on)
            unset_irq(irq);
        dputs("  RTL8139.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, "  RTL8139 (PCI ");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, card.io, 4);
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k == 3 ? " ung\x81ltig" : "");
    p = scat(p, ", MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, reg.mac[i], 2);
        if (i < 5)
            *p++ = ':';
    }
    k = rtl_link(&card);
    p = scat(p, !(k & 1) ? ", kein Kabel" : k < 0x0A00 ? ", 10 Mbit" : ", 100 Mbit");
    p = scat(p, ", Karte ");
    *p++ = (char)('0' + ifc);
    scat(p, "\n");
    dputs(line);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        NET_INFO(r, DRVB_PCI, DRVF_DMA | DRVF_SUSPEND, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
    case DRV_SUSPEND:                   /* APM: Schlaf (6.6)               */
        rtl_stop(&card);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* wie beim Start                  */
        r->status = restart() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
