/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - serielle Anschluesse von Treibern: COM5 bis COM9
 * (Seriell-DDI, include/comddi.h, docs/DDI.md). KTEXT5; COM1-4 (16550)
 * bleiben in kernel.c (com_io), das hierher weiterreicht. Zeitverhalten
 * wie dort: Senden gibt nach 30 s ohne Fortschritt auf (MODE ...,P: nie),
 * Lesen wartet bis 5 s auf das erste Zeichen und liefert, was da ist.
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "../include/comddi.h"
#include "ifs.h"
#include "k2.h"
#include "task.h"

void __far kf_yield(void);              /* kernel.c                      */

#define NCX 5
static struct {
    unsigned char  drv;                 /* Treiber + 1, 0 = frei         */
    unsigned char  retry;               /* wie com_retry in kernel.c     */
    unsigned short ent, unit;
} cx[NCX];

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX (wie in net.c) */
unsigned cx_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux cx_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

unsigned div32_16(unsigned hi, unsigned lo, unsigned d);
#pragma aux div32_16 = "div bx" __parm [__dx] [__ax] [__bx] __value [__ax] __modify [__dx];

/* DH_COMREG; d = Treiber des Aufrufers */
unsigned __far comx_reg(int d, unsigned dsel, unsigned bx, unsigned port)
{
    const struct com_reg __far *r = MK_FP(dsel, bx);
    unsigned i;

    if (d < 0)
        return 0xFFFF;
    if (!bx) {
        i = port - 4;
        if (i >= NCX || cx[i].drv != d + 1)
            return 0xFFFF;
        cx[i].drv = 0;
        return 0;
    }
    if ((r->version >> 8) != (COM_DDI_VER >> 8) || r->size < sizeof(struct com_reg))
        return 0xFFFF;
    for (i = 0; i < NCX && cx[i].drv; i++)
        ;
    if (i == NCX)
        return 0xFFFF;
    cx[i].ent = r->io_off;
    cx[i].unit = r->unit;
    cx[i].retry = 0;
    cx[i].drv = (unsigned char)(d + 1);
    return i + 4;
}

void __far comx_drop(int d)             /* Treiber d ist weg              */
{
    unsigned i;
    for (i = 0; i < NCX; i++)
        if (cx[i].drv == d + 1)
            cx[i].drv = 0;
}

int __far comx_ok(unsigned n)           /* n = 4..8: gibt es den Anschluss? */
{
    return n - 4 < NCX && cx[n - 4].drv;
}

/* q liegt auf dem Kernelstapel (SS = DS): je Aufgabe eigen, auch wenn der
   Treiber schlaeft */
static unsigned call(unsigned i, struct com_io *q)
{
    unsigned d = cx[i].drv;
    if (!d)
        return CS_GONE;
    q->version = COM_DDI_VER;
    q->size = sizeof(*q);
    q->unit = cx[i].unit;
    q->count = 0;
    return cx_call(DRVC_SEL(d - 1), cx[i].ent, DRVD_SEL(d - 1), KDATA, (unsigned)q);
}

/* wie com_io: -> Bytes, -1 = nicht bereit */
int __far comx_io(unsigned n, unsigned sel, unsigned off, unsigned len, int write)
{
    struct com_io q;
    unsigned i = n - 4, done = 0, st;
    unsigned long t0 = get_ticks(), lim;

    if (!len)
        return 0;
    for (;;) {
        q.cmd = write ? CM_WRITE : CM_READ;
        q.sel = sel;
        q.off = off + done;
        q.len = len - done;
        st = call(i, &q);
        if (st != CS_OK && st != CS_BUSY)
            return done ? (int)done : write ? -1 : 0;
        if (st == CS_OK && q.count) {
            done += q.count;
            if (!write || done >= len)
                return (int)done;
            t0 = get_ticks();
            continue;
        }
        lim = write ? 3000UL : (cx[i].retry & 2) && st == CS_OK ? 0UL : 500UL;
        if (get_ticks() - t0 >= lim && (!write || !(cx[i].retry & 1)))
            return done ? (int)done : write ? -1 : 0;
        kf_yield();
    }
}

/* FAPI_COMCTL fuer COM5-9 */
unsigned __far comx_ctl(unsigned n, unsigned sel, unsigned off, int set)
{
    struct fapi_comcfg __far *cf = MK_FP(sel, off);
    struct com_io q;
    unsigned i = n - 4, st;
    unsigned long t0 = get_ticks();

    if (!comx_ok(n) || (set == 1 && !cf->divisor))
        return FAPI_ERROR;
    do {
        q.cmd = set == 1 ? CM_SET : CM_STAT;
        q.baud = 0;
        q.lcr = q.lsr = q.msr = 0;
        q.mcr = 3;                      /* DTR, RTS                      */
        if (set == 1) {                      /* 115200 = 1C200h               */
            q.baud = cf->divisor == 1 ? 115200UL
                                      : (unsigned long)div32_16(1, 0xC200U, cf->divisor);
            q.lcr = (unsigned char)(cf->lcr & 0x3F);
        }
        st = call(i, &q);
        if (st == CS_OK && set == COM_LINES) {  /* Baud und Format wie eben gelesen */
            q.cmd = CM_SET;
            q.lcr = (unsigned char)(q.lcr & 0x3F | (cf->lcr & COM_BREAK ? 0x40 : 0));
            q.mcr = (unsigned char)(cf->lcr & 3);
            st = call(i, &q);
        }
        if (st == CS_OK && set) {
            if (set == 1)
                cx[i].retry = cf->retry;
            set = 0;                    /* dann zuruecklesen             */
            st = CS_BUSY;
        } else if (st == CS_BUSY)
            kf_yield();
    } while (st == CS_BUSY && get_ticks() - t0 < 500);
    if (st != CS_OK)
        return st == CS_BAD ? FAPI_ERR_DENIED : FAPI_ERR_NOTREADY;
    /* Teiler gerundet zurueck; ueber 115200 gibt es keinen (0) */
    cf->divisor = q.baud > 115200UL || !q.baud ? 0
                : q.baud > 0xFFFFUL ? 1
                : q.baud < 2 ? 0xFFFF
                : div32_16(1, 0xC200U + ((unsigned)q.baud >> 1), (unsigned)q.baud);
    cf->lcr = q.lcr;
    cf->retry = cx[i].retry;
    cf->lsr = q.lsr;
    cf->msr = q.msr;
    cf->base = 0;                       /* keine Ports                   */
    return 0;
}
