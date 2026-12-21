/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - NetBIOS der DOS-Boxen: Bruecke zwischen dem Box-Modul
 * VNETBIOS.SYS und dem Dienst NETBIOS.EXE in Ring 3 (KTEXT5, Konzept
 * docs/NETBIOS-BOX.md, Weg A; Muster ufs.c).
 *
 * Das Modul reicht ein NCB der Box weiter (VS_NBQ NBQ_POST: Kopie des
 * NCB, Adresse in der Box). Der Dienst holt Auftraege (FAPI_NBQ NBQ_GET,
 * wartet ohne Kernelsperre), liest und schreibt Puffer der Box selbst
 * (NBQ_XFER, nur in der Box seines Auftrags) und gibt das NCB zurueck
 * (NBQ_DONE): der Kernel schreibt es in die Box und weckt sie, wenn sie
 * mit Warten (NBQ_WAIT) aufgerufen hat. Der Kernel kennt NetBIOS nicht -
 * Namen, Sitzungen und Datagramme sind Sache des Dienstes, damit alles in
 * 7.0 unveraendert weiterlaeuft.
 *
 * Endet eine Box, verwirft der Kernel ihre Auftraege und meldet sie dem
 * Dienst (NBQF_GONE, Namen und Sitzungen freigeben). Endet der Dienst,
 * bekommen alle offenen Auftraege 40h (ungewoehnlicher Netzzustand).
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "../include/vdd.h"
#include "task.h"
#include "k2.h"                         /* KTEXT5, k2.h zuletzt           */

#define NNBQ        32                  /* Auftraege gleichzeitig         */
#define QS_FREE     0
#define QS_POST     1                   /* wartet auf NBQ_GET             */
#define QS_BUSY     2                   /* beim Dienst                    */
#define QS_DONE     3                   /* fertig, Box wartet noch        */
#define QS_CB       4                   /* fertig, POST-Rueckruf faellig  */
#define EV_SV       0x4E420000UL        /* Dienst wartet auf Auftraege    */
#define EV_BX(t)    (0x4E420100UL + (t))  /* Box wartet auf ihren Auftrag */
#define R_NETCOND   0x40

extern int current;
unsigned __far kf_ufs_block(unsigned long id, unsigned t);  /* kernel.c */
unsigned __far kf_proc_run(unsigned long id);
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);
unsigned __far kf_sig_waiting(void);

struct nbq {
    unsigned char st;                   /* QS_*                           */
    unsigned char box;                  /* Task der Box                   */
    unsigned char wait;                 /* Box wartet (NBQ_WAIT)          */
    unsigned char seq;                  /* gegen veraltete id             */
    unsigned long lin;                  /* NCB in der Box                 */
    unsigned      bx;                   /* BX des Aufrufs (ES:BX fuer POST) */
    unsigned char nopost;               /* Programm der Box gewechselt    */
};
unsigned char nbq_cbm;                  /* Boxen mit faelligem POST (v86.c) */
static int svc = -1;                    /* Prozess des Dienstes, -1 keiner */
static unsigned qsel;                   /* Kernelsegment: Tabelle + NCBs  */
static unsigned char gone;              /* Boxen, die endeten (Bitmaske)  */

/* Kernelsegment (DGROUP ist voll): NNBQ Eintraege, dahinter die NCBs */
#define q           ((struct nbq __far *)MK_FP(qsel, 0))
#define QOFF(i)     (NNBQ * sizeof(struct nbq) + (i) * NBQ_NCB)
#define QNCB(i)     ((unsigned char __far *)MK_FP(qsel, QOFF(i)))
#define ID(i)       ((unsigned)(i) | ((unsigned)q[i].seq << 8))

static int slot_of(unsigned id)
{
    unsigned i = id & 0xFF;
    if (!qsel || i >= NNBQ || q[i].st == QS_FREE || q[i].seq != (unsigned char)(id >> 8))
        return -1;
    return (int)i;
}

/* NCB des Auftrags i in die Box zurueckschreiben */
static void put_ncb(int i)
{
    unsigned short w[8];
    if (!k3_on)                         /* ohne Box-Code keine Box mehr   */
        return;
    win_save(w);
    v86_xfer(q[i].box, q[i].lin, qsel, QOFF(i), NBQ_NCB, 0);
    win_restore(w);
}

/* Bit der Box t in nbq_cbm neu setzen */
static void cbm_fix(int t)
{
    unsigned i;
    for (i = 0; i < NNBQ && !(q[i].st == QS_CB && q[i].box == (unsigned char)t); i++)
        ;
    if (i < NNBQ)
        nbq_cbm |= (unsigned char)(1 << t);
    else
        nbq_cbm &= (unsigned char)~(1 << t);
}

/* Auftrag i ist fertig (NCB schon in der Box): Box wecken, POST-Rueckruf
   vormerken (ohne Warten mit NCB_POST) oder freigeben */
