/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Intel PRO/100 (8255x: 82557 bis 82551, 82562 der
 * ICH), gemeinsam fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h.
 *
 * Einfacher Betrieb ("simplified"): Empfangsrahmen (RFD) und Befehls-
 * bloecke (CB) tragen die Daten selbst hinter einem Kopf von 16 Byte. Beide
 * Ringe haben ein wanderndes Ende (EL-Bit); war die Karte schon daran
 * vorbei, wird sie am naechsten offenen Block neu gestartet. Dafuer meldet
 * sie sich auch nach dem Senden (CNA).
 * Nachschlagewerk: Intel "8255x 10/100 Mbps Ethernet Controller Family
 * Open Source Software Developer Manual". Hervorgegangen aus E100.SYS.
 *
 * Ablauf der Huelle:
 *   io, mem, phys, nrx setzen, Rest 0; e100_reset, mindestens 10 us warten, dann
 *   e100_step, bis es nicht mehr E100_WAIT liefert (dazwischen je etwa
 *   1 ms warten, hoechstens eine Sekunde); e100_unmask
 *   Interrupt:  if (e100_irq(c)) - Karte ist stumm, der Rest darf spaeter
 *               laufen: while ((p = e100_rx(c)) != 0) { c->len Byte ab p;
 *               e100_rxdone(c); }  dann e100_unmask(c)
 *   Senden:     p = e100_txbuf(c); fuellen; e100_send(c, len)
 * Die Aufrufe zu einer Karte ordnet die Huelle (Sperre bzw. CLI).
 */
#ifndef E100_H
#define E100_H
#include "hw.h"

#define E100_BSZ    1536                /* ein Block, Rahmen ab Byte 16   */
#define E100_NTX    8                   /* Zweierpotenz                   */
/* Groesse des DMA-Puffers, am Stueck, auf 16 Byte; nrx: 4 bis 32 */
#define E100_BUFSZ(nrx) (((uint16_t)(nrx) + E100_NTX) * E100_BSZ)

struct e100 {
    /* von der Huelle */
    hwreg_t  io;
    HWMEM    mem;
    uint32_t phys;
    uint8_t  nrx;                       /* Empfangsbloecke                */
    uint8_t  promisc;                   /* danach e100_config             */
    /* Ergebnisse */
    uint8_t  mac[6];                    /* ab dem ersten e100_step        */
    uint16_t len;                       /* e100_rx: Laenge ohne FCS       */
    uint32_t rx_ok, tx_ok, rx_err, tx_err;
    /* intern */
    uint8_t  step, phy, abits, wait;
    uint8_t  rxcur, txhead, txn;        /* naechster RFD; aeltester CB, Zahl */
};

#define E100_OK     0
#define E100_WAIT   1
#define E100_FAIL   2                   /* nimmt keine Befehle an         */
#define E100_NOMAC  3                   /* EEPROM leer                    */

/* Register (SCB) */
#define E1_ST       0x00                /* CU (Bit 7-6), RU (5-2)         */
#define E1_ACK      0x01                /* 1 schreiben quittiert          */
#define E1_CMD      0x02
#define E1_MASK     0x03
#define E1_PTR      0x04
#define E1_PORT     0x08
#define E1_EECTL    0x0E
#define E1_MDICTL   0x10

#define E1A_ALL     0xFC                /* CX FR CNA RNR MDI SWI          */

#define E1_CUSTART  0x10
#define E1_CUBASE   0x60
#define E1_RUSTART  0x01
#define E1_RUBASE   0x06

/* Block im DMA-Puffer */
#define E1B_STAT    0
#define E1B_CMD     2
#define E1B_LINK    4
#define E1B_BD      8                   /* FFFFFFFFh: Daten im Block      */
#define E1B_CNT     12
#define E1B_SIZE    14
#define E1B_DATA    16

#define E1_EL       0x8000              /* letzter Block                  */
#define E1_C        0x8000              /* fertig                         */
#define E1_GOOD     0x2000
#define E1C_IA      1
#define E1C_CFG     2
#define E1C_MC      3
#define E1C_TX      4

#define E1W(p, o)   (*(volatile uint16_t HWPTR)((p) + (o)))
#define E1L(p, o)   (*(volatile uint32_t HWPTR)((p) + (o)))

static HWMEM e1_blk(struct e100 *c, uint8_t i)
{
    return c->mem + (uint16_t)(i * (uint16_t)E100_BSZ);
}
static uint32_t e1_phys(struct e100 *c, uint8_t i)
{
    return c->phys + (uint16_t)(i * (uint16_t)E100_BSZ);
}

/* Die Karte nimmt einen Befehl in wenigen Takten an; die Schranke gilt nur
   einer kaputten */
