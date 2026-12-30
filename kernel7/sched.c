/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Threads und Scheduler
 *
 * Eine Warteschlange je Prioritaet, dazu eine Bitmaske: Auswaehlen kostet
 * bei jeder Zahl von Threads gleich viel. Es laeuft immer der hoechste,
 * bereite Thread; gleich hohe wechseln sich ab.
 *
 * Verdraengt wird auch mitten im Kernel, am Ende jedes Interrupts
 * (sched_irq_exit). Ausgenommen sind nur Abschnitte mit gesperrten
 * Interrupts und zwischen preempt_disable/preempt_enable.
 *
 * Einen Takt gibt es nur, solange mindestens zwei gleich hohe Threads
 * rechnen wollen; sonst steht der Zeitgeber auf dem naechsten Termin.
 *
 * Alles hier laeuft auf einem Prozessor; "Interrupts aus" ist die Sperre
 * des Schedulers. Mehrere Prozessoren brauchen dort eine echte. */
#include "proc.h"

#define SLICE_MS    20
#define RT_WIN_MS   100                 /* Bremse: hoechstens RT_MAX_MS */
#define RT_MAX_MS   80                  /* Rechenzeit je Abschnitt */

static struct thread idle = {
    .state = T_RUN, .k = { .refs = 1, .kind = KO_THREAD }, .name = "Leerlauf",
    .held = LIST_INIT(idle.held),
};
struct thread *current = &idle;
uint32_t sched_switches, sched_threads;

static struct list queue[NPRIO];
static uint32_t ready_mask;
static uint32_t preempt_off;
static uint8_t need_resched;
static uint8_t rotate;                  /* Zeitscheibe um oder yield */
static struct thread *dead;             /* raeumt der naechste Thread weg */
static struct kcache thread_cache = { .size = sizeof(struct thread) };

static void slice_end(struct timer *);
static void rt_budget_end(struct timer *);
static struct timer slice = { .fn = slice_end };
static struct timer rt_budget = { .fn = rt_budget_end };

/* --- Warteschlangen ----------------------------------------------------- */

static void enqueue(struct thread *t, int vorn)
{
    struct list *q = &queue[t->prio];
    if (!q->next)
        list_init(q);
    if (vorn)
        list_add_head(q, &t->run);
    else
        list_add_tail(q, &t->run);
    ready_mask |= 1UL << t->prio;
}

static void dequeue(struct thread *t)
{
    list_del(&t->run);
    if (list_empty(&queue[t->prio]))
        ready_mask &= ~(1UL << t->prio);
}

static void slice_arm(void)
{
    if (!slice.node.next)
        timer_set(&slice, hal_clock() + hal_ms(SLICE_MS));
}

/* Der laufende Thread hat Gleichrangige: nach einer vollen Scheibe ist der
 * naechste dran. Wer erst mittendrin dazukam, bekommt den Rest dazu. */
static void slice_end(struct timer *t)
{
    (void)t;
    if (!(ready_mask >> current->prio & 1) || current == &idle)
        return;
    if (!current->fresh) {
        rotate = 1;
        need_resched = 1;
    }
    current->fresh = 0;
    slice_arm();
}

/* Lohnt sich ein Wechsel? Nach jeder Aenderung an t oder current. */
static void check(void)
{
    if (ready_mask >> current->prio > 1)
        need_resched = 1;
    else if (current != &idle && (ready_mask >> current->prio & 1))
        slice_arm();
}

void sched_ready(struct thread *t)
{
    t->state = T_READY;
    enqueue(t, 0);
    check();
}

/* --- Echtzeit mit Bremse ------------------------------------------------
 * Ein Echtzeit-Thread darf RT_MAX_MS je Abschnitt rechnen, danach zaehlt er
 * bis zum Ende des Abschnitts als normal: ein haengender haelt den Rechner
 * nicht an. Nur dafuer wird die Uhr beim Umschalten gelesen. */

static int rt_counts(const struct thread *t)
{
    return t->base >= PRIO_RT && !t->braked;
}

static void rt_start(struct thread *t)
{
    uint64_t now = hal_clock();
    if (now - t->rt_win >= hal_ms(RT_WIN_MS)) {
        t->rt_win = now;
        t->rt_used = 0;
    }
    t->rt_in = now;
    timer_set(&rt_budget, now + hal_ms(RT_MAX_MS) - t->rt_used);
}

