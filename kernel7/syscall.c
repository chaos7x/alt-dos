/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Kernelaufrufe der nativen API (include/nkapi.h)
 *
 * Alles vom Programm ist ungeprueft: Zeiger nur ueber copy_in/copy_out,
 * Handles nur ueber handle_get, Strukturen erst kopieren, dann pruefen. */
#include "proc.h"
#include "cd.h"
#include "dev.h"
#include "fs.h"
#include "net/net.h"
#include "drivers/mouse.h"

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

static int32_t write_file(struct file *f, const uint32_t *a)
{
    uint32_t at = a[3];
    int32_t r;
    if (!(f->flags & NKF_WRITE))
        return NK_E_DENIED;
    if (f->flags & NKF_VOLUME)
        return a[3] == NK_POS && a[4] == NK_POS ? NK_E_ARG
               : vol_write(f->vn->vol, a[1], a[2], (uint64_t)a[4] << 32 | a[3]);
    if (a[3] != NK_POS || a[4] != NK_POS)
        return a[4] ? NK_E_FULL : file_write(f->vn, a[1], a[2], &at, 0);
    mutex_lock(&f->lock);
    r = file_write(f->vn, a[1], a[2], &f->pos, f->flags & NKF_APPEND);
    mutex_unlock(&f->lock);
    return r;
}

static int32_t write_view(struct kobj *k, uint32_t buf, uint32_t len)
{
    uint32_t done;
    uint16_t key;
    for (done = 0; done + 2 <= len && !ME->dying; done += 2) {
        if (copy_in(&key, buf + done, 2))
            return NK_E_PTR;
        if (!cons_view_key(k, key))
            break;
    }
    return (int32_t)done;
}

static int32_t sys_write(const uint32_t *a)
{
    char b[128];
    int32_t r = 0;
    uint32_t done = 0, n;
    struct kobj *k = handle_get(&ME->h, (int32_t)a[0]);

    if (!k)
        return NK_E_HANDLE;
    if (a[2] > 0x7FFFFFFFUL)
        r = NK_E_ARG;
    else if (k->kind == KO_FILE) {
        r = write_file((struct file *)k, a);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_PIPEW || k->kind == KO_NULL) {
        r = k->kind == KO_NULL ? (int32_t)a[2]
            : (a[3] == NK_TRY && a[4] == NK_TRY ? pipe_try : pipe_write)
              (k, a[1], a[2]);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_SOCK) {
        r = sock_send((struct sock *)k, a[1], a[2], 0);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_SERIAL) {
        r = serial_write(k, a[1], a[2], a[3] == NK_TRY && a[4] == NK_TRY);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_SOUND) {
        r = snd_write(k, a[1], a[2], a[3] == NK_TRY && a[4] == NK_TRY);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_PARALLEL) {
        r = lpt_write(k, a[1], a[2], a[3] == NK_TRY && a[4] == NK_TRY);
        kobj_put(k);
        return r;
    } else if (k->kind == KO_VIEW) {
        r = write_view(k, a[1], a[2]);
        kobj_put(k);
        return r;
    } else if (k->kind != KO_CONSOLE)
        r = NK_E_HANDLE;
    while (!r && done < a[2] && !ME->dying) {
        n = a[2] - done;
        if (n > sizeof b)
            n = sizeof b;
        r = copy_in(b, a[1] + done, n);
        if (!r) {
            cons_print((struct console *)k, b, n, a[4] == NK_COLOR ? a[3] & 255 : 0);
            done += n;
        }
    }
    kobj_put(k);
    return r ? r : (int32_t)done;
}

static int32_t sys_close(const uint32_t *a)
{
    struct kobj *k = handle_get(&ME->h, (int32_t)a[0]);
    int32_t r = handle_close(&ME->h, (int32_t)a[0]), w = 0;
    if (k) {
        struct volume *v = k->kind == KO_FILE ? ((struct file *)k)->vn->vol : 0;
        kobj_put(k);
        if (v)                          /* v selbst bleibt immer */
            w = vol_settle(v);
    }
    return r ? r : w;
}

