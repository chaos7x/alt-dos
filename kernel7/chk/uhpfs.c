/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - HPFS pruefen und anlegen: die Quelle der 6.x (UHPFS.EXE),
 * neu uebersetzt. Sie ruft FAPI-Funktionen; in AUTOCHK und auf dem Baurechner
 * liefert mini.c die paar, die sie braucht. */
#include "../fapi/fapi32.h"
#include "chk.h"
#define puts chk_out
#include "../../apps/task_uhpfs.c"

int chk_hpfs(const struct chk *c)
{
    drive = (unsigned)(c->drive - 'A');
    fix = c->fix;
    verbose = c->verbose;
    return do_check();
}

int fmt_hpfs(unsigned d, int quick, const char *label, int ask)
{
    unsigned k;
    drive = d;
    autom = !ask;
    for (k = 0; k < 11 && label[k]; k++)
        flabel[k] = up(label[k]);
    return do_format(quick);
}
