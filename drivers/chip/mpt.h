/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern LSI Fusion-MPT (Nachrichten nach MPI 1.x) fuer 6.x und
 * 7.x: 53C1030 ("LSI Logic Parallel" in VMware und VirtualBox), SAS1064/1068
 * ("LSI Logic SAS", QEMU "mptsas1068"). Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Aufbau (nachgelesen in Linux mptbase.c/lx_mpi*.h und QEMU mptsas.c, eigener
 * Code): Die Karte wird ueber Nachrichten bedient. Einrichten laeuft Wort
 * fuer Wort ueber das Doorbell-Register (mpt_step), danach kommen Auftraege
 * als Adresse in den Anforderungs-FIFO. Glatte Auftraege meldet der
 * Antwort-FIFO nur mit ihrer Kennung, alle anderen mit einem Antwortrahmen.
 * Hier ist immer nur ein Auftrag unterwegs.
 */
#ifndef CHIP_MPT_H
#define CHIP_MPT_H
#include "scsi.h"

#define MP_BYTES    0x500               /* Puffer, auf 4 KB ausgerichtet  */
#define MP_SENSE    0x080
#define MP_SGL      0x100               /* Fortsetzung der Stueckliste    */
#define MP_REPLY    0x200               /* vier Antwortrahmen zu 128      */
#define MP_NREPLY   4
#define MP_MSG      0x400               /* Antworten beim Einrichten      */

#define MP_DB       0x00                /* Doorbell                       */
#define MP_WSEQ     0x04
#define MP_DIAG     0x08
#define MP_HIS      0x30                /* Interruptstatus                */
#define MP_HIM      0x34                /* 1 = gesperrt                   */
#define MP_REQ      0x40                /* Anforderungen                  */
#define MP_RPL      0x44                /* Antworten bzw. freie Rahmen    */
#define MPH_DB      1UL
#define MPH_RPL     8UL
#define MPH_BUSY    0x80000000UL        /* Doorbell noch nicht gelesen    */
#define MPD_ACTIVE  0x08000000UL
#define MP_L(c, o)  (*(volatile uint32_t HWPTR)((c)->mem + (o)))
#define MP_CTX      0x4154UL            /* Kennung des Auftrags           */

struct mpt {
    hwreg_t  io;
    HWMEM    mem;
    uint32_t phys;
    uint8_t  on;
    uint8_t  sas;
    uint8_t  host;                      /* eigene SCSI-ID (nur parallel)  */
    uint8_t  maxdev;                    /* 0 = 256                        */
    uint8_t  st, msg, tried;            /* Stand des Einrichtens          */
    uint16_t idx, cnt;
    uint8_t  full;
    uint8_t  fin;                       /* 1 = glatt, 2 = Antwortrahmen   */
    uint8_t  ioc, state, scsi;          /* daraus                         */
};

/* st */
#define MPS_LOOK    0                   /* wartet auf READY               */
#define MPS_OPEN    1                   /* Doorbell angemeldet            */
#define MPS_SEND    2
#define MPS_RECV    3
#define MPS_CLOSE   4

static void mpt_start(struct mpt *c)
{
    hw_wr32(c->io, MP_HIM, MPH_DB | MPH_RPL);
    c->st = MPS_LOOK;
    c->msg = c->tried = c->fin = 0;
}

/* Doppelwort i der Nachricht c->msg */
static uint32_t mpt_word(struct mpt *c, uint16_t i)
{
    static const uint8_t fn[4] = { 3, 5, 2, 6 };    /* Auskunft, Auskunft
                                           Anschluss, IOC_INIT, PORT_ENABLE */
    if (i == 0)                         /* WhoInit 4 = Treiber            */
        return (uint32_t)fn[c->msg] << 24 | (c->msg == 2 ? 4UL : 0UL);
    if (i == 2)
        return MP_CTX;
    if (c->msg == 2 && i == 1)          /* MaxDevices, ein Bus            */
        return (uint32_t)c->maxdev << 8 | 0x10000UL;
    if (c->msg == 2 && i == 3)
        return 128;                     /* Groesse eines Antwortrahmens   */
    return 0;
}

static uint8_t mpt_wait(struct mpt *c, uint32_t m, uint32_t v)
{
    uint8_t k;
    for (k = 0; k < 100; k++)
        if ((hw_rd32(c->io, MP_HIS) & m) == v)
            return 1;
    return 0;
}

