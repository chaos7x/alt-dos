/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LSPCI.EXE - PCI-Geraete auflisten, wie lspci von Linux:
 *   LSPCI [-n|-nn] [-v] [-k] [-s [Bus:][Geraet][.Fkt]] [-d [Herst]:[Geraet]]
 *         [-i Datei]
 * Die Liste kommt vom Kernel (DosBusInfo), die Namen aus pcinames.h; liegt
 * eine PCI.IDS (pci-ids.ucw.cz) im Verzeichnis \DOS oder \DOS\SYSTEM, gelten
 * deren Namen. -k: Treiber aus HW.LST, geladen laut DosDrvInfo.
 */
#include "fapi.h"
#include "util.h"
#include "pcinames.h"
#define PROG "LSPCI"
#include "targ.h"

#define NPCI  64
#define NNAME 72
#define NDRV  4

static struct fapi_pcidev pt[NPCI];
static char vn[NPCI][32], dn[NPCI][NNAME];      /* Namen aus PCI.IDS     */
static char dv[NPCI][NDRV][13], ld[NPCI][NDRV]; /* Treiber, geladen?     */
static unsigned np;
static char sysdrv = 'C';

static void usage(void)
{
    puts("Zeigt die Ger\x84te am PCI-Bus (wie lspci von Linux).\r\n\r\n"
         "LSPCI [-n | -nn] [-v] [-k] [-s Stelle] [-d Kennung] [-i Datei]\r\n\r\n"
         "  -n   Kennungen als Zahlen statt der Namen\r\n"
         "  -nn  Namen und Kennungen\r\n"
         "  -v   ausf\x81hrlich: Klasse, Interrupt, Treiber\r\n"
         "  -k   Treiber zeigen, die AT-DOS f\x81r das Ger\x84t hat\r\n"
         "  -s   nur diese Stelle, [Bus:][Ger\x84t][.Funktion], z. B. -s 00:01.1\r\n"
         "  -d   nur diese Kennung, [Hersteller]:[Ger\x84t], z. B. -d 8086:\r\n"
         "  -i   Namen aus dieser Datei (Format pci.ids)\r\n\r\n"
         "AT-DOS kennt die Karten, die es bedient, und viele Chips\x84tze. Liegt eine\r\n"
         "PCI.IDS (pci-ids.ucw.cz) in \\DOS oder \\DOS\\SYSTEM, gelten deren Namen.\r\n");
}

static void hx(unsigned v, int k)
{
    while (k--)
        putc("0123456789abcdef"[(v >> (k << 2)) & 15]);
}

static int hexv(const char **p, unsigned *v)        /* 0 = keine Ziffer      */
{
    const char *s = *p;
    char c;
    *v = 0;
    for (;; s++) {
        c = up(*s);
        if (c >= '0' && c <= '9')
            *v = *v << 4 | (c - '0');
        else if (c >= 'A' && c <= 'F')
            *v = *v << 4 | (c - 'A' + 10);
        else
            break;
    }
    c = s != *p;
    *p = s;
    return c;
}

static const char *clsname(struct fapi_pcidev *p)
{
    unsigned char s = p->sub;
    switch (p->cls) {
    case 0: return s == 1 ? "VGA-Grafik" : "Ger\x84t (alt)";
    case 1: return s == 0 ? "SCSI-Controller" : s == 1 ? "IDE-Controller" :
                   s == 2 ? "Diskettencontroller" : s == 4 ? "RAID-Controller" :
                   s == 6 ? "SATA-Controller" : s == 8 ? "NVMe-Controller" : "Massenspeicher";
    case 2: return s == 0 ? "Ethernet" : "Netzwerk";
    case 3: return s == 0 ? "VGA-Grafik" : s == 2 ? "3D-Grafik" : "Grafik";
    case 4: return s == 1 || s == 3 ? "Audio" : "Multimedia";
    case 5: return "Speicher";
    case 6: return s == 0 ? "Host-Br\x81" "cke" : s == 1 ? "ISA-Br\x81" "cke" :
                   s == 2 ? "EISA-Br\x81" "cke" : s == 4 ? "PCI-Br\x81" "cke" :
                   s == 5 ? "PCMCIA-Br\x81" "cke" : s == 7 ? "CardBus-Br\x81" "cke" : "Br\x81" "cke";
    case 7: return s == 0 ? "Serieller Anschluss" : s == 1 ? "Paralleler Anschluss" : "Kommunikation";
    case 8: return "Systemger\x84t";
    case 9: return "Eingabeger\x84t";
    case 0x0B: return "Prozessor";
    case 0x0C: return s == 0 ? "FireWire" : s == 5 ? "SMBus" : s != 3 ? "Serieller Bus" :
                      p->progif == 0 ? "USB (UHCI)" : p->progif == 0x10 ? "USB (OHCI)" :
                      p->progif == 0x20 ? "USB 2.0 (EHCI)" : p->progif == 0x30 ? "USB 3.0 (xHCI)" : "USB";
    case 0x0D: return "Funk";
    case 0x10: return "Verschl\x81sselung";
    }
    return "Ger\x84t";
}

