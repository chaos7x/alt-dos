/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.5 - IPC Stufe 7 (docs/FAPI-IPC.md, KTEXT5): Warten auf Kinder
 * (FAPI_CWAIT 75h, 6.6), Zeitgeber (FAPI
 * 6Eh), Warteschlangen (6Ch) und Prioritaeten (6Dh) wie OS/2 1.x.
 *
 * Laeuft ohne Kernelsperre (fapi_nolock) wie die Semaphoren: Tabellen
 * aendern sich nur zwischen zwei Schlafpunkten und mit gesperrten
 * Interrupts, wo der Takt (tmr_poll aus preempt) mitliest.
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "ipctab.h"
#include "task.h"
#include "k2.h"                         /* KTEXT2: Hilfen ueber Thunks    */

extern int current, task_top;
unsigned __far kf_proc_run(unsigned long id);
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);
unsigned __far kf_sig_waiting(void);
unsigned long __far ipc_ticks(unsigned long ms);
unsigned __far sem_sysref(unsigned long h);
void __far sem_tclear(unsigned ref);
int __far ipc_name(unsigned usel, unsigned off, char *nm, const char __far *pre, unsigned pl);

#define FOREVER     0xFFFFFFFFUL
#define CHUNK       20                  /* Takte je Wartestueck           */

/* ---- Zeitgeber --------------------------------------------------------
   Bei Ablauf wird eine Systemsemaphore freigegeben (DosTimerAsync/
   DosTimerStart von OS/2 1.x nehmen ebenfalls nur Systemsemaphoren - so
   muss der Kernel nie in Speicher eines Programms schreiben, der gerade
   nicht laeuft). Geprueft wird im Takt (preempt) und im Scheduler. */
#define NTMR        16
static struct tmr {
    unsigned char used, proc, gen;
    unsigned      sref;                 /* sem_sysref                     */
    unsigned long due, every;           /* every 0: einmal                */
} tm[NTMR];
static unsigned char tm_n;
static unsigned long tm_next;           /* naechste Faelligkeit           */

/* Wer mit hoeherer Prioritaet geschlafen hat und dessen Zeit um ist, kommt
   gleich beim Takt dran, nicht erst nach der Scheibe des Rechnenden - sonst
   setzte der Ton aus, sobald jemand rechnete (6.10). Gerufen aus preempt,
   BOX_DUE und einmal je Takt beim Ruecksprung aus der FAPI; prio_t = geprueft
   bis zu diesem Takt, prio_skip = der Laufende darf seine Scheibe zu Ende
   bringen (er kam dran, weil er zu lange gewartet hatte). Wer auf eine Sperre
   wartet, bleibt beim alten Weg */
unsigned char prio_t, prio_skip;
int __far prio_due(void)
{
    unsigned long now = get_ticks();
    unsigned char p = task[current].prty;
    struct task *tk = task;
    int t;
    prio_t = (unsigned char)now;
    if (prio_skip)
        return 0;
    for (t = 0; t < task_top; t++, tk++)
        if (tk->prty > p && !tk->want_lock && !tk->wait_k &&
            (tk->state == T_READY ? tk->wake <= now
                                  : tk->state == T_BLOCK && tk->block_until && now >= tk->block_until))
            return 1;
    return 0;
}

void __far tmr_poll(void)
{
    unsigned long now;
    unsigned i, f;
    apm_poll();                         /* Ereignisse des APM-BIOS (apm.c) */
    if (!tm_n)
        return;
    now = get_ticks();
    if (now < tm_next)
        return;
    f = irq_off();
    tm_next = FOREVER;
    for (i = 0; i < NTMR; i++) {
        if (!tm[i].used)
            continue;
        if (now >= tm[i].due) {
            sem_tclear(tm[i].sref);
            if (!tm[i].every) {
                tm[i].used = 0;
                tm_n--;
                continue;
            }
            tm[i].due += tm[i].every;
            if (tm[i].due <= now)           /* lange nicht drangewesen     */
                tm[i].due = now + tm[i].every;
        }
        if (tm[i].due < tm_next)
            tm_next = tm[i].due;
    }
    irq_restore(f);
}

