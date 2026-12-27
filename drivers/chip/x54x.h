/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - was AHA-154x und BusLogic MultiMaster gemeinsam haben: Register
 * und Befehle an die Karte (Byte fuer Byte ueber den Datenport). Teil der
 * Kerne aha154x.h und buslogic.h, gemeinsam fuer 5.x, 6.x und 7.x; Regeln
 * hw.h, Auftraege scsi.h.
 *
 * Ablauf der Huelle beim Einrichten:
 *   io setzen; x5_look (liest nur), x5_reset, warten bis x5_ready
 *   (hoechstens 5 s), dann ..._info und ..._setup des Kerns. Die fragen
 *   die Karte und duerfen dabei einige Millisekunden dauern.
 */
#ifndef X54X_H
#define X54X_H
#include "scsi.h"

struct x54 {
    hwreg_t  io;                        /* von der Huelle, 4 Ports        */
    char     model[6];                  /* BusLogic: "958D", leer = nicht
                                           im NVRAM                       */
    char     fw[5];                     /* Firmware: Haupt, Neben, bei
                                           BusLogic dritte Stelle und
                                           Buchstabe                      */
    uint8_t  board;                     /* Board-ID, Adaptec: 'A'..'F'    */
    uint8_t  bl;                        /* 1 = BusLogic                   */
    uint8_t  host, irq;                 /* eigene ID, IRQ (0 = keiner)    */
    uint8_t  dma;                       /* ISA: Kanaele, je ein Bit       */
    /* intern */
    volatile uint8_t cmdc;              /* Befehl fertig, vom IRQ gesehen */
};

/* Register */
#define X5_CTRL     0x00                /* schreiben                      */
#define X5_STAT     0x00                /* lesen                          */
#define X5_DATA     0x01
#define X5_INTR     0x02

#define X5C_SRST    0x40                /* Soft-Reset                     */
#define X5C_IRST    0x20                /* Interrupt quittieren           */
#define X5S_TEST    0x80                /* Selbsttest laeuft              */
#define X5S_DIAGF   0x40                /* und durchgefallen              */
#define X5S_INIT    0x20                /* Mailbox noch nicht eingerichtet */
#define X5S_IDLE    0x10
#define X5S_CDF     0x08                /* Befehlsregister noch voll      */
#define X5S_DF      0x04                /* Antwortbyte bereit             */
#define X5S_INVD    0x01                /* Befehl abgelehnt               */
#define X5I_HACC    0x04                /* Befehl abgeschlossen           */
#define X5I_ANY     0x80

#define X5B_START   0x02                /* Ausgangs-Mailbox ansehen       */
#define X5B_BOARD   0x04                /* Board-ID, Optionen, Firmware   */
#define X5B_CONFIG  0x0B                /* DMA, IRQ, eigene ID            */
#define X5B_FW3     0x84                /* nur BusLogic                   */
#define X5B_FW4     0x85
#define X5B_MODEL   0x8B

/* Schranke der Warteschleifen: je Durchgang mindestens ein Portzugriff,
   am ISA-Bus rund 1 us, am PCI-Bus ein Drittel davon */
#define X5_SPIN     300000UL

static uint8_t x5_out(struct x54 *c, uint8_t b)     /* 1 = ok             */
{
    uint32_t k;
    for (k = 0; hw_rd8(c->io, X5_STAT) & X5S_CDF; k++)
        if (k >= X5_SPIN)
            return 0;
    hw_wr8(c->io, X5_DATA, b);
    return 1;
}

/* Interrupt quittieren. 0 = nicht unserer */
static uint8_t x5_irq(struct x54 *c)
{
    uint8_t i = hw_rd8(c->io, X5_INTR);
    if (i == 0xFF || !(i & X5I_ANY))
        return 0;
    if (i & X5I_HACC)
        c->cmdc = 1;
    hw_wr8(c->io, X5_CTRL, X5C_IRST);
    return i;
}

static uint8_t x5_fin(struct x54 *c)    /* Karte meldet "Befehl fertig"   */
{
    return c->cmdc || (hw_rd8(c->io, X5_INTR) & X5I_HACC);
}

