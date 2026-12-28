/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - RHINE.SYS: VIA Rhine - VT86C100A (Rhine I), VT6102
 * (Rhine II, auch in den Suedbruecken VT8233/8235/8237), VT6105/VT6105M
 * (Rhine III), PCI 1106h:3043h, 3065h, 3106h, 3053h.
 *
 * Register ueber den I/O-Bereich (BAR 0). Deskriptoren zu 16 Byte mit
 * Verweis auf den naechsten (Kette als Ring), 16 Empfangs- und 8
 * Sendepuffer zu 1.536 Byte in einem DH_DMABUF-Puffer. MAC: der Chip
 * laedt sie nach dem Reset aus dem EEPROM in PAR (EECSR.AUTOLD).
 * Mehrfachempfang: Hash-Filter ganz offen (NF_ALLMULTI). Verbindung aus
 * MIISR (Rhine-eigene Sicht auf das PHY).
 * Nachschlagewerk: VIA "VT6102 Rhine-II PCI Fast Ethernet Controller"
 * Datenblatt; Nachbildung in 86Box nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#define NET_WATCH "RHINE"
#include "netlib.h"
#include "drvinfo.h"

unsigned irq_save(void);
#pragma aux irq_save = "pushf" "pop ax" "cli" __value [__ax];
void irq_rest(unsigned f);
#pragma aux irq_rest = "push ax" "popf" __parm [__ax];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];

#define PAR     0x00
#define RCR     0x06
#define TCR     0x07
#define CR0     0x08
#define CR1     0x09
#define ISR     0x0C                    /* 16 Bit, 1 schreiben quittiert   */
#define IMR     0x0E
#define MAR     0x10
#define CUR_RD  0x18
#define CUR_TD  0x1C
#define MIISR   0x6D
#define EECSR   0x74
#define MISC1   0x81                    /* Bit 6 erzwingt den Reset (ab VT6102) */

#define CR0_STRT 0x02
#define CR0_RXON 0x08
#define CR0_TXON 0x10
#define CR0_TDMD 0x20
#define CR0_RDMD 0x40
#define CR0_RUN  (CR0_STRT | CR0_RXON | CR0_TXON)
#define CR1_SFRST 0x80

#define RCR_VAL  0x6C                   /* Schwelle, Mehrfache, Rundruf    */
#define RCR_PROM 0x10

#define I_PRX   0x0001
#define I_PTX   0x0002
#define I_RXE   0x0004
#define I_TXE   0x0008
#define I_RU    0x0020
#define I_PCI   0x0040
#define I_OVF   0x0400
#define I_NOBUF 0x1000
#define I_ABT   0x2000
#define I_RXANY (I_PRX | I_RXE | I_RU | I_OVF | I_NOBUF)
#define I_TXANY (I_PTX | I_TXE | I_ABT)
#define I_ALL   (I_RXANY | I_TXANY | I_PCI)

#define OWN_HI  0x8000

#define NRX     16
#define NTX     8
#define BSZ     1536
#define O_RD    0
#define O_TD    (NRX * 16)
#define O_RB    512
#define O_TB    (O_RB + NRX * BSZ)
#define BUFSZ   (O_TB + NTX * BSZ)      /* 37.376 Byte                     */

struct desc {
    unsigned st_lo, st_hi;              /* Status; Bit 31 OWN, Laenge      */
    unsigned long ctl;                  /* Pufferlaenge (Senden: STP/EDP/IC) */
    unsigned long buf, next;
};

static unsigned io, irq, ploc, dev;
static unsigned bsel;
static unsigned long bphys;
static unsigned rxcur, txhead, txtail, txn;
static int ifc = -1;
static unsigned irq_on;
static unsigned char rcr, tcr = 0x20;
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
        if (d->st_hi & OWN_HI)
            break;
        len = (d->st_hi & 0x07FF) - 4;  /* ohne CRC                        */
        if ((d->st_lo & 0x8300) == 0x8300 && len >= 14 && len <= 1514) {
            rp.ifc = ifc;               /* RXOK, STP, EDP                  */
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                fmove(MK_FP(rp.sel, rp.off), MK_FP(bsel, O_RB + rxcur * BSZ), len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        } else
            st.rx_err++;
        d->st_lo = 0;
        d->st_hi = OWN_HI;
        rxcur = (rxcur + 1) % NRX;
    }
    outp(io + CR0, CR0_RUN | CR0_RDMD); /* falls der Chip wartete          */
}

static void reap(void)
{
    struct desc __far *d;
    while (txn) {
        d = TD(txhead);
        if (d->st_hi & OWN_HI)
            break;
        if (d->st_lo & 0x8000) {        /* TXERR                           */
            st.tx_err++;
            /* Unterlauf: der Bus kam nicht nach, spaeter anfangen */
            if ((d->st_lo & 0x1800 || dev == 0x3043 && d->st_lo & 2) && tcr < 0xE0) {
                tcr += 0x20;
                outp(io + TCR, tcr);
            }
        } else
            st.tx_ok++;
        txhead = (txhead + 1) % NTX;
        txn--;
    }
}

