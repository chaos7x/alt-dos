/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Kernelobjekte und Handles
 *
 * Jedes Objekt zaehlt seine Verweise; ein Handle ist einer davon. Wer ein
 * Handle aufloest, haelt fuer die Dauer des Aufrufs einen eigenen Verweis:
 * schliesst ein anderer Thread es inzwischen, bleibt das Objekt gueltig. */
#include "proc.h"
#include "fs.h"
#include "net/net.h"

struct kobj nulldev = { .refs = 1, .kind = KO_NULL };

void kobj_get(struct kobj *k)
{
    uint32_t f = hal_irq_save();
    k->refs++;
    hal_irq_restore(f);
}

void kobj_put(struct kobj *k)
{
    uint32_t f = hal_irq_save();
    int last = --k->refs == 0;

    if (last && k->kind == KO_SYNC) {
        /* ein gehaltener Mutex verschwindet: warten kann keiner mehr,
         * Wartende haben einen Verweis */
        struct mutex *m = &((struct ksync *)k)->m;
        if (m->owner)
            list_del(&m->held);
        if (((struct ksync *)k)->brk.next)
            list_del(&((struct ksync *)k)->brk);
    }
    hal_irq_restore(f);
    if (last && (k->kind == KO_PIPER || k->kind == KO_PIPEW)) {
        pipe_close(k);
        return;
    }
    if (last && k->kind == KO_CONSOLE) {
        cons_free((struct console *)k);
        return;
    }
    if (last && k->kind == KO_SOCK) {
        sock_close(k);
        return;
    }
    if (last && k->kind == KO_FS) {
        ufs_close(k);
        return;
    }
    if (last && k->kind == KO_DISPLAY) {
        disp_close(k);
        return;
    }
    if (last && k->kind == KO_VIEW) {
        cons_view_close(k);
        return;
    }
    if (last && k->kind == KO_PORT) {
        port_close(k);
        return;
    }
    if (last && k->kind == KO_SERIAL) {
        serial_close(k);
        return;
    }
    if (last && k->kind == KO_PARALLEL) {
        parport_close(k);
        return;
    }
    if (last && k->kind == KO_SOUND) {
        snd_close(k);
        return;
    }
    if (last && k->kind == KO_FILE)
        file_close(((struct file *)k)->vn, ((struct file *)k)->flags);
    if (last)
        kfree(k);                       /* k steht ueberall vorn */
}

struct ksync *ksync_new(int type, int32_t start)
{
    struct ksync *s = kmalloc(sizeof *s);
    if (!s)
        return 0;
    s->k.refs = 1;
    s->k.kind = KO_SYNC;
    s->k.wo = &s->m.o;
    s->brk.next = 0;
    mutex_init(&s->m);
    if (type == WO_SEM)
        sem_init(&s->m.o, start);
    else if (type != WO_MUTEX)
        event_init(&s->m.o, type, start);
    return s;
}

/* --- Handles ------------------------------------------------------------ */

static int grow(struct handles *h, uint32_t n)      /* Interrupts aus */
{
    struct kobj **t;
    if (n > HANDLE_MAX)
        return NK_E_NOMEM;
    t = kmalloc(n * sizeof *t);
    if (!t)
        return NK_E_NOMEM;
    memset(t, 0, n * sizeof *t);
    if (h->tab)
        memcpy(t, h->tab, h->n * sizeof *t);
    kfree(h->tab);
    h->tab = t;
    h->n = n;
    return 0;
}

int32_t handle_new(struct handles *h, struct kobj *k)
{
    uint32_t f = hal_irq_save(), i;
    int32_t r;

    /* kleinste freie Nummer; 0-2 sind Ein- und Ausgabe, auch wenn sie leer
     * sind: sonst erbte ein Kind dort eine Datei */
    for (i = NK_NSTD; i < h->n && h->tab[i]; i++)
        ;
    if (i >= h->n && (r = grow(h, !h->n ? HANDLE_MIN :
                               h->n == 256 ? HANDLE_MAX : h->n * 2)) < 0)
        goto out;
    h->tab[i] = k;
    r = (int32_t)i;
out:
    hal_irq_restore(f);
    return r;
}

/* fester Platz im neuen Prozess, noch ohne Threads */
int handle_set(struct handles *h, uint32_t nr, struct kobj *k)
{
    if (!h->n && grow(h, HANDLE_MIN))
        return NK_E_NOMEM;
    kobj_get(k);
    h->tab[nr] = k;
    return 0;
}

int32_t handle_put(struct handles *h, uint32_t nr, struct kobj *k)
{
    uint32_t f = hal_irq_save();
    struct kobj *alt = 0;
    int32_t r = nr < h->n ? 0 : NK_E_ARG;
    if (!h->n && nr < HANDLE_MIN)
        r = grow(h, HANDLE_MIN);
    if (!r) {
        alt = h->tab[nr];
        h->tab[nr] = k;
        r = (int32_t)nr;
    }
    hal_irq_restore(f);
    if (alt)
        kobj_put(alt);
    return r;
}

struct kobj *handle_get(struct handles *h, int32_t nr)
{
    uint32_t f = hal_irq_save();
    struct kobj *k = (uint32_t)nr < h->n ? h->tab[nr] : 0;
    if (k)
        k->refs++;
    hal_irq_restore(f);
    return k;
}

int handle_close(struct handles *h, int32_t nr)
{
    uint32_t f = hal_irq_save();
    struct kobj *k = (uint32_t)nr < h->n ? h->tab[nr] : 0;
    if (k)
        h->tab[nr] = 0;
    hal_irq_restore(f);
    if (!k)
        return NK_E_HANDLE;
    kobj_put(k);
    return 0;
}

void handle_close_all(struct handles *h)
{
    uint32_t i;
    for (i = 0; i < h->n; i++)
        if (h->tab[i])
            handle_close(h, (int32_t)i);
    i = hal_irq_save();                 /* proc_next liest mit */
    kfree(h->tab);
    h->tab = 0;
    h->n = 0;
    hal_irq_restore(i);
}
