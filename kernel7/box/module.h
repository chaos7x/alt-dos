/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Rahmen fuer die Box-Module der 6.x (drivers/vems.c,
 * vmouse.c ...). Sie werden unveraendert mituebersetzt; was sie dort von
 * drvlib.h, netlib.h und dem Kernel bekommen, kommt hier aus box/vdd.c.
 * MOD_INIT = Name ihres strategy(). */
#ifndef BOX_MODULE_H
#define BOX_MODULE_H
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#define VDD_FLAT
#define DRVLIB_H
#define NETLIB_H
#define __far
#define MK_FP(s, o)     ((void *)((s) + (o)))
#include "../../include/drv.h"
#include "../../include/vdd.h"

unsigned box_devhlp(unsigned fn, unsigned bx);
unsigned long box_ticks(void);
#define devhlp(fn, dx, bx, cx)  box_devhlp(fn, bx)
#define ticks()                 ((unsigned)box_ticks())
#define strategy                MOD_INIT

static struct drv_req mod_req;          /* cmd 0 = DRV_INIT */
#define REQ             (&mod_req)
static void *devhlp_ptr __attribute__((unused));
static void dputs(const char *s) { (void)s; }

typedef unsigned (*fent_t)(void *);
static unsigned fent(int n, fent_t f) { (void)n; return (unsigned)f; }
static void scat(char *d, const char *s)
{
    while ((*d++ = *s++))
        ;
}
#endif
