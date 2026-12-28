/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - laeuft beim Bauen: fragt die Druckmodule (pdr/) nach ihren Geraeten
 * und schreibt daraus die Liste fuer die Programme (prntab.c) */
#include <stdio.h>
#include <string.h>
#include "../../include/pdi.h"

short pdi_pcl(struct pdi_req *r), pdi_ps(struct pdi_req *r), pdi_dot(struct pdi_req *r);

int main(void)
{
    static short (*const m[])(struct pdi_req *) = { pdi_pcl, pdi_ps, pdi_dot };
    struct pdi_info i;
    unsigned k, d, n = 0;
    puts("/* erzeugt von print/mkprn.c */\n#include \"prn.h\"\nconst struct prn_dev prn_devs[] = {");
    for (k = 0; k < 3; k++)
        for (d = 0, i.ndev = 1; d < i.ndev; d++, n++) {
            struct pdi_req r;
            memset(&r, 0, sizeof r);
            memset(&i, 0, sizeof i);
            r.cmd = PDI_INFO;
            r.size = sizeof r;
            r.dev = (unsigned short)d;
            r.out = (unsigned char *)&i;
            r.outmax = sizeof i;
            if (m[k](&r) != PDI_OK)
                return 1;
            if (!i.res[0]) {
                i.res[0] = 300;
                i.res[1] = 150;
                i.res[2] = 75;
            }
            printf("    { \"%s\", %u, %u, 0x%X, %u, { %u, %u, %u, %u } },\n", i.name, k, d, i.caps,
                   i.defdpi, i.res[0], i.res[1], i.res[2], i.res[3]);
        }
    printf("};\nconst unsigned prn_ndev = %u;\n", n);
    return 0;
}
