/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MPTSCSI.SYS - LSI Fusion-MPT: 53C1030 ("LSI Logic Parallel") und
 * SAS1064/1068 ("LSI Logic SAS") in VMware, VirtualBox und QEMU: Platten,
 * Wechselplatten und CD-ROMs - AT-DOS 6.10
 *
 * CONFIG.SYS:  BASEDEV=MPTSCSI.SYS [/NOIRQ]
 *
 * Kern: chip/mpt.h, Huelle: scsihull.h. 5.x (seit 5.9): dieselbe Quelle als
 * 286-Code, 32-Bit-Zugriffe aus hw386.h.
 */
#ifndef CPU386                          /* 5.x                            */
#include "hw386.h"
#define DRV_SUSPEND 8                   /* Kernel ohne APM-Schlaf         */
#define DRV_RESUME  9
#define CDA_MAX     2048                /* kein READ CD                   */
#endif
#define SL_HULL
#define SL_CDBOUT
#include "scsilib.h"
#include "chip/mpt.h"

#define HBA         "MPTSCSI"
#define HBA_NAME    "LSI Logic (Fusion-MPT)"
#define HB_CARD     struct mpt
#define HB_BYTES    MP_BYTES
#define HB_START    3000                /* SAS sucht erst seine Geraete   */
#define HB_SPIN     0                   /* fertig sieht man nur per Port  */
#define HB_VENDOR   0x1000
#define HB_IDS(c)   mpt_ids(c)
#define X(f)        mpt_##f
/* 53C1030, SAS1064, SAS1064E, SAS1068, SAS1068E */
static const unsigned hb_ids[] = { 0x0030, 0x0050, 0x0056, 0x0054, 0x0058, 0 };
#include "scsihull.h"

#pragma code_seg("ITEXT", "ICODE")
static int hb_card(struct hb *h, unsigned dev)
{
    unsigned long v = pci_rd(h->ploc, 0x10);        /* BAR 0: Ports       */
    (void)dev;
    h->io = h->c.io = (unsigned)v & 0xFFFC;
    return !(v & 1) || !h->io || claim(RES_IO, h->io, 256) == 1;
}
