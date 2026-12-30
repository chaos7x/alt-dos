/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern 3Com EtherLink III ISA (3C509, 3C509B) und PC Card
 * (3C589), gemeinsam fuer 5.x, 6.x und 7.x. Nur 286-Befehle. Regeln und Zugriffsnamen: hw.h.
 *
 * Kein Speicher im Adressraum: Senden und Empfangen laufen ueber zwei FIFOs
 * am Datenport (Fenster 1). Befehl = Nummer << 11 | Argument an Basis + 0Eh,
 * dort steht auch der Status. Mehrfachempfang nur ganz oder gar nicht.
 *
 * Suche:   Die Karte meldet sich erst, wenn man sie ueber einen freien
 *          ID-Port (110h ... 1F0h) mit einer Folge aus 255 Bytes weckt.
 *          idport setzen; el3_find -> mac, xcvr, eio (Basis aus dem EEPROM),
 *          irq. io setzen (eio oder eigene Wahl, Ports vorher pruefen);
 *          el3_on -> 0 = antwortet dort nicht; el3_irqsel legt einen anderen
 *          IRQ fest
 * PC Card: ohne ID-Port, der Sockel legt Ports und IRQ fest. io setzen;
 *          el3_pcfind -> mac, xcvr (liest nur, bis die Kennung passt);
 *          el3_pcon schaltet ein, auch nach dem APM-Schlaf (danach
 *          el3_start). el3_irqsel gilt hier nicht
 * Start:   promisc, multi, poll setzen; el3_start; el3_unmask(c, 0)
 * Betrieb wie bei ne2000.h: el3_irq, el3_rx/el3_copy/el3_rxdone, el3_mute,
 * el3_txfree(c, len), el3_send, el3_mode, el3_count, el3_unmask.
 * Nachschlagewerk: 3Com EtherLink III Technical Reference.
 */
#ifndef EL3_H
#define EL3_H
#include "hw.h"

struct el3 {
    /* von der Huelle */
    hwreg_t  io, idport;
    uint8_t  promisc, multi;            /* vor el3_start oder el3_mode    */
    uint8_t  poll;                      /* 1 = Betrieb ohne IRQ           */
    /* Ergebnisse */
    uint8_t  xcvr;                      /* 0 10BASE-T, 1 AUI, 3 BNC       */
    uint8_t  irq;                       /* so ist die Karte eingestellt   */
    uint8_t  mac[6];
    uint8_t  pc;                        /* 1 = PC Card                    */
    uint16_t eio;
    uint16_t len;                       /* el3_rx: Laenge ohne FCS        */
    uint32_t rx_ok, tx_ok, rx_err, tx_err, tx_coll;
    /* intern */
    volatile uint8_t mute;
    uint8_t  left;
    uint16_t want;                      /* Ereignisse, die wir hoeren     */
};

#define EL3_DATA    0x00                /* Fenster 1                      */
#define EL3_RXSTAT  0x08
#define EL3_TXSTAT  0x0B
#define EL3_TXFREE  0x0C
#define EL3_CMD     0x0E                /* lesen: Status                  */
#define EL3_W0MFG   0x00                /* Fenster 0                      */
#define EL3_W0PROD  0x02
#define EL3_W0CC    0x04
#define EL3_W0ADDR  0x06                /* Bits 15-14: Transceiver        */
#define EL3_W0RES   0x08                /* Bits 15-12: IRQ                */
#define EL3_W0EECMD 0x0A                /* Bit 15: EEPROM arbeitet        */
#define EL3_W0EEDAT 0x0C
#define EL3_W4MEDIA 0x0A

#define E3C(n)      ((uint16_t)((n) << 11))
#define E3C_RESET   E3C(0u)
#define E3C_WINDOW  E3C(1u)
#define E3C_COAX    E3C(2u)
#define E3C_RXDIS   E3C(3u)
#define E3C_RXEN    E3C(4u)
#define E3C_RXRESET E3C(5u)
#define E3C_DISCARD E3C(8u)
#define E3C_TXEN    E3C(9u)
#define E3C_TXDIS   E3C(10u)
#define E3C_TXRESET E3C(11u)
#define E3C_REQINT  E3C(12u)
#define E3C_ACK     E3C(13u)
#define E3C_INTMASK E3C(14u)
#define E3C_STMASK  E3C(15u)
#define E3C_FILTER  E3C(16u)
#define E3C_TXROOM  E3C(18u)
#define E3C_STATOFF E3C(22u)
#define E3C_COAXOFF E3C(23u)

