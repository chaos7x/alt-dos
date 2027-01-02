/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - Dateisystem in Ring 3 (KTEXT4): ein Laufwerk, dessen
 * Operationen ein Programm erledigt (Vorbild FUSE unter Linux; erster
 * Nutzer: SMBCLI --serve fuer NET USE).
 *
 * Das Programm meldet ein Laufwerk an (FAPI_UFS UFS_REG) und holt dann in
 * einer Schleife Auftraege (UFS_GET, wartet) und gibt Antworten (UFS_PUT).
 * Jede IFS-Operation auf dem Laufwerk (ufs_driver) legt einen Auftrag in
 * den Platz des Laufwerks - ein Kernelsegment mit Kopf (struct
 * fapi_ufsreq) und bis UFS_DATA Byte Daten -, weckt den Dienst und
 * schlaeft, bis die Antwort da ist. Waehrend des Wartens gibt der Task die
 * Kernelsperre ab (may_rel wie im Treiber); die Laufwerkssperre haelt er,
 * also hat jedes Laufwerk hoechstens einen Auftrag. Der Dienst braucht die
 * Kernelsperre nie (FAPI_UFS und FAPI_NET laufen ohne). Endet der Dienst,
 * scheitert ein wartender Auftrag, das Laufwerk verschwindet (vol_drop).
 *
 * Netzdrucker (NET USE LPT1: \\server\drucker): ein Platz mit drive =
 * UFS_LPT + n hat kein Laufwerk; kernel.c leitet Schreiben auf LPTn/PRN
 * hierher (ufs_lpt_write) und meldet das Schliessen eines Handles
 * (ufs_lpt_close). Den Auftrag beim Server legt der Dienst an, beendet
 * ihn beim Schliessen oder - fuer DOS-Programme, deren Handle offen
 * bleibt - nach einer Frist ohne Daten (UFS_GETT).
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */

#define US_IDLE     0
#define US_POSTED   1                   /* wartet auf UFS_GET             */
#define US_BUSY     2                   /* beim Dienst                    */
#define US_DONE     3
#define EV_CL(i)    (0x55460000UL + (i))
#define EV_SV(i)    (0x55460100UL + (i))
#define DOFF        1024                /* Daten im Segment               */
#define TMO         3000                /* 30 s                           */

extern int current;
unsigned __far kf_ufs_block(unsigned long id, unsigned t);  /* kernel.c */
unsigned __far kf_proc_run(unsigned long id);
extern volatile signed char run_pref;  /* kernel.c                       */
void __far kf_kseg_free(unsigned sel);
unsigned __far kf_drv_busy(int d);
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);

struct uslot ufs_slot[NUFS] = { { -1 }, { -1 }, { -1 }, { -1 } };

#define LZ_PEND 1                       /* Dienst hat Daten angenommen, die
                                           noch nicht geschrieben sind    */
#define LZ_CAN  2                       /* er kennt UFSOP_SYNC            */

#define RQ(i)   ((struct fapi_ufsreq __far *)MK_FP(ufs_slot[i].sel, 0))

/* Vorauslesen (6.10): Programme lesen meist in kleinen Stuecken (COPY 4 KB),
   jedes kostete einen Auftrag und eine Laufzeit im Netz. Wer fortlaufend
   liest, bekommt den Rest eines vollen Auftrags aus dem Datenteil des
   Platzes. Gilt nur fuer genau die naechste Stelle, hoechstens 1 s und nur,
   bis ein anderer Auftrag kommt. Liegt im Segment hinter dem Auftrag. */
#define RA_AT   960
#define RA_TTL  100
struct ufs_ra {
    unsigned long h, pos, next, t;      /* Datei, Anfang, naechste Stelle */
    unsigned      len;                  /* Byte ab DOFF, 0 = nichts       */
    unsigned      hi;                   /* Stelle / 4 GB (6.10)           */
};
#define RA(i)   ((struct ufs_ra __far *)MK_FP(ufs_slot[i].sel, RA_AT))

static int slot_of(int d)
{
    int i;
    for (i = 0; i < NUFS; i++)
        if (ufs_slot[i].task >= 0 && ufs_slot[i].drive == d)
            return i;
    return -1;
}

