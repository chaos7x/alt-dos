/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VIOSER.SYS - virtio-serial (QEMU, Proxmox/KVM) fuer den Gastagenten
 * QEMUGA.EXE - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=VIOSER.SYS
 *
 * Legacy-Schnittstelle (drivers/virtio.h, Geraet 1AF4:1003) mit mehreren
 * Ports (VIRTIO_CONSOLE_F_MULTIPORT) nach der VirtIO-Spezifikation 1.0,
 * Abschnitt 5.3 (nur gelesen, eigene Umsetzung). Steuerschlangen 2/3:
 * DEVICE_READY, je Port PORT_ADD -> PORT_READY, PORT_NAME, PORT_OPEN.
 * Datenschlangen eines Ports (0: 0/1, n: 2n+2/2n+3) erst beim Oeffnen.
 *
 * Programme sprechen ueber FAPI_DEVIOCTL (VSER_* in fapi_abi.h): Port
 * nach Namen suchen ("org.qemu.guest_agent.0"), oeffnen, lesen,
 * schreiben. Der Treiber wartet nie lange und arbeitet ohne Interrupt:
 * jede Anfrage holt ab, was angekommen ist; die Schlangen melden keine
 * Interrupts (VRING_AVAIL_F_NO_INTERRUPT) - so stoert das Geraet keinen
 * anderen Treiber am selben PCI-IRQ.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#define VIO_ACK
#include "virtio.h"
#include "../include/fapi_abi.h"
#include "drvinfo.h"

#define F_MULTI     0x00000002UL        /* VIRTIO_CONSOLE_F_MULTIPORT    */
#define C_MAXP      4                   /* Konfiguration: max_nr_ports   */

#define E_READY     0                   /* Steuerereignisse              */
#define E_ADD       1
#define E_REMOVE    2
#define E_PREADY    3
#define E_CONSOLE   4
#define E_OPEN      6
#define E_NAME      7

#define NPORT       8
#define CRX_N       8                   /* Puffer der Steuerschlange     */
#define CRX_SZ      64
#define DRX_N       8                   /* Empfangspuffer je Port        */
#define DRX_SZ      256
#define DTX_SZ      1024

static unsigned io;
static struct vq crx, ctx;
static struct {
    unsigned char  used, gone, host, guest, qok;
    unsigned long  id;
    char           name[40];
    struct vq      rx, tx;
    unsigned       cur, off;            /* angefangener Empfangspuffer   */
    unsigned long  clen;
    unsigned char  txbusy;
} pt[NPORT];
static char line[100];

static void noint(struct vq *v)
{
    VQ_AV(v)[0] = 1;                    /* VRING_AVAIL_F_NO_INTERRUPT    */
}

/* auf den benutzten Ring warten (bis t Takte) -> 0 fertig */
static int vq_wait(struct vq *v, unsigned t)
{
    static unsigned long ln;
    unsigned t0 = ticks();
    while (VQ_US(v)[1] == v->last)
        if ((unsigned)(ticks() - t0) > t)
            return 1;
    vq_get(v, &ln);
    return 0;
}

/* Steuernachricht an das Geraet */
static void ctl_send(unsigned long id, unsigned ev, unsigned val)
{
    unsigned char __far *b = MK_FP(ctx.sel, ctx.bytes);
    *(unsigned long __far *)b = id;
    *(unsigned short __far *)(b + 4) = ev;
    *(unsigned short __far *)(b + 6) = val;
    vq_desc(&ctx, 0, ctx.phys + ctx.bytes, 8, 0, 0);
    vq_put(&ctx, 0);
    vq_kick(&ctx);
    vq_wait(&ctx, 50);
}

static int slot_of(unsigned long id, int make)
{
    int i, f = -1;
    for (i = 0; i < NPORT; i++) {
        if (pt[i].used && pt[i].id == id)
            return i;
        if (!pt[i].used && f < 0)
            f = i;
    }
    if (make && f >= 0) {
        pt[f].used = 1;
        pt[f].gone = pt[f].host = pt[f].guest = 0;
        pt[f].id = id;
        pt[f].name[0] = 0;
        return f;
    }
    return -1;
}

