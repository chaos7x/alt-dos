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
   einzeln wie IN/OUT (seit 6.8 auch an die VGA-Ports: Palette mit
   REP OUTSB, solange sie gesperrt sind). */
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
                unsigned v = in ? 0xFFFF : b[j] | (w > 1 ? b[j + 1] << 8 : 0);
                if (w > 1 && vd_word && vdd_word(t, in ? VDD_INW : VDD_OUTW, port, &v, fgb))
                    ;
                else if (in) {
                    v = v86_pio(t, port, 0, 2) & 0xFF;
                    if (w > 1)
                        v |= v86_pio(t, port + 1, 0, 2) << 8;
                } else {
                    v86_pio(t, port, v & 0xFF, 0);
                    if (w > 1)
                        v86_pio(t, port + 1, v >> 8, 0);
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

/* INS/OUTS im Protected Mode an einem gefangenen Port (op 6Ch-6Fh; lin =
   Befehl samt Praefixen, eip steht davor). Bis 6.7 gab es #GP: Allegro 3
   schreibt die Palette mit OUTSB nach 3C9h, solange die VGA-Ports noch
   gesperrt sind (Mirror Magic). REP: hoechstens 1 KB je Falle, dann laeuft
   der Befehl noch einmal an, wie nach einem Interrupt.
   -> 1 erledigt, 0 #GP (Selektor, Grenze, keine Seite) */
int __far vdd_psio(struct v86_frame *f, int t, unsigned long lin)
{
    unsigned char b[64];                        /* SS = KDATA            */
    unsigned long idx, n, v[2];                 /* v: Basis, Grenze      */
    unsigned i, k, j, w, wd, op, rep = 0, is32, o32, a32, s, in, turn, got, val;
    unsigned short *sg = (unsigned short *)f;   /* DS, ES, FS, GS im PM: */
    unsigned p = (unsigned)f->edx, s_ds = sg[1];    /* +1, 0, -1, -2 (al_write) */

    is32 = o32 = a32 = (v86_seld(t, (unsigned)f->r.cs, v) & 0x4000) != 0;
    got = dosx_kmem(t, lin, (unsigned)b, 15, 0);
    for (i = 0; ; i++) {
        if (i >= got)
            return 0;
        op = b[i];
        if (op == 0x66) o32 = !is32;
        else if (op == 0x67) a32 = !is32;
        else if (op == 0xF2 || op == 0xF3) rep = 1;
        else if (op == 0x26) s_ds = sg[0];
        else if (op == 0x2E) s_ds = (unsigned)f->r.cs;
        else if (op == 0x36) s_ds = (unsigned)f->r.ss;
        else if (op == 0x3E) s_ds = sg[1];
        else if (op == 0x64) s_ds = sg[-1];
        else if (op == 0x65) s_ds = sg[-2];
        else break;
    }
    in = op < 0x6E;
    s = in ? sg[0] : s_ds;
    w = op & 1 ? (o32 ? 4 : 2) : 1;
    wd = w == 1 ? 1 : 2;                        /* 32 Bit: zwei Worte    */
    k = v86_seld(t, s, v);
    if (!k || (in && (k & 0x0A) != 2))          /* ES beschreibbar       */
        return 0;
    for (turn = 0; turn < 16; turn++) {
        n = !rep ? 1 : a32 ? f->ecx : (unsigned)f->ecx;
        if (!n)
            break;
        idx = in ? f->edi : f->esi;
        if (!a32)
            idx = (unsigned)idx;
        k = f->r.eflags & 0x400 ? 1 : sizeof(b) / w;
        if (n < k)
            k = (unsigned)n;
        if (idx > v[1] || v[1] - idx < k * w - 1)
            k = 1;                              /* bis genau zur Grenze  */
        if (idx > v[1] || v[1] - idx < w - 1)
            return 0;
        if (!a32 && k > 1 && (unsigned)idx > 0U - k * w)
            k = 1;
        if (dosx_kmem(t, v[0] + idx, (unsigned)b, k * w, in ? 2 : 0) != k * w)
            return 0;
        for (j = 0; j < k * w; j += wd)
            if (in) {
                val = v86_pio(t, p, 0, 2 | (wd - 1));
                b[j] = (unsigned char)val;
                if (wd == 2)
                    b[j + 1] = (unsigned char)(val >> 8);
            } else
                v86_pio(t, p, wd == 2 ? *(unsigned short *)(b + j) : b[j], wd - 1);
        if (in)
            dosx_kmem(t, v[0] + idx, (unsigned)b, k * w, 1);
        idx += f->r.eflags & 0x400 ? 0 - (unsigned long)w : (unsigned long)(k * w);
        if (a32)
            *(in ? &f->edi : &f->esi) = idx;
        else
            *(unsigned short *)(in ? &f->edi : &f->esi) = (unsigned)idx;
        if (!rep)
            break;
        n -= k;
        if (a32)
            f->ecx = n;
        else
            *(unsigned short *)&f->ecx = (unsigned)n;
        if (!n)
            break;
    }
    if (turn < 16)
        f->r.eip += i + 1;
    return 1;
}
