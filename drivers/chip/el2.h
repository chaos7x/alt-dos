/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern 3Com EtherLink II (3C503, ISA, 8 Bit): DP8390 mit
 * gemeinsamem Speicher, gemeinsam fuer 5.x, 6.x und 7.x. Nur 286-Befehle.
 * Betrieb wie ne2000.h, hier nur Suche und Einrichten.
 *
 * Suche:   el2_look(c, basis) liest nur (Ports basis + 0..0Fh und
 *          basis + 400h..40Fh); dann el2_reset, 10 ms warten,
 *          el2_mac -> 1 = 3Com, mphys (0 = Speicher per Steckbruecke aus)
 * Start:   aui setzen; Fenster mphys/msize einblenden, shm setzen; el2_on
 *          (Interrupt noch gesperrt), ne_stop, el2_test, el2_irqsel; dann
 *          el2_gate(c, 1), ne_start, ne_unmask
 * Schluss: el2_gate(c, 0)
 */
#ifndef EL2_H
#define EL2_H
#define NE_SHM
#include "ne2000.h"

#define EL2_PSTR    0x400               /* Gate-Array                     */
#define EL2_PSPR    0x401
#define EL2_BCFR    0x403
#define EL2_PCFR    0x404
#define EL2_GACFR   0x405
#define EL2_CTRL    0x406
#define EL2_IDCFR   0x408
#define EL2_XSEL    0x02                /* eingebauter Transceiver (BNC)  */
#define EL2_EALO    0x04                /* Adress-PROM an Basis + 0       */

/* Interrupt der Karte freigeben oder sperren, Speicher bleibt an */
static void el2_gate(struct ne *c, uint8_t on)
{
    hw_wr8(c->io, EL2_GACFR, on ? 0x49 : 0xC9);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* Ports in der Reihenfolge der Bits von BCFR (80h, 40h ...) */
static const uint16_t el2_ports[8] = {
    0x300, 0x310, 0x330, 0x350, 0x250, 0x280, 0x2A0, 0x2E0
};

static uint8_t el2_look(struct ne *c, hwreg_t b)
{
    uint8_t i, k;
    for (i = 0; i < 8 && el2_ports[i] != b; i++)
        ;
    if (i == 8 || hw_rd8(b, EL2_BCFR) != 0x80 >> i)
        return 0;
    k = hw_rd8(b, EL2_PCFR);
    if (k & 0x0F || k & (k - 1))
        return 0;
    c->io = b;
    c->mphys = k == 0x80 ? 0xDC000UL : k == 0x40 ? 0xD8000UL :
               k == 0x20 ? 0xCC000UL : k == 0x10 ? 0xC8000UL : 0;
    return 1;
}

static void el2_reset(struct ne *c, uint8_t aui)
{
    c->type = aui ? 0 : EL2_XSEL;
    hw_wr8(c->io, EL2_CTRL, 0x01 | c->type);
}

static uint8_t el2_mac(struct ne *c)
{
    uint8_t i;
    hw_wr8(c->io, EL2_CTRL, c->type);
    hw_wr8(c->io, EL2_CTRL, EL2_EALO | c->type);
    for (i = 0; i < 6; i++)
        c->mac[i] = hw_rd8(c->io, i);
    hw_wr8(c->io, EL2_CTRL, c->type);
    c->w16 = c->laar = 0;
    c->msize = 0x2000;
    c->page0 = c->txpage = 0x20;
    c->first = 0x26;
    c->stop = 0x40;
    return (c->mac[0] == 0x02 && c->mac[1] == 0x60 && c->mac[2] == 0x8C) ||
           (c->mac[0] == 0x00 && c->mac[1] == 0x20 && c->mac[2] == 0xAF) ||
           (c->mac[0] == 0x00 && c->mac[1] == 0x00 && c->mac[2] == 0x62);
}

static void el2_irqsel(struct ne *c, uint8_t irq)   /* 3, 4, 5, 9; 0 = keiner */
{
    hw_wr8(c->io, EL2_IDCFR, irq == 3 ? 0x20 : irq == 4 ? 0x40 : irq == 5 ? 0x80 :
                             irq == 9 ? 0x10 : 0);
}

static void el2_on(struct ne *c)
{
    hw_wr8(c->io, EL2_PSTR, 0x20);      /* Seiten fuer DMA, unbenutzt     */
    hw_wr8(c->io, EL2_PSPR, 0x40);
    el2_irqsel(c, 0);
    el2_gate(c, 0);
}

/* Muster in den Sendepuffer schreiben und zuruecklesen */
static uint8_t el2_test(struct ne *c)
{
    HWREGS m = c->shm;
    uint8_t i, ok = 1;
    ne_wide(c, 1);
    for (i = 0; i < 64; i++)
        m[i] = i * 37 + 0x5A;
    for (i = 0; i < 64; i++)
        if (m[i] != (uint8_t)(i * 37 + 0x5A))
            ok = 0;
    ne_wide(c, 0);
    return ok;
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
