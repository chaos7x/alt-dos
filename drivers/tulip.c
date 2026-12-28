/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - TULIP.SYS: DEC "Tulip" 21040, 21041, 21140 und 21142/
 * 21143 (PCI 1011h:0002h, 0014h, 0009h, 0019h) - DE-435, DE-450, DE-500,
 * die "aeltere Netzwerkkarte" von Hyper-V und Virtual PC (21140), QEMU
 * "tulip" (21143).
 *
 * CSR ueber den I/O-Bereich (BAR 0, Abstand 8 Byte). Deskriptorringe mit
 * 16-Byte-Deskriptoren (RER/TER am Ende), 16 Empfangs- und 8 Sendepuffer
 * zu 1.536 Byte in einem DH_DMABUF-Puffer. Der Adressfilter wird ueber
 * einen Setup-Rahmen (192 Byte, 16 Eintraege) geladen: eigene Adresse
 * und Rundruf, dazu "alle Mehrfachen" (CSR6.PM, NF_ALLMULTI).
 * MAC: 21041/21140/2114x aus dem seriellen SROM (Format ab Version 1:
 * Byte 20, sonst Byte 0; Adressbreite wird erkannt), 21040 aus dem
 * Adress-ROM hinter CSR9. 21140/2114x: Port MII/SYM (CSR6.PS, HBD) -
 * die Medienliste des SROM (GP-Port) wertet der Treiber nicht aus.
 * Verbindung wird nicht abgefragt (gilt als vorhanden).
 * Nachschlagewerk: DEC/Intel "21140A/21143 PCI/CardBus 10/100-Mb/s
 * Ethernet LAN Controller Hardware Reference Manual"; Nachbildungen in
 * 86Box/QEMU nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#define NET_WATCH "TULIP"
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

#define CSR(n)  ((n) << 3)

#define S_TI    0x0001                  /* CSR5 (untere Haelfte)           */
#define S_TU    0x0004
#define S_RI    0x0040
#define S_RU    0x0080
#define S_AIS   0x8000
#define S_ALL   0xFFFF                  /* dazu NIS (Bit 16)               */

#define M_SR    0x0002                  /* CSR6                            */
#define M_ST    0x2000
#define M_PR    0x0040
#define M_PM    0x0080

#define OWN_HI  0x8000                  /* Bit 31 im oberen Wort           */

#define NRX     16
#define NTX     8
#define BSZ     1536
#define O_RD    0                       /* Empfangsdeskriptoren            */
#define O_TD    (NRX * 16)              /* Sendedeskriptoren               */
#define O_SET   (O_TD + NTX * 16)       /* Setup-Rahmen, 192 Byte          */
#define O_RB    512                     /* Empfangspuffer                  */
#define O_TB    (O_RB + NRX * BSZ)
#define BUFSZ   (O_TB + NTX * BSZ)      /* 37.376 Byte                     */

#define I_ON    0x000180C1UL            /* CSR7: NIS, AIS, RU, RI, TI      */

struct desc {
    unsigned st_lo, st_hi;              /* Status, Bit 31 OWN              */
    unsigned long ctl;                  /* Laenge, RER/TER, FS/LS/SET/IC   */
    unsigned long b1, b2;
};

static unsigned io, irq, ploc, dev;
static unsigned bsel;
static unsigned long bphys;
static unsigned rxcur, txhead, txtail, txn;
static int ifc = -1;
static unsigned irq_on, csr6;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[100];

static struct desc __far *RD(unsigned i) { return MK_FP(bsel, O_RD + i * 16); }
static struct desc __far *TD(unsigned i) { return MK_FP(bsel, O_TD + i * 16); }
static void wcsr(unsigned n, unsigned long v) { outl(io + CSR(n), (unsigned)v, (unsigned)(v >> 16)); }

