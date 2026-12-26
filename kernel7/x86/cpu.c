/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prozessor: Deskriptoren, Ausnahmen, Erkennung */
#include "kern.h"
#include "hal_x86.h"
#include "sched.h"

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
void trap_dispatch(struct trapframe *f);
void df_dispatch(void) __noreturn;

static uint64_t gdt[5] = {
    0,
    0x00CF9A000000FFFFULL,              /* 08h Code */
    0x00CF92000000FFFFULL,              /* 10h Daten */
};
static uint64_t idt[VEC_IRQ + 16];
static struct tss tss, tss_df;
static uint32_t df_stack[384];

uint32_t cpu_features;
static char cpu_name[64];

static __init uint64_t tss_desc(const struct tss *t)
{
    uint32_t b = (uint32_t)t;
    return ((uint64_t)((b & 0xFF000000UL) | 0x8900 | ((b >> 16) & 0xFF)) << 32)
           | (b << 16) | (sizeof *t - 1);
}

static __init void set_gate(unsigned vec, uint32_t target)
{
    idt[vec] = ((uint64_t)((target & 0xFFFF0000UL) | 0x8E00) << 32)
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

static __init void identify(void)
{
    int fpu = have_fpu();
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
    family = (r[0] >> 8) & 15;
    model = (r[0] >> 4) & 15;
    if (family == 15)
        family += (r[0] >> 20) & 0xFF;
    if (family == 6 || family >= 15)
        model |= (r[0] >> 12) & 0xF0;
    ksnprintf(cpu_name, sizeof cpu_name,
              "%s Familie %u, Modell %u, Stufe %u, %s FPU", (const char *)v,
              family, model, (unsigned)(r[0] & 15), fpu ? "mit" : "ohne");
}

__init void hal_cpu_init(void)
{
    struct dtr g = { sizeof gdt - 1, (uint32_t)gdt };
    struct dtr i = { sizeof idt - 1, (uint32_t)idt };
    unsigned n;

    for (n = 0; n < 32; n++)
        set_gate(n, trap_table[n]);
    for (n = 0; n < 16; n++)
        set_gate(VEC_IRQ + n, trap_table[32 + n]);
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
    gdt[SEL_TSS >> 3] = tss_desc(&tss);
    gdt[SEL_TSS_DF >> 3] = tss_desc(&tss_df);

    seg_load(&g, &i);
    __asm__ volatile("ltr %w0" : : "r"(SEL_TSS));
    identify();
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

static void __noreturn trap_stop(const struct trapframe *f, uint32_t esp)
{
    cons_panic();
    kprintf("\n*** %s (Ausnahme %u, Fehlercode %04x) im Thread \"%s\"\n",
            f->vec < sizeof trap_name / sizeof *trap_name
                ? trap_name[f->vec] : "Unbekannte Ausnahme",
            (unsigned)f->vec, (unsigned)f->err, current->name);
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

void trap_dispatch(struct trapframe *f)
{
    if (f->vec >= VEC_IRQ) {
        irq_dispatch((unsigned)f->vec - VEC_IRQ);
        sched_irq_exit();               /* hier wird auch der Kernel
                                         * verdraengt */
        return;
    }
    if (f->vec == 3) {                  /* INT3: melden und weiter */
        kprintf("Haltepunkt bei %08x\n", (unsigned)f->eip);
        return;
    }
    /* aus Ring 0 legt die CPU kein SS:ESP ab, der alte Stapel beginnt
     * hinter dem Rahmen */
    trap_stop(f, (uint32_t)(f + 1));
}

void df_dispatch(void)
{
    static struct trapframe f;          /* der eigene Stapel ist klein */
    f.vec = 8;
    f.eip = tss.eip; f.cs = tss.cs; f.eflags = tss.eflags;
    f.eax = tss.eax; f.ebx = tss.ebx; f.ecx = tss.ecx; f.edx = tss.edx;
    f.esi = tss.esi; f.edi = tss.edi; f.ebp = tss.ebp;
    trap_stop(&f, tss.esp);
}
