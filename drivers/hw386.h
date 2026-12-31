/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.9 - 32-Bit-Zugriffe auf Register (Speicher, Ports) fuer PCI-Karten
 *
 * Nur 5.x, vor dem Kartenkern einbinden: hw.h zerlegt solche Zugriffe ohne
 * CPU386 in zwei Worte, das vertragen PCI-Karten nicht. Der Treiber selbst
 * bleibt 286-Code; die 386-Befehle stehen hier als Vorsatz 66h und laufen
 * erst, wenn DH_PCIFIND/DH_PCICLASS ein Geraet gemeldet hat (das tut der
 * Kernel nur ab dem 386). Anders als hm_in32 in hw.h erhalten sie die
 * oberen Haelften der Register: der Kernel von 5.x sichert sie beim
 * Interrupt nicht, und Win16-Programme koennen 386-Code enthalten.
 */
#ifndef HW386_H
#define HW386_H
#include "chip/hw.h"

uint32_t hx_in32(volatile void __far *p);
#pragma aux hx_in32 = 0x66 "push cx" 0x66 "mov cx,es:[bx]" "mov ax,cx" \
    0x66 0xC1 0xE9 0x10 "mov dx,cx" 0x66 "pop cx" \
    __parm [__es __bx] __value [__dx __ax] __modify __exact [__ax __dx];
void hx_out32(volatile void __far *p, uint32_t v);
#pragma aux hx_out32 = 0x66 "push cx" "mov cx,dx" 0x66 0xC1 0xE1 0x10 \
    "mov cx,ax" 0x66 "mov es:[bx],cx" 0x66 "pop cx" \
    __parm [__es __bx] [__dx __ax] __modify __exact [];
#undef hm_rd32
#undef hm_wr32
#define hm_rd32(b, r)       hx_in32((b) + (r))
#define hm_wr32(b, r, v)    hx_out32((b) + (r), (v))

/* dasselbe an Ports (ES137X.SYS) */
uint32_t hx_inl(unsigned p);
#pragma aux hx_inl = 0x66 "push cx" 0x66 "mov cx,ax" 0x66 "in ax,dx" \
    0x66 "xchg cx,ax" "mov ax,cx" 0x66 0xC1 0xE9 0x10 "mov dx,cx" 0x66 "pop cx" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void hx_outl(unsigned p, uint32_t v);
#pragma aux hx_outl = 0x66 "push bx" 0x66 0xC1 0xE3 0x10 "mov bx,ax" \
    0x66 "xchg ax,bx" 0x66 "out dx,ax" 0x66 "xchg ax,bx" 0x66 "pop bx" \
    __parm [__dx] [__bx __ax] __modify __exact [];
#undef hw_rd32
#undef hw_wr32
#define hw_rd32(b, r)       hx_inl((b) + (r))
#define hw_wr32(b, r, v)    hx_outl((b) + (r), (v))

#endif
