/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ZAEHLER.SYS - Vorlage fuer ein Modul der DOS-Box (wie die VDDs von OS/2)
 *
 * CONFIG.SYS: DEVICE=ZAEHLER.SYS, oder DEVLOAD ZAEHLER.SYS
 *
 * Stellt DOS-Programmen ein gedachtes Geraet auf Port 2E8h hin: jedes IN
 * liefert den naechsten Stand, OUT setzt ihn. In der Box pruefen, z. B.
 * mit DEBUG: "o 2e8 41", "i 2e8" -> 41, "i 2e8" -> 42. Das Geraet gibt es
 * je Box einmal, die Boxen sehen einander nicht.
 */
#include "drvlib.h"
#include "netlib.h"                     /* fent(): ferne Einspruenge      */
#include "drvinfo.h"
#include "vdd.h"

#define PORT 0x2E8

static struct vdd_reg reg;
static unsigned char stand[VDD_NTASK];  /* Zustand immer je Box           */

/* Portzugriff, den der Kernel nicht selbst behandelt. Mit VDDF_ANYPORT
   kommen alle hierher: Fremdes sofort mit VDD_NOTMINE ablehnen. */
static unsigned port(void __far *a)
{
    struct vdd_call __far *c = a;
    if (c->port != PORT || c->task >= VDD_NTASK)
        return VDD_NOTMINE;
    if (c->fn == VDD_IN)
        c->val = stand[c->task]++;
    else if (c->fn == VDD_OUT)
        stand[c->task] = (unsigned char)c->val;
    else
        return VDD_NOTMINE;
    return 0;
}

static unsigned ereignis(void __far *a)
{
    struct vdd_call __far *c = a;
    if (c->fn == VDD_EV_CREATE && c->task < VDD_NTASK)
        stand[c->task] = 0;             /* neue Box                       */
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")      /* nur beim INIT                  */
static void init(void)
{
    struct drv_req __far *r = REQ;

    reg.version = VDD_VERSION;
    reg.size = sizeof(reg);
    scat(reg.name, "ZAEHLER");          /* hoechstens 8 Zeichen           */
    reg.flags = VDDF_ANYPORT;
    reg.io_off = fent(0, port);
    reg.ev_off = fent(1, ereignis);
    r->units = 0;
    if (devhlp(DH_VDDREG, 0, (unsigned)&reg, 0)) {
        dputs("  ZAEHLER.SYS: Anmeldung gescheitert (zu viele Module)\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    dputs("  Z\x84hler auf Port 2E8h der DOS-Boxen\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_SUSPEND | DRVF_DEINIT,
                     "Z\x84hler der DOS-Box", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_SUSPEND:
    case DRV_RESUME:
    case DRV_DEINIT:                    /* der Kernel meldet das Modul ab */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
