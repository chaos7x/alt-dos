/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Seitentabellen des Kernels: RAM 1:1 ab KBASE
 *
 * Kosten: mit 4-MB-Seiten (ab Pentium) keine Tabellen, auf dem 486 je 4 MB
 * RAM eine Seite (1 MB je GB). Abgebildet wird nur, was die Speicherkarte
 * als RAM nennt - Geraete und ACPI bekommen spaeter eigene Fenster. */
#include "kern.h"
#include "hal_x86.h"

uint32_t boot_pgdir[1024] __attribute__((section(".bss.page"), aligned(4096)));
uint32_t boot_pt[1024] __attribute__((section(".bss.page"), aligned(4096)));

extern char __text[], __init_start[], __init_end[];

static uint32_t table_pages = 2;        /* boot_pgdir, boot_pt */

void *hal_p2v(uint32_t phys) { return P2V(phys); }
uint32_t hal_v2p(const void *v) { return V2P(v); }
uint32_t hal_ram_limit(void) { return RAM_MAX; }
uint32_t hal_table_pages(void) { return table_pages; }

/* liegt [phys, phys + len) ganz im RAM? */
static __init int page_is_ram(const struct bootinfo *bi, uint32_t phys,
                              uint32_t len)
{
    const struct boot_mem *m =
        (const struct boot_mem *)((const char *)bi + bi->mem_off);
    unsigned n;

    for (n = 0; n < bi->mem_count; n++) {
        uint64_t b = ((uint64_t)m[n].base_hi << 32) | m[n].base_lo;
        uint64_t e = b + (((uint64_t)m[n].len_hi << 32) | m[n].len_lo);
        if (m[n].type == MEM_RAM && b <= phys && e >= (uint64_t)phys + len)
            return 1;
    }
    return 0;
}

/* CR4 gibt es erst mit PSE bzw. PGE, vorher cpu_features fragen */
static __init void cr4_set(uint32_t bits)
{
    uint32_t v;
    __asm__ volatile("movl %%cr4, %0" : "=r"(v));
    __asm__ volatile("movl %0, %%cr4" : : "r"(v | bits) : "memory");
}

__init void hal_map_ram(const struct bootinfo *bi)
{
    uint32_t phys, i, global = 0;
    int pse = (cpu_features & CPU_PSE) != 0;

    if (cpu_features & CPU_PGE)
        global = PTE_G;
    if (pse)
        cr4_set(1UL << 4);

    /* erste 4 MB: Code und Konstanten nur lesbar */
    for (i = 0; i < 1024; i++) {
        uint32_t v = KBASE + (i << PAGE_SHIFT), rw = PTE_W;
        if (v >= (uint32_t)__text && v < (uint32_t)__init_start)
            rw = 0;
        boot_pt[i] = (i << PAGE_SHIFT) | PTE_P | rw | global;
        if (i >= 256 && !page_is_ram(bi, i << PAGE_SHIFT, PAGE_SIZE))
            boot_pt[i] = 0;
    }
    boot_pt[256] = 0;                   /* Schutzseite unter dem Stapel */

    for (phys = 0x400000; phys < RAM_MAX; phys += 0x400000) {
        uint32_t *pde = &boot_pgdir[(KBASE + phys) >> 22];
        int whole;
        uint32_t tab, any, *pt;

        any = whole = page_is_ram(bi, phys, 0x400000);
        if (pse && whole) {
            *pde = phys | PTE_P | PTE_W | PTE_PS | global;
            continue;
        }
        for (i = 0; i < 1024 && !any; i++)
            any = page_is_ram(bi, phys + (i << PAGE_SHIFT), PAGE_SIZE);
        if (!any)
            continue;
        /* pmem gibt die niedrigsten Seiten zuerst: schon abgebildet */
        tab = page_alloc();
        if (tab == NOPAGE)
            panic("Kein Speicher für Seitentabellen");
        table_pages++;
        pt = P2V(tab);
        for (i = 0; i < 1024; i++) {
            uint32_t p = phys + (i << PAGE_SHIFT);
            pt[i] = whole || page_is_ram(bi, p, PAGE_SIZE)
                    ? p | PTE_P | PTE_W | global : 0;
        }
        *pde = tab | PTE_P | PTE_W;
    }

    boot_pgdir[0] = 0;                  /* unten ist jetzt frei */
    write_cr3(read_cr3());
    if (global)
        cr4_set(1UL << 7);
    write_cr0(read_cr0() | (1UL << 16));    /* WP: gilt auch im Kernel */
}

