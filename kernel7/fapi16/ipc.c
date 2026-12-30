/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16: Threads, Semaphoren, Warteschlangen, gemeinsame Segmente,
 * Zeitgeber und Named Pipes.
 *
 * Regeln wie kernel/sem.c, ipc7.c und shrseg.c der 6.x. Bis auf die Pipes gilt
 * alles nur innerhalb eines Programms: Namen, die ein anderes anlegte, findet es
 * nicht (docs/FAPI16-7X.md).
 *
 * Wer wartet, prueft nach jeder Aenderung neu; geweckt werden alle. Zeitgeber laufen
 * mit, sobald jemand etwas fragt oder wartet: sonst faellt ihr Ablauf nicht auf. */
#include "f16.h"

#define NTHR    32
#define NSEM    32
#define NQUE    16
#define NQE     64
#define NSHR    32
#define NTMR    16
#define NAMELEN 64
#define FOREVER 0xFFFFFFFFu
#define E16     FAPI_ERROR
#define R16(x)  (0xFF00u | (x))         /* FAPI_ERR_* der 6.x */
#define E_EXIST   R16(0xFC)
#define E_FULL    R16(0xFD)
#define E_DENIED  R16(0xFB)
#define E_INUSE   R16(0xFA)
#define E_AGAIN   R16(0xF5)
#define E_TIMEOUT R16(0xF6)
#define E_INTR    R16(0xF1)

static struct sem {
    char name[NAMELEN];
    struct thr *owner;
    u16 opens, cnt;
    u8 gen, set, excl, died;
} *sems;
static struct que {
    char name[NAMELEN];
    u16 n, seq;
    u8 used, gen, order;
    struct { u16 req, len, seq; u32 data; u8 prty; } e[NQE];
} *ques;
static struct shr { char name[NAMELEN]; u32 base, size; u16 refs; } *shrs;
static struct { uint64_t due; u32 every, sem; u8 used, gen; } tmr[NTMR];
static u8 prty[2];                      /* Klasse, Stufe */
static u16 self;

static uint64_t now(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return t;
}

/* Tabelle erst, wenn sie jemand braucht */
static void *tab(void *p, unsigned n)
{
    unsigned a;
    if (!*(void **)p) {
        a = DosAllocMem(n);
        *(void **)p = FAPI_FAILED(a) ? 0 : (void *)a;
    }
    return *(void **)p;
}

/* --- Warten --- */

static void wake(void)
{
    struct thr *t;
    if (multi)
        for (t = thrs; t; t = t->next)
            if (t->state & TS_WAIT)
                nk2(NK_SIGNAL, t->ev, 1);
}
void thr_wake(struct thr *t)
{
    if (t->ev > 0)
        nk2(NK_SIGNAL, t->ev, 1);
}

static void timers(void)
{
    uint64_t t = 0;
    unsigned i;
    for (i = 0; i < NTMR; i++)
        if (tmr[i].used) {
            if (!t)
                t = now();
            if (t < tmr[i].due)
                continue;
            if (sems[tmr[i].sem & 0xFF].gen == tmr[i].sem >> 8) {
                sems[tmr[i].sem & 0xFF].set = 0;
                sems[tmr[i].sem & 0xFF].owner = 0;
                wake();
            }
            if (!tmr[i].every)
                tmr[i].used = 0;
            tmr[i].due += tmr[i].every;
            if (tmr[i].due <= t)
                tmr[i].due = t + tmr[i].every;
        }
}

/* bis sich etwas aendert; end = 0: ohne Frist. 0, E_TIMEOUT, E_INTR */
static unsigned pause(uint64_t end)
{
    struct thr *me = cur;
    int32_t h[2], r;
    uint64_t t = now(), e = end;
    unsigned i, n = 1;

    if (end && t >= end)
        return E_TIMEOUT;
    for (i = 0; i < NTMR; i++)
        if (tmr[i].used && (!e || tmr[i].due < e))
            e = tmr[i].due;
    if (me->ev <= 0)
        me->ev = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    h[0] = me->ev;
    if (me == &thr0 && lib_brk >= 0)
        h[n++] = lib_brk;
    me->state |= TS_WAIT;
    big_unlock();
    r = nk4(NK_WAIT, h, n, NKW_ANY, !e ? NK_FOREVER : e <= t ? 0 :
            e - t > 3600000000u ? 3600000 : (u32)(e - t) / 1000 + 1);
    big_lock();
    cur = me;
    me->state &= ~TS_WAIT;
    if (r == 1)
        lib_brk_call();
    timers();
    return r == 1 || (me == &thr0 && sig_run()) ? E_INTR : 0;
}
static uint64_t until(u32 ms) { return ms == FOREVER ? 0 : now() + (uint64_t)ms * 1000; }

