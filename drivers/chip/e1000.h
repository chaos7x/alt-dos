/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Intel PRO/1000: 8254x (PCI; QEMU, Proxmox, VirtualBox,
 * VMware) und 82574L (PCI Express, "e1000e"), gemeinsam fuer 5.x, 6.x und
 * 7.x. Regeln und Zugriffsnamen: hw.h, Aufrufe wie in netring.h beschrieben.
 *
 * Register nur ueber den Speicherbereich (BAR 0, E1K_REGS Byte, immer 32
 * Bit; den Zugang ueber Ports bildet QEMU nicht nach). Ringe: 24 Empfangspuffer
 * zu 2.048 Byte (kleiner kann es RCTL.BSIZE nicht sinnvoll; 8 waren fuer ein
 * Fenster von 48 KB zu wenig), dazu je Stueck memx[i]/physx[i] (E1K_BUFSZ2
 * Byte, nx Stueck, hoechstens E1K_NX) weitere 24, 8 Sendepuffer zu 1.536 Byte, klassische
 * Deskriptoren, E1K_BUFSZ Byte am Stueck. Mit E1K_NT Stuecken memt[i]/physt[i]
 * (E1K_BUFSZT Byte, tx = 1) statt der 8 insgesamt 64 Sendepuffer.
 * Senden gesammelt: solange cork gesetzt ist, erfaehrt die Karte erst nach
 * E1K_TB Rahmen davon; wer es loescht, ruft e1k_push.
 *
 * Reset (Zeiten macht die Huelle): reg und pcie setzen; e1k_stop; nur 82574:
 * e1k_hold, warten bis e1k_held (hoechstens 100 ms, sonst trotzdem weiter);
 * e1k_reset, 20 ms, warten bis e1k_ready; nur 82574: warten bis e1k_nvm
 * (100 ms), dann 40 ms; e1k_setup. Einmal: e1k_getmac -> 0 = Adresse leer,
 * dann je Wort i = 0-2 e1k_eeread, warten bis e1k_eedone, e1k_eeword. Dann
 * e1k_start (schreibt mac[] in die Karte).
 * Beim 82574 schaltet die Huelle vorher ASPM ab (Link Control), sonst kann
 * die Karte haengen. e1k_off gibt sie an die Firmware zurueck.
 * Nachschlagewerke: Intel "PCI/PCI-X Family of Gigabit Ethernet Controllers
 * Software Developer's Manual", "82574L Datasheet".
 */
#ifndef E1000_H
#define E1000_H
#include "netring.h"

#define E1K_NR      24                  /* Empfang je Stueck (durch 8
                                           teilbar)                       */
#define E1K_NX      4                   /* weitere Stuecke                */
#define E1K_BUFSZ2  (E1K_NR * E1K_RBSZ)
#define E1K_ITR     976                 /* hoechstens 4.000 Interrupts/s:
                                           in einer VM kostet jeder mehr als
                                           das Paket (Einheit 256 ns)     */
#define E1K_N       8                   /* Senden (Zweierpotenz)          */
#define E1K_NT      2                   /* Stuecke fuer den grossen Ring  */
#define E1K_NTB     32                  /* Puffer je Stueck               */
#define E1K_BUFSZT  (E1K_NTB * E1K_TBSZ)
#define E1K_TB      16                  /* so viele melden wir zusammen   */
#define E1K_RBSZ    2048u
#define E1K_TBSZ    1536u
#define E1K_OTX     ((1 + E1K_NX) * E1K_NR * 16)
#define E1K_ORB     2560
#define E1K_OTB     (E1K_ORB + E1K_NR * E1K_RBSZ)
#define E1K_BUFSZ   (E1K_OTB + E1K_N * E1K_TBSZ)        /* 64.000 Byte    */
#define E1K_REGS    0x6000u

