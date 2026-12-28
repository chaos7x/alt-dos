/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DRVTEST.SYS - prueft Aussagen des Treiberhandbuchs (docs/TREIBER-
 * HANDBUCH.md) in einem laufenden AT-DOS. Kein Teil der Disketten.
 *
 *   DEVLOAD DRVTEST.SYS          Aussagen zu den DevHlp-Aufrufen
 *   DEVLOAD DRVTEST.SYS /F       alles anmelden, dann INIT scheitern lassen
 *   DEVLOAD /U DRVTEST           entladen
 *
 * /F, danach laden, entladen und wieder laden: gibt der Kernel etwas nicht
 * zurueck (IRQ, IDC-Name, COM-Anschluss, Segmente), scheitert die naechste
 * Runde. Das Ergebnis steht auf dem Bildschirm und in DMESG.
 */
#include "../../drivers/drvlib.h"
#include "../../drivers/drvinfo.h"
#include "../../drivers/netlib.h"
#include "../../include/comddi.h"
#include "../../include/lptddi.h"
#include "../../include/fapi_abi.h"

#define IRQNR   5
#define EV      77

static char zeile[80];
static unsigned zahl, fehler;
static unsigned long phys;
static unsigned dma, kseg, com, laeufe;
static struct com_reg creg;
static struct lpt_reg lreg;
static struct idc_ent ent;
static char idc[8] = { 'D', 'R', 'V', 'T', 'E', 'S', 'T', '$' };
static char keiner[8] = { 'G', 'I', 'B', 'T', 'N', 'I', 'C', 'H' };

static void soll(const char *was, unsigned ist, unsigned wert)
{
    char *p;
    zahl++;
    if (ist == wert)
        return;
    fehler++;
    p = scat(zeile, "  FEHLER ");
    p = scat(p, was);
    p = scat(p, ": ");
    p = hex(p, ist, 4);
    p = scat(p, " statt ");
    p = hex(p, wert, 4);
    scat(p, "\n");
    dputs(zeile);
}

static void irq(unsigned n) { n = n; }
static unsigned io(void __far *v) { v = v; return CS_GONE; }
static unsigned ruf(void __far *v)
{
    unsigned __far *p = v;
    return *p + 1;
}
/* Nachlauf: weckt den Wartenden nach dem dritten Durchgang */
static unsigned nach(void __far *v)
{
    v = v;
    if (++laeufe == 3)
        proc_run(EV);
    return 0;
}

static unsigned grenze(unsigned s);     /* letzter Offset im Segment      */
#pragma aux grenze = "lsl ax,ax" __parm [__ax] __value [__ax];

static void anmelden(void)
{
    soll("SETIRQ", set_irq(IRQNR, irq), 0);
    soll("SETIRQ doppelt", set_irq(IRQNR, irq), 1);
    soll("SETIRQ 6", set_irq(6, irq), 1);
    soll("SETIRQ 1", set_irq(1, irq), 1);
    soll("SETIRQ 16", set_irq(16, irq), 1);
    soll("CLAIM", claim(RES_IO, 0x2A0, 8), 0);
    soll("CLAIM noch einmal", claim(RES_IO, 0x2A0, 8), 0);

    soll("IDCREG", devhlp(DH_IDCREG, 0, (unsigned)idc, fent(1, ruf)), 0);
    soll("IDCREG belegt", devhlp(DH_IDCREG, 0, (unsigned)idc, fent(1, ruf)), 1);
    soll("ATTACHDD", devhlp(DH_ATTACHDD, 0, (unsigned)idc, (unsigned)&ent), 0);
    soll("ATTACHDD ds", ent.ds, getds());
    soll("ATTACHDD unbekannt", devhlp(DH_ATTACHDD, 0, (unsigned)keiner, (unsigned)&ent), 1);

    creg.version = COM_DDI_VER;
    creg.size = sizeof(creg);
    creg.io_off = fent(0, io);
    com = devhlp(DH_COMREG, 0, (unsigned)&creg, 0);
    soll("COMREG", com, 4);             /* COM5, wenn sonst keiner da ist */
    lreg.version = LPT_DDI_VER;         /* LPT3: dort ist selten ein Port   */
    lreg.size = sizeof(lreg);
    lreg.io_off = fent(0, io);
    lreg.want = 3;
    soll("LPTREG", devhlp(DH_LPTREG, 0, (unsigned)&lreg, 0), 2);
    soll("LPTREG belegt", devhlp(DH_LPTREG, 0, (unsigned)&lreg, 0), 0xFFFF);
    devhlp(DH_LPTREG, 0, 0, 2);

    dma = devhlp(DH_DMABUF, 0, 6000, (unsigned)&phys);
    soll("DMABUF", dma != 0, 1);
    soll("DMABUF Groesse", grenze(dma), 5999);
    soll("DMABUF unter 16 MB", phys < 0x1000000UL, 1);
    soll("DMABUF 64-KB-Grenze", (unsigned)phys <= 0xFFFFU - 5999, 1);
    kseg = devhlp(DH_KSEG, 0, 0, 0);
    soll("KSEG", kseg != 0, 1);
    soll("KSEG 64 KB", grenze(kseg), 0xFFFF);
    soll("KSEG genullt", *(unsigned __far *)MK_FP(kseg, 0xFFFE), 0);
}

