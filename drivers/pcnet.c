/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - PCNET.SYS: AMD PCnet-PCI (Am79C970/970A/971/972/973/975,
 * PCI 1022h:2000h) - Karte von VMware ("vlance"), VirtualBox, QEMU
 * ("pcnet") und 86Box ("pcnetpci", "pcnetfast" ...).
 *
 * Mit -DISA (6.6, 09.12.2026) entsteht aus derselben Quelle PCNETISA.SYS
 * (Setup-Diskette 4, Diskette 1 ist voll): PCnet-ISA (Am79C960), PCnet-
 * ISA+ (Am79C961), PCnet-ISA II (Am79C961A) und PCnet-32 (Am79C965, VLB).
 * Suche nur lesend an 300h, 320h, 340h, 360h, dann 200h-3E0h (PnP)
 * (Kennung "WW" im Adress-PROM, Bytes 14/15), erst danach Reset und CSR0.
 * Die ISA-Chips kennen nur Software-Stil 0 (LANCE: 8-Byte-Deskriptoren,
 * 24-Bit-Adressen) und sind Busmaster ueber einen DMA-Kanal im Kaskaden-
 * betrieb (Puffer aus DH_DMABUF, unter 16 MB). IRQ/DMA: Am79C961/961A
 * melden sie in ISACSR8 (PnP, vom Kernel vergeben), sonst probiert der
 * Treiber die Kanaele 5, 3, 6, 7 - der richtige laesst die Initialisierung
 * durchlaufen (IDON) - und liest den IRQ aus dem IRR der PICs.
 *
 * Betrieb: 16-Bit-Ports (WIO, Zustand nach dem Reset), Software-Stil 2
 * (32-Bit-Deskriptoren zu 16 Byte, BCR20), Ringe 16 Empfangs- und 8
 * Sendepuffer zu 1.536 Byte in einem DH_DMABUF-Puffer (physisch am
 * Stueck, Busmaster). Der Initialisierungsblock liegt im selben Puffer.
 * Mehrfachempfang ueber ein ganz gesetztes Adressfilter (NF_ALLMULTI).
 * Nachschlagewerk: AMD-Datenblatt Am79C970A; Verhalten der Nachbildungen
 * in QEMU/86Box nur gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC;
 * PCNETISA.SYS dazu /P:300 (Port), /I:n (IRQ), /D:n (DMA-Kanal).
 */
#include "drvlib.h"
#ifdef ISA
#define NET_WATCH "PCNETISA"
#else
#define NET_WATCH "PCNET"
#endif
#include "netlib.h"
#include "drvinfo.h"

/* Ports im WIO-Betrieb */
#define APROM   0x00                    /* MAC in den ersten 6 Byte         */
#define RDP     0x10                    /* Daten des CSR, auf das RAP zeigt */
#define RAP     0x12
#define RESET   0x14                    /* Lesen = Reset                    */
#define BDP     0x16                    /* Daten des BCR                    */

/* CSR0 */
#define C0_INIT 0x0001
#define C0_STRT 0x0002
#define C0_STOP 0x0004
#define C0_TDMD 0x0008
#define C0_IENA 0x0040
#define C0_IDON 0x0100
#define C0_TINT 0x0200
#define C0_RINT 0x0400
#define C0_MERR 0x0800
#define C0_MISS 0x1000
#define C0_CERR 0x2000
#define C0_BABL 0x4000
#define C0_ACK  (C0_IDON | C0_TINT | C0_RINT | C0_MERR | C0_MISS | C0_CERR | C0_BABL)

#define D_OWN   0x8000                  /* Statuswort der Deskriptoren      */
#define D_ERR   0x4000
#define D_STP   0x0200
#define D_ENP   0x0100

#define NRX     16                      /* 2^4                              */
#define NTX     8                       /* 2^3                              */
#define BSZ     1536u

#pragma pack(1)
struct desc {                           /* Software-Stil 2                  */
    unsigned long  base;
    unsigned short blen;                /* -Laenge | F000h                  */
    unsigned short stat;
    unsigned long  mcnt;                /* Empfang: Laenge mit CRC          */
    unsigned long  rsv;
};
struct initblk {
    unsigned short mode;
    unsigned short lens;                /* RLEN Bits 4-7, TLEN Bits 12-15   */
    unsigned char  padr[6];
    unsigned short rsv;
    unsigned char  ladrf[8];
    unsigned long  rdra, tdra;
};
#pragma pack()