static int mpt_step(struct mpt *c)      /* 0 laeuft, 1 bereit, 2 Fehler   */
{
    uint32_t v;
    uint16_t i;

    for (;;)
        switch (c->st) {
        case MPS_LOOK:
            v = hw_rd32(c->io, MP_DB);
            i = (uint16_t)(v >> 28);
            if (i == 1 && !(v & MPD_ACTIVE)) {
                hw_wr32(c->io, MP_HIS, 0UL);
                c->cnt = c->msg == 2 ? 11 : 3;
                hw_wr32(c->io, MP_DB, 0x42000000UL | (uint32_t)c->cnt << 16);
                c->idx = 0;
                c->st = MPS_OPEN;
                continue;
            }
            if (i == 4 && !(c->tried & 2)) {        /* FAULT: ganz zurueck */
                static const uint8_t key[6] = { 15, 4, 11, 2, 7, 13 };
                c->tried |= 2;
                for (i = 0; i < 6; i++)
                    hw_wr32(c->io, MP_WSEQ, (uint32_t)key[i]);
                hw_wr32(c->io, MP_DIAG, hw_rd32(c->io, MP_DIAG) | 4UL);
            } else if ((i == 1 || i == 2) && !(c->tried & 1)) {
                c->tried |= 1;          /* vom BIOS oder einem Auftrag    */
                hw_wr32(c->io, MP_DB, 0x40000000UL);
            }
            return 0;
        case MPS_OPEN:
            if (!mpt_wait(c, MPH_DB, MPH_DB))
                return 0;
            if (!(hw_rd32(c->io, MP_DB) & MPD_ACTIVE))
                return 2;
            hw_wr32(c->io, MP_HIS, 0UL);
            c->st = MPS_SEND;
            break;
        case MPS_SEND:
            if (!mpt_wait(c, MPH_BUSY, 0UL))
                return 0;
            if (c->idx < c->cnt) {
                hw_wr32(c->io, MP_DB, mpt_word(c, c->idx++));
                break;
            }
            c->idx = 0;
            c->cnt = 2;                 /* dann steht die Laenge fest     */
            c->st = MPS_RECV;
            break;
        case MPS_RECV:                  /* Lesen holt das naechste Wort   */
            if (!mpt_wait(c, MPH_DB, MPH_DB))
                return 0;
            i = (uint16_t)hw_rd32(c->io, MP_DB);
            if (c->idx < 64)
                *(volatile uint16_t HWPTR)(c->mem + MP_MSG + c->idx * 2) = i;
            if (c->idx == 1)
                c->cnt = (i & 0xFF) * 2;
            hw_wr32(c->io, MP_HIS, 0UL);
            if (++c->idx >= c->cnt)
                c->st = MPS_CLOSE;
            break;
        case MPS_CLOSE:
            if (!mpt_wait(c, MPH_DB, MPH_DB))
                return 0;
            hw_wr32(c->io, MP_HIS, 0UL);
            i = hw_get16(c->mem + MP_MSG + 0x0E) & 0x7FFF;
            if (i && c->msg != 1)
                return 2;
            if (c->msg == 0)
                c->maxdev = c->mem[MP_MSG + 0x2E];
            else if (c->msg == 1) {
                c->sas = c->mem[MP_MSG + 0x15] != 1;
                c->host = c->mem[MP_MSG + 0x18];
            }
            c->msg++;
            c->st = c->msg < 3 ? MPS_LOOK : 5;
            break;
        case 5:                         /* nach IOC_INIT: OPERATIONAL     */
            i = (uint16_t)(hw_rd32(c->io, MP_DB) >> 28);
            if (i == 4)
                return 2;
            if (i != 2)
                return 0;
            if (c->msg == 3) {
                hw_wr32(c->io, MP_HIS, 0UL);
                c->cnt = 3;
                hw_wr32(c->io, MP_DB, 0x42030000UL);
                c->idx = 0;
                c->st = MPS_OPEN;
                break;
            }
            for (i = 0; i < MP_NREPLY; i++)
                hw_wr32(c->io, MP_RPL, c->phys + MP_REPLY + (i << 7));
            return 1;
        }
}

static void mpt_stop(struct mpt *c)
{
    hw_wr32(c->io, MP_HIM, MPH_DB | MPH_RPL);
    hw_wr32(c->io, MP_DB, 0x40000000UL);
}

static void mpt_int(struct mpt *c, uint8_t on)
{
    c->on = on;
    hw_wr32(c->io, MP_HIM, on ? MPH_DB : MPH_DB | MPH_RPL);
}

/* Antworten holen; auch im Abfragebetrieb rufen (Interrupts gesperrt).
   1 = war unserer */
