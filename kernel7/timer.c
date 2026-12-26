/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Zeitgeber: eine nach Zeit geordnete Liste, die Hardware
 * steht immer nur auf dem ersten Eintrag. Einhaengen kostet einen Weg durch
 * die Liste - bei Dutzenden Eintraegen gut, bei Tausenden braucht es einen
 * Baum. */
#include "sched.h"

static struct list timers = LIST_INIT(timers);
static uint8_t in_irq;                  /* am Ende wird ohnehin gestellt */

#define first() list_entry(timers.next, struct timer, node)

void timer_set(struct timer *t, uint64_t when)
{
    uint32_t f = hal_irq_save();
    struct list *p;

    if (t->node.next)
        list_del(&t->node);
    t->when = when;
    /* von hinten: neue Termine liegen meist hinter den alten */
    for (p = timers.prev; p != &timers; p = p->prev)
        if (list_entry(p, struct timer, node)->when <= when)
            break;
    list_before(p->next, &t->node);
    if (timers.next == &t->node && !in_irq)
        hal_timer_set(when);
    hal_irq_restore(f);
}

/* Der Interrupt dazu bleibt gestellt und findet dann nichts zu tun: das
 * ist billiger, als den Zeitgeber jedes Mal umzustellen. */
void timer_cancel(struct timer *t)
{
    uint32_t f = hal_irq_save();
    if (t->node.next)
        list_del(&t->node);
    hal_irq_restore(f);
}

void timer_irq(void)
{
    in_irq = 1;
    while (!list_empty(&timers)) {
        struct timer *t = first();
        if (t->when > hal_clock())
            break;
        list_del(&t->node);
        t->fn(t);
    }
    in_irq = 0;
    hal_timer_set(list_empty(&timers) ? ~0ULL : first()->when);
}
