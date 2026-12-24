/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.7 - Speicherkarte unter 640 KB fuer MEM /D (KTEXT3, FAPI_PROC
 * mit PROC_MEMMAP/PROC_MEMNAME). Anlass: auf dem 286 entscheidet der
 * Speicher unter 640 KB, ob die DOS-Box startet - wer dort sitzt und ob
 * es umziehen kann, stand bisher nur im DMESG von RBOX.
 *
 * Gesammelt beim Aufruf aus den Tabellen des Kernels, nichts wird
 * mitgezaehlt. "Verschiebbar" folgt rv_pass (rbox.c): aendert sich dort
 * eine Regel, hier nachziehen. Luecken zwischen den Bloecken, die nicht
 * frei sind, zeigt MEM als "Sonstiges".
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "mem.h"
#include "vioint.h"
#include "k2.h"                         /* KTEXT3: Hilfen ueber Thunks    */

extern unsigned char kseg_own[NKSEG];
extern unsigned bc_unit[], bc_nch;      /* kernel.c: Cache-Stuecke       */
extern unsigned bc_wsel;                /* Fenster auf einen Block       */
extern unsigned short mem_conv_kb;
extern int rb_task;
unsigned __far shr_at(unsigned i, unsigned *units);   /* shrseg.c */
const char __far * __far shr_name(unsigned i);
unsigned __far ne_at(unsigned i, unsigned *units);    /* neload.c */
const char __far * __far ne_name(unsigned i);
unsigned __far rb_at(unsigned i, unsigned *units);    /* rbox.c   */
const char __far * __far kf_drv_name(int d);

#define CONV_U  2560U                   /* 640 KB in Einheiten           */
#define BC_CHU  64                      /* wie kernel.c: 16 KB je Stueck */
#define NBYTES  ((SLINES_MAX - 2) * SCOLS * 2)        /* wie vio.c       */
#define DBASE(d)  (((d)->base_lo >> 8) | ((unsigned)(d)->base_hi << 8))
#define DUNITS(d) (((d)->limit >> 8) + 1)

static struct fapi_memblk __far *mm_p;
static unsigned mm_max, mm_n;

/* einen Block eintragen; was ganz ueber 640 KB liegt, zaehlt nicht */
static void mm_add(unsigned u, unsigned n, unsigned kind, unsigned idx, unsigned fl)
{
    struct fapi_memblk __far *b;
    if (!n || u >= CONV_U)
        return;
    if (mm_n < mm_max) {
        b = mm_p + mm_n;
        b->start = u;
        b->units = n;
        b->kind = (unsigned char)kind;
        b->idx = (unsigned char)idx;
        b->flags = (unsigned char)fl;
        b->rsv = 0;
    }
    mm_n++;
}

static void mm_task(int t)              /* Code und LDT eines Programms  */
{
    const struct desc __far *d;
    unsigned i, k, code, fl;
    int j;

    if ((k = task[t].code_unit) != 0) { /* geteilter Code nur einmal     */
        for (j = 0; j < t; j++)
            if (task[j].state != T_FREE && task[j].code_unit == k)
                break;
        if (j == t)
            mm_add(k, task[t].code_cnt, MB_CODE, t, MBF_MOVE);
    }
    for (i = 1; i < LDTN(t); i++) {
        d = LDT(t, i);
        code = (d->access & 0x18) == 0x18;
        /* Code mit P = 0 behaelt seinen Speicher, ausgelagerte Daten nicht */
        if ((!(d->access & 0x80) && !code) || !(d->access & 0x10) ||
            (d->rsv & D_ALIAS) || NE_SH(i) || CODE_GONE(d))
            continue;
        fl = MBF_MOVE;
        if (i == 1 && (code || !task[t].img_unit ||
                       (!task[t].code_unit && !task[t].code_gone &&
                        (LDT(t, 0)->access & 0x80))))
            fl = 0;                     /* Version 1: Code im Block      */
        mm_add(DBASE(d), i == 1 && task[t].img_cnt ? task[t].img_cnt : DUNITS(d),
               code ? MB_CODE : i == 1 ? MB_DATA : MB_ALLOC, t, fl);
    }
}

