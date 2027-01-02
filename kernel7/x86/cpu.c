/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prozessor: Deskriptoren, Ausnahmen, Erkennung */
#include "kern.h"
#include "hal_x86.h"
#include "proc.h"

struct tss {
    uint32_t link, esp0, ss0, esp1, ss1, esp2, ss2, cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs, ldt;
    uint16_t trap, iomap;
};
_Static_assert(sizeof(struct tss) == 104, "TSS");

struct dtr { uint16_t limit; uint32_t base; } __attribute__((packed));

extern uint32_t boot_pgdir[];
extern const uint32_t trap_table[48];
extern char stack_top[];
void df_entry(void);
void seg_load(const struct dtr *gdt, const struct dtr *idt);
struct trapframe *trap_dispatch(struct trapframe *f);
void df_dispatch(void) __noreturn;

extern char sys_entry[], hal_ucopy_[] __asm__("hal_ucopy");
extern char ucopy_end[], ucopy_fault[], trap_pop[], trap_popa[], trap_iret[];
extern char trap_fpop[], trap_fpopa[], trap_firet[];

static uint64_t gdt[9] = {
    0,
    0x00CF9A000000FFFFULL,              /* 08h Code */
    0x00CF92000000FFFFULL,              /* 10h Daten */
    0x00CFFA000000FFFFULL,              /* 18h Code, Ring 3 */
    0x00CFF2000000FFFFULL,              /* 20h Daten, Ring 3 */
};
static uint64_t idt[NK_VECTOR + 1];
static struct tss tss, tss_df, *cur_tss = &tss;
static uint32_t df_stack[384];

uint32_t cpu_features;
uint8_t cpu_physbits = 32;
uint8_t cpu_rdrand;
static char cpu_name[64];

uint32_t hal_random(void)
{
    uint32_t v = 0;
    if (cpu_rdrand)                     /* liefert 0, wenn er leer ist */
        __asm__ volatile("rdrand %0" : "=r"(v) : : "cc");
    return v;
}

static uint64_t tss_desc(const struct tss *t, uint32_t len)
{
    uint32_t b = (uint32_t)t;
    return ((uint64_t)((b & 0xFF000000UL) | 0x8900 | ((b >> 16) & 0xFF)) << 32)
           | (b << 16) | (len - 1);
}

void gdt_ldt(const struct hal_as *as)
{
    uint32_t b = (uint32_t)as->ldt;
    gdt[SEL_LDT >> 3] = ((uint64_t)((b & 0xFF000000UL) | 0x8200 | ((b >> 16) & 0xFF)) << 32)
                        | (b << 16) | (as->ldt_n * 8 - 1);
}

static __init void set_gate(unsigned vec, uint32_t target, uint32_t dpl)
{
    idt[vec] = ((uint64_t)((target & 0xFFFF0000UL) | 0x8E00 | dpl << 13) << 32)
               | ((uint32_t)SEL_CODE << 16) | (target & 0xFFFF);
}

/* 486 ohne CPUID: das ID-Bit (21) in EFLAGS laesst sich nicht umschalten */
static __init int have_cpuid(void)
{
    uint32_t a, b;
    __asm__ volatile("pushfl; popl %0; movl %0, %1; xorl $0x200000, %0;"
                     "pushl %0; popfl; pushfl; popl %0; pushl %1; popfl"
                     : "=&r"(a), "=&r"(b));
    return ((a ^ b) & 0x200000UL) != 0;
}

static __init void do_cpuid(uint32_t fn, uint32_t r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3])
                     : "a"(fn), "c"(0));
}

uint8_t hal_fpu;                        /* 1 x87, 2 dazu SSE */

/* FPU: ohne Koprozessor bleibt das Statuswort, wie es war */
static __init int have_fpu(void)
{
    uint16_t sw = 0x5A5A;
    write_cr0((read_cr0() & ~0x0CUL) | 0x22);   /* EM, TS aus; MP, NE an */
    __asm__ volatile("fninit; fnstsw %0" : "+m"(sw));
    if (sw == 0)
        return 1;
    write_cr0((read_cr0() & ~0x02UL) | 0x04);   /* EM: Ausnahme 7 */
    return 0;
}

/* CR4.OSFXSR und OSXMMEXCPT: erst damit laufen SSE-Befehle; gesichert werden
 * die XMM-Register in user.c */
