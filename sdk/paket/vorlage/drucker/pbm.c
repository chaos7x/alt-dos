/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PBM.PDR - Vorlage fuer ein Druckmodul: schreibt jede Seite als Bild im
 * Format PBM (P4), das fast jeder Bildbetrachter liest
 *
 * Nach \DOS\SYSTEM kopieren; beim naechsten Start der Oberflaeche steht
 * "PBM-Bilddatei" in der Druckerliste. Als Anschluss eine Datei waehlen.
 *
 * Die Oberflaeche rastert die Seite selbst, das Modul setzt nur Zeilen um
 * (pdi.h). Es hat kein Datensegment: keine statischen Variablen, Zustand
 * nur in r->work; DS gehoert dem Aufrufer. Der Linker warnt nicht davor:
 * in PBM.MAP muss DGROUP die Laenge 0 haben.
 */
#include "pdrlib.h"

struct work {
    WORD zeilen;                /* ausgegebene Zeilen der Seite          */
};

PDIENTRY_DECL
{
    struct work __far *w = (struct work __far *)r->work;
    const struct pdi_job __far *j = r->job;
    char t[8];
    WORD i, k;

    if (r->cmd == PDI_INFO)     /* dev = 0, 1, ...: Geraete des Moduls    */
        return r->dev == 0 ? info_put(r, 1, sizeof(struct work), 0, 75,
                                      "PBM-Bilddatei", "PBM") : PDI_ERR_PARM;
    r->outn = 0;
    switch (r->cmd) {
    case PDI_START:             /* Kopf des Auftrags: hier keiner        */
    case PDI_END:
    case PDI_ABORT:
        break;
    case PDI_PAGE:
        w->zeilen = 0;
        pstr(r, "P4\n");
        numtxt(t, j->w);
        pstr(r, t);
        pstr(r, " ");
        numtxt(t, j->h);
        pstr(r, t);
        pstr(r, "\n");
        break;
    case PDI_ROWS:              /* n Zeilen ab y, 1 = Punkt              */
        k = (j->w + 7) / 8;     /* ein Drucker packte hier und liesse    */
        if (r->planes != 1 || r->bpr < k)       /* leere Zeilen weg      */
            return PDI_ERR_PARM;
        for (i = 0; i < r->n; i++)
            put(r, r->row[0] + i * r->bpr, k);
        w->zeilen += r->n;
        break;
    case PDI_ENDPAGE:
        if (w->zeilen != j->h)
            return PDI_ERR_PARM;
        break;
    default:                    /* auch PDI_ESCAPE: kann es nicht        */
        return PDI_ERR_CMD;
    }
    return r->outmax ? PDI_OK : PDI_ERR_SPACE;  /* put() setzt 0: voll   */
}
