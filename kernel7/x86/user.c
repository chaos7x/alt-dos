/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was Programme vom Prozessor brauchen: eigene Seitentabellen
 * und FPU-Register */
#include "sched.h"
#include "hal_x86.h"

#define PTE_SHARED  0x200               /* frei fuer das System: Seite */
#define PTE_HIDDEN  0x400               /* gehoert nicht dem Prozess; Seite */
                                        /* da, aber gesperrt (P ist 0) */
#define NUSER       (KBASE >> 22)

extern uint32_t boot_pgdir[];
static struct list spaces = LIST_INIT(spaces);
static struct hal_as *loaded;           /* 0: nur der Kernel */

static uint32_t as_pages;               /* Verzeichnisse und Tabellen */
uint32_t hal_as_pages(void) { return as_pages; }

int hal_as_init(struct hal_as *as)
{
    uint32_t f, *d;
    as->ldt = 0;
    as->ldt_n = 0;
    as->dir = page_alloc();
    if (as->dir == NOPAGE)
        return 0;
    d = P2V(as->dir);
    memset(d, 0, NUSER * 4);
    f = hal_irq_save();
    as_pages++;
    memcpy(d + NUSER, boot_pgdir + NUSER, PAGE_SIZE - NUSER * 4);
    list_add_tail(&spaces, &as->node);
    hal_irq_restore(f);
    return 1;
}

/* Kernelteil: neue Tabelle in allen Adressraeumen eintragen */
void as_kernel_pde(unsigned i, uint32_t pde)    /* Interrupts aus */
{
    struct list *p;
    boot_pgdir[i] = pde;
    for (p = spaces.next; p != &spaces; p = p->next)
        ((uint32_t *)P2V(list_entry(p, struct hal_as, node)->dir))[i] = pde;
}

void hal_as_load(struct hal_as *as)     /* Interrupts aus */
{
    if (as != loaded) {
        loaded = as;
        write_cr3(as ? as->dir : V2P(boot_pgdir));
    }
}

/* Eigene Selektoren hat kaum ein Prozess; wer keine hat, zahlt den Vergleich */
static const struct hal_as *ldt_as;
void ldt_use(const struct hal_as *as)
{
    if (!as->ldt)
        as = 0;
    if (as != ldt_as) {
        ldt_as = as;
        if (as)
            gdt_ldt(as);
        __asm__ volatile("lldt %w0" : : "r"(as ? SEL_LDT : 0));
    }
}

void hal_as_free(struct hal_as *as)     /* Programmseiten sind schon weg */
{
    uint32_t *d = P2V(as->dir), i, n = 1, f = hal_irq_save();
    if (loaded == as)
        hal_as_load(0);
    if (as->ldt) {
        uint64_t *t = as->ldt;
        as->ldt = 0;
        if (ldt_as == as)
            ldt_use(as);
        for (i = 0; i < as->ldt_n; i += PAGE_SIZE / 8)
            page_free(V2P(t + i));
    }
    list_del(&as->node);
    hal_irq_restore(f);
    if (as == ports_as)
        hal_ports(0, 0);
    for (i = 0; i < NUSER; i++)
        if (d[i]) {
            page_free(d[i] & ~(PAGE_SIZE - 1));
            n++;
        }
    page_free(as->dir);
    __sync_fetch_and_sub(&as_pages, n);
}

static uint32_t *pte_of(struct hal_as *as, uint32_t lin)
{
    uint32_t pde = ((uint32_t *)P2V(as->dir))[lin >> 22];
    return pde ? (uint32_t *)P2V(pde & ~(PAGE_SIZE - 1)) +
                 (lin >> PAGE_SHIFT & 1023) : 0;
}

int hal_as_map(struct hal_as *as, uint32_t lin, uint32_t phys, unsigned fl)
{
    uint32_t *pte = pte_of(as, lin);

    if (!pte) {
        uint32_t tab = page_alloc();
        if (tab == NOPAGE)
            return 0;
        memset(P2V(tab), 0, PAGE_SIZE);
        __sync_fetch_and_add(&as_pages, 1);
        ((uint32_t *)P2V(as->dir))[lin >> 22] = tab | PTE_P | PTE_W | PTE_U;
        pte = pte_of(as, lin);
    }
    *pte = phys | PTE_U | (fl & HP_HIDDEN ? PTE_HIDDEN : PTE_P) |
           (fl & HP_W ? PTE_W : 0) | (fl & HP_SHARED ? PTE_SHARED : 0) |
           (fl & HP_DEV ? PTE_PCD | PTE_PWT : fl & HP_WC ? hal_wc() : 0);
    invlpg(lin);                        /* schadet auch nicht, wenn gerade */
    return 1;                           /* ein anderer geladen ist */
}

void hal_as_clear(struct hal_as *as, uint32_t lin)
{
    *pte_of(as, lin) = 0;
    invlpg(lin);
}

