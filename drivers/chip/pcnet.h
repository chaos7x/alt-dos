/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern AMD PCnet, fuer 5.x, 6.x und 7.x: PCnet-PCI (Am79C970
 * bis 975, PCI 1022h:2000h), PCnet-32 (Am79C965, VLB) und die ISA-Karten
 * (Am79C960, 961, 961A). Regeln und Zugriffsnamen: hw.h.
 *
 * Aufrufe: netring.h. 16-Bit-Ports (WIO, Zustand nach dem Reset). Software-Stil 2
 * (Eintraege zu 16 Byte, 32-Bit-Adressen); die ISA-Karten kennen nur Stil 0
 * (LANCE: 8 Byte, Adressen unter 16 MB) und sind Busmaster ueber einen DMA-Kanal
 * im Kaskadenbetrieb (isadma_casc). Nachschlagewerk: Datenblatt Am79C970A.
 *
 * Zuruecksetzen: pcn_reset, 10 ms warten, pcn_ready; pcn_setup
 * Einmal: ISA erst pcn_isa (liest nur); pcn_chip, pcn_mac; st0, mac, mar setzen
 * Start: pcn_init(c, 0), warten bis pcn_idon, pcn_start; das ist hier auch der Weg
 *   zu einem neuen Filter (promisc, mar)
 */
#ifndef PCNET_H
#define PCNET_H
#include "netring.h"

#define PO_IB       NR_OAUX             /* Initialisierungsblock          */

struct pcn {
    /* von der Huelle */
    hwreg_t  io;
    struct netring r;
    uint8_t  st0;                       /* 1 = Stil 0 (ISA)               */
    uint8_t  promisc;                   /* ab pcn_init                    */
    uint8_t  mac[6];
    uint8_t  mar[8];                    /* Mehrfachfilter, FFh = alle     */
    uint8_t  ien;                       /* intern, 40h: Interrupts sind an */
};

/* wer nur PCI kennt, setzt PCN_ST0(c) auf 0 und spart Stil 0 */
#ifndef PCN_ST0
#define PCN_ST0(c)  ((c)->st0)
#endif

/* Ports */
#define PC_RDP      0x10                /* Daten des CSR, auf das RAP zeigt */
#define PC_RAP      0x12
#define PC_RESET    0x14                /* Lesen = Reset                  */
#define PC_BDP      0x16                /* Daten des BCR                  */

/* CSR0 */
#define PC0_INIT    0x0001
#define PC0_STRT    0x0002
#define PC0_STOP    0x0004
#define PC0_TDMD    0x0008
#define PC0_IENA    0x0040
#define PC0_IDON    0x0100
#define PC0_TINT    0x0200
#define PC0_RINT    0x0400
#define PC0_MERR    0x0800
#define PC0_MISS    0x1000
#define PC0_CERR    0x2000
#define PC0_BABL    0x4000
#define PC0_ACK     0x7F00

/* Statuswort der Eintraege, in beiden Stilen gleich */
#define PCD_OWN     0x8000
#define PCD_ERR     0x4000
#define PCD_STP     0x0200
#define PCD_ENP     0x0100

static uint16_t pcn_csr(struct pcn *c, uint16_t r)
{
    hw_wr16(c->io, PC_RAP, r);
    return hw_rd16(c->io, PC_RDP);
}

static void pcn_wcsr(struct pcn *c, uint16_t r, uint16_t v)
{
    hw_wr16(c->io, PC_RAP, r);
    hw_wr16(c->io, PC_RDP, v);
}

static uint16_t pcn_bcr(struct pcn *c, uint16_t r)
{
    hw_wr16(c->io, PC_RAP, r);
    return hw_rd16(c->io, PC_BDP);
}

/* --- Ringe ---------------------------------------------------------------- */

static HWMEM pcn_d(struct pcn *c, uint16_t ring, uint8_t i)
{
    return c->r.mem + ring + (uint16_t)(i << (PCN_ST0(c) ? 3 : 4));
}

static uint16_t pcn_stat(struct pcn *c, HWMEM d)
{
    (void)c;
    return hw_get16(d + (PCN_ST0(c) ? 2 : 6)) & 0xFF00;
}

/* Eintrag fuellen, st 0 = gehoert uns, sonst mit PCD_OWN an die Karte */
static void pcn_put(struct pcn *c, HWMEM d, uint16_t buf, uint16_t len, uint16_t st)
{
    uint32_t a = c->r.phys + buf;
    hm_wr16(d, 0, (uint16_t)a);
    len = (uint16_t)(0 - len) | 0xF000;
    if (PCN_ST0(c)) {
        hm_wr16(d, 6, 0);
        hm_wr16(d, 4, len);
        hm_wr16(d, 2, st | ((uint16_t)(a >> 16) & 0xFF));
        return;
    }
    hm_wr16(d, 2, (uint16_t)(a >> 16));
    hm_wr16(d, 8, 0);
    hm_wr16(d, 10, 0);
    hm_wr16(d, 12, 0);
    hm_wr16(d, 14, 0);
    hm_wr16(d, 4, len);
    hm_wr16(d, 6, st);
}

