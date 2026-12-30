/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Geraete-Manager (apps/task_devmgr.c): die Geraete einsammeln. Hier
 * nennt sie der Kernel samt Treiber (DosDevInfo), es ist nichts zu erraten.
 * Wird dort per #include eingebunden, Texte ANSI. */
#include "devkind.h"

static struct fapi_devinfo dx[NDEV];    /* zu dv[], id 0 = steht nicht im Verzeichnis */
static unsigned devsum;                 /* aendert sich, wenn etwas kommt oder geht */

static unsigned char dev_cat(const struct fapi_devinfo *d)
{
    static const unsigned char c[] = { C_OTHER, C_SCSI, C_NET, C_DISP, C_AUDIO, C_KBD, C_MOUSE, C_PORT,
                                       C_PORT, C_USB, C_SYS, C_DISK, C_FDC, C_SYS, C_SYS, C_USB };
    if (d->cls == DEVC_DRIVE)
        return d->type[0] == 2 ? C_CD : d->type[0] ? C_FDD : C_DISK;
    if (d->cls == DEVC_DISK && d->bus == DEVB_USB)
        return C_USB;
    if (d->cls == DEVC_DISK && (d->bus == DEVB_PCI ? d->type[1] == 1 || d->type[1] == 6 : same(d->driver, "IDE")))
        return C_IDE;
    if (d->cls == DEVC_OTHER && d->bus == DEVB_PCI && (d->type[0] == 5 || d->type[0] == 8))
        return C_SYS;
    return c[d->cls < sizeof(c) ? d->cls : 0];
}
/* so nennt es sich, sonst Hersteller und Baustein, sonst die Art -> line */
static void dev_label(const struct fapi_devinfo *d)
{
    static struct cpuname cn;
    const char *v, *c;
    int with = 1;
    short i, n = 0;
    line[0] = 0;
    if (d->cls == DEVC_CPU && cpu_name(&cn, 0)) {
        add(line, cn.s);
        return;
    }
    if (d->name[0]) {
        add_oem(line, d->name);
        for (i = 0; line[i]; i++)       /* SCSI fuellt mit Leerzeichen auf */
            if (line[i] != ' ' || line[i + 1] != ' ')
                line[n++] = line[i];
        while (n && line[n - 1] == ' ')
            n--;
        line[n] = 0;
        if (d->cls == DEVC_FIRMWARE) {
            scat(line, " (", 40);
            scat(line, dev_kind(d), 40);
            add(line, ")");
        }
        return;
    }
    if (d->bus == DEVB_PCI) {
        if ((v = pci_vendor(d->vendor)) != 0) {
            add(line, v);
            add(line, " ");
        }
        if ((c = pci_chip(d->vendor, d->device, &with)) != 0) {
            add(line, c);
            if (with)
                add(line, " ");
        }
    }
    if (with)
        add(line, dev_kind(d));
    if (d->cls == DEVC_DRIVE && d->type[0] == 1 && d->device < 6) {
        add(line, " (");
        add(line, fdt[d->device]);
        add(line, ")");
    }
}
static unsigned dev_sum(void)
{
    struct fapi_devinfo d;
    unsigned i, s = 0;
    for (i = 0; !DosDevInfo(i, &d); i++)
        s = s * 31 + d.id * 7 + (unsigned char)d.driver[0] + d.drives;
    return s;
}
/* fest eingebaut, bedient der Kernel; im Verzeichnis stehen sie nicht */
static void board_devs(void)
{
    static const struct { const char *n; unsigned short io[3], len[3]; signed char irq; } t[] = {
        { "Systemzeitgeber", { 0x40 }, { 4 }, 0 },
        { "Programmierbarer Interruptcontroller", { 0x20, 0xA0 }, { 2, 2 }, 2 },
        { "DMA-Controller", { 0x00, 0x80, 0xC0 }, { 0x10, 0x10, 0x20 }, -1 },
        { "Echtzeituhr (CMOS)", { 0x70 }, { 2 }, 8 },
        { "Systemlautsprecher", { 0x61 }, { 1 }, -1 },
        { "Numerischer Coprozessor", { 0xF0 }, { 0x10 }, 13 } };
    struct dev *d;
    short i, k;
    for (i = 0; i < 6 - !si.fpu; i++) {
        d = newdev(C_SYS, S_KERNEL, isabr, t[i].n);
        for (k = 0; k < 3; k++)
            if (t[i].len[k])
                addres(d, R_IO, t[i].io[k], t[i].len[k]);
        if (t[i].irq >= 0)
            addres(d, R_IRQ, t[i].irq, 1);
        if (i == 2)
            addres(d, R_DMA, 4, 1);
    }
}
static void collect(void)
{
    static struct fapi_devinfo x;
    struct dev *d;
    short i, j, k, up_;
    unsigned n;
    memset(dx, 0, sizeof(dx));
    devsum = dev_sum();
    for (n = 0; !DosDevInfo(n, &x); n++)
        if (x.bus == DEVB_PCI && pcibus < 0) {
            pcibus = nd;
            newdev(C_SYS, S_KERNEL, pc, "PCI-Bus");
        }
    for (n = 0; !DosDevInfo(n, &x) && nd < NDEV - 8; n++) {
        dev_label(&x);
        i = nd;
        d = newdev(dev_cat(&x), x.cls == DEVC_BRIDGE || x.cls == DEVC_CPU || x.cls == DEVC_FIRMWARE ||
                   dev_cat(&x) == C_SYS ? S_NONEED : S_NODRV, pc, line);
        dx[i] = x;
        if (x.driver[0]) {
            d->drv = (signed char)find_drv(x.driver);
            d->st = S_OK | S_MAIN;
        }
        if (x.bus == DEVB_PCI && npt < NPCIT) {
            pt[npt].loc = x.loc;
            pt[npt].vendor = x.vendor;
            pt[npt].device = x.device;
            pt[npt].cls = x.type[0];
            pt[npt].sub = x.type[1];
            pt[npt].progif = x.type[2];
            phw[npt][0] = 0;
            d->pci = (signed char)npt++;
            if (x.type[0] == 6 && x.type[1] == 1 && isabr < 0)
                isabr = i;
        }
        if (x.irq)
            addres(d, R_IRQ, x.irq, 1);
        if (x.dma < 8)
            addres(d, R_DMA, x.dma, 1);
        for (k = 0; k < 6; k++)
            if (x.res[k])
                addres(d, (x.ports >> k) & 1 ? R_IO : R_MEM, x.res[k], k ? 1 : x.len0);
    }
    if (isabr < 0) {
        isabr = nd;
        newdev(C_SYS, S_KERNEL, pc, "ISA-Bus");
    }
    /* woran es haengt; ein Laufwerk bedient der Treiber darueber */
    for (i = 0; i < nd; i++) {
        if (!dx[i].id)
            continue;
        dv[i].par = (signed char)(dx[i].bus == DEVB_PCI ? pcibus : dx[i].bus == DEVB_ISA ? isabr : pc);
        for (j = 0; j < nd; j++)
            if (dx[i].parent && dx[j].id == dx[i].parent)
                dv[i].par = (signed char)j;
        if (dx[i].cls != DEVC_DRIVE)
            continue;
        dv[i].disk = 0;
        for (up_ = dv[i].par; up_ > 0 && dv[i].drv < 0; up_ = dv[up_].par)
            dv[i].drv = dv[up_].drv;
        dv[i].st = dv[i].drv < 0 ? S_KERNEL : S_OK;
    }
    board_devs();
}