static unsigned tmr_fapi(struct fapi_timer __far *p, unsigned op)
{
    unsigned i, f, r;
    unsigned long t;
    if (op == TIMER_STOP) {
        i = (p->ht & 0xFF) - 1;
        if (i >= NTMR || !tm[i].used || tm[i].gen != (unsigned char)(p->ht >> 8) ||
            tm[i].proc != PR(current))
            return FAPI_ERROR;
        f = irq_off();
        tm[i].used = 0;
        tm_n--;
        irq_restore(f);
        return 0;
    }
    if (op > TIMER_START || p->ms == FOREVER || (r = sem_sysref(p->sem)) == 0xFFFF)
        return FAPI_ERROR;
    for (i = 0; i < NTMR && tm[i].used; i++)
        ;
    if (i == NTMR)
        return FAPI_ERR_FULL;
    t = ipc_ticks(p->ms);
    if (!t)
        t = 1;
    f = irq_off();
    if (!++tm[i].gen)
        tm[i].gen = 1;
    tm[i].proc = PR(current);
    tm[i].sref = r;
    tm[i].every = op == TIMER_START ? t : 0;
    tm[i].due = get_ticks() + t;
    tm[i].used = 1;
    if (!tm_n++ || tm[i].due < tm_next)
        tm_next = tm[i].due;
    irq_restore(f);
    p->ht = (i + 1) | (unsigned)tm[i].gen << 8;
    return 0;
}

/* ---- Warteschlangen ---------------------------------------------------
   Eintraege stehen in Lesereihenfolge (FIFO hinten an, LIFO vorn,
   PRIORITY vor dem ersten niedrigeren) - READ nimmt den ersten, PEEK
   geht der Reihe nach. Die Nummer eines Eintrags (seq) bleibt fest,
   damit READ einen gezeigten Eintrag gezielt holen kann. */
unsigned que_sel;
static char qn_name[FAPI_PATHLEN];      /* nur zwischen Schlafpunkten     */
#define Q(i)        KQUE(i)
#define EV_Q(i)     (0x51554500UL + (i))

/* Eintraege fuer FAPI_CWAIT (unten) hinter den Warteschlangen im selben
   Kernelsegment - DGROUP ist voll, ein eigener Selektor passt nicht */
#define NCW         32
struct cwz {
    unsigned char used, parent;
    unsigned short pid, rcab;
};
#define CWZ(i)      ((struct cwz __far *)MK_FP(que_sel, NQUE * sizeof(struct que) + \
                                           (i) * sizeof(struct cwz)))

/* Segment beim ersten Bedarf anlegen -> 0 = kein Speicher. Kann schlafen:
   vor dem Lesen von Namen rufen */
#define IPC_SZ  ((unsigned long)NQUE * sizeof(struct que) + NCW * sizeof(struct cwz))
static unsigned ipc_seg(void)
{
    return kseg_tab(&que_sel, IPC_SZ);
}

static int q_find(const char *nm)
{
    struct que __far *q;
    unsigned j;
    int i;
    for (i = 0; que_sel && i < NQUE; i++) {
        q = Q(i);
        if (!q->used)
            continue;
        for (j = 0; nm[j] && nm[j] == q->name[j]; j++)
            ;
        if (!nm[j] && !q->name[j])
            return i;
    }
    return -1;
}

/* Kennung -> Platz, -1 = ungueltig */
static int q_look(unsigned hq)
{
    unsigned i = (hq & 0xFF) - 1;
    if (!que_sel || i >= NQUE || !Q(i)->used || Q(i)->gen != (unsigned char)(hq >> 8))
        return -1;
    return (int)i;
}

static void q_drop(int i)
{
    Q(i)->used = 0;
    kf_proc_run(EV_Q(i));               /* Wartende: Kennung ungueltig    */
}

