/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - EPIC.SYS: SMC EtherPower II - SMC 83C170 "EPIC/100" und
 * 83C175 "EPIC/C" (PCI 10B8h:0005h, 0006h).
 *
 * Register ueber den I/O-Bereich (BAR 0, 256 Byte, 32 Bit). Deskriptoren
 * zu 16 Byte (Status mit OWN in Bit 15 und Laenge oben, Puffer, Puffer-
 * laenge, naechster) als Ring, 16 Empfangs- und 8 Sendepuffer zu 1.536
 * Byte in einem DH_DMABUF-Puffer. MAC: der Chip laedt sie beim Start aus
 * dem EEPROM nach LAN0-2. Mehrfachempfang: alle (RXCON, NF_ALLMULTI).
 * Verbindung ueber das MII (erstes antwortendes PHY).
 * Nachschlagewerk: SMC "EPIC/100 83C170" Datenblatt; Nachbildung in 86Box
 * nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#define NET_WATCH "EPIC"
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

#define COMMAND 0x00
#define INTSTAT 0x04
#define INTMASK 0x08
#define GENCTL  0x0C
#define TEST1   0x1C
#define MIICTRL 0x30
#define MIIDATA 0x34
#define LAN0    0x40
#define MC0     0x50
#define RXCON   0x60
#define TXCON   0x70
#define PRCDAR  0x84
#define PTCDAR  0xC4

#define C_STARTRX  0x02
#define C_TXQUEUED 0x04
#define C_RXQUEUED 0x08
#define C_TXUGO    0x80                 /* weiter nach Unterlauf           */

#define I_RXDONE  0x0001
#define I_RXFULL  0x0004
#define I_RXOVF   0x0008
#define I_RXERR   0x0010
#define I_TXDONE  0x0020
#define I_TXUNDER 0x0100
#define I_PCIERR  0x1000
#define I_RXANY   (I_RXDONE | I_RXFULL | I_RXOVF | I_RXERR)
#define I_ALL     (I_RXANY | I_TXDONE | I_TXUNDER | I_PCIERR)

#define RX_VAL  0x0C                    /* Rundruf, alle Mehrfachen        */
#define RX_PROM 0x20

#define OWN     0x8000

#define NRX     16
#define NTX     8
#define BSZ     1536
#define O_RD    0
#define O_TD    (NRX * 16)
#define O_RB    512
#define O_TB    (O_RB + NRX * BSZ)
#define BUFSZ   (O_TB + NTX * BSZ)      /* 37.376 Byte                     */

struct desc {
    unsigned st, len;                   /* Status (Bit 15 OWN), Laenge     */
    unsigned long buf;
    unsigned long blen;                 /* Pufferlaenge (Senden: Steuerung) */
    unsigned long next;
};

static unsigned io, irq, ploc, dev, phy;
static unsigned bsel;
static unsigned long bphys;
static unsigned rxcur, txhead, txtail, txn;
static int ifc = -1;
static unsigned irq_on, rxcon;
static unsigned txcon = 0x79;           /* Halbduplex, Wiederholungen, Bit 0
                                           senden, bevor alles da ist      */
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
        if (d->st & OWN)
            break;
        len = (d->len & 0x7FFF) - 4;    /* ohne CRC                        */
        if ((d->st & 0x2007) == 1 && len >= 14 && len <= 1514) {
            rp.ifc = ifc;               /* heil, keine Fehlerbits          */
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                fmove(MK_FP(rp.sel, rp.off), MK_FP(bsel, O_RB + rxcur * BSZ), len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        } else
            st.rx_err++;
        d->len = 0;
        d->blen = BSZ;
        d->st = OWN;
        rxcur = (rxcur + 1) % NRX;
    }
    outl(io + COMMAND, C_STARTRX | C_RXQUEUED, 0);
}

static void reap(void)
{
    struct desc __far *d;
    while (txn) {
        d = TD(txhead);
        if (d->st & OWN)
            break;
        if (d->st & 1)                  /* Senden ging gut                 */
            st.tx_ok++;
        else
            st.tx_err++;
        txhead = (txhead + 1) % NTX;
        txn--;
    }
}

