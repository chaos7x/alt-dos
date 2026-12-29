/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - schraege Linie fuer die Grafikkerne mga.h, s3v.h, m64.h, w32.h.
 * Regeln fuer Kerne: hw.h.
 *
 * Eine Linie sind n Punkte ab x, y. Je Schritt geht es einen Punkt in der
 * Hauptrichtung weiter und e waechst um ai; wird e groesser als 0, geht es
 * auch in der Nebenrichtung einen Punkt weiter und e sinkt um ad. ad ist die
 * doppelte Strecke in der Hauptrichtung, ai die in der Nebenrichtung (beide
 * gerade, 0 < ai <= ad), e liegt ueber -ad und ist hoechstens 0. Weil der
 * Aufrufer e vorgibt, beginnt eine beschnittene Linie genau dort, wo sie auch
 * unbeschnitten verlaeuft, und der Gleichstand liegt bei ihm.
 */
#ifndef LINE_H
#define LINE_H
#include "hw.h"

#define LN_YMAJ     2                   /* fl: Hauptrichtung y (Werte wie
                                           DDLF_* in fapi_abi.h)          */
#define LN_LEFT     4                   /* nach links                     */
#define LN_UP       8                   /* nach oben                      */

struct hw_line {
    uint16_t x, y, n;
    int16_t e;
    uint16_t ai, ad;
    uint8_t fl;
    uint16_t m, r;                      /* line_end                       */
};

/* Schritte in der Nebenrichtung bis zum letzten Punkt (m) und was von der
   Rechnung uebrig bleibt (r) -> 1, 0 = Angaben passen nicht */
static int line_end(struct hw_line HWPTR l)
{
    uint32_t t;
    if (!l->n || !l->ai || l->ai > l->ad || (l->ai | l->ad) & 1 || l->ad > 0x7FFE ||
        l->e > 0 || l->e <= -(int16_t)l->ad || l->n > 0x7FFF)
        return 0;
    t = hw_mul16(l->n - 1, l->ai) + (uint16_t)(l->e + (int16_t)(l->ad - 1));
    t = hw_div16(t, l->ad);
    l->m = (uint16_t)t;
    l->r = (uint16_t)(t >> 16);
    return 1;
}

/* dasselbe, und die Linie muss ganz in w x h liegen */
static int line_in(struct hw_line HWPTR l, uint16_t w, uint16_t h)
{
    uint16_t a, b;
    if (l->x >= w || l->y >= h || !line_end(l))
        return 0;
    a = l->fl & LN_YMAJ ? l->m : l->n - 1;
    b = l->fl & LN_YMAJ ? l->n - 1 : l->m;
    return a <= (l->fl & LN_LEFT ? l->x : w - 1 - l->x) &&
           b <= (l->fl & LN_UP ? l->y : h - 1 - l->y);
}

/* z / d als Bruchteil von 2^32, z < d */
static uint32_t line_frac(uint16_t z, uint16_t d)
{
    uint32_t t = hw_div16((uint32_t)z << 16, d);
    uint32_t v = t << 16;
    t = hw_div16(t & 0xFFFF0000UL, d);
    return v | (uint16_t)t;
}

#endif