static void fstr(char __far *d, const char *s, unsigned max)
{
    unsigned i;
    for (i = 0; s && s[i] && i < max - 1; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* Auftrag vorbereiten (Kopf leeren, op, Pfad) */
static struct fapi_ufsreq __far *rq_new(int i, unsigned op, const char *path)
{
    struct fapi_ufsreq __far *r = RQ(i);
    unsigned char __far *p = (unsigned char __far *)r;
    unsigned k;
    for (k = 0; k < sizeof(*r); k++)
        p[k] = 0;
    r->op = op;
    RA(i)->len = 0;
    if (op != UFSOP_READ)               /* Handles beginnen bei 1         */
        RA(i)->h = 0;
    fstr(r->path, path, sizeof(r->path));
    return r;
}

/* PROCFS FS\\CIFS: beantworteten Auftrag zaehlen */
static void ufs_stat(int i, unsigned long t0)
{
    struct kufs __far *k = &KST->ufs[i];
    struct fapi_ufsreq __far *r = RQ(i);
    if (r->op >= KUFS_OP)
        return;
    k->op[r->op]++;
    if (r->status)
        k->bad[r->op]++;
    else if (r->op == UFSOP_READ)
        k->rd += r->len;
    else if (r->op == UFSOP_WRITE)
        k->wr += r->len;
    t0 = get_ticks() - t0;
    k->tk += t0;
    if (t0 > k->max)
        k->max = (unsigned)t0;
}

/* Auftrag abschicken und warten -> status (IFS_ERR bei Abbruch) */
static int rq_go(int i)
{
    struct uslot *u = &ufs_slot[i];
    unsigned f;
    unsigned long t0 = get_ticks();
    if (u->task < 0 || u->quit)
        return IFS_ERR;
    u->seq++;
    RQ(i)->seq = u->seq;
    RQ(i)->status = IFS_ERR;
    u->state = US_POSTED;
    kf_proc_run(EV_SV(i));
    run_pref = u->task;                 /* auch wenn er noch am vorigen Auftrag
                                           war: sonst kam erst dran, wer
                                           rechnet, und jeder Auftrag
                                           wartete auf den naechsten Takt  */
    for (;;) {
        f = irq_off();
        if (u->state == US_DONE || u->task < 0) {
            irq_restore(f);
            break;
        }
        if (kf_ufs_block(EV_CL(i), TMO)) {      /* Frist um              */
            u->state = US_IDLE;
            return IFS_ERR;
        }
    }
    if (u->task < 0) {
        u->state = US_IDLE;
        return IFS_ERR;
    }
    u->state = US_IDLE;
    if (kst_sel)
        ufs_stat(i, t0);
    return RQ(i)->status;
}

/* ---- IFS-Treiber -------------------------------------------------------- */
static int __far u_mount(int d)
{
    return slot_of(d) < 0 ? -1 : 0;
}

static int __far u_open(int d, const char *path, struct ifs_file __far *f)
{
    int i = slot_of(d), r;
    if (i < 0)
        return -1;
    rq_new(i, UFSOP_OPEN, path)->mask = ifs_share;
    if ((r = rq_go(i)) != 0)
        return r < 0 ? r : -1;
    f->drive = (unsigned char)d;
    f->first = RQ(i)->h;
    f->size = RQ(i)->size;
    f->attr = (unsigned char)RQ(i)->attr;
    f->cache_clus = 0;                  /* ab 4 GB: s. oflist.c           */
    f->cache_pos = f->size == 0xFFFFFFFFUL ? RQ(i)->n & 0xFF : 0;
    f->dir_clus = RQ(i)->pos;
    return 0;
}

static int __far u_create(int d, const char *path, struct ifs_file __far *f)
{
    int i = slot_of(d), r;
    if (i < 0)
        return IFS_ERR;
    rq_new(i, UFSOP_CREATE, path)->mask = ifs_share;
    fstr(RQ(i)->path2, ifs_orig, sizeof(RQ(i)->path2));
    if ((r = rq_go(i)) != 0)
        return r;
    f->drive = (unsigned char)d;
    f->first = RQ(i)->h;
    f->size = 0;
    f->attr = 0;
    f->cache_clus = f->cache_pos = 0;
    return 0;
}

static int __far u_read(struct ifs_file __far *f, unsigned long pos,
                        unsigned sel, unsigned off, unsigned len)
{
    int i = slot_of(f->drive), r;
    unsigned done = 0, n, got, at, w, hi = (unsigned)f->cache_clus;
    unsigned long p;
    struct ufs_ra __far *a;
    if (i < 0)
        return -1;
    while (done < len) {
        n = len - done > UFS_DATA ? UFS_DATA : len - done;
        p = pos + done;
        a = RA(i);
        w = n;
        at = 0;
        if (a->h == f->first && a->next == p && a->hi == hi) {
            if (a->len && p - a->pos < a->len && get_ticks() - a->t < RA_TTL) {
                at = (unsigned)(p - a->pos);
                got = a->len - at;
                if (got > n)
                    got = n;
                n = got;                /* der Rest kommt im naechsten    */
                if (kst_sel)
                    KST->ufs[i].hit++;
                goto have;
            }
            w = UFS_DATA;
        }
        rq_new(i, UFSOP_READ, 0);
        RQ(i)->h = f->first;
        RQ(i)->pos = p;
        RQ(i)->n = hi;
        RQ(i)->len = w;
        if ((r = rq_go(i)) != 0)
            return done ? (int)done : (r == IFS_LOCKED ? r : -1);
        got = RQ(i)->len > w ? w : RQ(i)->len;
        a->h = f->first;
        a->pos = p;
        a->hi = hi;
        a->len = got;
        a->t = get_ticks();
        if (got > n)
            got = n;
    have:
        if (got)
            far_copy(sel, off + done, ufs_slot[i].sel, DOFF + at, got);
        done += got;
        a->next = p + got;
        if (got < n)
            break;
    }
    return (int)done;
}

static int __far u_write(struct ifs_file __far *f, unsigned long pos,
                         unsigned sel, unsigned off, unsigned len)
{
    int i = slot_of(f->drive), r;
    unsigned done = 0, n;
    if (i < 0)
        return IFS_ERR;
    if (pos + len < pos)                /* ueber 4 GB wird nicht geschrieben */
        return IFS_FULL;
    while (done < len) {
        n = len - done > UFS_DATA ? UFS_DATA : len - done;
        rq_new(i, UFSOP_WRITE, 0);
        RQ(i)->h = f->first;
        RQ(i)->pos = pos + done;
        RQ(i)->len = n;
        far_copy(ufs_slot[i].sel, DOFF, sel, off + done, n);
        if ((r = rq_go(i)) != 0)
            return done ? (int)done : r;
        done += RQ(i)->len > n ? n : RQ(i)->len;
        if (RQ(i)->len < n)
            break;
    }
    if (pos + done > f->size)
        f->size = pos + done;
    return (int)done;
}

static int __far u_close(struct ifs_file __far *f)
{
    int i = slot_of(f->drive), k;
    struct fapi_ufsreq __far *r;
    if (i < 0)
        return 0;
    r = rq_new(i, UFSOP_CLOSE, 0);
    r->h = f->first;
    if (f->flags & IFS_F_ATTR) {
        r->mask |= 1;
        r->attr = f->attr;
    }
    if (f->flags & IFS_F_TIME) {
        r->mask |= 2;
        r->date = (unsigned)(f->fsdata >> 16);
        r->time = (unsigned)f->fsdata;
    }
    k = rq_go(i);
    if (ufs_slot[i].sel && (RQ(i)->mask & UFS_LOST))    /* auch wer nicht */
        werr_net(f->drive);             /* nachsieht, soll es erfahren;
                                           sel = 0: Dienst inzwischen weg */
    if (!k)
        return 0;
    return k == IFS_ERR && (f->flags & IFS_F_WRITE) ? IFS_WERR : k < 0 ? k : IFS_ERR;
}

/* DosBufReset: was der Dienst angenommen hat, zum Server */
int __far ufs_sync(struct ifs_file __far *f)
{
    int i = slot_of(f->drive);
    if (i < 0)
        return IFS_ERR;
    if (!(ufs_slot[i].lazy & LZ_CAN))
        return 0;
    kf_vol_lock(f->drive);
    rq_new(i, UFSOP_SYNC, 0)->h = f->first;
    return rq_go(i);
}

static int __far u_readdir(int d, const char *dir, unsigned n, struct ifs_dirent *e)
{
    int i = slot_of(d);
    if (i < 0)
        return -1;
    rq_new(i, UFSOP_READDIR, dir);
    RQ(i)->n = n;
    if (rq_go(i) != 0)
        return -1;
    far_copy(KDATA, (unsigned)e, ufs_slot[i].sel, DOFF, sizeof(*e));
    return 0;
}

static int __far u_isdir(int d, const char *path)
{
    int i = slot_of(d);
    if (i < 0)
        return 0;
    if (!path[0] || (path[0] == '\\' && !path[1]))
        return 1;
    rq_new(i, UFSOP_STAT, path);
    return rq_go(i) == 0 && (RQ(i)->attr & ATTR_DIR);
}

static int simple(int d, unsigned op, const char *path, const char *p2)
{
    int i = slot_of(d);
    if (i < 0)
        return IFS_ERR;
    rq_new(i, op, path);
    if (p2)
        fstr(RQ(i)->path2, p2, sizeof(RQ(i)->path2));
    return rq_go(i);
}

static int __far u_remove(int d, const char *path) { return simple(d, UFSOP_REMOVE, path, 0); }
static int __far u_mkdir(int d, const char *path) { return simple(d, UFSOP_MKDIR, path, ifs_orig); }
static int __far u_rmdir(int d, const char *path) { return simple(d, UFSOP_RMDIR, path, 0); }

static int __far u_move(int d, const char *from, const char *to)
{
    int i = slot_of(d), r;
    unsigned k;
    if (i < 0)
        return IFS_ERR;
    rq_new(i, UFSOP_MOVE, from);
    fstr(RQ(i)->path2, to, sizeof(RQ(i)->path2));
    for (k = 0; RQ(i)->path2[k]; k++)
        ;
    if (ifs_orig[0] && k + 1 < sizeof(RQ(i)->path2))    /* Originalname dahinter */
        fstr(RQ(i)->path2 + k + 1, ifs_orig, sizeof(RQ(i)->path2) - k - 1);
    r = rq_go(i);
    return r;
}

static int __far u_space(int d, unsigned long *r)
{
    int i = slot_of(d);
    if (i < 0)
        return IFS_ERR;
    rq_new(i, UFSOP_SPACE, 0);
    if (rq_go(i))
        return IFS_ERR;
    r[0] = RQ(i)->pos;
    r[1] = RQ(i)->size ? RQ(i)->size : r[0] >> 10;  /* alter Dienst: aus Bytes */
    return 0;
}

static int __far u_setinfo(int d, const char *path, unsigned mask, unsigned attr,
                           unsigned date, unsigned time)
{
    int i = slot_of(d);
    struct fapi_ufsreq __far *r;
    if (i < 0)
        return IFS_ERR;
    r = rq_new(i, UFSOP_SETINFO, path);
    r->mask = mask;
    r->attr = attr;
    r->date = date;
    r->time = time;
    return rq_go(i);
}

static int __far u_label(int d, char *lbl, unsigned long *serial, const char *nl)
{
    int i = slot_of(d);
    unsigned k;
    if (serial)
        *serial = 0;
    if (i < 0 || nl)
        return IFS_ERR;
    rq_new(i, UFSOP_LABEL, 0);
    if (rq_go(i))
        return IFS_ERR;
    far_copy(KDATA, (unsigned)lbl, ufs_slot[i].sel, DOFF, 12);
    for (k = 0; k < 12 && lbl[k]; k++)
        ;
    lbl[k < 12 ? k : 11] = 0;
    return 0;
}

static int __far u_namepath(int d, const char *path, char *out, int shortn)
{
    int i = slot_of(d);
    if (i < 0)
        return -1;
    rq_new(i, UFSOP_NAMEPATH, path);
    RQ(i)->shortn = (unsigned)shortn;
    if (rq_go(i))
        return -1;
    far_copy(KDATA, (unsigned)out, ufs_slot[i].sel, DOFF, IFS_PATHLEN);
    out[IFS_PATHLEN - 1] = 0;
    return 0;
}

static int __far u_trunc(struct ifs_file __far *f, unsigned long size)
{
    int i = slot_of(f->drive);
    if (i < 0)
        return IFS_ERR;
    rq_new(i, UFSOP_TRUNC, 0);
    RQ(i)->h = f->first;
    RQ(i)->size = size;
    if (rq_go(i))
        return IFS_ERR;
    f->size = size;
    f->cache_pos = 0;
    return 0;
}

/* Bereichssperre beim Server (FAPI_FILELOCK); lokale Laufwerke: 0 */
int __far ufs_lock(struct ifs_file __far *f, struct fapi_lock __far *l)
{
    int i = slot_of(f->drive);
    if (i < 0)
        return 0;
    kf_vol_lock(f->drive);              /* nur ein Auftrag zur Zeit       */
    rq_new(i, UFSOP_LOCK, 0);
    RQ(i)->h = f->first;
    RQ(i)->pos = l->ofs;
    RQ(i)->size = l->len;
    RQ(i)->mask = l->flags;
    return rq_go(i);
}

struct ifs_driver ufs_driver = {
    "SMB", u_mount, u_open, u_read, u_readdir, u_isdir, u_create, u_write,
    u_close, u_remove, u_mkdir, u_rmdir, u_move, u_space, u_setinfo, u_label,
    u_namepath, u_trunc
};

/* Ziel eines NET-USE-Platzes (Laufwerk d oder UFS_LPT + n) nach out
   (\\server\freigabe, bis max - 1 Zeichen) -> 0, kein solcher Platz -1.
   Fuer die Redirector-Antworten der DOS-Box (5F02h, dem.c) */
int __far ufs_unc(int d, char *out, unsigned max)
{
    int i = slot_of(d);
    unsigned n;
    if (i < 0 || !max)
        return -1;
    for (n = 0; n < max - 1 && ufs_slot[i].name[n]; n++)
        out[n] = ufs_slot[i].name[n];
    out[n] = 0;
    return 0;
}

/* ---- Netzdrucker (LPTn umgeleitet) -------------------------------------- */
/* LPTn (0-2) an einen Dienst umgeleitet? -> 1 */
int __far ufs_lpt(int n)
{
    return slot_of(UFS_LPT + n) >= 0;
}

/* Platz fuer einen Auftrag: andere Handles auf demselben Drucker warten,
   bis der laufende Auftrag beantwortet ist -> Platz oder -1 */
static int lpt_slot(int n)
{
    int i;
    while ((i = slot_of(UFS_LPT + n)) >= 0 && ufs_slot[i].state != US_IDLE)
        kf_ufs_block(EV_CL(i), 5);
    return i;
}

/* Daten des Handles key (Dateitabelle + 1) an den Drucker -> Bytes, -1 */
int __far ufs_lpt_write(int n, unsigned key, unsigned sel, unsigned off, unsigned len)
{
    unsigned done = 0, k;
    int i;
    while (done < len) {
        if ((i = lpt_slot(n)) < 0)
            return done ? (int)done : -1;
        k = len - done > UFS_DATA ? UFS_DATA : len - done;
        rq_new(i, UFSOP_WRITE, 0);
        RQ(i)->h = key;
        RQ(i)->len = k;
        far_copy(ufs_slot[i].sel, DOFF, sel, off + done, k);
        if (rq_go(i) != 0)
            return done ? (int)done : -1;
        done += RQ(i)->len > k ? k : RQ(i)->len;
        if (RQ(i)->len < k)
            break;
    }
    return (int)done;
}

/* Handle key geschlossen: Auftrag beim Server beenden */
void __far ufs_lpt_close(int n, unsigned key)
{
    int i = lpt_slot(n);
    if (i < 0)
        return;
    rq_new(i, UFSOP_CLOSE, 0)->h = key;
    rq_go(i);
}

/* ---- FAPI_UFS (Dienst und NET USE) -------------------------------------- */
static int free_blk(void)
{
    int b;
    for (b = 2; b < nblk && blk[b].bsize; b++)
        ;
    if (b >= NBLK)
        return -1;
    if (b == nblk)
        nblk++;
    blk[b].drv = DRV_UFS;
    blk[b].bsize = 512;
    blk[b].blocks = 0;                  /* blk_read/blk_write: Fehler     */
    blk[b].rem = blk[b].grp = 0;
    return b;
}

static void slot_free(int i)
{
    struct uslot *u = &ufs_slot[i];
    unsigned f;
    if (u->task < 0)
        return;
    if (!(u->drive & UFS_LPT)) {
        if (u->lazy & LZ_PEND)          /* Dienst abgebrochen             */
            werr_net(u->drive);
        if (vol[u->drive].drv == &ufs_driver)
            vol_drop(u->drive);
        blk[u->blk].bsize = 0;
        blk[u->blk].drv = NDRV;
    }
    if (u->sel)
        kf_kseg_free(u->sel);
    f = irq_off();
    u->task = -1;
    u->sel = 0;
    irq_restore(f);
    kf_proc_run(EV_CL(i));              /* wartender Auftrag scheitert   */
}

/* task_end (kernel.c): Dienst weg -> Laufwerk weg */
void __far ufs_task_end(int t)
{
    int i;
    for (i = 0; i < NUFS; i++)
        if (ufs_slot[i].task == t)
            slot_free(i);
}

unsigned __far ufs_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    static struct fapi_ufsreg rg;
    struct uslot *u;
    int i, d, b;
    unsigned f, n, tmo;
    unsigned long t0 = 0;

    switch (a1) {
    case UFS_REG:
        if (!kf_user_ok(usel, a2, sizeof(rg), 0))
            return FAPI_ERROR;
        far_copy(KDATA, (unsigned)&rg, usel, a2, sizeof(rg));
        d = rg.drive;
        if (d >= UFS_LPT ? d > UFS_LPT + 2 || slot_of(d) >= 0 :
            d < 2 || d >= NDRIVE || vol[d].used || vol[d].present || slot_of(d) >= 0)
            return FAPI_ERR_EXIST;
        for (i = 0; i < NUFS && ufs_slot[i].task >= 0; i++)
            ;
        if (i == NUFS)
            return FAPI_ERR_FULL;
        u = &ufs_slot[i];
        if (kst_sel)                    /* Zaehler gelten je Sitzung      */
            for (n = 0; n < sizeof(struct kufs); n++)
                ((char __far *)&KST->ufs[i])[n] = 0;
        if (d >= UFS_LPT) {                 /* Drucker: kein Laufwerk     */
            if (!(u->sel = kseg_alloc(DOFF + UFS_DATA)))
                return FAPI_ERR_FULL;
            u->blk = 0;
            u->drive = (unsigned char)d;
            u->state = US_IDLE;
            u->quit = 0;
            u->lazy = 0;
            u->seq = 0;
            for (n = 0; n < sizeof(u->name) - 1 && rg.name[n]; n++)
                u->name[n] = rg.name[n];
            u->name[n] = 0;
            u->task = (signed char)current;
            return 0;
        }
        if ((b = free_blk()) < 0)
            return FAPI_ERR_FULL;
        if (!(u->sel = kseg_alloc(DOFF + UFS_DATA))) {
            blk[b].bsize = 0;
            blk[b].drv = NDRV;
            return FAPI_ERR_FULL;
        }
        u->blk = (unsigned char)b;
        u->drive = (unsigned char)d;
        u->state = US_IDLE;
        u->quit = 0;
        u->lazy = 0;
        u->seq = 0;
        for (n = 0; n < sizeof(u->name) - 1 && rg.name[n]; n++)
            u->name[n] = rg.name[n];
        u->name[n] = 0;
        u->task = (signed char)current;
        vol[d].blk = b;
        vol[d].start = 0;
        vol[d].drv = &ufs_driver;
        vol[d].mod = -1;
        vol[d].locked = 0;
        vol[d].present = 1;
        vol[d].used = 1;
        return 0;

    case UFS_GET:                       /* Dienst holt den naechsten Auftrag */
    case UFS_GETT:                      /* ... hoechstens rq.n Sekunden   */
        for (i = 0; i < NUFS && ufs_slot[i].task != current; i++)
            ;
        if (i == NUFS || !kf_user_ok(usel, a2, sizeof(struct fapi_ufsreq), 1) ||
            !kf_user_ok(usel, a3, UFS_DATA, 1))
            return FAPI_ERROR;
        u = &ufs_slot[i];
        tmo = 0;
        if (a1 == UFS_GETT) {
            far_copy(KDATA, (unsigned)&n, usel,
                     a2 + (unsigned)&((struct fapi_ufsreq *)0)->n, 2);
            tmo = (n ? (n > 600 ? 600 : n) : 1) * 100U;
            t0 = get_ticks();
        }
        for (;;) {
            f = irq_off();
            if (u->quit) {
                irq_restore(f);
                rq_new(i, UFSOP_QUIT, 0);
                far_copy(usel, a2, u->sel, 0, sizeof(struct fapi_ufsreq));
                return 0;
            }
            if (u->state == US_POSTED) {
                u->state = US_BUSY;
                irq_restore(f);
                break;
            }
            if (!tmo)
                proc_block(EV_SV(i), 0);    /* kehrt mit STI zurueck      */
            else if (get_ticks() - t0 >= tmo ||
                     proc_block(EV_SV(i), tmo - (unsigned)(get_ticks() - t0))) {
                f = irq_off();
                if (u->state == US_POSTED || u->quit) {
                    irq_restore(f);
                    continue;               /* doch noch etwas gekommen   */
                }
                irq_restore(f);
                u->lazy &= ~LZ_PEND;        /* schreibt er jetzt          */
                rq_new(i, UFSOP_IDLE, 0);
                far_copy(usel, a2, u->sel, 0, sizeof(struct fapi_ufsreq));
                return 0;
            }
        }
        far_copy(usel, a2, u->sel, 0, sizeof(struct fapi_ufsreq));
        if (RQ(i)->op == UFSOP_WRITE)
            far_copy(usel, a3, u->sel, DOFF, RQ(i)->len);
        return 0;

    case UFS_PUT:                       /* Antwort                        */
        for (i = 0; i < NUFS && ufs_slot[i].task != current; i++)
            ;
        if (i == NUFS || !kf_user_ok(usel, a2, sizeof(struct fapi_ufsreq), 0))
            return FAPI_ERROR;
        u = &ufs_slot[i];
        if (u->state != US_BUSY)
            return FAPI_ERROR;
        {
            struct fapi_ufsreq __far *r = RQ(i);
            static struct fapi_ufsreq a;
            far_copy(KDATA, (unsigned)&a, usel, a2, sizeof(a));
            if (a.seq != u->seq)
                return FAPI_ERROR;      /* veraltet (Frist war um)        */
            n = a.len > UFS_DATA ? UFS_DATA : a.len;
            if (n && kf_user_ok(usel, a3, n, 0))
                far_copy(u->sel, DOFF, usel, a3, n);
            r->status = a.status;
            r->len = n;
            r->h = a.h;
            r->pos = a.pos;
            r->size = a.size;
            r->attr = a.attr;
            r->n = a.n;                 /* OPEN: Groesse oben             */
            r->mask = a.mask;
            if (kst_sel && a.shortn) {  /* UFSI_*                         */
                KST->ufs[i].info = a.shortn;
                if (a.shortn & UFSI_RECON)
                    KST->ufs[i].recon++;
            }
            if (r->op == UFSOP_WRITE && (a.mask & UFS_LAZY))
                u->lazy = LZ_PEND | LZ_CAN;
            else
                u->lazy &= ~LZ_PEND;
        }
        f = irq_off();
        u->state = US_DONE;
        irq_restore(f);
        kf_proc_run(EV_CL(i));
        return 0;

    case UFS_DEL:
        if ((i = slot_of(a2)) < 0)
            return FAPI_ERROR;
        if (a2 < UFS_LPT && kf_drv_busy(a2))
            return FAPI_ERR_INUSE;
        ufs_slot[i].quit = 1;
        kf_proc_run(EV_SV(i));
        return 0;

    case UFS_INFO:
        if ((i = slot_of(a2)) < 0 || !kf_user_ok(usel, a3, sizeof(rg), 1))
            return FAPI_ERROR;
        rg.drive = a2;
        rg.task = (unsigned)ufs_slot[i].task;
        for (n = 0; n < sizeof(rg.name); n++)
            rg.name[n] = ufs_slot[i].name[n];
        far_copy(usel, a3, KDATA, (unsigned)&rg, sizeof(rg));
        return 0;
    }
    return FAPI_ERROR;
}
