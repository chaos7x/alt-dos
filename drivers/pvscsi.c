/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PVSCSI.SYS - VMware Paravirtual SCSI (PCI 15AD:07C0): Platten,
 * Wechselplatten und CD-ROMs in VMware, Proxmox und QEMU - AT-DOS 6.10
 *
 * CONFIG.SYS:  BASEDEV=PVSCSI.SYS [/NOIRQ]
 *
 * Kern: chip/pvscsi.h, Huelle: scsihull.h.
 */
#define SL_HULL
#define SL_CDBOUT
#include "scsilib.h"
#include "chip/pvscsi.h"

#define HBA         "PVSCSI"
#define HBA_NAME    "VMware Paravirtual SCSI"
#define HB_CARD     struct pv
#define HB_BYTES    PV_BYTES
#define HB_START    100
#define HB_SPIN     200
#define HB_VENDOR   0x15AD
#define HB_IDS(c)   PV_IDS
#define X(f)        pv_##f
static const unsigned hb_ids[] = { 0x07C0, 0 };
#include "scsihull.h"

#pragma code_seg("ITEXT", "ICODE")
/* Register: das erste Speicherfenster (BAR 0, bei VMware BAR 1) */
static int hb_card(struct hb *h, unsigned dev)
{
    unsigned long v = 0;
    unsigned b, s;
    (void)dev;
    for (b = 0x10; b < 0x28; b += 4) {
        v = pci_rd(h->ploc, b);
        if (!(v & 1) && (v & ~0xFUL))
            break;
        v = 0;
    }
    if (!v || ((v & 6) == 4 && pci_rd(h->ploc, b + 4)))
        return 1;                       /* keins oder ueber 4 GB          */
    v &= ~0xFUL;
    s = devhlp(DH_PHYSMAP, (unsigned)(v >> 16), PV_REGS, (unsigned)v);
    h->c.reg = MK_FP(s, 0);
    return !s;
}
