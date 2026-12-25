/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Module fuer die DOS-Box: Vermittlung einer laufenden Box
 * (KTEXT6, docs/VDD.md, Schnittstelle include/vdd.h)
 *
 * Ports, Blockbefehle, Interrupts, Rueckrufe und Takt, die der Monitor
 * (v86.c) an die Module weiterreicht. Bis 6.7 in vdd.c; seitdem getrennt,
 * weil dieser Teil nur mit einer Box gebraucht wird und mit dem Box-Code
 * abgegeben und geholt wird (docs/BOXCODE-BEDARF.md).
 */
#include "kern.h"
#include "../include/drv.h"
#include "../include/vdd.h"
#include "v86int.h"
#include "vddint.h"
#include "k2.h"                         /* KTEXT6, k2.h zuletzt           */

extern unsigned char vd_word;           /* vdd.c                          */

/* Port, den der Monitor nicht kennt: IN -> Wert, OUT -> 0; VDD_NOTMINE,
   wenn kein Modul ihn nimmt */
unsigned __far vdd_io(int t, unsigned fn, unsigned port, unsigned val, int fgb)
{
    struct vdd_call c;                  /* Kernelstapel (SS = KDATA): das
                                           Modul darf ueber VS_FAPI schlafen */
    unsigned i, r;
    if (!vd_any)
        return VDD_NOTMINE;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].io_off || !(vt[i].flags & VDDF_ANYPORT))
            continue;
        c.fn = fn;
        c.task = (unsigned)t;
        c.port = port;
        c.val = val;
        c.flags = (unsigned)fgb;
        r = vd_call(CS(i), vt[i].io_off, DS(i), KDATA, (unsigned)&c);
        if (r != VDD_NOTMINE)
            return fn == VDD_IN || fn == VDD_INW ? c.val : 0;
    }
    return VDD_NOTMINE;
}

/* 6.7: Wort an einem Port unter 400h (v86.c nur bei vd_word) bzw. Block
   (VDD_INSB..VDD_OUTSW, c.val Anzahl, Puffer c.ds:c.si) an die Module mit
   VDDF_WORDIO -> 1 erledigt (*v: gelesenes Wort), 0 keins */
static unsigned vdd_wcall(int t, struct vdd_call *c, int fgb)
{
    unsigned i;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].io_off || (vt[i].flags & (VDDF_ANYPORT | VDDF_WORDIO))
                                           != (VDDF_ANYPORT | VDDF_WORDIO))
            continue;
        c->task = (unsigned)t;
        c->flags = (unsigned)fgb;
        if (vd_call(CS(i), vt[i].io_off, DS(i), KDATA, (unsigned)c) != VDD_NOTMINE)
            return 1;
    }
    return 0;
}

int __far vdd_word(int t, unsigned fn, unsigned port, unsigned *v, int fgb)
{
    struct vdd_call c;
    c.fn = fn;
    c.port = port;
    c.val = *v;
    if (!vdd_wcall(t, &c, fgb))
        return 0;
    *v = c.val;
    return 1;
}

/* REP INS/OUTS der Box im V86-Modus (op 6Ch-6Fh, pfx Segmentvorsatz,
   w 1/2/4 Byte). Bis 6.6 uebersprang der Monitor sie (nur CX = 0); jetzt
   gehen sie an die Module - in Bloecken an eins mit VDDF_WORDIO, sonst
   einzeln. Ports, die kein Modul nimmt, lesen FFh. */