static int32_t sys_create(const uint32_t *a)
{
    static const uint8_t art[] = { WO_MANUAL, WO_AUTO, WO_SEM, WO_MUTEX };
    struct ksync *s;
    if (a[0] == NKO_CONSOLE && a[1]) {
        struct console *c = a[1] > NKC_VIEW ? 0 : cons_new(a[1]);
        return c ? give((struct kobj *)c)
                 : a[1] > NKC_VIEW ? NK_E_ARG : NK_E_NOMEM;
    }
    if (a[0] == NKO_CONSOLE || a[0] == NKO_NULL) {
        struct kobj *k = a[0] == NKO_NULL ? &nulldev : (struct kobj *)ME->con;
        if (!k)
            return NK_E_NOTFOUND;
        kobj_get(k);
        return give(k);
    }
    if (a[0] == NKO_VIEW) {
        int32_t r = 0;
        struct kobj *k = obj(a[1], KO_CONSOLE, &r), *v;
        if (!k)
            return r;
        v = cons_view((struct console *)k, &r);
        kobj_put(k);
        return v ? give(v) : r;
    }
    if (a[0] == NKO_DISPLAY) {
        int32_t r;
        struct kobj *k = disp_there ? disp_open(&r) : 0;
        return k ? give(k) : disp_there ? r : NK_E_NOTFOUND;
    }
    if (a[0] == NKO_SERIAL || a[0] == NKO_PARALLEL) {
        int32_t r;
        struct kobj *k = (a[0] == NKO_SERIAL ? serial_open : lpt_open)(a[1], &r);
        return k ? give(k) : r;
    }
    if (a[0] == NKO_SOUND) {
        int32_t r = NK_E_NOTFOUND;
        struct kobj *k = snd_there ? snd_open(a[1], &r) : 0;
        return k ? give(k) : r;
    }
    if (a[0] == NKO_BREAK) {
        if (!ME->con)
            return NK_E_NOTFOUND;
        s = ksync_new(WO_AUTO, 0);
        if (!s)
            return NK_E_NOMEM;
        cons_add_break(ME->con, s);
        return give(&s->k);
    }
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
    if (((struct ksync *)k)->brk.next) {        /* setzt nur die Tastatur */
        kobj_put(k);
        return NK_E_DENIED;
    }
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
    if (((struct ksync *)k)->brk.next)
        r = NK_E_DENIED;
    else if (o->type == WO_MANUAL || o->type == WO_AUTO)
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
    struct kobj *con = 0;
    char *args = 0, *name, *env;
    uint32_t page;
    int32_t r = copy_in(&u, a[0], sizeof u);
    unsigned i;

    if (r)
        return r;
    memset(&s, 0, sizeof s);
    if (!u.name_len || u.name_len > NK_PATHMAX || u.args_len > NK_ARGMAX ||
        u.env_len > NK_ENVMAX || u.flags & ~7UL || u.prio >= PRIO_RT)
        return NK_E_ARG;
    name = kmalloc(u.name_len + u.args_len);    /* beide hintereinander */
    if (!name)
        return NK_E_NOMEM;
    page = u.env_len ? page_alloc() : 0;
    if (page == NOPAGE) {
        kfree(name);
        return NK_E_NOMEM;
    }
    env = hal_p2v(page);
    args = name + u.name_len;
    r = copy_in(name, (uint32_t)u.name, u.name_len);
    if (!r)
        r = copy_in(args, (uint32_t)u.args, u.args_len);
    if (!r)
        r = copy_in(env, (uint32_t)u.env, u.env_len);
    s.env = env;
    s.env_len = u.env_len;
    s.tied = u.flags & NKB_TIED;
    s.prio = (int)u.prio;
    s.con = ME->con;
    if (u.flags & NKB_NOCONSOLE)
        s.con = 0;
    else if (!r && u.flags & NKB_CONSOLE)
        con = obj((uint32_t)u.con, KO_CONSOLE, &r);
    if (con)
        s.con = (struct console *)con;
    for (i = 0; !r && i < NK_NSTD; i++)
        if (u.std[i] != -1 && !(s.std[i] = handle_get(&ME->h, u.std[i])))
            r = NK_E_HANDLE;
    s.name = name;
    s.name_len = u.name_len;
    s.args = args;
    s.args_len = u.args_len;
    s.filter = u.filter & ((uint64_t)ME->filter[1] << 32 | ME->filter[0]);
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
    if (con)
        kobj_put(con);
    if (page)
        page_free(page);
    kfree(name);
    return r;
}

