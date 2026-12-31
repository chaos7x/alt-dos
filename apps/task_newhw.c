/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NEWHW.EXE - neue PCI-Karten beim Start (6.9, docs/FUNKTIONEN.md "Neue
 * PCI-Karten beim Start"). CMD /P ruft es vor der AUTOEXEC.CMD auf.
 *
 * \DOS\SYSTEM\PCI.LST merkt sich die Karten vom letzten Mal, je Zeile
 * "vvvv:dddd ccsspp". Fehlt sie, wird sie nur angelegt. Zu einer Karte, die
 * nicht darin steht, sucht NEWHW in HW.LST einen Treiber, der nicht geladen
 * ist, und fragt. Ja: SETUP /HW /NEU traegt ihn ein und laedt ihn gleich
 * (30.12.2026, vorher immer Neustart); nur wenn das nicht geht, bietet
 * NEWHW den Neustart an. Nein: die Karte gilt als bekannt. Keine Antwort:
 * beim naechsten Start wieder. ERRORLEVEL 4: neue Laufwerke (CMD prueft sie).
 */
#include "fapi.h"
#include "util.h"
#include "pcinames.h"

#define NPCI  64
#define NADD  6                         /* Treiber auf einmal           */
#define WAITS 30                        /* Sekunden bis "keine Antwort" */

static struct fapi_pcidev pt[NPCI];
static unsigned char isnew[NPCI], ask[NPCI];
static char lst[NPCI * 20];             /* PCI.LST                      */
static char add[NADD][13];
static char cls[NADD][8];
static unsigned np, nadd;
static char p_lst[] = "C:\\DOS\\SYSTEM\\PCI.LST";
static char p_hw[] = "C:\\DOS\\SYSTEM\\HW.LST";
static char p_set[] = "C:\\DOS\\COMMAND\\SETUP.EXE";

static void hx(char *d, unsigned v, int k)
{
    while (k--)
        *d++ = "0123456789ABCDEF"[(v >> (k << 2)) & 15];
}

static void entry(char *l, const struct fapi_pcidev *p)     /* 18 Zeichen */
{
    hx(l, p->vendor, 4);
    l[4] = ':';
    hx(l + 5, p->device, 4);
    l[9] = ' ';
    hx(l + 10, p->cls, 2);
    hx(l + 12, p->sub, 2);
    hx(l + 14, p->progif, 2);
    l[16] = '\r';
    l[17] = '\n';
    l[18] = 0;
}

static int has(const char *l)           /* Zeile l schon in lst?        */
{
    unsigned i, k;
    for (i = 0; lst[i]; i++) {
        if (i && lst[i - 1] != '\n')
            continue;
        for (k = 0; k < 16 && lst[i + k] == l[k]; k++)
            ;
        if (k == 16)
            return 1;
    }
    return 0;
}

static int hits(const struct fapi_pcidev *p, const char *w)
{
    static char l[20];
    unsigned i;
    entry(l, p);
    if (up(*w) == 'K') {                /* Kccss oder Kccsspp           */
        for (i = 0; w[i + 1] && i < 6 && up(w[i + 1]) == l[10 + i]; i++)
            ;
        return !w[i + 1] && (i == 4 || i == 6);
    }
    for (i = 0; i < 9 && up(w[i]) == l[i]; i++)
        ;
    return i == 9 && !w[9];
}

static int drv_loaded(const char *n)
{
    static struct fapi_drvinfo di;
    unsigned i;
    for (i = 0; !FAPI_FAILED(DosDrvInfo(i, &di)); i++)
        if (di.kind && same(di.name, n))
            return 1;
    return 0;
}

static int exists(const char *n)
{
    unsigned h = DosOpen(n);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static void offer(unsigned j, const char *drv, const char *c)
{
    static char f[] = "C:\\DOS\\SYSTEM\\            ";
    unsigned q;
    for (q = 0; q < nadd && !same(add[q], drv); q++)
        ;
    if (q == nadd) {
        f[0] = p_lst[0];
        scopy(f + 14, drv, 13);
        if (nadd == NADD || drv_loaded(drv) || !exists(f))
            return;
        scopy(add[nadd], drv, 13);
        scopy(cls[nadd++], c, 8);
    }
    ask[j] = (unsigned char)(q + 1);
}

/* HW.LST: "DATEI KLASSE ERKENNUNG vvvv:dddd,Kccss[pp],..." */
static void read_hw(void)
{
    static char b[512], w[24], drv[13], c[8];
    unsigned h, n, i, j, k = 0, nr = 0, hand = 0;
    h = DosOpen(p_hw);
    if (FAPI_FAILED(h))
        return;
    while ((n = DosRead(h, b, sizeof(b))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            if ((unsigned char)b[i] > ' ' && b[i] != ',') {
                if (k < sizeof(w) - 1)
                    w[k++] = b[i];
                continue;
            }
            w[k] = 0;
            if (k) {
                if (nr == 0)
                    scopy(drv, w, sizeof(drv));
                else if (nr == 1)
                    scopy(c, w, sizeof(c));
                else if (nr == 2)
                    hand = same(w, "HAND");
                else if (!hand && drv[0] != ';')
                    for (j = 0; j < np; j++)
                        if (isnew[j] && !ask[j] && hits(&pt[j], w))
                            offer(j, drv, c);
                nr++;
            }
            k = 0;
            if (b[i] == '\n')
                nr = 0;
        }
    DosClose(h);
}

/* Liste neu schreiben, wenn sie sich aendert; all = 0: ohne die Karten,
   nach denen gefragt wurde */
static void save(int all)
{
    static char o[sizeof(lst)], l[20];
    unsigned i, n = 0, h;
    o[0] = 0;
    for (i = 0; i < np; i++) {
        entry(l, &pt[i]);
        if (!all && ask[i])
            continue;
        scopy(o + n, l, sizeof(l));
        n += 18;
    }
    for (i = 0; o[i] && o[i] == lst[i]; i++)
        ;
    if (o[i] == lst[i])
        return;
    h = DosCreate(p_lst);
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, o, n);
    DosClose(h);
}

static void name(const struct fapi_pcidev *p)
{
    static char l[20];
    const char *v = pci_vendor(p->vendor), *d;
    int k;
    d = pci_chip(p->vendor, p->device, &k);
    if (v) {
        puts(v);
        putc(' ');
    }
    if (d)
        puts(d);
    else {
        entry(l, p);
        l[9] = 0;
        puts(l);
    }
}

static const char *kind(const char *c)
{
    return same(c, "NETZ") ? "Netzwerkkarte" : same(c, "USB") ? "USB-Controller" :
           same(c, "GRAFIK") ? "Grafikkarte" : same(c, "PLATTE") ? "Laufwerkscontroller" :
           same(c, "TON") ? "Soundkarte" : "Karte";
}

static int answer(void)                 /* 1 ja, 0 nein, -1 keine       */
{
    unsigned i, c;
    for (i = 0; i < WAITS * 10; i++) {
        while (KbdPeek()) {
            c = (unsigned char)up((char)KbdCharIn());
            if (c == 'J' || c == 'Y') {
                puts("J\r\n");
                return 1;
            }
            if (c == 'N' || c == 27) {
                puts("N\r\n");
                return 0;
            }
        }
        DosSleep(100);
    }
    return -1;
}

void main(void)
{
    static char e[FAPI_PATHLEN], cl[FAPI_ARGLEN], l[20];
    unsigned h, n, i;
    int r, first;

    if (FAPI_FAILED(DosGetEnv("COMSPEC", e, sizeof(e))) || e[1] != ':' || up(e[0]) < 'C')
        return;                         /* nur vom Startlaufwerk Platte */
    p_lst[0] = p_hw[0] = p_set[0] = up(e[0]);
    for (np = 0; np < NPCI && !FAPI_FAILED(DosBusInfo(BUS_PCI, np, &pt[np])); np++)
        ;
    if (!np)
        return;
    h = DosOpen(p_lst);
    first = FAPI_FAILED(h);
    if (!first) {
        n = DosRead(h, lst, sizeof(lst) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            return;
        lst[n] = 0;
        for (i = n = 0; i < np; i++) {
            entry(l, &pt[i]);
            if (!has(l))
                isnew[i] = 1, n++;
        }
        if (n && exists(p_set))
            read_hw();
    }
    if (!nadd) {
        save(1);
        return;
    }
    puts("\r\nNeue Hardware gefunden:\r\n");
    for (i = 0; i < np; i++)
        if (ask[i]) {
            puts("  ");
            name(&pt[i]);
            puts(" (");
            puts(kind(cls[ask[i] - 1]));
            puts("), Treiber ");
            puts(add[ask[i] - 1]);
            puts("\r\n");
        }
    puts("Treiber in die CONFIG.SYS eintragen und laden (J/N)? ");
    r = answer();
    if (r <= 0) {
        save(r == 0);
        if (!r)
            puts("SETUP /HW holt das jederzeit nach.\r\n\r\n");
        else
            puts("\r\nKeine Antwort - die Frage kommt beim n\x84" "chsten Start wieder.\r\n\r\n");
        return;
    }
    scopy(cl, p_set, sizeof(cl));
    scat(cl, " /HW /NEU", sizeof(cl));
    for (i = 0; i < nadd; i++) {
        scat(cl, " ", sizeof(cl));
        scat(cl, add[i], sizeof(cl));
    }
    n = DosExecPgm(cl, EXEC_SYNC) ? 1 : DosQChildRC();
    if (n & ~6) {                       /* 2 Neustart noetig, 4 Laufwerke */
        puts("Die CONFIG.SYS konnte nicht ge\x84ndert werden (SETUP /HW).\r\n\r\n");
        return;
    }
    save(1);
    if (n & 2) {
        puts("Nicht alles lie\xE1 sich im Betrieb laden, die CONFIG.SYS ist aber fertig.\r\n"
             "Jetzt neu starten (J/N)? ");
        if (answer() > 0) {
            puts("Neustart ...\r\n");
            DosShutdown(1);
        }
    }
    puts("\r\n");
    DosExit(n & 4);
}
