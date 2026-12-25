/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SHARE.EXE - nur fuer die Kompatibilitaet (aus main 6.6). Die Oberflaeche
 * meldet SHARE selbst als geladen (INT 2Fh AX=1000h). Die Datei gibt es,
 * weil Setup-Programme der Zeit (Access 2.0, Office 4.3, Excel 5, Word 6)
 * im Standardmodus SHARE.EXE suchen und in die AUTOEXEC.BAT eintragen
 * wollen - ohne die Datei brechen sie ab. Schalter /F: und /L: wie bei
 * MS-DOS werden angenommen und uebergangen.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];

void main(void)
{
    char *a, w[24];

    DosGetArgs(args);
    for (a = skip(args); *a; a = skip(a)) {
        a = word(a, w, sizeof(w));
        if (w[0] == '/' && w[1] == '?') {
            puts("SHARE ist in AT-DOS eingebaut: kein eigenes Programm n\x94tig.\r\n"
                 "Diese Datei gibt es nur f\x81r Programme, die SHARE.EXE suchen.\r\n\r\n"
                 "SHARE [/F:Platz] [/L:Sperren]   (Schalter werden \x81" "bergangen)\r\n");
            return;
        }
    }
    puts("SHARE ist in AT-DOS eingebaut.\r\n");
}
