/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Kernelaufrufe der nativen API (include/nkapi.h)
 *
 * Alles vom Programm ist ungeprueft: Zeiger nur ueber copy_in/copy_out,
 * Handles nur ueber handle_get, Strukturen erst kopieren, dann pruefen. */
#include "proc.h"

#define ME (current->proc)

static struct kobj *obj(uint32_t h, int kind, int32_t *err)
{
    struct kobj *k = handle_get(&ME->h, (int32_t)h);
    if (k && k->kind != kind) {
        kobj_put(k);
        k = 0;
    }
    if (!k)
        *err = NK_E_HANDLE;
    return k;
}

/* neues Objekt als Handle; scheitert das, verschwindet es wieder */
static int32_t give(struct kobj *k)
{
    int32_t r = handle_new(&ME->h, k);
    if (r < 0)
        kobj_put(k);
    return r;
}

static int32_t sys_exit(const uint32_t *a)
{
    proc_end(ME, NKS_EXIT, (int32_t)a[0]);
    return 0;                           /* endet auf dem Rueckweg */
}

static int32_t sys_write(const uint32_t *a)
{
    char b[128];
    int32_t r = 0;
    uint32_t done = 0, n;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);

    if (!k)
        return r;
    if (a[2] > 0x7FFFFFFFUL)
        r = NK_E_ARG;
    while (!r && done < a[2] && !ME->dying) {
        n = a[2] - done;
        if (n > sizeof b)
            n = sizeof b;
        r = copy_in(b, a[1] + done, n);
        if (!r) {
            cons_write(b, n);
            done += n;
        }
    }
    kobj_put(k);
    return r ? r : (int32_t)done;
}

static int32_t sys_close(const uint32_t *a)
{
    return handle_close(&ME->h, (int32_t)a[0]);
}

static int32_t sys_create(const uint32_t *a)
{
    static const uint8_t art[] = { WO_MANUAL, WO_AUTO, WO_SEM, WO_MUTEX };
    struct ksync *s;
    if (a[0] >= sizeof art || (int32_t)a[1] < 0)
        return NK_E_ARG;
    s = ksync_new(art[a[0]], (int32_t)a[1]);
    return s ? give(&s->k) : NK_E_NOMEM;
}

static int32_t sys_signal(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SYNC, &r);
    struct mutex *m;
    uint32_t f;

    if (!k)
        return r;
    m = &((struct ksync *)k)->m;
    switch (m->o.type) {
    case WO_MUTEX:
        if (m->owner == current)
            mutex_unlock(m);
        else
            r = NK_E_DENIED;
        break;
    case WO_SEM:
        f = hal_irq_save();             /* Ueberlauf ausschliessen */
        if (!a[1] || a[1] > 0x7FFFFFFFUL - (uint32_t)m->o.count)
            r = NK_E_ARG;
        else
            sem_post(&m->o, (int32_t)a[1]);
        sched_end(f);
        break;
    default:
        event_set(&m->o);
    }
    kobj_put(k);
    return r;
}

static int32_t sys_reset(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SYNC, &r);
    struct waitobj *o;

    if (!k)
        return r;
    o = k->wo;
    if (o->type == WO_MANUAL || o->type == WO_AUTO)
        event_reset(o);
    else
        r = NK_E_HANDLE;
    kobj_put(k);
    return r;
}

static int32_t do_wait(uint32_t list, uint32_t n, uint32_t all, uint32_t ms)
{
    int32_t h[n];
    struct kobj *k[n];
    struct waitobj *o[n];
    uint32_t i, j, got = 0;
    int32_t r = copy_in(h, list, n * sizeof *h);

    for (i = 0; !r && i < n; i++) {
        k[i] = handle_get(&ME->h, h[i]);
        if (!k[i]) {
            r = NK_E_HANDLE;
            break;
        }
        got++;
        o[i] = k[i]->wo;
        if (!o[i])
            r = NK_E_HANDLE;            /* darauf kann man nicht warten */
        for (j = 0; all && j < i; j++)
            if (o[j] == o[i])
                r = NK_E_ARG;
    }
    if (!r) {
        r = wait_user(o, n, (int)all, ms);
        if (r == WAIT_TIMEOUT)
            r = NK_E_TIMEOUT;
        else if (r == WAIT_KILLED)
            r = NK_E_INTR;
    }
    for (i = 0; i < got; i++)
        kobj_put(k[i]);
    return r;
}

static int32_t sys_wait(const uint32_t *a)
{
    struct waitobj nie, *o = &nie;
    if (a[1] > WAIT_MAX || a[2] > 1)
        return NK_E_ARG;
    if (a[1])
        return do_wait(a[0], a[1], a[2], a[3]);
    event_init(&nie, WO_MANUAL, 0);     /* nur schlafen */
    return wait_user(&o, 1, 0, a[3]) == WAIT_KILLED ? NK_E_INTR : 0;
}

