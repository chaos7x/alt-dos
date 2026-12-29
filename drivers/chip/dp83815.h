/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern National Semiconductor DP83815/DP83816 "MacPhyter", fuer
 * 6.x und 7.x (PCI 100Bh:0020h; Netgear FA311/FA312, viele Boards). Aufrufe:
 * netring.h.
 *
 * Register ueber BAR 0 (Ports, 256 Byte, 32 Bit). Eintraege zu 12 Byte (Verweis,
 * CMDSTS, Puffer). OWN ist beim Empfang umgekehrt: 1 = fertig fuer uns. Laeuft
 * der Empfang leer, geht er in den Leerlauf; dpm_more schaltet ihn wieder ein.
 * Das Statusregister loescht sich beim Lesen. Nachschlagewerk: Datenblatt
 * DP83815.
 *
 * Zuruecksetzen: dpm_reset, warten bis dpm_ready; beim ersten Mal dpm_mac (die
 *   Karte holt sie beim Einschalten aus dem EEPROM); dpm_phy; dpm_start (setzt
 *   die MAC wieder ein, ein Reset loescht sie)
 * Einmal je Sekunde: dpm_tick; 1 = das PHY hat sich von selbst zurueckgesetzt,
 *   Karte neu einrichten
 */
#ifndef DP83815_H
#define DP83815_H
#include "netring.h"

struct dpm {
    hwreg_t  io;
    struct netring r;
    uint8_t  mac[6];
    uint8_t  promisc;
    uint8_t  intphy;                    /* dpm_phy: eingebautes PHY in Betrieb */
    /* intern */
    uint8_t  linked;
    uint8_t  thr;                       /* Sendeschwelle in 32 Byte       */
    uint16_t srr, dsp;                  /* Chipstand; erwartetes DSPCFG   */
};

#define DP_CR       0x00
#define DP_CFG      0x04
#define DP_ISR      0x10
#define DP_IMR      0x14
#define DP_IER      0x18
#define DP_TXDP     0x20
#define DP_TXCFG    0x24
#define DP_RXDP     0x30
#define DP_RXCFG    0x34
#define DP_CLKRUN   0x3C
#define DP_RFCR     0x48
#define DP_RFDR     0x4C
#define DP_SRR      0x58
#define DP_PGSEL    0xCC                /* 1 = die vier folgenden (PHY)   */
#define DP_PMDCSR   0xE4
#define DP_DSPCFG   0xF4
#define DP_SDCFG    0xF8
#define DP_TSTDAT   0xFC

#define DPC_TXE     0x0001
#define DPC_RXE     0x0004
#define DPC_OFF     0x000A              /* Empfang, Senden aus            */
#define DPC_RST     0x0100

#define DPI_RX      0x0035
#define DPI_TX      0x0140
#define DPI_TXURN   0x0400
#define DPI_ALL     (DPI_RX | DPI_TX | DPI_TXURN)

static void dpm_reset(struct dpm *c)
{
    hw_wr32(c->io, DP_IER, 0);
    hw_wr32(c->io, DP_CR, DPC_RST);
}

static uint8_t dpm_ready(struct dpm *c) { return !((uint16_t)hw_rd32(c->io, DP_CR) & DPC_RST); }

static uint8_t dpm_mac(struct dpm *c, uint8_t i)        /* aus dem Adressfilter */
{
    hw_wr32(c->io, DP_RFCR, i & 6);
    return (uint8_t)((uint16_t)hw_rd32(c->io, DP_RFDR) >> (i & 1 ? 8 : 0));
}

static uint16_t dpm_cfg(struct dpm *c) { return (uint16_t)(hw_rd32(c->io, DP_CFG) >> 16); }

/* PHY im Chip so einstellen, wie es das Datenblatt fuer 100 Mbit empfiehlt;
   DSPCFG dient danach als Merker: aendert es sich von selbst, hat sich das
   PHY zurueckgesetzt */
