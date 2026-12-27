/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - Seriell-DDI 1.0: Treiber mit eigenen seriellen Anschluessen
 * (USB-seriell, Mehrfachkarten) -> COM5 bis COM9 (docs/DDI.md "Seriell")
 *
 * COM1-4 bedient der Kernel selbst (16550 im Abfragebetrieb). Ein Treiber
 * meldet jeden seiner Anschluesse mit DH_COMREG an und bekommt den
 * niedrigsten freien Namen ab COM5. Fuer Programme ist alles gleich:
 * DosOpen("COM5"), DosRead, DosWrite, FAPI_COMCTL (MODE COM5:9600,N,8,1).
 *
 * Der Kernel ruft den Einsprung fern mit DS = Daten des Treibers, ES:BX =
 * struct com_io, Rueckgabe CS_* in AX (Hilfen: drivers/usblib.h fent).
 * Immer aus einer Aufgabe, nie aus dem Interrupt: der Treiber darf
 * schlafen. Schlaeft er, kann eine zweite Aufgabe denselben Einsprung
 * rufen - dann CS_BUSY melden, der Kernel versucht es wieder. Gewartet
 * wird im Kernel: CM_READ und CM_WRITE liefern bzw. nehmen, was gerade
 * geht, und duerfen 0 Bytes melden.
 *
 * Regeln wie bei jeder DDI: version/size vorn, Neues nur hinten,
 * unbekannte Befehle mit CS_BAD beantworten. 286-tauglich.
 */
#ifndef COMDDI_H
#define COMDDI_H
#include "drv.h"

#define COM_DDI_VER     0x0100      /* 1.0                                */

#define DH_COMREG       49          /* 6.7: BX = struct com_reg (DS) -> AX =
                                       Anschluss (4 = COM5 ... 8 = COM9),
                                       FFFFh = kein Platz/ungueltig.
                                       BX = 0, CX = Anschluss: abmelden
                                       (Geraet abgezogen, vor DRV_DEINIT)
                                       -> AX = 0. Auch aus dem Nachlauf   */

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

struct com_reg {                    /* Treiber -> DH_COMREG               */
    unsigned short version;         /* COM_DDI_VER                        */
    unsigned short size;            /* sizeof(struct com_reg)             */
    unsigned short io_off;          /* ferner Einsprung: ES:BX = com_io   */
    unsigned short unit;            /* Nummer beim Treiber, kommt in
                                       com_io.unit zurueck                */
};

struct com_io {                     /* Kernel -> io_off                   */
    unsigned short version;         /* COM_DDI_VER                        */
    unsigned short size;
    unsigned short unit;
    unsigned short cmd;             /* CM_*                               */
    unsigned short off, sel;        /* CM_READ/CM_WRITE: Daten            */
    unsigned short len;             /*                   hoechstens       */
    unsigned short count;           /* <- uebertragen                     */
    unsigned long  baud;            /* CM_SET ->, CM_STAT <-              */
    unsigned char  lcr;             /* ebenso, wie das UART-Register (Bits
                                       0-1 Datenbits-5, 2 zwei Stoppbits,
                                       3-5 Paritaet, seit 6.8 6 Break:
                                       Treiber, die es nicht kennen,
                                       uebergehen das Bit)                */
    unsigned char  mcr;             /* CM_SET: Bit 0 DTR, Bit 1 RTS       */
    unsigned char  lsr;             /* CM_STAT <-, wie die UART-Register: */
    unsigned char  msr;             /* LSR Bit 0 Daten da, 1 Ueberlauf,
                                       5 Senden moeglich; MSR Bits 4-7 CTS,
                                       DSR, RI, DCD                       */
};

#pragma pack(pop)

#define CM_READ         1           /* Empfangenes abholen, nicht warten  */
#define CM_WRITE        2           /* senden, was gerade geht            */
#define CM_SET          3           /* baud, lcr, mcr                     */
#define CM_STAT         4           /* baud, lcr, lsr, msr                */

#define CS_OK           0
#define CS_BAD          1           /* unbekannter Befehl, Einstellung kann
                                       der Anschluss nicht                */
#define CS_BUSY         2           /* belegt, gleich nochmal             */
#define CS_GONE         3           /* abgezogen/gestoert                 */

#endif