static void e_irq(unsigned n)
{
    unsigned long s;
    unsigned k;
    (void)n;
    for (k = 0; k < 16; k++) {
        s = inl(io + INTSTAT);
        if (!((unsigned)s & I_ALL))
            break;
        wr32(INTSTAT, s & 0x7FFFFUL);
        if ((unsigned)s & I_RXANY)
            rx();
        if ((unsigned)s & (I_TXDONE | I_TXUNDER))
            reap();
        if ((unsigned)s & I_TXUNDER) {  /* PCI-Bus zu langsam: ab jetzt   */
            txcon = 0x78;               /* erst den ganzen Rahmen holen   */
            outl(io + TXCON, txcon, 0);
            outl(io + COMMAND, C_TXUGO, 0);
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
        d->buf = bphys + O_RB + (unsigned)(i * BSZ);
        d->next = bphys + O_RD + (unsigned)(((i + 1) % NRX) * 16);
        d->blen = BSZ;
        d->len = 0;
        d->st = OWN;
    }
    for (i = 0; i < NTX; i++) {
        d = TD(i);
        d->buf = bphys + O_TB + (unsigned)(i * BSZ);
        d->next = bphys + O_TD + (unsigned)(((i + 1) % NTX) * 16);
        d->blen = 0;
        d->len = d->st = 0;
    }
    rxcur = txhead = txtail = txn = 0;
    wr32(PRCDAR, bphys + O_RD);
    wr32(PTCDAR, bphys + O_TD);
    for (i = 0; i < 4; i++)
        outl(io + MC0 + i * 4, 0xFFFF, 0);
    outl(io + RXCON, rxcon, 0);
    outl(io + TXCON, txcon, 0);
}

static void go(void)                    /* Interrupts und Empfang an       */
{
    outl(io + INTSTAT, 0xFFFF, 7);
    outl(io + INTMASK, irq_on ? I_ALL : 0, 0);
    outl(io + GENCTL, irq_on ? 0x0412 : 0x0410, 0);
    outl(io + COMMAND, C_STARTRX | C_RXQUEUED, 0);
}

static void restart(void)
{
    unsigned i, k;
    outl(io + INTMASK, 0, 0);
    outl(io + GENCTL, 0x4001, 0);       /* Software-Reset                  */
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    outl(io + INTMASK, 0, 0);
    outl(io + TEST1, 0x0008, 0);
    for (i = 0; i < 3; i++)             /* die MAC ist damit weg           */
        outl(io + LAN0 + i * 4, reg.mac[2 * i] | (unsigned)reg.mac[2 * i + 1] << 8, 0);
    setup();
    go();
}

static unsigned e_send(void __far *v)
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
    d->blen = 0x00140000UL | len;       /* letztes Stueck, Interrupt       */
    d->len = len;
    d->st = OWN;
    txtail = (txtail + 1) % NTX;
    txn++;
    outl(io + COMMAND, C_TXQUEUED, 0);
    irq_rest(f);
    return NS_OK;
}

static unsigned mii(unsigned a, unsigned r)
{
    unsigned k;
    outl(io + MIICTRL, a << 9 | r << 4 | 1, 0);         /* Lesen           */
    for (k = 0; k < 5000 && (inp(io + MIICTRL) & 1); k++)
        ;
    return inw(io + MIIDATA);
}

static unsigned link_state(void)
{
    unsigned s, a;
    if (!phy)
        return 1 | 10 << 8;             /* kein PHY gefunden: annehmen     */
    (void)mii(phy, 1);
    s = mii(phy, 1);
    a = mii(phy, 4) & mii(phy, 5);
    return (s & 4 ? 1 : 0) | (a & 0x140 ? 2 : 0) | (a & 0x180 || !a ? 10 : 1) << 8;
}

static unsigned e_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        c->result = link_state();
        return 0;
    case NC_MCAST:
        return 0;
    case NC_PROMISC:
        rxcon = c->arg ? RX_VAL | RX_PROM : RX_VAL;
        outl(io + RXCON, rxcon, 0);
        return 0;
    case NC_POLL:
        if (!irq_on)
            e_irq(0);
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
    if ((ploc = pci_find(0x10B8, 0x0005, 0)) != 0xFFFF)
        dev = 0x0005;
    else if ((ploc = pci_find(0x10B8, 0x0006, 0)) != 0xFFFF)
        dev = 0x0006;
    else {
        dputs("  EPIC.SYS: keine SMC EPIC/100 (83C170/175) gefunden\n");
        return;
    }
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  EPIC.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, 0x100)) {
        dputs("  EPIC.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs("  EPIC.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }

    outl(io + GENCTL, 0x4001, 0);       /* Software-Reset                  */
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    outl(io + INTMASK, 0, 0);
    outl(io + TEST1, 0x0008, 0);        /* MII-Schnittstelle an            */
    for (i = 0; i < 3; i++) {
        k = inw(io + LAN0 + i * 4);
        reg.mac[2 * i] = (unsigned char)k;
        reg.mac[2 * i + 1] = (unsigned char)(k >> 8);
    }
    if ((reg.mac[0] & 1) || !(reg.mac[0] | reg.mac[1] | reg.mac[2] |
                              reg.mac[3] | reg.mac[4] | reg.mac[5])) {
        dputs("  EPIC.SYS: keine g\x81ltige MAC im EEPROM\n");
        return;
    }
    for (phy = 1; phy < 32; phy++) {    /* erstes PHY, das antwortet       */
        k = mii(phy, 1);
        if (k && k != 0xFFFF)
            break;
    }
    if (phy == 32)
        phy = 0;

    rxcon = has_opt(r->args, "/PROMISC") ? RX_VAL | RX_PROM : RX_VAL;
    setup();

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, e_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    go();

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, e_send);
    reg.ctl_off = fent(1, e_ctl);
    scat(reg.name, "EPIC");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        outl(io + INTMASK, 0, 0);
        outl(io + COMMAND, 0x61, 0);    /* Empfang, DMA anhalten           */
        if (irq_on)
            unset_irq(irq);
        dputs("  EPIC.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, "  SMC ");
    p = scat(p, dev == 0x0005 ? "83C170" : "83C175");
    p = scat(p, " (");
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
        outl(io + INTMASK, 0, 0);
        outl(io + COMMAND, 0x61, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
