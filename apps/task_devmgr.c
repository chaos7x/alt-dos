/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DEVMGR.EXE - Geraete-Manager der Oberflaeche (6.7, 24.12.2026,
 * docs/WERKZEUGE.md "DEVMGR"). Aussehen und Aufbau wie unter Windows 2000:
 * Baum nach Geraetetyp oder nach Anschluss, dazu die belegten Ressourcen;
 * Eigenschaften mit den Seiten Allgemein, Treiber und Ressourcen.
 *
 * Zeigt nur an, aendert nichts. Alles kommt ueber die FAPI: DosBusInfo (PCI,
 * ISA-PnP, Belegungsliste), DosDrvInfo/DosDrvDdi (Treiber), DosSysInfo,
 * DosDiskInfo, DosQFSInfo, DosComCtl. Welcher Treiber zu einer PCI-Karte
 * gehoert, sagt \DOS\SYSTEM\HW.LST (aus tools/treiber.def).
 * 7.x (FAPI32): der Kernel nennt Geraete und Treiber selbst, gesammelt wird
 * in kernel7/prog/devlist.c; Fenster und Seiten sind dieselben.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/guiproto.h"
#include "../include/drv.h"
#include "../include/usbddi.h"
#ifdef FAPI32
#include "../include/cpuname.h"
#endif
#include "devicons.h"                   /* tools/mkicons.py               */

#define TITLE "Ger\xE4te-Manager"
#define WM_GETDLGCODE 0x0087
#define WM_CTLCOLOR 0x0019
#define CTLCOLOR_BTN 3
#define CTLCOLOR_DLG 4

typedef unsigned long ul;
static char line[320], tx[128];

#define ID_PROPS  101
#define ID_SCAN   102
#define ID_EXIT   103
#define ID_VTYPE  110                   /* in der Reihenfolge von V_*     */
#define ID_VCONN  111
#define ID_VRES   112
#define ID_HIDDEN 113
#define ID_HELP   120

/* Gruppen; die Nummer ist auch die des Symbols (mkicons.py) */
enum { C_OTHER, C_PORT, C_AUDIO, C_CD, C_COMP, C_HID, C_FDC, C_FDD, C_DISP, C_IDE,
       C_DISK, C_MOUSE, C_NET, C_NPNP, C_PCM, C_SCSI, C_SYS, C_KBD, C_USB, NCAT };
#define IC_RES   19
#define IC_PROPS 20
#define IC_SCAN  21
#define IC_HELP  22
#define IC_WARN  23

static const char *const catn[NCAT] = {
    "Andere Ger\xE4te", "Anschl\xFCsse (COM und LPT)", "Audio-, Video- und Gamecontroller",
    "CD-ROM-Laufwerke", "Computer", "Eingabeger\xE4te (HID)", "Diskettencontroller",
    "Diskettenlaufwerke", "Grafikkarten", "IDE-ATA/ATAPI-Controller", "Laufwerke",
    "M\xE4use und andere Zeigeger\xE4te", "Netzwerkadapter", "Treiber ohne eigene Hardware",
    "PCMCIA-Adapter", "SCSI- und RAID-Controller", "Systemger\xE4te", "Tastaturen",
    "USB-Controller" };

/* Zustand */
#define S_OK     0                      /* Treiber geladen                */
#define S_KERNEL 1                      /* bedient der Kernel             */
#define S_NONEED 2                      /* braucht keinen Treiber         */
#define S_NODRV  3                      /* kein Treiber geladen           */
#define S_VGA    4                      /* Grafik ohne eigenen Treiber    */
#define S_EMPTY  5                      /* Plattencontroller: kein Laufwerk gemeldet */
#define S_MAIN   0x80                   /* traegt die Belegung des Treibers */

#define R_IO  1                         /* wie in struct fapi_res         */
#define R_DMA 2
#define R_IRQ 3
#define R_MEM 4
struct res { unsigned char type; unsigned start, len; };
#define NRESD 10
struct dev {
    unsigned char cat, st, nr;
    signed char drv, pci, pnp;          /* Nummern in dt[], pt[], nt[]; -1 */
    signed char par;                    /* haengt an diesem Geraet, -1    */
    signed char disk;                   /* Platte, sonst -1               */
    signed char vol;                    /* CD, Diskette: Laufwerk, sonst -1 */
    char name[46];                      /* ANSI                           */
    struct res r[NRESD];
};
#define NDEV 90
static struct dev dv[NDEV];
static short nd, ord[NDEV], catord[NCAT];

#define NDRVT 40
static struct { struct fapi_drvinfo i; struct drv_info d; char ok; } dt[NDRVT];
static short ndt;
#define NPCIT 32
static struct fapi_pcidev pt[NPCIT];
static char phw[NPCIT][13];             /* passender Treiber laut HW.LST  */
static char pcfg[NPCIT];                /* steht aktiv in der CONFIG.SYS  */
static short npt, isabr, pcibus, pc;
#define NPNPT 24
static struct fapi_pnpdev nt[NPNPT];
static short nnt;
static struct fapi_sysinfo si;
static struct fapi_fsinfo fi;
static char sysdrv = 'C', host[32];

