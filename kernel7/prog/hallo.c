/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - das erste Programm in Ring 3 */
#include "nk.h"

static void out(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    nk3(NK_WRITE, 1, s, n);
}

void _start(const char *args)
{
    uint16_t cs;
    char ring[2] = { 0, 0 };

    __asm__ volatile("movw %%cs, %0" : "=r"(cs));
    ring[0] = (char)('0' + (cs & 3));
    out("Hallo aus Ring ");
    out(ring);
    out(", ich bin ein eigener Prozess. Argumente: ");
    out(args);
    out("\n");
    nk_exit(0);
}
