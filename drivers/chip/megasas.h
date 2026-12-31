/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern LSI MegaRAID SAS mit SAS1078 (PCI 1000:0060, 007C) und
 * SAS2108 (0079, 0078) fuer 6.x und 7.x: Proxmox und QEMU "megasas" und
 * "megasas-gen2". Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Aufbau (nachgelesen in Linux megaraid_sas und QEMU megasas.c/mfi.h, eigener
 * Code): Auftraege sind Rahmen im RAM, ihre Adresse kommt in ein Register.
 * Fertig ist einer, wenn die Karte seinen Status eingetragen hat; sie fuehrt
 * daneben einen Ring fertiger Auftraege, dessen Lesezeiger wir nur nachziehen.
 * Immer nur ein Auftrag unterwegs. Platten sind die logischen Laufwerke; ein
 * weiteres Geraet am selben Ziel (LUN ab 1, so haengt Proxmox seine Platten
 * ein) ist nur ueber PD_SCSI_IO erreichbar. Mitglieder eines RAID-Verbunds
 * werden nie angesprochen.
 */
#ifndef CHIP_MEGASAS_H
#define CHIP_MEGASAS_H
#include "scsi.h"

/* Puffer. QEMU laeuft im Ring ueber alle Auftraege der Firmware, nicht nur
   ueber die angemeldeten: er muss so lang sein wie deren Zahl */
#define MS_BYTES    0x2C08
#define MS_RING     2048                /* Eintraege ab 0                 */
#define MS_PI       0x2000              /* Schreibzeiger der Karte        */
#define MS_CI       0x2004
#define MS_FRM      0x2040              /* Auftrag, auf 64 Byte           */
#define MS_QINFO    0x2400
#define MS_SENSE    0x2480
#define MS_LIST     0x2800              /* Liste der logischen Laufwerke  */
#define MS_LISTLEN  1032
#define MS_NLD      64

#define MR_IDB      0x20                /* an die Firmware                */
#define MR_OSTS     0x30
#define MR_OMSK     0x34                /* 1 = gesperrt                   */
#define MR_IQP      0x40                /* Auftrag abgeben                */
#define MR_ODCR     0xA0                /* quittieren                     */
#define MR_STATE    0xB0                /* Zustand der Firmware           */

#define MF_INIT     0
#define MF_LDSCSI   3
#define MF_PDSCSI   4
#define MF_DCMD     5
#define MF_NOPOST   1                   /* flags: nur Status eintragen    */
#define MF_WRITE    8
#define MF_READ     0x10
#define MS_L(c, o)  (*(volatile uint32_t HWPTR)((c)->mem + (o)))
#define MS_STAT(c)  (*(volatile uint8_t HWPTR)((c)->mem + MS_FRM + 2))

struct ms {
    hwreg_t  io;
    HWMEM    mem;
    uint32_t phys;
    uint32_t bits;                      /* Interruptbits dieser Bauart    */
    uint8_t  on, st, tried;
    uint8_t  flush;                     /* Cache der Karte noch leeren    */
    uint8_t  rc;                        /* Ergebnis davor                 */
    uint8_t  nld;                       /* Ziele                          */
    uint8_t  ld[MS_NLD];
};

static void ms_send(struct ms *c, uint8_t extra)
{
    hw_wr32(c->io, MR_IQP, (c->phys + MS_FRM) | (uint32_t)extra << 1 | 1UL);
}

/* leerer Rahmen; Status FFh = noch nicht fertig */
static void ms_frame(struct ms *c, uint8_t cmd, uint16_t flags)
{
    uint16_t i;
    for (i = MS_FRM; i < MS_QINFO; i += 4)
        MS_L(c, i) = 0;
    c->mem[MS_FRM] = cmd;
    MS_STAT(c) = 0xFF;
    *(uint16_t HWPTR)(c->mem + MS_FRM + 0x10) = flags;
}

