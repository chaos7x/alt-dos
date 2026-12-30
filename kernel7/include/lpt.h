/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Druckeranschluesse: wer hinter LPT1 bis LPT3 steckt
 *
 * Ein Name, drei Arten: der Parallelanschluss (drivers/parport.c, dort auch die
 * Tabelle), ein Drucker an USB (drivers/usbprn.c) und ein Programm, das Daten
 * annimmt, etwa fuer einen Drucker im Netz (ufs.c, NKFS_LPT). Das Programm geht
 * vor: NET USE LPT1: lenkt um, der Anschluss darunter bleibt. */
#ifndef LPT_H
#define LPT_H
#include "proc.h"

#define NLPT    3

struct lpt {
    struct kobj k;                      /* muss vorn stehen */
    struct mutex lock;                  /* der write */
    const struct lpt_ops *ops;
    uint8_t open, gone;
};
struct lpt_ops {
    /* [T] Bytes oder NK_E_*, NK_E_NOTFOUND = es gibt ihn nicht mehr. nowait: so
     * viel, wie er ohne lange Pause nimmt, auch 0 */
    int32_t (*write)(struct lpt *l, uint32_t buf, uint32_t len, int nowait);
    void (*close)(struct lpt *l);       /* [T] letztes Handle zu; darf fehlen */
    void (*free)(struct lpt *l);        /* fehlt bei festen */
};

/* Platz n oder -1 = der erste freie; der Platz oder -1. Name geht an ein Programm: */
int  lpt_add(struct lpt *l, int n, int served);
void lpt_drop(struct lpt *l);           /* weg; free, sobald niemand ihn offen hat */
struct lpt *lpt_served(unsigned n);     /* bei gesperrten Interrupts */

#endif
