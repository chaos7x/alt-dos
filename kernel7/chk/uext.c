/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - ext2, ext3 und ext4 pruefen, anlegen und startfaehig machen: die
 * Quelle der 6.x (UEXT.EXE), neu uebersetzt. Siehe uhpfs.c. */
#include "../fapi/fapi32.h"
#include "chk.h"
#define puts chk_out
#include "../../apps/task_uext.c"

int chk_ext(const struct chk *c)
{
    drive = (unsigned)(c->drive - 'A');
    fix = c->fix;
    verbose = c->verbose;
    free_kb = c->free_kb;
    return do_check();
}

int fmt_ext(unsigned d, int art, int quick, const char *label, int ask)
{
    unsigned k;
    drive = d;
    autom = !ask;
    f_ext3 = art;
    for (k = 0; k < 16 && label[k]; k++)
        flabel[k] = label[k];
    return do_format(quick);
}

void ext_bsize(unsigned k) { f_bsh = k; }

int boot_ext(unsigned d, const char *file)
{
    drive = d;
    return do_boot(file);
}
