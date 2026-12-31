/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VMTOOLS.SYS - Weg zum Wirt in einer VM von VMware (Fusion, Workstation,
 * ESXi) fuer VMTOOLS.EXE: Nachrichtenkanaele und Uhr - AT-DOS 6.10, braucht
 * einen 386
 *
 * CONFIG.SYS:  DEVICE=VMTOOLS.SYS
 *              RUN=VMTOOLS.EXE
 *
 * Nur Transport, kein Wissen ueber die Nachrichten: der Port der "Hintertuer"
 * gehoert in den Ring 0, alles andere macht das Programm. Wartet nie. Auf
 * anderen Rechnern findet er nichts und bleibt weg; gefragt wird der Port nur
 * unter einem Hypervisor oder mit Geraeten von VMware am PCI (wie MOUSE.SYS).
 *
 * Kern chip/vmrpc.h, Auftraege include/vmtools.h. Gebaut mit -zu wie alle
 * Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "../include/vmtools.h"
#include "chip/vmrpc.h"

static struct vmmouse vm;               /* nur fuer vmm_here              */
static struct vmrpc ch[VMT_NCHAN];
static struct vmrpc tk;                 /* Uhr                            */
static unsigned long left[VMT_NCHAN];   /* noch zu lesen                  */

static unsigned long rd32(unsigned char __far *u, unsigned n)
{
    unsigned lo = u[0], hi = 0;
    if (n > 1)
        lo |= (unsigned)u[1] << 8;
    if (n > 2)
        hi = u[2];
    if (n > 3)
        hi |= (unsigned)u[3] << 8;
    return (unsigned long)hi << 16 | lo;
}
static void wr32(unsigned char __far *u, unsigned long v, unsigned n)
{
    unsigned lo = (unsigned)v, hi = (unsigned)(v >> 16);
    u[0] = (unsigned char)lo;
    if (n > 1)
        u[1] = (unsigned char)(lo >> 8);
    if (n > 2)
        u[2] = (unsigned char)hi;
    if (n > 3)
        u[3] = (unsigned char)(hi >> 8);
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned i = q->fn >> 4, n = q->len, j, m;
    unsigned long us;
    struct vmrpc *k;
    int r;

    q->status = DRV_ERR_CMD;
    switch (q->fn & 15) {
    case VMT_OPEN:
        if (n < 4)
            return;
        for (i = 0; i < VMT_NCHAN && ch[i].open; i++)
            ;
        if (i == VMT_NCHAN)
            return;
        left[i] = 0;
        q->len = i;
        q->status = vmr_open(&ch[i], rd32(u, 4)) ? DRV_OK : DRV_ERR_NOTREADY;
        return;
    case VMT_TIME:
        if (n < sizeof(struct vmt_time) || !vmr_time(&tk))
            return;
        wr32(u, tk.r[3], 4);
        us = tk.r[1];                   /* / 1000 ohne 32-Bit-Division    */
        for (m = 0; us >= 1000 && m < 999; m++)
            us -= 1000;
        u[4] = (unsigned char)m;
        u[5] = (unsigned char)(m >> 8);
        q->status = DRV_OK;
        return;
    case VMT_TIMESET:
        vmr_timeset(&tk);
        q->status = DRV_OK;
        return;
    case VMT_ALT:
        if (i != VMR_PTRPOS && (i < VMR_SELLEN || i > VMR_SELPUT))
            return;
        for (j = 0; j + 4 <= n; j += 4)
            wr32(u + j, vmr_cmd(&tk, (unsigned char)i, rd32(u + j, 4)), 4);
        q->status = DRV_OK;
        return;
    }
    if (i >= VMT_NCHAN || !ch[i].open)
        return;
    k = &ch[i];
    q->status = DRV_ERR_NOTREADY;
    switch (q->fn & 15) {
    case VMT_CLOSE:
        vmr_close(k);
        break;
    case VMT_SIZE:
        if (n < 4 || !vmr_size(k, rd32(u, 4)))
            return;
        break;
    case VMT_PUT:
        for (j = 0; j < n; j += 4)
            if (!vmr_put(k, rd32(u + j, n - j)))
                return;
        break;
    case VMT_NEXT:
        if (n < 4 || (r = vmr_next(k)) < 0)
            return;
        q->len = 0;
        left[i] = 0;
        if (r) {
            left[i] = k->r[1];
            wr32(u, k->r[1], 4);
            q->len = 4;
        }
        break;
    case VMT_GET:
        if (n > left[i])
            n = (unsigned)left[i];
        for (j = 0; j < n; j += 4) {
            if (!vmr_get(k))
                return;
            wr32(u + j, k->r[1], n - j);
        }
        j = (n + 3) & ~3u;              /* so viel hat der Wirt gegeben   */
        left[i] = left[i] > j ? left[i] - j : 0;
        q->len = n;
        break;
    case VMT_DONE:
        if (!vmr_done(k))
            return;
        break;
    default:
        q->status = DRV_ERR_CMD;
        return;
    }
    q->status = DRV_OK;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    r->units = 0;                       /* kein Blockgeraet               */
    r->status = DRV_ERR_NODEV;
    if ((!vmm_guest() && pci_find(0x15AD, 0xFFFF, 0) == 0xFFFF) || !vmm_here(&vm) ||
        !vmr_open(&ch[0], VMT_P_RPCI)) {
        dputs("  VMTOOLS.SYS: keine VM von VMware\n");
        return;
    }
    vmr_close(&ch[0]);
    dputs("  VMware gefunden (Uhrzeit, Herunterfahren, Zwischenablage: VMTOOLS.EXE)\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned i;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "VMware-Werkzeuge", 0x5658, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:
    case DRV_RESUME:                    /* nichts zu sichern              */
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        for (i = 0; i < VMT_NCHAN; i++)
            vmr_close(&ch[i]);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