static __init void fpu_sse_on(void)
{
    uint32_t v;
    __asm__ volatile("movl %%cr4, %0; orl $0x600, %0; movl %0, %%cr4" : "=r"(v));
}

static __init void identify(void)
{
    int fpu = hal_fpu = (uint8_t)have_fpu();
    uint32_t r[4], v[4] = { 0, 0, 0, 0 };
    unsigned family, model;

    if (!have_cpuid()) {
        ksnprintf(cpu_name, sizeof cpu_name, "486 ohne CPUID, %s FPU",
                  fpu ? "mit" : "ohne");
        return;
    }
    do_cpuid(0, r);
    v[0] = r[1]; v[1] = r[3]; v[2] = r[2];      /* EBX EDX ECX */
    do_cpuid(1, r);
    cpu_features = r[3];
    cpu_rdrand = r[2] >> 30 & 1;
    family = (r[0] >> 8) & 15;
    model = (r[0] >> 4) & 15;
    if (family == 15)
        family += (r[0] >> 20) & 0xFF;
    if (family == 6 || family >= 15)
        model |= (r[0] >> 12) & 0xF0;
    ksnprintf(cpu_name, sizeof cpu_name,
              "%s Familie %u, Modell %u, Stufe %u, %s FPU", (const char *)v,
              family, model, (unsigned)(r[0] & 15), fpu ? "mit" : "ohne");
    if (fpu && (cpu_features & CPU_SSE) == CPU_SSE) {
        fpu_sse_on();
        hal_fpu = 2;
    }
    if (cpu_features & CPU_PSE36)
        cpu_physbits = 36;
    do_cpuid(0x80000000UL, r);
    if (r[0] >= 0x80000008UL && r[0] < 0x80010000UL) {
        do_cpuid(0x80000008UL, r);
        cpu_physbits = (uint8_t)r[0];
    }
}

__init void hal_cpu_init(void)
{
    struct dtr g = { sizeof gdt - 1, (uint32_t)gdt };
    struct dtr i = { sizeof idt - 1, (uint32_t)idt };
    unsigned n;

    for (n = 0; n < 32; n++)
        set_gate(n, trap_table[n], n == 3 || n == 4 ? 3 : 0);
    for (n = 0; n < 16; n++)
        set_gate(VEC_IRQ + n, trap_table[32 + n], 0);
    set_gate(NK_VECTOR, (uint32_t)sys_entry, 3);
    idt[8] = ((uint64_t)0x8500 << 32) | ((uint32_t)SEL_TSS_DF << 16);

    tss.ss0 = SEL_DATA;
    tss.esp0 = (uint32_t)stack_top;
    tss.iomap = sizeof tss;
    tss_df.cr3 = V2P(boot_pgdir);
    tss_df.eip = (uint32_t)df_entry;
    tss_df.eflags = 2;
    tss_df.esp = (uint32_t)(df_stack + 384);
    tss_df.cs = SEL_CODE;
    tss_df.ss = tss_df.ds = tss_df.es = SEL_DATA;
    tss_df.iomap = sizeof tss_df;
    gdt[SEL_TSS >> 3] = tss_desc(&tss, sizeof tss);
    gdt[SEL_TSS_DF >> 3] = tss_desc(&tss_df, sizeof tss_df);

    seg_load(&g, &i);
    __asm__ volatile("ltr %w0" : : "r"(SEL_TSS));
    identify();
}

/* --- Ports fuer Ring 3 -----------------------------------------------------
 * Die Bitmap (0 = erlaubt) steht hinter dem TSS. Solange sie keiner braucht,
 * gibt es sie nicht; mit ihr liegt das TSS in zwei eigenen Seiten. */
#define PORT_BYTES  (2 * PAGE_SIZE - sizeof(struct tss))
#define NO_PORTS    0xFFFF              /* hinter dem Ende: alles gesperrt */
const struct hal_as *ports_as;

void tss_user(void *top, const struct hal_as *as)
{
    cur_tss->esp0 = (uint32_t)top;
    cur_tss->iomap = as && as == ports_as ? sizeof(struct tss) : NO_PORTS;
}

static void tss_move(struct tss *t, uint32_t len)       /* Interrupts aus */
{
    memcpy(t, cur_tss, sizeof *t);
    t->iomap = NO_PORTS;
    gdt[SEL_TSS >> 3] = tss_desc(t, len);
    cur_tss = t;
    __asm__ volatile("ltr %w0" : : "r"(SEL_TSS));
}

