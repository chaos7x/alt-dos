/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Novell NE1000/NE2000 und Nachbauten (DP8390 mit
 * Datenport: RTL8019AS, RTL8029 u. a.), gemeinsam fuer 5.x, 6.x und 7.x.
 * Nur 286-Befehle. Regeln und Zugriffsnamen: hw.h.
 *
 * Die Karte hat 16 KB (NE1000: 8 KB) eigenen Speicher: Seiten 40h-45h ein
 * Sendepuffer, 46h-7Fh der Empfangsring. Der Rechner erreicht ihn nur ueber
 * den Datenport ("Remote-DMA"). Es gibt deshalb keinen Zeiger in den Ring
 * wie bei den Karten mit Busmaster: ne_rx nennt nur die Laenge, ne_copy
 * holt den Rahmen, ne_send schiebt ihn hinaus.
 * Nachschlagewerk: Datenblatt DP8390D (National Semiconductor).
 *
 * Suche:   io setzen; ne_look (liest nur) und, wenn der Port frei ist,
 *          ne_probe; dann ne_reset, warten bis ne_ready (kurz, manche
 *          Nachbauten melden es nie), ne_prom -> w16, mac, 1 = Kennung "WW"
 * Start:   mar, promisc, poll setzen; ne_start; ne_unmask(c, 0)
 *
 * Datenport und Registerseiten sind nur einmal da. Wer an die Karte will,
 * schaltet sie deshalb vorher stumm; solange tut ne_irq nichts:
 *   Interrupt:  if (ne_irq(c)) { while (ne_rx(c)) { ne_copy(c, ziel) oder
 *               nicht; ne_rxdone(c); } ne_unmask(c, txwait); }
 *   Senden:     ne_mute(c) (mit CLI bzw. unter der Sperre);
 *               if (ne_txfree(c)) ne_send(c, rahmen, len);
 *               ne_unmask(c, txwait)
 *   ne_mode:    ebenso zwischen ne_mute und ne_unmask
 * ne_rx immer rufen, bis es 0 liefert (beendet auch einen Ueberlauf).
 *
 * Mit NE_SHM (wd8003.h, el2.h) liegt der Kartenspeicher stattdessen als
 * Fenster im Adressraum; Suche und Einrichten stehen dann dort.
 */
#ifndef NE2000_H
#define NE2000_H
#include "hw.h"

struct ne {
    /* von der Huelle */
    hwreg_t  io;
    uint8_t  promisc;                   /* vor ne_start oder ne_mode      */
    uint8_t  poll;                      /* 1 = Betrieb ohne IRQ           */
    uint8_t  mar[8];                    /* Mehrfachfilter, FFh = alle     */
#ifdef NE_SHM
    HWMEM    shm;                       /* Fenster auf den Kartenspeicher */
    uint32_t mphys;                     /* dessen Adresse und Groesse     */
    uint16_t msize;
    uint8_t  page0;                     /* Seite der Karte am Anfang      */
    uint8_t  laar;                      /* WD8013: 16-Bit-Zugriff, sonst 0 */
    uint8_t  type;
#endif
    /* Ergebnisse */
    uint8_t  w16;                       /* 1 = 16-Bit-Karte (NE2000)      */
    uint8_t  mac[6];
    uint16_t len;                       /* ne_rx: Laenge ohne FCS         */
    uint32_t rx_ok, tx_ok, rx_err, tx_err;
    /* intern */
    volatile uint8_t mute;              /* die Huelle arbeitet gerade     */
    uint8_t  imr;                       /* was wir hoeren wollen          */
    uint8_t  txpage, first, stop;       /* Seiten: Senden, Ring von/bis   */
    uint8_t  next, curr;                /* naechster Rahmen, Ende (Stand) */
    uint8_t  ovw, resend, left;
    uint8_t  busy;                      /* Sendepuffer                    */
    uint8_t  hdr[4];                    /* Status, naechste Seite, Laenge */
    uint8_t  prom[32];
};

