/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * HALLO - das kleinste Programm: Text, Argumente, Version, Rueckgabewert
 *
 * Es gibt keine C-Laufzeitbibliothek: kein printf, kein malloc. Alles
 * kommt ueber die FAPI (fapi.h), ein paar Hilfen stehen in util.h.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];          /* grosse Puffer immer static: der
                                           Stapel hat nur 2 KB            */

void main(void)
{
    unsigned v = DosGetVersion();       /* Haupt << 8 | Neben * 10        */

    puts("Hallo von AT-DOS ");
    put_num(v >> 8, 0, 0);
    putc('.');
    put_num((v & 0xFF) / 10, 0, 0);
    puts("!\r\n");

    DosGetArgs(args);                   /* alles hinter dem Programmnamen */
    if (*skip(args)) {
        puts("Argumente: ");
        puts(skip(args));
        puts("\r\n");
    }
    DosExit(0);                         /* 0 kann auch entfallen: ERRORLEVEL */
}