struct e1k {
    struct netring r;
    HWREGS   reg;                       /* Fenster auf BAR 0              */
    uint8_t  promisc, pcie;             /* pcie: 82574                    */
    HWMEM    memx[E1K_NX];              /* weitere Stuecke                */
    uint32_t physx[E1K_NX];
    uint8_t  nx;
    uint8_t  nr, back;                  /* Empfangsplaetze; zurueck, aber
                                           noch nicht gemeldet            */
    HWMEM    memt[E1K_NT];              /* grosser Sendering              */
    uint32_t physt[E1K_NT];
    uint8_t  tx, cork, held;            /* vorhanden; sammeln; ungemeldet */
    uint8_t  inl, ims;                  /* Huelle holt alles schon in der
                                           Interruptroutine ab (gesperrte
                                           Interrupts): kein Maskieren je
                                           Interrupt; ims = freigegeben   */
    uint8_t  mac[6];
};

#define E1K_CTRL    0x0000
#define E1K_STATUS  0x0008
#define E1K_EECD    0x0010
#define E1K_EERD    0x0014
#define E1K_CTRLEXT 0x0018
#define E1K_ICR     0x00C0
#define E1K_ITRR    0x00C4
#define E1K_IMS     0x00D0
#define E1K_IMC     0x00D8
#define E1K_RCTL    0x0100
#define E1K_TCTL    0x0400
#define E1K_TIPG    0x0410
#define E1K_RDBAL   0x2800
#define E1K_RDBAH   0x2804
#define E1K_RDLEN   0x2808
#define E1K_RDH     0x2810
#define E1K_RDT     0x2818
#define E1K_TDBAL   0x3800
#define E1K_TDBAH   0x3804
#define E1K_TDLEN   0x3808
#define E1K_TDH     0x3810
#define E1K_TDT     0x3818
#define E1K_TXDCTL  0x3828              /* ab hier bis TARC0: 82574       */
#define E1K_TARC0   0x3840
#define E1K_GCR     0x5B00
#define E1K_GCR2    0x5B64
#define E1K_MTA     0x5200
#define E1K_RAL0    0x5400
#define E1K_RAH0    0x5404

#define E1I_TXDW    0x0001
#define E1I_LSC     0x0004
#define E1I_RXDMT   0x0010
#define E1I_RXO     0x0040
#define E1I_RXT0    0x0080
#define E1I_RX      (E1I_LSC | E1I_RXDMT | E1I_RXO | E1I_RXT0)

#pragma pack(1)
struct e1k_rd {
    uint32_t addr, addr_hi;
    uint16_t len, csum;
    uint8_t  status, err;
    uint16_t special;
};
struct e1k_td {
    uint32_t addr, addr_hi;
    uint16_t len;
    uint8_t  cso, cmd, status, css;
    uint16_t special;
};
#pragma pack()

#define E1K_RD(c, i)    ((volatile struct e1k_rd HWPTR)((c)->r.mem + ((i) << 4)))
/* der grosse Sendering (1 KB) liegt, wo sonst die 8 Sendepuffer sind */
#define E1K_TN(c)       ((uint8_t)((c)->tx ? E1K_NT * E1K_NTB : E1K_N))
#define E1K_TO(c)       ((c)->tx ? E1K_OTB : E1K_OTX)
#define E1K_TD(c, i)    ((volatile struct e1k_td HWPTR)((c)->r.mem + E1K_TO(c) + ((uint16_t)(i) << 4)))

static HWMEM e1k_tb(struct e1k *c, uint8_t i)   /* Sendepuffer i          */
{
    return c->tx ? c->memt[i / E1K_NTB] + i % E1K_NTB * E1K_TBSZ :
                   c->r.mem + E1K_OTB + i * E1K_TBSZ;
}

static HWMEM e1k_rb(struct e1k *c, uint8_t i)   /* Empfangspuffer i       */
{
    return i < E1K_NR ? c->r.mem + E1K_ORB + i * E1K_RBSZ :
                        c->memx[i / E1K_NR - 1] + i % E1K_NR * E1K_RBSZ;
}

