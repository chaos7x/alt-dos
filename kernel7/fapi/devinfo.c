/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Geraete und Treiber (SYSINFO, LSPCI)
 *
 * Alles kommt aus NK_DEV_NEXT; die Aufrufe der 6.x sind Ausschnitte davon. Die
 * Liste wird mit Platz 0 neu gelesen und bleibt bis dahin gleich, auch wenn
 * inzwischen jemand einen Stick abzieht. */
#include "lib.h"
#include "../../include/drv.h"

_Static_assert(DEVC_HUB == NKDC_HUB && DEVC_DRIVE == NKDC_DRIVE && DEVB_USB == NKDB_USB &&
               DEVC_FIRMWARE == NKDC_FIRMWARE, "DEVC_* wie NKDC_*");

#define MAXDEV  64
static struct nk_devinfo *dev;          /* bleibt bis zum Ende des Programms */
static unsigned ndev;

static unsigned load(int again)
{
    uint32_t id = NKDV_FIRST - 1;       /* davor steht, was sich nie aendert */
    unsigned n = 0;
    if (dev && !again)
        return 0;
    if (!dev) {
        unsigned a = DosAllocMem(MAXDEV * sizeof *dev);
        if (FAPI_FAILED(a))
            return a;
        dev = (struct nk_devinfo *)a;
        id = 0;
    } else
        while (n < ndev && dev[n].id < NKDV_FIRST)
            n++;
    for (ndev = n; ndev < MAXDEV && !nk2(NK_DEV_NEXT, id, &dev[ndev]); ndev++)
        id = dev[ndev].id;
    return 0;
}

/* duerfen Programme SSE benutzen? (fapi/crypt32.c) */
unsigned lib_sse(void)
{
    struct nk_devinfo d;
    return !nk2(NK_DEV_NEXT, NKDV_CPU - 1, &d) && d.id == NKDV_CPU && d.type[0] > 1;
}

