/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - die HAL-Aufrufe, die aus einem oder zwei Befehlen bestehen */
#ifndef HAL_INLINE_H
#define HAL_INLINE_H

#include <stdint.h>

static inline uint32_t hal_irq_save(void)
{
    uint32_t f;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) : : "memory");
    return f;
}
static inline void hal_irq_restore(uint32_t f)
{
    __asm__ volatile("pushl %0; popfl" : : "r"(f) : "memory", "cc");
}
static inline void hal_irq_enable(void)
{
    __asm__ volatile("sti" : : : "memory");
}
/* n Worte (32 Bit, n > 0) mit Uebertrag aufaddieren, *p dahinter stellen */
static inline uint32_t hal_sum(const uint8_t **p, uint32_t n, uint32_t s)
{
    uint32_t k = n >> 3;
    const uint8_t *b = *p;
    if (k)
        __asm__("clc\n1:\tadcl (%0), %2\n\tadcl 4(%0), %2\n\tadcl 8(%0), %2\n\t"
                "adcl 12(%0), %2\n\tadcl 16(%0), %2\n\tadcl 20(%0), %2\n\t"
                "adcl 24(%0), %2\n\tadcl 28(%0), %2\n\tleal 32(%0), %0\n\t"
                "decl %1\n\tjnz 1b\n\tadcl $0, %2"
                : "+r"(b), "+r"(k), "+r"(s) : : "memory", "cc");
    n &= 7;
    if (n)
        __asm__("clc\n1:\tadcl (%0), %2\n\tleal 4(%0), %0\n\tdecl %1\n\t"
                "jnz 1b\n\tadcl $0, %2"
                : "+r"(b), "+r"(n), "+r"(s) : : "memory", "cc");
    *p = b;
    return s;
}
static inline int hal_irqs_on(uint32_t f) { return (f & 0x200) != 0; }

#endif
