/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - VMware VMXNET3 (Fusion, Workstation, ESXi, auch QEMU): Huelle um den
 * Kartenkern, den sich 6.x und 7.x teilen (drivers/chip/vmxnet3.h) */
#include "../../drivers/chip/vmxnet3.h"

#define CARD        struct vmx
#define X(f)        vmx_##f
#define NC_BUFSZ    VMX_BUFSZ
#define NC_MEM      VMX_REGS
#define NC_REG      pt
#define NC_WIN      (VMX_NR * 1460UL)
#define NC_START(k) vmx_start(&(k)->c)
#define NC_CORK
#define NC_ERR(c)   ((c)->err)
#include "netcard.h"

static int up(struct card *k)
{
    vmx_stop(&k->c);
    return !vmx_probe(&k->c);           /* setzt auch die Fassung wieder */
}

void vmx_init(uint32_t loc)
{
    unsigned line, i, nx, mb = pmem_total_pages() >> 8;
    int io;
    uint64_t bar;
    struct card *k = card_pci(loc, &line);      /* BAR 0: Ringstaende */
    if (!k)
        return;
    bar = pci_bar(loc, 1, &io);                 /* BAR 1: Befehle */
    if (bar && !io)
        k->c.vd = hal_map_io(bar, VMX_REGS);
    if (!k->c.vd)
        return;
    /* Was der Wirt in einem Zug ablegt, muss in die Puffer passen, sonst
     * verwirft er: 20, 60, 180 oder 500, je nach Speicher */
    nx = mb < 15 ? 0 : mb < 60 ? 1 : mb < 120 ? 4 : VMX_NX;
    for (; k->c.nx < nx; k->c.nx++)
        if (!(k->c.memx[k->c.nx] = card_more(VMX_BUFSZ2, &k->c.physx[k->c.nx])))
            break;
    for (i = 0; nx >= 4 && i < VMX_NT; i++) {
        if (!(k->c.memt[i] = card_more(VMX_BUFSZT, &k->c.physt[i])))
            break;
        k->c.tx = i == VMX_NT - 1;
    }
    k->n.win = (VMX_NR + k->c.nx * VMX_NR2) * 1460UL;
    if (up(k)) {
        kprintf("VMXNET3: unbekannte Fassung der Karte\n");
        return;
    }
    vmx_getmac(&k->c);
    memcpy(k->n.mac, k->c.mac, 6);
    card_add(k, "VMXNET3", "VMXNET3", line);
}
