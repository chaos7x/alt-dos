/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ssetest.c - sichert der Kernel XMM0-7 und MXCSR je Task? (6.10,
   docs/KERNEL.md "SSE"). Mehrfach zugleich starten, jedes Mal mit anderem
   Wort: SSETEST A1, SSETEST B2. Bauen wie tests/codec/medtest.sh, mit crt0,
   util, lmath. Ohne SSE (fpu < 3) sagt es das nur. */
#include "../../../apps/fapi.h"
#include "../../../apps/util.h"
static char args[FAPI_ARGLEN]; static unsigned long pat[36], got[36];
#pragma aux ld = 0x0F 0x10 0x07 0x0F 0x10 0x4F 0x10 0x0F 0x10 0x57 0x20 0x0F 0x10 0x5F 0x30 0x0F 0x10 0x67 0x40 0x0F 0x10 0x6F 0x50 0x0F 0x10 0x77 0x60 0x0F 0x10 0x7F 0x70 0x0F 0xAE 0x97 0x80 0x00 __parm [__bx];
void ld(void *);
#pragma aux st = 0x0F 0x11 0x07 0x0F 0x11 0x4F 0x10 0x0F 0x11 0x57 0x20 0x0F 0x11 0x5F 0x30 0x0F 0x11 0x67 0x40 0x0F 0x11 0x6F 0x50 0x0F 0x11 0x77 0x60 0x0F 0x11 0x7F 0x70 0x0F 0xAE 0x9F 0x80 0x00 __parm [__bx];
void st(void *);
void main(void)
{
    static struct fapi_sysinfo si;
    unsigned i, n, k, bad = 0; volatile unsigned long z;
    DosGetArgs(args); DosSysInfo(&si);
    puts("fpu "); put_num(si.fpu, 0, 0); 
    if (si.fpu < 3) { puts(" kein SSE\r\n"); DosExit(0); }
    st(got); for (i = k = 0; i < 32; i++) k |= got[i] != 0;
    puts(k ? " NICHT LEER" : " leer"); puts(got[32] == 0x1F80 ? " mx ok\r\n" : " MX FALSCH\r\n");
    for (i = 0; i < 32; i++) pat[i] = ((unsigned long)args[0] << 24) | (i << 8) | args[1];
    pat[32] = 0x1F80UL | ((args[0] & 3UL) << 13);
    ld(pat);
    for (n = 0; n < 400; n++) {
        for (z = 0; z < 20000; z++) ;
        if (n % 50 == 0) DosSleep(20);
        st(got);
        for (i = 0; i < 33; i++) if (got[i] != pat[i]) bad++;
    }
    puts(args); n = bad; puts(" Fehler "); put_num(n, 0, 0); puts("\r\n");
}