/* ---- Text ---------------------------------------------------------------- */
static void add(char *d, const char *s) { scat(d, s, sizeof(line)); }
static void addc(char *d, char c)
{
    char b[2];
    b[0] = c;
    b[1] = 0;
    add(d, b);
}
static char tsep;                       /* Tausenderpunkt (addp)          */
static void addn(char *d, ul v)         /* ohne 32-Bit-Division           */
{
    static const ul p10[] = { 1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0;
    for (i = 0; i < 7; i++) {
        char c = '0';
        while (v >= p10[i]) {
            v -= p10[i];
            c++;
        }
        if (c != '0' || any || i == 6) {
            addc(d, c);
            any = 1;
            if (tsep && (i == 0 || i == 3))
                addc(d, tsep);
        }
    }
}
static void addp(char *d, ul v)         /* 39216 -> 39.216                */
{
    tsep = '.';
    addn(d, v);
    tsep = 0;
}
static void addx(char *d, unsigned v, short n)
{
    while (n--)
        addc(d, "0123456789ABCDEF"[(v >> (n * 4)) & 15]);
}
static void add_oem(char *d, const char *s)
{
    static char b[80];
    static char o[80];
    scopy(o, s, sizeof(o));
    GuiOemToAnsi(o, b);
    add(d, b);
}
static void setname(struct dev *d, const char *s) { scopy(d->name, s, sizeof(d->name)); }

/* ---- bekannte Geraete ---------------------------------------------------- */
#include "pcinames.h"                   /* gemeinsam mit LSPCI           */

#ifndef FAPI32
/* PCI-Klasse -> Gruppe, Bezeichnung, und ob es ohne Treiber fehlt */
static unsigned char pci_cat(struct fapi_pcidev *p, const char **n, char *need)
{
    unsigned char s = p->sub;
    *need = 1;
    switch (p->cls) {
    case 0x00:
        if (s == 1)
            goto vga;
        break;
    case 0x01:
        if (s == 1) { *n = "IDE-Controller"; return C_IDE; }
        if (s == 6) { *n = "SATA-Controller"; return C_IDE; }
        if (s == 2) { *n = "Diskettencontroller"; return C_FDC; }
        *n = s == 0 ? "SCSI-Controller" : s == 4 ? "RAID-Controller" :
             s == 8 ? "NVMe-Controller" : "Massenspeicher-Controller";
        return C_SCSI;
    case 0x02: *n = "Netzwerkkarte"; return C_NET;
    case 0x03:
    vga:
        *need = 0;
        *n = "Grafikkarte";
        return C_DISP;
    case 0x04:
        *n = s == 0 ? "Videocontroller" : s == 1 || s == 3 ? "Audiocontroller" : "Multimedia-Controller";
        return C_AUDIO;
    case 0x05: *need = 0; *n = "Speichercontroller"; return C_SYS;
    case 0x06:
        *need = 0;
        *n = s == 0 ? "Host-Br\xFC" "cke" : s == 1 ? "ISA-Br\xFC" "cke" : s == 4 ? "PCI-PCI-Br\xFC" "cke" :
             s == 7 ? "CardBus-Br\xFC" "cke" : "Br\xFC" "cke";
        return C_SYS;
    case 0x07:
        *n = s == 0 ? "Serieller Anschluss" : s == 1 ? "Paralleler Anschluss" :
             "Kommunikationscontroller";
        return C_PORT;
    case 0x08: *need = 0; *n = "Systemger\xE4t"; return C_SYS;
    case 0x0B: *need = 0; *n = "Prozessor"; return C_SYS;
    case 0x0C:
        if (s == 3) {
            *n = p->progif == 0x20 ? "USB-2.0-Controller (EHCI)" : p->progif == 0x10 ?
                 "USB-Controller (OHCI)" : p->progif == 0x30 ? "USB-3.0-Controller (xHCI)" :
                 "USB-Controller (UHCI)";
            return C_USB;
        }
        if (s == 5) { *need = 0; *n = "SMBus-Controller"; return C_SYS; }
        if (s == 0) { *n = "FireWire-Controller"; return C_OTHER; }
    }
    *n = "PCI-Ger\xE4t";
    return C_OTHER;
}

#endif
/* ---- Geraete sammeln ------------------------------------------------------ */
static struct dev *newdev(unsigned char cat, unsigned char st, short par, const char *n)
{
    struct dev *d = &dv[nd < NDEV - 1 ? nd++ : nd];     /* voll: letzter Platz */
    d->cat = cat;
    d->st = st;
    d->nr = 0;
    d->drv = d->pci = d->pnp = d->disk = d->vol = -1;
    d->par = (signed char)par;
    setname(d, n);
    return d;
}
static void addres(struct dev *d, unsigned char t, unsigned start, unsigned len)
{
    short i;
    struct res *r;
    for (i = 0; i < d->nr; i++) {
        r = &d->r[i];
        if (r->type == t && start >= r->start && start - r->start < r->len)
            return;                     /* steht schon da                 */
    }
    if (d->nr == NRESD)
        return;
    for (i = d->nr++; i && (d->r[i - 1].type > t || (d->r[i - 1].type == t &&
                            d->r[i - 1].start > start)); i--) {
        d->r[i].type = d->r[i - 1].type;
        d->r[i].start = d->r[i - 1].start;
        d->r[i].len = d->r[i - 1].len;
    }
    d->r[i].type = t;
    d->r[i].start = start;
    d->r[i].len = len ? len : 1;
}
static short find_drv(const char *n)
{
    short i;
    for (i = 0; i < ndt; i++)
        if (dt[i].i.kind && same(dt[i].i.name, n))
            return i;
    return -1;
}
#ifndef FAPI32
static short dev_of_drv(short k)        /* Geraet, das der Treiber bedient */
{
    short i;
    for (i = 0; i < nd; i++)
        if (k >= 0 && dv[i].drv == k && (dv[i].st & S_MAIN))
            return i;
    return -1;
}

/* HW.LST zeichenweise: "DATEI KLASSE ERKENNUNG vvvv:dddd,Kccss[pp],..." */
static void read_hwlst(void)
{
    static char buf[256], w[24], drv[13];
    unsigned h, n, i;
    short word = 0, k = 0, p;
    char c;
    scopy(tx, "C:\\DOS\\SYSTEM\\HW.LST", sizeof(tx));
    tx[0] = sysdrv;
    h = DosOpen(tx);
    if (FAPI_FAILED(h))
        return;
    while ((n = DosRead(h, buf, sizeof(buf))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            c = buf[i];
            if (c != ' ' && c != ',' && c != '\r' && c != '\n') {
                if (k < (short)sizeof(w) - 1)
                    w[k++] = c;
                continue;
            }
            w[k] = 0;
            if (k && !word)
                scopy(drv, w, sizeof(drv));
            for (p = 0; k && word >= 3 && p < npt; p++) {
                if (w[0] == 'K') {
                    scopy(tx, "K", sizeof(tx));
                    addx(tx, pt[p].cls, 2);
                    addx(tx, pt[p].sub, 2);
                    if (k > 5)
                        addx(tx, pt[p].progif, 2);
                } else {
                    tx[0] = 0;
                    addx(tx, pt[p].vendor, 4);
                    add(tx, ":");
                    addx(tx, pt[p].device, 4);
                }
                if (!phw[p][0] && same(tx, w))
                    scopy(phw[p], drv, 13);
            }
            if (k)
                word++;
            k = 0;
            if (c == '\n')
                word = 0;
        }
    DosClose(h);
}

/* Zeile l der CONFIG.SYS: DEVICE=, DEVICEHIGH=, BASEDEV= mit Treiber n? */
static char has_drv(const char *l, const char *n)
{
    short i, k;
    char c = '=';
    while (*l == ' ')
        l++;
    if (up(*l) != 'D' && up(*l) != 'B') /* REM, SET, RUN= ...             */
        return 0;
    while (*l && *l != '=')
        l++;
    for (i = 0; l[i]; c = l[i++]) {
        if (c != '=' && c != ' ' && c != '\\' && c != ':')
            continue;
        for (k = 0; n[k] && up(l[i + k]) == n[k]; k++)
            ;
        if (!n[k] && (unsigned char)l[i + k] <= ' ')
            return 1;
    }
    return 0;
}

/* welche der Treiber aus phw[] beim Start geladen werden sollen */
static void read_cfg(void)
{
    static char buf[256], l[80];
    unsigned h, n, i;
    short k = 0, p;
    scopy(tx, "C:\\CONFIG.SYS", sizeof(tx));
    tx[0] = sysdrv;
    h = DosOpen(tx);
    if (FAPI_FAILED(h))
        return;
    do {
        n = DosRead(h, buf, sizeof(buf));
        if (FAPI_FAILED(n) || !n) {     /* letzte Zeile ohne CR LF        */
            n = 0;
            buf[0] = '\n';
        }
        for (i = 0; i < n || !i; i++) {
            if (buf[i] != '\n') {
                if (k < (short)sizeof(l) - 1)
                    l[k++] = buf[i];
                continue;
            }
            l[k] = 0;
            for (p = 0; p < npt; p++)
                if (phw[p][0] && has_drv(l, phw[p]))
                    pcfg[p] = 1;
            k = 0;
        }
    } while (n);
    DosClose(h);
}

static void pci_devs(void)
{
    short i, j, br;
    int withcls;
    const char *n, *v;
    char need;
    struct dev *d;
    for (i = 0; i < npt; i++) {         /* ISA-Bruecke zuerst: Eltern     */
        d = newdev(C_OTHER, S_NODRV, pcibus, "");
        d->pci = (signed char)i;
        d->cat = pci_cat(&pt[i], &n, &need);
        line[0] = 0;
        if ((v = pci_vendor(pt[i].vendor)) != 0) {
            add(line, v);
            add(line, " ");
        }
        withcls = 1;
        if ((v = pci_chip(pt[i].vendor, pt[i].device, &withcls)) != 0) {
            add(line, v);
            if (withcls)
                add(line, " ");
        }
        if (withcls)
            add(line, n);
        setname(d, line);
        if (!need)
            d->st = d->cat == C_DISP ? S_VGA : S_NONEED;
        if (pt[i].irq && pt[i].irq < 16)
            addres(d, R_IRQ, pt[i].irq, 1);
        if (pt[i].cls == 6 && pt[i].sub == 1 && isabr < 0)
            isabr = nd - 1;
    }
    /* hinter der n-ten PCI-Bruecke liegt Bus n (so nummeriert das BIOS) */
    for (i = 0; i < nd; i++) {
        if (dv[i].pci < 0 || !(pt[dv[i].pci].loc >> 8))
            continue;
        for (j = br = 0; j < nd; j++)
            if (dv[j].pci >= 0 && pt[dv[j].pci].cls == 6 && pt[dv[j].pci].sub == 4 &&
                ++br == (short)(pt[dv[i].pci].loc >> 8) && j != i)
                dv[i].par = (signed char)j;
    }
}

/* Treiber k uebernimmt das Geraet */
static void take_drv(struct dev *d, short k, char first)
{
    d->drv = (signed char)k;
    d->st = first ? S_OK | S_MAIN : S_OK;
    if (first && dt[k].ok && dt[k].d.desc[0]) {
        line[0] = 0;
        add_oem(line, dt[k].d.desc);
        setname(d, line);
    }
}
static unsigned char drv_cat(short k)
{
    struct drv_info *x = &dt[k].d;
    if (!dt[k].ok || x->bus == DRVB_USB)    /* USB-Kern und Klassentreiber  */
        return C_NPNP;                      /* laufen auch ohne Geraet:     */
    switch (x->cls) {
    case DRVC_DISK:
        return same(dt[k].i.name, "IDE.SYS") ||
               same(dt[k].i.name, "AHCI.SYS") ? C_IDE : C_SCSI;
    case DRVC_NET: return x->bus == DRVB_OTHER ? C_NPNP : C_NET;
    case DRVC_DISPLAY: return C_DISP;
    case DRVC_AUDIO: return C_AUDIO;
    case DRVC_INPUT: return C_MOUSE;
    case DRVC_SERIAL:
    case DRVC_PRINTER: return C_PORT;
    }
    return x->bus == DRVB_PCI ? C_SYS : x->bus == DRVB_ISA ? C_PCM :
           C_NPNP;
}
/* was wirklich am USB steckt, sagt USBD.SYS (UQ_LIST, 25.12.2026) */
static void usb_devs(void)
{
    static struct fapi_devioctl io;
    static struct usb_item u;
    unsigned i;
    short k;
    struct dev *d;
    for (i = 0; i < 60; i++) {
        scopy(io.name, "USBD.SYS", sizeof(io.name));
        io.fn = UQ_LIST;
        io.len = sizeof(u);
        io.buf = (unsigned)&u;
        u.index = i;
        if (DosDevIOCtl(&io))
            return;
        /* Kamera und Ton melden Steuerung und Datenstrom einzeln */
        if (!u.owned && (u.cls == 0x0E || u.cls == 1) && u.sub == 2)
            continue;
        k = !u.owned ? -1 : find_drv(u.cls == 3 ? "USBHID.SYS" : u.cls == 8 ? "USBSTOR.SYS" :
                                     u.cls == 9 ? "USBD.SYS" :
                                     u.cls == 7 ? "USBPRINT.SYS" : "USBSER.SYS");
        line[0] = 0;
        if (u.cls == 9)
            add(line, "USB-Hub");
        else if (u.cls == 8)
            add(line, "USB-Massenspeicher");
        else if (u.cls == 3 && u.sub == 1 && u.proto == 1)
            add(line, "USB-Tastatur");
        else if (u.cls == 3 && u.sub == 1 && u.proto == 2)
            add(line, "USB-Maus ");  /* Leerzeichen: Platz fuer "USB mouse" */
        else if (u.cls == 7)
            add(line, "USB-Drucker");
        else if (k >= 0)
            add(line, "USB-Seriell-Adapter");
        else if (u.cls == 0x0E)
            add(line, "USB-Kamera");
        else if (u.cls == 1)
            add(line, "USB-Audioger\xE4t");
        else {
            add(line, "USB-Ger\xE4t ");
            addx(line, u.vid, 4);
            add(line, ":");
            addx(line, u.pid, 4);
        }
        d = newdev(k < 0 ? C_OTHER : u.cls == 3 ? C_HID : C_USB, S_NODRV, -2, line);
        if (k >= 0) {
            d->drv = (signed char)k;
            d->st = S_OK | S_MAIN;
        }
        if (k >= 0 && u.cls == 3)       /* wie bei NT an beiden Stellen   */
            newdev(u.proto == 1 ? C_KBD : C_MOUSE, S_OK, nd - 1, u.proto == 1 ? "HID-Tastatur" :
                   "HID-konforme Maus")->drv = (signed char)k;
    }
}
/* eine Zeile, mehrere Controller */
static char multi(const char *n)
{
    return same(n, "VIOBLK.SYS") || same(n, "PVSCSI.SYS") || same(n, "MPTSCSI.SYS") ||
           same(n, "MEGASAS.SYS") || same(n, "NVME.SYS");
}
static void drv_devs(void)
{
    static struct fapi_res rs;
    short k, i, m, usb = -1;
    unsigned char c;
    struct dev *d;
    for (k = 0; k < ndt; k++) {
        struct drv_info *x = &dt[k].d;
        if (!dt[k].i.kind)
            continue;
        c = drv_cat(k);
        m = -1;
        if (c != C_NPNP && x->bus == DRVB_PCI && x->pci != 0xFFFF)
            for (i = 0; i < nd; i++)
                if (dv[i].pci >= 0 && dv[i].drv < 0 && pt[dv[i].pci].loc == x->pci)
                    m = i;
        if (c == C_DISP && m < 0)       /* W32, CIRRUS nennen keinen Ort  */
            for (i = 0; i < nd && m < 0; i++)
                if (dv[i].cat == C_DISP && dv[i].drv < 0)
                    m = i;
        if (m < 0 && c != C_NPNP && x->bus == DRVB_PCI && x->pci == 0xFFFF)
            for (i = 0; i < nd && m < 0; i++)
                if (dv[i].pci >= 0 && dv[i].drv < 0 && same(phw[dv[i].pci], dt[k].i.name))
                    m = i;
        if (m < 0) {
            tx[0] = 0;
            if (c == C_NPNP) {
                add(tx, dt[k].i.name);
                if (dt[k].i.kind == 2)
                    add(tx, " (Dateisystem)");
            } else
                add_oem(tx, x->desc[0] ? x->desc : dt[k].i.name);
            m = nd;
            newdev(c, S_OK, c == C_NPNP ? pc : isabr, tx);
        }
        take_drv(&dv[m], k, x->bus != DRVB_USB || !dt[k].ok);
        if (dv[m].cat == C_USB && usb < 0)
            usb = m;
        /* diese Treiber bedienen alle Controller ihrer Art, melden aber
           nur den ersten */
        if ((dv[m].pci >= 0 && (dv[m].cat == C_USB || multi(dt[k].i.name))) ||
            same(dt[k].i.name, "IDE.SYS"))
            for (i = 0; i < nd; i++)
                if (dv[i].pci >= 0 && dv[i].drv < 0 && same(phw[dv[i].pci], dt[k].i.name))
                    take_drv(&dv[i], k, 0);
        for (i = 0; DosBusInfo(BUS_RES, i, &rs) == 0; i++)
            if (rs.type <= R_MEM && same(rs.owner, dt[k].i.name))
                addres(&dv[m], rs.type, rs.start, rs.len);
        if (dt[k].ok && c != C_NPNP) {
            if (x->io)
                addres(&dv[m], R_IO, x->io, 1);
            if (x->irq)
                addres(&dv[m], R_IRQ, x->irq, 1);
            if (x->bus == DRVB_ISA && x->dma != 0xFF)
                addres(&dv[m], R_DMA, x->dma, 1);
        }
    }
    usb_devs();
    for (d = dv; d < dv + nd; d++) {
        if (d->par == -2)
            d->par = (signed char)(usb >= 0 && d != &dv[usb] ? usb : pc);
        if (d->pci >= 0 && d->st == S_NODRV) {
            /* Plattentreiber bleiben ohne Laufwerk nicht geladen: leerer
               Controller, kein fehlender Treiber (25.12.2026). SCSI, SAS
               und NVMe nur, wenn der Treiber in der CONFIG.SYS steht, es
               also versucht hat (31.12.2026, VMware hat beide leer dabei) */
            if ((d->cat == C_IDE || (d->cat == C_SCSI && pcfg[d->pci])) &&
                phw[d->pci][0] && find_drv(phw[d->pci]) < 0)
                d->st = S_EMPTY;
            else
                d->cat = C_OTHER;
        }
    }
}

#endif                                  /* FAPI32                         */
static void pnp_id(char *d, const unsigned char *b)
{
    addc(d, (char)('@' + ((b[0] >> 2) & 31)));
    addc(d, (char)('@' + (((b[0] & 3) << 3) | (b[1] >> 5))));
    addc(d, (char)('@' + (b[1] & 31)));
    addx(d, b[2], 2);
    addx(d, b[3], 2);
}
#ifndef FAPI32
static void pnp_devs(void)
{
    static const struct { const char *id, *n; unsigned char cat; } known[] = {
        { "PNP0500", "Kommunikationsanschluss", C_PORT }, { "PNP0501", "Kommunikationsanschluss", C_PORT },
        { "PNP0400", "Druckeranschluss", C_PORT }, { "PNP0401", "Druckeranschluss", C_PORT },
        { "PNP0600", "IDE-Controller", C_IDE }, { "PNP0700", "Diskettencontroller", C_FDC },
        { "PNPB02F", "Gameport f\xFCr Joystick", C_AUDIO }, { "CTL7001", "Gameport f\xFCr Joystick", C_AUDIO },
        { "CTL7002", "Gameport f\xFCr Joystick", C_AUDIO }, { "CTL2011", "Creative IDE-Controller", C_IDE },
        { "CTL0021", "Creative AWE-Wavetable", C_AUDIO }, { "CTL0022", "Creative AWE-Wavetable", C_AUDIO } };
    short i, j, k, m;
    struct dev *d;
    static char id[8];
    for (i = 0; i < nnt; i++) {
        id[0] = 0;
        pnp_id(id, nt[i].lid);
        for (j = 0, m = -1; j < nd && m < 0; j++)       /* am Port erkennen */
            for (k = 0; k < dv[j].nr; k++)
                if (dv[j].r[k].type == R_IO && nt[i].io[0] >= dv[j].r[k].start &&
                    nt[i].io[0] - dv[j].r[k].start < dv[j].r[k].len && dv[j].cat != C_NPNP)
                    m = j;
        if (m >= 0 && dv[m].pnp < 0 && dv[m].pci < 0)
            d = &dv[m];
        else {
            scopy(line, "ISA-PnP-Ger\xE4t ", sizeof(line));
            add(line, id);
            d = newdev(m >= 0 ? dv[m].cat : C_OTHER, m >= 0 ? dv[m].st & 0x7F : S_NODRV, isabr, line);
            if (m >= 0)
                d->drv = dv[m].drv;
            for (k = 0; k < sizeof(known) / sizeof(known[0]); k++)
                if (same(known[k].id, id)) {
                    setname(d, known[k].n);
                    if (m >= 0 || nt[i].io[0] == 0x200 || nt[i].io[0] == 0x201)
                        d->cat = known[k].cat;
                    if (d->cat == C_AUDIO && d->st == S_NODRV)
                        d->st = S_KERNEL;       /* Joystick liest der Kernel */
                    /* IDE-Anschluss der Soundkarte: IDE.SYS bedient ihn, sobald
                       ein Laufwerk daran haengt, sonst ist er nur leer
                       (Wunsch des Nutzers, 30.12.2026)                   */
                    if (known[k].cat == C_IDE && d->st == S_NODRV) {
                        d->cat = C_IDE;
                        d->st = S_EMPTY;
                    }
                }
        }
        d->pnp = (signed char)i;
        for (k = 0; k < 4; k++)
            if (nt[i].io[k])
                addres(d, R_IO, nt[i].io[k], 1);
        for (k = 0; k < 2; k++) {
            if (nt[i].irq[k])
                addres(d, R_IRQ, nt[i].irq[k], 1);
            if (nt[i].dma[k] < 8 && nt[i].dma[k] != 4)
                addres(d, R_DMA, nt[i].dma[k], 1);
        }
    }
}

/* was jeder AT hat und der Kernel selbst bedient */
static void at_devs(void)
{
    struct dev *d;
    d = newdev(C_SYS, S_KERNEL, isabr, "Systemzeitgeber");
    addres(d, R_IO, 0x40, 4);
    addres(d, R_IRQ, 0, 1);
    d = newdev(C_SYS, S_KERNEL, isabr, "Programmierbarer Interruptcontroller");
    addres(d, R_IO, 0x20, 2);
    addres(d, R_IO, 0xA0, 2);
    addres(d, R_IRQ, 2, 1);
    d = newdev(C_SYS, S_KERNEL, isabr, "DMA-Controller");
    addres(d, R_IO, 0x00, 0x10);
    addres(d, R_IO, 0x80, 0x10);
    addres(d, R_IO, 0xC0, 0x20);
    addres(d, R_DMA, 4, 1);
    d = newdev(C_SYS, S_KERNEL, isabr, "Echtzeituhr (CMOS)");
    addres(d, R_IO, 0x70, 2);
    addres(d, R_IRQ, 8, 1);
    d = newdev(C_SYS, S_KERNEL, isabr, "Systemlautsprecher");
    addres(d, R_IO, 0x61, 1);
    if (si.fpu) {
        d = newdev(C_SYS, S_KERNEL, isabr, "Numerischer Coprozessor");
        addres(d, R_IO, 0xF0, 0x10);
        addres(d, R_IRQ, 13, 1);
    }
    if (si.rsv & 0x7F) {
        scopy(line, "Energieverwaltung (APM ", sizeof(line));
        addn(line, (si.rsv >> 4) & 7);
        add(line, ".");
        addn(line, si.rsv & 15);
        add(line, ")");
        newdev(C_SYS, S_KERNEL, pc, line);
    }
    d = newdev(C_KBD, S_KERNEL, isabr, "Standardtastatur (AT, PS/2)");
    addres(d, R_IO, 0x60, 1);
    addres(d, R_IO, 0x64, 1);
    addres(d, R_IRQ, 1, 1);
}

#endif
static const char *const fdt[] = { "", "5,25 Zoll, 360 KB", "5,25 Zoll, 1,2 MB", "3,5 Zoll, 720 KB",
                                   "3,5 Zoll, 1,44 MB", "3,5 Zoll, 2,88 MB" };
#ifdef FAPI32
static void lab(HDC dc, short y, const char *l, const char *v, short w);
static void text(HDC dc, short l, short t, short r, short b, const char *s, WORD fl);
#define TABH 20
#include "../kernel7/prog/devlist.c"
#else
static void port_devs(void)
{
    static struct fapi_comcfg cc;
    static struct fapi_diskinfo di;
    static struct fapi_joy joy;
    short i, k, p;
    struct dev *d;
    for (i = 0; i < 9; i++) {
        if (i < 4 ? !si.com[i] : DosComCtl(i, &cc, 0) == FAPI_ERROR)
            continue;
        scopy(line, "Kommunikationsanschluss (COM", sizeof(line));
        addn(line, i + 1);
        add(line, ")");
        d = newdev(C_PORT, S_KERNEL, isabr, line);
        if (i < 4) {
            addres(d, R_IO, si.com[i], 8);
            if ((si.com[i] & 0xFEFF) == 0x2E8 || (si.com[i] & 0xFEFF) == 0x2F8)
                addres(d, R_IRQ, si.com[i] & 0x100 ? 4 : 3, 1);
        } else {                        /* von einem Treiber              */
            for (k = 0; k < ndt; k++)
                if (dt[k].ok && dt[k].i.kind && dt[k].d.cls == DRVC_SERIAL)
                    d->drv = (signed char)k;
            d->st = S_OK;
            if ((p = dev_of_drv(d->drv)) >= 0)
                d->par = (signed char)p;
        }
    }
    for (i = 0; i < 3; i++)
        if (si.lpt[i]) {
            scopy(line, "Druckeranschluss (LPT", sizeof(line));
            addn(line, i + 1);
            add(line, ")");
            addres(newdev(C_PORT, S_KERNEL, isabr, line), R_IO, si.lpt[i], 3);
        }
    if (si.fdtype[0] || si.fdtype[1]) {
        d = newdev(C_FDC, S_KERNEL, isabr, "Standard-Diskettencontroller");
        addres(d, R_IO, 0x3F0, 6);
        addres(d, R_IO, 0x3F7, 1);
        addres(d, R_IRQ, 6, 1);
        addres(d, R_DMA, 2, 1);
        p = nd - 1;
        for (i = 0; i < 2; i++)
            if (si.fdtype[i] && si.fdtype[i] < 6) {
                scopy(line, "Diskettenlaufwerk A: (", sizeof(line));
                *(line + slen(line) - 4) += (char)i;
                add(line, fdt[si.fdtype[i]]);
                add(line, ")");
                newdev(C_FDD, S_KERNEL, p, line)->vol = (signed char)i;
            }
    }
    for (i = 0; i < 16 && DosDiskInfo(i, &di) == 0; i++) {
        if (!di.sectors) {
            if (same(di.driver, "USBSTOR.SYS"))
                continue;               /* freier Platz, nichts gesteckt  */
            scopy(line, "Wechselplatte (kein Medium)", sizeof(line));
        } else {
            scopy(line, "Festplatte ", sizeof(line));
            addn(line, i + 1);
            add(line, " (");
            addn(line, di.sectors >> 11);
            add(line, " MB)");
        }
        k = find_drv(di.driver);
        p = dev_of_drv(k);
        d = newdev(C_DISK, S_OK, p >= 0 ? p : pc, line);
        d->drv = (signed char)k;
        d->disk = (signed char)i;
    }
    for (i = 2; i < 26; i++) {
        if (DosQFSInfo(i | QFS_NOPROBE, &fi) || fi.bsize != 2048 || (fi.flags & FSI_REMOTE))
            continue;
        for (k = 0; k < ndt; k++)       /* SUBST, LOOP: kein Treiber      */
            if (dt[k].i.kind == 1 && ((dt[k].i.drives >> i) & 1))
                break;
        if (k == ndt)
            continue;
        scopy(line, "CD-ROM-Laufwerk C:", sizeof(line));
        line[slen(line) - 2] = (char)('A' + i);
        p = dev_of_drv(k);
        d = newdev(C_CD, S_OK, p >= 0 ? p : pc, line);
        d->drv = (signed char)k;
        d->vol = (signed char)i;
    }
    for (i = 0; i < nd; i++)            /* eine Grafikkarte gibt es immer */
        if (dv[i].cat == C_DISP)
            break;
    if (i == nd)
        newdev(C_DISP, S_VGA, isabr, si.vga ? "Standard-VGA-Grafikkarte" : "Grafikkarte (EGA/CGA/MDA)");
    if (si.vga)
        addres(&dv[i], R_IO, 0x3C0, 0x20);
    if (DosJoystick(&joy) == 0) {
        for (i = 0; i < nnt; i++)
            if (nt[i].io[0] == 0x200 || nt[i].io[0] == 0x201)
                return;                 /* ISA-PnP nennt ihn schon        */
        addres(newdev(C_AUDIO, S_KERNEL, isabr, "Gameport f\xFCr Joystick"), R_IO, 0x201, 1);
    }
}

#endif

static char hidden;
/* ausgeblendet: Treiber ohne Hardware, Plattencontroller ohne Laufwerk (Wunsch
   des Nutzers, 25.12.2026) */
static int shy(short i) { return dv[i].cat == C_NPNP || dv[i].st == S_EMPTY; }
static int seen(short i) { return hidden || !shy(i); }

static void scan(void)
{
    short i, j, k;
    DosSysInfo(&si);
    nd = 0;
    for (ndt = 0; ndt < NDRVT && DosDrvInfo(ndt, &dt[ndt].i) == 0; ndt++)
        dt[ndt].ok = dt[ndt].i.kind == 1 && DosDrvDdi(ndt, &dt[ndt].d) == 0;
#ifndef FAPI32
    for (npt = 0; npt < NPCIT && DosBusInfo(BUS_PCI, npt, &pt[npt]) == 0; npt++)
        phw[npt][0] = pcfg[npt] = 0;
    for (nnt = 0; nnt < NPNPT && DosBusInfo(BUS_PNP, nnt, &nt[nnt]) == 0; nnt++)
        ;
    if (npt) {
        read_hwlst();
        read_cfg();
    }
#else
    npt = nnt = 0;
#endif
    pc = 0;
    newdev(C_COMP, S_NONEED, -1, si.cpu >= 4 ? "Standard-PC (80486 oder h\xF6her)" :
                                 si.cpu == 3 ? "Standard-PC (80386)" : "Standard-PC (80286)");
    isabr = pcibus = -1;
#ifdef FAPI32
    collect();
#else
    if (npt) {
        pcibus = 1;
        newdev(C_SYS, S_KERNEL, pc, "PCI-Bus");
        pci_devs();
    }
    if (isabr < 0) {
        newdev(C_SYS, S_KERNEL, pc, "ISA-Bus");
        isabr = nd - 1;
    }
    drv_devs();
    port_devs();
    pnp_devs();
    at_devs();
#endif
    for (i = 0; i < nd; i++) {          /* nach Namen ordnen              */
        for (j = i; j; j--) {
            const char *a = dv[ord[j - 1]].name, *b = dv[i].name;
            for (k = 0; a[k] && up(a[k]) == up(b[k]); k++)
                ;
            if ((unsigned char)up(a[k]) <= (unsigned char)up(b[k]))
                break;
            ord[j] = ord[j - 1];
        }
        ord[j] = i;
    }
    for (i = 0; i < NCAT; i++) {
        for (j = i; j; j--) {
            const char *a = catn[catord[j - 1]], *b = catn[i];
            for (k = 0; a[k] && a[k] == b[k]; k++)
                ;
            if ((unsigned char)a[k] <= (unsigned char)b[k])
                break;
            catord[j] = catord[j - 1];
        }
        catord[j] = i;
    }
}

/* ---- Baum ----------------------------------------------------------------- */
enum { V_TYPE, V_CONN, V_RES };
enum { K_ROOT, K_CAT, K_DEV, K_RTYPE, K_RES };
struct row {
    unsigned char kind, depth, icon, warn;
    unsigned char kids, open, last;
    unsigned lines;                     /* Bit d: Linie der Ebene d geht weiter */
    short ref, sub;                     /* Gruppe/Geraet/Art; Ressource   */
};
#define NROW 260
static struct row rw[NROW];
static short nrow, cur, top, view;
static unsigned char catopen[NCAT], devopen[NDEV], resopen[5], rootopen = 1;
static HWND hmain, htree;
static HMENU hmenu, mview, mact, mpop;
static HFONT hf;
static HDC hstrip;                      /* Symbole und Linien             */
static HBITMAP hstripb, hstripo;

static struct row *newrow(unsigned char kind, short depth, short ref, unsigned char icon)
{
    struct row *r = &rw[nrow < NROW - 1 ? nrow++ : nrow];
    r->kind = kind;
    r->depth = (unsigned char)depth;
    r->ref = ref;
    r->sub = 0;
    r->icon = icon;
    r->warn = r->kids = r->open = 0;
    return r;
}
static void conn(short par, short depth)        /* Geraete an par         */
{
    short i, j, d;
    struct row *r;
    for (i = 0; i < nd; i++) {
        d = ord[i];
        if (dv[d].par != par || !seen(d))
            continue;
        r = newrow(K_DEV, depth, d, dv[d].cat);
        r->warn = dv[d].st == S_NODRV;
        for (j = 0; j < nd; j++)
            if (dv[j].par == d && seen(j))
                r->kids = 1;
        r->open = devopen[d];
        if (r->kids && r->open && depth < 12)
            conn(d, depth + 1);
    }
}
static const char *const rtn[5] = { "", "Ein-/Ausgabe (E/A)", "Direkter Speicherzugriff (DMA)",
                                    "Interruptanforderung (IRQ)", "Speicher" };
static void build(void)
{
    static const unsigned char rto[4] = { R_DMA, R_IO, R_IRQ, R_MEM };
    short i, k, c, n;
    unsigned mask, t;
#ifdef FAPI32                           /* Adressen mit 32 Bit            */
    unsigned long long lastkey, key, best;
#define RKEY(x) ((unsigned long long)(x))
#else
    ul lastkey, key, best;
#define RKEY(x) ((ul)(x))
#endif
    struct row *r;
    nrow = 0;
    r = newrow(K_ROOT, 0, 0, C_COMP);
    r->kids = 1;
    r->open = rootopen;
    if (rootopen && view == V_TYPE)
        for (k = 0; k < NCAT; k++) {
            c = catord[k];
            for (i = n = 0; i < nd; i++)
                n += dv[i].cat == c && seen(i);
            if (!n)
                continue;
            r = newrow(K_CAT, 1, c, (unsigned char)c);
            r->kids = 1;
            r->open = catopen[c];
            for (i = 0; r->open && i < nd; i++)
                if (dv[ord[i]].cat == c && seen(ord[i]))
                    newrow(K_DEV, 2, ord[i], (unsigned char)c)->warn = dv[ord[i]].st == S_NODRV;
        }
    else if (rootopen && view == V_CONN)
        conn(-1, 1);
    else if (rootopen)
        for (k = 0; k < 4; k++) {
            t = rto[k];
            r = newrow(K_RTYPE, 1, t, IC_RES);
            r->kids = 1;
            r->open = resopen[t];
            if (!r->open)
                continue;
            /* aufsteigend nach Anfang, dann Geraet, dann Platz */
            for (lastkey = 0;; lastkey = best + 1) {
                short bi = -1, bs = 0, s;
                best = ~RKEY(0);
                for (i = 0; i < nd; i++)
                    for (s = 0; s < dv[i].nr; s++) {
                        key = (RKEY(dv[i].r[s].start) << 16) | ((unsigned)i << 4) | (unsigned)s;
                        if (dv[i].r[s].type == t && seen(i) && key >= lastkey && key < best) {
                            best = key;
                            bi = i;
                            bs = s;
                        }
                    }
                if (bi < 0)
                    break;
                newrow(K_RES, 2, bi, dv[bi].cat)->sub = bs;
            }
        }
    for (i = nrow, mask = 0; i--; ) {   /* senkrechte Linien, von unten   */
        r = &rw[i];
        r->last = !((mask >> r->depth) & 1);
        mask &= (1U << r->depth) - 1;
        r->lines = mask;
        mask |= 1U << r->depth;
    }
    if (cur >= nrow)
        cur = nrow - 1;
}

static void add_mem(char *d, const struct res *r)
{
#ifdef FAPI32                           /* Byte, 32 Bit                   */
    addx(d, r->start, 8);
    if (r->len > 1) {
        add(d, " - ");
        addx(d, r->start + r->len - 1, 8);
    }
    return;
#endif
    addx(d, r->start, 4);
    add(d, "0 - ");
    addx(d, r->start + r->len - 1, 4);
    add(d, "F");
}
static void row_text(struct row *r)     /* -> tx                          */
{
    struct res *s;
    tx[0] = 0;
    switch (r->kind) {
    case K_ROOT: add(tx, host); break;
    case K_CAT: add(tx, catn[r->ref]); break;
    case K_DEV: add(tx, dv[r->ref].name); break;
    case K_RTYPE: add(tx, rtn[r->ref]); break;
    case K_RES:
        s = &dv[r->ref].r[r->sub];
        if (s->type == R_IO) {
            add(tx, "[");
            addx(tx, s->start, 4);
            add(tx, " - ");
            addx(tx, s->start + s->len - 1, 4);
            add(tx, "]  ");
        } else if (s->type == R_MEM) {      /* Segment, Paragraphen     */
            add(tx, "[");
            add_mem(tx, s);
            add(tx, "]  ");
        } else {
            if (s->start < 10)
                add(tx, "0");
            addn(tx, s->start);
            add(tx, "  ");
        }
        add(tx, dv[r->ref].name);
    }
}

/* ---- Symbole ---------------------------------------------------------------
   Streifen im Speicher: Zeile 0 die Symbole, Zeile 1 dieselben mit
   Ausrufezeichen, Zeile 2 die Linien des Baums. */
#define ROWH   16
#define INDENT 18
static struct { DWORD size; long w, h; unsigned short pl, bits; DWORD comp, sz; long xp, yp; DWORD used, imp;
                DWORD pal[16]; } bmi = {
    40, 16, 16, 1, 4, 0, 128, 0, 0, 16, 16,
    { 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
      0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF } };
static BYTE cell[128];

static void cpx(short x, short y, BYTE c)       /* y von oben             */
{
    BYTE *p = &cell[(15 - y) * 8 + (x >> 1)];
    *p = x & 1 ? (*p & 0xF0) | c : (*p & 0x0F) | (c << 4);
}
static void lay(short ic)               /* Symbol ueber cell legen        */
{
    short y, x;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            if (!((deviconm[ic][15 - y] >> (15 - x)) & 1))
                cpx(x, y, x & 1 ? devicon[ic][(15 - y) * 8 + (x >> 1)] & 15
                                : devicon[ic][(15 - y) * 8 + (x >> 1)] >> 4);
}
static void clr(BYTE c)
{
    short i;
    for (i = 0; i < 128; i++)
        cell[i] = c << 4 | c;
}
static void put(HDC dc, short x, short y, short size)
{
    GuiStretchDIBits(dc, x, y, size, size, 0, 0, 16, 16, cell, 128, &bmi, sizeof(bmi), SRCCOPY);
}
/* Linien: 0 senkrecht, 1 Abzweig, 2 Ecke, +3 mit Plus, +5 mit Minus */
static void line_cell(short n)
{
    short k = n < 3 ? n : ((n - 3) & 1) + 1, i, j;
    clr(15);
    for (i = 0; i < 16; i += 2)
        if (k != 2 || i <= 8)
            cpx(8, i, 8);
    if (k)
        for (i = 8; i < 16; i += 2)
            cpx(i, 8, 8);
    if (n < 3)
        return;
    for (i = 4; i <= 12; i++)
        for (j = 4; j <= 12; j++)
            cpx(i, j, i == 4 || i == 12 || j == 4 || j == 12 ? 8 : 15);
    for (i = 6; i <= 10; i++) {
        cpx(i, 8, 0);
        if (n < 5)
            cpx(8, i, 0);
    }
}
static void make_strip(void)
{
    HDC dc = GuiGetDC(hmain);
    short i, j;
    hstrip = GuiCreateCompatibleDC(dc);
    hstripb = GuiCreateCompatibleBitmap(dc, NDEVICON * 16, 48);
    hstripo = GuiSelectObject(hstrip, hstripb);
    GuiReleaseDC(hmain, dc);
    for (i = 0; i < NDEVICON; i++)
        for (j = 0; j < 2; j++) {
            clr(15);
            lay(i);
            if (j)
                lay(IC_WARN);
            put(hstrip, i * 16, j * 16, 16);
        }
    for (i = 0; i < 7; i++) {
        line_cell(i);
        put(hstrip, i * 16, 32, 16);
    }
}

/* ---- Zeichnen ------------------------------------------------------------- */
static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
static void text(HDC dc, short l, short t, short r, short b, const char *s, WORD fl)
{
    RECT q;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    if (r > l)
        GuiDrawTextB(dc, s, slen(s), &q, fl | DT_NOPREFIX);
}
#ifdef FAPI32
#define GUI7 1
#else
#define GUI7 0
#endif
#define C_WHITE RGB(255, 255, 255)
static DWORD c_face = RGB(192, 192, 192);        /* COLOR_BTNFACE        */
#define C_LGRAY c_face
#define C_GRAY  RGB(128, 128, 128)
#define C_BLACK RGB(0, 0, 0)
static void edge(HDC dc, short l, short t, short r, short b, DWORD a, DWORD c)
{
    fill(dc, l, t, r, t + 1, a);
    fill(dc, l, t, l + 1, b, a);
    fill(dc, l, b - 1, r, b, c);
    fill(dc, r - 1, t, r, b, c);
}

static short vis(void)                  /* ganze Zeilen im Fenster        */
{
    RECT r;
    GuiGetClientRect(htree, &r);
    return r.bottom / ROWH ? r.bottom / ROWH : 1;
}
static short icon_x(struct row *r) { return 2 + r->depth * INDENT; }

static void draw_row(HDC dc, short i, short y, short w)
{
    struct row *r = &rw[i];
    short x = icon_x(r), d, n;
    fill(dc, 0, y, w, y + ROWH, C_WHITE);
    for (d = 1; d < r->depth; d++)
        if ((r->lines >> d) & 1)
            GuiBitBlt(dc, 2 + (d - 1) * INDENT, y, 16, 16, hstrip, 0, 32, SRCCOPY);
    if (r->depth) {
        n = r->last ? 2 : 1;
        if (r->kids)
            n += r->open ? 4 : 2;
        GuiBitBlt(dc, x - INDENT, y, 16, 16, hstrip, n * 16, 32, SRCCOPY);
    }
    GuiBitBlt(dc, x, y, 16, 16, hstrip, r->icon * 16, r->warn ? 16 : 0, SRCCOPY);
    row_text(r);
    x += 20;
    if (i == cur) {
        n = (short)LOWORD(GuiGetTextExtent(dc, tx, slen(tx)));
        fill(dc, x - 2, y, x + n + 2, y + ROWH, GuiGetSysColor(COLOR_HIGHLIGHT));
        GuiSetTextColor(dc, GuiGetSysColor(COLOR_HIGHLIGHTTEXT));
    } else
        GuiSetTextColor(dc, C_BLACK);
    text(dc, x, y, w, y + ROWH, tx, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
}

static void inv_row(short i)
{
    RECT r;
    GuiGetClientRect(htree, &r);
    r.top = (i - top) * ROWH;
    r.bottom = r.top + ROWH;
    GuiInvalidateRect(htree, &r, 0);
}
static void bar(void)
{
    short v = vis();
    GuiSetScrollRange(htree, SB_VERT, 0, nrow > v ? nrow - v : 0, 0);
    GuiSetScrollPos(htree, SB_VERT, top, 1);
}
static void scroll_to(short t)
{
    short m = nrow - vis();
    if (t > m) t = m;
    if (t < 0) t = 0;
    if (t == top)
        return;
    GuiScrollWindow(htree, 0, (top - t) * ROWH, 0, 0);
    top = t;
    GuiSetScrollPos(htree, SB_VERT, top, 1);
    GuiUpdateWindow(htree);
}
static void enable(void);
static void select_row(short i)
{
    short v = vis();
    if (i < 0) i = 0;
    if (i >= nrow) i = nrow - 1;
    if (i != cur) {
        inv_row(cur);
        cur = i;
        inv_row(cur);
        enable();
    }
    if (cur < top)
        scroll_to(cur);
    else if (cur >= top + v)
        scroll_to(cur - v + 1);
}
static void rebuild(void)
{
    short m;
    build();
    m = nrow - vis();
    if (top > m)
        top = m < 0 ? 0 : m;
    bar();
    GuiInvalidateRect(htree, 0, 0);
    enable();
}
static void toggle(short i)
{
    struct row *r = &rw[i];
    if (!r->kids)
        return;
    switch (r->kind) {
    case K_ROOT: rootopen = !rootopen; break;
    case K_CAT: catopen[r->ref] ^= 1; break;
    case K_DEV: devopen[r->ref] ^= 1; break;
    case K_RTYPE: resopen[r->ref] ^= 1; break;
    }
    if (r->open)                        /* zu: Auswahl darin auf den Ast  */
        for (r = &rw[cur]; cur > i && r->depth > rw[i].depth; r = &rw[cur])
            cur--;
    rebuild();
}

static short prop_dev(void)             /* Geraet der Zeile, -1 = keins   */
{
    return rw[cur].kind == K_DEV || rw[cur].kind == K_RES ? rw[cur].ref : -1;
}

/* ---- Eigenschaften ---------------------------------------------------------- */
static short pg, pd_;                   /* Seite, Geraet                  */
static BYTE tpl[400];
static const char *const tabn[3] = { "Allgemein", "Treiber", "Ressourcen" };
#define TABW 84
#undef TABH
#define TABH 20

static void lab(HDC dc, short y, const char *l, const char *v, short w)
{
    text(dc, 16, y, 118, y + 16, l, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    text(dc, 122, y, w - 12, y + 16, v, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
}
static void group(HDC dc, short t, short b, short w, const char *s)
{
    short n = (short)LOWORD(GuiGetTextExtent(dc, s, slen(s)));
    edge(dc, 13, t + 1, w - 11, b + 1, C_WHITE, C_WHITE);
    edge(dc, 12, t, w - 12, b, C_GRAY, C_GRAY);
    fill(dc, 18, t, 26 + n, t + 2, C_LGRAY);
    text(dc, 22, t - 7, 24 + n, t + 9, s, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
}
static void sunken(HDC dc, short l, short t, short r, short b, DWORD c)
{
    fill(dc, l, t, r, b, c);
    edge(dc, l, t, r, b, C_GRAY, C_WHITE);
    edge(dc, l + 1, t + 1, r - 1, b - 1, C_BLACK, C_LGRAY);
}

static void add_loc(struct dev *d)      /* Ort -> line                    */
{
    unsigned l;
#ifdef FAPI32
    if (dev_place(d))
        return;
#endif
    if (d->pci >= 0) {
        l = pt[d->pci].loc;
        add(line, "PCI-Bus ");
        addn(line, l >> 8);
        add(line, ", Ger\xE4t ");
        addn(line, (l >> 3) & 31);
        add(line, ", Funktion ");
        addn(line, l & 7);
    } else if (d->pnp >= 0) {
        add(line, "ISA-PnP-Karte ");
        addn(line, nt[d->pnp].csn);
        add(line, ", Ger\xE4t ");
        addn(line, nt[d->pnp].ldn);
    } else if (d->par == isabr)
        add(line, "ISA-Bus");
    else if (d->par > 0)
        add(line, dv[d->par].name);
    else
        add(line, "Dieser Computer");
}
static void add_vols(struct dev *d)     /* Laufwerke der Platte           */
#ifdef FAPI32
{
    dev_drives(d);
}
#else
{
    short i, n = 0;
    for (i = 2; i < 26; i++)
        if (DosQFSInfo(i | QFS_NOPROBE, &fi) == 0 && fi.disk == d->disk + 1 &&
            !(fi.flags & FSI_REMOTE)) {
            if (n++)
                add(line, ", ");
            addc(line, (char)('A' + i));
            add(line, ": ");
            add(line, fi.fsname);
        }
    if (!n)
        add(line, "keine");
}
#endif
static const char *drv_name(struct dev *d)
{
    return d->drv >= 0 ? dt[d->drv].i.name : 0;
}

static void status_text(struct dev *d)  /* -> line                        */
{
    line[0] = 0;
    switch (d->st & 0x7F) {
    case S_OK:
        add(line, "Dieses Ger\xE4t ist betriebsbereit. Der Treiber ");
        add(line, drv_name(d) ? drv_name(d) : "");
        add(line, " ist geladen.");
        if (d->cat != C_NPNP && (d->st & S_MAIN) && dt[d->drv].ok && !(dt[d->drv].d.caps & DRVF_IRQ) &&
            (dt[d->drv].d.cls == DRVC_DISK || dt[d->drv].d.cls == DRVC_NET || d->cat == C_USB) &&
            dt[d->drv].d.bus != DRVB_USB && !GUI7)
            add(line, "\n\nEr arbeitet im Abfragebetrieb, also ohne Interrupt.");
        break;
    case S_KERNEL:
        add(line, "Dieses Ger\xE4t ist betriebsbereit. AT-DOS bedient es selbst, ein eigener Treiber ist nicht n\xF6tig.");
        break;
    case S_NONEED:
        add(line, "Dieses Ger\xE4t ist betriebsbereit und braucht keinen Treiber.");
        break;
    case S_VGA:
        add(line, "Dieses Ger\xE4t l\xE4uft \xFC" "ber VGA und VESA, ohne eigenen Treiber.");
        goto hint;
    case S_EMPTY:
        add(line, "An diesem Controller ist kein Laufwerk angemeldet. Das ist normal, wenn keines angeschlossen ist.");
        if (d->pci < 0 && find_drv("IDE.SYS") >= 0)
            break;                      /* geladen und nichts gefunden    */
        if (d->pci >= 0 && pcfg[d->pci])
            break;
        add(line, "\n\nIst doch eines angeschlossen, fehlt in der CONFIG.SYS der Treiber ");
        add(line, d->pci >= 0 ? phw[d->pci] : "IDE.SYS");
        add(line, ".");
        break;
    case S_NODRV:
        add(line, "F\xFCr dieses Ger\xE4t ist kein Treiber geladen.");
    hint:
        if (d->pci >= 0 && phw[d->pci][0]) {
            add(line, "\n\nAT-DOS hat daf\xFCr ");
            add(line, phw[d->pci]);
            add(line, find_drv(phw[d->pci]) >= 0 ? ". Er ist geladen, bedient aber eine andere Karte." :
                      ". SETUP /HW sucht nach Hardware und tr\xE4gt Treiber in die CONFIG.SYS ein.");
        } else if ((d->st & 0x7F) == S_NODRV)
            add(line, "\n\nAT-DOS kennt keinen passenden Treiber.");
    }
}

static void page_general(HDC dc, struct dev *d, short w, short h)
{
    const char *v;
    short y = TABH + 58;
    lab(dc, y, "Ger\xE4tetyp:", catn[d->cat], w);
    v = d->pci >= 0 ? pci_vendor(pt[d->pci].vendor) : 0;
    y += 20;
    if (d->disk >= 0) {
        line[0] = 0;
        add_vols(d);
        lab(dc, y, "Laufwerke:", line, w);
    } else if (d->cat == C_COMP || (d->cat == C_DISP && d->pci < 0)) {
        line[0] = 0;
        add_oem(line, d->cat == C_COMP ? si.bios_name : si.vbios_name);
        lab(dc, y, "BIOS:", line[0] ? line : "unbekannt", w);
    } else
        lab(dc, y, "Hersteller:", v ? v : d->pci >= 0 || (d->drv >= 0 && !GUI7) || d->pnp >= 0 ? "unbekannt" :
                                  "(Standardger\xE4t)", w);
    line[0] = 0;
    add_loc(d);
    /* Leerzeichen: Platz fuer die Uebersetzung ("Location:")              */
    lab(dc, y += 20, "Ort:     ", line, w);
    line[0] = 0;
    if (d->pci >= 0) {
        add(line, "PCI ");
        addx(line, pt[d->pci].vendor, 4);
        add(line, ":");
        addx(line, pt[d->pci].device, 4);
        add(line, ", Klasse ");
        addx(line, pt[d->pci].cls, 2);
        addx(line, pt[d->pci].sub, 2);
        addx(line, pt[d->pci].progif, 2);
    } else if (d->pnp >= 0) {
        pnp_id(line, nt[d->pnp].lid);
        add(line, nt[d->pnp].act == 2 ? " (vom BIOS eingestellt)" : " (von AT-DOS eingestellt)");
    }
#ifdef FAPI32
    else
        dev_ident(d);
#endif
    y += 20;
    if (line[0])
        lab(dc, y, "Kennung:", line, w);
    y += 32;
    group(dc, y, h - 14, w, "Ger\xE4testatus");
    status_text(d);
    sunken(dc, 22, y + 14, w - 22, h - 24, C_LGRAY);
    text(dc, 28, y + 20, w - 28, h - 28, line, DT_LEFT | DT_WORDBREAK);
}

static struct fapi_dirent de;
static char dfile[40];                  /* Pfad der Treiberdatei, "" = nicht gefunden */
static void find_file(const char *n)
{
    static const char *const dir[2] = { "C:\\DOS\\SYSTEM", "C:\\DOS" };
    unsigned i;
    short k;
    for (k = 0; n && k < 2; k++) {
        scopy(dfile, dir[k], sizeof(dfile));
        dfile[0] = sysdrv;
        for (i = 0; !FAPI_FAILED(DosFindEntry(&de, i, dfile)); i++)
            if (same(de.name, n)) {
                scat(dfile, "\\", sizeof(dfile));
                scat(dfile, n, sizeof(dfile));
                return;
            }
    }
    dfile[0] = 0;
}
static void two(char *d, unsigned v)
{
    if (v < 10)
        add(d, "0");
    addn(d, v);
}

static void page_driver(HDC dc, struct dev *d, short w, short h)
{
    static const struct { unsigned f; const char *n; } cap[] = {
        { DRVF_DMA, "DMA" }, { DRVF_FLUSH, "Cache leeren" }, { DRVF_MEDIA, "Medienwechsel" },
        { DRVF_EJECT, "Auswerfen" }, { DRVF_CDAUDIO, "CD-Audio" },
        { DRVF_SUSPEND, "Energiesparen" }, { DRVF_DEINIT, "Entladen" } };
    short y = TABH + 58, i, n = 0;
    struct drv_info *x;
    if (d->drv < 0) {
        if (d->st == S_NODRV || d->st == S_VGA || d->st == S_EMPTY)
            status_text(d);
        else
            scopy(line, (d->st & 0x7F) == S_KERNEL ?
                  "Den Treiber enth\xE4lt der Kernel von AT-DOS (ATDOS.SYS)." :
                  "Dieses Ger\xE4t braucht keinen Treiber.", sizeof(line));
        text(dc, 16, y, w - 16, h - 16, line, DT_LEFT | DT_WORDBREAK);
        return;
    }
#ifdef FAPI32
    dev_driver(dc, d, w, h);
    return;
#endif
    x = &dt[d->drv].d;
    lab(dc, y, "Treiberdatei:", dfile[0] ? dfile : drv_name(d), w);
    if (dfile[0]) {
        line[0] = 0;
        two(line, de.date & 31);
        add(line, ".");
        two(line, (de.date >> 5) & 15);
        add(line, ".");
        addn(line, 1980 + (de.date >> 9));
        lab(dc, y += 20, "Treiberdatum:", line, w);
        line[0] = 0;
        addp(line, de.size);
        add(line, " Byte");
        lab(dc, y += 20, "Gr\xF6\xDF" "e:", line, w);
    }
    if (dt[d->drv].i.kind == 2 || !dt[d->drv].ok) {
        lab(dc, y += 20, "Art: ", dt[d->drv].i.kind == 2 ? "Dateisystem (IFS=)" : "Treiber (DEVICE=)", w);
        return;
    }
    line[0] = 0;
    add_oem(line, x->desc);
    lab(dc, y += 20, "Beschreibung:", line, w);
    if (d->cat != C_NPNP)
        lab(dc, y += 20, "Betriebsart:", x->caps & DRVF_IRQ ? "mit Interrupt" : "ohne Interrupt", w);
    line[0] = 0;
    for (i = 0; i < sizeof(cap) / sizeof(cap[0]); i++)
        if (x->caps & cap[i].f) {
            if (n++)
                add(line, ", ");
            add(line, cap[i].n);
        }
    text(dc, 16, y + 20, 118, y + 36, "Unterst\xFCtzt:", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    text(dc, 122, y + 21, w - 12, h - 8, n ? line : "-", DT_LEFT | DT_WORDBREAK);
}

static void add_range(struct res *r)
{
    if (r->type == R_IO) {
        addx(line, r->start, 4);
        if (r->len > 1) {
            add(line, " - ");
            addx(line, r->start + r->len - 1, 4);
        }
    } else if (r->type == R_MEM)
        add_mem(line, r);
    else
        two(line, r->start);
}
static void page_res(HDC dc, struct dev *d, short w, short h)
{
    static const char *const tn[5] = { "", "E/A-Bereich", "DMA", "IRQ", "Speicher" };
    short y = TABH + 58, i, j, k, n = 0, b = y + 18 + 16 + NRESD * 15 + 6;
    struct res *a, *c;
    if (!d->nr) {
        text(dc, 16, y, w - 16, h - 16, d->pci >= 0 && !GUI7 ?
             "F\xFCr dieses Ger\xE4t ist nichts angemeldet. Speicherbereiche von PCI-Karten zeigt AT-DOS nicht an." :
             "Dieses Ger\xE4t belegt keine eigenen Ressourcen.", DT_LEFT | DT_WORDBREAK);
        return;
    }
    text(dc, 16, y, w - 16, y + 16, "Ressourceneinstellungen:", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    y += 18;
    sunken(dc, 16, y, w - 16, b, C_WHITE);
    fill(dc, 18, y + 2, w - 18, y + 18, C_LGRAY);
    edge(dc, 18, y + 2, 140, y + 18, C_WHITE, C_GRAY);
    edge(dc, 140, y + 2, w - 18, y + 18, C_WHITE, C_GRAY);
    text(dc, 24, y + 2, 138, y + 18, "Ressourcentyp", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    text(dc, 146, y + 2, w - 20, y + 18, "Einstellung", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    for (i = 0, y += 19; i < d->nr; i++, y += 15) {
        line[0] = 0;
        add_range(&d->r[i]);
        text(dc, 24, y, 138, y + 15, tn[d->r[i].type], DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        text(dc, 146, y, w - 20, y + 15, line, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }
    /* wer benutzt dasselbe? */
    line[0] = 0;
    for (i = 0; i < d->nr; i++)
        for (j = 0; j < nd; j++)
            for (k = 0; &dv[j] != d && k < dv[j].nr; k++) {
                a = &d->r[i];
                c = &dv[j].r[k];
                if (a->type != c->type || (ul)a->start + a->len <= c->start ||
                    (ul)c->start + c->len <= a->start || slen(line) > 220)
                    continue;
                if (n++)
                    add(line, "\n");
                add(line, tn[a->type]);
                add(line, " ");
                add_range(a);
                add(line, ": ");
                add(line, dv[j].name);
            }
    y = b + 6;
    text(dc, 16, y, w - 16, y + 16, "Gemeinsam genutzt mit:", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    sunken(dc, 16, y + 18, w - 16, h - 12, C_LGRAY);
    text(dc, 22, y + 22, w - 22, h - 15, n ? line : "Kein anderes Ger\xE4t nutzt diese Ressourcen.",
         DT_LEFT | DT_WORDBREAK);
}

static void draw_tab(HDC dc, short i)
{
    short x = 2 + i * TABW, on = i == pg, l = x - (on ? 2 : 0), r = x + TABW + (on ? 2 : 0),
          t = on ? 0 : 2;
    fill(dc, l, t, r, TABH + (on ? 1 : 0), C_LGRAY);
    fill(dc, l, t + 2, l + 1, TABH + on, C_WHITE);
    fill(dc, l + 1, t + 1, l + 2, t + 2, C_WHITE);
    fill(dc, l + 2, t, r - 2, t + 1, C_WHITE);
    fill(dc, r - 2, t + 1, r - 1, t + 2, C_BLACK);
    fill(dc, r - 1, t + 2, r, TABH, C_BLACK);
    fill(dc, r - 2, t + 2, r - 1, TABH, C_GRAY);
    text(dc, x, t + 1, x + TABW, TABH, tabn[i], DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}
static long pageproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    static char foc;
    struct dev *d = &dv[pd_];
    RECT r;
    HDC dc;
    short i;
    switch (m) {
    case WM_GETDLGCODE:
        return 1;                       /* DLGC_WANTARROWS                */
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        foc = m == WM_SETFOCUS;
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_KEYDOWN:
        i = wp == VK_RIGHT ? pg + 1 : wp == VK_LEFT ? pg + 2 : -1;
        if (i < 0)
            break;
        i %= 3;
        goto page;
    case WM_LBUTTONDOWN:
        GuiSetFocus(h);
        if ((short)HIWORD(lp) >= TABH)
            return 0;
        i = ((short)LOWORD(lp) - 2) / TABW;
        if (i > 2)
            return 0;
    page:
        if (i != pg) {
            pg = i;
            GuiInvalidateRect(h, 0, 0);
        }
        return 0;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        GuiSetTextColor(dc, C_BLACK);
        fill(dc, 0, 0, r.right, r.bottom, C_LGRAY);
        edge(dc, 0, TABH, r.right, r.bottom, C_WHITE, C_BLACK);
        edge(dc, 1, TABH + 1, r.right - 1, r.bottom - 1, C_LGRAY, C_GRAY);
        for (i = 0; i < 3; i++)
            if (i != pg)
                draw_tab(dc, i);
        draw_tab(dc, pg);
        if (foc) {
            RECT q;
            q.left = 6 + pg * TABW;
            q.right = pg * TABW + TABW - 2;
            q.top = 3;
            q.bottom = TABH - 2;
            GuiDrawFocusRect(dc, &q);
        }
        clr(7);
        lay(d->cat);
        if (d->st == S_NODRV)
            lay(IC_WARN);
        put(dc, 14, TABH + 12, 32);
        text(dc, 60, TABH + 12, r.right - 12, TABH + 44, d->name, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        if (pg == 0)
            page_general(dc, d, r.right, r.bottom);
        else if (pg == 1)
            page_driver(dc, d, r.right, r.bottom);
        else
            page_res(dc, d, r.right, r.bottom);
        GuiEndPaint(h, &ps);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static long propproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    RECT r, o;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        GuiGetWindowRect(h, &r);
        GuiGetWindowRect(hmain, &o);
        o.left += 30;
        o.top += 20;
        if (o.top + r.bottom - r.top > GuiGetSystemMetrics(SM_CYSCREEN))
            o.top = GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top);
        if (o.left + r.right - r.left > GuiGetSystemMetrics(SM_CXSCREEN))
            o.left = GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left);
        GuiSetWindowPos(h, 0, o.left < 0 ? 0 : o.left, o.top < 0 ? 0 : o.top, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER);
        return 1;
    case WM_COMMAND:
        if (wp == IDOK || wp == IDCANCEL) {
            GuiEndDialog(h, wp);
            return 1;
        }
        break;
    case WM_CTLCOLOR:                   /* grauer Grund wie Windows 2000  */
        if (HIWORD(lp) == CTLCOLOR_DLG || HIWORD(lp) == CTLCOLOR_BTN)
            return (long)GuiGetStockObject(LTGRAY_BRUSH);
    }
    return 0;
}
static void props(void)
{
    struct dlgb d;
    pd_ = prop_dev();
    if (pd_ < 0)
        return;
    pg = 0;
    find_file(drv_name(&dv[pd_]));
    scopy(line, "Eigenschaften von ", sizeof(line));
    add(line, dv[pd_].name);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_3DLOOK, -1, -1, 200, 206, line);
    DlgItem(&d, 144, 188, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 5, 5, 190, 178, 10, WS_TABSTOP, "DvSeite", "");
    GuiDialogBox(tpl, d.n, hmain, propproc, 0);
    GuiSetFocus(htree);
}

/* ---- Hauptfenster --------------------------------------------------------- */
#define TBH 28                          /* Werkzeugleiste                 */
#define SBH 20                          /* Statuszeile                    */
static const WORD tbid[3] = { ID_PROPS, ID_SCAN, ID_HELP };
static short tbdown = -1;

static void enable(void)
{
    static short was = -1;
    short on = prop_dev() >= 0;
    if (on == was)
        return;
    was = on;
    GuiEnableMenuItem(mact, ID_PROPS, on ? MF_ENABLED : MF_GRAYED);
    GuiEnableMenuItem(mpop, ID_PROPS, on ? MF_ENABLED : MF_GRAYED);
}
static void menu_state(void)
{
    short i;
    for (i = 0; i < 3; i++)
        GuiCheckMenuItem(mview, ID_VTYPE + i, i == view ? MF_CHECKED : MF_UNCHECKED);
    GuiCheckMenuItem(mview, ID_HIDDEN, hidden ? MF_CHECKED : MF_UNCHECKED);
}
static void open_problems(void)         /* fehlt ein Treiber: aufklappen  */
{
    short i, p;
    for (i = 0; i < nd; i++)
        if (dv[i].st == S_NODRV) {
            catopen[dv[i].cat] = 1;
            for (p = dv[i].par; p >= 0; p = dv[p].par)
                devopen[p] = 1;
        }
    devopen[pc] = 1;
}
static void rescan(void)
{
    short i;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    scan();
    for (i = 0; i < NDEV; i++)          /* Nummern koennen andere sein    */
        devopen[i] = 0;
    open_problems();
    cur = top = 0;
    rebuild();
    GuiInvalidateRect(hmain, 0, 1);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
}

#ifdef FAPI32
static char busy;                       /* Eigenschaften offen            */
/* Ein Stick kam oder ging: neu lesen, der Baum bleibt, wie er ist */
static void look(void)
{
    static unsigned open[NDEV];
    unsigned at = prop_dev() >= 0 ? dx[prop_dev()].id : 0;
    short i, n = 0, oldtop = top;
    if (busy || dev_sum() == devsum)
        return;
    for (i = 0; i < nd; i++)
        if (devopen[i])
            open[n++] = dx[i].id ? dx[i].id : ~(unsigned)i;
    scan();
    memset(devopen, 0, sizeof(devopen));
    while (n--)
        for (i = 0; i < nd; i++)
            if (open[n] == (dx[i].id ? dx[i].id : ~(unsigned)i))
                devopen[i] = 1;
    open_problems();
    rebuild();
    for (i = 0; at && i < nrow; i++)
        if (rw[i].kind == K_DEV && dx[rw[i].ref].id == at)
            cur = i;
    scroll_to(oldtop);
    enable();
    GuiInvalidateRect(htree, 0, 0);
    GuiInvalidateRect(hmain, 0, 1);
}
#endif

static void command(WORD id)
{
    switch (id) {
#ifdef FAPI32
    case ID_PROPS:
        busy = 1;
        props();
        busy = 0;
        return;
#else
    case ID_PROPS: props(); return;
#endif
    case ID_SCAN: rescan(); return;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); return;
    case ID_VTYPE: case ID_VCONN: case ID_VRES:
        view = id - ID_VTYPE;
        cur = top = 0;
        break;
    case ID_HIDDEN:
        hidden = !hidden;
        cur = top = 0;
        break;
    case ID_HELP: GuiHelp(hmain, HLP_DEVMGR); return;
    default: return;
    }
    menu_state();
    rebuild();
}

static void key(WORD k)
{
    struct row *r = &rw[cur];
    short i, v = vis();
    switch (k) {
    case VK_UP: select_row(cur - 1); break;
    case VK_DOWN: select_row(cur + 1); break;
    case VK_PRIOR: select_row(cur - v + 1); break;
    case VK_NEXT: select_row(cur + v - 1); break;
    case VK_HOME: select_row(0); break;
    case VK_END: select_row(nrow - 1); break;
    case VK_LEFT:
        if (r->kids && r->open)
            toggle(cur);
        else {
            for (i = cur; i && rw[i].depth >= r->depth; i--)
                ;
            select_row(i);
        }
        break;
    case VK_RIGHT:
        if (r->kids && !r->open)
            toggle(cur);
        else if (r->kids)
            select_row(cur + 1);
        break;
    case VK_ADD:
        if (!r->open)
            toggle(cur);
        break;
    case VK_SUBTRACT:
        if (r->open)
            toggle(cur);
        break;
    case VK_RETURN:
        if (prop_dev() >= 0)
            command(ID_PROPS);
        else
            toggle(cur);
        break;
    }
}

static long treeproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    static short lastw;
    RECT r;
    POINT p;
    HDC dc;
    short i, y, x, v;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        for (i = ps.rcPaint.top / ROWH, y = i * ROWH; y < ps.rcPaint.bottom && top + i < nrow;
             i++, y += ROWH)
            draw_row(dc, top + i, y, r.right);
        if (y < ps.rcPaint.bottom)
            fill(dc, 0, y, r.right, r.bottom, C_WHITE);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        if (wp != 1 && nrow) {
            v = nrow - vis();
            if (top > v)
                top = v < 0 ? 0 : v;
            bar();
            if ((short)LOWORD(lp) != lastw)
                GuiInvalidateRect(h, 0, 0);
            lastw = (short)LOWORD(lp);
        }
        return 0;
    case WM_VSCROLL:
        v = vis();
        switch (wp) {
        case SB_LINEUP: scroll_to(top - 1); break;
        case SB_LINEDOWN: scroll_to(top + 1); break;
        case SB_PAGEUP: scroll_to(top - v + 1); break;
        case SB_PAGEDOWN: scroll_to(top + v - 1); break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK: scroll_to((short)LOWORD(lp)); break;
        case SB_TOP: scroll_to(0); break;
        case SB_BOTTOM: scroll_to(nrow); break;
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_F5)
            command(ID_SCAN);
        else if (wp == VK_F1)
            command(ID_HELP);
        else
            key(wp);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(h);
        x = (short)LOWORD(lp);
        i = top + (short)HIWORD(lp) / ROWH;
        if (i >= nrow)
            return 0;
        v = icon_x(&rw[i]);
        if (rw[i].depth && rw[i].kids && x >= v - INDENT && x < v) {
            if (m != WM_RBUTTONDOWN)
                toggle(i);
            return 0;
        }
        if (x < v)
            return 0;
        select_row(i);
        if (m == WM_LBUTTONDBLCLK) {
            if (rw[i].kids)
                toggle(i);
            else
                GuiPostMessage(hmain, WM_COMMAND, ID_PROPS, 0);
        } else if (m == WM_RBUTTONDOWN) {
            p.x = x;
            p.y = (short)HIWORD(lp);
            GuiClientToScreen(h, &p);
            GuiTrackPopupMenu(mpop, 0, p.x, p.y, hmain);
        }
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void tb_rect(short i, RECT *r)
{
    r->left = 6 + i * 26 + (i == 2 ? 6 : 0);
    r->top = 3;
    r->right = r->left + 24;
    r->bottom = r->top + 22;
}
static void draw_tb(HDC dc, short i)
{
    RECT r;
    short o = i == tbdown;
    tb_rect(i, &r);
    fill(dc, r.left, r.top, r.right, r.bottom, C_LGRAY);
    clr(7);
    lay(IC_PROPS + i);
    put(dc, r.left + 4 + o, r.top + 3 + o, 16);
    if (o)
        edge(dc, r.left, r.top, r.right, r.bottom, C_GRAY, C_WHITE);
}
static short tb_hit(DWORD lp)
{
    RECT r;
    short i, x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    for (i = 0; i < 3; i++) {
        tb_rect(i, &r);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
            return i;
    }
    return -1;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short i, n, b;
    if (m == WM_CREATE || m == WM_SYSCOLORCHANGE)
        c_face = GuiGetSysColor(COLOR_BTNFACE);
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        fill(dc, 0, 0, r.right, 1, C_GRAY);
        fill(dc, 0, 1, r.right, 2, C_WHITE);
        for (i = 0; i < 3; i++)
            draw_tb(dc, i);
        fill(dc, 61, 4, 62, TBH - 4, C_GRAY);
        fill(dc, 62, 4, 63, TBH - 4, C_WHITE);
        b = r.bottom - SBH;
        edge(dc, 0, TBH, r.right, b, C_GRAY, C_WHITE);
        edge(dc, 1, TBH + 1, r.right - 1, b - 1, C_BLACK, C_LGRAY);
        edge(dc, 0, b + 2, r.right, r.bottom, C_GRAY, C_WHITE);
        for (i = n = b = 0; i < nd; i++) {
            n += !shy(i);
            b += dv[i].st == S_NODRV;
        }
        line[0] = 0;
        addn(line, n);
        add(line, " Ger\xE4te");
        if (b) {
            add(line, ", davon ohne Treiber: ");
            addn(line, b);
        }
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        text(dc, 6, r.bottom - SBH + 3, r.right - 4, r.bottom - 1, line, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        if (htree && wp != 1) {
            GuiMoveWindow(htree, 2, TBH + 2, LOWORD(lp) - 4, HIWORD(lp) - TBH - SBH - 4, 1);
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    case WM_SETFOCUS:
        if (htree)
            GuiSetFocus(htree);
        return 0;
    case WM_LBUTTONDOWN:
        tbdown = tb_hit(lp);
        if (tbdown == 0 && prop_dev() < 0)
            tbdown = -1;
        if (tbdown >= 0) {
            GuiSetCapture(h);
            tb_rect(tbdown, &r);
            GuiInvalidateRect(h, &r, 0);
        }
        return 0;
    case WM_LBUTTONUP:
        if (tbdown >= 0) {
            GuiReleaseCapture();
            i = tbdown;
            tbdown = -1;
            tb_rect(i, &r);
            GuiInvalidateRect(h, &r, 0);
            GuiUpdateWindow(h);
            if (tb_hit(lp) == i)
                command(tbid[i]);
        }
        return 0;
    case WM_COMMAND:
        command(wp);
        return 0;
#ifdef FAPI32
    case WM_TIMER:
        if (!GuiIsIconic(h))
            look();
        return 0;
#endif
    case WM_CLOSE:
        GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void menus(void)
{
    HMENU m;
    hmenu = GuiCreateMenu();
    mact = GuiCreatePopupMenu();
    GuiAppendMenu(mact, MF_STRING, ID_SCAN, "&Neu einlesen\tF5");
    GuiAppendMenu(mact, MF_STRING, ID_PROPS, "&Eigenschaften\tEingabe");
    GuiAppendMenu(mact, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mact, MF_STRING, ID_EXIT, "&Beenden");
    GuiAppendMenu(hmenu, MF_POPUP, mact, "&Vorgang");
    mview = GuiCreatePopupMenu();
    GuiAppendMenu(mview, MF_STRING, ID_VTYPE, "Ger\xE4te nach &Typ");
    GuiAppendMenu(mview, MF_STRING, ID_VCONN, "Ger\xE4te nach &Verbindung");
    GuiAppendMenu(mview, MF_STRING, ID_VRES, "&Ressourcen nach Typ");
#ifndef FAPI32                          /* dort hat alles einen Platz     */
    GuiAppendMenu(mview, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mview, MF_STRING, ID_HIDDEN, "&Ausgeblendete Ger\xE4te anzeigen");
#endif
    GuiAppendMenu(hmenu, MF_POPUP, mview, "&Ansicht");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_HELP, "&Inhalt\tF1");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Hilfe");
    mpop = GuiCreatePopupMenu();
    GuiAppendMenu(mpop, MF_STRING, ID_SCAN, "&Neu einlesen");
    GuiAppendMenu(mpop, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mpop, MF_STRING, ID_PROPS, "&Eigenschaften");
}

void main(void)
{
    static LOGFONT lf;
    static MSG mg;
    short i;
    if (!GuiInit("DEVMGR")) {
        puts("DEVMGR l\x84uft nur in der Oberfl\x84" "che (GUI); in der Befehlszeile: MSD\r\n");
        DosExit(1);
    }
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tx, sizeof(tx))) && tx[1] == ':')
        sysdrv = up(tx[0]);
    if (FAPI_FAILED(DosGetEnv("COMPUTERNAME", host, sizeof(host))) || !host[0])
        scopy(host, "ATDOS", sizeof(host));
    for (i = 0; host[i]; i++)
        host[i] = up(host[i]);
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = 0x22;
    scopy(lf.lfFaceName, "Helv", sizeof(lf.lfFaceName));
    hf = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("DevMgr", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DvBaum", treeproc, CS_DBLCLKS, 0, 0, 0);
    GuiRegisterClass("DvSeite", pageproc, 0, 0, 0, 0);
    menus();
    scan();
    open_problems();
    build();
    hmain = GuiCreateWindow(0, "DevMgr", TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            30, 20, 460, 400, 0, hmenu, 0);
    make_strip();
    htree = GuiCreateWindow(0, "DvBaum", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL,
                            2, TBH + 2, 100, 100, hmain, 1, 0);
    menu_state();
    enable();
    {
        RECT r;
        GuiGetClientRect(hmain, &r);
        GuiMoveWindow(htree, 2, TBH + 2, r.right - 4, r.bottom - TBH - SBH - 4, 0);
    }
    bar();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(htree);
#ifdef FAPI32
    GuiSetTimer(hmain, 1, 2000);
#endif
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    GuiSelectObject(hstrip, hstripo);
    GuiDeleteObject(hstripb);
    GuiDeleteDC(hstrip);
    GuiDeleteObject(hf);
    GuiTerm();
    DosExit(0);
}
