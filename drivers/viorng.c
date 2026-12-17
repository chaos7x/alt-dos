/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VIORNG.SYS - virtio-rng (QEMU, Proxmox/KVM): Zufall vom Wirt fuer den
 * Entropie-Pool des Kernels - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=VIORNG.SYS
 *
 * Legacy-Schnittstelle (drivers/virtio.h, Geraet 1AF4:1005) nach der
 * VirtIO-Spezifikation 1.0, Abschnitt 5.4 (nur gelesen, eigene
 * Umsetzung): eine Schlange, der Treiber legt schreibbare Puffer hinein,
 * das Geraet fuellt sie mit Zufall des Wirts (Proxmox: „VirtIO RNG“,
 * Quelle /dev/urandom). Beim Start und nach dem Aufwachen (DRV_RESUME)
 * holt der Treiber 64 Byte und mischt sie per DH_ENTROPY in den Pool,
 * aus dem FAPI_RANDOM liest (TLS, SSH, Schluessel) - bisher nur der
 * Zeitpunkt der Hardware-Interrupts, in einer frisch gestarteten VM
 * duenn. Ohne Interrupt (NO_INTERRUPT), kein Blockgeraet.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "virtio.h"
#include "drvinfo.h"

#define SEED        64                  /* Byte je Abholung              */

static unsigned io;
static struct vq rq;
static char line[80];
static unsigned got;
static unsigned char sbuf[SEED];        /* DH_ENTROPY liest aus dem DS    */

/* einen Puffer fuellen lassen und in den Pool mischen -> Bytes */
static unsigned seed(void)
{
    static unsigned long len;           /* -zu: nicht auf dem Stapel     */
    unsigned t0, h, i;
    unsigned char __far *b;

    vq_desc(&rq, 0, rq.phys + rq.bytes, SEED, VD_WRITE, 0);
    vq_put(&rq, 0);
    vq_kick(&rq);
    t0 = ticks();
    while ((h = vq_get(&rq, &len)) == 0xFFFF)
        if ((unsigned)(ticks() - t0) > 50)
            return 0;                   /* Wirt liefert nicht (Rate)     */
    if (h != 0 || !len)
        return 0;
    if (len > SEED)
        len = SEED;
    b = MK_FP(rq.sel, rq.bytes);
    for (i = 0; i < (unsigned)len; i++) {
        sbuf[i] = b[i];
        b[i] = 0;
    }
    devhlp(DH_ENTROPY, 0, (unsigned)sbuf, (unsigned)len);
    for (i = 0; i < SEED; i++)          /* keine Spur im Treiber          */
        sbuf[i] = 0;
    return (unsigned)len;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((loc = vio_find(0x1005, 0x1044, 0)) == 0xFFFF) {
        dputs("  VIORNG.SYS: kein virtio-rng gefunden\n");
        return;
    }
    if (!(io = vio_bar(loc))) {
        dputs("  VIORNG.SYS: Register nicht erreichbar (BAR ueber 4 GB?)\n");
        return;
    }
    vio_begin(io, 0);
    p = scat(line, "  VirtIO-Zufall (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = vio_where(p, io);
    if (vq_setup(io, 0, &rq, SEED)) {
        scat(p, ": kein Speicher\n");
        dputs(line);
        vio_status(io, VS_FAILED);
        return;
    }
    VQ_AV(&rq)[0] = 1;                  /* VRING_AVAIL_F_NO_INTERRUPT     */
    vio_status(io, VS_ACK | VS_DRIVER | VS_DOK);
    got = seed();
    p = scat(p, ", ");
    p = udec(p, got);
    scat(p, " Byte in den Entropie-Pool\n");
    dputs(line);
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, DRVF_SUSPEND | DRVF_DEINIT, "VirtIO Zufall",
                     io, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:                   /* nichts zu sichern              */
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* neuer Zufall nach dem Schlaf   */
        seed();
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Geraet zuruecksetzen */
        vio_status(io, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