static void rx(void)
{
    struct desc __far *d;
    unsigned k, len;

    for (k = 0; k < NRX; k++) {
        d = RD(rxcur);
        if (d->st_hi & OWN_HI)
            break;
        len = (d->st_hi & 0x3FFF) - 4;  /* FL ohne CRC                    */
        if ((d->st_lo & 0x8300) == 0x0300 && len >= 14 && len <= 1514) {
            rp.ifc = ifc;               /* FS+LS, kein ES                  */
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
    wcsr(2, 1);                         /* falls die Karte wartete         */
}

static void reap(void)
{
    struct desc __far *d;
    while (txn) {
        d = TD(txhead);
        if (d->st_hi & OWN_HI)
            break;
        if (!(d->ctl & 0x08000000UL)) { /* kein Setup-Rahmen               */
            if (d->st_lo & 0x8000)
                st.tx_err++;
            else
                st.tx_ok++;
            st.tx_coll += (d->st_lo >> 3) & 15;
        }
        txhead = (txhead + 1) % NTX;
        txn--;
    }
}

static void t_irq(unsigned n)
{
    unsigned long s;
    unsigned k;
    (void)n;
    for (k = 0; k < 16; k++) {
        s = inl(io + CSR(5)) & 0x1FFFFUL;
        if (!s)
            break;
        wcsr(5, s);                     /* quittieren (1 schreiben)        */
        if ((unsigned)s & (S_RI | S_RU))
            rx();
        if ((unsigned)s & (S_TI | S_TU))
            reap();
    }
}

/* Sendedeskriptor belegen und der Karte geben (mit IF aus rufen) */
static int tx_put(unsigned long ctl, unsigned long addr)
{
    struct desc __far *d;
    unsigned i;
    if (txn >= NTX) {
        reap();
        if (txn >= NTX)
            return -1;
    }
    i = txtail;
    d = TD(i);
    d->b1 = addr;
    d->b2 = 0;
    d->ctl = ctl | (i == NTX - 1 ? 0x02000000UL : 0);   /* TER             */
    d->st_lo = 0;
    d->st_hi = OWN_HI;
    txtail = (txtail + 1) % NTX;
    txn++;
    wcsr(1, 1);                         /* Sendeabfrage                    */
    return (int)i;
}

/* Ringe aufsetzen, Adressfilter laden, los -> 0 ok; Interrupts bleiben aus */
static int start(void)
{
    struct desc __far *d;
    unsigned char __far *s;
    unsigned i, k;
    int b;

    wcsr(7, 0);
    wcsr(6, 0);
    wcsr(0, 1);                         /* Software-Reset                  */
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    wcsr(0, 0x00004800UL);              /* Cache-Ausrichtung 8, Burst 8    */
    wcsr(7, 0);
    for (i = 0; i < NRX; i++) {
        d = RD(i);
        d->b1 = bphys + O_RB + (unsigned)(i * BSZ);
        d->b2 = 0;
        d->ctl = BSZ | (i == NRX - 1 ? 0x02000000UL : 0);       /* RER     */
        d->st_lo = 0;
        d->st_hi = OWN_HI;
    }
    for (i = 0; i < NTX; i++) {
        d = TD(i);
        d->st_lo = d->st_hi = 0;
        d->ctl = i == NTX - 1 ? 0x02000000UL : 0;
    }
    rxcur = txhead = txtail = txn = 0;
    wcsr(3, bphys + O_RD);
    wcsr(4, bphys + O_TD);

    /* Setup-Rahmen: je Eintrag drei Langworte, Adresse in der unteren
       Haelfte; Eintrag 0 eigene Adresse, 1 Rundruf, Rest wie 0 */
    s = MK_FP(bsel, O_SET);
    for (i = 0; i < 16; i++)
        for (k = 0; k < 6; k++) {
            s[i * 12 + (k >> 1) * 4 + (k & 1)] = i == 1 ? 0xFF : reg.mac[k];
            s[i * 12 + (k >> 1) * 4 + 2 + (k & 1)] = 0;
        }

    /* SF (Bit 21), bei 21140/2114x dazu PS (18) und HBD (19) */
    wcsr(6, ((unsigned long)(dev == 0x0009 || dev == 0x0019 ? 0x002C : 0x0020) << 16) | csr6);

    k = irq_save();
    b = tx_put(0x08000000UL | 192, bphys + O_SET);      /* SET, 192 Byte   */
    irq_rest(k);
    for (k = ticks(); b >= 0 && (TD(b)->st_hi & OWN_HI); )
        if ((unsigned)(ticks() - k) > 50)
            b = -1;
    if (b < 0)
        return -1;
    reap();
    wcsr(5, 0x1FFFFUL);
    return 0;
}

static unsigned t_send(void __far *v)
{
    struct net_pkt __far *p = v;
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
            start();
            wcsr(7, irq_on ? I_ON : 0);
        }
        return NS_FULL;
    }
    (void)tx_stuck(0);
    i = txtail;
    b = MK_FP(bsel, O_TB + i * BSZ);
    fmove(b, MK_FP(p->sel, p->off), len);
    while (len < 60)
        b[len++] = 0;
    /* IC, LS, FS, Laenge */
    tx_put(0xE0000000UL | len, bphys + O_TB + (unsigned)(i * BSZ));
    irq_rest(f);
    return NS_OK;
}

static unsigned t_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:                       /* nicht abgefragt                 */
        c->result = 1 | (dev == 0x0002 || dev == 0x0014 ? 1 : 10) << 8;
        return 0;
    case NC_MCAST:
        return 0;
    case NC_PROMISC:
        csr6 = c->arg ? csr6 | M_PR : csr6 & ~M_PR;
        wcsr(6, ((unsigned long)(dev == 0x0009 || dev == 0x0019 ? 0x002C : 0x0020) << 16) | csr6);
        return 0;
    case NC_POLL:
        if (!irq_on)
            t_irq(0);
        return 0;
    case NC_STATS:
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = { 0x0019, 0x0009, 0x0014, 0x0002, 0 };

