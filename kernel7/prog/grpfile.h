/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Gruppendateien (.GRP) des Programm-Managers von Windows 3.x */
#ifndef GRPFILE_H
#define GRPFILE_H
#include <stdint.h>

#define GF_ITEMS    64
struct grp_file {
    char name[32];
    int symbol;                         /* war ein Symbol */
    unsigned n;
    struct grp_item {
        char title[40], cmd[128], icon[80], dir[80];
        uint16_t hot;                   /* 100h Umschalt, 200h Strg, 400h Alt + Taste */
        uint8_t idx, small;
    } it[GF_ITEMS];
};
/* t: ganze Datei. Texte kommen in CP437; 0 = keine Gruppendatei */
int grp_read(const uint8_t *t, unsigned size, struct grp_file *g);
#endif
