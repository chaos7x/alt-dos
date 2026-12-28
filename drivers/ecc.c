/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ECC.SYS - zaehlt Speicherfehler, die der Chipsatz mit ECC-Speicher
 * findet und berichtigt - AT-DOS 6.8, ab Intel 440BX/GX
 *
 * CONFIG.SYS:  DEVICE=ECC.SYS [/NOHALT]
 *
 * Der Chipsatz merkt sich nur den ersten Fehler je Art, bis ihn jemand
 * abholt. Der Treiber sieht deshalb jede Sekunde nach (DH_POLL), zaehlt
 * und loescht die Merker. Mehrere Fehler in derselben Sekunde zaehlen
 * daher als einer. Ob ECC an ist, bestimmt das BIOS-Setup; ohne ECC
 * laedt er nicht.
 *
 * Fehler, die der Chipsatz nicht berichtigen kann (6.9): das Programm hat
 * dann falsche Daten gelesen. Der Chipsatz meldet sie ueber SERR# sofort
 * als NMI, der Kernel fragt hook() und haelt an, bevor sie auf die Platte
 * gelangen (DH_MEMERR); der Nachlauf ist der Rueckfall. /NOHALT zaehlt nur.
 *
 * Register nach dem Datenblatt Intel 82443BX (290633), Geraet 0:
 *   50h NBXCFG  Bit 8:7 Betriebsart (0 aus, 1 nur erkennen, 2 berichtigen,
 *               3 auch im Speicher berichtigen), Bit 31:24 Bank n ohne ECC
 *   60h-67h DRB Ende der Bank n in 8 MB
 *   90h ERRCMD  Bit 0 SERR# bei einem Bit, Bit 1 bei mehreren
 *   80h EAP     Bit 0 ein Bit, Bit 1 mehrere Bit (1 schreiben loescht),
 *               Bit 31:12 Adresse
 *   91h ERRSTS  Bit 0 ein Bit, 3:1 Bank dazu, Bit 4 mehrere Bit, 7:5 Bank
 *
 * Abfrage: DosDevIOCtl("ECC.SYS", ECC_QUERY), struct fapi_ecc - fuer
 * andere Chipsaetze dieselbe Struktur nehmen.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "usblib.h"                     /* fent()                        */
#include "drvinfo.h"
#include "../include/fapi_abi.h"

#define R_NBXCFG    0x50
#define R_DRB       0x60
#define R_EAP       0x80
#define R_ERRSTS    0x90                /* Doppelwort, ERRSTS ab Byte 1  */

static unsigned loc = 0xFFFF;           /* PCI-Ort der Host-Bruecke      */
static struct fapi_ecc e;
static unsigned long secs, last;        /* Nachlaeufe seit dem Laden     */
static char line[80];
static unsigned char halt;              /* Kernel haelt an               */
static unsigned char bad;               /* Nachlauf fand den Fehler      */
static unsigned char ecmd;              /* ERRCMD, wie das BIOS es liess */

void int2(void);
#pragma aux int2 = "int 2" __modify [];

/* Merker holen und loeschen -> Bit 0 berichtigt, Bit 1 nicht berichtigbar;
   Adresse und Bank in e */
static unsigned fetch(void)
{
    unsigned long eap = pci_rd(loc, R_EAP);
    unsigned st = (unsigned)(pci_rd(loc, R_ERRSTS) >> 8) & 0xFF;
    unsigned a = (unsigned)eap & 3, k;

    if (eap == 0xFFFFFFFFUL)
        return 0;
    k = a | (st & 1) | (st >> 3 & 2);
    if (!k)
        return 0;
    /* die Adresse gehoert zum ersten Fehler, die Bank steht je Art      */
    e.addr = a ? eap & 0xFFFFF000UL : 0xFFFFFFFFUL;
    e.last = 0xFF;
    if (st & 0x10)
        e.last = (unsigned char)(st >> 5);
    else if (st & 1)
        e.last = (unsigned char)(st >> 1 & 7);
    if (a)
        pci_wr(loc, R_EAP, a, 1);
    if (st & 0x11)
        pci_wr(loc, R_ERRSTS + 1, st & 0x11, 1);
    return e.mode == 1 ? 2 : k;         /* nur erkennen: nie berichtigt  */
}

/* ins Protokoll (DMESG): der 1., 2., 4., 8. ... Fehler - eine Bank, die
   dauernd Fehler liefert, soll es nicht fuellen */
static void note(unsigned k)
{
    unsigned long n = k & 2 ? e.uncorr : e.corr;
    char *p;

    if (n & (n - 1))
        return;
    p = scat(line, k & 2 ? "<2>ECC: Speicherfehler, nicht berichtigt" :
                           "<4>ECC: Speicherfehler berichtigt");
    if (e.addr != 0xFFFFFFFFUL) {
        p = scat(p, ", Adresse ");
        p = hex(p, e.addr, 8);
        p = scat(p, "h");
    }
    if (e.last != 0xFF) {
        p = scat(p, ", Bank ");
        p = udec(p, e.last);
    }
    p = scat(p, "\n");
    devhlp(DH_KLOG, 0, (unsigned)line, (unsigned)(p - line));
}

/* eine Bank liefert dauernd Fehler: beim 10., 100., ... warnen          */
static void warn(unsigned b)
{
    unsigned n = e.bank[b];
    char *p;

    if (n != 10 && n != 100 && n != 1000 && n != 10000)
        return;
    p = scat(line, "<3>ECC: Bank ");
    p = udec(p, b);
    p = scat(p, " hat schon ");
    p = udec(p, n);
    p = scat(p, " Fehler, Speicherriegel tauschen\n");
    devhlp(DH_KLOG, 0, (unsigned)line, (unsigned)(p - line));
}