static uint32_t e1k_rr(struct e1k *c, uint16_t r)
{
    return hm_rd32(c->reg, r);
}

static void e1k_wr(struct e1k *c, uint16_t r, uint32_t v)
{
    hm_wr32(c->reg, r, v);
}

/* --- Zuruecksetzen ------------------------------------------------------ */

static void e1k_stop(struct e1k *c)
{
    e1k_wr(c, E1K_IMC, 0xFFFFFFFFUL);
    c->ims = 0;
    e1k_wr(c, E1K_RCTL, 0);
    e1k_wr(c, E1K_TCTL, 0);
}

static void e1k_off(struct e1k *c)      /* nach e1k_stop: DRV_LOAD weg    */
{
    if (c->pcie)
        e1k_wr(c, E1K_CTRLEXT, e1k_rr(c, E1K_CTRLEXT) & ~0x10000000UL);
}

/* 82574: Busmaster anhalten; ein Reset mitten in einer Uebertragung kann
   den Bus sperren */
static void e1k_hold(struct e1k *c)
{
    e1k_wr(c, E1K_CTRL, e1k_rr(c, E1K_CTRL) | 0x04);
}

static uint8_t e1k_held(struct e1k *c)
{
    return !(e1k_rr(c, E1K_STATUS) & 0x00080000UL);
}

static void e1k_reset(struct e1k *c)
{
    e1k_wr(c, E1K_CTRL, e1k_rr(c, E1K_CTRL) | 0x04000000UL);
}

static uint8_t e1k_ready(struct e1k *c)
{
    return !(e1k_rr(c, E1K_CTRL) & 0x04000000UL);
}

static uint8_t e1k_nvm(struct e1k *c)   /* 82574: Inhalt geladen?         */
{
    return e1k_rr(c, E1K_EECD) & 0x200 ? 1 : 0;
}

static void e1k_setup(struct e1k *c)
{
    if (c->pcie) {
        /* Deskriptoren einzeln zaehlen und gleich zurueckschreiben */
        e1k_wr(c, E1K_TXDCTL, (e1k_rr(c, E1K_TXDCTL) & ~0x003F0000UL) | 0x01410000UL);
        e1k_wr(c, E1K_TARC0, (e1k_rr(c, E1K_TARC0) & ~0x78000000UL) | 0x04000000UL);
        e1k_wr(c, E1K_CTRL, e1k_rr(c, E1K_CTRL) & ~0x20000000UL);
        /* DRV_LOAD: der Treiber fuehrt die Karte, nicht die Firmware */
        e1k_wr(c, E1K_CTRLEXT, (e1k_rr(c, E1K_CTRLEXT) & ~0x00800000UL) | 0x10400000UL);
        e1k_wr(c, E1K_GCR, e1k_rr(c, E1K_GCR) | 0x00400000UL);
        e1k_wr(c, E1K_GCR2, e1k_rr(c, E1K_GCR2) | 1);
    }
    e1k_wr(c, E1K_IMC, 0xFFFFFFFFUL);
    c->ims = 0;
    (void)e1k_rr(c, E1K_ICR);
    /* SLU, ASDE; ohne ILOS und PHY_RST */
    e1k_wr(c, E1K_CTRL, (e1k_rr(c, E1K_CTRL) | 0x60) & ~0x88UL);
}

/* --- Adresse ------------------------------------------------------------ */

static uint8_t e1k_getmac(struct e1k *c)        /* laedt die Karte selbst */
{
    uint32_t v = e1k_rr(c, E1K_RAL0);
    uint8_t i, o = 0;
    for (i = 0; i < 6; i++) {
        if (i == 4)
            v = e1k_rr(c, E1K_RAH0);
        c->mac[i] = (uint8_t)v;
        o |= c->mac[i];
        v >>= 8;
    }
    return o ? 1 : 0;
}

