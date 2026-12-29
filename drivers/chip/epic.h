/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern SMC EtherPower II, fuer 6.x und 7.x: SMC 83C170 "EPIC/100"
 * und 83C175 "EPIC/C" (PCI 10B8h:0005h, 0006h). Aufrufe: netring.h.
 *
 * Register ueber BAR 0 (Ports, 256 Byte, 32 Bit). Nachschlagewerk: Datenblatt
 * 83C170.
 *
 * Zuruecksetzen: epi_reset, 10 ms warten, epi_wake; beim ersten Mal epi_mac
 *   (die Karte holt sie beim Einschalten aus dem EEPROM) und epi_phy; dann
 *   epi_start (setzt die MAC wieder ein, ein Reset loescht sie)
 */
#ifndef EPIC_H
#define EPIC_H
#include "netring.h"

struct epi {
    hwreg_t  io;
    struct netring r;
    uint8_t  mac[6];
    uint8_t  promisc;
    uint8_t  late;                      /* intern: erst den ganzen Rahmen
                                           holen, dann senden             */
    uint8_t  phy;                       /* epi_phy: Adresse, 0 = keiner   */
};

#define EP_CMD      0x00
#define EP_INTSTAT  0x04
#define EP_INTMASK  0x08
#define EP_GENCTL   0x0C
#define EP_TEST1    0x1C
#define EP_MIICTRL  0x30
#define EP_MIIDATA  0x34
#define EP_LAN0     0x40
#define EP_MC0      0x50
#define EP_RXCON    0x60
#define EP_TXCON    0x70
#define EP_PRCDAR   0x84
#define EP_PTCDAR   0xC4

#define EPC_RXON    0x0A                /* Empfang an, Plaetze sind da    */
#define EPC_TXQ     0x04
#define EPC_TXUGO   0x80                /* weiter nach Unterlauf          */
#define EPC_HALT    0x61

#define EPI_RX      0x001D
#define EPI_TX      0x0020
#define EPI_TXUNDER 0x0100
#define EPI_PCI     0x1000
#define EPI_ALL     (EPI_RX | EPI_TX | EPI_TXUNDER | EPI_PCI)

static void epi_reset(struct epi *c)
{
    hw_wr32(c->io, EP_INTMASK, 0);
    hw_wr32(c->io, EP_GENCTL, 0x4001);
}

static void epi_wake(struct epi *c)
{
    hw_wr32(c->io, EP_INTMASK, 0);
    hw_wr32(c->io, EP_TEST1, 0x0008);   /* MII-Schnittstelle an           */
}

static uint8_t epi_mac(struct epi *c, uint8_t i)
{
    return (uint8_t)(hw_rd16(c->io, EP_LAN0 + (i >> 1) * 4) >> (i & 1 ? 8 : 0));
}

static uint16_t epi_mii(struct epi *c, uint8_t a, uint8_t r)
{
    uint16_t k;
    hw_wr32(c->io, EP_MIICTRL, (uint16_t)a << 9 | (uint16_t)r << 4 | 1);
    for (k = 0; k < 5000 && hw_rd8(c->io, EP_MIICTRL) & 1; k++)
        ;
    return hw_rd16(c->io, EP_MIIDATA);
}

static void epi_mode(struct epi *c)     /* Rundruf, alle Mehrfachen       */
{
    hw_wr32(c->io, EP_RXCON, c->promisc ? 0x2C : 0x0C);
}

/* Halbduplex, Wiederholungen; Bit 0: senden, bevor alles da ist */
static void epi_txcon(struct epi *c) { hw_wr32(c->io, EP_TXCON, c->late ? 0x78 : 0x79); }

static void epi_stop(struct epi *c)
{
    hw_wr32(c->io, EP_INTMASK, 0);
    hw_wr32(c->io, EP_CMD, EPC_HALT);
}

static void epi_more(struct epi *c) { hw_wr32(c->io, EP_CMD, EPC_RXON); }

static void epi_give(HWMEM d)
{
    hm_wr32(d, 8, NR_BSZ);
    hm_wr32(d, 0, 0x8000);
}

