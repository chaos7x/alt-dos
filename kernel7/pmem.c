/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Seitenverwaltung des Arbeitsspeichers
 *
 * Eine Bitmap, 1 Bit je Seite (1 = frei): 32 KB je GB RAM. Alles gilt als
 * belegt, bis die Speicherkarte es als RAM nennt; belegte Bereiche der
 * Karte gewinnen bei Ueberschneidung. Das erste MB vergibt der Kernel
 * nicht (docs/SPEICHERKARTE.md, 7.0). Verweiszaehler fuer geteilte Seiten
 * (Copy-on-Write) kommen getrennt dazu, nur fuer wirklich geteilte. */
#include "kern.h"
#include "fs.h"
#include "hal.h"

static uint32_t *map;
static uint32_t words, hint;            /* unter hint ist nichts frei */
static uint32_t nfree, ntotal, low;
uint32_t pmem_dma, pmem_snd, pmem_rec;

static __init uint64_t mem_base(const struct boot_mem *m)
{
    return ((uint64_t)m->base_hi << 32) | m->base_lo;
}

static __init uint64_t mem_end(const struct boot_mem *m)
{
    return mem_base(m) + (((uint64_t)m->len_hi << 32) | m->len_lo);
}

/* Seiten [from, to) frei bzw. belegt setzen, Zaehler mitfuehren */
static __init void mark(uint32_t from, uint32_t to, int free)
{
    for (; from < to; from++) {
        uint32_t bit = 1UL << (from & 31), *w = &map[from >> 5];
        if (free && !(*w & bit)) { *w |= bit; nfree++; }
        if (!free && (*w & bit)) { *w &= ~bit; nfree--; }
    }
}

__init void pmem_init(const struct bootinfo *bi, uint32_t limit)
{
    const struct boot_mem *m =
        (const struct boot_mem *)((const char *)bi + bi->mem_off);
    uint32_t top = 0, start, end;
    unsigned n;

    for (n = 0; n < bi->mem_count; n++) {
        uint64_t e = mem_end(&m[n]);
        if (m[n].type != MEM_RAM || mem_base(&m[n]) >= limit)
            continue;
        if (e > limit)
            e = limit;
        if (e > top)
            top = (uint32_t)e;
    }
    top >>= PAGE_SHIFT;
    words = (top + 31) >> 5;

    /* Die Bitmap liegt gleich hinter dem Kernel. Der Startlader hat nur
     * den Kernel selbst geprueft, also hier noch einmal nachsehen; mehr
     * als die ersten 4 MB sind noch nicht abgebildet. */
    start = (bi->kernel_hi + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    end = (start + words * 4 + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    for (n = 0; n < bi->mem_count; n++)
        if (m[n].type == MEM_RAM && mem_base(&m[n]) <= start &&
            mem_end(&m[n]) >= end)
            break;
    if (n == bi->mem_count || end > 0x400000)
        panic("Kein Platz für die Speicherverwaltung");
    map = hal_p2v(start);
    memset(map, 0, words * 4);

    for (n = 0; n < bi->mem_count; n++) {
        uint64_t b = mem_base(&m[n]), e = mem_end(&m[n]);
        if (m[n].type != MEM_RAM || b >= limit)
            continue;
        if (e > limit)
            e = limit;
        if (b <= DMA_AREA && e >= DMA_AREA + DMA_AREA_SIZE)
            pmem_dma = DMA_AREA;
        if (b <= SND_AREA && e >= SND_AREA + SND_AREA_SIZE)
            pmem_snd = SND_AREA;
        if (b <= REC_AREA && e >= REC_AREA + SND_AREA_SIZE)
            pmem_rec = REC_AREA;
        if (b < 0x100000) {
            low += (uint32_t)(e < 0x100000 ? e - b : 0x100000 - b);
            b = 0x100000;
        }
        if (b < e)
            mark((uint32_t)(b + PAGE_SIZE - 1) >> PAGE_SHIFT,
                 (uint32_t)e >> PAGE_SHIFT, 1);
    }
    for (n = 0; n < bi->mem_count; n++) {
        uint64_t b = mem_base(&m[n]), e = mem_end(&m[n]);
        if (m[n].type == MEM_RAM || b >= limit)
            continue;
        if (e > (uint64_t)top << PAGE_SHIFT)
            e = (uint64_t)top << PAGE_SHIFT;
        if (b < e)
            mark((uint32_t)b >> PAGE_SHIFT,
                 (uint32_t)(e + PAGE_SIZE - 1) >> PAGE_SHIFT, 0);
    }
    ntotal = nfree;
    mark(bi->kernel_lo >> PAGE_SHIFT, end >> PAGE_SHIFT, 0);
}

uint32_t page_alloc(void)
{
    uint32_t f = hal_irq_save(), r = NOPAGE, w;

    for (w = hint; w < words; w++)
        if (map[w]) {
            unsigned b = (unsigned)__builtin_ctzl(map[w]);
            map[w] &= ~(1UL << b);
            nfree--;
            r = ((w << 5) + b) << PAGE_SHIFT;
            break;
        }
    hint = w;
    /* der Cache gibt eine Seite her; hint zeigt danach auf sie */
    if (r == NOPAGE && cache_reclaim())
        r = page_alloc();
    hal_irq_restore(f);
    return r;
}

/* Nur fuer den Start gedacht: sucht der Reihe nach und nimmt dem Cache nichts
 * weg */
uint32_t page_alloc_run(uint32_t n)
{
    uint32_t f = hal_irq_save(), i, k = 0, r = NOPAGE;

    for (i = hint << 5; i < words << 5 && k < n; i++)
        k = map[i >> 5] >> (i & 31) & 1 ? k + 1 : 0;
    if (k == n) {
        r = (i - n) << PAGE_SHIFT;
        nfree -= n;
        for (; k; k--) {
            i--;
            map[i >> 5] &= ~(1UL << (i & 31));
        }
    }
    hal_irq_restore(f);
    return r;
}

void page_free(uint32_t phys)
{
    uint32_t f = hal_irq_save(), pg = phys >> PAGE_SHIFT;
    uint32_t bit = 1UL << (pg & 31), w = pg >> 5;

    if ((phys & (PAGE_SIZE - 1)) || w >= words || (map[w] & bit))
        panic("page_free: %08x war nicht belegt", (unsigned)phys);
    map[w] |= bit;
    nfree++;
    if (w < hint)
        hint = w;
    hal_irq_restore(f);
}

uint32_t pmem_free_pages(void) { return nfree + cache_idle(); }
uint32_t pmem_total_pages(void) { return ntotal; }
uint32_t pmem_low_kb(void) { return low >> 10; }
uint32_t pmem_map_bytes(void) { return words * 4; }