static void ms_start(struct ms *c)
{
    hw_wr32(c->io, MR_OMSK, 0xFFFFFFFFUL);
    c->st = c->tried = c->flush = 0;
}

static int ms_step(struct ms *c)        /* 0 laeuft, 1 bereit, 2 Fehler   */
{
    uint32_t v;
    uint16_t i;
    uint8_t k, id;

    if (c->st == 0) {                   /* Firmware bereit?               */
        v = hw_rd32(c->io, MR_STATE);
        k = (uint8_t)(v >> 28);
        if (k == 0x0F)
            return 2;
        if (k == 6 || k == 9)           /* Meldung beim Start bestaetigen */
            hw_wr32(c->io, MR_IDB, k == 6 ? 0x18UL : 0x10UL);
        else if (k == 0x0C && !c->tried) {
            c->tried = 1;               /* in Betrieb: zurueck auf bereit */
            hw_wr32(c->io, MR_IDB, 7UL);
        }
        if (k != 0x0B)
            return 0;
        i = (uint16_t)v;
        if (i > MS_RING || !i)
            i = MS_RING;
        ms_frame(c, MF_INIT, MF_NOPOST);
        for (k = 0; k < 64; k += 4)
            MS_L(c, MS_QINFO + k) = 0;
        MS_L(c, MS_PI) = MS_L(c, MS_CI) = 0;
        MS_L(c, MS_QINFO + 0x04) = i;
        MS_L(c, MS_QINFO + 0x08) = c->phys;
        MS_L(c, MS_QINFO + 0x10) = c->phys + MS_PI;
        MS_L(c, MS_QINFO + 0x18) = c->phys + MS_CI;
        MS_L(c, MS_FRM + 0x14) = 32;
        MS_L(c, MS_FRM + 0x18) = c->phys + MS_QINFO;
        ms_send(c, 0);
        c->st = 1;
    }
    if ((k = MS_STAT(c)) == 0xFF)
        return 0;
    if (c->st == 1) {
        if (k)
            return 2;
        ms_frame(c, MF_DCMD, MF_READ | MF_NOPOST);
        for (i = 0; i < MS_LISTLEN; i += 4)
            MS_L(c, MS_LIST + i) = 0;
        c->mem[MS_FRM + 7] = 1;
        MS_L(c, MS_FRM + 0x14) = MS_LISTLEN;
        MS_L(c, MS_FRM + 0x18) = 0x03010000UL;      /* LD_GET_LIST        */
        MS_L(c, MS_FRM + 0x28) = c->phys + MS_LIST;
        MS_L(c, MS_FRM + 0x2C) = MS_LISTLEN;
        ms_send(c, 0);
        c->st = 2;
        return 0;
    }
    c->nld = 0;
    i = k ? 0 : hw_get16(c->mem + MS_LIST);
    if (i > MS_NLD)
        i = MS_NLD;
    while (i) {                         /* jedes Ziel einmal, nach Nummer */
        id = c->mem[MS_LIST + (i << 4) - 8];
        i--;
        for (k = c->nld; k && c->ld[k - 1] >= id; k--)
            ;
        if (k < c->nld && c->ld[k] == id)
            continue;
        for (id = c->nld++; id > k; id--)
            c->ld[id] = c->ld[id - 1];
        c->ld[k] = c->mem[MS_LIST + (i << 4) + 8];
    }
    return 1;
}

static void ms_stop(struct ms *c)
{
    hw_wr32(c->io, MR_OMSK, 0xFFFFFFFFUL);
    hw_wr32(c->io, MR_IDB, 7UL);
}

/* QEMU setzt die Karte zurueck, sobald alle Interrupts gesperrt werden:
   im Betrieb nie wieder abschalten */
static void ms_int(struct ms *c, uint8_t on)
{
    c->on = on;
    if (on)
        hw_wr32(c->io, MR_ODCR, 0xFFFFFFFFUL);
    hw_wr32(c->io, MR_OMSK, on ? ~c->bits : 0xFFFFFFFFUL);
}

