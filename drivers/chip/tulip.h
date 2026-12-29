/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern DEC "Tulip", fuer 6.x und 7.x: 21040, 21041, 21140,
 * 21142/21143 (PCI 1011h:0002h, 0014h, 0009h, 0019h). Aufrufe: netring.h.
 *
 * CSR ueber BAR 0 (Ports, Abstand 8 Byte). Ringe mit Endmarke. Der Adressfilter
 * wird mit einem Setup-Rahmen geladen (192 Byte, 16 Eintraege): eigene Adresse und
 * Rundruf, dazu "alle Mehrfachen". 21140/2114x: Port MII/SYM; die Medienliste des
 * SROM (GP-Port) wertet der Kern nicht aus, die Verbindung gilt als vorhanden.
 * Nachschlagewerk: Intel "21143 Hardware Reference Manual".
 *
 * Zuruecksetzen: tul_reset, 10 ms warten, tul_setup; beim ersten Mal tul_mac
 *   (21040: Adress-ROM, sonst SROM; Format ab Version 1: Byte 20, sonst 0)
 * Start: tul_start, warten bis tul_ready: die Karte hat den Setup-Rahmen genommen
 */
#ifndef TULIP_H
#define TULIP_H
#include "netring.h"

struct tul {
    hwreg_t  io;
    struct netring r;
    uint16_t dev;                       /* PCI-Geraetekennung             */
    uint8_t  mac[6];
    uint8_t  promisc;
    uint8_t  abits;                     /* intern: Adressbreite des SROM  */
};

#define TUR_END     0x02000000UL        /* letzter Platz des Rings        */
#define TUI_TX      0x0001
#define TUI_RX      0x00C0              /* Rahmen, kein Puffer mehr       */

static void tul_w(struct tul *c, uint8_t n, uint32_t v) { hw_wr32(c->io, n << 3, v); }
static uint32_t tul_r(struct tul *c, uint8_t n) { return hw_rd32(c->io, n << 3); }

static void tul_stop(struct tul *c)
{
    tul_w(c, 7, 0);
    tul_w(c, 6, 0);
}

static void tul_reset(struct tul *c)
{
    tul_stop(c);
    tul_w(c, 0, 1);
}

static void tul_setup(struct tul *c)
{
    tul_w(c, 0, 0x4800);                /* Ausrichtung 8, Burst 8         */
    tul_w(c, 7, 0);
}

/* erst den ganzen Rahmen holen, dann senden; 21140/2114x: MII/SYM. Empfang und
   Senden an, alle Mehrfachen */
static void tul_mode(struct tul *c)
{
    tul_w(c, 6, (c->dev == 0x0009 || c->dev == 0x0019 ? 0x002C2082UL : 0x00202082UL) |
          (c->promisc ? 0x40 : 0));
}

static void tul_put(struct tul *c, uint32_t ctl)
{
    HWMEM d = nr_td(&c->r, c->r.txi);
    hm_wr32(d, 4, ctl | (c->r.txi == NR_TX - 1 ? TUR_END : 0));
    hm_wr32(d, 0, 0x80000000UL);
    nr_txnext(&c->r);
    tul_w(c, 1, 1);                     /* Sendeabfrage                   */
}

static void tul_start(struct tul *c)
{
    HWMEM d;
    uint8_t i, k;

    nr_reset(&c->r);
    for (i = 0; i < NR_RX; i++) {
        d = c->r.mem + NR_ORX + (i << 4);
        hm_wr32(d, 4, NR_BSZ | (i == NR_RX - 1 ? TUR_END : 0));
        hm_wr32(d, 8, nr_rbphys(&c->r, i));
        hm_wr32(d, 12, 0);
        hm_wr32(d, 0, 0x80000000UL);
    }
    for (i = 0; i < NR_TX; i++) {
        d = nr_td(&c->r, i);
        hm_wr32(d, 0, 0);
        hm_wr32(d, 4, i == NR_TX - 1 ? TUR_END : 0);
        hm_wr32(d, 8, nr_tbphys(&c->r, i));
        hm_wr32(d, 12, 0);
    }
    tul_w(c, 3, nr_rdphys(&c->r, 0));
    tul_w(c, 4, nr_tdphys(&c->r, 0));
    /* je Eintrag drei Doppelworte, Adresse in der unteren Haelfte; Eintrag 1
       Rundruf, alle anderen die eigene Adresse */
    d = nr_tb(&c->r);
    for (i = 0; i < 16; i++)
        for (k = 0; k < 6; k++, d++) {
            d[k & ~1] = i == 1 ? 0xFF : c->mac[k];
            d[(k & ~1) + 2] = 0;
            if (k == 5)
                d += 6;
        }
    tul_mode(c);
    tul_put(c, 0x08000000UL | 192);
}

static void tul_count(struct tul *c)
{
    HWMEM d;
    uint16_t s;
    while (c->r.txn) {
        d = nr_td(&c->r, c->r.txd);
        if (hw_get16(d + 2) & 0x8000)
            break;
        if (!(hw_get16(d + 6) & 0x0800)) {      /* kein Setup-Rahmen      */
            s = hw_get16(d);
            if (s & 0x8000)
                c->r.tx_err++;
            else
                c->r.tx_ok++;
            c->r.tx_coll += (s >> 3) & 15;
        }
        nr_txfree(&c->r);
    }
}