/* Eintrag k nach p kopieren, bei take entfernen */
static void q_get(struct que __far *q, unsigned k, struct fapi_queue __far *p, int take)
{
    struct qe __far *e = &q->e[k];
    p->request = e->req;
    p->len = e->len;
    p->data = e->data;
    p->prty = e->prty;
    p->pid = e->pid;
    p->elem = e->seq;
    if (take) {
        for (; k + 1 < q->n; k++)
            kf_far_copy(FP_SEG(q), FP_OFF(&q->e[k]), FP_SEG(q), FP_OFF(&q->e[k + 1]),
                        sizeof(struct qe));
        q->n--;
    }
}

static unsigned q_read(struct fapi_queue __far *p, int peek)
{
    unsigned long left = p->ms == FOREVER ? FOREVER : ipc_ticks(p->ms), t0, el;
    struct que __far *q;
    unsigned k, f, want = p->elem;
    int i, waited = 0;

    for (;;) {
        f = irq_off();
        if ((i = q_look(p->hq)) < 0 || Q(i)->owner != PR(current)) {
            irq_restore(f);
            return FAPI_ERROR;
        }
        q = Q(i);
        k = 0;
        if (want) {                     /* nach bzw. genau dieser Nummer  */
            for (k = 0; k < q->n && q->e[k].seq != want; k++)
                ;
            if (k < q->n && peek)
                k++;
            else if (k == q->n) {       /* PEEK darauf wartete ewig       */
                irq_restore(f);
                return FAPI_ERROR;      /* gibt es nicht (mehr)           */
            }
        }
        if (k < q->n) {
            q_get(q, k, p, !peek);
            irq_restore(f);
            return 0;
        }
        if (!left) {
            irq_restore(f);
            return waited ? FAPI_ERR_TIMEOUT : FAPI_ERR_AGAIN;
        }
        if (kf_sig_waiting()) {
            irq_restore(f);
            return FAPI_ERR_INTR;
        }
        t0 = get_ticks();
        proc_block(EV_Q(i), left > CHUNK ? CHUNK : (unsigned)left);    /* -> STI */
        waited = 1;
        if (left != FOREVER) {
            el = get_ticks() - t0;
            left = el >= left ? 0 : left - el;
        }
    }
}

static unsigned q_write(struct fapi_queue __far *p)
{
    struct que __far *q;
    unsigned k, j, f;
    int i;
    f = irq_off();
    if ((i = q_look(p->hq)) < 0) {
        irq_restore(f);
        return FAPI_ERROR;
    }
    q = Q(i);
    if (q->n == NQE) {
        irq_restore(f);
        return FAPI_ERR_FULL;
    }
    if (q->order == QUE_LIFO)
        k = 0;
    else if (q->order == QUE_PRIORITY)
        for (k = 0; k < q->n && q->e[k].prty >= (p->prty & 15); k++)
            ;
    else
        k = q->n;
    for (j = q->n; j > k; j--)
        kf_far_copy(FP_SEG(q), FP_OFF(&q->e[j]), FP_SEG(q), FP_OFF(&q->e[j - 1]),
                    sizeof(struct qe));
    q->e[k].req = p->request;
    q->e[k].len = p->len;
    q->e[k].data = p->data;
    q->e[k].prty = (unsigned char)(p->prty & 15);
    q->e[k].pid = PR(current);
    if (!++q->seq)
        q->seq = 1;
    q->e[k].seq = q->seq;
    q->n++;
    irq_restore(f);
    kf_proc_run(EV_Q(i));
    return 0;
}

