/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Real-Mode-Code im V86-Modus: der Teil von NK_VCPU, den es je
 * Prozessor anders gibt. Er kennt nur Befehle, kein DOS und keine Geraete.
 *
 * Der Aufrufer wartet nicht auf dem Kernelstapel: sein Rahmen wird beiseite
 * gelegt, der des Programms kommt an dieselbe Stelle und umgekehrt. So kostet
 * jeder Ausflug nur zwei Ringwechsel und keinen eigenen Stapel. */
#include "kern.h"
#include "hal_x86.h"
#include "proc.h"

/* Was ein Programm an den Flags aendern darf. IOPL sieht es immer als 3 wie
 * unter EMM386; NT, AC und ID kann es setzen (386- und 486-Erkennung) */
#define FL_USER     0x00244DD5UL
#define FL_IOPL     0x00003000UL
#define FL_TF       0x00000100UL

static int peek(uint32_t seg, uint32_t off, void *d, uint32_t n)
{
    return hal_ucopy(d, (const void *)((seg << 4) + (off & 0xFFFF)), n);
}
static int poke(uint32_t seg, uint32_t off, const void *s, uint32_t n)
{
    return hal_ucopy((void *)((seg << 4) + (off & 0xFFFF)), s, n);
}

#define LDT_PAGE    (PAGE_SIZE / 8)

/* Deskriptoren setzen. Erst waschen, dann eintragen: ein anderer Thread des
 * Prozesses kann sie laden, sobald sie stehen. Tore und Systemsegmente gibt es
 * hier nicht, alles gehoert Ring 3; wohin sie zeigen, begrenzen die Seiten. */
static int32_t ldt_set(struct hal_as *as, uint32_t at, uint32_t n, uint32_t user)
{
    uint64_t b[16], *t;
    uint32_t i, k, f, pg, size;

    if (at >= NK_LDT_MAX || n > NK_LDT_MAX - at)
        return NK_E_ARG;
    if (at + n > as->ldt_n) {
        size = at + n <= LDT_PAGE ? 1 : NK_LDT_MAX / LDT_PAGE;
        pg = page_alloc_run(size);
        if (pg == NOPAGE)
            return NK_E_NOMEM;
        t = P2V(pg);
        memset(t, 0, size * PAGE_SIZE);
        f = hal_irq_save();
        if (as->ldt) {
            memcpy(t, as->ldt, as->ldt_n * 8);
            page_free(V2P(as->ldt));    /* war eine Seite */
            as->ldt = 0;
            ldt_use(as);
        }
        as->ldt = t;
        as->ldt_n = size * LDT_PAGE;
        ldt_use(as);
        hal_irq_restore(f);
    }
    for (; n; n -= k, at += k, user += k * 8) {
        k = n < 16 ? n : 16;
        if (copy_in(b, user, k * 8))
            return NK_E_PTR;
        for (i = 0; i < k; i++)
            as->ldt[at + i] = b[i] | 0x700000000000ULL;
    }
    return 0;
}

int32_t hal_vcpu(const uint32_t *a)
{
    struct process *p = current->proc;
    struct vcpu *v = p->vcpu;
    uint32_t pg, op = a[0];
    int32_t at, r;
    int i;

    if (op == NKVC_RUN) {
        if (!v || v->busy)
            return NK_E_ARG;
        v->busy = 1;
        current->v86 = v->pg->pm ? 2 : 1;              /* trap_dispatch ruft v86_enter */
        return 0;
    }
    if (op == NKVC_MAP)
        return v ? vm_alias(&p->vm, a[1], a[2], a[3]) : NK_E_ARG;
    if (op == NKVC_LDT)
        return !v || !v->busy ? ldt_set(&p->vm.as, a[1], a[2], a[3]) : NK_E_ARG;
    if (op != NKVC_NEW || v)
        return NK_E_ARG;
    v = kmalloc(sizeof *v);
    pg = v ? page_alloc() : NOPAGE;
    if (pg == NOPAGE) {
        kfree(v);
        return NK_E_NOMEM;
    }
    memset(v, 0, sizeof *v);
    v->pg = P2V(pg);
    memset(v->pg, 0, PAGE_SIZE);
    p->vm.lo = 0;
    r = vm_add(&p->vm, 0, NK_VCPU_MEM, NKP_R | NKP_W | NKP_X, 0, 0, 0, 0);
    at = r ? r : vm_device(&p->vm, pg, PAGE_SIZE, HP_SHARED);
    if (at < 0 || !__sync_bool_compare_and_swap(&p->vcpu, 0, v)) {
        page_free(pg);                  /* der Prozess gibt gleich auf */
        kfree(v);
        return at < 0 ? at : NK_E_ARG;
    }
    for (i = 0; i < VM_NALIAS; i++)
        v->alias[i] = 1;
    p->vm.alias = v->alias;
    return at;
}