/* angekommene Steuernachrichten abarbeiten */
static void ctl_poll(void)
{
    static unsigned long ln;
    unsigned char __far *b;
    unsigned h, k;
    int s;
    unsigned long id;
    unsigned ev, val;

    vio_isr(io);                  /* Interruptleitung loslassen    */
    while ((h = vq_get(&crx, &ln)) != 0xFFFF) {
        if (h >= CRX_N)
            continue;
        b = MK_FP(crx.sel, crx.bytes + h * CRX_SZ);
        id = *(unsigned long __far *)b;
        ev = *(unsigned short __far *)(b + 4);
        val = *(unsigned short __far *)(b + 6);
        if (ev == E_ADD && (s = slot_of(id, 1)) >= 0) {
            pt[s].gone = 0;             /* abgezogen und wieder da       */
            ctl_send(id, E_PREADY, 1);
        } else if (ev == E_ADD)
            ctl_send(id, E_PREADY, 0);  /* mehr Ports als wir fassen     */
        else if ((s = slot_of(id, 0)) >= 0) {
            if (ev == E_NAME) {
                for (k = 0; k + 8 < ln && k < sizeof(pt[s].name) - 1; k++)
                    pt[s].name[k] = b[8 + k];
                pt[s].name[k] = 0;
            } else if (ev == E_OPEN)
                pt[s].host = val != 0;
            else if (ev == E_REMOVE)
                pt[s].gone = 1;
        }
        vq_desc(&crx, h, crx.phys + crx.bytes + h * CRX_SZ, CRX_SZ, VD_WRITE, 0);
        vq_put(&crx, h);
        vq_kick(&crx);
    }
}

static unsigned rxq(unsigned long id) { return id ? (unsigned)(2 * id + 2) : 0; }

