/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* Speicherhilfen fuer Dekoderbloecke (kein Laufzeitsystem), Open Watcom */
#ifndef CODLIB_H
#define CODLIB_H
#ifdef __WATCOMC__
typedef unsigned int size_t;
void cod_copy(void *d, const void *s, unsigned n);
#pragma aux cod_copy = \
    "mov edx,ecx" "shr ecx,2" "rep movsd" "mov ecx,edx" "and ecx,3" "rep movsb" \
    __parm [__edi] [__esi] [__ecx] __modify __exact [__ecx __edx __esi __edi];
void cod_down(void *d, const void *s, unsigned n);      /* d hinter s */
#pragma aux cod_down = \
    "lea edi,[edi+ecx-1]" "lea esi,[esi+ecx-1]" "std" "rep movsb" "cld" \
    __parm [__edi] [__esi] [__ecx] __modify __exact [__ecx __esi __edi];
void cod_fill(void *d, int c, unsigned n);
#pragma aux cod_fill = \
    "mov ah,al" "mov dx,ax" "shl eax,16" "mov ax,dx" \
    "mov edx,ecx" "shr ecx,2" "rep stosd" "mov ecx,edx" "and ecx,3" "rep stosb" \
    __parm [__edi] [__eax] [__ecx] __modify __exact [__eax __ecx __edx __edi];
int cod_diff(const void *a, const void *b, unsigned n); /* n > 0 */
#pragma aux cod_diff = "repe cmpsb" "setne al" "movzx eax,al" \
    __parm [__esi] [__edi] [__ecx] __value [__eax] __modify __exact [__eax __ecx __esi __edi];
#define memcmp(a, b, n)  cod_diff((a), (b), (n))
#define memcpy(d, s, n)  cod_copy((d), (s), (n))
#define memset(d, c, n)  cod_fill((d), (c), (n))
#define memmove(d, s, n) ((char *)(d) <= (char *)(s) ? cod_copy((d), (s), (n)) \
                                                     : cod_down((d), (s), (n)))
#else
#include <string.h>
#endif
#endif
