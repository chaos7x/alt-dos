/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Portzugriffe, fuer die HAL und fuer Treiber (drivers/) */
#ifndef HAL_IO_H
#define HAL_IO_H

#include <stdint.h>

static inline void outb(uint16_t port, uint8_t v)
{
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}
static inline uint8_t inb(uint16_t port)
{
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void outw(uint16_t port, uint16_t v)
{
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port));
}
static inline uint16_t inw(uint16_t port)
{
    uint16_t v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void outl(uint16_t port, uint32_t v)
{
    __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(port));
}
static inline uint32_t inl(uint16_t port)
{
    uint32_t v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void insw(uint16_t port, void *d, uint32_t words)
{
    __asm__ volatile("rep insw" : "+D"(d), "+c"(words) : "d"(port)
                     : "memory", "cc");
}
static inline void outsw(uint16_t port, const void *s, uint32_t words)
{
    __asm__ volatile("rep outsw" : "+S"(s), "+c"(words) : "d"(port)
                     : "memory", "cc");
}

#endif
