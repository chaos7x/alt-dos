/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.10 - VMXNET3.SYS: die Netzkarte "vmxnet3" von VMware (Fusion,
 * Workstation, ESXi; auch QEMU und Proxmox). Die Huelle steht in nethull.h,
 * die Karte selbst kennt chip/vmxnet3.h (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "chip/vmxnet3.h"

#define NET_WATCH   "VMXNET3"
#define HULL_NAME   "VMXNET3"
#define HULL_CARD   struct vmx
#define X(f)        vmx_##f
#define HULL_BUFSZ  VMX_BUFSZ
#define HULL_FIND   find
#define HULL_CORK
#define HULL_10G
#define HULL_WHERE(p) hex(hex(p, (unsigned)(ph >> 16), 4), (unsigned)ph, 4)
struct drv_req;
static int find(struct drv_req __far *r);
static unsigned long ph;
#include "nethull.h"

static unsigned char card_up(void)
{
    vmx_stop(&card);
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */

/* BAR bar einblenden -> Selektor, 0 = geht nicht */
static unsigned map(unsigned bar)
{
    unsigned long v = pci_rd(ploc, bar);
    unsigned i;
    if ((v & 1) || (v & 6) == 4 && pci_rd(ploc, bar + 4) || !(v & ~0xFUL)) {
        MSG("Register nicht erreichbar (BAR)\n");
        return 0;
    }
    ph = v & ~0xFUL;
    i = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), VMX_REGS, (unsigned)ph);
    if (!i)
        MSG("kein Platz zum Einblenden der Register\n");
    return i;
}

static int find(struct drv_req __far *r)
{
    unsigned i, k;
    (void)r;
    dev = 0x07B0;
    ploc = pci_find(0x15AD, dev, 0);
    if (ploc == 0xFFFF) {
        MSG("keine VMXNET3-Karte von VMware gefunden\n");
        return -1;
    }
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    /* Speicher + Busmaster, INTx erlaubt */
    pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) & ~0x0400U | 0x0006, 2);
    i = map(0x14);
    if (!i)
        return -1;
    k = map(0x10);
    if (!k)
        return -1;
    card.vd = MK_FP(i, 0);
    card.pt = MK_FP(k, 0);
    return 0;
}

static const char *card_first(struct drv_req __far *r)
{
    unsigned i, k, m;
    static unsigned long kb[3];
    (void)r;
    /* mehr Puffer nach freiem Speicher: 20, 60, 180 oder 500; was der Wirt in
       einem Zug ablegt, muss hineinpassen, sonst verwirft er */
    k = devhlp(DH_PAGES, (unsigned)kb, 2, 0) || kb[2] < 16384UL ? 0 :
        kb[2] < 65536UL ? 1 : kb[2] < 131072UL ? 4 : VMX_NX;
    for (; card.nx < k; card.nx++) {
        i = devhlp(DH_DMABUF, 0, VMX_BUFSZ2, (unsigned)&card.physx[card.nx]);
        if (!i)
            break;
        card.memx[card.nx] = MK_FP(i, 0);
    }
    for (i = 0; k >= 4 && i < VMX_NT; i++) {
        m = devhlp(DH_DMABUF, 0, VMX_BUFSZT, (unsigned)&card.physt[i]);
        if (!m)
            break;
        card.memt[i] = MK_FP(m, 0);
        card.tx = i == VMX_NT - 1;
    }
    card_up();
    if (!vmx_probe(&card)) {
        MSG("unbekannte Fassung der Karte\n");
        return 0;
    }
    vmx_getmac(&card);
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];
    return "VMware VMXNET3";
}
#pragma code_seg("_TEXT", "CODE")
