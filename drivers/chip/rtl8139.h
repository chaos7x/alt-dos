/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Realtek RTL8139/8139C/8139C+ (PCI 10ECh:8139h),
 * gemeinsam fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h.
 *
 * Klassischer Betrieb: Empfang in einen Ring (WRAP: jeder Rahmen liegt am
 * Stueck, dafuer Reserve hinter dem Ring), Senden ueber vier Puffer.
 * Nachschlagewerk: Datenblatt RTL8139C(L).
 *
 * Ablauf der Huelle:
 *   io, mem, phys, rxk setzen; rtl_reset, warten bis rtl_ready, rtl_start,
 *   rtl_unmask(c, 0)
 *   Interrupt:  if (rtl_irq(c)) - Karte ist stumm, der Rest darf spaeter
 *               laufen: while ((p = rtl_rx(c)) != 0) { c->len Byte ab p;
 *               rtl_rxdone(c); }  dann rtl_unmask(c, wartet jemand auf
 *               einen Sendepuffer)
 *   Senden:     p = rtl_txbuf(c); fuellen; rtl_send(c, len)
 * Die Aufrufe zu einer Karte ordnet die Huelle (Sperre bzw. CLI).
 */
#ifndef RTL8139_H
#define RTL8139_H
#include "hw.h"

#define RTL_TXSZ    1536
/* Groesse des DMA-Puffers (am Stueck, auf 4 Byte): Ring k KB (8, 16, 32),
   Reserve fuer WRAP, vier Sendepuffer */
#define RTL_BUFSZ(k)    ((uint16_t)(k) * 1024u + 16 + 5 * RTL_TXSZ)

struct rtl {
    /* von der Huelle */
    hwreg_t  io;
    HWMEM    mem;                       /* DMA-Puffer                     */
    uint32_t phys;                      /* seine physische Adresse        */
    uint8_t  rxk;                       /* Ring in KB: 8, 16, 32          */
    uint8_t  promisc;                   /* vor rtl_start oder rtl_mode    */
    uint8_t  mar[8];                    /* Mehrfachfilter, FFh = alle     */
    /* Ergebnisse */
    uint16_t len;                       /* rtl_rx: Laenge ohne FCS        */
    uint32_t rx_ok, tx_ok, rx_err, tx_err, tx_coll;
    /* intern */
    uint16_t pos, step;                 /* Lesestelle im Ring, Schritt    */
    uint8_t  busy, cur;                 /* Sendepuffer: Bits, naechster   */
    uint8_t  all;                       /* promisc, wie es die Karte hat  */
};

/* Register */
#define RT_IDR0     0x00
#define RT_MAR0     0x08
#define RT_TSD0     0x10
#define RT_TSAD0    0x20
#define RT_RBSTART  0x30
#define RT_CR       0x37
#define RT_CAPR     0x38
#define RT_IMR      0x3C
#define RT_ISR      0x3E
#define RT_TCR      0x40
#define RT_RCR      0x44
#define RT_MPC      0x4C
#define RT_CONFIG1  0x52
#define RT_MSR      0x58
#define RT_BMCR     0x62

#define RTT_VAL     0x03000600UL
#define RTT_CLRABT  0x00000001UL

#define RTC_RST     0x10
#define RTC_RE      0x08
#define RTC_TE      0x04
#define RTC_BUFE    0x01

#define RTI_ROK     0x0001
#define RTI_RER     0x0002
#define RTI_TOK     0x0004
#define RTI_TER     0x0008
#define RTI_RXOVW   0x0010
#define RTI_LINK    0x0020
#define RTI_FOVW    0x0040
#define RTI_SERR    0x8000
#define RTI_RX      (RTI_ROK | RTI_RER | RTI_RXOVW | RTI_FOVW)
#define RTI_TX      (RTI_TOK | RTI_TER)
#define RTI_ALL     (RTI_RX | RTI_TX | RTI_LINK | RTI_SERR)

/* --- Einrichten --------------------------------------------------------- */

