/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.8 - Datensegmente von Programmen im RAM: wo, wie gross, und
 * darf der Kernel sie verschieben? Fuer seg_out (kernel.c) und das
 * Zusammenschieben (segmove.c), daher als kleine statische Funktionen.
 */
#ifndef SEGMOVE_H
#define SEGMOVE_H
#include "task.h"

extern int klock, seg_cur, current, rb_task;
extern unsigned char mem_noswap;        /* MEMMAN=NOSWAP                 */

int __far seg_compact(unsigned n);      /* n Einheiten am Stueck schaffen */
int __far seg_slide(unsigned n);        /* ... letzter Ausweg             */

/* von n LDT-Eintraegen ab d die Zahl der ersten, die kein Datensegment im
   RAM sind (n: keins mehr). Die meisten der bis zu 8192 sind leer */
static unsigned ldt_skip(const struct desc __far *d, unsigned n);
#pragma aux ldt_skip = "mov dx,cx" "jcxz l2" "l1: mov al,es:[di+5]" "and al,98h" \
    "cmp al,90h" "je l2" "add di,8" "loop l1" "l2: sub dx,cx" \
    __parm [__es __di] [__cx] __value [__dx] __modify [__al __cx __di];

static unsigned seg_start(const struct desc __far *d)
{
    return (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
}

static int seg_movable(int t, unsigned i)
{
    const struct desc __far *d = LDT(t, i);
    if (task[t].state == T_FREE || t == rb_task || !(d->access & 0x80) || (d->access & 0x18) != 0x10 ||
        (d->rsv & (D_ALIAS | D_PIN)) || (!task[t].img_unit && i == 1))
        return 0;
    if (i == 1 && !task[t].code_unit && !task[t].code_gone && (LDT(t, 0)->access & 0x80))
        return 0;                       /* Version 1: Code im selben Block */
    if (t == current)
        return seg_cur;
    return klock != t;
}
#endif
