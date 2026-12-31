/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS Druckmodul PCL.PDR (Druck-DDI 1.0, include/pdi.h): HP PCL.
 *
 * Geraet 0 "AT-DOS Laserdrucker": Rasterbild wie HP LaserJet (PCL 4/5,
 * Verdichtung 2 = TIFF PackBits, leere Zeilen als *b#Y).
 * Geraet 1 "AT-DOS Farbdrucker": PCL 5c wie HP Color LaserJet/DeskJet,
 * drei Ebenen Cyan/Magenta/Gelb (*r-3U, *b#V fuer C und M, *b#W fuer
 * Gelb).
 *
 * Bis 17.12.2026 stand das in gui/print.c (page_out, page_outc, job_head);
 * die Ausgabe ist Byte fuer Byte dieselbe.
 */
#include "pdrlib.h"

struct work {
    WORD blank;                 /* leere Zeilen, noch nicht ausgegeben   */
    WORD paper, orient, copies; /* was der Drucker zuletzt bekam         */
    BYTE pk[PDI_BPRMAX + PDI_BPRMAX / 128 + 8];
};

/* ESC + a + Zahl + b (Zahl ohne Vorzeichen) */
static void esc(RQ r, LPCSTR a, WORD v, char b)
{
    char t[16];
    WORD k;
    t[0] = 27;
    p_cpy(t + 1, a, sizeof(t) - 1);
    k = p_len(t);
    numtxt(t + k, v);
    k = p_len(t);
    t[k++] = b;
    put(r, (const BYTE __far *)t, k);
}

static void job_set(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    w->paper = j->paper;
    w->orient = j->orient;
    w->copies = j->copies;
    esc(r, "&l", j->paper == 1 ? 2 : 26, 'A');  /* Papier                */
    esc(r, "&l", j->orient == 2 ? 1 : 0, 'O');
    esc(r, "&l", j->copies, 'X');
    esc(r, "&l", 0, 'E');                       /* oberer Rand 0         */
}

static void page_head(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    if (w->paper != j->paper || w->orient != j->orient || w->copies != j->copies)
        job_set(r, w, j);                       /* ResetDC zwischen den Seiten */
    esc(r, "*t", j->dpi, 'R');
    esc(r, "*r", 0, 'F');                       /* Raster mit der Seite  */
    esc(r, "*p", 0, 'x');
    esc(r, "*p", j->oy * 300U / j->dpi, 'Y');   /* oy <= 50: kein Ueberlauf */
    esc(r, "*r", 1, 'A');                       /* ab Schreibstelle      */
    if (j->color)                               /* drei Ebenen C, M, Y   */
        put(r, (const BYTE __far *)"\x1B*r-3U", 6);
    esc(r, "*b", 2, 'M');                       /* TIFF PackBits         */
}

static void blank_out(RQ r, struct work __far *w)
{
    if (w->blank) {
        esc(r, "*b", w->blank, 'Y');            /* leere Zeilen          */
        w->blank = 0;
    }
}

/* eine Zeile: 1 Ebene schwarz oder 3 Ebenen C, M, Y (1 = Punkt) */
static void row_out(RQ r, struct work __far *w, const BYTE __far *const __far *e,
                    WORD planes, WORD n)
{
    WORD k, pl, last;
    for (k = 0; k < n; k++) {
        for (pl = 0; pl < planes && !e[pl][k]; pl++)
            ;
        if (pl < planes)
            break;
    }
    if (k == n) {
        w->blank++;
        return;
    }
    blank_out(r, w);
    for (pl = 0; pl < planes; pl++) {
        last = n;
        while (last && !e[pl][last - 1])
            last--;
        k = last ? packbits(w->pk, e[pl], last) : 0;
        esc(r, "*b", k, planes == 1 || pl == planes - 1 ? 'W' : 'V');
        put(r, w->pk, k);
    }
}

PDIENTRY_DECL
{
    struct work __far *w = (struct work __far *)r->work;
    const struct pdi_job __far *j = r->job;
    const BYTE __far *e[4];
    WORD i, k;
    if (r->cmd == PDI_INFO)
        return r->dev == 0 ? info_put(r, 2, sizeof(struct work), PDC_COPIES, 300,
                                      "AT-DOS Laserdrucker", "PCL") :
               r->dev == 1 ? info_put(r, 2, sizeof(struct work), PDC_COLOR | PDC_COPIES, 150,
                                      "AT-DOS Farbdrucker", "PCL") :
               PDI_ERR_PARM;
    r->outn = 0;
    switch (r->cmd) {
    case PDI_START:
        w->blank = 0;
        put(r, (const BYTE __far *)"\x1B" "E", 2);      /* Reset         */
        job_set(r, w, j);
        break;
    case PDI_PAGE:
        w->blank = 0;
        page_head(r, w, j);
        break;
    case PDI_ROWS:
        if (r->bpr > PDI_BPRMAX || (r->planes != 1 && r->planes != 3))
            return PDI_ERR_PARM;
        for (k = 0; k < r->planes; k++)
            e[k] = r->row[k];
        for (i = 0; i < r->n; i++) {
            row_out(r, w, e, r->planes, r->bpr);
            for (k = 0; k < r->planes; k++)
                e[k] += r->bpr;
        }
        break;
    case PDI_ENDPAGE:                           /* leere Zeilen am Ende entfallen */
        w->blank = 0;
        esc(r, "*r", 0, 'B');
        put(r, (const BYTE __far *)"\f", 1);
        break;
    case PDI_END:
        put(r, (const BYTE __far *)"\x1B" "E", 2);
        break;
    case PDI_ABORT:
        break;
    case PDI_ESCAPE:
        if (r->esc != 19)                       /* PASSTHROUGH           */
            return PDI_ERR_CMD;
        r->rc = PDIR_RAW;
        break;
    default:
        return PDI_ERR_CMD;
    }
    return r->outmax ? PDI_OK : PDI_ERR_SPACE;
}
