/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VIOBAL.SYS - virtio-balloon (QEMU, Proxmox/KVM) - AT-DOS 6.6,
 * braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=VIOBAL.SYS   (und RUN=QEMUGA.EXE, der fragt ihn
 *              jede Sekunde an)
 *
 * Legacy-Schnittstelle (drivers/virtio.h, Geraet 1AF4:1002) nach der
 * VirtIO-Spezifikation 1.0, Abschnitt 5.5 (nur gelesen, eigene
 * Umsetzung). Der Wirt setzt in der Geraetekonfiguration num_pages
 * (Seiten zu 4 KB, die der Gast abgeben soll); der Treiber holt so viele
 * Seiten beim Kernel (DH_PAGES - ab 1 MB, fehlt eine, gibt der
 * dynamische Platten-Cache ab), meldet ihre Nummern ueber die Schlange 0
 * (aufblasen) und traegt die Zahl in "actual" ein. Sinkt num_pages,
 * meldet er Seiten ueber Schlange 1 (ablassen) und gibt sie danach dem
 * Kernel zurueck. Schlange 2 (VIRTIO_BALLOON_F_STATS_VQ) liefert dem
 * Wirt Speicherzahlen (frei, gesamt, verfuegbar, Cache) - Proxmox zeigt
 * damit den echten Verbrauch der VM an.
 *
 * Treiber haben keinen eigenen Takt: QEMUGA.EXE ruft jede Sekunde
 * DosDevIOCtl(VBAL_POLL) (im Abfragebetrieb, alle Schlangen ohne
 * Interrupt). Ohne QEMUGA wirkt nur der Stand beim Start.
 * MEM zaehlt die abgegebenen Seiten unter "System".
 *
 * Der Treiber laesst immer max(2 MB, RAM/16) verfuegbar (frei + Cache);
 * mehr gibt er nicht ab, auch wenn der Wirt es verlangt ("actual"
 * bleibt dann kleiner als num_pages, wie bei Linux ohne Speicher).
 *
 * Grenze: Liste der abgegebenen Seiten in einem Kernelsegment (64 KB =
 * 16.384 Seiten = 64 MB).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#define VIO_ACK
#include "virtio.h"
#include "../include/fapi_abi.h"
#include "drvinfo.h"

#define F_TELL      0x00000001UL        /* VIRTIO_BALLOON_F_MUST_TELL_HOST */
#define F_STATS     0x00000002UL        /* VIRTIO_BALLOON_F_STATS_VQ     */

#define BATCH       256                 /* Seiten je Meldung (1 KB)      */
#define MAXPG       16384UL             /* Liste: ein Segment zu 64 KB   */
#define NSTAT       4

static unsigned io, lsel, stats;
static struct vq qin, qde, qst;
static unsigned long nb;                /* abgegebene Seiten             */
static unsigned long pgv;               /* DH_PAGES                      */
static unsigned long mi[3];             /* RAM, frei, verfuegbar (KB)    */
static unsigned long ln;
static unsigned char nomem;             /* Kernel gab zuletzt nichts     */
static char line[100];

static unsigned long cfg_target(void)
{
    unsigned long t = vio_c32(io, 0);
    return t > MAXPG ? MAXPG : t;
}

static void set_actual(void)
{
    vio_w32(io, 4, ((unsigned long)((unsigned)(nb >> 16)) << 16) | ((unsigned)nb));
}

static int wait_used(struct vq *v, unsigned t)
{
    unsigned t0 = ticks();
    while (VQ_US(v)[1] == v->last)
        if ((unsigned)(ticks() - t0) > t)
            return 1;
    vq_get(v, &ln);
    return 0;
}

/* n Seitennummern aus dem Puffer der Schlange q melden */
static int tell(struct vq *v, unsigned n)
{
    vq_desc(v, 0, v->phys + v->bytes, (unsigned long)(n << 2), 0, 0);
    vq_put(v, 0);
    vq_kick(v);
    return wait_used(v, 100);
}

/* Statistik in den Puffer, Wirt anstossen (Kopf: u16 tag, u64 Wert) */
static void put_stats(void)
{
    static const unsigned tag[NSTAT] = { 4, 5, 6, 7 };  /* frei, gesamt,
                                                          verfuegbar, Cache */
    unsigned char __far *b = MK_FP(qst.sel, qst.bytes);
    unsigned long kb;
    unsigned i;

    devhlp(DH_PAGES, (unsigned)mi, 2, 0);
    for (i = 0; i < NSTAT; i++) {
        kb = i == 0 ? mi[1] : i == 1 ? mi[0] : i == 2 ? mi[2] :
             mi[2] > mi[1] ? mi[2] - mi[1] : 0;
        *(unsigned short __far *)(b + i * 10) = tag[i];
        *(unsigned long __far *)(b + i * 10 + 2) = kb << 10;
        *(unsigned long __far *)(b + i * 10 + 6) = kb >> 22;
    }
    vq_desc(&qst, 0, qst.phys + qst.bytes, NSTAT * 10, 0, 0);
    vq_put(&qst, 0);
    vq_kick(&qst);
}

