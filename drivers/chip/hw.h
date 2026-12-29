/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Zugriffsnamen fuer gemeinsame Kartenkerne (5.x, 6.x, 7.x).
 * Ein Kartenkern (rtl8139.h ...) benutzt nur das, was hier steht:
 *
 *   uint8_t/16_t/32_t   feste Breiten; "int" ist 16 oder 32 Bit breit
 *   hwreg_t             Basis der Register: Port, 7.x auch Speicher
 *   hw_rd8/16/32, hw_wr8/16/32 (basis, register[, wert])
 *   HWMEM               Zeiger in den DMA-Puffer (16 Bit: fern, ein
 *                       Segment, also hoechstens 64 KB je Karte)
 *   HWPTR               nur dessen "*", fuer Strukturen im Puffer
 *   hw_get16(p)         Wort aus dem DMA-Puffer, das die Karte schreibt
 *   hw_ins8/16, hw_outs8/16 (port, zeiger, anzahl)
 *                       Block ueber einen Datenport (nur Ports)
 *   hw_outs32           ebenso, Doppelworte (286: zwei Worte an denselben
 *                       Port)
 *   HWREGS, hm_rd8/32, hm_wr8/16/32
 *                       Register, die es nur im Speicher gibt (Grafik):
 *                       Zeiger auf das eingeblendete Fenster
 *   hm_outs32(p, s, n)  n Doppelworte dorthin, p laeuft mit (Datenfenster)
 *   hm_copy(z, q, n)    n Byte aus einem oder in ein Speicherfenster der
 *                       Karte, wortweise
 *   hw_mul16(a, b)      16 x 16 = 32 Bit
 *   hw_div16(x, d)      Rest << 16 | Quotient, beides 16 Bit: x >> 16 muss
 *                       kleiner als d sein
 *   HW_ITEXT            16 Bit: setzt die Huelle, wenn der Speicher dessen,
 *                       was nur beim Start laeuft, danach frei wird
 *                       (Segment ITEXT)
 *
 * Regeln fuer Kerne: nie warten, keine Aufrufe an den Kernel, keine Texte,
 * keine Adressen lokaler Variablen weitergeben (16 Bit: SS != DS), keine
 * 32-Bit-Multiplikation/-Division, keine Struct-Zuweisungen, Zustand nur
 * in der Struktur der Karte.
 */
#ifndef HW_H
#define HW_H

#ifdef __WATCOMC__                      /* 5.x und 6.x                    */

#pragma disable_message(202)           /* nicht jeder Kern braucht alles */
typedef unsigned char  uint8_t;
typedef unsigned short uint16_t;
typedef signed short   int16_t;
typedef signed char    int8_t;
typedef long           int32_t;
typedef unsigned long  uint32_t;
typedef unsigned       hwreg_t;
#define HWPTR   __far *
#define HWMEM   uint8_t HWPTR

uint8_t hw_in8(unsigned p);
#pragma aux hw_in8 = "in al,dx" __parm [__dx] __value [__al] __modify __exact [__al];
uint16_t hw_in16(unsigned p);
#pragma aux hw_in16 = "in ax,dx" __parm [__dx] __value [__ax] __modify __exact [__ax];
void hw_out8(unsigned p, uint8_t v);
#pragma aux hw_out8 = "out dx,al" __parm [__dx] [__al] __modify __exact [];
void hw_out16(unsigned p, uint16_t v);
#pragma aux hw_out16 = "out dx,ax" __parm [__dx] [__ax] __modify __exact [];
#ifdef CPU386
uint32_t hw_in32(unsigned p);
#pragma aux hw_in32 = "in eax,dx" "mov edx,eax" "shr edx,16" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void hw_out32(unsigned p, uint32_t v);
#pragma aux hw_out32 = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__bx __ax] __modify __exact [];
#else                                   /* 286: zwei Worte. Nur fuer Karten,
                                           die das vertragen (ISA)        */
uint32_t hw_in32(unsigned p);
#pragma aux hw_in32 = "in ax,dx" "push ax" "inc dx" "inc dx" "in ax,dx" \
    "mov dx,ax" "pop ax" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void hw_out32(unsigned p, uint32_t v);
#pragma aux hw_out32 = "out dx,ax" "inc dx" "inc dx" "mov ax,bx" "out dx,ax" \
    __parm [__dx] [__bx __ax] __modify __exact [__ax __dx];
#endif
/* nur Befehle ab dem 286; der Block liegt in einem Segment */
void hw_ins8(unsigned p, HWMEM d, uint16_t n);
#pragma aux hw_ins8 = "cld" "rep insb" \
    __parm [__dx] [__es __di] [__cx] __modify __exact [__di __cx];