static void e1_ready(struct e100 *c)
{
    uint16_t k;
    for (k = 0; k < 30000 && hw_rd8(c->io, E1_CMD); k++)
        ;
}
static void e1_cmd(struct e100 *c, uint8_t cmd, uint32_t p)
{
    e1_ready(c);
    hw_wr32(c->io, E1_PTR, p);
    hw_wr8(c->io, E1_CMD, cmd);
}

/* --- Befehlsring (Senden und Einstellungen) ----------------------------- */

static void e1_reap(struct e100 *c)
{
    HWMEM b;
    uint16_t s;
    while (c->txn) {
        b = e1_blk(c, c->nrx + c->txhead);
        s = E1W(b, E1B_STAT);
        if (!(s & E1_C))
            break;
        if ((E1W(b, E1B_CMD) & 7) != E1C_TX)
            ;
        else if (s & E1_GOOD)
            c->tx_ok++;
        else
            c->tx_err++;
        c->txhead = (c->txhead + 1) & (E100_NTX - 1);
        c->txn--;
    }
}

/* CU im Leerlauf, aber noch offene Bloecke: am aeltesten weitermachen */
static void e1_kick(struct e100 *c)
{
    if (!c->txn)
        return;
    e1_ready(c);
    if (!(hw_rd8(c->io, E1_ST) & 0xC0)) {
        e1_reap(c);                     /* erst jetzt steht fest, welcher */
        if (c->txn)
            e1_cmd(c, E1_CUSTART, e1_phys(c, c->nrx + c->txhead));
    }
}

static HWMEM e1_get(struct e100 *c)     /* freier Block, 0 = keiner       */
{
    if (c->txn == E100_NTX)
        e1_reap(c);
    if (c->txn == E100_NTX)
        return 0;
    return e1_blk(c, c->nrx + ((c->txhead + c->txn) & (E100_NTX - 1)));
}

/* ihn anhaengen: neues Ende, beim vorigen weg */
static void e1_go(struct e100 *c, uint16_t cmd)
{
    uint8_t i = (c->txhead + c->txn) & (E100_NTX - 1);
    HWMEM b = e1_blk(c, c->nrx + i);
    E1W(b, E1B_STAT) = 0;
    E1L(b, E1B_LINK) = e1_phys(c, c->nrx + ((i + 1) & (E100_NTX - 1)));
    E1W(b, E1B_CMD) = cmd | E1_EL;
    b = e1_blk(c, c->nrx + ((i + E100_NTX - 1) & (E100_NTX - 1)));
    E1W(b, E1B_CMD) &= ~E1_EL;
    c->txn++;
    e1_kick(c);
}

/* freier Sendepuffer (1.514 Byte), 0 = alle belegt. Bis e100_send immer
   derselbe */
static HWMEM e100_txbuf(struct e100 *c)
{
    HWMEM b = e1_get(c);
    return b ? b + E1B_DATA : 0;
}

static void e100_send(struct e100 *c, uint16_t len)     /* 14 bis 1514 Byte */
{
    HWMEM b = e1_get(c);
    while (len < 60)
        b[E1B_DATA + len++] = 0;
    E1L(b, E1B_BD) = 0xFFFFFFFFUL;
    E1W(b, E1B_CNT) = len | 0x8000;
    E1W(b, E1B_SIZE) = 0x00E0;          /* Sendeschwelle                  */
    e1_go(c, E1C_TX);
}

/* Einstellungen (neu) uebernehmen; 0 = Ring voll, spaeter noch einmal.
   82557-kompatibel: MII, kurze Rahmen auffuellen, alle Mehrfachadressen */
static uint8_t e100_config(struct e100 *c)
{
    static const uint8_t v[22] = {
        0x16, 0x08, 0x00, 0x00, 0x00, 0x00, 0x32, 0x02,
        0x01, 0x00, 0x2E, 0x00, 0x60, 0x00, 0xF2, 0x48,
        0x00, 0x40, 0xF2, 0x80, 0x3F, 0x0D
    };
    HWMEM b = e1_get(c);
    uint8_t i;
    if (!b)
        return 0;
    for (i = 0; i < 22; i++)
        b[8 + i] = v[i];
    b[8 + 15] = v[15] | (c->promisc ? 1 : 0);
    e1_go(c, E1C_CFG);
    return 1;
}

/* leere Liste der Mehrfachadressen: loest beim 82557 (Revision bis 3) den
   Empfaenger, der sich sonst festfahren kann; alle paar Sekunden rufen */
static void e100_mcast(struct e100 *c)
{
    HWMEM b = e1_get(c);
    if (b && c->txn < E100_NTX - 1) {
        b[8] = b[9] = 0;
        e1_go(c, E1C_MC);
    }
}

/* --- Einrichten --------------------------------------------------------- */

static void e100_reset(struct e100 *c)
{
    hw_wr32(c->io, E1_PORT, 0);
    c->step = 0;
}