static void x5_reset(struct x54 *c)     /* setzt auch den Bus zurueck     */
{
    hw_wr8(c->io, X5_CTRL, X5C_SRST);
    c->cmdc = 0;
}

/* 0 = Selbsttest laeuft noch, 1 = bereit, 2 = durchgefallen */
static uint8_t x5_ready(struct x54 *c)
{
    uint8_t s = hw_rd8(c->io, X5_STAT);
    if ((s & X5S_TEST) || (s & (X5S_IDLE | X5S_INIT)) != (X5S_IDLE | X5S_INIT))
        return 0;
    return s & X5S_DIAGF ? 2 : 1;
}

static uint8_t x5_end(struct x54 *c)    /* Befehl abschliessen, 1 = ok    */
{
    uint32_t k;
    for (k = 0; !x5_fin(c); k++)
        if (k >= X5_SPIN)
            return 0;
    hw_wr8(c->io, X5_CTRL, X5C_IRST);
    c->cmdc = 0;
    return !(hw_rd8(c->io, X5_STAT) & X5S_INVD);
}

static uint8_t x5_in(struct x54 *c)     /* Antwortbyte, 0 = keins         */
{
    uint32_t k;
    for (k = 0; !(hw_rd8(c->io, X5_STAT) & X5S_DF); k++)
        if (x5_fin(c) || k >= X5_SPIN)              /* abgelehnt          */
            return 0;
    return hw_rd8(c->io, X5_DATA);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* koennte sie es sein? Liest nur: die Bits 4-6 im Interrupt-Register sind
   immer 0, ein leerer Port oder ein MPU-401 (330h!) liefert dort FFh */
static uint8_t x5_look(struct x54 *c)
{
    uint8_t s = hw_rd8(c->io, X5_STAT);
    return s != 0xFF && !(s & 0x02) && !(hw_rd8(c->io, X5_INTR) & 0x70);
}

static char x5_ask(struct x54 *c, uint8_t cmd)  /* ein Zeichen, 0 = nichts */
{
    uint8_t v;
    if (!x5_out(c, cmd))
        return 0;
    v = x5_in(c);
    (void)x5_end(c);
    return v > ' ' && v < 127 ? (char)v : 0;
}

/* Wer ist es? Die Board-ID unterscheidet Adaptec und BusLogic nicht,
   Befehl 8Bh kennt nur BusLogic. Ein Adaptec lehnt ihn sofort ab; das
   Laengenbyte darf dann nicht mehr folgen, es gaelte als naechster Befehl */
static void x5_info(struct x54 *c)
{
    uint32_t k;
    uint8_t v, n = 0, i;

    c->bl = 0;
    if (x5_out(c, X5B_MODEL)) {
        for (k = 0; k < 40000UL && !(hw_rd8(c->io, X5_INTR) & X5I_HACC); k++)
            ;
        if (hw_rd8(c->io, X5_INTR) & X5I_HACC)
            hw_wr8(c->io, X5_CTRL, X5C_IRST);
        else {
            c->bl = x5_out(c, 5);
            for (i = 0; i < 5; i++) {
                v = x5_in(c);
                if (v > ' ' && v < 127)
                    c->model[n++] = (char)v;
            }
            (void)x5_end(c);
        }
    }
    c->model[n] = 0;
    if (x5_out(c, X5B_BOARD)) {
        c->board = x5_in(c);
        (void)x5_in(c);
        c->fw[0] = (char)x5_in(c);
        c->fw[1] = (char)x5_in(c);
        (void)x5_end(c);
    }
    c->fw[2] = c->fw[3] = c->fw[4] = 0;
    if (c->bl) {
        c->fw[2] = x5_ask(c, X5B_FW3);
        if (c->fw[2])
            c->fw[3] = x5_ask(c, X5B_FW4);
    }
    c->host = 7;
    c->irq = c->dma = 0;
    if (x5_out(c, X5B_CONFIG)) {
        c->dma = x5_in(c);
        v = x5_in(c);                   /* Bit 0-3: IRQ 9-12, 5/6: 14/15  */
        c->host = x5_in(c) & 15;
        (void)x5_end(c);
        for (n = 0; n < 7; n++)
            if ((v & (1 << n)) && n != 4)
                c->irq = 9 + n;
    }
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