#define E3S_LATCH   0x0001
#define E3S_FAIL    0x0002
#define E3S_TXDONE  0x0004
#define E3S_TXAVAIL 0x0008
#define E3S_RXDONE  0x0010
#define E3S_RXEARLY 0x0020
#define E3S_REQ     0x0040
#define E3S_BUSY    0x1000              /* Befehl laeuft                  */

#define EL3_ID      0x6D50              /* Kennung von 3Com               */

static void el3_cmd(struct el3 *c, uint16_t v)
{
    hw_wr16(c->io, EL3_CMD, v);
}

/* Befehl, der ein paar Mikrosekunden dauert; die Schranke gilt nur einer
   kaputten Karte */
static void el3_cmdw(struct el3 *c, uint16_t v)
{
    uint16_t k;
    el3_cmd(c, v);
    for (k = 0; k < 20000 && (hw_rd16(c->io, EL3_CMD) & E3S_BUSY); k++)
        ;
}

/* --- Einrichten --------------------------------------------------------- */

static void el3_mute(struct el3 *c)
{
    el3_cmd(c, E3C_INTMASK);
    c->mute = 1;
}

static void el3_mode(struct el3 *c)     /* promisc und multi uebernehmen  */
{
    el3_cmd(c, E3C_FILTER | 0x05 | (c->multi ? 0x02 : 0) | (c->promisc ? 0x08 : 0));
}

static void el3_stop(struct el3 *c)
{
    el3_mute(c);
    el3_cmd(c, E3C_RXDIS);
    el3_cmd(c, E3C_TXDIS);
}

/* auch nach einem haengenden Sender; stumm bis el3_unmask */
static void el3_start(struct el3 *c)
{
    el3_stop(c);
    el3_cmdw(c, E3C_RXRESET);
    el3_cmdw(c, E3C_TXRESET);
    el3_mode(c);
    el3_cmd(c, E3C_STMASK | 0xFF);
    el3_cmd(c, E3C_ACK | 0xFF);
    el3_cmd(c, E3C_RXEN);
    el3_cmd(c, E3C_TXEN);
}

/* Adresse und Anschluss, danach steht Fenster 1 bereit; stumm */
static void el3_setup(struct el3 *c)
{
    uint8_t i;
    el3_cmd(c, E3C_WINDOW | 2);         /* Stationsadresse                */
    for (i = 0; i < 6; i++)
        hw_wr8(c->io, i, c->mac[i]);
    if (c->xcvr == 3)
        el3_cmd(c, E3C_COAX);
    if (c->xcvr == 0 || c->pc) {        /* Jabber und Verbindungsimpuls,  */
        el3_cmd(c, E3C_WINDOW | 4);     /* PC Card: Bit 0 = Leuchte       */
        hw_wr16(c->io, EL3_W4MEDIA, hw_rd16(c->io, EL3_W4MEDIA) |
                (c->xcvr ? 0 : 0x00C0) | c->pc);
    }
    el3_cmd(c, E3C_WINDOW | 1);
    el3_cmd(c, E3C_STATOFF);
    el3_cmdw(c, E3C_RXRESET);
    el3_cmdw(c, E3C_TXRESET);
    el3_mute(c);
}

/* PC Card einschalten. Die Karte selbst muss auf IRQ 3 stehen, das ist die
   Leitung zum Sockel; dieser verteilt den IRQ */
static void el3_pcon(struct el3 *c)
{
    el3_cmd(c, E3C_WINDOW | 0);
    hw_wr16(c->io, EL3_W0CC, 1);
    hw_wr16(c->io, EL3_W0RES, 0x3F00);
    hw_wr16(c->io, EL3_W0ADDR, (uint16_t)c->xcvr << 14);
    el3_setup(c);
}

/* Karte abgeben: aus, ohne Marke und damit wieder auffindbar */
static void el3_off(struct el3 *c)
{
    el3_stop(c);
    if (c->xcvr == 3)
        el3_cmd(c, E3C_COAXOFF);
    el3_cmd(c, E3C_RESET);
}

/* --- Interrupt ---------------------------------------------------------- */

/* Sendestatus abholen (Stapel von bis zu 31 Eintraegen). Die Karte meldet
   nur Fehler, solange im Vorspann das Bit fuer Erfolg (15) fehlt */
static void el3_txstat(struct el3 *c)
{
    uint8_t s, k;
    for (k = 0; k < 32 && ((s = hw_rd8(c->io, EL3_TXSTAT)) & 0x80); k++) {
        if (s & 0x38) {                 /* Jabber, Unterlauf, Kollisionen */
            c->tx_err++;
            c->tx_ok--;                 /* el3_send zaehlte es mit        */
            if (s & 0x08)
                c->tx_coll++;
            if (s & 0x30)
                el3_cmdw(c, E3C_TXRESET);
            el3_cmd(c, E3C_TXEN);
        }
        hw_wr8(c->io, EL3_TXSTAT, 0);   /* naechsten Status nach vorn     */
    }
}