/* Name mit der Vorsilbe, gross; 0 = anders */
static int name(char *d, const char *s, const char *pre)
{
    unsigned i;
    if (!s)
        return 0;
    for (i = 0; i < NAMELEN; i++) {
        d[i] = s[i] == '/' ? '\\' : s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i];
        if (!d[i])
            return i > lib_len(pre);
        if (i < lib_len(pre) && d[i] != pre[i])
            return 0;
    }
    return 0;
}
static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* --- Semaphoren --- */

static u16 *ram(u32 h) { return h >> 16 ? far_ptr(h, 4) : 0; }
static struct sem *sys(u32 h)
{
    struct sem *s;
    if (h >> 16 || !sems || (h & 0xFF) - 1 >= NSEM)
        return 0;
    s = &sems[(h & 0xFF) - 1];
    return s->opens && s->gen == h >> 8 ? s : 0;
}

static unsigned sem_wait(u32 h, u32 ms, int take)
{
    uint64_t end = until(ms);
    struct sem *s;
    unsigned r;
    u16 *p;
    for (;;) {
        p = ram(h);
        s = sys(h);
        if (!p && !s)
            return E16;
        if (p) {
            if (!*p) {
                *p = (u16)take;
                return 0;
            }
        } else if (take && s->owner == cur) {
            s->cnt++;
            return 0;
        } else if (!s->set) {
            if (!take)
                return 0;
            s->set = 1;
            s->owner = cur;
            s->cnt = 1;
            r = s->died;
            s->died = 0;
            return r;
        }
        if (!ms)
            return E_TIMEOUT;
        r = pause(end);
        if (r)
            return r;
    }
}

static unsigned sem_set(u32 h, int on)
{
    u16 *p = ram(h);
    struct sem *s = sys(h);
    if (!p && !s)
        return E16;
    if (p)
        *p = (u16)on;
    else {
        if (s->excl && s->owner && s->owner != cur)
            return E_DENIED;
        if (!on) {
            if (s->owner == cur && s->cnt > 1) {
                s->cnt--;
                return 0;
            }
            s->owner = 0;
            s->cnt = 0;
        }
        s->set = (u8)on;
    }
    if (!on)
        wake();
    return 0;
}

static unsigned sem_open(struct fapi_sem *p, const char *n, int create)
{
    char nm[NAMELEN];
    struct sem *s = 0;
    unsigned i, k = NSEM;
    if (!tab(&sems, NSEM * sizeof *sems))
        return E_FULL;
    if (!name(nm, n, "\\SEM\\"))
        return E16;
    for (i = 0; i < NSEM; i++)
        if (!sems[i].opens)
            k = k == NSEM ? i : k;
        else if (same(sems[i].name, nm))
            s = &sems[i];
    if (create) {
        if (s || k == NSEM)
            return s ? E_EXIST : E_FULL;
        s = &sems[k];
        i = s->gen + 1u;
        memset(s, 0, sizeof *s);
        s->gen = (u8)(i & 0xFF ? i : 1);
        s->excl = p->ms & SEM_EXCL;
        memcpy(s->name, nm, NAMELEN);
    } else if (!s)
        return E16;
    s->opens++;
    p->sem = (u32)s->gen << 8 | (u32)(s - sems + 1);
    return 0;
}

