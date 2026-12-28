/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern NCR/Symbios 53C8xx (810 bis 896, in QEMU der LSI
 * 53C895A), gemeinsam fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h,
 * Auftraege: scsi.h.
 *
 * Der SCRIPTS-Prozessor der Karte arbeitet ein kleines Programm aus dem
 * DMA-Puffer ab: Ziel mit ATN auswaehlen, IDENTIFY (80h: LUN 0, ohne
 * Trennen - SCSI-2 verlangt es, und QEMU geht nach der Auswahl immer in
 * MSG OUT), dann je nach Phase Befehl, Daten, Status und Meldungen, am
 * Ende ein SCRIPTS-Interrupt. QEMU trennt trotz 80h vor den Daten, dafuer
 * wartet das Programm auf die Wiederauswahl; mitten in den Daten trennt
 * niemand. Liefert das Ziel weniger Daten als erwartet, meldet der Chip
 * einen Phasenfehler, und das Programm geht bei Status weiter. QEMU laesst
 * auch Befehle ohne Daten (SYNCHRONIZE CACHE) so lange in DATA IN stehen,
 * bis sie fertig sind: dort nimmt es Bytes ins Leere ab. Asynchron, 8 Bit.
 * Hervorgegangen aus NCR8XX.SYS.
 *
 * Ablauf der Huelle:
 *   io, mem, phys, host setzen; nc_reset
 *   Interrupt:  if (nc_irq(c)) Wartenden wecken
 *   Auftrag:    nc_go; warten bis nc_done (mit gesperrtem Interrupt
 *               rufen; es sieht auch ohne Interrupt selbst nach); Frist
 *               um: nc_busreset. Den Sense holt die Huelle. Steht danach
 *               brst: eine Sekunde warten und loeschen
 */
#ifndef NCR8XX_H
#define NCR8XX_H
#include "scsi.h"

#define NC_OPS      (31 + SCSI_SEGS)    /* Befehle des Programms          */

struct nc_mem {                         /* DMA-Puffer, auf 4 Byte         */
    uint32_t scr[2 * NC_OPS];
    uint8_t  cdb[12];
    uint8_t  stat, msg, ident, pad;
};

struct ncr {
    /* von der Huelle */
    hwreg_t  io;
    volatile struct nc_mem HWPTR mem;
    uint32_t phys;                      /* seine physische Adresse        */
    uint8_t  host;                      /* eigene ID, meist 7             */
    uint8_t  nopar;                     /* 1 = Paritaet nicht pruefen     */
    /* Ergebnis */
    uint8_t  brst;                      /* der Bus wurde zurueckgesetzt:
                                           den Geraeten eine Sekunde lassen,
                                           dann loeschen                  */
    /* intern: Meldungen des Chips, gesammelt */
    volatile uint8_t done, ds, s0, s1;
    volatile uint16_t code;
    uint8_t  cut;                       /* Ziel lieferte weniger          */
};

/* Register */
#define NC_SCNTL0   0x00
#define NC_SCNTL1   0x01
#define NC_SCID     0x04
#define NC_SXFER    0x05
#define NC_DSTAT    0x0C
#define NC_ISTAT    0x14
#define NC_CTEST3   0x1B
#define NC_DSP      0x2C
#define NC_DSPS     0x30
#define NC_DIEN     0x39
#define NC_SIEN0    0x40
#define NC_SIEN1    0x41
#define NC_SIST0    0x42
#define NC_SIST1    0x43
#define NC_STIME0   0x48
#define NC_RESPID   0x4A
#define NC_STEST3   0x4F

#define NCI_SRST    0x40                /* ISTAT: Chip zuruecksetzen      */
#define NCI_SIP     0x02
#define NCI_DIP     0x01
#define NCD_SIR     0x04                /* DSTAT: SCRIPTS-Interrupt       */
#define NCS_MA      0x80                /* SIST0: andere Phase als erwartet */
#define NCS_STO     0x04                /* SIST1: Auswahl ohne Antwort    */

static void nc_reset(struct ncr *c)     /* nur den Chip, nicht den Bus    */
{
    uint8_t k;
    hw_wr8(c->io, NC_ISTAT, NCI_SRST);
    for (k = 0; k < 100; k++)           /* rund 100 us (Port 80h)         */
        (void)hw_rd8(0, 0x80);
    hw_wr8(c->io, NC_ISTAT, 0);
    /* volle Arbitrierung; Paritaet pruefen und dem Ziel per ATN melden:
       ohne das gelangen umgekippte Bits vom Kabel unbemerkt in den Speicher */
    hw_wr8(c->io, NC_SCNTL0, c->nopar ? 0xC0 : 0xCA);
    hw_wr8(c->io, NC_SCID, c->host);
    hw_wr8(c->io, NC_RESPID, 1 << c->host);
    hw_wr8(c->io, NC_STIME0, 0x0C);     /* Auswahlfrist rund 100 ms       */
    hw_wr8(c->io, NC_SXFER, 0);         /* asynchron                      */
    hw_wr8(c->io, NC_SIEN0, 0x8F);      /* Phasenfehler, Fehler, Abbruch,
                                           Reset, Paritaet                */
    hw_wr8(c->io, NC_SIEN1, NCS_STO);
    hw_wr8(c->io, NC_DIEN, 0x7D);       /* SCRIPTS-Interrupt, Fehler      */
    (void)hw_rd8(c->io, NC_DSTAT);      /* alte Meldungen abholen         */
    (void)hw_rd8(c->io, NC_SIST0);
    (void)hw_rd8(c->io, NC_SIST1);
}

