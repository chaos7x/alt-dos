/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Verzeichnis der Geraete, siehe include/dev.h
 *
 * Ein Eintrag kostet 96 Byte (mit langem Namen 128), ein Rechner hat zehn bis
 * dreissig. Prozessor und BIOS stehen immer da und brauchen keinen. */
#include "dev.h"
#include "fs.h"
#include "drivers/pci.h"

static struct dev *all, **end = &all;
static struct mutex lock = MUTEX_INIT(lock);
static uint32_t last = NKDV_FIRST - 1;
uint16_t bios_port[7];
uint8_t boot_bios;

struct dev *dev_add(const struct dev *t, const char *name)
{
    uint32_t n = strlen(name);
    struct dev *d = kmalloc(sizeof *d + n + 1);
    if (!d)
        return 0;
    *d = *t;
    memcpy(d->name, name, n + 1);
    d->next = 0;
    mutex_lock(&lock);
    d->id = ++last;
    *end = d;
    end = &d->next;
    mutex_unlock(&lock);
    return d;
}

void dev_drop(struct dev *d)
{
    struct dev **p, *k;
    if (!d)
        return;
    mutex_lock(&lock);
    for (p = &all; (k = *p) != 0;) {
        if (k->up == d)                 /* haengt dann am naechsten davor */
            k->up = d->up;
        if (k == d)
            *p = k->next;
        else
            p = &k->next;
    }
    end = p;
    mutex_unlock(&lock);
    kfree(d);
}

void dev_use(const char *drv)
{
    if (current->dev)
        ksnprintf(current->dev->drv, sizeof current->dev->drv, "%s", drv);
}

struct dev *dev_isa(unsigned cls, const char *drv, const char *name, unsigned port,
                    unsigned len, unsigned irq, unsigned dma)
{
    struct dev d = {
        .bus = NKDB_ISA, .cls = (uint8_t)cls, .irq = (uint8_t)irq,
        .dma = (uint8_t)dma, .ports = 1, .res = { port }, .len0 = len
    };
    if (drv)
        ksnprintf(d.drv, sizeof d.drv, "%s", drv);
    return dev_add(&d, name);
}

struct dev *dev_disk(struct blkdev *b, const char *name)
{
    struct dev d = { .up = current->dev, .bus = NKDB_NONE, .cls = NKDC_DRIVE, .dma = 0xFF };
    memcpy(d.unit, b->name, sizeof d.unit);
    d.type[0] = b->kind;
    return dev_add(&d, name);
}

/* Wie sich das BIOS im ROM ab phys nennt: der laengste Text, am liebsten einer mit
 * "BIOS" darin. Meldungen mit Platzhaltern (SeaBIOS) und Bitmuster, die nur zufaellig
 * nach Text aussehen, zaehlen nicht. Kostet auf einem alten Rechner einige Dutzend ms,
 * daher erst, wenn jemand fragt */
static void rom_text(uint32_t phys, uint32_t len, char *out)
{
    const uint8_t *p = hal_p2v(phys);
    uint32_t i, n, k, m, best = 0, plus, good, gap;

    for (i = 0; i < len; i += n + 1) {
        for (n = plus = good = gap = 0; i + n < len && p[i + n] >= ' ' && p[i + n] < 0x7F; n++) {
            uint8_t c = p[i + n];
            good += c == ' ' || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
            gap |= c == ' ';
            if (c == '%')
                good = 0;
            if (n >= 3 && !memcmp(p + i + n - 3, "BIOS", 4))
                plus = 1000;
        }
        if (n >= 7 && !memcmp(p + i, "SeaBIOS", 7)) {
            memcpy(out, "SeaBIOS", 8);
            return;
        }
        if (n < 8 || good < n - n / 4 || !(gap | plus) || n + plus <= best)
            continue;
        best = n + plus;
        for (k = m = 0; k + 14 < n; k++)        /* "... IBM COMPATIBLE 486 BIOS ..." */
            if (!memcmp(p + i + k, "IBM COMPATIBLE", 14))
                m = k + 14;
        while (m < n && p[i + m] == ' ')
            m++;
        for (k = 0; m < n && k < NK_DEVNAME - 1; m++)
            out[k++] = (char)p[i + m];
        while (k && out[k - 1] == ' ')
            k--;
        out[k] = 0;
    }
}

static int32_t fixed(uint32_t id, struct nk_devinfo *i)
{
    i->bus = NKDB_NONE;
    i->id = id;
    i->dma = 0xFF;
    if (id == NKDV_CPU) {
        i->cls = NKDC_CPU;
        i->type[0] = hal_fpu;
        ksnprintf(i->name, sizeof i->name, "%s", hal_cpu_name());
        return 0;
    }
    i->cls = NKDC_FIRMWARE;
    if (id == NKDV_BIOS && !boot_bios)
        memcpy(i->name, "UEFI", 5);
    else if (id == NKDV_BIOS) {
        const uint8_t *p = hal_p2v(0xFFFF5);
        unsigned k;
        for (k = 0; k < 8 && p[k] >= ' ' && p[k] < 0x7F; k++)
            i->unit[k] = (char)p[k];
        i->device = p[9];
        rom_text(0xF0000, 0xFFF0, i->name);
    } else {
        if (!boot_bios || *(const uint16_t *)hal_p2v(0xC0000) != 0xAA55)
            return -1;
        i->device = 0xFFFF;
        rom_text(0xC0000, 0x800, i->name);      /* vorn steht der Hersteller */
        if (!i->name[0])
            rom_text(0xC0000, *(const uint8_t *)hal_p2v(0xC0002) * 512u, i->name);
    }
    return 0;
}

int32_t dev_next(uint32_t after, struct nk_devinfo *i)
{
    const struct dev *d;
    unsigned k;

    memset(i, 0, sizeof *i);
    while (after < NKDV_FIRST - 1)
        if (!fixed(++after, i))
            return 0;
    mutex_lock(&lock);
    for (d = all; d && d->id <= after; d = d->next)
        ;
    if (d) {
        i->id = d->id;
        i->parent = d->up ? d->up->id : 0;
        i->bus = d->bus;
        i->cls = d->cls;
        i->irq = d->irq;
        i->dma = d->dma;
        i->loc = d->loc;
        i->vendor = d->vendor;
        i->device = d->device;
        i->ports = d->ports;
        i->len0 = d->len0;
        memcpy(i->type, d->type, sizeof i->type);
        for (k = 0; k < 6; k++)
            i->res[k] = d->res[k];
        memcpy(i->unit, d->unit, sizeof i->unit);
        memcpy(i->driver, d->drv, sizeof d->drv);
        ksnprintf(i->name, sizeof i->name, "%s", d->name);
    }
    mutex_unlock(&lock);
    if (!d)
        return NK_E_NOTFOUND;
    i->volumes = blk_vols(d);           /* vergleicht nur die Adresse */
    return 0;
}