/* Das EEPROM liest nur der erste Anlauf (abits ist dann noch 0); nach dem
   Schlaf stehen MAC und PHY schon in der Struktur. Mit HW_ITEXT ruft die
   Huelle e100_eeprom selbst: nach e100_reset und 10 us, vor e100_step */
#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

static uint8_t e1_clk(struct e100 *c, uint8_t b)    /* ein Bit hin und her */
{
    uint8_t i, d;
    b |= 2;                             /* CS; SK 1, DI 4, DO 8           */
    hw_wr8(c->io, E1_EECTL, b);
    for (i = 0; i < 3; i++)             /* je Flanke gut 1 us             */
        (void)hw_rd8(c->io, E1_EECTL);
    hw_wr8(c->io, E1_EECTL, b | 1);
    for (i = 0; i < 3; i++)
        (void)hw_rd8(c->io, E1_EECTL);
    d = hw_rd8(c->io, E1_EECTL) & 8;
    hw_wr8(c->io, E1_EECTL, b);
    return d;
}

static uint16_t e1_word(struct e100 *c, uint8_t a)
{
    uint16_t v = 0;
    uint8_t i;
    (void)e1_clk(c, 4);                 /* Lesen: 110, dann die Adresse   */
    (void)e1_clk(c, 4);
    (void)e1_clk(c, 0);
    for (i = c->abits; i--; )
        (void)e1_clk(c, (a >> i) & 1 ? 4 : 0);
    for (i = 0; i < 16; i++)
        v = (v << 1) | (e1_clk(c, 0) ? 1 : 0);
    hw_wr8(c->io, E1_EECTL, 0);
    for (i = 0; i < 3; i++)
        (void)hw_rd8(c->io, E1_EECTL);
    return v;
}

/* Breite der Adresse: Nullen, bis das EEPROM DO auf 0 zieht */
static void e1_width(struct e100 *c)
{
    uint8_t i;
    (void)e1_clk(c, 4);
    (void)e1_clk(c, 4);
    (void)e1_clk(c, 0);
    for (c->abits = 1; c->abits <= 8 && e1_clk(c, 0); c->abits++)
        ;
    if (c->abits > 8)
        c->abits = 6;
    for (i = 0; i < 16; i++)
        (void)e1_clk(c, 0);
    hw_wr8(c->io, E1_EECTL, 0);
}

