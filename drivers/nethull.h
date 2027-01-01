/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gemeinsame Huelle der Netzkarten mit Ringen, deren Kartenkern dem
 * Muster von chip/netring.h folgt (PCNET, TULIP, RHINE, EPIC, DP83815, E1000): Suche,
 * Puffer, IRQ, Anmeldung, Senden, Empfang, Neustart. Ein Treiber legt fest:
 *
 *   NET_WATCH            Name, auch der Datei ("RHINE")
 *   HULL_CARD, X(f)      Typ der Karte, Name der Funktion f im Kern
 *   static unsigned char card_up(void)
 *                        zuruecksetzen und einrichten bis vor den Start -> 0 ok.
 *                        Laeuft auch spaeter (Karte haengt, Aufwachen)
 *   static const char *card_first(req)   ITEXT
 *                        beim Start, die Ports sind bekannt: card_up, Adresse nach
 *                        reg.mac und in die Karte -> Name der Karte, 0 = Fehler
 *                        (gemeldet)
 * und nach Bedarf vor dem Einbinden:
 *   HULL_VENDOR, hull_ids[], HULL_IO     PCI: Hersteller, Kennungen (0 = Ende; die
 *                        gefundene steht in dev), Zahl der Ports, HULL_NONE Meldung
 *   HULL_FIND(r)         statt dessen eigene Suche -> 0 ok (setzt card.io, irq)
 *   HULL_START()         statt X(start)(&card): starten -> 0 ok
 *   HULL_MODE()          statt X(mode)(&card)
 *   HULL_OFF()           nach X(stop), wenn der Treiber geht
 *   HULL_READY()         am Ende von init
 *   HULL_CORK            die Karte kann Rahmen sammeln (cork, X(push), NC_CORK)
 *   HULL_10G             die Karte meldet auch 10 Gbit (NC_LINK 255)
 *   HULL_NOLINK          die Karte kennt die Verbindung nicht
 *   HULL_BUFSZ           Puffergroesse, wenn nicht NR_BUFSZ
 *   HULL_WHERE(p)        Registeradresse in der Startmeldung, wenn es keine
 *                        Ports sind (dann ist card.io unbekannt)
 *
 * Alle Aufrufe laufen auch unter CLI: gewartet wird mit pause().
 */
#ifndef NETHULL_H
#define NETHULL_H
#include "drvlib.h"
#include "netlib.h"
#include "drvinfo.h"

#ifndef HULL_BUFSZ
#define HULL_BUFSZ  NR_BUFSZ
#endif
#ifdef HULL_WHERE
#define HULL_PORT   0
#else
#define HULL_PORT   card.io
#define HULL_WHERE(p)   hex(p, card.io, card.io > 0xFFF ? 4 : 3)
#endif

#define MSG(t)  dputs("  " NET_WATCH ".SYS: " t)

static HULL_CARD card;
static unsigned irq, dev, ploc = 0xFFFF;
static int ifc = -1;
static unsigned irq_on;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[160];                  /* 100 liefen mit /NOIRQ ueber      */

static unsigned irq_off(void);
#pragma aux irq_off = "pushf" "pop ax" "cli" __value [__ax];
static void irq_restore(unsigned f);
#pragma aux irq_restore = "push ax" "popf" __parm [__ax];

/* n Takte zu 10 ms; ohne Interrupts steht der Takt, dann ueber Port 61h */
static void pause(unsigned n)
{
    unsigned t = ticks(), k;
    if (tx_if()) {
        while ((unsigned)(ticks() - t) <= n)
            ;
        return;
    }
    while (n--)
        for (k = 0; k < 10000; k++)
            (void)inp(0x61);
}

static unsigned char card_up(void);

static unsigned char hull_start(void)
{
#ifdef HULL_START
    return HULL_START();
#else
    X(start)(&card);
    return 0;
#endif
}

static unsigned char restart(void)
{
    unsigned char e;
    unsigned f = irq_off();
    X(stop)(&card);
    irq_restore(f);
    e = card_up();
    if (!e)
        e = hull_start();
    if (!e && irq_on)
        X(unmask)(&card, 0);
    return e;
}

static void card_irq(unsigned n)
{
    uint8_t __far *f;
    (void)n;
    if (!X(irq)(&card))
        return;
    while ((f = X(rx)(&card)) != 0) {
        rp.ifc = ifc;
        rp.len = card.r.len;
        if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
            fmove(MK_FP(rp.sel, rp.off), f, rp.len);
            devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
        } else
            st.rx_drop++;
        X(rxdone)(&card);
    }
    X(more)(&card);
    if (irq_on)
        X(unmask)(&card, 0);
}