static uint8_t ms_irq(struct ms *c)     /* 1 = war unserer                */
{
    uint32_t v;
    if (!c->on || !((v = hw_rd32(c->io, MR_OSTS)) & c->bits))
        return 0;
    hw_wr32(c->io, MR_ODCR, v);
    hw_rd32(c->io, MR_OSTS);            /* angekommen                     */
    return 1;
}

static uint16_t ms_target(struct ms *c, uint16_t n)
{
    return c->ld[n];
}

static void ms_go(struct ms *c, struct scsi_req *q)
{
    uint32_t len = 0;
    uint16_t o = MS_FRM, i;

    q->sensed = q->key = q->asc = 0;
    c->flush = q->cdb[0] == 0x35;       /* SYNCHRONIZE CACHE              */
    MS_L(c, MS_CI) = MS_L(c, MS_PI);
    ms_frame(c, q->lun ? MF_PDSCSI : MF_LDSCSI, (c->on ? 0 : MF_NOPOST) |
        (!q->ns ? 0 : q->dir == SCSI_OUT ? MF_WRITE : MF_READ));
    MS_L(c, MS_SENSE) = 0;
    c->mem[o + 1] = 64;                 /* Platz fuer Sense-Daten         */
    c->mem[o + 4] = q->id;
    c->mem[o + 5] = q->lun;
    c->mem[o + 6] = q->cdblen;
    c->mem[o + 7] = q->ns ? q->ns : 1;
    MS_L(c, o + 8) = 1;                 /* Kennung                        */
    MS_L(c, o + 0x18) = c->phys + MS_SENSE;
    for (i = 0; i < q->cdblen; i++)
        c->mem[o + 0x20 + i] = q->cdb[i];
    /* QEMU will auch ohne Daten ein Speicherstueck sehen */
    MS_L(c, o + 0x30) = c->phys + MS_LIST;
    MS_L(c, o + 0x34) = 4;
    for (i = 0; i < q->ns; i++) {
        MS_L(c, o + 0x30 + i * 8) = q->seg[i].phys;
        MS_L(c, o + 0x34 + i * 8) = q->seg[i].len;
        len += q->seg[i].len;
    }
    MS_L(c, o + 0x14) = len;
    ms_send(c, (uint8_t)(q->ns > 2 ? (q->ns - 2 + 7) >> 3 : 0));
}

static uint8_t ms_done(struct ms *c, struct scsi_req *q)
{
    uint8_t k = MS_STAT(c), s;
    if (k == 0xFF)
        return 0;
    if (c->flush == 2) {                /* das war der Cache der Karte    */
        c->flush = 0;
        q->rc = k ? SCSI_FAIL : c->rc;
        return 1;
    }
    s = c->mem[MS_FRM + 3];
    if (k == 0 && !s)
        q->rc = SCSI_OK;
    else if (k == 0x0C)
        q->rc = SCSI_NODEV;
    else if ((k == 0 || k == 0x2D) && s) {
        q->rc = SCSI_RC(s);
        if (s == 2)
            scsi_sense(q, c->mem + MS_SENSE);
    } else
        q->rc = SCSI_FAIL;
    if (c->flush) {                     /* die Karte bestaetigt oben nur:
                                           CTRL_CACHE_FLUSH, Karte + Platten */
        c->rc = q->rc;
        c->flush = 2;
        MS_L(c, MS_CI) = MS_L(c, MS_PI);
        ms_frame(c, MF_DCMD, c->on ? 0 : MF_NOPOST);
        MS_L(c, MS_FRM + 8) = 1;
        MS_L(c, MS_FRM + 0x18) = 0x01101000UL;
        c->mem[MS_FRM + 0x1C] = 3;
        ms_send(c, 0);
        return 0;
    }
    return 1;
}

#endif
