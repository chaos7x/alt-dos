/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was gui/ttint.c (6.x) aus gui.h braucht, fuer 32 Bit
 *
 * Ein "Segment" ist hier die Nummer eines Speicherblocks in tt_block. */
#ifndef TTINT32_H
#define TTINT32_H
#include <stdint.h>
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
#define FAR
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef unsigned long DWORD;            /* 32 Bit wie long */
extern uint8_t *tt_block[];
#define MKFP(s, o)      ((void *)(tt_block[s] + (WORD)(o)))
#define LOWORD(l)       ((WORD)(l))
#define HIWORD(l)       ((WORD)((DWORD)(l) >> 16))
#define fmemcpy(d, s, n) memcpy((d), (s), (n))
#define fmemset(d, v, n) memset((d), (v), (n))
/* (a * b + c / 2) / c mit 64 Bit dazwischen, sonst 7FFFFFFFh */
static inline DWORD umd(DWORD a, DWORD b, DWORD c)
{
    DWORD lo, hi;
    __asm__("mull %3" : "=a"(lo), "=d"(hi) : "0"(a), "rm"(b) : "cc");
    __asm__("addl %2, %0; adcl $0, %1" : "+r"(lo), "+r"(hi) : "ri"(c >> 1) : "cc");
    if (hi >= c)
        return 0x7FFFFFFFUL;
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "rm"(c) : "cc");
    return lo;
}
#endif