static void r_irq(unsigned n)
{
    unsigned s, k;
    (void)n;
    for (k = 0; k < 16 && ((s = inw(io + ISR)) & I_ALL); k++) {
        outw(io + ISR, s);
        if (s & I_RXANY)
            rx();
        if (s & I_TXANY) {
            reap();
            if (s & (I_TXE | I_ABT))    /* Sender nach Fehler wieder an    */
                outp(io + CR0, CR0_RUN | CR0_TDMD);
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
        d->ctl = BSZ;
        d->st_lo = 0;
        d->st_hi = OWN_HI;
    }
    for (i = 0; i < NTX; i++) {
        d = TD(i);
        d->buf = bphys + O_TB + (unsigned)(i * BSZ);
        d->next = bphys + O_TD + (unsigned)(((i + 1) % NTX) * 16);
        d->ctl = 0;
        d->st_lo = d->st_hi = 0;
    }
    rxcur = txhead = txtail = txn = 0;
    wr32(CUR_RD, bphys + O_RD);
    wr32(CUR_TD, bphys + O_TD);
    for (i = 0; i < 8; i++)
        outp(io + MAR + i, 0xFF);       /* alle Mehrfachen                 */
    outp(io + RCR, rcr);
    outp(io + TCR, tcr);                /* Sendeschwelle, kein Loopback    */
}

static int chip_reset(void)             /* -> 0 ok, MAC neu geladen        */
{
    unsigned k;
    outw(io + IMR, 0);
    outp(io + CR1, CR1_SFRST);          /* Software-Reset                  */
    for (k = ticks(); inp(io + CR1) & CR1_SFRST; ) {
        if (dev != 0x3043 && (unsigned)(ticks() - k) > 2)
            outp(io + MISC1, 0x40);     /* haengt: erzwingen               */
        if ((unsigned)(ticks() - k) > 50)
            return -1;
    }
    if (dev == 0x3043)                  /* VT86C100A: 5 ms Ruhe, bevor er
                                           das EEPROM lesen kann           */
        for (k = ticks(); (unsigned)(ticks() - k) < 2; )
            ;
    outp(io + EECSR, inp(io + EECSR) | 0x20);   /* MAC aus dem EEPROM     */
    for (k = ticks(); inp(io + EECSR) & 0x20; )
        if ((unsigned)(ticks() - k) > 50)
            break;
    return 0;
}

static void go(void)
{
    outw(io + ISR, 0xFFFF);
    outw(io + IMR, irq_on ? I_ALL : 0);
    outp(io + CR0, CR0_RUN);
}

static unsigned r_send(void __far *v)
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
        if (tx_stuck(1)) {
            chip_reset();
            setup();
            go();
        }
        return NS_FULL;
    }
    (void)tx_stuck(0);
    i = txtail;
    b = MK_FP(bsel, O_TB + i * BSZ);
    fmove(b, MK_FP(p->sel, p->off), len);
    while (len < 60)
        b[len++] = 0;
    d = TD(i);
    d->ctl = 0x00E00000UL | len;        /* IC, EDP, STP                    */
    d->st_lo = 0;
    d->st_hi = OWN_HI;
    txtail = (txtail + 1) % NTX;
    txn++;
    outp(io + CR0, CR0_RUN | CR0_TDMD);
    irq_rest(f);
    return NS_OK;
}

static unsigned r_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned m;
    switch (c->cmd) {
    case NC_LINK:
        m = inp(io + MIISR);
        c->result = (m & 2 ? 0 : 1) | (m & 1 ? 1 : 10) << 8;
        return 0;
    case NC_MCAST:
        return 0;
    case NC_PROMISC:
        rcr = (unsigned char)(c->arg ? RCR_VAL | RCR_PROM : RCR_VAL);
        outp(io + RCR, rcr);
        return 0;
    case NC_POLL:
        if (!irq_on)
            r_irq(0);
        return 0;
    case NC_STATS:
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = { 0x3043, 0x3065, 0x3106, 0x3053, 0 };

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned long v;
    unsigned i, k, m;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i++)
        if ((ploc = pci_find(0x1106, ids[i], 0)) != 0xFFFF)
            break;
    if (!ids[i]) {
        dputs("  RHINE.SYS: keine VIA Rhine gefunden\n");
        return;
    }
    dev = ids[i];
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  RHINE.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, dev == 0x3043 ? 0x80 : 0x100)) {
        dputs("  RHINE.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs("  RHINE.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }

    if (chip_reset()) {
        dputs("  RHINE.SYS: Karte reagiert nicht auf Reset\n");
        return;
    }
    for (i = 0; i < 6; i++)
        reg.mac[i] = inp(io + PAR + i);
    if ((reg.mac[0] & 1) || !(reg.mac[0] | reg.mac[1] | reg.mac[2] |
                              reg.mac[3] | reg.mac[4] | reg.mac[5])) {
        dputs("  RHINE.SYS: keine g\x81ltige MAC im EEPROM\n");
        return;
    }

    rcr = (unsigned char)(has_opt(r->args, "/PROMISC") ? RCR_VAL | RCR_PROM : RCR_VAL);
    setup();

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, r_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    go();

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, r_send);
    reg.ctl_off = fent(1, r_ctl);
    scat(reg.name, "RHINE");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        outw(io + IMR, 0);
        outp(io + CR0, 0x04);           /* STOP                            */
        if (irq_on)
            unset_irq(irq);
        dputs("  RHINE.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, dev == 0x3043 ? "  " : "  VIA ");      /* 80 Spalten */
    p = scat(p, dev == 0x3043 ? "VIA-Rhine" : dev == 0x3065 ? "VT6102" :
                dev == 0x3106 ? "VT6105" : "VT6105M");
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
    m = inp(io + MIISR);
    p = scat(p, m & 2 ? ", kein Kabel" : m & 1 ? ", 10 Mbit" : ", 100 Mbit");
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
        outw(io + IMR, 0);
        outp(io + CR0, 0x04);           /* STOP                            */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