static int32_t sys_proc_kill(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_PROC, &r);
    if (k) {
        if (((struct process *)k)->fixed)
            r = NK_E_DENIED;
        else
            proc_end((struct process *)k, NKS_KILLED, (int32_t)a[1]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_proc_open(const uint32_t *a)
{
    struct process *p = proc_find(a[0]);
    return p ? give(&p->k) : NK_E_NOTFOUND;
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
    if (a[2] & NKP_SHARE) {
        struct process *p = a[3] ? proc_find(a[3]) : 0;
        int32_t r = NK_E_NOTFOUND;
        if (p || !a[3])
            r = vm_share(&ME->vm, a[0], a[1], a[2] & ~(uint32_t)NKP_SHARE, p ? &p->vm : 0, a[4]);
        if (p)
            kobj_put(&p->k);
        return r;
    }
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
    ME->filter[0] &= a[0];              /* nur enger, nie weiter */
    ME->filter[1] &= a[1];
    return 0;
}

static int32_t sys_sysinfo(const uint32_t *a)
{
    extern char __text[], __init_start[], __init_end[], __end[];
    struct nk_sysinfo s;
    s.free_pages = pmem_free_pages();
    s.threads = sched_threads;
    s.procs = nprocs;
    s.switches = sched_switches;
    s.cache_pages = cache_pages();
    s.total_pages = pmem_total_pages();
    s.dirty_pages = cache_ndirty();
    s.time = now();
    s.idle_pages = cache_idle();
    s.cache_hits = cache_hits;
    s.cache_misses = cache_misses;
    s.kernel_pages = ((uint32_t)(__end - __text) -
                      (uint32_t)(__init_end - __init_start) +
                      pmem_map_bytes() + 3 * PAGE_SIZE - 1) / PAGE_SIZE -
                     freed_pages;       /* + 2: Stapel und Schutzseite */
    s.object_pages = kmem_pages();
    s.stack_pages = sched_threads - 1 + hal_kstack_tables();
    s.table_pages = hal_table_pages() - 2;      /* zwei sind in .bss */
    s.space_pages = hal_as_pages();
    s.low_kb = pmem_low_kb();
    s.lost = cache_lost;
    return copy_out(a[0], &s, sizeof s);
}

/* --- Dateien ------------------------------------------------------------ */

/* Pfad vom Programm; kfree danach */
static int32_t get_path(uint32_t user, uint32_t len, char **out)
{
    int32_t r;
    if (!len || len > NK_PATHMAX)
        return NK_E_ARG;
    *out = kmalloc(len);
    if (!*out)
        return NK_E_NOMEM;
    r = copy_in(*out, user, len);
    if (r)
        kfree(*out);
    return r;
}

static int32_t sys_open(const uint32_t *a)
{
    struct file *f;
    struct vnode *vn;
    char *path;
    int32_t r;

    if (a[2] & ~0xFFUL || (a[2] & NKF_VOLUME &&
                           a[2] & ~(uint32_t)(NKF_VOLUME | NKF_WRITE)) || (a[2] & (NKF_TRUNC | NKF_APPEND) &&
                           !(a[2] & NKF_WRITE)) ||
        (a[2] & NKF_DIR && a[2] & NKF_WRITE))
        return NK_E_ARG;
    r = get_path(a[0], a[1], &path);
    if (r)
        return r;
    r = (a[2] & NKF_VOLUME ? vol_open : path_open)(path, a[1], a[2], &vn);
    kfree(path);
    if (r)
        return r;
    f = kmalloc(sizeof *f);
    if (!f) {
        file_close(vn, a[2]);
        return NK_E_NOMEM;
    }
    f->k.refs = 1;
    f->k.kind = KO_FILE;
    f->k.wo = 0;
    f->vn = vn;
    f->flags = a[2];
    f->pos = 0;
    mutex_init(&f->lock);
    return give(&f->k);
}

static int32_t read_console(struct console *c, uint32_t buf, uint32_t len)
{
    struct waitobj *o = cons_ready(c);
    uint16_t k[16];
    uint32_t n = len / 2 < 16 ? len / 2 : 16;
    int32_t got;
    if (!n)
        return NK_E_ARG;
    /* zwei Leser: wer leer ausgeht, wartet weiter */
    while (!(got = cons_read(c, k, n)))
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED)
            return NK_E_INTR;
    if (got < 0)
        return 0;                       /* Sitzung geschlossen */
    return copy_out(buf, k, (uint32_t)got * 2) ? NK_E_PTR : got * 2;
}

static int32_t read_screen(uint32_t buf, uint32_t len)
{
    uint32_t e;
    if (len != sizeof e)
        return NK_E_ARG;
    e = cons_events();
    return copy_out(buf, &e, sizeof e) ? NK_E_PTR : (int32_t)sizeof e;
}

static int32_t read_view(struct kobj *k, uint32_t buf, uint32_t len)
{
    struct nk_view h;
    uint16_t line[80];
    uint32_t at = sizeof h, r;
    if (len < NK_VIEWMAX)
        return NK_E_ARG;
    cons_view_get(k, &h);
    if (copy_out(buf, &h, sizeof h))
        return NK_E_PTR;
    for (r = 0; h.rows >> r; r++)
        if (h.rows >> r & 1) {
            cons_view_row(k, r, line);
            if (copy_out(buf + at, line, sizeof line))
                return NK_E_PTR;
            at += sizeof line;
        }
    return (int32_t)at;
}

/* Der Weg jeder gelesenen Seite: Cache -> Programm, eine Kopie */
static int32_t read_file(struct vnode *vn, uint32_t buf, uint32_t len,
                         uint32_t pos)
{
    uint32_t done = 0;
    int32_t r = 0;

    if (pos >= vn->n.size)
        return 0;
    if (len > vn->n.size - pos)
        len = vn->n.size - pos;
    while (done < len && !ME->dying) {
        struct cpage *p;
        uint32_t o = (pos + done) & (PAGE_SIZE - 1), n = PAGE_SIZE - o;
        if (n > len - done)
            n = len - done;
        r = cache_get(vn, (pos + done) >> PAGE_SHIFT, &p);
        if (r)
            break;
        r = copy_out(buf + done, (char *)hal_p2v(p->phys) + o, n);
        cache_put(p);
        if (r)
            break;
        done += n;
    }
    return done ? (int32_t)done : r;    /* der Fehler kommt beim naechsten */
}

static int32_t sys_read(const uint32_t *a)
{
    struct kobj *k = handle_get(&ME->h, (int32_t)a[0]);
    int32_t r = NK_E_HANDLE;

    if (!k)
        return r;
    if (a[2] > 0x7FFFFFFFUL)
        r = NK_E_ARG;
    else if (k->kind == KO_CONSOLE)
        r = read_console((struct console *)k, a[1], a[2]);
    else if (k->kind == KO_SCREEN)
        r = read_screen(a[1], a[2]);
    else if (k->kind == KO_PIPER)
        r = pipe_read(k, a[1], a[2]);
    else if (k->kind == KO_DISPLAY)
        r = disp_read(k, a[1], a[2]);
    else if (k->kind == KO_VIEW)
        r = read_view(k, a[1], a[2]);
    else if (k->kind == KO_SERIAL)
        r = serial_read(k, a[1], a[2], a[3] == NK_TRY && a[4] == NK_TRY);
    else if (k->kind == KO_SOUND)
        r = snd_read(k, a[1], a[2], a[3] == NK_TRY && a[4] == NK_TRY);
    else if (k->kind == KO_SOCK)
        r = sock_recv((struct sock *)k, a[1], a[2], 0, WAIT_FOREVER);
    else if (k->kind == KO_NULL)
        r = 0;
    else if (k->kind == KO_FILE && !(((struct file *)k)->vn->n.attr & NKA_DIR)) {
        struct file *f = (struct file *)k;
        if (f->flags & NKF_VOLUME)
            r = a[3] == NK_POS && a[4] == NK_POS ? NK_E_ARG
                : vol_read(f->vn->vol, a[1], a[2], (uint64_t)a[4] << 32 | a[3]);
        else if (a[3] == NK_POS && a[4] == NK_POS) {
            mutex_lock(&f->lock);
            r = read_file(f->vn, a[1], a[2], f->pos);
            if (r > 0)
                f->pos += (uint32_t)r;
            mutex_unlock(&f->lock);
        } else
            r = a[4] ? 0 : read_file(f->vn, a[1], a[2], a[3]);
    }
    kobj_put(k);
    return r;
}

static void fill_info(struct nk_fileinfo *i, const struct fsnode *n)
{
    i->size_lo = n->size;
    i->size_hi = 0;
    i->attr = n->attr;
    i->mtime = n->mtime;
    i->kind = NKH_FILE;
}

static int32_t sys_readdir(const uint32_t *a)
{
    int32_t r = 0;
    struct file *f = (struct file *)obj(a[0], KO_FILE, &r);
    struct nk_dirent *d;
    struct fsnode n;
    struct volume *v;

    if (!f)
        return r;
    d = kmalloc(sizeof *d);
    if (!(f->vn->n.attr & NKA_DIR))
        r = NK_E_HANDLE;
    else if (!d)
        r = NK_E_NOMEM;
    else {
        v = f->vn->vol;
        mutex_lock(&v->lock);           /* schuetzt auch f->pos */
        memset(d->name, 0, sizeof d->name);     /* der kurze Name ist freiwillig */
        r = v->fs->readdir(f->vn, &f->pos, &n, d->name);
        mutex_unlock(&v->lock);
        if (!r) {
            fill_info(&d->i, &n);
            d->name_len = strlen(d->name);
            d->name[sizeof d->name - 1] = 0;
            r = d->name_len + 1 < sizeof d->name ? strlen(d->name + d->name_len + 1) + 1 : 0;
            r = copy_out(a[1], d, offsetof(struct nk_dirent, name) +
                                  d->name_len + 1 + (uint32_t)r);
        }
    }
    kfree(d);
    kobj_put(&f->k);
    return r;
}

static int32_t sys_fileinfo(const uint32_t *a)
{
    struct kobj *k = handle_get(&ME->h, (int32_t)a[0]);
    struct nk_fileinfo i;
    int kind;
    if (!k)
        return NK_E_HANDLE;
    kind = k->kind;
    memset(&i, 0, sizeof i);
    if (kind == KO_FILE)
    {
        fill_info(&i, &((struct file *)k)->vn->n);
        i.pos_lo = ((struct file *)k)->pos;
        if (((struct file *)k)->flags & NKF_VOLUME) {
            const struct volume *v = ((struct file *)k)->vn->vol;
            uint64_t n = v->fs ? v->sectors : v->dev->sectors;
            i.kind = NKH_VOLUME;
            i.size_lo = (uint32_t)n << 9;
            i.size_hi = (uint32_t)(n >> 23);
        }
    }
    else
        i.kind = kind == KO_CONSOLE ? NKH_CONSOLE : kind == KO_NULL ? NKH_NULL
                        : kind == KO_SERIAL ? NKH_SERIAL
                        : kind == KO_PARALLEL ? NKH_PARALLEL
                        : kind == KO_SOUND ? NKH_SOUND
                                                                   : NKH_PIPE;
    kobj_put(k);
    if (kind != KO_FILE && kind != KO_CONSOLE && kind != KO_NULL &&
        kind != KO_PIPER && kind != KO_PIPEW && kind != KO_SERIAL &&
        kind != KO_PARALLEL && kind != KO_SOUND)
        return NK_E_HANDLE;
    return copy_out(a[1], &i, sizeof i);
}

static int32_t sys_remove(const uint32_t *a)
{
    char *path;
    int32_t r = get_path(a[0], a[1], &path);
    if (r)
        return r;
    r = path_remove(path, a[1]);
    kfree(path);
    return r;
}

static int32_t sys_rename(const uint32_t *a)
{
    char *alt, *neu;
    int32_t r = a[4] & ~1UL ? NK_E_ARG : get_path(a[0], a[1], &alt);
    if (r)
        return r;
    r = get_path(a[2], a[3], &neu);
    if (!r) {
        r = path_rename(alt, a[1], neu, a[3], (int)a[4]);
        kfree(neu);
    }
    kfree(alt);
    return r;
}

static int32_t sys_setinfo(const uint32_t *a)
{
    int32_t r = 0;
    struct nk_fileinfo i;
    struct volume *v;
    struct file *f;

    r = copy_in(&i, a[1], sizeof i);
    if (r)
        return r;
    if (a[2] & ~15UL || i.attr & ~(uint32_t)(NKA_READONLY | NKA_HIDDEN |
                                            NKA_SYSTEM | NKA_ARCHIVE))
        return NK_E_ARG;
    f = (struct file *)obj(a[0], KO_FILE, &r);
    if (!f)
        return r;
    if (f->flags & NKF_VOLUME) {
        kobj_put(&f->k);
        return NK_E_HANDLE;
    }
    /* Attribute auch ohne NKF_WRITE: sonst bliebe "nur lesen" fuer immer */
    if ((a[2] & NKI_SIZE && !(f->flags & NKF_WRITE)) || (a[2] & 7 && f->vn->n.id == ID_ROOT))
        r = NK_E_DENIED;
    else if (a[2] & NKI_SIZE)
        r = i.size_hi ? NK_E_FULL : file_resize(f->vn, i.size_lo);
    if (!r && a[2] & NKI_POS) {
        if (i.pos_hi)
            r = NK_E_ARG;
        mutex_lock(&f->lock);
        if (!r)
            f->pos = i.pos_lo;
        mutex_unlock(&f->lock);
    }
    v = f->vn->vol;
    mutex_lock(&v->lock);
    if (!r && a[2] & (NKI_ATTR | NKI_TIME))
        r = v->fs->prepare(v);
    if (!r && a[2] & (NKI_ATTR | NKI_TIME) && v->fs->setinfo)
        r = v->fs->setinfo(f->vn, a[2] & (NKI_ATTR | NKI_TIME), i.attr, i.mtime);
    else if (!r && a[2] & (NKI_ATTR | NKI_TIME)) {
        if (a[2] & NKI_ATTR)
            f->vn->n.attr = i.attr | (f->vn->n.attr & NKA_DIR);
        if (a[2] & NKI_TIME)
            f->vn->n.mtime = i.mtime;
        vnode_changed(f->vn);
        vol_wake(v);
    }
    mutex_unlock(&v->lock);
    kobj_put(&f->k);
    return r;
}

static int32_t sys_sync(const uint32_t *a)
{
    int32_t r = 0;
    struct file *f;
    if (a[0] == 0xFFFFFFFFUL)
        return vol_sync(0);
    f = (struct file *)obj(a[0], KO_FILE, &r);
    if (!f)
        return r;
    r = vol_sync(f->vn->vol);
    kobj_put(&f->k);
    return r;
}

static int32_t sys_volinfo(const uint32_t *a)
{
    uint32_t n = (a[0] | 0x20) - 'a';
    struct nk_volinfo i;
    struct volume *v;
    uint32_t k;
    int32_t r;
    if (n >= 26 || !volumes[n])
        return NK_E_NOTFOUND;
    v = volumes[n];
    memset(&i, 0, sizeof i);
    r = vol_enter(v);
    if (!r) {
        r = v->fs->space(v, &i.free_kb);
        if (r && v->dev->kind == BK_SERVED)     /* der Server ist weg, das */
            r = 0;                              /* Laufwerk nicht */
        i.total_kb = v->total_kb;
        memcpy(i.fs, v->type, sizeof i.fs);
        for (n = k = 0; v->label[n]; n++)
            k += utf8_put(i.label + k, cp437_uni((uint8_t)v->label[n]));
        i.serial = v->serial;
        i.flags = v->dirty_mount ? NKV_DIRTY : 0;
        mutex_unlock(&v->lock);
    } else if (r == NK_E_FORMAT) {
        i.total_kb = v->sectors >> 1;
        i.flags = NKV_RAW;
        r = 0;
    } else if (r == NK_E_NOMEDIA) {
        i.flags = NKV_NOMEDIA;
        r = 0;
    }
    if (r)
        return r;
    i.flags |= (v->failed ? NKV_FAILED : 0) | (v->lost ? NKV_LOST : 0) |
               (v->ro ? NKV_FSRO : 0) | (v->gpt ? NKV_GPT : 0) | (v->dev->ro ? NKV_READONLY : 0) |
               (v->dev->kind == BK_FLOPPY ? NKV_FLOPPY :
                v->dev->kind == BK_SERVED ? NKV_SERVED : v->dev->kind ? NKV_CD : 0) |
               (v->dev->eject || v->dev->kind == BK_CD ? NKV_EJECT : 0);
    i.start_lo = (uint32_t)v->start;
    i.start_hi = (uint32_t)(v->start >> 32);
    i.sectors_lo = v->sectors;
    i.type = v->ptype;
    i.spt = v->spt;
    i.heads = v->heads;
    i.disk = blk_nr(v->dev);
    return copy_out(a[1], &i, sizeof i);
}

static int32_t sys_dev_next(const uint32_t *a)
{
    struct nk_devinfo i;
    int32_t r = dev_next(a[0], &i);
    return r ? r : copy_out(a[1], &i, sizeof i);
}

static int32_t sys_diskinfo(const uint32_t *a)
{
    struct nk_diskinfo d;
    int32_t r = blk_info(a[0], &d);
    return r ? r : copy_out(a[1], &d, sizeof d);
}

static int32_t sys_diskscan(const uint32_t *a)
{
    int32_t r = 0;
    struct file *f = (struct file *)obj(a[0], KO_FILE, &r);
    if (!f)
        return r;
    r = f->vn->vol->fs ? NK_E_HANDLE :
        f->flags & NKF_WRITE ? blk_rescan(f->vn->vol) : NK_E_DENIED;
    kobj_put(&f->k);
    return r;
}

static int32_t sys_volset(const uint32_t *a)
{
    uint32_t n = (a[0] | 0x20) - 'a', k, len;
    struct nk_volinfo i;
    struct volume *v;
    const char *s = i.label;
    char l[12];
    int32_t r;
    if (n >= 26 || !(v = volumes[n]))
        return NK_E_NOTFOUND;
    if (a[2] != NKVI_LABEL)
        return NK_E_ARG;
    r = copy_in(&i, a[1], sizeof i);
    if (r)
        return r;
    i.label[sizeof i.label - 1] = 0;
    for (k = 0, len = strlen(s); len; k++)
        if (k == sizeof l - 1 || !(l[k] = (char)uni_cp437(utf8_get(&s, &len))))
            return NK_E_ARG;
    l[k] = 0;
    r = vol_enter(v);
    if (r)
        return r;
    r = v->fs->prepare(v);
    if (!r)
        r = v->fs->label(v, l);
    vol_wake(v);
    mutex_unlock(&v->lock);
    return r;
}

/* zwei Enden als Handles nach user */
static int32_t give_two(struct kobj **e, uint32_t user)
{
    int32_t h[2], r;
    h[0] = give(e[0]);
    h[1] = give(e[1]);
    r = h[0] < 0 ? h[0] : h[1] < 0 ? h[1] : copy_out(user, h, sizeof h);
    if (r) {
        handle_close(&ME->h, h[0]);     /* negativ: nichts */
        handle_close(&ME->h, h[1]);
    }
    return r;
}

static int32_t sys_pipe(const uint32_t *a)
{
    struct kobj *e[2];
    int32_t r = pipe_new(&e[0], &e[1]);
    return r ? r : give_two(e, a[0]);
}

static int32_t sys_port(const uint32_t *a)
{
    int32_t r;
    struct kobj *k = port_new(a[0], a[1], &r);
    return k ? give(k) : r;
}

static int32_t sys_connect(const uint32_t *a)
{
    struct kobj *e[2];
    int32_t r = port_connect(a[0], a[1], e, ME->id);
    return r ? r : give_two(e, a[2]);
}

static int32_t sys_accept(const uint32_t *a)
{
    struct kobj *e[2], *k;
    int32_t r = 0;
    k = obj(a[0], KO_PORT, &r);
    if (k) {
        r = port_accept(k, e);
        kobj_put(k);
    }
    if (r > 0) {
        int32_t g = give_two(e, a[1]);
        r = g ? g : r;
    }
    return r;
}

static int32_t sys_serial(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SERIAL, &r);
    if (k) {
        r = serial_ctl(k, a[1], a[2]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_sound(const uint32_t *a)
{
    static struct mutex one = MUTEX_INIT(one);
    int32_t r = 0;
    struct kobj *k;
    struct waitobj never, *w = &never;
    if (a[1] == NKS_BEEP) {
        if (a[2] && (a[2] < 20 || a[2] > 20000))
            return NK_E_ARG;
        mutex_lock(&one);
        event_init(&never, WO_MANUAL, 0);
        hal_beep(a[2]);
        wait_user(&w, 1, 0, a[3] < 10000 ? a[3] : 10000);
        hal_beep(0);
        mutex_unlock(&one);
        return 0;
    }
    k = obj(a[0], KO_SOUND, &r);
    if (k) {
        r = snd_ctl(k, a);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_cd(const uint32_t *a)
{
    uint32_t n = (a[0] | 0x20) - 'a';
    struct volume *v = n < 26 ? volumes[n] : 0;
    return !v ? NK_E_NOTFOUND : v->dev->kind == BK_CD ? cd_ctl(v, a[1], a[2], a[3]) :
           a[1] == NKCD_EJECT ? blk_eject(v) : NK_E_DENIED;
}

static int32_t sys_display(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_DISPLAY, &r);
    if (k) {
        r = disp_ctl(k, a);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_dup(const uint32_t *a)
{
    struct kobj *k = handle_get(&ME->h, (int32_t)a[0]), *alt;
    int32_t r;
    if (!k)
        return NK_E_HANDLE;
    if (a[1] == 0xFFFFFFFFUL)
        return give(k);
    alt = a[1] < NK_NSTD ? handle_get(&ME->h, (int32_t)a[1]) : 0;
    r = a[1] < NK_NSTD ? handle_put(&ME->h, a[1], k) : NK_E_ARG;
    if (r < 0)
        kobj_put(k);
    if (alt) {                          /* Ende einer Umleitung */
        struct volume *v = alt->kind == KO_FILE ? ((struct file *)alt)->vn->vol : 0;
        kobj_put(alt);
        if (v && vol_settle(v))
            kprintf("%c: Schreiben gescheitert.\n", v->letter);
    }
    return r;
}

static int32_t sys_settime(const uint32_t *a)
{
    if (a[0] < 315532800UL)             /* 1980: davor fasst FAT nichts */
        return NK_E_ARG;
    set_time(a[0]);
    return 0;
}

static int32_t sys_shutdown(const uint32_t *a)
{
    if (a[0] > NKD_REBOOT)
        return NK_E_ARG;
    file_shutdown((int)a[0]);
    return 0;
}

/* --- Konsole ------------------------------------------------------------ */

static int32_t sys_con_info(const uint32_t *a)
{
    struct nk_coninfo i;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);
    if (!k)
        return r;
    cons_info((struct console *)k, &i);
    kobj_put(k);
    return copy_out(a[1], &i, sizeof i);
}

static int32_t sys_con_set(const uint32_t *a)
{
    struct nk_coninfo i;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);
    struct console *c = (struct console *)k;
    if (!k)
        return r;
    r = copy_in(&i, a[1], a[2] & NKC_SET_TITLE ? sizeof i
                                               : offsetof(struct nk_coninfo, title));
    i.title[NK_TITLE - 1] = 0;
    if (!r && (a[2] & ~7UL || (a[2] & 3 && i.flags & ~31UL)))
        r = NK_E_ARG;
    if (!r && a[2] & NKC_SET_FULL) {
        int raw = (i.flags & (NKC_FULL | NKC_RAW)) == (NKC_FULL | NKC_RAW) ?
                  i.flags & NKC_MOUSE ? 3 : 1 : 0;
        if (raw == 3)
            mouse_start();
        r = c == ME->con ? cons_full(c, ME, (int)(i.flags & NKC_FULL), raw) : NK_E_DENIED;
    }
    if (!r && a[2] & NKC_SET_CURSOR)
        cons_cursor(c, i.row, i.col, (i.flags & NKC_HIDDEN) != 0);
    if (!r && a[2] & NKC_SET_TITLE)
        cons_title(c, i.title);
    kobj_put(k);
    return r;
}

static int32_t sys_con_draw(const uint32_t *a)
{
    uint16_t c[64];
    uint32_t done, n;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);
    if (!k)
        return r;
    if (a[2] > 0x4000 || a[3] > 0x4000)
        r = NK_E_ARG;
    for (done = 0; !r && done < a[2]; done += n) {
        n = a[2] - done < 64 ? a[2] - done : 64;
        r = copy_in(c, a[1] + done * 2, n * 2);
        if (!r)
            cons_cells((struct console *)k, a[3] + done, c, n);
    }
    cons_flush();
    kobj_put(k);
    return r;
}

static int32_t sys_con_read(const uint32_t *a)
{
    uint16_t c[64];
    uint32_t done = 0, n;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);
    if (!k)
        return r;
    while (!r && done < a[2] && a[3] <= 0x4000 &&
           (n = cons_look((struct console *)k, a[3] + done, c,
                          a[2] - done < 64 ? a[2] - done : 64)) != 0) {
        r = copy_out(a[1] + done * 2, c, n * 2);
        done += n;
    }
    kobj_put(k);
    return r ? r : (int32_t)done;
}

static int32_t sys_con_image(const uint32_t *a)
{
    struct nk_picture i;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_CONSOLE, &r);
    if (!k)
        return r;
    if (a[1])
        r = copy_in(&i, a[1], sizeof i);
    if (!r && a[1] && ((i.kind > NKCI_RUNS && i.kind != NKCI_NEW) || i.nrun > NKCI_MAXRUN ||
        (i.kind == NKCI_PIXELS && (i.width < 64 || i.width > 800 || !i.height || i.height > 600 ||
                                   i.first >= i.height || i.lines > i.height - i.first ||
                                   i.pitch > 0x10000))))
        r = NK_E_ARG;
    if (!r)
        r = cons_image((struct console *)k, ME, a[1] ? &i : 0);
    kobj_put(k);
    return r;
}

static int32_t sys_screen(const uint32_t *a)
{
    union {
        struct nk_session s;
        uint16_t c[80];
    } u;
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SCREEN, &r), *c;
    if (!k)
        return r;
    kobj_put(k);                        /* es gibt nur einen, er bleibt */
    switch (a[1]) {
    case NKG_NEXT:
        r = cons_session(a[2], &u.s);
        return r ? r : copy_out(a[3], &u.s, sizeof u.s);
    case NKG_SHOW:
        return cons_show(0, a[2]);
    case NKG_POPUP:
        c = obj(a[2], KO_CONSOLE, &r);
        if (c) {
            r = cons_show((struct console *)c, 0);
            kobj_put(c);
        }
        return r;
    case NKG_END:
        return cons_kill(a[2]);
    case NKG_BAR:
        r = a[2] > 1 ? NK_E_ARG : copy_in(u.c, a[3], sizeof u.c);
        if (!r)
            cons_bar(a[2], u.c);
        return r;
    }
    return NK_E_ARG;
}