static void pruefen(void)
{
    unsigned t, i;

    soll("VERSION Kernel", devhlp(DH_VERSION, 0, DHV_KERNEL, 0) >= 0x0646, 1);
    soll("VERSION DDI", devhlp(DH_VERSION, 0, DHV_DDI, 0) >= DRV_VERSION, 1);
    soll("VERSION 9", devhlp(DH_VERSION, 0, 9, 0), 0xFFFF);
    soll("unbekannte Nummer", devhlp(999, 0, 0, 0), 0xFFFF);
    soll("PCIFIND", pci_find(0x1234, 0xFFFE, 0), 0xFFFF);
    soll("BIOSDISK 2", devhlp(DH_BIOSDISK, 0, 2, (unsigned)zeile), 1);

    t = ticks();
    delay(5);
    t = ticks() - t;
    soll("DELAY 5", t >= 4 && t <= 8, 1);

    t = ticks();                        /* niemand weckt: Frist           */
    cli();
    soll("PROCBLOCK Frist", proc_block(EV, 5), 1);
    t = ticks() - t;
    soll("PROCBLOCK Dauer", t >= 4 && t <= 8, 1);
    soll("PROCRUN ohne Schlaefer", proc_run(EV), 0);

    laeufe = 0;                         /* der Nachlauf weckt             */
    soll("POLL", devhlp(DH_POLL, 0, fent(2, nach), 1), 0);
    cli();
    i = laeufe < 3 ? proc_block(EV, 200) : 0;
    sti();
    soll("PROCBLOCK geweckt", i, 0);
    soll("POLL lief", laeufe >= 3, 1);
    soll("POLL ab", devhlp(DH_POLL, 0, 0, 0), 0);
    i = laeufe;
    delay(5);
    soll("POLL ab, ruhig", laeufe, i);
    devhlp(DH_POLL, 0, fent(2, nach), 1);       /* bleibt fuer /F und /U  */
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    char *p;

    r->units = 0;
    anmelden();
    if (has_opt(r->args, "/F")) {
        devhlp(DH_POLL, 0, fent(2, nach), 1);
        r->status = DRV_ERR_NODEV;
        p = scat(zeile, "  DRVTEST /F: ");
    } else {
        pruefen();
        r->status = DRV_OK;
        p = scat(zeile, "  DRVTEST: ");
    }
    p = udec(p, zahl);
    p = scat(p, " Pr\x81" "fungen, ");
    p = udec(p, fehler);
    scat(p, " Fehler\n");
    dputs(zeile);
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_DEINIT, "Handbuchtest", 0x2A0, IRQNR,
                     0xFF, 0xFFFF);
        break;
    case DRV_DEINIT:
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