static void rtl_reset(struct rtl *c)
{
    hw_wr8(c->io, RT_CONFIG1, 0);       /* aus dem Stromsparen holen      */
    hw_wr8(c->io, RT_CR, RTC_RST);
}

static uint8_t rtl_ready(struct rtl *c) /* 0 = Reset laeuft noch          */
{
    return !(hw_rd8(c->io, RT_CR) & RTC_RST);
}

/* Byte i der Adresse; die Karte laedt sie beim Reset aus dem EEPROM */
static uint8_t rtl_mac(struct rtl *c, uint16_t i)
{
    return hw_rd8(c->io, RT_IDR0 + i);
}

static void rtl_filter(struct rtl *c)   /* mar[] an die Karte             */
{
    uint16_t i;
    for (i = 0; i < 8; i++)
        hw_wr8(c->io, RT_MAR0 + i, c->mar[i]);
}

static void rtl_rxstart(struct rtl *c)  /* Empfang (neu) aufsetzen        */
{
    hw_wr8(c->io, RT_CR, RTC_TE);
    hw_wr32(c->io, RT_RBSTART, c->phys);
    hw_wr8(c->io, RT_CR, RTC_RE | RTC_TE);
    rtl_filter(c);
    /* Rundruf, Mehrfach, eigene; WRAP; DMA unbegrenzt, keine Schwelle;
       Ringgroesse in Bit 11/12 */
    hw_wr32(c->io, RT_RCR, (uint32_t)(0xE78E | (c->promisc ? 1 : 0) |
            (c->rxk == 32 ? 0x1000 : c->rxk == 16 ? 0x0800 : 0)));
    c->all = c->promisc;
    c->pos = 0;
    hw_wr16(c->io, RT_CAPR, 0xFFF0);    /* Lesestelle mit zurueck, sonst
                                           gilt der Ring als voll         */
}

/* promisc und mar[] uebernehmen, Interrupts gesperrt. RCR nie bei laufendem
   Empfang schreiben: QEMU faengt den Ring dann von vorn an, der Treiber
   laese an der alten Stelle Unsinn - also nur bei Bedarf und mit Neustart */
static void rtl_mode(struct rtl *c)
{
    if (c->promisc != c->all)
        rtl_rxstart(c);
    else
        rtl_filter(c);
}

static uint16_t rtl_txoff(struct rtl *c, uint8_t i)
{
    uint16_t o = c->rxk * 1024u + 16 + RTL_TXSZ;
    while (i--)
        o += RTL_TXSZ;
    return o;
}

static void rtl_start(struct rtl *c)    /* Interrupts bleiben aus         */
{
    uint8_t i;
    for (i = 0; i < 4; i++)
        hw_wr32(c->io, RT_TSAD0 + 4 * i, c->phys + rtl_txoff(c, i));
    c->busy = c->cur = 0;
    rtl_rxstart(c);
    hw_wr32(c->io, RT_TCR, RTT_VAL);    /* Lueckenzeit Norm, DMA 1 KB */
    hw_wr32(c->io, RT_MPC, 0);
    hw_wr16(c->io, RT_ISR, 0xFFFF);
}

static void rtl_stop(struct rtl *c)     /* kein DMA, kein Interrupt mehr  */
{
    hw_wr16(c->io, RT_IMR, 0);
    hw_wr8(c->io, RT_CR, 0);
}

/* --- Interrupt ---------------------------------------------------------- */

/* Ursache holen und quittieren, Karte stumm schalten. 0 = nicht unserer */
static uint16_t rtl_irq(struct rtl *c)
{
    uint16_t s = hw_rd16(c->io, RT_ISR);
    if (s == 0xFFFF || !(s & RTI_ALL))  /* FFFFh: Karte weg               */
        return 0;
    hw_wr16(c->io, RT_IMR, 0);
    hw_wr16(c->io, RT_ISR, s);
    if (s & (RTI_RER | RTI_RXOVW | RTI_FOVW))
        c->rx_err++;
    if (s & RTI_SERR)                   /* Busfehler                      */
        hw_wr8(c->io, RT_CR, RTC_RE | RTC_TE);
    return s;
}

