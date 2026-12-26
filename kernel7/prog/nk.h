/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Kernelaufrufe aus C. Einsprung eines Programms:
 *   void _start(const char *args);    endet mit nk_exit */
#ifndef NK_H
#define NK_H

#include <stdint.h>
#include "nkapi.h"

static inline int32_t nk5(uint32_t nr, uint32_t a, uint32_t b, uint32_t c,
                          uint32_t d, uint32_t e)
{
    int32_t r;
    __asm__ volatile("int $0xC0" : "=a"(r)
                     : "a"(nr), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e)
                     : "memory", "cc");
    return r;
}
#define NK_U(x) ((uint32_t)(x))
#define nk0(n)          nk5(n, 0, 0, 0, 0, 0)
#define nk1(n, a)       nk5(n, NK_U(a), 0, 0, 0, 0)
#define nk2(n, a, b)    nk5(n, NK_U(a), NK_U(b), 0, 0, 0)
#define nk3(n, a, b, c) nk5(n, NK_U(a), NK_U(b), NK_U(c), 0, 0)
#define nk4(n, a, b, c, d) nk5(n, NK_U(a), NK_U(b), NK_U(c), NK_U(d), 0)

static inline void __attribute__((noreturn)) nk_exit(int32_t rc)
{
    for (;;)
        nk1(NK_EXIT, rc);
}
static inline int32_t nk_wait1(int32_t h, uint32_t ms)
{
    return nk4(NK_WAIT, &h, 1, NKW_ANY, ms);
}
/* Ausgabe an der Reihe nach: Bildschirm oder Datei */
static inline int32_t nk_write(int32_t h, const void *p, uint32_t n)
{
    return nk5(NK_WRITE, NK_U(h), NK_U(p), n, NK_POS, NK_POS);
}
static inline void nk_sleep(uint32_t ms) { nk4(NK_WAIT, 0, 0, 0, ms); }

#endif