int hal_ports(struct hal_as *as, uint32_t own)
{
    static uint32_t pages = NOPAGE;
    uint32_t f, p, old;
    uint8_t *map;

    if (as && pages != NOPAGE) {
        f = hal_irq_save();
        ports_as = as;
        cur_tss->iomap = sizeof(struct tss);
        hal_irq_restore(f);
        return 1;
    }
    if (as) {
        p = page_alloc_run(2);
        if (p == NOPAGE)
            return 0;
        map = (uint8_t *)P2V(p) + sizeof(struct tss);
        memset(map, 0xFF, PORT_BYTES);
        memset(map + 0x3C0 / 8, 0, 4);
        for (old = 0x42E8; old < 0xF000; old += 0x400)
            map[old / 8] = 0xF0;
        if (own && own / 8 + 2 <= PORT_BYTES)
            memset(map + own / 8, 0, 2);
        f = hal_irq_save();
        pages = p;
        tss_move(P2V(p), 2 * PAGE_SIZE);
        ports_as = as;
        cur_tss->iomap = sizeof(struct tss);
        hal_irq_restore(f);
        return 1;
    }
    f = hal_irq_save();
    old = pages;
    ports_as = 0;
    if (old != NOPAGE) {
        tss_move(&tss, sizeof tss);
        pages = NOPAGE;
    }
    hal_irq_restore(f);
    if (old != NOPAGE) {
        page_free(old);
        page_free(old + PAGE_SIZE);
    }
    return 1;
}

const char *hal_cpu_name(void) { return cpu_name; }

/* Stapel so anlegen, als haette der Thread hal_switch gerufen */
uint32_t hal_thread_init(void *stack, void (*entry)(void))
{
    uint32_t *sp = (uint32_t *)((char *)stack + HAL_KSTACK);
    *--sp = 0;                          /* entry kehrt nie zurueck */
    *--sp = (uint32_t)entry;
    *--sp = 0; *--sp = 0; *--sp = 0; *--sp = 0;     /* EBP EBX ESI EDI */
    return (uint32_t)sp;
}

void hal_halt(void)
{
    for (;;)
        __asm__ volatile("cli; hlt");
}

/* --- Ausnahmen ---------------------------------------------------------- */

static const char *const trap_name[] = {
    "Division durch 0", "Einzelschritt", "NMI", "Haltepunkt", "Überlauf",
    "Bereichsüberschreitung", "Ungültiger Befehl", "Kein Koprozessor",
    "Doppelfehler", "Koprozessor-Segment", "Ungültiges TSS",
    "Segment nicht vorhanden", "Stapelfehler", "Schutzverletzung",
    "Seitenfehler", "Ausnahme 15", "Koprozessorfehler", "Ausrichtungsfehler",
    "Machine Check",
};

const char *hal_trap_name(uint32_t vec)
{
    return vec < sizeof trap_name / sizeof *trap_name ? trap_name[vec]
                                                      : "Unbekannte Ausnahme";
}

/* NMI: nicht zu berichtigender Speicherfehler, PCI- oder ISA-Karte. pci.c
 * hat beim 440BX/GX eingeschaltet, dass er solche Fehler meldet. Angehalten
 * wird, ohne den Cache zu schreiben: was darin steht, kann falsch sein.
 * Kommt der NMI von keinem der drei (Taster, VM), laeuft alles weiter. */
uint32_t ecc_loc = ~0UL;                /* Host-Bruecke mit ECC */

static const char *nmi_cause(uint32_t *addr)
{
    uint32_t old, st;
    unsigned p = inb(0x61);
    *addr = 0;
    if (ecc_loc != ~0UL) {
        old = inl(0xCF8);               /* unterbrochen wird auch pci.c */
        outl(0xCF8, 0x80000000UL | ecc_loc << 8 | 0x90);
        st = inl(0xCFC) >> 8;
        outl(0xCF8, 0x80000000UL | ecc_loc << 8 | 0x80);
        *addr = inl(0xCFC) & 0xFFFFF000UL;
        outl(0xCF8, old);
        if (st & 0x11)
            return "Speicherfehler (ECC), Speicherriegel tauschen. Adresse";
        *addr = 0;
    }
    if (p == 0xFF || !(p & 0xC0))
        return 0;
    return p & 0x80 ? "Speicher- oder PCI-Fehler (SERR)"
                    : "Fehler auf einer ISA-Karte (IOCHK)";
}

