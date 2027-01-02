/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - statt x86/hal_inline.h, wenn Teile des Kernels auf dem Baurechner
 * laufen (ntfshost.c): dort gibt es weder CLI noch Interrupts */
#ifndef HAL_INLINE_H
#define HAL_INLINE_H
#include <stdint.h>
static inline uint32_t hal_irq_save(void) { return 0; }
static inline void hal_irq_restore(uint32_t f) { (void)f; }
static inline uint32_t hal_sum(const uint8_t **p, uint32_t n, uint32_t s)
{
    for (; n; n--, *p += 4) {
        uint32_t v = *(const uint32_t *)*p;
        s += v;
        s += s < v;
    }
    return s;
}
#endif