static void dpm_phy(struct dpm *c)
{
    uint16_t k;
    c->srr = (uint16_t)hw_rd32(c->io, DP_SRR);
    c->intphy = !((uint16_t)hw_rd32(c->io, DP_CFG) & 0x1000);
    c->linked = 0;
    if (!c->intphy)
        return;
    for (k = 0; k < 500; k++) {         /* nimmt es erst nach einer Weile */
        hw_wr16(c->io, DP_PGSEL, 1);
        hw_wr16(c->io, DP_PMDCSR, 0x189C);
        hw_wr16(c->io, DP_TSTDAT, 0);
        c->dsp = c->srr <= 0x0302 ? 0x5040 : hw_rd16(c->io, DP_DSPCFG) | 0x1000;
        hw_wr16(c->io, DP_DSPCFG, c->dsp);
        hw_wr16(c->io, DP_SDCFG, 0x008C);
        hw_wr16(c->io, DP_PGSEL, 0);
        hw_rd32(c->io, DP_CFG);
        hw_wr16(c->io, DP_PGSEL, 1);
        if (hw_rd16(c->io, DP_DSPCFG) != c->dsp)
            c->dsp = 0;
        hw_wr16(c->io, DP_PGSEL, 0);
        if (c->dsp)
            return;
    }
    c->intphy = 0;                      /* antwortet nicht: lassen        */
}

/* 100 Mbit an kurzem Kabel: der Entzerrer (bis Stand DP83816 A4) kann sich
   falsch einstellen, dann hagelt es Pruefsummenfehler. Wert aus dem Bereich,
   den National nennt, ersetzen und festhalten, bis das Kabel abgezogen wird */
static void dpm_cable(struct dpm *c, uint8_t on)
{
    uint16_t v;
    if (c->srr >= 0x0505)
        return;
    hw_wr16(c->io, DP_PGSEL, 1);
    if (!on) {
        c->dsp = hw_rd16(c->io, DP_DSPCFG) & ~0x0020;
        hw_wr16(c->io, DP_DSPCFG, c->dsp);
    } else if (dpm_cfg(c) & 0x4000) {
        v = hw_rd16(c->io, DP_TSTDAT) & 0xFF;
        if (v < 0x80 || v >= 0xD8) {
            hw_wr16(c->io, DP_TSTDAT, 0xE8);
            c->dsp = hw_rd16(c->io, DP_DSPCFG) | 0x0020;
            hw_wr16(c->io, DP_DSPCFG, c->dsp);
        }
    }
    hw_wr16(c->io, DP_PGSEL, 0);
}

static uint8_t dpm_tick(struct dpm *c)
{
    uint16_t k;
    if (!c->intphy)
        return 0;
    hw_wr16(c->io, DP_PGSEL, 1);
    k = hw_rd16(c->io, DP_DSPCFG);
    hw_wr16(c->io, DP_PGSEL, 0);
    if (k != c->dsp)
        return 1;
    k = dpm_cfg(c) >> 15;
    if (k != c->linked) {
        c->linked = (uint8_t)k;
        dpm_cable(c, c->linked);
    }
    return 0;
}

/* Empfang an; Rundruf, alle Mehrfachen, eigene, promisc: alle */
static void dpm_mode(struct dpm *c)
{
    hw_wr32(c->io, DP_RFCR, c->promisc ? 0xF8000000UL : 0xE8000000UL);
}

/* Auffuellen, DMA 256, Schwellen */
static void dpm_txcfg(struct dpm *c) { hw_wr32(c->io, DP_TXCFG, 0x10D01000UL | c->thr); }

static void dpm_stop(struct dpm *c)
{
    hw_wr32(c->io, DP_IER, 0);
    hw_wr32(c->io, DP_CR, DPC_OFF);
}

static void dpm_more(struct dpm *c) { hw_wr32(c->io, DP_CR, DPC_RXE); }

