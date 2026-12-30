/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fapi.h"
static unsigned char b[1024];
static struct fapi_fhinfo fh;
static void eins(const char *n, const char *o)
{
    unsigned h, k, g;
    h = DosOpen(n);
    if (h >= 0xFF00) { puts("open\n"); return; }
    g = DosCreate(o);
    for (k = 0; k < 6; k++) {
        if (k == 1) { fh.mask = 2; fh.date = 0x5A21; fh.time = 0x6000;
            puts(fapi_call(FAPI_FHINFO, h, (unsigned)&fh, 1) ? "nein\n" : "gesetzt\n"); }
        DosWrite(g, b, DosRead(h, b, 1024));
    }
    DosClose(g); DosClose(h);
}
void main(void) { eins("H:\\NUM.BIN", "C:\\O\\R1.BIN"); eins("I:\\NUM.BIN", "C:\\O\\R2.BIN"); }
