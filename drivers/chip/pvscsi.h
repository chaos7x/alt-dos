/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern VMware Paravirtual SCSI (PCI 15AD:07C0; VMware,
 * Proxmox, QEMU "pvscsi") fuer 6.x und 7.x. Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Aufbau (nachgelesen in Linux vmw_pvscsi.h/.c und QEMU vmw_pvscsi.c, eigener
 * Code): Register nur im Speicher; Auftraege und Antworten laufen ueber zwei
 * Ringe im RAM, die Zaehler dazu stehen in einer dritten Seite. Hier je Ring
 * eine Seite und immer nur ein Auftrag unterwegs.
 *
 * Puffer (PV_BYTES, auf 4 KB ausgerichtet): Zaehler, Sense-Daten und
 * Stueckliste, Auftragsring, Antwortring.
 */
#ifndef CHIP_PVSCSI_H
#define CHIP_PVSCSI_H
#include "scsi.h"

#define PV_REGS     0x5000              /* Bytes Registerfenster          */
#define PV_BYTES    0x3000
#define PV_IDS      64

#define PV_CMD      0x0000              /* Befehl, dann seine Daten       */
#define PV_DATA     0x0004
#define PV_ISTAT    0x100C              /* zurueckschreiben quittiert     */
#define PV_IMASK    0x2010
#define PV_KICK     0x3014              /* Auftrag ohne Lesen/Schreiben   */
#define PV_KICKRW   0x4018
#define PVC_RESET   1
#define PVC_RINGS   3

#define PV_SENSE    0x100               /* in der ersten Seite            */
#define PV_SG       0x200
#define PV_REQ      0x1000
#define PV_CMP      0x2000
#define PV_L(c, o)  (*(volatile uint32_t HWPTR)((c)->mem + (o)))
/* Zaehler */
#define PV_REQP     0x00
#define PV_CMPP     0x0C
#define PV_CMPC     0x10

struct pv {
    HWREGS   reg;
    HWMEM    mem;                       /* PV_BYTES, genullt nicht noetig */
    uint32_t phys;
    uint8_t  on;                        /* Interrupts erwuenscht          */
    uint8_t  full;                      /* READ/WRITE: alle Daten         */
};

/* Karte zuruecksetzen; danach pv_step, bis es nicht mehr 0 liefert */
static void pv_start(struct pv *c)
{
    hm_wr32(c->reg, PV_IMASK, 0UL);
    hm_wr32(c->reg, PV_CMD, (uint32_t)PVC_RESET);
}

static int pv_step(struct pv *c)        /* 0 laeuft, 1 bereit, 2 Fehler   */
{
    uint32_t p = c->phys >> 12;
    uint16_t i;
    for (i = 0; i < PV_BYTES; i += 4)
        PV_L(c, i) = 0;
    hm_wr32(c->reg, PV_CMD, (uint32_t)PVC_RINGS);
    hm_wr32(c->reg, PV_DATA, 1UL);      /* Seiten je Ring                 */
    hm_wr32(c->reg, PV_DATA, 1UL);
    hm_wr32(c->reg, PV_DATA, p);        /* Zaehler, Seitennummer 64 Bit   */
    hm_wr32(c->reg, PV_DATA, 0UL);
    for (i = 0; i < 128; i++)           /* je 32 Seiten, nur die erste    */
        hm_wr32(c->reg, PV_DATA, i == 0 ? p + 1 : i == 64 ? p + 2 : 0UL);
    hm_wr32(c->reg, PV_ISTAT, 0xFFFFFFFFUL);
    return 1;
}

static void pv_stop(struct pv *c)       /* Karte vergisst die Ringe       */
{
    pv_start(c);
}

static void pv_int(struct pv *c, uint8_t on)
{
    c->on = on;
    hm_wr32(c->reg, PV_IMASK, on ? 3UL : 0UL);
}

static uint8_t pv_irq(struct pv *c)     /* 1 = war unserer                */
{
    uint32_t v;
    if (!c->on)
        return 0;
    v = hm_rd32(c->reg, PV_ISTAT);
    if (!(v & 3))
        return 0;
    hm_wr32(c->reg, PV_ISTAT, v);
    return 1;
}

static uint16_t pv_target(struct pv *c, uint16_t n)
{
    (void)c;
    return n;
}

static void pv_go(struct pv *c, struct scsi_req *q)
{
    uint32_t len = 0;
    uint16_t o, i;
    uint8_t rw = SCSI_FULL(q->cdb[0]);

    c->full = rw;
    q->sensed = q->key = q->asc = 0;
    o = PV_REQ + (((uint16_t)PV_L(c, PV_REQP) & 31) << 7);
    for (i = 0; i < 128; i += 4)
        PV_L(c, o + i) = 0;
    for (i = 0; i < 32; i += 4)
        PV_L(c, PV_SENSE + i) = 0;
    for (i = 0; i < q->ns; i++) {
        len += q->seg[i].len;
#if SCSI_SEGS > 1
        PV_L(c, PV_SG + i * 16) = q->seg[i].phys;
        PV_L(c, PV_SG + i * 16 + 4) = 0;
        PV_L(c, PV_SG + i * 16 + 8) = q->seg[i].len;
        PV_L(c, PV_SG + i * 16 + 12) = 0;
#endif
    }
    PV_L(c, o) = 1;                     /* Kennung, kommt zurueck         */
    PV_L(c, o + 0x08) = q->ns > 1 ? c->phys + PV_SG : q->seg[0].phys;
    PV_L(c, o + 0x10) = len;
    PV_L(c, o + 0x18) = c->phys + PV_SENSE;
    PV_L(c, o + 0x20) = 32;
    PV_L(c, o + 0x24) = (q->ns > 1 ? 1UL : 0UL) |
        (!q->ns ? 4UL : q->dir == SCSI_OUT ? 0x10UL : 8UL);
    for (i = 0; i < q->cdblen; i++)
        c->mem[o + 0x28 + i] = q->cdb[i];
    c->mem[o + 0x38] = q->cdblen;
    c->mem[o + 0x3A] = q->lun;          /* LUN[1]                         */
    c->mem[o + 0x41] = 0x20;            /* SIMPLE QUEUE TAG               */
    c->mem[o + 0x43] = q->id;
    PV_L(c, PV_REQP)++;
    hm_wr32(c->reg, rw ? PV_KICKRW : PV_KICK, 0UL);
}

static uint8_t pv_done(struct pv *c, struct scsi_req *q)
{
    uint16_t o, h, s;
    if (PV_L(c, PV_CMPP) == PV_L(c, PV_CMPC))
        return 0;
    o = PV_CMP + (((uint16_t)PV_L(c, PV_CMPC) & 127) << 5);
    h = hw_get16(c->mem + o + 0x14);
    s = hw_get16(c->mem + o + 0x16) & 0xFF;
    PV_L(c, PV_CMPC)++;
    if (s) {
        q->rc = SCSI_RC(s);
        if (s == 2)
            scsi_sense(q, c->mem + PV_SENSE);
    } else if (h == 0 || h == 0x0A || h == 0x0B)
        q->rc = SCSI_OK;
    else if (h == 0x0C || h == 0x12)    /* kuerzer als bestellt           */
        q->rc = c->full ? SCSI_FAIL : SCSI_OK;
    else
        q->rc = h == 0x11 || h == 0x17 ? SCSI_NODEV : SCSI_FAIL;
    return 1;
}

#endif
