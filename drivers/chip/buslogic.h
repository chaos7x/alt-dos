/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern BusLogic MultiMaster im 32-Bit-Betrieb (BT-948,
 * BT-958, BT-946C, BT-956C, BT-445, BT-74x), gemeinsam fuer 6.x und 7.x.
 * Regeln und Zugriffsnamen: hw.h, Auftraege: scsi.h, Einrichten: x54x.h.
 *
 * Der Rechner legt Befehlsblock (CCB) und Mailboxen in den Speicher, die
 * Firmware der Karte macht den Rest samt Aushandeln von Wide und Ultra;
 * fertig ist ein Befehl, wenn sie die Eingangs-Mailbox beschrieben hat.
 * Nachgelesen: Linux drivers/scsi/BusLogic.c, BusLogic.h (Befehle, Aufbau
 * von CCB und Mailbox). Hervorgegangen aus BUSLOGIC.SYS.
 *
 * Ablauf der Huelle:
 *   p.io, mem, phys, pci setzen; x5_reset, x5_ready, bl_info, bl_setup;
 *   danach x5_irq im Interrupt
 *   Auftrag: bl_go, warten bis bl_done; Frist um: x5_reset, x5_ready,
 *   bl_setup und dem Bus eine halbe Sekunde lassen
 */
#ifndef BUSLOGIC_H
#define BUSLOGIC_H
#include "x54x.h"

/* DMA-Puffer, auf 4 Byte, eine Speicherseite nicht noetig */
#define BL_BUFSZ    (sizeof(struct bl_mem))

struct bl_ccb {
    uint8_t  op, dir, cdblen, senselen;
    uint32_t len, data;
    uint8_t  rsv1[2], hstat, tstat;
    uint8_t  id, lun;
    uint8_t  cdb[12];
    uint8_t  rsv2[6];
    uint32_t sense;
};
struct bl_mbox {
    uint32_t ccb;
    uint8_t  b[3];
    uint8_t  code;                      /* aus: 1 = starten; ein: fertig  */
};
struct bl_mem {
    struct bl_ccb  ccb;                 /* 40 Byte                        */
    struct bl_mbox out, in;             /* hintereinander                 */
#if SCSI_SEGS > 1
    struct { uint32_t len, phys; } sg[SCSI_SEGS];
#endif
};

struct bl {
    struct x54 p;                       /* Ports, Modell, Firmware ...    */
    /* von der Huelle */
    volatile struct bl_mem HWPTR mem;
    uint32_t phys;                      /* seine physische Adresse        */
    uint8_t  pci;                       /* 1 = PCI: ISA-Port abschalten   */
    /* von bl_info */
    uint8_t  wide;                      /* 1 = 16 IDs                     */
    uint8_t  bios;                      /* Karten-BIOS an (Adresse >> 12) */
};

#define BLB_XMBOX   0x81                /* Mailboxen mit 32-Bit-Adresse   */
#define BLB_XSETUP  0x8D                /* erweiterte Auskunft            */
#define BLB_ISAPORT 0x95                /* ISA-Port waehlen, 6 = aus      */

/* --- Einrichten ---------------------------------------------------------- */

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
static uint8_t bl_info(struct bl *c)    /* 0 = kein BusLogic              */
{
    uint8_t v, n;
    x5_info(&c->p);
    c->bios = 0;
    c->wide = 0;                        /* Byte 13 Bit 0                  */
    if (c->p.bl && x5_out(&c->p, BLB_XSETUP) && x5_out(&c->p, 14)) {
        for (n = v = 0; n < 14; n++) {
            v = x5_in(&c->p);
            if (n == 1)
                c->bios = v;
        }
        c->wide = v & 1;
        (void)x5_end(&c->p);
    }
    return c->p.bl;
}
#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

/* BT-445S (VL-Bus) mit Firmware vor 3.37 und eingeschaltetem Karten-BIOS:
   die Karte trifft Adressen ueber 16 MB falsch, wenn sie dort liegen, wo
   ihr BIOS gespiegelt ist (bekannt aus Linux BusLogic.c). 1 = so eine */
