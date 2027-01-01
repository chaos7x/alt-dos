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
#define LDT_RES   16                    /* DPMI 0.9: die ersten bleiben frei (000Dh) */
#define DP_PSPSEL SEL(LDT_RES + 3)      /* dp_switch: vierter Eintrag    */
#define DPCTX_AT(k) (2048 + (k) * 64)
struct dpctx {
    unsigned short type, cs, ss, ds, es, fs, gs, rsv;
    unsigned long eip, eflags, esp, lin, r[8];  /* r: EDI..EAX       */
};
unsigned __far priv0f(struct v86_frame *f, unsigned v, unsigned p);   /* 0Fh ... ohne Ring 0 */
/* Speicherbloecke (INT 31h 05xxh): Handle = Index + 1 */
#define NDPM      256                   /* je Box - KRNL286 holt seinen Speicher in
                                           1-MB-Bloecken, mit 24 bekam Windows
                                           hoechstens 24 MB              */
struct dpm { unsigned long lpg, npg; };
extern pg_t dp_st[NBOX];
extern struct dpm __far *dpm_tab;
#define DPM(t, k) dpm_tab[(unsigned)(t) * NDPM + (k)]
#define DP_UNC    2832                  /* Zustandsseite: Seiten reserviert, aber
                                           nicht zugesagt (DPMI 1.0) */
#define DP_RXV    2840                  /* Zustandsseite: Handler fuer Ausnahmen im
                                           Real Mode (0213h, 32 x 6)      */
#define DP_EXC    0x0580                /* Standard-Ausnahme-Handler (32 x 4 Byte;
                                           nicht 0600: dort liegt F060:000A EMMXXXX0
                                           und F060:0020 INT 67h) */
#define DP_EXRX   0x0544                /* Ruecksprung, erweiterter Rahmen */
#define DPX_FR    0x58                  /* Laenge beider Rahmen          */
/* dp_xf: was das Programm aus DPMI 1.0 benutzt */
#define XF_EXC    1                     /* 0212h/0213h: erweiterter Rahmen */
#define XF_DEV    2                     /* 0508h: Geraetespeicher        */
#define XF_PIN    4                     /* 0509h: Seiten unter 640 KB fest */
extern unsigned char dp_xf[NBOX];
extern unsigned dp_exss[NBOX], dp_stub[NBOX];
void __far dpx_put(struct v86_frame *f, int t, unsigned sp, unsigned long fl,
                   unsigned long cr2);
int __far dpx_ret(struct v86_frame *f, int t, unsigned long fr);
void __far dpx_dev(int t, int bg);
int __far dpx_hid(int t, unsigned long lp);
void __far dpx_end(int t);
#define VM_GET    0                     /* v86_mem: Eintrag der Seite a  */
#define VM_SET    1
#define VM_RES    2                     /* b Seiten ab a zusagen         */
#define VM_ROOM   3                     /* freie Seiten                  */
#define VM_GAP    4                     /* Luecke fuer a Seiten ab b     */
#define VM_UNMAP  5                     /* b Seiten ab a freigeben       */
#define VM_TLB    6
#define VM_IS32   7                     /* 32-Bit-Programm?              */
#define VM_ISSEL  8                     /* a = gueltiger Selektor?       */
#define VM_BLK    9                     /* Selektor(en) fuer DOS-Block: Basis a, b Byte */
#define VM_FREE   10                    /* Selektor(en) eines Blocks frei */
#define VM_LIM    11                    /* Selektor a: Block hat b Byte  */
#define VM_FL     12                    /* Deskriptorbyte 6 (D/B, G)      */
#define VM_SV     13                    /* Box hinten in SVGA: neu einblenden */
/* v86_vga: Bildspeicher der Box (boxvga.c ruft v86.c) */
#define VG_WAIT   0                     /* warten, bis die Box vorn ist  */
#define VG_ENTER  1                     /* Grafik beginnen (Rohmodus)    */
#define VG_MAP    2                     /* Schatten der Art k einblenden */
#define VG_PLMAP  3
#define VG_SVMAP  4
#define VG_IDLE   5                     /* Abfrage von 3DAh: abgeben?    */
int __far v86_vga(int op, int t, unsigned k);
unsigned long __far v86_mem(int op, int t, unsigned long a, unsigned long b);
unsigned __far dpm31(struct v86_frame *f, int t);
int __far sel40(struct v86_frame *f, int t, unsigned long lin, unsigned char op,
                unsigned *s4);
int __far rom_skip(struct v86_frame *f, int t, unsigned long a);
void __far dosx_init(pg_t st, unsigned psel);
int __far dosx_in(struct v86_frame *f, int t, pg_t st, unsigned dep,
                  unsigned rmseg, int is32);
int __far dosx_out(struct v86_frame *f, int t, pg_t st, unsigned dep,
                   unsigned rmseg, int is32);
unsigned __far dosx_kmem(int t, unsigned long lin, unsigned off, unsigned n, int wr);
unsigned __far v86_pio(int t, unsigned p, unsigned v, unsigned w);
unsigned __far v86_seld(int t, unsigned s, unsigned long *v);
int __far vdd_psio(struct v86_frame *f, int t, unsigned long lin);
unsigned long __far v86_selb(int t, unsigned s);
unsigned __far v86_segsel(int t, unsigned seg);
unsigned __far v86_dp31(struct v86_frame *f, int t);

/* redir.c: INT 2Fh 11xxh (Redirector) der Box -> AT-DOS-Dateien.
   -> 0 erledigt, > 0 DOS-Fehlercode (CF), -1 nicht zustaendig */
int __far redir(struct v86_frame *f, int t);
void __far redir_sda(int t, unsigned seg, unsigned off, unsigned oem);
unsigned __far redir_std(int t, unsigned h, unsigned seg, unsigned off, unsigned n);
int __far mscdex(struct v86_frame *f, int t);   /* INT 2Fh 15xxh */
int __far pci_svc(struct v86_frame *f);         /* boxld.c: INT 1Ah B1xxh -> CF */
int __far redir_dinfo(struct v86_frame *f, int t);  /* INT E0h 21h */
void __far redir_cm(struct v86_frame *f, int t);    /* INT E0h 30h */
void __far redir_diag(struct v86_frame *f, int t);  /* INT E0h 33h/34h */
#endif
