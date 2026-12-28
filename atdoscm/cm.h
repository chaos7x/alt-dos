/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ATDOSCM.SYS - eigener DOS-Kern fuer die DOS-Boxen (docs/DOSKERN.md)
 * Gemeinsame Definitionen. Modell tiny (CS = DS = SS), Real Mode, 8086.
 *
 * Strukturen, die Programme sehen koennen, haben das Layout von MS-DOS 4.0
 * (INC/SF.INC, CURDIR.INC, ARENA.INC, PDB.INC, SYSVAR.INC, DOSSYM.INC);
 * die Dateiarbeit erledigt das DEM im AT-DOS-Kernel (include/dem.h) ueber
 * INT E0h 30h.
 */
#ifndef CM_H
#define CM_H

#include <i86.h>
#include "../include/dem.h"

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

#define FP(s, o)    ((u8 __far *)MK_FP((s), (o)))
#define W(s, o)     (*(u16 __far *)MK_FP((s), (o)))
#define B(s, o)     (*(u8 __far *)MK_FP((s), (o)))
#define D(s, o)     (*(u32 __far *)MK_FP((s), (o)))

/* Rahmen des INT-21h-Aufrufs (entry.asm, Stapel des Aufrufers) */
struct frame {                          /* wie SAVE_WORLD von MS-DOS     */
    u16 ax, bx, cx, dx, si, di, bp, ds, es, ip, cs, fl;
};
#define AL(f)   (*(u8 __far *)&(f)->ax)
#define AH(f)   (*((u8 __far *)&(f)->ax + 1))
#define BL(f)   (*(u8 __far *)&(f)->bx)
#define BH(f)   (*((u8 __far *)&(f)->bx + 1))
#define CL(f)   (*(u8 __far *)&(f)->cx)
#define CH(f)   (*((u8 __far *)&(f)->cx + 1))
#define DL(f)   (*(u8 __far *)&(f)->dx)
#define DH(f)   (*((u8 __far *)&(f)->dx + 1))
#define FL_CF   0x0001
#define FL_ZF   0x0040

/* Register fuer bint() (entry.asm) */
struct rregs {
    u16 ax, bx, cx, dx, si, di, bp, ds, es, fl;
};
void bint(unsigned n, struct rregs *r);
unsigned getds(void);
extern u8 in_hma, a20_drop;    /* entry.asm: Code in der HMA, A20 aus nach EXEC */

/* SFT-Eintrag wie MS-DOS 4.0 (SF.INC, 3Bh Byte) */
struct sft {
    u16 refs;           /* 00 */
    u16 mode;           /* 02 Zugriff/Freigabe wie 3Dh, 8000h FCB      */
    u8  attr;           /* 04 */
    u16 flags;          /* 05 Datei: Laufwerk Bit 0-5, 40h unveraendert,
                              4000h Datum gesetzt; Geraet: 80h + Bits  */
    u32 dev;            /* 07 Geraetekopf bzw. DPB                     */
    u16 hnd;            /* 0B hier: DEM-Handle                         */
    u16 time, date;     /* 0D 0F */
    u32 size, pos;      /* 11 15 */
    u16 relcl;          /* 19 */
    u32 dirsec;         /* 1B */
    u8  dirpos;         /* 1F */
    char name[11];      /* 20 */
    u32 chain;          /* 2B */
    u16 uid, psp, mft;  /* 2F 31 33 */
    u16 lstcl;          /* 35 */
    u32 ifs;            /* 37 */
};
#define NSFT    40

/* CDS-Eintrag wie MS-DOS 4.0 (CURDIR.INC, 58h Byte) */
struct cds {
    char path[67];      /* 00 "C:\DIR"                                 */
    u16  flags;         /* 43 4000h physisch, 0 ungueltig              */
    u32  dpb;           /* 45 */
    u16  start;         /* 49 */
    u16  rsv1, rsv2;    /* 4B 4D */
    u16  bsoff;         /* 4F Stelle des Stamm-Backslash (2)           */
    u8   rsv3[7];       /* 51 */
};
#define NDRV    26

/* Geraetekopf (18 Byte) */
struct devh {
    u32 next;
    u16 attr, strat, intr;
    char name[8];
};
enum { DV_NUL, DV_CON, DV_AUX, DV_PRN, DV_CLOCK, DV_EMM, DV_IN, DV_OUT, DV_ERR,
       DV_LPT1, DV_COM1, DV_LPT2, DV_LPT3, DV_COM2, DV_COM3, DV_COM4, DV_BLK, NDEV };