/* Datenschlangen des Ports einrichten -> 0 ok */
static int port_queues(int s)
{
    unsigned i;
    if (pt[s].qok)
        return 0;
    if (vq_setup(io, rxq(pt[s].id), &pt[s].rx, DRX_N * DRX_SZ) ||
        vq_setup(io, rxq(pt[s].id) + 1, &pt[s].tx, DTX_SZ))
        return 1;
    noint(&pt[s].rx);
    noint(&pt[s].tx);
    for (i = 0; i < DRX_N; i++) {
        vq_desc(&pt[s].rx, i, pt[s].rx.phys + pt[s].rx.bytes + i * DRX_SZ, DRX_SZ, VD_WRITE, 0);
        vq_put(&pt[s].rx, i);
    }
    vq_kick(&pt[s].rx);
    pt[s].cur = 0xFFFF;
    pt[s].txbusy = 0;
    pt[s].qok = 1;
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, t0;
    unsigned long hf;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((loc = vio_find(0x1003, 0x1043, 0)) == 0xFFFF) {
        dputs("  VIOSER.SYS: kein virtio-serial gefunden\n");
        return;
    }
    if (!(io = vio_bar(loc))) {
        dputs("  VIOSER.SYS: Register nicht erreichbar (BAR ueber 4 GB?)\n");
        return;
    }
    hf = vio_begin(io, F_MULTI);
    p = scat(line, "  VirtIO-Seriell (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = vio_where(p, io);
    if (!(hf & F_MULTI) || vq_setup(io, 2, &crx, CRX_N * CRX_SZ) || vq_setup(io, 3, &ctx, 16)) {
        scat(p, !(hf & F_MULTI) ? ": ohne Ports (nur Konsole)\n" : ": kein Speicher\n");
        dputs(line);
        vio_status(io, VS_FAILED);
        return;
    }
    noint(&crx);
    noint(&ctx);
    for (i = 0; i < CRX_N; i++) {
        vq_desc(&crx, i, crx.phys + crx.bytes + i * CRX_SZ, CRX_SZ, VD_WRITE, 0);
        vq_put(&crx, i);
    }
    vio_status(io, VS_ACK | VS_DRIVER | VS_DOK);
    vio_ackirq(loc, io);                /* Konfig.-Interrupt quittieren   */
    vq_kick(&crx);
    ctl_send(0, E_READY, 1);
    t0 = ticks();                       /* Ports und Namen abwarten      */
    while ((unsigned)(ticks() - t0) < 30)
        ctl_poll();
    scat(p, "\n");
    dputs(line);
    for (i = 0; i < NPORT; i++)
        if (pt[i].used) {
            p = scat(line, "    Port ");
            p = udec(p, (unsigned)pt[i].id);
            p = scat(p, ": ");
            p = scat(p, pt[i].name[0] ? pt[i].name : "(ohne Namen)");
            scat(p, "\n");
            dputs(line);
        }
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned fn = q->fn & 15, k, n, got;
    int s = q->fn >> 4;
    unsigned char __far *b;

    ctl_poll();
    q->status = DRV_OK;
    if (fn == VSER_FIND) {
        for (s = 0; s < NPORT; s++) {
            if (!pt[s].used || pt[s].gone)
                continue;
            for (k = 0; k < q->len && pt[s].name[k] == u[k]; k++)
                ;
            if (k == q->len && !pt[s].name[k]) {
                q->len = s;
                return;
            }
        }
        q->status = DRV_ERR_NOTREADY;
        return;
    }
    if (s >= NPORT || !pt[s].used || pt[s].gone) {
        q->status = DRV_ERR_NOTREADY;
        return;
    }
    switch (fn) {
    case VSER_OPEN:
        if (port_queues(s)) {
            q->status = DRV_ERR_IO;
            return;
        }
        pt[s].guest = 1;
        ctl_send(pt[s].id, E_OPEN, 1);
        return;
    case VSER_CLOSE:
        pt[s].guest = 0;
        ctl_send(pt[s].id, E_OPEN, 0);
        return;
    case VSER_STATE:
        q->len = pt[s].host;
        return;
    case VSER_READ:
        if (!pt[s].qok) {
            q->status = DRV_ERR_NOTREADY;
            return;
        }
        got = 0;
        while (got < q->len) {
            if (pt[s].cur == 0xFFFF) {
                pt[s].cur = vq_get(&pt[s].rx, &pt[s].clen);
                pt[s].off = 0;
                if (pt[s].cur == 0xFFFF)
                    break;
                if (pt[s].cur >= DRX_N) {   /* (kann nicht sein)         */
                    pt[s].cur = 0xFFFF;
                    continue;
                }
            }
            b = MK_FP(pt[s].rx.sel, pt[s].rx.bytes + pt[s].cur * DRX_SZ);
            n = (unsigned)pt[s].clen - pt[s].off;
            if (n > q->len - got)
                n = q->len - got;
            for (k = 0; k < n; k++)
                u[got + k] = b[pt[s].off + k];
            got += n;
            pt[s].off += n;
            if (pt[s].off >= (unsigned)pt[s].clen) {    /* Puffer zurueck */
                k = pt[s].cur;
                vq_desc(&pt[s].rx, k, pt[s].rx.phys + pt[s].rx.bytes + k * DRX_SZ,
                        DRX_SZ, VD_WRITE, 0);
                vq_put(&pt[s].rx, k);
                vq_kick(&pt[s].rx);
                pt[s].cur = 0xFFFF;
            }
        }
        q->len = got;
        return;
    case VSER_WRITE:
        if (!pt[s].qok) {
            q->status = DRV_ERR_NOTREADY;
            return;
        }
        if (pt[s].txbusy && vq_wait(&pt[s].tx, 0)) {
            q->len = 0;                 /* letzter Puffer noch beim Wirt */
            q->status = DRV_ERR_NOTREADY;
            return;
        }
        pt[s].txbusy = 0;
        n = q->len > DTX_SZ ? DTX_SZ : q->len;
        b = MK_FP(pt[s].tx.sel, pt[s].tx.bytes);
        for (k = 0; k < n; k++)
            b[k] = u[k];
        vq_desc(&pt[s].tx, 0, pt[s].tx.phys + pt[s].tx.bytes, n, 0, 0);
        vq_put(&pt[s].tx, 0);
        vq_kick(&pt[s].tx);
        if (vq_wait(&pt[s].tx, 20))
            pt[s].txbusy = 1;           /* spaeter abholen               */
        q->len = n;
        return;
    }
    q->status = DRV_ERR_CMD;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, DRVF_IOCTL | DRVF_DEINIT, "VirtIO seriell",
                     io, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Geraet zuruecksetzen */
        vio_status(io, 0);
        vio_unack();
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