static unsigned sem(unsigned op, u8 *q, const char *n)
{
    struct fapi_sem *p = (struct fapi_sem *)q;
    struct fapi_muxsem *m = (struct fapi_muxsem *)q;
    struct sem *s;
    uint64_t end;
    unsigned i, r;

    switch (op) {
    case SEM_CREATE:
    case SEM_OPEN:
        return sem_open(p, n, op == SEM_CREATE);
    case SEM_CLOSE:
        s = sys(p->sem);
        if (!s)
            return E16;
        if (s->owner == cur && s->opens == 1)
            return E_INUSE;
        s->opens--;
        wake();
        return 0;
    case SEM_SET:
    case SEM_CLEAR:
        return sem_set(p->sem, op == SEM_SET);
    case SEM_SETWAIT:
        r = sem_set(p->sem, 1);
        return r ? r : sem_wait(p->sem, p->ms, 0);
    case SEM_WAIT:
    case SEM_REQUEST:
        return sem_wait(p->sem, p->ms, op == SEM_REQUEST);
    case SEM_MUXWAIT:
        if (!m->n || m->n > FAPI_MUXSEM_MAX)
            return E16;
        end = until(m->ms);
        for (;;) {
            for (i = 0; i < m->n; i++) {
                u16 *w = ram(m->sem[i]);
                s = sys(m->sem[i]);
                if (!w && !s)
                    return E16;
                if (w ? !*w : !s->set) {
                    m->index = (u16)i;
                    return 0;
                }
            }
            r = m->ms ? pause(end) : E_TIMEOUT;
            if (r)
                return r;
        }
    }
    return E16;
}

/* --- Zeitgeber, Vorrang --- */

static unsigned timer(unsigned op, struct fapi_timer *p)
{
    unsigned i = (p->ht & 0xFF) - 1;
    struct sem *s;
    if (op == TIMER_STOP) {
        if (i >= NTMR || !tmr[i].used || tmr[i].gen != p->ht >> 8)
            return E16;
        tmr[i].used = 0;
        return 0;
    }
    s = sys(p->sem);
    if (op > TIMER_START || p->ms == FOREVER || !s)
        return E16;
    for (i = 0; i < NTMR && tmr[i].used; i++)
        ;
    if (i == NTMR)
        return E_FULL;
    if (!++tmr[i].gen)
        tmr[i].gen = 1;
    tmr[i].sem = (u32)(s - sems) | (u32)s->gen << 8;
    tmr[i].every = op == TIMER_START ? (p->ms < 4000000 ? p->ms ? p->ms : 10 : 4000000) * 1000 : 0;
    tmr[i].due = now() + (uint64_t)(p->ms ? p->ms : 10) * 1000;
    tmr[i].used = 1;
    p->ht = (u16)((i + 1) | tmr[i].gen << 8);
    wake();                             /* wer wartet, rechnet seine Frist neu */
    return 0;
}

static unsigned vorrang(unsigned op, struct fapi_prty *p)
{
    int v;
    if (op == PRTY_GET)
        return (unsigned)prty[0] << 8 | prty[1];
    if (op != PRTY_SET || p->cls > PRTYC_TIMECRITICAL || p->scope > PRTYS_THREAD ||
        p->delta < -31 || p->delta > 31)
        return E16;
    if (p->cls)
        prty[0] = p->cls;
    v = prty[1] + p->delta;
    prty[1] = (u8)(v < 0 ? 0 : v > 31 ? 31 : v);
    return 0;
}

/* --- Warteschlangen --- */

static struct que *qof(unsigned hq)
{
    struct que *q;
    if (!ques || (hq & 0xFF) - 1 >= NQUE)
        return 0;
    q = &ques[(hq & 0xFF) - 1];
    return q->used && q->gen == hq >> 8 ? q : 0;
}

static unsigned que_open(struct fapi_queue *p, const char *n, int create)
{
    char nm[NAMELEN];
    struct que *q = 0;
    unsigned i, k = NQUE;
    if (!tab(&ques, NQUE * sizeof *ques))
        return E_FULL;
    if (!name(nm, n, "\\QUEUES\\"))
        return E16;
    for (i = 0; i < NQUE; i++)
        if (!ques[i].used)
            k = k == NQUE ? i : k;
        else if (same(ques[i].name, nm))
            q = &ques[i];
    if (create) {
        if (q)
            return E_EXIST;
        if (p->order > QUE_PRIORITY)
            return E16;
        if (k == NQUE)
            return E_FULL;
        q = &ques[k];
        q->n = q->seq = 0;
        q->order = p->order;
        if (!++q->gen)
            q->gen = 1;
        memcpy(q->name, nm, NAMELEN);
        q->used = 1;
    } else if (!q)
        return E16;
    p->hq = (u16)((q - ques + 1) | q->gen << 8);
    p->pid = self;
    return 0;
}

