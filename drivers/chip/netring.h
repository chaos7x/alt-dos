/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - was die Kartenkerne der Netzkarten mit Busmaster gemeinsam haben:
 * 16 Empfangs- und 8 Sendeplaetze zu 16 Byte und ebenso viele Puffer zu 1.536
 * Byte in einem Stueck (pcnet.h, tulip.h, rhine.h, epic.h, dp83815.h; e1000.h
 * benutzt nur struct netring). Regeln und Zugriffsnamen: hw.h.
 *
 * Alle diese Kerne haben dieselben Aufrufe (xx = Karte, c->r = netring):
 *   xx_start(c)      Ringe anlegen, Karte laeuft, Interrupts bleiben aus
 *   xx_stop(c)       kein DMA, kein Interrupt mehr
 *   Interrupt:  if (xx_irq(c)) - Karte ist stumm, der Rest darf spaeter
 *               laufen: while ((p = xx_rx(c)) != 0) { c->r.len Byte ab p;
 *               xx_rxdone(c); }  xx_more(c); xx_unmask(c, wartet jemand auf
 *               einen Sendepuffer)
 *   Senden:     p = xx_txbuf(c), 0 = alle belegt; fuellen (hoechstens 1514
 *               Byte); xx_send(c, len)
 *   xx_mode(c)       c->promisc uebernehmen
 *   xx_link(c)       wie NC_LINK (net.h): Bit 0 Verbindung, Bit 1 Vollduplex,
 *                    Bits 8-15 Mbit/10
 *   xx_count(c)      Zaehler auf den neuesten Stand
 * Mehrfachadressen nehmen alle fuenf Karten ungefiltert an. Die Aufrufe zu einer
 * Karte ordnet die Huelle (Sperre bzw. CLI). Zurueckgesetzt wird in Schritten,
 * gewartet nur in der Huelle; das steht je Karte dabei.
 */
#ifndef NETRING_H
#define NETRING_H
#include "hw.h"

#define NR_RX       16
#define NR_TX       8
#define NR_BSZ      1536u
#define NR_ORX      0
#define NR_OTX      (NR_RX * 16)
#define NR_OAUX     (NR_OTX + NR_TX * 16)       /* 128 Byte fuer die Karte */
#define NR_ORB      512
#define NR_OTB      (NR_ORB + NR_RX * NR_BSZ)
#define NR_BUFSZ    (NR_OTB + NR_TX * NR_BSZ)   /* 37.376 Byte, auf 16 Byte */

struct netring {
    /* von der Huelle */
    HWMEM    mem;                       /* DMA-Puffer                     */
    uint32_t phys;                      /* seine physische Adresse        */
    /* Ergebnisse */
    uint16_t len;                       /* xx_rx: Laenge ohne FCS         */
    uint32_t rx_ok, tx_ok, rx_err, rx_miss, tx_err, tx_coll;
    /* intern */
    uint8_t  rxi, txi, txd, txn;        /* Empfang, Senden, Aufraeumen    */
};

static HWMEM nr_rd(struct netring *r) { return r->mem + NR_ORX + (r->rxi << 4); }
static HWMEM nr_td(struct netring *r, uint8_t i) { return r->mem + NR_OTX + (i << 4); }
static HWMEM nr_rb(struct netring *r) { return r->mem + NR_ORB + r->rxi * NR_BSZ; }

static void nr_rxnext(struct netring *r) { r->rxi = (r->rxi + 1) & (NR_RX - 1); }

static void nr_txnext(struct netring *r)
{
    r->txi = (r->txi + 1) & (NR_TX - 1);
    r->txn++;
}

static void nr_txfree(struct netring *r)
{
    r->txd = (r->txd + 1) & (NR_TX - 1);
    r->txn--;
}

/* freier Sendepuffer oder 0 */
static HWMEM nr_tb(struct netring *r)
{
    return r->txn < NR_TX ? r->mem + NR_OTB + r->txi * NR_BSZ : 0;
}

/* auf 60 Byte auffuellen -> Laenge */
static uint16_t nr_pad(struct netring *r, uint16_t len)
{
    HWMEM p = r->mem + NR_OTB + r->txi * NR_BSZ;
    while (len < 60)
        p[len++] = 0;
    return len;
}

static uint32_t nr_rbphys(struct netring *r, uint8_t i) { return r->phys + (uint16_t)(NR_ORB + i * NR_BSZ); }
static uint32_t nr_tbphys(struct netring *r, uint8_t i) { return r->phys + (uint16_t)(NR_OTB + i * NR_BSZ); }
static uint32_t nr_rdphys(struct netring *r, uint8_t i) { return r->phys + (uint16_t)(NR_ORX + ((i & (NR_RX - 1)) << 4)); }
static uint32_t nr_tdphys(struct netring *r, uint8_t i) { return r->phys + (uint16_t)(NR_OTX + ((i & (NR_TX - 1)) << 4)); }

static void nr_reset(struct netring *r) { r->rxi = r->txi = r->txd = r->txn = 0; }

#endif