static void pcn_give(struct pcn *c, uint8_t i)  /* Empfangsplatz          */
{
    pcn_put(c, pcn_d(c, NR_ORX, i), NR_ORB + i * NR_BSZ, NR_BSZ, PCD_OWN);
}

/* --- Einrichten ----------------------------------------------------------- */

static void pcn_stop(struct pcn *c)
{
    c->ien = 0;
    pcn_wcsr(c, 0, PC0_STOP);
}

/* Ringe anlegen, Karte liest den Initialisierungsblock. intr: sie meldet das
   mit einem Interrupt (um ihn zu finden). Danach ist jeder Weg frei fuer
   pcn_start, sobald pcn_idon 1 liefert */
static void pcn_init(struct pcn *c, uint8_t intr)
{
    HWMEM ib = c->r.mem + PO_IB;
    uint32_t a;
    uint8_t i;

    pcn_stop(c);
    for (i = 0; i < NR_RX; i++)
        pcn_give(c, i);
    for (i = 0; i < NR_TX; i++)
        pcn_put(c, pcn_d(c, NR_OTX, i), NR_OTB + i * NR_BSZ, 0, 0);
    nr_reset(&c->r);
    hm_wr16(ib, 0, c->promisc ? 0x8000 : 0);
    if (!PCN_ST0(c)) {
        hm_wr16(ib, 2, 4 << 4 | 3 << 12);       /* 16 Empfang, 8 Senden   */
        ib += 2;
    }
    for (i = 0; i < 6; i++)
        ib[2 + i] = c->mac[i];
    if (!PCN_ST0(c)) {
        hm_wr16(ib, 8, 0);
        ib += 2;
    }
    for (i = 0; i < 8; i++)
        ib[8 + i] = c->mar[i];
    a = c->r.phys + NR_ORX;
    hm_wr16(ib, 16, (uint16_t)a);
    hm_wr16(ib, 18, PCN_ST0(c) ? 4 << 13 | ((uint16_t)(a >> 16) & 0xFF) : (uint16_t)(a >> 16));
    a = c->r.phys + NR_OTX;
    hm_wr16(ib, 20, (uint16_t)a);
    hm_wr16(ib, 22, PCN_ST0(c) ? 3 << 13 | ((uint16_t)(a >> 16) & 0xFF) : (uint16_t)(a >> 16));
    a = c->r.phys + PO_IB;
    pcn_wcsr(c, 1, (uint16_t)a);
    pcn_wcsr(c, 2, (uint16_t)(a >> 16));
    pcn_wcsr(c, 3, intr ? 0 : 0x0100);
    pcn_wcsr(c, 0, PC0_INIT | (intr ? PC0_IENA : 0));
}

static uint8_t pcn_idon(struct pcn *c)
{
    return (uint8_t)(pcn_csr(c, 0) >> 8) & 1;
}

static void pcn_start(struct pcn *c)    /* Interrupts bleiben aus         */
{
    pcn_wcsr(c, 0, PC0_IDON | PC0_STRT);
}

/* --- Interrupt ------------------------------------------------------------ */

/* Ursache holen und quittieren, Karte stumm schalten. 0 = nicht unserer */
static uint16_t pcn_irq(struct pcn *c)
{
    uint16_t s = pcn_csr(c, 0);
    if (s == 0xFFFF || !(s & PC0_ACK))
        return 0;
    c->ien = 0;
    hw_wr16(c->io, PC_RDP, s & PC0_ACK);
    if (s & (PC0_MISS | PC0_BABL | PC0_CERR))
        c->r.rx_miss++;
    if (s & PC0_MERR)
        c->r.rx_err++;
    return s & PC0_ACK;
}

/* Was seit pcn_irq dazukam, meldet die Karte danach von selbst */
static void pcn_unmask(struct pcn *c, uint8_t txwait)
{
    (void)txwait;                       /* sie meldet Gesendetes immer    */
    c->ien = PC0_IENA;
    pcn_wcsr(c, 0, PC0_IENA);
}

/* --- Empfang -------------------------------------------------------------- */

static void pcn_rxnext(struct pcn *c)
{
    pcn_give(c, c->r.rxi);
    nr_rxnext(&c->r);
}

