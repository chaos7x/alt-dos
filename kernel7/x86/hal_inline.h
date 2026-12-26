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
static inline int hal_irqs_on(uint32_t f) { return (f & 0x200) != 0; }

#endif
