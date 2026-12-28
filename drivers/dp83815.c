/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DP83815.SYS: National Semiconductor DP83815/DP83816
 * "MacPhyter" (PCI 100Bh:0020h) - Netgear FA311/FA312 und viele Boards.
 *
 * Register ueber den I/O-Bereich (BAR 0, 256 Byte, 32 Bit). Deskriptoren
 * zu 12 Byte (Verweis, CMDSTS, Puffer; hier je 16 Byte Platz) als Ring,
 * 16 Empfangs- und 8 Sendepuffer zu 1.536 Byte in einem DH_DMABUF-
 * Puffer. OWN ist beim Empfang umgekehrt: 1 = fertig fuer den Treiber.
 * Laeuft der Empfang leer, geht er in den Leerlauf (RxIdle) - der Treiber
 * gibt danach die Puffer zurueck und schaltet ihn wieder ein (RxOn).
 * Das Statusregister loescht sich beim Lesen. MAC: der Chip laedt sie
 * aus dem EEPROM in den Adressfilter (RFCR/RFDR 0, 2, 4). Mehrfach-
 * empfang: alle (RFCR.AAM, NF_ALLMULTI). Verbindung aus CFG (LNKSTS,
 * SPEED100, FDUP) des eingebauten PHY.
 * Nachschlagewerk: National "DP83815 10/100 Mb/s Integrated PCI Ethernet
 * Media Access Controller and Physical Layer" Datenblatt; Nachbildung in
 * 86Box nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#define NET_WATCH "DP83815"
#include "netlib.h"
#include "drvinfo.h"

unsigned irq_save(void);
#pragma aux irq_save = "pushf" "pop ax" "cli" __value [__ax];
void irq_rest(unsigned f);
#pragma aux irq_rest = "push ax" "popf" __parm [__ax];
unsigned long inl(unsigned port);
#pragma aux inl = "in eax,dx" "mov edx,eax" "shr edx,16" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];

#define CR      0x00
#define CFG     0x04
#define ISR     0x10                    /* loescht sich beim Lesen         */
#define IMR     0x14
#define IER     0x18
#define TXDP    0x20
#define TXCFG   0x24
#define RXDP    0x30
#define RXCFG   0x34
#define CLKRUN  0x3C
#define RFCR    0x48
#define RFDR    0x4C
#define SRR     0x58
#define PGSEL   0xCC                    /* 1 = die vier folgenden (PHY)   */
#define PMDCSR  0xE4
#define DSPCFG  0xF4
#define SDCFG   0xF8
#define TSTDAT  0xFC
#define DSP_COEF 0x1000                 /* Koeffizient in TSTDAT zeigen   */
#define DSP_LOCK 0x0020                 /* ihn festhalten                 */

#define CR_TXE  0x0001
#define CR_RXE  0x0004
#define CR_RST  0x0100

#define I_RXOK  0x0001
#define I_RXERR 0x0004
#define I_RXIDL 0x0010
#define I_RXORN 0x0020
#define I_TXOK  0x0040
#define I_TXERR 0x0100
#define I_TXURN 0x0400
#define I_RXANY (I_RXOK | I_RXERR | I_RXIDL | I_RXORN)
#define I_TXANY (I_TXOK | I_TXERR | I_TXURN)
#define I_ALL   (I_RXANY | I_TXANY)

/* RFCR (oberes Wort): RFEN, AAB, AAM, APM; AAU = alle Einzeladressen */
#define RF_VAL  0xE800
#define RF_AAU  0x1000

#define OWN_HI  0x8000                  /* CMDSTS Bit 31 (oberes Wort)     */
#define OK_HI   0x0800                  /* Bit 27                          */
#define MORE_HI 0x4000                  /* Bit 30                          */

#define NRX     16
#define NTX     8
#define BSZ     1536
#define O_RD    0
#define O_TD    (NRX * 16)
#define O_RB    512
#define O_TB    (O_RB + NRX * BSZ)
#define BUFSZ   (O_TB + NTX * BSZ)      /* 37.376 Byte                     */