/* naechster Rahmen, c->r.len Byte; 0 = keiner. Bleibt bis pcn_rxdone */
static HWMEM pcn_rx(struct pcn *c)
{
    HWMEM d;
    uint16_t s, n;
    uint8_t k;
    for (k = 0; k < NR_RX; k++) {
        d = pcn_d(c, NR_ORX, c->r.rxi);
        s = pcn_stat(c, d);
        if (s & PCD_OWN)
            break;
        n = hw_get16(d + (PCN_ST0(c) ? 6 : 8)) & 0x0FFF;        /* mit FCS */
        if ((s & (PCD_ERR | PCD_STP | PCD_ENP)) == (PCD_STP | PCD_ENP) &&
            n >= 18 && n <= 1518) {
            c->r.len = n - 4;
            return nr_rb(&c->r);
        }
        c->r.rx_err++;
        pcn_rxnext(c);
    }
    return 0;
}

static void pcn_rxdone(struct pcn *c)
{
    c->r.rx_ok++;
    pcn_rxnext(c);
}

static void pcn_more(struct pcn *c) { (void)c; }

/* --- Senden --------------------------------------------------------------- */

static void pcn_count(struct pcn *c)
{
    uint16_t s;
    while (c->r.txn) {
        s = pcn_stat(c, pcn_d(c, NR_OTX, c->r.txd));
        if (s & PCD_OWN)
            break;
        if (s & PCD_ERR)
            c->r.tx_err++;
        else
            c->r.tx_ok++;
        nr_txfree(&c->r);
    }
}

/* freier Sendepuffer (NR_BSZ Byte), 0 = alle belegt */
static HWMEM pcn_txbuf(struct pcn *c)
{
    pcn_count(c);
    return nr_tb(&c->r);
}

static void pcn_send(struct pcn *c, uint16_t len)       /* 14 bis 1514 Byte */
{
    uint16_t o = NR_OTB + c->r.txi * NR_BSZ;
    len = nr_pad(&c->r, len);
    pcn_put(c, pcn_d(c, NR_OTX, c->r.txi), o, len, PCD_OWN | PCD_STP | PCD_ENP);
    nr_txnext(&c->r);
    pcn_wcsr(c, 0, PC0_TDMD | c->ien);  /* sofort senden                  */
}

/* --- Auskunft ------------------------------------------------------------- */

/* wie NC_LINK (net.h). BCR4: LED0 = Verbindung; das Tempo kennt nur der PHY */
static uint16_t pcn_link(struct pcn *c)
{
    return (pcn_bcr(c, 4) & 0x8000 ? 1 : 0) | 10 << 8;
}

/* --- Zuruecksetzen ---------------------------------------------------------- */

static void pcn_reset(struct pcn *c)
{
    hw_rd16(c->io, PC_RESET);
}

static uint8_t pcn_ready(struct pcn *c) /* 1 = steht still wie nach dem Reset */
{
    return pcn_csr(c, 0) == PC0_STOP;
}

/* einmal nach dem Reset, bleibt beim Anhalten stehen */
static void pcn_setup(struct pcn *c)
{
    if (!PCN_ST0(c)) {
        hw_wr16(c->io, PC_RAP, 20);
        hw_wr16(c->io, PC_BDP, 2);      /* Software-Stil 2                */
    }
    pcn_wcsr(c, 4, pcn_csr(c, 4) | 0x0800);     /* kurze Rahmen auffuellen */
}

/* --- Suchen, nur beim Start ----------------------------------------------- */
#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* nur lesen: Kennung "WW" im Adress-PROM, Adresse weder 0 noch FF */
static uint8_t pcn_isa(struct pcn *c)
{
    uint8_t i, b, o = 0, f = 0xFF;
    if (hw_rd8(c->io, 14) != 0x57 || hw_rd8(c->io, 15) != 0x57)
        return 0;
    for (i = 0; i < 6; i++) {
        b = hw_rd8(c->io, i);
        o |= b;
        f &= b;
    }
    return o && f != 0xFF;
}

/* Chipnummer: 2420h 970, 2621h 970A, 2623h 971, 2624h 972, 2625h 973, 2627h 975,
   0003h 960 (ISA), 2260h 961 (ISA+), 2261h 961A (ISA II), 2430h 965 (VLB) */
static uint16_t pcn_chip(struct pcn *c)
{
    uint16_t v = pcn_csr(c, 88) >> 12;
    return (uint16_t)(pcn_csr(c, 89) << 4) | v;
}

static uint8_t pcn_mac(struct pcn *c, uint8_t i) { return hw_rd8(c->io, i); }

/* ISACSR8 der ISA+ und ISA II (PnP): Bits 0-2 DMA (0, 4 keiner), 4-7 IRQ */
static uint16_t pcn_isacfg(struct pcn *c) { return pcn_bcr(c, 8); }

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
