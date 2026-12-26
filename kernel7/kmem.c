/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Speicher fuer kleine Kernelobjekte
 *
 * Vorrat je Groesse nach Art eines Slab-Speichers: eine Seite enthaelt nur
 * gleich grosse Stuecke, vorn steht ihr Kopf. Belegen und Freigeben kosten
 * immer gleich viel. Je Vorrat bleibt hoechstens eine leere Seite liegen,
 * alle weiteren gehen zurueck. */
#include "kern.h"
#include "hal.h"
#include "list.h"

#define SLAB_MAGIC  0x534C

struct slab {                           /* Kopf jeder Seite */
    struct list node;                   /* in partial, nur mit freiem Platz */
    struct kcache *cache;
    void *free;                         /* Kette der freien Stuecke */
    uint16_t used, magic;
};

static uint32_t slab_pages;

static unsigned per_page(const struct kcache *c)
{
    return (PAGE_SIZE - sizeof(struct slab)) / c->size;
}

static struct slab *slab_new(struct kcache *c)
{
    uint32_t phys = page_alloc();
    struct slab *s;
    char *p;
    unsigned n;

    if (phys == NOPAGE)
        return 0;
    s = hal_p2v(phys);
    s->cache = c;
    s->used = 0;
    s->magic = SLAB_MAGIC;
    s->free = 0;
    p = (char *)(s + 1);
    for (n = per_page(c); n; n--, p += c->size) {
        *(void **)p = s->free;
        s->free = p;
    }
    list_add_head(&c->partial, &s->node);
    c->empty++;
    slab_pages++;
    return s;
}

void *kcache_alloc(struct kcache *c)
{
    uint32_t f = hal_irq_save();
    struct slab *s;
    void *p = 0;

    if (!c->partial.next) {             /* erster Gebrauch */
        list_init(&c->partial);
        c->size = (uint16_t)((c->size + 7) & ~7);
    }
    s = list_empty(&c->partial) ? slab_new(c)
        : list_entry(c->partial.next, struct slab, node);
    if (s) {
        p = s->free;
        s->free = *(void **)p;
        if (!s->used++)
            c->empty--;
        if (!s->free)
            list_del(&s->node);         /* voll: nicht mehr anbieten */
    }
    hal_irq_restore(f);
    return p;
}

void kfree(void *p)
{
    uint32_t f;
    struct slab *s = (struct slab *)((uint32_t)p & ~(PAGE_SIZE - 1));
    struct kcache *c;

    if (!p)
        return;
    f = hal_irq_save();
    if (s->magic != SLAB_MAGIC || !s->used ||
        ((char *)p - (char *)(s + 1)) % s->cache->size)
        panic("kfree: %08x gehört zu keinem Vorrat", (unsigned)p);
    c = s->cache;
    if (!s->free)
        list_add_head(&c->partial, &s->node);
    *(void **)p = s->free;
    s->free = p;
    if (!--s->used) {
        list_del(&s->node);
        if (c->empty) {
            s->magic = 0;
            slab_pages--;
            page_free(hal_v2p(s));
        } else {                        /* eine behalten, aber zuletzt */
            c->empty++;
            list_add_tail(&c->partial, &s->node);
        }
    }
    hal_irq_restore(f);
}

/* Groessen, die eine Seite gut fuellen */
static struct kcache sizes[] = {
    { .size = 16 }, { .size = 32 }, { .size = 64 }, { .size = 128 },
    { .size = 248 }, { .size = 504 }, { .size = 1016 }, { .size = 2032 },
};

void *kmalloc(size_t n)
{
    unsigned i;
    for (i = 0; i < sizeof sizes / sizeof *sizes; i++)
        if (n <= sizes[i].size)
            return kcache_alloc(&sizes[i]);
    return 0;                           /* groesser: page_alloc */
}

uint32_t kmem_pages(void) { return slab_pages; }
