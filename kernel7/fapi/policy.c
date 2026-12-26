/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Richtlinien (apps/polcli.h): ohne Registry-Dienst gilt immer
 * die Vorgabe. */
#include "../../apps/polcli.h"

unsigned long pol_dword(const char *path, const char *name, unsigned long def)
{
    (void)path, (void)name;
    return def;
}
