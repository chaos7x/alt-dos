/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Western Digital/SMC WD8003 und WD8013 ("SMC Elite",
 * ISA, 8 und 16 Bit): DP8390 mit gemeinsamem Speicher, gemeinsam fuer 5.x,
 * 6.x und 7.x. Nur 286-Befehle. Betrieb wie ne2000.h, hier nur Suche und
 * Einrichten.
 *
 * Suche:   wd_probe(c, basis) liest nur; danach mac, type; mphys aendern,
 *          wenn der Benutzer eine Adresse nennt
 * Start:   wd_reset, 10 ms warten, wd_map; Fenster mphys/msize einblenden,
 *          shm setzen; wd_empty (noch aus: alles FFh?), wd_on, wd_test;
 *          dann ne_start/ne_unmask
 * Schluss: wd_off
 * Nachschlagewerk: Datenblatt WD83C583/WD83C690.
 */
#ifndef WD8003_H
#define WD8003_H
#define NE_SHM
#include "ne2000.h"

#define WD_NIC      0x10                /* DP8390 dahinter                */
#define WD_MSR      0x00                /* A13-A18, MENB, RST             */
#define WD_ICR      0x01                /* Bit 0: 16-Bit-Steckplatz       */
#define WD_IRR      0x04                /* Bit 7: Interrupt ein           */
#define WD_PROM     0x08
#define WD_BASE(c)  ((c)->io - WD_NIC)

static void wd_off(struct ne *c)        /* Speicher aus dem Adressraum    */
{
    hw_wr8(WD_BASE(c), WD_MSR, (c->mphys >> 13) & 0x3F);
    ne_wide(c, 0);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* Adress-PROM: Summe der acht Bytes FFh, Typ und Adresse plausibel */
static uint8_t wd_probe(struct ne *c, hwreg_t b)
{
    uint8_t i, sum = 0, k;
    c->io = b + WD_NIC;
    for (i = 0; i < 8; i++) {
        k = hw_rd8(b, WD_PROM + i);
        sum += k;
        if (i < 6)
            c->mac[i] = k;
        else if (i == 6)
            c->type = k;
    }
    if (sum != 0xFF || c->type == 0 || c->type == 0xFF || (c->mac[0] & 1) ||
        !(c->mac[0] | c->mac[1] | c->mac[2]))
        return 0;
    k = hw_rd8(c->io, NE_CR);           /* dahinter ein DP8390?           */
    if (k == 0xFF || (k & 3) == 3)
        return 0;
    k = c->type & 0x3F;
    c->w16 = (k == 0x05 || (k >= 0x26 && k <= 0x2C)) && (hw_rd8(b, WD_ICR) & 1);
    /* Karten mit Schnittstellenchip melden ihre Adresse selbst */
    c->mphys = c->type & 0x20 ?
        0x80000UL | (uint32_t)(hw_rd8(b, WD_MSR) & 0x3F) << 13 : 0xD0000UL;
    return 1;
}

static void wd_reset(struct ne *c)
{
    hw_wr8(WD_BASE(c), WD_MSR, 0x80);
}

static void wd_map(struct ne *c)        /* w16 und mphys stehen fest      */
{
    c->msize = c->w16 ? 0x4000 : 0x2000;
    c->laar = c->w16 ? 0x40 | (uint8_t)(c->mphys >> 19) : 0;
    c->page0 = c->txpage = 0;
    c->first = 6;
    c->stop = c->msize >> 8;
    wd_off(c);
}

static uint8_t wd_empty(struct ne *c)
{
    HWREGS m = c->shm;
    uint16_t i;
    for (i = 0; i < 256; i++)
        if (m[i] != 0xFF)
            return 0;
    return 1;
}

static void wd_on(struct ne *c)
{
    uint8_t k = c->type & 0x3F;
    hw_wr8(WD_BASE(c), WD_MSR, 0x40 | ((c->mphys >> 13) & 0x3F));
    if (k >= 0x20 || k == 0x05)         /* der alte WD8003E hat keins     */
        hw_wr8(WD_BASE(c), WD_IRR, hw_rd8(WD_BASE(c), WD_IRR) | 0x80);
}

/* Muster in den Sendepuffer schreiben und zuruecklesen */
static uint8_t wd_test(struct ne *c)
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
