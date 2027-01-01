/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - offene Dateien und aktuelle Verzeichnisse je Prozess
 * (KTEXT4). Eine Abfrage fuer alle: LSOF ueber FAPI_PROC PROC_FILES, im
 * Kernel PROCFS (<Nr>\FD, CWD). Sie liest nur die Tabellen, die es ohnehin
 * gibt, und kostet nichts, solange niemand fragt.
 *
 * Reihenfolge je Prozess: aktuelles Verzeichnis, gemerkte Verzeichnisse
 * anderer Laufwerke, Handles 0-2, eigene und geerbte Handles; zuletzt was
 * dem Kernel gehoert (Auslagerungsdatei, Loop-Abbilder). next zaehlt
 * Prozess * OL_SPAN + Platz.
 */
#include "../include/fapi_abi.h"
#include "k2.h"
#include "ifs.h"
#include "task.h"

int __far hnd_got(int t, unsigned k);           /* shrseg.c              */
const char __far * __far np_nameof(unsigned i); /* npipe.c               */

#define OL_CWD  0
#define OL_DCWD 1
#define NDCWD   4                               /* wie kernel.c dcwd()   */
#define DCWD_SZ (1 + IFS_PATHLEN)
#define OL_STD  (OL_DCWD + NDCWD)
#define OL_OWN  (OL_STD + HBASE)                /* + Eintrag in files[]  */
#define OL_SPAN 256
#if NTASK > 250
#error next in struct fapi_ofile reicht nicht fuer NTASK
#endif
#if NDCWD * DCWD_SZ != TD_PATH - TD_DCWD
#error TD_DCWD passt nicht zu NDCWD/DCWD_SZ
#endif
typedef char ol_chk[OL_OWN + NHBITS * 8 <= OL_SPAN ? 1 : -1];
#if OFK_FILE != OF_FILE || OFK_PIPER != OF_PRD || OFK_PIPEW != OF_PWR || \
    OFK_CON != OF_CON || OFK_DRIVE != OF_DASD || OFK_LPT != OF_LPT || \
    OFK_NUL != OF_NUL || OFK_COM != OF_COM || OFK_SOCK != OF_SOCK || \
    OFK_NPIPE != OF_NPIPE
#error OFK_* und OF_* stimmen nicht ueberein
#endif

static void ol_path(struct fapi_ofile __far *r, const char __far *s)
{
    unsigned i = 0;
    if (s[0] != '\\')                           /* Stamm steht als ""    */
        r->path[i++] = '\\';
    for (; *s && i < sizeof(r->path) - 1; s++)
        r->path[i++] = *s;
    r->path[i] = 0;
}

static void ol_dir(struct fapi_ofile __far *r, unsigned d, const char __far *s)
{
    r->kind = OFK_DIR;
    r->drive = (unsigned char)d;
    ol_path(r, s);
}

#define ISUFS(o) ((o)->kind == OF_FILE && vol[(o)->f.drive].drv == &ufs_driver)

static void ol_file(struct fapi_ofile __far *r, unsigned fd, unsigned k)
{
    struct ofile __far *f = &files[k];
    r->fd = fd;
    r->kind = f->kind;
    r->refs = f->refs;
    r->drive = f->f.drive;
    r->pos = f->pos;
    switch (f->kind) {
    case OF_FILE:
        r->size = f->f.size;
        if (ISUFS(f) && f->f.cache_pos) {       /* ueber 4 GB (ufs.c)     */
            r->rsv = f->posh;
            r->id = (unsigned)f->f.cache_pos;
        }
        if (f->f.flags & IFS_F_WRITE)
            r->flags = OFF_WRITE;
        if (f->path[0])                         /* wird gerade geoeffnet */
            ol_path(r, f->path);
        break;
    case OF_DASD:
        if (f->pipe)
            r->flags = OFF_LOCK;
        if (f->f.attr == DASD_DISK)
            r->flags |= OFF_DISK;
        break;
    case OF_PRD:
    case OF_PWR:
        r->id = f->pipe;
        break;
    case OF_SOCK:
        r->id = (unsigned)f->f.first;
        break;
    case OF_NPIPE:
        r->id = (unsigned)f->f.first & 0xFF;
        if (np_nameof(r->id))
            ol_path(r, np_nameof(r->id));
        if (!f->pipe)
            r->flags = OFF_SERVER;
        break;
    }
}

/* haelt irgendein Prozess Eintrag k (sonst gehoert er dem Kernel)? */
static int ol_used(unsigned k)
{
    int t, i;
    if (files[k].owner >= 0)
        return 1;
    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE || ISTHR(t))
            continue;
        for (i = 0; i < HBASE; i++)
            if (task[t].std[i] == k)
                return 1;
        if (hnd_got(t, k))
            return 1;
    }
    return 0;
}

/* naechster Eintrag ab r->next (0 = von vorn): only = Prozess oder OFL_ALL.
   0 = r gefuellt, FAPI_ERROR = keiner mehr. Unter der Kernelsperre. */
