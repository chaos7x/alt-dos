/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Warten und Wecken (docs/KERNEL-7X.md, Anforderung 3 und
 * "Was Wine vom Kernel braucht"): Ereignisse, Zaehler, Mutexe und das Ende
 * von Threads sind Objekte gleicher Art, auf die man einzeln oder zu
 * mehreren wartet. Geweckt wird, wer dann auch bekommt, worauf er wartete -
 * niemand laeuft vergeblich los. */
#include "proc.h"

static int is_free(const struct waitobj *o, const struct thread *t)
{
    const struct thread *owner;
    if (o->type != WO_MUTEX)
        return o->count > 0;
    owner = ((const struct mutex *)o)->owner;
    return !owner || owner == t;
}

static int take(struct waitobj *o, struct thread *t)
{
    struct mutex *m = (struct mutex *)o;
    int ab = 0;

    if (o->type == WO_AUTO || o->type == WO_SEM)
        o->count--;
    else if (o->type == WO_MUTEX) {
        if (!o->count++) {
            m->owner = t;
            list_add_tail(&t->held, &m->held);
            ab = o->abandoned ? WAIT_ABANDONED : 0;
            o->abandoned = 0;
        }
    }
    return ab;
}

/* Warten beenden: aus allen Listen, Frist aus, bereit */
static void wake(struct thread *t, int rc)
{
    struct waitblk *wb = t->wb;
    unsigned i, n = t->nwb;

    timer_cancel(&t->tmo);
    for (i = 0; i < n; i++)
        list_del(&wb[i].node);
    t->nwb = 0;
    t->wait_rc = rc;
    /* die Besitzer erben nicht laenger von ihm */
    for (i = 0; i < n; i++)
        if (wb[i].obj->type == WO_MUTEX) {
            struct mutex *m = (struct mutex *)wb[i].obj;
            if (m->owner && m->owner != t)
                sched_reprio(m->owner);
        }
    sched_ready(t);
}

static int can_have(const struct waitblk *b)
{
    const struct thread *t = b->thread;
    unsigned i;
    if (!t->wait_all)
        return is_free(b->obj, t);
    for (i = 0; i < t->nwb; i++)
        if (!is_free(t->wb[i].obj, t))
            return 0;
    return 1;
}

/* o ist frei geworden: dem hoechsten Wartenden geben, der es nehmen kann,
 * bei gleichem Rang dem aeltesten - solange etwas da ist */
static void hand_out(struct waitobj *o)
{
    for (;;) {
        struct waitblk *best = 0;
        struct thread *t;
        struct list *p;
        unsigned i;
        int rc = 0;

        for (p = o->waiters.next; p != &o->waiters; p = p->next) {
            struct waitblk *b = list_entry(p, struct waitblk, node);
            if ((!best || b->thread->prio > best->thread->prio) && can_have(b))
                best = b;
        }
        if (!best)
            return;
        t = best->thread;
        if (t->wait_all)
            for (i = 0; i < t->nwb; i++)
                rc |= take(t->wb[i].obj, t);
        else
            rc = (int)(best - t->wb) | take(o, t);
        wake(t, rc);
        sched_reprio(t);                /* neue Mutexe: erbt vielleicht */
    }
}

static void timed_out(struct timer *tm)
{
    wake(list_entry(tm, struct thread, tmo), WAIT_TIMEOUT);
}