#define SR_CS   0x01
#define SR_SK   0x02
#define SR_DI   0x04
#define SR_DO   0x08
#define SR_SEL  0x4800                  /* RD + SR                         */

static unsigned abits;

static void sr_out(unsigned v)
{
    outl(io + CSR(9), SR_SEL | v, 0);
    (void)inl(io + CSR(9));             /* Takt nicht zu schnell           */
    (void)inl(io + CSR(9));
}

static unsigned sr_clk(unsigned b)
{
    unsigned d;
    sr_out(SR_CS | b);
    sr_out(SR_CS | b | SR_SK);
    d = (unsigned)inl(io + CSR(9)) & SR_DO;
    sr_out(SR_CS | b);
    return d;
}

static void sr_width(void)
{
    unsigned i;
    sr_out(SR_CS);
    (void)sr_clk(SR_DI);
    (void)sr_clk(SR_DI);
    (void)sr_clk(0);
    for (abits = 1; abits <= 8; abits++)
        if (!sr_clk(0))
            break;
    if (abits > 8)
        abits = 6;
    for (i = 0; i < 16; i++)
        (void)sr_clk(0);
    sr_out(0);
}

static unsigned sr_word(unsigned a)
{
    unsigned i, v = 0, x = 6 << abits | a;
    sr_out(SR_CS);
    for (i = 3 + abits; i--; )
        (void)sr_clk(x >> i & 1 ? SR_DI : 0);
    for (i = 0; i < 16; i++)
        v = v << 1 | (sr_clk(0) ? 1 : 0);
    sr_out(0);
    return v;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned long v;
    unsigned i, k;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i++)
        if ((ploc = pci_find(0x1011, ids[i], 0)) != 0xFFFF)
            break;
    if (!ids[i]) {
        dputs("  TULIP.SYS: keine DEC 21x4x (Tulip) gefunden\n");
        return;
    }
    dev = ids[i];
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  TULIP.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, 0x80)) {
        dputs("  TULIP.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x40);             /* CFDD: aus dem Schlaf holen      */
    if (dev != 0x0002 && (v & 0xC0000000UL))
        pci_wr(ploc, 0x40, v & 0x3FFFFFFFUL, 4);
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs("  TULIP.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }

    wcsr(0, 1);                         /* Software-Reset                  */
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    wcsr(0, 0x00004800UL);              /* Cache-Ausrichtung 8, Burst 8    */
    wcsr(7, 0);

    if (dev == 0x0002) {                /* 21040: Adress-ROM hinter CSR9   */
        wcsr(9, 0);
        for (i = 0; i < 6; i++) {
            for (k = 0; k < 1000 && ((v = inl(io + CSR(9))) & 0x80000000UL); k++)
                ;
            reg.mac[i] = (unsigned char)v;
        }
    } else {
        sr_width();
        i = sr_word(9) & 0xFF;          /* Byte 18: Formatversion          */
        k = i >= 1 && i <= 4 ? 10 : 0;  /* Wort der MAC                    */
        for (i = 0; i < 3; i++) {
            v = sr_word(k + i);
            reg.mac[2 * i] = (unsigned char)v;
            reg.mac[2 * i + 1] = (unsigned char)((unsigned)v >> 8);
        }
    }
    if ((reg.mac[0] & 1) || !(reg.mac[0] | reg.mac[1] | reg.mac[2] |
                              reg.mac[3] | reg.mac[4] | reg.mac[5])) {
        dputs("  TULIP.SYS: keine g\x81ltige MAC im SROM\n");
        return;
    }

    csr6 = M_SR | M_ST | M_PM | (has_opt(r->args, "/PROMISC") ? M_PR : 0);
    if (start()) {
        wcsr(6, 0);
        dputs("  TULIP.SYS: Karte nimmt den Adressfilter nicht an\n");
        return;
    }

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, t_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    wcsr(5, 0x1FFFFUL);
    wcsr(7, irq_on ? I_ON : 0);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, t_send);
    reg.ctl_off = fent(1, t_ctl);
    scat(reg.name, "TULIP");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        wcsr(7, 0);
        wcsr(6, 0);
        if (irq_on)
            unset_irq(irq);
        dputs("  TULIP.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, "  DEC ");
    p = scat(p, dev == 0x0019 ? "21143" : dev == 0x0009 ? "21140" :
                dev == 0x0014 ? "21041" : "21040");
    p = scat(p, " Tulip (");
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
        wcsr(7, 0);
        wcsr(6, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
