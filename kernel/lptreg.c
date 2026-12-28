/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Druckeranschluesse von Treibern: LPT1 bis LPT3
 * (Drucker-DDI, include/lptddi.h, docs/DDI.md). KTEXT5; der Parallel-
 * anschluss bleibt in kernel.c (lpt_write), das hierher weiterreicht.
 * Zeitverhalten wie dort: nach 30 s ohne Fortschritt aufgeben (MODE
 * LPTn ,,P: nie), bei Papierende und Fehler gleich.
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "../include/lptddi.h"
#include "ifs.h"
#include "k2.h"
#include "task.h"

void __far kf_yield(void);              /* kernel.c                      */
extern unsigned short bios_ports[7];    /* start.asm: COM1-4, LPT1-3     */

#define NLX 3
static struct {
    unsigned char  drv;                 /* Treiber + 1, 0 = frei         */
    unsigned short ent, unit;
} lx[NLX];

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX (wie in comreg.c) */
unsigned lx_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux lx_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

int __far lptx_ok(unsigned n)           /* n = 0..2: bedient ihn ein Treiber? */
{
    return n < NLX && lx[n].drv;
}

/* DH_LPTREG; d = Treiber des Aufrufers */
unsigned __far lptx_reg(int d, unsigned dsel, unsigned bx, unsigned port)
{
    const struct lpt_reg __far *r = MK_FP(dsel, bx);
    unsigned i;

    if (d < 0)
        return 0xFFFF;
    if (!bx) {
        if (port >= NLX || lx[port].drv != d + 1)
            return 0xFFFF;
        lx[port].drv = 0;
        return 0;
    }
    if ((r->version >> 8) != (LPT_DDI_VER >> 8) || r->size < sizeof(struct lpt_reg) ||
        r->want > NLX)
        return 0xFFFF;
    if (r->want)
        i = r->want - 1;
    else
        for (i = 0; i < NLX && (lx[i].drv || bios_ports[4 + i] || ufs_lpt(i)); i++)
            ;
    if (i == NLX || lx[i].drv)
        return 0xFFFF;
    lx[i].ent = r->io_off;
    lx[i].unit = r->unit;
    lx[i].drv = (unsigned char)(d + 1);
    return i;
}

void __far lptx_drop(int d)             /* Treiber d ist weg              */
{
    unsigned i;
    for (i = 0; i < NLX; i++)
        if (lx[i].drv == d + 1)
            lx[i].drv = 0;
}

/* q liegt auf dem Kernelstapel (SS = DS): je Aufgabe eigen, auch wenn der
   Treiber schlaeft */
static unsigned call(unsigned i, struct lpt_io *q)
{
    unsigned d = lx[i].drv;
    if (!d)
        return LS_GONE;
    q->version = LPT_DDI_VER;
    q->size = sizeof(*q);
    q->unit = lx[i].unit;
    q->count = 0;
    return lx_call(DRVC_SEL(d - 1), lx[i].ent, DRVD_SEL(d - 1), KDATA, (unsigned)q);
}

/* wie lpt_write: -> Bytes, -1 = nicht bereit; forever = MODE ...,P */
int __far lptx_write(unsigned n, unsigned sel, unsigned off, unsigned len, int forever)
{
    struct lpt_io q;
    unsigned done = 0, st;
    unsigned long t0 = get_ticks();

    while (done < len) {
        q.cmd = LM_WRITE;
        q.sel = sel;
        q.off = off + done;
        q.len = len - done;
        st = call(n, &q);
        if (st == LS_OK && q.count) {
            done += q.count;
            t0 = get_ticks();
            continue;
        }
        if (st != LS_OK && st != LS_BUSY && !(st == LS_OFFLINE && forever))
            break;
        if (get_ticks() - t0 > 3000 && !forever)
            break;
        kf_yield();
    }
    return done || !len ? (int)done : -1;
}

/* Handle geschlossen: Gesammeltes hinausgeben. Belegt den Drucker gerade
   ein anderer, erledigt es der Nachlauf des Treibers */
void __far lptx_close(unsigned n)
{
    struct lpt_io q;
    q.cmd = LM_CLOSE;
    q.len = 0;
    call(n, &q);
}

/* Status wie am Parallelanschluss (FAPI_COMCTL) */
unsigned __far lptx_stat(unsigned n)
{
    struct lpt_io q;
    unsigned st;
    q.cmd = LM_STAT;
    q.len = 0;
    q.stat = 0;
    st = call(n, &q);
    return st == LS_OK ? q.stat & 0xFF : st == LS_BUSY ? 0x18 : 0;
}