/* Untergrenze des verfuegbaren Speichers in KB */
static unsigned long reserve(void)
{
    unsigned long r = mi[0] >> 4;
    return r < 2048 ? 2048 : r;
}

/* eine Runde: bis BATCH Seiten aufblasen oder ablassen -> 1 = weiter */
static int step(unsigned long target)
{
    unsigned long __far *lst = MK_FP(lsel, 0);
    unsigned long __far *b;
    unsigned n, i;

    if (nb < target && !nomem) {
        devhlp(DH_PAGES, (unsigned)mi, 2, 0);   /* Reserve: verfuegbar nie */
        if (mi[2] < reserve() + (BATCH << 2)) { /* KB: Reserve + diese Runde  */
            nomem = 1;
            return 0;
        }
        b = MK_FP(qin.sel, qin.bytes);
        n = target - nb > BATCH ? BATCH : (unsigned)(target - nb);
        for (i = 0; i < n; i++) {
            if (devhlp(DH_PAGES, (unsigned)&pgv, 0, 0)) {
                nomem = 1;              /* bis der Wirt neu fragt         */
                break;
            }
            b[i] = pgv;
            lst[nb + i] = pgv;
        }
        if (!i)
            return 0;
        if (tell(&qin, i)) {         /* Wirt antwortet nicht: zurueck  */
            for (n = 0; n < i; n++) {
                pgv = b[n];
                devhlp(DH_PAGES, (unsigned)&pgv, 1, 0);
            }
            return 0;
        }
        nb += i;
        set_actual();
        return !nomem;
    }
    if (nb > target) {
        b = MK_FP(qde.sel, qde.bytes);
        n = nb - target > BATCH ? BATCH : (unsigned)(nb - target);
        for (i = 0; i < n; i++)
            b[i] = lst[nb - 1 - i];
        if (tell(&qde, n))           /* erst melden, dann benutzen     */
            return 0;
        for (i = 0; i < n; i++) {
            pgv = b[i];
            devhlp(DH_PAGES, (unsigned)&pgv, 1, 0);
        }
        nb -= n;
        set_actual();
        return 1;
    }
    return 0;
}

static unsigned long last_target = 0xFFFFFFFFUL;

static void poll(int rounds)
{
    unsigned long t;
    if (stats && VQ_US(&qst)[1] != qst.last) {  /* Wirt will Zahlen      */
        vq_get(&qst, &ln);
        put_stats();
    }
    t = cfg_target();
    if (t != last_target) {             /* neue Vorgabe: wieder versuchen */
        last_target = t;
        nomem = 0;
    }
    while (rounds-- && step(t))
        ;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc;
    unsigned long hf;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((loc = vio_find(0x1002, 0x1045, 0)) == 0xFFFF) {
        dputs("  VIOBAL.SYS: kein virtio-balloon gefunden\n");
        return;
    }
    if (!(io = vio_bar(loc))) {
        dputs("  VIOBAL.SYS: Register nicht erreichbar (BAR ueber 4 GB?)\n");
        return;
    }
    hf = vio_begin(io, F_TELL | F_STATS);
    stats = (hf & F_STATS) != 0;
    p = scat(line, "  VirtIO-Balloon (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = vio_where(p, io);
    lsel = devhlp(DH_KSEG, 0, 0, 0);
    if (!lsel || vq_setup(io, 0, &qin, BATCH * 4) || vq_setup(io, 1, &qde, BATCH * 4) ||
        (stats && vq_setup(io, 2, &qst, NSTAT * 10))) {
        scat(p, ": kein Speicher\n");
        dputs(line);
        vio_status(io, VS_FAILED);
        return;
    }
    VQ_AV(&qin)[0] = 1;                 /* VRING_AVAIL_F_NO_INTERRUPT     */
    VQ_AV(&qde)[0] = 1;
    if (stats)
        VQ_AV(&qst)[0] = 1;
    vio_status(io, VS_ACK | VS_DRIVER | VS_DOK);
    vio_ackirq(loc, io);                /* Konfig.-Interrupt quittieren   */
    if (stats)
        put_stats();                    /* erster Puffer wartet beim Wirt */
    poll(64);                           /* Vorgabe beim Start             */
    p = scat(p, stats ? ", Statistik" : "");
    p = scat(p, ", abgegeben ");
    p = udec(p, (unsigned)(nb >> 8));   /* 256 Seiten = 1 MB              */
    scat(p, " MB\n");
    dputs(line);
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

static void ioctl(struct drv_ioc __far *q)
{
    q->status = DRV_OK;
    if ((q->fn & 15) != VBAL_POLL) {
        q->status = DRV_ERR_CMD;
        return;
    }
    poll(8);                            /* bis 8 MB je Aufruf            */
    q->len = (unsigned)(nb >> 8);       /* -> MB beim Wirt               */
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "VirtIO Ballon\0", io, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:
    case DRV_RESUME:                    /* VM: nichts zu tun             */
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: alles zurueck      */
        while (nb && step(0))
            ;
        vio_status(io, 0);
        vio_unack();
        r->status = nb ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