#define DV_EXT  NDEV    /* Geraet aus der CONFIG.SYS der Box (sft.dev)  */

/* Fehler (DOS) */
#define E_FUNC      1
#define E_NOFILE    2
#define E_NOPATH    3
#define E_NOHANDLES 4
#define E_DENIED    5
#define E_HANDLE    6
#define E_MCB       7
#define E_NOMEM     8
#define E_BLOCK     9
#define E_ENV       10
#define E_FORMAT    11
#define E_ACCESS    12
#define E_DRIVE     15
#define E_CURDIR    16
#define E_NOMORE    18

/* kern.c */
/* SDA im Aufbau von MS-DOS 4.0-6.22 (CONST2.ASM, MS_DATA.ASM): Redirectoren
   in der Box (MS Client) lesen dort Namen und Zeiger (rdr.c) */
#define SDA_SIZE    0x78C       /* 5D06h wie MS-DOS 5/6 (CX, DX = 1Ah)  */
#define SDA_SWAP    0x1A
extern u8  sda[SDA_SIZE];       /* bei DS:0320h wie MS-DOS (entry.asm)  */
#define SDA_DTA     0x0C        /* DMAADD                        */
#define SDA_PSP     0x10        /* aktueller PSP im SDA          */
#define SDA_CURDRV  0x16
#define SDA_DATE    0x30        /* DAY, MONTH, YEAR, DAYCNT, WEEKDAY    */
#define SDA_FN1     0x9E        /* OPENBUF                       */
#define SDA_FN2     0x11E       /* RenBuf                        */
#define SDA_SATTR   0x24D       /* SATTRIB                       */
#define SDA_SFT     0x27E       /* THISSFT                       */
#define SDA_CDS     0x282       /* THISCDS                       */
#define SDA_WFP     0x292       /* WFP_START                     */
#define SDA_RWFP    0x294       /* REN_WFP                       */
#define SDA_SFN     0x28A       /* SFT-Nummer beim Oeffnen       */
#define SDA_JFN     0x28C       /* Handle dazu, PJFN dahinter    */
#define SDA_CDE     0x296       /* CURR_DIR_END                  */
extern u16 kseg;
extern u16 cur_psp(void);
extern u16 dta_off, dta_seg;
extern u8  cur_drv;
extern u16 drives_lo, drives_hi;
extern struct cds cdstab[NDRV];
extern struct sft *sftab;
void cfg_redirect(char *p);             /* file.c: X:\CONFIG.SYS der Box */
u16  sft_head(void);
u16  sft_dattr(int s);                  /* file.c: Attribut des Geraets  */
unsigned ext_io(struct sft *s, unsigned cmd, u16 seg, u16 off, unsigned n, u16 *st);
extern struct devh devs[NDEV];
extern char setver_dx_dummy;
int  drive_ok(unsigned d);
void set_err(struct frame __far *f, unsigned e);
void sda_date(void);                    /* kern.c: Datum in die SDA      */
u32  div32(u32 a, u16 d, u16 *r);       /* fcb.c                         */
u32  mul32(u32 a, u16 b);
extern u8 srv_call;                     /* 5D00h: Platzhalter bei 41h    */
u16  mem_alloc(u16 paras, u16 owner, u16 *largest);
void mem_free_owner(u16 psp);
int  mem_free(u16 seg);
int  mem_resize(u16 seg, u16 paras, u16 *maxp);

/* erweiterter Fehler in der SDA (59h) */
#define SDA_LOCUS   3
#define SDA_EXTERR  4
#define SDA_ACTION  6
#define SDA_CLASS   7

/* file.c */
extern struct dem_req q;
unsigned dem(unsigned fn);
extern u16 lfn_gone;                    /* lfn.c: geloeschte Eintraege   */
extern u8 crit_abort;
unsigned crit24(unsigned ax, unsigned di, unsigned bp, unsigned si);
int  canon(const char __far *in, char *out, unsigned *drv);
int  dev_of(const char *path);
char upc(char c);                       /* Grossbuchstabe in Dateinamen  */
int  dev_dir(const char *path);         /* gibt es das Verzeichnis davor? */
void file_init(void);
void dpb_init(void);
u16  dpb_first(void);
void psp_handles(u16 psp, u16 parent);
void psp_jcopy(u16 n, u16 c);
void set_dpb(u16 bs, u16 bo, u16 ds, u16 dof);
void close_all(u16 psp);
int  hnd_sft(unsigned h);
unsigned dos_commit(int s);             /* SFT s, -1 = alles -> DOS-Fehler */
unsigned h_read(unsigned h, u16 seg, u16 off, unsigned n, unsigned *err);
unsigned h_write(unsigned h, u16 seg, u16 off, unsigned n, unsigned *err);
void file_fn(struct frame __far *f);
void datetime_fn(struct frame __far *f);
int  open_path(const char *path, unsigned mode, unsigned act, unsigned attr, unsigned *res);
unsigned sft_close(int s);