static unsigned que_write(struct fapi_queue *p)
{
    struct que *q = qof(p->hq);
    unsigned k, j;
    if (!q)
        return E16;
    if (q->n == NQE)
        return E_FULL;
    k = q->order == QUE_LIFO ? 0 : q->n;
    if (q->order == QUE_PRIORITY)
        for (k = 0; k < q->n && q->e[k].prty >= (p->prty & 15); k++)
            ;
    for (j = q->n; j > k; j--)
        memcpy(&q->e[j], &q->e[j - 1], sizeof q->e[0]);
    q->e[k].req = p->request;
    q->e[k].len = p->len;
    q->e[k].data = p->data;
    q->e[k].prty = p->prty & 15;
    if (!++q->seq)
        q->seq = 1;
    q->e[k].seq = q->seq;
    q->n++;
    wake();
    return 0;
}

static unsigned que_read(struct fapi_queue *p, int peek)
{
    uint64_t end = until(p->ms);
    unsigned k, r, want = p->elem, waited = 0;
    struct que *q;
    for (;;) {
        q = qof(p->hq);
        if (!q)
            return E16;
        k = 0;
        if (want) {
            while (k < q->n && q->e[k].seq != want)
                k++;
            if (k == q->n)
                return E16;
            k += peek != 0;
        }
        if (k < q->n) {
            p->request = q->e[k].req;
            p->len = q->e[k].len;
            p->data = q->e[k].data;
            p->prty = q->e[k].prty;
            p->elem = q->e[k].seq;
            p->pid = self;
            if (!peek)
                for (q->n--; k < q->n; k++)
                    memcpy(&q->e[k], &q->e[k + 1], sizeof q->e[0]);
            return 0;
        }
        if (!p->ms)
            return E_AGAIN;
        r = pause(end);
        if (r)
            return r == E_TIMEOUT && !waited ? E_AGAIN : r;
        waited = 1;
    }
}

static unsigned queue(unsigned op, struct fapi_queue *p, const char *n)
{
    struct que *q;
    switch (op) {
    case QUEUE_CREATE:
    case QUEUE_OPEN:    return que_open(p, n, op == QUEUE_CREATE);
    case QUEUE_WRITE:   return que_write(p);
    case QUEUE_READ:
    case QUEUE_PEEK:    return que_read(p, op == QUEUE_PEEK);
    }
    q = qof(p->hq);
    if (!q)
        return E16;
    if (op == QUEUE_QUERY)
        return q->n;
    if (op == QUEUE_PURGE)
        q->n = 0;
    else if (op == QUEUE_CLOSE)
        q->used = 0;
    else
        return E16;
    wake();
    return 0;
}

/* --- gemeinsame Segmente --- */

static u16 shr_sel(struct shr *s)
{
    u16 r = seg_new(s->base, s->size, SK_SHARE);
    s->refs += r != 0;
    return r;
}
void shr_free(u32 base)
{
    unsigned i;
    for (i = 0; shrs && i < NSHR; i++)
        if (shrs[i].refs && shrs[i].base == base && !--shrs[i].refs)
            DosFreeMem(base);
}

