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
static __attribute__((noinline)) void cr4_set(uint32_t bits)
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

/* "Write Combining" sammelt Punkte zu ganzen Buszugriffen: in der PAT fuer
 * PWT = 1 eingetragen, das nutzt sonst niemand. Ohne PAT (vor dem Pentium III)
 * bleibt es beim einzelnen Zugriff. Ergebnis: Merker fuer den Seiteneintrag */
uint32_t hal_wc(void)
{
    static uint8_t on;
    uint32_t f;
    if (!(cpu_features & CPU_PAT))
        return PTE_PWT | PTE_PCD;
    f = hal_irq_save();
    if (!on)
        __asm__ volatile("rdmsr; movb $1, %%ah; wbinvd; wrmsr"
                         : : "c"(0x277) : "eax", "edx");
    on = 1;
    hal_irq_restore(f);
    return PTE_PWT;
}

/* 4-MB-Seiten kosten keine Tabellen; der 486 braucht je 4 MB eine */
static uint8_t scr_used;
static uint32_t *scr_tab[SCR_MAX >> 22];

void *hal_map_screen(uint32_t phys, uint32_t len)
{
    uint32_t off = phys & 0x3FFFFF, i, k, f, pde, fl = PTE_P | PTE_W | hal_wc();

    if (scr_used || !len || len > SCR_MAX - off)
        return 0;
    scr_used = 1;
    if (cpu_features & CPU_PSE)
        cr4_set(1UL << 4);
    for (i = 0; i < off + len; i += 0x400000) {
        pde = (phys - off + i) | fl | PTE_PS;
        if (!(cpu_features & CPU_PSE)) {
            uint32_t tab = page_alloc();
            if (tab == NOPAGE) {
                hal_unmap_screen();
                return 0;
            }
            table_pages++;
            scr_tab[i >> 22] = P2V(tab);
            for (k = 0; k < 1024; k++)
                scr_tab[i >> 22][k] = (phys - off + i + (k << PAGE_SHIFT)) | fl;
            pde = tab | PTE_P | PTE_W;
        }
        f = hal_irq_save();
        as_kernel_pde((SCR_BASE + i) >> 22, pde);
        hal_irq_restore(f);
    }
    return (void *)(SCR_BASE + off);
}

void hal_unmap_screen(void)
{
    uint32_t i, f = hal_irq_save();
    for (i = 0; i < SCR_MAX >> 22; i++)
        as_kernel_pde((SCR_BASE >> 22) + i, 0);
    write_cr3(read_cr3());              /* keine globalen Seiten dabei */
    hal_irq_restore(f);
    for (i = 0; i < SCR_MAX >> 22; i++)
        if (scr_tab[i]) {
            page_free(V2P(scr_tab[i]));
            scr_tab[i] = 0;
            table_pages--;
        }
    scr_used = 0;
}

/* Unter 4 GB in kleinen Seiten, die erste kostet eine Tabelle. Darueber (die
 * UEFI-Firmware legt 64-Bit-Register gern dorthin) reicht nur eine 4-MB-Seite
 * mit den Adressbits 32-39 (PSE-36); was naechste 4 MB kreuzt, geht nicht. */
volatile void *hal_map_io(uint64_t phys, uint32_t len)
{
    static uint32_t *pt, used, big[IO_FAR];
    const uint32_t fl = PTE_P | PTE_W | PTE_PCD | PTE_PWT;
    uint32_t off = (uint32_t)phys & (PAGE_SIZE - 1), n, i, pde, f, page;

    if (phys + len > 0x100000000ULL) {
        off = (uint32_t)phys & 0x3FFFFF;
        if (!(cpu_features & CPU_PSE36) || off + len > 0x400000 ||
            phys >> (cpu_physbits < 40 ? cpu_physbits : 40))
            return 0;
        pde = ((uint32_t)phys & 0xFFC00000UL) |
              (uint32_t)(phys >> 32) << 13 | fl | PTE_PS;
        for (i = 0; i < IO_FAR && big[i] && big[i] != pde; i++)
            ;
        if (i == IO_FAR)
            return 0;
        if (!big[i]) {
            f = hal_irq_save();
            big[i] = pde;
            as_kernel_pde((IO_BASE >> 22) + 1 + i, pde);
            hal_irq_restore(f);
        }
        return (volatile void *)(IO_BASE + ((i + 1) << 22) + off);
    }
    n = (off + len + PAGE_SIZE - 1) >> PAGE_SHIFT;
    if (!len || n > 1024 - used)
        return 0;
    if (!pt) {
        page = page_alloc();
        if (page == NOPAGE)
            return 0;
        pt = P2V(page);
        memset(pt, 0, PAGE_SIZE);
        table_pages++;
        f = hal_irq_save();
        as_kernel_pde(IO_BASE >> 22, page | PTE_P | PTE_W);
        hal_irq_restore(f);
    }
    page = (uint32_t)phys - off;
    for (i = 0; i < n; i++)             /* vorher leer: nichts im TLB */
        pt[used + i] = (page + (i << PAGE_SHIFT)) | fl;
    used += n;
    return (volatile void *)(IO_BASE + ((used - n) << PAGE_SHIFT) + off);
}

/* Reste von Code muessen weg: QEMU (TCG) haelt eine Seite, in der einmal Code
 * lief, sonst fuer immer fuer Code, und jedes Schreiben darin (Stapel!) wird um
 * ein Vielfaches langsamer */
static void drop_page(uint32_t v)
{
    memset((void *)v, 0, PAGE_SIZE);
    page_free(V2P(v));
}

/* Selbst nicht __init: gaebe sonst den eigenen Code frei. */
void hal_free_init(void)
{
    uint32_t v;
    for (v = (uint32_t)__init_start; v < (uint32_t)__init_end; v += PAGE_SIZE)
        drop_page(v);
}

/* Seiten aus dem Abbild (.progs) freigeben: waren nur lesbar */
void hal_free_image(const void *lo, const void *hi)
{
    uint32_t v;
    for (v = (uint32_t)lo; v < (uint32_t)hi; v += PAGE_SIZE) {
        boot_pt[V2P(v) >> PAGE_SHIFT] |= PTE_W;
        __asm__ volatile("invlpg (%0)" : : "r"(v) : "memory");
        drop_page(v);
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
