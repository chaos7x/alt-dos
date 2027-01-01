/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prozesse: anlegen, Programm laden (ELF), beenden
 *
 * Ein Prozess endet, wenn sein letzter Thread endet. Beenden von aussen
 * (oder nach einem Fehler) setzt nur "dying": jeder Thread verlaesst den
 * Kernel ganz normal und endet vor der Rueckkehr nach Ring 3, Wartende
 * werden dafuer geweckt. So bleibt nie etwas halb erledigt liegen. */
#include "proc.h"
#include "fs.h"

struct elf_head {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct elf_seg {
    uint32_t type, offset, vaddr, paddr, filesz, memsz, flags, align;
};

uint32_t nprocs;
static uint32_t last_id;
uint32_t freed_pages;                   /* aus dem Abbild zurueckgegeben */
static uint8_t no_programs;
static struct list procs = { &procs, &procs };
static struct kcache proc_cache = { .size = sizeof(struct process) };

/* Abbild im Kernel (vn = 0, beginnt an einer Seitengrenze) oder Datei; lo
 * zeigt auf seine erste Seite, darin muss die Segmenttabelle liegen. Geladen
 * wird hier nichts, das macht der erste Zugriff. */
static int32_t load_elf(struct vm *vm, const char *lo, uint32_t size,
                        struct vnode *vn)
{
    const struct elf_head *h = (const void *)lo;
    const struct elf_seg *s;
    unsigned i, n = 0;
    int r;

    if (size < sizeof *h || memcmp(h->ident, "\177ELF\1\1\1", 7) ||
        h->type != 2 || h->machine != 3 || h->phentsize != sizeof *s ||
        h->phnum > 16 || (h->phoff & 3) || h->phoff > size ||
        h->phnum * sizeof *s > size - h->phoff ||
        h->phoff + h->phnum * sizeof *s > PAGE_SIZE)
        return NK_E_FORMAT;
    s = (const void *)(lo + h->phoff);
    for (i = 0; i < h->phnum; i++, s++) {
        uint32_t in = s->vaddr & (PAGE_SIZE - 1), prot;
        if (s->type != 1 || !s->memsz)
            continue;
        if (s->offset > size || s->filesz > size - s->offset ||
            s->filesz > s->memsz || s->memsz > USER_HI ||
            (s->offset & (PAGE_SIZE - 1)) != in)
            return NK_E_FORMAT;
        prot = NKP_R | (s->flags & 2 ? NKP_W : 0) | (s->flags & 1 ? NKP_X : 0);
        if (!(prot & NKP_W) && s->filesz != s->memsz)
            return NK_E_FORMAT;         /* Nullen, die keiner beschreibt */
        r = vm_add(vm, s->vaddr - in, s->memsz + in, prot,
                   vn ? 0 : lo + s->offset - in, vn, s->offset >> PAGE_SHIFT,
                   s->filesz ? s->filesz + in : 0);
        if (r < 0)
            return r == NK_E_ARG ? NK_E_FORMAT : r;
        n++;
    }
    return n && h->entry >= USER_LO && h->entry < USER_HI
           ? (int32_t)h->entry : NK_E_FORMAT;
}

/* --- Threads eines Prozesses -------------------------------------------- */

struct ustart {
    uint32_t ip, sp, arg;
    uint32_t args_len, env_len;         /* > 0: beides auf den Stapel, arg */
    char args[];                        /* zeigt auf den Text */
};

/* der Text eines neuen Prozesses kann eine ganze Seite brauchen */
static void free_start(struct ustart *u)
{
    if ((uint32_t)u & (PAGE_SIZE - 1))
        kfree(u);
    else
        page_free(hal_v2p(u));
}

static void user_thread(void *arg)
{
    struct ustart *u = arg;
    uint32_t ip = u->ip, sp = u->sp & ~3UL, frame[4];
    int bad = 0;

    if (u->args_len) {
        sp -= (u->args_len + u->env_len + 3) & ~3UL;
        bad = copy_out(sp, u->args, u->args_len + u->env_len);
        u->arg = sp;
    }
    frame[0] = 0;                       /* Einsprung kehrt nicht zurueck */
    frame[1] = u->arg;
    frame[2] = sp + u->args_len;
    frame[3] = u->env_len;
    sp -= sizeof frame;
    bad |= copy_out(sp, frame, sizeof frame);
    free_start(u);
    if (bad)
        proc_fault(14, ip, sp, 1);
    hal_irq_save();
    if (current->proc->dying) {
        hal_irq_enable();
        proc_leave();
    }
    hal_enter_user(ip, sp);
}

static int start_thread(struct process *p, struct ustart *u, int prio,
                        struct thread **out)
{
    struct thread *t = thread_create_in(p, user_thread, u, prio, p->name);
    if (!t) {
        free_start(u);
        return NK_E_NOMEM;
    }
    if (out)
        *out = t;
    else
        thread_put(t);
    return 0;
}

int proc_thread(struct process *p, uint32_t ip, uint32_t sp, uint32_t arg,
                int prio, struct thread **out)
{
    struct ustart *u = kmalloc(sizeof *u);
    if (!u)
        return NK_E_NOMEM;
    u->ip = ip;
    u->sp = sp;
    u->arg = arg;
    u->args_len = u->env_len = 0;
    return start_thread(p, u, prio, out);
}

/* --- Anfang und Ende ---------------------------------------------------- */

static void unmake(struct process *p)
{
    uint32_t f;
    handle_close_all(&p->h);
    if (p->con)
        cons_detach(p->con, p);
    hal_vcpu_free(p->vcpu);
    vm_destroy(&p->vm);
    f = hal_irq_save();
    nprocs--;
    list_del(&p->all);
    hal_irq_restore(f);
    kfree(p->args);                     /* las nur, wer ihn in der Liste fand */
}

/* Programm finden; bei Dateien ist die erste Seite gehalten */
static int32_t find_program(const struct start *s, const char **lo,
                            uint32_t *size, struct vnode **vn,
                            struct cpage **cp)
{
    const struct program *pr;
    int r;