static unsigned shrseg(unsigned op, unsigned c, unsigned d, const char *n)
{
    char nm[NAMELEN];
    struct shr *s = 0;
    unsigned i, k = NSHR, r;
    if (!tab(&shrs, NSHR * sizeof *shrs))
        return E_FULL;
    nm[0] = 0;
    if ((op == SHRSEG_GET || (op == SHRSEG_ALLOC && d)) && !name(nm, n, "\\SHAREMEM\\"))
        return E16;
    for (i = 0; i < NSHR; i++)
        if (!shrs[i].refs)
            k = k == NSHR ? i : k;
        else if (op == SHRSEG_GIVE ? seg_ok(c) && seg[c >> 3].kind == SK_SHARE &&
                                     seg[c >> 3].base == shrs[i].base : nm[0] && same(shrs[i].name, nm))
            s = &shrs[i];
    if (op == SHRSEG_ALLOC) {
        if (s || k == NSHR)
            return s ? E_EXIST : E_FULL;
        s = &shrs[k];
        s->size = c ? c : 0x10000;
        s->base = DosAllocMem(s->size);
        if (FAPI_FAILED(s->base))
            return E_FULL;
        memcpy(s->name, nm, NAMELEN);
    } else if (!s || op > SHRSEG_GIVE || (op == SHRSEG_GIVE && d != self))
        return E16;
    r = shr_sel(s);
    if (!r && !s->refs)
        DosFreeMem(s->base);
    return r ? r : E_FULL;
}

/* --- Threads --- */

#define HSTACK  0x4000                  /* Stapel hier; belegt wird, was gebraucht ist */

static struct thr *dead;

static void __attribute__((noreturn)) begin(struct thr *t)
{
    f16_run(t, t->start.cs, t->start.ip, t->start.ss, t->start.sp, t->start.ds, 0);
    for (;;)
        nk0(NK_THREAD_EXIT);
}

static void reap(void)
{
    struct thr *t, **p = &dead;
    while ((t = *p) != 0)
        if (!nk_wait1(t->h, 0)) {
            *p = t->next;
            nk1(NK_CLOSE, t->h);
            if (t->ev > 0)
                nk1(NK_CLOSE, t->ev);
            DosFreeMem(t->host);
        } else
            p = &t->next;
}

static unsigned thr_new(struct fapi_thread *p, struct user *u)
{
    static u16 nr = 128;
    struct thr *t, **q;
    unsigned a;

    reap();
    if (nthr == NTHR)
        return E_FULL;
    a = DosAllocMem(HSTACK);
    if (FAPI_FAILED(a))
        return E_FULL;
    t = (struct thr *)a;
    t->host = a;
    t->hss = 0x23;
    t->start.ip = p->ip;
    t->start.cs = p->cs ? p->cs : u->cs;
    t->start.ds = p->ds ? p->ds : (u16)u->ds;
    t->start.ss = p->ss ? p->ss : t->start.ds;
    t->start.sp = p->sp;
    if (!seg_ok(t->start.cs) || t->start.cs >> 3 || !seg_ok(t->start.ds) || !seg_ok(t->start.ss)) {
        DosFreeMem(a);
        return E16;
    }
    t->ss = t->start.ss;
    t->top = p->sp ? p->sp : 0x10000;
    t->nr = nr = (u16)(nr == 255 ? 129 : nr + 1);
    nthr++;
    if (!multi) {                       /* ab jetzt gilt die Sperre */
        multi = 1;
        big_lock();
    }
    for (q = &thrs; *q != &thr0 && ((*q)->ss != t->ss || (*q)->top < t->top); q = &(*q)->next)
        ;
    t->next = *q;
    __sync_synchronize();
    *q = t;
    t->h = nk4(NK_THREAD_START, begin, a + HSTACK - 16, t, 8);
    if (t->h < 0) {
        *q = t->next;
        nthr--;
        DosFreeMem(a);
        return E_FULL;
    }
    return t->nr;
}

static void __attribute__((noreturn)) thr_exit(struct thr *t)
{
    struct thr **q;
    unsigned i;
    for (q = &thrs; *q != t; q = &(*q)->next)
        ;
    *q = t->next;
    for (i = 0; sems && i < NSEM; i++)
        if (sems[i].opens && sems[i].owner == t) {
            sems[i].owner = 0;
            sems[i].set = 0;
            sems[i].died = 1;
        }
    t->next = dead;
    dead = t;
    wake();
    nthr--;
    big_unlock();
    for (;;)
        nk0(NK_THREAD_EXIT);
}

static struct thr *thr_nr(unsigned n)
{
    struct thr *t;
    for (t = thrs; t && t->nr != n; t = t->next)
        ;
    return t;
}