void hw_ins16(unsigned p, HWMEM d, uint16_t n);
#pragma aux hw_ins16 = "cld" "rep insw" \
    __parm [__dx] [__es __di] [__cx] __modify __exact [__di __cx];
void hw_outs8(unsigned p, const HWMEM s, uint16_t n);
#pragma aux hw_outs8 = "push ds" "push es" "pop ds" "cld" "rep outsb" "pop ds" \
    __parm [__dx] [__es __si] [__cx] __modify __exact [__si __cx];
void hw_outs16(unsigned p, const HWMEM s, uint16_t n);
#pragma aux hw_outs16 = "push ds" "push es" "pop ds" "cld" "rep outsw" "pop ds" \
    __parm [__dx] [__es __si] [__cx] __modify __exact [__si __cx];
#ifdef CPU386
void hw_outs32(unsigned p, const HWMEM s, uint16_t n);
#pragma aux hw_outs32 = "push ds" "push es" "pop ds" "cld" 0xF3 0x66 0x6F "pop ds" \
    __parm [__dx] [__es __si] [__cx] __modify __exact [__si __cx];
#else
void hw_outs32(unsigned p, const HWMEM s, uint16_t n);
#pragma aux hw_outs32 = "push ds" "push es" "pop ds" "cld" "shl cx,1" "rep outsw" \
    "pop ds" __parm [__dx] [__es __si] [__cx] __modify __exact [__si __cx];
#endif
#define hw_rd8(b, r)        hw_in8((b) + (r))
#define hw_rd16(b, r)       hw_in16((b) + (r))
#define hw_rd32(b, r)       hw_in32((b) + (r))
#define hw_wr8(b, r, v)     hw_out8((b) + (r), (uint8_t)(v))
#define hw_wr16(b, r, v)    hw_out16((b) + (r), (uint16_t)(v))
#define hw_wr32(b, r, v)    hw_out32((b) + (r), (v))
#define hw_get16(p)         (*(volatile uint16_t __far *)(p))

/* Register im Speicher: ein Segment. 32 Bit in einem Zug, denn viele
   Register starten etwas - daher erst ab dem 386                        */
#define HWREGS  volatile uint8_t __far *
#define hm_rd8(b, r)        (*(volatile uint8_t __far *)((b) + (r)))
#define hm_wr8(b, r, v)     (*(volatile uint8_t __far *)((b) + (r)) = (uint8_t)(v))
#define hm_wr16(b, r, v)    (*(volatile uint16_t __far *)((b) + (r)) = (uint16_t)(v))
#ifdef CPU386
uint32_t hm_in32(volatile void __far *p);
#pragma aux hm_in32 = "mov edx,es:[bx]" "mov ax,dx" "shr edx,16" \
    __parm [__es __bx] __value [__dx __ax] __modify __exact [__ax __dx];
void hm_out32(volatile void __far *p, uint32_t v);
#pragma aux hm_out32 = "push ecx" "mov cx,dx" "shl ecx,16" "mov cx,ax" \
    "mov es:[bx],ecx" "pop ecx" \
    __parm [__es __bx] [__dx __ax] __modify __exact [];
void hm_outs32(volatile void __far *p, const void __far *s, uint16_t n);
#pragma aux hm_outs32 = "push ds" "mov ds,dx" 0xF3 0x66 0xA5 "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify __exact [__si __di __cx];
#define hm_rd32(b, r)       hm_in32((b) + (r))
#define hm_wr32(b, r, v)    hm_out32((b) + (r), (v))
#else
void hm_outs32(volatile void __far *p, const void __far *s, uint16_t n);
#pragma aux hm_outs32 = "push ds" "mov ds,dx" "shl cx,1" "rep movsw" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify __exact [__si __di __cx];
#define hm_rd32(b, r)       (*(volatile uint32_t __far *)((b) + (r)))
#define hm_wr32(b, r, v)    (*(volatile uint32_t __far *)((b) + (r)) = (v))
#endif
void hm_copy(HWMEM d, const HWMEM s, uint16_t n);
#pragma aux hm_copy = "push ds" "mov ds,dx" "cld" "shr cx,1" "rep movsw" \
    "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify __exact [__si __di __cx];
uint32_t hw_mul16(uint16_t a, uint16_t b);
#pragma aux hw_mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] \
    __modify __exact [__ax __dx];
uint32_t hw_div16(uint32_t x, uint16_t d);
#pragma aux hw_div16 = "div bx" __parm [__dx __ax] [__bx] __value [__dx __ax] \
    __modify __exact [__ax __dx];

#else                                   /* 7.x: GCC, 32 Bit flach         */

