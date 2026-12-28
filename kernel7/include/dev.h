/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Verzeichnis der Geraete (dev.c): was im Rechner steckt und welcher
 * Treiber es bedient. Nur zur Auskunft (NK_DEV_NEXT), im Betrieb fragt niemand hier.
 *
 * Die PCI-Suche und der USB-Kern tragen jedes Geraet ein und stellen es als
 * current->dev ein, solange sein Treiber anlaeuft. Der ruft dev_use, sobald er es
 * wirklich bedient; Platten, die er dabei findet, haengen von selbst daran. */
#ifndef DEV_H
#define DEV_H

#include "proc.h"

struct dev {
    struct dev *next, *up;
    uint32_t id;
    char drv[12];                       /* "" = keiner */
    uint8_t bus, cls;                   /* NKDB_*, NKDC_* */
    uint8_t irq, dma;                   /* 0, FFh = keiner */
    uint16_t loc, vendor, device;
    uint8_t type[4];                    /* wie nk_devinfo.type */
    uint8_t ports;                      /* Bit n: res[n] sind Ports */
    uint32_t res[6], len0;              /* len0: Laenge von res[0], 0 = unbekannt */
    char unit[12];
    char name[];
};

extern uint16_t bios_port[7];           /* COM1 bis 4, LPT1 bis 3; main.c */
extern uint8_t boot_bios;

/* Namen der Treiber hoechstens 11 Zeichen; sie werden kopiert, denn die Texte in
 * drivers/pci.c verschwinden nach dem Start.
 * [T] t kopieren und eintragen, name: "" oder UTF-8. 0 = kein Speicher */
struct dev *dev_add(const struct dev *t, const char *name);
void dev_drop(struct dev *d);           /* [T] auch 0 */
void dev_use(const char *drv);          /* current->dev */
/* ISA-Geraet; dma FFh = keiner */
struct dev *dev_isa(unsigned cls, const char *drv, const char *name, unsigned port,
                    unsigned len, unsigned irq, unsigned dma);
struct blkdev;
struct dev *dev_disk(struct blkdev *b, const char *name);
int32_t dev_next(uint32_t after, struct nk_devinfo *i);

#endif
