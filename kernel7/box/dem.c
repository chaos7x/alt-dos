/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: das DEM der 6.x (kernel/dem.c), unveraendert, als Teil
 * eines Programms. Statt im Kernel laeuft es hier in Ring 3; was es dort vom
 * Kernel bekommt, steht in diesem Kopf und in box/files.c.
 *
 * Ein "Selektor" ist hier eine Adresse: KDATA = 0 (Zeiger gelten, wie sie sind),
 * RWIN_SEL = der Paragraph, den bp() zuletzt eingestellt hat. */
#include "../../include/fapi_abi.h"
#include "../../include/natapi.h"
#include "../../include/fapi_err.h"
#include "../../include/dem.h"

void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
extern unsigned char *volatile box_mem;

/* Koepfe des Kernels der 6.x, die es hier nicht gibt */
#define K2_H
#define V86INT_H
#define IFS_H
#define TASK_H
#define DEMBOX_H
#define __far
#define __near
#define KDATA           0
#define DMABUF          ((unsigned)dem_sec)
#define MK_FP(s, o)     ((void *)((unsigned)(s) + (unsigned)(o)))
#define NBOX            1
#define FAILED(r)       ((r) >= FAPI_ERR_FIRST)
#define UFS_LPT         0x80
struct ctxblk { void *p; unsigned n; };
extern unsigned char dem_sec[2048];
static unsigned rwin;
#define RWIN_SEL(t)     rwin

static unsigned char *bp(int t, unsigned seg, unsigned off)
{
    (void)t;
    rwin = (unsigned)box_mem + (seg << 4);
    return (unsigned char *)rwin + off;
}
static void w16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void w32(unsigned char *p, unsigned long v) { w16(p, (unsigned)v); w16(p + 2, (unsigned)(v >> 16)); }

#define E_NOFILE    2
#define E_NOPATH    3
#define E_DENIED    5
#define E_HANDLE    6
#define E_NOMORE    18
#define E_WP        19
#define E_NOTREADY  21
#define E_SHARE     32
#define E_LOCK      0x21
#define E_SHTAB     0x24
#define E_EXISTS    80

static struct { unsigned char lfn; } task[1];
extern unsigned char box_noshare;
static unsigned v86_noshare(int t) { (void)t; return box_noshare; }
static unsigned char seg0[4096];
static unsigned kseg_alloc(unsigned long n) { return n <= sizeof seg0 ? (unsigned)seg0 : 0; }
static int kseg_tab(unsigned *s, unsigned long n) { return (*s = kseg_alloc(n)) != 0; }
unsigned long cd_size(int d);
int current;                            /* eine Box je Programm */
int dem_lfn(void) { return task[0].lfn; }

#include "../../kernel/dem.c"

/* Handle des DOS -> eigenes, FFFFh = keins */
unsigned dem_host(unsigned long h)
{
    const struct shent *e;
    return dh(0, h, (void *)&e);
}
