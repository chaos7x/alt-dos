/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern VIA Rhine, fuer 6.x und 7.x: VT86C100A (Rhine I), VT6102
 * (Rhine II, auch in den Suedbruecken VT8233/8235/8237), VT6105/VT6105M (Rhine
 * III), PCI 1106h:3043h, 3065h, 3106h, 3053h. Aufrufe: netring.h.
 *
 * Register ueber BAR 0 (Ports). Eintraege zu 16 Byte (Status, Laenge, Puffer,
 * naechster). Nachschlagewerk: Datenblatt VT6102.
 *
 * Zuruecksetzen: rhi_reset, warten bis rhi_ready (ab VT6102 nach 20 ms rhi_force);
 *   VT86C100A: 10 ms Ruhe; rhi_eeload, warten bis rhi_eeready (MAC aus dem
 *   EEPROM), rhi_mac; dann rhi_start
 */
#ifndef RHINE_H
#define RHINE_H
#include "netring.h"

struct rhi {
    hwreg_t  io;
    struct netring r;
    uint16_t dev;                       /* PCI-Geraetekennung             */
    uint8_t  promisc;
    uint8_t  tcr;                       /* intern: Sendeschwelle          */
};

#define RH_PAR      0x00
#define RH_RCR      0x06
#define RH_TCR      0x07
#define RH_CR0      0x08
#define RH_CR1      0x09
#define RH_ISR      0x0C                /* 16 Bit, 1 schreiben quittiert  */
#define RH_IMR      0x0E
#define RH_MAR      0x10
#define RH_CURRD    0x18
#define RH_CURTD    0x1C
#define RH_MIISR    0x6D
#define RH_EECSR    0x74
#define RH_MISC1    0x81                /* Bit 6 erzwingt den Reset       */

#define RHC_STOP    0x04
#define RHC_TDMD    0x20
#define RHC_RDMD    0x40
#define RHC_RUN     0x1A                /* STRT, RXON, TXON               */

#define RHI_TX      0x0002
#define RHI_TXBAD   0x2008              /* Fehler, abgebrochen            */
#define RHI_RX      0x1425              /* Rahmen, Fehler, kein Puffer, Ueberlauf */
#define RHI_PCI     0x0040
#define RHI_ALL     (RHI_RX | RHI_TX | RHI_TXBAD | RHI_PCI)

static void rhi_reset(struct rhi *c)
{
    hw_wr16(c->io, RH_IMR, 0);
    hw_wr8(c->io, RH_CR1, 0x80);
}

static uint8_t rhi_ready(struct rhi *c) { return !(hw_rd8(c->io, RH_CR1) & 0x80); }

static void rhi_force(struct rhi *c)    /* Reset haengt: erzwingen        */
{
    if (c->dev != 0x3043)
        hw_wr8(c->io, RH_MISC1, 0x40);
}

static void rhi_eeload(struct rhi *c) { hw_wr8(c->io, RH_EECSR, hw_rd8(c->io, RH_EECSR) | 0x20); }
static uint8_t rhi_eeready(struct rhi *c) { return !(hw_rd8(c->io, RH_EECSR) & 0x20); }
static uint8_t rhi_mac(struct rhi *c, uint8_t i) { return hw_rd8(c->io, RH_PAR + i); }

static void rhi_mode(struct rhi *c)     /* Schwelle, Mehrfache, Rundruf   */
{
    hw_wr8(c->io, RH_RCR, c->promisc ? 0x7C : 0x6C);
}

static void rhi_stop(struct rhi *c)
{
    hw_wr16(c->io, RH_IMR, 0);
    hw_wr8(c->io, RH_CR0, RHC_STOP);
}

static void rhi_start(struct rhi *c)
{
    HWMEM d;
    uint8_t i;

    nr_reset(&c->r);
    for (i = 0; i < NR_RX; i++) {
        d = c->r.mem + NR_ORX + (i << 4);
        hm_wr32(d, 8, nr_rbphys(&c->r, i));
        hm_wr32(d, 12, nr_rdphys(&c->r, i + 1));
        hm_wr32(d, 4, NR_BSZ);
        hm_wr32(d, 0, 0x80000000UL);
    }
    for (i = 0; i < NR_TX; i++) {
        d = nr_td(&c->r, i);
        hm_wr32(d, 0, 0);
        hm_wr32(d, 4, 0);
        hm_wr32(d, 8, nr_tbphys(&c->r, i));
        hm_wr32(d, 12, nr_tdphys(&c->r, i + 1));
    }
    hw_wr32(c->io, RH_CURRD, nr_rdphys(&c->r, 0));
    hw_wr32(c->io, RH_CURTD, nr_tdphys(&c->r, 0));
    for (i = 0; i < 8; i++)
        hw_wr8(c->io, RH_MAR + i, 0xFF);
    rhi_mode(c);
    if (!c->tcr)
        c->tcr = 0x20;
    hw_wr8(c->io, RH_TCR, c->tcr);      /* Sendeschwelle, keine Schleife  */
    hw_wr16(c->io, RH_ISR, 0xFFFF);
    hw_wr8(c->io, RH_CR0, RHC_RUN);
}