static int32_t sys_proc_next(const uint32_t *a)
{
    struct nk_procstat s;
    int32_t r = proc_next(a[0], &s);
    return r ? r : copy_out(a[1], &s, sizeof s);
}

/* --- Netz --------------------------------------------------------------- */

static int32_t sys_socket(const uint32_t *a)
{
    struct kobj *k;
    if (!net_on)
        return NK_E_NONET;
    if (a[0] < NKN_TCP || a[0] > NKN_PING)
        return NK_E_ARG;
    k = sock_new(a[0]);
    return k ? give(k) : NK_E_NOMEM;
}

static int32_t sys_sockctl(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SOCK, &r);
    if (k) {
        struct kobj *n = 0;
        if (a[1] == NKN_ACCEPT) {
            r = sock_accept((struct sock *)k, a[3], &n);
            if (!r)
                r = give(n);
        } else
            r = sock_ctl((struct sock *)k, a[1], a[2], a[3]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_sendto(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SOCK, &r);
    if (k) {
        r = a[2] > 0x7FFFFFFFUL ? NK_E_ARG
                                : sock_send((struct sock *)k, a[1], a[2], a[3]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_recvfrom(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_SOCK, &r);
    if (k) {
        r = a[2] > 0x7FFFFFFFUL
            ? NK_E_ARG : sock_recv((struct sock *)k, a[1], a[2], a[3], a[4]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_netinfo(const uint32_t *a)
{
    return net_on ? net_info(a[0], a[1]) : NK_E_NONET;
}
static int32_t sys_netset(const uint32_t *a)
{
    return net_on ? net_set(a[0], a[1]) : NK_E_NONET;
}

static int32_t sys_random(const uint32_t *a)
{
    uint8_t b[64];
    uint32_t n, done;
    int32_t r = 0;
    for (done = 0; !r && done < a[1] && !ME->dying; done += n) {
        n = a[1] - done < sizeof b ? a[1] - done : sizeof b;
        rnd_get(b, n);
        r = copy_out(a[0] + done, b, n);
    }
    return r;
}

static int32_t sys_keyrate(const uint32_t *a)
{
    uint32_t was = kbd_rate;
    if (a[0] < 0x80)
        kbd_set_rate((uint8_t)a[0]);
    return (int32_t)was;
}

static int32_t sys_fs_attach(const uint32_t *a)
{
    struct nk_fsreg r;
    struct kobj *k;
    int32_t e = copy_in(&r, a[1], sizeof r);
    if (e)
        return e;
    k = ufs_attach(a[0] & NKFS_LPT ? a[0] : (a[0] | 0x20) - 'a', &r, &e);
    return k ? give(k) : e;
}

static int32_t sys_fs_get(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_FS, &r);
    if (k) {
        r = ufs_get(k, a[1], a[2], a[3]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_fs_put(const uint32_t *a)
{
    int32_t r = 0;
    struct kobj *k = obj(a[0], KO_FS, &r);
    if (k) {
        r = ufs_put(k, a[1], a[2]);
        kobj_put(k);
    }
    return r;
}

static int32_t sys_fs_ctl(const uint32_t *a)
{
    uint32_t n = (a[0] | 0x20) - 'a';
    struct nk_fsreg r;
    int32_t e;
    if (a[0] & NKFS_LPT) {
        if (a[1] > NKFC_STOP)
            return NK_E_ARG;
        e = prn_ctl(a[0] & ~NKFS_LPT, a[1], &r);
        return e || a[1] ? e : copy_out(a[2], &r, sizeof r);
    }
    if (n >= 26 || !volumes[n])
        return NK_E_NOTFOUND;
    if (a[1] == NKFC_STOP)
        return ufs_stop(volumes[n]);
    if (a[1] != NKFC_INFO)
        return NK_E_ARG;
    e = ufs_info(volumes[n], &r);
    return e ? e : copy_out(a[2], &r, sizeof r);
}

static int32_t sys_vcpu(const uint32_t *a) { return hal_vcpu(a); }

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
    [NK_OPEN] = sys_open,               [NK_READ] = sys_read,
    [NK_READDIR] = sys_readdir,         [NK_FILEINFO] = sys_fileinfo,
    [NK_VOLINFO] = sys_volinfo,         [NK_REMOVE] = sys_remove,
    [NK_RENAME] = sys_rename,           [NK_SETINFO] = sys_setinfo,
    [NK_SYNC] = sys_sync,               [NK_PIPE] = sys_pipe,
    [NK_DUP] = sys_dup,                 [NK_SETTIME] = sys_settime,
    [NK_SHUTDOWN] = sys_shutdown,       [NK_CON_INFO] = sys_con_info,
    [NK_CON_SET] = sys_con_set,         [NK_CON_DRAW] = sys_con_draw,
    [NK_PROC_NEXT] = sys_proc_next,     [NK_SCREEN] = sys_screen,
    [NK_PROC_OPEN] = sys_proc_open,     [NK_VOLSET] = sys_volset,
    [NK_DISKINFO] = sys_diskinfo,       [NK_DISKSCAN] = sys_diskscan,
    [NK_SOCKET] = sys_socket,           [NK_SOCKCTL] = sys_sockctl,
    [NK_SENDTO] = sys_sendto,           [NK_RECVFROM] = sys_recvfrom,
    [NK_NETINFO] = sys_netinfo,         [NK_NETSET] = sys_netset,
    [NK_RANDOM] = sys_random,           [NK_FS_ATTACH] = sys_fs_attach,
    [NK_FS_GET] = sys_fs_get,           [NK_FS_PUT] = sys_fs_put,
    [NK_FS_CTL] = sys_fs_ctl,           [NK_DISPLAY] = sys_display,
    [NK_PORT] = sys_port,               [NK_CONNECT] = sys_connect,
    [NK_ACCEPT] = sys_accept,           [NK_SERIAL] = sys_serial,
    [NK_KEYRATE] = sys_keyrate,         [NK_SOUND] = sys_sound,
    [NK_CD] = sys_cd,                   [NK_DEV_NEXT] = sys_dev_next,
    [NK_VCPU] = sys_vcpu,               [NK_CON_READ] = sys_con_read,
    [NK_CON_IMAGE] = sys_con_image,
};
_Static_assert(NK_NCALLS <= 64, "Filter hat 64 Bit");

int32_t syscall(uint32_t nr, const uint32_t a[5])
{
    if (nr >= NK_NCALLS)
        return NK_E_NOCALL;
    if (!(ME->filter[nr >> 5] >> (nr & 31) & 1))
        return NK_E_DENIED;
    return calls[nr](a);
}
