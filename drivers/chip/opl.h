/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - FM-Synthese (OPL2/OPL3 an 388h) und MIDI (MPU-401), wie sie auf den
 * meisten Tonkarten sitzen, fuer 6.x und 7.x. Regeln: hw.h.
 *
 * mpu_r vor jedem mpu_w: was hereinkommt, haelt den Interrupt fest.
 */
#ifndef OPL_H
#define OPL_H
#include "hw.h"

/* --- FM-Synthese (OPL2/OPL3) --------------------------------------------- */

/* reg ab 100h: zweite Haelfte des OPL3. Die Lesezugriffe sind die Pausen, die der
   OPL2 braucht: 3,3 us nach der Adresse, 23 us nach dem Wert */
static void opl_w(uint16_t reg, uint8_t v, uint8_t opl3)
{
    uint8_t p = reg & 0x100 ? 2 : 0, k;
    hw_wr8(0x388, p, (uint8_t)reg);
    for (k = 0; k < 6; k++)
        hw_rd8(0x388, 0);
    hw_wr8(0x388, p + 1, v);
    for (k = opl3 ? 3 : 35; k; k--)
        hw_rd8(0x388, 0);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static uint8_t opl_timer(uint16_t bank)
{
    uint8_t k, s;
    opl_w(2 | bank, 0xFF, 0);
    opl_w(4 | bank, 0x21, 0);
    for (k = 0; k < 200; k++)           /* mindestens 80 us               */
        hw_rd8(0x388, 0);
    s = hw_rd8(0x388, 0) & 0xE0;
    if (bank)
        opl_w(0x104, 0, 0);
    return s == 0xC0;
}

/* 0 = keiner, 2 = OPL2, 3 = OPL3. Zeitgeber 1 muss sich melden, wie im Handbuch
   der AdLib. Ein OPL2 dekodiert nur A0: laeuft der Zeitgeber auch ueber die zweite
   Haelfte, ist sie nur ein Spiegel (QEMU). Vorher NEW (105h) setzen, sonst leitet
   auch ein OPL3 sie auf die erste */
static uint8_t opl_detect(void)
{
    uint8_t r = 0;
    if (hw_rd8(0x388, 0) == 0xFF)       /* erst lesen */
        return 0;
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    if (hw_rd8(0x388, 0) & 0xE0)
        return 0;
    if (opl_timer(0))
        r = 2;
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    if (!r || hw_rd8(0x388, 0) & 6)
        return r;
    opl_w(0x105, 1, 0);
    if (!opl_timer(0x100))
        r = 3;
    opl_w(0x105, 0, 0);
    opl_w(4, 0x60, 0);
    opl_w(4, 0x80, 0);
    return r;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

/* alles still, Register wie nach dem Einschalten */
static void opl_reset(uint8_t opl3)
{
    uint16_t b, r;
    if (opl3)
        opl_w(0x105, 1, 1);
    for (b = 0; b < (opl3 ? 0x200U : 0x100U); b += 0x100) {
        for (r = 0xB0; r <= 0xB8; r++)
            opl_w(b | r, 0, opl3);
        for (r = 0x20; r <= 0xF5; r++)
            opl_w(b | r, r >= 0x40 && r <= 0x55 ? 0x3F : 0, opl3);
    }
    if (opl3) {
        opl_w(0x104, 0, 1);
        opl_w(0x105, 0, 1);
    }
    opl_w(1, 0, opl3);
    opl_w(8, 0, opl3);
}

/* --- MIDI (MPU-401 im UART-Betrieb) -------------------------------------- */

/* ein Byte holen; 0 = keins da */
static uint8_t mpu_r(hwreg_t io, uint8_t HWPTR v)
{
    if (hw_rd8(io, 1) & 0x80)
        return 0;
    *v = hw_rd8(io, 0);
    return 1;
}

/* ein Byte senden; 0 = nimmt gerade keins */
static uint8_t mpu_w(hwreg_t io, uint8_t v)
{
    if (hw_rd8(io, 1) & 0x40)
        return 0;
    hw_wr8(io, 0, v);
    return 1;
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static uint8_t mpu_cmd(hwreg_t io, uint8_t v)
{
    uint16_t n;
    for (n = 0; n < 30000U && hw_rd8(io, 1) & 0x40; n++)
        ;
    hw_wr8(io, 1, v);
    for (n = 0; n < 30000U; n++)
        if (!(hw_rd8(io, 1) & 0x80) && hw_rd8(io, 0) == 0xFE)
            return 1;
    return 0;
}

static uint8_t mpu_detect(hwreg_t io)
{
    if (hw_rd8(io, 1) == 0xFF)          /* erst lesen */
        return 0;
    /* im UART-Betrieb bleibt das erste FFh ohne Antwort */
    if (!mpu_cmd(io, 0xFF) && !mpu_cmd(io, 0xFF))
        return 0;
    mpu_cmd(io, 0x3F);
    return 1;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
