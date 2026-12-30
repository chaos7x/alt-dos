/* SPDX-License-Identifier: GPL-2.0-or-later */
/* VB V: Vollbild, dann den Titel der Sitzung setzen; Zeile 1 gehoert dem
   Programm. VB M: drei Zeilen, die mittlere leer; nach einer Taste geht
   der mit der Maus markierte Text nach STDOUT */
#include "fapi.h"
static char b[2048], a[FAPI_ARGLEN];
void main(void)
{
    unsigned n;
    DosGetArgs(a);
    if ((a[0] | 0x20) == 'v') {
        VioSetMode(1);
        VioCls();
        VioWrtStrAtt(0, 0, "Zeile 1 des Programms", 0x1F);
        DosSleep(500);
        VioSetTitle("FALSCH");
        DosSleep(4000);
        VioSetMode(0);
        return;
    }
    VioCls();
    VioWrtStrAtt(0, 0, "EINS", 7);
    VioWrtStrAtt(2, 0, "DREI", 7);
    KbdCharIn();
    n = DosClipGet(0, b, sizeof(b) - 1);
    b[n < sizeof(b) ? n : 0] = 0;
    puts(b);
}
