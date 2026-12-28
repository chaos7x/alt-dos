/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Ring-3-Teil eines Grafiktreibers (*.GDR in \DOS\SYSTEM),
 * Grafik-DDI 1.4, VORLAEUFIG (docs/DDI.md "Zweiteilige Grafiktreiber").
 *
 * Der Treiber in Ring 0 (z. B. MGA.SYS) findet die Karte, blendet ihre
 * Register ein und stellt Modi ein; das Modul zeichnet und fuehrt den
 * Mauszeiger, im Programm der Oberflaeche und ohne Kernelaufruf. Es
 * bekommt dieselben Auftraege DDI_* wie der Treiber.
 *
 * Eine NE-DLL ohne Datensegment wie die Druckmodule (include/pdi.h), hier
 * mit genau einem Codesegment ohne Verschiebungen und dem einzigen Einsprung
 * GDRENTRY (fern, pascal): die Oberflaeche liest sie selbst (gui/gdr.c).
 * Zustand nur im Arbeitsbereich des Aufrufers (work, genullt).
 *
 * Reihenfolge: DDI_INFO (ohne work), DDI_MAP mit der Antwort des Treibers
 * (regs = 0, solange die Sitzung hinten ist), DDI_SETUP, dann Auftraege.
 * DDI_SETUP und DDI_SYNC gelingen auch hinten. GDR_NOTREADY: die Sitzung ist oder war hinten,
 * der Auftrag gilt als verloren - DDI_MAP des Treibers wiederholen (bis es
 * gelingt), dessen Antwort mit DDI_MAP ans Modul geben, Zeigerform neu
 * schicken und alles neu zeichnen.
 */
#ifndef GDR_H
#define GDR_H

#pragma pack(push, 1)

#define GDR_MAX         0x8000U         /* Datei hoechstens 32 KB          */

#define GDR_OK          0
#define GDR_ERR_CMD     1               /* Auftrag oder Angabe falsch      */
#define GDR_ERR_IO      2               /* Einheit haengt                  */
#define GDR_NOTREADY    3

struct gdr_req {
    unsigned short size;
    unsigned short fn;                  /* DDI_*                           */
    unsigned short len;
    void __far    *buf;
    void __far    *work;
};
struct gdr_info {                       /* Antwort auf DDI_INFO            */
    unsigned short ver;                 /* DDI_VERSION des Moduls          */
    unsigned short size;
    unsigned short work;                /* Byte Arbeitsbereich             */
};
typedef short (__far __pascal *GDRFN)(struct gdr_req __far *r);

#pragma pack(pop)
#endif