static void epi_start(struct epi *c)
{
    HWMEM d;
    uint8_t i;

    for (i = 0; i < 3; i++)
        hw_wr32(c->io, EP_LAN0 + i * 4, c->mac[2 * i] | (uint16_t)c->mac[2 * i + 1] << 8);
    nr_reset(&c->r);
    for (i = 0; i < NR_RX; i++) {
        d = c->r.mem + NR_ORX + (i << 4);
        hm_wr32(d, 4, nr_rbphys(&c->r, i));
        hm_wr32(d, 12, nr_rdphys(&c->r, i + 1));
        epi_give(d);
    }
    for (i = 0; i < NR_TX; i++) {
        d = nr_td(&c->r, i);
        hm_wr32(d, 0, 0);
        hm_wr32(d, 4, nr_tbphys(&c->r, i));
        hm_wr32(d, 8, 0);
        hm_wr32(d, 12, nr_tdphys(&c->r, i + 1));
    }
    hw_wr32(c->io, EP_PRCDAR, nr_rdphys(&c->r, 0));
    hw_wr32(c->io, EP_PTCDAR, nr_tdphys(&c->r, 0));
    for (i = 0; i < 4; i++)
        hw_wr32(c->io, EP_MC0 + i * 4, 0xFFFF);
    epi_mode(c);
    epi_txcon(c);
    hw_wr32(c->io, EP_INTSTAT, 0x0007FFFFUL);
    hw_wr32(c->io, EP_GENCTL, 0x0412);
    epi_more(c);
}

static void epi_count(struct epi *c)
{
    uint16_t s;
    while (c->r.txn) {
        s = hw_get16(nr_td(&c->r, c->r.txd));
        if (s & 0x8000)
            break;
        if (s & 1)
            c->r.tx_ok++;
        else
            c->r.tx_err++;
        nr_txfree(&c->r);
    }
}

static uint16_t epi_irq(struct epi *c)
{
    uint32_t s = hw_rd32(c->io, EP_INTSTAT);
    if (s == 0xFFFFFFFFUL || !((uint16_t)s & EPI_ALL))
        return 0;
    hw_wr32(c->io, EP_INTMASK, 0);
    hw_wr32(c->io, EP_INTSTAT, s & 0x0007FFFFUL);
    if ((uint16_t)s & EPI_TXUNDER) {    /* PCI-Bus zu langsam: ab jetzt   */
        epi_count(c);                   /* erst den ganzen Rahmen holen   */
        c->late = 1;
        epi_txcon(c);
        hw_wr32(c->io, EP_CMD, EPC_TXUGO);
    }
    return (uint16_t)s & EPI_ALL;
}

static void epi_unmask(struct epi *c, uint8_t txwait)
{
    hw_wr32(c->io, EP_INTMASK, EPI_RX | EPI_PCI | EPI_TXUNDER | (txwait ? EPI_TX : 0));
}

static void epi_rxnext(struct epi *c)
{
    epi_give(nr_rd(&c->r));
    nr_rxnext(&c->r);
}

static HWMEM epi_rx(struct epi *c)
{
    HWMEM d;
    uint16_t s, n;
    uint8_t k;
    for (k = 0; k < NR_RX; k++) {
        d = nr_rd(&c->r);
        s = hw_get16(d);
        if (s & 0x8000)
            break;
        n = (hw_get16(d + 2) & 0x7FFF) - 4;     /* ohne FCS               */
        if ((s & 0x2007) == 1 && n >= 14 && n <= 1514) {
            c->r.len = n;               /* heil, keine Fehlerbits         */
            return nr_rb(&c->r);
        }
        c->r.rx_err++;
        epi_rxnext(c);
    }
    return 0;
}

static void epi_rxdone(struct epi *c)
{
    c->r.rx_ok++;
    epi_rxnext(c);
}

static HWMEM epi_txbuf(struct epi *c)
{
    if (c->r.txn >= NR_TX)
        epi_count(c);
    return nr_tb(&c->r);
}

static void epi_send(struct epi *c, uint16_t len)
{
    HWMEM d = nr_td(&c->r, c->r.txi);
    len = nr_pad(&c->r, len);
    hm_wr32(d, 8, 0x00140000UL | len);  /* letztes Stueck, Interrupt      */
    hm_wr32(d, 0, (uint32_t)len << 16 | 0x8000);
    nr_txnext(&c->r);
    hw_wr32(c->io, EP_CMD, EPC_TXQ);
}

static uint16_t epi_link(struct epi *c)
{
    uint16_t s, a;
    if (!c->phy)
        return 1 | 10 << 8;             /* kein PHY gefunden: annehmen    */
    epi_mii(c, c->phy, 1);
    s = epi_mii(c, c->phy, 1);
    a = epi_mii(c, c->phy, 4) & epi_mii(c, c->phy, 5);
    return (s & 4 ? 1 : 0) | (a & 0x140 ? 2 : 0) | (a & 0x180 || !a ? 0x0A00 : 0x0100);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static void epi_phy(struct epi *c)      /* erstes PHY, das antwortet      */
{
    uint16_t v;
    for (c->phy = 1; c->phy < 32; c->phy++) {
        v = epi_mii(c, c->phy, 1);
        if (v && v != 0xFFFF)
            return;
    }
    c->phy = 0;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
