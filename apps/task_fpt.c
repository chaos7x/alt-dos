/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FPT.EXE - Prueffolge fuer den x87-Emulator als FAPI-Programm
 * (Protected Mode, LDT-Selektoren): rechnet apps/fpt.asm und gibt den
 * Puffer hex aus, 16 Byte je Zeile - wie FPTV86.COM in der DOS-Box.
 * Ausgabe mit 387 und mit EMU387.SYS vergleichen (docs/OPTIMIERUNG.md D3).
 */
#include "fapi.h"
#include "util.h"

#define NOUT 256
void fpt_run(unsigned char *buf);

static unsigned char buf[NOUT + 128];
static char line[64];

void main(void)
{
    static const char hx[] = "0123456789ABCDEF";
    unsigned i, j, n;

    fpt_run(buf);
    for (i = 0; i < NOUT; i += 16) {
        n = 0;
        for (j = 0; j < 16; j++) {
            line[n++] = hx[buf[i + j] >> 4];
            line[n++] = hx[buf[i + j] & 15];
            line[n++] = j < 15 ? ' ' : '\r';
        }
        line[n++] = '\n';
        line[n] = 0;
        puts(line);
    }
}
