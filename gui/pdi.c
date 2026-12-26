/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Druckmodule finden und laden (Druck-DDI 1.1, include/pdi.h,
 * docs/DDI.md "Drucker - Druck-DDI").
 *
 * Sucht beim ersten Gebrauch alle *.PDR in \DOS\SYSTEM des GUI-Laufwerks,
 * laedt sie (nach Namen geordnet) mit DosLoadModule, holt PDIENTRY und
 * fragt mit PDI_INFO die Geraete ab. Die Liste (pdv[]) nimmt print.c fuer
 * die Druckerwahl, CreateDC und die Ausgabe. Module bleiben bis zum Ende
 * der GUI geladen (je wenige KB Code, keine Daten).
 *
 * Eigene Datei im Modell medium: die FAPI-Aufrufe brauchen Puffer in
 * DGROUP (print.c hat keine); den Verzeichniseintrag teilt sie sich mit
 * dem Dateidialog (fd_e in commdlg.c).
 */
#include "gui.h"
#include "pdev.h"
#include "../apps/fapi.h"

#define NPMOD 4                 /* Druckmodule                           */
struct pdev __far pdv[NPDV];
short pdv_n = -1;

extern struct fapi_dirent_s fd_e; /* commdlg.c                           */
static char pnm[32];            /* "C:\DOS\SYSTEM" bzw. mit Dateinamen    */
static struct fapi_procaddr pq;
static WORD pmh;
static const char pbad[] = "Drucken: kein Modul ";
static char __far mnm[NPMOD][13];

static int is_pdr(LPCSTR n)
{
    WORD k = fstrlen(n);
    return k > 4 && k <= 12 && n[k - 4] == '.' && (n[k - 3] & 0xDF) == 'P' &&
           (n[k - 2] & 0xDF) == 'D' && (n[k - 1] & 0xDF) == 'R';
}

/* ein Modul laden und seine Geraete eintragen */
static void pdi_add(LPCSTR file)
{
    static struct pdi_req __far rq;
    static struct pdi_info __far in;
    WORD d, k, b;
    PDIFN fn;
    b = fstrlen(pnm);
    pnm[b] = '\\';
    fstrncpy(pnm + b + 1, file, sizeof(pnm) - b - 1);
    k = DosLoadModule(pnm, &pmh);
    pnm[b] = 0;
    if (NK_FAILED(k)) {
        glogs(pbad, file);
        return;
    }
    fmemset(&pq, 0, sizeof(pq));
    pq.mod = pmh;
    fstrncpy(pq.name, PDI_ENTRY, sizeof(pq.name));
    if (NK_FAILED(DosGetProcAddr(&pq))) {
        glogs(pbad, file);
        DosFreeModule(pmh);
        return;
    }
    fn = (PDIFN)MKFP(pq.sel, pq.off);
    for (d = 0; d < 16 && pdv_n < NPDV; d++) {
        fmemset(&rq, 0, sizeof(rq));
        fmemset(&in, 0, sizeof(in));
        rq.cmd = PDI_INFO;
        rq.size = sizeof(rq);
        rq.dev = d;
        rq.out = (unsigned char __far *)&in;
        rq.outmax = sizeof(in);
        if (fn(&rq) != PDI_OK || (in.version >> 8) != PDI_VER_MAJ || in.size < 14)
            break;
        fstrncpy(pdv[pdv_n].name, in.name, sizeof(pdv[0].name));
        fstrncpy(pdv[pdv_n].tech, in.tech, sizeof(pdv[0].tech));
        pdv[pdv_n].caps = in.caps;
        pdv[pdv_n].dpi = in.dpi ? in.dpi : 300;
        pdv[pdv_n].defdpi = in.defdpi ? in.defdpi : pdv[pdv_n].dpi;
        if (in.res[0]) {                        /* seit Druck-DDI 1.1    */
            for (k = 0; k < 4; k++)
                pdv[pdv_n].res[k] = in.res[k];
        } else {
            pdv[pdv_n].res[0] = 300;
            pdv[pdv_n].res[1] = 150;
            pdv[pdv_n].res[2] = 75;
        }
        pdv[pdv_n].work = in.work;
        pdv[pdv_n].dev = (BYTE)d;
        pdv[pdv_n].fn = fn;
        glogs("Drucken: ", pdv[pdv_n].name);
        pdv_n++;
        if (d + 1 >= in.ndev)
            break;
    }
}

/* einmal je GUI-Lauf: Module suchen -> Zahl der Geraete */
short pdi_scan(void)
{
    WORD i, k, n = 0;
    if (pdv_n >= 0)
        return pdv_n;
    pdv_n = 0;
    pnm[0] = gui_drive();
    fstrncpy(pnm + 1, ":\\DOS\\SYSTEM", sizeof(pnm) - 1);
    for (i = 0; n < NPMOD; i++) {
        if (NK_FAILED(DosFindEntry(&fd_e, i, pnm)))
            break;
        if ((fd_e.attr & 0x10) || !is_pdr(fd_e.name))
            continue;
        for (k = n; k && fstricmp(mnm[k - 1], fd_e.name) > 0; k--)  /* geordnet */
            fstrncpy(mnm[k], mnm[k - 1], 13);
        fstrncpy(mnm[k], fd_e.name, 13);
        n++;
    }
    for (i = 0; i < n; i++)
        pdi_add(mnm[i]);
    if (!pdv_n)
        glogs(pbad, pnm);
    return pdv_n;
}