static unsigned card_send(void __far *v)
{
    struct net_pkt __far *p = v;
    uint8_t __far *t;
    unsigned f;
    if (p->len > 1514)
        return NS_ERR;
    f = irq_off();                      /* den Ring raeumt auch der IRQ   */
    t = X(txbuf)(&card);
    if (t) {
        fmove(t, MK_FP(p->sel, p->off), p->len);
        X(send)(&card, p->len);
    }
    irq_restore(f);
    if (tx_stuck(!t))
        restart();
    return t ? NS_OK : NS_FULL;
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned f;
    switch (c->cmd) {
    case NC_LINK:
        f = irq_off();
        c->result = X(link)(&card);
        irq_restore(f);
        return 0;
    case NC_MCAST:                      /* alle kommen durch              */
        return 0;
    case NC_PROMISC:
        f = irq_off();
        card.promisc = c->arg ? 1 : 0;
#ifdef HULL_MODE
        HULL_MODE();
#else
        X(mode)(&card);
#endif
        irq_restore(f);
        return 0;
#ifdef HULL_CORK
    case NC_CORK:
        card.cork = (uint8_t)c->arg;
        if (!card.cork) {
            f = irq_off();
            X(push)(&card);
            irq_restore(f);
        }
        return 0;
#endif
    case NC_POLL:
        if (!irq_on)
            card_irq(0);
        return 0;
    case NC_STATS:
        f = irq_off();
        X(count)(&card);
        st.rx_ok = card.r.rx_ok - st.rx_drop;
        st.tx_ok = card.r.tx_ok;
        st.rx_err = card.r.rx_err;
        st.tx_err = card.r.tx_err;
        st.tx_coll = card.r.tx_coll;
        /* ohne Puffer verloren zaehlt als verworfen, wie in /proc/net/dev */
        st.rx_drop += card.r.rx_miss;
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        st.rx_drop -= card.r.rx_miss;
        irq_restore(f);
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const char *card_first(struct drv_req __far *r);

#ifndef HULL_FIND
#define HULL_FIND hull_pci
static int hull_pci(struct drv_req __far *r)
{
    unsigned long v;
    unsigned i;
    (void)r;
    for (i = 0; ; i++) {
        dev = hull_ids[i];
        if (!dev) {
            MSG(HULL_NONE);
            return -1;
        }
        if ((ploc = pci_find(HULL_VENDOR, dev, 0)) != 0xFFFF)
            break;
    }
    v = pci_rd(ploc, 0x10);
    if (!(v & 1)) {
        MSG("BAR 0 ist kein I/O-Bereich\n");
        return -1;
    }
    card.io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, card.io, HULL_IO)) {
        MSG("Ports geh\x94ren schon einem anderen Treiber\n");
        return -1;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    return 0;
}
#endif

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char *nm;
    unsigned i, k, bsel;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (HULL_FIND(r))
        return;
    bsel = devhlp(DH_DMABUF, 0, HULL_BUFSZ, (unsigned)&card.r.phys);
    if (!bsel) {
        MSG("kein Speicher f\x81r die Puffer\n");
        return;
    }
    card.r.mem = MK_FP(bsel, 0);
    card.promisc = has_opt(r->args, "/PROMISC") ? 1 : 0;
    nm = card_first(r);
    if (!nm)
        return;
    if (hull_start()) {
        X(stop)(&card);
#ifdef HULL_OFF
        HULL_OFF();
#endif
        MSG("Karte l\x84uft nicht an\n");
        return;
    }

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 :
        set_irq(ploc != 0xFFFF ? irq | IRQ_SHARE : irq, card_irq) ? 1 : 0) : 3;
    irq_on = k == 0;

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
#ifdef HULL_CORK
    reg.features = NF_ALLMULTI | NF_CORK;
#else
    reg.features = NF_ALLMULTI;
#endif
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, HULL_NAME);
    reg.irq = irq_on ? irq : 0;
    reg.io = HULL_PORT;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        X(stop)(&card);
#ifdef HULL_OFF
        HULL_OFF();
#endif
        if (irq_on)
            unset_irq(irq);
        MSG("kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }
    if (irq_on)
        X(unmask)(&card, 0);

    p = scat(line, "  ");
    p = scat(p, nm);
    if (ploc != 0xFFFF) {
        p = scat(p, " (");
        p = hex(p, ploc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (ploc >> 3) & 31, 2);
        p = scat(p, ")");
    }
    p = scat(p, " an ");
    p = HULL_WHERE(p);
    p = scat(p, "h, IRQ ");
    if (irq)
        p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k != 3 ? "" :
                ploc != 0xFFFF ? " ung\x81ltig" : " nicht gefunden (/I:n)");
#ifdef HULL_DMA
    if (HULL_DMA < 8) {
        p = scat(p, ", DMA ");
        p = udec(p, HULL_DMA);
    }
#endif
    p = scat(p, ", MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, reg.mac[i], 2);
        if (i < 5)
            *p++ = ':';
    }
#ifndef HULL_NOLINK
    k = X(link)(&card);
    p = scat(p, !(k & 1) ? ", kein Kabel" : k < 0x0A00 ? ", 10 Mbit" :
                k < 0x6400 ? ", 100 Mbit" :
#ifdef HULL_10G
                k >= 0xFF00U ? ", 10 Gbit" :
#endif
                ", 1 Gbit");
#endif
    p = scat(p, ", Karte ");
    *p++ = (char)('0' + ifc);
    scat(p, "\n");
    dputs(line);
#ifdef HULL_READY
    HULL_READY();
#endif
    r->status = DRV_OK;
}

/* Adresse nach reg.mac; keine brauchbare -> 0 */
static unsigned mac_ok(void)
{
    unsigned i, o = 0;
    for (i = 0; i < 6; i++)
        o |= reg.mac[i];
    return o && !(reg.mac[0] & 1);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        NET_INFO(r, ploc != 0xFFFF ? DRVB_PCI : DRVB_ISA, DRVF_DMA | DRVF_SUSPEND, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
#ifdef HULL_OFF
        X(stop)(&card);
        HULL_OFF();
        r->status = DRV_OK;
        break;
#endif
    case DRV_SUSPEND:                   /* APM: Schlaf                     */
        X(stop)(&card);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* wie beim Start                  */
        r->status = restart() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}

#endif
