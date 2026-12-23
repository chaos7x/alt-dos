/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LEER.SYS - Geruest eines Geraetetreibers ohne Hardware
 *
 * CONFIG.SYS: DEVICE=LEER.SYS [Argumente], oder DEVLOAD LEER.SYS
 *
 * Ein Treiber laeuft in Ring 0. Der Kernel ruft strategy() mit einer
 * Anforderung (REQ, include drv.h) auf; der Treiber ruft den Kernel ueber
 * devhlp(). Zwei Regeln, an denen fast alles haengt:
 *   - SS ist der Kernelstapel, nicht DS. Adressen lokaler Variablen nie
 *     als nahen Zeiger weitergeben: Puffer static anlegen.
 *   - Der Stapel ist klein (wenige hundert Byte), Rekursion vermeiden.
 * Programme erreichen den Treiber mit DosDevIOCtl (Beispiel leertest.c).
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "leer.h"

static char zeile[80];
static unsigned zaehler;

/* Startcode: der Kernel gibt ITEXT nach dem INIT frei. Hierher gehoert
   nur, was danach nie mehr gerufen wird. */
#pragma code_seg("ITEXT", "ICODE")
static void init(void)
{
    struct drv_req __far *r = REQ;
    char *p;

    /* Hier das Geraet suchen. Immer erst lesen, dann schreiben: an der
       Adresse kann eine fremde Karte sitzen. Nichts gefunden heisst
       r->status = DRV_ERR_NODEV, der Kernel entlaedt den Treiber dann. */
    if (has_opt(r->args, "/FEHLT")) {
        dputs("  LEER.SYS: kein Ger\x84t gefunden\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    p = scat(zeile, "  LEER.SYS geladen, Treiberschnittstelle ");
    p = hex(p, devhlp(DH_VERSION, 0, DHV_DDI, 0), 4);   /* FFFFh vor 6.7 */
    scat(p, "h\n");
    dputs(zeile);
    r->units = 0;                       /* kein Blockgeraet               */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

/* Auftrag eines Programms: Puffer q->sel:q->off mit q->len Byte (vom
   Kernel geprueft), q->len = Laenge des Ergebnisses. Nie warten. */
static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned i;

    switch (q->fn) {
    case LEER_ZAEHLER:                  /* wie oft gerufen                */
        if (q->len < 2)
            break;
        zaehler++;
        u[0] = (unsigned char)zaehler;
        u[1] = (unsigned char)(zaehler >> 8);
        q->len = 2;
        q->status = DRV_OK;
        return;
    case LEER_GROSS:                    /* Text in Grossbuchstaben        */
        for (i = 0; i < q->len; i++)
            if (u[i] >= 'a' && u[i] <= 'z')
                u[i] -= 32;
        q->status = DRV_OK;
        return;
    }
    q->status = DRV_ERR_CMD;            /* unbekannt oder Puffer zu klein */
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:                      /* kommt immer als Erstes         */
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:                      /* Anzeige in DEVLOAD /L          */
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "Vorlage aus dem DDK", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Schlaf: Zustand der Karte merken */
    case DRV_RESUME:                    /* Aufwachen: neu aufsetzen       */
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Geraet anhalten,   */
        r->status = DRV_OK;             /* IRQ und Zeitgeber abmelden     */
        break;
    default:                            /* alles Unbekannte ablehnen: so  */
        r->status = DRV_ERR_CMD;        /* bleibt der Treiber vertraeglich */
    }
}