/* Ursache holen und quittieren, Karte bleibt stumm. 0 = nicht unserer
   oder gerade stumm */
static uint16_t el3_irq(struct el3 *c)
{
    uint16_t s;
    if (c->mute)
        return 0;
    s = hw_rd16(c->io, EL3_CMD);
    if (s == 0xFFFF || !(s & (c->want | E3S_LATCH)))
        return 0;
    el3_mute(c);
    if (s & E3S_TXDONE)
        el3_txstat(c);
    if (s & E3S_FAIL) {                 /* Adapterfehler: Empfang neu     */
        el3_cmdw(c, E3C_RXRESET);
        el3_mode(c);
        el3_cmd(c, E3C_RXEN);
        c->rx_err++;
    }
    el3_cmd(c, E3C_ACK | E3S_LATCH | E3S_FAIL | E3S_TXAVAIL | E3S_RXEARLY | E3S_REQ);
    c->left = 64;                       /* bei einer Rahmenflut nicht ewig */
    return s;
}

/* was noch ansteht, loest jetzt sofort wieder aus */
static void el3_unmask(struct el3 *c, uint8_t txwait)
{
    c->want = E3S_FAIL | E3S_TXDONE | E3S_RXDONE;
    if (txwait) {                       /* Platz fuer den laengsten Rahmen */
        el3_cmd(c, E3C_TXROOM | 1520);
        c->want |= E3S_TXAVAIL;
    }
    c->mute = 0;
    if (!c->poll)
        el3_cmd(c, E3C_INTMASK | E3S_LATCH | c->want);
}

/* --- Empfang ------------------------------------------------------------ */

static uint16_t el3_rx(struct el3 *c)   /* Laenge, auch in len; 0 = keiner */
{
    uint16_t s;
    while (c->left) {
        s = hw_rd16(c->io, EL3_RXSTAT);
        if (s & 0x8000)                 /* kein vollstaendiger Rahmen     */
            return 0;
        c->left--;
        c->len = s & 0x07FF;
        if (!(s & 0x4000) && c->len >= 14 && c->len <= 1518)
            return c->len;
        c->rx_err++;
        el3_cmdw(c, E3C_DISCARD);
    }
    return 0;
}

static void el3_copy(struct el3 *c, HWMEM d)
{
    hw_ins16(c->io + EL3_DATA, d, c->len >> 1);
    if (c->len & 1)                     /* letztes Byte ueber ein Wort    */
        d[c->len - 1] = (uint8_t)hw_rd16(c->io, EL3_DATA);
}

static void el3_rxdone(struct el3 *c)   /* Rest des Rahmens verwerfen     */
{
    c->rx_ok++;
    el3_cmdw(c, E3C_DISCARD);
}

/* --- Senden ------------------------------------------------------------- */

static uint8_t el3_txfree(struct el3 *c, uint16_t len)
{
    el3_txstat(c);
    if (len < 60)
        len = 60;
    return hw_rd16(c->io, EL3_TXFREE) >= ((len + 3) & 0xFFFC) + 4;
}

static void el3_send(struct el3 *c, const HWMEM s, uint16_t len)    /* 14-1514 */
{
    uint16_t n = len < 60 ? 60 : len, k;
    hw_wr16(c->io, EL3_DATA, n);        /* Vorspann: Laenge, reserviert   */
    hw_wr16(c->io, EL3_DATA, 0);
    hw_outs16(c->io + EL3_DATA, s, len >> 1);
    if (len & 1)
        hw_wr16(c->io, EL3_DATA, s[len - 1]);
    /* der FIFO nimmt Doppelworte */
    for (k = (len + 1) & 0xFFFE; k < ((n + 3) & 0xFFFC); k += 2)
        hw_wr16(c->io, EL3_DATA, 0);
    c->tx_ok++;
}

/* --- Auskunft (zwischen el3_mute und el3_unmask) ------------------------ */

static uint16_t el3_link(struct el3 *c) /* Bit 0 Kabel, oberes Byte Mbit/10 */
{
    uint16_t m = 1;                     /* BNC, AUI: kein Status          */
    if (c->xcvr == 0) {
        el3_cmd(c, E3C_WINDOW | 4);
        m = hw_rd16(c->io, EL3_W4MEDIA) & 0x0800 ? 1 : 0;
        el3_cmd(c, E3C_WINDOW | 1);
    }
    return 0x0100 | m;
}