unsigned __far mm_map(struct fapi_memblk __far *p, unsigned max)
{
    const struct desc __far *d;
    unsigned i, k, u, n;
    int t;

    mm_p = p;
    mm_max = max;
    mm_n = 0;
    mm_add(0, 256, MB_BIOS, 0, 0);      /* bis 64 KB: Vektoren, BIOS-Daten,
                                           Startbereich, DMA-Puffer      */
    if (mem_conv_kb < 640)
        mm_add(mem_conv_kb * 4, CONV_U - mem_conv_kb * 4, MB_BIOS, 0, 0);
    if (!kmoved)
        mm_add((unsigned)(KCODE_LIN >> 8),
               (unsigned)((KDATA_LIN + kdata_size + 255 - KCODE_LIN) >> 8), MB_KERNEL, 0, 0);
    mm_add(ldt_base, LDT_UN(nldt) * NTASK, MB_KSEG, 0, 0);
    for (t = 0; t < NTASK; t++)         /* gewachsene LDTs               */
        if (ldt_u[t])
            mm_add(ldt_u[t], LDT_UN(LDTN(t)), MB_KSEG, 0, MBF_MOVE);
    for (i = 0; i < NDRV; i++) {        /* Treiber, IFS-Module           */
        d = &gdt[DRVC_IDX(i)];
        if (!d[1].access)
            continue;
        mm_add(DBASE(d + 1), DUNITS(d + 1), MB_DRV, i, 0);
        if (DBASE(d) != DBASE(d + 1))
            mm_add(DBASE(d), DUNITS(d), MB_DRV, i, 0);  /* FX 2: Code    */
    }
    for (i = 1; i < NKSEG; i++) {       /* Kernelsegmente (0: Bitmap)    */
        d = &gdt[KSEG_IDX(i)];
        if (!d->access || (kseg_own[i] & 0x80) || KSEG_IDX(i) * 8 == bc_wsel)
            continue;                   /* frei, eingeblendet, Fenster   */
        if (kseg_own[i])
            mm_add(DBASE(d), DUNITS(d), MB_DRV, kseg_own[i] - 1, 0);
        else
            mm_add(DBASE(d), DUNITS(d), MB_KSEG, i, d->rsv & D_KMOVE ? MBF_MOVE : 0);
    }
    for (i = 0; i < NTASK; i++) {       /* Sitzungen                     */
        if (!ses[i].used)
            continue;
        mm_add(ses[i].unit, (SBYTES + MEM_UNIT - 1) / MEM_UNIT, MB_SES, i, MBF_MOVE);
        if (ses[i].save)
            mm_add(ses[i].save, (NBYTES + MEM_UNIT - 1) / MEM_UNIT, MB_SES, i, MBF_MOVE);
        if (ses[i].gfx_save)
            mm_add(ses[i].gfx_save, GFX_UNITS(ses[i].gfx), MB_SES, i, MBF_MOVE);
    }
    for (i = 0; (u = shr_at(i, &k)) != 0xFFFFU; i++)
        if (u)
            mm_add(u, k, MB_SHR, i, MBF_MOVE);
    for (i = 0; (u = ne_at(i, &k)) != 0xFFFFU; i++)
        if (u)
            mm_add(u, k, MB_DLL, i >> 5, MBF_MOVE);     /* NESEG = 32    */
    for (i = 0; i < bc_nch; i++)
        if (bc_unit[i])
            mm_add(bc_unit[i], BC_CHU, MB_CACHE, 0, MBF_DROP);
    for (i = 0; (u = rb_at(i, &k)) != 0xFFFFU; i++)
        if (u)
            mm_add(u, k, MB_BOX, 0, 0);
    for (t = 0; t < NTASK; t++)
        if (task[t].state != T_FREE)
            mm_task(t);
    for (u = 0; u < CONV_U; u += n) {   /* Freies                        */
        for (n = 0; u + n < CONV_U && mem_is_free(u + n, u + n + 1); n++)
            ;
        if (n)
            mm_add(u, n, MB_FREE, 0, 0);
        else
            n = 1;
    }
    return mm_n;
}

/* Name des Besitzers (Art, Nummer aus fapi_memblk), "" = keiner */
unsigned __far mm_name(unsigned kind, unsigned idx, char __far *b)
{
    const char __far *s = 0;
    unsigned i;

    if (kind == MB_DRV && idx < NDRV)
        s = kf_drv_name(idx);
    else if ((kind == MB_CODE || kind == MB_DATA || kind == MB_ALLOC) && idx < NTASK)
        s = task[idx].name;
    else if (kind == MB_SES && idx < NTASK)
        s = ses[idx].title;
    else if (kind == MB_DLL)
        s = ne_name(idx);
    else if (kind == MB_SHR)
        s = shr_name(idx);
    for (i = 0; s && i < MB_NAMELEN - 1 && s[i]; i++)
        b[i] = s[i];
    b[i] = 0;
    return 0;
}