#include <stdint.h>
/* nicht jede Huelle braucht jede Funktion eines Kerns */
#pragma GCC diagnostic ignored "-Wunused-function"
typedef uintptr_t      hwreg_t;         /* unter 64 KB: Port, sonst Adresse */
#define HWPTR   *
#define HWMEM   uint8_t HWPTR

/* "memory": der Uebersetzer schreibt Puffer vor dem Startbefehl zu Ende  */
#define HW_ACC(n, t, s) \
static inline t hw_rd##n(hwreg_t b, unsigned r) \
{ \
    t v; \
    if (b < 0x10000) \
        __asm__ volatile("in" s " %w1, %0" : "=a"(v) : "Nd"(b + r) : "memory"); \
    else { \
        v = *(volatile t *)(b + r); \
        __asm__ volatile("" : : : "memory"); \
    } \
    return v; \
} \
static inline void hw_wr##n(hwreg_t b, unsigned r, t v) \
{ \
    if (b < 0x10000) \
        __asm__ volatile("out" s " %0, %w1" : : "a"(v), "Nd"(b + r) : "memory"); \
    else { \
        __asm__ volatile("" : : : "memory"); \
        *(volatile t *)(b + r) = v; \
    } \
}
HW_ACC(8, uint8_t, "b")
HW_ACC(16, uint16_t, "w")
HW_ACC(32, uint32_t, "l")
#undef HW_ACC

#define HW_BLK(n, s) \
static inline void hw_ins##n(hwreg_t p, HWMEM d, uint16_t k) \
{ \
    uint32_t c = k; \
    __asm__ volatile("cld; rep ins" s : "+D"(d), "+c"(c) : "d"(p) : "memory"); \
} \
static inline void hw_outs##n(hwreg_t p, const HWMEM d, uint16_t k) \
{ \
    uint32_t c = k; \
    __asm__ volatile("cld; rep outs" s : "+S"(d), "+c"(c) : "d"(p) : "memory"); \
}
HW_BLK(8, "b")
HW_BLK(16, "w")
HW_BLK(32, "l")
#undef HW_BLK

#define HWREGS  volatile uint8_t *
#define hm_rd8(b, r)        (*(volatile uint8_t *)((b) + (r)))
#define hm_rd32(b, r)       (*(volatile uint32_t *)((b) + (r)))
#define hm_wr8(b, r, v)     (*(volatile uint8_t *)((b) + (r)) = (uint8_t)(v))
#define hm_wr16(b, r, v)    (*(volatile uint16_t *)((b) + (r)) = (uint16_t)(v))
#define hm_wr32(b, r, v)    (*(volatile uint32_t *)((b) + (r)) = (v))
#define hw_mul16(a, b)      ((uint32_t)(uint16_t)(a) * (uint16_t)(b))
static inline uint32_t hw_div16(uint32_t x, uint16_t d)
{
    return (x % d) << 16 | x / d;
}
static inline void hm_outs32(volatile void *p, const void *s, uint32_t n)
{
    __asm__ volatile("rep movsl" : "+D"(p), "+S"(s), "+c"(n) : : "memory");
}
static inline void hm_copy(HWMEM d, const HWMEM s, uint16_t n)
{
    uint32_t c = n >> 1;
    __asm__ volatile("cld; rep movsw; movl %3, %%ecx; rep movsb"
                     : "+D"(d), "+S"(s), "+c"(c) : "r"((uint32_t)n & 1) : "memory");
}

typedef uint16_t __attribute__((may_alias, aligned(1))) hw_u16;
#define hw_get16(p)         (*(volatile hw_u16 *)(p))

#endif

/* CRC-32 einer Mehrfachadresse (Bitfolge wie Ethernet), obere 6 Bit: das
   Bit im 64-Bit-Filter vieler Karten */
static uint16_t hw_mcbit(const HWMEM a)
{
    uint32_t c = 0xFFFFFFFFUL;
    uint8_t i, k, b;
    for (i = 0; i < 6; i++)
        for (b = a[i], k = 0; k < 8; k++, b >>= 1)
            c = (c << 1) ^ (((uint8_t)(c >> 31) ^ b) & 1 ? 0x04C11DB7UL : 0);
    return (uint16_t)(c >> 26);
}

/* Filter mar[8] (in der Struktur der Karte) aus len / 6 Adressen ab a */
static void hw_mcfilter(uint8_t *mar, const HWMEM a, uint16_t len)
{
    uint16_t i, b;
    for (i = 0; i < 8; i++)
        mar[i] = 0;
    for (i = 0; i + 6 <= len; i += 6) {
        b = hw_mcbit(a + i);
        mar[b >> 3] |= 1 << (b & 7);
    }
}

#endif
