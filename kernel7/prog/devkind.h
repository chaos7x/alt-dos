/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Diagnose und Geraete-Manager: was fuer ein Geraet es ist, ANSI */
#include "../../apps/pcinames.h"

static const char *dev_kind(const struct fapi_devinfo *d)
{
    static const char *const k[] = {
        "Ger\xE4t", "Laufwerkscontroller", "Netzwerkkarte", "Grafikkarte", "Soundkarte", "Tastatur",
        "Maus", "Serieller Anschluss", "Druckeranschluss", "USB-Controller", "Br\xFC" "cke", "Laufwerk",
        "Diskettencontroller", "Prozessor", "BIOS", "USB-Hub"
    };
    unsigned char s = d->type[1];
    if (d->cls == DEVC_DRIVE)
        return d->type[0] == 2 ? "CD-Laufwerk" : d->type[0] ? "Diskettenlaufwerk" : "Festplatte";
    if (d->cls == DEVC_FIRMWARE && d->id == 3)
        return "Video-BIOS";
    if (d->cls == DEVC_FIRMWARE && d->name[0] == 'U' && d->name[1] == 'E')
        return "Firmware";
    if (d->bus == DEVB_USB && d->cls == DEVC_DISK)
        return "USB-Speicher";
    if (d->bus == DEVB_USB && d->cls == DEVC_OTHER)
        return "USB-Ger\xE4t";
    if (d->bus == DEVB_PCI && d->type[0] == 1)
        return s == 0 ? "SCSI-Controller" : s == 1 ? "IDE-Controller" : s == 6 ? "SATA-Controller" :
               s == 8 ? "NVMe-Laufwerk" : k[DEVC_DISK];
    if (d->bus == DEVB_PCI && d->type[0] == 6)
        return s == 0 ? "Hostbr\xFC" "cke" : s == 1 ? "ISA-Br\xFC" "cke" : s == 4 ? "PCI-Br\xFC" "cke" : k[DEVC_BRIDGE];
    if (d->bus == DEVB_ISA && d->cls == DEVC_DISK && d->res[0] == 0x1F0)
        return "IDE-Anschluss 1";
    if (d->bus == DEVB_ISA && d->cls == DEVC_DISK && d->res[0] == 0x170)
        return "IDE-Anschluss 2";
    return k[d->cls < sizeof(k) / sizeof(k[0]) ? d->cls : 0];
}