static void __noreturn trap_stop(const struct trapframe *f, uint32_t esp)
{
    uint32_t addr;
    const char *why = f->vec == 2 ? nmi_cause(&addr) : 0;

    cons_panic();
    kprintf("\n*** %s (Ausnahme %u, Fehlercode %04x) im Thread \"%s\"\n",
            hal_trap_name(f->vec), (unsigned)f->vec, (unsigned)f->err, current->name);
    if (why && addr)
        kprintf("    %s %08x\n", why, (unsigned)addr);
    else if (why)
        kprintf("    %s\n", why);
    if (f->vec == 14)
        kprintf("    %s auf Adresse %08x, Seite %s\n",
                f->err & 2 ? "Schreiben" : "Lesen", (unsigned)read_cr2(),
                f->err & 1 ? "geschützt" : "nicht vorhanden");
    /* CS nur untere Haelfte: was die CPU beim Ablegen darueber schreibt, ist
     * nicht festgelegt (auf dem 486 in 86Box gesehen, QEMU legt 0 ab) */
    kprintf("    EIP %04x:%08x  ESP %08x  EFL %08x\n",
            (unsigned)(f->cs & 0xFFFF), (unsigned)f->eip, (unsigned)esp,
            (unsigned)f->eflags);
    kprintf("    EAX %08x  EBX %08x  ECX %08x  EDX %08x\n", (unsigned)f->eax,
            (unsigned)f->ebx, (unsigned)f->ecx, (unsigned)f->edx);
    kprintf("    ESI %08x  EDI %08x  EBP %08x  CR3 %08x\n", (unsigned)f->esi,
            (unsigned)f->edi, (unsigned)f->ebp, (unsigned)read_cr3());
    kprintf("System angehalten. Bitte den Rechner neu starten.");
    hal_halt();
}

/* Seitenfehler: 1 = erledigt */
static int page_fault(struct trapframe *f)
{
    uint32_t addr = read_cr2();         /* bevor ein anderer Thread laeuft */
    int user = (f->eflags & FL_VM) || (f->cs & 3), vm86 = user && current->v86, r, write = (f->err & 2) != 0;
    int copying = !user && f->eip >= (uint32_t)hal_ucopy_ &&
                  f->eip < (uint32_t)ucopy_end;

    if (!current->proc || (!user && !copying))
        return 0;                       /* Fehler im Kernel selbst */
    hal_irq_enable();
    r = addr < KBASE ? vm_fault(&current->proc->vm, addr, write) : NK_E_PTR;
    if (r < 0) {
        if (vm86 && r == NK_E_PTR) {
            struct nk_vcpu *v = current->proc->vcpu->pg;
            v->addr = addr;
            v->write = (uint32_t)write;
            v86_exit(f, NKVX_PAGE);
        } else if (user)
            proc_fault(r == NK_E_NOMEM ? NK_FAULT_NOMEM :
                       r == NK_E_IO ? NK_FAULT_IO : 14, f->eip, addr,
                       write);
        else
            f->eip = (uint32_t)ucopy_fault;
    }
    return 1;
}

/* Der Rueckweg selbst scheiterte. Selektoren aus der LDT eines Programms koennen
 * ungueltig sein, und nach dem letzten Befehl eines Segments zeigt EIP dahinter.
 * Ein Segmentregister wird dann leer, und was IRET nicht nahm, gilt als Fehler des
 * Programms: der Rahmen des Fehlers liegt 12 Byte unter dem alten und hat dessen
 * Register schon wieder. */
static struct trapframe *trap_back(struct trapframe *f)
{
    struct trapframe *t = (struct trapframe *)((char *)f + 12);
    if (f->eip == (uint32_t)trap_iret || f->eip == (uint32_t)trap_firet) {
        memmove(t, f, offsetof(struct trapframe, eip));
        return t;
    }
    if ((f->eip >= (uint32_t)trap_pop && f->eip < (uint32_t)trap_popa) ||
        (f->eip >= (uint32_t)trap_fpop && f->eip < (uint32_t)trap_fpopa)) {
        uint32_t at = f->eip - (f->eip < (uint32_t)trap_fpop ? (uint32_t)trap_pop : (uint32_t)trap_fpop);
        f->uesp = 0;                    /* dort liegt der Selektor */
        /* derselbe steht oft noch im Register, weil der Kernel FS und GS nicht
         * anfasst: der Rahmen dieses Fehlers liesse sich sonst auch nicht laden */
        if (at <= 2)
            f->fs = 0;
        if (!at)
            f->gs = 0;
        return f;
    }
    return 0;
}