static void e1k_eeread(struct e1k *c, uint8_t i)
{
    e1k_wr(c, E1K_EERD, (c->pcie ? (uint16_t)i << 2 : (uint16_t)i << 8) | 1);
}

static uint8_t e1k_eedone(struct e1k *c)
{
    return e1k_rr(c, E1K_EERD) & (c->pcie ? 0x02 : 0x10) ? 1 : 0;
}

static void e1k_eeword(struct e1k *c, uint8_t i)
{
    uint16_t v = (uint16_t)(e1k_rr(c, E1K_EERD) >> 16);
    c->mac[2 * i] = (uint8_t)v;
    c->mac[2 * i + 1] = v >> 8;
}

/* --- Betrieb ------------------------------------------------------------ */

static void e1k_mode(struct e1k *c)
{
    /* EN, BAM, MPE, SECRC, Puffer 2048; UPE */
    e1k_wr(c, E1K_RCTL, 0x04008012UL | (c->promisc ? 0x08 : 0));
}

static void e1k_start(struct e1k *c)
{
    volatile struct e1k_rd HWPTR d;
    volatile struct e1k_td HWPTR t;
    uint16_t i;

    e1k_wr(c, E1K_RAL0, c->mac[0] | (uint16_t)c->mac[1] << 8 |
           (uint32_t)(c->mac[2] | (uint16_t)c->mac[3] << 8) << 16);
    e1k_wr(c, E1K_RAH0, c->mac[4] | (uint16_t)c->mac[5] << 8 | 0x80000000UL);
    for (i = 0; i < 512; i += 4)
        e1k_wr(c, E1K_MTA + i, 0);
    c->nr = (uint8_t)((1 + c->nx) * E1K_NR);
    c->back = 0;
    for (i = 0; i < c->nr; i++) {
        d = E1K_RD(c, i);
        d->addr = i < E1K_NR ? c->r.phys + E1K_ORB + i * E1K_RBSZ :
                               c->physx[i / E1K_NR - 1] + i % E1K_NR * E1K_RBSZ;
        d->addr_hi = 0;
        d->len = d->csum = d->special = 0;
        d->status = d->err = 0;
    }
    c->held = 0;
    for (i = 0; i < E1K_TN(c); i++) {
        t = E1K_TD(c, i);
        t->addr = c->tx ? c->physt[i / E1K_NTB] + i % E1K_NTB * E1K_TBSZ :
                          c->r.phys + E1K_OTB + i * E1K_TBSZ;
        t->addr_hi = 0;
        t->len = t->special = 0;
        t->cso = t->css = t->cmd = 0;
        t->status = 1;
    }
    c->r.rxi = c->r.txi = c->r.txd = c->r.txn = 0;
    e1k_wr(c, E1K_RDBAL, c->r.phys);
    e1k_wr(c, E1K_RDBAH, 0);
    e1k_wr(c, E1K_RDLEN, c->nr * 16);
    e1k_wr(c, E1K_RDH, 0);
    e1k_wr(c, E1K_RDT, c->nr - 1);
    e1k_wr(c, E1K_ITRR, E1K_ITR);
    e1k_wr(c, E1K_TDBAL, c->r.phys + E1K_TO(c));
    e1k_wr(c, E1K_TDBAH, 0);
    e1k_wr(c, E1K_TDLEN, E1K_TN(c) * 16);
    e1k_wr(c, E1K_TDH, 0);
    e1k_wr(c, E1K_TDT, 0);
    e1k_wr(c, E1K_TIPG, c->pcie ? 0x00602008UL : 0x0060200AUL);
    e1k_wr(c, E1K_TCTL, 0x0004010AUL);  /* EN, PSP, CT 10h, COLD 40h      */
    e1k_mode(c);
    (void)e1k_rr(c, E1K_ICR);
}

static void e1k_reap(struct e1k *c)     /* fertige Sendeplaetze           */
{
    while (c->r.txn && (E1K_TD(c, c->r.txd)->status & 1)) {
        c->r.tx_ok++;
        c->r.txd = (c->r.txd + 1) & (E1K_TN(c) - 1);
        c->r.txn--;
    }
}