void hal_vcpu_free(struct vcpu *v)
{
    if (v) {
        page_free(V2P(v->pg));
        kfree(v);
    }
}

static void pm_quiet(struct trapframe *f, struct vcpu *c);

void v86_enter(struct trapframe *f)
{
    struct v86frame *v = (struct v86frame *)f;
    struct vcpu *c = current->proc->vcpu;
    struct nk_vcpu *g = c->pg;

    __asm__ volatile("cli");
    memcpy(&c->mon, f, sizeof c->mon);
    if (c->held && g->eflags & FL_IF) { /* die Box hob die Sperre auf */
        if (g->lost)
            c->cli_how[c->cli_i] = 2;
        else if (!c->cli_how[c->cli_i])
            c->cli_how[c->cli_i] = 1;
        c->held = g->lost = 0;
    }
    c->vif = (g->eflags & FL_IF) != 0;
    f->edi = g->edi; f->esi = g->esi; f->ebp = g->ebp; f->ebx = g->ebx;
    f->edx = g->edx; f->ecx = g->ecx; f->eax = g->eax;
    if (current->v86 == 2) {            /* Ungueltiges faengt trap_back */
        f->ds = g->ds; f->es = g->es; f->fs = g->fs; f->gs = g->gs;
        f->vec = 0;
        f->eip = g->eip;
        f->cs = (g->cs & 0xFFFF) | 3;
        f->eflags = (g->eflags & (FL_USER | FL_TF)) | FL_IF | 2;
        f->uesp = g->esp;
        f->uss = (g->ss & 0xFFFF) | 3;
        if (c->vif)
            c->step = 0;
        else if (c->step)               /* herausgekommen, waehrend CLI galt */
            pm_quiet(f, c);
        return;
    }
    f->ds = f->es = f->fs = f->gs = 0;
    f->vec = 0;
    f->eip = g->eip & 0xFFFF;
    f->cs = g->cs & 0xFFFF;
    f->eflags = (g->eflags & (FL_USER | FL_TF)) | FL_VM | FL_IF | 2;
    f->uesp = g->esp;
    f->uss = g->ss & 0xFFFF;
    v->es = g->es & 0xFFFF; v->ds = g->ds & 0xFFFF;
    v->fs = g->fs & 0xFFFF; v->gs = g->gs & 0xFFFF;
    tss_user((char *)current->stack + HAL_KSTACK, &current->proc->vm.as);
}

static uint32_t flags_of(const struct trapframe *f, const struct vcpu *c)
{
    return (f->eflags & (FL_USER | FL_TF)) | FL_IOPL | 2 | (c->vif ? FL_IF : 0);
}

