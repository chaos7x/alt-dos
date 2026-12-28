/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Adaptec AHA-1540/1542 (ISA, Busmaster), auch BusLogic
 * im 154x-Modus und AHA-174x im Standard-Modus; gemeinsam fuer 5.x, 6.x und
 * 7.x. Regeln und Zugriffsnamen: hw.h, Auftraege: scsi.h, Einrichten:
 * x54x.h.
 *
 * Mailbox-Schnittstelle mit 24-Bit-Adressen: Befehlsblock (CCB), Mailboxen
 * und alle Datenpuffer muessen unter 16 MB liegen, dafuer sorgt die Huelle.
 * Die Karte holt sich alles selbst; fertig ist ein Befehl, wenn sie die
 * Eingangs-Mailbox beschrieben hat. Nach einer Check Condition hat sie den
 * Sense schon geholt (q->sensed). Hervorgegangen aus AHA154X.SYS.
 *
 * Ablauf der Huelle:
 *   p.io, mem, phys setzen; x5_look, x5_reset, x5_ready, x5_info,
 *   ah_setup; danach x5_irq im Interrupt
 *   Auftrag: ah_go, warten bis ah_done; Frist um: x5_reset, x5_ready,
 *   ah_setup und dem Bus eine halbe Sekunde lassen
 */
#ifndef AHA154X_H
#define AHA154X_H
#include "x54x.h"

struct ah_mbox { uint8_t code, addr[3]; };

struct ah_mem {                         /* DMA-Puffer, auf 4 Byte         */
    struct ah_mbox out, in;             /* hintereinander                 */
    struct {
        uint8_t op, idlun, cdblen, senselen;
        uint8_t len[3], data[3], link[3];
        uint8_t linkid, hstat, tstat, rsv[2];
        uint8_t cdb[12 + 14];           /* der Sense folgt direkt auf den
                                           Befehl, nicht erst hinter 12   */
    } ccb;
    uint8_t pad[2];
#if SCSI_SEGS > 1
    struct { uint8_t len[3], data[3]; } sg[SCSI_SEGS];
#endif
};

struct aha {
    struct x54 p;                       /* Ports, Modell, Firmware ...    */
    /* von der Huelle */
    volatile struct ah_mem HWPTR mem;
    uint32_t phys;                      /* seine physische Adresse        */
};

#define AHB_MBINIT  0x01
#define AHB_EXTBIOS 0x28
#define AHB_MBOPEN  0x29

static void ah_put3(volatile uint8_t HWPTR d, uint32_t v)   /* big endian */
{
    d[0] = (uint8_t)(v >> 16);
    d[1] = (uint8_t)(v >> 8);
    d[2] = (uint8_t)v;
}

/* Mailboxen anmelden, DMA-Kanal durchschalten; 0 = Karte lehnt ab */
static uint8_t ah_setup(struct aha *c)
{
    uint8_t i, lock;

    /* 154xC/CF: gesperrte Mailbox oeffnen (erweiterte BIOS-Uebersetzung) */
    if (x5_out(&c->p, AHB_EXTBIOS)) {
        (void)x5_in(&c->p);
        lock = x5_in(&c->p);
        if (x5_end(&c->p) && lock) {
            (void)x5_out(&c->p, AHB_MBOPEN);
            (void)x5_out(&c->p, 0);
            (void)x5_out(&c->p, lock);
            (void)x5_end(&c->p);
        }
    }
    /* Busmaster: Kanal am zweiten DMA-Controller auf Kaskade */
    for (i = 5; i <= 7; i++)
        if (c->p.dma & (1 << i)) {
            hw_wr8(0, 0xD6, (0xC0 | (i - 4)));
            hw_wr8(0, 0xD4, (i - 4));
        }
    c->mem->out.code = c->mem->in.code = 0;
    if (!x5_out(&c->p, AHB_MBINIT) || !x5_out(&c->p, 1) ||
        !x5_out(&c->p, (uint8_t)(c->phys >> 16)) ||
        !x5_out(&c->p, (uint8_t)(c->phys >> 8)) || !x5_out(&c->p, (uint8_t)c->phys))
        return 0;
    return x5_end(&c->p);
}

static void ah_go(struct aha *c, struct scsi_req *q)
{
    volatile struct ah_mem HWPTR m = c->mem;
    uint8_t i;

    m->ccb.op = 0;                      /* Initiator, ein Speicherstueck  */
    m->ccb.idlun = (uint8_t)((q->id << 5) |
                   (q->dir == SCSI_IN ? 0x08 : q->dir == SCSI_OUT ? 0x10 : 0x18));
    m->ccb.cdblen = q->cdblen;
    m->ccb.senselen = 14;
    ah_put3(m->ccb.len, q->ns ? q->seg[0].len : 0);
    ah_put3(m->ccb.data, q->ns ? q->seg[0].phys : 0);
#if SCSI_SEGS > 1
    if (q->ns > 1) {
        for (i = 0; i < q->ns; i++) {
            ah_put3(m->sg[i].len, q->seg[i].len);
            ah_put3(m->sg[i].data, q->seg[i].phys);
        }
        m->ccb.op = 2;                  /* mit Liste                      */
        ah_put3(m->ccb.len, (uint32_t)q->ns * 6);
        ah_put3(m->ccb.data, c->phys + (uint16_t)(sizeof(struct ah_mem) - sizeof(m->sg)));
    }
#endif
    ah_put3(m->ccb.link, 0);
    m->ccb.linkid = m->ccb.hstat = m->ccb.tstat = 0;
    for (i = 0; i < q->cdblen; i++)
        m->ccb.cdb[i] = q->cdb[i];
    q->sensed = 0;
    m->in.code = 0;
    ah_put3(m->out.addr, c->phys + 2 * sizeof(struct ah_mbox));
    m->out.code = 1;
    (void)x5_out(&c->p, X5B_START);     /* nimmt sie es nicht an, greift  */
}                                       /* die Frist der Huelle           */

static uint8_t ah_done(struct aha *c, struct scsi_req *q)
{
    volatile struct ah_mem HWPTR m = c->mem;
    uint8_t code = m->in.code;

    if (!code)
        return 0;
    m->in.code = 0;
    if (m->ccb.hstat == 0x11)           /* keine Antwort auf die Auswahl  */
        q->rc = SCSI_NODEV;
    else if (m->ccb.tstat == 2) {
        q->rc = SCSI_CHECK;
        q->key = m->ccb.cdb[q->cdblen + 2] & 0x0F;
        q->asc = m->ccb.cdb[q->cdblen + 12];
        q->sensed = 1;
    } else
        q->rc = m->ccb.hstat ? SCSI_FAIL : m->ccb.tstat ? SCSI_RC(m->ccb.tstat) :
                code == 1 ? SCSI_OK : SCSI_FAIL;
    return 1;
}

#endif
