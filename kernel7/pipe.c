/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pipes: zwei Kernelobjekte an einem Ring von einer Seite
 *
 * can_r und can_w sind gesetzt, solange Lesen bzw. Schreiben nicht warten
 * wuerde. Beide Enden sind eigene Objekte, damit jedes seine Verweise zaehlt:
 * faellt der letzte, erfaehrt es die andere Seite. */
#include "proc.h"

struct pipe {
    struct kobj r, w;                   /* r muss vorn stehen */
    struct waitobj can_r, can_w;
    struct mutex lock;                  /* Ring; zuerst, vor vm.lock */
    char *ring;
    uint32_t at, n;                     /* Anfang, Fuellung */
    uint8_t r_open, w_open;
};

static struct pipe *of(struct kobj *k)
{
    return k->kind == KO_PIPER ? list_entry(k, struct pipe, r)
                               : list_entry(k, struct pipe, w);
}

static void update(struct pipe *p)
{
    uint32_t f = hal_irq_save();
    if (p->n || !p->w_open)
        event_set(&p->can_r);
    else
        event_reset(&p->can_r);
    if (p->n < PAGE_SIZE || !p->r_open)
        event_set(&p->can_w);
    else
        event_reset(&p->can_w);
    hal_irq_restore(f);
}

int pipe_new(struct kobj **r, struct kobj **w)
{
    struct pipe *p = kmalloc(sizeof *p);
    uint32_t phys = p ? page_alloc() : NOPAGE;

    if (phys == NOPAGE) {
        kfree(p);
        return NK_E_NOMEM;
    }
    memset(p, 0, sizeof *p);
    p->ring = hal_p2v(phys);
    p->r.refs = p->w.refs = 1;
    p->r.kind = KO_PIPER;
    p->w.kind = KO_PIPEW;
    p->r.wo = &p->can_r;
    p->w.wo = &p->can_w;
    p->r_open = p->w_open = 1;
    event_init(&p->can_r, WO_MANUAL, 0);
    event_init(&p->can_w, WO_MANUAL, 1);
    mutex_init(&p->lock);
    *r = &p->r;
    *w = &p->w;
    return 0;
}

void pipe_close(struct kobj *k)
{
    struct pipe *p = of(k);
    uint32_t f = hal_irq_save();
    int last;

    if (k == &p->r)
        p->r_open = 0;
    else
        p->w_open = 0;
    last = !p->r_open && !p->w_open;
    if (!last)
        update(p);
    hal_irq_restore(f);
    if (last) {                         /* Wartende haetten Verweise */
        page_free(hal_v2p(p->ring));
        kfree(p);
    }
}

int32_t pipe_read(struct kobj *k, uint32_t buf, uint32_t len)
{
    struct pipe *p = of(k);
    struct waitobj *o = &p->can_r;
    uint32_t done = 0;
    int r = 0;

    while (!done && !r && len) {
        mutex_lock(&p->lock);
        while (p->n && done < len) {    /* hoechstens zwei Stuecke */
            uint32_t n = PAGE_SIZE - p->at;
            if (n > p->n)
                n = p->n;
            if (n > len - done)
                n = len - done;
            r = copy_out(buf + done, p->ring + p->at, n);
            if (r)
                break;
            p->at = (p->at + n) % PAGE_SIZE;
            p->n -= n;
            done += n;
        }
        if (done)
            update(p);
        mutex_unlock(&p->lock);
        if (done || r)
            break;
        if (!p->w_open && !p->n)        /* was vor dem Schliessen kam, */
            return 0;                   /* ist gelesen */
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED)
            r = NK_E_INTR;
    }
    return done ? (int32_t)done : r;
}

/* alles oder nichts, ohne auf Platz zu warten */
int32_t pipe_try(struct kobj *k, uint32_t buf, uint32_t len)
{
    struct pipe *p = of(k);
    uint32_t at, n;
    int32_t r = 0;

    mutex_lock(&p->lock);
    if (!p->r_open)
        r = NK_E_PIPE;
    else if (len > PAGE_SIZE - p->n)
        r = NK_E_FULL;
    else {
        at = (p->at + p->n) % PAGE_SIZE;
        n = len < PAGE_SIZE - at ? len : PAGE_SIZE - at;
        r = copy_in(p->ring + at, buf, n);
        if (!r)
            r = copy_in(p->ring, buf + n, len - n);
        if (!r) {
            p->n += len;
            update(p);
        }
    }
    mutex_unlock(&p->lock);
    return r ? r : (int32_t)len;
}

int32_t pipe_write(struct kobj *k, uint32_t buf, uint32_t len)
{
    struct pipe *p = of(k);
    struct waitobj *o = &p->can_w;
    uint32_t done = 0;
    int r = 0;

    while (done < len) {
        uint32_t vor = done;
        mutex_lock(&p->lock);
        if (!p->r_open)
            r = NK_E_PIPE;
        while (!r && p->n < PAGE_SIZE && done < len) {
            uint32_t at = (p->at + p->n) % PAGE_SIZE, n = PAGE_SIZE - at;
            if (n > PAGE_SIZE - p->n)
                n = PAGE_SIZE - p->n;
            if (n > len - done)
                n = len - done;
            r = copy_in(p->ring + at, buf + done, n);
            if (r)
                break;
            p->n += n;
            done += n;
        }
        if (done != vor)
            update(p);
        mutex_unlock(&p->lock);
        if (r || done == len)
            break;
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED)
            r = NK_E_INTR;
        if (r)
            break;
    }
    return done ? (int32_t)done : r;
}