/* ---- Eigenschaften --------------------------------------------------------- */
static const struct fapi_devinfo *info(const struct dev *d) { return &dx[d - dv]; }

/* Laufwerke auf dem Geraet, mit Dateisystem -> line */
static void dev_drives(const struct dev *d)
{
    short i, n = 0;
    for (i = 0; i < 26; i++) {
        if (!((info(d)->drives >> i) & 1))
            continue;
        if (n++)
            add(line, ", ");
        addc(line, (char)('A' + i));
        add(line, ":");
        if (i > 1 && !DosQFSInfo(i | QFS_NOPROBE, &fi) && fi.fsname[0]) {
            add(line, " ");
            add(line, fi.fsname);
        }
    }
    if (!n)
        add(line, "keine");
}
static int dev_place(const struct dev *d)       /* -> line, 0 = wie immer */
{
    static const char *const tempo[] = { "12", "1,5", "480", "5000" };
    const struct fapi_devinfo *x = info(d);
    if (x->bus == DEVB_USB) {
        add(line, "USB-Anschluss ");
        addn(line, x->loc >> 8);
        add(line, ", ");
        add(line, tempo[x->loc & 3]);
        add(line, " Mbit/s");
        if (x->cls == DEVC_PARALLEL && x->unit[0]) {
            add(line, ", ");
            add(line, x->unit);
        }
        return 1;
    }
    if (x->cls == DEVC_DRIVE && x->unit[0]) {
        add(line, x->unit);
        return 1;
    }
    return 0;
}
static void dev_ident(const struct dev *d)      /* USB-Kennung -> line    */
{
    const struct fapi_devinfo *x = info(d);
    if (x->bus != DEVB_USB || !x->vendor)
        return;
    add(line, "USB ");
    addx(line, x->vendor, 4);
    add(line, ":");
    addx(line, x->device, 4);
}
static void dev_driver(HDC dc, const struct dev *d, short w, short h)
{
    short y = TABH + 58, i, n = 0, k;
    const char *name = dt[d->drv].i.name;
    lab(dc, y, "Treiber:", name, w);
    line[0] = 0;
    add_oem(line, dt[d->drv].d.desc);
    lab(dc, y += 20, "Beschreibung:", line[0] ? line : "-", w);
    lab(dc, y += 20, "Datei:", same(name, "DISPLAY") ? "DISPLAY.EXE" : "ATDOS.SYS (Kernel)", w);
    line[0] = 0;
    for (i = 0; i < nd; i++)
        if (dv[i].drv == d->drv && (dv[i].st & S_MAIN)) {
            for (k = 0; dv[i].name[k] && k < 40; k++)
                ;
            if (slen(line) + k > sizeof(line) - 20)
                break;
            if (n++)
                add(line, "\n");
            add(line, dv[i].name);
        }
    text(dc, 16, y + 20, 118, y + 36, "Bedient:", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    text(dc, 122, y + 21, w - 12, h - 8, line, DT_LEFT | DT_WORDBREAK);
}
