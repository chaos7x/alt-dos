/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - E100.SYS: Intel PRO/100 (8255x) - 82557, 82558, 82559,
 * 82559ER, 82550/82551 und die 82562-Netzteile der ICH-Chipsaetze
 * (PCI 8086h:1229h, 1209h, 1029h/1030h, 103xh, 105xh, 106xh, 109xh,
 * 2449h, 2459h, 245Dh, 27DCh).
 *
 * Seit 6.8 nur noch die Huelle fuer 6.x: Suche, Puffer, IRQ, Anmeldung. Die
 * Karte selbst kennt chip/e100.h (docs/TREIBERKERN.md): 16 Empfangs- und
 * 8 Befehlsbloecke zu je 1.536 Byte in einem DH_DMABUF-Puffer.
 * Mehrfachempfang: alle (NF_ALLMULTI).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#define NET_WATCH "E100"
#include "netlib.h"
#include "drvinfo.h"

unsigned irq_save(void);
#pragma aux irq_save = "pushf" "pop ax" "cli" __value [__ax];
void irq_rest(unsigned f);
#pragma aux irq_rest = "push ax" "popf" __parm [__ax];

#define HW_ITEXT                        /* EEPROM nur beim ersten Mal      */
#include "chip/e100.h"

#define NRX      16                     /* Empfangsbloecke                 */

static struct e100 card;
static unsigned irq, ploc, dev, bsel, rev;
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
    if (!e100_irq(&card))
        return;
    while ((f = e100_rx(&card)) != 0) {
        rp.ifc = ifc;
        rp.len = card.len;
        if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
            fmove(MK_FP(rp.sel, rp.off), f, rp.len);
            devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
        } else
            st.rx_drop++;
        e100_rxdone(&card);
    }
    if (irq_on)
        e100_unmask(&card);
    else
        e100_poll(&card);
}

static unsigned char awake = 1;

static int card_reset(void)             /* Start, DRV_RESUME -> 0 ok      */
{
    unsigned k = ticks(), n;
    e100_reset(&card);
    while ((unsigned)(ticks() - k) < 2)
        ;
    while ((n = e100_step(&card)) == E100_WAIT)
        if ((unsigned)(ticks() - k) > 100)
            return E100_FAIL;
    return n;
}

static int restart(void)
{
    int e = card_reset();
    awake = 1;
    if (irq_on)
        e100_unmask(&card);
    return e;
}

static unsigned poll(void __far *v)     /* 82557: alle zwei Sekunden      */
{
    unsigned f = irq_save();
    (void)v;
    if (awake)
        e100_mcast(&card);
    irq_rest(f);
    return 0;
}

static unsigned card_send(void __far *v)
{
    struct net_pkt __far *p = v;
    uint8_t __far *t;
    unsigned f;
    if (p->len > 1514)
        return NS_ERR;
    f = irq_save();
    t = e100_txbuf(&card);
    if (t) {
        fmove(t, MK_FP(p->sel, p->off), p->len);
        e100_send(&card, p->len);
    }
    irq_rest(f);
    if (tx_stuck(!t)) {
        e100_stop(&card);
        restart();
    }
    return t ? NS_OK : NS_FULL;
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned f, i;
    switch (c->cmd) {
    case NC_LINK:
        c->result = e100_link(&card);
        return 0;
    case NC_MCAST:                      /* alle Mehrfachen kommen durch    */
        return 0;
    case NC_PROMISC:
        f = irq_save();
        card.promisc = c->arg ? 1 : 0;
        i = e100_config(&card);
        irq_rest(f);
        return !i;
    case NC_POLL:
        if (!irq_on)
            card_irq(0);
        return 0;
    case NC_STATS:
        st.rx_ok = card.rx_ok - st.rx_drop;
        st.tx_ok = card.tx_ok;
        st.rx_err = card.rx_err;
        st.tx_err = card.tx_err;
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = {
    0x1229, 0x1209, 0x1029, 0x1030, 0x1031, 0x1032, 0x1033, 0x1034,
    0x1038, 0x1039, 0x103A, 0x103B, 0x103C, 0x103D, 0x103E, 0x1050,
    0x1051, 0x1059, 0x1064, 0x1065, 0x1066, 0x1067, 0x1068, 0x1069,
    0x106A, 0x106B, 0x1091, 0x1092, 0x1093, 0x1094, 0x1095, 0x2449,
    0x2459, 0x245D, 0x27DC, 0
};

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned long v;
    unsigned i, k;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i++)
        if ((ploc = pci_find(0x8086, ids[i], 0)) != 0xFFFF)
            break;
    if (!ids[i]) {
        dputs("  E100.SYS: keine Intel PRO/100 (8255x) gefunden\n");
        return;
    }
    dev = ids[i];
    rev = (unsigned)pci_rd(ploc, 0x08) & 0xFF;
    v = pci_rd(ploc, 0x14);             /* BAR 1: I/O                      */
    if (!(v & 1)) {
        dputs("  E100.SYS: BAR 1 ist kein I/O-Bereich\n");
        return;
    }
    card.io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, card.io, 0x20)) {
        dputs("  E100.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, E100_BUFSZ(NRX), (unsigned)&card.phys);
    if (!bsel) {
        dputs("  E100.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }
    card.mem = MK_FP(bsel, 0);
    card.nrx = NRX;
    card.promisc = has_opt(r->args, "/PROMISC") ? 1 : 0;

    e100_reset(&card);
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    if (!e100_eeprom(&card)) {
        dputs("  E100.SYS: keine g\x81ltige MAC im EEPROM\n");
        return;
    }
    if (card_reset()) {
        dputs("  E100.SYS: Karte nimmt die Einstellungen nicht an\n");
        return;
    }
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, card_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    if (irq_on)
        e100_unmask(&card);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, "E100");
    reg.irq = irq_on ? irq : 0;
    reg.io = card.io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        e100_stop(&card);
        if (irq_on)
            unset_irq(irq);
        dputs("  E100.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    if (rev < 4 && dev == 0x1229)
        devhlp(DH_POLL, 0, fent(2, poll), 200);
    p = scat(line, "  i");
    p = scat(p, dev == 0x1209 ? "82559ER" : dev != 0x1229 ? "82562 (ICH)" :
                rev < 4 ? "82557" : rev < 6 ? "82558" : rev < 12 ? "82559" :
                "82550/82551");
    p = scat(p, " (");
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
    k = e100_link(&card);
    p = scat(p, !(k & 1) ? ", kein Kabel" : k >> 8 == 10 ? ", 100 Mbit" : ", 10 Mbit");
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
        awake = 0;
        if (r->cmd == DRV_DEINIT && rev < 4)
            devhlp(DH_POLL, 0, 0, 0);
        e100_stop(&card);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* wie beim Start                  */
        pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 0x0005, 2);
        r->status = restart() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
