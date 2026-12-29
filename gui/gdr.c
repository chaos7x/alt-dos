/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Ring-3-Teil des Grafiktreibers laden und rufen
 * (*.GDR, include/gdr.h, docs/DDI.md "Zweiteilige Grafiktreiber", 6.9).
 *
 * Nennt der Treiber hinter DISPLAY$ mit DDI_MAP ein Modul, zeichnet dieses
 * statt seiner: dieselben Auftraege, aber als gewoehnlicher Fernaufruf im
 * eigenen Programm statt als Kernelaufruf. Eigene Datei im Modell medium wie
 * pdi.c, weil die FAPI Puffer in DGROUP braucht - hier fbuf (krnl.c).
 */
#include "gui.h"
#include "../include/fapi_abi.h"
#include "../include/gdr.h"
#include "gdr.h"
#include "../apps/fapi.h"

extern char fbuf[264];
BYTE gdr_on;
static WORD gdr_mod;                    /* Codesegment, 0 = nicht geladen */
static GDRFN __far gfn;
static struct gdr_req __far rq;
static struct ddi_map __far gm;
static struct ddi_setup __far gs;
static char __far gname[13];

static short run(BYTE fn, WORD len, void FAR *buf)
{
    rq.fn = fn;
    rq.len = len;
    rq.buf = buf;
    return gfn(&rq);
}

/* den Treiber in Ring 0 fragen -> 0 = er kann es nicht (mehr) */
static int ask(void)
{
    fmemset(fbuf, 0, sizeof(struct ddi_map));
    acc_ring0(DDI_MAP, sizeof(struct ddi_map), fbuf);   /* Fehler: hinten */
    fmemcpy(&gm, fbuf, sizeof(gm));
    return gm.module[0];
}
/* zurueck zum Treiber in Ring 0 */
static void off(void)
{
    gdr_on = 0;
    glogs("DDI: ohne Modul ", gname);
    fmemcpy(fbuf, &gs, sizeof(gs));
    acc_ring0(DDI_SETUP, sizeof(gs), fbuf);
}

/* Register (wieder) einblenden; fbuf ist danach verbraucht */
int gdr_arm(void)
{
    if (!ask()) {
        off();
        return 0;
    }
    return run(DDI_MAP, sizeof(gm), &gm) == GDR_OK;
}

/* Modul in ein eigenes Codesegment lesen. DosLoadModule taete es auch, legt
   aber fuer die erste DLL die Modultabelle des Kernels an (60 KB) - hier
   reichen die 6 KB des Moduls. Es hat genau ein Segment ohne Verschiebungen
   und einen Einsprung (build.sh prueft es) */
#define GM(o) (*(WORD FAR *)MKFP(sel, (o)))
static int load(void)
{
    WORD h, n = 0, r, sel, ne, at, len, ent;
    struct gdr_info FAR *i = (struct gdr_info FAR *)&gm;
    fbuf[0] = gui_drive();
    fstrncpy(fbuf + 1, ":\\DOS\\SYSTEM\\", 20);
    fstrncpy(fbuf + 14, gname, 13);
    h = DosOpen(fbuf);
    if (NK_FAILED(h))
        return 0;
    if ((sel = seg_new(GDR_MAX)) != 0)
        while (n <= GDR_MAX - 256 && !NK_FAILED(r = DosRead(h, fbuf, 256)) && r) {
            fmemcpy(MKFP(sel, n), fbuf, r);
            n += r;
        }
    DosClose(h);
    if (!sel)
        return 0;
    if (n > 512 && n < GDR_MAX && (ne = GM(0x3C)) < n - 256 && GM(ne) == 0x454E &&
        GM(ne + 0x1C) == 1 && GM(ne + 0x22) < 256) {
        at = ne + GM(ne + 0x22);        /* Segmenttabelle                 */
        len = GM(at + 2);
        r = GM(at + 4);
        at = GM(at) << GM(ne + 0x32);
        ent = ne + GM(ne + 4);          /* Eintragstabelle: 1 Eintrag     */
        ent = ent < n - 6 && GM(ent) == 0x0101 ? GM(ent + 3) : 0xFFFF;
        if (!(r & 0x0101) && at < n && len <= n - at && ent < len) {
            fmemcpy(MKFP(sel, 0), MKFP(sel, at), len);
            fapi_call(NK_SEGCTL, SEG_REALLOC, sel, len);
            fapi_call(NK_SEGCTL, SEG_TOCODE, sel, 1);      /* laeuft hier */
            gfn = (GDRFN)MKFP(sel, ent);
            fmemset(&rq, 0, sizeof(rq));
            rq.size = sizeof(rq);
            if (run(DDI_INFO, sizeof(*i), i) == GDR_OK && (i->ver >> 8) == DDI_VER_MAJ &&
                (h = seg_new(i->work)) != 0) {
                fmemset(MKFP(h, 0), 0, i->work);
                rq.work = MKFP(h, 0);
                gdr_mod = sel;
                return 1;
            }
        }
    }
    DosFreeSeg(sel);
    return 0;
}
static void unload(void)
{
    if (gdr_mod) {
        DosFreeSeg((WORD)((DWORD)rq.work >> 16));
        DosFreeSeg(gdr_mod);
    }
    gdr_mod = 0;
}

/* setup: die Worte von DDI_SETUP. Gelingt etwas nicht, zeichnet weiter der
   Treiber in Ring 0 */
void gdr_open(const WORD *setup)
{
    WORD i;
    if (!NK_FAILED(DosGetEnv("GUIRING3", fbuf, 4)) && fbuf[0] == '0')
        return;
    for (i = 0; i < 5; i++)
        ((WORD FAR *)&gs)[i] = setup[i];
    if (!ask()) {
        off();
        return;
    }
    if (gdr_mod && fstricmp(gname, gm.module))
        unload();                       /* anderer Treiber (DEVLOAD)      */
    fstrncpy(gname, gm.module, 13);
    if ((!gdr_mod && !load()) || !ask() || run(DDI_MAP, sizeof(gm), &gm) == GDR_ERR_CMD ||
        run(DDI_SETUP, sizeof(gs), &gs) != GDR_OK) {
        off();
        return;
    }
    gdr_on = 1;
    glogs("DDI: Ring 3 ", gname);
}

int gdr_call(BYTE fn, WORD len, void *buf)
{
    short r;
    if ((fn == DDI_CURSOR || fn == DDI_CURPOS) && gm.curs_ok == 2)
        return acc_ring0(fn, len, buf); /* den Zeiger fuehrt der Treiber  */
    r = run(fn, len, buf);
    if (r == GDR_OK)
        return 0;
    if (r != GDR_NOTREADY)
        return -1;
    gdr_arm();
    return 1;
}
