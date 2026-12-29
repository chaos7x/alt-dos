/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - gemeinsamer Schnitt der ISA-Tonkerne ess.h, pas16.h, wss.h und
 * gus.h (6.x, 7.x). Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Der Ring besteht aus nseg Abschnitten (Zweierpotenz) und laeuft von selbst
 * um; nach jedem Abschnitt kommt ein Interrupt. Wiedergabe und Aufnahme
 * schliessen sich aus. Mit xx = Karte:
 *
 *   io; xx_there (liest erst); irq, dma waehlen; xx_setup, auch nach dem Schlaf
 *   Start:     phys, len, seg, nseg, rate, ch, b16, rec, div; xx_start
 *   Interrupt: xx_irq != 0: ein Abschnitt ist fertig (GUS: siehe dort)
 *   Ende:      xx_stop
 *   Regler:    xx_mixer wie sb_mixer (sb.h)
 *
 * Alle Aufrufe ab xx_setup mit gesperrten Interrupts. div und was sonst eine
 * lange Division braucht, rechnet die Huelle: div = gerundet xx_clock / rate,
 * die wirkliche Rate ist xx_clock / div.
 */
#ifndef ISASND_H
#define ISASND_H
#include "hw.h"
#include "isadma.h"

struct isnd {
    hwreg_t  io;
    uint32_t phys;                      /* Ring                           */
    uint16_t len, seg;                  /* Ring - 1, Abschnitt - 1 (Byte) */
    uint8_t  nseg;
    uint16_t rate;                      /* Rahmen je Sekunde              */
    uint8_t  ch, b16;
    uint8_t  rec;                       /* 1 = aufnehmen                  */
    uint16_t div;
    uint8_t  irq, dma;
};

/* 0-100 -> 0-max und zurueck */
static uint8_t isnd_to(uint8_t v, uint8_t max)
{
    return (uint8_t)(((v > 100 ? 100 : v) * (uint16_t)max + 50) / 100);
}
static uint8_t isnd_of(uint8_t x, uint8_t max)
{
    return (uint8_t)((x * 100U + max / 2) / max);
}

#endif