static void rhi_count(struct rhi *c)    /* Gesendetes abraeumen           */
{
    HWMEM d;
    uint16_t s;
    while (c->r.txn) {
        d = nr_td(&c->r, c->r.txd);
        if (hw_get16(d + 2) & 0x8000)
            break;
        s = hw_get16(d);
        if (s & 0x8000) {
            c->r.tx_err++;
            /* Unterlauf: der Bus kam nicht nach, spaeter anfangen */
            if ((s & 0x1800 || (c->dev == 0x3043 && s & 2)) && c->tcr < 0xE0) {
                c->tcr += 0x20;
                hw_wr8(c->io, RH_TCR, c->tcr);
            }
        } else
            c->r.tx_ok++;
        nr_txfree(&c->r);
    }
}

static uint16_t rhi_irq(struct rhi *c)
{
    uint16_t s = hw_rd16(c->io, RH_ISR);
    if (s == 0xFFFF || !(s & RHI_ALL))
        return 0;
    hw_wr16(c->io, RH_IMR, 0);
    hw_wr16(c->io, RH_ISR, s);
    if (s & RHI_TXBAD) {                /* Sender nach Fehler wieder an   */
        rhi_count(c);
        hw_wr8(c->io, RH_CR0, RHC_RUN | RHC_TDMD);
    }
    return s;
}

static void rhi_unmask(struct rhi *c, uint8_t txwait)
{
    hw_wr16(c->io, RH_IMR, RHI_RX | RHI_PCI | RHI_TXBAD | (txwait ? RHI_TX : 0));
}

static void rhi_rxnext(struct rhi *c)
{
    hm_wr32(nr_rd(&c->r), 0, 0x80000000UL);
    nr_rxnext(&c->r);
}

static HWMEM rhi_rx(struct rhi *c)
{
    HWMEM d;
    uint16_t h, n;
    uint8_t k;
    for (k = 0; k < NR_RX; k++) {
        d = nr_rd(&c->r);
        h = hw_get16(d + 2);
        if (h & 0x8000)
            break;
        n = (h & 0x07FF) - 4;           /* ohne FCS                       */
        if ((hw_get16(d) & 0x8300) == 0x8300 && n >= 14 && n <= 1514) {
            c->r.len = n;               /* heil, Anfang und Ende          */
            return nr_rb(&c->r);
        }
        c->r.rx_err++;
        rhi_rxnext(c);
    }
    return 0;
}

static void rhi_rxdone(struct rhi *c)
{
    c->r.rx_ok++;
    rhi_rxnext(c);
}

static void rhi_more(struct rhi *c)     /* falls der Chip wartete         */
{
    hw_wr8(c->io, RH_CR0, RHC_RUN | RHC_RDMD);
}

static HWMEM rhi_txbuf(struct rhi *c)
{
    if (c->r.txn >= NR_TX)
        rhi_count(c);
    return nr_tb(&c->r);
}

static void rhi_send(struct rhi *c, uint16_t len)
{
    HWMEM d = nr_td(&c->r, c->r.txi);
    len = nr_pad(&c->r, len);
    /* Interrupt, Ende, Anfang; Bit 15 (Ringbetrieb) setzen Linux und die
       BSD ebenso immer */
    hm_wr32(d, 4, 0x00E08000UL | len);
    hm_wr32(d, 0, 0x80000000UL);
    nr_txnext(&c->r);
    hw_wr8(c->io, RH_CR0, RHC_RUN | RHC_TDMD);
}

static uint16_t rhi_link(struct rhi *c)
{
    uint8_t m = hw_rd8(c->io, RH_MIISR);
    return (m & 2 ? 0 : 1) | (m & 1 ? 0x0100 : 0x0A00);
}

#endif