static int32_t sys_proc_start(const uint32_t *a)
{
    struct nk_start u;
    struct start s;
    struct process *p;
    char *args = 0;
    int32_t r = copy_in(&u, a[0], sizeof u);
    unsigned i;

    if (r)
        return r;
    memset(&s, 0, sizeof s);
    if (!u.name_len || u.name_len >= sizeof s.name || u.args_len > NK_ARGMAX)
        return NK_E_ARG;
    r = copy_in(s.name, (uint32_t)u.name, u.name_len);
    if (r)
        return r;
    args = kmalloc(u.args_len + 1);
    if (!args)
        return NK_E_NOMEM;
    r = copy_in(args, (uint32_t)u.args, u.args_len);
    for (i = 0; !r && i < NK_NSTD; i++)
        if (u.std[i] != -1 && !(s.std[i] = handle_get(&ME->h, u.std[i])))
            r = NK_E_HANDLE;
    s.args = args;
    s.args_len = u.args_len;
    s.filter = u.filter & ME->filter;
    if (!r)
        r = proc_start(&s, &p);
    if (!r) {
        r = handle_new(&ME->h, &p->k);
        if (r < 0) {
            proc_end(p, NKS_KILLED, r);
            kobj_put(&p->k);
        }
    }
    for (i = 0; i < NK_NSTD; i++)
        if (s.std[i])
            kobj_put(s.std[i]);
    kfree(args);
    return r;
}

static int32_t sys_proc_kill(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_PROC, &r);
    if (k) {
        proc_end((struct process *)k, NKS_KILLED, (int32_t)a[1]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_proc_info(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_PROC, &r);
    if (k) {
        struct process *p = (struct process *)k;
        struct nk_procinfo i;
        memcpy(&i, &p->info, sizeof i);
        if (!p->done.count)
            i.state = NKS_RUN;          /* endet gerade erst */
        r = copy_out(a[1], &i, sizeof i);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_thread_start(const uint32_t *a)
{
    struct thread *t;
    int32_t r;
    /* Echtzeit vergibt spaeter nur, wer dafuer angemeldet ist */
    if (a[0] < USER_LO || a[0] >= USER_HI || !a[3] || a[3] >= PRIO_RT)
        return NK_E_ARG;
    r = proc_thread(ME, a[0], a[1], a[2], (int)a[3], &t);
    return r < 0 ? r : give(&t->k);
}

static int32_t sys_thread_exit(const uint32_t *a)
{
    (void)a;
    proc_leave();
}

static int32_t sys_yield(const uint32_t *a)
{
    (void)a;
    thread_yield();
    return 0;
}

static int32_t sys_mem_alloc(const uint32_t *a)
{
    return vm_alloc(&ME->vm, a[0], a[1], a[2]);
}
static int32_t sys_mem_free(const uint32_t *a)
{
    return vm_free(&ME->vm, a[0], a[1]);
}
static int32_t sys_mem_protect(const uint32_t *a)
{
    return vm_protect(&ME->vm, a[0], a[1], a[2]);
}

static int32_t sys_clock(const uint32_t *a)
{
    uint64_t c = hal_clock(), us;
    us = c / HAL_CLOCK_HZ * 1000000 +
         c % HAL_CLOCK_HZ * 1000000 / HAL_CLOCK_HZ;
    return copy_out(a[0], &us, sizeof us);
}

static int32_t sys_filter(const uint32_t *a)
{
    ME->filter &= a[0];                 /* nur enger, nie weiter */
    return 0;
}

static int32_t sys_sysinfo(const uint32_t *a)
{
    struct nk_sysinfo s;
    s.free_pages = pmem_free_pages();
    s.threads = sched_threads;
    s.procs = nprocs;
    s.switches = sched_switches;
    return copy_out(a[0], &s, sizeof s);
}

static int32_t (*const calls[NK_NCALLS])(const uint32_t *) = {
    [NK_EXIT] = sys_exit,               [NK_WRITE] = sys_write,
    [NK_CLOSE] = sys_close,             [NK_CREATE] = sys_create,
    [NK_SIGNAL] = sys_signal,           [NK_RESET] = sys_reset,
    [NK_WAIT] = sys_wait,               [NK_PROC_START] = sys_proc_start,
    [NK_PROC_KILL] = sys_proc_kill,     [NK_PROC_INFO] = sys_proc_info,
    [NK_THREAD_START] = sys_thread_start,
    [NK_THREAD_EXIT] = sys_thread_exit, [NK_YIELD] = sys_yield,
    [NK_MEM_ALLOC] = sys_mem_alloc,     [NK_MEM_FREE] = sys_mem_free,
    [NK_MEM_PROTECT] = sys_mem_protect, [NK_CLOCK] = sys_clock,
    [NK_FILTER] = sys_filter,           [NK_SYSINFO] = sys_sysinfo,
};
_Static_assert(NK_NCALLS <= 32, "Filter hat 32 Bit");

int32_t syscall(uint32_t nr, const uint32_t a[5])
{
    if (nr >= NK_NCALLS)
        return NK_E_NOCALL;
    if (!(ME->filter >> nr & 1))
        return NK_E_DENIED;
    return calls[nr](a);
}
