/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ssemem.c - memcpy/memset der Bildmodule: kurze Stuecke mit REP MOVS kosten den
 * Anlauf jedesmal, darum mit SSE2 je 16 Byte, sobald das System XMM sichert
 * (mem_sse, setzt vidblk.c). Steht im Linklauf vor avlibc.c (-z muldefs).
 */
#include <stddef.h>
int mem_sse;
typedef unsigned __attribute__((may_alias, aligned(1))) u32;
#define B(p, o) ((unsigned char *)(p))[o]
#define W(p, o) *(u32 *)((char *)(p) + (o))

void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    size_t k;
    if (n < 16) {                       /* von beiden Enden, ueberlappend    */
        if (n >= 8) {
            unsigned a = W(s, 0), b = W(s, 4), c = W(s, n - 8), e = W(s, n - 4);
            W(d, 0) = a, W(d, 4) = b, W(d, n - 8) = c, W(d, n - 4) = e;
        } else if (n >= 4) {
            unsigned a = W(s, 0), b = W(s, n - 4);
            W(d, 0) = a, W(d, n - 4) = b;
        } else if (n) {
            unsigned a = B(s, 0), b = B(s, n >> 1), c = B(s, n - 1);
            B(d, 0) = a, B(d, n >> 1) = b, B(d, n - 1) = c;
        }
        return r;
    }
    if (mem_sse && n < 0x10000) {
        k = (n - 1) & ~15u;             /* der Rest (1-16) vom Ende her      */
        __asm__ volatile("movdqu -16(%1,%3),%%xmm1\n"
                         "lea (%0,%3),%3\n"
                         "add %2,%0; add %2,%1; neg %2; jz 2f\n"
                         "1: movdqu (%1,%2),%%xmm0; movdqu %%xmm0,(%0,%2); add $16,%2; jnz 1b\n"
                         "2: movdqu %%xmm1,-16(%3)"
                         : "+r"(d), "+r"(s), "+r"(k), "+r"(n) : : "memory", "cc");
        return r;
    }
    k = n >> 2;
    n &= 3;
    __asm__ volatile("rep movsl; mov %3,%%ecx; rep movsb"
                     : "+D"(d), "+S"(s), "+c"(k) : "r"(n) : "memory");
    return r;
}
void *memset(void *d, int c, size_t n)
{
    void *r = d;
    unsigned v = (c & 255) * 0x01010101u;
    size_t k;
    if (n < 16) {
        if (n >= 8)
            W(d, 0) = W(d, 4) = W(d, n - 8) = W(d, n - 4) = v;
        else if (n >= 4)
            W(d, 0) = W(d, n - 4) = v;
        else if (n)
            B(d, 0) = B(d, n >> 1) = B(d, n - 1) = (unsigned char)c;
        return r;
    }
    if (mem_sse && n < 0x10000) {
        k = (n - 1) & ~15u;
        __asm__ volatile("movd %3,%%xmm0; pshufd $0,%%xmm0,%%xmm0\n"
                         "movdqu %%xmm0,-16(%0,%2)\n"
                         "add %1,%0; neg %1; jz 2f\n"
                         "1: movdqu %%xmm0,(%0,%1); add $16,%1; jnz 1b\n2:"
                         : "+r"(d), "+r"(k) : "r"(n), "r"(v) : "memory", "cc");
        return r;
    }
    k = n >> 2;
    n &= 3;
    __asm__ volatile("rep stosl; mov %3,%%ecx; rep stosb"
                     : "+D"(d), "+c"(k) : "a"(v), "r"(n) : "memory");
    return r;
}
