/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Dienste unter einem Namen (NK_PORT, NK_CONNECT, NK_ACCEPT)
 *
 * Eine Verbindung sind zwei Pipes. Mehr weiss der Kernel nicht davon. */
#include "proc.h"

#define QUEUE   8                       /* noch nicht abgeholt */

struct port {
    struct kobj k;                      /* muss vorn stehen */
    struct waitobj ev;                  /* gesetzt, solange jemand wartet */
    struct list all;
    uint32_t len, n;
    struct kobj *end[QUEUE][2];
    uint32_t who[QUEUE];                /* Nummer des Programms */
    char name[NK_PORTNAME];
};
static struct list ports = LIST_INIT(ports);

static struct port *find(const char *name, uint32_t len)   /* Interrupts aus */
{
    struct list *l;
    for (l = ports.next; l != &ports; l = l->next) {
        struct port *p = list_entry(l, struct port, all);
        if (p->len == len && !memcmp(p->name, name, len))
            return p;
    }
    return 0;
}

struct kobj *port_new(uint32_t name, uint32_t len, int32_t *err)
{
    struct port *p;
    uint32_t f;

    *err = NK_E_ARG;
    if (!len || len >= NK_PORTNAME)
        return 0;
    *err = NK_E_NOMEM;
    p = kmalloc(sizeof *p);
    if (!p)
        return 0;
    memset(p, 0, sizeof *p);
    p->k.refs = 1;
    p->k.kind = KO_PORT;
    p->k.wo = &p->ev;
    event_init(&p->ev, WO_MANUAL, 0);
    p->len = len;
    *err = copy_in(p->name, name, len);
    f = hal_irq_save();
    if (!*err && find(p->name, len))
        *err = NK_E_EXISTS;
    if (!*err)
        list_add_tail(&ports, &p->all);
    hal_irq_restore(f);
    if (*err) {
        kfree(p);
        return 0;
    }
    return &p->k;
}

/* e[0] Lesen, e[1] Schreiben; who: Nummer des Programms, das sich verbindet */
int32_t port_connect(uint32_t name, uint32_t len, struct kobj **e, uint32_t who)
{
    char b[NK_PORTNAME];
    struct kobj *s[2];
    struct port *p;
    uint32_t f;
    int32_t r;

    if (!len || len >= NK_PORTNAME)
        return NK_E_ARG;
    r = copy_in(b, name, len);
    if (!r)
        r = pipe_new(&e[0], &s[1]);
    if (r)
        return r;
    r = pipe_new(&s[0], &e[1]);
    if (r) {
        kobj_put(e[0]);
        kobj_put(s[1]);
        return r;
    }
    f = hal_irq_save();
    p = find(b, len);
    if (!p)
        r = NK_E_NOTFOUND;
    else if (p->n == QUEUE)
        r = NK_E_BUSY;
    else {
        p->who[p->n] = who;
        p->end[p->n][0] = s[0];
        p->end[p->n++][1] = s[1];
        event_set(&p->ev);
    }
    hal_irq_restore(f);
    if (r) {
        kobj_put(e[0]);
        kobj_put(e[1]);
        kobj_put(s[0]);
        kobj_put(s[1]);
    }
    return r;
}

int32_t port_accept(struct kobj *k, struct kobj **e)     /* dessen Nummer */
{
    struct port *p = (struct port *)k;
    uint32_t f = hal_irq_save();
    int32_t r = NK_E_TIMEOUT;
    if (p->n) {
        e[0] = p->end[0][0];
        e[1] = p->end[0][1];
        r = (int32_t)p->who[0];
        memmove(p->end, p->end + 1, --p->n * sizeof *p->end);
        memmove(p->who, p->who + 1, p->n * sizeof *p->who);
    }
    if (!p->n)
        event_reset(&p->ev);
    hal_irq_restore(f);
    return r;
}

void port_close(struct kobj *k)         /* letzter Verweis */
{
    struct port *p = (struct port *)k;
    uint32_t f = hal_irq_save();
    list_del(&p->all);
    hal_irq_restore(f);
    while (p->n--) {
        kobj_put(p->end[p->n][0]);
        kobj_put(p->end[p->n][1]);
    }
    kfree(p);
}
