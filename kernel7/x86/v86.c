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
        current->v86 = 1;               /* trap_dispatch ruft v86_enter */
        return 0;
    }
    if (op == NKVC_MAP)
        return v ? vm_alias(&p->vm, a[1], a[2], a[3]) : NK_E_ARG;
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

void v86_enter(struct trapframe *f)
{
    struct v86frame *v = (struct v86frame *)f;
    struct vcpu *c = current->proc->vcpu;
    struct nk_vcpu *g = c->pg;

    __asm__ volatile("cli");
    memcpy(&c->mon, f, sizeof c->mon);
    c->vif = (g->eflags & FL_IF) != 0;
    f->edi = g->edi; f->esi = g->esi; f->ebp = g->ebp; f->ebx = g->ebx;
    f->edx = g->edx; f->ecx = g->ecx; f->eax = g->eax;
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
    g->es = v->es; g->ds = v->ds; g->fs = v->fs; g->gs = v->gs;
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
        return NKVX_OP;
    }
    f->eip = (ip + 1) & 0xFFFF;
    return 0;
}
