/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MEGASAS.SYS - LSI MegaRAID SAS 8708 (SAS1078) und 9260 (SAS2108), in
 * Proxmox und QEMU "megasas" bzw. "megasas-gen2": Platten, Wechselplatten
 * und CD-ROMs - AT-DOS 6.10
 *
 * CONFIG.SYS:  BASEDEV=MEGASAS.SYS [/NOIRQ]
 *
 * Kern: chip/megasas.h, Huelle: scsihull.h.
 */
#define SL_HULL
#define SL_CDBOUT
#include "scsilib.h"
#include "chip/megasas.h"

#define HBA         "MEGASAS"
#define HBA_NAME    "LSI MegaRAID SAS"
#define HB_CARD     struct ms
#define HB_BYTES    MS_BYTES
#define HB_START    6000                /* Firmware startet erst          */
#define HB_SPIN     200
#define HB_VENDOR   0x1000
#define HB_IDS(c)   ((c)->nld)
#define X(f)        ms_##f
static const unsigned hb_ids[] = { 0x0060, 0x007C, 0x0079, 0x0078, 0 };
#include "scsihull.h"

#pragma code_seg("ITEXT", "ICODE")
/* Register an Ports: SAS1078 BAR 2, SAS2108 BAR 0 */
static int hb_card(struct hb *h, unsigned dev)
{
    unsigned long v;
    unsigned b;
    h->c.bits = dev == 0x0060 || dev == 0x007C ? 0x80000000UL : 5UL;
    for (b = 0x10; b < 0x28; b += 4) {
        v = pci_rd(h->ploc, b);
        if ((v & 1) && (v & 0xFFFC)) {
            h->io = h->c.io = (unsigned)v & 0xFFFC;
            return claim(RES_IO, h->io, 256) == 1;
        }
        if (!(v & 1) && (v & 6) == 4)   /* 64-Bit-Fenster: zwei Plaetze   */
            b += 4;
    }
    return 1;
}