void __far vdd_sio(struct v86_frame *f, int t, unsigned op, unsigned rep,
                   unsigned pfx, unsigned w, int fgb)
{
    unsigned char b[128];               /* Kernelstapel (SS = KDATA)     */
    struct vdd_call c;
    unsigned short wsv[8];
    unsigned n = rep ? (unsigned)f->ecx : 1, k, j, seg, idx, port = (unsigned)f->edx;
    int in = op < 0x6E, df = (f->r.eflags & 0x400) != 0;

    seg = (unsigned)(in ? f->r.es : pfx == 0x26 ? f->r.es : pfx == 0x2E ? f->r.cs :
                     pfx == 0x36 ? f->r.ss : pfx == 0x64 ? f->r.fs :
                     pfx == 0x65 ? f->r.gs : f->r.ds);
    idx = (unsigned)(in ? f->edi : f->esi);
    win_save(wsv);
    while (n) {
        k = df ? 1 : sizeof(b) / w;     /* rueckwaerts: einzeln          */
        if (k > n)
            k = n;
        if (!df && idx && k > (0U - idx) / w)   /* nicht ueber 64 KB     */
            k = (0U - idx) / w ? (0U - idx) / w : 1;
        if (!in)
            v86_xfer(t, ((unsigned long)seg << 4) + idx, KDATA, (unsigned)b, k * w, 1);
        c.fn = in ? (w == 1 ? VDD_INSB : VDD_INSW) : (w == 1 ? VDD_OUTSB : VDD_OUTSW);
        c.port = port;
        c.val = w == 4 ? k * 2 : k;
        c.ds = KDATA;
        c.si = (unsigned)b;
        if (!vd_word || !vdd_wcall(t, &c, fgb))
            for (j = 0; j < k * w; j += w > 1 ? 2 : 1) {
                unsigned v = in ? 0xFFFF : b[j] | (w > 1 ? b[j + 1] << 8 : 0), r;
                if (w > 1 && vd_word && vdd_word(t, in ? VDD_INW : VDD_OUTW, port, &v, fgb))
                    ;
                else if (in) {
                    r = vdd_io(t, VDD_IN, port, 0, fgb);
                    v = r == VDD_NOTMINE ? 0xFF : r & 0xFF;
                    if (w > 1) {
                        r = vdd_io(t, VDD_IN, port + 1, 0, fgb);
                        v |= (r == VDD_NOTMINE ? 0xFF : r & 0xFF) << 8;
                    }
                } else {
                    vdd_io(t, VDD_OUT, port, v & 0xFF, fgb);
                    if (w > 1)
                        vdd_io(t, VDD_OUT, port + 1, v >> 8, fgb);
                }
                if (in) {
                    b[j] = (unsigned char)v;
                    if (w > 1)
                        b[j + 1] = (unsigned char)(v >> 8);
                }
            }
        if (in)
            v86_xfer(t, ((unsigned long)seg << 4) + idx, KDATA, (unsigned)b, k * w, 0);
        idx += df ? 0U - k * w : k * w;
        n -= k;
    }
    win_restore(wsv);
    if (in)
        *(unsigned short *)&f->edi = idx;
    else
        *(unsigned short *)&f->esi = idx;
    if (rep)
        *(unsigned short *)&f->ecx = 0;
}

/* Interrupt n der Box, den ein Modul angemeldet hat: Register in c (der
   Monitor fuellt und uebernimmt sie) -> 0 erledigt, VDD_NOTMINE */
unsigned __far vdd_int(int t, unsigned n, struct vdd_call *c)
{
    unsigned i, k;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].int_off)
            continue;
        for (k = 0; k < VDD_NINT; k++)
            if (vt[i].ints[k] == n && n)
                break;
        if (k == VDD_NINT)
            continue;
        c->fn = VDD_INT;
        c->task = (unsigned)t;
        c->port = n;
        if (vd_call(CS(i), vt[i].int_off, DS(i), KDATA, (unsigned)c) != VDD_NOTMINE)
            return 0;
    }
    return VDD_NOTMINE;
}

/* Rueckruf der Box faellig? (v86.c, Box hat VS_CBARM) c->val 0 nachsehen,
   1 nehmen -> 0 mit Registern, VDD_NOTMINE */
unsigned __far vdd_cbq(int t, struct vdd_call *c)
{
    unsigned i = cb_mod[t];
    if (!i || !vt_drv[--i] || !vt[i].int_off)
        return VDD_NOTMINE;
    c->fn = VDD_CBQ;
    c->task = (unsigned)t;
    return vd_call(CS(i), vt[i].int_off, DS(i), KDATA, (unsigned)c);
}

/* Takt an die Module, die ihn wollen (v86.c ruft nur, wenn eins fuer diese
   Box VS_TICK gesetzt hat; IF an) */
void __far vdd_tick(int t, int fgb)
{
    struct vdd_call c;
    unsigned i;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].tick_off)
            continue;
        c.fn = VDD_TICK;
        c.task = (unsigned)t;
        c.port = c.val = 0;
        c.flags = (unsigned)fgb;        /* Bit 0: Box vorn               */
        vd_call(CS(i), vt[i].tick_off, DS(i), KDATA, (unsigned)&c);
    }
}
