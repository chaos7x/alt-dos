/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - EISA-Karten finden (Treiber mit EISA-Hardware). Bindet
 * drvlib.h ein. Nur 286-Befehle; ohne DH_PHYSMAP (5.x) gibt es keine.
 *
 * Jeder Steckplatz 1-15 hat die Ports z000h-zFFFh (z = Nummer), die
 * Kennung steht bei zC80h-zC83h: drei Buchstaben zu 5 Bit, dann Produkt
 * und Ausgabe. Auf ISA-Rechnern laegen dort Spiegel anderer Ports, daher
 * erst "EISA" im BIOS (F000:FFD9) pruefen.
 */
#ifndef EISA_H
#define EISA_H
#include "drvlib.h"

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int eisa_bus(void)
{
    unsigned s = devhlp(DH_PHYSMAP, 0x000F, 0x1000, 0xF000);
    const unsigned char __far *p = MK_FP(s, 0xFD9);
    int r;
    if (!s || s == 0xFFFF)
        return 0;
    r = p[0] == 'E' && p[1] == 'I' && p[2] == 'S' && p[3] == 'A';
    devhlp(DH_PHYSFREE, 0, s, 0);
    return r;
}

/* Kennung der Karte in Platz slot (Bytes zC80h-zC83h, das erste oben),
   0 = leer. Vorher FFh schreiben: so antwortet ein leerer Platz sicher */
static unsigned long eisa_id(unsigned slot)
{
    unsigned p = (slot << 12) | 0xC80, a, b;
    outp(p, 0xFF);
    a = inp(p) << 8;
    a |= inp(p + 1);
    b = inp(p + 2) << 8;
    b |= inp(p + 3);
    if (a & 0x8000)                     /* Bit 7 ist bei Karten 0        */
        return 0;
    return ((unsigned long)a << 16) | b;
}

/* Interruptleitung pegelgesteuert? (ELCR 4D0h/4D1h, das EISA-BIOS stellt
   sie nach der Einrichtung) */
static int eisa_level(unsigned irq)
{
    return (inp(irq < 8 ? 0x4D0 : 0x4D1) >> (irq & 7)) & 1;
}
#pragma code_seg("_TEXT", "CODE")

#endif