void v86_exit(struct trapframe *f, uint32_t reason)
{
    struct v86frame *v = (struct v86frame *)f;
    struct vcpu *c = current->proc->vcpu;
    struct nk_vcpu *g = c->pg;

    __asm__ volatile("cli");
    g->edi = f->edi; g->esi = f->esi; g->ebp = f->ebp; g->ebx = f->ebx;
    g->edx = f->edx; g->ecx = f->ecx; g->eax = f->eax;
    g->eip = f->eip; g->cs = f->cs; g->eflags = flags_of(f, c);
    g->esp = f->uesp; g->ss = f->uss;
    if (current->v86 == 2) {
        g->es = f->es & 0xFFFF; g->ds = f->ds & 0xFFFF;
        g->fs = f->fs & 0xFFFF; g->gs = f->gs & 0xFFFF;
        g->cs = f->cs & 0xFFFF; g->ss = f->uss & 0xFFFF;
        g->eflags &= ~(FL_IOPL | (c->step ? FL_TF : 0));
    } else {
        g->es = v->es; g->ds = v->ds; g->fs = v->fs; g->gs = v->gs;
    }
    g->exits++;
    memcpy(f, &c->mon, sizeof c->mon);
    f->eax = reason;
    current->v86 = 0;
    c->busy = 0;
    tss_user((char *)current->stack + HAL_KSTACK - V86_EXTRA,
             &current->proc->vm.as);
}

int v86_kicked(const struct trapframe *f)
{
    const struct vcpu *c = current->proc->vcpu;
    uint32_t k = c->pg->kick;
    (void)f;
    return k && (k != NKVK_IRQ || c->vif);
}

/* INT n ueber die Vektortabelle; ip = Ruecksprung */
static int soft_int(struct trapframe *f, struct vcpu *c, uint32_t n, uint32_t ip)
{
    uint16_t s[3] = { (uint16_t)ip, (uint16_t)f->cs, (uint16_t)flags_of(f, c) };
    uint16_t v[2];
    uint32_t sp = (f->uesp - 6) & 0xFFFF;

    if (sp > 0xFFFA || peek(0, n * 4, v, 4) || poke(f->uss, sp, s, 6))
        return NKVX_OP;
    f->uesp = (f->uesp & ~0xFFFFUL) | sp;
    f->eip = v[0];
    f->cs = v[1];
    c->vif = 0;
    f->eflags &= ~(FL_TF | 0x40000UL);  /* TF, AC */
    return 0;
}

/* OUT DX: schaltet es nur Speicher um? */
static int bank_out(struct trapframe *f, struct nk_vcpu *g, uint8_t op, int big)
{
    uint32_t i, sz = op == 0xEE ? 1 : big ? 4 : 2, n = g->bank_n;
    uint32_t v = f->eax & (sz == 4 ? 0xFFFFFFFFUL : sz == 2 ? 0xFFFF : 0xFF);
    if ((op & 0xFE) != 0xEE || n > NK_NBANK || !n || !g->bank_left)
        return 0;
    for (i = 0; i < n; i++)
        if (g->bank[i].val == v && g->bank[i].port == (f->edx & 0xFFFF) && g->bank[i].size == sz)
            break;
    if (i == n || vm_alias(&current->proc->vm, g->bank_at, g->bank[i].from, g->bank_pages))
        return 0;
    g->bank_left--;
    g->bank_hit = i + 1;
    return 1;
}