unsigned DosDevInfo(unsigned i, struct fapi_devinfo *d)
{
    const struct nk_devinfo *n;
    unsigned k = load(!i);
    if (k)
        return k;
    if (i >= ndev)
        return FAPI_ERR_NOMORE;
    n = &dev[i];
    memset(d, 0, sizeof *d);
    d->id = n->id;
    d->parent = n->parent;
    d->bus = n->bus;
    d->cls = n->cls;
    d->irq = n->irq;
    d->dma = n->dma;
    d->loc = n->loc;
    d->vendor = n->vendor;
    d->device = n->device;
    d->ports = n->ports;
    memcpy(d->type, n->type, sizeof d->type);
    for (k = 0; k < 6; k++)
        d->res[k] = n->res[k];
    d->len0 = n->len0;
    d->drives = n->volumes;
    memcpy(d->driver, n->driver, sizeof d->driver);
    memcpy(d->unit, n->unit, sizeof d->unit);
    lib_cp437(d->name, sizeof d->name, n->name, lib_len(n->name));
    return 0;
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* i-tes Geraet, das der erste Vertreter seines Treibers ist */
static const struct nk_devinfo *first(unsigned i)
{
    unsigned k, m;
    for (k = 0; k < ndev; k++) {
        if (!dev[k].driver[0])
            continue;
        for (m = 0; !same(dev[m].driver, dev[k].driver); m++)
            ;
        if (m == k && !i--)
            return &dev[k];
    }
    return 0;
}

/* Laufwerke an Geraet d, auch hinter Hubs und Sticks */
static uint32_t below(const struct nk_devinfo *d)
{
    uint32_t m = 0, up;
    unsigned k, j;
    for (k = 0; k < ndev; k++)
        for (up = dev[k].volumes ? dev[k].parent : 0; up;) {
            if (up == d->id)
                m |= dev[k].volumes;
            for (j = 0; j < ndev && dev[j].id != up; j++)
                ;
            /* der naechste Treiber darueber bedient das Laufwerk nicht selbst */
            up = j < ndev && !dev[j].driver[0] ? dev[j].parent : 0;
        }
    return m;
}

unsigned DosDrvInfo(unsigned i, struct fapi_drvinfo *q)
{
    const struct nk_devinfo *d;
    unsigned k = load(!i);
    if (k)
        return k;
    d = first(i);
    if (!d)
        return FAPI_ERR_NOMORE;
    memset(q, 0, sizeof *q);
    memcpy(q->name, d->driver, sizeof q->name - 1);
    q->kind = 1;
    for (k = 0; k < ndev; k++)
        if (same(dev[k].driver, d->driver))
            q->drives |= below(&dev[k]);
    for (k = 0; k < 26; k++)
        q->units = (unsigned char)(q->units + (q->drives >> k & 1));
    return 0;
}

static const struct { const char *drv, *text; } about[] = {
    { "IDE", "IDE/ATAPI" }, { "AHCI", "SATA (AHCI)" }, { "NVME", "NVMe" },
    { "VIOBLK", "VirtIO-Platte" }, { "VIOSCSI", "VirtIO-SCSI" }, { "VIONET", "VirtIO-Netz" },
    { "BUSLOGIC", "BusLogic (SCSI)" }, { "AHA154X", "Adaptec AHA-154x (SCSI)" },
    { "NCR8XX", "NCR/LSI 53C8xx (SCSI)" }, { "AIC7XXX", "Adaptec AIC-7xxx (SCSI)" },
    { "RTL8139", "Realtek RTL8139" }, { "E100", "Intel PRO/100" }, { "UHCI", "USB 1.1 (UHCI)" },
    { "OHCI", "USB 1.1 (OHCI)" }, { "EHCI", "USB 2.0 (EHCI)" }, { "XHCI", "USB 3.0 (xHCI)" },
    { "USBHUB", "USB-Hub" }, { "USBHID", "USB-Tastatur und -Maus" }, { "USBSTOR", "USB-Speicher" },
    { "USBPRINT", "Drucker an USB" },
    { "FLOPPY", "Diskettenlaufwerke" }, { "KBD", "Tastatur" }, { "MOUSE", "PS/2-Maus" },
    { "SERIAL", "Serielle Anschl\x81sse" }, { "PARPORT", "Druckeranschl\x81sse" },
    { "DISPLAY", "Anzeigedienst" }, { "SB", "Sound Blaster, AdLib, MPU-401" },
    { "AC97", "AC'97" }, { "ES137X", "Ensoniq AudioPCI" }, { "HDA", "HD Audio" },
};

unsigned DosDrvDdi(unsigned i, struct drv_info *q)
{
    static const unsigned char cls[] = {
        DRVC_OTHER, DRVC_DISK, DRVC_NET, DRVC_DISPLAY, DRVC_AUDIO, DRVC_INPUT, DRVC_INPUT,
        DRVC_SERIAL, DRVC_SERIAL, DRVC_OTHER, DRVC_OTHER, DRVC_DISK, DRVC_DISK
    };
    const struct nk_devinfo *d;
    unsigned k = load(0);
    if (k)
        return k;
    d = first(i);
    if (!d)
        return FAPI_ERR_NOMORE;
    memset(q, 0, sizeof *q);
    q->version = DRVI_VERSION;
    q->size = sizeof *q;
    q->cls = d->cls < sizeof cls ? cls[d->cls] : DRVC_OTHER;
    q->bus = d->bus;                    /* DRVB_* zaehlen gleich */
    q->caps = d->irq ? DRVF_IRQ : 0;
    q->irq = d->irq;
    q->dma = d->dma;
    q->io = d->ports & 1 ? (unsigned short)d->res[0] : 0;
    q->pci = d->bus == NKDB_PCI ? d->loc : 0xFFFF;
    for (k = 0; k < sizeof about / sizeof *about; k++)
        if (same(about[k].drv, d->driver))
            memcpy(q->desc, about[k].text, lib_len(about[k].text));
    return 0;
}

/* n-te Belegung eines bedienten Geraets */
static unsigned res(unsigned n, struct fapi_res *q)
{
    unsigned k, j;
    memset(q, 0, sizeof *q);
    for (k = 0; k < ndev; k++) {
        const struct nk_devinfo *d = &dev[k];
        if (!d->driver[0])
            continue;
        memcpy(q->owner, d->driver, sizeof q->owner - 1);
        q->len = 1;
        if (d->irq && !n--) {
            q->type = 3;
            q->start = d->irq;
            return 0;
        }
        if (d->dma < 8 && !n--) {
            q->type = 2;
            q->start = d->dma;
            return 0;
        }
        for (j = 0; j < 6; j++)
            if (d->ports >> j & 1 && d->res[j] && !n--) {
                q->type = 1;
                q->start = (unsigned short)d->res[j];
                if (!j && d->len0)
                    q->len = (unsigned short)d->len0;
                return 0;
            }
    }
    return FAPI_ERR_NOMORE;
}

unsigned DosBusInfo(unsigned what, unsigned i, void *buf)
{
    struct fapi_pcidev *p = buf;
    unsigned k = load(!i);
    if (k)
        return k;
    if (what == BUS_RES)
        return res(i, buf);
    if (what != BUS_PCI)
        return FAPI_ERR_NOMORE;
    for (k = 0; k < ndev; k++)
        if (dev[k].bus == NKDB_PCI && !i--) {
            p->loc = dev[k].loc;
            p->vendor = dev[k].vendor;
            p->device = dev[k].device;
            p->cls = dev[k].type[0];
            p->sub = dev[k].type[1];
            p->progif = dev[k].type[2];
            p->irq = dev[k].irq ? dev[k].irq : 0xFF;
            return 0;
        }
    return FAPI_ERR_NOMORE;
}

/* Den Prozessor kennt das Programm selbst besser (CPUID): cpu ist immer 4 */
unsigned DosSysInfo(struct fapi_sysinfo *s)
{
    struct nk_sysinfo k;
    unsigned i, r = load(1), fd = 0;
    if (r)
        return r;
    memset(s, 0, sizeof *s);
    s->cpu = 4;
    nk1(NK_SYSINFO, &k);
    s->kernel_kb = (unsigned short)(k.kernel_pages * 4);
    s->conv_kb = (unsigned short)k.low_kb;
    for (i = 0; i < ndev; i++) {
        const struct nk_devinfo *d = &dev[i];
        unsigned n = d->name[0] ? (unsigned)(d->name[3] - '1') : 0;
        if (d->irq < 16 && d->irq && d->driver[0])
            s->irq_used |= (unsigned short)(1u << d->irq);
        if (d->id == NKDV_CPU)
            s->fpu = d->type[0] ? d->type[0] + 1 : 0;      /* 3: SSE */
        else if (d->id == NKDV_BIOS) {
            s->model = (unsigned char)d->device;
            memcpy(s->bios_date, d->unit, 8);
            memcpy(s->bios_name, d->name, sizeof s->bios_name);
        } else if (d->id == NKDV_VBIOS)
            memcpy(s->vbios_name, d->name, sizeof s->vbios_name);
        else if (d->cls == NKDC_DISPLAY)
            s->vga = 1;
        else if (d->cls == NKDC_SERIAL && n < 4)
            s->com[n] = (unsigned short)d->res[0];
        else if (d->cls == NKDC_PARALLEL && d->bus != NKDB_USB && n < 3)
            s->lpt[n] = (unsigned short)d->res[0];
        else if (d->cls == NKDC_DRIVE && d->type[0] == 1 && fd < 2)
            s->fdtype[fd++] = (unsigned char)d->device;
    }
    s->bios_name[63] = s->vbios_name[63] = 0;
    s->irq_used |= 0x0007;              /* Uhr, Tastatur, zweiter Controller */
    return 0;
}