/* Register, Seite 0 */
#define NE_CR       0x00
#define NE_PSTART   0x01
#define NE_PSTOP    0x02
#define NE_BNRY     0x03
#define NE_TPSR     0x04
#define NE_TBCR0    0x05
#define NE_TBCR1    0x06
#define NE_ISR      0x07
#define NE_RSAR0    0x08
#define NE_RSAR1    0x09
#define NE_RBCR0    0x0A
#define NE_RBCR1    0x0B
#define NE_RCR      0x0C
#define NE_TCR      0x0D
#define NE_CNTR0    0x0D                /* lesen                          */
#define NE_DCR      0x0E
#define NE_IMR      0x0F
#define NE_DATA     0x10
#define NE_RESET    0x1F
/* Seite 1 */
#define NE_PAR0     0x01
#define NE_CURR     0x07
#define NE_MAR0     0x08

#define NEC_STOP    0x01
#define NEC_START   0x02
#define NEC_TXP     0x04
#define NEC_READ    0x08
#define NEC_WRITE   0x10
#define NEC_NODMA   0x20
#define NEC_PAGE1   0x40

#define NEI_PRX     0x01
#define NEI_PTX     0x02
#define NEI_RXE     0x04
#define NEI_TXE     0x08
#define NEI_OVW     0x10
#define NEI_CNT     0x20
#define NEI_RDC     0x40
#define NEI_RST     0x80
#define NEI_TX      (NEI_PTX | NEI_TXE)
#define NEI_RX      (NEI_PRX | NEI_RXE | NEI_OVW | NEI_CNT)

/* --- Kartenspeicher ----------------------------------------------------- */

#ifdef NE_SHM

/* Den 16-Bit-Zugriff nur waehrend des Kopierens einschalten, sonst stoert
   er 8-Bit-Karten im selben 128-KB-Block */
static void ne_wide(struct ne *c, uint8_t on)
{
    if (c->laar)
        hw_wr8(c->io - 0x10, 0x05, on ? c->laar | 0x80 : c->laar);
}

static HWMEM ne_page(struct ne *c, uint8_t pg)
{
    return c->shm + ((uint16_t)(pg - c->page0) << 8);
}

static void ne_read(struct ne *c, uint16_t addr, HWMEM d, uint16_t n)
{
    ne_wide(c, 1);
    hm_copy(d, ne_page(c, addr >> 8) + (addr & 0xFF), n);
    ne_wide(c, 0);
}

#else

static void ne_dma(struct ne *c, uint16_t addr, uint16_t n, uint8_t cmd)
{
    hw_wr8(c->io, NE_ISR, NEI_RDC);
    hw_wr8(c->io, NE_RBCR0, n);
    hw_wr8(c->io, NE_RBCR1, n >> 8);
    hw_wr8(c->io, NE_RSAR0, addr);
    hw_wr8(c->io, NE_RSAR1, addr >> 8);
    hw_wr8(c->io, NE_CR, cmd | NEC_START);
}

/* Ende der Uebertragung: kommt sofort, die Schranke gilt nur einer
   kaputten Karte */
static void ne_dmaend(struct ne *c)
{
    uint16_t k;
    for (k = 0; k < 20000 && !(hw_rd8(c->io, NE_ISR) & NEI_RDC); k++)
        ;
    hw_wr8(c->io, NE_ISR, NEI_RDC);
}

static void ne_read(struct ne *c, uint16_t addr, HWMEM d, uint16_t n)
{
    ne_dma(c, addr, c->w16 ? (n + 1) & 0xFFFE : n, NEC_READ);
    if (c->w16) {
        hw_ins16(c->io + NE_DATA, d, n >> 1);
        if (n & 1)
            d[n - 1] = (uint8_t)hw_rd16(c->io, NE_DATA);
    } else
        hw_ins8(c->io + NE_DATA, d, n);
    ne_dmaend(c);
}

#endif

/* --- Suchen und Einrichten ---------------------------------------------- */

#ifndef NE_SHM
/* koennte das ein DP8390 sein? Liest nur (QEMU meldet 00h statt 21h) */
static uint8_t ne_look(struct ne *c)
{
    uint8_t v = hw_rd8(c->io, NE_CR);
    return v != 0xFF && (v & 3) != 3;
}