static void rt_stop(struct thread *t)
{
    t->rt_used += (uint32_t)(hal_clock() - t->rt_in);
    if (t->rt_used > hal_ms(RT_MAX_MS))
        t->rt_used = (uint32_t)hal_ms(RT_MAX_MS);
    timer_cancel(&rt_budget);
}

static void rt_release(struct timer *tm)
{
    struct thread *t = list_entry(tm, struct thread, rt_tmr);
    t->braked = 0;
    if (t == current && rt_counts(t))
        rt_start(t);
    sched_reprio(t);
}

static void rt_budget_end(struct timer *tm)
{
    struct thread *t = current;
    (void)tm;
    if (!rt_counts(t))
        return;
    if (hal_clock() - t->rt_win >= hal_ms(RT_WIN_MS)) {
        rt_start(t);                    /* neuer Abschnitt begonnen */
        return;
    }
    t->braked = 1;
    timer_set(&t->rt_tmr, t->rt_win + hal_ms(RT_WIN_MS));
    sched_reprio(t);
}

/* --- Prioritaet --------------------------------------------------------- */

/* Wer einen Mutex haelt, erbt den Rang des hoechsten, der darauf wartet:
 * sonst hielte ein mittlerer Thread ueber den niedrigen auch den hohen auf. */
static uint8_t effective(const struct thread *t)
{
    uint8_t p = t->braked && t->base > PRIO_NORMAL ? PRIO_NORMAL : t->base;
    struct list *h, *w;

    for (h = t->held.next; h != &t->held; h = h->next) {
        struct mutex *m = list_entry(h, struct mutex, held);
        for (w = m->o.waiters.next; w != &m->o.waiters; w = w->next) {
            uint8_t q = list_entry(w, struct waitblk, node)->thread->prio;
            if (q > p)
                p = q;
        }
    }
    return p;
}

static void reprio(struct thread *t, unsigned tiefe)
{
    uint8_t p = effective(t);
    unsigned i;

    if (p == t->prio)
        return;
    if (t->state == T_READY) {
        dequeue(t);
        t->prio = p;
        enqueue(t, 0);
    } else
        t->prio = p;
    /* wartet er selbst auf Mutexe, erben deren Besitzer weiter; die Tiefe
     * ist begrenzt, weil der Stapel es auch ist */
    if (t->state == T_WAIT && tiefe < 8)
        for (i = 0; i < t->nwb; i++)
            if (t->wb[i].obj->type == WO_MUTEX) {
                struct mutex *m = (struct mutex *)t->wb[i].obj;
                if (m->owner)
                    reprio(m->owner, tiefe + 1);
            }
}

void sched_reprio(struct thread *t)
{
    reprio(t, 0);
    check();
}

void thread_set_prio(struct thread *t, int prio)
{
    uint32_t f = hal_irq_save();
    int zaehlte = rt_counts(t);

    t->base = (uint8_t)(prio < 1 ? 1 : prio >= NPRIO ? NPRIO - 1 : prio);
    if (t == current && zaehlte != rt_counts(t)) {
        if (zaehlte)
            rt_stop(t);
        else
            rt_start(t);
    }
    sched_reprio(t);
    sched_end(f);
}

/* --- Umschalten --------------------------------------------------------- */

/* Rechenzeit seit dem letzten Mal dem laufenden Prozess anschreiben. Gelesen
 * wird die Uhr nur, wenn der Prozess wechselt, nicht bei jedem Thread. */
void sched_charge(void)
{
    static uint64_t since;
    uint64_t t = hal_cycles();
    if (current->proc)
        current->proc->cpu += t - since;
    since = t;
}

static void sched_tail(void)            /* im neuen Thread, nach dem Wechsel */
{
    struct thread *t = dead;
    if (t) {
        dead = 0;
        hal_kstack_free(t->stack);
        sched_threads--;
        thread_put(t);
    }
}

