/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Diagnose (apps/task_sysinfo.c): was es nur hier gibt, vor allem die
 * Seite "Geraete". Wird dort per #include eingebunden, Texte ANSI. */
#include "devkind.h"

static struct fapi_devinfo dv;

/* SCSI fuellt die Felder im Namen mit Leerzeichen auf */
static void squeeze(const char *s)
{
    short n = 0;
    for (; *s; s++)
        if (*s != ' ' || s[1] != ' ')
            tmp[n++] = *s;
    tmp[n] = 0;
    O(tmp);
}
/* Name: wie es sich nennt, sonst Hersteller und Baustein, sonst die Art */
static void dev_name(const struct fapi_devinfo *d)
{
    int with = 1;
    const char *v, *c;
#ifdef __GNUC__
    if (d->cls == DEVC_CPU && cpu_name(&cn, 0)) {
        S(cn.s);
        return;
    }
#endif
    if (d->name[0]) {
        squeeze(d->name);
        return;
    }
    if (d->bus != DEVB_PCI) {
        S(dev_kind(d));
        if (d->cls == DEVC_DRIVE && d->type[0] == 1 && d->device < 6) {
            S(", ");
            S(fdt[d->device]);
        }
        return;
    }
    v = pci_vendor(d->vendor);
    c = pci_chip(d->vendor, d->device, &with);
    if (v) {
        S(v);
        ch(' ');
    }
    if (c)
        S(c);
    if (!c || with) {
        if (c)
            ch(' ');
        S(dev_kind(d));
    }
}
static void hex32(unsigned long v)
{
    if (v >> 16)
        X((WORD)(v >> 16), 4);
    X((WORD)v & 0xFFFF, v >> 16 || v > 0xFFF ? 4 : 3);
}
static void dev_row(const struct fapi_devinfo *d, short deep)
{
    static const char *const tempo[] = { "12", "1,5", "480", "5000" };
    short i, n = 0;
    row();
    while (deep--)
        S("    ");
    dev_name(d);
    T();
    S(dev_kind(d));
    T();
    S(d->driver[0] ? d->driver : d->cls == DEVC_CPU || d->cls == DEVC_FIRMWARE ||
      d->cls == DEVC_BRIDGE || d->cls == DEVC_DRIVE ? "" : "keiner");
    T();
    if (d->irq)
        N(d->irq);
    T();
    if (d->drives)
        drives(d->drives);
    else if (d->bus == DEVB_PCI) {
        S("PCI ");
        N(d->loc >> 8);
        ch(':');
        N((d->loc >> 3) & 31);
        ch('.');
        N(d->loc & 7);
    } else if (d->bus == DEVB_USB) {
        S("USB ");
        N(d->loc >> 8);
        S(", ");
        S(tempo[d->loc & 3]);
        S(" Mbit/s");
    } else if (d->bus == DEVB_ISA)
        S("ISA");
    else
        S(d->cls == DEVC_FIRMWARE ? "" : d->unit);
    T();                                /* ab hier nur in den Eigenschaften */
    if (d->dma < 8)
        N(d->dma);
    T();
    for (i = 0; i < 6; i++) {
        if (!d->res[i])
            continue;
        if (n++)
            S(", ");
        S((d->ports >> i) & 1 ? "Port " : "Speicher ");
        hex32(d->res[i]);
        if (!i && d->len0 > 1) {
            ch('-');
            hex32(d->res[i] + d->len0 - 1);
        }
        ch('h');
    }
    T();
    if (d->vendor) {
        X(d->vendor, 4);
        ch(':');
        X(d->device, 4);
    }
    T();
    if (d->cls == DEVC_DRIVE || d->cls == DEVC_FIRMWARE)
        S(d->unit);
}
/* Was an parent haengt, mit allem darunter */
static void dev_tree(unsigned parent, short deep, unsigned char bus)
{
    struct fapi_devinfo d;
    unsigned i;
    for (i = 1; !DosDevInfo(i, &d); i++)
        if (d.parent == parent && (parent || d.bus == bus)) {
            dev_row(&d, deep);
            if (deep < 7)
                dev_tree(d.id, deep + 1, 0);
        }
}
static void p_dev(void)
{
    WORD i, n = 0;
    if (DosDevInfo(0, &dv))             /* liest neu; Platz 0: Prozessor  */
        return;
    dev_row(&dv, 0);
    dev_tree(0, 0, DEVB_NONE);
    dev_tree(0, 0, DEVB_PCI);
    dev_tree(0, 0, DEVB_USB);
    dev_tree(0, 0, DEVB_ISA);
    for (i = 0; !DosDevInfo(i, &dv); i++)
        if (!dv.driver[0] && (dv.bus == DEVB_PCI || dv.bus == DEVB_USB) && dv.cls != DEVC_BRIDGE)
            n++;
    sec("");
    if (n) {
        S("Ohne Treiber: ");
        N(n);
    } else
        S("Alle Ger\xE4te haben einen Treiber.");
}
/* Name der Karte am Ort loc, dahinter in Klammern folgt die Kennung */
static void dev_pci(WORD loc)
{
    WORD i;
    for (i = 0; !DosDevInfo(i, &dv); i++)
        if (dv.bus == DEVB_PCI && dv.loc == loc) {
            dev_name(&dv);
            S(", ");
        }
}
/* Modell der n-ten Platte, der Name wie bei DosDiskInfo */
static void disk_model(const char *unit)
{
    WORD i;
    for (i = 0; !DosDevInfo(i, &dv); i++)
        if (dv.cls == DEVC_DRIVE && s_eq(dv.unit, unit) && dv.name[0]) {
            squeeze(dv.name);
            return;
        }
    S("Festplatte");
}
/* Belegte Ports und Leitungen: jedes Geraet, das einen Treiber hat */
static void dev_scan(void)
{
    WORD i;
    short k;
    for (i = 1; !DosDevInfo(i, &dv); i++) {     /* 0 laese alles neu       */
        if (!dv.driver[0])
            continue;
        if (dv.name[0]) {
            GuiOemToAnsi(dv.name, tmp);
        } else
            scpy(tmp, dev_kind(&dv), 60);
        if (dv.irq)
            rline(3, dv.irq, 1, tmp, 0, dv.driver);
        if (dv.dma < 8)
            rline(2, dv.dma, 1, tmp, 0, dv.driver);
        for (k = 0; k < 6; k++)
            if ((dv.ports >> k) & 1 && dv.res[k])
                rline(1, (WORD)dv.res[k], !k && dv.len0 ? (WORD)dv.len0 : 1, tmp, 0, dv.driver);
    }
}