/* Lesen loescht den Fehlerzaehler; sonst alles zurueck wie vorher */
static uint8_t ne_probe(struct ne *c)
{
    uint8_t v = hw_rd8(c->io, NE_CR), d;
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_PAGE1 | NEC_STOP);
    d = hw_rd8(c->io, 0x0D);
    hw_wr8(c->io, 0x0D, 0xFF);
    hw_wr8(c->io, NE_CR, NEC_NODMA);
    (void)hw_rd8(c->io, NE_CNTR0);
    if (hw_rd8(c->io, NE_CNTR0) == 0)
        return 1;
    hw_wr8(c->io, NE_CR, v);
    hw_wr8(c->io, 0x0D, d);
    return 0;
}

static void ne_reset(struct ne *c)
{
    hw_wr8(c->io, NE_RESET, hw_rd8(c->io, NE_RESET));
}

static uint8_t ne_ready(struct ne *c)
{
    return hw_rd8(c->io, NE_ISR) & NEI_RST;
}

#endif

/* Karte anhalten: kein Empfang, kein Interrupt mehr */
static void ne_stop(struct ne *c)
{
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_STOP);
    hw_wr8(c->io, NE_IMR, 0);
    hw_wr8(c->io, NE_DCR, c->w16 ? 0x49 : 0x48);
    hw_wr8(c->io, NE_RBCR0, 0);
    hw_wr8(c->io, NE_RBCR1, 0);
    hw_wr8(c->io, NE_RCR, 0x20);        /* nur beobachten                 */
    hw_wr8(c->io, NE_TCR, 0x02);        /* Schleife in der Karte          */
    hw_wr8(c->io, NE_ISR, 0xFF);
    c->mute = 1;
}

#ifndef NE_SHM
static uint8_t ne_prom(struct ne *c)
{
    uint8_t k;
    c->w16 = 0;
    ne_stop(c);
    ne_read(c, 0, (HWMEM)c->prom, 32);
    for (k = 0; k < 32 && c->prom[k] == c->prom[k + 1]; k += 2)
        ;
    if (k == 32) {                      /* 16-Bit-Karte: Bytes doppelt    */
        for (k = 0; k < 16; k++)
            c->prom[k] = c->prom[2 * k];
        c->w16 = 1;
    }
    for (k = 0; k < 6; k++)
        c->mac[k] = c->prom[k];
    c->txpage = c->w16 ? 0x40 : 0x20;
    c->first = c->txpage + 6;
    c->stop = c->w16 ? 0x80 : 0x40;
    return c->prom[14] == 0x57 && c->prom[15] == 0x57;
}
#endif

/* Interrupt ausloesen, der bis ne_stop stehen bleibt (IRQ-Suche der
   Huelle). Erst das Ereignis, dann freigeben: 86Box gibt sonst nur einen
   kurzen Puls */
static void ne_ring(struct ne *c)
{
    uint16_t i;
    hw_wr8(c->io, NE_ISR, 0xFF);
    hw_wr8(c->io, NE_RBCR0, 0);
    hw_wr8(c->io, NE_RBCR1, 0);
    hw_wr8(c->io, NE_CR, NEC_READ | NEC_START);
    for (i = 0; i < 1000 && !(hw_rd8(c->io, NE_ISR) & NEI_RDC); i++)
        ;
    hw_wr8(c->io, NE_IMR, NEI_RDC);
}

static void ne_mode(struct ne *c)       /* promisc und mar[] uebernehmen  */
{
    uint8_t i;
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_PAGE1 | NEC_START);
    for (i = 0; i < 8; i++)
        hw_wr8(c->io, NE_MAR0 + i, c->mar[i]);
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_START);
    hw_wr8(c->io, NE_RCR, c->promisc ? 0x1C : 0x0C);    /* Rundruf, Mehrfach */
}