static int waitn(struct waitobj *const *obj, unsigned n, int all, uint32_t ms,
                 int user)
{
    struct thread *t = current;
    struct waitblk wb[n ? n : 1];
    unsigned i, frei = 0;
    uint32_t f;
    int rc = 0;

    if (!n || n > WAIT_MAX)
        panic("wait_many: %u Objekte", n);
    f = hal_irq_save();
    for (i = 0; i < n; i++)
        if (is_free(obj[i], t)) {
            if (!all) {
                rc = (int)i | take(obj[i], t);
                goto out;
            }
            frei++;
        }
    if (frei == n) {
        for (i = 0; i < n; i++)
            rc |= take(obj[i], t);
        goto out;
    }
    if (user && t->proc->dying) {       /* wait_interrupt kam vorher */
        rc = WAIT_KILLED;
        goto out;
    }
    if (!ms) {
        rc = WAIT_TIMEOUT;
        goto out;
    }
    for (i = 0; i < n; i++) {
        wb[i].thread = t;
        wb[i].obj = obj[i];
        list_add_tail(&obj[i]->waiters, &wb[i].node);
    }
    t->wb = wb;
    t->nwb = (uint8_t)n;
    t->wait_all = (uint8_t)all;
    t->killable = (uint8_t)user;
    t->state = T_WAIT;
    if (ms != WAIT_FOREVER) {
        t->tmo.fn = timed_out;
        timer_set(&t->tmo, hal_clock() + hal_ms(ms));
    }
    for (i = 0; i < n; i++)
        if (obj[i]->type == WO_MUTEX && ((struct mutex *)obj[i])->owner)
            sched_reprio(((struct mutex *)obj[i])->owner);
    sched_block(f);
    rc = t->wait_rc;
out:
    hal_irq_restore(f);
    return rc;
}

int wait_many(struct waitobj *const *obj, unsigned n, int all, uint32_t ms)
{
    return waitn(obj, n, all, ms, 0);
}

int wait_user(struct waitobj *const *obj, unsigned n, int all, uint32_t ms)
{
    return waitn(obj, n, all, ms, 1);
}

void wait_interrupt(struct thread *t)
{
    if (t->state == T_WAIT && t->killable && t->nwb)
        wake(t, WAIT_KILLED);
}

int wait_one(struct waitobj *o, uint32_t ms) { return wait_many(&o, 1, 0, ms); }

/* --- Objekte ------------------------------------------------------------ */

static void obj_init(struct waitobj *o, int type, int32_t count)
{
    o->type = (uint8_t)type;
    o->abandoned = 0;
    o->count = count;
    list_init(&o->waiters);
}

void event_init(struct waitobj *o, int type, int set)
{
    obj_init(o, type, set != 0);
}

void sem_init(struct waitobj *o, int32_t count) { obj_init(o, WO_SEM, count); }

void event_set(struct waitobj *o)
{
    uint32_t f = hal_irq_save();
    o->count = 1;
    hand_out(o);
    sched_end(f);
}

void event_reset(struct waitobj *o) { o->count = 0; }

void sem_post(struct waitobj *o, int32_t n)
{
    uint32_t f = hal_irq_save();
    o->count += n;
    hand_out(o);
    sched_end(f);
}

void mutex_init(struct mutex *m)
{
    obj_init(&m->o, WO_MUTEX, 0);
    m->owner = 0;
    m->held.next = m->held.prev = 0;
}

int mutex_lock(struct mutex *m)
{
    uint32_t f = hal_irq_save();
    int rc;
    if (is_free(&m->o, current)) {      /* der haeufige, kurze Weg */
        rc = take(&m->o, current);
        hal_irq_restore(f);
        return rc;
    }
    hal_irq_restore(f);
    return wait_one(&m->o, WAIT_FOREVER);
}

static void release(struct mutex *m)
{
    m->o.count = 0;
    m->owner = 0;
    list_del(&m->held);
    hand_out(&m->o);
}

void mutex_unlock(struct mutex *m)
{
    uint32_t f = hal_irq_save();
    if (m->owner != current)
        panic("mutex_unlock: \"%s\" ist nicht der Besitzer", current->name);
    if (m->o.count == 1 && list_empty(&m->o.waiters)) {
        m->o.count = 0;                 /* keiner wartet, nichts geerbt */
        m->owner = 0;
        list_del(&m->held);
    } else if (m->o.count == 1) {
        release(m);
        sched_reprio(current);          /* Erbe zurueckgeben */
    } else
        m->o.count--;
    sched_end(f);
}

void mutex_abandon_all(struct thread *t)        /* Interrupts aus */
{
    while (!list_empty(&t->held)) {
        struct mutex *m = list_entry(t->held.next, struct mutex, held);
        m->o.abandoned = 1;
        release(m);
    }
}