static unsigned thread(unsigned op, unsigned c, struct fr *f)
{
    struct thr *t;
    u8 *p;
    switch (op) {
    case THREAD_CREATE:
        p = near_ptr(f, c, sizeof(struct fapi_thread));
        return p ? thr_new((struct fapi_thread *)p, USR(f)) : E16;
    case THREAD_EXIT:
        if (cur == &thr0)
            DosExit(c);
        thr_exit(cur);
    case THREAD_SELF:
        return cur->nr;
    }
    t = thr_nr(c);
    if (!t)
        return op == THREAD_STATE ? 0 : E16;
    switch (op) {
    case THREAD_STATE:
        return t->state & TS_STOP ? 4 : t->state & (TS_WAIT | TS_CALL) ? 3 : 1;
    case THREAD_SUSPEND:                /* haelt bei seinem naechsten Aufruf an */
        if (t != cur && t->state & (TS_WAIT | TS_CALL))
            return E_INUSE;
        /* fall through */
    case THREAD_SUSPREQ:
        if (t == cur)
            return E16;
        t->state |= TS_STOP;
        return 0;
    case THREAD_RESUME:
        t->state &= ~TS_STOP;
        wake();
        return 0;
    }
    return E16;
}

/* calls.c, bevor ein Aufruf beginnt und wenn er fertig ist */
void thr_hold(void)
{
    while (cur->state & TS_STOP)
        pause(0);
}

/* --- Named Pipes: Verbindung ueber die FAPI32, Nachrichten gibt es dort nicht --- */

static unsigned npipe(unsigned op, unsigned c, unsigned d, struct fr *f)
{
    u8 *p;
    switch (op) {
    case NPIPE_MAKE:
        p = near_ptr(f, c, 1);
        return p ? DosMakeNmPipe((char *)p, d) : E16;
    case NPIPE_CONNECT:    return DosConnectNmPipe(c);
    case NPIPE_DISCONNECT: return DosDisConnectNmPipe(c);
    case NPIPE_STATE: {
        struct fapi_npstate *s = (struct fapi_npstate *)near_ptr(f, d, sizeof *s);
        return s ? DosQNmPipeState(c, s) : E16;
    }
    }
    return E16;
}

void ipc_init(void)
{
    struct fapi_proc p;
    unsigned i;
    prty[0] = PRTYC_REGULAR;
    for (i = 0; !DosProc(PROC_INFO, i, &p); i++)
        if (p.flags & PROC_SELF)
            self = (u16)i;
    thr0.nr = self;
}

unsigned f16_ipc(unsigned fn, unsigned b, unsigned c, unsigned d, struct fr *f)
{
    unsigned n = fn == FAPI_SEM ? (b == SEM_MUXWAIT ? 6 : sizeof(struct fapi_sem)) :
                 fn == FAPI_QUEUE ? sizeof(struct fapi_queue) :
                 fn == FAPI_PRTY ? sizeof(struct fapi_prty) : fn == FAPI_TIMER ? sizeof(struct fapi_timer) : 0;
    u8 *p = n ? near_ptr(f, c, n) : 0;
    const char *nm = d ? (char *)near_ptr(f, d, 1) : 0;

    if (n && !p)
        return E16;
    if (!self)
        ipc_init();
    timers();
    switch (fn) {
    case FAPI_SEM:      return b == SEM_MUXWAIT && !near_ptr(f, c, 6 + 4 * ((struct fapi_muxsem *)p)->n) ?
                               E16 : sem(b, p, nm);
    case FAPI_SHRSEG:   return shrseg(b, c, d, nm);
    case FAPI_THREAD:   return thread(b, c, f);
    case FAPI_QUEUE:
        if (gui_queue && gui_queue(b, (struct fapi_queue *)p, nm))
            return 0;
        return queue(b, (struct fapi_queue *)p, nm);
    case FAPI_PRTY:     return vorrang(b, (struct fapi_prty *)p);
    case FAPI_TIMER:    return timer(b, (struct fapi_timer *)p);
    case FAPI_NPIPE:    return npipe(b, c, d, f);
    }
    return E16;
}
