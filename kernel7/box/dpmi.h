/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: gemeinsam fuer den DPMI-Wirt (dpmi.c) und seine
 * Uebersetzung von INT 21h (dosx.c) */
#ifndef DPMI_H
#define DPMI_H
#include "box.h"

#define SEL(i)      ((i) << 3 | 7)
#define LDT_RES     16                  /* DPMI 0.9: die ersten bleiben frei (000Dh) */
#define PSPSEL      SEL(LDT_RES + 3)    /* vierter, den der Wechsel anlegt */
#define NCTX        8                   /* so tief stecken Real und Protected Mode ineinander */
#define RMLVL       256                 /* Stapel im Real Mode je Ebene */
#define RMSTK       (NCTX * RMLVL)
#define DXBUF       RMSTK               /* dahinter der Puffer von dosx.c */
#define DXBUFSZ     0x1000
#define HOSTMEM     (DXBUF + DXBUFSZ)   /* gibt das Programm dem Wirt, unter 1 MB */
#define NBLK        256
#define NCB         16
#define NTR         8

/* Nachbereitung von INT 21h */
struct dx {
    u16 kind, fl, na, nb;               /* na, nb: Bytes zurueck */
    u32 ua, ub, rest, done;
    u16 n, ax;
};
struct dctx {                           /* wer auf die andere Seite wartet */
    u32 type, lin;
    u32 hs;                             /* Stapel des Wirts beim Eintritt, 0 = nicht darauf */
    u32 r[17];                          /* struct nk_vcpu bis GS */
    struct dx x;
};
struct pvec { u32 off; u16 sel; };
struct blk { u32 at, len; u8 *map; };   /* map: je Seite, wenn nicht alle zugesagt */
struct host {                           /* ein DPMI-Programm */
    struct host *up;                    /* wartendes Elternprogramm */
    uint64_t ldt[NK_LDT_MAX];
    u8 used[NK_LDT_MAX / 8];
    struct pvec pv[256], ev[32];
    struct { u32 poff, soff; u16 psel, ssel; } cb[NCB];
    struct dctx c[NCTX];
    struct blk b[NBLK];
    u32 dep, total, hint, exlin, dta_off;
    struct { u32 eip, cs, since; } tr[NTR]; /* Interrupts: wohin zurueck, cs 0 = frei */
    u16 dta_sel, rmseg, psp, stub, exss, cbss;
    u8 is32;
};
extern struct host *H;                  /* das laufende, 0 = keins */

#define SR(c, reg)  ((c)->r[offsetof(struct nk_vcpu, reg) / 4])
#define CREGS       offsetof(struct nk_vcpu, addr)
#define L8(a)       (*(u8 *)(box_mem + (a)))
#define L16(a)      (*(u16 *)(void *)(box_mem + (a)))
#define L32(a)      (*(u32 *)(void *)(box_mem + (a)))
#define OFF(r)      (H->is32 ? cpu->r : cpu->r & 0xFFFF)

int  sel_ok(u32 s);
u32  dpmi_base(u32 s);
u32  sel_len(u32 s);
void sel_base(u32 s, u32 base);
void sel_lim(u32 s, u32 len);
u32  seg_sel(u32 seg);
u32  blk_sel(u32 base, u32 len);
void blk_free(u32 s);
void dp31(void);
u32  mb_room(void);                     /* Bytes */
unsigned mb_new(u32 at, u32 len, int com, unsigned *h);
unsigned mb_size(unsigned k, u32 len, int com);
void mb_drop(unsigned k);

int  dosx_in(struct dctx *c);           /* 1 = ohne Real Mode fertig */
int  dosx_out(struct dctx *c);          /* 1 = noch einmal */
#endif