static uint8_t e100_eeprom(struct e100 *c)
{
    uint16_t w, any = 0;
    uint8_t i;
    e1_width(c);
    for (i = 0; i < 3; i++) {
        w = e1_word(c, i);
        c->mac[2 * i] = (uint8_t)w;
        c->mac[2 * i + 1] = (uint8_t)(w >> 8);
        any |= w;
    }
    w = e1_word(c, 6);
    c->phy = w == 0xFFFF ? 1 : w & 31;
    return any && !(c->mac[0] & 1);     /* 1 = gueltig                    */
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

static uint8_t e1_begin(struct e100 *c)
{
    HWMEM b;
    uint8_t i;

    hw_wr8(c->io, E1_MASK, 1);
    hw_wr8(c->io, E1_ACK, E1A_ALL);
    e1_cmd(c, E1_CUBASE, 0);            /* Basis 0: physische Adressen    */
    e1_cmd(c, E1_RUBASE, 0);
#ifndef HW_ITEXT
    if (!c->abits && !e100_eeprom(c))
        return E100_NOMAC;
#endif
    for (i = 0; i < c->nrx; i++) {
        b = e1_blk(c, i);
        E1W(b, E1B_STAT) = 0;
        E1W(b, E1B_CMD) = i == c->nrx - 1 ? E1_EL : 0;
        E1L(b, E1B_LINK) = e1_phys(c, i == c->nrx - 1 ? 0 : i + 1);
        E1L(b, E1B_BD) = 0xFFFFFFFFUL;
        E1W(b, E1B_CNT) = 0;
        E1W(b, E1B_SIZE) = E100_BSZ - E1B_DATA;
    }
    c->rxcur = c->txhead = c->txn = 0;
    (void)e100_config(c);
    return E100_WAIT;
}

static uint8_t e100_step(struct e100 *c)
{
    HWMEM b;
    uint16_t s;
    uint8_t i;

    if (c->step == 0) {
        c->step = 1;
        return e1_begin(c);
    }
    if (c->step > 2)
        return E100_OK;
    b = e1_blk(c, c->nrx + c->step - 1);    /* erst Config, dann Adresse  */
    s = E1W(b, E1B_STAT);
    if (!(s & E1_C)) {
        e1_kick(c);
        return E100_WAIT;
    }
    if (!(s & E1_GOOD))
        return E100_FAIL;
    e1_reap(c);
    if (c->step++ == 1) {
        b = e1_get(c);
        for (i = 0; i < 6; i++)
            b[8 + i] = c->mac[i];
        e1_go(c, E1C_IA);
        return E100_WAIT;
    }
    e1_cmd(c, E1_RUSTART, e1_phys(c, 0));
    return E100_OK;
}

static void e100_stop(struct e100 *c)   /* kein DMA, kein Interrupt mehr  */
{
    hw_wr8(c->io, E1_MASK, 1);
    hw_wr32(c->io, E1_PORT, 0);
}

/* --- Interrupt ---------------------------------------------------------- */

/* Ursache holen und quittieren, Karte stumm schalten. 0 = nicht unserer */
static uint8_t e100_irq(struct e100 *c)
{
    uint8_t s = hw_rd8(c->io, E1_ACK);
    if (s == 0xFF || !(s & E1A_ALL))    /* FFh: Karte weg                 */
        return 0;
    hw_wr8(c->io, E1_MASK, 1);
    hw_wr8(c->io, E1_ACK, s);
    return s;
}

/* fertige Sendungen abraeumen, Rest anstossen; ohne Interrupt (Abfrage)
   statt e100_unmask */
static void e100_poll(struct e100 *c)
{
    e1_reap(c);
    e1_kick(c);
}

/* Was seit e100_irq dazukam, meldet die Karte danach von selbst */
static void e100_unmask(struct e100 *c)
{
    e100_poll(c);
    hw_wr8(c->io, E1_MASK, 0);
}

/* --- Empfang ------------------------------------------------------------ */

/* Block zurueckgeben: er wird das neue Ende */
static void e1_next(struct e100 *c)
{
    HWMEM b = e1_blk(c, c->rxcur);
    E1W(b, E1B_STAT) = 0;
    E1W(b, E1B_CNT) = 0;
    E1W(b, E1B_CMD) = E1_EL;
    E1W(e1_blk(c, c->rxcur ? c->rxcur - 1 : c->nrx - 1), E1B_CMD) = 0;
    if (++c->rxcur == c->nrx)
        c->rxcur = 0;
}

/* naechster Rahmen, c->len Byte; 0 = keiner. Bleibt bis e100_rxdone */
static HWMEM e100_rx(struct e100 *c)
{
    HWMEM b;
    uint16_t s;
    for (;;) {
        b = e1_blk(c, c->rxcur);
        s = E1W(b, E1B_STAT);
        if (!(s & E1_C))
            break;
        c->len = E1W(b, E1B_CNT) & 0x3FFF;
        if ((s & E1_GOOD) && c->len >= 14 && c->len <= 1514)
            return b + E1B_DATA;
        c->rx_err++;
        e1_next(c);
    }
    /* die Karte stand am Ende des Rings: hier weiter */
    if (((hw_rd8(c->io, E1_ST) >> 2) & 15) != 4 && !(E1W(b, E1B_STAT) & E1_C))
        e1_cmd(c, E1_RUSTART, e1_phys(c, c->rxcur));
    return 0;
}

static void e100_rxdone(struct e100 *c)
{
    c->rx_ok++;
    e1_next(c);
}

/* --- Auskunft ----------------------------------------------------------- */

static uint16_t e1_mdi(struct e100 *c, uint8_t r)   /* PHY-Register       */
{
    uint32_t v;
    uint16_t k;
    hw_wr32(c->io, E1_MDICTL, 0x08000000UL | (uint32_t)(((uint16_t)c->phy << 5) | r) << 16);
    for (k = 0; k < 5000; k++) {        /* rund 64 us                     */
        v = hw_rd32(c->io, E1_MDICTL);
        if (v & 0x10000000UL)
            return (uint16_t)v;
    }
    return 0xFFFF;
}

/* wie NC_LINK (net.h): Bit 0 Verbindung, Bit 1 Vollduplex, Bits 8-15
   Mbit/10 */
static uint16_t e100_link(struct e100 *c)
{
    uint16_t s, a, m, r;
    (void)e1_mdi(c, 1);                 /* das Bit haelt Abbrueche fest   */
    s = e1_mdi(c, 1);
    if (s == 0xFFFF)
        return 0x0A01;                  /* kein PHY lesbar: annehmen      */
    m = e1_mdi(c, 0);
    a = e1_mdi(c, 4) & e1_mdi(c, 5);
    r = s & 4 ? 1 : 0;
    if ((m & 0x1000) && (s & 0x20) && (a & 0x1E0))      /* ausgehandelt   */
        return r | (a & 0x100 || (a & 0x1C0) == 0x40 ? 2 : 0) |
               (a & 0x180 ? 0x0A00 : 0x0100);
    return r | (m & 0x100 ? 2 : 0) | (m & 0x2000 ? 0x0A00 : 0x0100);
}

#endif
