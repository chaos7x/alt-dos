/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - Hilfen fuer USB-Treiber (USB-DDI, include/usbddi.h):
 * IDC-Aufrufe zwischen Treibern, ferne Einspruenge (dcrt0 fent0..4),
 * Doppelwoerter im DMA-Speicher. Bindet drvlib.h ein. Ab 386
 * (rd32/wr32, wcc -3).
 */
#ifndef USBLIB_H
#define USBLIB_H
#include "drvlib.h"
#include "../include/usbddi.h"

typedef unsigned (*fent_t)(void __far *);
extern fent_t fent_fn[5];
#pragma aux fent_fn "_fent_fn"
void fent0(void);
void fent1(void);
void fent2(void);
void fent3(void);
void fent4(void);

/* Einsprung n auf f legen -> Offset im Code */
unsigned fent(int n, fent_t f)
{
    static void (* const tab[5])(void) = { fent0, fent1, fent2, fent3, fent4 };
    fent_fn[n] = f;
    return (unsigned)tab[n];
}

unsigned getds(void);
#pragma aux getds = "mov ax,ds" __value [__ax];
unsigned getcs(void);
#pragma aux getcs = "mov ax,cs" __value [__ax];

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX (wie nf_call im Kernel) */
unsigned idc_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux idc_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

/* Struktur im eigenen DS an e uebergeben */
#define IDC(e, s)   idc_call((e)->cs, (e)->ip, (e)->ds, getds(), (unsigned)(s))

/* eigenen Einsprung n (fent) als idc_ent */
void idc_self(struct idc_ent *e, int n, fent_t f)
{
    e->ip = fent(n, f);
    e->cs = getcs();
    e->ds = getds();
}

#ifndef USBD_CORE
/* USBD$ suchen -> 0 gefunden */
unsigned usbd_find(struct idc_ent *e)
{
    static char nm[] = USBD_IDC;
    return devhlp(DH_ATTACHDD, 0, (unsigned)nm, (unsigned)e);
}
#endif

/* Doppelwort im DMA-Speicher am Stueck lesen/schreiben (der Controller
   liest dieselben Felder gleichzeitig) */
unsigned long rd32(volatile void __far *p);
#pragma aux rd32 = "mov eax,es:[bx]" "mov edx,eax" "shr edx,16" \
    __parm [__es __bx] __value [__dx __ax];
void wr32(volatile void __far *p, unsigned lo, unsigned hi);
#pragma aux wr32 = "push ecx" "shl ecx,16" "mov cx,ax" "mov es:[bx],ecx" \
    "pop ecx" __parm [__es __bx] [__ax] [__cx];
#define wl(p, v)    wr32((p), (unsigned)(v), (unsigned)((unsigned long)(v) >> 16))

unsigned inw(unsigned port);
#pragma aux inw = "in ax,dx" __parm [__dx] __value [__ax];
void outw(unsigned port, unsigned v);
#pragma aux outw = "out dx,ax" __parm [__dx] [__ax];

/* Takte warten, ohne zu schlafen (Nachlauf, IF = 1) */
void spin(unsigned n)
{
    unsigned t0 = ticks();
    sti();
    while ((unsigned)(ticks() - t0) < n)
        ;
}

#endif
