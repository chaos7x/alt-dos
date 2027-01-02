/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Innenteil der HAL fuer x86 (32 Bit, ab 486) */
#ifndef HAL_X86_H
#define HAL_X86_H

#include "hal.h"
#include "hal_io.h"

/* Linear: unten 2 GB fuer Prozesse und Boxen, ab 2 GB der Kernel mit dem
 * RAM 1:1 (wie der Kernel-Alias der 6.x). Ueber RAM_MAX bleibt Platz fuer
 * Geraete und Fenster. */
#define KBASE       0x80000000UL
#define RAM_MAX     0x70000000UL        /* 1.792 MB direkt abgebildet */
#define P2V(p)      ((void *)((uint32_t)(p) + KBASE))
#define V2P(v)      ((uint32_t)(v) - KBASE)

/* Fenster fuer Kernelstapel hinter dem RAM: je 8 KB, davon die untere
 * Seite nie abgebildet. 32 MB = hoechstens 4.096 Threads. */
#define KSTK_BASE   (KBASE + RAM_MAX)
#define KSTK_MAX    4096
/* dahinter der Bildspeicher, in 4-MB-Seiten: 64 MB reichen fuer 4K */
#define SCR_BASE    (KSTK_BASE + 0x02000000UL)
#define SCR_MAX     0x04000000UL

/* dahinter Register der Geraete: 4 MB in kleinen Seiten, dann Platz fuer
 * sieben Bereiche ueber 4 GB in 4-MB-Seiten */
#define IO_BASE     (SCR_BASE + SCR_MAX)
#define IO_FAR      7

#define SEL_CODE    0x08
#define SEL_DATA    0x10
#define SEL_UCODE   0x1B                /* Ring 3; die Reihenfolge der vier */
#define SEL_UDATA   0x23                /* verlangt spaeter SYSENTER/SYSEXIT */
#define SEL_TSS     0x28
#define SEL_TSS_DF  0x30
#define SEL_LDT     0x38
#define SEL_FIX     0x40                /* Kernelstapel beim Ruecksprung, siehe trap.asm */

/* IRQ 0-15 auf 30h-3Fh. 20h-2Fh bleiben frei: INT 21h und Verwandte fuer
 * die Boxen, INT 2Eh laesst Wine frei ausloesen (docs/KERNEL-7X.md). */
#define VEC_IRQ     0x30

#define PTE_P       0x001
#define PTE_W       0x002
#define PTE_U       0x004
#define PTE_PWT     0x008
#define PTE_PCD     0x010
#define PTE_PS      0x080               /* 4-MB-Seite, ab Pentium */
#define PTE_G       0x100               /* global, ab Pentium Pro */

/* Rahmen, den trap.asm auf den Stapel legt */
struct trapframe {
    uint32_t gs, fs, es, ds;
    uint32_t edi, esi, ebp, esp0, ebx, edx, ecx, eax;
    uint32_t vec, err;
    uint32_t eip, cs, eflags;
    uint32_t uesp, uss;                 /* nur, wenn er aus Ring 3 kam */
};

/* Aus dem V86-Modus legt die CPU vier Selektoren mehr ab. Der Stapel beginnt
 * sonst um so viel tiefer, damit der Rahmen immer an derselben Stelle liegt
 * und sich beim Wechsel nur umschreiben laesst. */
#define V86_EXTRA   16
#define FL_IF       0x00000200UL
#define FL_VM       0x00020000UL
struct v86frame {
    struct trapframe t;
    uint32_t es, ds, fs, gs;
};
#define NK_NCLI     64
struct vcpu {
    struct nk_vcpu *pg;                 /* Seite, die auch der Prozess sieht */
    struct trapframe mon;               /* der Aufrufer, solange es laeuft */
    uint8_t busy, vif;
    uint16_t step;                      /* so viele Befehle noch einzeln */
    uint8_t held, cli_i;                /* gesperrt mit CLI: 1 einzeln, 2 ohne; sein Platz in cli[] */
    uint8_t cli_how[NK_NCLI];           /* 1 = endet mit STI, 2 = nicht immer */
    uint32_t cli[NK_NCLI];
    uint32_t alias[112];                /* VM_NALIAS */
};
void v86_enter(struct trapframe *f);
void v86_exit(struct trapframe *f, uint32_t reason);
int  v86_trap(struct trapframe *f);     /* NKVX_* oder 0 = weiter */
int  pm_trap(struct trapframe *f);      /* dasselbe im Protected Mode */
int  pm_big(uint32_t sel);              /* Segment mit 32 Bit */
void ldt_use(const struct hal_as *as);  /* Interrupts aus */
void gdt_ldt(const struct hal_as *as);
int  v86_kicked(const struct trapframe *f);

extern uint32_t cpu_features;           /* CPUID 1 EDX, 0 beim 486 */
#define CPU_PSE     (1UL << 3)
#define CPU_TSC     (1UL << 4)
#define CPU_PGE     (1UL << 13)
#define CPU_PAT     (1UL << 16)
#define CPU_PSE36   (1UL << 17)
#define CPU_SSE     (3UL << 24)     /* FXSAVE und SSE */
extern uint8_t cpu_rdrand;              /* hal_random */
extern uint8_t cpu_physbits;            /* Adressleitungen */

void irq_dispatch(unsigned irq);
/* Kernelstapel beim Eintritt; der Adressraum bestimmt die erlaubten Ports */
void tss_user(void *top, const struct hal_as *as);
extern const struct hal_as *ports_as;
void as_kernel_pde(unsigned i, uint32_t pde);
uint32_t hal_wc(void);                  /* PTE_*-Merker, schaltet es ein */
int  fpu_use(void **fpu);

static inline uint32_t read_cr0(void)
{
    uint32_t v;
    __asm__ volatile("movl %%cr0, %0" : "=r"(v));
    return v;
}
static inline void write_cr0(uint32_t v)
{
    __asm__ volatile("movl %0, %%cr0" : : "r"(v) : "memory");
}
static inline uint32_t read_cr2(void)
{
    uint32_t v;
    __asm__ volatile("movl %%cr2, %0" : "=r"(v));
    return v;
}
static inline uint32_t read_cr3(void)
{
    uint32_t v;
    __asm__ volatile("movl %%cr3, %0" : "=r"(v));
    return v;
}
static inline void write_cr3(uint32_t v)
{
    __asm__ volatile("movl %0, %%cr3" : : "r"(v) : "memory");
}
static inline void invlpg(uint32_t lin)
{
    __asm__ volatile("invlpg (%0)" : : "r"(lin) : "memory");
}

#endif