static uint8_t bl_bad445(struct bl *c)
{
    return c->bios && c->p.model[0] == '4' && c->p.model[1] == '4' &&
           c->p.model[2] == '5' && c->p.model[3] == 'S' &&
           (c->p.fw[0] < '3' || (c->p.fw[0] == '3' && (c->p.fw[1] < '3' ||
            (c->p.fw[1] == '3' && c->p.fw[2] < '7'))));
}

/* Mailboxen anmelden, bei PCI den ISA-Port abschalten; 0 = die Karte
   kennt keine 32-Bit-Mailboxen */
static uint8_t bl_setup(struct bl *c)
{
    uint32_t a = c->phys + sizeof(struct bl_ccb);
    uint8_t i;

    if (c->pci && x5_out(&c->p, BLB_ISAPORT)) {
        (void)x5_out(&c->p, 6);
        (void)x5_end(&c->p);
    }
    c->mem->out.code = c->mem->in.code = 0;
    if (!x5_out(&c->p, BLB_XMBOX) || !x5_out(&c->p, 1))
        return 0;
    for (i = 0; i < 4; i++, a >>= 8)
        if (!x5_out(&c->p, (uint8_t)a))
            return 0;
    return x5_end(&c->p);
}

/* --- Auftrag ------------------------------------------------------------- */

static void bl_go(struct bl *c, struct scsi_req *q)
{
    volatile struct bl_mem HWPTR m = c->mem;
    uint8_t i;

    m->ccb.op = 0;                      /* Initiator, ein Speicherstueck  */
    m->ccb.dir = q->dir == SCSI_IN ? 0x08 : q->dir == SCSI_OUT ? 0x10 : 0x18;
    m->ccb.cdblen = q->cdblen;
    m->ccb.senselen = 1;                /* 1 = nicht selbst holen         */
    m->ccb.len = q->ns ? q->seg[0].len : 0;
    m->ccb.data = q->ns ? q->seg[0].phys : 0;
#if SCSI_SEGS > 1
    if (q->ns > 1) {
        for (i = 0; i < q->ns; i++) {
            m->sg[i].len = q->seg[i].len;
            m->sg[i].phys = q->seg[i].phys;
        }
        m->ccb.op = 2;                  /* mit Liste                      */
        m->ccb.len = (uint32_t)q->ns * 8;
        m->ccb.data = c->phys + sizeof(struct bl_ccb) + 2 * sizeof(struct bl_mbox);
    }
#endif
    m->ccb.hstat = m->ccb.tstat = 0;
    m->ccb.id = q->id;
    m->ccb.lun = 0;
    m->ccb.sense = 0;
    for (i = 0; i < 12; i++)
        m->ccb.cdb[i] = i < q->cdblen ? q->cdb[i] : 0;
    q->sensed = 0;
    m->in.code = 0;
    m->out.ccb = c->phys;
    m->out.code = 1;
    (void)x5_out(&c->p, X5B_START);         /* nimmt sie es nicht an, greift  */
}                                       /* die Frist der Huelle           */

static uint8_t bl_done(struct bl *c, struct scsi_req *q)
{
    volatile struct bl_mem HWPTR m = c->mem;
    uint8_t code = m->in.code;

    if (!code)
        return 0;
    m->in.code = 0;
    if (m->ccb.hstat == 0x11)           /* keine Antwort auf die Auswahl  */
        q->rc = SCSI_NODEV;
    else if (m->ccb.tstat == 2)
        q->rc = SCSI_CHECK;
    else if (m->ccb.tstat && !m->ccb.hstat)
        q->rc = SCSI_RC(m->ccb.tstat);
    else                                /* 0Ch: Ziel lieferte weniger     */
        q->rc = (code == 1 || code == 4) && !m->ccb.tstat && (m->ccb.hstat == 0 ||
                (m->ccb.hstat == 0x0C && !SCSI_FULL(q->cdb[0]))) ? SCSI_OK : SCSI_FAIL;
    return 1;
}

#endif