static unsigned q_open(unsigned usel, unsigned noff, struct fapi_queue __far *p, int create)
{
    static const char pre[] = "\\QUEUES\\";
    struct que __far *q;
    unsigned j;
    int i;
    if (create && !ipc_seg())
        return FAPI_ERR_FULL;
    if (ipc_name(usel, noff, qn_name, pre, 8))
        return FAPI_ERROR;
    i = q_find(qn_name);
    if (create) {
        if (i >= 0)
            return FAPI_ERR_EXIST;
        if (p->order > QUE_PRIORITY)
            return FAPI_ERROR;
        for (i = 0; i < NQUE && Q(i)->used; i++)
            ;
        if (i == NQUE)
            return FAPI_ERR_FULL;
        q = Q(i);
        q->order = p->order;
        q->owner = PR(current);
        q->n = 0;
        q->seq = 0;
        if (!++q->gen)
            q->gen = 1;
        for (j = 0; (q->name[j] = qn_name[j]) != 0; j++)
            ;
        q->used = 1;
    } else if (i < 0)
        return FAPI_ERROR;
    q = Q(i);
    p->hq = (unsigned)(i + 1) | (unsigned)q->gen << 8;
    p->pid = q->owner;
    return 0;
}

static unsigned que_fapi(struct fapi_queue __far *p, unsigned op, unsigned usel, unsigned noff)
{
    int i;
    switch (op) {
    case QUEUE_CREATE:  return q_open(usel, noff, p, 1);
    case QUEUE_OPEN:    return q_open(usel, noff, p, 0);
    case QUEUE_WRITE:   return q_write(p);
    case QUEUE_READ:    return q_read(p, 0);
    case QUEUE_PEEK:    return q_read(p, 1);
    }
    if ((i = q_look(p->hq)) < 0)
        return FAPI_ERROR;
    switch (op) {
    case QUEUE_QUERY:
        return Q(i)->n;
    case QUEUE_PURGE:
        if (Q(i)->owner != PR(current))
            return FAPI_ERROR;
        Q(i)->n = 0;
        return 0;
    case QUEUE_CLOSE:
        if (Q(i)->owner == PR(current))
            q_drop(i);
        return 0;
    }
    return FAPI_ERROR;
}

/* ---- Prioritaeten -----------------------------------------------------
   task.prty = Klasse << 5 | Stufe (0..31); der Scheduler (kernel.c
   sched_in) nimmt den bereiten Task mit dem hoechsten Wert. */
static void pr_set(int t, unsigned cls, int delta)
{
    int lv;
    if (task[t].v86)                    /* DOS-Boxen bleiben normal       */
        return;
    lv = (task[t].prty & 31) + delta;
    if (lv < 0) lv = 0;
    if (lv > 31) lv = 31;
    if (!cls)
        cls = task[t].prty >> 5;
    task[t].prty = (unsigned char)(cls << 5 | lv);
}

static int pr_under(int t, int p)       /* t (Prozess) unter p?           */
{
    int n;
    for (n = 0; t >= 0 && n < NTASK; t = task[t].parent, n++)
        if (t == p)
            return 1;
    return 0;
}

static unsigned prty_fapi(struct fapi_prty __far *p, unsigned op)
{
    int id = p->id == 0xFFFF ? current : (int)p->id, t;
    if (id < 0 || id >= NTASK || task[id].state == T_FREE)
        return FAPI_ERROR;
    if (op == PRTY_GET)
        return (unsigned)(task[id].prty >> 5) << 8 | (task[id].prty & 31);
    if (op != PRTY_SET || p->cls > PRTYC_TIMECRITICAL || p->scope > PRTYS_THREAD ||
        p->delta < -31 || p->delta > 31)
        return FAPI_ERROR;
    if (p->scope == PRTYS_THREAD) {
        pr_set(id, p->cls, p->delta);
        return 0;
    }
    id = PR(id);
    for (t = 0; t < NTASK; t++)
        if (task[t].state != T_FREE &&
            (PR(t) == id || (p->scope == PRTYS_PROCESSTREE && pr_under(PR(t), id))))
            pr_set(t, p->cls, p->delta);
    return 0;
}

/* ---- Eingang ----------------------------------------------------------- */
/* fn = FAPI_QUEUE/PRTY/TIMER, a1 = Unterfunktion, a2 = Struktur, a3 = Name */
/* ---- DosCWait (FAPI_CWAIT, 6.6) ----------------------------------------
   Kinder, die mit EXEC_BG/EXEC_DETACH | EXEC_PID starten (task.bg = 2),
   hinterlassen beim Ende PID und Rueckgabewert in CWZ, bis der
   Elternprozess sie mit FAPI_CWAIT abholt oder selbst endet. */
