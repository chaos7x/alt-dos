/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - IDE-Platten und Flash-Karten, die Busmaster-DMA melden, damit aber
 * falsche Daten liefern oder haengen: nur mit PIO benutzen. Kartenkern fuer
 * 5.x, 6.x und 7.x (Regeln in hw.h).
 *
 * Welche das sind, ist nachgelesen in der Liste von Linux 6.12
 * (drivers/ata/libata-core.c, Eintraege NODMA); CD- und Bandlaufwerke daraus
 * fehlen hier, weil die Treiber sie nicht mit DMA betreiben.
 */
#ifndef ATABAD_H
#define ATABAD_H
#include "hw.h"

/* Modell wie in IDENTIFY ohne Leerzeichen am Ende, "*" = beliebig weiter,
   nach "|" der Stand der Firmware, wenn nur dieser betroffen ist */
static const char atabad[] =
    "WDC AC11000H\n" "WDC AC22100H\n" "WDC AC32500H\n" "WDC AC33100H\n"
    "WDC AC31600H\n" "WDC AC32100H|24.09P07\n" "WDC AC23200L|21.10N21\n"
    "SanDisk SDP3B\n" "SanDisk SDP3B-64\n" " 2GB ATA Flash Disk|ADMA428M\n"
    "VRFDFC22048UCHC-TE*\n";

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
/* Zeichen n des Textes ab Wort w (je Wort zuerst das obere Byte) */
static uint8_t atabad_c(const uint16_t HWPTR id, uint16_t w, uint16_t n)
{
    return (uint8_t)(n & 1 ? id[w + (n >> 1)] : id[w + (n >> 1)] >> 8);
}

/* Steht die Platte mit diesem IDENTIFY auf der Liste? */
static uint8_t ata_baddma(const uint16_t HWPTR id)
{
    uint16_t p = 0, w, n, len, k;
    uint8_t ok;
    while (atabad[p]) {
        ok = 1;
        for (k = 0; k < 2; k++) {
            w = k ? 23 : 27;
            len = k ? 8 : 40;
            for (n = 0; n < len && atabad[p] != '\n' && atabad[p] != '|' && atabad[p] != '*'; n++, p++)
                if ((uint8_t)atabad[p] != atabad_c(id, w, n))
                    ok = 0;
            if (atabad[p] == '*')
                p++;
            else
                for (; n < len; n++)            /* danach nur Leerzeichen     */
                    if (atabad_c(id, w, n) != ' ' && atabad_c(id, w, n))
                        ok = 0;
            if (atabad[p] != '|')
                break;
            p++;
        }
        if (ok)
            return 1;
        p++;                                    /* Zeilenende                 */
    }
    return 0;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif
#endif