struct desc {
    unsigned long link;
    unsigned cs_lo, cs_hi;              /* CMDSTS                          */
    unsigned long buf;
    unsigned long pad;
};

static unsigned io, irq, ploc;
static unsigned bsel;
static unsigned long bphys;
static unsigned rxcur, txhead, txtail, txn;
static int ifc = -1;
static unsigned irq_on, rfcr;
static unsigned txd = 2;                /* Sendeschwelle in 32 Byte        */
static unsigned srr, dsp;               /* Chipstand; erwartetes DSPCFG    */
static unsigned char intphy, linked;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[100];

static struct desc __far *RD(unsigned i) { return MK_FP(bsel, O_RD + i * 16); }
static struct desc __far *TD(unsigned i) { return MK_FP(bsel, O_TD + i * 16); }
static void wr32(unsigned r, unsigned long v) { outl(io + r, (unsigned)v, (unsigned)(v >> 16)); }

static void rx(void)
{
    struct desc __far *d;
    unsigned k, len;

    for (k = 0; k < NRX; k++) {
        d = RD(rxcur);
        if (!(d->cs_hi & OWN_HI))       /* noch nicht gefuellt             */
            break;
        len = (d->cs_lo & 0x0FFF) - 4;  /* ohne CRC                        */
        if ((d->cs_hi & (OK_HI | MORE_HI)) == OK_HI && len >= 14 && len <= 1514) {
            rp.ifc = ifc;
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                fmove(MK_FP(rp.sel, rp.off), MK_FP(bsel, O_RB + rxcur * BSZ), len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        } else
            st.rx_err++;
        d->cs_lo = BSZ;
        d->cs_hi = 0;                   /* wieder dem Chip                 */
        rxcur = (rxcur + 1) % NRX;
    }
    outl(io + CR, CR_RXE, 0);           /* falls er im Leerlauf stand      */
}

static void reap(void)
{
    struct desc __far *d;
    while (txn) {
        d = TD(txhead);
        if (d->cs_hi & OWN_HI)
            break;
        if (d->cs_hi & OK_HI)
            st.tx_ok++;
        else
            st.tx_err++;
        txhead = (txhead + 1) % NTX;
        txn--;
    }
}

static void n_irq(unsigned n)
{
    unsigned s, k;
    (void)n;
    for (k = 0; k < 16; k++) {
        s = (unsigned)inl(io + ISR);    /* liest und loescht               */
        if (!(s & I_ALL))
            break;
        if (s & I_RXANY)
            rx();
        if (s & I_TXANY)
            reap();
        if (s & I_TXURN) {              /* Unterlauf: der Bus kam nicht   */
            if (txd < 1472 / 32) {      /* nach, spaeter anfangen         */
                txd += 2;
                wr32(TXCFG, 0x10D01000UL | txd);
            }
            outl(io + CR, CR_TXE, 0);
        }
    }
}

/* Ringe leeren, Register setzen (nach dem Reset) */
static void setup(void)
{
    struct desc __far *d;
    unsigned i;

    for (i = 0; i < NRX; i++) {
        d = RD(i);
        d->link = bphys + O_RD + (unsigned)(((i + 1) % NRX) * 16);
        d->buf = bphys + O_RB + (unsigned)(i * BSZ);
        d->cs_lo = BSZ;
        d->cs_hi = 0;
    }
    for (i = 0; i < NTX; i++) {
        d = TD(i);
        d->link = bphys + O_TD + (unsigned)(((i + 1) % NTX) * 16);
        d->buf = bphys + O_TB + (unsigned)(i * BSZ);
        d->cs_lo = d->cs_hi = 0;
    }
    rxcur = txhead = txtail = txn = 0;
    wr32(RXDP, bphys + O_RD);
    wr32(TXDP, bphys + O_TD);
    wr32(TXCFG, 0x10D01000UL | txd);    /* Auffuellen, DMA 256, Schwellen  */
    wr32(RXCFG, 0x00500020UL);          /* DMA 256, Schwelle               */
    outl(io + RFCR, 0, rfcr);
}

static void go(void)
{
    (void)inl(io + ISR);
    outl(io + IMR, irq_on ? I_ALL : 0, 0);
    outl(io + IER, irq_on ? 1 : 0, 0);
    outl(io + CR, CR_RXE, 0);
}

/* PHY im Chip so einstellen, wie es das Datenblatt fuer 100 Mbit empfiehlt;
   DSPCFG dient danach als Merker: aendert es sich von selbst, hat sich das
   PHY zurueckgesetzt */
static void phy_init(void)
{
    unsigned k;
    intphy = !((unsigned)inl(io + CFG) & 0x1000);
    linked = 0;
    if (!intphy)
        return;
    for (k = 0; k < 500; k++) {         /* nimmt es erst nach einer Weile */
        outw(io + PGSEL, 1);
        outw(io + PMDCSR, 0x189C);
        outw(io + TSTDAT, 0);
        dsp = srr <= 0x0302 ? 0x5040 : inw(io + DSPCFG) | DSP_COEF;
        outw(io + DSPCFG, dsp);
        outw(io + SDCFG, 0x008C);
        outw(io + PGSEL, 0);
        (void)inl(io + CFG);
        outw(io + PGSEL, 1);
        dsp = inw(io + DSPCFG) == dsp ? dsp : 0;
        outw(io + PGSEL, 0);
        if (dsp)
            return;
    }
    intphy = 0;                         /* antwortet nicht: lassen        */
}

/* 100 Mbit an kurzem Kabel: der Entzerrer (bis Stand DP83816 A4) kann sich
   falsch einstellen, dann hagelt es Pruefsummenfehler. Wert aus dem Bereich,
   den National nennt, ersetzen und festhalten, bis das Kabel abgezogen wird */
static void cable(unsigned on)
{
    unsigned c;
    if (srr >= 0x0505)
        return;
    outw(io + PGSEL, 1);
    if (!on) {
        dsp = inw(io + DSPCFG) & ~DSP_LOCK;
        outw(io + DSPCFG, dsp);
    } else if ((unsigned)(inl(io + CFG) >> 16) & 0x4000) {
        c = inw(io + TSTDAT) & 0xFF;
        if (c < 0x80 || c >= 0xD8) {
            outw(io + TSTDAT, 0xE8);
            dsp = inw(io + DSPCFG) | DSP_LOCK;
            outw(io + DSPCFG, dsp);
        }
    }
    outw(io + PGSEL, 0);
}

static void restart(void)
{
    unsigned i, k;
    outl(io + IER, 0, 0);
    outl(io + CR, CR_RST, 0);
    for (k = 0; k < 30000 && (inl(io + CR) & CR_RST); k++)
        ;
    outl(io + CLKRUN, 0, 0);
    for (i = 0; i < 3; i++) {           /* die MAC ist damit weg          */
        outl(io + RFCR, i * 2, 0);
        outl(io + RFDR, reg.mac[2 * i] | (unsigned)reg.mac[2 * i + 1] << 8, 0);
    }
    phy_init();
    setup();
    go();
}

static unsigned poll(void __far *v)     /* Nachlauf, jede Sekunde         */
{
    unsigned k, f;
    (void)v;
    if (!intphy)
        return 0;
    f = irq_save();
    outw(io + PGSEL, 1);
    k = inw(io + DSPCFG);
    outw(io + PGSEL, 0);
    if (k != dsp)
        restart();
    k = (unsigned)(inl(io + CFG) >> 16) & 0x8000 ? 1 : 0;
    if (k != linked) {
        linked = (unsigned char)k;
        cable(k);
    }
    irq_rest(f);
    return 0;
}

static unsigned n_send(void __far *v)
{
    struct net_pkt __far *p = v;
    struct desc __far *d;
    unsigned char __far *b;
    unsigned len = p->len, i, f;

    if (len > 1514)
        return NS_ERR;
    f = irq_save();
    if (txn >= NTX)
        reap();
    if (txn >= NTX) {
        irq_rest(f);
        if (tx_stuck(1))
            restart();
        return NS_FULL;
    }
    (void)tx_stuck(0);
    i = txtail;
    b = MK_FP(bsel, O_TB + i * BSZ);
    fmove(b, MK_FP(p->sel, p->off), len);
    while (len < 60)
        b[len++] = 0;
    d = TD(i);
    d->cs_lo = len;
    d->cs_hi = OWN_HI;
    txtail = (txtail + 1) % NTX;
    txn++;
    outl(io + CR, CR_TXE, 0);
    irq_rest(f);
    return NS_OK;
}

static unsigned link_state(void)
{
    unsigned c = (unsigned)(inl(io + CFG) >> 16);
    return (c & 0x8000 ? 1 : 0) | (c & 0x2000 ? 2 : 0) | (c & 0x4000 ? 10 : 1) << 8;
}

static unsigned n_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        c->result = link_state();
        return 0;
    case NC_MCAST:
        return 0;
    case NC_PROMISC:
        rfcr = c->arg ? RF_VAL | RF_AAU : RF_VAL;
        outl(io + RFCR, 0, rfcr);
        return 0;
    case NC_POLL:
        if (!irq_on)
            n_irq(0);
        return 0;
    case NC_STATS:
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
    ploc = pci_find(0x100B, 0x0020, 0);
    if (ploc == 0xFFFF) {
        dputs("  DP83815.SYS: keine NatSemi DP83815/816 gefunden\n");
        return;
    }
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  DP83815.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, 0x100)) {
        dputs("  DP83815.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x44);             /* Energie: D0                     */
    if (v & 3)
        pci_wr(ploc, 0x44, v & ~3UL, 2);
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs("  DP83815.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }

    outl(io + IER, 0, 0);
    outl(io + CR, CR_RST, 0);           /* Software-Reset                  */
    for (k = ticks(); inl(io + CR) & CR_RST; )
        if ((unsigned)(ticks() - k) > 50) {
            dputs("  DP83815.SYS: Karte reagiert nicht auf Reset\n");
            return;
        }
    outl(io + CLKRUN, 0, 0);            /* PME aus                         */
    for (i = 0; i < 3; i++) {           /* MAC aus dem Adressfilter        */
        outl(io + RFCR, i * 2, 0);
        k = (unsigned)inl(io + RFDR);
        reg.mac[2 * i] = (unsigned char)k;
        reg.mac[2 * i + 1] = (unsigned char)(k >> 8);
    }
    if ((reg.mac[0] & 1) || !(reg.mac[0] | reg.mac[1] | reg.mac[2] |
                              reg.mac[3] | reg.mac[4] | reg.mac[5])) {
        dputs("  DP83815.SYS: keine g\x81ltige MAC im EEPROM\n");
        return;
    }

    rfcr = has_opt(r->args, "/PROMISC") ? RF_VAL | RF_AAU : RF_VAL;
    srr = (unsigned)inl(io + SRR);
    phy_init();
    setup();

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, n_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    go();

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, n_send);
    reg.ctl_off = fent(1, n_ctl);
    scat(reg.name, "DP83815");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        outl(io + IER, 0, 0);
        outl(io + CR, 0x000A, 0);       /* RxOff, TxOff                    */
        if (irq_on)
            unset_irq(irq);
        dputs("  DP83815.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    if (intphy)
        devhlp(DH_POLL, 0, fent(2, poll), 100);
    p = scat(line, "  NS DP83815 (");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k == 3 ? " ung\x81ltig" : "");
    p = scat(p, ", MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, reg.mac[i], 2);
        if (i < 5)
            *p++ = ':';
    }
    k = link_state();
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
        NET_INFO(r, DRVB_PCI, DRVF_DMA, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        devhlp(DH_POLL, 0, 0, 0);
        outl(io + IER, 0, 0);
        outl(io + CR, 0x000A, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