static void done(int i)
{
    unsigned char __far *n = QNCB(i);
    if (q[i].wait) {
        q[i].st = QS_DONE;
        kf_proc_run(EV_BX(q[i].box));
    } else if (!q[i].nopost && (n[44] | n[45] | n[46] | n[47])) {
        q[i].st = QS_CB;
        nbq_cbm |= (unsigned char)(1 << q[i].box);
    } else
        q[i].st = QS_FREE;
}

/* Auftrag i mit Rueckgabe r beenden (ohne Dienst): NCB_RETCODE/CPLT */
static void fail(int i, unsigned char r)
{
    QNCB(i)[1] = r;
    QNCB(i)[49] = r;
    put_ncb(i);
    done(i);
}

/* ---- Box-Seite (vdd.c, VS_NBQ, im Zusammenhang der Box) --------------- */
unsigned __far nbq_post(int t, unsigned long lin, unsigned wait, unsigned bx)
{
    unsigned short w[8];
    unsigned i;
    if (svc < 0 || t < 0 || t >= NBOX || !k3_on || lin > 0x10FFF0UL - NBQ_NCB)
        return 0xFFFF;
    for (i = 0; i < NNBQ && q[i].st != QS_FREE; i++)
        ;
    if (i == NNBQ)
        return 0xFFFF;
    win_save(w);
    v86_xfer(t, lin, qsel, QOFF(i), NBQ_NCB, 1);
    win_restore(w);
    q[i].box = (unsigned char)t;
    q[i].lin = lin;
    q[i].wait = (unsigned char)(wait != 0);
    q[i].bx = bx > lin ? 0 : bx;
    q[i].nopost = 0;
    q[i].seq++;
    q[i].st = QS_POST;
    kf_proc_run(EV_SV);
    return ID(i);
}

/* Box wartet auf ihren Auftrag -> NCB_RETCODE (schon in der Box), FFFFh */
unsigned __far nbq_wait(int t, unsigned id)
{
    int i = slot_of(id);
    unsigned f, r;
    if (i < 0 || q[i].box != (unsigned char)t)
        return 0xFFFF;
    for (;;) {
        f = irq_off();
        if (q[i].st == QS_DONE || q[i].st == QS_FREE || q[i].box != (unsigned char)t) {
            irq_restore(f);
            break;
        }
        kf_ufs_block(EV_BX(t), 100);    /* Frist nur zum Nachsehen        */
    }
    if (q[i].st != QS_DONE || q[i].box != (unsigned char)t)
        return 0xFFFF;
    r = QNCB(i)[1];
    q[i].st = QS_FREE;
    return r;
}

/* Box endet: Auftraege verwerfen, Dienst benachrichtigen */
void __far nbq_gone(int t)
{
    unsigned i;
    if (t < 0 || t >= NBOX || !qsel)
        return;
    for (i = 0; i < NNBQ; i++)
        if (q[i].st != QS_FREE && q[i].box == (unsigned char)t)
            q[i].st = QS_FREE;
    nbq_cbm &= (unsigned char)~(1 << t);
    if (svc >= 0) {
        gone |= (unsigned char)(1 << t);
        kf_proc_run(EV_SV);
    }
}

/* neues Programm in der Box: kein POST mehr in den alten Speicher */
void __far nbq_prog(int t)
{
    unsigned i;
    if (t < 0 || t >= NBOX || !qsel)
        return;
    for (i = 0; i < NNBQ; i++)
        if (q[i].st != QS_FREE && q[i].box == (unsigned char)t) {
            q[i].nopost = 1;
            if (q[i].st == QS_CB)
                q[i].st = QS_FREE;
        }
    nbq_cbm &= (unsigned char)~(1 << t);
}

/* POST-Rueckruf der Box t faellig? (v86.c, Box nimmt Rueckrufe an)
   take 0 nachsehen, 1 nehmen -> 0 mit c->cs:ip (POST), es:bx (NCB),
   ax (AL = NCB_RETCODE); VDD_NOTMINE nichts */
unsigned __far nbq_cbq(int t, int take, struct vdd_call *c)
{
    unsigned char __far *n;
    unsigned i;
    if (!qsel || t < 0 || t >= NBOX)
        return VDD_NOTMINE;
    for (i = 0; i < NNBQ && !(q[i].st == QS_CB && q[i].box == (unsigned char)t); i++)
        ;
    if (i == NNBQ) {
        nbq_cbm &= (unsigned char)~(1 << t);
        return VDD_NOTMINE;
    }
    if (!take)
        return 0;
    n = QNCB(i);
    c->ip = n[44] | ((unsigned)n[45] << 8);
    c->cs = n[46] | ((unsigned)n[47] << 8);
    c->bx = q[i].bx;
    c->es = (unsigned)((q[i].lin - q[i].bx) >> 4);
    c->ax = n[1];
    c->cx = c->dx = c->si = c->di = 0;
    q[i].st = QS_FREE;
    cbm_fix(t);
    return 0;
}