static void dpm_start(struct dpm *c)
{
    HWMEM d;
    uint8_t i;

    hw_wr32(c->io, DP_CLKRUN, 0);       /* PME aus                        */
    for (i = 0; i < 3; i++) {
        hw_wr32(c->io, DP_RFCR, i * 2);
        hw_wr32(c->io, DP_RFDR, c->mac[2 * i] | (uint16_t)c->mac[2 * i + 1] << 8);
    }
    nr_reset(&c->r);
    for (i = 0; i < NR_RX; i++) {
        d = c->r.mem + NR_ORX + (i << 4);
        hm_wr32(d, 0, nr_rdphys(&c->r, i + 1));
        hm_wr32(d, 8, nr_rbphys(&c->r, i));
        hm_wr32(d, 4, NR_BSZ);
    }
    for (i = 0; i < NR_TX; i++) {
        d = nr_td(&c->r, i);
        hm_wr32(d, 0, nr_tdphys(&c->r, i + 1));
        hm_wr32(d, 8, nr_tbphys(&c->r, i));
        hm_wr32(d, 4, 0);
    }
    hw_wr32(c->io, DP_RXDP, nr_rdphys(&c->r, 0));
    hw_wr32(c->io, DP_TXDP, nr_tdphys(&c->r, 0));
    if (!c->thr)
        c->thr = 2;
    dpm_txcfg(c);
    hw_wr32(c->io, DP_RXCFG, 0x00500020UL);     /* DMA 256, Schwelle      */
    dpm_mode(c);
    hw_rd32(c->io, DP_ISR);
    dpm_more(c);
}

static void dpm_count(struct dpm *c)
{
    uint16_t s;
    while (c->r.txn) {
        s = hw_get16(nr_td(&c->r, c->r.txd) + 6);
        if (s & 0x8000)
            break;
        if (s & 0x0800)
            c->r.tx_ok++;
        else
            c->r.tx_err++;
        nr_txfree(&c->r);
    }
}

static uint16_t dpm_irq(struct dpm *c)
{
    uint32_t v = hw_rd32(c->io, DP_ISR);
    uint16_t s = (uint16_t)v & DPI_ALL;
    if (v == 0xFFFFFFFFUL || !s)
        return 0;
    hw_wr32(c->io, DP_IER, 0);
    if (s & DPI_TXURN) {                /* Unterlauf: der Bus kam nicht   */
        dpm_count(c);                   /* nach, spaeter anfangen         */
        if (c->thr < 1472 / 32) {
            c->thr += 2;
            dpm_txcfg(c);
        }
        hw_wr32(c->io, DP_CR, DPC_TXE);
    }
    return s;
}

static void dpm_unmask(struct dpm *c, uint8_t txwait)
{
    hw_wr32(c->io, DP_IMR, DPI_RX | DPI_TXURN | (txwait ? DPI_TX : 0));
    hw_wr32(c->io, DP_IER, 1);
}

static void dpm_rxnext(struct dpm *c)
{
    hm_wr32(nr_rd(&c->r), 4, NR_BSZ);   /* wieder dem Chip                */
    nr_rxnext(&c->r);
}

static HWMEM dpm_rx(struct dpm *c)
{
    HWMEM d;
    uint16_t h, n;
    uint8_t k;
    for (k = 0; k < NR_RX; k++) {
        d = nr_rd(&c->r);
        h = hw_get16(d + 6);
        if (!(h & 0x8000))              /* noch nicht gefuellt            */
            break;
        n = (hw_get16(d + 4) & 0x0FFF) - 4;     /* ohne FCS               */
        if ((h & 0x4800) == 0x0800 && n >= 14 && n <= 1514) {
            c->r.len = n;               /* heil und ganz                  */
            return nr_rb(&c->r);
        }
        c->r.rx_err++;
        dpm_rxnext(c);
    }
    return 0;
}

static void dpm_rxdone(struct dpm *c)
{
    c->r.rx_ok++;
    dpm_rxnext(c);
}

static HWMEM dpm_txbuf(struct dpm *c)
{
    if (c->r.txn >= NR_TX)
        dpm_count(c);
    return nr_tb(&c->r);
}

static void dpm_send(struct dpm *c, uint16_t len)
{
    HWMEM d = nr_td(&c->r, c->r.txi);
    len = nr_pad(&c->r, len);
    hm_wr32(d, 4, 0x80000000UL | len);
    nr_txnext(&c->r);
    hw_wr32(c->io, DP_CR, DPC_TXE);
}

static uint16_t dpm_link(struct dpm *c)
{
    uint16_t v = dpm_cfg(c);
    return (v & 0x8000 ? 1 : 0) | (v & 0x2000 ? 2 : 0) | (v & 0x4000 ? 0x0A00 : 0x0100);
}

#endif