/* ---- PCI.IDS: einmal durchlesen, Zeilen "vvvv  Name", "\tdddd  Name" ------ */
static void idline(const char *s)
{
    static unsigned cur;
    static char on;
    const char *p = s;
    unsigned i, v;
    if (*s == '#' || !*s)
        return;
    if (*s == '\t') {
        p++;
        if (!on || *p == '\t' || !hexv(&p, &v) || p != s + 5)
            return;
        while (*p == ' ')
            p++;
        for (i = 0; i < np; i++)
            if (pt[i].vendor == cur && pt[i].device == v)
                scopy(dn[i], p, NNAME);
        return;
    }
    on = 0;
    if (!hexv(&p, &v) || p != s + 4 || *p != ' ')
        return;                         /* "C 00 ...": Klassen           */
    while (*p == ' ')
        p++;
    cur = v;
    for (i = 0; i < np; i++)
        if (pt[i].vendor == v) {
            scopy(vn[i], p, sizeof(vn[i]));
            on = 1;
        }
}

static int read_ids(const char *name)
{
    static char b[8192], l[96];
    unsigned h, n, i, k = 0;
    h = DosOpen(name);
    if (FAPI_FAILED(h))
        return 0;
    while ((n = DosRead(h, b, sizeof(b))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            if (b[i] == '\n') {
                l[k] = 0;
                idline(l);
                k = 0;
            } else if (b[i] != '\r' && k < sizeof(l) - 1)
                l[k++] = b[i];
        }
    l[k] = 0;
    idline(l);
    DosClose(h);
    return 1;
}

#ifdef FAPI32
/* 7.x: der Kernel weiss, wer ein Geraet bedient */
static void read_hwlst(void)
{
    static struct fapi_devinfo d;
    unsigned i, j;
    for (i = 0; !DosDevInfo(i, &d); i++)
        for (j = 0; j < np; j++)
            if (d.bus == DEVB_PCI && d.driver[0] && d.loc == pt[j].loc) {
                scopy(dv[j][0], d.driver, 13);
                ld[j][0] = 1;
            }
}
#else
/* ---- HW.LST: "DATEI KLASSE ERKENNUNG vvvv:dddd,Kccss[pp],..." -------------- */
static int drv_loaded(const char *n)
{
    static struct fapi_drvinfo di;
    unsigned i;
    for (i = 0; i < 64 && !FAPI_FAILED(DosDrvInfo(i, &di)); i++)
        if (di.kind && same(di.name, n))
            return 1;
    return 0;
}

static int hits(struct fapi_pcidev *p, const char *w)
{
    unsigned v, d = 0;
    if (up(*w) == 'K') {
        w++;
        d = slen(w);
        hexv(&w, &v);
        if (d == 4)
            return v == ((unsigned)p->cls << 8 | p->sub);
        return d == 6 && v == ((unsigned)p->sub << 8 | p->progif) &&
               (w -= 6, up(w[0]) == "0123456789ABCDEF"[p->cls >> 4]) &&
               up(w[1]) == "0123456789ABCDEF"[p->cls & 15];
    }
    if (!hexv(&w, &v) || *w++ != ':' || !hexv(&w, &d))
        return 0;
    return v == p->vendor && d == p->device;
}

static void read_hwlst(void)
{
    static char b[512], w[24], drv[13], path[] = "C:\\DOS\\SYSTEM\\HW.LST";
    unsigned h, n, i, j, q, k = 0, nr = 0;
    char c;
    path[0] = sysdrv;
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return;
    while ((n = DosRead(h, b, sizeof(b))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            c = b[i];
            if (c != ' ' && c != ',' && c != '\r' && c != '\n') {
                if (k < sizeof(w) - 1)
                    w[k++] = c;
                continue;
            }
            w[k] = 0;
            if (k && !nr)
                scopy(drv, w, sizeof(drv));
            for (j = 0; k && nr >= 3 && drv[0] != ';' && j < np; j++)
                if (hits(&pt[j], w)) {
                    for (q = 0; q < NDRV && dv[j][q][0] && !same(dv[j][q], drv); q++)
                        ;
                    if (q < NDRV && !dv[j][q][0]) {
                        scopy(dv[j][q], drv, 13);
                        ld[j][q] = drv_loaded(drv);
                    }
                }
            if (k)
                nr++;
            k = 0;
            if (c == '\n')
                nr = 0;
        }
    DosClose(h);
}
#endif

static void drivers(unsigned i)
{
    unsigned q, m, any = 0;
    for (m = 0; m < 2; m++) {
        any = 0;
        for (q = 0; q < NDRV && dv[i][q][0]; q++)
            if (ld[i][q] == (m == 0)) {
                puts(any++ ? ", " : m == 0 ? "\tTreiber geladen: " : "\tTreiber vorhanden: ");
                puts(dv[i][q]);
            }
        if (any)
            puts("\r\n");
    }
}

/* -s [Bus:][Geraet][.Fkt] bzw. -d [Herst]:[Geraet]; *a, *b, *c = FFFFh frei */
static void slot(const char *s, unsigned *bus, unsigned *dev, unsigned *fn)
{
    const char *p = s;
    unsigned v;
    int ok = hexv(&p, &v);
    if (*p == ':') {
        if (ok)
            *bus = v;
        p++;
        ok = hexv(&p, &v);
    }
    if (ok)
        *dev = v;
    if (*p == '.') {
        p++;
        if (hexv(&p, &v))
            *fn = v;
    }
    if (*p) {
        fail("falsche Angabe: ", s);
        DosExit(2);
    }
}

void main(void)
{
    static char ids[FAPI_PATHLEN];
    const char *v, *d;
    struct fapi_pcidev *p;
    unsigned i, sb = 0xFFFF, sd = 0xFFFF, sf = 0xFFFF, wv = 0xFFFF, wd = 0xFFFF, any = 0;
    int o_n = 0, o_v = 0, o_k = 0, cls, err = 0;
    char o;

    ta_open();
    while ((o = opt_next("nvks:d:i:")) != 0)
        switch (o) {
        case 'n': o_n++; break;
        case 'v': o_v = o_k = 1; break;
        case 'k': o_k = 1; break;
        case 's': slot(opt_arg, &sb, &sd, &sf); break;
        case 'i': scopy(ids, opt_arg, sizeof(ids)); break;
        case 'd':
            d = opt_arg;
            if (hexv(&d, &i))
                wv = i;
            if (*d == ':') {
                d++;
                if (hexv(&d, &i))
                    wd = i;
            }
            if (*d) {
                fail("falsche Angabe: ", opt_arg);
                DosExit(2);
            }
        }
    if (nops) {
        fail("unbekannte Angabe: ", op(0));
        DosExit(2);
    }
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", ta_w, sizeof(ta_w))) && ta_w[1] == ':')
        sysdrv = up(ta_w[0]);
    for (np = 0; np < NPCI && !FAPI_FAILED(DosBusInfo(BUS_PCI, np, &pt[np])); np++)
        ;
    if (!np) {
        eputs("Kein PCI-Bus gefunden.\r\n");
        DosExit(1);
    }
    if (ids[0] && !read_ids(ids)) {
        fail("Datei nicht gefunden: ", ids);
        err = 1;
    }
    if (!ids[0] && o_n != 1) {
        scopy(ids, "C:\\DOS\\PCI.IDS", sizeof(ids));
        ids[0] = sysdrv;
        if (!read_ids(ids)) {
            scopy(ids + 7, "SYSTEM\\PCI.IDS", sizeof(ids) - 7);
            read_ids(ids);
        }
    }
    if (o_k)
        read_hwlst();
    for (i = 0; i < np; i++) {
        p = &pt[i];
        if ((sb != 0xFFFF && sb != p->loc >> 8) || (sd != 0xFFFF && sd != ((p->loc >> 3) & 31)) ||
            (sf != 0xFFFF && sf != (p->loc & 7)) || (wv != 0xFFFF && wv != p->vendor) ||
            (wd != 0xFFFF && wd != p->device))
            continue;
        if (any++ && o_v)
            puts("\r\n");
        hx(p->loc >> 8, 2);
        putc(':');
        hx((p->loc >> 3) & 31, 2);
        putc('.');
        hx(p->loc & 7, 1);
        putc(' ');
        if (o_n == 1) {
            hx(p->cls, 2);
            hx(p->sub, 2);
            puts(": ");
        } else {
            puts(clsname(p));
            if (o_n) {
                puts(" [");
                hx(p->cls, 2);
                hx(p->sub, 2);
                putc(']');
            }
            puts(": ");
            v = vn[i][0] ? vn[i] : pci_vendor(p->vendor);
            d = dn[i][0] ? dn[i] : pci_chip(p->vendor, p->device, &cls);
            puts(v ? v : "Hersteller");
            if (!v) {
                putc(' ');
                hx(p->vendor, 4);
            }
            putc(' ');
            puts(d ? d : "Ger\x84t ");
            if (!d)
                hx(p->device, 4);
        }
        if (o_n) {
            puts(o_n == 1 ? "" : " [");
            hx(p->vendor, 4);
            putc(':');
            hx(p->device, 4);
            puts(o_n == 1 ? "" : "]");
        }
        puts("\r\n");
        if (o_v) {
            puts("\tKlasse ");
            hx(p->cls, 2);
            hx(p->sub, 2);
            hx(p->progif, 2);
            if (p->irq && p->irq < 16) {
                puts(", IRQ ");
                put_num(p->irq, 0, 0);
            }
            puts("\r\n");
        }
        if (o_k)
            drivers(i);
    }
    DosExit(err || !any);
}