unsigned __far of_list(unsigned only, struct fapi_ofile __far *r)
{
    unsigned n = r->next, t, s, k;
    char __far *p;

    if (only != OFL_ALL && only >= NTASK)
        return FAPI_ERROR;
    if (only != OFL_ALL && n < only * OL_SPAN)
        n = only * OL_SPAN;
    for (; (t = n / OL_SPAN) <= NTASK; n++) {
        if (only != OFL_ALL && t != only)
            break;
        s = n % OL_SPAN;
        r->pid = t < NTASK ? (unsigned char)t : OFL_KERNEL;
        r->fd = OFD_CWD;
        r->flags = r->refs = 0;
        r->id = 0;
        r->pos = r->size = 0;
        r->path[0] = 0;
        if (t == NTASK) {                       /* Kernel                */
            if (s < OL_OWN)
                continue;
            k = s - OL_OWN;
            if (k >= nfiles)
                break;
            if (k == CONS || !files[k].refs || ol_used(k))
                continue;
            ol_file(r, OFD_NONE, k);
        } else {
            if (task[t].state == T_FREE || ISTHR(t) || (s >= OL_OWN && s - OL_OWN >= nfiles)) {
                n |= OL_SPAN - 1;               /* naechster Prozess     */
                continue;
            }
            if (s == OL_CWD)
                ol_dir(r, task[t].drive, TCWD(t));
            else if (s < OL_STD) {
                p = MK_FP(TD_SEL(t), TD_DCWD + (s - OL_DCWD) * DCWD_SZ);
                if (!subst_sel || (unsigned char)p[0] >= NDRIVE ||
                    (unsigned char)p[0] == task[t].drive || !p[1])
                    continue;                   /* Stamm haelt nichts fest */
                r->fd = OFD_DCWD;
                ol_dir(r, (unsigned char)p[0], p + 1);
            } else if (s < OL_OWN)
                ol_file(r, s - OL_STD, task[t].std[s - OL_STD]);
            else {
                k = s - OL_OWN;
                if (k == CONS || !files[k].refs)
                    continue;
                if (files[k].owner == (signed char)t)
                    ol_file(r, k + HBASE, k);
                else if (hnd_got(t, k)) {
                    ol_file(r, k + HBASE, k);
                    r->flags |= OFF_INHERIT;
                } else
                    continue;
            }
        }
        r->next = n + 1;
        return 0;
    }
    return FAPI_ERROR;
}

/* ---- Lesen und Stelle setzen (6.10 aus kernel.c; dort war kein Platz) ----
   Dateien ab 4 GB kennt nur das Netzlaufwerk: f.size ist dann FFFFFFFFh, die
   echte Groesse steht in f.dir_clus (unten) und f.cache_pos (oben, 0 = unter
   4 GB), der obere Teil der Stelle in posh. ufs.c nimmt ihn aus f.cache_clus. */

int __far of_read(int k, unsigned sel, unsigned off, unsigned len)
{
    struct ofile __far *o = &files[k];
    unsigned n;
    int t, done = 0;
    kf_vol_lock(o->f.drive);            /* erst sperren, dann pos lesen:  */
    for (;;) {                          /* s. FAPI_WRITE                  */
        n = len;
        if (ISUFS(o)) {
            o->f.cache_clus = o->posh;
            if (o->f.cache_pos && o->pos + len < o->pos)
                n = 0 - (unsigned)o->pos;       /* bis zur 4-GB-Grenze    */
        }
        t = ifs_read(&o->f, o->pos, sel, off, n);
        if (t < 0)
            return done ? done : t;
        o->pos += t;
        if (t && !o->pos && ISUFS(o) && o->f.cache_pos)
            o->posh++;
        done += t;
        if ((unsigned)t < n || n == len)
            return done;
        len -= n;
        off += n;
    }
}

/* l: zwei unsigned long (unten, oben), sonst eins wie in 5.0 */
unsigned __far of_seek(int k, unsigned usel, unsigned p, unsigned how, int l)
{
    struct ofile __far *o = &files[k];
    unsigned long __far *q = MK_FP(usel, p);
    unsigned long lo = q[0], hi = l ? q[1] : 0, slo, shi = 0, blo = 0, bhi = 0;
    if (o->kind != OF_FILE && o->kind != OF_DASD)
        return FAPI_ERROR;
    slo = o->f.size;
    if (l && ISUFS(o) && o->f.cache_pos) {
        slo = o->f.dir_clus;
        shi = o->f.cache_pos;
    }
    if (how == 1) {                     /* ab hier (DosChgFilePtr, OS/2)  */
        blo = o->pos;
        bhi = o->posh;
        if (!l && bhi)                  /* passt nicht in 32 Bit          */
            return FAPI_ERROR;
    } else if (how == 2 && o->kind == OF_FILE) {
        blo = slo;
        bhi = shi;
    }
    lo += blo;
    if (l)
        hi += bhi + (lo < blo);
    if (hi & 0x80000000UL)
        return FAPI_ERROR;              /* vor dem Anfang                 */
    if (o->kind == OF_DASD) {
        if (hi)
            return FAPI_ERROR;
    } else {
        if (l && !shi && slo == 0xFFFFFFFFUL && (hi || how == 2))
            return FAPI_ERROR;          /* groesser, als es sagen kann    */
        if (hi > shi || (hi == shi && lo > slo)) {
            lo = slo;                   /* keine Loecher; die echte       */
            hi = shi;                   /* Stelle zurueck                 */
        }
    }
    o->pos = lo;
    o->posh = (unsigned char)hi;
    q[0] = lo;
    if (l)
        q[1] = hi;
    return 0;
}