static void ne_start(struct ne *c)      /* stumm bis ne_unmask            */
{
    uint8_t i;
    ne_stop(c);
    hw_wr8(c->io, NE_PSTART, c->first);
    hw_wr8(c->io, NE_PSTOP, c->stop);
    hw_wr8(c->io, NE_BNRY, c->first);
    hw_wr8(c->io, NE_TPSR, c->txpage);
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_PAGE1 | NEC_STOP);
    for (i = 0; i < 6; i++)
        hw_wr8(c->io, NE_PAR0 + i, c->mac[i]);
    c->next = c->curr = c->first + 1;
    hw_wr8(c->io, NE_CURR, c->curr);
    c->busy = c->ovw = 0;
    ne_mode(c);
    hw_wr8(c->io, NE_ISR, 0xFF);
    hw_wr8(c->io, NE_TCR, 0);
}

/* --- Interrupt ---------------------------------------------------------- */

static void ne_events(struct ne *c, uint8_t s)      /* quittieren         */
{
    hw_wr8(c->io, NE_ISR, s & (NEI_TX | NEI_PRX | NEI_RXE | NEI_CNT));
    if (s & NEI_TX) {
        c->busy = 0;
        if (s & NEI_PTX)
            c->tx_ok++;
        else
            c->tx_err++;
    }
    if (s & NEI_CNT) {                  /* Fehlerzaehler lesen = loeschen */
        (void)hw_rd8(c->io, NE_CNTR0);
        (void)hw_rd8(c->io, NE_CNTR0 + 1);
        (void)hw_rd8(c->io, NE_CNTR0 + 2);
    }
    if ((s & NEI_OVW) && !c->ovw)
        c->ovw = 1;
}

/* Karte stumm schalten; was derweil geschieht, bleibt in ihr stehen und
   meldet sich nach ne_unmask */
static void ne_mute(struct ne *c)
{
    hw_wr8(c->io, NE_IMR, 0);
    c->mute = 1;
}

/* Ursache holen und quittieren. 0 = nicht unserer oder gerade stumm */
static uint8_t ne_irq(struct ne *c)
{
    uint8_t s;
    if (c->mute)
        return 0;
    s = hw_rd8(c->io, NE_ISR);
    if (s == 0xFF || !(s & c->imr))     /* FFh: Karte weg                 */
        return 0;
    ne_mute(c);
    ne_events(c, s);
    c->left = 128;                      /* bei einer Rahmenflut nicht ewig */
    return s;
}

static void ne_unmask(struct ne *c, uint8_t txwait)
{
    c->imr = NEI_RX | (txwait ? NEI_TX : 0);
    c->mute = 0;
    if (!c->poll)
        hw_wr8(c->io, NE_IMR, c->imr);
}

/* --- Empfang ------------------------------------------------------------ */

/* Ring uebergelaufen: nach Datenblatt anhalten, 1,6 ms warten (das darf
   hier ausnahmsweise dauern), ohne Leitung weiter und den Ring leeren */
static void ne_ovwbegin(struct ne *c)
{
    uint16_t k;
    c->resend = hw_rd8(c->io, NE_CR) & NEC_TXP;
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_STOP);
    for (k = 0; k < 5000; k++)
        (void)hw_rd8(c->io, NE_ISR);
    hw_wr8(c->io, NE_RBCR0, 0);
    hw_wr8(c->io, NE_RBCR1, 0);
    if (hw_rd8(c->io, NE_ISR) & NEI_TX) /* doch noch hinausgegangen       */
        c->resend = 0;
    hw_wr8(c->io, NE_TCR, 0x02);
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_START);
    c->ovw = 2;
    c->rx_err++;
}

static void ne_bnry(struct ne *c)       /* Karte darf bis vor next        */
{
    hw_wr8(c->io, NE_BNRY, (c->next == c->first ? c->stop : c->next) - 1);
}