/* dazu den Bus: ein Ziel, das nach Fristablauf oder mitten im Auftrag noch
   verbunden ist, gibt ihn sonst nicht frei. RST mindestens 25 us */
static void nc_busreset(struct ncr *c)
{
    uint8_t k;
    hw_wr8(c->io, NC_SIEN0, 0);
    hw_wr8(c->io, NC_ISTAT, NCI_SRST);
    for (k = 0; k < 20; k++)
        (void)hw_rd8(0, 0x80);
    hw_wr8(c->io, NC_ISTAT, 0);
    hw_wr8(c->io, NC_SIEN0, 0);
    hw_wr8(c->io, NC_SCNTL1, 0x08);
    for (k = 0; k < 100; k++)
        (void)hw_rd8(0, 0x80);
    hw_wr8(c->io, NC_SCNTL1, 0);
    nc_reset(c);
    c->brst = 1;
}

static void nc_stop(struct ncr *c)      /* keine Interrupts mehr          */
{
    hw_wr8(c->io, NC_SIEN0, 0);
    hw_wr8(c->io, NC_SIEN1, 0);
    hw_wr8(c->io, NC_DIEN, 0);
}

/* Meldungen abholen, mit gesperrtem Interrupt: das Lesen loescht sie und
   nimmt den PCI-Interrupt weg. 0 = nichts da */
static uint8_t nc_irq(struct ncr *c)
{
    uint8_t is = hw_rd8(c->io, NC_ISTAT), d;
    if (is == 0xFF || !(is & (NCI_SIP | NCI_DIP)))
        return 0;
    if (is & NCI_DIP) {
        d = hw_rd8(c->io, NC_DSTAT);
        c->ds |= d;
        if (d & NCD_SIR)
            c->code = (uint16_t)hw_rd32(c->io, NC_DSPS);
    }
    if (is & NCI_SIP) {
        c->s0 |= hw_rd8(c->io, NC_SIST0);
        (void)hw_rd8(0, 0x80);          /* Pause zwischen den Lesungen    */
        c->s1 |= hw_rd8(c->io, NC_SIST1);
    }
    c->done = 1;
    return 1;
}

/* --- Programm ------------------------------------------------------------ */

#define NCL_LOOP    1                   /* Marken: Nummer des Befehls     */
#define NCL_BAD     7
#define NCL_CMD     8
#define NCL_ST      10
#define NCL_MI      12
#define NCL_MO      17
#define NCL_DONE    19
#define NCL_DISC    22
#define NCL_ERR     28
#define NCL_DATA    29
#define NC_JUMP     0x80080000UL

static void nc_op(struct ncr *c, uint8_t i, uint32_t a, uint32_t b)
{
    c->mem->scr[2 * i] = a;
    c->mem->scr[2 * i + 1] = b;
}
static uint32_t nc_at(struct ncr *c, uint8_t label)
{
    return c->phys + ((uint16_t)label << 3);
}
/* Adresse der Felder hinter dem Programm: 0 = cdb, 12 = stat ... */
#define NC_PH(c, o) ((c)->phys + 8 * (uint16_t)NC_OPS + (o))