    if (s->image) {
        *lo = s->image;
        *size = s->image_size;
        return 0;
    }
    if (s->name_len < 2 || s->name[1] != ':') {
        for (pr = programs; pr->name && !no_programs; pr++)
            if (strlen(pr->name) == s->name_len &&
                !memcmp(pr->name, s->name, s->name_len)) {
                *lo = pr->lo;
                *size = (uint32_t)(pr->hi - pr->lo);
                return 0;
            }
        return NK_E_NOTFOUND;
    }
    r = path_open(s->name, s->name_len, F_EXEC, vn);
    if (r)
        return r;
    *size = (*vn)->n.size;
    r = (*vn)->n.attr & NKA_DIR || !*size ? NK_E_FORMAT : cache_get(*vn, 0, cp);
    if (r) {
        file_close(*vn, F_EXEC);
        *vn = 0;
        return r;
    }
    *lo = hal_p2v((*cp)->phys);
    return 0;
}

int32_t proc_start(const struct start *s, struct process **out)
{
    const char *lo, *base;
    struct vnode *vn = 0;
    struct cpage *cp = 0;
    uint32_t size;
    struct process *p;
    struct ustart *u;
    uint32_t f;
    int32_t r;
    unsigned i;

    r = find_program(s, &lo, &size, &vn, &cp);
    if (r)
        return r;
    r = NK_E_NOMEM;
    p = kcache_alloc(&proc_cache);
    if (!p)
        goto ende;
    memset(p, 0, sizeof *p);
    if (vm_init(&p->vm)) {
        kfree(p);
        goto ende;
    }
    p->master = s->tied ? current->proc : 0;
    p->k.refs = 2;                      /* der Rufer und die Threads */
    p->k.kind = KO_PROC;
    p->k.wo = &p->done;
    p->parent = current->proc ? current->proc->id : 0;
    p->filter[0] = (uint32_t)s->filter;
    p->filter[1] = (uint32_t)(s->filter >> 32);
    list_init(&p->threads);
    event_init(&p->done, WO_MANUAL, 0);
    for (base = s->name + s->name_len; base > s->name && base[-1] != '\\' &&
                                       base[-1] != '/'; base--)
        ;
    i = (unsigned)(s->name + s->name_len - base);
    memcpy(p->name, base, i < sizeof p->name ? i : sizeof p->name - 1);
    i = s->args_len < NK_ARGSHOW ? s->args_len : NK_ARGSHOW - 1;
    while (i && i < s->args_len && (s->args[i] & 0xC0) == 0x80)
        i--;                            /* kein halbes Zeichen */
    if (i && (p->args = kmalloc(i + 1)) != 0) {
        memcpy(p->args, s->args, i);    /* sonst eben ohne */
        p->args[i] = 0;
    }
    p->fixed = (uint8_t)s->fixed;
    p->started = hal_clock();
    f = hal_irq_save();                 /* ab jetzt zaehlt proc_next ihn auf */
    nprocs++;
    p->id = ++last_id;
    list_add_tail(&procs, &p->all);     /* also nach Nummern geordnet */
    hal_irq_restore(f);

    r = load_elf(&p->vm, lo, size, vn);
    if (r < 0)
        goto weg;
    for (i = 0; i < NK_NSTD; i++)
        if (s->std[i] && handle_set(&p->h, i, s->std[i])) {
            r = NK_E_NOMEM;
            goto weg;
        }
    i = (unsigned)vm_add(&p->vm, USER_HI - USER_STACK, USER_STACK,
                         NKP_R | NKP_W, 0, 0, 0, 0);
    u = 0;
    if (!i) {
        size = sizeof *u + s->args_len + 1 + s->env_len;
        u = kmalloc(size);
        if (!u && size <= PAGE_SIZE && (size = page_alloc()) != NOPAGE)
            u = hal_p2v(size);
    }
    if (!u) {
        r = NK_E_NOMEM;
        goto weg;
    }
    u->ip = (uint32_t)r;
    u->sp = USER_HI;
    u->args_len = s->args_len + 1;
    memcpy(u->args, s->args, s->args_len);
    u->args[s->args_len] = 0;
    u->env_len = s->env_len;
    memcpy(u->args + u->args_len, s->env, s->env_len);
    r = s->con ? cons_attach(s->con, p->name) : 0;
    if (r) {
        free_start(u);
        goto weg;
    }
    p->con = s->con;                    /* gibt unmake wieder ab */
    r = start_thread(p, u, s->prio ? s->prio : PRIO_NORMAL, 0);
    if (r < 0)
        goto weg;
    *out = p;
    goto ende;
weg:
    unmake(p);
    p->k.refs--;                        /* Threads gibt es keine */
    kobj_put(&p->k);
ende:
    if (vn) {                           /* der Prozess hat eigene Verweise */
        cache_put(cp);
        file_close(vn, F_EXEC);
    }
    return r;
}

struct process *proc_find(uint32_t id)
{
    uint32_t f = hal_irq_save();
    struct process *p = 0;
    struct list *l;

