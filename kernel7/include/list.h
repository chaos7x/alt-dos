/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ringliste, in beide Richtungen verkettet. Der Knoten steckt
 * im Eintrag selbst, Einhaengen und Loesen kosten keinen Speicher. */
#ifndef LIST_H
#define LIST_H

#include <stddef.h>

struct list { struct list *next, *prev; };

#define LIST_INIT(l)    { &(l), &(l) }
#define list_entry(p, type, feld) \
    ((type *)((char *)(p) - offsetof(type, feld)))

static inline void list_init(struct list *l) { l->next = l->prev = l; }
static inline int list_empty(const struct list *l) { return l->next == l; }

/* n vor p einhaengen: mit dem Kopf als p ans Ende, mit kopf->next vorn */
static inline void list_before(struct list *p, struct list *n)
{
    n->next = p;
    n->prev = p->prev;
    p->prev->next = n;
    p->prev = n;
}
static inline void list_add_tail(struct list *kopf, struct list *n)
{
    list_before(kopf, n);
}
static inline void list_add_head(struct list *kopf, struct list *n)
{
    list_before(kopf->next, n);
}
static inline void list_del(struct list *n)
{
    n->prev->next = n->next;
    n->next->prev = n->prev;
    n->next = n->prev = 0;
}

#endif
