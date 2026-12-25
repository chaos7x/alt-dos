/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS 6.0 - gemeinsame Typen von v86.c und redir.c (DOS-Boxen) */
#ifndef V86INT_H
#define V86INT_H
#include "mem.h"

/* CPU-Rahmen beim Eintritt aus V86 (32-Bit-Gate), ab EIP */
struct v86_iret {
    unsigned long eip, cs, eflags, esp, ss, es, ds, fs, gs;
};
struct v86_frame {
    unsigned short es, ds;              /* vom Handler (genullt)         */
    unsigned long  edi, esi, ebp, esp_k, ebx, edx, ecx, eax;   /* PUSHAD */
    unsigned short vec;
    unsigned long  err;
    struct v86_iret r;
};

/* DPMI (v86.c, dosx.c). Zustandsseite je Box: 0 PM-Vektoren (256 x 6),
   1536 Ausnahme-Handler (32 x 6), 1728 Callbacks, 2048 Rahmen (6 x 64),
   2560 dosx.c. Speicher, den das Programm dem Wirt gibt: Stapel fuer den
   Real Mode, dahinter der Puffer von dosx.c. */
#define DP_RMSTK  0x0400                /* Real-Mode-Stapel (Bytes)      */
#define DPX_BUF   DP_RMSTK              /* Puffer dahinter               */
#define DPX_BUFSZ 0x1000
#define DPX_HOST  (DPX_BUF + DPX_BUFSZ)
#define SEL(i)    (((i) << 3) | 7)      /* LDT, RPL 3                    */
#define DP_PSPSEL SEL(4)                /* dp_switch: vierter Eintrag    */
#define DPCTX_AT(k) (2048 + (k) * 64)
struct dpctx {
    unsigned short type, cs, ss, ds, es, fs, gs, rsv;
    unsigned long eip, eflags, esp, lin, r[8];  /* r: EDI..EAX       */
};
void __far dosx_init(pg_t st, unsigned psel);
int __far dosx_in(struct v86_frame *f, int t, pg_t st, unsigned dep,
                  unsigned rmseg, int is32);
int __far dosx_out(struct v86_frame *f, int t, pg_t st, unsigned dep,
                   unsigned rmseg, int is32);
unsigned long __far v86_selb(int t, unsigned s);
unsigned __far v86_segsel(int t, unsigned seg);
unsigned __far v86_dp31(struct v86_frame *f, int t);

/* redir.c: INT 2Fh 11xxh (Redirector) der Box -> AT-DOS-Dateien.
   -> 0 erledigt, > 0 DOS-Fehlercode (CF), -1 nicht zustaendig */
int __far redir(struct v86_frame *f, int t);
void __far redir_sda(int t, unsigned seg, unsigned off, unsigned oem);
unsigned __far redir_std(int t, unsigned h, unsigned seg, unsigned off, unsigned n);
int __far mscdex(struct v86_frame *f, int t);   /* INT 2Fh 15xxh */
int __far redir_dinfo(struct v86_frame *f, int t);  /* INT E0h 21h */
void __far redir_cm(struct v86_frame *f, int t);    /* INT E0h 30h */
#endif
