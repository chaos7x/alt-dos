/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16: fertige Programme der 6.x (docs/FAPI16-7X.md), innen */
#ifndef F16_H
#define F16_H
#include "../fapi/lib.h"
#include "../../include/fx.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

/* Register eines Aufrufs, wie low.c sie ablegt. Was auf dem Stapel des Programms
 * blieb (EAX, DS, EBX, ECX, Ruecksprung), steht bei u */
struct fr {
    u32 ebp, edi, esi, edx, es, fs, gs, sp, ss;
};
struct user {
    u32 ecx, ebx, ds, eax;
    u16 ip, cs;
};
#define USR(f)      ((struct user *)(seg[(f)->ss >> 3].base + (f)->sp))

/* Selektoren: alle aus der LDT, Ring 3 */
#define NSEG        512
#define SEG_GATE    (NSEG - 1)
#define SEL(i)      ((u16)((i) << 3 | 7))
#define SEL_CODE    SEL(0)
#define SEL_DATA    SEL(1)
struct seg {
    u32 base, size;                     /* size 0 = frei */
    u8 kind;                            /* SK_* */
};
#define SK_OWN      0                   /* gehoert dem Programm, DosFreeSeg gibt es frei */
#define SK_ALIAS    1                   /* nur der Selektor */
#define SK_SHARE    2                   /* gemeinsam: shr[] zaehlt */
#define SK_WIN      3                   /* Fenster fuer 32 Bit: dieser und je einer daneben */
extern struct seg seg[NSEG];
extern char f16_name[];                /* Pfad des Programms */
/* code: 1 = Code, 2 = 32 Bit */
int      seg_set(unsigned i, u32 base, u32 size, unsigned kind, int code);
/* gui/avi.c hat auch eins */
#define seg_new f16_seg
u16      seg_new(u32 base, u32 size, unsigned kind);    /* Selektor, 0 = keiner frei */
u16      seg_alloc(u32 size);                           /* ebenso, mit Speicher */
int      seg_free(u16 sel);
unsigned seg_ctl(unsigned op, unsigned c, struct fapi_w32mem *m);
int      seg_ok(u32 sel);
void    *far_ptr(u32 p, u32 n);                         /* Selektor:Offset, 0 = ungueltig */

/* Threads. Stapel des Programms: SS und oberes Ende; hsp ist der Stapel hier */
struct thr {
    u32 hsp, hss;                       /* low.c laedt beide */
    u32 ss, top;
    struct thr *next;
    u32 *back;                          /* laufender Ausflug (f16_run) */
    u32 host, nr;                       /* Speicher dieses Eintrags samt Stapel */
    int32_t h, ev;                      /* ev weckt ihn */
    volatile u8 state;
    struct { u16 ip, cs, sp, ss, ds; } start;
};
#define TS_WAIT     1                   /* in pause() */
#define TS_CALL     2                   /* wartet in einem anderen Aufruf */
#define TS_STOP     4                   /* DosSuspendThread */
extern struct thr *thrs, *cur, thr0;
extern unsigned nthr;
extern u8 multi;                        /* hatte je mehr als einen */
void     big_lock(void);                /* wirkt erst mit multi */
void     big_unlock(void);
extern int32_t big_mtx;
void     thr_hold(void);                /* angehalten? dann warten */
void     thr_wake(struct thr *t);
int      sig_run(void);                 /* aufgeschobenes Strg+C zustellen */
void     shr_free(u32 base);

/* low.c */
extern char f16_gate[];
u32      f16_run(struct thr *t, u32 cs, u32 ip, u32 ss, u32 sp, u32 ds, u32 ax);
void     f16_back(struct thr *t, u32 r) __attribute__((noreturn));
void     f16_switch(u32 *save, u32 to);

unsigned err16(unsigned r);             /* FAPI32 -> FAPI16 */
unsigned f16_ipc(unsigned fn, unsigned b, unsigned c, unsigned d, struct fr *f);
unsigned f16_mod(unsigned fn, unsigned c, unsigned d, struct fr *f);
u8      *near_ptr(struct fr *f, unsigned o, unsigned n);        /* 0 = passt nicht */
void     f16_die(const char *t) __attribute__((noreturn));

/* Fenster (gui.c), nur in FAPI16W.EXE */
__attribute__((weak)) int gui_queue(unsigned op, struct fapi_queue *q, const char *name);
__attribute__((weak)) int gui_shr(u16 sel);
#endif