static uint8_t mpt_irq(struct mpt *c)
{
    uint32_t v;
    uint16_t o;
    uint8_t k;

    if (!(hw_rd32(c->io, MP_HIS) & MPH_RPL))
        return 0;
    for (k = 0; k < 16 && (v = hw_rd32(c->io, MP_RPL)) != 0xFFFFFFFFUL; k++) {
        if (!(v & 0x80000000UL)) {      /* nur die Kennung: alles gut     */
            if (v == MP_CTX)
                c->fin = 1;
            continue;
        }
        v = (v << 1) - c->phys;
        if (v < MP_REPLY || v >= MP_REPLY + MP_NREPLY * 128)
            continue;
        o = (uint16_t)v & 0xFF80;
        if (c->mem[o + 3] == 0 && MP_L(c, o + 8) == MP_CTX) {
            c->scsi = c->mem[o + 0x0C];
            c->state = c->mem[o + 0x0D];
            c->ioc = c->mem[o + 0x0F] & 0x7F ? 0xFF : c->mem[o + 0x0E];
            c->fin = 2;
        }
        hw_wr32(c->io, MP_RPL, c->phys + o);    /* Rahmen wieder frei     */
    }
    return 1;
}

/* Ziel Nummer n: parallel ohne die eigene ID */
static uint16_t mpt_target(struct mpt *c, uint16_t n)
{
    return !c->sas && n == c->host ? 0xFFFF : n;
}

static uint16_t mpt_ids(struct mpt *c)
{
    uint16_t m = c->sas ? 64 : 16;
    return c->maxdev && c->maxdev < m ? c->maxdev : m;
}

static void mpt_go(struct mpt *c, struct scsi_req *q)
{
    uint32_t len = 0, f;
    uint16_t i;

    c->full = SCSI_FULL(q->cdb[0]);
    c->fin = 0;
    q->sensed = q->key = q->asc = 0;
    for (i = 0; i < MP_SGL; i += 4)
        MP_L(c, i) = 0;
    for (i = 0; i < q->ns; i++)
        len += q->seg[i].len;
    f = q->dir == SCSI_OUT ? 0x14000000UL : 0x10000000UL;   /* einfach, 32 Bit */
    c->mem[0] = q->id;
    c->mem[4] = q->cdblen;
    c->mem[5] = 64;                     /* Platz fuer Sense-Daten         */
    MP_L(c, 0x08) = MP_CTX;
    c->mem[0x0D] = q->lun;
    MP_L(c, 0x14) = (!q->ns ? 0UL : q->dir == SCSI_OUT ? 0x01000000UL : 0x02000000UL) |
        (c->sas ? 0UL : 0x500UL);       /* parallel: ohne Tag             */
    for (i = 0; i < q->cdblen; i++)
        c->mem[0x18 + i] = q->cdb[i];
    MP_L(c, 0x28) = len;
    MP_L(c, 0x2C) = c->phys + MP_SENSE;
    /* Stueckliste: letztes Stueck C1h = Ende von Element, Puffer, Liste */
    MP_L(c, 0x30) = f | 0x80000000UL | (q->ns > 1 ? 0UL : 0x41000000UL) |
        (q->ns ? q->seg[0].len : 0UL);
    MP_L(c, 0x34) = q->ns ? q->seg[0].phys : 0UL;
#if SCSI_SEGS > 1
    if (q->ns > 1) {                    /* der Rest als eigene Liste      */
        c->mem[2] = 0x38 / 4;
        MP_L(c, 0x38) = 0x30000000UL | (uint32_t)(q->ns - 1) << 3;
        MP_L(c, 0x3C) = c->phys + MP_SGL;
        for (i = 1; i < q->ns; i++) {
            MP_L(c, MP_SGL - 8 + i * 8) = f | q->seg[i].len |
                (i == q->ns - 1 ? 0xC1000000UL : 0UL);
            MP_L(c, MP_SGL - 4 + i * 8) = q->seg[i].phys;
        }
    }
#endif
    hw_wr32(c->io, MP_REQ, c->phys);
}

static uint8_t mpt_done(struct mpt *c, struct scsi_req *q)
{
    if (!c->fin)
        return 0;
    if (c->fin == 1) {
        q->rc = SCSI_OK;
        return 1;
    }
    q->rc = SCSI_FAIL;
    if (c->ioc >= 0x41 && c->ioc <= 0x43)
        q->rc = SCSI_NODEV;             /* Bus, Ziel, Geraet gibt es nicht */
    else if (c->ioc == 2)
        q->rc = SCSI_BUSY;
    else if (c->state & 0x0C)           /* kein Status, abgebrochen       */
        ;
    else if (c->scsi) {
        q->rc = SCSI_RC(c->scsi);
        if (c->state & 1)
            scsi_sense(q, c->mem + MP_SENSE);
    } else if (c->ioc == 0 || c->ioc == 0x40)
        q->rc = SCSI_OK;
    else if (c->ioc == 0x44 || c->ioc == 0x45)  /* mehr oder weniger      */
        q->rc = c->full ? SCSI_FAIL : SCSI_OK;
    return 1;
}

#endif
