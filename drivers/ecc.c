/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ECC.SYS - zaehlt Speicherfehler, die der Chipsatz mit ECC-Speicher
 * findet und berichtigt - AT-DOS 6.8, ab Intel 440BX/GX
 *
 * CONFIG.SYS:  DEVICE=ECC.SYS
 *
 * Der Chipsatz merkt sich nur den ersten Fehler je Art, bis ihn jemand
 * abholt. Der Treiber sieht deshalb jede Sekunde nach (DH_POLL), zaehlt
 * und loescht die Merker. Mehrere Fehler in derselben Sekunde zaehlen
 * daher als einer. Er stellt nichts um: ob ECC an ist, bestimmt das
 * BIOS-Setup; ohne ECC laedt er nicht.
 *
 * Register nach dem Datenblatt Intel 82443BX (290633), Geraet 0:
 *   50h NBXCFG  Bit 8:7 Betriebsart (0 aus, 1 nur erkennen, 2 berichtigen,
 *               3 auch im Speicher berichtigen), Bit 31:24 Bank n ohne ECC
 *   60h-67h DRB Ende der Bank n in 8 MB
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
    return k;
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

/* Nachlauf, jede Sekunde; darf nicht schlafen */
static unsigned poll(void __far *v)
{
    unsigned k;

    (void)v;
    secs++;
    if ((k = fetch()) == 0)
        return 0;
    last = secs;
    if (k & 1)
        e.corr++;
    if (k & 2)
        e.uncorr++;
    if (e.last != 0xFF && e.bank[e.last] != 0xFFFF)
        e.bank[e.last]++;
    if (k & 1)
        note(1);
    if (k & 2)
        note(2);
    return 0;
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
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        devhlp(DH_POLL, 0, 0, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
