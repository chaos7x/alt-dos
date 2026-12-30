/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Speicher ganz zusagen lassen, dann die Segmente verkleinern: der Rest
   muss wieder zu haben sein, und Wiedervergroessertes ist genullt */
#include "fapi.h"
#ifndef FAPI_SEGCTL                     /* intern, nicht im SDK           */
#define FAPI_SEGCTL 0x66
#define SEG_REALLOC 2
#endif
static unsigned s[480];
static void num(unsigned n) { char t[6]; int i = 5; t[5] = 0; do { t[--i] = '0' + n % 10; n /= 10; } while (n); puts(t + i); }
static unsigned fill(unsigned n, unsigned size)
{
    unsigned x;
    while (n < 480 && (x = DosAllocSeg(size)) < 0xFF00 && x) s[n++] = x;
    return n;
}
static unsigned re(unsigned x, unsigned size) { return fapi_call(FAPI_SEGCTL, SEG_REALLOC, x, size); }
void main(void)
{
    unsigned a, b, c, i, bad = 0, alt = 0;
    unsigned char __far *p;
    a = fill(0, 0);
    p = (unsigned char __far *)(((unsigned long)s[0] << 16) + 0x5000);
    for (i = 0; i < 0x1000; i++) p[i] = 0x55;
    b = fill(a, 4096);
    for (i = 0; i < a; i++) if (re(s[i], 4096)) bad++;
    if (!re(s[0], 0)) { for (i = 0; i < 0x1000; i++) if (p[i]) alt++; } else puts("Vergroessern abgelehnt\r\n");
    c = fill(b, 0) - b;
    puts("64-KB-Segmente: "); num(a); puts(", 4 KB: "); num(b - a);
    puts("; verkleinert, Fehler: "); num(bad); puts("; danach wieder 64 KB: "); num(c);
    puts("; alte Bytes: "); num(alt); puts("\r\n");
}