/* Mit einem 16-Bit-Stapel laedt IRET von ESP nur die untere Haelfte, oben bliebe
 * die des Kernels stehen. 32-Bit-Programme rechnen aber mit ESP (DJGPP, solange
 * sie noch auf dem Stapel aus dem Real Mode laufen). Darum springt trap.asm von
 * demselben Stapel zurueck, nur mit einer Basis, bei der die obere Haelfte stimmt. */
uint32_t fix_ptr[2] = { 0, SEL_FIX }, fix_lin;
static struct trapframe *esp_fix(struct trapframe *f)
{
    uint32_t b;
    fix_lin = (uint32_t)&f->eip;
    fix_ptr[0] = (f->uesp & 0xFFFF0000UL) | (fix_lin & 0xFFFF);
    b = fix_lin - fix_ptr[0];
    gdt[SEL_FIX >> 3] = (uint64_t)((b & 0xFF000000UL) | 0x00CF9200 | (b >> 16 & 0xFF)) << 32 |
                        b << 16 | 0xFFFF;
    return (struct trapframe *)((char *)f + 1);
}

/* Kam der Aufruf aus Ring 3, laeuft hier jeder Rueckweg dorthin durch */
struct trapframe *trap_dispatch(struct trapframe *f)
{
    int user = (f->cs & 3) || (f->eflags & FL_VM), r, vc;
    uint32_t addr;

    if (!user && f->vec - 10 < 4) {
        struct trapframe *t = trap_back(f);
        if (t == f)
            return f;
        if (t) {
            f = t;
            user = 1;
        }
    }
    vc = user && current->v86;
    if (f->vec == 2 && !nmi_cause(&addr))
        return f;
    if (vc && f->vec == NK_VECTOR) {    /* kein Aufruf, sondern INT C0h */
        f->eip -= 2;
        f->vec = 13;
        f->err = NK_VECTOR * 8 + 2;
    }
    if (f->vec == NK_VECTOR) {
        hal_irq_enable();
        {
            uint32_t a[5] = { f->ebx, f->ecx, f->edx, f->esi, f->edi };
            f->eax = (uint32_t)syscall(f->eax, a);
        }
        if (current->v86)               /* NK_VCPU */
            v86_enter(f);
    } else if (f->vec >= VEC_IRQ) {
        irq_dispatch((unsigned)f->vec - VEC_IRQ);
        sched_irq_exit();               /* hier wird auch der Kernel
                                         * verdraengt */
    } else if (f->vec == 14 && page_fault(f)) {
        ;
    } else if (user && f->vec != 2 && f->vec != 8 && f->vec != 18) {
        r = f->vec == 7 ? fpu_use(&current->fpu) : 0;
        hal_irq_enable();
        if (r >= 0 && vc) {
            if (!r && (r = f->eflags & FL_VM ? v86_trap(f) : pm_trap(f)))
                v86_exit(f, (uint32_t)r);
        } else if (r <= 0)
            proc_fault(r ? NK_FAULT_NOMEM : f->vec, f->eip, 0, 0);
    } else if (f->vec == 3) {           /* INT3 im Kernel: melden, weiter */
        kprintf("Haltepunkt bei %08x\n", (unsigned)f->eip);
    } else
        trap_stop(f, user ? f->uesp : (uint32_t)&f->uesp);
    if (user) {
        __asm__ volatile("cli");        /* bis IRET gilt die Pruefung */
        if (current->proc->dying) {
            hal_irq_enable();
            proc_leave();
        }
        if (current->v86 && v86_kicked(f))
            v86_exit(f, NKVX_KICK);
        if (current->v86 == 2 && !pm_big(f->uss))
            return esp_fix(f);
    }
    return f;
}

void df_dispatch(void)
{
    static struct trapframe f;          /* der eigene Stapel ist klein */
    f.vec = 8;
    f.eip = cur_tss->eip; f.cs = cur_tss->cs; f.eflags = cur_tss->eflags;
    f.eax = cur_tss->eax; f.ebx = cur_tss->ebx; f.ecx = cur_tss->ecx; f.edx = cur_tss->edx;
    f.esi = cur_tss->esi; f.edi = cur_tss->edi; f.ebp = cur_tss->ebp;
    trap_stop(&f, cur_tss->esp);
}
