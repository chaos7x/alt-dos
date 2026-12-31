/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - DMA der ISA-Karten (8237): Kanaele 0-3 Bytes, 5-7 Worte. Fuer die
 * Tonkerne sb.h, ess.h, pas16.h, wss.h und gus.h. Regeln: hw.h.
 *
 * Der Puffer liegt unter 16 MB und in einem Stueck, das keine 64-KB-Grenze
 * schneidet. Alles mit gesperrten Interrupts: das Flipflop teilen sich die
 * Kanaele eines 8237 (Diskette).
 */
#ifndef ISADMA_H
#define ISADMA_H
#include "hw.h"

/* Betriebsart: Ring (von selbst von vorn) oder ein Stueck */
#define IDMA_PLAY   0x58
#define IDMA_REC    0x54
#define IDMA_PLAY1  0x48
#define IDMA_REC1   0x44

static uint8_t isadma_page(uint8_t ch)
{
    switch (ch) {
    case 0:  return 0x87;
    case 1:  return 0x83;
    case 2:  return 0x81;
    case 3:  return 0x82;
    case 5:  return 0x8B;
    case 6:  return 0x89;
    default: return 0x8A;
    }
}

/* n = Laenge - 1 in Byte */
static void isadma_go(uint8_t ch, uint32_t phys, uint16_t n, uint8_t mode)
{
    uint8_t k = ch & 3;
    uint16_t a = (uint16_t)phys;
    if (ch >= 4) {                      /* Worte, 128 KB je Seite         */
        a = (uint16_t)(phys >> 1);
        n >>= 1;
        hw_wr8(0xD4, 0, 4 | k);
        hw_wr8(0xD8, 0, 0);
        hw_wr8(0xD6, 0, mode | k);
        hw_wr8(0xC0, k * 4, (uint8_t)a);
        hw_wr8(0xC0, k * 4, (uint8_t)(a >> 8));
        hw_wr8(0, isadma_page(ch), (uint8_t)(phys >> 16) & 0xFE);
        hw_wr8(0xC2, k * 4, (uint8_t)n);
        hw_wr8(0xC2, k * 4, (uint8_t)(n >> 8));
        hw_wr8(0xD4, 0, k);
    } else {
        hw_wr8(0x0A, 0, 4 | k);
        hw_wr8(0x0C, 0, 0);
        hw_wr8(0x0B, 0, mode | k);
        hw_wr8(0, k * 2, (uint8_t)a);
        hw_wr8(0, k * 2, (uint8_t)(a >> 8));
        hw_wr8(0, isadma_page(ch), (uint8_t)(phys >> 16));
        hw_wr8(1, k * 2, (uint8_t)n);
        hw_wr8(1, k * 2, (uint8_t)(n >> 8));
        hw_wr8(0x0A, 0, k);
    }
}

static void isadma_stop(uint8_t ch)
{
    hw_wr8(ch >= 4 ? 0xD4 : 0x0A, 0, 4 | (ch & 3));
}

/* Stelle im Ring aus len + 1 Byte. Zwischen den beiden Haelften zaehlt der 8237
   weiter: zweimal lesen, bis die obere gleich bleibt */
static uint16_t isadma_pos(uint8_t ch, uint16_t len)
{
    uint8_t k = ch & 3, i;
    uint16_t a, b = 0;
    for (i = 0; i < 4; i++) {
        hw_wr8(ch >= 4 ? 0xD8 : 0x0C, 0, 0);
        a = hw_rd8(ch >= 4 ? 0xC2 : 1, ch >= 4 ? k * 4 : k * 2);
        a |= (uint16_t)((uint16_t)hw_rd8(ch >= 4 ? 0xC2 : 1, ch >= 4 ? k * 4 : k * 2) << 8);
        if (i && (a >> 8) == (b >> 8))
            break;
        b = a;
    }
    if (ch >= 4)
        a = (uint16_t)(a << 1 | 1);     /* FFFFh = einmal herum: gibt 0   */
    a = (uint16_t)(len - a);
    return a > len ? 0 : a;
}

/* Kaskadenbetrieb fuer Karten, die selbst Busmaster sind; on 0 = Kanal aus */
static void isadma_casc(uint8_t ch, uint8_t on)
{
    if (ch >= 4) {
        if (on)
            hw_wr8(0xD6, 0, 0xC0 | (ch & 3));
        hw_wr8(0xD4, 0, (on ? 0 : 4) | (ch & 3));
    } else {
        if (on)
            hw_wr8(0x0B, 0, 0xC0 | ch);
        hw_wr8(0x0A, 0, (on ? 0 : 4) | ch);
    }
}

#endif