/* Aufteilung des Puffers */
#define O_RX    0                       /* 16 x 16                          */
#define O_TX    (O_RX + NRX * 16)       /* 8 x 16                           */
#define O_IB    (O_TX + NTX * 16)       /* 28                               */
#define O_RBUF  512
#define O_TBUF  (O_RBUF + NRX * BSZ)
#define BUFSZ   (O_TBUF + NTX * BSZ)    /* 37.376 Byte                      */

static unsigned io, irq;
#ifndef ISA
static unsigned ploc;
#endif
#ifdef ISA
#define PC_SHARE 0
#define DN      "  PCNETISA.SYS: "
#else
#define PC_SHARE IRQ_SHARE              /* PCI teilt die Leitung           */
#define DN      "  PCNET.SYS: "
#endif
#ifdef ISA
static unsigned sw0, dma = 0xFFFF;      /* Stil 0 / Kaskadenkanal           */
#endif
static unsigned bsel;
static unsigned long bphys;
static unsigned rxi, txi, txd, txn;     /* naechster Empfang, Senden, Reap  */
static int ifc = -1;
static unsigned irq_on, promisc;
static struct net_reg reg;
static struct net_pkt rp;
static struct net_stats st;
static char line[160];

#define RXD(i)  ((struct desc __far *)MK_FP(bsel, O_RX + (i) * 16))
#define TXD(i)  ((struct desc __far *)MK_FP(bsel, O_TX + (i) * 16))
/* Stil 0 (ISA): 4 Worte - Adresse unten, Status (oben) | Adresse Bits
   16-23 (unten), -Laenge, Empfangslaenge. Die Statusbits liegen an
   denselben Stellen wie in Stil 2. */
#define RX0(i)  ((unsigned __far *)MK_FP(bsel, O_RX + (i) * 8))
#define TX0(i)  ((unsigned __far *)MK_FP(bsel, O_TX + (i) * 8))
#define RBUF(i) (bphys + O_RBUF + (unsigned long)((i) * BSZ))
#define TBUF(i) (bphys + O_TBUF + (unsigned long)((i) * BSZ))

static unsigned rx_stat(unsigned i)
{
#ifdef ISA
    if (sw0)
        return RX0(i)[1] & 0xFF00;
#endif
    return RXD(i)->stat;
}

static unsigned tx_stat(unsigned i)
{
#ifdef ISA
    if (sw0)
        return TX0(i)[1] & 0xFF00;
#endif
    return TXD(i)->stat;
}

static void rx_give(unsigned i)         /* Empfangsplatz an die Karte       */
{
    struct desc __far *d;
#ifdef ISA
    if (sw0) {
        unsigned __far *w = RX0(i);
        w[3] = 0;
        w[2] = (unsigned)(-BSZ) | 0xF000;
        w[1] = D_OWN | ((unsigned)(RBUF(i) >> 16) & 0xFF);
        return;
    }
#endif
    d = RXD(i);
    d->mcnt = 0;
    d->blen = (unsigned)(-BSZ) | 0xF000;
    d->stat = D_OWN;
}