/* fcb.c */
void fcb_fn(struct frame __far *f);
void fcb_end(u16 psp);
int  fcb_evict(int all);

/* con.c */
void con_out(unsigned c);
int  con_key(int wait);
int  con_ready(void);
void con_fn(struct frame __far *f);
unsigned dev_read(int d, struct sft *s, u16 seg, u16 off, unsigned n);
unsigned dev_write(int d, struct sft *s, u16 seg, u16 off, unsigned n);
void con_line(u8 __far *buf);

/* config.c */
void config_box(unsigned drv);
extern u32 con_dev;                     /* con.c: CON-Treiber (ANSI.SYS) */
void devcall(u16 seg, u16 strat, u16 intr, u16 rq);
u16  dev_alloc(int high, u16 need, u16 *size);   /* kern.c              */
u32  file_size(const char *path);
void dev_name(u16 seg, const char *path);
void dev_link(u32 first, u16 seg, u16 last_off);
void buffers_set(unsigned n);
u16  mem_alloc_top(u16 paras);
u16  mem_alloc_prog(u16 need, u16 want, u16 owner, u16 *big);
unsigned read_file(const char *path, u16 seg, unsigned max);  /* exec.c */
unsigned load_ovl(const char *path, u16 seg);

/* dosint.c */
extern struct frame __far *user_frame;
void net_fn(struct frame __far *f);
void net_sync(void);
int  net_drive(unsigned d);
struct frame __far *int2f12_c(struct frame __far *f);
struct frame __far *int25_c(struct frame __far *f);
struct frame __far *int26_c(struct frame __far *f);
void abs7305(struct frame __far *f);
void dlock_fn(struct frame __far *f, unsigned d);
void dlock_end(u16 psp);

/* rdr.c: Netzlaufwerke eines Redirectors in der Box */
extern u8 rdr_d;
int  rdr_drive(unsigned d);
unsigned rdr_root(const char *p);
int box_redir(void);
void net_crit(void);
void net_end(int keep);
unsigned rdr_path(unsigned fn, const char *p1, const char *p2, u16 w, struct rregs *r);
unsigned rdr_find(int first, const char *p, unsigned attr, u16 dseg, u16 doff);
unsigned rdr_open(int s, const char *p, unsigned mode, unsigned act,
                  unsigned attr, unsigned *res);
unsigned rdr_rw(struct sft *f, int wr, u16 seg, u16 off, unsigned n, unsigned *cnt);
void rdr_close(struct sft *f);
unsigned rdr_seekend(struct sft *f, u32 off, u32 *pos);
unsigned rdr_lock(struct sft *f, unsigned un, u32 pos, u32 len);
unsigned rdr_space(unsigned d, struct rregs *r);
#define IS_UNC(p)   ((p)[0] == '\\' && (p)[1] == '\\')
/* Pfad fuer den Redirector der Box: UNC oder Laufwerk, das er eingehaengt
   hat (IFSHLP laesst die CDS wie MS-DOS bei "X:\", canon8 in Grossbuchstaben) */
#define RDR_PATH(p) (IS_UNC(p) || ((p)[1] == ':' && rdr_drive((unsigned)((p)[0] - 'A'))))

/* lfn.c */
void lfn_fn(struct frame __far *f);
void lfn_fclus(struct frame __far *f);
void lfn_end(u16 psp);
int  lfn_canon(const char __far *in, char *out);

/* exec.c */
struct frame __far *exec_fn(struct frame __far *f);
struct frame __far *term(struct frame __far *f, unsigned type, unsigned rc, u16 keep);
extern u16 ret_code;
u16 load_shell(const char *path);
struct frame __far *cc_frame(struct frame __far *f);
u8  *lol_ptr(void);
void start_frame(u16 ss, u16 sp);

#endif