/* Befehl, an dem die CPU hielt. Was hier fehlt, bildet der Aufrufer nach. */
int v86_trap(struct trapframe *f)
{
    struct vcpu *c = current->proc->vcpu;
    uint32_t ip = f->eip, big = 0, n, v[3], fl;
    uint16_t w[3];
    uint8_t b[4], op;

    if (f->vec <= 5 && f->vec != 2)     /* Teilen durch 0, Einzelschritt, INT3, INTO */
        return soft_int(f, c, f->vec, f->eip);
    if (f->vec == 16)
        return NKVX_FPU;
    if (f->vec != 13 || ip > 0xFFFC || peek(f->cs, ip, b, 4))
        return NKVX_OP;
    op = b[0];
    if (op == 0x66) {
        big = 1;
        ip++;
        op = b[1];
        b[1] = b[2];
    }
    switch (op) {
    case 0xFA:                          /* CLI */
        c->vif = 0;
        break;
    case 0xFB:                          /* STI: HLT gleich dahinter gehoert dazu */
        c->vif = 1;
        if (b[1] == 0xF4) {
            f->eip = ip + 1;
            return NKVX_OP;
        }
        break;
    case 0x9C:                          /* PUSHF */
        n = big ? 4 : 2;
        fl = flags_of(f, c);
        if (((f->uesp - n) & 0xFFFF) > 0x10000 - n ||
            poke(f->uss, f->uesp - n, &fl, n))
            return NKVX_OP;
        f->uesp = (f->uesp & ~0xFFFFUL) | ((f->uesp - n) & 0xFFFF);
        break;
    case 0x9D:                          /* POPF */
        n = big ? 4 : 2;
        fl = f->eflags;
        if ((f->uesp & 0xFFFF) > 0x10000 - n || peek(f->uss, f->uesp, &fl, n))
            return NKVX_OP;
        f->uesp = (f->uesp & ~0xFFFFUL) | ((f->uesp + n) & 0xFFFF);
        goto flags;
    case 0xCF:                          /* IRET */
        n = big ? 12 : 6;
        if ((f->uesp & 0xFFFF) > 0x10000 - n ||
            peek(f->uss, f->uesp, big ? (void *)v : (void *)w, n))
            return NKVX_OP;
        f->uesp = (f->uesp & ~0xFFFFUL) | ((f->uesp + n) & 0xFFFF);
        if (big) {
            f->eip = v[0] & 0xFFFF;
            f->cs = v[1] & 0xFFFF;
            fl = v[2];
        } else {
            f->eip = w[0];
            f->cs = w[1];
            fl = (f->eflags & 0xFFFF0000UL) | w[2];
        }
        ip = f->eip - 1;
    flags:
        c->vif = (fl & FL_IF) != 0;
        f->eflags = (fl & (FL_USER | FL_TF)) | FL_VM | FL_IF | 2;
        break;
    case 0xCD:                          /* INT n */
        return soft_int(f, c, b[1], ip + 2);
    default:
        if (bank_out(f, c->pg, op, big))
            break;
        return NKVX_OP;
    }
    f->eip = (ip + 1) & 0xFFFF;
    return 0;
}

/* --- Protected Mode -----------------------------------------------------
 * CLI und STI fangen sich in Ring 3 selbst, POPF und IRET lassen das
 * Interruptflag dort aber still stehen. Ein Programm, das mit PUSHF, CLI, POPF
 * sperrt, bliebe fuer immer gesperrt. Darum laeuft alles nach CLI im
 * Einzelschritt, und die drei Befehle bildet der Kernel nach. Laenger als
 * STEP_MAX sperrt so kaum jemand; dann laeuft es schnell weiter, und ein STI
 * hebt die Sperre auf.
 * Die meisten Sperren enden mit STI, das faengt sich ohnehin. Darum merkt sich
 * cli[], hinter welchem CLI beim ersten Mal ein STI kam oder die Box aufhob
 * (Ende eines Interrupts): dort geht es danach ohne
 * Einzelschritt (DOOM: 50.000 Schritte je Sekunde weniger). */
#define STEP_MAX    256

/* Basis des Segments; *big = 32 Bit */
static uint32_t pm_base(uint32_t sel, int *big)
{
    const struct hal_as *as = &current->proc->vm.as;
    uint32_t i = (sel & 0xFFFF) >> 3, lo, hi;
    *big = 1;
    if (!(sel & 4) || i >= as->ldt_n)
        return 0;                       /* das flache des Systems */
    lo = (uint32_t)as->ldt[i];
    hi = (uint32_t)(as->ldt[i] >> 32);
    *big = hi >> 22 & 1;
    return (hi & 0xFF000000UL) | (hi & 0xFF) << 16 | lo >> 16;
}

int pm_big(uint32_t sel)
{
    int big;
    pm_base(sel, &big);
    return big;
}

/* n Bytes zwischen d und dem Programm, nie im Kernel */
static int pm_get(void *d, uint32_t lin, uint32_t n)
{
    return lin >= KBASE - 16 || hal_ucopy(d, (const void *)lin, n);
}
static int pm_put(uint32_t lin, const void *s, uint32_t n)
{
    return lin >= KBASE - 16 || hal_ucopy((void *)lin, s, n);
}