/* Der Bildspeicher der Firmware (UEFI). Das gibt es nur auf Rechnern, deren
 * Prozessor PSE und PAT kennt: 4-MB-Seiten kosten keine Tabellen, und
 * "Write Combining" sammelt die Punkte zu ganzen Buszugriffen - fuer PWT = 1
 * in der PAT eingetragen, das nutzt sonst niemand. */
__init void *hal_map_screen(uint32_t phys, uint32_t len)
{
    uint32_t off = phys & 0x3FFFFF, i, wc = 0;

    if (!(cpu_features & CPU_PSE) || !len || len > SCR_MAX - off)
        return 0;
    cr4_set(1UL << 4);
    if (cpu_features & CPU_PAT) {
        __asm__ volatile("rdmsr; movb $1, %%ah; wbinvd; wrmsr"
                         : : "c"(0x277) : "eax", "edx");
        wc = PTE_PWT;
    }
    for (i = 0; i < off + len; i += 0x400000)
        boot_pgdir[(SCR_BASE + i) >> 22] =
            (phys - off + i) | PTE_P | PTE_W | PTE_PS | wc;
    return (void *)(SCR_BASE + off);
}

/* Selbst nicht __init: gaebe sonst den eigenen Code frei. */
void hal_free_init(void)
{
    uint32_t v;
    for (v = (uint32_t)__init_start; v < (uint32_t)__init_end; v += PAGE_SIZE)
        page_free(V2P(v));
}

/* Seiten aus dem Abbild (.progs) freigeben: waren nur lesbar */
void hal_free_image(const void *lo, const void *hi)
{
    uint32_t v;
    for (v = (uint32_t)lo; v < (uint32_t)hi; v += PAGE_SIZE) {
        boot_pt[V2P(v) >> PAGE_SHIFT] |= PTE_W;
        __asm__ volatile("invlpg (%0)" : : "r"(v) : "memory");
        page_free(V2P(v));
    }
}

/* --- Kernelstapel ------------------------------------------------------- */

static uint32_t kstk_used[KSTK_MAX / 32];       /* 1 Bit je Platz */
static uint32_t *kstk_pt[KSTK_MAX / 512];       /* bei Bedarf, bleiben */
static uint32_t kstk_hint, kstk_tables;

void *hal_kstack_alloc(void)
{
    uint32_t f = hal_irq_save(), w, n, page, tab;
    void *r = 0;

    for (w = kstk_hint; w < KSTK_MAX / 32 && !~kstk_used[w]; w++)
        ;
    if (w == KSTK_MAX / 32)
        goto out;
    kstk_hint = w;
    n = w * 32 + (uint32_t)__builtin_ctzl(~kstk_used[w]);
    if (!kstk_pt[n / 512]) {
        tab = page_alloc();
        if (tab == NOPAGE)
            goto out;
        memset(P2V(tab), 0, PAGE_SIZE);
        kstk_pt[n / 512] = P2V(tab);
        kstk_tables++;
        /* neue Tabelle: vorher war hier nichts, also auch nichts im TLB */
        as_kernel_pde((KSTK_BASE >> 22) + n / 512, tab | PTE_P | PTE_W);
    }
    page = page_alloc();
    if (page == NOPAGE)
        goto out;
    kstk_used[w] |= 1UL << (n & 31);
    kstk_pt[n / 512][(n % 512) * 2 + 1] = page | PTE_P | PTE_W |
        (cpu_features & CPU_PGE ? PTE_G : 0);
    r = (void *)(KSTK_BASE + n * 8192 + PAGE_SIZE);
out:
    hal_irq_restore(f);
    return r;
}

void hal_kstack_free(void *stack)
{
    uint32_t f = hal_irq_save();
    uint32_t n = ((uint32_t)stack - KSTK_BASE) / 8192;
    uint32_t *pte = &kstk_pt[n / 512][(n % 512) * 2 + 1];

    page_free(*pte & ~(PAGE_SIZE - 1));
    *pte = 0;
    invlpg((uint32_t)stack);
    kstk_used[n / 32] &= ~(1UL << (n & 31));
    if (n / 32 < kstk_hint)
        kstk_hint = n / 32;
    hal_irq_restore(f);
}

uint32_t hal_kstack_tables(void) { return kstk_tables; }