/* ---- Dienst ------------------------------------------------------------ */
void __far nbq_task_end(int t)
{
    unsigned i;
    if (!qsel)
        return;
    if (t < NBOX)                       /* Box: ihre Auftraege verwerfen  */
        for (i = 0; i < NNBQ; i++)      /* (der Dienst erfaehrt es ueber  */
            if (q[i].st != QS_FREE && q[i].box == (unsigned char)t)
                q[i].st = QS_FREE;      /*  VNETBIOS.SYS, NBQ_GONE)       */
    if (t < NBOX)
        nbq_cbm &= (unsigned char)~(1 << t);
    if (svc < 0 || (unsigned)t != (unsigned)svc)
        return;                         /* nur mit dem Prozess selbst     */
    svc = -1;
    gone = 0;
    for (i = 0; i < NNBQ; i++)
        if (q[i].st == QS_POST || q[i].st == QS_BUSY)
            fail(i, R_NETCOND);
}

unsigned __far nbq_fapi(unsigned usel, unsigned fn, unsigned p, unsigned dsel)
{
    struct fapi_nbq __far *u = MK_FP(usel, p);
    unsigned short w[8];
    unsigned i, f, tmo, n;
    unsigned long t0;
    int s;

    if (!kf_user_ok(usel, p, sizeof(struct fapi_nbq), 1))
        return FAPI_ERROR;
    if (fn == NBQ_REG) {
        if (svc >= 0)
            return FAPI_ERR_INUSE;
        if (!qsel && !(qsel = kseg_alloc((unsigned long)NNBQ * (sizeof(struct nbq) + NBQ_NCB))))
            return FAPI_ERR_FULL;
        for (i = 0; i < NNBQ; i++)
            q[i].st = QS_FREE;
        gone = 0;
        svc = PR(current);
        return 0;
    }
    if (svc < 0 || PR(current) != (unsigned char)svc)
        return FAPI_ERROR;
    switch (fn) {
    case NBQ_DEL:
        nbq_task_end(svc);
        return 0;
    case NBQ_GET:
        tmo = u->timeout;
        t0 = get_ticks();
        for (;;) {
            f = irq_off();
            if (gone) {                 /* erst die beendeten Boxen       */
                for (i = 0; !(gone & (1 << i)); i++)
                    ;
                gone &= (unsigned char)~(1 << i);
                irq_restore(f);
                u->id = 0xFFFF;
                u->box = i;
                u->flags = NBQF_GONE;
                return 0;
            }
            for (i = 0; i < NNBQ && q[i].st != QS_POST; i++)
                ;
            if (i < NNBQ) {
                q[i].st = QS_BUSY;
                irq_restore(f);
                u->id = ID(i);
                u->box = q[i].box;
                u->flags = q[i].wait ? NBQF_WAIT : 0;
                u->lin = q[i].lin;
                far_copy(usel, p + (unsigned)&((struct fapi_nbq *)0)->ncb,
                         qsel, QOFF(i), NBQ_NCB);
                return 0;
            }
            if (tmo == 0) {
                irq_restore(f);
                return FAPI_ERR_TIMEOUT;
            }
            if (kf_sig_waiting()) {
                irq_restore(f);
                return FAPI_ERR_INTR;
            }
            n = 100;                    /* in Takten (10 ms), hoechstens 1 s */
            if (tmo != 0xFFFF) {
                unsigned long el = get_ticks() - t0, lim = tmo / 10 + 1;
                if (el >= lim) {
                    irq_restore(f);
                    return FAPI_ERR_TIMEOUT;
                }
                if (lim - el < n)
                    n = (unsigned)(lim - el);
            }
            kf_ufs_block(EV_SV, n);
        }
    case NBQ_XFER:
        if ((s = slot_of(u->id)) < 0 || q[s].st != QS_BUSY)
            return FAPI_ERROR;
        n = u->len;
        if (!n)
            return 0;
        if (!k3_on || u->lin >= 0x10FFF0UL || n > (unsigned)(0x10FFF0UL - u->lin) ||
            !kf_user_ok(dsel, u->off, n, u->dir == 0))
            return FAPI_ERROR;
        win_save(w);
        v86_xfer(q[s].box, u->lin, dsel, u->off, n, u->dir == 0);
        win_restore(w);
        return 0;
    case NBQ_DONE:
        if ((s = slot_of(u->id)) < 0 || q[s].st != QS_BUSY)
            return FAPI_ERROR;
        far_copy(qsel, QOFF(s), usel,
                 p + (unsigned)&((struct fapi_nbq *)0)->ncb, NBQ_NCB);
        put_ncb(s);
        done(s);
        return 0;
    }
    return FAPI_ERROR;
}