/* Was seit rtl_irq dazukam, meldet die Karte danach von selbst */
static void rtl_unmask(struct rtl *c, uint8_t txwait)
{
    hw_wr16(c->io, RT_IMR, RTI_RX | RTI_LINK | RTI_SERR | (txwait ? RTI_TX : 0));
}

/* --- Empfang ------------------------------------------------------------ */

/* naechster Rahmen, c->len Byte; 0 = keiner. Bleibt bis rtl_rxdone */
static HWMEM rtl_rx(struct rtl *c)
{
    HWMEM p;
    uint16_t n;

    if (hw_rd8(c->io, RT_CR) & RTC_BUFE)
        return 0;
    p = c->mem + c->pos;
    n = hw_get16(p + 2);                /* mit 4 Byte FCS                 */
    if (n == 0xFFF0)                    /* die Karte schreibt ihn noch    */
        return 0;
    /* kurze Rahmen sind kein Fehler: QEMU fuellt sie nicht auf */
    if (!(hw_get16(p) & 1) || n < 18 || n > 1522) {
        c->rx_err++;
        rtl_rxstart(c);
        return 0;
    }
    c->step = (uint16_t)((n + 4 + 3) & 0xFFFC);
    c->len = n - 4;
    return p + 4;
}

static void rtl_rxdone(struct rtl *c)
{
    uint16_t n = c->rxk * 1024u;
    c->rx_ok++;
    c->pos += c->step;
    if (c->pos >= n)
        c->pos -= n;
    hw_wr16(c->io, RT_CAPR, c->pos - 16);   /* Karte darf bis hier        */
}

/* --- Senden ------------------------------------------------------------- */

static void rtl_reap(struct rtl *c, uint8_t i)  /* Puffer i fertig?       */
{
    uint32_t s;
    if (!(c->busy & (1 << i)))
        return;
    s = hw_rd32(c->io, RT_TSD0 + 4 * i);
    if (!(s & 0x4000C000UL))            /* TOK, TUN, TABT                 */
        return;
    c->busy &= ~(1 << i);
    if (s & 0x8000)
        c->tx_ok++;
    else
        c->tx_err++;
    if (s & 0x40000000UL)               /* abgebrochen: der Sender steht,
                                           bis CLRABT ihn weiterlaesst    */
        hw_wr32(c->io, RT_TCR, RTT_VAL | RTT_CLRABT);
    c->tx_coll += (uint8_t)(s >> 24) & 15;
}

/* freier Sendepuffer (RTL_TXSZ Byte), 0 = alle belegt. Bis rtl_send immer
   derselbe */
static HWMEM rtl_txbuf(struct rtl *c)
{
    rtl_reap(c, c->cur);
    if (c->busy & (1 << c->cur))
        return 0;
    return c->mem + rtl_txoff(c, c->cur);
}

static void rtl_send(struct rtl *c, uint16_t len)   /* 14 bis 1514 Byte   */
{
    HWMEM p = c->mem + rtl_txoff(c, c->cur);
    while (len < 60)
        p[len++] = 0;
    c->busy |= 1 << c->cur;
    hw_wr32(c->io, RT_TSD0 + 4 * c->cur, 0x00080000UL | len);   /* Schwelle
                                           256 Byte, los                  */
    c->cur = (c->cur + 1) & 3;
}

/* --- Auskunft ----------------------------------------------------------- */

/* wie NC_LINK (net.h): Bit 0 Verbindung, Bit 1 Vollduplex, Bits 8-15
   Mbit/10 */
static uint16_t rtl_link(struct rtl *c)
{
    uint8_t b = hw_rd8(c->io, RT_MSR);
    return (b & 4 ? 0 : 1) | (hw_rd16(c->io, RT_BMCR) & 0x0100 ? 2 : 0) |
           (b & 8 ? 0x0100 : 0x0A00);
}

static void rtl_count(struct rtl *c)    /* Zaehler auf den neuesten Stand */
{
    uint8_t i;
    for (i = 0; i < 4; i++)
        rtl_reap(c, i);
}

#endif
