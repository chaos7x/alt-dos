/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - den passenden Pruefkern nehmen, erkannt wie im Kernel (fs.c) */
#include "chk.h"

int chk_any(const struct chk *c)
{
    static uint8_t b[512];
    if (chk_read(0, 1, b)) {
        chk_out("Bootsektor nicht lesbar.\n");
        return 3;
    }
    if (b[3] == 'N' && b[4] == 'T' && b[5] == 'F' && b[6] == 'S')
        return chk_ntfs(c);
    if ((b[54] == 'F' && b[55] == 'A') || (b[82] == 'F' && b[83] == 'A'))
        return chk_fat(c);
    if (!chk_read(2, 1, b) && b[56] == 0x53 && b[57] == 0xEF)
        return chk_ext(c);
    if (c->sectors > 17 && !chk_read(16, 1, b) &&
        b[0] == 0x49 && b[1] == 0xE8 && b[2] == 0x95 && b[3] == 0xF9)
        return chk_hpfs(c);
    /* NTFS mit zerstoertem Bootsektor: seine Kopie steht am Ende */
    if (c->sectors && !chk_read(c->sectors - 1, 1, b) && b[3] == 'N' && b[4] == 'T' && b[5] == 'F' &&
        b[6] == 'S' && b[510] == 0x55)
        return chk_ntfs(c);
    return chk_fat(c);
}
