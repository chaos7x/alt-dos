/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* muldiv.h - a * b / c mit 64 Bit dazwischen, zu gross oder c = 0:
   FFFFFFFFh. Im 16-Bit-Code nur ab dem 386. */
#ifndef MULDIV_H
#define MULDIV_H
#if defined(__386__) && defined(__WATCOMC__)
unsigned muldiv(unsigned a, unsigned b, unsigned c);
#pragma aux muldiv = \
    "mul edx" "cmp edx,ecx" \
    0x72 0x05                   /* jb  +5                        */ \
    0x83 0xC8 0xFF              /* or  eax,-1                    */ \
    0xEB 0x02                   /* jmp +2                        */ \
    0xF7 0xF1                   /* div ecx                       */ \
    __parm [__eax] [__edx] [__ecx] __value [__eax] __modify __exact [__eax __edx];
#elif defined(__GNUC__) || defined(__386__)
static unsigned muldiv(unsigned a, unsigned b, unsigned c)
{
    unsigned long long v = (unsigned long long)a * b;
    return !c || v >> 32 >= c ? 0xFFFFFFFFu : (unsigned)(v / c);
}
#else
unsigned long muldiv(unsigned long a, unsigned long b, unsigned long c);
#pragma aux muldiv = \
    0x66 0xC1 0xE2 0x10         /* shl edx,16                    */ \
    0x8B 0xD0                   /* mov dx,ax                     */ \
    0x66 0xC1 0xE1 0x10         /* shl ecx,16                    */ \
    0x8B 0xCB                   /* mov cx,bx                     */ \
    0x66 0x8B 0xC2              /* mov eax,edx                   */ \
    0x66 0xF7 0xE1              /* mul ecx                       */ \
    0x66 0xC1 0xE7 0x10         /* shl edi,16                    */ \
    0x8B 0xFE                   /* mov di,si                     */ \
    0x66 0x3B 0xD7              /* cmp edx,edi                   */ \
    0x72 0x06                   /* jb  +6                        */ \
    0x66 0x83 0xC8 0xFF         /* or  eax,-1                    */ \
    0xEB 0x03                   /* jmp +3                        */ \
    0x66 0xF7 0xF7              /* div edi                       */ \
    0x66 0x8B 0xD0              /* mov edx,eax                   */ \
    0x66 0xC1 0xEA 0x10         /* shr edx,16                    */ \
    __parm [__dx __ax] [__cx __bx] [__di __si] __value [__dx __ax] \
    __modify [__bx __cx __si __di];
#endif
#endif