static void nc_go(struct ncr *c, struct scsi_req *q)
{
    volatile struct nc_mem HWPTR m = c->mem;
    uint32_t loop = nc_at(c, NCL_LOOP);
    uint8_t i;

    for (i = 0; i < 12; i++)
        m->cdb[i] = q->cdb[i];
    m->stat = m->msg = 0xFF;
    m->ident = 0x80;
    q->sensed = 0;
    nc_op(c, 0, 0x41000000UL | (uint32_t)q->id << 16, nc_at(c, NCL_ERR)); /* SELECT ATN */
    nc_op(c, 1, 0x820B0000UL, nc_at(c, NCL_CMD));   /* JUMP, WHEN COMMAND  */
    nc_op(c, 2, 0x800B0000UL, nc_at(c, q->dir == SCSI_OUT ? NCL_DATA : NCL_BAD)); /* DATA_OUT */
    nc_op(c, 3, 0x810B0000UL, nc_at(c, q->dir != SCSI_OUT ? NCL_DATA : NCL_BAD)); /* DATA_IN */
    nc_op(c, 4, 0x830B0000UL, nc_at(c, NCL_ST));    /* STATUS              */
    nc_op(c, 5, 0x870B0000UL, nc_at(c, NCL_MI));    /* MSG_IN              */
    nc_op(c, 6, 0x860B0000UL, nc_at(c, NCL_MO));    /* MSG_OUT             */
    nc_op(c, 7, 0x98080000UL, 2);                   /* INT 2: unerwartet   */
    nc_op(c, 8, 0x0A000000UL | q->cdblen, NC_PH(c, 0)); /* MOVE, COMMAND   */
    nc_op(c, 9, NC_JUMP, loop);
    nc_op(c, 10, 0x0B000001UL, NC_PH(c, 12));       /* MOVE 1, STATUS      */
    nc_op(c, 11, NC_JUMP, loop);
    nc_op(c, 12, 0x0F000001UL, NC_PH(c, 13));       /* MOVE 1, MSG_IN      */
    nc_op(c, 13, 0x800C0000UL, nc_at(c, NCL_DONE)); /* 00h COMMAND COMPLETE */
    nc_op(c, 14, 0x800C0004UL, nc_at(c, NCL_DISC)); /* 04h DISCONNECT      */
    nc_op(c, 15, 0x60000040UL, 0);      /* CLEAR ACK (SAVE DATA POINTER ...) */
    nc_op(c, 16, NC_JUMP, loop);
    nc_op(c, 17, 0x0E000001UL, NC_PH(c, 14));       /* MOVE 1, MSG_OUT     */
    nc_op(c, 18, NC_JUMP, loop);
    nc_op(c, 19, 0x60000040UL, 0);                  /* CLEAR ACK           */
    nc_op(c, 20, 0x48000000UL, 0);                  /* WAIT DISCONNECT     */
    nc_op(c, 21, 0x98080000UL, 1);                  /* INT 1: fertig       */
    nc_op(c, 22, 0x60000040UL, 0);
    nc_op(c, 23, 0x48000000UL, 0);
    nc_op(c, 24, 0x50000000UL, nc_at(c, NCL_ERR));  /* WAIT RESELECT       */
    nc_op(c, 25, 0x0F000001UL, NC_PH(c, 13));       /* IDENTIFY des Ziels  */
    nc_op(c, 26, 0x60000040UL, 0);
    nc_op(c, 27, NC_JUMP, loop);                    /* weiter wie vorher   */
    nc_op(c, 28, 0x98080000UL, 3);      /* INT 3: als Ziel gewaehlt (nie)  */
    for (i = 0; i < q->ns; i++)                     /* MOVE, DATA_OUT/IN   */
        nc_op(c, NCL_DATA + i, (q->dir == SCSI_OUT ? 0x08000000UL : 0x09000000UL) |
              (q->seg[i].len & 0xFFFFFFUL), q->seg[i].phys);
    if (!i)                                         /* ins Leere           */
        nc_op(c, NCL_DATA + i++, 0x09000001UL, NC_PH(c, 15));
    nc_op(c, NCL_DATA + i, NC_JUMP, loop);

    c->done = c->ds = c->s0 = c->s1 = 0;
    c->code = 0;
    c->cut = 0;
    hw_wr32(c->io, NC_DSP, c->phys);                /* los                 */
}

/* Das Ziel hat die Daten vorzeitig beendet: weiter mit der Phase, die jetzt
   gilt. Eine zweite Datenphase waere ein Fehler - sie finge vorn an */
static void nc_short(struct ncr *c)
{
    c->done = c->ds = c->s0 = 0;
    c->cut = 1;
    nc_op(c, 2, 0x800B0000UL, nc_at(c, NCL_BAD));
    nc_op(c, 3, 0x810B0000UL, nc_at(c, NCL_BAD));
    hw_wr8(c->io, NC_CTEST3, hw_rd8(c->io, NC_CTEST3) | 0x04);  /* FIFOs   */
    hw_wr8(c->io, NC_STEST3, hw_rd8(c->io, NC_STEST3) | 0x02);  /* leeren  */
    hw_wr32(c->io, NC_DSP, nc_at(c, NCL_LOOP));
}

/* mit gesperrtem Interrupt rufen */
static uint8_t nc_done(struct ncr *c, struct scsi_req *q)
{
    if (!c->done && !nc_irq(c))
        return 0;
    if (c->s0 == NCS_MA && !c->s1 && !c->code && !(c->ds & 0x7F)) {
        nc_short(c);
        return 0;
    }
    if (c->s1 & NCS_STO)
        q->rc = SCSI_NODEV;
    else if (c->code != 1 || (c->s0 & 0x0F)) {
        if (c->s0 || (c->ds & ~NCD_SIR))
            nc_busreset(c);             /* Busfehler, Paritaet, Abbruch   */
        q->rc = SCSI_FAIL;
    } else
        q->rc = c->cut && !c->mem->stat && SCSI_FULL(q->cdb[0]) ? SCSI_FAIL :
                SCSI_RC(c->mem->stat);
    return 1;
}

#endif
