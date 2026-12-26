/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - kleinstes Programm mit FAPI32 */
#include "fapi32.h"

void main(void)
{
    char args[FAPI_ARGLEN];
    DosGetArgs(args);
    puts("Hallo aus Ring 3. Argumente: ");
    puts(*args ? args : "keine");
    puts("\n");
}