/* PUSHF, POPF, IRET bei CS:EIP nachbilden; 0 = etwas anderes */
static int pm_flags(struct trapframe *f, struct vcpu *c)
{
    int big, sbig;
    uint32_t cb = pm_base(f->cs, &big), sb = pm_base(f->uss, &sbig);
    uint32_t mask = sbig ? 0xFFFFFFFFUL : 0xFFFF, sp = f->uesp & mask;
    uint32_t v[3] = { 0, 0, 0 }, fl, n, k, len = 1;
    uint8_t b[2];

    if (pm_get(b, cb + f->eip, 2))
        return 0;
    n = big ? 4 : 2;
    if (b[0] == 0x66) {
        n ^= 6;
        b[0] = b[1];
        len = 2;
    }
    switch (b[0]) {
    case 0x9C:
        fl = (f->eflags & FL_USER) | 2 | (c->vif ? FL_IF : 0);
        sp = (sp - n) & mask;
        if (pm_put(sb + sp, &fl, n))
            return 0;
        break;
    case 0x9D:
    case 0xCF:
        for (k = 0; k < (b[0] == 0xCF ? 3 : 1); k++) {
            if (pm_get(&v[k], sb + sp, n))
                return 0;
            sp = (sp + n) & mask;
        }
        fl = b[0] == 0xCF ? v[2] : v[0];
        if (n == 2)
            fl |= f->eflags & 0xFFFF0000UL;
        c->vif = (fl & FL_IF) != 0;
        f->eflags = (fl & (FL_USER | FL_TF)) | FL_IF | 2;
        if (b[0] == 0xCF) {
            f->eip = v[0];
            f->cs = (v[1] & 0xFFFF) | 3;
            f->uesp = (f->uesp & ~mask) | sp;
            return 1;                   /* EIP gilt im neuen Segment: nicht kuerzen */
        }
        break;
    default:
        return 0;
    }
    f->uesp = (f->uesp & ~mask) | sp;
    f->eip = big ? f->eip + len : (f->eip + len) & 0xFFFF;
    return 1;
}

/* Gesperrt: weiter im Einzelschritt */
static void pm_quiet(struct trapframe *f, struct vcpu *c)
{
    if (!c->step)
        c->step = STEP_MAX + 1;
    do {
        if (!--c->step) {
            f->eflags &= ~FL_TF;
            return;
        }
    } while (!c->vif && pm_flags(f, c));
    if (c->vif)
        c->step = 0;                    /* TF, wie es das POPF wollte */
    else
        f->eflags |= FL_TF;
}

int pm_trap(struct trapframe *f)
{
    struct vcpu *c = current->proc->vcpu;
    int big, n;
    uint8_t b[2];

    if (f->vec == 16)
        return NKVX_FPU;
    if (f->vec == 1 && c->step) {
        f->eflags &= ~FL_TF;
        pm_quiet(f, c);
        return 0;
    }
    if (f->vec == 13 && !f->err &&
        !pm_get(b, pm_base(f->cs, &big) + f->eip, 2)) {
        n = b[0] == 0x66;
        if ((b[0] & 0xFE) == 0xFA) {
            uint32_t at = pm_base(f->cs, &big) + f->eip, i = (at ^ at >> 6) % NK_NCLI;
            f->eip++;
            if (b[0] & 1) {
                if (!c->vif && c->cli_how[c->cli_i] != 2)
                    c->cli_how[c->cli_i] = 1;
                c->held = 0;
            } else if (c->vif) {
                if (c->cli[i] != at) {
                    c->cli[i] = at;
                    c->cli_how[i] = 0;
                }
                c->cli_i = i;
                c->held = c->cli_how[i] == 1 ? 2 : 1;
            }
            c->vif = b[0] & 1;
            if (c->step)
                f->eflags &= ~FL_TF;
            c->step = 0;
            if (!c->vif && c->held < 2)
                pm_quiet(f, c);
            return 0;
        }
        if (!c->step && bank_out(f, c->pg, b[n], big != n)) {
            f->eip += n + 1;
            return 0;
        }
    }
    c->pg->addr = f->vec;
    c->pg->write = f->err;
    return NKVX_OP;
}