    for (l = procs.next; l != &procs; l = l->next)
        if (list_entry(l, struct process, all)->id == id) {
            p = list_entry(l, struct process, all);
            if (p->nthreads)
                p->k.refs++;
            else
                p = 0;                  /* entsteht oder raeumt schon auf */
            break;
        }
    hal_irq_restore(f);
    return p;
}

int32_t proc_next(uint32_t id, struct nk_procstat *s)
{
    uint32_t f = hal_irq_save(), i;
    uint64_t cpu = 0, start = 0;
    struct process *p = 0;
    struct list *l;

    for (l = procs.next; l != &procs; l = l->next)
        if (list_entry(l, struct process, all)->id > id) {
            p = list_entry(l, struct process, all);
            p->k.refs++;                /* wer in der Liste ist, hat einen */
            break;
        }
    if (p) {
        memset(s, 0, sizeof *s);
        s->id = p->id;
        s->parent = p->parent;
        s->threads = p->nthreads;
        for (i = 0; i < p->h.n; i++)
            s->handles += p->h.tab[i] != 0;
        s->session = cons_nr(p->con);
        s->flags = (p == current->proc ? NKQ_SELF : 0) |
                   (p->fixed ? NKQ_FIXED : 0) | (p->master ? NKQ_TIED : 0);
        for (l = p->threads.next; l != &p->threads; l = l->next)
            if (list_entry(l, struct thread, plink)->state <= T_RUN)
                s->flags |= NKQ_READY;
        memcpy(s->name, p->name, sizeof s->name);
        if (p->args)
            memcpy(s->args, p->args, strlen(p->args));
        if (p == current->proc)
            sched_charge();
        cpu = p->cpu;
        start = p->started;
    }
    hal_irq_restore(f);
    if (!p)
        return NK_E_NOTFOUND;
    s->cpu_us = hal_cycles_us(cpu);
    cpu = hal_clock();                  /* steht eine VM still, geht die Uhr */
    cpu = cpu > start ? cpu - start : 0;    /* bis 55 ms nach (x86/irq.c) */
    s->age_us = cpu / HAL_CLOCK_HZ * 1000000 +
                cpu % HAL_CLOCK_HZ * 1000000 / HAL_CLOCK_HZ;
    vm_count(&p->vm, s);
    kobj_put(&p->k);
    return 0;
}

/* Die mitgeladenen und config.c braucht es nur, bis ein Befehlsinterpreter
 * von der Platte laeuft */
void proc_free_programs(void)
{
    extern const char __late_start[], __late_end[];
    const struct program *pr;
    if (no_programs)
        return;
    hal_free_image(__late_start, __late_end);
    freed_pages = (uint32_t)(__late_end - __late_start) >> PAGE_SHIFT;
    no_programs = 1;
    for (pr = programs; pr->name; pr++) {
        hal_free_image(pr->lo, pr->hi);
        freed_pages += (uint32_t)(pr->hi - pr->lo) >> PAGE_SHIFT;
    }
}

void proc_end(struct process *p, uint32_t state, int32_t rc)
{
    uint32_t f = hal_irq_save();
    struct list *l;

    if (!p->dying && p->nthreads) {
        p->dying = 1;
        p->info.state = state;
        p->info.rc = rc;
        for (l = p->threads.next; l != &p->threads; l = l->next)
            wait_interrupt(list_entry(l, struct thread, plink));
    }
    sched_end(f);
}

void proc_end_session(const struct console *c)
{
    struct list *l;
    for (l = procs.next; l != &procs; l = l->next)
        if (list_entry(l, struct process, all)->con == c)
            proc_end(list_entry(l, struct process, all), NKS_KILLED, 255);
}

void proc_leave(void)
{
    struct thread *t = current;
    struct process *p = t->proc;
    uint32_t f = hal_irq_save();
    int last;

    mutex_abandon_all(t);
    list_del(&t->plink);
    last = --p->nthreads == 0;
    hal_fpu_drop(t->fpu);
    t->fpu = 0;
    sched_charge();
    t->proc = 0;                        /* ab hier ein Kernel-Thread */
    t->name = "beendet";
    hal_as_load(0);
    hal_irq_restore(f);
    if (last) {
        struct list *l;
        f = hal_irq_save();             /* wer an ihm haengt, endet mit */
        for (l = procs.next; l != &procs; l = l->next) {
            struct process *q = list_entry(l, struct process, all);
            if (q->master == p) {
                q->master = 0;
                proc_end(q, NKS_KILLED, 255);
            }
        }
        hal_irq_restore(f);
        if (p->info.state == NKS_RUN)
            p->info.state = NKS_EXIT;   /* letzter Thread ging von selbst */
        unmake(p);
        event_set(&p->done);
        kobj_put(&p->k);
    }
    thread_exit();
}

void proc_fault(uint32_t vec, uint32_t ip, uint32_t addr, int write)
{
    struct process *p = current->proc;
    uint32_t f = hal_irq_save();
    int first = !p->dying;

    if (first) {
        p->info.fault = vec;
        p->info.fault_ip = ip;
        p->info.fault_addr = addr;
        proc_end(p, NKS_FAULT, -1);
    }
    hal_irq_restore(f);
    if (!first)
        return;
    if (vec == NK_FAULT_NOMEM)
        kprintf("Programm \"%s\" beendet: kein Speicher mehr frei\n", p->name);
    else if (vec == NK_FAULT_IO)
        kprintf("Programm \"%s\" beendet: Datenträger nicht lesbar\n",
                p->name);
    else if (vec == 14)
        kprintf("Programm \"%s\" beendet: %s auf Adresse %08x, EIP %08x\n",
                p->name, write ? "Schreiben" : "Lesen", (unsigned)addr,
                (unsigned)ip);
    else
        kprintf("Programm \"%s\" beendet: %s (Ausnahme %u), EIP %08x\n",
                p->name, hal_trap_name(vec), (unsigned)vec, (unsigned)ip);
}