/* naechster Rahmen -> Laenge, auch in c->len; 0 = keiner */
static uint16_t ne_rx(struct ne *c)
{
    uint16_t n;

    if (c->ovw == 1)
        ne_ovwbegin(c);
    while (c->left) {
        if (c->next == c->curr) {       /* nur dann nachsehen             */
            hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_PAGE1 | NEC_START);
            c->curr = hw_rd8(c->io, NE_CURR);
            hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_START);
            if (c->next == c->curr)
                break;
        }
        c->left--;
        ne_read(c, (uint16_t)c->next << 8, (HWMEM)c->hdr, 4);
        n = (c->hdr[2] | (uint16_t)c->hdr[3] << 8) - 4;
        if (n < 14 || n > 1522 || c->hdr[1] < c->first || c->hdr[1] >= c->stop) {
            c->rx_err++;                /* Kopf kaputt: Ring leeren       */
            c->next = c->curr;
            ne_bnry(c);
            break;
        }
        c->len = n > 1518 ? 1518 : n;
        if (c->hdr[0] & 1)              /* fehlerfrei                     */
            return c->len;
        c->rx_err++;
        c->next = c->hdr[1];
        ne_bnry(c);
    }
    if (c->ovw) {                       /* Ring leer: Leitung wieder dran */
        hw_wr8(c->io, NE_ISR, NEI_OVW);
        hw_wr8(c->io, NE_TCR, 0);
        if (c->resend)
            hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_START | NEC_TXP);
        c->ovw = 0;
    }
    return 0;
}

static void ne_copy(struct ne *c, HWMEM d)      /* c->len Byte            */
{
    uint16_t a = ((uint16_t)c->next << 8) + 4, k = ((uint16_t)c->stop << 8) - a;
    if (c->len > k) {                   /* ueber das Ringende             */
        ne_read(c, a, d, k);
        ne_read(c, (uint16_t)c->first << 8, d + k, c->len - k);
    } else
        ne_read(c, a, d, c->len);
}

static void ne_rxdone(struct ne *c)
{
    c->rx_ok++;
    c->next = c->hdr[1];
    ne_bnry(c);
}

/* --- Senden ------------------------------------------------------------- */

static uint8_t ne_txfree(struct ne *c)  /* Sendepuffer frei?              */
{
    if (c->busy && !(hw_rd8(c->io, NE_CR) & NEC_TXP)) {
        ne_events(c, hw_rd8(c->io, NE_ISR) & NEI_TX);
        c->busy = 0;
    }
    return !c->busy;
}

static void ne_send(struct ne *c, const HWMEM s, uint16_t len)  /* 14-1514 */
{
    uint16_t n = len < 60 ? 60 : len, k;
#ifdef NE_SHM
    HWMEM t = ne_page(c, c->txpage);
    ne_wide(c, 1);
    hm_copy(t, s, len);
    for (k = len; k < n; k++)
        t[k] = 0;
    ne_wide(c, 0);
#else
    if (c->w16)
        n = (n + 1) & 0xFFFE;
    ne_dma(c, (uint16_t)c->txpage << 8, n, NEC_WRITE);
    if (c->w16) {
        hw_outs16(c->io + NE_DATA, s, len >> 1);
        if (len & 1)
            hw_wr16(c->io, NE_DATA, s[len - 1]);
        for (k = (len + 1) & 0xFFFE; k < n; k += 2)
            hw_wr16(c->io, NE_DATA, 0);
    } else {
        hw_outs8(c->io + NE_DATA, s, len);
        for (k = len; k < n; k++)
            hw_wr8(c->io, NE_DATA, 0);
    }
    ne_dmaend(c);
#endif
    c->busy = 1;
    hw_wr8(c->io, NE_TPSR, c->txpage);
    hw_wr8(c->io, NE_TBCR0, n);
    hw_wr8(c->io, NE_TBCR1, n >> 8);
    hw_wr8(c->io, NE_CR, NEC_NODMA | NEC_START | NEC_TXP);
}

/* --- Auskunft ----------------------------------------------------------- */

static uint16_t ne_link(struct ne *c)   /* der DP8390 kennt keinen Status */
{
    (void)c;
    return 0x0101;                      /* "verbunden, 10 Mbit"           */
}

static void ne_count(struct ne *c)      /* zwischen ne_mute und ne_unmask */
{
    (void)ne_txfree(c);
}

#endif