static void csr_wr(unsigned r, unsigned v)
{
    outw(io + RAP, r);
    outw(io + RDP, v);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void bcr_wr(unsigned r, unsigned v)
{
    outw(io + RAP, r);
    outw(io + BDP, v);
}
#pragma code_seg("_TEXT", "CODE")

static void rx(void)
{
    unsigned k, len, s;
    for (k = 0; k < NRX; k++) {
        s = rx_stat(rxi);
        if (s & D_OWN)
            break;
#ifdef ISA
        len = (sw0 ? RX0(rxi)[3] : (unsigned)RXD(rxi)->mcnt) & 0x0FFF;
#else
        len = (unsigned)RXD(rxi)->mcnt & 0x0FFF;
#endif
        if ((s & (D_ERR | D_STP | D_ENP)) != (D_STP | D_ENP) || len < 18 || len > 1518)
            st.rx_err++;
        else {
            rp.ifc = ifc;
            rp.len = len - 4;           /* ohne CRC                         */
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                fmove(MK_FP(rp.sel, rp.off), MK_FP(bsel, O_RBUF + rxi * BSZ), rp.len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        }
        rx_give(rxi);                   /* zurueck an die Karte             */
        rxi = (rxi + 1) & (NRX - 1);
    }
}

static void tx_reap(void)
{
    unsigned s;
    while (txn) {
        s = tx_stat(txd);
        if (s & D_OWN)
            break;
        if (s & D_ERR)
            st.tx_err++;
        else
            st.tx_ok++;
        txd = (txd + 1) & (NTX - 1);
        txn--;
    }
}

static void pc_irq(unsigned n)
{
    unsigned s, k;
    (void)n;
    outw(io + RAP, 0);                  /* RAP steht immer auf CSR0          */
    for (k = 0; k < 8; k++) {
        s = inw(io + RDP);
        if (!(s & C0_ACK))
            break;
        outw(io + RDP, (s & C0_ACK) | C0_IENA);     /* 1 schreiben = quittieren */
        if (s & (C0_MISS | C0_BABL | C0_CERR))
            st.rx_drop++;
        if (s & C0_MERR)
            st.rx_err++;
        if (s & C0_RINT)
            rx();
        if (s & C0_TINT)
            tx_reap();
    }
}

static unsigned csr_rd(unsigned r)
{
    outw(io + RAP, r);
    return inw(io + RDP);
}

/* Ringe leeren und neu anfangen; CSR4 und Software-Stil bleiben beim
   Anhalten stehen */
static void build_rings(void)
{
    unsigned i;
#ifdef ISA
    if (sw0) {
        unsigned __far *ib = MK_FP(bsel, O_IB);
        for (i = 0; i < NRX; i++) {
            RX0(i)[0] = (unsigned)RBUF(i);
            rx_give(i);
        }
        for (i = 0; i < NTX; i++) {
            unsigned __far *w = TX0(i);
            w[0] = (unsigned)TBUF(i);
            w[1] = (unsigned)(TBUF(i) >> 16) & 0xFF;
            w[2] = w[3] = 0;
        }
        ib[0] = promisc ? 0x8000 : 0;
        for (i = 0; i < 3; i++)
            ib[1 + i] = reg.mac[2 * i] | (unsigned)reg.mac[2 * i + 1] << 8;
        for (i = 0; i < 4; i++)
            ib[4 + i] = 0xFFFF;         /* alle Mehrfachadressen           */
        ib[8] = (unsigned)(bphys + O_RX);
        ib[9] = 4 << 13 | ((unsigned)((bphys + O_RX) >> 16) & 0xFF);
        ib[10] = (unsigned)(bphys + O_TX);
        ib[11] = 3 << 13 | ((unsigned)((bphys + O_TX) >> 16) & 0xFF);
    } else
#endif
    {
        struct initblk __far *ib = MK_FP(bsel, O_IB);
        for (i = 0; i < NRX; i++) {
            struct desc __far *d = RXD(i);
            d->base = RBUF(i);
            d->rsv = 0;
            rx_give(i);
        }
        for (i = 0; i < NTX; i++) {
            struct desc __far *d = TXD(i);
            d->base = TBUF(i);
            d->blen = 0;
            d->stat = 0;
            d->mcnt = d->rsv = 0;
        }
        ib->mode = promisc ? 0x8000 : 0;
        ib->lens = 4 << 4 | 3 << 12;    /* 16 Empfang, 8 Senden            */
        for (i = 0; i < 6; i++)
            ib->padr[i] = reg.mac[i];
        ib->rsv = 0;
        for (i = 0; i < 8; i++)
            ib->ladrf[i] = 0xFF;        /* alle Mehrfachadressen           */
        ib->rdra = bphys + O_RX;
        ib->tdra = bphys + O_TX;
    }
    rxi = txi = txd = txn = 0;
}

/* Initialisierung anstossen; intr: IDON als Interrupt (IRQ-Suche).
   Zaehlt statt ticks() - laeuft auch unter CLI. -> 1 = IDON */
static unsigned try_init(unsigned intr)
{
    unsigned i, j;
    csr_wr(0, C0_STOP);
    csr_wr(1, (unsigned)(bphys + O_IB));
    csr_wr(2, (unsigned)((bphys + O_IB) >> 16));
    csr_wr(3, intr ? 0 : 0x0100);
    csr_wr(0, C0_INIT | (intr ? C0_IENA : 0));
    for (j = 0; j < 8; j++)
        for (i = 0; i < 8000; i++)
            if (csr_rd(0) & C0_IDON)
                return 1;
    csr_wr(0, C0_STOP);
    return 0;
}

static void restart(void)
{
    csr_wr(0, C0_STOP);
    build_rings();
    if (try_init(0))
        csr_wr(0, C0_IDON | C0_STRT | (irq_on ? C0_IENA : 0));
    outw(io + RAP, 0);
}

static unsigned pc_send(void __far *v)
{
    struct net_pkt __far *p = v;
    struct desc __far *d;
    unsigned char __far *t;
    unsigned len = p->len;

    if (len > 1514)
        return NS_ERR;
    cli();                              /* txn/txd teilt sich der IRQ      */
    tx_reap();
    if (txn >= NTX) {
        sti();
        if (tx_stuck(1))
            restart();
        return NS_FULL;
    }
    (void)tx_stuck(0);
    t = MK_FP(bsel, O_TBUF + txi * BSZ);
    fmove(t, MK_FP(p->sel, p->off), len);
    while (len < 60)
        t[len++] = 0;
#ifdef ISA
    if (sw0) {
        unsigned __far *w = TX0(txi);
        w[3] = 0;
        w[2] = (unsigned)(-(int)len) | 0xF000;
        w[1] = D_OWN | D_STP | D_ENP | ((unsigned)(TBUF(txi) >> 16) & 0xFF);
    } else
#endif
    {
        d = TXD(txi);
        d->blen = (unsigned)(-(int)len) | 0xF000;
        d->rsv = 0;
        d->mcnt = 0;
        d->stat = D_OWN | D_STP | D_ENP;
    }
    txi = (txi + 1) & (NTX - 1);
    txn++;
    outw(io + RAP, 0);
    outw(io + RDP, C0_TDMD | (irq_on ? C0_IENA : 0));   /* sofort senden */
    sti();
    return NS_OK;
}

static unsigned pc_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned b;
    switch (c->cmd) {
    case NC_LINK:
        cli();
        outw(io + RAP, 4);              /* BCR4: LED0 = Verbindung          */
        b = inw(io + BDP);
        outw(io + RAP, 0);
        sti();
        c->result = (b & 0x8000 ? 1 : 0) | (10 << 8);
        return 0;
    case NC_MCAST:                      /* Filter ist ganz offen            */
        return 0;
    case NC_POLL:
        if (!irq_on)
            pc_irq(0);
        return 0;
    case NC_STATS:
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#ifdef ISA
#pragma code_seg("_TEXT", "CODE")
static void dma_mode(unsigned ch, unsigned on)  /* Kaskade an / Kanal aus */
{
    if (ch >= 4) {
        if (on)
            outp(0xD6, 0xC0 | (ch & 3));
        outp(0xD4, (on ? 0 : 4) | (ch & 3));
    } else {
        if (on)
            outp(0x0B, 0xC0 | ch);
        outp(0x0A, (on ? 0 : 4) | ch);
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */

/* ---- ISA (6.6) --------------------------------------------------------- */
static unsigned hexval(const char __far *a)
{
    unsigned v = 0, d;
    for (;; a++) {
        d = *a >= '0' && *a <= '9' ? *a - '0' : (*a | 32) >= 'a' && (*a | 32) <= 'f' ?
            (*a | 32) - 'a' + 10 : 16;
        if (d == 16)
            return v;
        v = v << 4 | d;
    }
}

static const char __far *opt(const char __far *a, const char *k)
{
    int i;
    for (; *a; a++) {
        for (i = 0; k[i] && (a[i] & 0xDF) == (k[i] & 0xDF); i++)
            ;
        if (!k[i])
            return a + i;
    }
    return 0;
}

static unsigned decval(const char __far *a)
{
    unsigned v = 0;
    for (; *a >= '0' && *a <= '9'; a++)
        v = v * 10 + (*a - '0');
    return v;
}

static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}

/* nur lesen: Kennung "WW" im Adress-PROM, MAC weder 0 noch FF */
static int isa_sig(unsigned b)
{
    unsigned i, c, o = 0, f = 0xFF;
    if (inp(b + 14) != 0x57 || inp(b + 15) != 0x57)
        return 0;
    for (i = 0; i < 6; i++) {
        c = inp(b + i);
        o |= c;
        f &= c;
    }
    return o != 0 && f != 0xFF;
}

#else
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
#endif

static int reset_ok(void)               /* Reset, danach 16-Bit-Betrieb     */
{
    unsigned k;
    (void)inw(io + RESET);
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    return csr_rd(0) == C0_STOP;
}


/* Initialisierung mit Interrupt: IDON zieht die Leitung, IRR zeigt sie */
#ifdef ISA
static unsigned irq_seen;               /* init_irq: gemeldeter IRQ (SS != DS) */

static unsigned init_irq(void)
{
    unsigned off, on, i, n = 0, ok;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    ok = try_init(1);
    on = 0;
    if (ok)
        for (i = 0; i < 2000 && !on; i++)
            on = irr_now() & ~off & ~0x0107u;  /* Takt, Tastatur, Kaskade */
    csr_wr(0, C0_STOP);                 /* Leitung wieder los              */
    sti();
    irq_seen = 0;
    for (i = 3; i < 16; i++)
        if (on & (1u << i)) {
            irq_seen = i;
            n++;
        }
    if (n != 1)
        irq_seen = 0;
    return ok;
}

#endif

/* Ringe und Initialisierungsblock im Stil der Karte anlegen */

static unsigned chip(void)              /* CSR88/89 -> Index in names      */
{
    unsigned long v = (unsigned long)csr_rd(89) << 16 | csr_rd(88);
    switch ((unsigned)(v >> 12) & 0xFFFF) {
    case 0x2420: return 0;
    case 0x2621: return 1;
    case 0x2623: return 2;
    case 0x2624: return 3;
    case 0x2625: return 4;
    case 0x2627: return 5;
#ifdef ISA
    case 0x0003: return 7;              /* Am79C960 PCnet-ISA              */
    case 0x2260: return 8;              /* Am79C961 PCnet-ISA+             */
    case 0x2261: return 9;              /* Am79C961A PCnet-ISA II          */
    case 0x2430: return 10;             /* Am79C965 PCnet-32 (VLB)         */
#endif
    }
    return 6;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
#ifndef ISA
    unsigned long v;
#endif
    unsigned i, k, n;
#ifdef ISA
    unsigned isa = 0;
    const char __far *a;
    unsigned want_io = 0, want_irq = 0, want_dma = 0xFFFF, ok;
#endif
    char *p;
    static const char *const names[] = {
        "Am79C970", "Am79C970A", "Am79C971", "Am79C972", "Am79C973", "Am79C975", "PCnet",
#ifdef ISA
        "Am79C960 PCnet-ISA", "Am79C961 PCnet-ISA+", "Am79C961A PCnet-ISA II",
        "Am79C965 PCnet-32"
#endif
    };
#ifdef ISA
    static const unsigned isa_ports[] = { 0x300, 0x320, 0x340, 0x360 };
    static const unsigned char dmas[] = { 5, 3, 6, 7 };
#endif

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    promisc = has_opt(r->args, "/PROMISC");
#ifdef ISA
    if ((a = opt(r->args, "/P:")) != 0)
        want_io = hexval(a) & 0x3E0;
    if ((a = opt(r->args, "/I:")) != 0)
        want_irq = decval(a) == 2 ? 9 : decval(a);
    if ((a = opt(r->args, "/D:")) != 0)
        want_dma = decval(a) & 7;
    /* nur lesend: erst die vier Jumper-Adressen, dann der PnP-Bereich
       200h-3E0h (ISA+/II, Basis vom Kernel vergeben) */
    for (i = 0; i < 20 && !isa; i++) {
        k = want_io ? want_io : i < 4 ? isa_ports[i] : 0x200 + (i - 4) * 0x20;
        if (i >= 12 && i < 16)          /* 300h-360h schon gefragt         */
            continue;
        if (isa_sig(k) && !claim(RES_IO, k, 0x20)) {
            io = k;
            isa = 1;
        }
        if (want_io)
            break;
    }
    if (!isa) {
        dputs(DN "keine AMD PCnet-ISA gefunden\n");
        return;
    }
#else
    ploc = pci_find(0x1022, 0x2000, 0);
    if (ploc == 0xFFFF) {
        dputs(DN "keine AMD PCnet-PCI gefunden\n");
        return;
    } else {
        v = pci_rd(ploc, 0x10);         /* BAR 0: I/O                      */
        if (!(v & 1)) {
            dputs(DN "BAR 0 ist kein I/O-Bereich\n");
            return;
        }
        io = (unsigned)v & 0xFFFC;
        irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
        if (claim(RES_IO, io, 0x20)) {
            dputs(DN "Ports geh\x94ren schon einem anderen Treiber\n");
            return;
        }
        v = pci_rd(ploc, 0x04);
        pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);    /* I/O + Busmaster */
    }
#endif

    if (!reset_ok()) {                  /* erst lesen: passt es?           */
        dputs(DN "Karte antwortet nicht wie eine PCnet\n");
        return;
    }
    n = chip();
#ifdef ISA
    if (n < 7) {
        dputs(DN "unbekannter ISA-Chip\n");
        return;
    }
#endif
#ifdef ISA
    sw0 = n != 10;                      /* PCnet-32 kann Stil 2 wie PCI    */
#endif
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs(DN "kein Speicher f\x81r die Puffer\n");
        return;
    }
    for (i = 0; i < 6; i++)
        reg.mac[i] = inp(io + APROM + i);
    build_rings();
#ifdef ISA
    if (!sw0)
#endif
        bcr_wr(20, 2);                  /* Software-Stil 2 (32 Bit)         */
    csr_wr(4, csr_rd(4) | 0x0800);      /* kurze Rahmen selbst auffuellen   */

#ifdef ISA
    if (isa) {
        k = 0;
        if (n == 8 || n == 9) {         /* ISA+/II: Einstellung in ISACSR8 */
            outw(io + RAP, 8);
            k = inw(io + BDP);
            if (want_dma == 0xFFFF && (k & 7) != 4 && (k & 7) != 0)
                want_dma = k & 7;
            k = (k >> 4) & 15;
            if (k < 3)
                k = 0;
        }
        ok = 0;
        if (n == 10) {                  /* VLB: Busmaster ohne DMA-Kanal   */
            ok = init_irq();
            if (!k)
                k = irq_seen;
        } else
            for (i = 0; i < 4 && !ok; i++) {
                unsigned ch = want_dma != 0xFFFF ? want_dma : dmas[i];
                if (!claim(RES_DMA, ch, 1)) {
                    dma_mode(ch, 1);
                    ok = init_irq();
                    if (ok) {
                        dma = ch;
                        if (!k)
                            k = irq_seen;
                    } else
                        dma_mode(ch, 0);
                }
                if (want_dma != 0xFFFF)
                    break;
            }
        if (!ok) {
            dputs(DN "PCnet-ISA gefunden, Initialisierung l\x84uft "
                  "auf keinem DMA-Kanal durch (/D:n)\n");
            csr_wr(0, C0_STOP);
            return;
        }
        irq = want_irq ? want_irq : k;
        build_rings();                  /* Probelauf hat Ringe nicht benutzt */
    }
#endif

    if (!try_init(0)) {
        dputs(DN "Initialisierung l\x84uft nicht durch\n");
#ifdef ISA
        if (dma != 0xFFFF)
            dma_mode(dma, 0);
#endif
        return;
    }

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | PC_SHARE, pc_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    csr_wr(0, C0_IDON | C0_STRT | (irq_on ? C0_IENA : 0));
    outw(io + RAP, 0);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, pc_send);
    reg.ctl_off = fent(1, pc_ctl);
    scat(reg.name, "PCNET");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        csr_wr(0, C0_STOP);
        if (irq_on)
            unset_irq(irq);
#ifdef ISA
        if (dma != 0xFFFF)
            dma_mode(dma, 0);
#endif
        dputs(DN "kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, "  ");
    p = scat(p, names[n]);
#ifdef ISA
    p = scat(p, " an ");
    p = hex(p, io, 3);
    p = scat(p, "h, IRQ ");
    if (irq)
        p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k == 3 ? " nicht gefunden (/I:n)" : "");
#else
    p = scat(p, " (PCI ");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k == 3 ? " ung\x81ltig" : "");
#endif
#ifdef ISA
    if (dma != 0xFFFF) {
        p = scat(p, ", DMA ");
        p = udec(p, dma);
    }
#endif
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
#ifdef ISA                              /* PCNETISA.SYS: ISA-DMA, Busmaster */
        NET_INFO(r, DRVB_ISA, DRVF_DMA, 0xFFFF);
#else
        NET_INFO(r, DRVB_PCI, DRVF_DMA, ploc);
#endif
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        csr_wr(0, C0_STOP);
        outw(io + RAP, 0);
#ifdef ISA
        if (dma != 0xFFFF)
            dma_mode(dma, 0);
#endif
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