static uint8_t e1k_irq(struct e1k *c)
{
    uint16_t s = (uint16_t)e1k_rr(c, E1K_ICR);  /* Lesen quittiert        */
    if (!(s & (E1I_RX | E1I_TXDW)))
        return 0;
    if (!c->inl)
        e1k_wr(c, E1K_IMC, 0xFFFFFFFFUL);
    if (s & E1I_RXO)
        c->r.rx_miss++;
    e1k_reap(c);
    return 1;
}

static void e1k_unmask(struct e1k *c, uint8_t txwait)
{
    if (c->inl && c->ims && !txwait)
        return;
    c->ims = 1;
    e1k_wr(c, E1K_IMS, E1I_RX | (txwait ? E1I_TXDW : 0));
}

/* gesammelte Plaetze melden (jeder Registerzugriff ist in einer VM teuer) */
static void e1k_tell(struct e1k *c)
{
    if (c->back)
        e1k_wr(c, E1K_RDT, (c->r.rxi ? c->r.rxi : c->nr) - 1);
    c->back = 0;
}

/* Platz zurueck an die Karte; QEMU schreibt len und err nicht immer */
static void e1k_give(struct e1k *c)
{
    volatile struct e1k_rd HWPTR d = E1K_RD(c, c->r.rxi);
    d->status = 0;
    d->err = 0;
    d->len = 0;
    if (++c->r.rxi == c->nr)
        c->r.rxi = 0;
    if (++c->back >= c->nr >> 2)
        e1k_tell(c);
}

static HWMEM e1k_rx(struct e1k *c)
{
    volatile struct e1k_rd HWPTR d;
    for (;;) {
        d = E1K_RD(c, c->r.rxi);
        if (!(d->status & 1))
            return 0;
        c->r.len = d->len;
        if ((d->status & 2) && !(d->err & 0x97) && c->r.len >= 14 && c->r.len <= 1518)
            return e1k_rb(c, c->r.rxi);
        c->r.rx_err++;
        e1k_give(c);
    }
}

static void e1k_rxdone(struct e1k *c)
{
    c->r.rx_ok++;
    e1k_give(c);
}

static void e1k_more(struct e1k *c) { e1k_tell(c); }

/* gesammelte Rahmen der Karte melden */
static void e1k_push(struct e1k *c)
{
    if (c->held)
        e1k_wr(c, E1K_TDT, c->r.txi);
    c->held = 0;
}

/* ein Platz bleibt frei, sonst waere TDT = TDH ("leer") */
static HWMEM e1k_txbuf(struct e1k *c)
{
    e1k_reap(c);
    if (c->r.txn >= E1K_TN(c) - 1) {
        e1k_push(c);
        return 0;
    }
    return e1k_tb(c, c->r.txi);
}

static void e1k_send(struct e1k *c, uint16_t len)
{
    volatile struct e1k_td HWPTR d = E1K_TD(c, c->r.txi);
    HWMEM t = e1k_tb(c, c->r.txi);
    while (len < 60)
        t[len++] = 0;
    d->len = len;
    d->cso = d->css = 0;
    d->special = 0;
    d->status = 0;
    d->cmd = 0x0B;                      /* EOP, IFCS, RS                  */
    c->r.txi = (c->r.txi + 1) & (E1K_TN(c) - 1);
    c->r.txn++;
    if (++c->held >= E1K_TB || !c->cork)
        e1k_push(c);
}

static uint16_t e1k_link(struct e1k *c)
{
    uint16_t s = (uint16_t)e1k_rr(c, E1K_STATUS), v = s >> 6 & 3;
    return (s & 2 ? 1 : 0) | (s & 1 ? 2 : 0) | (v == 0 ? 1 : v == 1 ? 10 : 100) << 8;
}

static void e1k_count(struct e1k *c)
{
    e1k_reap(c);
}

#endif