/* nur Tabellen, die ganz im Bereich liegen: am Rand waeren je Aufruf 1024
 * Eintraege zu lesen */
void hal_as_trim(struct hal_as *as, uint32_t lin, uint32_t end)
{
    uint32_t *d = P2V(as->dir), i;
    for (i = (lin + 0x3FFFFF) >> 22; i < end >> 22; i++)
        if (d[i]) {
            uint32_t tab = d[i] & ~(PAGE_SIZE - 1);
            d[i] = 0;
            invlpg(i << 22);            /* neuere merken sich auch Tabellen */
            page_free(tab);
            __sync_fetch_and_sub(&as_pages, 1);
        }
}

uint32_t hal_as_get(struct hal_as *as, uint32_t lin, unsigned *fl)
{
    uint32_t *pte = pte_of(as, lin);
    if (!pte || !*pte)
        return NOPAGE;
    *fl = (*pte & PTE_W ? HP_W : 0) | (*pte & PTE_SHARED ? HP_SHARED : 0) |
          (*pte & PTE_HIDDEN ? HP_HIDDEN : 0);
    return *pte & ~(PAGE_SIZE - 1);
}

uint32_t hal_as_next(struct hal_as *as, uint32_t lin, uint32_t end)
{
    const uint32_t *d = P2V(as->dir);

    while (lin < end) {
        const uint32_t *t, *e;
        uint32_t pde = d[lin >> 22];
        if (pde) {
            t = P2V(pde & ~(PAGE_SIZE - 1));
            e = t + 1024;
            for (t += lin >> PAGE_SHIFT & 1023; t < e; t++, lin += PAGE_SIZE)
                if (*t)
                    return lin < end ? lin : end;
        } else
            lin = (lin | 0x3FFFFF) + 1;
    }
    return end;
}

/* --- FPU -----------------------------------------------------------------
 * Die Register gehoeren dem Thread, der sie zuletzt benutzte. Bei jedem
 * anderen ist CR0.TS gesetzt: sein erster FPU-Befehl loest Ausnahme 7 aus,
 * erst dann wird getauscht. Wer nicht rechnet, zahlt nichts. FNSAVE sichert
 * nur x87/MMX. Hat die CPU SSE (hal_fpu 2), sichert FXSAVE auch XMM: 512 Byte
 * ab einer durch 16 teilbaren Adresse, kmalloc gibt Vielfache von 8. */

#define FPU_SIZE (hal_fpu > 1 ? 512 + 8 : 108)
#define FX(p)    (((uint32_t)(p) + 15) & ~15UL)
static void *fpu_owner;                 /* Ablage des Besitzers */
static uint8_t ts_set;

void hal_user_switch(struct hal_as *as, void *stack, void *fpu, int v86)
{
    uint8_t ts = !fpu || fpu != fpu_owner;
    hal_as_load(as);
    tss_user((char *)stack + HAL_KSTACK - (v86 == 1 ? 0 : V86_EXTRA), as);
    ldt_use(as);
    if (ts != ts_set) {
        ts_set = ts;
        if (ts)
            write_cr0(read_cr0() | 8);
        else
            __asm__ volatile("clts");
    }
}

static void fpu_save(void)
{
    if (!fpu_owner)
        return;
    if (hal_fpu > 1)
        __asm__ volatile("fxsave (%0)" : : "r"(FX(fpu_owner)) : "memory");
    else
        __asm__ volatile("fnsave (%0); fwait" : : "r"(fpu_owner) : "memory");
}

static void fpu_load(const void *p)
{
    if (hal_fpu > 1)
        __asm__ volatile("fxrstor (%0)" : : "r"(FX(p)) : "memory");
    else
        __asm__ volatile("frstor (%0)" : : "r"(p) : "memory");
}

/* Ausnahme 7 aus Ring 3, Interrupts aus. 0 = kein Koprozessor, -1 = kein
 * Speicher */
int fpu_use(void **fpu)
{
    if (read_cr0() & 4)
        return 0;
    if (!*fpu) {
        void *neu = kmalloc(FPU_SIZE);
        if (!neu)
            return -1;
        __asm__ volatile("clts");
        fpu_save();
        __asm__ volatile("fninit");
        if (hal_fpu > 1) {              /* XMM 0, nichts vom Vorgaenger */
            uint32_t *f = (uint32_t *)FX(neu);
            memset(f, 0, 512);
            f[0] = 0x037F;
            f[6] = 0x1F80;              /* MXCSR: alles maskiert */
            fpu_load(neu);
        }
        *fpu = neu;
    } else {
        __asm__ volatile("clts");
        fpu_save();
        fpu_load(*fpu);
    }
    fpu_owner = *fpu;
    ts_set = 0;
    return 1;
}

void hal_fpu_drop(void *fpu)            /* Interrupts aus */
{
    if (fpu && fpu == fpu_owner)
        fpu_owner = 0;
    kfree(fpu);
}
