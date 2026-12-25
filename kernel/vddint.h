/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Tabelle der Box-Module, gemeinsam fuer vdd.c und vddbox.c */
#ifndef VDDINT_H
#define VDDINT_H

extern struct vdd_reg vt[NVDD];         /* Kopie der Anmeldung           */
extern unsigned char vt_drv[NVDD];      /* Treiber + 1, 0 = frei         */
extern unsigned char vd_any;            /* ein Modul will "alle Ports"   */
extern unsigned char cb_mod[NBOX];      /* Modul + 1 mit Rueckruf        */
#define CS(i)   DRVC_SEL(vt_drv[i] - 1)
#define DS(i)   DRVD_SEL(vt_drv[i] - 1)

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX (wie net.c) */
unsigned vd_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux vd_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

#endif
