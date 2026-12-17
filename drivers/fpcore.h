/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Rechenkern des x87-Emulators (fpcore.c, fptrans.c) */
#ifndef FPCORE_H
#define FPCORE_H

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
#ifdef __WATCOMC__
typedef unsigned long u32;
typedef long s32;
#else
typedef unsigned int u32;
typedef int s32;
#endif

#pragma pack(1)
typedef struct { u16 w[5]; } fx80;      /* w[0..3] Mantisse, w[4] S+Exponent */
/* beim Rechnen: Wert = m * 2^(e-95), fuehrende 1 in Bit 95 */
typedef struct { u16 m[6]; s32 e; u8 s, c; } un;
#pragma pack()

enum { C_ZERO, C_NORM, C_INF, C_NAN, C_BAD };

/* Statuswort */
#define FX_IE 0x0001
#define FX_DE 0x0002
#define FX_ZE 0x0004
#define FX_OE 0x0008
#define FX_UE 0x0010
#define FX_PE 0x0020
#define FX_SF 0x0040
#define FX_ES 0x0080
#define FX_C0 0x0100
#define FX_C1 0x0200
#define FX_C2 0x0400
#define FX_C3 0x4000
#define FX_B  0x8000

/* mode fuer fx_exec/fx_msize */
#define FXM_PM  1                       /* Protected Mode (Format der Umgebung) */
#define FXM_O32 2                       /* 32-Bit-Operandengroesse              */
#define FXS_LD  0x100                   /* fx_msize: Operand wird gelesen       */
#define FXS_ST  0x200                   /* ... geschrieben                      */

struct fctx {
    fx80 r[8];                          /* physische Register                   */
    u16 cw, sw, tw;                     /* tw: nur 11 = leer gilt               */
    u16 op, cs, ds;                     /* letzter Befehl (Opcode 11 Bit)       */
    u32 ip, dp;
    /* Arbeitsbereich eines Befehls */
    u16 x;                              /* Ausnahmen dieses Befehls             */
    u8 c1;                              /* aufgerundet bzw. Stapelueberlauf     */
    u8 rsv;
    un a, b, r_, tu, t2, t3;
    un v[8];                            /* fptrans.c                            */
    fx80 tx;
    u16 w[24], tq[8];
};

int fx_unpack(const fx80 *x, un *u);
void fx_pack(const un *u, fx80 *x);
void fx_init(struct fctx *f);
int fx_msize(int esc, int reg, int mode);
int fx_exec(struct fctx *f, int esc, int modrm, u8 *b, int mode, u16 *ax);
int fx_control(int esc, int modrm);
void fx_trans(struct fctx *f, int k);   /* fptrans.c: F0-FF ausser Kernbefehlen */

#endif
