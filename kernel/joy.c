/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Gameport (FAPI_JOYSTICK und INT 15h/84h der DOS-Box)
 *
 * Bis 21.12.2026 in v86.c (KTEXT3). Der Joystick der FAPI-Programme hat
 * mit der DOS-Box nichts zu tun; seit der Box-Code nur bei Bedarf im
 * Speicher liegt (docs/BOXCODE-BEDARF.md), steht er hier in KTEXT5.
 * Einspruenge __far: joy_fapi (kernel.c), joy_read (v86.c).
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "k2.h"

extern unsigned kpit_div;               /* v86.c: PIT-Teiler (0 = 11932) */
#define KPIT 11932U                     /* Teiler des Kernels (100 Hz)   */

/* Gameport messen: Monoflops anstossen, 201h lesen, bis die vier Achsen-
   bits fallen; Zeit ueber Kanal 0 des PIT (zaehlt abwaerts, Teiler kpit_
   div). Hoechstens 3 ms mit gesperrten Interrupts (3580 PIT-Schritte).
   ax[i] in us, FFFFh = Achse nicht da. -> 201h (Tasten Bit 4-7, 0 =
   gedrueckt) */
static unsigned pit_now0(void)
{
    unsigned c;
    outb(0x43, 0x00);
    c = inb(0x40);
    return c | inb(0x40) << 8;
}

unsigned __far joy_read(unsigned *ax)
{
    unsigned f, b, prev, now, d, tot = 0, done = 0, i;
    unsigned rl = kpit_div ? kpit_div : KPIT;
    f = irq_off();
    outb(0x201, 0xFF);
    prev = pit_now0();
    do {
        b = inb(0x201);
        now = pit_now0();
        d = prev >= now ? prev - now : prev + rl - now;
        prev = now;
        tot += d;
        for (i = 0; i < 4; i++)
            if (!(done & (1 << i)) && !(b & (1 << i))) {
                done |= 1 << i;         /* us = Schritte * 0,838         */
                ax[i] = tot - (tot >> 3) - (tot >> 5) - (tot >> 7);
            }
    } while (done != 15 && tot < 3580);
    irq_restore(f);
    for (i = 0; i < 4; i++)
        if (!(done & (1 << i)))
            ax[i] = 0xFFFF;
    return b;
}

/* FAPI_JOYSTICK (kernel.c) */
unsigned __far joy_fapi(unsigned usel, unsigned off)
{
    struct fapi_joy __far *j = MK_FP(usel, off);
    unsigned ax[4], b, i;
    b = joy_read(ax);
    if (ax[0] == 0xFFFF && ax[1] == 0xFFFF && ax[2] == 0xFFFF &&
        ax[3] == 0xFFFF && (b & 0xF0) == 0xF0)
        return FAPI_ERROR;              /* kein Gameport (alles 1)       */
    j->buttons = ~b >> 4 & 15;
    for (i = 0; i < 4; i++)
        j->axis[i] = ax[i];
    return 0;
}
