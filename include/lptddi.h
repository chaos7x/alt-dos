/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Drucker-DDI 1.0: Treiber mit eigenen Druckeranschluessen
 * (USB-Drucker) -> LPT1 bis LPT3 (docs/DDI.md "Druckeranschluesse")
 *
 * Parallelanschluesse bedient der Kernel selbst (lpt_write). Ein Treiber
 * meldet jeden seiner Drucker mit DH_LPTREG an und bekommt den ersten
 * Namen ohne Parallelanschluss, auf Wunsch auch einen bestimmten - der
 * geht dann vor. Fuer Programme ist alles gleich: COPY BRIEF.PCL LPT2,
 * PRINT, MODE LPT2, die Oberflaeche und die DOS-Box. NET USE LPTn geht
 * wie beim Parallelanschluss vor.
 *
 * Der Kernel ruft den Einsprung fern mit DS = Daten des Treibers, ES:BX =
 * struct lpt_io, Rueckgabe LS_* in AX. Immer aus einer Aufgabe, nie aus
 * dem Interrupt: der Treiber darf schlafen. Schlaeft er, kann eine zweite
 * Aufgabe denselben Einsprung rufen - dann LS_BUSY melden, der Kernel
 * versucht es wieder. Gewartet wird im Kernel: LM_WRITE nimmt, was gerade
 * geht, und darf 0 Bytes melden.
 *
 * Regeln wie bei jeder DDI: version/size vorn, Neues nur hinten,
 * unbekannte Befehle mit LS_BAD beantworten. 286-tauglich.
 */
#ifndef LPTDDI_H
#define LPTDDI_H
#include "drv.h"

#define LPT_DDI_VER     0x0100      /* 1.0                                */

#define DH_LPTREG       53          /* 6.9: BX = struct lpt_reg (DS) -> AX =
                                       Anschluss (0 = LPT1 ... 2 = LPT3),
                                       FFFFh = kein Platz/ungueltig.
                                       BX = 0, CX = Anschluss: abmelden
                                       (Drucker abgezogen, vor DRV_DEINIT)
                                       -> AX = 0. Auch aus dem Nachlauf   */

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

struct lpt_reg {                    /* Treiber -> DH_LPTREG               */
    unsigned short version;         /* LPT_DDI_VER                        */
    unsigned short size;            /* sizeof(struct lpt_reg)             */
    unsigned short io_off;          /* ferner Einsprung: ES:BX = lpt_io   */
    unsigned short unit;            /* Nummer beim Treiber, kommt in
                                       lpt_io.unit zurueck                */
    unsigned short want;            /* 0 = erster freier Name, 1-3 = genau
                                       LPTn, auch vor einem
                                       Parallelanschluss                  */
};

struct lpt_io {                     /* Kernel -> io_off                   */
    unsigned short version;         /* LPT_DDI_VER                        */
    unsigned short size;
    unsigned short unit;
    unsigned short cmd;             /* LM_*                               */
    unsigned short off, sel;        /* LM_WRITE: Daten                    */
    unsigned short len;             /*           hoechstens               */
    unsigned short count;           /* <- angenommen                      */
    unsigned short stat;            /* LM_STAT <-, Bits wie das Statusregister
                                       des Parallelanschlusses: 3 kein
                                       Fehler, 4 angewaehlt, 5 kein Papier,
                                       7 nimmt Daten                      */
};

#pragma pack(pop)

#define LM_WRITE        1           /* drucken, was gerade geht           */
#define LM_STAT         2           /* stat                               */
#define LM_CLOSE        3           /* ein Programm ist fertig: gesammelte
                                       Daten hinausgeben                  */

#define LS_OK           0
#define LS_BAD          1           /* unbekannter Befehl                 */
#define LS_BUSY         2           /* belegt, gleich nochmal             */
#define LS_GONE         3           /* abgezogen/gestoert                 */
#define LS_OFFLINE      4           /* Papier fehlt, Drucker meldet Fehler:
                                       der Kernel wartet nicht weiter     */

#endif