static void schedule(void)              /* Interrupts aus */
{
    struct thread *prev = current, *next;
    uint8_t voll = rotate;              /* bekommt eine ganze Scheibe */

    if (prev->state == T_RUN && prev != &idle) {
        prev->state = T_READY;
        enqueue(prev, !rotate);         /* verdraengt: bleibt vorn */
    }
    need_resched = rotate = 0;
    if (ready_mask) {
        unsigned p = 31U - (unsigned)__builtin_clzl(ready_mask);
        next = list_entry(queue[p].next, struct thread, run);
        dequeue(next);
        if (ready_mask >> p & 1)
            slice_arm();
    } else
        next = &idle;
    next->state = T_RUN;
    if (next == prev)
        return;
    next->fresh = !voll;
    if (prev->proc != next->proc)
        sched_charge();
    if (rt_counts(prev))
        rt_stop(prev);
    if (rt_counts(next))
        rt_start(next);
    current = next;
    sched_switches++;
    if (next->proc)                     /* Kernel-Threads nehmen, was ist */
        hal_user_switch(&next->proc->vm.as, next->stack, next->fpu, next->v86);
    hal_switch(&prev->sp, next->sp);
    sched_tail();
}

void sched_irq_exit(void)
{
    if (need_resched && !preempt_off)
        schedule();
}

/* Hatte der Rufer die Interrupts selbst gesperrt, wartet der Wechsel bis
 * zum naechsten Interrupt oder sched_end. */
void sched_end(uint32_t f)
{
    if (need_resched && !preempt_off && hal_irqs_on(f))
        schedule();
    hal_irq_restore(f);
}

void sched_block(uint32_t f)
{
    if (preempt_off || !hal_irqs_on(f) || current == &idle)
        panic("Warten, wo es verboten ist (Thread \"%s\")", current->name);
    schedule();
}

void preempt_disable(void)
{
    preempt_off++;                      /* ein Befehl, nur dieser Thread */
    __asm__ volatile("" : : : "memory");
}

void preempt_enable(void)
{
    uint32_t f = hal_irq_save();
    if (!preempt_off)
        panic("preempt_enable ohne preempt_disable");
    preempt_off--;
    sched_end(f);
}

void thread_yield(void)
{
    uint32_t f = hal_irq_save();
    rotate = need_resched = 1;
    sched_end(f);
}

/* --- Threads ------------------------------------------------------------ */

static void thread_start(void)
{
    sched_tail();
    hal_irq_enable();
    current->fn(current->arg);
    thread_exit();
}

struct thread *thread_create(void (*fn)(void *), void *arg, int prio,
                             const char *name)
{
    return thread_create_in(0, fn, arg, prio, name);
}

struct thread *thread_create_in(struct process *p, void (*fn)(void *),
                                void *arg, int prio, const char *name)
{
    struct thread *t = kcache_alloc(&thread_cache);
    uint32_t f;

    if (!t)
        return 0;
    memset(t, 0, sizeof *t);
    t->stack = hal_kstack_alloc();
    if (!t->stack) {
        kfree(t);
        return 0;
    }
    t->sp = hal_thread_init(t->stack, thread_start);
    t->fn = fn;
    t->arg = arg;
    t->name = name;
    t->base = t->prio =
        (uint8_t)(prio < 1 ? 1 : prio >= NPRIO ? NPRIO - 1 : prio);
    t->k.kind = KO_THREAD;
    t->k.wo = &t->done;
    t->proc = p;
    t->k.refs = 2;                      /* der Rufer und der Thread selbst */
    t->rt_tmr.fn = rt_release;
    list_init(&t->held);
    event_init(&t->done, WO_MANUAL, 0);
    f = hal_irq_save();
    sched_threads++;
    if (p) {
        p->nthreads++;
        list_add_tail(&p->threads, &t->plink);
    }
    sched_ready(t);
    sched_end(f);
    return t;
}

void thread_exit(void)
{
    struct thread *t = current;
    hal_irq_save();
    if (preempt_off || t == &idle)
        panic("Thread \"%s\" darf hier nicht enden", t->name);
    mutex_abandon_all(t);
    event_set(&t->done);
    if (rt_counts(t))
        rt_stop(t);
    timer_cancel(&t->rt_tmr);
    t->base = 1;                        /* zaehlt nicht mehr als Echtzeit */
    t->state = T_DEAD;
    dead = t;
    schedule();
    for (;;)
        ;                               /* nie erreicht */
}

void thread_sleep(uint32_t ms)
{
    struct waitobj nie;
    if (!ms) {
        thread_yield();
        return;
    }
    event_init(&nie, WO_MANUAL, 0);
    wait_one(&nie, ms);
}