/* Merker holen und zaehlen -> Bit 1: nicht berichtigt */
static unsigned count(void)
{
    unsigned k;

    if ((k = fetch()) == 0)
        return 0;
    last = secs;
    if (k & 1)
        e.corr++;
    if (k & 2)
        e.uncorr++;
    if (e.last != 0xFF && e.bank[e.last] != 0xFFFF) {
        e.bank[e.last]++;
        warn(e.last);
    }
    if (k & 1)
        note(1);
    if (k & 2)
        note(2);
    return k & 2;
}

/* Nachlauf, jede Sekunde; darf nicht schlafen */
static unsigned poll(void __far *v)
{
    (void)v;
    secs++;
    if (count() && halt) {
        bad = 1;
        int2();                         /* -> Kernel -> hook()           */
    }
    return 0;
}

/* NMI (DH_MEMERR): Speicherfehler? -> 1, Text nach v */
static unsigned hook(void __far *v)
{
    char __far *d = v;
    char *p;

    if (!bad && !count())
        return 0;
    p = scat(line, "Speicherfehler (ECC)");
    if (e.addr != 0xFFFFFFFFUL) {
        p = scat(p, ", Adresse ");
        p = hex(p, e.addr, 8);
        p = scat(p, "h");
    }
    if (e.last != 0xFF) {
        p = scat(p, ", Bank ");
        p = udec(p, e.last);
    }
    *p = 0;
    for (p = line; (*d = *p) != 0; p++)
        d++;
    return 1;
}

/* Fehler, die nicht zu berichtigen sind, sofort als NMI melden: Chipsatz ->
   SERR# -> Port 61h. Steht dort schon ein SERR# an, bleibt es beim Nachlauf */
static void arm(void)
{
    if (!halt)                          /* das BIOS schaltet es oft ein  */
        pci_wr(loc, R_ERRSTS, ecmd & ~3, 1);
    if (!halt || (inp(0x61) & 0x80))
        return;
    pci_wr(loc, 0x04, (unsigned)(pci_rd(loc, 0x04) & 0xFFFF) | 0x100, 2);
    pci_wr(loc, R_ERRSTS, ecmd | (e.mode == 1 ? 3 : 2), 1);
    outp(0x61, inp(0x61) & 0x0B);       /* Bit 2 = 0: SERR# durchlassen  */
}

static void query(struct drv_ioc __far *q)
{
    unsigned char __far *d = MK_FP(q->sel, q->off);
    unsigned i;

    if (q->fn != ECC_QUERY) {
        q->status = DRV_ERR_CMD;
        return;
    }
    e.age = secs - last;
    if (q->len > sizeof(e))
        q->len = sizeof(e);             /* aeltere Programme: weniger    */
    for (i = 0; i < q->len; i++)
        d[i] = ((unsigned char *)&e)[i];
    q->status = DRV_OK;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned chip[] = { 0x7190, 0x7192, 0x71A0, 0x71A2 };

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned i, end = 0, b;
    unsigned long cfg;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; i < sizeof(chip) / sizeof(chip[0]); i++)
        if ((loc = pci_find(0x8086, chip[i], 0)) != 0xFFFF)
            break;
    if (loc == 0xFFFF) {
        dputs("  ECC.SYS: kein Chipsatz Intel 440BX/GX\n");
        return;
    }
    cfg = pci_rd(loc, R_NBXCFG);
    for (i = 0; i < 8; i++) {           /* bestueckte Baenke mit ECC     */
        b = (unsigned)(pci_rd(loc, R_DRB + (i & 4)) >> ((i & 3) * 8)) & 0xFF;
        if (b != end && !(cfg >> 24 & (1 << i)))
            e.banks |= (unsigned char)(1 << i);
        end = b;
    }
    e.size = sizeof(e);
    e.mode = (unsigned char)((unsigned)cfg >> 7 & 3);
    if (!e.mode || !e.banks) {
        dputs("  ECC.SYS: Speicher ohne ECC oder ECC im BIOS-Setup aus\n");
        return;
    }
    fetch();                            /* Reste vom Speichertest        */
    e.addr = 0xFFFFFFFFUL;
    e.last = 0xFF;
    if (devhlp(DH_POLL, 0, fent(2, poll), 100)) {
        dputs("  ECC.SYS: kein Platz f\x81r den Nachlauf\n");
        return;
    }
    p = scat(line, "  ECC-Speicher (Intel 440BX/GX): ");
    scat(p, e.mode == 1 ? "Fehler werden nur erkannt\n" : "Fehler werden berichtigt\n");
    dputs(line);
    ecmd = (unsigned char)pci_rd(loc, R_ERRSTS);
    if (!has_opt(r->args, "/NOHALT") && !devhlp(DH_MEMERR, 0, fent(3, hook), 0))
        halt = 1;
    arm();
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI,
                     DRVF_SUSPEND | DRVF_DEINIT | DRVF_IOCTL, "ECC-Speicher",
                     0, 0, 0xFF, loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        query((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* das BIOS hat neu eingerichtet: */
        fetch();                        /* seine Reste zaehlen nicht      */
        arm();
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        pci_wr(loc, R_ERRSTS, ecmd, 1);
        if (halt)
            devhlp(DH_MEMERR, 0, 0, 0);
        devhlp(DH_POLL, 0, 0, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