static uint8_t tul_ready(struct tul *c)
{
    tul_count(c);
    return !c->r.txn;
}

static uint16_t tul_irq(struct tul *c)
{
    uint32_t s = tul_r(c, 5);
    if (s == 0xFFFFFFFFUL || !((uint16_t)s & (TUI_RX | TUI_TX)))
        return 0;
    tul_w(c, 7, 0);
    tul_w(c, 5, s & 0x1FFFFUL);
    return (uint16_t)s;
}

static void tul_unmask(struct tul *c, uint8_t txwait)
{
    tul_w(c, 7, 0x00018000UL | TUI_RX | (txwait ? TUI_TX : 0));
}

static void tul_rxnext(struct tul *c)
{
    hm_wr32(nr_rd(&c->r), 0, 0x80000000UL);
    nr_rxnext(&c->r);
}

static HWMEM tul_rx(struct tul *c)
{
    HWMEM d;
    uint16_t h, n;
    uint8_t k;
    for (k = 0; k < NR_RX; k++) {
        d = nr_rd(&c->r);
        h = hw_get16(d + 2);
        if (h & 0x8000)
            break;
        n = (h & 0x3FFF) - 4;           /* ohne FCS                       */
        if ((hw_get16(d) & 0x8300) == 0x0300 && n >= 14 && n <= 1514) {
            c->r.len = n;               /* Anfang und Ende, kein Fehler   */
            return nr_rb(&c->r);
        }
        c->r.rx_err++;
        tul_rxnext(c);
    }
    return 0;
}

static void tul_rxdone(struct tul *c)
{
    c->r.rx_ok++;
    tul_rxnext(c);
}

static void tul_more(struct tul *c) { tul_w(c, 2, 1); }

static HWMEM tul_txbuf(struct tul *c)
{
    if (c->r.txn >= NR_TX)
        tul_count(c);
    return nr_tb(&c->r);
}

static void tul_send(struct tul *c, uint16_t len)
{
    len = nr_pad(&c->r, len);
    tul_put(c, 0xE0000000UL | len);     /* Interrupt, Ende, Anfang        */
}

static uint16_t tul_link(struct tul *c)
{
    return c->dev == 0x0002 || c->dev == 0x0014 ? 0x0101 : 0x0A01;
}

/* --- MAC, nur beim Start --------------------------------------------------- */
#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* SROM ueber CSR9: Bit 0 CS, 1 Takt, 2 hinein, 3 heraus */
static void tul_sr(struct tul *c, uint8_t v)
{
    tul_w(c, 9, 0x4800 | v);
    tul_r(c, 9);                        /* Takt nicht zu schnell          */
    tul_r(c, 9);
}

static uint8_t tul_bit(struct tul *c, uint8_t b)
{
    uint8_t d;
    b = b ? 5 : 1;
    tul_sr(c, b);
    tul_sr(c, b | 2);
    d = (uint8_t)tul_r(c, 9) >> 3 & 1;
    tul_sr(c, b);
    return d;
}

static uint16_t tul_word(struct tul *c, uint8_t a)
{
    uint16_t v = 0, x = 6 << c->abits | a;
    uint8_t i;
    tul_sr(c, 1);
    for (i = 3 + c->abits; i--; )
        tul_bit(c, x >> i & 1);
    for (i = 0; i < 16; i++)
        v = v << 1 | tul_bit(c, 0);
    tul_sr(c, 0);
    return v;
}

static void tul_mac(struct tul *c)      /* -> c->mac                      */
{
    uint32_t w = 0;
    uint16_t k;
    uint8_t i, o;

    if (c->dev == 0x0002) {             /* 21040                          */
        tul_w(c, 9, 0);
        for (i = 0; i < 6; i++) {
            for (k = 0; k < 1000 && (w = tul_r(c, 9)) & 0x80000000UL; k++)
                ;
            c->mac[i] = (uint8_t)w;
        }
        return;
    }
    tul_sr(c, 1);                       /* Adressbreite: das SROM meldet  */
    tul_bit(c, 1);                      /* die letzte Stelle mit 0        */
    tul_bit(c, 1);
    tul_bit(c, 0);
    for (c->abits = 1; c->abits <= 8 && tul_bit(c, 0); c->abits++)
        ;
    if (c->abits > 8)
        c->abits = 6;
    for (i = 0; i < 16; i++)
        tul_bit(c, 0);
    tul_sr(c, 0);
    i = (uint8_t)tul_word(c, 9);        /* Byte 18: Formatversion         */
    o = i >= 1 && i <= 4 ? 10 : 0;
    for (i = 0; i < 3; i++) {
        k = tul_word(c, o + i);
        c->mac[2 * i] = (uint8_t)k;
        c->mac[2 * i + 1] = (uint8_t)(k >> 8);
    }
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