static void el3_count(struct el3 *c)
{
    el3_txstat(c);
}

/* --- Suche -------------------------------------------------------------- */

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* Wort i des EEPROM ueber den ID-Port. Es braucht 162 us, Lesen von Port
   80h dauert auf dem ISA-Bus etwa eine */
static uint16_t el3_word(struct el3 *c, uint8_t i)
{
    uint16_t k, w = 0;
    hw_wr8(c->idport, 0, 0x80 + i);
    for (k = 0; k < 400; k++)
        (void)hw_rd8(0x80, 0);
    for (k = 0; k < 16; k++)
        w = w << 1 | (hw_rd8(c->idport, 0) & 1);
    return w;
}

static uint8_t el3_find(struct el3 *c)
{
    uint16_t i, v = 0xFF;
    hw_wr8(c->idport, 0, 0);            /* Weckfolge: LFSR ab FFh         */
    hw_wr8(c->idport, 0, 0);
    for (i = 0; i < 255; i++) {
        hw_wr8(c->idport, 0, v);
        v <<= 1;
        if (v & 0x100)
            v ^= 0xCF;
    }
    hw_wr8(c->idport, 0, 0xD8);         /* nur Karten ohne Marke          */
    if (el3_word(c, 7) != EL3_ID)
        return 0;
    for (i = 0; i < 3; i++) {           /* hohes Byte vorn                */
        v = el3_word(c, i);
        c->mac[2 * i] = v >> 8;
        c->mac[2 * i + 1] = (uint8_t)v;
    }
    v = el3_word(c, 8);
    c->xcvr = v >> 14;
    c->eio = 0x200 + ((v & 0x1F) << 4); /* 3F0h = EISA-Betrieb            */
    c->irq = el3_word(c, 9) >> 12;
    return 1;
}

/* Steht an io eine 3C589? Nach dem Einschalten liegt Fenster 0 vorn */
static uint8_t el3_pcfind(struct el3 *c)
{
    uint16_t i, k, v;
    if (hw_rd16(c->io, EL3_W0MFG) != EL3_ID ||
        (hw_rd16(c->io, EL3_W0PROD) & 0xF0FF) != 0x9058)
        return 0;
    for (i = 0; i < 3; i++) {
        hw_wr16(c->io, EL3_W0EECMD, 0x80 + i);
        for (k = 0; k < 5000 && (hw_rd16(c->io, EL3_W0EECMD) & 0x8000); k++)
            ;
        v = hw_rd16(c->io, EL3_W0EEDAT);
        c->mac[2 * i] = v >> 8;
        c->mac[2 * i + 1] = (uint8_t)v;
    }
    c->pc = 1;
    c->xcvr = 0;
    return !(c->mac[0] & 1);
}

static uint8_t el3_on(struct el3 *c)
{
    uint8_t i;
    hw_wr8(c->idport, 0, 0xD1);         /* Marke 1: meldet sich nicht mehr */
    hw_wr8(c->idport, 0, 0xE0 | (uint8_t)((c->io - 0x200) >> 4));
    for (i = 0; i < 100; i++)
        (void)hw_rd8(0x80, 0);
    el3_cmd(c, E3C_WINDOW | 0);
    if (hw_rd16(c->io, EL3_W0MFG) != EL3_ID)
        return 0;
    hw_wr16(c->io, EL3_W0CC, 1);        /* Adapter ein                    */
    i = hw_rd16(c->io, EL3_W0RES) >> 12;
    if (i)                              /* gilt auch nach PnP             */
        c->irq = i;
    el3_setup(c);
    return 1;
}

static void el3_irqsel(struct el3 *c, uint8_t irq)
{
    c->irq = irq;
    el3_cmd(c, E3C_WINDOW | 0);
    hw_wr16(c->io, EL3_W0RES, (hw_rd16(c->io, EL3_W0RES) & 0x0FFF) | (uint16_t)irq << 12);
    el3_cmd(c, E3C_WINDOW | 1);
}

/* Interrupt ausloesen, bis el3_ringoff (IRQ-Suche der Huelle) */
static void el3_ring(struct el3 *c)
{
    el3_cmd(c, E3C_ACK | 0xFF);
    el3_cmd(c, E3C_STMASK | 0xFF);
    el3_cmd(c, E3C_INTMASK | E3S_REQ);
    el3_cmd(c, E3C_REQINT);
}

static void el3_ringoff(struct el3 *c)
{
    el3_cmd(c, E3C_INTMASK);
    el3_cmd(c, E3C_ACK | 0xFF);
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