#define EV_CW(p)    (0x43574100UL + (p))

/* t endet: seine Eintraege verwerfen; p >= 0: Ende fuer p merken */
void __far cw_end(int t, int p, unsigned rcab)
{
    unsigned i, f;
    if (p >= 0 && !que_sel)             /* hier nicht schlafen            */
        que_sel = kseg_alloc(IPC_SZ);
    if (!que_sel)
        return;
    f = irq_off();
    for (i = 0; i < NCW; i++)
        if (CWZ(i)->used && CWZ(i)->parent == (unsigned char)t)
            CWZ(i)->used = 0;
    if (p >= 0) {
        p = PR(p);
        for (i = 0; i < NCW && CWZ(i)->used; i++)
            ;
        if (i < NCW) {                  /* voll: Ergebnis geht verloren   */
            CWZ(i)->used = 1;
            CWZ(i)->parent = (unsigned char)p;
            CWZ(i)->pid = t + 1;
            CWZ(i)->rcab = rcab;
        }
        irq_restore(f);
        kf_proc_run(EV_CW(p));
        return;
    }
    irq_restore(f);
}

static unsigned cw_wait(struct fapi_cwait __far *w, unsigned fl)
{
    unsigned i, f, me = PR(current), live;
    for (;;) {
        f = irq_off();
        for (i = 0; que_sel && i < NCW; i++) {
            struct cwz __far *z = CWZ(i);
            if (z->used && z->parent == (unsigned char)me && (!w->pid || w->pid == z->pid)) {
                z->used = 0;
                w->pid = z->pid;
                w->rcab = z->rcab;
                irq_restore(f);
                return 0;
            }
        }
        for (live = i = 0; i < NTASK && !live; i++)
            live = task[i].state != T_FREE && task[i].proc == (unsigned char)i &&
                   task[i].bg == 2 && task[i].parent >= 0 &&
                   PR(task[i].parent) == (unsigned char)me && (!w->pid || w->pid == i + 1);
        if (!live) {
            irq_restore(f);
            return FAPI_ERROR;          /* ERROR_WAIT_NO_CHILDREN         */
        }
        if (fl & CW_NOWAIT) {
            irq_restore(f);
            return FAPI_ERR_AGAIN;
        }
        if (kf_sig_waiting()) {
            irq_restore(f);
            return FAPI_ERR_INTR;
        }
        proc_block(EV_CW(me), CHUNK);   /* -> STI                         */
    }
}

unsigned __far ipc7_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    unsigned n = fn == FAPI_QUEUE ? sizeof(struct fapi_queue) :
                 fn == FAPI_PRTY ? sizeof(struct fapi_prty) : sizeof(struct fapi_timer);
    if (fn == FAPI_CWAIT)               /* BX = struct, CX = CW_*         */
        return kf_user_ok(usel, a1, sizeof(struct fapi_cwait), 1) ?
               cw_wait(MK_FP(usel, a1), a2) : FAPI_ERROR;
    if (!kf_user_ok(usel, a2, n, 1))
        return FAPI_ERROR;
    if (fn == FAPI_QUEUE)
        return que_fapi(MK_FP(usel, a2), a1, usel, a3);
    if (fn == FAPI_PRTY)
        return prty_fapi(MK_FP(usel, a2), a1);
    return tmr_fapi(MK_FP(usel, a2), a1);
}

/* Prozess endet: seine Zeitgeber und Warteschlangen */
void __far ipc7_end(int t)
{
    unsigned i, f = irq_off();
    for (i = 0; i < NTMR; i++)
        if (tm[i].used && tm[i].proc == (unsigned char)t) {
            tm[i].used = 0;
            tm_n--;
        }
    irq_restore(f);
    for (i = 0; que_sel && i < NQUE; i++)
        if (Q(i)->used && Q(i)->owner == (unsigned char)t)
            q_drop((int)i);
}
